# Euryale

Euryale, the gorgon who wailed: a plugin that hosts a synth and gives every note its own place in space.

It loads several copies of one synth, sends each note to its own copy, and gives each copy its own output channel. A spatialiser such as [WFS-DIY](https://github.com/pob31/WFS-DIY) can then place every note as a separate source.

**Status:** early. It loads a VST3 synth in 8 or 16 copies and plays each note on its own output. Sessions saved now may not open in later versions. See the [requirements](<docs/Euryale per-note spatial synth host PRD.md>) and the [phase 1 plan](<docs/Euryale devplan phase 1.md>).

| Plugin | Outputs |
| --- | --- |
| Euryale Wide | one bus of 16 channels, for hosts with multichannel tracks such as Reaper. Also a standalone app |
| Euryale Multi-out | 16 separate outputs, for Live, Logic and others |

VST3 on Windows, macOS and Linux, and Audio Unit on macOS.

## Building

CMake 3.22 or later, a C++20 compiler, and the submodules:

```
git clone https://github.com/pob31/Euryale.git
cd Euryale
git submodule update --init
```

| Where | Configure, build, test |
| --- | --- |
| Windows, with Visual Studio | `cmake --preset vs`, `cmake --build --preset vs-debug`, `ctest --preset vs-debug` |
| macOS, Linux (Ninja) | `cmake --preset dev`, `cmake --build --preset dev-debug`, `ctest --preset dev-debug` |

The tests run twice, under `C` and under the French locale, and fail if that locale is missing (`sudo locale-gen fr_FR.UTF-8` on Debian and Ubuntu). On Linux, [ci.yml](.github/workflows/ci.yml) lists the packages JUCE needs. The plugins land in `build/<preset>/src/plugin/`.

`euryale_play <synth.vst3>`, in `build/<preset>/tests/`, plays a chord through the plugin with any synth and says what arrived on each output.

## Licence

GPL-3.0-or-later, see [LICENSE](LICENSE). Copyright (C) 2026 Pierre-Olivier Boulant. Third-party code is listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
