find_library(NATIVE_TEST_IMAGEIO ImageIO REQUIRED)
find_library(NATIVE_TEST_COREGRAPHICS CoreGraphics REQUIRED)
find_library(NATIVE_TEST_COREFOUNDATION CoreFoundation REQUIRED)

add_executable(native_timing_grid_test timing_grid_test.cpp
  "${PROJECT_SOURCE_DIR}/src/macos/backend/timing_grid.cpp")
target_include_directories(native_timing_grid_test PRIVATE "${PROJECT_SOURCE_DIR}/src/macos/backend")
target_link_libraries(native_timing_grid_test PRIVATE PlaySet::Importing PlaySet::Songs)
set_target_properties(native_timing_grid_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(native_timing_grid_test PRIVATE -Wall -Wextra -Wpedantic)
foreach(case IN ITEMS constant changes ramps missing limits lifetime)
  add_test(NAME macos.timing_grid_${case} COMMAND native_timing_grid_test "${case}")
  set_tests_properties(macos.timing_grid_${case} PROPERTIES TIMEOUT 10)
endforeach()

add_executable(native_song_backend_test song_backend_test.cpp
  "${PROJECT_SOURCE_DIR}/src/macos/backend/song_backend.cpp"
  "${PROJECT_SOURCE_DIR}/src/macos/backend/waveform_worker.cpp"
  "${PROJECT_SOURCE_DIR}/src/macos/backend/timing_grid.cpp"
  playback_output.cpp)
target_include_directories(native_song_backend_test PRIVATE
  "${PROJECT_SOURCE_DIR}/src/macos/backend" "${PROJECT_SOURCE_DIR}/test")
target_link_libraries(native_song_backend_test PRIVATE PlaySet::Importing PlaySet::Set
  PlaySet::SongCapture "${NATIVE_TEST_IMAGEIO}" "${NATIVE_TEST_COREGRAPHICS}" "${NATIVE_TEST_COREFOUNDATION}")
set_target_properties(native_song_backend_test PROPERTIES
  CXX_EXTENSIONS OFF)
target_compile_options(native_song_backend_test PRIVATE -Wall -Wextra -Wpedantic)
add_dependencies(native_song_backend_test playset_test_fixtures)
foreach(case IN ITEMS collections configuration metadata timing artwork relinking relink_failures projects admission playback volumes volume_failures
    track_mixer track_mixer_failures master_mute signals set_entries set_switching set_failures set_sources
    waveform waveform_failures waveform_concurrent waveform_cancel waveform_switch_cancel waveform_shutdown
    waveform_cache_reuse waveform_cache_sources waveform_cache_lifetime waveform_cache_cancellation)
  add_test(NAME macos.song_backend_${case} COMMAND native_song_backend_test "${case}"
    "${PROJECT_BINARY_DIR}/test/fixtures")
  set_tests_properties(macos.song_backend_${case} PROPERTIES TIMEOUT 30)
endforeach()

# This adapter test links silent output and never opens an audio device or a window.
add_library(native_swift_backend_support SHARED
  "${PROJECT_SOURCE_DIR}/src/macos/backend/song_backend.cpp"
  "${PROJECT_SOURCE_DIR}/src/macos/backend/waveform_worker.cpp"
  "${PROJECT_SOURCE_DIR}/src/macos/backend/timing_grid.cpp" playback_output.cpp)
target_include_directories(native_swift_backend_support PRIVATE
  "${PROJECT_SOURCE_DIR}/src/macos/backend")
target_link_libraries(native_swift_backend_support PRIVATE PlaySet::Importing PlaySet::Set
  "${NATIVE_TEST_IMAGEIO}" "${NATIVE_TEST_COREGRAPHICS}" "${NATIVE_TEST_COREFOUNDATION}")
set_target_properties(native_swift_backend_support PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(native_swift_backend_support PRIVATE -Wall -Wextra -Wpedantic)

find_program(NATIVE_TEST_XCRUN xcrun REQUIRED)
if(CMAKE_OSX_ARCHITECTURES)
  set(NATIVE_SWIFT_TEST_ARCH "${CMAKE_OSX_ARCHITECTURES}")
else()
  set(NATIVE_SWIFT_TEST_ARCH "${CMAKE_SYSTEM_PROCESSOR}")
endif()
set(NATIVE_SWIFT_TEST_BINARY "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/song_backend_swift_test")
add_custom_command(OUTPUT "${NATIVE_SWIFT_TEST_BINARY}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>"
  COMMAND "${NATIVE_TEST_XCRUN}" --sdk macosx swiftc -parse-as-library -swift-version 6
    -target "${NATIVE_SWIFT_TEST_ARCH}-apple-macosx15.0"
    "$<$<BOOL:${CMAKE_COMPILE_WARNING_AS_ERROR}>:-warnings-as-errors>"
    "$<IF:$<CONFIG:Debug>,-Onone,-O>"
    -import-objc-header "${PROJECT_SOURCE_DIR}/src/macos/backend/song_backend.h"
    "${PROJECT_SOURCE_DIR}/src/macos/backend/SongBackend.swift"
    "${PROJECT_SOURCE_DIR}/src/macos/backend/SetEntries.swift"
    "${PROJECT_SOURCE_DIR}/src/macos/backend/SignalReadings.swift"
    "${PROJECT_SOURCE_DIR}/src/macos/backend/SongWaveform.swift"
    "${PROJECT_SOURCE_DIR}/src/macos/backend/SongTimingGrid.swift"
    "${CMAKE_CURRENT_SOURCE_DIR}/song_backend_swift_test.swift"
    "$<TARGET_FILE:native_swift_backend_support>"
    -Xlinker -rpath -Xlinker "$<TARGET_FILE_DIR:native_swift_backend_support>"
    -o "${NATIVE_SWIFT_TEST_BINARY}"
  DEPENDS native_swift_backend_support
    "${PROJECT_SOURCE_DIR}/src/macos/backend/song_backend.h"
    "${PROJECT_SOURCE_DIR}/src/macos/backend/SongBackend.swift"
    "${PROJECT_SOURCE_DIR}/src/macos/backend/SetEntries.swift"
    "${PROJECT_SOURCE_DIR}/src/macos/backend/SignalReadings.swift"
    "${PROJECT_SOURCE_DIR}/src/macos/backend/SongWaveform.swift"
    "${PROJECT_SOURCE_DIR}/src/macos/backend/SongTimingGrid.swift"
    "${CMAKE_CURRENT_SOURCE_DIR}/song_backend_swift_test.swift"
  VERBATIM COMMAND_EXPAND_LISTS)
add_custom_target(native_swift_backend_test ALL DEPENDS "${NATIVE_SWIFT_TEST_BINARY}")
add_dependencies(native_swift_backend_test playset_test_fixtures fingerprint_test_fixtures)
add_test(NAME macos.song_backend_swift COMMAND "${NATIVE_SWIFT_TEST_BINARY}"
  "${PROJECT_BINARY_DIR}/test/fixtures")
set_tests_properties(macos.song_backend_swift PROPERTIES TIMEOUT 30)
