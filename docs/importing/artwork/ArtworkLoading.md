# ArtworkLoading

`load_song_artwork()` looks for a cover image directly inside a song folder and returns an owned PNG thumbnail when one can be read. Missing or unusable artwork returns no value, so the song can still be imported.

## Loading artwork

Declared in `src/importing/artwork/song_artwork.hpp`:

```cpp
auto artwork = playset::load_song_artwork(project_folder);
```

The result is `std::optional<SongArtwork>`. You can check whether it contains an image before using its bytes or dimensions:

```cpp
if (artwork) {
  const auto width = artwork->width;
  const auto height = artwork->height;
}
```

## Finding an image

The loader accepts `Album.jpg` and `Album.png`, ignoring letter case. It considers regular files directly in the selected folder; it does not scan subfolders or follow symlink entries.

A usable JPG takes priority. If it cannot be read or decoded, the loader tries PNG instead. If a case-sensitive filesystem contains multiple matching names, each format's candidates are tried in sorted path order.

The file's contents must match its extension. Renaming a PNG to `Album.jpg` does not turn it into a JPEG. Empty files, unsupported or animated images, truncated images, and images that cannot be decoded are skipped. A missing or unreadable folder also returns no artwork.

## Preparing the thumbnail

The macOS implementation uses ImageIO to decode JPEG and PNG sources. It applies image orientation and preserves the aspect ratio, limiting the longest side to 256 pixels. Smaller images are not enlarged. The thumbnail is encoded as PNG regardless of the original format.

For example, a 1024 × 512 source becomes a 256 × 128 PNG. A 40 × 80 source keeps its original dimensions unless its orientation rotates them.

| Limit | Maximum |
| --- | --- |
| Source file size | 8 MiB |
| Source pixel count | 67,108,864 |
| Thumbnail width or height | 256 pixels |
| Encoded thumbnail size | 512 KiB |

The source file and dimensions are checked before creating the thumbnail. Reading is bounded, and a file that changes length during the read is skipped. The returned PNG bytes are independent of the source file and contain the prepared image rather than its original metadata.

## Ownership and failures

The loader releases its decoder, image, and file resources after preparing the result. It does not change or write the source image. Normal filesystem and decoding failures leave you without artwork rather than throwing an import error; allocation failures are not converted into missing artwork.

File reading and image processing are blocking operations. Call the loader while importing, not from the audio callback.
