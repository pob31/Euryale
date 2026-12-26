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

// Without JUCE's headers: the systems' own do not get along with them.

#include "Memory.h"

#if defined (_WIN32)
 #define NOMINMAX
 #define PSAPI_VERSION 2        // in kernel32, no library to link
 #include <windows.h>
 #include <psapi.h>
#elif defined (__APPLE__)
 #include <mach/mach.h>
#else
 #include <fstream>
 #include <unistd.h>
#endif

namespace euryale
{
    double processMemoryMB()
    {
       #if defined (_WIN32)
        PROCESS_MEMORY_COUNTERS_EX info {};
        GetProcessMemoryInfo (GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*> (&info), sizeof (info));
        return static_cast<double> (info.PrivateUsage) / 1048576.0;
       #elif defined (__APPLE__)
        task_vm_info_data_t info {};
        mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
        task_info (mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t> (&info), &count);
        return static_cast<double> (info.phys_footprint) / 1048576.0;
       #else
        std::ifstream file ("/proc/self/statm");
        double total = 0.0, resident = 0.0;
        file >> total >> resident;
        return resident * static_cast<double> (sysconf (_SC_PAGESIZE)) / 1048576.0;
       #endif
    }
}
