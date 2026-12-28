#pragma once

#include <libxml/tree.h>

#include <string>

namespace playset::detail {

[[nodiscard]] bool xml_named(const xmlNode *node, const char *name);
[[nodiscard]] const xmlNode *xml_child(const xmlNode &parent, const char *name);
[[nodiscard]] const xmlNode &xml_required_child(const xmlNode &parent, const char *name);
[[nodiscard]] std::string xml_attribute(const xmlNode &node, const char *name);
[[nodiscard]] double xml_number(const xmlNode &node, const char *name);
[[nodiscard]] bool xml_boolean(const xmlNode &node, const char *name);

} // namespace playset::detail
