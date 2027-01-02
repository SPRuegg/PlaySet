#include "songs/artwork/song_artwork.hpp"

#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>
#include <zlib.h>

#include <algorithm>
#include <array>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <type_traits>

namespace playset {
namespace {
template <class T> struct CFDeleter {
  void operator()(T value) const noexcept { CFRelease(value); }
};
template <class T> using CFPointer = std::unique_ptr<std::remove_pointer_t<T>, CFDeleter<T>>;

[[noreturn]] void invalid() {
  throw std::invalid_argument("Embedded artwork must be a complete, valid single PNG with matching dimensions up to 256 pixels.");
}

std::uint32_t number(const std::uint8_t *bytes) {
  return (std::uint32_t(bytes[0]) << 24) | (std::uint32_t(bytes[1]) << 16) |
      (std::uint32_t(bytes[2]) << 8) | bytes[3];
}

void validate_pixels(const SongArtwork &artwork, const std::vector<std::uint8_t> &compressed) {
  const auto depth = artwork.png[24], color = artwork.png[25], interlace = artwork.png[28];
  const unsigned channels = color == 0 || color == 3 ? 1 : color == 2 ? 3 : color == 4 ? 2 : color == 6 ? 4 : 0;
  const bool shallow = depth == 1 || depth == 2 || depth == 4;
  if (!channels || (depth != 8 && depth != 16 && !shallow) ||
      (shallow && color != 0 && color != 3) || (color == 3 && depth == 16) ||
      artwork.png[26] != 0 || artwork.png[27] != 0 || interlace > 1) invalid();
  struct Pass { unsigned x, y, dx, dy; };
  constexpr std::array<Pass, 7> passes{{{0, 0, 8, 8}, {4, 0, 8, 8}, {0, 4, 4, 8},
      {2, 0, 4, 4}, {0, 2, 2, 4}, {1, 0, 2, 2}, {0, 1, 1, 2}}};
  std::vector<std::size_t> row_sizes;
  for (unsigned i = 0; i < (interlace ? 7U : 1U); ++i) {
    const auto pass = interlace ? passes[i] : Pass{0, 0, 1, 1};
    if (artwork.width <= pass.x || artwork.height <= pass.y) continue;
    const auto width = (artwork.width - pass.x + pass.dx - 1) / pass.dx;
    const auto height = (artwork.height - pass.y + pass.dy - 1) / pass.dy;
    row_sizes.insert(row_sizes.end(), height, 1 + (width * channels * depth + 7) / 8);
  }
  std::size_t expected = 0;
  for (const auto size : row_sizes) expected += size;
  std::vector<std::uint8_t> decoded(expected);
  uLongf decoded_size = decoded.size();
  uLong source_size = compressed.size();
  if (uncompress2(decoded.data(), &decoded_size, compressed.data(), &source_size) != Z_OK ||
      decoded_size != expected || source_size != compressed.size()) invalid();
  std::size_t offset = 0;
  for (const auto size : row_sizes) {
    if (decoded[offset] > 4) invalid();
    offset += size;
  }
}

void validate_chunks(const SongArtwork &artwork) {
  const auto &bytes = artwork.png;
  constexpr std::array<std::uint8_t, 8> signature{137, 80, 78, 71, 13, 10, 26, 10};
  if (bytes.size() < 33 || !std::equal(signature.begin(), signature.end(), bytes.begin()) ||
      number(bytes.data() + 8) != 13 || std::string_view(reinterpret_cast<const char *>(bytes.data() + 12), 4) != "IHDR" ||
      number(bytes.data() + 16) != artwork.width || number(bytes.data() + 20) != artwork.height) invalid();
  bool data = false, data_ended = false, palette = false;
  std::vector<std::uint8_t> compressed;
  for (std::size_t offset = 8; offset < bytes.size();) {
    if (bytes.size() - offset < 12) invalid();
    const auto length = number(bytes.data() + offset);
    if (length > bytes.size() - offset - 12) invalid();
    const auto *type_bytes = bytes.data() + offset + 4;
    const std::string_view type(reinterpret_cast<const char *>(type_bytes), 4);
    if (!std::all_of(type.begin(), type.end(), [](char c) {
          return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        }) || (type_bytes[2] & 32) != 0) invalid();
    const auto checksum = crc32(0, type_bytes, length + 4);
    if (checksum != number(bytes.data() + offset + 8 + length)) invalid();
    if ((type == "IHDR" && offset != 8) || type == "acTL" || type == "fcTL" || type == "fdAT") invalid();
    if ((type_bytes[0] & 32) == 0 && type != "IHDR" && type != "PLTE" && type != "IDAT" && type != "IEND") invalid();
    if (type == "PLTE") {
      if (palette || data || length == 0 || length > 768 || length % 3) invalid();
      palette = true;
    }
    if (type == "IDAT") {
      if (data_ended) invalid();
      compressed.insert(compressed.end(), type_bytes + 4, type_bytes + 4 + length);
      data = true;
    } else if (data) data_ended = true;
    offset += length + 12;
    if (type == "IEND") {
      if (length != 0 || !data || offset != bytes.size()) invalid();
      if (bytes[25] == 3 && !palette) invalid();
      validate_pixels(artwork, compressed);
      return;
    }
  }
  invalid();
}
}

void validate_song_artwork(const SongArtwork &artwork) {
  if (artwork.png.empty() || artwork.png.size() > maximum_artwork_png_bytes ||
      artwork.width == 0 || artwork.height == 0 || artwork.width > maximum_artwork_pixels ||
      artwork.height > maximum_artwork_pixels) invalid();
  validate_chunks(artwork);
  const CFPointer<CFDataRef> bytes(CFDataCreate(kCFAllocatorDefault, artwork.png.data(), artwork.png.size()));
  if (!bytes) throw std::runtime_error("Could not allocate artwork validation data.");
  const CFPointer<CGImageSourceRef> source(CGImageSourceCreateWithData(bytes.get(), nullptr));
  if (!source || CGImageSourceGetCount(source.get()) != 1 || !CGImageSourceGetType(source.get()) ||
      !CFEqual(CGImageSourceGetType(source.get()), CFSTR("public.png")) ||
      CGImageSourceGetStatus(source.get()) != kCGImageStatusComplete) invalid();
  const void *keys[]{kCGImageSourceShouldCacheImmediately};
  const void *values[]{kCFBooleanTrue};
  const CFPointer<CFDictionaryRef> options(CFDictionaryCreate(kCFAllocatorDefault, keys, values, 1,
      &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
  if (!options) throw std::runtime_error("Could not allocate artwork decoding options.");
  const CFPointer<CGImageRef> image(CGImageSourceCreateImageAtIndex(source.get(), 0, options.get()));
  if (!image || CGImageGetWidth(image.get()) != artwork.width || CGImageGetHeight(image.get()) != artwork.height ||
      CGImageSourceGetStatusAtIndex(source.get(), 0) != kCGImageStatusComplete) invalid();
}

} // namespace playset
