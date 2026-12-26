# Euryale: per-note spatial synth host PRD

25 Dec 2026 · @Pierre-Olivier Boulant · amended the same day, see [Amendments](#amendments)

## Summary

Euryale is a plugin that hosts several copies of one synth, sends each note to its own copy, and gives each copy its own output channel. A spatialiser such as WFS-DIY can then place every note as a separate source. Synths normally sum their voices to stereo, which makes this impossible downstream.

| Version | What it adds |
| --- | --- |
| V1 | Hosted VST3 synth, fixed output slots, pitch / sequence / shuffle / random layouts, MPE passed through, settings controlled over OSC |
| V2 | Moving sources: positions sent over ADM-OSC or OSC, driven by layouts and MPE gestures |
| V3 | A built-in synth where position is a modulation source and destination |

### Goals

- Any VST3 synth becomes a per-note multichannel instrument, with no change to the synth.
- It works in any DAW that can route MIDI to a multichannel or multi-output instrument. Ableton Live, Reaper and Logic come first; Bitwig, FL Studio, Samplitude and others are supported if possible.
- It works with Go.dot: beside it first, inside it once Go.dot can host instruments.
- A saved session or cue replays identically, shuffle and random included (see [Allocation](#allocation) for the exact promise).
- V1 is useful with OSC switched off: slots can feed spatialiser inputs or loudspeakers directly.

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
- `sourcesPerNote()`: one in V1 and V2, more for the built-in synth
- `noteOn(offset, noteId, slots, pitch, velocity)` and `noteOff(offset, noteId, velocity)`, where the offset is in samples within the block
- `cut(offset, noteId, slot)`: another note takes the slot, so what sounds there fades, pedal or not
- `expression(offset, noteId, dimension, value)` for per-note control
- `global(offset, message)` for controllers that apply to every note
- `process(outputs, sampleCount)`, filling one mono buffer per slot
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
- Read each instance’s stereo output as mono: (L+R)/2 (default), left only or right only.
- Report the hosted synth’s latency to the DAW.
- Recommend 2-voice polyphony in the hosted preset, so a reused slot can fade its old tail.

### MIDI

| Input | Behaviour |
| --- | --- |
| Standard MIDI | Note events go to the note’s instance. Sustain, pitch bend, CCs and channel pressure go to all |
| MPE | Per-note bend, slide and pressure follow the note to its instance. Each instance alternates between two member channels, so after a steal the new note’s bend does not bend the old tail. A gesture that arrives with no key held waits 10 ms, because it may belong to the next note. Master-channel messages go to all |
| All notes off, transport stop | Every instance is released, and every slot is freed once silent |

### Allocation

- A slot is free when its note is released, sustain is up, and its tail has ended. The “tail” setting decides when that is:
  - **Measured** (default): the output has stayed below -80 dBFS for 200 ms.
  - **Fixed time**: a set time after release, counted in samples.
- The layout chooses the wanted place first, without looking at which slots are busy. With the same MIDI, seed and settings, the wanted places are always the same. The final slots are also the same with fixed time; with measured tails they can differ, because a synth does not decay twice the same way.
- When the wanted slot is busy, the “when busy” setting decides: use the nearest free slot (default), or steal the wanted one.
- When every slot is busy, steal the oldest released note first, then the oldest held note.
- “Same note, same place” sends a repeated pitch back to the place it last wanted, over its own tail if need be. It works with every layout.

### Layouts

In V1 the slots have fixed positions in order, 1 to N, so a layout chooses a slot.

| Layout | Rule | Options |
| --- | --- | --- |
| Pitch, linear | Low to high across the slots | Low and high note, reverse |
| Pitch class | Octaves share a place | Root note |
| Sequence | Next slot on each note | Forward, backward, ping-pong, step size |
| Shuffle | Every slot once in random order, then reshuffle | Seed, no repeat across a reshuffle |
| Random | Any slot | Seed, minimum distance from the last note |
| Chord spread | Notes within 30 ms fan out around a centre: the first takes the centre, the next ones alternate outwards | Centre, width, time window |

- Reset the sequence and the seed on transport start, on a MIDI trigger, or never.
- The same MIDI, seed and settings always give the same wanted places, on every platform.

### Outputs

Ship two plugin entries built from the same engine, because hosts handle bus changes after loading inconsistently:

- **Euryale Wide** (`EuWd`): one bus with N discrete channels, for hosts with multichannel tracks such as Reaper.
- **Euryale Multi-out** (`EuMo`): separate output buses, for hosts that pick up instrument outputs on other tracks, such as Live, Logic, Bitwig and Cubase.

Both always show 16 channels to the host. The slot count decides how many copies load, and unused channels stay silent.

Formats are VST3, AUv2 on macOS, and a standalone app, for macOS, Windows and Linux.

### Saved state

- Save the hosted synth’s identity and state, slot count, layout, all options and the seed.
- If the synth is missing on another machine, keep its saved state untouched, show which synth is missing, and load normally once it is installed.
- Layout, options, seed and “reseed” are automatable parameters. Changing them never reloads the synth.

### Interface

One screen: the hosted synth’s name and an Edit button, a row of slots showing the sounding note and level, the layout with its options, and a CPU reading. Each slot has a test tone, to check routing in a venue without playing.

### Control over OSC

- Layout, options, seed, reseed, slot count, “Sync all” and the test tones can be set over OSC. Notes stay on MIDI.
- Euryale describes these controls through its own OSCQuery server and announces it on the network, so Go.dot finds them without typed addresses.
- It is off by default, and nothing else depends on it.

### Go.dot

- Go.dot hosts plugins as insert effects today and sends them no MIDI, so it cannot load Euryale yet. In V1 Euryale runs beside it, standalone or in a DAW: MIDI cues play it, and OSC cues recall the layout and seed, or reseed on GO.
- Once Go.dot can host instruments, the Wide version loads there. Its N channels go to Go.dot's matrix outputs, on consecutive outputs from a chosen first one, bypassing the direct outs, mixes and auxes. It stays loaded between cues, and a cue never instantiates it on GO. That work belongs to Go.dot's own plan.

## V2: moving sources

In V2 a note takes any free slot, and the layout sends that slot’s position to the spatialiser. The number of places is no longer tied to the number of slots.

### Positions

- Positions are normalised (x, y, z) and mapped to a user-defined area in metres.
- Positions go out as ADM-OSC, one object per slot from a chosen first object, or as plain OSC with WFS-DIY’s addresses or a pattern the user types. OSCQuery finds the target and its ranges when it has a server, reusing the work from OSCQuery-Automation-plugin.
- A slot moves only while silent, unless a gesture is moving it on purpose.

### Timing

WFS-DIY control data usually runs at 20 Hz, so a position sent at note-on can arrive up to 50 ms late and make the attack slide.

| Layout | How the position arrives in time |
| --- | --- |
| Sequence, shuffle, random | Drawn one note ahead: the next free slot is parked while silent |
| Pitch, chord spread, touch, in playback | Lookahead: the plugin reports 50 ms of extra latency, sends the position at once and delays the note |
| Pitch, chord spread, touch, played live | Live switch: no added latency, falls back to fixed slots |

This also needs the spatialiser to jump rather than glide. WFS-DIY already mutes, moves and unmutes when a delay changes by more than about 30 ms (roughly 10 m), but glides on shorter moves, and no “jump” message was found in it or in ADM-OSC. Parking a slot while it is silent avoids the question.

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
2. **Bus spike.** A plugin with 16 outputs, a different tone on each, no hosting, in Wide and Multi-out versions. Gate: every tone arrives alone on its own channel in Live, Reaper and Logic.
3. **Coordinator and test rig.** Allocator, layouts and MPE routing, running against the test synth below. Gate: all automated tests pass without a DAW.
4. **V1 plugin.** Hosting, mirroring, saved state, OSC control and interface. Gate: the acceptance list below.
5. **V2.** Positions over ADM-OSC and OSC and lookahead first, then gestures and the touch layout.

The [phase 1 development plan](<Euryale devplan phase 1.md>) breaks steps 1 to 4 into stages.

If step 1 fails for Equator2 but works for Surge XT, continue and publish a list of tested synths.

## Tests

### Test synth

A small VST3 instrument written for this project. Each instance plays a different tone, with a known tail length, a known latency and a state that can be read back. One setting makes it hide edits from its parameters, to exercise the full state copy.

### Automated

- Recorded MPE clips from a Lightpad: chords, slides and overlapping releases, replayed offline.
- Same clip, seed and settings give the same wanted places on every run, and the same slot list with fixed-time tails, whatever the block size.
- No slot is reused before its tail ends, except when stealing.
- No stuck notes after dense playing, sustain, transport stop or a layout change.
- The audio thread makes no allocation or lock during playback.
- `pluginval` on every platform, and `auval` on macOS.

### V1 acceptance

- [ ] Equator2 with 8 slots plays for one hour at 48 kHz / 128 samples with no dropout
- [ ] A preset change reaches all instances without a click
- [ ] A session saved in Reaper, Live and Logic reopens with the same sound and the same shuffle
- [ ] Opening a session without the hosted synth, saving it and reopening it with the synth loses nothing
- [ ] A Go.dot cue recalls layout and seed over OSC, and 16 channels reach 16 WFS-DIY inputs
- [ ] The Linux build passes the same tests with Surge XT, since Equator2 has no Linux version

## Risks

| Risk | Response |
| --- | --- |
| A synth ignores or only partly applies a state copy | Cloning spike first, “Sync all” button, list of tested synths |
| 16 instances use too much CPU or memory | Default to 8, measure early, consider spreading instances over cores |
| Free-running LFOs or random phases make copies differ | Accept it: real voices differ too. Document it |
| Effects with long tails keep slots busy | Adjustable silence threshold, advice to move reverb to the spatialiser |
| Live handles mono output buses badly | Bus spike decides between mono buses and stereo pairs |
| Go.dot cannot host instruments yet | Run beside it in V1; instrument hosting is planned in Go.dot |
| Logic is not available for testing | Test the AU version in Live and Reaper on macOS and with `auval`; without a Logic test, the release says so |
| Some DAWs may send per-note control only as VST3 note expression, which JUCE does not carry | The bus spike logs it. Document it first, support it if time allows |

## Open decisions

- [ ] **Name.** Euryale is the working name. GitHub, domains and trademarks are still to be checked.
- [x] **Licence.** Decided: GPL-3. It matches WFS-DIY and Go.dot and keeps Surge XT’s DSP usable in V3. MIT, as on the OSCQuery plugin, works for V1, but a build that includes Surge XT code would have to ship under GPL-3.
- [ ] **Sharing the coordinator.** Keep it inside the plugin, or make it a library that Go.dot can also use directly.
- [ ] **32 slots.** Half of WFS-DIY’s 64 inputs for one instrument: worth offering, or not?

## Amendments

**2026-12-25**, after reading Go.dot, WFS-DIY, spatcore and JUCE for the development plan:

- **Decided by the author:** GPL-3; the two tail modes; the names Euryale Wide and Euryale Multi-out; Live, Reaper and Logic first, other DAWs if possible, no AAX; control over OSC and ADM-OSC, with OSCQuery.
- **Corrected assumptions:** Go.dot hosts insert effects only. Replay cannot be identical when tails are measured on the synth. A chord's first note cannot know how many will follow. The V2 question about jumps in WFS-DIY is answered.
- **Technical changes:** two MPE member channels per instance, 16 channels always shown to the host, (L+R)/2 for the mono sum, sample offsets and `sourcesPerNote()` in the engine interface, and OSC control of the settings moved from V2 to V1.

**2026-12-26**, from the spikes and the coordinator: `cut` in the engine interface, the 10 ms wait for gestures with no key held, and “same note, same place” by wanted place. Preset changes in the hosted synth reach the copies by themselves, so “Sync all” is only for what a synth does not tell. A bounce waits for synths that are still loading.
