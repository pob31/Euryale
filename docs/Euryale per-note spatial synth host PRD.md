# Euryale: per-note spatial synth host PRD

25 Dec 2026 · @Pierre-Olivier Boulant

## Summary

Euryale is a plugin that hosts several copies of one synth, sends each note to its own copy, and gives each copy its own output channel. A spatialiser such as WFS-DIY can then place every note as a separate source. Synths normally sum their voices to stereo, which makes this impossible downstream.

| Version | What it adds |
| --- | --- |
| V1 | Hosted VST3 synth, fixed output slots, pitch / sequence / shuffle / random layouts, MPE passed through |
| V2 | Moving sources: positions sent over OSC, driven by layouts and MPE gestures |
| V3 | A built-in synth where position is a modulation source and destination |

### Goals

- Any VST3 synth becomes a per-note multichannel instrument, with no change to the synth.
- It works in any DAW that can route MIDI to a multichannel or multi-output instrument, and in Go.dot.
- A saved session or cue replays identically, shuffle and random included.
- V1 is useful without any OSC: slots can feed spatialiser inputs or loudspeakers directly.

### Out of scope for V1

- Rendering or panning: the plugin outputs sources, never a speaker mix.
- AAX and AUv3 builds, and hosting CLAP or AU synths.
- Multitimbral synths and external hardware as targets. The engine interface leaves room for both.

## Architecture

The coordinator is the product. It decides which slot a note uses and where it belongs, and knows nothing about the synth behind the interface.

![Diagram: One coordinator drives any engine behind the same interface (signal and control flow, with the version each part arrives in)](images/chart-326346f06355257b.png)

+ MIDI in · Notes, controllers and MPE from the DAW or Go.dot
+ Coordinator (highlighted) · Allocator: finds a free slot, tracks tails, steals when full · Layout: pitch, sequence, shuffle or random
+ Position sender · OSC, with lookahead · V2
+ Engine interface
  + Hosted copies · N × one VST3 · V1
  + Multitimbral · One part per slot · Later
  + Built-in synth · Several per note · V3
+ Output buses · One mono channel per slot, as one wide bus or separate buses
+ Spatialiser · WFS-DIY, XOA, any other renderer, or loudspeakers directly
+ MIDI in → Coordinator
+ Coordinator → Engine interface
+ Engine interface → Output buses
+ Output buses → Spatialiser
+ Coordinator → Position sender
+ Position sender → Spatialiser

### Terms

| Term | Meaning |
| --- | --- |
| Note | One MIDI note, from note-on until its tail is silent |
| Source | One mono signal with a place in space. A note owns one source in V1 and V2, one or more in V3 |
| Slot | One output channel. It carries one source at a time |
| Instance | One loaded copy of the hosted synth, tied to one slot |
| Layout | The rule that turns notes into places |

**Allocate slots to sources, never to notes.** V1 always has one source per note, but writing “note = channel” into the code would force a rewrite for V3.

### Engine interface

Every engine implements the same small contract:

- `prepare(sampleRate, blockSize, slotCount)`
- `noteOn(noteId, slots, pitch, velocity)` and `noteOff(noteId, velocity)`
- `expression(noteId, dimension, value)` for per-note control
- `global(message)` for controllers that apply to every note
- `process(outputs)`, filling one mono buffer per slot
- `isSilent(slot)`, `latency()`, `getState()` and `setState()`

### Real-time rules

- The audio thread never allocates, locks, loads or copies state.
- Loading a synth and cloning its state happen off the audio thread. The affected slots fade out, then fade back in.
- Coordinator code has no dependency on JUCE’s plugin classes, so it runs in tests without a DAW.

## V1 requirements

V1 turns one hosted VST3 synth into 8 or 16 separate mono outputs. Numeric defaults below are starting points to tune by ear.

### Hosting and cloning

- Load one VST3 instrument, then create one instance per slot. Slot count is 8 (default) or 16.
- Instance 1 is the master and the only one whose editor opens. Its edits reach the others two ways:
  - parameter changes are mirrored as they happen;
  - a full state copy runs on preset load, and on a “Sync all” button for edits that parameters miss.
- Read each instance’s stereo output as mono: sum (default), left only or right only.
- Report the hosted synth’s latency to the DAW.
- Recommend 2-voice polyphony in the hosted preset, so a reused slot can fade its old tail.

### MIDI

| Input | Behaviour |
| --- | --- |
| Standard MIDI | Note events go to the note’s instance. Sustain, pitch bend, CCs and channel pressure go to all |
| MPE | Per-note bend, slide and pressure follow the note to its instance, sent on one member channel. Master-channel messages go to all |
| All notes off, transport stop | Every instance is released, and every slot is freed once silent |

### Allocation

- A slot is free when its note is released, sustain is up, and its output has stayed below -80 dBFS for 200 ms.
- When the wanted slot is busy, the “when busy” setting decides: use the nearest free slot (default), or steal the wanted one.
- When every slot is busy, steal the oldest released note first, then the oldest held note.
- “Same note, same place” sends a repeated pitch back to its last slot. It works with every layout.

### Layouts

In V1 the slots have fixed positions in order, 1 to N, so a layout chooses a slot.

| Layout | Rule | Options |
| --- | --- | --- |
| Pitch, linear | Low to high across the slots | Low and high note, reverse |
| Pitch class | Octaves share a place | Root note |
| Sequence | Next slot on each note | Forward, backward, ping-pong, step size |
| Shuffle | Every slot once in random order, then reshuffle | Seed, no repeat across a reshuffle |
| Random | Any slot | Seed, minimum distance from the last note |
| Chord spread | Notes within 30 ms fan out around a centre | Centre, width, time window |

- Reset the sequence and the seed on transport start, on a MIDI trigger, or never.
- The same MIDI, seed and settings always give the same slots.

### Outputs

Ship two plugin entries built from the same engine, because hosts handle bus changes after loading inconsistently:

- **Wide:** one bus with N discrete channels, for hosts with multichannel tracks such as Reaper.
- **Multi-out:** separate output buses, for hosts that pick up instrument outputs on other tracks, such as Live, Logic, Bitwig and Cubase.

Formats are VST3, AUv2 on macOS, and a standalone app, for macOS, Windows and Linux.

### Saved state

- Save the hosted synth’s identity and state, slot count, layout, all options and the seed.
- If the synth is missing on another machine, keep its saved state untouched, show which synth is missing, and load normally once it is installed.
- Layout, options, seed and “reseed” are automatable parameters. Changing them never reloads the synth.

### Interface

One screen: the hosted synth’s name and an Edit button, a row of slots showing the sounding note and level, the layout with its options, and a CPU reading. Each slot has a test tone, to check routing in a venue without playing.

### Go.dot

- The Wide version loads in Go.dot, and its N channels appear as N rows of the free output matrix, QLab-style. They bypass the direct outs, mixes and auxes, so nothing is summed. The default patch is one-to-one from a chosen first output.
- It stays loaded between cues. A cue changes its parameters and never instantiates it on GO.
- A cue can recall the layout and seed, or reseed on GO.

## V2: moving sources

In V2 a note takes any free slot, and the layout sends that slot’s position to the spatialiser. The number of places is no longer tied to the number of slots.

### Positions

- Positions are normalised (x, y, z) and mapped to a user-defined area in metres.
- Targets are found through OSCQuery, reusing the discovery work from OSCQuery-Automation-plugin. ADM-OSC and hand-typed addresses are fallbacks.
- A slot moves only while silent, unless a gesture is moving it on purpose.

### Timing

WFS-DIY control data usually runs at 20 Hz, so a position sent at note-on can arrive up to 50 ms late and make the attack slide.

| Layout | How the position arrives in time |
| --- | --- |
| Sequence, shuffle, random | Drawn one note ahead: the next free slot is parked while silent |
| Pitch, chord spread, touch, in playback | Lookahead: the plugin reports 50 ms of extra latency, sends the position at once and delays the note |
| Pitch, chord spread, touch, played live | Live switch: no added latency, falls back to fixed slots |

This also needs a “jump, do not interpolate” position message in the spatialiser. Check whether WFS-DIY already offers one.

### Gestures

- Any MPE dimension can move the note away from its starting place: for example slide for depth, bend for left-right. Pressure can drive any other exposed parameter.
- Each mapping has a range, a curve and a choice of spring back or stay on release.

### Touch layout

The pad becomes a map of the stage: where you touch is where the note sounds. Pitch comes from a chosen scale, a held chord or a sequence. It targets the Lightpads first, one alone and then several side by side.

## V3: built-in synth

V3 adds an engine whose voices know their own position, which no hosted synth can offer.

- **Several sources per note:** unison voices, oscillators or groups of partials each get their own slot.
- **Space in the modulation matrix:** envelopes and LFOs move sources, and position modulates filter, pitch or LFO phase.
- **Voices aware of each other:** new notes look for empty space, and close ones can repel or detune.
- **Exact tails:** the engine reports silence itself, so no level detection is needed.

Evaluate building on Surge XT’s open-source DSP before writing oscillators and filters. V3 starts only after V1 has been released.

## Build order

The two unknowns come first: whether synths can be cloned cleanly, and whether each host really delivers 16 separate channels. Each step ends at its gate.

1. **Cloning spike.** Load Equator2 and Surge XT, copy one instance’s state to seven others, and measure load time, memory and CPU at 8 and 16. Gate: all copies sound the same after a preset change, and no audio reaches the outputs during the copy.
2. **Bus spike.** A plugin with 16 outputs, a different tone on each, no hosting, in Wide and Multi-out versions. Gate: every tone arrives alone on its own channel in Reaper, Live, Logic and Go.dot.
3. **Coordinator and test rig.** Allocator, layouts and MPE routing, running against the test synth below. Gate: all automated tests pass without a DAW.
4. **V1 plugin.** Hosting, mirroring, saved state and interface. Gate: the acceptance list below.
5. **V2.** Positions over OSC and lookahead first, then gestures and the touch layout.

If step 1 fails for Equator2 but works for Surge XT, continue and publish a list of tested synths.

## Tests

### Test synth

A small VST3 instrument written for this project. Each instance plays a different tone, with a known tail length, a known latency and a state that can be read back. One setting makes it hide edits from its parameters, to exercise the full state copy.

### Automated

- Recorded MPE clips from a Lightpad: chords, slides and overlapping releases, replayed offline.
- Same clip, seed and settings give the same slot list on every run.
- No slot is reused before its tail ends, except when stealing.
- No stuck notes after dense playing, sustain, transport stop or a layout change.
- The audio thread makes no allocation or lock during playback.
- `pluginval` on every platform, and `auval` on macOS.

### V1 acceptance

- [ ] Equator2 with 8 slots plays for one hour at 48 kHz / 128 samples with no dropout
- [ ] A preset change reaches all instances without a click
- [ ] A session saved in Reaper, Live and Logic reopens with the same sound and the same shuffle
- [ ] Opening a session without the hosted synth, saving it and reopening it with the synth loses nothing
- [ ] A Go.dot cue recalls layout and seed, and 16 channels reach 16 WFS-DIY inputs
- [ ] The Linux build passes the same tests with Surge XT, since Equator2 has no Linux version

## Risks

| Risk | Response |
| --- | --- |
| A synth ignores or only partly applies a state copy | Cloning spike first, “Sync all” button, list of tested synths |
| 16 instances use too much CPU or memory | Default to 8, measure early, consider spreading instances over cores |
| Free-running LFOs or random phases make copies differ | Accept it: real voices differ too. Document it |
| Effects with long tails keep slots busy | Adjustable silence threshold, advice to move reverb to the spatialiser |
| Live handles mono output buses badly | Bus spike decides between mono buses and stereo pairs |
| Go.dot has the free output matrix, but the plugin’s 16 channels may be folded to stereo before reaching it | Bus spike tests it before any real code |

## Open decisions

- [ ] **Name.** Euryale is the working name. GitHub, domains and trademarks are still to be checked.
- [ ] **Licence.** GPL-3 matches WFS-DIY and Go.dot and keeps Surge XT’s DSP usable in V3. MIT, as on the OSCQuery plugin, works for V1, but a build that includes Surge XT code would have to ship under GPL-3.
- [ ] **Sharing the coordinator.** Keep it inside the plugin, or make it a library that Go.dot can also use directly.
- [ ] **32 slots.** Half of WFS-DIY’s 64 inputs for one instrument: worth offering, or not?
