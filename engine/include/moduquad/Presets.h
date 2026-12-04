// MODUQUAD engine: the factory presets (0.2.0, milestone 2). Plain C++17, no plugin code.
//
// A preset starts from the first-load settings and changes what it needs. It never changes Pitch Snap, Scale, Key or
// Quality: those are kept from the settings in use (presetParams' 'keep').
//
// Every preset except Init is level matched: its Out level is set so that, averaged over pink noise, a drum loop and a
// bass line (each at -18 dB RMS, no MIDI, as in an Audio FX slot), it comes out as loud as the dry input, within 1 dB.
// The engine test measures this on every build (and "--match" prints the Out levels that would match).
// Four are the patch ideas of the QPAS manual (page 11), made with the plugin's own modulation.

#pragma once
#include "Params.h"

namespace mq
{
namespace presets
{
    inline constexpr int kNumPresets = 13;

    struct Info { const char* name; const char* shortName; };
    inline constexpr Info kInfo[kNumPresets] = {
        { "Init",                 "INIT" },
        { "Pings",                "PINGS" },
        { "FM Plucks",            "FM PLUCKS" },
        { "Feedback Distortion",  "FDBK DIST" },
        { "Spectral Crossfader",  "SPEC XFADE" },
        { "Transient Resonator",  "TRANS RES" },
        { "Stereo Drift",         "DRIFT" },
        { "Tempo Wobble",         "WOBBLE" },
        { "Follower Wah",         "WAH" },
        { "Random Peaks",         "RND PEAKS" },
        { "Note Sweep",           "NOTE SWEEP" },
        { "Accents",              "ACCENTS" },
        { "Resonant Pump",        "PUMP" },
    };

    // The Out level of each preset (dB), from level matching (Init keeps the first-load 0 dB).
    inline constexpr float kOutDb[kNumPresets] = { 0.0f, 3.8f, 5.4f, -3.7f, 2.2f, 3.6f, 5.9f, -3.6f, 4.3f, 0.5f, -1.8f, -4.4f, -0.3f };

    // The Rate knob position that picks a synced length (kDivisionNames), in the middle of its step.
    inline float divisionKnob (int index) { return ((float) index + 0.5f) / (float) kNumDivisions; }
    // The Rate knob position for a free rate in Hz.
    inline float rateKnob (float hz) { return std::log (hz / 0.01f) / std::log (2000.0f); }
    // Radiate R's menu entries: 0 = Same as Rad L, then Off, LFO 1, ... (a ModSource + 1)
    inline int radR (int modSource) { return modSource + 1; }

    inline Params presetParams (int index, const Params& keep)
    {
        Params p;                                         // the first-load settings
        p.snap = keep.snap; p.scale = keep.scale; p.key = keep.key; p.quality = keep.quality;
        const int i = std::clamp (index, 0, kNumPresets - 1);
        switch (i)
        {
            case 1:   // Pings (manual): a trigger stream into the input; Q from 11:00 up sets the decay, Frequency the pitch
                p.q = 0.56f; p.freq = 0.55f; p.level = 0.6f; p.radiateL = 0.0f; p.radiateR = 0.2f;
                p.outLeft = p.outRight = TypeBP;
                p.bangSource[0] = p.bangSource[1] = BangOff;
                break;
            case 2:   // FM Plucks (manual, the Pings option): a sine at the played note into Frequency, heavily attenuated
                p.q = 0.6f; p.freq = 0.55f; p.level = 0.55f; p.radiateL = 0.3f; p.radiateR = 0.45f;
                p.outLeft = p.outRight = TypeBP;
                p.bangSource[0] = p.bangSource[1] = BangOff;
                p.modSource[TargetFreq] = ModNoteSine; p.modDepth[TargetFreq] = 0.06f;
                break;
            case 3:   // Feedback Distortion (manual): the right side (BP) back into Frequency; heard: LP, all four peaks
                p.inputMode = InputMono; p.outMode = OutMono; p.outLeft = TypeLP; p.outRight = TypeBP;
                p.q = 0.45f; p.freq = 0.4f; p.level = 0.75f; p.radiateL = 0.1f; p.radiateR = 0.3f;
                p.bangSource[0] = p.bangSource[1] = BangOff;
                p.modSource[TargetFreq] = ModFeedback; p.modDepth[TargetFreq] = 0.45f;
                break;
            case 4:   // Spectral Crossfader (manual): left LP, right HP; Frequency (here moved slowly by LFO 1) crossfades
                p.outLeft = TypeLP; p.outRight = TypeHP; p.q = 0.3f; p.freq = 0.5f; p.radiateL = p.radiateR = 0.0f;
                p.bangSource[0] = p.bangSource[1] = BangOff;
                p.lfoRate[0] = rateKnob (0.1f);
                p.modSource[TargetFreq] = ModLfo1; p.modDepth[TargetFreq] = 0.5f;
                break;
            case 5:   // Transient Resonator (manual): the input's level into Q (attenuator full), Q at 11:00, Frequency low; HP
                p.outMode = OutMono; p.outLeft = TypeHP; p.outRight = TypeHP;
                p.q = 0.389f; p.freq = 0.45f; p.followSpeed = 0.55f;
                p.bangSource[0] = p.bangSource[1] = BangOff;
                p.modSource[TargetQ] = ModFollow; p.modDepth[TargetQ] = 1.0f;
                break;
            case 6:   // Stereo Drift: LFO 1 spreads the left pair and (through "Same as Rad L", inverted) closes the right
                p.outLeft = p.outRight = TypeBP; p.q = 0.45f; p.freq = 0.55f; p.radiateL = 0.4f; p.radiateR = 0.5f;
                p.bangSource[0] = p.bangSource[1] = BangOff;
                p.lfoRate[0] = rateKnob (0.14f);
                p.modSource[TargetRadL] = ModLfo1; p.modDepth[TargetRadL] = 0.4f;
                p.modSource[TargetRadR] = RadRSameAsL; p.modDepth[TargetRadR] = -0.4f;
                break;
            case 7:   // Tempo Wobble: LFO 2 synced to eighth notes on Frequency
                p.outLeft = p.outRight = TypeLP; p.q = 0.5f; p.freq = 0.5f; p.level = 0.75f;
                p.bangSource[0] = p.bangSource[1] = BangOff;
                p.lfoSync[1] = true; p.lfoRate[1] = divisionKnob (10);
                p.modSource[TargetFreq] = ModLfo2; p.modDepth[TargetFreq] = 0.3f;
                break;
            case 8:   // Follower Wah: the input's level opens Frequency
                p.outLeft = p.outRight = TypeBP; p.q = 0.5f; p.freq = 0.38f; p.radiateL = 0.25f; p.radiateR = 0.4f;
                p.bangSource[0] = p.bangSource[1] = BangOff;
                p.followSpeed = 0.35f;
                p.modSource[TargetFreq] = ModFollow; p.modDepth[TargetFreq] = 0.45f;
                break;
            case 9:   // Random Peaks: random steps in sixteenths on Frequency, a slow random drift on both Radiates
                p.outLeft = p.outRight = TypeBP; p.q = 0.55f; p.freq = 0.55f; p.radiateL = 0.3f; p.radiateR = 0.3f;
                p.bangSource[0] = p.bangSource[1] = BangOff;
                p.lfoShape[0] = ShapeRandomSteps; p.lfoSync[0] = true; p.lfoRate[0] = divisionKnob (13);
                p.lfoShape[1] = ShapeRandomSmooth; p.lfoRate[1] = rateKnob (0.5f);
                p.modSource[TargetFreq] = ModLfo1; p.modDepth[TargetFreq] = 0.35f;
                p.modSource[TargetRadL] = ModLfo2; p.modDepth[TargetRadL] = 0.5f;
                p.modSource[TargetRadR] = RadRSameAsL; p.modDepth[TargetRadR] = 0.5f;
                break;
            case 10:  // Note Sweep: each MIDI note sweeps Frequency up and back (the envelope)
                p.outLeft = p.outRight = TypeLP; p.q = 0.5f; p.freq = 0.35f;
                p.bangSource[0] = p.bangSource[1] = BangOff;
                p.envAttack = 0.05f; p.envDecay = 0.45f;
                p.modSource[TargetFreq] = ModEnv; p.modDepth[TargetFreq] = 0.5f;
                break;
            case 11:  // Accents: LFO 1 (square, quarter notes) into !!¡¡ 1, the input's level into !!¡¡ 2
                p.q = 0.45f; p.freq = 0.55f;
                p.lfoShape[0] = ShapeSquare; p.lfoSync[0] = true; p.lfoRate[0] = divisionKnob (7);
                p.bangSource[0] = BangLfo1; p.bangAmount[0] = 0.6f;
                p.bangSource[1] = BangFollow; p.bangAmount[1] = 0.4f;
                p.followSpeed = 0.3f;
                break;
            case 12:  // Resonant Pump: LFO 2 (saw down, quarter notes) lifts Q on each beat
                p.outLeft = p.outRight = TypeLP; p.q = 0.35f; p.freq = 0.52f;
                p.bangSource[0] = p.bangSource[1] = BangOff;
                p.lfoShape[1] = ShapeSawDown; p.lfoSync[1] = true; p.lfoRate[1] = divisionKnob (7);
                p.modSource[TargetQ] = ModLfo2; p.modDepth[TargetQ] = 0.3f;
                break;
            default:  // Init: the first-load settings
                break;
        }
        p.outDb = kOutDb[i];
        return p;
    }
} // namespace presets
} // namespace mq
