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

# The one file that knows JUCE and spatcore exist. Its shape is OSCQuery-Automation-plugin's
# cmake/OqaThirdParty.cmake (at bc1ab9c), cut down to what this project has.
#
# Targets defined here:
#
#   euryale::juce_config  INTERFACE  the JUCE switches, C++20 and the MSVC flags. Linked by
#                                    everything that compiles JUCE code, the plugins
#                                    included, so the switches are stated once.
#   euryale::deps         INTERFACE  euryale::juce_config plus JUCE's and spatcore's headers,
#                                    and nothing that compiles code.
#   euryale::warnings     INTERFACE  the warning policy; our targets only.
#   euryale_juce          STATIC     JUCE's module sources, compiled once, for the tests. A
#                                    plugin gets its own JUCE from juce_add_plugin.

# ---------------------------------------------------------------------------
# 1. JUCE
# ---------------------------------------------------------------------------
add_subdirectory("${CMAKE_SOURCE_DIR}/ThirdParty/JUCE" juce)

# ---------------------------------------------------------------------------
# 2. spatcore - headers only, and deliberately no add_subdirectory()
# ---------------------------------------------------------------------------
# As go.dot does. Its own CMakeLists builds GPU backends and compiles JUCE's modules again;
# the headers used here need neither. Included as <spatcore/rt/RtTripleBuffer.h>, through the
# ThirdParty include root below. spatcore and this repository each pin a JUCE, so compile a
# header here (tests/SpatcoreTests.cpp) before depending on it.

# ---------------------------------------------------------------------------
# 3. euryale::juce_config - the switches, stated once
# ---------------------------------------------------------------------------
add_library(euryale_juce_config INTERFACE)
add_library(euryale::juce_config ALIAS euryale_juce_config)

target_compile_features(euryale_juce_config INTERFACE cxx_std_20)

target_compile_definitions(euryale_juce_config INTERFACE
    JUCE_WEB_BROWSER=0              # no webkit on Linux, no WebView2 on Windows
    JUCE_USE_CURL=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1

    # The VST3 class ID is derived differently under each value of this switch, so it is
    # part of the plugins' identity and never changes once a session has saved one.
    JUCE_VST3_CAN_REPLACE_VST2=0)

if(MSVC)
    # /bigobj: JUCE attaches it to a few of its own modules only. /utf-8: our sources are
    # UTF-8 and MSVC reads them in the system codepage without it.
    target_compile_options(euryale_juce_config INTERFACE /bigobj /utf-8)
endif()

# ---------------------------------------------------------------------------
# 4. euryale::deps - headers, and the definitions JUCE's module targets carry
# ---------------------------------------------------------------------------
add_library(euryale_deps INTERFACE)
add_library(euryale::deps ALIAS euryale_deps)

target_link_libraries(euryale_deps INTERFACE euryale::juce_config juce::juce_recommended_config_flags)

# SYSTEM, so vendor warnings never meet -Werror on our code.
target_include_directories(euryale_deps SYSTEM INTERFACE
    "${CMAKE_SOURCE_DIR}/ThirdParty/JUCE/modules"
    "${CMAKE_SOURCE_DIR}/ThirdParty")

# Restated because euryale_juce links the modules PRIVATE, so their own usage requirements
# reach no consumer.
target_compile_definitions(euryale_deps INTERFACE
    JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1
    $<$<CONFIG:Debug>:DEBUG=1>
    $<$<CONFIG:Debug>:_DEBUG=1>
    $<$<NOT:$<CONFIG:Debug>>:NDEBUG=1>
    $<$<NOT:$<CONFIG:Debug>>:_NDEBUG=1>
    $<$<PLATFORM_ID:Linux>:LINUX=1>
    JUCE_MODULE_AVAILABLE_juce_core=1
    JUCE_MODULE_AVAILABLE_juce_events=1
    JUCE_MODULE_AVAILABLE_juce_data_structures=1
    JUCE_MODULE_AVAILABLE_juce_graphics=1
    JUCE_MODULE_AVAILABLE_juce_gui_basics=1
    JUCE_MODULE_AVAILABLE_juce_gui_extra=1
    JUCE_MODULE_AVAILABLE_juce_audio_basics=1
    JUCE_MODULE_AVAILABLE_juce_audio_formats=1
    JUCE_MODULE_AVAILABLE_juce_audio_processors=1)

# ---------------------------------------------------------------------------
# 5. euryale::warnings - our code only
# ---------------------------------------------------------------------------
add_library(euryale_warnings INTERFACE)
add_library(euryale::warnings ALIAS euryale_warnings)

target_link_libraries(euryale_warnings INTERFACE juce::juce_recommended_warning_flags)

if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    # GCC warns on the #pragma clang / #pragma warning lines JUCE puts in its headers.
    target_compile_options(euryale_warnings INTERFACE -Wno-unknown-pragmas)
endif()

if(EURYALE_WARNINGS_AS_ERRORS)
    target_compile_options(euryale_warnings INTERFACE
        $<$<CXX_COMPILER_ID:MSVC>:/WX>
        $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Werror>)
endif()

# ---------------------------------------------------------------------------
# 6. euryale_juce - the module sources, compiled once, for the tests
# ---------------------------------------------------------------------------
# JUCE's module targets are INTERFACE libraries whose sources are the module .cpp files, so
# linking them PRIVATE is what compiles them, here and only here.
if(EURYALE_BUILD_TESTS)
    add_library(euryale_juce STATIC)
    set_target_properties(euryale_juce PROPERTIES POSITION_INDEPENDENT_CODE ON)

    target_link_libraries(euryale_juce
        PUBLIC  euryale::deps
        PRIVATE juce::juce_audio_processors juce::juce_audio_formats)

    # Hosting as in the plugins. The modal loops are the tests' alone: they run the message loop
    # for a moment at a time. In a plugin they are off, JUCE's default: one inside a host is a hang.
    target_compile_definitions(euryale_juce PUBLIC JUCE_PLUGINHOST_VST3=1 JUCE_MODAL_LOOPS_PERMITTED=1)
endif()
