# AbletonDocument

`AbletonDocument` holds the XML read from one `.als` file. You can use it to inspect the Live Set without opening any audio files or changing playback.

## Reading a document

Declared in `src/importing/ableton/ableton_document.hpp`:

```cpp
auto document = playset::detail::read_ableton_document("/Music/Song/Song.als");
const auto &live_set = playset::detail::ableton_live_set(document);
```

You can supply a gzip-compressed Live Set or an uncompressed UTF-8 XML document. The `.als` extension is checked without case sensitivity. The reader expects an `Ableton` root containing one nonempty `LiveSet` element.

The document owns its parsed XML. You can move it, but you cannot copy it. Keep it alive while using the Live Set reference or any nodes inside it. When the document is destroyed, its XML is released automatically.

These helpers belong to the importer's internal implementation. They use libxml2 for XML parsing and zlib for gzip decompression; callers outside the importer should not need to navigate XML themselves.

## What gets checked

Before you receive a document, the reader checks its structure and applies these limits:

| Limit | Maximum |
| --- | --- |
| Source file size | 16 MiB |
| Decompressed XML size | 64 MiB |
| XML nesting | 128 levels, including the root |

Malformed XML, incomplete or corrupt gzip data, and extra bytes after a compressed document are rejected. DTDs and custom entity declarations are rejected, and the parser does not load external resources. Ordinary escaped characters such as `&amp;` still work.

If reading fails, you receive an exception and no document. Opening a document only checks this structural layer: it does not yet establish whether its clips, stem references, tempo, or time signatures can be imported.

See the [XML compatibility checks](AbletonCompatibility.md) for the sampled Live 8–12 layouts, generated audio, and the limits of that coverage.
