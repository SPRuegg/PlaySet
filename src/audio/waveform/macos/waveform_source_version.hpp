#pragma once

#include <filesystem>
#include <sys/stat.h>

namespace playset::detail {

class WaveformSourceVersion {
public:
  explicit WaveformSourceVersion(const std::filesystem::path &path);
  void verify_unchanged() const;

private:
  std::filesystem::path path_;
  struct stat attributes_{};
};

} // namespace playset::detail
