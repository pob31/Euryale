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

# The coordinator: which slot a note uses, and where it belongs. Plain C++20 and NO JUCE, so
# it runs in tests without a DAW and any other application can use it. Its test executable
# links nothing else, which is what proves it. Includes as <coordinator/...>.
#
# Stage 1.3 of the development plan fills it. Until then it holds the shared types and the
# random generator, whose results must be the same on every platform.

add_library(euryale_coordinator INTERFACE)
add_library(euryale::coordinator ALIAS euryale_coordinator)

target_compile_features(euryale_coordinator INTERFACE cxx_std_20)
target_include_directories(euryale_coordinator INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}")

if(EURYALE_BUILD_TESTS)
    add_subdirectory(tests)
endif()
