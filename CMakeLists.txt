cmake_minimum_required(VERSION 3.28...3.30)

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/common/bootstrap.cmake" NO_POLICY_SCOPE)

project(${_name} VERSION ${_version})

option(ENABLE_FRONTEND_API "Use obs-frontend-api for UI functionality" OFF)
option(ENABLE_QT "Use Qt functionality" OFF)

include(compilerconfig)
include(defaults)
include(helpers)

add_library(${CMAKE_PROJECT_NAME} MODULE)

find_package(libobs REQUIRED)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::libobs)

# HTTPS and the caption socket (src/net.hpp): the system's libcurl on macOS
# and Linux, obs-deps' on Windows, where OBS ships libcurl.dll.
find_package(CURL REQUIRED)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE CURL::libcurl)

if(ENABLE_FRONTEND_API)
  find_package(obs-frontend-api REQUIRED)
  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::obs-frontend-api)
endif()

if(ENABLE_QT)
  find_package(Qt6 COMPONENTS Widgets Core Network Svg)
  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE Qt6::Core Qt6::Widgets Qt6::Network Qt6::Svg)
  target_compile_options(
    ${CMAKE_PROJECT_NAME}
    PRIVATE $<$<C_COMPILER_ID:Clang,AppleClang>:-Wno-quoted-include-in-framework-header -Wno-comma>
  )
  set_target_properties(
    ${CMAKE_PROJECT_NAME}
    PROPERTIES AUTOMOC ON AUTOUIC ON AUTORCC ON
  )
endif()

target_sources(
  ${CMAKE_PROJECT_NAME}
  PRIVATE
    src/plugin-main.cpp
    src/api.cpp
    src/api.hpp
    src/caption-feeds.cpp
    src/caption-feeds.hpp
    src/caption-overlay.cpp
    src/caption-overlay.hpp
    src/caption-plan.cpp
    src/caption-plan.hpp
    src/caption-track.cpp
    src/caption-track.hpp
    src/captions-guide.cpp
    src/captions-guide.hpp
    src/captions-strip.hpp
    src/connect-login.cpp
    src/connect-login.hpp
    src/connect-url.cpp
    src/connect-url.hpp
    src/counted.hpp
    src/dock.cpp
    src/metadata-panel.cpp
    src/mirror.hpp
    src/dock.hpp
    src/net.cpp
    src/net.hpp
    src/scene-sources.cpp
    src/source-logic.cpp
    src/source-logic.hpp
    src/scene-sources.hpp
    src/social-buttons.cpp
    src/social-buttons.hpp
    src/session.cpp
    src/session.hpp
    src/startup.hpp
    src/saved-workspaces.cpp
    src/settings.cpp
    src/settings.hpp
    src/stream-captions.cpp
    src/stream-captions.hpp
    src/start-panel.cpp
    src/start-panel.hpp
    src/start-view.cpp
    src/start-view.hpp
    src/stream-link.cpp
    src/stream-link.hpp
    src/subtitles.cpp
    src/subtitles.hpp
    src/support.cpp
    src/native-auth.cpp
    src/auth-panel.cpp
    src/support.hpp
    src/suspension.hpp
    src/cutoff.cpp
    src/cutoff.hpp
    src/credit.cpp
    src/credit.hpp
    src/silence.cpp
    src/silence.hpp
    src/cc608.cpp
    src/cc608.hpp
    src/cc-languages.cpp
    src/cc-languages.hpp
    src/language-grid.cpp
    src/language-grid.hpp
    src/language-choice.hpp
    src/language-picker.cpp
    src/language-picker.hpp
    src/language-search.hpp
    src/picker-style.hpp
    src/plural.hpp
    src/track-meter.cpp
    src/track-meter.hpp
    src/third_party/qrcodegen/qrcodegen.c
    src/third_party/qrcodegen/qrcodegen.h
    src/transcript-panel.cpp
    src/transcript-panel.hpp
    src/translator.cpp
    src/translator.hpp
    src/ui.cpp
    src/ui.hpp
    src/ui.qrc
    src/vocalstack-output.cpp
    src/vocalstack-output.hpp
    src/warm-ping.cpp
    src/warm-ping.hpp
    src/updater.cpp
    src/updater.hpp
    src/websocket.cpp
    src/websocket.hpp
    src/workspace.cpp
    src/workspace.hpp
)

# The preview's caption overlay joins OBS's window on macOS (full screen).
if(APPLE)
  target_sources(${CMAKE_PROJECT_NAME} PRIVATE src/overlay-mac.mm src/overlay-mac.hpp)
  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE "-framework AppKit")
endif()

set_target_properties_plugin(${CMAKE_PROJECT_NAME} PROPERTIES OUTPUT_NAME ${_name})
