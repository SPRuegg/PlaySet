#include "ableton_xml.hpp"

#include <charconv>
#include <cmath>
#include <memory>
#include <stdexcept>
#include <system_error>

namespace playset::detail {

bool xml_named(const xmlNode *node, const char *name) {
  return node && node->type == XML_ELEMENT_NODE && !node->ns &&
      xmlStrEqual(node->name, reinterpret_cast<const xmlChar *>(name));
}

const xmlNode *xml_child(const xmlNode &parent, const char *name) {
  const xmlNode *found = nullptr;
  for (const auto *node = parent.children; node; node = node->next) {
    if (!xml_named(node, name)) continue;
    if (found) throw std::invalid_argument(std::string("Duplicate Ableton field: ") + name);
    found = node;
  }
  return found;
}

const xmlNode &xml_required_child(const xmlNode &parent, const char *name) {
  const auto *node = xml_child(parent, name);
  if (!node) throw std::invalid_argument(std::string("Missing Ableton field: ") + name);
  return *node;
}

std::string xml_attribute(const xmlNode &node, const char *name) {
  auto *value = xmlGetProp(&node, reinterpret_cast<const xmlChar *>(name));
  if (!value) throw std::invalid_argument(std::string("Missing Ableton attribute: ") + name);
  const std::unique_ptr<xmlChar, decltype(xmlFree)> owned(value, xmlFree);
  return reinterpret_cast<const char *>(owned.get());
}

double xml_number(const xmlNode &node, const char *name) {
  const auto value = xml_attribute(node, name);
  double number = 0;
  const auto result = std::from_chars(value.data(), value.data() + value.size(), number);
  if (result.ec != std::errc{} || result.ptr != value.data() + value.size() || !std::isfinite(number))
    throw std::invalid_argument(std::string("Invalid Ableton number: ") + name);
  return number;
}

bool xml_boolean(const xmlNode &node, const char *name) {
  const auto value = xml_attribute(node, name);
  if (value == "true") return true;
  if (value == "false") return false;
  throw std::invalid_argument(std::string("Invalid Ableton boolean: ") + name);
}

} // namespace playset::detail
