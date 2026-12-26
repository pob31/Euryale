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

// On its own, because it brings the system's headers, which do not get along with JUCE's.
#include <spatcore/rt/RtThreadPriority.h>

bool makeThisAnAudioThread (double periodMs);

/** What a DAW gives its audio thread: "Pro Audio" on Windows, and the like elsewhere. */
bool makeThisAnAudioThread (double periodMs)
{
    return spatcore::rt::setCurrentThreadAudioPriority (periodMs, periodMs * 0.8);
}
