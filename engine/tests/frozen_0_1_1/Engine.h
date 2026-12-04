// FROZEN COPY of MODUQUAD 0.1.1's engine (commit 936c56a), renamed to namespace mq011. Never edit: the engine test
// compares 0.2.0 and later against it to prove that sounds with every modulation set to Off are unchanged.

// MODUQUAD engine: four state-variable filter cores sharing one Frequency and one Q, spread in stereo pairs by Radiate L
// and Radiate R, with an exponential VCA (Level) before them, the two !!¡¡ inputs, MIDI pings and key tracking.
// Plain C++17, no plugin code. Inspired by the Make Noise QPAS (not a copy, not affiliated).
//
// The plugin wrapper hands it the settings (Params), the MIDI notes and the audio; the engine hands stereo audio back.
// Everything with a nonlinear part runs at 2x, 4x (the default) or 8x the project's sample rate (the Quality menu; halved
// at 88.2 / 96 kHz and quartered at 176.4 / 192 kHz, never below 1x) and is brought back down with a steep filter.
//
// Signal flow, per side (left: cores L1, L2; right: cores R1, R2):
//   input   the track's left and right (or the side chain, while the track has been silent for 2 s and the side chain
//           plays: how Logic feeds a MIDI-controlled effect). Input Mono: both sides get the average of the two.
//   Level   exponential VCA (0 = silent, 0 dB at 0.7, +18 dB at full) -> drive (a band-limited tanh, the PEDWAR input
//           limiter; !!¡¡ 1 pushes it harder) -> fold (!!¡¡ 2, a band-limited sine folder, with sidebands from its own
//           signal) -> + the MIDI ping pulse -> the side's two cores.
//   cores   trapezoidal ("zero-delay feedback") state-variable filters, as in PEDWAR. Their resonance is the QPAS way:
//           the band-pass is fed back into the input. Each core has a fixed damping k0 = 2 (round, Q 0.5); the Q knob
//           sets a feedback f = k0 - 1/Q, so the effective damping is k0 - f r, where r = 1 / sqrt (1 + (P / 0.49)^2) eases
//           the feedback off when the band-pass is loud (P: its power, smoothed: 0.5 ms up, 10 ms down). So the
//           resonance of a quiet signal is exactly 1/Q, a loud one is
//           held near the limit (a resonance stronger than a quiet input, as the manual says), and the damping never
//           reaches zero: no self-oscillation, however high Q is (as the loopop review found on the hardware).
//           Negative f (Q knob left of 9:00) damps the cores more: the peaks dip.
//   outputs each core gives LP, BP, HP and Smile Pass (SP = input - k0 * band-pass: the whole sound passes, with a dip at
//           each peak at low Q that turns into a peak as Q rises). Left out = the average of L1 and L2 in the Left type,
//           right out = R1 and R2 in the Right type. Out Mono = all four in the Left type on both sides (not with SP).
//   then    Mix with the dry input (at the oversampled rate, so they line up) -> Out level -> Limit (soft knee, from
//           PEDWAR) -> down to the project rate.
//
// Frequency: the knob (20 Hz .. 20 kHz) x key tracking (the last MIDI note, from middle C, exact) with Pitch Snap / Scale
// / Key on the knob's part (PEDWAR's quantizer). Radiate moves the lower core of its pair down and the upper core up.
// !!¡¡ 1 acts on the lower cores (L1, R1), !!¡¡ 2 on the upper ones (L2, R2): when its signal rises past 0.3 (or on a
// note, with Notes as the source) a decay envelope (70 ms) lifts their cutoff, by up to 3 octaves x Amount, as high as the
// signal rose quickly (a note: its velocity), and gives them a small ping. While its signal is up, !!¡¡ 1 also drives all
// four cores harder (gentle) and !!¡¡ 2 folds them (harsh, with sidebands at audio rate).

#pragma once
#include "Nonlinear.h"
#include "Params.h"
#include "Pitch.h"
#include "Resampling.h"

#include <atomic>
#include <cmath>

namespace mq011
{
    class Engine
    {
    public:
        static constexpr int kMaxFactor = 8;
        static constexpr int kNumQualities = 3;
        // The oversampling actually used for a Quality at a project rate.
        static int factorFor (int quality, double sampleRate)
        {
            const int base = quality <= 0 ? 2 : (quality >= 2 ? 8 : 4);
            const int div = sampleRate >= 176000.0 ? 4 : (sampleRate >= 88000.0 ? 2 : 1);
            return base / div < 1 ? 1 : base / div;
        }
        static constexpr double kQualityFade = 0.004;   // seconds: fade out, and back in, when Quality changes
        static constexpr double kSidechainHold = 2.0;   // seconds of track silence before the side chain takes over
        static constexpr double kK0 = 2.0;              // the cores' own damping (Q 0.5)
        static constexpr double kFeedbackLimit = 0.7;   // band-pass level where the resonance feedback starts to ease off
        static constexpr double kDrive = 0.8;           // tanh drive: unity for small signals
        static constexpr float kBangThreshold = 0.3f, kBangRearm = 0.15f;
        static constexpr double kBangDecay = 0.070;     // seconds
        static constexpr float kBangKick = 0.35f;       // ping a !!¡¡ trigger gives its two cores (x depth x Amount)
        static constexpr float kMinHz = 5.0f;

        Engine();

        void prepare (double sampleRate, int maxBlockSize);
        void reset();

        // Audio thread only (the wrapper calls these from its processBlock, in time order).
        void setParams (const Params& p) { params = p; }
        void noteOn (int note, float velocity);
        void noteOff (int note);
        void allNotesOff();

        // inL / inR: the track (inR may be nullptr: mono). sideL / sideR: Logic's side chain (either may be nullptr).
        // outL / outR: numSamples each. Never writes to the inputs.
        void process (const float* inL, const float* inR, const float* sideL, const float* sideR, float* outL, float* outR,
                      int numSamples);

        // The same at every Quality for a given project rate (whole project-rate samples).
        int latencySamples() const { return latencyAll; }
        int oversamplingFactor() const { return fac; }

        // The frequency the knob, key tracking and Pitch Snap ask for (before Radiate and !!¡¡), for 'note'.
        static float targetHz (float freqKnob, bool keyTrack, int note, int snap, int scale, int key);

        // For the panel (any thread).
        float coreHz (int c) const       { return shownHz[c].load (std::memory_order_relaxed); }
        float coreActivity (int c) const { return shownAct[c].load (std::memory_order_relaxed); }   // 0..1 (!!¡¡ envelope)
        float bangActivity (int b) const { return shownBang[b].load (std::memory_order_relaxed); }  // 0..1
        float qNow() const               { return shownQ.load (std::memory_order_relaxed); }
        float frequencyNow() const       { return shownF.load (std::memory_order_relaxed); }    // Frequency with key tracking
        float inPeak (int sd) const      { return inMeter[sd].load (std::memory_order_relaxed); }
        float outPeak (int sd) const     { return outMeter[sd].load (std::memory_order_relaxed); }
        int pingCount() const            { return pings.load (std::memory_order_relaxed); }
        bool sidechainFeeding() const    { return scFeeding.load (std::memory_order_relaxed); }

    private:
        struct Ramp      // linear move towards a target, used for every switch so none of them clicks
        {
            float v = 0.0f;
            void to (float target, float step) { v = v < target ? std::min (target, v + step) : std::max (target, v - step); }
        };

        struct Core
        {
            double ic1 = 0.0, ic2 = 0.0;   // integrator states (band-pass, low-pass)
            double bpPrev = 0.0;
            double env = 0.0;              // the band-pass's power (smoothed), for the resonance limit
            double kick = 0.0;
            double g = 0.0;
            float cLogHz = -100.0f;
        };

        struct SineFold   // sin (a x) / a, for the band-limited shaper: unity slope for small x, folds when pushed
        {
            double a = 1.8;
            double f (double x) const { return std::sin (a * x) / a; }
            double F (double x) const { return -std::cos (a * x) / (a * a); }
        };

        struct Bang
        {
            float env = 0.0f;          // the decay envelope (0..1)
            float act = 0.0f;          // how "up" its signal is (0..1), smoothed
            float amount = 0.0f;       // smoothed Amount
            bool armed = true;
            float hist[256] = {};      // its signal over the last millisecond (how quickly it rose)
            int pos = 0;
            float pending = 0.0f;      // a trigger from a note, waiting for the next sample
            float sNow = 0.0f;         // its signal now
        };

        void setQuality (int q);
        void schedule (float ping, float bang0, float bang1);   // a note's triggers, due when its sound reaches the cores
        void updatePitch();
        void stepBang (int b, float s, bool fromAudio);

        Params params;
        double sr = 48000.0, osRate = 192000.0;
        int fac = 4;
        float maxHz = 20000.0f;
        double envAttack = 0.01, envRelease = 0.001;

        // smoothed controls (project rate)
        float logF = 10.0f, tLogF = 10.0f;      // log2 Hz
        float radL = 0.0f, radR = 0.0f;         // octaves
        float logQ = 0.0f;
        float level = 1.0f, mix = 1.0f, outGain = 1.0f, pingGain = 0.0f;
        float smoothPitch = 0.1f, smoothKnob = 0.05f;
        float rampStep = 0.01f, slowStep = 0.001f;
        float bangDecayMul = 0.999f, actUp = 0.1f, actDown = 0.01f;
        int histLen = 48;

        Core cores[kNumCores];
        Bang bang[2];
        nl::Adaa1<nl::Tanh> drive[2];
        nl::Adaa1<SineFold> fold[2];
        nl::Adaa1<nl::Knee> lim[2];
        Ramp side, monoIn, monoOut, limitOn, foldOn;
        Ramp typeL[kNumTypes], typeR[kNumTypes];

        // Triggers from notes and the !!¡¡ signals are held back by the up-sampling filter's delay, so they reach the
        // cores together with the audio they belong to (and pings land where the notes are, after Logic's latency
        // compensation).
        struct Event { long long due; float ping, bang[2]; };
        static constexpr int kMaxEvents = 64;
        Event events[kMaxEvents] {};
        int evHead = 0, evCount = 0;
        long long clock = 0;
        int trigDelay = 0;
        float bangDelay[2][256] = {};
        int bangPos = 0;

        // the MIDI ping pulse (raised cosine, at the oversampled rate)
        double pulseAmp = 0.0;
        int pulsePos = 0, pulseLen = 0;
        float pendingPing = 0.0f;

        Upsampler up[kNumQualities][2];
        Decimator dec[kNumQualities][2];
        int qActive = 1, qPhase = 0, qWait = 0;
        float qGain = 1.0f, qStep = 0.01f;
        int latencyAll = 0;
        int extraDelay[kNumQualities] = {};
        static constexpr int kDelayLen = 64;
        float delL[kDelayLen] = {}, delR[kDelayLen] = {};
        int delPos = 0;
        int scHold = 0, trackHold = 0, holdSamples = 96000;

        int noteStack[128] = {};
        int stackSize = 0;
        int noteNow = 60;
        float gateVel = 0.0f;                   // the velocity of the note held (0 = none): the Notes source's level

        std::atomic<float> shownHz[kNumCores], shownAct[kNumCores], shownBang[2], shownQ, shownF, inMeter[2], outMeter[2];
        std::atomic<int> pings { 0 };
        std::atomic<bool> scFeeding { false };
    };
} // namespace mq011
