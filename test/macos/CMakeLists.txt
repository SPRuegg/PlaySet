find_library(NATIVE_TEST_IMAGEIO ImageIO REQUIRED)
find_library(NATIVE_TEST_COREGRAPHICS CoreGraphics REQUIRED)
find_library(NATIVE_TEST_COREFOUNDATION CoreFoundation REQUIRED)

add_executable(native_song_backend_test song_backend_test.cpp
  "${PROJECT_SOURCE_DIR}/src/macos/backend/song_backend.cpp"
  "${PROJECT_SOURCE_DIR}/test/console_audio_output.cpp")
target_include_directories(native_song_backend_test PRIVATE
  "${PROJECT_SOURCE_DIR}/src/macos/backend" "${PROJECT_SOURCE_DIR}/test")
target_link_libraries(native_song_backend_test PRIVATE PlaySet::Importing PlaySet::SongPlayback
  PlaySet::SongCapture "${NATIVE_TEST_IMAGEIO}" "${NATIVE_TEST_COREGRAPHICS}" "${NATIVE_TEST_COREFOUNDATION}")
set_target_properties(native_song_backend_test PROPERTIES
  CXX_EXTENSIONS OFF)
target_compile_options(native_song_backend_test PRIVATE -Wall -Wextra -Wpedantic)
add_dependencies(native_song_backend_test playset_test_fixtures)
foreach(case IN ITEMS collections configuration projects admission)
  add_test(NAME macos.song_backend_${case} COMMAND native_song_backend_test "${case}"
    "${PROJECT_BINARY_DIR}/test/fixtures")
  set_tests_properties(macos.song_backend_${case} PROPERTIES TIMEOUT 30)
endforeach()
