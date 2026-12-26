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

#pragma once

#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

namespace euryale
{
    /*  SEVERAL CORES FOR ONE AUDIO BLOCK, with no lock and no memory asked for on the audio
        thread. run() gives the jobs out by an atomic counter and works on them itself: a worker
        that wakes late, or not at all, costs time and nothing else. It returns when all are done.

        spatcore's AudioParallelFor does the same with mutexes, which the PRD keeps off the audio
        thread. The claim word, count and index in one atomic, is taken from it: a worker left
        over from the last block can never pair a new index with an old count. */
    class RenderPool
    {
    public:
        using Job = void (*) (void* context, int index);

        RenderPool() = default;
        ~RenderPool()                               { stop(); }

        RenderPool (const RenderPool&) = delete;
        RenderPool& operator= (const RenderPool&) = delete;

        /** Not while run() may be called. `periodMs`: how long a block lasts. */
        void start (int workerCount, double periodMs);
        void stop();
        int size() const noexcept                   { return static_cast<int> (workers.size()); }

        /** One caller at a time. */
        void run (int count, Job job, void* context) noexcept;

        /** Workers worth having on this machine beside the audio thread, leaving cores to the DAW. */
        static int sensibleWorkerCount();

    private:
        void work() noexcept;

        std::vector<std::thread> workers;
        std::atomic<std::uint32_t> round { 0 };     // the workers sleep on this
        std::atomic<bool> closing { false };

        Job currentJob = nullptr;
        void* currentContext = nullptr;

        // Apart, so that the cores do not fight over one line of cache.
        [[maybe_unused]] char apartFromAbove[64] {};
        std::atomic<std::uint64_t> next { 0 };      // the count above, the next index below
        [[maybe_unused]] char apartFromNext[64] {};
        std::atomic<int> done { 0 };
    };
}
