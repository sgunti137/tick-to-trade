// Replays generated days through the reference book and through a second model that shares no
// code or data structure with it, and requires the same full book after every message.

#include <gtest/gtest.h>

#include <algorithm>
#include <map>
#include <vector>

#include "ttt/check/checker.hpp"
#include "ttt/gen/feed_generator.hpp"
#include "ttt/itch/decoder.hpp"
#include "ttt/itch/file_reader.hpp"

namespace ttt {
namespace {

using namespace itch;

// A plain list of orders, searched from the start each time.
class ListModel {
 public:
  struct Entry {
    StockLocate locate;
    OrderRef ref;
    Side side;
    Price price;
    Shares shares;
  };
  using Depth = std::vector<std::pair<Price, std::uint64_t>>;

  void operator()(const AddOrder& m) {
    entries_.push_back({m.header.locate, m.ref, m.side, m.price, m.shares});
  }
  void operator()(const OrderExecuted& m) { reduce(m.ref, m.shares); }
  void operator()(const OrderExecutedWithPrice& m) { reduce(m.ref, m.shares); }
  void operator()(const OrderCancel& m) { reduce(m.ref, m.shares); }
  void operator()(const OrderDelete& m) { entries_.erase(find(m.ref)); }
  void operator()(const OrderReplace& m) {
    Entry entry = *find(m.original_ref);
    entries_.erase(find(m.original_ref));
    entry.ref = m.new_ref;
    entry.price = m.price;
    entry.shares = m.shares;
    entries_.push_back(entry);
  }
  void operator()(const auto&) {}

  // Price levels from best to worst.
  [[nodiscard]] Depth depth(StockLocate locate, Side side) const {
    Depth out;
    for (const Entry& e : entries_) {
      if (e.locate != locate || e.side != side) continue;
      const auto level =
          std::find_if(out.begin(), out.end(), [&](const auto& l) { return l.first == e.price; });
      if (level == out.end()) {
        out.emplace_back(e.price, e.shares);
      } else {
        level->second += e.shares;
      }
    }
    std::sort(out.begin(), out.end(), [&](const auto& a, const auto& b) {
      return side == Side::buy ? a.first > b.first : a.first < b.first;
    });
    return out;
  }

 private:
  std::vector<Entry>::iterator find(OrderRef ref) {
    const auto it = std::find_if(entries_.begin(), entries_.end(),
                                 [&](const Entry& e) { return e.ref == ref; });
    if (it == entries_.end()) throw std::logic_error("generator referred to an unknown order");
    return it;
  }
  void reduce(OrderRef ref, Shares shares) {
    const auto it = find(ref);
    it->shares -= shares;
    if (it->shares == 0) entries_.erase(it);
  }

  std::vector<Entry> entries_;
};

ListModel::Depth depth_of(const auto& levels) {
  ListModel::Depth out;
  for (const auto& [price, level] : levels) out.emplace_back(price, level.shares);
  return out;
}

class Differential : public testing::TestWithParam<std::uint64_t> {};

TEST_P(Differential, BookMatchesListModelAfterEveryMessage) {
  Buffer feed;
  gen::FeedGenerator({.seed = GetParam(), .messages = 20'000, .symbols = 3}).run(feed);

  FileReader reader(feed);
  check::Checker<> checker;
  ListModel model;
  std::map<char, int> types;
  while (const auto message = reader.next()) {
    ASSERT_EQ(decode(*message, checker), DecodeStatus::ok);
    ASSERT_EQ(decode(*message, model), DecodeStatus::ok);
    ++types[std::to_integer<char>(message->front())];
    const auto locate = wire::load<std::uint16_t>(message->data() + 1);
    if (const auto* security = checker.market().find(locate)) {
      ASSERT_EQ(depth_of(security->book.bids()), model.depth(locate, Side::buy));
      ASSERT_EQ(depth_of(security->book.asks()), model.depth(locate, Side::sell));
    }
  }

  EXPECT_EQ(reader.end(), FileEnd::end_marker);
  EXPECT_EQ(checker.errors(), 0U);
  EXPECT_EQ(checker.audit(), 0U);
  EXPECT_EQ(checker.crossed_episodes, 0U);
  EXPECT_EQ(checker.locked_episodes, 0U);
  EXPECT_GT(checker.executions_checked, 0U);
  EXPECT_EQ(checker.executions_away_from_best, 0U);
  // The comparison means little if the generator stops producing some kind of message.
  for (const char type : {'S', 'R', 'H', 'A', 'E', 'C', 'X', 'D', 'U', 'P'}) {
    EXPECT_GT(types[type], 0) << type;
  }
}

INSTANTIATE_TEST_SUITE_P(Seeds, Differential, testing::Values(1, 2, 3, 4, 5));

TEST(FeedGenerator, SameSeedGivesSameBytes) {
  const auto feed = [](std::uint64_t seed) {
    Buffer out;
    gen::FeedGenerator({.seed = seed, .messages = 5'000}).run(out);
    return out;
  };
  EXPECT_EQ(feed(9), feed(9));
  EXPECT_NE(feed(9), feed(10));
}

}  // namespace
}  // namespace ttt
