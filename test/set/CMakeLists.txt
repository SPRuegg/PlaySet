add_executable(song_set_test song_set_test.cpp)
target_link_libraries(song_set_test PRIVATE PlaySet::Set)
set_target_properties(song_set_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(song_set_test PRIVATE -Wall -Wextra -Wpedantic)
foreach(case IN ITEMS entries ordering failures removal)
  add_test(NAME set.${case} COMMAND song_set_test "${case}")
  set_tests_properties(set.${case} PROPERTIES TIMEOUT 10)
endforeach()

find_library(SET_TEST_IMAGEIO_FRAMEWORK ImageIO REQUIRED)
find_library(SET_TEST_COREGRAPHICS_FRAMEWORK CoreGraphics REQUIRED)
find_library(SET_TEST_COREFOUNDATION_FRAMEWORK CoreFoundation REQUIRED)
add_executable(song_set_metadata_test song_set_metadata_test.cpp)
target_link_libraries(song_set_metadata_test PRIVATE PlaySet::Set PlaySet::SongCapture PlaySet::Importing
  "${SET_TEST_IMAGEIO_FRAMEWORK}" "${SET_TEST_COREGRAPHICS_FRAMEWORK}" "${SET_TEST_COREFOUNDATION_FRAMEWORK}")
set_target_properties(song_set_metadata_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(song_set_metadata_test PRIVATE -Wall -Wextra -Wpedantic)
foreach(case IN ITEMS retention sources imported failures audio)
  add_test(NAME set.metadata_${case} COMMAND song_set_metadata_test "${case}")
  set_tests_properties(set.metadata_${case} PROPERTIES TIMEOUT 20)
endforeach()
add_dependencies(song_set_metadata_test playset_test_fixtures)
add_test(NAME set.metadata_aac COMMAND song_set_metadata_test compressed
  "${PROJECT_BINARY_DIR}/test/fixtures/tone.m4a")
add_test(NAME set.metadata_alac COMMAND song_set_metadata_test compressed
  "${PROJECT_BINARY_DIR}/test/fixtures/tone-alac.m4a")
set_tests_properties(set.metadata_aac set.metadata_alac PROPERTIES TIMEOUT 20)

add_executable(song_set_playback_test song_set_playback_test.cpp)
target_link_libraries(song_set_playback_test PRIVATE PlaySet::Set PlaySet::SongCapture)
set_target_properties(song_set_playback_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(song_set_playback_test PRIVATE -Wall -Wextra -Wpedantic)
foreach(case IN ITEMS activation reselection switching failures resources removal removal_failures add_and_activate add_failures audio_entries audio_failures result_preparation)
  add_test(NAME set.playback_${case} COMMAND song_set_playback_test "${case}")
  set_tests_properties(set.playback_${case} PROPERTIES TIMEOUT 20)
endforeach()

add_dependencies(song_set_playback_test playset_test_fixtures)
add_test(NAME set.playback_audio_aac COMMAND song_set_playback_test audio_compressed
  "${PROJECT_BINARY_DIR}/test/fixtures/tone.m4a")
add_test(NAME set.playback_audio_alac COMMAND song_set_playback_test audio_compressed
  "${PROJECT_BINARY_DIR}/test/fixtures/tone-alac.m4a")
set_tests_properties(set.playback_audio_aac set.playback_audio_alac PROPERTIES TIMEOUT 20)
