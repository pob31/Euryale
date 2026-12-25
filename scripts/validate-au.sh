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

# The registrar caches the list of components; it restarts by itself.
killall -9 AudioComponentRegistrar 2>/dev/null || true
sleep 2

auval -v aumu EuWd PxBl
auval -v aumu EuMo PxBl
