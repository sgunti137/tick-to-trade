#pragma once

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstddef>
#include <span>
#include <string>
#include <system_error>
#include <utility>

namespace ttt::io {

// Read-only memory mapping of a whole file. A trading day is larger than most machines' RAM once
// decompressed, so the kernel pages it in and evicts it as the replay moves forward.
class MappedFile {
 public:
  explicit MappedFile(const std::string& path) {
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) fail("open " + path);
    struct stat info {};
    if (::fstat(fd, &info) != 0) {
      const int error = errno;
      ::close(fd);
      errno = error;
      fail("stat " + path);
    }
    size_ = static_cast<std::size_t>(info.st_size);
    if (size_ > 0) {  // mmap rejects empty mappings
      void* const address = ::mmap(nullptr, size_, PROT_READ, MAP_PRIVATE, fd, 0);
      const int error = errno;
      ::close(fd);  // the mapping keeps the file open
      if (address == MAP_FAILED) {
        errno = error;
        fail("mmap " + path);
      }
      data_ = static_cast<const std::byte*>(address);
      ::madvise(address, size_, MADV_SEQUENTIAL);  // a hint, so failure does not matter
    } else {
      ::close(fd);
    }
  }

  MappedFile(MappedFile&& other) noexcept
      : data_(std::exchange(other.data_, nullptr)), size_(std::exchange(other.size_, 0)) {}
  MappedFile& operator=(MappedFile&& other) noexcept {
    std::swap(data_, other.data_);
    std::swap(size_, other.size_);
    return *this;
  }
  MappedFile(const MappedFile&) = delete;
  MappedFile& operator=(const MappedFile&) = delete;

  ~MappedFile() {
    if (data_ != nullptr) ::munmap(const_cast<std::byte*>(data_), size_);
  }

  [[nodiscard]] std::span<const std::byte> bytes() const noexcept { return {data_, size_}; }

 private:
  [[noreturn]] static void fail(const std::string& what) {
    throw std::system_error(errno, std::generic_category(), what);
  }

  const std::byte* data_ = nullptr;
  std::size_t size_ = 0;
};

}  // namespace ttt::io
