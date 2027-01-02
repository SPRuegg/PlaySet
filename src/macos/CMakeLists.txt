if(NOT APPLE)
  message(FATAL_ERROR "The macOS application target requires macOS.")
endif()

add_library(playset_native_backend SHARED backend/song_backend.cpp backend/waveform_worker.cpp backend/timing_grid.cpp)
target_link_libraries(playset_native_backend PRIVATE PlaySet::Importing PlaySet::Set)
target_include_directories(playset_native_backend PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/backend")
set_target_properties(playset_native_backend PROPERTIES
  CXX_EXTENSIONS OFF
  PREFIX ""
  OUTPUT_NAME PlaySetBackend
  INSTALL_NAME_DIR "@rpath"
  BUILD_WITH_INSTALL_NAME_DIR YES
)
target_compile_options(playset_native_backend PRIVATE -Wall -Wextra -Wpedantic)

set(PLAYSET_MACOS_APP_NAME "PlaySet")
set(PLAYSET_MACOS_BUNDLE_IDENTIFIER "com.playset.PlaySet" CACHE STRING
  "Bundle identifier for the PlaySet macOS application")
set(PLAYSET_MACOS_APP_SHORT_VERSION "0.1.0")
set(PLAYSET_MACOS_APP_BUNDLE_VERSION "1")

if(CMAKE_OSX_DEPLOYMENT_TARGET)
  set(PLAYSET_MACOS_DEPLOYMENT_TARGET "${CMAKE_OSX_DEPLOYMENT_TARGET}")
else()
  set(PLAYSET_MACOS_DEPLOYMENT_TARGET "15.0")
endif()

if(CMAKE_OSX_ARCHITECTURES)
  list(LENGTH CMAKE_OSX_ARCHITECTURES PLAYSET_MACOS_ARCH_COUNT)
  if(NOT PLAYSET_MACOS_ARCH_COUNT EQUAL 1)
    message(FATAL_ERROR
      "PlaySetApp currently supports a single macOS architecture (got: ${CMAKE_OSX_ARCHITECTURES}).")
  endif()
  set(PLAYSET_MACOS_ARCH "${CMAKE_OSX_ARCHITECTURES}")
else()
  set(PLAYSET_MACOS_ARCH "${CMAKE_SYSTEM_PROCESSOR}")
endif()

find_program(XCRUN_EXECUTABLE xcrun REQUIRED)
find_program(CODESIGN_EXECUTABLE codesign REQUIRED)

execute_process(
  COMMAND "${XCRUN_EXECUTABLE}" --find swiftc
  OUTPUT_VARIABLE SWIFTC_EXECUTABLE
  OUTPUT_STRIP_TRAILING_WHITESPACE
  RESULT_VARIABLE SWIFTC_RESULT
)
if(NOT SWIFTC_RESULT EQUAL 0 OR NOT EXISTS "${SWIFTC_EXECUTABLE}")
  message(FATAL_ERROR "Unable to locate swiftc via xcrun.")
endif()

if(CMAKE_OSX_SYSROOT AND IS_ABSOLUTE "${CMAKE_OSX_SYSROOT}" AND EXISTS "${CMAKE_OSX_SYSROOT}")
  set(PLAYSET_MACOS_SDK_PATH "${CMAKE_OSX_SYSROOT}")
else()
  if(CMAKE_OSX_SYSROOT)
    set(PLAYSET_MACOS_SDK_NAME "${CMAKE_OSX_SYSROOT}")
  else()
    set(PLAYSET_MACOS_SDK_NAME "macosx")
  endif()
  execute_process(
    COMMAND "${XCRUN_EXECUTABLE}" --sdk "${PLAYSET_MACOS_SDK_NAME}" --show-sdk-path
    OUTPUT_VARIABLE PLAYSET_MACOS_SDK_PATH
    OUTPUT_STRIP_TRAILING_WHITESPACE
    RESULT_VARIABLE SDK_RESULT
  )
  if(NOT SDK_RESULT EQUAL 0 OR NOT EXISTS "${PLAYSET_MACOS_SDK_PATH}")
    message(FATAL_ERROR "Unable to locate macOS SDK via xcrun.")
  endif()
endif()

get_property(PLAYSET_IS_MULTI_CONFIG GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(PLAYSET_IS_MULTI_CONFIG)
  set(PLAYSET_APP_BUNDLE "${CMAKE_BINARY_DIR}/$<CONFIG>/${PLAYSET_MACOS_APP_NAME}.app")
else()
  set(PLAYSET_APP_BUNDLE "${CMAKE_BINARY_DIR}/${PLAYSET_MACOS_APP_NAME}.app")
endif()

set(PLAYSET_APP_CONTENTS "${PLAYSET_APP_BUNDLE}/Contents")
set(PLAYSET_APP_EXECUTABLE "${PLAYSET_APP_CONTENTS}/MacOS/${PLAYSET_MACOS_APP_NAME}")
set(PLAYSET_APP_PLIST "${PLAYSET_APP_CONTENTS}/Info.plist")
set(PLAYSET_APP_PKGINFO "${PLAYSET_APP_CONTENTS}/PkgInfo")
set(PLAYSET_APP_ICON "${PLAYSET_APP_CONTENTS}/Resources/AppIcon.icns")
set(PLAYSET_APP_BACKEND "${PLAYSET_APP_CONTENTS}/Frameworks/PlaySetBackend.dylib")

set(PLAYSET_CONFIGURED_PLIST "${CMAKE_CURRENT_BINARY_DIR}/Info.plist")
configure_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
  "${PLAYSET_CONFIGURED_PLIST}"
  @ONLY
)

set(PLAYSET_CONFIGURED_PKGINFO "${CMAKE_CURRENT_BINARY_DIR}/PkgInfo")
file(CONFIGURE
  OUTPUT "${PLAYSET_CONFIGURED_PKGINFO}"
  CONTENT "APPL????"
)

set(PLAYSET_SWIFTC_CONFIG_STAMP "${CMAKE_CURRENT_BINARY_DIR}/swift_config.stamp")
file(CONFIGURE
  OUTPUT "${PLAYSET_SWIFTC_CONFIG_STAMP}"
  CONTENT "compiler=${SWIFTC_EXECUTABLE}\nsdk=${PLAYSET_MACOS_SDK_PATH}\narch=${PLAYSET_MACOS_ARCH}\ndeployment=${PLAYSET_MACOS_DEPLOYMENT_TARGET}\nbuild_type=${CMAKE_BUILD_TYPE}\nwerror=${CMAKE_COMPILE_WARNING_AS_ERROR}\n"
)

set(PLAYSET_MACOS_SOURCES
  "${CMAKE_CURRENT_SOURCE_DIR}/PlaySetApp.swift"
  "${CMAKE_CURRENT_SOURCE_DIR}/ContentView.swift"
  "${CMAKE_CURRENT_SOURCE_DIR}/backend/SongBackend.swift"
  "${CMAKE_CURRENT_SOURCE_DIR}/backend/SetEntries.swift"
  "${CMAKE_CURRENT_SOURCE_DIR}/backend/SignalReadings.swift"
  "${CMAKE_CURRENT_SOURCE_DIR}/backend/SongWaveform.swift"
  "${CMAKE_CURRENT_SOURCE_DIR}/backend/SongTimingGrid.swift"
  "${CMAKE_CURRENT_SOURCE_DIR}/SongWorkspace.swift"
  "${CMAKE_CURRENT_SOURCE_DIR}/LiveSetSelectionView.swift"
  "${CMAKE_CURRENT_SOURCE_DIR}/track/TrackSection.swift"
  "${CMAKE_CURRENT_SOURCE_DIR}/track/TrackTimeline.swift"
  "${CMAKE_CURRENT_SOURCE_DIR}/track/SectionFrame.swift"
  "${CMAKE_CURRENT_SOURCE_DIR}/track/WaveformDrawing.swift"
  "${CMAKE_CURRENT_SOURCE_DIR}/set/SetSection.swift"
  "${CMAKE_CURRENT_SOURCE_DIR}/set/SongTile.swift"
  "${CMAKE_CURRENT_SOURCE_DIR}/set/SongReorder.swift"
  "${CMAKE_CURRENT_SOURCE_DIR}/set/SetPointerPress.swift"
  "${CMAKE_CURRENT_SOURCE_DIR}/set/AddSongTile.swift"
  "${CMAKE_CURRENT_SOURCE_DIR}/mixer/MixerSection.swift"
  "${CMAKE_CURRENT_SOURCE_DIR}/mixer/TrackMixerButtons.swift"
  "${CMAKE_CURRENT_SOURCE_DIR}/mixer/MasterMuteButton.swift"
  "${CMAKE_CURRENT_SOURCE_DIR}/mixer/MixerButtonStyle.swift"
  "${CMAKE_CURRENT_SOURCE_DIR}/mixer/Fader.swift"
  "${CMAKE_CURRENT_SOURCE_DIR}/mixer/FaderScale.swift"
  "${CMAKE_CURRENT_SOURCE_DIR}/mixer/SignalMeter.swift"
)

set(PLAYSET_SWIFTC_FLAGS
  -parse-as-library
  -swift-version 6
  -module-name "${PLAYSET_MACOS_APP_NAME}"
  -target "${PLAYSET_MACOS_ARCH}-apple-macosx${PLAYSET_MACOS_DEPLOYMENT_TARGET}"
  -sdk "${PLAYSET_MACOS_SDK_PATH}"
  "$<$<CONFIG:Debug>:-Onone>"
  "$<$<CONFIG:Debug>:-g>"
  "$<$<CONFIG:Release>:-O>"
  "$<$<CONFIG:RelWithDebInfo>:-O>"
  "$<$<CONFIG:RelWithDebInfo>:-g>"
  "$<$<CONFIG:MinSizeRel>:-Osize>"
)
if(CMAKE_COMPILE_WARNING_AS_ERROR)
  list(APPEND PLAYSET_SWIFTC_FLAGS -warnings-as-errors)
endif()

add_custom_command(
  OUTPUT
    "${PLAYSET_APP_EXECUTABLE}"
    "${PLAYSET_APP_PLIST}"
    "${PLAYSET_APP_PKGINFO}"
    "${PLAYSET_APP_ICON}"
    "${PLAYSET_APP_BACKEND}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${PLAYSET_APP_CONTENTS}/MacOS"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${PLAYSET_APP_CONTENTS}/Resources"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${PLAYSET_APP_CONTENTS}/Frameworks"
  COMMAND "${CMAKE_COMMAND}" -E rm -f "${PLAYSET_APP_EXECUTABLE}"
  COMMAND "${SWIFTC_EXECUTABLE}"
    ${PLAYSET_SWIFTC_FLAGS}
    -o "${PLAYSET_APP_EXECUTABLE}"
    -import-objc-header "${CMAKE_CURRENT_SOURCE_DIR}/backend/song_backend.h"
    ${PLAYSET_MACOS_SOURCES}
    "$<TARGET_FILE:playset_native_backend>"
    -Xlinker -rpath -Xlinker "@executable_path/../Frameworks"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different
    "$<TARGET_FILE:playset_native_backend>" "${PLAYSET_APP_BACKEND}"
  COMMAND "${CODESIGN_EXECUTABLE}" --force --sign - --timestamp=none "${PLAYSET_APP_BACKEND}"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different
    "${PLAYSET_CONFIGURED_PLIST}"
    "${PLAYSET_APP_PLIST}"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different
    "${PLAYSET_CONFIGURED_PKGINFO}"
    "${PLAYSET_APP_PKGINFO}"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different
    "${CMAKE_CURRENT_SOURCE_DIR}/Resources/AppIcon.icns"
    "${PLAYSET_APP_ICON}"
  COMMAND "${CODESIGN_EXECUTABLE}"
    --force
    --sign -
    --timestamp=none
    "${PLAYSET_APP_BUNDLE}"
  DEPENDS
    playset_native_backend
    "${CMAKE_CURRENT_SOURCE_DIR}/backend/song_backend.h"
    ${PLAYSET_MACOS_SOURCES}
    "${PLAYSET_CONFIGURED_PLIST}"
    "${PLAYSET_CONFIGURED_PKGINFO}"
    "${PLAYSET_SWIFTC_CONFIG_STAMP}"
    "${CMAKE_CURRENT_SOURCE_DIR}/Resources/AppIcon.icns"
  COMMENT "Building macOS application bundle ${PLAYSET_MACOS_APP_NAME}.app"
  VERBATIM
  COMMAND_EXPAND_LISTS
)

add_custom_target(PlaySetApp ALL
  DEPENDS
    "${PLAYSET_APP_EXECUTABLE}"
    "${PLAYSET_APP_PLIST}"
    "${PLAYSET_APP_PKGINFO}"
    "${PLAYSET_APP_ICON}"
    "${PLAYSET_APP_BACKEND}"
)

set_target_properties(PlaySetApp PROPERTIES
  PLAYSET_BUNDLE_PATH "${PLAYSET_APP_BUNDLE}"
  PLAYSET_APP_NAME "${PLAYSET_MACOS_APP_NAME}"
  PLAYSET_BUNDLE_IDENTIFIER "${PLAYSET_MACOS_BUNDLE_IDENTIFIER}"
  PLAYSET_DEPLOYMENT_TARGET "${PLAYSET_MACOS_DEPLOYMENT_TARGET}"
)

set_property(DIRECTORY APPEND PROPERTY ADDITIONAL_CLEAN_FILES "${PLAYSET_APP_BUNDLE}")
