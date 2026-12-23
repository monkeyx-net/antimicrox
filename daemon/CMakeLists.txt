## antimicrox Gamepad to KB+M event mapper
## Copyright (C) 2015 Travis Nickles <nickles.travis@gmail.com>
## Copyright (C) 2020 Jagoda Górska <juliagoda.pl@protonmail.com>
## Copyright (C) 2020 Paweł Kotiuk <kotiuk@zohomail.eu>
##
## This program is free software: you can redistribute it and/or modify
## it under the terms of the GNU General Public License as published by
## the Free Software Foundation, either version 3 of the License, or
## (at your option) any later version.
##
## This program is distributed in the hope that it will be useful,
## but WITHOUT ANY WARRANTY; without even the implied warranty of
## MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
## GNU General Public License for more details.
##
## You should have received a copy of the GNU General Public License
## along with this program.  If not, see <http://www.gnu.org/licenses/>.

# Mapper without graphical interface. It does not need Qt and can be built
# on its own ("cmake -S daemon -B build") or as a part of the whole project
# (BUILD_DAEMON option).

cmake_minimum_required(VERSION 3.12)
project(antimicroxd CXX)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "antimicroxd needs uinput and is available only for Linux")
endif()

get_filename_component(ANTIMICROX_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(DAEMON_STANDALONE TRUE)

    if(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
        set(CMAKE_INSTALL_PREFIX "/usr" CACHE PATH "Installation prefix" FORCE)
    endif()
    if(NOT CMAKE_BUILD_TYPE)
        set(CMAKE_BUILD_TYPE Release CACHE STRING "Type of build" FORCE)
    endif()

    option(WITH_TESTS "Build tests" OFF)
    option(INSTALL_UINPUT_UDEV_RULES "Install udev rules allowing users to use uinput without root permissions." ON)

    # Use the version of the main application
    file(STRINGS "${ANTIMICROX_ROOT}/CMakeLists.txt" VERSION_LINES REGEX "^set\\(ANTIMICROX_(MAJOR|MINOR|PATCH)_VERSION")
    string(REGEX REPLACE ".*MAJOR_VERSION ([0-9]+).*MINOR_VERSION ([0-9]+).*PATCH_VERSION ([0-9]+).*" "\\1.\\2.\\3"
        DAEMON_VERSION "${VERSION_LINES}")
else()
    set(DAEMON_STANDALONE FALSE)
    set(DAEMON_VERSION "${ANTIMICROX_MAJOR_VERSION}.${ANTIMICROX_MINOR_VERSION}.${ANTIMICROX_PATCH_VERSION}")
endif()

include(GNUInstallDirs)
# CONFIG skips the module of the main project. Distributions which do not
# provide CMake files have pkg-config files.
find_package(SDL2 CONFIG QUIET)
if(TARGET SDL2::SDL2)
    set(DAEMON_SDL2 SDL2::SDL2)
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(DAEMON_SDL2_PKG REQUIRED IMPORTED_TARGET sdl2)
    set(DAEMON_SDL2 PkgConfig::DAEMON_SDL2_PKG)
endif()

option(BUNDLED_SDL "Link a static SDL, but prefer the one of the system at runtime" OFF)
if(BUNDLED_SDL)
    if(NOT TARGET SDL2::SDL2-static)
        message(FATAL_ERROR "BUNDLED_SDL needs a static SDL2")
    endif()
    set(DAEMON_SDL2 SDL2::SDL2-static)
endif()

find_package(pugixml CONFIG QUIET)
if(TARGET pugixml::pugixml)
    set(DAEMON_PUGIXML pugixml::pugixml)
elseif(TARGET pugixml)
    set(DAEMON_PUGIXML pugixml)
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(DAEMON_PUGIXML_PKG REQUIRED IMPORTED_TARGET pugixml)
    set(DAEMON_PUGIXML PkgConfig::DAEMON_PUGIXML_PKG)
endif()

add_library(antimicroxd_core STATIC
    src/app.cpp
    src/button.cpp
    src/context.cpp
    src/device.cpp
    src/gptkconfig.cpp
    src/gptkdevice.cpp
    src/grab.cpp
    src/keymap.cpp
    src/log.cpp
    src/mouse.cpp
    src/process.cpp
    src/profile.cpp
    src/sdl.cpp
    src/virtualpad.cpp
)
target_include_directories(antimicroxd_core PUBLIC src)
target_compile_definitions(antimicroxd_core PUBLIC SDL_MAIN_HANDLED)
if(BUNDLED_SDL)
    target_compile_definitions(antimicroxd_core PRIVATE ANTIMICROX_BUNDLED_SDL)
endif()
target_link_libraries(antimicroxd_core PUBLIC ${DAEMON_SDL2} ${DAEMON_PUGIXML} ${CMAKE_DL_LIBS})
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 9)
    target_link_libraries(antimicroxd_core PUBLIC stdc++fs)
endif()

add_executable(antimicroxd src/main.cpp src/traceoutput.cpp src/uinput.cpp src/uinputoutput.cpp src/uinputpad.cpp)
target_link_libraries(antimicroxd PRIVATE antimicroxd_core)
target_compile_definitions(antimicroxd PRIVATE
    ANTIMICROX_VERSION="${DAEMON_VERSION}"
    ANTIMICROX_MAPPINGS="${CMAKE_INSTALL_FULL_DATAROOTDIR}/antimicrox/gamecontrollerdb.txt"
)

foreach(DAEMON_TARGET antimicroxd_core antimicroxd)
    set_target_properties(${DAEMON_TARGET} PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
    target_compile_options(${DAEMON_TARGET} PRIVATE -Wall -Wextra)
endforeach()

install(TARGETS antimicroxd DESTINATION "${CMAKE_INSTALL_BINDIR}")

# The main project already installs these files
if(DAEMON_STANDALONE)
    install(FILES "${ANTIMICROX_ROOT}/share/gamecontrollerdb_linux.txt"
        DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/antimicrox/" RENAME gamecontrollerdb.txt)
    install(FILES "${ANTIMICROX_ROOT}/share/LICENSE_SDL_GameControllerDB"
        DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/antimicrox/")
    if(INSTALL_UINPUT_UDEV_RULES)
        install(FILES "${ANTIMICROX_ROOT}/other/60-antimicrox-uinput.rules" DESTINATION "/usr/lib/udev/rules.d/")
    endif()
endif()

if(WITH_TESTS)
    enable_testing()
    add_executable(antimicroxd_tests tests/tests.cpp)
    set_target_properties(antimicroxd_tests PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
    target_link_libraries(antimicroxd_tests PRIVATE antimicroxd_core)
    add_test(NAME antimicroxd COMMAND antimicroxd_tests)
endif()
