# Changelog

## 0.2.0 (milestone 2)

- Modulation, the module's CV inputs built in: five targets (Level, Frequency, Radiate L, Radiate R, Q), each with a
  source menu and a depth (attenuverter). Sources: LFO 1 and LFO 2 (0.01 to 20 Hz, or synced to Logic's tempo and bar,
  8 bars to 1/32; seven band-limited shapes), Envelope (attack, decay; started by notes, as high as their velocity),
  Follower (the input's level; speed), Note sine (a sine at the last note), Feedback (the right side's output: the
  manual's Feedback Distortion patch), Side chain. Radiate R's "Same as Rad L" follows Rad L's source with its own
  depth (the module's normalling). Audio sources are worked out at the oversampled rate.
- The !!¡¡ inputs' new sources: LFO 1, LFO 2, Envelope, Follower.
- 13 factory presets (Logic's preset menu and the panel's), level matched to the dry input with pink noise, a drum loop
  and a bass line, including the manual's Pings, Feedback Distortion, Spectral Crossfader and Transient Resonator. No
  preset changes Pitch Snap, Scale, Key or Quality. The chosen preset is saved with the project.
- The panel's Modulation and Presets sections are live: source lamps, the targets' live meters, values, the preset's
  name. Their knobs are dimmed while they do nothing (a depth with its source Off, a source nothing uses).
- With every modulation Off the sound is exactly the 0.1.1 sound (proved against a frozen copy of the 0.1.1 engine).
- Same 43 controls (ids, order, ranges, defaults, menus): nothing added, renamed, reordered or re-ranged.

Logic test (Intel Mac, Logic Pro 10.7.8, 2026-12-04, at Quality 8x): works. Every preset, Transient Resonator, Feedback
Distortion, Tempo Wobble with a tempo change, a 20 Hz square LFO at full depth on Frequency and Level, Note Sweep and FM
Plucks with notes, and saving and reopening the project: no clicks, no distortion, no peaks.

## 0.1.1 (milestone 1 fix)

- Q rings much longer. In 0.1.0 a ping at 1.2 kHz died away in about 0.09 s at 2:00 and 0.7 s at full, so turning
  Level down left no audible ring. Now (to 60 dB down, at 1.2 kHz): about 0.06 s at 12:00, 0.4 s at 1:00, 1.5 s at
  2:00, 3.5 s at 3:00, 5.6 s at full (Q 4500, was 400). Up to the default (about 10:40) the curve is unchanged, so the
  first-load sound is the same. Still no self-oscillation, and loud resonance is still held back.
- Engine self-test: the Q curve up to the default checked against a frozen copy of 0.1.0's, Q always rising, the ring
  time at 2:00 and at full, and the failed Logic step (Level turned down at Q 2:00 while noise plays: still ringing).
- Nothing else changed: same 43 controls (ids, ranges, defaults), same panel.

Logic test (Intel Mac, Logic Pro 10.7.8, 2026-12-04): works. The ring after Level is turned down at Q 2:00 and at
full, the resonance rising smoothly across the Q knob, and MIDI pings at 12:00, 2:00 and full, in tune.

## 0.1.0 (milestone 1)

First build.

- The real panel in the gold "sections" look (approved draft, 2026-12-04): Peaks · live, Frequency · Q, Radiate,
  !!¡¡, Ping · Notes, Input · Level, Cores, Outputs; Modulation and Presets dimmed (milestone 2). 840 x 650 at 100%,
  Zoom 75 to 200%.
- The four filter cores sharing one Frequency and one Q (QPAS-style resonance: band-pass feedback, negative to the left
  of 9:00, never self-oscillating, a soft limit on loud resonance), Radiate L and R, LP / BP / HP / Smile Pass per side,
  Mono, the Level VCA before the filters with drive, Mix, Out, Limit, Quality (2x / 4x / 8x).
- The !!¡¡ inputs (sources Off, Notes, Input, Side chain): a threshold-fired decay envelope on their two cores' cutoff
  (!!¡¡ 1 the lower peaks, !!¡¡ 2 the upper peaks), a small ping, and drive (1) or fold (2) on all four while up.
- MIDI: notes ping all four cores (Level, Length, velocity), key tracking, Pitch Snap / Scale / Key.
- Works as an Audio FX and as an AU MIDI-controlled effect with a side chain.
- All 43 controls fixed for good (`check/golden/layout-0.1.0.txt`).
- Engine self-test, plugin-layer check with panel pictures, AU + VST3 build with auval and pluginval as hard gates.

Logic test (both Macs, 2026-12-04): everything worked except one step, the ring after Level is turned down at Q
2:00 (fixed in 0.1.1).
