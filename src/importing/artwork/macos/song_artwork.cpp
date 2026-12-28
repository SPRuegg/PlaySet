#include "importing/artwork/song_artwork.hpp"

#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>

#include <algorithm>
#include <fstream>
#include <memory>
#include <span>
#include <string>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

namespace playset {
namespace {

template <class T> struct CFDeleter {
  void operator()(T value) const noexcept { CFRelease(value); }
};
template <class T> using CFPointer = std::unique_ptr<std::remove_pointer_t<T>, CFDeleter<T>>;

std::string lowercase(std::string name) {
  std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) {
    return static_cast<char>(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
  });
  return name;
}

std::vector<std::filesystem::path> artwork_files(const std::filesystem::path &folder) {
  std::vector<std::filesystem::path> jpg, png;
  std::error_code error;
  std::filesystem::directory_iterator entry(folder, error), end;
  if (error) return {};
  for (; entry != end; entry.increment(error)) {
    if (error) return {};
    std::error_code status_error;
    if (!std::filesystem::is_regular_file(entry->symlink_status(status_error)) || status_error) continue;
    const auto name = lowercase(entry->path().filename().string());
    if (name == "album.jpg") jpg.push_back(entry->path());
    else if (name == "album.png") png.push_back(entry->path());
  }
  if (error) return {};
  std::sort(jpg.begin(), jpg.end());
  std::sort(png.begin(), png.end());
  jpg.insert(jpg.end(), png.begin(), png.end());
  return jpg;
}

std::vector<std::uint8_t> read_artwork(const std::filesystem::path &file) {
  std::error_code error;
  const auto size = std::filesystem::file_size(file, error);
  if (error || size == 0 || size > maximum_artwork_file_bytes) return {};
  std::ifstream input(file, std::ios::binary);
  if (!input) return {};
  std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size) + 1);
  input.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  if (input.bad() || !input.eof() || input.gcount() != static_cast<std::streamsize>(size)) return {};
  bytes.resize(static_cast<std::size_t>(size));
  return bytes;
}

std::int64_t pixel_dimension(CFDictionaryRef properties, CFStringRef key) {
  const auto value = CFDictionaryGetValue(properties, key);
  std::int64_t dimension = 0;
  if (!value || CFGetTypeID(value) != CFNumberGetTypeID() ||
      !CFNumberGetValue(static_cast<CFNumberRef>(value), kCFNumberSInt64Type, &dimension)) return 0;
  return dimension;
}

std::optional<SongArtwork> decode_artwork(std::span<const std::uint8_t> bytes, const std::string &extension) {
  if (bytes.empty()) return std::nullopt;
  const CFPointer<CFDataRef> data(CFDataCreate(kCFAllocatorDefault, bytes.data(), static_cast<CFIndex>(bytes.size())));
  if (!data) return std::nullopt;
  const CFPointer<CGImageSourceRef> source(CGImageSourceCreateWithData(data.get(), nullptr));
  if (!source || CGImageSourceGetCount(source.get()) != 1 ||
      CGImageSourceGetStatus(source.get()) != kCGImageStatusComplete) return std::nullopt;
  const auto type = CGImageSourceGetType(source.get());
  const auto expected_type = extension == ".jpg" ? CFSTR("public.jpeg") : CFSTR("public.png");
  if (!type || !CFEqual(type, expected_type)) return std::nullopt;
  const CFPointer<CFDictionaryRef> properties(CGImageSourceCopyPropertiesAtIndex(source.get(), 0, nullptr));
  if (!properties) return std::nullopt;
  const auto width = pixel_dimension(properties.get(), kCGImagePropertyPixelWidth);
  const auto height = pixel_dimension(properties.get(), kCGImagePropertyPixelHeight);
  if (width <= 0 || height <= 0 || static_cast<std::uint64_t>(width) > maximum_artwork_source_pixels /
      static_cast<std::uint64_t>(height)) return std::nullopt;
  const auto pixels = static_cast<std::int32_t>(maximum_artwork_pixels);
  const CFPointer<CFNumberRef> size(CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &pixels));
  if (!size) return std::nullopt;
  const void *keys[]{kCGImageSourceCreateThumbnailFromImageAlways,
      kCGImageSourceCreateThumbnailWithTransform, kCGImageSourceThumbnailMaxPixelSize,
      kCGImageSourceShouldCache};
  const void *values[]{kCFBooleanTrue, kCFBooleanTrue, size.get(), kCFBooleanFalse};
  const CFPointer<CFDictionaryRef> options(CFDictionaryCreate(kCFAllocatorDefault, keys, values, 4,
      &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
  if (!options) return std::nullopt;
  const CFPointer<CGImageRef> image(CGImageSourceCreateThumbnailAtIndex(source.get(), 0, options.get()));
  if (!image || CGImageSourceGetStatusAtIndex(source.get(), 0) != kCGImageStatusComplete) return std::nullopt;
  const auto result_width = CGImageGetWidth(image.get());
  const auto result_height = CGImageGetHeight(image.get());
  if (!result_width || !result_height || result_width > maximum_artwork_pixels ||
      result_height > maximum_artwork_pixels) return std::nullopt;
  const CFPointer<CFMutableDataRef> encoded(CFDataCreateMutable(kCFAllocatorDefault, 0));
  if (!encoded) return std::nullopt;
  const CFPointer<CGImageDestinationRef> destination(
      CGImageDestinationCreateWithData(encoded.get(), CFSTR("public.png"), 1, nullptr));
  if (!destination) return std::nullopt;
  CGImageDestinationAddImage(destination.get(), image.get(), nullptr);
  if (!CGImageDestinationFinalize(destination.get())) return std::nullopt;
  const auto length = CFDataGetLength(encoded.get());
  if (length <= 0 || static_cast<std::size_t>(length) > maximum_artwork_png_bytes) return std::nullopt;
  const auto *begin = CFDataGetBytePtr(encoded.get());
  return SongArtwork{{begin, begin + length}, static_cast<std::uint32_t>(result_width),
      static_cast<std::uint32_t>(result_height)};
}

} // namespace

std::optional<SongArtwork> load_song_artwork(const std::filesystem::path &folder) {
  for (const auto &file : artwork_files(folder)) {
    const auto bytes = read_artwork(file);
    if (auto artwork = decode_artwork(bytes, lowercase(file.extension().string()))) return artwork;
  }
  return std::nullopt;
}

} // namespace playset
