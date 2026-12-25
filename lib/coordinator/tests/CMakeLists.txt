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

# No JUCE on this line, on purpose: see ../CMakeLists.txt.
add_executable(euryale_coordinator_tests
    Main.cpp
    Allocations.h
    FakeEngine.h
    AllocatorTests.cpp
    LayoutTests.cpp
    MpeTests.cpp
    RandomTests.cpp
    StressTests.cpp)

target_include_directories(euryale_coordinator_tests SYSTEM PRIVATE "${CMAKE_SOURCE_DIR}/ThirdParty/doctest")
target_link_libraries(euryale_coordinator_tests PRIVATE euryale::coordinator euryale::warnings)

if(MSVC)
    target_compile_options(euryale_coordinator_tests PRIVATE /utf-8)
endif()

add_test(NAME coordinator COMMAND euryale_coordinator_tests)
