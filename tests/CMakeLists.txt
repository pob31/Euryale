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

# What needs JUCE, with no DAW. The coordinator's own tests are in lib/coordinator/tests.

add_subdirectory(synth)

get_property(EURYALE_PLUGIN_SOURCES GLOBAL PROPERTY EURYALE_PLUGIN_SOURCES)

# The plugin's own code, compiled once for the two executables below.
add_library(euryale_under_test STATIC ${EURYALE_PLUGIN_SOURCES})
target_include_directories(euryale_under_test PUBLIC "${CMAKE_SOURCE_DIR}/src")
target_compile_definitions(euryale_under_test PUBLIC EURYALE_VERSION_STRING="${PROJECT_VERSION}")
target_link_libraries(euryale_under_test PUBLIC euryale::coordinator euryale_juce PRIVATE euryale::warnings)

# One executable, run twice: once under C, once under French (EURYALE_LOCALE_FR).
add_executable(euryale_tests
    TestMain.cpp
    TestSupport.h
    EngineTests.cpp
    LocaleTests.cpp
    PluginTests.cpp
    SpatcoreTests.cpp
    synth/TestSynth.h)

target_include_directories(euryale_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_include_directories(euryale_tests SYSTEM PRIVATE "${CMAKE_SOURCE_DIR}/ThirdParty/doctest")
target_compile_definitions(euryale_tests PRIVATE EURYALE_LOCALE_FR="${EURYALE_LOCALE_FR}")
target_link_libraries(euryale_tests PRIVATE euryale_under_test euryale::warnings)

add_test(NAME plugin.C     COMMAND euryale_tests --euryale-locale=C)
add_test(NAME plugin.fr_FR COMMAND euryale_tests --euryale-locale=${EURYALE_LOCALE_FR})

# A host without a DAW: scans a real VST3, loads it in the whole plugin, plays a chord in real
# time from a thread of its own, and checks where the notes arrive. By hand, with any synth:
#   euryale_play "C:/Program Files/Common Files/VST3/Equator2.vst3" --write chord.wav
add_executable(euryale_play play/Main.cpp play/RealTime.cpp)
target_link_libraries(euryale_play PRIVATE euryale_under_test euryale::warnings)
add_dependencies(euryale_play euryale_scan euryale_testsynth_VST3)
add_custom_command(TARGET euryale_play POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:euryale_scan>" "$<TARGET_FILE_DIR:euryale_play>/")

get_target_property(EURYALE_TESTSYNTH_VST3 euryale_testsynth_VST3 JUCE_PLUGIN_ARTEFACT_FILE)
add_test(NAME host.testsynth COMMAND euryale_play "${EURYALE_TESTSYNTH_VST3}" --exact)
set_tests_properties(host.testsynth PROPERTIES TIMEOUT 150)
