#include "song_file.hpp"

#include "macos/atomic_song_file.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <stdexcept>
#include <string>

namespace playset {
namespace {
void validate_file_path(const std::filesystem::path &file) {
  auto extension = file.extension().string();
  std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) {
    return static_cast<char>(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
  });
  if (extension != ".plsong" || file.native().find('\0') != std::filesystem::path::string_type::npos)
    throw std::invalid_argument("Choose a .plsong file without null characters.");
}
}

void save_song_configuration(const std::filesystem::path &file, const SongConfiguration &song) {
  const auto text = serialize_song_configuration(song);
  validate_file_path(file);
  detail::write_song_file_atomically(file, text);
}

SongConfiguration read_song_configuration(const std::filesystem::path &file) {
  validate_file_path(file);
  if (!std::filesystem::is_regular_file(file))
    throw std::invalid_argument("The song configuration must be an existing regular file.");
  const auto size = std::filesystem::file_size(file);
  if (size > maximum_song_configuration_bytes)
    throw std::invalid_argument("Song configuration exceeds the 1 MiB size limit.");
  std::ifstream input(file, std::ios::binary);
  if (!input) throw std::runtime_error("Could not open the song configuration file.");
  std::string text;
  text.reserve(static_cast<std::size_t>(size));
  std::array<char, 4096> buffer{};
  while (input) {
    input.read(buffer.data(), buffer.size());
    const auto count = static_cast<std::size_t>(input.gcount());
    if (count > maximum_song_configuration_bytes - text.size())
      throw std::invalid_argument("Song configuration exceeds the 1 MiB size limit.");
    text.append(buffer.data(), count);
  }
  if (input.bad() || !input.eof()) throw std::runtime_error("Could not read the complete song configuration file.");
  return parse_song_configuration(text);
}

} // namespace playset
