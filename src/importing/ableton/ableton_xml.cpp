#include "ableton_xml.hpp"

#include <cmath>
#include <locale>
#include <memory>
#include <sstream>
#include <stdexcept>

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
  std::istringstream input(value);
  input.imbue(std::locale::classic());
  double number = 0;
  if (value.empty() || value.front() == '+' ||
      value.find_first_not_of("0123456789.eE+-") != std::string::npos ||
      !(input >> std::noskipws >> number) ||
      input.peek() != std::char_traits<char>::eof() || !std::isfinite(number))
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
