# Euryale: development plan, phase 1

**Draft 0.3**, 2026-12-25, derived from the [PRD](<Euryale per-note spatial synth host PRD.md>) of the same date.

Phase 1 is the PRD's V1: one hosted VST3 synth, 8 or 16 copies, one mono output per slot. Phase 2 (moving sources) and phase 3 (built-in synth) appear here only as [seams](#what-phase-1-leaves-ready-for-phases-2-and-3): what phase 1 must leave open so they bolt on without a rewrite.

**Decided by the author, 2026-12-25:** the licence is GPL-3. The work goes straight to `main`, with a pull request only when one is useful. WFS-DIY, Go.dot and XOA are the first users.

**Also decided that day:**

- **Ableton Live, Reaper and Logic come first.** They hold the gates: a stage is not finished until it works there. For Logic that depends on finding a way to test it (Q7).
- Bitwig, FL Studio and Samplitude (which the author uses) are supported if possible. We test them and publish what we find, but a problem there does not hold up a stage. No AAX, so no Pro Tools.
- Control is over OSC and ADM-OSC, with OSCQuery beside them, since Go.dot and WFS-DIY both speak it. How that divides between the phases is in [Control](#control-osc-adm-osc-and-oscquery).
- Go.dot gets instrument hosting later, together with playing MIDI tracks and files. That work spans both repositories, and Euryale's first release does not wait for it.
- Two tail modes, *measured* and *fixed time*.
- Two plugins, “Euryale Wide” (`EuWd`) and “Euryale Multi-out” (`EuMo`), company “Pix et Bel”, manufacturer `PxBl`. Fixed for good once a session has saved them.
- The PRD is a guide. It is amended when the project needs it, and lists its own amendments.
- What spatcore already has is reused: see [What comes from spatcore](#what-comes-from-spatcore).

## How to read this

- The PRD says what and why. This plan says in what order, and how we know a stage is finished.
- Each stage ends with something that runs and a test that stays in CI. The next stage does not start before the gate is passed, or the author waives it.
- Spikes are throwaway. They live in `spikes/`, never move into `src/`, and each ends with a written result in `docs/spikes/`.
- Sizes are relative (S, M, L), not dates.
- **[ears]** marks what only the author can judge: listening, or working in a DAW by hand.

## What needs an answer

Work can start without any of these. The last column says which stage each one blocks. Until the author says otherwise, the recommendation is what gets built. Q1 (tail modes), Q2 (Go.dot) and Q3 (plugin names) are answered above.

| # | Question | Recommendation | Blocks |
| --- | --- | --- | --- |
| Q4 | Should the DAW be able to automate the hosted synth's own parameters? The PRD does not say | Not in the first release: MIDI CCs already reach every copy. Parameters can be added later without breaking sessions | nothing |
| Q5 | Is the coordinator a library the other apps can use? | Yes: its own CMake target from day one, in this repository, with no JUCE in it. It becomes a submodule elsewhere only when an app asks for it | 1.0 |
| Q6 | 32 slots? | Not in phase 1. The coordinator's limit is a constant, tested at 64; only the plugins stop at 16 | nothing |
| Q7 | How do we test Logic? The author does not have it and is looking into it | Until then, test the AU version in Live and Reaper on the Mac mini, and with `auval`. That covers the format, not Logic's own bus handling. If nothing changes by 1.9, the release says “not tested in Logic” | 1.9 |
| Q8 | Where should the OSCQuery library live? spatcore has none; it is in OSCQuery-Automation-plugin (`lib/oscquery`), whose plan gives it a repository of its own later | In spatcore, as `oscquery/`. WFS-DIY, XOA and Go.dot already use spatcore, and the library already builds the way Go.dot consumes spatcore, without compiling JUCE twice. The OSCQuery plugin then takes it from there | 1.7 |

## Facts checked on 2026-12-25

Read in the source of the neighbouring repositories and, for the DAWs and ADM-OSC, in the [published documentation](#sources). Nothing was run.

| Fact | Consequence |
| --- | --- |
| Go.dot hosts plugins as inserts only. It asks for mono, stereo or the cue's width, in and out, and hands the plugin an empty MIDI buffer (`PluginLoad.cpp`, `PluginHostChild.cpp`) | The PRD's Go.dot section needs new work in Go.dot, decided for later |
| Go.dot's matrix is built: consecutive outputs from a chosen first one, files up to 64 channels wide (namespace draft §156) | The outputs the PRD wants exist. What is missing is an instrument to feed them |
| WFS-DIY mutes, moves and unmutes when a delay jumps by more than about 30 ms, roughly 10 m. Smaller moves glide (`DelayTargetSmoother.h`). No “jump” message was found | Partly answers the PRD's phase 2 question. A slot parked while silent is fine; a short jump during a note still slides |
| WFS-DIY and XOA both take 64 inputs | Room for 16 slots, and for several instances of Euryale |
| JUCE's VST3 hosting creates, prepares and restores plugins on the message thread only | Loading 16 copies blocks the DAW's interface. Stage 1.1 measures for how long |
| JUCE's `setStateInformation` takes no lock against `processBlock`, while `prepareToPlay` and `reset` hold a spin lock the audio thread would wait on | An instance leaves the audio thread before we touch it: see [the detach rule](#the-detach-rule) |
| When a hosted synth maps MIDI to parameters, JUCE reports those changes to parameter listeners, from the audio thread | Naive mirroring would copy one note's bend to every slot. Mirroring must tell an edit from a performance |
| JUCE has no VST3 note expression, neither as plugin nor as host. It carries MPE as MIDI channels | Any DAW that sends per-note control only as note expression loses it at our door |
| Samplitude's 2025 manual describes per-note control through VST3 note expression | The author's own DAW may be such a case. Stage 1.2 finds out |
| Live, in MPE mode, sends each note on its own MIDI channel. It cannot tell by itself that a VST3 supports MPE: the user switches it on, or Ableton adds the plugin to its list | Works with JUCE as it is. The user guide says how to switch it on, and we ask Ableton to list Euryale |
| Samplitude can make one track per instrument output, mono or stereo as the plugin declares | Mono buses look possible there |
| FL Studio sends blocks of varying size unless told otherwise | Nothing may depend on the block size. The coordinator's tests already cover this; the hosted engine's must too |
| ADM-OSC 1.0 has positions per object, numbered from 1 (`/adm/obj/{n}/xyz`, `/aed`), from -1 to 1. Its quick reference has no “jump” and no update rate | Good for sending positions to any renderer. Whether a move jumps or glides stays the renderer's choice |
| WFS-DIY receives ADM-OSC positions today. XOA plans a subset | One sender can serve both |
| OSCQuery-Automation-plugin has a tested library: OSC, OSCQuery client and server, network discovery, and a sender safe on the audio thread | Little network code to write: Q8 |
| All the library's commits are the author's. Julien Bayle's one commit to that repository is a document, and his public fork has nothing ahead of it. The library's file headers do name him | Moving it waits for nobody. The author decides what the headers say when it moves |
| spatcore has OSC parsing, receivers and a rate limiter, built around an application's message thread, and no OSCQuery | Its OSC code suits the apps; Euryale takes the library's instead |
| JUCE knows 16-channel layouts with speaker meaning (9.1.6, third-order Ambisonics) and orders their channels by speaker | If a host picks one, channel 5 may not be slot 5. Stage 1.2 checks the order, not only the count |
| `std::shuffle` and `std::uniform_int_distribution` may give different results with each compiler | Seeds need our own generator and draw, or a session changes when it moves from Windows to Mac |

### Machines

| | Windows laptop | Mac mini (M4 Pro) | NUC (Ubuntu) |
| --- | --- | --- | --- |
| Hosts found | Reaper, Live 12, Bitwig | Reaper, Live 12, Bitwig, GarageBand | not reachable, to be listed |
| Hosts to add | Samplitude, FL Studio if wanted | Logic if it becomes available, FL Studio if wanted | Reaper, Bitwig if missing |
| Equator2 | yes | not found | no Linux version |
| Surge XT | the author installs it | to install | to install |
| Used for | daily work, first spikes | AU, `auval`, universal build | Linux build and tests |

## What changed in the PRD, and why

The PRD already carries these changes. The reasons are kept here.

### Identical replay against measured tails

The PRD first wanted the same MIDI, seed and settings to give the same slots every time. It also freed a slot when its output has been quiet for 200 ms. That second rule listens to the synth, and a synth with free-running LFOs or random phases never decays twice the same way. One tail ending 5 ms later can move a note to another slot, and with the PRD's defaults everything after it can follow.

So:

1. **The layout decides first, without looking at what is busy.** One note uses one draw. The sequence of *wanted* places is then identical on every run, in both modes below.
2. **“Tail” setting.** *Measured* is the PRD's rule. *Fixed time* frees a slot a set time after release, counted in samples. With fixed time the final slots are identical too, at any block size.
3. The interface says which guarantee is active.

### Go.dot hosts inserts, not instruments

To load Euryale, Go.dot needs an instrument kind of plugin (no audio in, MIDI in, up to 16 channels out), a cue that plays a MIDI track or file into it, and a route from its outputs to the matrix. Its rule that a cue never instantiates anything on GO fits well. That design belongs in Go.dot's own plan.

Until then Euryale runs beside Go.dot, standalone or in a DAW. Go.dot's MIDI cues play it, and its OSC cues recall the layout and the seed (stage 1.7).

### Control: OSC, ADM-OSC and OSCQuery

Two different things travel over OSC, in opposite directions:

| | What | Protocol | When |
| --- | --- | --- | --- |
| **Into Euryale** | Layout, options, seed, reseed, slot count, “Sync all”, test tones | OSC, described by Euryale's own OSCQuery server and announced on the network, so Go.dot finds it and offers its controls without typed addresses | Phase 1, stage 1.7 |
| **Out of Euryale** | The position of each slot | ADM-OSC for any renderer that speaks it; plain OSC with WFS-DIY's addresses, or a pattern the user types; OSCQuery to find the renderer and its ranges | Phase 2 |

The PRD first had all OSC in phase 2. Bringing the incoming half forward is a small addition, because the library exists, and it gives Go.dot its recall of layout and seed without waiting for instrument hosting. Euryale is still useful with the network switched off.

### Smaller amendments

- **Two member channels per copy, not one.** After a steal the old tail and the new note share a synth. On one MPE channel, bending the new note bends the old tail. Alternating between two channels avoids it.
- **Outputs are always 16.** The slot count decides how many copies load, never how many channels the host sees. Unused channels stay silent, so changing 8 to 16 needs no bus change.
- **Chord spread without lookahead.** The first note cannot know how many will follow. It takes the centre, and later notes within the window alternate outwards. Exact centring needs phase 2's lookahead.
- **Mono sum is (L+R)/2**, so a centred sound keeps its level. A synth with out-of-phase width will lose some of it; left only and right only are there for that.
- **Engine interface.** `noteOn`, `noteOff`, `expression` and `global` gain a sample offset, `process` gains a sample count, and the engine states how many sources a note needs.

## What comes from spatcore

spatcore is a submodule, used as Go.dot uses it: we include its headers and never add its build. Its own targets bring GPU backends and a second copy of JUCE, which a plugin does not want.

| Piece | Use in Euryale | Stage |
| --- | --- | --- |
| `io/TestSignalGenerator.h` | The bus spike's tones and the test tone per slot. It can step through the channels one by one, and its half-second ramp protects ears and loudspeakers. It needs no audio device | 1.2, 1.8 |
| `rt/RtTripleBuffer.h` | Settings from the message thread to the audio thread, where neither ever waits. Standard C++ only | 1.4 |
| `ui/TypedValue.h` | Reading typed numbers and units in the editor | 1.8 |
| `dsp/OnePoleSmoother.h`, `dsp/EnvelopeFollower.h` | Level meters and fades | 1.4 |
| `oscquery/`, once moved (Q8) | Remote control, then finding renderers | 1.7, phase 2 |
| `controllers/lightpad/` | The touch layout on one or several Lightpads. It works in zones today, so it needs extending to follow a finger | phase 2 |
| `dsp/LfoPhasor.h`, `dsp/LFOWaveforms.h`, `effects/` | Modulation and effects for the built-in synth | phase 3 |

Not taken as they are:

- `rt/AudioParallelFor.h`, for spreading copies over cores. It locks and waits on mutexes in the calling thread, which the PRD forbids on the audio thread. 1.1 seemed to show that we do not need several cores; playing Equator2 for real showed that we do. `src/engine/RenderPool` is that version.
- `rt/RtSnapshot.h`, for a similar reason: its own successor's notes say it can make the audio thread wait.

The coordinator takes nothing from spatcore, because it must build with no JUCE at all. If other apps want the coordinator (Q5), spatcore is its natural home too.

## Architecture rules for phase 1

```
lib/coordinator/   notes, slots, layouts, MPE routing. Plain C++20, no JUCE. Own tests
src/engine/        the engine interface, and the hosted engine (N copies of one VST3)
src/plugin/        one processor, two plugin entries (Wide, Multi-out) and the standalone
src/editor/        the one screen
src/remote/        OSC in and the OSCQuery server; in phase 2, positions out
tests/synth/       the test synth, a small VST3
tests/             coordinator, engine and offline render tests
spikes/            throwaway
docs/spikes/       their results
```

### The detach rule

The message thread never touches an instance the audio thread may be running. Each slot is in one of four states:

`live → fading out → detached → fading in → live`

Only the audio thread leaves *live* and announces *detached*. Only then may the message thread copy state, prepare or unload. While it has the copy it also runs it, unheard, until it has taken its state and is quiet: some synths take a state only while processing, and the host may not be calling. When the host has stopped calling there is no one to announce *detached*, so that case has its own handover and its own test. The allocator gives no note to a slot that is not live. Loading, preset changes, “Sync all” and slot count changes all use this one path. Parameter values are the one exception: they are set while a copy plays, as any host does.

### Real-time

The PRD's rules apply as written. Tests run the audio path under a trap that fails on any allocation or lock in our code. JUCE's own hosting takes a spin lock at each block; the detach rule keeps it uncontended.

## Stages

### 1.0 Scaffold · S

A repository that builds an empty plugin on three platforms, as VST3 and, on macOS, AU.

- CMake 3.22, C++20, presets, header and pin checks, and CI taken from OSCQuery-Automation-plugin. Tests run under `C` and `fr_FR`.
- JUCE as a submodule at WFS-DIY's pin, 9.0.6 (`654bdbc7`), whose notes list fixes to both the AU and VST3 wrappers.
- spatcore as a submodule, headers only, at the commit WFS-DIY uses (`3aba869`).
- GPL headers in the house form, `THIRD_PARTY_NOTICES.md`, and a `README`.
- `CLAUDE.md` holding the PRD's real-time rules, the slot-to-source rule and the detach rule.

**Gate:** CI is green on Windows, macOS and Linux, with `pluginval` passing on the empty plugin, and `auval` on macOS.

**Passed, 2026-12-25**, at `f7a9fb6`. The tests and `pluginval` (strictness 5) pass on the three platforms, and `auval` passes for both Audio Units.

- The coordinator library starts with the random generator, because its results must match on every platform from the first saved session on.
- `auval` runs in CI, or from a terminal on the Mac itself. Over ssh it does not see user components.
- `auval` notes that the Wide version gives its 16 channels no speaker layout. That is intended: they are slots, not speakers. Stage 1.2 shows what Logic, Live and Reaper make of it.

### 1.1 Cloning spike · M

The first unknown: can a synth be copied cleanly, and what does it cost?

- A small command line host. Load a synth, copy its state to 7 then 15 others, play the same note on each, and compare.
- A first version of the test synth, as the control: when a real synth misbehaves we need to know whether the fault is ours. It has a per-instance tone, a set tail and latency, a readable state, edits hidden from its parameters, and MPE mapped to parameters.
- Run it on the test synth, Surge XT and Equator2.

It must answer:

1. Do all copies sound the same after a state copy? Compare spectrum and level, since free-running phases rule out comparing samples.
2. How long do 8 and 16 copies take to load and to receive a state? How much memory and CPU?
3. What does the master report when a preset is loaded in its editor? This decides how we trigger the full copy.
4. Is the MPE setting part of the state?
5. Do 16 copies pass the synth's own licence check? **[ears]**

**Gate:** the PRD's. All copies sound the same after a preset change, and nothing reaches the outputs during the copy. If Equator2 fails and Surge XT passes, continue and start the list of tested synths.

**Passed, 2026-12-25,** for [Surge XT and Equator2](spikes/1.1-cloning.md). What changes in the plan:

- A copy runs unheard after a state copy: see the detach rule.
- A synth can load its preset in the background, so nothing is copied or saved from a master that has not settled. 1.4 needs a “settled” test: a state that has stopped changing.
- RPNs, MPE configuration included, go out one message per block. This is the coordinator's work, in 1.3.
- CPU is no problem for Surge XT: 16 copies with a note each take a fifth of one core on the laptop. *Corrected on 2026-12-26:* it is one for Equator2, once played for real. See 1.5.
- Memory is one for Equator2: about 765 MB per copy. The interface should show it before 16 are loaded.
- Both synths announce a preset with a “program” notice, and Surge XT reports no parameter change at all. The notice triggers the full copy, once the master has been quiet for a moment: Equator2 sends its changes in two bursts, a second apart.

### 1.2 Bus spike · S

The second unknown: do 16 separate channels really arrive? It can run alongside 1.1.

- A plugin with no hosting and a different tone on each of 16 outputs, as Wide and as Multi-out, with spatcore's test signals.
- Two Multi-out variants: 16 mono buses, and 8 stereo pairs.
- A page that logs incoming MIDI, to see what each DAW does with MPE.
- Save and reopen the session, and check the routing again.

| | Wide | Multi-out | MPE log |
| --- | --- | --- | --- |
| **Must pass** | | | |
| Reaper (Windows, Mac, Linux) | ✓ | ✓ | ✓ |
| Live 12 (Windows, Mac) | | ✓ | ✓ |
| Logic (Mac, AU) | | ✓ | ✓ |
| **If possible** | | | |
| Bitwig (Windows, Mac) | | ✓ | ✓ |
| Samplitude (Windows) | try | ✓ | ✓, and note expression |
| FL Studio (Windows, Mac) | | ✓ | ✓, and block sizes |
| Cubase | | if available | if available |

Logic loads only Audio Units, so the spike is built as AU as well as VST3. While there is no Logic, the AU runs in Live and Reaper on the Mac mini.

The log must show VST3 note expression events too. JUCE drops them silently, so the spike needs a small patch to see them.

Go.dot is not in the table: reading its code already answered the question.

**Gate:** every tone arrives alone, on its own channel, in the right order, in Reaper, Live and Logic. The result settles mono buses or stereo pairs. Without Logic the work goes on, with the AU results from Live and Reaper, and Logic's line stays open. The other DAWs' results are written down either way. **[ears]** for the routing inside each DAW.

**Result so far, 2026-12-25:** [passed in Reaper](spikes/1.2-buses.md), on Windows and macOS, as VST3 and AU, for all three bus layouts, before and after reopening, and in Live on Windows with mono buses. **Multi-out has 16 mono buses.** Logic, and Live on the Mac, stay open.

### 1.3 Coordinator · M

The product itself, with no plugin around it.

- **Allocator:** slot states, both tail modes, “when busy”, stealing order, same note same place.
- **Layouts:** the six in the PRD. Each returns a *place*, not a slot. Our own random generator, with fixed reference results.
- **MIDI routing:** standard and MPE. MPE turns on by a setting or by the MPE configuration message.
  - Bend, slide and pressure that arrive *before* a note-on are kept per channel and sent to the chosen copy just ahead of the note.
  - After a release they still follow the note until its channel is reused.
- **Reset** on transport start, on a MIDI trigger, or never.
- Two fake engines: one with programmable tails, one that asks for three sources per note.

**Gate:** all automated tests pass without a DAW, on three platforms:

- the same clip gives the same places on every run, and the same slots in fixed-time mode, whatever the block size;
- no slot is reused before its tail ends, except by stealing;
- no stuck notes after thousands of random sequences of notes, pedal, stops and layout changes;
- the three-source engine works with no change to the coordinator.

The recorded Lightpad clips the PRD asks for come from the author. **[ears]** Generated clips stand in until then.

**Passed on Windows and macOS, 2026-12-26**; Linux is CI's to confirm. The coordinator is `lib/coordinator`, with 42 test cases that run in a few seconds. Four faults put in on purpose were each caught.

- **Gestures without a held note wait ten milliseconds.** Live puts a channel's bend back to rest just before each new note, and passed on at once this would jerk the tail of the note before it. A note that starts within the wait takes the gesture; otherwise the released note gets it, ten milliseconds late.
- **“Same note, same place” remembers the wanted place**, not the slot the note ended up in, so that measured tails cannot change what is wanted next. The note also takes its own tail's slot rather than moving next door.
- **The engine interface gains `cut`:** another note takes this slot, so what sounds there must fade even with the pedal down.
- A note-off releases every held note of its key and channel, so a key struck twice cannot leave one hanging.
- Changing MPE on or off releases every note, since nobody could find them by their channel any more.
- The MPE configuration message switches MPE on by itself, unless the setting says otherwise. Live sends it.
- Still to come: the Lightpad clips, when the author's pad works. Generated clips and Live's trace stand in. **[ears]**

### 1.4 First playable · M

Euryale makes sound: one synth, 8 copies, in Reaper through the Wide version.

- The hosted engine behind the engine interface, with silence detection per slot.
- Load a synth from a list or a file. Scanning runs in a separate process, so a bad plugin cannot take the DAW down.
- The master's editor window. State copy by hand with “Sync all”.
- A plain interface: synth name, Edit, layout, slot lights.

**Gate:** Surge XT and Equator2 play chords across 8 outputs into WFS-DIY, one source per note. **[ears]** Everything after this is refinement, so this is the time to question the design.

**Works on Windows, 2026-12-26; the gate waits for the author's ears.** Everything the gate asks for that a machine can check has passed:

- Surge XT and Equator2, 8 copies each, play a five-note chord through the whole plugin, one note a channel, before and after “Sync all”. Surge XT takes about 2 s to load, Equator2 about 10 s and 6 GB.
- Euryale Wide and Multi-out with Surge XT in Reaper: 16 renders out of 16 right from the first sample, half of them after saving and reopening the project.
- `tests/play` is a host without a DAW, for any synth; CI runs it on the test synth, a real VST3. `tests/reaper` repeats the Reaper check without a hand on the mouse.
- Two threads work at once in a test for six seconds, and the synths themselves witness that none was touched while it ran.

What came up:

- **A copy is warmed by the message thread, not the audio thread.** Reaper does not call a plugin while it is not the active application, so a session opened and bounced came out silent, one time in fourteen. The states are four again.
- Copies that are only prepared again, as before many bounces, play on at once.
- **On macOS, Euryale shared JUCE's functions with the synths it hosted.** JUCE's modules are Objective-C++ there, and only C++ had been hidden: a synth built on the same JUCE crashed as it loaded. Everything is hidden now, in every language, and CI checks what each plugin exposes (`scripts/check-exports.sh`).
- On the Mac mini, Surge XT passes the same tests: 8 copies in half a second, no block late in a minute of dense playing.
- A first form of the saved state is in already, so that sessions can be tried. It was version 0; 1.6 has settled it.
- The settings are host parameters from the start, since their identifiers are fixed once a session has them.

**[ears]** To do by hand: load each synth with “Choose a synth”, edit it, press “Sync all”, and play into WFS-DIY.

### 1.5 One synth, many copies · M

The copies stay in step with the master, without the player noticing.

- Parameter mirroring as it happens. It skips read-only parameters and changes that come from MIDI, so one note's gesture stays on its slot.
- Full state copy on preset load, triggered by the synth's “program” notice once it has gone quiet, through the detach rule.
- After a copy, each instance gets the current pedal, bend and controllers again.
- The hosted latency is reported to the DAW and follows changes.
- Optional, if 1.2 shows Samplitude or another DAW needs it: receive VST3 note expression and turn it into the same per-note control as MPE. It is a patch to JUCE's VST3 wrapper, kept in the repository as Go.dot keeps its own. It can also come after the release.
- 16 copies. If the CPU is too high, stay at 8, then skip silent copies.

**Gate:** an automated test where the test synth hides an edit, and “Sync all” brings it to every copy. By hand, turning a knob while holding a chord changes every note, and a preset change does not click. **[ears]**

**Works on Windows, 2026-12-26; the gate waits for the author's ears.** With the synth's window open, the copies follow it:

- A knob turned by hand is turned in every copy, notes sounding. Tried on Surge XT and Equator2 by turning their volume down under a held chord: every channel followed. Changes that MIDI makes to a synth's parameters stay with their note.
- A new preset is copied whole, half a second after the synth has gone quiet, by its “program” notice. Closing the window earlier does not lose it. The copies' held notes fade out for it, about a quarter of a second in all with Surge XT; the master's plays on.
- A synth that only says that “something else” changed does not trigger a copy, which would cut notes at each touch of a knob. The window says so instead, and offers “Sync all”.
- The latency follows the synth's.
- 16 copies of Surge XT load in 3.7 s, and their slowest block took 1.6 ms of the 5.3 there are.

**The copies are spread over several cores when a block needs it.** The cloning spike had held one note a copy. With dense playing, overlaps and tails, 8 copies of Equator2 at 128 samples took longer than the block lasts in 9 % of the blocks, on one core with a DAW's priority. With up to three helpers none was late in a minute, the longest at 1.5 ms of 2.67. Surge XT stays on one core by itself, since it needs no more. “Cores” turns the helpers off. They take no lock on the audio thread, and the sound is the same to the bit. On macOS they should join the host's audio workgroup: not done, to be seen on the Mac.

Not done: VST3 note expression, which stays optional. **[ears]** To do by hand: choose presets in Surge XT and Equator2 with a chord held, and listen for clicks and for a note that did not follow.

### 1.6 Sessions and outputs · M

What was saved comes back, everywhere.

- A versioned state: which engine, the synth's identity, one copy of its state, and all settings. Wide and Multi-out read each other's.
- A missing synth keeps its saved state byte for byte, and the interface names it.
- Reopening a session loads the synth before the first block is rendered whenever the host allows it, so a bounce never starts silent.
- The Multi-out version, in the form 1.2 chose, as VST3 and AU.
- Automatable layout, options, seed and “reseed”.

**Gate:** save and reopen in Reaper and Live on Windows and Mac, as VST3 and as AU, and in Logic if available, gives the same sound and the same shuffle. Saving without the synth installed, then reinstalling it, loses nothing. `pluginval` and `auval` pass.

**Works in Reaper on Windows, 2026-12-26.** Live, the Mac and the author's own sessions remain.

- The saved state is version 1, described above `getStateInformation`. An engine it does not know is kept word for word.
- **A bounce waits.** When the host renders faster or slower than real time, the plugin holds the render until its synths are loaded, for a minute at most. In Reaper, 12 renders out of 12 started complete, asked for while Surge XT was still loading, half of them straight after opening the project. Equator2, which takes 10 s, passed the same way.
- In real time nothing can wait: a session that is played at once is silent until its copies are ready, about 2 s for Surge XT and 10 s for Equator2.
- A missing synth is named, its sound is kept, and “Try again” loads it once it is installed. A session from another computer finds the synth by the list, or by its file name.
- “Start over now” is a parameter, so a DAW can automate it, and any controller can be chosen for it. It goes back to the seed; a new order takes a new seed. That is how “reseed” was read: the author may want it otherwise.

### 1.7 Remote control · S

Go.dot, or anything that speaks OSC, drives Euryale's settings. It starts by moving the OSCQuery library (Q8).

- An OSCQuery server describing the controls listed in [Control](#control-osc-adm-osc-and-oscquery), with their types and ranges, and announced on the network. Plain OSC on the same addresses works without discovery.
- Several instances in one session each get a name and a port of their own.
- Off by default, and a taken port never stops the plugin from loading.
- Messages reach the plugin as parameter changes, off the audio thread. Notes stay on MIDI.
- Test runs keep discovery off: `pluginval` once flooded a network with the OSCQuery plugin's announcements.

**Gate:** Go.dot finds Euryale on the network, and a cue recalls a layout and a seed, then reseeds, with no typed address. The same works from a plain OSC sender.

### 1.8 Interface · S

The PRD's single screen: synth name and Edit, the row of slots with note and level, layout and options, CPU, and a test tone per slot.

- It also shows the tail mode and its guarantee, a missing synth, and a copy in progress.
- Colour is never the only sign of a state, as in Go.dot.

**Gate:** the author patches 16 channels into WFS-DIY using the test tones alone, then plays, without reading a manual. **[ears]**

**Partly built, 2026-12-26:** a test tone in any slot by clicking it (pink noise at -20 dBFS, rising over half a second, with no synth needed), the CPU's peaks, the memory the copies take, and what 16 of them would add before they are asked for. Missing: the tail mode's guarantee in words, and the author's eye on all of it.

### 1.9 Acceptance and release · M

- The PRD's acceptance list, with the change agreed under Q7.
- One hour of Equator2, 8 slots, 48 kHz / 128 samples, with no dropout. The same on Linux with Surge XT.
- 16 channels into 16 WFS-DIY inputs, and the same into XOA if it is far enough along.
- The DAW table of 1.2 run again on the finished plugin, and published as “tested in”.
- Installers for three platforms from the existing scripts, a short user guide, and the list of tested synths.

**Gate:** a tagged release that the author has used on real material. **[ears]**

**First endurance run, 2026-12-26:** an hour of Equator2, 8 slots, 48 kHz / 128 samples, 13,103 notes at random on the author's laptop, by `euryale_play --minutes 60`. One block of 1,350,000 took longer than it lasts, 2.81 ms of 2.67. Half took under 0.41 ms and 99.9 % under 1.21. Memory did not grow and every note ended. Close, and by the letter not passed: to be run again in a DAW, with a sound card.

### Order

1.0 comes first. 1.1 and 1.2 can then run together, and 1.3 does not depend on either, so it can start as soon as 1.0 is done. From 1.4 on, each stage needs the one before.

## What phase 1 leaves ready for phases 2 and 3

Each seam costs little now and has a test, so it cannot quietly close.

| Later need | What phase 1 does | Test |
| --- | --- | --- |
| **Phase 2: any free slot, position sent separately** | Layouts return a place. A small resolver turns it into a slot; in phase 1, place *n* is slot *n*. Phase 2 adds a second resolver | Layouts run with more places than slots |
| **Phase 2: positions over ADM-OSC and OSC** | Every placement is published as an event: note, slot, place, time. Phase 1 feeds only the interface and the tests from it | A listener rebuilds the slot list from events alone |
| **Phase 2: lookahead** | Every decision carries a sample time, separate from the time the engine plays it. Phase 1 uses a delay of zero | The coordinator runs with a 50 ms delay |
| **Phase 2: next position parked early** | Sequence, shuffle and random can say what comes next without consuming it | Peek, then draw, gives the same place |
| **Phase 2: gestures** | Bend, slide and pressure stay attached to the note in the coordinator, before they reach the synth | Covered by the MPE tests |
| **Phase 3: several sources per note** | Slots are given to sources. The engine says how many it wants | The three-source fake engine |
| **Phase 3: built-in synth beside the host** | The engine is chosen at run time and named in the saved state. `isSilent` belongs to the engine, so a built-in synth can answer exactly | A session naming an unknown engine is kept intact |

The spatial controls then arrive as a panel beside the layout, plus one sender listening to placement events. The built-in synth arrives as a second engine in the same list as the hosted VST3s. That makes Euryale self-sufficient while it stays a host.

For positions, the sender keeps one internal form, x, y, z from -1 to 1, which is also ADM-OSC's Cartesian range. ADM-OSC then needs only a first object number; WFS-DIY's own addresses need the PRD's stage area in metres. Each slot is one object, so several instances of Euryale take different ranges of objects.

Phase 2 gets its own plan after 1.4 has been played, since that is when we learn what moving a note should feel like. The network library will already be in place from 1.7.

## Risks to watch

| Risk | Where it shows | Response |
| --- | --- | --- |
| 16 copies freeze the DAW while loading | 1.1 | Load copies one by one with progress shown, and play on those that are ready |
| A preset change is invisible to the host | 1.1 | Copy after a burst of parameter changes, and keep “Sync all” |
| A DAW sends per-note control only as note expression. Likely in Samplitude; Live is documented to use MIDI channels | 1.2 | Document it, then receive it in the VST3 wrapper when time allows |
| Logic is tested late or never, and wants another bus layout | 1.2, 1.6 | Both Multi-out variants stay buildable. The release says what was tested |
| Live will not route mono buses | 1.2 | Stereo pairs, with left and right as two slots |
| A hosted synth crashes and takes the DAW with it | 1.4 on | Accepted in phase 1. Go.dot hosts plugins in separate processes, a model to look at later |
| Echoes with gaps longer than 200 ms free a slot too early | 1.4 | Adjustable time and threshold, or the fixed-time mode |

## Not in phase 1

Sending positions (ADM-OSC or OSC), gestures, the touch layout, the built-in synth, CLAP, AUv3, AAX (not planned at all), hosting AU or CLAP synths, multitimbral synths, 32 slots, and changes inside Go.dot, WFS-DIY or XOA.

## Sources

Read on 2026-12-25. The DAW pages say what the makers document; stage 1.2 says what happens.

- [ADM-OSC quick reference, v1.0](https://immersive-audio-live.github.io/ADM-OSC/adm-osc-quick-reference.md)
- [Ableton: supporting MPE with plugins in Live](https://ableton.github.io/plugins/mpe-support-plugins)
- [Samplitude Suite 2025: routing of software instruments](https://cdn.borisfx.com/borisfx/Documentation/samplitude-suite-2025/en/Content/Routing%20von%20Softwareinstrumenten.htm)
- [Samplitude Suite 2025: VST3 note expressions](https://cdn.borisfx.com/borisfx/Documentation/samplitude-suite-2025/en/Content/VST3%20Note%20Expressions.htm) (read as a search extract only)
- [FL Studio manual: plugin wrapper](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/wrapper.htm)
