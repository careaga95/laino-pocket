cmake_minimum_required(VERSION 3.16)
project(crosspoint_reader_tests CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

include(FetchContent)

FetchContent_Declare(
  googletest
  GIT_REPOSITORY https://github.com/google/googletest.git
  GIT_TAG v1.17.0
)

set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

# Pocket parsers use ArduinoJson. Pin the same version as platformio.ini so host tests
# build from a clean checkout and in CI, without a prior PlatformIO install.
FetchContent_Declare(
  arduinojson
  GIT_REPOSITORY https://github.com/bblanchon/ArduinoJson.git
  GIT_TAG v7.4.2
  GIT_SHALLOW TRUE
)
FetchContent_GetProperties(arduinojson)
if(NOT arduinojson_POPULATED)
  FetchContent_Populate(arduinojson)
endif()
set(ARDUINOJSON_INCLUDE_DIR "${arduinojson_SOURCE_DIR}/src")

set(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")

add_library(crosspoint_test_common INTERFACE)
target_include_directories(crosspoint_test_common INTERFACE
  ${REPO_ROOT}
  ${REPO_ROOT}/lib
)
target_compile_options(crosspoint_test_common INTERFACE
  -Wall
  -Wextra
  -pedantic
)

enable_testing()
include(GoogleTest)

add_subdirectory(streaming_json_parser)
add_subdirectory(release_json_parser)
add_subdirectory(differential_rounding)
add_subdirectory(hyphenation_eval)
add_subdirectory(utf8_compose)
add_subdirectory(pocket_cards)
add_subdirectory(pocket_card_parser)
add_subdirectory(pocket_bundle_cache)
add_subdirectory(pocket_snapshot)
add_subdirectory(pocket_reading)
add_subdirectory(pocket_pairing)
add_subdirectory(pocket_hari_contract)
add_subdirectory(pocket_sync_plan)
add_subdirectory(hal_clock_date_time)
add_subdirectory(clock_sync_policy)
add_subdirectory(epub_progress)
