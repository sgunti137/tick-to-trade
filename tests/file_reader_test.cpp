#include "ttt/itch/file_reader.hpp"

#include <gtest/gtest.h>

#include <cstdio>
#include <fstream>
#include <string>
#include <system_error>

#include "support.hpp"
#include "ttt/io/mapped_file.hpp"

namespace ttt::itch {
namespace {

Buffer two_messages() {
  Buffer out;
  append(out, SystemEvent{{}, 'O'});
  append(out, OrderDelete{{}, 1});
  return out;
}

int count(FileReader& reader) {
  int n = 0;
  while (reader.next()) ++n;
  return n;
}

TEST(FileReader, StopsAtTheEndMarker) {
  Buffer file = two_messages();
  append_end_marker(file);
  file.push_back(std::byte{'x'});  // anything after the marker is not part of the session
  FileReader reader(file);
  EXPECT_EQ(reader.next()->size(), SystemEvent::kLength);
  EXPECT_EQ(reader.next()->size(), OrderDelete::kLength);
  EXPECT_FALSE(reader.next());
  EXPECT_FALSE(reader.next());
  EXPECT_EQ(reader.end(), FileEnd::end_marker);
}

TEST(FileReader, IsCompleteOnlyAfterAnExplicitEnd) {
  const auto complete = [](const Buffer& file) {
    FileReader reader(file);
    while (reader.next()) {
    }
    return reader.complete();
  };
  Buffer file = two_messages();
  EXPECT_FALSE(complete({}));
  EXPECT_FALSE(complete(file));
  append(file, SystemEvent{{}, 'C'});
  EXPECT_TRUE(complete(file));  // how Nasdaq's 28 November 2025 file ends
  file.push_back(std::byte{0});
  EXPECT_FALSE(complete(file));
  file.push_back(std::byte{0});
  EXPECT_TRUE(complete(file));
}

TEST(FileReader, ReportsHowAnIncompleteFileEnds) {
  const Buffer file = two_messages();
  const std::size_t first = 2 + SystemEvent::kLength;
  for (std::size_t size = 0; size <= file.size(); ++size) {
    const Buffer cut(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(size));
    FileReader reader(cut);
    const int expected = size == file.size() ? 2 : size >= first ? 1 : 0;
    EXPECT_EQ(count(reader), expected);
    const bool between = size == 0 || size == first || size == file.size();
    EXPECT_EQ(reader.end(), between ? FileEnd::no_marker : FileEnd::truncated) << size;
  }
}

TEST(MappedFile, MapsContentsAndReportsErrors) {
  const std::string path = testing::TempDir() + "ttt_mapped_file";
  std::ofstream(path, std::ios::binary) << "abc";
  {
    io::MappedFile first(path);
    const io::MappedFile file(std::move(first));
    ASSERT_EQ(file.bytes().size(), 3U);
    EXPECT_EQ(file.bytes()[2], std::byte{'c'});
  }
  std::ofstream(path, std::ios::binary | std::ios::trunc).close();
  EXPECT_TRUE(io::MappedFile(path).bytes().empty());
  std::remove(path.c_str());
  EXPECT_THROW(io::MappedFile{path}, std::system_error);
}

}  // namespace
}  // namespace ttt::itch
