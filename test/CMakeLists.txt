add_test(
    NAME playset.startup
    COMMAND "${CMAKE_COMMAND}"
        "-DPLAYSET_EXECUTABLE=$<TARGET_FILE:PlaySet>"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/check_startup.cmake"
)
set_tests_properties(playset.startup PROPERTIES TIMEOUT 10)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_subdirectory(set)
add_subdirectory(importing)
find_package(ZLIB REQUIRED)
add_executable(song_metadata_configuration_test song_metadata_configuration_test.cpp)
target_link_libraries(song_metadata_configuration_test PRIVATE PlaySet::Songs nlohmann_json::nlohmann_json)
set_target_properties(song_metadata_configuration_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(song_metadata_configuration_test PRIVATE -Wall -Wextra -Wpedantic)
foreach(case IN ITEMS roundtrip compatibility validation limits)
  add_test(NAME songs.metadata_${case} COMMAND song_metadata_configuration_test "${case}")
  set_tests_properties(songs.metadata_${case} PROPERTIES TIMEOUT 10)
endforeach()

add_executable(song_artwork_configuration_test song_artwork_configuration_test.cpp)
target_link_libraries(song_artwork_configuration_test PRIVATE PlaySet::Songs nlohmann_json::nlohmann_json ZLIB::ZLIB)
set_target_properties(song_artwork_configuration_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(song_artwork_configuration_test PRIVATE -Wall -Wextra -Wpedantic)
foreach(case IN ITEMS roundtrip compatibility encoding invalid limits)
  add_test(NAME songs.artwork_${case} COMMAND song_artwork_configuration_test "${case}")
  set_tests_properties(songs.artwork_${case} PROPERTIES TIMEOUT 10)
endforeach()

add_executable(song_timing_configuration_test song_timing_configuration_test.cpp)
target_link_libraries(song_timing_configuration_test PRIVATE PlaySet::Songs nlohmann_json::nlohmann_json)
set_target_properties(song_timing_configuration_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(song_timing_configuration_test PRIVATE -Wall -Wextra -Wpedantic)
foreach(case IN ITEMS roundtrip compatibility validation conversion)
  add_test(NAME songs.timing_${case} COMMAND song_timing_configuration_test "${case}")
  set_tests_properties(songs.timing_${case} PROPERTIES TIMEOUT 10)
endforeach()

add_executable(song_reader_test song_reader_test.cpp)
target_link_libraries(song_reader_test PRIVATE PlaySet::Songs nlohmann_json::nlohmann_json)
set_target_properties(song_reader_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(song_reader_test PRIVATE -Wall -Wextra -Wpedantic)
foreach(case IN ITEMS roundtrip validation malformed files)
  add_test(NAME songs.reader_${case} COMMAND song_reader_test "${case}")
  set_tests_properties(songs.reader_${case} PROPERTIES TIMEOUT 10)
endforeach()

add_executable(song_configuration_test song_configuration_test.cpp)
target_link_libraries(song_configuration_test PRIVATE PlaySet::Songs nlohmann_json::nlohmann_json)
set_target_properties(song_configuration_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(song_configuration_test PRIVATE -Wall -Wextra -Wpedantic)
foreach(case IN ITEMS serialization validation identity)
  add_test(NAME songs.configuration_${case} COMMAND song_configuration_test "${case}")
  set_tests_properties(songs.configuration_${case} PROPERTIES TIMEOUT 10)
endforeach()

add_executable(song_capture_test song_capture_test.cpp)
target_link_libraries(song_capture_test PRIVATE PlaySet::SongCapture PlaySet::Playback)
set_target_properties(song_capture_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(song_capture_test PRIVATE -Wall -Wextra -Wpedantic)
foreach(case IN ITEMS settings identity failures restored_identity timing artwork metadata)
  add_test(NAME songs.capture_${case} COMMAND song_capture_test "${case}")
  set_tests_properties(songs.capture_${case} PROPERTIES TIMEOUT 15)
endforeach()

add_executable(song_file_test song_file_test.cpp)
target_link_libraries(song_file_test PRIVATE PlaySet::Songs)
set_target_properties(song_file_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(song_file_test PRIVATE -Wall -Wextra -Wpedantic)
foreach(case IN ITEMS saving destinations failures)
  add_test(NAME songs.file_${case} COMMAND song_file_test "${case}")
  set_tests_properties(songs.file_${case} PROPERTIES TIMEOUT 15)
endforeach()

add_executable(signal_meter_test signal_meter_test.cpp)
target_link_libraries(signal_meter_test PRIVATE PlaySet::Playback)
set_target_properties(signal_meter_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(signal_meter_test PRIVATE -Wall -Wextra -Wpedantic)
foreach(case IN ITEMS levels portions controls smoothing)
  add_test(NAME playback.signal_${case} COMMAND signal_meter_test "${case}")
  set_tests_properties(playback.signal_${case} PROPERTIES TIMEOUT 10)
endforeach()

add_executable(signal_publisher_test signal_publisher_test.cpp)
target_link_libraries(signal_publisher_test PRIVATE PlaySet::Playback)
set_target_properties(signal_publisher_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(signal_publisher_test PRIVATE -Wall -Wextra -Wpedantic)
foreach(case IN ITEMS snapshots concurrent maximum allocations)
  add_test(NAME playback.signal_publication_${case} COMMAND signal_publisher_test "${case}")
  set_tests_properties(playback.signal_publication_${case} PROPERTIES TIMEOUT 20)
endforeach()

find_program(AFCONVERT_EXECUTABLE NAMES afconvert REQUIRED)
add_executable(signal_playback_test signal_playback_test.cpp)
target_link_libraries(signal_playback_test PRIVATE PlaySet::Playback)
set_target_properties(signal_playback_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(signal_playback_test PRIVATE -Wall -Wextra -Wpedantic)
foreach(case IN ITEMS timing underruns transport ending concurrent)
  add_test(NAME playback.signal_playback_${case} COMMAND signal_playback_test "${case}")
  set_tests_properties(playback.signal_playback_${case} PROPERTIES TIMEOUT 15)
endforeach()

set(M4A_FIXTURE "${CMAKE_CURRENT_BINARY_DIR}/fixtures/tone.m4a")
set(ALAC_FIXTURE "${CMAKE_CURRENT_BINARY_DIR}/fixtures/tone-alac.m4a")
add_custom_command(
    OUTPUT "${M4A_FIXTURE}" "${ALAC_FIXTURE}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/generate_m4a_fixture.py"
        --afconvert "${AFCONVERT_EXECUTABLE}" --output-dir "${CMAKE_CURRENT_BINARY_DIR}/fixtures"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/generate_m4a_fixture.py" "${AFCONVERT_EXECUTABLE}"
    COMMENT "Generating synthetic M4A test fixture"
    VERBATIM
)
add_custom_target(playset_test_fixtures DEPENDS "${M4A_FIXTURE}" "${ALAC_FIXTURE}")

add_executable(waveform_overview_test waveform_overview_test.cpp)
target_link_libraries(waveform_overview_test PRIVATE PlaySet::Audio)
set_target_properties(waveform_overview_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(waveform_overview_test PRIVATE -Wall -Wextra -Wpedantic)
add_dependencies(waveform_overview_test playset_test_fixtures)
foreach(case IN ITEMS levels buckets independent validation cancellation sources)
  add_test(NAME audio.waveform_${case} COMMAND waveform_overview_test "${case}")
  set_tests_properties(audio.waveform_${case} PROPERTIES TIMEOUT 15)
endforeach()
add_test(NAME audio.waveform_aac COMMAND waveform_overview_test compressed "${M4A_FIXTURE}")
add_test(NAME audio.waveform_alac COMMAND waveform_overview_test compressed "${ALAC_FIXTURE}")
set_tests_properties(audio.waveform_aac audio.waveform_alac PROPERTIES TIMEOUT 15)

add_executable(song_relink_test song_relink_test.cpp)
target_link_libraries(song_relink_test PRIVATE PlaySet::Songs)
set_target_properties(song_relink_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(song_relink_test PRIVATE -Wall -Wextra -Wpedantic)
add_dependencies(song_relink_test playset_test_fixtures)
foreach(case IN ITEMS moved renamed duplicates references mismatches)
  add_test(NAME songs.relink_${case} COMMAND song_relink_test "${case}" "${CMAKE_CURRENT_BINARY_DIR}/fixtures")
  set_tests_properties(songs.relink_${case} PROPERTIES TIMEOUT 15)
endforeach()
add_test(NAME songs.relink_aac COMMAND song_relink_test compressed "${M4A_FIXTURE}")
add_test(NAME songs.relink_alac COMMAND song_relink_test compressed "${ALAC_FIXTURE}")
set_tests_properties(songs.relink_aac songs.relink_alac PROPERTIES TIMEOUT 15)

add_executable(song_relink_source_change_test song_relink_source_change_test.cpp)
target_link_libraries(song_relink_source_change_test PRIVATE PlaySet::Songs)
set_target_properties(song_relink_source_change_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(song_relink_source_change_test PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME songs.relink_source_change COMMAND song_relink_source_change_test)
set_tests_properties(songs.relink_source_change PROPERTIES TIMEOUT 15)

add_executable(song_playback_test song_playback_test.cpp)
add_dependencies(song_playback_test playset_test_fixtures)
target_link_libraries(song_playback_test PRIVATE PlaySet::SongPlayback PlaySet::SongCapture)
set_target_properties(song_playback_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(song_playback_test PRIVATE -Wall -Wextra -Wpedantic)
foreach(case IN ITEMS settings verification failures relink_settings relink_failures relink_duplicates)
  add_test(NAME songs.playback_${case} COMMAND song_playback_test "${case}")
  set_tests_properties(songs.playback_${case} PROPERTIES TIMEOUT 15)
endforeach()
add_test(NAME songs.playback_aac COMMAND song_playback_test compressed "${M4A_FIXTURE}")
add_test(NAME songs.playback_alac COMMAND song_playback_test compressed "${ALAC_FIXTURE}")
set_tests_properties(songs.playback_aac songs.playback_alac PROPERTIES TIMEOUT 15)
add_test(NAME songs.playback_relink_aac COMMAND song_playback_test relink_compressed "${M4A_FIXTURE}")
add_test(NAME songs.playback_relink_alac COMMAND song_playback_test relink_compressed "${ALAC_FIXTURE}")
set_tests_properties(songs.playback_relink_aac songs.playback_relink_alac PROPERTIES TIMEOUT 15)

add_executable(song_source_change_test song_source_change_test.cpp)
target_link_libraries(song_source_change_test PRIVATE PlaySet::SongPlayback)
set_target_properties(song_source_change_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(song_source_change_test PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME songs.playback_source_change COMMAND song_source_change_test)
set_tests_properties(songs.playback_source_change PROPERTIES TIMEOUT 15)

add_executable(stem_loader_test stem_loader_test.cpp)
add_dependencies(stem_loader_test playset_test_fixtures)
target_link_libraries(stem_loader_test PRIVATE PlaySet::Audio)
set_target_properties(stem_loader_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(stem_loader_test PRIVATE -Wall -Wextra -Wpedantic)
foreach(case IN ITEMS pcm sample_rates m4a invalid)
    add_test(NAME stems.${case} COMMAND stem_loader_test "${case}" "${M4A_FIXTURE}")
    set_tests_properties(stems.${case} PROPERTIES TIMEOUT 15)
endforeach()

add_test(NAME stems.alac COMMAND stem_loader_test m4a "${ALAC_FIXTURE}")
set_tests_properties(stems.alac PROPERTIES TIMEOUT 15)

set(FINGERPRINT_FIXTURES "${CMAKE_CURRENT_BINARY_DIR}/fixtures/fingerprint")
add_custom_command(
  OUTPUT "${FINGERPRINT_FIXTURES}/tone.m4a" "${FINGERPRINT_FIXTURES}/tone-alac.m4a"
    "${FINGERPRINT_FIXTURES}/tone.wav"
    "${FINGERPRINT_FIXTURES}/changed/tone.m4a" "${FINGERPRINT_FIXTURES}/changed/tone-alac.m4a"
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/generate_m4a_fixture.py"
    --afconvert "${AFCONVERT_EXECUTABLE}" --output-dir "${FINGERPRINT_FIXTURES}"
    --frames 441000 --keep-source
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/generate_m4a_fixture.py"
    --afconvert "${AFCONVERT_EXECUTABLE}" --output-dir "${FINGERPRINT_FIXTURES}/changed"
    --frames 441000 --frequency 880
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/generate_m4a_fixture.py" "${AFCONVERT_EXECUTABLE}"
  COMMENT "Generating compressed audio fingerprint fixtures"
  VERBATIM
)
add_custom_target(fingerprint_test_fixtures DEPENDS
  "${FINGERPRINT_FIXTURES}/tone.m4a" "${FINGERPRINT_FIXTURES}/tone-alac.m4a"
  "${FINGERPRINT_FIXTURES}/tone.wav"
  "${FINGERPRINT_FIXTURES}/changed/tone.m4a" "${FINGERPRINT_FIXTURES}/changed/tone-alac.m4a")
add_executable(stem_fingerprint_test stem_fingerprint_test.cpp)
add_dependencies(stem_fingerprint_test fingerprint_test_fixtures)
target_link_libraries(stem_fingerprint_test PRIVATE PlaySet::Audio)
set_target_properties(stem_fingerprint_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(stem_fingerprint_test PRIVATE -Wall -Wextra -Wpedantic)
foreach(case IN ITEMS pcm compressed failures)
  add_test(NAME fingerprints.${case} COMMAND stem_fingerprint_test "${case}" "${FINGERPRINT_FIXTURES}")
  set_tests_properties(fingerprints.${case} PROPERTIES TIMEOUT 30)
endforeach()

add_executable(stem_collection_test stem_collection_test.cpp)
add_dependencies(stem_collection_test fingerprint_test_fixtures playset_test_fixtures)
target_link_libraries(stem_collection_test PRIVATE PlaySet::Audio)
set_target_properties(stem_collection_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(stem_collection_test PRIVATE -Wall -Wextra -Wpedantic)
foreach(case IN ITEMS identity exclusions failures limits compressed)
  add_test(NAME fingerprints.collection_${case} COMMAND stem_collection_test "${case}" "${FINGERPRINT_FIXTURES}")
  set_tests_properties(fingerprints.collection_${case} PROPERTIES TIMEOUT 30)
endforeach()

add_test(NAME fingerprints.collection_short_compressed
  COMMAND stem_collection_test compressed "${CMAKE_CURRENT_BINARY_DIR}/fixtures")
set_tests_properties(fingerprints.collection_short_compressed PROPERTIES TIMEOUT 30)

add_executable(playback_test playback_test.cpp)
add_dependencies(playback_test playset_test_fixtures)
target_link_libraries(playback_test PRIVATE PlaySet::Playback)
set_target_properties(playback_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(playback_test PRIVATE -Wall -Wextra -Wpedantic)
foreach(case IN ITEMS mixing decoding queue concurrent buffered error)
  add_test(NAME playback.${case} COMMAND playback_test "${case}" "${M4A_FIXTURE}")
  set_tests_properties(playback.${case} PROPERTIES TIMEOUT 15)
endforeach()

add_executable(transport_test transport_test.cpp)
add_dependencies(transport_test playset_test_fixtures)
target_link_libraries(transport_test PRIVATE PlaySet::Playback)
set_target_properties(transport_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(transport_test PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME playback.transport COMMAND transport_test "${M4A_FIXTURE}" "${ALAC_FIXTURE}")
set_tests_properties(playback.transport PROPERTIES TIMEOUT 30)

add_executable(volume_test volume_test.cpp)
target_link_libraries(volume_test PRIVATE PlaySet::Playback)
set_target_properties(volume_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(volume_test PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME playback.volume COMMAND volume_test)
set_tests_properties(playback.volume PROPERTIES TIMEOUT 30)

add_executable(master_mixing_test master_mixing_test.cpp)
target_link_libraries(master_mixing_test PRIVATE PlaySet::Playback)
set_target_properties(master_mixing_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(master_mixing_test PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME playback.master_mixing COMMAND master_mixing_test)
set_tests_properties(playback.master_mixing PROPERTIES TIMEOUT 30)

option(PLAYSET_TEST_AUDIO_OUTPUT "Test the native output device with its volume forced to zero" OFF)
if(PLAYSET_TEST_AUDIO_OUTPUT)
  add_executable(native_output_test native_output_test.cpp
    "${PROJECT_SOURCE_DIR}/src/playback/output/macos/audio_output.cpp")
  target_link_libraries(native_output_test PRIVATE PlaySet::Playback)
  set_target_properties(native_output_test PROPERTIES CXX_EXTENSIONS OFF)
  target_compile_options(native_output_test PRIVATE -Wall -Wextra -Wpedantic
    -include "${CMAKE_CURRENT_SOURCE_DIR}/muted_audio_output.hpp")
  add_test(NAME playback.native_output COMMAND native_output_test)
  set_tests_properties(playback.native_output PROPERTIES TIMEOUT 45 RUN_SERIAL TRUE)
endif()

add_executable(transport_console_driver "${PROJECT_SOURCE_DIR}/main.cpp" console_audio_output.cpp)
target_link_libraries(transport_console_driver PRIVATE PlaySet::Console)
set_target_properties(transport_console_driver PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(transport_console_driver PRIVATE -Wall -Wextra -Wpedantic)
add_dependencies(transport_console_driver fingerprint_test_fixtures playset_test_fixtures)
foreach(case IN ITEMS saving opening relinking)
  add_test(NAME console.song_metadata_${case} COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/song_metadata_console_test.py" "$<TARGET_FILE:transport_console_driver>" "${case}")
  set_tests_properties(console.song_metadata_${case} PROPERTIES TIMEOUT 30)
endforeach()
add_test(NAME console.ableton_import COMMAND "${Python3_EXECUTABLE}"
  "${CMAKE_CURRENT_SOURCE_DIR}/importing/ableton_console_test.py"
  "$<TARGET_FILE:transport_console_driver>" "${CMAKE_CURRENT_BINARY_DIR}/fixtures")
set_tests_properties(console.ableton_import PROPERTIES TIMEOUT 45)
add_test(NAME console.fingerprints COMMAND "${Python3_EXECUTABLE}"
  "${CMAKE_CURRENT_SOURCE_DIR}/fingerprint_console_test.py"
  "$<TARGET_FILE:transport_console_driver>" "${FINGERPRINT_FIXTURES}")
set_tests_properties(console.fingerprints PROPERTIES TIMEOUT 30)
add_test(NAME playback.console COMMAND "${Python3_EXECUTABLE}"
  "${CMAKE_CURRENT_SOURCE_DIR}/transport_console_test.py" "$<TARGET_FILE:transport_console_driver>")
set_tests_properties(playback.console PROPERTIES TIMEOUT 30)
add_test(NAME console.song_saving COMMAND "${Python3_EXECUTABLE}"
  "${CMAKE_CURRENT_SOURCE_DIR}/song_save_console_test.py" "$<TARGET_FILE:transport_console_driver>")
set_tests_properties(console.song_saving PROPERTIES TIMEOUT 30)
add_test(NAME console.song_loading COMMAND "${Python3_EXECUTABLE}"
  "${CMAKE_CURRENT_SOURCE_DIR}/song_load_console_test.py" "$<TARGET_FILE:transport_console_driver>")
set_tests_properties(console.song_loading PROPERTIES TIMEOUT 30)
add_test(NAME console.song_relinking COMMAND "${Python3_EXECUTABLE}"
  "${CMAKE_CURRENT_SOURCE_DIR}/song_relink_console_test.py" "$<TARGET_FILE:transport_console_driver>")
set_tests_properties(console.song_relinking PROPERTIES TIMEOUT 30)
foreach(case IN ITEMS imported restoration relinking)
  add_test(NAME console.song_timing_${case} COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/song_timing_console_test.py" "$<TARGET_FILE:transport_console_driver>" "${case}")
  set_tests_properties(console.song_timing_${case} PROPERTIES TIMEOUT 30)
endforeach()
foreach(case IN ITEMS saving opening relinking)
  add_test(NAME console.song_artwork_${case} COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/song_artwork_console_test.py" "$<TARGET_FILE:transport_console_driver>" "${case}")
  set_tests_properties(console.song_artwork_${case} PROPERTIES TIMEOUT 30)
endforeach()

add_executable(transport_console_test transport_console_test.cpp console_audio_output.cpp)
target_link_libraries(transport_console_test PRIVATE PlaySet::Console)
set_target_properties(transport_console_test PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(transport_console_test PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME console.transport COMMAND transport_console_test)
set_tests_properties(console.transport PROPERTIES TIMEOUT 30)

if(TARGET playset_native_backend)
  add_subdirectory(macos)
endif()
