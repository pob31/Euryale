# This file is part of Euryale — https://github.com/pob31/Euryale
#
# Copyright (C) 2026 Pierre-Olivier Boulant
#
# Euryale is free software: you can redistribute it and/or modify it under the
# terms of the GNU General Public License as published by the Free Software
# Foundation, either version 3 of the License, or (at your option) any later
# version. Euryale is distributed in the hope that it will be useful, but
# WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
# or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License
# (LICENSE, at the repository root) for more details.
#
# SPDX-License-Identifier: GPL-3.0-or-later

# The root only sets things up, in order. Targets live in cmake/EuryaleThirdParty.cmake
# (everything vendor), lib/coordinator/ (plain C++20, no JUCE), src/ (the plugins) and tests/.
#
# Quick start:   cmake --preset vs    && cmake --build --preset vs-debug     (Windows)
#                cmake --preset dev   && cmake --build --preset dev-debug    (anywhere, Ninja)
#                ctest --preset vs-debug  (or dev-debug)

# JUCE's own floor, and Ubuntu 22.04's apt version.
cmake_minimum_required(VERSION 3.22)

# Before project(), or the first compiler probe has already picked a target. 11.0 is the
# first macOS with arm64 at all, so a universal binary could not go lower anyway.
if(CMAKE_HOST_APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
endif()

project(euryale VERSION 0.0.1 LANGUAGES C CXX)

# JUCE's Apple sources are Objective-C++.
if(APPLE)
    enable_language(OBJC OBJCXX)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Hidden everywhere: Euryale is a JUCE plugin that loads other plugins, many of them built
# with JUCE too, into one process. Nothing of ours may be found by their symbols.
#
# In every language. On macOS JUCE's modules are Objective-C++: with C++ alone hidden, nine
# hundred of JUCE's functions were shared with each hosted synth built on the same JUCE, which
# crashed as it loaded (2026-12-26). scripts/check-exports.sh watches over it.
foreach(_language IN ITEMS C CXX OBJC OBJCXX)
    set(CMAKE_${_language}_VISIBILITY_PRESET hidden)
endforeach()
unset(_language)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)

# The DLL runtime on every config, set before any third-party target exists, so that JUCE,
# the plugins and the tests agree.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")

list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake")

include(EuryaleOptions)
include(EuryaleThirdParty)

# enable_testing(), not include(CTest), which adds a dozen dashboard targets nobody uses.
if(EURYALE_BUILD_TESTS)
    enable_testing()
endif()

add_subdirectory(lib/coordinator)
add_subdirectory(src)

if(EURYALE_BUILD_TESTS)
    add_subdirectory(tests)
endif()

if(EURYALE_BUILD_SPIKES)
    if(NOT EURYALE_BUILD_TESTS)
        add_subdirectory(tests/synth)
    endif()
    add_subdirectory(spikes)
endif()
