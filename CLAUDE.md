# CLAUDE.md

Euryale hosts several copies of one synth, gives each note its own copy, and each copy its own output channel. Start with the [PRD](<docs/Euryale per-note spatial synth host PRD.md>) and the [phase 1 plan](<docs/Euryale devplan phase 1.md>), which says what is being built now.

The three sections below are copied word for word from those documents, and are the review criterion for every change. If one disagrees with its source, the source wins: copy it again, never edit it here. `scripts/check-claude-md.py` checks this.

### Terms

| Term | Meaning |
| --- | --- |
| Note | One MIDI note, from note-on until its tail is silent |
| Source | One mono signal with a place in space. A note owns one source in V1 and V2, one or more in V3 |
| Slot | One output channel. It carries one source at a time |
| Instance | One loaded copy of the hosted synth, tied to one slot |
| Layout | The rule that turns notes into places |

**Allocate slots to sources, never to notes.** V1 always has one source per note, but writing “note = channel” into the code would force a rewrite for V3.

### Real-time rules

- The audio thread never allocates, locks, loads or copies state.
- Loading a synth and cloning its state happen off the audio thread. The affected slots fade out, then fade back in.
- Coordinator code has no dependency on JUCE’s plugin classes, so it runs in tests without a DAW.

### The detach rule

The message thread never touches an instance the audio thread may be running. Each slot is in one of five states:

`live → fading out → detached → warming → fading in → live`

Only the audio thread leaves *live* and announces *detached*. Only then may the message thread copy state, prepare or unload. A *warming* copy runs on the audio thread with its output thrown away, until it has taken its state and is quiet: some synths take a state only while processing. When the host has stopped calling the plugin there is no one to announce it, so that case needs its own handover and its own test. The allocator gives no note to a slot that is not live. Loading, preset changes, “Sync all” and slot count changes all use this one path.

## Working here

- The PRD is a guide and can be amended. Amend it, and add a line to its *Amendments*, rather than let the code drift from it.
- `lib/coordinator` has no JUCE in it. Its test executable links none, which is the proof.
- spatcore is used as headers only. Never `add_subdirectory` it.
- **Never change the plugin codes** `EuWd`, `EuMo`, the manufacturer code `PxBl` or `JUCE_VST3_CAN_REPLACE_VST2=0`: saved sessions would lose the plugin. The same holds for the results of `coordinator/Random.h`.
- Work goes straight to `main`. The repository is public: no host names, addresses or personal details.
- Before pushing: the tests, and `scripts/check-claude-md.py`, `check-pins.py` and `check-headers.py`.
