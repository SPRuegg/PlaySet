#include "artwork_fixture.hpp"
#include "fixture_support.hpp"
#include "importing/artwork/song_artwork.hpp"

#include <zlib.h>
#include <unistd.h>

#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using namespace playset;
using playset::test::TempFolder;
using playset::test::write_artwork;
using playset::test::ArtworkCFPointer;
namespace fs = std::filesystem;

void require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}

void check_png(const SongArtwork &artwork, std::uint32_t width, std::uint32_t height) {
  require(artwork.width == width && artwork.height == height, "Thumbnail dimensions changed");
  require(!artwork.png.empty() && artwork.png.size() <= maximum_artwork_png_bytes, "Invalid thumbnail byte count");
  const ArtworkCFPointer<CFDataRef> data(CFDataCreate(kCFAllocatorDefault, artwork.png.data(), artwork.png.size()));
  const ArtworkCFPointer<CGImageSourceRef> source(data ? CGImageSourceCreateWithData(data.get(), nullptr) : nullptr);
  require(source && CFEqual(CGImageSourceGetType(source.get()), CFSTR("public.png")), "Artwork is not encoded PNG");
  const ArtworkCFPointer<CGImageRef> decoded(CGImageSourceCreateImageAtIndex(source.get(), 0, nullptr));
  require(decoded && CGImageGetWidth(decoded.get()) == width && CGImageGetHeight(decoded.get()) == height,
      "Owned PNG bytes do not decode to their declared dimensions");
}

void formats() {
  TempFolder folder;
  const auto png = folder.path / "aLbUm.PnG";
  write_artwork(png, 1024, 512);
  auto artwork = load_song_artwork(folder.path);
  require(artwork.has_value(), "Valid PNG was not loaded");
  check_png(*artwork, 256, 128);
  fs::remove(png);
  check_png(*artwork, 256, 128);
  const auto jpg = folder.path / "ALBUM.JpG";
  write_artwork(jpg, 40, 80, CFSTR("public.jpeg"));
  artwork = load_song_artwork(folder.path);
  require(artwork.has_value(), "Valid JPEG was not loaded");
  check_png(*artwork, 40, 80);
  fs::remove(jpg);
  write_artwork(png, 32, 16);
  artwork = load_song_artwork(folder.path);
  require(artwork.has_value(), "Small PNG was not loaded");
  check_png(*artwork, 32, 16);
  fs::remove(png);
  write_artwork(jpg, 80, 40, CFSTR("public.jpeg"), 6);
  artwork = load_song_artwork(folder.path);
  require(artwork.has_value(), "Rotated JPEG was not loaded");
  check_png(*artwork, 40, 80);
}

void preference() {
  TempFolder folder;
  const auto jpg = folder.path / "Album.jpg";
  write_artwork(folder.path / "Album.png", 64, 32);
  write_artwork(jpg, 40, 80, CFSTR("public.jpeg"));
  auto artwork = load_song_artwork(folder.path);
  require(artwork.has_value(), "Artwork preference returned no image");
  check_png(*artwork, 40, 80);
  std::ofstream(jpg) << "invalid jpeg";
  artwork = load_song_artwork(folder.path);
  require(artwork.has_value(), "Invalid JPEG prevented PNG fallback");
  check_png(*artwork, 64, 32);
  fs::resize_file(jpg, maximum_artwork_file_bytes + 1);
  artwork = load_song_artwork(folder.path);
  require(artwork.has_value(), "Oversized JPEG prevented PNG fallback");
  check_png(*artwork, 64, 32);
}

void failures() {
  TempFolder folder;
  require(!load_song_artwork(folder.path) && !load_song_artwork(folder.path / "Missing"),
      "Missing optional artwork produced a result");
  const auto png = folder.path / "Album.png";
  std::ofstream(png) << "";
  require(!load_song_artwork(folder.path), "Empty artwork was accepted");
  std::ofstream(png) << "not an image";
  require(!load_song_artwork(folder.path), "Invalid artwork was accepted");
  fs::remove(png);
  fs::create_directory(png);
  require(!load_song_artwork(folder.path), "An artwork directory was accepted");
  fs::remove(png);
  write_artwork(folder.path / "Other.png", 32, 16);
  fs::create_symlink(folder.path / "Other.png", png);
  require(!load_song_artwork(folder.path), "A symlink artwork entry was followed");
  fs::remove(png);
  fs::create_directory(folder.path / "Backup");
  write_artwork(folder.path / "Backup/Album.png", 32, 16);
  require(!load_song_artwork(folder.path), "Artwork discovery scanned a backup folder");
  write_artwork(folder.path / "Album.jpg", 32, 16);
  require(!load_song_artwork(folder.path), "PNG contents with a JPEG filename were accepted");
  fs::remove(folder.path / "Album.jpg");
  write_artwork(png, 32, 16);
  if (geteuid() != 0) {
    fs::permissions(png, fs::perms::none);
    const auto inaccessible = load_song_artwork(folder.path);
    fs::permissions(png, fs::perms::owner_read | fs::perms::owner_write);
    require(!inaccessible, "Unreadable optional artwork was accepted");
  }
  fs::resize_file(png, fs::file_size(png) / 2);
  require(!load_song_artwork(folder.path), "Truncated PNG was accepted");
}

void dimensions() {
  TempFolder folder;
  const auto png = folder.path / "Album.png";
  write_artwork(png, 2, 2);
  std::ifstream input(png, std::ios::binary);
  std::vector<unsigned char> bytes{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
  input.close();
  require(bytes.size() > 33, "PNG fixture is incomplete");
  // Patch IHDR dimensions and its CRC without allocating a huge source bitmap.
  for (const std::size_t offset : {16, 20}) {
    bytes[offset] = 0;
    bytes[offset + 1] = 1;
    bytes[offset + 2] = 0x86;
    bytes[offset + 3] = 0xa0;
  }
  const auto crc = crc32(0, bytes.data() + 12, 17);
  for (unsigned i = 0; i < 4; ++i) bytes[29 + i] = static_cast<unsigned char>(crc >> (24 - i * 8));
  {
    std::ofstream output(png, std::ios::binary);
    output.write(reinterpret_cast<const char *>(bytes.data()), bytes.size());
  }
  require(!load_song_artwork(folder.path), "Excessive source image dimensions were accepted");
}

} // namespace

int main(int argc, char **argv) {
  try {
    if (argc != 2) throw std::invalid_argument("Choose an artwork test case");
    const std::string_view name = argv[1];
    if (name == "formats") formats();
    else if (name == "preference") preference();
    else if (name == "failures") failures();
    else if (name == "dimensions") dimensions();
    else throw std::invalid_argument("Unknown artwork test case");
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
