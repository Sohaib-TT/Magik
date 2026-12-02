cmake_minimum_required(VERSION 3.21)
project(my_application LANGUAGES CXX)

find_package(Slint QUIET)
if (NOT Slint_FOUND)
  message("Slint could not be located in the CMake module search path. Downloading it from Git and building it locally")
  include(FetchContent)
  FetchContent_Declare(
    Slint
    GIT_REPOSITORY https://github.com/slint-ui/slint.git
    # `release/1` will auto-upgrade to the latest Slint >= 1.0.0 and < 2.0.0
    # `release/1.0` will auto-upgrade to the latest Slint >= 1.0.0 and < 1.1.0
    GIT_TAG release/1
    SOURCE_SUBDIR api/cpp
  )
  FetchContent_MakeAvailable(Slint)
endif (NOT Slint_FOUND)

if(ANDROID)
    add_library(my_application SHARED src/main.cpp)
else()
    add_executable(
      my_application
      src/main.cpp
      src/stroke_engine.cpp
    )
endif()

target_link_libraries(my_application PRIVATE Slint::Slint)
slint_target_sources(my_application ui/app-window.slint)

# On Windows, embed the .rc icon resource and copy Slint runtime DLLs next to the binary.
if (WIN32 AND NOT ANDROID)
    target_sources(my_application PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/magik.rc")
    add_custom_command(
      TARGET my_application POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_RUNTIME_DLLS:my_application> $<TARGET_FILE_DIR:my_application>
      COMMAND_EXPAND_LISTS
    )
endif()

set(ICON_SRC "${CMAKE_CURRENT_SOURCE_DIR}/ui/icon.png")
set(ICON_HDR "${CMAKE_CURRENT_BINARY_DIR}/generated/embedded_icon.hpp")

file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(READ "${ICON_SRC}" ICON_HEX HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," ICON_ARRAY "${ICON_HEX}")

file(WRITE "${ICON_HDR}"
"#pragma once\n"
"#include <cstddef>\n"
"inline constexpr unsigned char kEmbeddedIconPng[] = {\n"
"    ${ICON_ARRAY}\n"
"};\n"
"inline constexpr std::size_t kEmbeddedIconPngSize = sizeof(kEmbeddedIconPng);\n"
)

target_include_directories(my_application PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")