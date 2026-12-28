find_package(ZLIB REQUIRED)

set(ABLETON_COMPATIBILITY_FIXTURES "${CMAKE_CURRENT_BINARY_DIR}/ableton-compatibility")
add_custom_command(
  OUTPUT "${ABLETON_COMPATIBILITY_FIXTURES}/generated.stamp"
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/generate_ableton_compatibility_fixtures.py"
    "${ABLETON_COMPATIBILITY_FIXTURES}"
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/generate_ableton_compatibility_fixtures.py"
  COMMENT "Generating Ableton XML layout fixtures and source audio"
  VERBATIM
)
add_custom_target(ableton_compatibility_fixtures
  DEPENDS "${ABLETON_COMPATIBILITY_FIXTURES}/generated.stamp")
add_executable(ableton_compatibility_test ableton_compatibility_test.cpp)
target_link_libraries(ableton_compatibility_test PRIVATE PlaySet::Importing PlaySet::Playback)
add_dependencies(ableton_compatibility_test ableton_compatibility_fixtures)
set_target_properties(ableton_compatibility_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(ableton_compatibility_test PRIVATE -Wall -Wextra -Wpedantic)
foreach(version RANGE 8 12)
  add_test(NAME importing.ableton_live_${version}_layout COMMAND ableton_compatibility_test
    "${ABLETON_COMPATIBILITY_FIXTURES}/live-${version}")
  set_tests_properties(importing.ableton_live_${version}_layout PROPERTIES TIMEOUT 15)
endforeach()

find_library(TEST_IMAGEIO_FRAMEWORK ImageIO REQUIRED)
find_library(TEST_COREGRAPHICS_FRAMEWORK CoreGraphics REQUIRED)
find_library(TEST_COREFOUNDATION_FRAMEWORK CoreFoundation REQUIRED)
add_executable(song_artwork_test song_artwork_test.cpp)
target_include_directories(song_artwork_test PRIVATE "${PROJECT_SOURCE_DIR}/test")
target_link_libraries(song_artwork_test PRIVATE PlaySet::Importing ZLIB::ZLIB
  "${TEST_IMAGEIO_FRAMEWORK}" "${TEST_COREGRAPHICS_FRAMEWORK}" "${TEST_COREFOUNDATION_FRAMEWORK}")
set_target_properties(song_artwork_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(song_artwork_test PRIVATE -Wall -Wextra -Wpedantic)
foreach(case IN ITEMS formats preference failures dimensions)
  add_test(NAME importing.artwork_${case} COMMAND song_artwork_test "${case}")
  set_tests_properties(importing.artwork_${case} PROPERTIES TIMEOUT 15)
endforeach()

add_executable(ableton_project_test ableton_project_test.cpp)
target_include_directories(ableton_project_test PRIVATE "${PROJECT_SOURCE_DIR}/test")
target_link_libraries(ableton_project_test PRIVATE PlaySet::Importing
  "${TEST_IMAGEIO_FRAMEWORK}" "${TEST_COREGRAPHICS_FRAMEWORK}" "${TEST_COREFOUNDATION_FRAMEWORK}")
set_target_properties(ableton_project_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(ableton_project_test PRIVATE -Wall -Wextra -Wpedantic)
foreach(case IN ITEMS discovery single selection failures artwork)
  add_test(NAME importing.ableton_project_${case} COMMAND ableton_project_test "${case}")
  set_tests_properties(importing.ableton_project_${case} PROPERTIES TIMEOUT 15)
endforeach()

add_executable(song_sections_test song_sections_test.cpp)
target_link_libraries(song_sections_test PRIVATE PlaySet::Importing)
set_target_properties(song_sections_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(song_sections_test PRIVATE -Wall -Wextra -Wpedantic)
foreach(case IN ITEMS sections boundaries invalid)
  add_test(NAME importing.song_sections_${case} COMMAND song_sections_test "${case}")
  set_tests_properties(importing.song_sections_${case} PROPERTIES TIMEOUT 15)
endforeach()

add_executable(ableton_locators_test ableton_locators_test.cpp)
target_include_directories(ableton_locators_test PRIVATE "${PROJECT_SOURCE_DIR}/test")
target_link_libraries(ableton_locators_test PRIVATE PlaySet::Importing)
set_target_properties(ableton_locators_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(ableton_locators_test PRIVATE -Wall -Wextra -Wpedantic)
foreach(case IN ITEMS positions ramps optional limits)
  add_test(NAME importing.ableton_locators_${case} COMMAND ableton_locators_test "${case}")
  set_tests_properties(importing.ableton_locators_${case} PROPERTIES TIMEOUT 15)
endforeach()

add_executable(tempo_map_test tempo_map_test.cpp)
target_link_libraries(tempo_map_test PRIVATE PlaySet::Importing)
set_target_properties(tempo_map_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(tempo_map_test PRIVATE -Wall -Wextra -Wpedantic)
foreach(case IN ITEMS constant ramps invalid)
  add_test(NAME importing.tempo_map_${case} COMMAND tempo_map_test "${case}")
  set_tests_properties(importing.tempo_map_${case} PROPERTIES TIMEOUT 15)
endforeach()

add_executable(ableton_timing_test ableton_timing_test.cpp)
target_include_directories(ableton_timing_test PRIVATE "${PROJECT_SOURCE_DIR}/test")
target_link_libraries(ableton_timing_test PRIVATE PlaySet::Importing)
set_target_properties(ableton_timing_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(ableton_timing_test PRIVATE -Wall -Wextra -Wpedantic)
foreach(case IN ITEMS manual automation targets invalid locale)
  add_test(NAME importing.ableton_timing_${case} COMMAND ableton_timing_test "${case}")
  set_tests_properties(importing.ableton_timing_${case} PROPERTIES TIMEOUT 15)
endforeach()

add_executable(ableton_document_test ableton_document_test.cpp)
target_include_directories(ableton_document_test PRIVATE "${PROJECT_SOURCE_DIR}/test")
target_link_libraries(ableton_document_test PRIVATE PlaySet::Importing ZLIB::ZLIB)
set_target_properties(ableton_document_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(ableton_document_test PRIVATE -Wall -Wextra -Wpedantic)
foreach(case IN ITEMS documents malformed limits files)
  add_test(NAME importing.ableton_document_${case} COMMAND ableton_document_test "${case}")
  set_tests_properties(importing.ableton_document_${case} PROPERTIES TIMEOUT 15)
endforeach()

add_executable(ableton_audio_test ableton_audio_test.cpp)
target_include_directories(ableton_audio_test PRIVATE "${PROJECT_SOURCE_DIR}/test")
target_link_libraries(ableton_audio_test PRIVATE PlaySet::Importing)
add_dependencies(ableton_audio_test playset_test_fixtures)
set_target_properties(ableton_audio_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(ableton_audio_test PRIVATE -Wall -Wextra -Wpedantic)
foreach(case IN ITEMS references layout sources compressed timing timing_failures)
  add_test(NAME importing.ableton_audio_${case} COMMAND ableton_audio_test "${case}"
    "${CMAKE_CURRENT_BINARY_DIR}/../fixtures/tone.m4a"
    "${CMAKE_CURRENT_BINARY_DIR}/../fixtures/tone-alac.m4a")
  set_tests_properties(importing.ableton_audio_${case} PROPERTIES TIMEOUT 15)
endforeach()
