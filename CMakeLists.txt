cmake_minimum_required(VERSION 3.24)
project(AMBetterSearch VERSION 0.3.0 LANGUAGES CXX RC)

if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "AMBetterSearch supports Windows x64 only")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(APPLE_MUSIC_PACKAGE_DIR "" CACHE PATH "WinUI metadata directory")
if(NOT APPLE_MUSIC_PACKAGE_DIR)
  file(GLOB _apple_music_package_dirs
    "$ENV{ProgramW6432}/WindowsApps/AppleInc.AppleMusicWin_1.*_x64__nzyj5cx40ttqa"
    "$ENV{ProgramFiles}/WindowsApps/AppleInc.AppleMusicWin_1.*_x64__nzyj5cx40ttqa")
  if(_apple_music_package_dirs)
    list(SORT _apple_music_package_dirs COMPARE NATURAL ORDER DESCENDING)
    list(GET _apple_music_package_dirs 0 APPLE_MUSIC_PACKAGE_DIR)
  endif()
endif()
if(NOT APPLE_MUSIC_PACKAGE_DIR)
  message(FATAL_ERROR "Apple Music package not found; pass -DAPPLE_MUSIC_PACKAGE_DIR=<dir>")
endif()

find_program(CPPWINRT_EXECUTABLE cppwinrt.exe)
if(NOT CPPWINRT_EXECUTABLE)
  file(GLOB CPPWINRT_CANDIDATES "C:/Program Files (x86)/Windows Kits/10/bin/*/x64/cppwinrt.exe")
  if(CPPWINRT_CANDIDATES)
    list(SORT CPPWINRT_CANDIDATES COMPARE NATURAL ORDER DESCENDING)
    list(GET CPPWINRT_CANDIDATES 0 CPPWINRT_EXECUTABLE)
  endif()
endif()
if(NOT CPPWINRT_EXECUTABLE)
  message(FATAL_ERROR "cppwinrt.exe was not found in the Windows SDK")
endif()

set(WINRT_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
add_custom_command(
  OUTPUT "${WINRT_GENERATED_DIR}/winrt/Microsoft.UI.Xaml.h"
  COMMAND "${CPPWINRT_EXECUTABLE}"
          -input "${APPLE_MUSIC_PACKAGE_DIR}"
          -reference sdk
          -output "${WINRT_GENERATED_DIR}"
          -overwrite -base
  DEPENDS "${APPLE_MUSIC_PACKAGE_DIR}/Microsoft.UI.Xaml.winmd"
  VERBATIM)
add_custom_target(generate_winui_projection
  DEPENDS "${WINRT_GENERATED_DIR}/winrt/Microsoft.UI.Xaml.h")

add_library(bettersearch_ui SHARED
  src/BetterSearchUi.cpp
  src/ArtistCache.cpp
  src/CrossRegionLookup.cpp
  src/Normalizer.cpp)
add_dependencies(bettersearch_ui generate_winui_projection)
target_include_directories(bettersearch_ui PRIVATE src "${WINRT_GENERATED_DIR}")
target_compile_definitions(bettersearch_ui PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(bettersearch_ui PRIVATE advapi32 ole32 uuid runtimeobject windowsapp winhttp normaliz)
set_target_properties(bettersearch_ui PROPERTIES OUTPUT_NAME "bettersearch-ui")

add_executable(bettersearch_broker src/Broker.cpp)
target_include_directories(bettersearch_broker PRIVATE src)
target_compile_definitions(bettersearch_broker PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(bettersearch_broker PRIVATE advapi32 ole32)
set_target_properties(bettersearch_broker PROPERTIES OUTPUT_NAME "bettersearch-broker")
add_custom_command(TARGET bettersearch_broker POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          ${CMAKE_CURRENT_SOURCE_DIR}/config/config.ini
          $<TARGET_FILE_DIR:bettersearch_broker>/config.ini)

add_executable(bettersearch_normalizer_tests
  tests/NormalizerTests.cpp
  src/ArtistCache.cpp
  src/Normalizer.cpp)
target_include_directories(bettersearch_normalizer_tests PRIVATE src)
target_link_libraries(bettersearch_normalizer_tests PRIVATE normaliz)
target_compile_definitions(bettersearch_normalizer_tests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)

if(MSVC)
  target_compile_options(bettersearch_ui PRIVATE /W4 /permissive- /EHsc /guard:cf /utf-8)
  target_compile_options(bettersearch_broker PRIVATE /W4 /permissive- /EHsc /guard:cf /utf-8)
  target_compile_options(bettersearch_normalizer_tests PRIVATE /W4 /permissive- /EHsc /utf-8)
  target_link_options(bettersearch_ui PRIVATE /guard:cf)
  target_link_options(bettersearch_broker PRIVATE /guard:cf /SUBSYSTEM:WINDOWS /ENTRY:wmainCRTStartup)
endif()

find_program(POWERSHELL_EXECUTABLE powershell.exe REQUIRED)
set(SETUP_RESOURCE_FILE "${CMAKE_CURRENT_BINARY_DIR}/generated/setup/BetterSearch-Setup.rc")
add_custom_command(
  OUTPUT "${SETUP_RESOURCE_FILE}"
  COMMAND "${POWERSHELL_EXECUTABLE}"
          -NoLogo -NoProfile -ExecutionPolicy Bypass
          -File "${CMAKE_CURRENT_SOURCE_DIR}/scripts/Generate-SetupResources.ps1"
          -OutputFile "${SETUP_RESOURCE_FILE}"
          -PayloadDirectory "$<TARGET_FILE_DIR:bettersearch_broker>"
          -ScriptDirectory "${CMAKE_CURRENT_SOURCE_DIR}/scripts"
          -RepositoryRoot "${CMAKE_CURRENT_SOURCE_DIR}"
  DEPENDS
    bettersearch_broker
    bettersearch_ui
    "${CMAKE_CURRENT_SOURCE_DIR}/config/config.ini"
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/Generate-SetupResources.ps1"
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/Install-Mod.ps1"
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/Uninstall-Mod.ps1"
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/Register-Companion.ps1"
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/Uninstall.cmd"
    "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE"
  VERBATIM)
set_source_files_properties("${SETUP_RESOURCE_FILE}" PROPERTIES GENERATED TRUE)
add_custom_target(bettersearch_setup_resources DEPENDS "${SETUP_RESOURCE_FILE}")

add_executable(bettersearch_setup src/SetupInstaller.cpp "${SETUP_RESOURCE_FILE}")
add_dependencies(bettersearch_setup bettersearch_setup_resources bettersearch_broker bettersearch_ui)
target_include_directories(bettersearch_setup PRIVATE src)
target_compile_definitions(bettersearch_setup PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(bettersearch_setup PRIVATE ole32)
set_target_properties(bettersearch_setup PROPERTIES OUTPUT_NAME "BetterSearch-Setup")
if(MSVC)
  target_compile_options(bettersearch_setup PRIVATE /W4 /permissive- /EHsc /guard:cf /utf-8)
  target_link_options(bettersearch_setup PRIVATE /guard:cf)
endif()
