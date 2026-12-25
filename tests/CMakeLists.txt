# Unit tests for the pure logic in src/core. They need no OBS, no Qt and no
# network, so they build with any C++17 compiler:
#   cmake -S tests -B build_tests && cmake --build build_tests && ctest --test-dir build_tests
cmake_minimum_required(VERSION 3.16)
project(blufox_live_obs_tests LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../src/core")
add_library(
  blufox_core
  STATIC
  ${CORE_DIR}/activity.cpp
  ${CORE_DIR}/avatar.cpp
  ${CORE_DIR}/chat_feed.cpp
  ${CORE_DIR}/contrast.cpp
  ${CORE_DIR}/diagnose.cpp
  ${CORE_DIR}/health.cpp
  ${CORE_DIR}/platforms.cpp
  ${CORE_DIR}/presets.cpp
  ${CORE_DIR}/quality.cpp
  ${CORE_DIR}/quick_actions.cpp
  ${CORE_DIR}/scene_ownership.cpp
  ${CORE_DIR}/scene_plan.cpp
  ${CORE_DIR}/scene_transform.cpp
  ${CORE_DIR}/sha256.cpp
  ${CORE_DIR}/speedtest.cpp
  ${CORE_DIR}/status.cpp
  ${CORE_DIR}/update.cpp
  ${CORE_DIR}/url.cpp
  ${CORE_DIR}/version.cpp
  ${CORE_DIR}/vertical_plan.cpp
)
target_include_directories(blufox_core PUBLIC ${CORE_DIR})

if(MSVC)
  target_compile_options(blufox_core PRIVATE /W4 /WX /utf-8)
else()
  target_compile_options(blufox_core PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

enable_testing()

set(
  _tests
  test_allowlist
  test_encoder
  test_twitch_rules
  test_version
  test_upload
  test_contrast
  test_status
  test_presets
  test_diagnose
  test_chat_feed
  test_avatar
  test_speedtest
  test_update
  test_scene_plan
  test_scene_ownership
  test_quick_actions
  test_health
  test_activity
  test_vertical_plan
  test_scene_transform
)
foreach(_test IN LISTS _tests)
  add_executable(${_test} ${_test}.cpp)
  target_link_libraries(${_test} PRIVATE blufox_core)
  add_test(NAME ${_test} COMMAND ${_test})
endforeach()

# The settings round trip needs QtCore (the settings file is read and written
# with QJsonDocument and QSaveFile). Skipped with a message when Qt is missing.
find_package(Qt6 COMPONENTS Core QUIET)
if(Qt6Core_FOUND)
  add_executable(test_config test_config.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../src/multistream/config_data.cpp)
  target_include_directories(test_config PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src/multistream)
  target_link_libraries(test_config PRIVATE blufox_core Qt6::Core)
  add_test(NAME test_config COMMAND test_config)

  # The layout from BluFox is parsed with QJsonDocument too.
  add_executable(test_layout test_layout.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../src/scenes/layout.cpp)
  target_include_directories(test_layout PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src/scenes)
  target_link_libraries(test_layout PRIVATE blufox_core Qt6::Core)
  add_test(NAME test_layout COMMAND test_layout)

  # The dock routes' bodies and answers (QJsonDocument as well).
  add_executable(test_dock_routes test_dock_routes.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../src/net/dock_routes.cpp)
  target_include_directories(test_dock_routes PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src/net)
  target_link_libraries(test_dock_routes PRIVATE blufox_core Qt6::Core)
  add_test(NAME test_dock_routes COMMAND test_dock_routes)
else()
  message(
    WARNING
    "Qt6 Core not found: test_config (settings round trip), test_layout and test_dock_routes are not built"
  )
endif()
