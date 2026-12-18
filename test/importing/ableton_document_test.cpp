#include "fixture_support.hpp"
#include "importing/ableton/ableton_document.hpp"

#include <zlib.h>

#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {
using namespace playset::detail;
using playset::test::TempFolder;
namespace fs = std::filesystem;

constexpr std::string_view valid =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?><Ableton MajorVersion=\"5\">"
    "<LiveSet><Tracks/><Name Value=\"Piano &amp; Guide Ω\"/></LiveSet></Ableton>";

void require(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}

template <class Action> void rejects(Action action) {
  try { action(); }
  catch (const std::exception &) { return; }
  throw std::runtime_error("Invalid Ableton document was accepted");
}

void write(const fs::path &file, std::string_view bytes) {
  std::ofstream output(file, std::ios::binary);
  output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  if (!output) throw std::runtime_error("Could not write document fixture");
}

void write_gzip(const fs::path &file, std::string_view xml) {
  auto output = gzopen(file.c_str(), "wb");
  if (!output) throw std::runtime_error("Could not create compressed fixture");
  const auto written = gzwrite(output, xml.data(), static_cast<unsigned>(xml.size()));
  const auto result = gzclose(output);
  require(written == static_cast<int>(xml.size()) && result == Z_OK, "Could not compress fixture");
}

void documents() {
  TempFolder folder;
  const auto file = folder.path / "Song Ω.ALS";
  for (const bool compressed : {false, true}) {
    if (compressed) write_gzip(file, valid);
    else write(file, valid);
    auto document = read_ableton_document(file);
    const auto *live_set = &ableton_live_set(document);
    require(xmlStrEqual(live_set->name, BAD_CAST "LiveSet"), "LiveSet was not found");
    const auto moved = std::move(document);
    require(&ableton_live_set(moved) == live_set, "Moving changed the parsed tree");
    auto *name = live_set->children->next;
    auto *value = xmlGetProp(name, BAD_CAST "Value");
    const bool preserved = value && xmlStrEqual(value, BAD_CAST "Piano & Guide Ω");
    xmlFree(value);
    require(preserved, "Unicode or escaped attributes changed");
  }
}

void malformed() {
  TempFolder folder;
  const auto file = folder.path / "Song.als";
  for (const auto xml : {"", "not XML", "<Ableton><LiveSet></Ableton>",
      "<Other><LiveSet><Tracks/></LiveSet></Other>", "<Ableton/>",
      "<Ableton><LiveSet/></Ableton>",
      "<Ableton><LiveSet><Tracks/></LiveSet><LiveSet><Tracks/></LiveSet></Ableton>",
      "<!DOCTYPE Ableton SYSTEM 'file:///not-readable'><Ableton><LiveSet><Tracks/></LiveSet></Ableton>",
      "<!DOCTYPE Ableton [<!ENTITY data 'text'>]><Ableton><LiveSet>&data;</LiveSet></Ableton>",
      "<Ableton><LiveSet><Tracks/></LiveSet></Ableton>trailing",
      "<Ableton xmlns='other'><LiveSet><Tracks/></LiveSet></Ableton>"}) {
    write(file, xml);
    rejects([&] { (void)read_ableton_document(file); });
  }
  write_gzip(file, valid);
  const auto size = fs::file_size(file);
  fs::resize_file(file, size - 3);
  rejects([&] { (void)read_ableton_document(file); });
  write_gzip(file, valid);
  {
    std::ofstream append(file, std::ios::binary | std::ios::app);
    append << "extra";
  }
  rejects([&] { (void)read_ableton_document(file); });
  write(file, std::string("\x1f\x8b") + "invalid gzip");
  rejects([&] { (void)read_ableton_document(file); });
  write(file, std::string(valid) + '\0');
  rejects([&] { (void)read_ableton_document(file); });
}

std::string nested(std::size_t elements) {
  std::string xml = "<Ableton><LiveSet>";
  for (std::size_t i = 0; i < elements; ++i) xml += "<Node>";
  for (std::size_t i = 0; i < elements; ++i) xml += "</Node>";
  return xml + "</LiveSet></Ableton>";
}

void limits() {
  TempFolder folder;
  const auto file = folder.path / "Song.als";
  write(file, nested(maximum_ableton_xml_depth - 2));
  (void)read_ableton_document(file);
  write(file, nested(maximum_ableton_xml_depth - 1));
  rejects([&] { (void)read_ableton_document(file); });
  write(file, valid);
  fs::resize_file(file, maximum_ableton_file_bytes + 1);
  rejects([&] { (void)read_ableton_document(file); });
  std::string large = "<Ableton><LiveSet><Tracks/>";
  large.append(maximum_ableton_xml_bytes, ' ');
  large += "</LiveSet></Ableton>";
  write_gzip(file, large);
  rejects([&] { (void)read_ableton_document(file); });
}

void files() {
  TempFolder folder;
  rejects([&] { (void)read_ableton_document(folder.path / "missing.als"); });
  fs::create_directory(folder.path / "directory.als");
  rejects([&] { (void)read_ableton_document(folder.path / "directory.als"); });
  write(folder.path / "Song.xml", valid);
  rejects([&] { (void)read_ableton_document(folder.path / "Song.xml"); });
  rejects([&] { (void)ableton_live_set({}); });
}

} // namespace

int main(int argc, char **argv) {
  try {
    if (argc != 2) throw std::invalid_argument("Choose a document test case");
    const std::string_view name = argv[1];
    if (name == "documents") documents();
    else if (name == "malformed") malformed();
    else if (name == "limits") limits();
    else if (name == "files") files();
    else throw std::invalid_argument("Unknown document test case");
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
