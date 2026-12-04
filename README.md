# MODUQUAD

An original AU audio effect for Logic Pro (and a VST3): a four-peak stereo filter that can also be played by MIDI notes,
inspired by the Make Noise QPAS (Quad Peak Animation System). It is not a copy, contains no Make Noise code or artwork,
and is not affiliated with Make Noise. The QPAS is an analog module; its manual and product pages, and the loopop review
video, were used only to understand what the controls do.

In Logic: **Audio Units > particledots > MODUQUAD** (Audio FX slot), or **AU MIDI-controlled Effects > particledots >
MODUQUAD** (instrument slot of a Software Instrument track).

Status: **finished: milestone 2 (0.2.0, modulation and factory presets) tested in Logic on the Intel Mac and works.**
Milestone 1 (0.1.1) tested on both Macs. Both planned milestones are done; ideas for later are listed below.

## The panel

The gold "sections" look of the particledots plugins (the colours, fonts and drawing helpers of Anamnesis 0.3.1's
`Style.h`, copied unchanged under MODUQUAD's own namespace): a black panel with gold hairline frames, cream knob caps
inside gold range arcs, the title in Marcellus between two ornament lines, and blue lamps as the only colour (they mean
"on" or "chosen").

- **Peaks · live** (top): the response the filters have right now, left side solid, right side dashed, with the four
  peaks marked L1, L2 (left pair) and R1, R2 (right pair), and Frequency's marker. It follows the knobs, the notes and
  the !!¡¡ jumps as they happen.
- **Frequency · Q**, **Radiate**, **!!¡¡**, **Ping · Notes** (the knob row), then **Input · Level**, **Cores** and
  **Outputs** (the signal row).
- **Gold flow lines** show the true connections only: Radiate L to L1 and L2, Radiate R to R1 and R2, !!¡¡ 1 to the
  lower peaks L1 and R1, !!¡¡ 2 to the upper peaks L2 and R2, Level into the cores, the left pair to the left output
  row and the right pair to the right one. A line that crosses another hops over it.
- **Cores**: the four filters with their frequency now; a core's lamp lights while a !!¡¡ jump moves it.
- **Outputs**: a 2 x 4 grid of lamps standing in for the module's eight jacks: the L row picks the left output's type,
  the R row the right one's (LP, BP, HP, SP).
- **Level lights** for the input (left of Level) and the output (right of Outputs), 3 dB per light.
- **Modulation** (0.2.0): the sources on the left (LFO 1, LFO 2, Envelope, Follower), each with a lamp after its title
  (an LFO's blinks at its rate, the Envelope's lights while it is up, the Follower's while the input is above -24 dB);
  the five targets on the right (Level, Freq, Rad L, Rad R, Q), each with its source menu, its depth (attenuverter) and
  a small meter beside it showing how far the target is being moved right now. The peaks strip, the cores' frequencies
  and the FREQ marker follow the modulation too.
- **Presets** (0.2.0): the Preset menu (the same list as Logic's own preset menu), the preset's full name, and a reminder
  that presets keep Snap, Scale, Key and Quality.
- A control that does nothing at the moment is dimmed (Ping's knobs with Notes ping off, Key while Scale is Off, Mono
  while the left type is SP, the R row while Mono is on, a !!¡¡ knob while its source is Off, a target's depth while
  its source is Off, and a source's own controls while no target and no !!¡¡ uses it: at first load every source is
  Off, so all the modulation knobs start dimmed and light up as soon as a source is chosen).
- The window is 840 x 650 at 100%. **Zoom** (75 to 200%, proportions locked) is saved with the project.
- **Drawing**: the fixed artwork is drawn once into a stored picture; 30 times a second only the live parts are
  redrawn. Nothing is drawn while the window is closed.

## Installing

Download the `MODUQUAD-macOS` package from the Actions run, unzip it and double-click
`Install-Unofficial-Plugin.command` (it asks for your Mac password once and installs the AU). `INSTALL.txt` in the
package has the manual steps too. Universal binary (Apple Silicon and Intel), macOS 11 or newer, ad-hoc signed.

## Two ways to use it in Logic

- **As a filter**: put it in an **Audio FX** slot (mono, stereo, or mono-to-stereo). No MIDI reaches it there.
- **Played by MIDI**: make a **Software Instrument** track, click its instrument slot and choose **AU MIDI-controlled
  Effects > particledots > MODUQUAD**. In its **Side Chain** menu (top right of its window) choose the audio track to
  filter, and mute that audio track (a muted track still feeds MODUQUAD). The notes then ping the filters, move
  Frequency (key tracking) and drive the !!¡¡ inputs set to Notes. (As in PEDWAR: while the track input has been silent
  for 2 seconds and the side chain plays, the side chain is what gets filtered.)

## What it does

Four state-variable filter cores share one **Frequency** and one **Q**. **Radiate L** spreads the left pair apart
(L1 down, L2 up), **Radiate R** the right pair. The left output carries the left pair's two peaks, the right output the
right pair's: stereo animation from any signal, also a mono one.

```
L in ─┐                                   ┌─► L1 ─┐
      ├─► Level (VCA, drive) ─► + ping ───┤        ├─► Left type (LP BP HP SP) ─┐
R in ─┘   (Mono: both get L+R)            └─► L2 ─┘                            ├─► Mix ─► Out ─► Limit ─► out
          (the right side the same)           R1, R2 ─► Right type ────────────┘
```

| Control | What it does |
|---|---|
| Input | **Stereo**: left in feeds L1 and L2, right in feeds R1 and R2. **Mono**: both pairs get the average of the two (like patching only the module's left input). |
| Level | An exponential VCA **before** the filters (as on the module). 0 = silent, about 70% = 0 dB, full = +18 dB, which drives the filters into a soft tanh saturation. With high Q, a quiet input gives a resonance stronger than itself. The filters keep ringing when Level is turned down. |
| Frequency | 20 Hz to 20 kHz, all four cores. |
| Q | The resonance, made the QPAS way: the band-pass is fed back into the filters' input. At 9:00 there is no peak; to the left the peaks dip ("negative resonance"); to the right they rise (the read-out is the peak height). It never self-oscillates: with nothing coming in it is silent at any setting; a ping at 1.2 kHz rings (to 60 dB down) about 1.5 s at 2:00 and 5.6 s at full, longer at lower frequencies (about 6 times as long at 200 Hz). Up to the default the curve is the same as in 0.1.0; above it, it rises much further (0.1.1). A loud resonance is held back softly, so it stays bounded. |
| Radiate L / R | Fully left: the pair sits on Frequency. Turning it moves the lower core down and the upper core up by the same amount, up to 2 octaves each (4 apart), finer at the start. |
| !!¡¡ 1 / 2 | Two "wild card" inputs, our own design after the loopop review and the manual. Each has a **source** (Off, Notes, Input, Side chain, LFO 1, LFO 2, Envelope, Follower) and an **Amount** knob. LFO 1, LFO 2, Envelope and Follower go through the same threshold as audio: a square LFO or a fast envelope fires at full depth, a sine LFO mostly drives (0.2.0). When its signal rises past about 30% of full scale (or on each note, with Notes), a 70 ms decay envelope lifts the cutoff of its two cores, up to 3 octaves times Amount, and as high as the signal rose quickly (a gate or drum hit: fully; a slow rise: barely; a note: its velocity); its two cores also get a small ping. **!!¡¡ 1 acts on the lower peaks (L1, R1), !!¡¡ 2 on the upper peaks (L2, R2).** While its signal is up, !!¡¡ 1 also drives all four cores harder (gentle accent) and !!¡¡ 2 folds them (harsher, with sidebands when its signal is audio). Feed it a trigger stream for kicks and accents, audio for rough, vocal or crushed sounds. |
| Notes ping | Every MIDI note pings all four cores (a short smooth pulse into them, as a trigger into the module's input would). **Level** sets how hard (with velocity), **Length** the pulse's length (short = bright click, long = soft thump). Higher Q rings longer. The HIT lamp flashes on each ping. |
| Key track | The last note moves Frequency, 1 semitone per note from middle C, exactly (the review found the module's own tracking only close). Set Frequency to C4 (261.6 Hz) to play the peaks in tune. |
| Snap, Scale, Key | Pitch Snap (Off / Semitones / Steps) and the 28-scale quantizer with a Key menu, the same as COMPLICATOR and PEDWAR, on the Frequency knob's part of the tuning. Off by default. |
| Outputs L / R rows | The type on each side: **LP**, **BP**, **HP** or **SP** (Smile Pass: the whole sound passes, with a dip at each peak at low Q that becomes a peak as Q rises; the level stays even across the cutoff range). Changing a type cross-fades (20 ms). |
| Mono | Both sides play all four peaks in the L row's type (the module's left output alone). Not with SP, as on the module (its SP outputs are not normalled, to avoid phase cancellation). |
| Mix | The dry input against the filters (100% = filters only, the default). The dry sound is lined up exactly. |
| Out | Output level, -inf to +12 dB. |
| Limit | A soft limiter on the output (from PEDWAR): very linear at normal levels, rounds off towards 0 dB. On by default. |
| Quality | Oversampling 2x / 4x (default) / 8x. Halved at 88.2 / 96 kHz and quartered at 176.4 / 192 kHz (never below 1x), so a high-rate project costs about the same as a 48 kHz one. The latency is the same at every Quality, so Logic never re-aligns the track. Changing it while playing fades out and back in (about 10 ms, no click). |
| Zoom | Panel size 75% to 200% (saved with the project). |

### Modulation (0.2.0): the module's CV inputs, built in

Each of the five targets has a **source** menu and a **depth** knob (an attenuverter: -100% to +100%, 0 at 12:00), like
the module's CV jacks with their attenuverters.

| Target | At full depth |
|---|---|
| Level | moves the Level knob by up to its whole travel (so the VCA keeps its exponential response, as with a CV on the module) |
| Frequency | +-4 octaves |
| Radiate L, Radiate R | move their knob by up to its whole travel. Radiate R's menu starts with **Same as Rad L** (the default): it then takes Rad L's source, with its own depth, as the module's Radiate jacks are normalled. Set both depths the same and the pairs move together; invert one and they move against each other. |
| Q | moves the Q knob by up to its whole travel |

| Source | What it is |
|---|---|
| LFO 1, LFO 2 | **Rate** 0.01 to 20 Hz, or with **Sync** on a length from 8 bars to 1/32 (with dotted and triplet lengths), following Logic's tempo and locked to the bar while Logic plays (it runs on at the tempo while Logic is stopped). **Shape**: Sine, Triangle, Saw up, Saw down, Square, Random steps, Random smooth. Every shape is band-limited (two smoothers at about 160 Hz), so even a 20 Hz square has no hard edge. -1 to +1. |
| Envelope | Started by each MIDI note, as high as its velocity: **Attack** 0.5 ms to 2 s, **Decay** 5 ms to 10 s (to 1%). 0 to 1. Needs notes (the MIDI-controlled effect). |
| Follower | The input's level (the sound being filtered): -48 dB to 0 dB as 0 to 1. **Speed** 1 to 500 ms (how fast it falls; it rises four times as fast). |
| Note sine | A sine at the last note's pitch (middle C until a note is played): audio-rate FM, the manual's "sine wave to FREQ1 CV" for FM plucks. Start with a small depth. |
| Feedback | The right side's output, in the Right type, fed back: the manual's Feedback Distortion patch (choose BP or HP for the right side, and Mono if you only want to hear the left type). |
| Side chain | Logic's side chain audio (audio-rate modulation from another track). |

Note sine, Feedback and Side chain are audio: on Frequency, Radiate and Level they are worked out at the oversampled
rate (every oversampled sample has its own cutoffs). Changing a source menu cross-fades (20 ms), the depths are smoothed
(10 ms), and Level under modulation is smoothed once more (1 ms) so its exponential top never clicks.

### Factory presets (0.2.0)

In Logic's preset menu (top of the plugin window) and in the panel's Preset menu. A preset sets every control except
**Pitch Snap, Scale, Key and Quality** (and Zoom), which stay as you set them. All except Init are **level matched**: their
Out level is set so that, averaged over pink noise, a drum loop and a bass line (each at -18 dB RMS, no MIDI), they come
out as loud as the dry input, within 1 dB (checked on every build). Single sounds can still differ (a band-pass preset is
quieter on a bass line than on pink noise).

| Preset | What it is |
|---|---|
| Init | The first-load settings. |
| Pings | The manual's patch: a trigger stream or drums into the input; Q (from 11:00) sets the decay, Frequency the pitch. |
| FM Plucks | The manual's Pings option: the note sine into Frequency, heavily attenuated. Best with notes. |
| Feedback Distortion | The manual's patch: the right side (BP) back into Frequency; heard: LP, Mono. Q from "liquid metal" to "decayed rust"; Frequency depth and Radiate R for fine control. |
| Spectral Crossfader | The manual's patch: left LP, right HP; Frequency (here also moved slowly by LFO 1) crossfades between them. Two sounds: one in each input side. |
| Transient Resonator | The manual's patch: the input's level into Q (depth full), Q at 11:00, Frequency low, HP, Mono: resonant tails on each transient. |
| Stereo Drift | LFO 1 spreads the left pair; Radiate R follows it inverted (Same as Rad L, -40%). |
| Tempo Wobble | LFO 2 synced to eighth notes on Frequency. |
| Follower Wah | The input's level opens Frequency. |
| Random Peaks | Random steps in sixteenths on Frequency, a slow random drift on both Radiates. |
| Note Sweep | Each MIDI note sweeps Frequency up and back (the envelope). |
| Accents | LFO 1 (square, quarter notes) into !!¡¡ 1, the input's level into !!¡¡ 2. |
| Resonant Pump | LFO 2 (saw down, quarter notes) lifts Q on each beat. |

**Every control was fixed in 0.1.0** (43 controls: ids, order, ranges and menus, including the 19 for milestone 2), so
automation and saved projects never break. They are listed in `check/golden/layout-0.1.0.txt`, which every build checks.

### Decisions (from the manual, the review, and where neither says)

- The VCA comes before the filters (manual, "Level").
- No self-oscillation at any Q, a long ring at the top (loopop review).
- !!¡¡: the review found a decay envelope on two cutoffs, fired at about 1.5 V, as deep as the voltage rose quickly; the
  left input acted on the lower peaks, the right on the upper ones. Perfect Circuit's interview adds distortion on all
  four (left subtler, right harsher with sidebands). The amounts, times and the extra ping are our choices.
- Smile Pass: the review's description (a notch at low resonance; at high resonance nothing is filtered, the peaks are
  added on top).
- Radiate: both cores of a pair move away from Frequency, one down, one up, by the same amount; how far is our choice.
- A MIDI ping goes into the cores after Level, so notes ping even with Level at 0 (a pure MIDI resonator); audio
  triggers go through Level, as on the module.
- Modulation (0.2.0): the manual gives the CV inputs, their attenuverters and the Radiate normalling; the sources, their
  ranges, the depth ranges and the Feedback source's routing (the right side in the Right type) are our choices. The
  module's FREQ2 input (unattenuated) has no separate menu: the Frequency depth covers it.

## Plan

1. **Milestone 1 (0.1.0)**: repo, build, installer, the real panel, the four cores, Radiate L and R, all four types,
   the Level VCA and drive, the !!¡¡ inputs (Off, Notes, Input, Side chain), MIDI pinging and key tracking, Pitch Snap /
   Scale / Key, the outputs grid, Mono, Mix, Out, Limit, Quality, the complete control list. Tested on both Macs.
2. **Milestone 2 (0.2.0, built)**: built-in modulation for the module's CV inputs (two LFOs with tempo sync, a note envelope, an
   input follower, a sine at the played note and a feedback source for Frequency, the side chain; five targets with
   attenuverters: Level, Frequency, Radiate L, Radiate R (following L unless set), Q), the milestone 2 !!¡¡ sources,
   and factory presets (level matched with pink noise, a drum loop and a bass line; the manual's patches: Pings,
   Feedback Distortion, Spectral Crossfader, Transient Resonator; never changing Snap, Scale, Key or Quality). No
   control is added or changed. Tested on the Intel Mac.

## Later (ideas, not built unless asked)

- A knob that blends between the types (today each side picks one).
- A Decay control for the !!¡¡ envelope (today 70 ms).
- Glide on key tracking.

## How it is built and checked

GitHub Actions builds everything; nothing is compiled on a Mac by hand. Every push runs:

- **Engine self-test** (`engine/tests`, plain C++, no Logic): the LP, BP and HP slopes (12 dB per octave) and the
  -3 dB point; Smile Pass flat away from the peaks, a dip at low Q, a peak at high Q, an even level across a cutoff sweep
  on pink noise; the peak height following Q; ping tuning within 5 cents at 44.1 to 192 kHz from 110 Hz to 6 kHz; key
  tracking to the cent; Snap and Scale; Radiate's peak positions (Radiate L moving only the left pair, heard in the
  output); no self-oscillation at full Q in any type; the Q curve up to the default unchanged from 0.1.0 and always rising; how long a ping rings at 1.2 kHz at 2:00 (1 to 2.5 s) and at full (4 to 10 s), and its dying away; noise at Q 2:00 with Level turned down still ringing 0.5 s and 1 s later; a loud resonance staying
  bounded; Level (silence at 0, unity, the exponential curve, the drive's harmonics); Stereo / Mono input; the output
  types, Mono, and Mono not with SP; Mix 0 = the dry sound lined up; the side chain taking over; !!¡¡ 1 and 2 each
  moving only their own two cores, the jump decaying, velocity setting its height, a sharp gate against a slow rise,
  audio into !!¡¡ 2 changing the sound; pings (velocity, pitch, off); random automation of every control every 32
  samples and held settings with notes at 44.1 to 192 kHz (finite and bounded); cutoff sweeps at full Q; every switch
  flipped on a low sine (no clicks); Quality switching (no clicks, the same latency); silence in, silence out; aliasing
  at each Quality; the first-load sound. **Modulation (0.2.0)**: with every modulation Off, the sound sample for sample
  the same as a **frozen copy of the 0.1.1 engine** (`engine/tests/frozen_0_1_1`, never edited; 16 runs at 44.1 to 192
  kHz with random settings, automation, notes, mono input and the side chain: largest difference 0); the LFO's rate,
  its sync to the bar at 132 bpm, all seven shapes band-limited at 20 Hz; the Envelope's peak, attack and decay; the
  Follower's reading; the note sine's FM sidebands; Feedback adding harmonics and staying bounded at full depth; the
  side chain on Level; each target moving what it should (Level opening from 0, Same as Rad L with an inverted depth,
  Radiate R set to Off staying still, Q); the four new !!¡¡ sources firing; no clicks from a 20 Hz square on Level at
  full depth, depths flipped every block or source menus switched while playing; audio-rate modulation at full depth
  and full Q bounded. **Presets**: none changes Snap, Scale, Key or Quality, each bounded with loud noise and notes,
  and each level matched within 1 dB. **CPU, with a hard limit: 2x under 10%, 4x under 15%, 8x under 30% of one core
  at 48 kHz**, now measured with every target modulated (audio sources where they cost most) on top of the 0.1.0 worst
  case (the run's ENGINE-CPU line gives the numbers).
- **Plugin-layer check** (`check/`, `ModuquadCheck`): the control list against the stored 0.1.0 list, plain ids,
  saved projects (this version and every earlier one, missing controls getting defaults), the first-load sound, hosting
  like Logic (mono, stereo, mono-to-stereo, 44.1 to 192 kHz, odd block sizes, notes, bypass, a new sample rate), the
  latency Logic is told against the real one at every Quality, a note pinging on its exact sample, the side chain as a
  MIDI-controlled effect; the panel: every zoom size, the title between its ornaments at five sizes (measured, and in
  the drawn pixels), every text drawn fitting the panel and touching no other (at first load and in busy states), every
  knob value over its whole range and every menu entry fitting its place, no two controls overlapping, the milestone 2
  controls live and the dimming rules (also the modulation's: a depth with its source Off, a source's knobs while
  nothing uses it, Same as Rad L), the stored artwork, the live update much lighter than drawing the whole panel; heavy
  automation of every control with notes; CPU; **(0.2.0)** the factory presets as Logic's preset list (the manual's four
  among them), each setting the controls exactly as the engine's table says and never Snap, Scale, Key or Quality, Init
  the same as the first load, the chosen preset saved with the project, the panel's Preset menu following Logic's and
  loading what is chosen in it; a synced LFO following Logic's tempo and bar through the plugin (1 bar at 96 bpm: every
  cycle starting on its bar line). It also draws pictures of the panel (the `panel-pictures` download of each run,
  including modulation working and two presets).
- **macOS build**: AU and VST3, universal binary checked with `lipo`, ad-hoc signed, Apple's `auval` (a hard gate),
  `pluginval` at strictness 5 for AU and VST3 (also a hard gate), and the package with the installer and INSTALL.txt.

Layout: `engine/` (the sound: plain C++17, no JUCE, reusable), `plugin/` (the AU / VST3 wrapper, controls, panel),
`check/` (the plugin-layer check), `tools/install/` (the shared installer, unchanged).

Codes (fixed for good): AU type `aumf` (MIDI-controlled effect), plugin code `Mqud` (used by no other particledots
plugin), manufacturer `Pdot`, bundle id `com.particledots.moduquad`, internal name `Moduquad`, name in Logic `MODUQUAD`.

## Reused code (all from particledots repos)

- **Anamnesis** (the template): the repo layout, the workflow, the check program, the README and CHANGELOG style, the
  installer, `Style.h` (colours, fonts, drawing helpers; only the panel size and the title's place are MODUQUAD's), the
  panel's knobs, switches and stored-artwork drawing, the fonts.
- **PEDWAR**: the zero-delay-feedback state-variable filter (here four cores with the QPAS-style band-pass feedback),
  the oversampling (`Resampling`) and the click-free Quality switch with the same latency at every Quality, the input
  limiter (band-limited tanh, used as Level's drive) and the soft-knee limiter (Limit), the MIDI note handling, strike
  and key tracking (here Notes ping), Pitch Snap / Scale / Key (`Pitch.h`, `Scales.h`, from COMPLICATOR), and the
  MIDI-controlled effect with a side chain (AU type, buses, the silent-track rule).
- New in 0.2.0: the modulation (LFOs with tempo sync and band-limiting, Envelope, Follower, note sine, Feedback, the
  five targets with cross-faded source menus, audio sources at the oversampled rate), the presets and their level
  matching, the Modulation and Presets sections of the panel.
- New: Radiate, the QPAS-style Q with negative resonance and its soft limit, the exponential Level VCA, Smile Pass, the
  !!¡¡ inputs (threshold, decay envelope, ping, drive and fold), the per-side outputs and Mono, Mix, the MIDI ping
  pulse, the triggers held back to line up with the audio, the live peaks strip, the cores diagram, the panel.
  Small additions to the reused files: a factor of 1 (no oversampling) and filter lengths giving a whole-sample latency
  in `Resampling`, `retune()` in `Nonlinear.h`, a text recorder for the check in `Style.h`.

Fonts: Space Grotesk (SIL Open Font License, `plugin/Fonts/OFL-SpaceGrotesk.txt`) and, for the title, Marcellus (SIL
Open Font License, `plugin/Fonts/OFL-Marcellus.txt`), both built into the plugin.

## Test results

**Milestone 2 (0.2.0), 2026-12-04: works.** Intel Mac (macOS 12.7.8, Logic Pro 10.7.8), run 47430894381, at Quality
8x throughout: every preset through the panel's Preset menu (no preset clearly louder or quieter, no clicks, Quality
stayed at 8x), Transient Resonator on drums, Feedback Distortion across the Q knob, Tempo Wobble in time and following
a tempo change, a 20 Hz square LFO at full depth on Frequency and Level (no clicks), Note Sweep and FM Plucks played as
an AU MIDI-controlled effect with a side chain, and saving and reopening the project: all worked, with no distortion
and no peaks in the noise.

**Milestone 1 (0.1.0 and 0.1.1), 2026-12-04: works.**

- 0.1.0 on the M4 Mac mini (macOS Tahoe, Logic Pro 11.2.2) and the Intel Mac (macOS 12.7.8, Logic Pro 10.7.8): the
  panel, filtering, Radiate, the four types, Mono, MIDI pings, Quality, Zoom, and saving and reopening a project all
  worked. One step failed: with Q at about 2:00, turning Level down left no audible ringing (the Q curve gave rings of
  only about 0.09 s at 2:00 at 1.2 kHz).
- 0.1.1 (Q curve retuned, run 47410017187) on the Intel Mac: the ring after Level is turned down at Q 2:00 and at full
  Q, a smooth rise of resonance from 9:00 to full (no jumps, crackles or runaway), and MIDI pings at 12:00, 2:00 and
  full (longer as Q rises, in tune): all work.
