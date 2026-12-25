#!/usr/bin/env python3
# This file is part of Euryale. Copyright (C) 2026 Pierre-Olivier Boulant
# SPDX-License-Identifier: GPL-3.0-or-later
"""Spike 1.2 in REAPER, without a hand on the mouse.

Usage:   python run.py <reaper executable> <folder holding the spike .vst3> <output folder> [VST3|AU]
         python run.py --read <output folder>        only reads the renders already there
On macOS give the application (/Applications/REAPER.app), and install the AUs first.
Produces: for each plugin, a render, a second render after saving and reopening, the
          plugin's own report, and a line saying which slot arrived on which channel.

REAPER runs with settings of its own (-cfgfile), so the user's are not touched: one folder
per plugin, the three at once. Needs numpy.
"""

from __future__ import annotations

import os
import shutil
import struct
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

try:
    import numpy
except ImportError:
    numpy = None        # the renders are then read elsewhere, with --read

PLUGINS = ["Euryale Spike Wide", "Euryale Spike Mono", "Euryale Spike Stereo"]
FREQUENCIES = [440.0 * 2 ** ((48 + 3 * slot - 69) / 12) for slot in range(16)]


def read_wav(path: Path) -> tuple[int, numpy.ndarray]:
    """The rate, and a quarter of a second from the middle, past the ramp: frames by channels."""
    data = path.read_bytes()
    at, channels, rate, bits, tag, body = 12, 0, 0, 0, 0, b""
    while at + 8 <= len(data):
        name, size = data[at:at + 4], struct.unpack("<I", data[at + 4:at + 8])[0]
        chunk = data[at + 8:at + 8 + size]
        if name == b"fmt ":
            tag, channels, rate, _, _, bits = struct.unpack("<HHIIHH", chunk[:16])
            if tag == 0xFFFE:
                tag = struct.unpack("<H", chunk[24:26])[0]
        elif name == b"data":
            body = chunk
        at += 8 + size + (size & 1)
    raw = numpy.frombuffer(body, numpy.uint8).reshape(-1, bits // 8)
    if tag == 3:
        samples = raw.copy().view("<f4").ravel().astype(float)
    else:
        wide = numpy.zeros((len(raw), 4), numpy.uint8)
        wide[:, 4 - bits // 8:] = raw
        samples = wide.view("<i4").ravel() / 2.0 ** 31
    frames = samples.reshape(-1, channels)
    return rate, frames[len(frames) // 2:][:rate // 4]


def verdict(path: Path) -> str:
    rate, frames = read_wav(path)
    time_axis = numpy.arange(len(frames)) / rate
    window = numpy.hanning(len(frames))[:, None]
    probes = numpy.exp(-2j * numpy.pi * numpy.outer(FREQUENCIES, time_axis))
    levels = 4 * abs(probes @ (window * frames)) / len(frames)        # slots by channels
    heard = ["+".join(str(slot + 1) for slot in numpy.flatnonzero(column > 0.001)) or "-" for column in levels.T]
    right = heard == [str(slot) for slot in range(1, 17)]
    return ("OK, slot n on channel n" if right else "WRONG") + ": " + " ".join(heard)


def run(reaper: str, plugins: Path, out: Path, plugin: str, kind: str) -> str:
    folder = out / plugin.replace(" ", "-")
    folder.mkdir(parents=True, exist_ok=True)
    for name in ("reaper.log", "report.txt", "first.wav", "reopened.wav", "spike.rpp"):
        (folder / name).unlink(missing_ok=True)

    # The dummy audio driver keeps REAPER
    # from asking for a device.
    config = folder / "config" / "reaper.ini"
    config.parent.mkdir(exist_ok=True)
    key = "vstpath64" if os.name == "nt" else "vstpath_arm64"
    device = os.environ.get("EURYALE_AUDIO_DEVICE", "")     # macOS has no dummy driver; nothing is played
    config.write_text("\n".join(["[REAPER]", f"{key}={plugins}", "verchk=0", "splash=0",
                                 f"coreaudiooutdevnew={device}", f"coreaudioindevnew={device}", "coreaudiobs=512",
                                 "[audioconfig]", "mode=4", "dummy_srate=48000", "dummy_blocksize=512", ""]), encoding="utf-8")

    # REAPER scans every installed plugin when its settings are new, and one that asks a
    # question stops it. The user's list of plugins already scanned spares that.
    cache = os.environ.get("EURYALE_REAPER_CACHE")
    for listed in Path(cache).glob("reaper-*plugins*.ini") if cache else []:
        shutil.copy(listed, config.parent)

    ours = {"EURYALE_PLUGIN": f"{kind}:{plugin}", "EURYALE_OUT": folder.as_posix(),
            "EURYALE_SPIKE_REPORT": str(folder / "report.txt")}
    script = Path(__file__).with_name("render.lua").resolve()
    started = time.time()
    arguments = ["-cfgfile", str(config), "-newinst", "-nosplash", str(script)]
    if reaper.endswith(".app"):
        # Through `open`, so that it runs in the logged-in session even when started over ssh.
        command = ["open", "-n", "-W", "-a", reaper]
        for name, value in ours.items():
            command += ["--env", f"{name}={value}"]
        command += ["--args", *arguments]
    else:
        command = [reaper, *arguments]
    process = subprocess.Popen(command, env=dict(os.environ, **ours))
    lines = []
    try:
        process.wait(timeout=45)
    except subprocess.TimeoutExpired:
        process.kill()
        if reaper.endswith(".app"):         # that was `open`; REAPER itself is known by our settings file
            subprocess.run(["pkill", "-f", str(config)], check=False)
        lines.append("REAPER did not finish: is a window waiting for a click?")
    lines.insert(0, f"== {plugin} ({time.time() - started:.0f} s)")
    return "\n".join(lines + read(folder))


def read(folder: Path) -> list[str]:
    log = folder / "reaper.log"
    lines = [log.read_text().strip() if log.exists() else "no log: the script never ran"]
    for name in ("first", "reopened"):
        wav = folder / f"{name}.wav"
        lines.append(f"{name}: {'no file' if not wav.exists() else 'rendered' if numpy is None else verdict(wav)}")
    return lines


def main() -> int:
    if sys.argv[1] == "--read":
        for folder in sorted(p for p in Path(sys.argv[2]).iterdir() if p.is_dir()):
            print(f"== {folder.name}", *read(folder), sep="\n")
        return 0

    kind = sys.argv[4] if len(sys.argv) > 4 else "VST3"
    reaper, plugins, out = sys.argv[1], Path(sys.argv[2]).resolve(), Path(sys.argv[3]).resolve()
    with ThreadPoolExecutor(3) as pool:
        for text in pool.map(lambda plugin: run(reaper, plugins, out, plugin, kind), PLUGINS):
            print(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
