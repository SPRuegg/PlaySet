#pragma once

#include <libxml/tree.h>

#include <cstddef>
#include <filesystem>
#include <memory>

namespace playset::detail {

inline constexpr std::size_t maximum_ableton_file_bytes = 16 * 1024 * 1024;
inline constexpr std::size_t maximum_ableton_xml_bytes = 64 * 1024 * 1024;
inline constexpr std::size_t maximum_ableton_xml_depth = 128;

struct XmlDocumentDeleter {
  void operator()(xmlDoc *document) const noexcept;
};

using AbletonDocument = std::unique_ptr<xmlDoc, XmlDocumentDeleter>;

[[nodiscard]] AbletonDocument read_ableton_document(const std::filesystem::path &file);
[[nodiscard]] const xmlNode &ableton_live_set(const AbletonDocument &document);

} // namespace playset::detail
