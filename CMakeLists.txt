cmake_minimum_required(VERSION 3.28...3.30)

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/common/bootstrap.cmake" NO_POLICY_SCOPE)

project(${_name} VERSION ${_version})

option(ENABLE_FRONTEND_API "Use obs-frontend-api for UI functionality" ON)
option(ENABLE_QT "Use Qt functionality" ON)

include(compilerconfig)
include(defaults)
include(helpers)

add_library(${CMAKE_PROJECT_NAME} MODULE)

find_package(libobs REQUIRED)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::libobs)

# The dock, the wizard and the Tools menu need the frontend API and Qt.
find_package(obs-frontend-api REQUIRED)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::obs-frontend-api)

find_package(Qt6 REQUIRED COMPONENTS Widgets Core)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE Qt6::Core Qt6::Widgets)
target_compile_options(
  ${CMAKE_PROJECT_NAME}
  PRIVATE $<$<C_COMPILER_ID:Clang,AppleClang>:-Wno-quoted-include-in-framework-header -Wno-comma>
)
set_target_properties(
  ${CMAKE_PROJECT_NAME}
  PROPERTIES AUTOMOC ON AUTOUIC ON AUTORCC ON
)

# HTTPS for the BluFox API and the update check.
find_package(CURL REQUIRED)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE CURL::libcurl)

# OS credential store for stream keys and the BluFox token.
if(OS_WINDOWS)
  target_sources(${CMAKE_PROJECT_NAME} PRIVATE src/secrets/credential_store_win.cpp)
  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE Advapi32)
elseif(OS_MACOS)
  target_sources(${CMAKE_PROJECT_NAME} PRIVATE src/secrets/credential_store_mac.cpp)
  find_library(SECURITY_FRAMEWORK Security REQUIRED)
  find_library(COREFOUNDATION_FRAMEWORK CoreFoundation REQUIRED)
  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE ${SECURITY_FRAMEWORK} ${COREFOUNDATION_FRAMEWORK})
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(LIBSECRET REQUIRED IMPORTED_TARGET libsecret-1)
  target_sources(${CMAKE_PROJECT_NAME} PRIVATE src/secrets/credential_store_linux.cpp)
  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE PkgConfig::LIBSECRET)
endif()

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")

target_sources(
  ${CMAKE_PROJECT_NAME}
  PRIVATE
    src/plugin-main.cpp
    src/core/activity.cpp
    src/core/avatar.cpp
    src/core/chat_feed.cpp
    src/core/contrast.cpp
    src/core/diagnose.cpp
    src/core/health.cpp
    src/core/platforms.cpp
    src/core/presets.cpp
    src/core/quality.cpp
    src/core/quick_actions.cpp
    src/core/scene_ownership.cpp
    src/core/scene_plan.cpp
    src/core/scene_transform.cpp
    src/core/sha256.cpp
    src/core/speedtest.cpp
    src/core/status.cpp
    src/core/update.cpp
    src/core/url.cpp
    src/core/version.cpp
    src/core/vertical_plan.cpp
    src/secrets/credential_store_common.cpp
    src/secrets/secret_worker.cpp
    src/net/http_client.cpp
    src/net/blufox_api.cpp
    src/net/live_service.cpp
    src/net/dock_routes.cpp
    src/net/update_check.cpp
    src/net/updater.cpp
    src/net/ingest_probe.cpp
    src/net/upload_probe.cpp
    src/multistream/canvas.cpp
    src/multistream/config.cpp
    src/multistream/config_data.cpp
    src/multistream/output_manager.cpp
    src/multistream/speed_test.cpp
    src/scenes/layout.cpp
    src/scenes/obs_control.cpp
    src/scenes/obs_scenes.cpp
    src/scenes/scene_snapshots.cpp
    src/scenes/scene_sync.cpp
    src/scenes/vertical_canvas.cpp
    src/ui/theme.cpp
    src/ui/controls.cpp
    src/ui/widgets.cpp
    src/ui/chat_view.cpp
    src/ui/obs_preview.cpp
    src/ui/scene_builder.cpp
    src/ui/scene_thumb.cpp
    src/ui/dock.cpp
    src/ui/dock_activity.cpp
    src/ui/dock_live.cpp
    src/ui/dock_parts.cpp
    src/ui/dock_scenes.cpp
    src/ui/dock_sheets.cpp
    src/ui/dock_widgets.cpp
    src/ui/dock_windows.cpp
    src/ui/quick_runner.cpp
    src/ui/settings_dialog.cpp
    src/ui/wizard.cpp
    src/ui/resources.qrc
)

set_target_properties_plugin(${CMAKE_PROJECT_NAME} PROPERTIES OUTPUT_NAME ${_name})
