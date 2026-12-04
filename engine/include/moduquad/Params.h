// MODUQUAD engine: every setting the engine reads, and the curves that turn knob positions into sound settings.
// Plain C++17, no plugin code.
//
// The list matches the plugin's full control list, which was fixed in the first build (0.1.0, milestone 1) so that saved
// projects never change. The modulation settings (milestone 2) were already here in 0.1.0 and work from 0.2.0.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace mq
{
    // The four filter cores. "1" is the lower peak of a pair, "2" the upper one (Radiate moves them apart).
    enum Core { L1 = 0, L2 = 1, R1 = 2, R2 = 3, kNumCores = 4 };

    enum InputMode { InputStereo = 0, InputMono = 1 };
    enum OutMode { OutStereo = 0, OutMono = 1 };
    enum Type { TypeLP = 0, TypeBP = 1, TypeHP = 2, TypeSP = 3, kNumTypes = 4 };

    // What drives a !!¡¡ input. LFO 1 .. Follower work from 0.2.0 (milestone 2; silent in 0.1.x).
    enum BangSource { BangOff = 0, BangNotes, BangInput, BangSide, BangLfo1, BangLfo2, BangEnv, BangFollow, kNumBangSources };

    // Milestone 2 (0.2.0): modulation sources and targets.
    enum ModSource { ModOff = 0, ModLfo1, ModLfo2, ModEnv, ModFollow, ModNoteSine, ModFeedback, ModSide, kNumModSources };
    enum ModTarget { TargetLevel = 0, TargetFreq, TargetRadL, TargetRadR, TargetQ, kNumModTargets };
    // Radiate R's source menu has one more entry at the top: "Same as Rad L" (the hardware's normalling).
    enum { RadRSameAsL = 0 };
    enum LfoShape { ShapeSine = 0, ShapeTriangle, ShapeSawUp, ShapeSawDown, ShapeSquare, ShapeRandomSteps, ShapeRandomSmooth, kNumShapes };

    // ------------------------------------------------------------------------------------------------ curves

    // Level (0..1): an exponential VCA before the filters. 0 = silence, 0.7 = unity (0 dB), 1 = +18 dB of drive.
    inline constexpr float kLevelUnity = 0.7f;
    inline float levelGain (float v)
    {
        v = std::clamp (v, 0.0f, 1.0f);
        if (v <= kLevelUnity) { const float r = v / kLevelUnity; return r * r * r; }
        return std::pow (10.0f, 18.0f * (v - kLevelUnity) / (1.0f - kLevelUnity) / 20.0f);
    }
    inline float levelDb (float v)
    {
        const float g = levelGain (v);
        return g <= 1.0e-6f ? -120.0f : 20.0f * std::log10 (g);
    }

    // Frequency (0..1): 20 Hz .. 20 kHz, exponential.
    inline constexpr float kFreqMinHz = 20.0f, kFreqMaxHz = 20000.0f;
    inline float freqHz (float v) { return kFreqMinHz * std::pow (1000.0f, std::clamp (v, 0.0f, 1.0f)); }
    inline float freqKnobFor (float hz) { return std::log (std::clamp (hz, kFreqMinHz, kFreqMaxHz) / kFreqMinHz) / std::log (1000.0f); }

    // Q (0..1). The filters' resonance comes from feeding their band-pass back into their input. The knob sets the
    // resonance of a quiet signal: at 9:00 (1/6 of the travel; the knob turns 270 degrees) there is no peak (Butterworth,
    // Q 0.707); to the left the peaks dip below the rest ("negative resonance", down to Q 0.25); to the right they rise
    // to Q 4500 at full. It never self-oscillates: loud resonance is held back by a soft limit in the feedback (Engine.h).
    //
    // 0.1.1: from 9:00 up to the default (0.35, peaks about +12 dB) the curve is the 0.1.0 one, unchanged. Above it the
    // curve now rises much further (0.1.0 went in a straight line to Q 400, and the rings were far too short), through
    // the points below, joined smoothly (a monotone cubic in octaves of Q, so it always rises and has no corners).
    // A ping at 1.2 kHz then rings, to 60 dB down: about 0.06 s at 12:00, 0.4 s at 1:00, 1.5 s at 2:00, 3.5 s at 3:00 and
    // 5.6 s at full. A ring lasts longer the lower the frequency (6 times as long at 200 Hz).
    inline constexpr float kQZeroAt = 1.0f / 6.0f;
    inline constexpr float kQMin = 0.25f, kQZero = 0.70710678f, kQMax = 4500.0f;
    inline constexpr float kQLineTop = 400.0f;        // the 0.1.0 line, kept from 9:00 up to the default
    inline constexpr int kQPoints = 6;
    inline constexpr float kQPointAt[kQPoints] = { 0.35f, 0.5f, 0.6111111f, 0.7222222f, 0.8333333f, 1.0f };  // default, 12:00 .. 3:00, full
    inline constexpr float kQPointQ[kQPoints]  = { 0.0f,  40.0f, 300.0f, 1200.0f, 2800.0f, kQMax };         // [0]: from the line

    inline float qLine (float v) { return kQZero * std::pow (kQLineTop / kQZero, (v - kQZeroAt) / (1.0f - kQZeroAt)); }

    inline float qValue (float v)
    {
        v = std::clamp (v, 0.0f, 1.0f);
        if (v < kQZeroAt) return kQMin * std::pow (kQZero / kQMin, v / kQZeroAt);
        if (v <= kQPointAt[0]) return qLine (v);

        // the points in octaves of Q, and their slopes (Fritsch-Carlson: never overshoots, so Q always rises with the knob)
        float y[kQPoints], d[kQPoints - 1], m[kQPoints];
        for (int i = 0; i < kQPoints; ++i) y[i] = std::log2 (i == 0 ? qLine (kQPointAt[0]) : kQPointQ[i]);
        for (int i = 0; i < kQPoints - 1; ++i) d[i] = (y[i + 1] - y[i]) / (kQPointAt[i + 1] - kQPointAt[i]);
        m[0] = std::log2 (kQLineTop / kQZero) / (1.0f - kQZeroAt);           // the line's own slope: a smooth join
        for (int i = 1; i < kQPoints - 1; ++i) m[i] = 2.0f / (1.0f / d[i - 1] + 1.0f / d[i]);
        m[kQPoints - 1] = 0.5f * d[kQPoints - 2];                            // levelling off towards full
        int i = 0;
        while (i < kQPoints - 2 && v > kQPointAt[i + 1]) ++i;
        const float h = kQPointAt[i + 1] - kQPointAt[i], u = (v - kQPointAt[i]) / h;
        const float u2 = u * u, u3 = u2 * u;
        const float l2q = (2.0f * u3 - 3.0f * u2 + 1.0f) * y[i] + (u3 - 2.0f * u2 + u) * h * m[i]
                        + (3.0f * u2 - 2.0f * u3) * y[i + 1] + (u3 - u2) * h * m[i + 1];
        return std::exp2 (l2q);
    }
    // The peak's height compared with no resonance (dB): 0 at 9:00, negative to the left. What the panel and Logic show.
    inline float qPeakDb (float v) { return 20.0f * std::log10 (qValue (v) / kQZero); }

    // Radiate (0..1): how far each peak of a pair moves from Frequency, in octaves. Fully left = both on Frequency.
    // The lower peak moves down and the upper one up by this much (so they end up twice as far apart). Finer at the start.
    inline constexpr float kRadiateMaxOct = 2.0f;
    inline float radiateOctaves (float v) { v = std::clamp (v, 0.0f, 1.0f); return kRadiateMaxOct * v * std::sqrt (v); }

    // !!¡¡ amount (0..1): the height of its cutoff jump at full (octaves), and how strongly it distorts.
    inline constexpr float kBangMaxOct = 3.0f;

    // Ping level (0..1): -40 .. +12 dB.   Ping length (0..1): 0.1 .. 20 ms, exponential.
    inline float pingDb (float v) { return -40.0f + 52.0f * std::clamp (v, 0.0f, 1.0f); }
    inline float pingMs (float v) { return 0.1f * std::pow (200.0f, std::clamp (v, 0.0f, 1.0f)); }

    // Out level (dB, -60 .. +12; -60 = silence).
    inline float dbToGain (float db) { return db <= -59.95f ? 0.0f : std::pow (10.0f, db * 0.05f); }

    // Milestone 2 curves (fixed now, so the controls' read-outs never change).
    inline float lfoHz (float v) { return 0.01f * std::pow (2000.0f, std::clamp (v, 0.0f, 1.0f)); }        // 0.01 .. 20 Hz
    inline float envAttackMs (float v) { return 0.5f * std::pow (4000.0f, std::clamp (v, 0.0f, 1.0f)); }  // 0.5 ms .. 2 s
    inline float envDecayMs (float v) { return 5.0f * std::pow (2000.0f, std::clamp (v, 0.0f, 1.0f)); }   // 5 ms .. 10 s
    inline float followMs (float v) { return 1.0f * std::pow (500.0f, std::clamp (v, 0.0f, 1.0f)); }      // 1 .. 500 ms

    // LFO Sync on: the Rate knob picks one of these lengths of one cycle (in beats; a bar is 4 beats), slowest first.
    inline constexpr int kNumDivisions = 16;
    inline constexpr double kDivisionBeats[kNumDivisions] = { 32.0, 16.0, 8.0, 4.0, 2.0, 1.5, 4.0 / 3.0, 1.0, 0.75, 2.0 / 3.0,
                                                              0.5, 0.375, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 };
    inline constexpr const char* kDivisionNames[kNumDivisions] = { "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4 dot",
                                                                   "1/2 trip", "1/4", "1/8 dot", "1/4 trip", "1/8", "1/16 dot",
                                                                   "1/8 trip", "1/16", "1/16 trip", "1/32" };
    inline int divisionIndex (float v) { return std::clamp ((int) (std::clamp (v, 0.0f, 1.0f) * (float) kNumDivisions), 0, kNumDivisions - 1); }

    // Modulation depth (the attenuverters, -1 .. +1) at full: Frequency +-4 octaves; Level, Radiate L / R and Q move their
    // knob by up to its whole travel (so Level keeps its exponential response, as the module's VCA does with a CV).
    inline constexpr float kFreqModOct = 4.0f;

    // "1.20 kHz" / "640 Hz" / "45.3 Hz"
    inline void formatHz (float hz, char* buf, int size)
    {
        if (hz >= 1000.0f) std::snprintf (buf, (size_t) size, "%.2f kHz", hz / 1000.0f);
        else if (hz >= 100.0f) std::snprintf (buf, (size_t) size, "%.0f Hz", hz);
        else std::snprintf (buf, (size_t) size, "%.1f Hz", hz);
    }

    // ------------------------------------------------------------------------------------------------ settings

    struct Params
    {
        // milestone 1
        int inputMode = InputStereo;
        float level = kLevelUnity;
        float freq = 0.5927165f;              // 1.20 kHz
        float q = 0.35f;                      // peaks about +12 dB
        bool keyTrack = true;
        int snap = 0, scale = 0, key = 0;     // Pitch Snap (Off / Semitones / Steps), Scale (Off + 28), Key (C .. B)
        float radiateL = 0.35f, radiateR = 0.6f;
        int bangSource[2] = { BangNotes, BangNotes };
        float bangAmount[2] = { 0.3f, 0.3f };
        bool ping = true;
        float pingLevel = 0.6f, pingLength = 0.3f;
        int outLeft = TypeLP, outRight = TypeLP, outMode = OutStereo;
        float mix = 1.0f;                     // 0 = dry only, 1 = filtered only
        float outDb = 0.0f;
        bool limit = true;
        int quality = 1;                      // 0 = 2x, 1 = 4x, 2 = 8x oversampling (halved at 88.2 kHz and up)

        // milestone 2 (stored since 0.1.0, used from 0.2.0)
        float lfoRate[2] = { 0.4f, 0.55f };
        int lfoShape[2] = { ShapeSine, ShapeSine };
        bool lfoSync[2] = { false, false };
        float envAttack = 0.1f, envDecay = 0.4f, followSpeed = 0.4f;
        // the source menus' entries (Radiate R's menu has "Same as Rad L" first: see modSourceOf)
        int modSource[kNumModTargets] = { ModOff, ModOff, ModOff, RadRSameAsL, ModOff };
        float modDepth[kNumModTargets] = {};
    };

    // The source a target really uses (Radiate R's "Same as Rad L" resolved), as a ModSource.
    inline int modSourceOf (const Params& p, int target)
    {
        if (target != TargetRadR) return std::clamp (p.modSource[target], 0, kNumModSources - 1);
        const int r = p.modSource[TargetRadR];
        if (r == RadRSameAsL) return std::clamp (p.modSource[TargetRadL], 0, kNumModSources - 1);
        return std::clamp (r - 1, 0, kNumModSources - 1);
    }
} // namespace mq
