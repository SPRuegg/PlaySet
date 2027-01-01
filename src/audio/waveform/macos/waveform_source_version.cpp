#include "waveform_source_version.hpp"

#include <cerrno>
#include <stdexcept>
#include <system_error>

namespace playset::detail {

WaveformSourceVersion::WaveformSourceVersion(const std::filesystem::path &path)
    : path_(path) {
  if (::stat(path_.c_str(), &attributes_) != 0)
    throw std::system_error(errno, std::generic_category(),
                            "Could not inspect waveform source: " + path_.string());
  if (!S_ISREG(attributes_.st_mode))
    throw std::runtime_error("Waveform source must be a regular file: " + path_.string());
}

void WaveformSourceVersion::verify_unchanged() const {
  struct stat current{};
  if (::stat(path_.c_str(), &current) != 0 || !S_ISREG(current.st_mode) ||
      attributes_.st_dev != current.st_dev || attributes_.st_ino != current.st_ino ||
      attributes_.st_size != current.st_size ||
      attributes_.st_mtimespec.tv_sec != current.st_mtimespec.tv_sec ||
      attributes_.st_mtimespec.tv_nsec != current.st_mtimespec.tv_nsec ||
      attributes_.st_ctimespec.tv_sec != current.st_ctimespec.tv_sec ||
      attributes_.st_ctimespec.tv_nsec != current.st_ctimespec.tv_nsec)
    throw std::runtime_error("Source audio changed during waveform generation: " + path_.string());
}

} // namespace playset::detail
