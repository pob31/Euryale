# Third-Party Notices

Euryale uses the third-party code below, all of it through submodules under `ThirdParty/`. Each section names its submodule and the commit it is pinned at. `scripts/check-pins.py` fails CI when the two disagree.

---

## JUCE Framework

- **Website**: https://juce.com
- **Submodule**: `ThirdParty/JUCE`
- **Version**: 9.0.6, commit `654bdbc7a9db0dae90849b44abe91f339e9f0768` (the commit WFS-DIY pins)
- **Licence**: AGPLv3 or commercial JUCE Licence
- **Copyright**: Raw Material Software Limited

Used under the [AGPLv3](https://www.gnu.org/licenses/agpl-3.0.en.html), which is compatible with this project's GPLv3. JUCE bundles further dependencies with their own licences; `ThirdParty/JUCE/LICENSE.md` lists them.

---

## VST3 SDK (inside JUCE)

- **Website**: https://github.com/steinbergmedia/vst3sdk
- **Version**: as bundled by JUCE, under `modules/juce_audio_processors_headless/format_types/VST3_SDK/`
- **Licence**: MIT
- **Copyright**: Steinberg Media Technologies GmbH

VST is a trademark of Steinberg Media Technologies GmbH.

---

## spatcore

- **Website**: https://github.com/pob31/spatcore
- **Submodule**: `ThirdParty/spatcore`
- **Version**: commit `3aba869cd23f1e6c5e6c1a978623eec3311fa9e9` (the commit WFS-DIY pins)
- **Licence**: GPL-3.0-or-later
- **Copyright**: Pierre-Olivier Boulant

Headers only; its own build is not used.

---

## doctest

- **Website**: https://github.com/doctest/doctest
- **Submodule**: `ThirdParty/doctest`
- **Version**: 2.5.3, commit `2d0a9359a60c51affe2a9bebb1be1dca47868151`
- **Licence**: MIT
- **Copyright**: Viktor Kirilov

In the tests only. It reaches no plugin.
