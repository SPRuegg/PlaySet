include(FetchContent)
set(JSON_BuildTests OFF)
set(JSON_Install OFF)
FetchContent_Declare(nlohmann_json
  URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
  URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
  DOWNLOAD_EXTRACT_TIMESTAMP FALSE
)
FetchContent_MakeAvailable(nlohmann_json)

find_package(ZLIB REQUIRED)
find_library(SONG_IMAGEIO ImageIO REQUIRED)
find_library(SONG_COREGRAPHICS CoreGraphics REQUIRED)
find_library(SONG_COREFOUNDATION CoreFoundation REQUIRED)

add_library(playset_songs STATIC
  artwork/song_configuration_artwork.cpp
  artwork/macos/song_artwork_validation.cpp
  configuration/song_configuration.cpp
  configuration/song_configuration_reader.cpp
  configuration/song_configuration_validation.cpp
  configuration/song_configuration_metadata.cpp
  timing/song_configuration_timing_validation.cpp
  timing/song_configuration_timing.cpp
  relinking/song_configuration_relink.cpp
  files/song_file.cpp
  files/macos/atomic_song_file.cpp
)
add_library(PlaySet::Songs ALIAS playset_songs)
target_link_libraries(playset_songs PUBLIC PlaySet::Audio PRIVATE nlohmann_json::nlohmann_json ZLIB::ZLIB
  "${SONG_IMAGEIO}" "${SONG_COREGRAPHICS}" "${SONG_COREFOUNDATION}")
target_compile_features(playset_songs PUBLIC cxx_std_20)
set_target_properties(playset_songs PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(playset_songs PRIVATE -Wall -Wextra -Wpedantic)

add_library(playset_song_capture STATIC playback/song_configuration_capture.cpp playback/macos/song_id.cpp)
add_library(PlaySet::SongCapture ALIAS playset_song_capture)
target_link_libraries(playset_song_capture PUBLIC PlaySet::Songs PRIVATE PlaySet::Playback)
set_target_properties(playset_song_capture PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(playset_song_capture PRIVATE -Wall -Wextra -Wpedantic)

add_library(playset_song_playback STATIC
  playback/song_configuration_playback.cpp
  relinking/song_configuration_relink_playback.cpp)
add_library(PlaySet::SongPlayback ALIAS playset_song_playback)
target_link_libraries(playset_song_playback PUBLIC PlaySet::Songs PlaySet::Playback)
set_target_properties(playset_song_playback PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(playset_song_playback PRIVATE -Wall -Wextra -Wpedantic)
