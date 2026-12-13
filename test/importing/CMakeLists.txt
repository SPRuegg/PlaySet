find_package(ZLIB REQUIRED)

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
foreach(case IN ITEMS references layout sources compressed)
  add_test(NAME importing.ableton_audio_${case} COMMAND ableton_audio_test "${case}"
    "${CMAKE_CURRENT_BINARY_DIR}/../fixtures/tone.m4a"
    "${CMAKE_CURRENT_BINARY_DIR}/../fixtures/tone-alac.m4a")
  set_tests_properties(importing.ableton_audio_${case} PROPERTIES TIMEOUT 15)
endforeach()
