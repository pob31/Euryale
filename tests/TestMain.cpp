/*
    This file is part of Euryale — https://github.com/pob31/Euryale

    Copyright (C) 2026 Pierre-Olivier Boulant

    Euryale is free software: you can redistribute it and/or modify it under the
    terms of the GNU General Public License as published by the Free Software
    Foundation, either version 3 of the License, or (at your option) any later
    version. Euryale is distributed in the hope that it will be useful, but
    WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
    or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License
    (LICENSE, at the repository root) for more details.

    SPDX-License-Identifier: GPL-3.0-or-later
*/

/*  The doctest entry point and the locale switch, after go.dot's tests/TestMain.cpp. The one
    file that defines DOCTEST_CONFIG_IMPLEMENT. */

#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include "TestSupport.h"

#include <juce_events/juce_events.h>

#include <clocale>
#include <cstdlib>
#include <iostream>
#include <new>
#include <string>
#include <string_view>
#include <vector>

namespace euryaletest
{
    static std::string appliedLocale { "C" };

    const std::string& appliedLocaleName() { return appliedLocale; }

    static thread_local int allocations = 0;
    int allocationsSoFar() noexcept { return allocations; }
}

void* operator new (std::size_t size)
{
    ++euryaletest::allocations;
    if (auto* memory = std::malloc (size > 0 ? size : 1)) return memory;
    throw std::bad_alloc();
}

void operator delete (void* memory) noexcept               { std::free (memory); }
void operator delete (void* memory, std::size_t) noexcept  { std::free (memory); }

int main (int argc, char** argv)
{
    // Once for the whole process: up and down around each case fails now and then on macOS.
    const juce::ScopedJuceInitialiser_GUI juceForTheWholeSuite;

    /*  --euryale-locale=<name> is ours; doctest would read an unknown argument as a filter,
        so it is taken out first. */
    static constexpr std::string_view flag { "--euryale-locale=" };
    std::vector<const char*> forwarded;

    for (int i = 0; i < argc; ++i)
    {
        const std::string_view argument { argv[i] };

        if (i == 0 || argument.substr (0, flag.size()) != flag)
        {
            forwarded.push_back (argv[i]);
            continue;
        }

        const std::string locale { argument.substr (flag.size()) };

        /*  A hard failure, not a skip: with the locale missing, the suite would run under C
            and report green. On Linux the prerequisite is `locale-gen fr_FR.UTF-8`. */
        if (std::setlocale (LC_ALL, locale.c_str()) == nullptr)
        {
            std::cerr << "FATAL: locale \"" << locale << "\" is not available on this system" << std::endl;
            return 2;
        }

        euryaletest::appliedLocale = locale;
    }

    doctest::Context context;
    context.applyCommandLine (static_cast<int> (forwarded.size()), forwarded.data());
    return context.run();
}
