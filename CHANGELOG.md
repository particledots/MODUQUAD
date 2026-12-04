# Changelog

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

Logic test: waiting.
