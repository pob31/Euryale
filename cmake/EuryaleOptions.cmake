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

# Every option() of the build, in one place.

option(EURYALE_BUILD_TESTS "Build the test suites" ON)

# Off by default: each spike compiles JUCE again, and nothing depends on them.
option(EURYALE_BUILD_SPIKES "Build the throwaway programs of spikes/, and the test synth" OFF)

# Reaches euryale::warnings only, which is linked to our own targets and never to vendor
# sources, so a JUCE header warning under a future compiler cannot redden the build.
option(EURYALE_WARNINGS_AS_ERRORS "Treat warnings in this project's own code as errors" OFF)

# The French locale the suite runs a second time under: everything that serialises numbers
# runs under fr_FR as well as C. The Windows UCRT spells it "fr-FR", glibc and macOS
# "fr_FR.UTF-8"; this is the one place that difference is allowed to exist.
if(WIN32)
    set(_euryale_locale_fr_default "fr-FR")
else()
    set(_euryale_locale_fr_default "fr_FR.UTF-8")
endif()
set(EURYALE_LOCALE_FR "${_euryale_locale_fr_default}" CACHE STRING
    "Name of the French locale as this platform's setlocale() spells it")
unset(_euryale_locale_fr_default)
