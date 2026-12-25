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
#   Coordinator   MIDI in, commands to a NoteEngine out. Notes, pedal, MPE, slots, stealing
#   Layout        the rules that turn notes into places
#   NoteEngine    what the coordinator asks of any engine: hosted copies or a built-in synth
#   Random        the generator behind the seeds; its results are part of saved sessions

add_library(euryale_coordinator STATIC
    coordinator/Coordinator.h
    coordinator/Coordinator.cpp
    coordinator/Layout.h
    coordinator/Layout.cpp
    coordinator/NoteEngine.h
    coordinator/Random.h
    coordinator/Settings.h
    coordinator/Types.h)
add_library(euryale::coordinator ALIAS euryale_coordinator)

target_compile_features(euryale_coordinator PUBLIC cxx_std_20)
target_include_directories(euryale_coordinator PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(euryale_coordinator PRIVATE euryale::warnings)
set_target_properties(euryale_coordinator PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(MSVC)
    target_compile_options(euryale_coordinator PRIVATE /utf-8)
endif()

if(EURYALE_BUILD_TESTS)
    add_subdirectory(tests)
endif()
