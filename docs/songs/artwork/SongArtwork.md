# SongArtwork

`SongArtwork` owns a song's cover image as PNG data. Keeping the bytes with the song means you can still use its artwork after the original image file moves or disappears.

## Definition

Declared in `src/songs/artwork/song_artwork.hpp`:

```cpp
struct SongArtwork {
  std::vector<std::uint8_t> png;
  std::uint32_t width;
  std::uint32_t height;
};
```

| Field | What it holds |
| --- | --- |
| `png` | The complete encoded PNG image, owned by this value. |
| `width` | The encoded image's width in pixels. |
| `height` | The encoded image's height in pixels. |

These are encoded image bytes, not a path or a full-resolution bitmap. You can copy the value to keep another independent copy, or move it to transfer ownership of the bytes.

The importer stores artwork as an optional value. No value means no usable cover image was found; it does not mean the song itself is invalid.

`SongArtwork` does not validate values you construct directly. [ArtworkLoading](../../importing/artwork/ArtworkLoading.md) supplies a decoded, resized, and re-encoded image with dimensions matching the stored bytes.

## Validating a supplied image

Call `validate_song_artwork(artwork)` when you need to check a value you constructed yourself. It returns normally for a valid image and throws `std::invalid_argument` for invalid image data. It does not resize, re-encode, or replace the bytes you supplied.

The PNG must contain one complete image with matching `width` and `height`, each between 1 and 256 pixels. Encoded data is limited to 512 KiB. Validation checks PNG chunk checksums and decodes the image; truncated data, animation, mismatched dimensions, and extra bytes after the image are rejected. An allocation failure is reported as an ordinary runtime failure.

The importer and saved configurations share `maximum_artwork_png_bytes` and `maximum_artwork_pixels`, declared alongside this struct. Imported covers are already resized and normalized before they reach this representation.

You can optionally embed this value in [SongConfiguration](../configuration/SongConfiguration.md#optional-artwork). Its PNG data is stored as Base64 in the JSON, so reading the configuration does not need the original cover file. A configuration without artwork remains valid.
