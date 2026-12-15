# SongArtwork

`SongArtwork` owns a song's cover image as PNG data. Keeping the bytes with the song means you can still use its artwork after the original image file moves or disappears.

## Definition

Declared in `src/songs/song_artwork.hpp`:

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

`SongArtwork` does not validate values you construct directly. [ArtworkLoading](../importing/artwork/ArtworkLoading.md) supplies a decoded, resized, and re-encoded image with dimensions matching the stored bytes.
