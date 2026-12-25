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
# One executable, run twice: once under C, once under French (EURYALE_LOCALE_FR).

get_property(EURYALE_PLUGIN_SOURCES GLOBAL PROPERTY EURYALE_PLUGIN_SOURCES)

add_executable(euryale_tests
    TestMain.cpp
    TestSupport.h
    LocaleTests.cpp
    PluginTests.cpp
    SpatcoreTests.cpp
    ${EURYALE_PLUGIN_SOURCES})

target_include_directories(euryale_tests PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_include_directories(euryale_tests SYSTEM PRIVATE "${CMAKE_SOURCE_DIR}/ThirdParty/doctest")

target_compile_definitions(euryale_tests PRIVATE
    EURYALE_VERSION_STRING="${PROJECT_VERSION}"
    EURYALE_LOCALE_FR="${EURYALE_LOCALE_FR}")

target_link_libraries(euryale_tests PRIVATE euryale::coordinator euryale_juce euryale::warnings)

add_test(NAME plugin.C     COMMAND euryale_tests --euryale-locale=C)
add_test(NAME plugin.fr_FR COMMAND euryale_tests --euryale-locale=${EURYALE_LOCALE_FR})
