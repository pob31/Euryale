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

// Without JUCE: spatcore's header brings the system's own.

#include "RenderPool.h"

#include <spatcore/rt/RtThreadPriority.h>

#include <algorithm>

#if defined (_M_X64) || defined (__x86_64__)
 #include <immintrin.h>
#endif

namespace euryale
{
    namespace
    {
        void rest() noexcept
        {
           #if defined (_M_X64) || defined (__x86_64__)
            _mm_pause();
           #elif defined (__aarch64__) && ! defined (_MSC_VER)
            __asm__ __volatile__ ("yield");
           #endif
        }

        /** Numbers too small to hear can slow a synth down a hundredfold; the audio thread has
            them flushed to nought (juce::ScopedNoDenormals), and so must every thread here. */
        void flushDenormals() noexcept
        {
           #if defined (_M_X64) || defined (__x86_64__)
            _mm_setcsr (_mm_getcsr() | 0x8040);
           #elif defined (__aarch64__) && ! defined (_MSC_VER)
            std::uint64_t mode = 0;
            __asm__ __volatile__ ("mrs %0, fpcr" : "=r" (mode));
            mode |= std::uint64_t { 1 } << 24;
            __asm__ __volatile__ ("msr fpcr, %0" : : "r" (mode));
           #endif
        }
    }

    int RenderPool::sensibleWorkerCount()
    {
        return std::clamp (static_cast<int> (std::thread::hardware_concurrency()) / 2 - 1, 0, 3);
    }

    void RenderPool::start (int workerCount, double periodMs)
    {
        stop();
        closing = false;

        for (int i = 0; i < workerCount; ++i)
            workers.emplace_back ([this, periodMs]
            {
                spatcore::rt::setCurrentThreadAudioPriority (periodMs, periodMs * 0.8);
                flushDenormals();

                // stop() sets `closing` and then moves the round on. Read in the other order here,
                // before every sleep: a worker that missed the move cannot miss the reason for it.
                for (auto seen = round.load(); ! closing;)
                {
                    round.wait (seen);
                    seen = round.load();

                    if (! closing)
                        work();
                }
            });
    }

    void RenderPool::stop()
    {
        closing = true;
        ++round;
        round.notify_all();

        for (auto& worker : workers)
            worker.join();

        workers.clear();
    }

    void RenderPool::work() noexcept
    {
        for (;;)
        {
            const auto claim = next.fetch_add (1, std::memory_order_acq_rel);
            const auto index = static_cast<std::uint32_t> (claim), count = static_cast<std::uint32_t> (claim >> 32);

            if (index >= count)
                return;

            currentJob (currentContext, static_cast<int> (index));
            done.fetch_add (1, std::memory_order_release);
        }
    }

    void RenderPool::run (int count, Job job, void* context) noexcept
    {
        if (count <= 0)
            return;

        if (workers.empty() || count == 1)
        {
            for (int i = 0; i < count; ++i)
                job (context, i);
            return;
        }

        // The word goes last: a worker still looking for work takes a job the moment it changes.
        currentJob = job;
        currentContext = context;
        done.store (0, std::memory_order_relaxed);
        next.store (static_cast<std::uint64_t> (count) << 32, std::memory_order_release);
        round.fetch_add (1);
        round.notify_all();

        work();

        // Only jobs that a worker has begun are left. A rest, then, rather than a sleep; past some
        // fifty microseconds the core is offered to whoever may be waiting for it.
        for (int turns = 0; done.load (std::memory_order_acquire) < count; ++turns)
        {
            if (turns < 2000)  rest();
            else               std::this_thread::yield();
        }
    }
}
