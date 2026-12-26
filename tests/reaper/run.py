#!/usr/bin/env python3
# This file is part of Euryale. Copyright (C) 2026 Pierre-Olivier Boulant
# SPDX-License-Identifier: GPL-3.0-or-later
"""Euryale in REAPER, without a hand on the mouse: a chord, one note a channel.

Usage:   python tests/reaper/run.py <reaper> <folder of Euryale's .vst3s> <state> <output folder> [Wide|Multi-out]
Where:   <state> is what `euryale_play <synth.vst3> --save <state>` wrote.
Checks:  a render, and another after the project was saved and opened again: five channels
         sound, from the first tenth of a second on (give it a synth without a slow attack), and eleven are silent. The renders start
         at once, with the synth still loading: a bounce must wait for it. Needs numpy.

REAPER runs with settings of its own (-cfgfile): the user's are not touched. Windows only so far.
"""

import json
import os
import re
import struct
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy


def class_id(plugin: Path) -> str:
    text = (plugin / "Contents" / "Resources" / "moduleinfo.json").read_text(encoding="utf-8")
    text = re.sub(r",(\s*[}\]])", r"\1", text)          # it is JSON5: commas may trail
    classes = json.loads(text)["Classes"]
    return next(c["CID"] for c in classes if c["Category"] == "Audio Module Class")


def vstpreset(plugin: Path, state: bytes) -> bytes:
    """Steinberg's preset file, holding the component's state alone."""
    head = 48
    return (b"VST3" + struct.pack("<i", 1) + class_id(plugin).encode() + struct.pack("<q", head + len(state)) + state
            + b"List" + struct.pack("<i", 1) + b"Comp" + struct.pack("<qq", head, len(state)))


def read(path: Path) -> tuple[int, numpy.ndarray]:
    data, at, info, body = path.read_bytes(), 12, None, b""
    while at + 8 <= len(data):
        name, size = data[at:at + 4], struct.unpack("<I", data[at + 4:at + 8])[0]
        if name == b"fmt ":
            info = struct.unpack("<HHIIHH", data[at + 8:at + 24])
        elif name == b"data":
            body = data[at + 8:at + 8 + size]
        at += 8 + size + (size & 1)
    _, channels, rate, _, _, bits = info
    raw = numpy.frombuffer(body, numpy.uint8).reshape(-1, bits // 8)
    wide = numpy.zeros((len(raw), 4), numpy.uint8)
    wide[:, 4 - bits // 8:] = raw
    return rate, (wide.view("<i4").ravel() / 2.0 ** 31).reshape(-1, channels)


def verdict(path: Path) -> tuple[bool, str]:
    if not path.exists():
        return False, "no file"
    rate, frames = read(path)
    peaks = abs(frames).max(axis=0)
    early = abs(frames[:rate // 10]).max(axis=0)
    playing = [i + 1 for i in range(16) if peaks[i] > 1e-3]
    good = len(playing) == 5 and all(early[i - 1] > 0.1 * peaks[i - 1] for i in playing) and (peaks < 1e-6).sum() == 11
    return good, f"channels {playing}, in the first tenth {[round(float(20 * numpy.log10(early[i - 1] + 1e-9)), 1) for i in playing]} dB"


def run(reaper: str, plugins: Path, state: Path, out: Path, name: str) -> tuple[bool, str]:
    folder = out / name.replace(" ", "-")
    folder.mkdir(parents=True, exist_ok=True)
    for old in ("reaper.log", "first.wav", "reopened.wav", "chord.rpp"):
        (folder / old).unlink(missing_ok=True)
    preset = folder / "state.vstpreset"
    preset.write_bytes(vstpreset(plugins / f"{name}.vst3", state.read_bytes()))
    config = folder / "config" / "reaper.ini"
    config.parent.mkdir(exist_ok=True)
    config.write_text(f"[REAPER]\nvstpath64={plugins}\nverchk=0\nsplash=0\n"
                      "[audioconfig]\nmode=4\ndummy_srate=48000\ndummy_blocksize=512\n", encoding="utf-8")
    environment = dict(os.environ, EURYALE_OUT=folder.as_posix(), EURYALE_PLUGIN=f"VST3:{name}", EURYALE_PRESET=str(preset))
    process = subprocess.Popen([reaper, "-cfgfile", str(config), "-newinst", "-nosplash", str(Path(__file__).with_name("chord.lua"))], env=environment)
    try:
        process.wait(timeout=100)
    except subprocess.TimeoutExpired:
        process.kill()
    log = folder / "reaper.log"
    first, again = verdict(folder / "first.wav"), verdict(folder / "reopened.wav")
    text = [f"== {name}", log.read_text().strip() if log.exists() else "the script never ran", f"first:    {first[1]}", f"reopened: {again[1]}"]
    return first[0] and again[0], "\n".join(text)


def main() -> int:
    reaper, plugins, state, out = sys.argv[1], *(Path(p).resolve() for p in sys.argv[2:5])
    names = [f"Euryale {v}" for v in (sys.argv[5:] or ["Wide", "Multi-out"])]
    with ThreadPoolExecutor(2) as pool:
        results = list(pool.map(lambda name: run(reaper, plugins, state, out, name), names))
    print("\n".join(text for _, text in results))
    good = all(ok for ok, _ in results)
    print("PASS" if good else "FAIL")
    return 0 if good else 1


if __name__ == "__main__":
    sys.exit(main())
