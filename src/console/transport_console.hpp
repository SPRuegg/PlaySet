#pragma once

#include <filesystem>
#include <iosfwd>
#include <memory>
#include <optional>

namespace playset {
class Transport;

void run_transport_console(std::unique_ptr<Transport> &transport, std::istream &commands,
                           std::ostream &output, std::ostream &errors);
void run_transport_console(const std::filesystem::path &source, std::istream &commands,
                           std::ostream &output, std::ostream &errors,
                           const std::optional<std::filesystem::path> &selected_set = std::nullopt);

} // namespace playset
