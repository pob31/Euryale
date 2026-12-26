#!/usr/bin/env bash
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
#
# What each binary lets others see. A plugin that hosts plugins must share nothing: two copies of
# JUCE in one process that find each other's functions crash. Allowed: the entry points of the
# plugin formats, and the standard library's templates, some of which name a type of JUCE's.
#
#   Usage: scripts/check-exports.sh <binary>...        (macOS and Linux)
set -euo pipefail

# Names that BEGIN in one of these namespaces, once past the marks for tables and guards.
owned='^_+Z[A-Z]*(4juce|8euryale|9Steinberg)'
failed=0

for binary in "$@"; do
    if [ "$(uname -s)" = Darwin ]; then
        names=$(nm -gU "$binary" 2>/dev/null | awk '{ print $NF }')
    else
        names=$(nm -D --defined-only "$binary" 2>/dev/null | awk '{ print $NF }')
    fi

    count=$(printf '%s\n' "$names" | grep -c . || true)
    juce=$(printf '%s\n' "$names" | grep -cE "$owned" || true)

    if [ "$juce" -gt 0 ]; then
        echo "FAILED  $binary shows $count names, $juce of them JUCE's, Steinberg's or ours:"
        printf '%s\n' "$names" | grep -E "$owned" | head -5 | sed 's/^/        /'
        failed=1
    else
        echo "  ok  $binary shows $count names"
    fi
done

exit $failed
