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

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "Allocations.h"

#include <cstdlib>
#include <new>

static thread_local int allocations = 0;

int allocationsSoFar() noexcept { return allocations; }

void* operator new (std::size_t size)
{
    ++allocations;
    if (auto* memory = std::malloc (size > 0 ? size : 1)) return memory;
    throw std::bad_alloc();
}

void operator delete (void* memory) noexcept               { std::free (memory); }
void operator delete (void* memory, std::size_t) noexcept  { std::free (memory); }
