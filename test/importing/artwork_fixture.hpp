#pragma once

#include "songs/artwork/song_artwork.hpp"

#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <type_traits>

namespace playset::test {

template <class T> struct ArtworkCFDeleter {
  void operator()(T value) const noexcept { CFRelease(value); }
};
template <class T> using ArtworkCFPointer = std::unique_ptr<std::remove_pointer_t<T>, ArtworkCFDeleter<T>>;

inline void write_artwork(const std::filesystem::path &file, std::size_t width, std::size_t height,
                          CFStringRef format = CFSTR("public.png"), int orientation = 1) {
  const ArtworkCFPointer<CGColorSpaceRef> color(CGColorSpaceCreateDeviceRGB());
  if (!color) throw std::runtime_error("Could not create fixture color space");
  const ArtworkCFPointer<CGContextRef> context(CGBitmapContextCreate(nullptr, width, height, 8, 0,
      color.get(), kCGImageAlphaPremultipliedLast));
  if (!context) throw std::runtime_error("Could not create fixture bitmap");
  CGContextSetRGBFillColor(context.get(), 0.75, 0.25, 0.5, 1);
  CGContextFillRect(context.get(), CGRectMake(0, 0, width, height));
  const ArtworkCFPointer<CGImageRef> image(CGBitmapContextCreateImage(context.get()));
  const auto path = file.string();
  const ArtworkCFPointer<CFURLRef> url(CFURLCreateFromFileSystemRepresentation(kCFAllocatorDefault,
      reinterpret_cast<const UInt8 *>(path.data()), path.size(), false));
  if (!url || !image) throw std::runtime_error("Could not prepare fixture image");
  const ArtworkCFPointer<CGImageDestinationRef> destination(CGImageDestinationCreateWithURL(url.get(), format, 1, nullptr));
  if (!destination) throw std::runtime_error("Could not create fixture image file");
  const ArtworkCFPointer<CFNumberRef> number(CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &orientation));
  if (!number) throw std::runtime_error("Could not create fixture orientation");
  const void *keys[]{kCGImagePropertyOrientation};
  const void *values[]{number.get()};
  const ArtworkCFPointer<CFDictionaryRef> properties(CFDictionaryCreate(kCFAllocatorDefault, keys, values, 1,
      &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
  if (!properties) throw std::runtime_error("Could not create fixture metadata");
  CGImageDestinationAddImage(destination.get(), image.get(), properties.get());
  if (!CGImageDestinationFinalize(destination.get())) throw std::runtime_error("Could not encode fixture image");
}

inline SongArtwork make_song_artwork(const std::filesystem::path &file, std::uint32_t width, std::uint32_t height) {
  write_artwork(file, width, height);
  std::ifstream input(file, std::ios::binary);
  if (!input) throw std::runtime_error("Could not read fixture image");
  return {{std::istreambuf_iterator<char>(input), {}}, width, height};
}

} // namespace playset::test
