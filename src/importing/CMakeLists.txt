find_package(LibXml2 REQUIRED)
find_package(ZLIB REQUIRED)

add_library(playset_importing STATIC
  song_import.cpp
  artwork/macos/song_artwork.cpp
  ableton/ableton_document.cpp
  ableton/ableton_project.cpp
  ableton/ableton_xml.cpp
  ableton/ableton_audio.cpp
  ableton/ableton_timing.cpp
  ableton/ableton_locators.cpp
  timing/tempo_map.cpp
  timing/song_sections.cpp
)
add_library(PlaySet::Importing ALIAS playset_importing)
target_include_directories(playset_importing PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_compile_features(playset_importing PUBLIC cxx_std_20)
set_target_properties(playset_importing PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(playset_importing PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(playset_importing PUBLIC LibXml2::LibXml2 PlaySet::Audio PRIVATE ZLIB::ZLIB)
find_library(IMAGEIO_FRAMEWORK ImageIO REQUIRED)
find_library(COREGRAPHICS_FRAMEWORK CoreGraphics REQUIRED)
find_library(ARTWORK_COREFOUNDATION_FRAMEWORK CoreFoundation REQUIRED)
target_link_libraries(playset_importing PRIVATE
  "${IMAGEIO_FRAMEWORK}" "${COREGRAPHICS_FRAMEWORK}" "${ARTWORK_COREFOUNDATION_FRAMEWORK}")
