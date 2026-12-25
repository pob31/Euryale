# Spikes

Throwaway programs that answer one question each. Nothing here moves into `src/`, and nothing in the main build depends on it. Each ends with a written result in `docs/spikes/`.

| Spike | Question | Result |
| --- | --- | --- |
| 1.1 Cloning | Can a synth be copied cleanly, and what does it cost? | [passed for Surge XT, nearly for Equator2](../docs/spikes/1.1-cloning.md) |
| 1.2 Buses | Do 16 separate channels arrive in Live, Reaper and Logic? | [passed in Reaper, Live to do](../docs/spikes/1.2-buses.md) |

They are not part of the normal build: configure with `-DEURYALE_BUILD_SPIKES=ON`, in a build folder of their own.
