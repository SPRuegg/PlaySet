#include "ableton_document.hpp"

#include <libxml/parser.h>
#include <zlib.h>

#include <algorithm>
#include <array>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace playset::detail {
namespace {

std::string read_file(const std::filesystem::path &file) {
  auto extension = file.extension().string();
  std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) {
    return static_cast<char>(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
  });
  if (extension != ".als" || file.native().find('\0') != std::string::npos ||
      !std::filesystem::is_regular_file(file))
    throw std::invalid_argument("Choose an existing .als file.");
  if (std::filesystem::file_size(file) > maximum_ableton_file_bytes)
    throw std::invalid_argument("Ableton file exceeds the 16 MiB size limit.");
  std::ifstream input(file, std::ios::binary);
  if (!input) throw std::runtime_error("Could not open the Ableton file.");
  std::string bytes;
  std::array<char, 16384> buffer{};
  while (input) {
    input.read(buffer.data(), buffer.size());
    const auto count = static_cast<std::size_t>(input.gcount());
    if (count > maximum_ableton_file_bytes - bytes.size())
      throw std::invalid_argument("Ableton file exceeds the 16 MiB size limit.");
    bytes.append(buffer.data(), count);
  }
  if (input.bad() || !input.eof()) throw std::runtime_error("Could not read the complete Ableton file.");
  return bytes;
}

class GzipDecoder {
public:
  explicit GzipDecoder(std::string_view bytes) {
    if (inflateInit2(&stream_, 16 + MAX_WBITS) != Z_OK)
      throw std::runtime_error("Could not initialize Ableton decompression.");
    stream_.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(bytes.data()));
    stream_.avail_in = static_cast<uInt>(bytes.size());
  }
  ~GzipDecoder() { inflateEnd(&stream_); }
  GzipDecoder(const GzipDecoder &) = delete;
  GzipDecoder &operator=(const GzipDecoder &) = delete;

  std::string decode() {
    std::string xml;
    std::array<char, 16384> buffer{};
    int result;
    do {
      stream_.next_out = reinterpret_cast<Bytef *>(buffer.data());
      stream_.avail_out = static_cast<uInt>(buffer.size());
      result = inflate(&stream_, Z_NO_FLUSH);
      if (result != Z_OK && result != Z_STREAM_END)
        throw std::invalid_argument("Invalid or incomplete Ableton gzip data.");
      const auto count = buffer.size() - stream_.avail_out;
      if (count > maximum_ableton_xml_bytes - xml.size())
        throw std::invalid_argument("Ableton XML exceeds the 64 MiB size limit.");
      xml.append(buffer.data(), count);
    } while (result != Z_STREAM_END);
    if (stream_.avail_in != 0)
      throw std::invalid_argument("Unexpected data after the Ableton gzip document.");
    return xml;
  }

private:
  z_stream stream_{};
};

bool named(const xmlNode *node, const char *name) {
  return node && node->type == XML_ELEMENT_NODE && !node->ns &&
      xmlStrEqual(node->name, reinterpret_cast<const xmlChar *>(name));
}

void validate_depth(const xmlNode *node, std::size_t depth) {
  for (; node; node = node->next) {
    if (depth > maximum_ableton_xml_depth)
      throw std::invalid_argument("Ableton XML exceeds the nesting limit.");
    if (node->type == XML_ENTITY_REF_NODE)
      throw std::invalid_argument("Ableton XML cannot contain entity references.");
    if (node->children) validate_depth(node->children, depth + 1);
  }
}

} // namespace

void XmlDocumentDeleter::operator()(xmlDoc *document) const noexcept { xmlFreeDoc(document); }

const xmlNode &ableton_live_set(const AbletonDocument &document) {
  const auto *root = document ? xmlDocGetRootElement(document.get()) : nullptr;
  if (!named(root, "Ableton")) throw std::invalid_argument("Ableton XML requires an Ableton root.");
  const xmlNode *live_set = nullptr;
  for (const auto *node = root->children; node; node = node->next) {
    if (!named(node, "LiveSet")) continue;
    if (live_set) throw std::invalid_argument("Ableton XML contains multiple Live Sets.");
    live_set = node;
  }
  if (live_set)
    for (const auto *node = live_set->children; node; node = node->next)
      if (node->type == XML_ELEMENT_NODE) return *live_set;
  throw std::invalid_argument("Ableton XML requires a nonempty LiveSet.");
}

AbletonDocument read_ableton_document(const std::filesystem::path &file) {
  auto xml = read_file(file);
  if (xml.size() >= 2 && static_cast<unsigned char>(xml[0]) == 0x1f &&
      static_cast<unsigned char>(xml[1]) == 0x8b)
    xml = GzipDecoder(xml).decode();
  if (xml.empty()) throw std::invalid_argument("The Ableton document is empty.");
  if (xml.find('\0') != std::string::npos)
    throw std::invalid_argument("Ableton XML must be UTF-8 without null bytes.");
  // DTDs are unnecessary for Live Sets; reject them before parsing can resolve anything.
  if (xml.find("<!DOCTYPE") != std::string::npos || xml.find("<!ENTITY") != std::string::npos)
    throw std::invalid_argument("Ableton XML cannot contain DTDs or entity declarations.");
  AbletonDocument document(xmlReadMemory(xml.data(), static_cast<int>(xml.size()), nullptr, "UTF-8",
      XML_PARSE_NONET | XML_PARSE_NOERROR | XML_PARSE_NOWARNING));
  if (!document || document->intSubset || document->extSubset)
    throw std::invalid_argument("Invalid or unsupported Ableton XML.");
  validate_depth(xmlDocGetRootElement(document.get()), 1);
  (void)ableton_live_set(document);
  return document;
}

} // namespace playset::detail
