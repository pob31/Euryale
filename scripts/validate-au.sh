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
# Validates both Audio Units with Apple's auval, which only sees installed components: the
# two are copied into the user's Components folder for the run and taken out afterwards.
# Not over ssh: auval then asks another registrar, which does not see user components. Run it
# from a terminal on the Mac itself, or let CI do it.
# Refuses to run if a Euryale AU is already installed there, rather than replace it.
#
#   Usage: scripts/validate-au.sh <build>/src/plugin <config>
set -euo pipefail

BUILT="$1"
CONFIG="$2"
INSTALLED="$HOME/Library/Audio/Plug-Ins/Components"
NAMES=("Euryale Wide" "Euryale Multi-out")

for name in "${NAMES[@]}"; do
    if [ -e "$INSTALLED/$name.component" ]; then
        echo "error: $INSTALLED/$name.component is already installed; remove it first" >&2
        exit 1
    fi
done

cleanup() {
    for name in "${NAMES[@]}"; do rm -rf "${INSTALLED:?}/$name.component"; done
}
trap cleanup EXIT

mkdir -p "$INSTALLED"
cp -R "$BUILT/euryale_wide_artefacts/$CONFIG/AU/Euryale Wide.component" "$INSTALLED/"
cp -R "$BUILT/euryale_multiout_artefacts/$CONFIG/AU/Euryale Multi-out.component" "$INSTALLED/"

# A fresh build is signed by the linker alone, which leaves the bundle unsealed; the
# registrar then ignores it, and remembers.
for name in "${NAMES[@]}"; do codesign --force --deep --sign - "$INSTALLED/$name.component"; done

# The registrar caches the list of components. On a CI runner it is restarted; on somebody's
# own Mac it is left alone, and notices the new files by itself within a few seconds.
if [ -n "${CI:-}" ]; then killall -9 AudioComponentRegistrar 2>/dev/null || true; fi

for _ in 1 2 3 4 5 6 7 8 9 10; do
    found=$(auval -a 2>/dev/null | grep -cE "aumu +(EuWd|EuMo) +PxBl" || true)
    if [ "$found" -ge 2 ]; then break; fi
    sleep 2
done

auval -v aumu EuWd PxBl
auval -v aumu EuMo PxBl
