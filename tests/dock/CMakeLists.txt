# The dock test: the plugin's own sources (every one the plugin's CMakeLists.txt
# lists, but for the module's entry point) built into a program with
# tests/dock/main.cpp, which draws the dock off screen and measures it.
# Configured and built by tests/dock/run.sh, which says where libobs and Qt are.
cmake_minimum_required(VERSION 3.22)

# The plugin's source tree: this one, unless another is given (-DPLUGIN_ROOT=...).
if(NOT DEFINED PLUGIN_ROOT)
  set(PLUGIN_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")
endif()
file(READ "${PLUGIN_ROOT}/VERSION" _version)
string(STRIP "${_version}" _version)
# Named as the plugin is: src/plugin-support.c.in takes its name and version from the project.
project(vocalstack-obs VERSION ${_version} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# From tests/dock/run.sh:
#   OBS_INCLUDE_DIRS  the folders of obs.h and obs-frontend-api.h
#   OBS_LIBRARIES     libobs and obs-frontend-api, as the linker takes them
#   OBS_RPATH         where they (and what they load) are found when run
set(OBS_INCLUDE_DIRS "" CACHE STRING "Folders of obs.h and obs-frontend-api.h")
set(OBS_LIBRARIES "obs;obs-frontend-api" CACHE STRING "libobs and obs-frontend-api")
set(OBS_RPATH "" CACHE STRING "Run-time search path for OBS's libraries")

if(APPLE)
  # Qt's OpenGL helper links the AGL framework, which the macOS SDK no longer
  # has (the folder is still on the disk, so it is "found" and then fails to
  # link): OpenGL's own, from the SDK, in its place. Nothing here draws with either.
  find_library(_opengl_framework NAMES OpenGL)
  set(WrapOpenGL_AGL "${_opengl_framework}" CACHE FILEPATH "Stands in for the AGL framework" FORCE)
endif()
find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Network Svg)
find_package(CURL REQUIRED)

# The plugin's sources, read from its own list so a file added there is here too.
file(STRINGS "${PLUGIN_ROOT}/CMakeLists.txt" _lines REGEX "^[ \t]+src/[A-Za-z0-9_./-]+\\.(cpp|c|qrc)$")
set(PLUGIN_SOURCES "")
foreach(_line IN LISTS _lines)
  string(STRIP "${_line}" _file)
  if(NOT _file STREQUAL "src/plugin-main.cpp")
    list(APPEND PLUGIN_SOURCES "${PLUGIN_ROOT}/${_file}")
  endif()
endforeach()
list(LENGTH PLUGIN_SOURCES _count)
if(_count LESS 20)
  message(FATAL_ERROR "Only ${_count} plugin sources were read from ${PLUGIN_ROOT}/CMakeLists.txt: has its list changed shape?")
endif()

configure_file("${PLUGIN_ROOT}/src/plugin-support.c.in" "${CMAKE_CURRENT_BINARY_DIR}/plugin-support.c")

add_executable(dock-test main.cpp ${PLUGIN_SOURCES} "${CMAKE_CURRENT_BINARY_DIR}/plugin-support.c")
set_target_properties(dock-test PROPERTIES AUTOMOC ON AUTORCC ON)
target_include_directories(dock-test PRIVATE "${PLUGIN_ROOT}/src" ${OBS_INCLUDE_DIRS})
target_compile_definitions(dock-test PRIVATE HAVE_OBSCONFIG_H)
target_link_libraries(dock-test PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Svg CURL::libcurl ${OBS_LIBRARIES})

if(APPLE)
  # The preview's caption overlay joins OBS's window on macOS.
  enable_language(OBJCXX)
  target_sources(dock-test PRIVATE "${PLUGIN_ROOT}/src/overlay-mac.mm")
  target_link_libraries(dock-test PRIVATE "-framework AppKit" "-framework Foundation")
  target_compile_options(dock-test PRIVATE -Wno-quoted-include-in-framework-header)
endif()

if(OBS_RPATH)
  set_target_properties(dock-test PROPERTIES BUILD_RPATH "${OBS_RPATH}")
endif()
