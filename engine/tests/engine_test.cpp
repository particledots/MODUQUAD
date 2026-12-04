// MODUQUAD engine self-test. Plain C++, no plugin code, no Logic: the build workflow runs it on every push and fails if
// any check fails. Every measurement is made on the sound the engine produces.

#include <moduquad/Engine.h>
#include <moduquad/Presets.h>
#include "frozen_0_1_1/Engine.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <vector>

using namespace mq;

static int checks = 0, failures = 0;

#define CHECK(cond, ...)                                                   \
    do {                                                                   \
        ++checks;                                                          \
        if (! (cond)) {                                                    \
            std::printf ("FAIL line %d: %s   ", __LINE__, #cond);          \
            std::printf (__VA_ARGS__);                                     \
            std::printf ("\n");                                            \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

static constexpr double kPi = 3.14159265358979323846;

// ------------------------------------------------------------------------------------------------ helpers

struct Out { std::vector<float> l, r; };
using Src = std::function<void (long i, float& l, float& r)>;

// Runs an engine for 'seconds', input from src, in blocks of 'block'. before(i) runs before each block.
static void run (Engine& e, double sr, double seconds, const Src& src, Out& out, int block = 256,
                 const std::function<void (long)>& before = {})
{
    const long total = (long) std::lround (seconds * sr);
    std::vector<float> il ((size_t) block), ir ((size_t) block), ol ((size_t) block), orr ((size_t) block);
    long done = 0;
    while (done < total)
    {
        const int n = (int) std::min<long> (block, total - done);
        if (before) before (done);
        for (int i = 0; i < n; ++i) { float a = 0, b = 0; if (src) src (done + i, a, b); il[(size_t) i] = a; ir[(size_t) i] = b; }
        e.process (il.data(), ir.data(), nullptr, nullptr, ol.data(), orr.data(), n);
        for (int i = 0; i < n; ++i) { out.l.push_back (ol[(size_t) i]); out.r.push_back (orr[(size_t) i]); }
        done += n;
    }
}

static Src sine (double sr, double hz, float amp) { return [=] (long i, float& l, float& r) { l = r = amp * (float) std::sin (2.0 * kPi * hz * (double) i / sr); }; }
static Src silence() { return [] (long, float& l, float& r) { l = r = 0.0f; }; }
static Src noise (unsigned seed, float amp)
{
    auto g = std::make_shared<std::mt19937> (seed);
    return [=] (long, float& l, float& r) { std::uniform_real_distribution<float> u (-1.0f, 1.0f); l = amp * u (*g); r = amp * u (*g); };
}

// Pink noise (equal energy per octave; Paul Kellet's filter), the same on both sides unless 'stereo'.
static Src pink (unsigned seed, float amp, bool stereo = false)
{
    struct St { std::mt19937 g; double b[2][7] = {}; double hx[2] = {}, hy[2] = {}; };
    auto st = std::make_shared<St>();
    st->g.seed (seed);
    return [=] (long, float& l, float& r)
    {
        std::uniform_real_distribution<double> u (-1.0, 1.0);
        float out[2];
        for (int c = 0; c < 2; ++c)
        {
            auto& b = st->b[c];
            const double w = u (st->g);
            b[0] = 0.99886 * b[0] + w * 0.0555179; b[1] = 0.99332 * b[1] + w * 0.0750759; b[2] = 0.96900 * b[2] + w * 0.1538520;
            b[3] = 0.86650 * b[3] + w * 0.3104856; b[4] = 0.55000 * b[4] + w * 0.5329522; b[5] = -0.7616 * b[5] - w * 0.0168980;
            const double x = b[0] + b[1] + b[2] + b[3] + b[4] + b[5] + b[6] + w * 0.5362;
            b[6] = w * 0.115926;
            // a gentle low cut at about 20 Hz, so the measurement is not ruled by sub-audio rumble
            st->hy[c] = 0.9974 * (st->hy[c] + x - st->hx[c]);
            st->hx[c] = x;
            out[c] = (float) (amp * 0.11 * st->hy[c]);
        }
        l = out[0]; r = stereo ? out[1] : out[0];
    };
}

static double rms (const std::vector<float>& v, size_t a, size_t b)
{
    b = std::min (b, v.size());
    double s = 0.0;
    for (size_t i = a; i < b; ++i) s += (double) v[i] * v[i];
    return b > a ? std::sqrt (s / (double) (b - a)) : 0.0;
}
static double peak (const std::vector<float>& v, size_t a = 0, size_t b = SIZE_MAX)
{
    b = std::min (b, v.size());
    double m = 0.0;
    for (size_t i = a; i < b; ++i) m = std::max (m, (double) std::fabs (v[i]));
    return m;
}
static double db (double x) { return 20.0 * std::log10 (std::max (1.0e-12, x)); }
// Amplitude of the component at 'hz' (Goertzel, Hann window).
static double amplitudeAt (const std::vector<float>& v, size_t a, size_t b, double hz, double sr)
{
    b = std::min (b, v.size());
    const size_t n = b - a;
    double re = 0.0, im = 0.0, wsum = 0.0;
    for (size_t i = 0; i < n; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (2.0 * kPi * (double) i / (double) (n - 1));
        const double ph = 2.0 * kPi * hz * (double) i / sr;
        re += w * v[a + i] * std::cos (ph);
        im += w * v[a + i] * std::sin (ph);
        wsum += w;
    }
    return 2.0 * std::sqrt (re * re + im * im) / wsum;
}
// The ringing frequency from zero crossings between a and b.
static double ringHz (const std::vector<float>& v, size_t a, size_t b, double sr)
{
    // only while the ring is well above the numerical floor
    double top = 0.0;
    for (size_t i = a; i < b && i < v.size(); ++i) top = std::max (top, (double) std::fabs (v[i]));
    size_t end = a;
    for (size_t i = a; i < b && i < v.size(); ++i) if (std::fabs (v[i]) > top * 1.0e-3) end = i;
    b = end;
    double first = -1.0, last = -1.0;
    int count = 0;
    for (size_t i = a + 1; i < b && i < v.size(); ++i)
        if (v[i - 1] < 0.0f && v[i] >= 0.0f)
        {
            const double t = (double) (i - 1) + (double) (-v[i - 1]) / (double) (v[i] - v[i - 1]);
            if (first < 0.0) first = t; else ++count;
            last = t;
        }
    return count > 0 ? sr * count / (last - first) : 0.0;
}
static double cents (double a, double b) { return 1200.0 * std::log2 (a / b); }
// The largest sudden change of slope (second difference): a click shows as one, a smooth movement does not.
static double maxJerk (const std::vector<float>& v, size_t from = 2)
{
    double m = 0.0;
    for (size_t i = std::max<size_t> (2, from); i < v.size(); ++i) m = std::max (m, (double) std::fabs (v[i] - 2.0f * v[i - 1] + v[i - 2]));
    return m;
}
// How fast the sound changes at its sharpest, as the frequency of a sine of the same peak level that would change as
// fast (Hz). A click reads as several kHz; a smooth, band-limited movement as a few hundred Hz at most.
static double sharpestHz (const std::vector<float>& v, double sr, size_t from = 2)
{
    const double pk = peak (v, from);
    return pk > 0.0 ? sr / (2.0 * kPi) * std::sqrt (maxJerk (v, from) / pk) : 0.0;
}
static double maxStep (const std::vector<float>& v, size_t from = 1)
{
    double m = 0.0;
    for (size_t i = std::max<size_t> (1, from); i < v.size(); ++i) m = std::max (m, (double) std::fabs (v[i] - v[i - 1]));
    return m;
}

// A neutral starting point for measurements: no Radiate, Q at "zero", no !!¡¡, no ping, no limiter, LP both sides.
static Params plain()
{
    Params p;
    p.radiateL = p.radiateR = 0.0f;
    p.q = kQZeroAt;
    p.bangSource[0] = p.bangSource[1] = BangOff;
    p.ping = false;
    p.limit = false;
    return p;
}

static std::unique_ptr<Engine> make (const Params& p, double sr)
{
    auto e = std::make_unique<Engine>();
    e->setParams (p);
    e->prepare (sr, 512);
    return e;
}

// Steady gain (dB) of a quiet sine through the engine, left side.
static double gainAt (const Params& p, double sr, double hz, bool right = false, float amp = 0.02f)
{
    auto e = make (p, sr);
    Out o;
    run (*e, sr, 0.6, sine (sr, hz, amp), o);
    const auto& v = right ? o.r : o.l;
    return db (amplitudeAt (v, (size_t) (0.3 * sr), (size_t) (0.6 * sr), hz, sr) / amp);
}

// ------------------------------------------------------------------------------------------------ 1. filter shapes

static void testShapes()
{
    const double sr = 48000.0, f = 1000.0;
    Params p = plain();
    p.freq = freqKnobFor ((float) f);

    p.outLeft = TypeLP;
    const double lpLow = gainAt (p, sr, f / 8), lpAt = gainAt (p, sr, f), lpHigh = gainAt (p, sr, f * 4), lpHigh8 = gainAt (p, sr, f * 8);
    CHECK (std::fabs (lpLow) < 0.5, "LP passes low frequencies (%.2f dB)", lpLow);
    CHECK (std::fabs (lpAt + 3.01) < 0.5, "LP at the cutoff with Q at 9:00 (no resonance): -3 dB (%.2f)", lpAt);
    CHECK (std::fabs ((lpHigh8 - lpHigh) + 12.0) < 1.0, "LP slope 12 dB per octave (%.2f dB from 4 to 8 kHz)", lpHigh8 - lpHigh);

    p.outLeft = TypeHP;
    const double hpHigh = gainAt (p, sr, f * 8), hpAt = gainAt (p, sr, f), hpLow = gainAt (p, sr, f / 4), hpLow8 = gainAt (p, sr, f / 8);
    CHECK (std::fabs (hpHigh) < 0.5 && std::fabs (hpAt + 3.01) < 0.5, "HP passes highs, -3 dB at the cutoff (%.2f, %.2f)", hpHigh, hpAt);
    CHECK (std::fabs ((hpLow8 - hpLow) + 12.0) < 1.0, "HP slope 12 dB per octave (%.2f)", hpLow8 - hpLow);

    p.outLeft = TypeBP;
    const double bpAt = gainAt (p, sr, f), bpOff = gainAt (p, sr, f * 8);
    CHECK (bpAt - bpOff > 15.0, "BP peaks at the cutoff (%.1f dB above 3 octaves away)", bpAt - bpOff);

    // Smile Pass: flat away from the peaks; a dip at the cutoff at low Q that turns into a peak at high Q
    p.outLeft = TypeSP;
    const double spLow = gainAt (p, sr, f / 16), spHigh = gainAt (p, sr, f * 16), spDip = gainAt (p, sr, f);
    CHECK (std::fabs (spLow) < 0.5 && std::fabs (spHigh) < 0.5, "Smile Pass keeps the whole sound away from the peaks (%.2f, %.2f dB)", spLow, spHigh);
    CHECK (spDip < -5.0, "Smile Pass at Q 9:00: a dip at the cutoff (%.1f dB)", spDip);
    p.q = 0.6f;
    const double spPeak = gainAt (p, sr, f);
    CHECK (spPeak > 15.0, "Smile Pass at high Q: a peak at the cutoff (%.1f dB)", spPeak);
    std::printf ("shapes: LP -3 dB point %.2f, slope %.1f dB/oct; HP %.2f, %.1f; SP dip %.1f dB, peak %.1f dB\n",
                 lpAt, lpHigh8 - lpHigh, hpAt, hpLow8 - hpLow, spDip, spPeak);

    // Q curve (0.1.1): from fully left up to the default it is exactly the 0.1.0 curve (a frozen copy below), and above
    // it Q always rises, to the top
    {
        auto q010 = [] (float v)                                        // 0.1.0's qValue, frozen
        {
            if (v >= 1.0f / 6.0f) return 0.70710678f * std::pow (400.0f / 0.70710678f, (v - 1.0f / 6.0f) / (5.0f / 6.0f));
            return 0.25f * std::pow (0.70710678f / 0.25f, v / (1.0f / 6.0f));
        };
        double worst = 0.0;
        for (int i = 0; i <= 350; ++i) worst = std::max (worst, (double) std::fabs (std::log2 (qValue (i / 1000.0f) / q010 (i / 1000.0f))));
        CHECK (worst < 1.0e-5, "Q curve up to the default (0.35) unchanged from 0.1.0 (largest difference %.1e octaves)", worst);
        bool rises = true;
        for (int i = 1; i <= 10000; ++i) if (qValue (i / 10000.0f) <= qValue ((i - 1) / 10000.0f)) rises = false;
        CHECK (rises && std::fabs (qValue (1.0f) - kQMax) < 0.01f, "Q rises all the way, to %.0f at full", qValue (1.0f));
    }
    // Q: the peak height follows the knob (very quiet signal: the feedback limit not reached)
    p.outLeft = TypeLP;
    for (float q : { 0.0f, 0.35f, 0.5f })
    {
        p.q = q;
        const double want = 20.0 * std::log10 (qValue (q));
        const double got = gainAt (p, sr, f, false, 0.0002f);
        CHECK (std::fabs (got - want) < 0.6, "Q knob %.2f: LP at the cutoff %.2f dB, expected %.2f", q, got, want);
    }
}

// ------------------------------------------------------------------------------------------------ 2. tuning, Radiate, notes

static double pingRing (Params p, double sr, int note, double& ringFreq, double seconds = 0.5)
{
    p.ping = true;
    p.level = 0.0f;
    auto e = make (p, sr);
    e->noteOn (note, 1.0f);
    Out o;
    run (*e, sr, seconds, silence(), o);
    ringFreq = ringHz (o.l, (size_t) (0.05 * sr), (size_t) (seconds * sr), sr);
    return peak (o.l);
}

static void testTuning()
{
    for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
        for (double hz : { 110.0, 1000.0, 6000.0 })
        {
            Params p = plain();
            p.q = 0.75f;
            p.keyTrack = false;
            p.freq = freqKnobFor ((float) hz);
            p.outLeft = TypeBP;
            double rf = 0.0;
            const double pk = pingRing (p, sr, 60, rf);
            CHECK (std::fabs (cents (rf, hz)) < 5.0 && pk > 0.01, "%.0f Hz project: a ping rings at %.0f Hz (%.2f, %.1f cents, level %.3f)",
                   sr, hz, rf, cents (rf, hz), pk);
        }
    // Key tracking: Frequency at C4, note A4 rings at 440 Hz, exactly
    {
        Params p = plain();
        p.q = 0.75f;
        p.freq = freqKnobFor (261.6256f);
        p.outLeft = TypeBP;
        double rf = 0.0;
        pingRing (p, 48000.0, 69, rf);
        CHECK (std::fabs (cents (rf, 440.0)) < 2.0, "key tracking: Frequency C4 + note A4 = %.2f Hz (%.2f cents)", rf, cents (rf, 440.0));
        std::printf ("key tracking: C4 + A4 rings at %.3f Hz (%.2f cents)\n", rf, cents (rf, 440.0));
        // Pitch Snap: Frequency a little above C4, Snap Semitones: lands on C4 (note 60 = C4)
        p.freq = freqKnobFor (266.0f);
        p.snap = pitch::SnapSemitones;
        pingRing (p, 48000.0, 60, rf);
        CHECK (std::fabs (cents (rf, 261.6256)) < 2.0, "Pitch Snap Semitones: 266 Hz lands on C4 (%.2f Hz)", rf);
        // Scale: C major, key D (D Dorian set), Frequency at C#4 offset from the note: lands on an allowed note
        p.snap = 0; p.scale = 1; p.key = 2; p.freq = freqKnobFor (277.18f);
        const float t = Engine::targetHz (p.freq, true, 62, p.snap, p.scale, p.key);
        const double semis = 12.0 * std::log2 (t / 293.6648);
        const int pc = ((int) std::lround (semis) % 12 + 12) % 12;
        CHECK (std::fabs (semis - std::round (semis)) < 0.01 && pc != 1, "Scale Major in D: the offset lands on whole, allowed notes (%.2f)", semis);
    }
    // Radiate: L1 goes down, L2 up, by the same octaves; the right pair is untouched by Radiate L
    {
        const double sr = 48000.0, f = 800.0;
        Params p = plain();
        p.freq = freqKnobFor ((float) f);
        p.radiateL = 0.5f;
        p.radiateR = 0.0f;
        auto e = make (p, sr);
        Out o;
        run (*e, sr, 0.1, silence(), o);
        const double s = radiateOctaves (0.5f);
        CHECK (std::fabs (cents (e->coreHz (L1), f * std::exp2 (-s))) < 1.0 && std::fabs (cents (e->coreHz (L2), f * std::exp2 (s))) < 1.0,
               "Radiate L 50%%: L1 %.1f Hz, L2 %.1f Hz (expected %.1f, %.1f)", e->coreHz (L1), e->coreHz (L2), f * std::exp2 (-s), f * std::exp2 (s));
        CHECK (std::fabs (cents (e->coreHz (R1), f)) < 1.0 && std::fabs (cents (e->coreHz (R2), f)) < 1.0, "Radiate L does not move the right pair");
        // .. and heard: with high Q, the left output has its two peaks there, the right one at Frequency
        p.q = 0.6f;
        p.outLeft = p.outRight = TypeBP;
        const double atLo = gainAt (p, sr, f * std::exp2 (-s)), atHi = gainAt (p, sr, f * std::exp2 (s)), atF = gainAt (p, sr, f);
        const double rAtF = gainAt (p, sr, f, true), rAtLo = gainAt (p, sr, f * std::exp2 (-s), true);
        CHECK (atLo > atF + 10.0 && atHi > atF + 10.0, "left output: peaks at both Radiate positions (%.1f, %.1f dB, %.1f between)", atLo, atHi, atF);
        CHECK (rAtF > rAtLo + 10.0, "right output: one peak at Frequency (%.1f dB, %.1f off it)", rAtF, rAtLo);
        // Radiate fully left: both peaks on Frequency
        p.radiateL = 0.0f;
        auto e2 = make (p, sr);
        Out o2;
        run (*e2, sr, 0.05, silence(), o2);
        CHECK (e2->coreHz (L1) == e2->coreHz (L2), "Radiate fully left: the pair sits on one frequency");
    }
}

// ------------------------------------------------------------------------------------------------ 3. resonance

static void testResonance()
{
    const double sr = 48000.0;
    // Never self-oscillates: nothing in, nothing out, at full Q, every type
    for (int t = 0; t < kNumTypes; ++t)
    {
        Params p = plain();
        p.q = 1.0f;
        p.outLeft = p.outRight = t;
        auto e = make (p, sr);
        Out o;
        run (*e, sr, 3.0, silence(), o);
        CHECK (peak (o.l) == 0.0 && peak (o.r) == 0.0, "full Q, type %d, no input: silence (no self-oscillation)", t);
    }
    // How long a ping rings (to 60 dB below its peak) at 1.2 kHz: about 1-2 s at 2:00 on the knob (0.722, the knob turns
    // 270 degrees), several seconds at full Q; and then it dies away completely
    {
        auto ringTime = [&] (float q, double seconds, double& tail)
        {
            Params p = plain();
            p.q = q;
            p.keyTrack = false;
            p.freq = freqKnobFor (1200.0f);
            p.ping = true;
            p.level = 0.0f;
            auto e = make (p, sr);
            e->noteOn (60, 1.0f);
            Out o;
            run (*e, sr, seconds, silence(), o);
            const double start = peak (o.l, 0, (size_t) (0.2 * sr));
            size_t t60 = 0;
            for (size_t i = (size_t) (0.02 * sr); i + 480 <= o.l.size(); i += 480)
                if (peak (o.l, i, i + 480) < start * 1.0e-3) { t60 = i; break; }
            tail = peak (o.l, o.l.size() - (size_t) (0.5 * sr)) / start;
            return t60 == 0 ? seconds : (double) t60 / sr;
        };
        double tail2 = 0.0, tailFull = 0.0;
        const double at2 = ringTime (0.5f + 60.0f / 270.0f, 10.0, tail2);
        const double full = ringTime (1.0f, 30.0, tailFull);
        CHECK (at2 > 1.0 && at2 < 2.5, "Q at 2:00, 1.2 kHz: a ping rings for %.2f s before falling 60 dB (want 1 to 2.5 s)", at2);
        CHECK (full > 4.0 && full < 10.0, "full Q, 1.2 kHz: a ping rings for %.2f s before falling 60 dB (want 4 to 10 s)", full);
        CHECK (tailFull < 1.0e-5, "full Q: and then dies away (%.2e of its peak after 30 s)", tailFull);
        std::printf ("ring at 1.2 kHz to -60 dB: Q at 2:00 %.2f s, full Q %.2f s (after 30 s: %.1f dB)\n", at2, full, db (tailFull));
    }
    // The Logic test that failed in 0.1.0: noise playing, Q at 2:00, Level turned down -> the filters keep ringing
    {
        Params p = plain();
        p.q = 0.5f + 60.0f / 270.0f;
        p.keyTrack = false;
        p.freq = freqKnobFor (1200.0f);
        p.ping = false;
        auto e = make (p, sr);
        Out o;
        const double off = 1.0;
        bool down = false;
        run (*e, sr, 4.0, noise (9, 0.25f), o, 256, [&] (long pos)
        {
            if (! down && pos >= (long) (off * sr)) { p.level = 0.0f; e->setParams (p); down = true; }
        });
        const double before = peak (o.l, (size_t) (0.5 * sr), (size_t) (off * sr));
        const double half = peak (o.l, (size_t) ((off + 0.5) * sr), (size_t) ((off + 0.6) * sr));
        const double one = peak (o.l, (size_t) ((off + 1.0) * sr), (size_t) ((off + 1.1) * sr));
        CHECK (db (half / before) > -35.0, "Q at 2:00, Level turned down: still ringing 0.5 s later (%.1f dB)", db (half / before));
        CHECK (db (one / before) > -60.0, "Q at 2:00, Level turned down: still audible 1 s later (%.1f dB)", db (one / before));
        CHECK (peak (o.l, (size_t) (3.5 * sr)) < before, "and fading (%.1f dB after 2.5 s)", db (peak (o.l, (size_t) (3.5 * sr)) / before));
        std::printf ("ring at Q 2:00 after Level down, 1.2 kHz: %.1f dB at 0.5 s, %.1f dB at 1 s\n", db (half / before), db (one / before));
    }
    // A loud input near the cutoff at full Q stays bounded (the feedback limit), a quiet one makes a stronger resonance
    {
        Params p = plain();
        p.q = 1.0f;
        p.freq = freqKnobFor (500.0f);
        p.keyTrack = false;
        auto e = make (p, sr);
        Out loud;
        run (*e, sr, 2.0, sine (sr, 500.0, 0.8f), loud);
        auto e2 = make (p, sr);
        Out quiet;
        run (*e2, sr, 2.0, sine (sr, 500.0, 0.01f), quiet);
        const double pl = peak (loud.l), pq = peak (quiet.l, (size_t) (1.0 * sr));
        CHECK (pl < 3.0, "full Q, loud input on the cutoff: bounded (peak %.2f)", pl);
        CHECK (pq > 0.1, "full Q, quiet input (-40 dB): the resonance is much louder than the input (%.2f)", pq);
        std::printf ("resonance at full Q: loud input -> peak %.2f, -40 dB input -> %.2f\n", pl, pq);
    }
}

// ------------------------------------------------------------------------------------------------ 4. Level, inputs, outputs

static void testLevelAndRouting()
{
    const double sr = 48000.0;
    // Level 0 = silence; Level at 0.7 = unity
    {
        Params p = plain();
        p.level = 0.0f;
        auto e = make (p, sr);
        Out o;
        run (*e, sr, 0.5, noise (3, 0.5f), o);
        CHECK (peak (o.l) == 0.0 && peak (o.r) == 0.0, "Level at 0: silence");
        p.level = kLevelUnity;
        p.freq = 1.0f;
        CHECK (std::fabs (gainAt (p, sr, 200.0)) < 0.3, "Level 0 dB: unity for a quiet sine below the cutoff (%.2f)", gainAt (p, sr, 200.0));
        p.level = 0.35f;
        CHECK (std::fabs (gainAt (p, sr, 200.0) - levelDb (0.35f)) < 0.3, "Level halfway down: %.1f dB (exponential)", gainAt (p, sr, 200.0));
    }
    // Level above unity drives the cores: more harmonics
    {
        Params p = plain();
        p.freq = 1.0f;
        auto thd = [&] (float lvl)
        {
            Params q = p;
            q.level = lvl;
            auto e = make (q, sr);
            Out o;
            run (*e, sr, 0.5, sine (sr, 200.0, 0.4f), o);
            const double f1 = amplitudeAt (o.l, (size_t) (0.2 * sr), (size_t) (0.5 * sr), 200.0, sr);
            const double h3 = amplitudeAt (o.l, (size_t) (0.2 * sr), (size_t) (0.5 * sr), 600.0, sr);
            return db (h3 / f1);
        };
        const double clean = thd (0.5f), driven = thd (1.0f);
        CHECK (driven > clean + 20.0 && driven > -30.0, "Level full drives the filters (3rd harmonic %.1f dB, at -10 dB Level %.1f dB)", driven, clean);
    }
    // Inputs: Stereo keeps the sides apart, Mono feeds all four from both
    {
        Params p = plain();
        p.freq = 1.0f;
        auto leftOnly = [] (long i, float& l, float& r) { l = 0.3f * (float) std::sin (2.0 * kPi * 300.0 * (double) i / 48000.0); r = 0.0f; };
        auto e = make (p, sr);
        Out o;
        run (*e, sr, 0.5, leftOnly, o);
        CHECK (rms (o.l, 4800, 24000) > 0.1 && rms (o.r, 0, 24000) == 0.0, "Input Stereo: a left-only input stays on the left");
        p.inputMode = InputMono;
        auto e2 = make (p, sr);
        Out o2;
        run (*e2, sr, 0.5, leftOnly, o2);
        CHECK (rms (o2.r, 4800, 24000) > 0.05 && std::fabs (rms (o2.l, 4800, 24000) - rms (o2.r, 4800, 24000)) < 1e-4, "Input Mono: both sides get it");
    }
    // Outputs: per-side type; Mono puts all four peaks (the Left type) on both sides; not with SP
    {
        Params p = plain();
        p.radiateL = 0.4f; p.radiateR = 0.8f; p.q = 0.5f;
        p.outLeft = TypeLP; p.outRight = TypeHP;
        auto e = make (p, sr);
        Out o;
        run (*e, sr, 1.0, noise (5, 0.2f), o);
        CHECK (std::fabs (rms (o.l, 4800, 48000) - rms (o.r, 4800, 48000)) > 0.005, "Left LP and Right HP differ");
        p.outMode = OutMono;
        auto e2 = make (p, sr);
        Out o2;
        run (*e2, sr, 1.0, noise (5, 0.2f), o2);
        double diff = 0.0;
        for (size_t i = 0; i < o2.l.size(); ++i) diff = std::max (diff, (double) std::fabs (o2.l[i] - o2.r[i]));
        CHECK (diff < 1e-6, "Out Mono: both sides the same (all four peaks)");
        p.outLeft = TypeSP;
        auto e3 = make (p, sr);
        Out o3;
        run (*e3, sr, 1.0, noise (5, 0.2f), o3);
        diff = 0.0;
        for (size_t i = 4800; i < o3.l.size(); ++i) diff = std::max (diff, (double) std::fabs (o3.l[i] - o3.r[i]));
        CHECK (diff > 1e-3, "Out Mono does nothing while the Left type is Smile Pass (as on the hardware)");
    }
    // Mix 0 = the dry input exactly (delayed by the latency), Mix 1 = the filters only
    {
        Params p = Params();
        p.mix = 0.0f;
        p.limit = false;
        p.ping = false;
        auto e = make (p, sr);
        Out o;
        std::vector<float> inL;
        run (*e, sr, 0.5, [&] (long i, float& l, float& r)
        {
            const double t = (double) i / sr;
            l = r = (float) (0.3 * std::sin (2.0 * kPi * 1000.0 * t) + 0.2 * std::sin (2.0 * kPi * 5170.0 * t));
            inL.push_back (l);
        }, o);
        const int lat = e->latencySamples();
        double err = 0.0;
        for (size_t i = (size_t) lat + 200; i < o.l.size(); ++i) err = std::max (err, (double) std::fabs (o.l[i] - inL[i - (size_t) lat]));
        CHECK (err < 1e-3, "Mix 0: the dry sound, lined up with the latency (%d samples; error %.2e)", lat, err);
    }
    // Smile Pass keeps an even level while the cutoff sweeps (pink noise, the default Q and Radiate); LP does not
    {
        Params p = plain();
        p.q = Params().q;
        p.radiateL = Params().radiateL;
        auto sweepLevels = [&] (int type, double& lowest, double& highest)
        {
            lowest = 1e9; highest = -1e9;
            for (double hz : { 60.0, 150.0, 400.0, 1000.0, 2500.0, 6000.0, 12000.0 })
            {
                Params q = p;
                q.outLeft = type;
                q.freq = freqKnobFor ((float) hz);
                auto e = make (q, sr);
                Out o;
                std::vector<float> in;
                auto src = pink (11, 0.1f);
                run (*e, sr, 1.0, [&] (long i, float& l, float& r) { src (i, l, r); in.push_back (l); }, o);
                const double lv = db (rms (o.l, 4800, 48000) / rms (in, 4800, 48000));
                lowest = std::min (lowest, lv); highest = std::max (highest, lv);
            }
        };
        double spLo, spHi, lpLo, lpHi;
        sweepLevels (TypeSP, spLo, spHi);
        sweepLevels (TypeLP, lpLo, lpHi);
        CHECK (spLo > -3.0 && spHi < 3.0, "Smile Pass level across a cutoff sweep stays within 3 dB (%.1f .. %.1f dB)", spLo, spHi);
        CHECK (spHi - spLo < 1.5 && lpHi - lpLo > 4.0, "Smile Pass moves %.1f dB over the sweep, LP %.1f dB", spHi - spLo, lpHi - lpLo);
        std::printf ("cutoff sweep on pink noise: Smile Pass %.1f .. %.1f dB, LP %.1f .. %.1f dB\n", spLo, spHi, lpLo, lpHi);
    }
    // The side chain takes over after the track has been silent for 2 s (a MIDI-controlled effect in Logic)
    {
        Params p = plain();
        p.freq = 1.0f;
        auto e = make (p, sr);
        std::vector<float> sc (256), tr (256), ol (256), orr (256);
        std::vector<float> all;
        for (int blk = 0; blk < (int) (4.0 * sr / 256); ++blk)
        {
            for (int i = 0; i < 256; ++i)
            {
                const double t = (blk * 256 + i) / sr;
                sc[(size_t) i] = 0.3f * (float) std::sin (2.0 * kPi * 700.0 * t);
                tr[(size_t) i] = t < 1.0 ? 0.3f * (float) std::sin (2.0 * kPi * 300.0 * t) : 0.0f;
            }
            e->process (tr.data(), tr.data(), sc.data(), sc.data(), ol.data(), orr.data(), 256);
            all.insert (all.end(), ol.begin(), ol.end());
        }
        const double trackEarly = amplitudeAt (all, (size_t) (0.3 * sr), (size_t) (0.9 * sr), 300.0, sr);
        const double sideEarly = amplitudeAt (all, (size_t) (0.3 * sr), (size_t) (0.9 * sr), 700.0, sr);
        const double sideMid = amplitudeAt (all, (size_t) (1.5 * sr), (size_t) (2.8 * sr), 700.0, sr);
        const double sideLate = amplitudeAt (all, (size_t) (3.3 * sr), (size_t) (3.9 * sr), 700.0, sr);
        CHECK (trackEarly > 0.25 && sideEarly < 1e-4 && sideMid < 1e-4 && sideLate > 0.25 && e->sidechainFeeding(),
               "side chain: the track is filtered while it plays; 2 s after it stops the side chain takes over (%.3f %.5f %.5f %.3f)",
               trackEarly, sideEarly, sideMid, sideLate);
    }
}

// ------------------------------------------------------------------------------------------------ 5. !!¡¡ and ping

static void testBang()
{
    const double sr = 48000.0;
    // !!¡¡ 1 from notes: L1 and R1 jump up, L2 and R2 stay; the envelope decays
    {
        Params p = plain();
        p.freq = freqKnobFor (500.0f);
        p.keyTrack = false;
        p.radiateL = p.radiateR = 0.3f;
        p.bangSource[0] = BangNotes;
        p.bangAmount[0] = 1.0f;
        auto e = make (p, sr);
        Out o;
        run (*e, sr, 0.05, silence(), o);
        const float before[4] = { e->coreHz (0), e->coreHz (1), e->coreHz (2), e->coreHz (3) };
        e->noteOn (60, 1.0f);
        run (*e, sr, 0.001, silence(), o, 16);
        const double up1 = std::log2 (e->coreHz (L1) / before[L1]), upR1 = std::log2 (e->coreHz (R1) / before[R1]);
        CHECK (up1 > 2.5 && upR1 > 2.5, "!!¡¡ 1 on a note: L1 and R1 jump up (%.2f, %.2f octaves)", up1, upR1);
        CHECK (e->coreHz (L2) == before[L2] && e->coreHz (R2) == before[R2], "!!¡¡ 1 leaves L2 and R2 alone");
        run (*e, sr, 0.5, silence(), o);
        CHECK (std::log2 (e->coreHz (L1) / before[L1]) < 0.01, "the jump decays away (%.3f octaves left after 0.5 s)", std::log2 (e->coreHz (L1) / before[L1]));
        // !!¡¡ 2 acts on the upper cores
        p.bangSource[0] = BangOff; p.bangSource[1] = BangNotes; p.bangAmount[1] = 1.0f;
        auto e2 = make (p, sr);
        run (*e2, sr, 0.05, silence(), o);
        const float b2[4] = { e2->coreHz (0), e2->coreHz (1), e2->coreHz (2), e2->coreHz (3) };
        e2->noteOn (60, 0.5f);
        run (*e2, sr, 0.001, silence(), o, 16);
        const double up2 = std::log2 (e2->coreHz (L2) / b2[L2]);
        CHECK (up2 > 1.2 && up2 < 1.6 && e2->coreHz (L1) == b2[L1] && e2->coreHz (R1) == b2[R1],
               "!!¡¡ 2 on a note of velocity 0.5: L2, R2 jump %.2f octaves (about half of 3), L1, R1 stay", up2);
    }
    // From the input: a sharp gate fires at full depth, a slow rise only a little (as the loopop review found)
    {
        Params p = plain();
        p.freq = freqKnobFor (300.0f);
        p.keyTrack = false;
        p.bangSource[0] = BangInput;
        p.bangAmount[0] = 1.0f;
        auto depthFor = [&] (double riseSeconds)
        {
            auto e = make (p, sr);
            Out o;
            run (*e, sr, 0.05, silence(), o);
            const float base = e->coreHz (L1);
            double best = 0.0;
            const long rise = std::max (1L, (long) (riseSeconds * sr));
            run (*e, sr, riseSeconds + 0.02, [&] (long i, float& l, float& r) { l = r = 0.8f * std::min (1.0f, (float) i / (float) rise); }, o, 16,
                 [&] (long) { best = std::max (best, (double) std::log2 (e->coreHz (L1) / base)); });
            return best;
        };
        const double sharp = depthFor (0.0), slow = depthFor (0.3);
        CHECK (sharp > 2.5 && slow < 0.2, "!!¡¡ from the input: a gate jumps %.2f octaves, a 300 ms rise only %.2f", sharp, slow);
        std::printf ("!!¡¡ threshold: sharp gate %.2f octaves, slow 300 ms rise %.2f octaves\n", sharp, slow);
    }
    // Audio into !!¡¡ 2: changes the sound (folds, sidebands), stays bounded
    {
        Params p = Params();
        p.ping = false;
        p.bangSource[0] = BangOff;
        p.bangSource[1] = BangInput;
        p.bangAmount[1] = 1.0f;
        p.level = 0.9f;
        auto e = make (p, sr);
        Out o;
        run (*e, sr, 2.0, sine (sr, 220.0, 0.6f), o);
        Params off = p;
        off.bangSource[1] = BangOff;
        auto e2 = make (off, sr);
        Out o2;
        run (*e2, sr, 2.0, sine (sr, 220.0, 0.6f), o2);
        double diff = 0.0;
        for (size_t i = 0; i < o.l.size(); ++i) diff += std::fabs (o.l[i] - o2.l[i]);
        diff /= (double) o.l.size();
        CHECK (diff > 0.01 && peak (o.l) < 1.05, "audio into !!¡¡ 2: a different sound (mean difference %.3f), bounded by the limiter (%.2f)", diff, peak (o.l));
    }
    // Ping: each note pings all four cores, velocity sets how hard, Ping off = nothing
    {
        Params p = plain();
        p.q = 0.6f;
        p.freq = freqKnobFor (440.0f);
        p.keyTrack = false;
        double rf;
        p.ping = true;
        p.level = 0.0f;
        auto loudness = [&] (float vel)
        {
            auto e = make (p, sr);
            e->noteOn (60, vel);
            Out o;
            run (*e, sr, 0.3, silence(), o);
            return std::max (peak (o.l), peak (o.r));
        };
        const double full = loudness (1.0f), half = loudness (0.5f);
        CHECK (full > 0.05 && std::fabs (db (half / full) + 6.0) < 1.0, "ping: velocity sets the level (full %.3f, half %.1f dB)", full, db (half / full));
        pingRing (p, sr, 60, rf);
        CHECK (std::fabs (cents (rf, 440.0)) < 5.0, "ping rings at the cutoff (%.1f Hz)", rf);
        p.ping = false;
        CHECK (loudness (1.0f) == 0.0, "Ping off: notes make no sound");
    }
}

// ------------------------------------------------------------------------------------------------ 6. stability and clicks

static void testStability()
{
    for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        Params p;
        auto e = make (p, sr);
        std::mt19937 g (101u + (unsigned) sr);
        std::uniform_real_distribution<float> u (0.0f, 1.0f);
        std::uniform_int_distribution<int> menu (0, 7);
        Out o;
        auto in = noise (7, 0.9f);
        long n = 0;
        run (*e, sr, 30.0, [&] (long i, float& l, float& r) { in (i, l, r); if ((i / 4800) % 3 == 0) l = r = (i % 120 < 60) ? 0.9f : -0.9f; }, o, 32,
             [&] (long)
             {
                 Params q;
                 q.inputMode = menu (g) % 2; q.level = u (g); q.freq = u (g); q.q = u (g); q.keyTrack = u (g) > 0.5f;
                 q.snap = menu (g) % 3; q.scale = menu (g) * 3; q.key = menu (g);
                 q.radiateL = u (g); q.radiateR = u (g);
                 q.bangSource[0] = menu (g); q.bangSource[1] = menu (g); q.bangAmount[0] = u (g); q.bangAmount[1] = u (g);
                 q.ping = u (g) > 0.3f; q.pingLevel = u (g); q.pingLength = u (g);
                 q.outLeft = menu (g) % 4; q.outRight = menu (g) % 4; q.outMode = menu (g) % 2;
                 q.mix = u (g); q.outDb = -60.0f + 72.0f * u (g); q.limit = u (g) > 0.5f; q.quality = menu (g) % 3;
                 for (int k = 0; k < 2; ++k) { q.lfoRate[k] = u (g); q.lfoShape[k] = menu (g) % kNumShapes; q.lfoSync[k] = u (g) > 0.5f; }
                 q.envAttack = u (g); q.envDecay = u (g); q.followSpeed = u (g);
                 for (int t = 0; t < kNumModTargets; ++t) { q.modSource[t] = (int) (u (g) * 8.99f) % (t == TargetRadR ? 9 : 8); q.modDepth[t] = 2.0f * u (g) - 1.0f; }
                 e->setParams (q);
                 if (++n % 7 == 0) e->noteOn (20 + menu (g) * 12, u (g));
                 if (n % 11 == 0) e->noteOff (20 + menu (g) * 12);
             });
        bool ok = true;
        double mx = 0.0;
        for (size_t i = 0; i < o.l.size(); ++i)
        {
            if (! std::isfinite (o.l[i]) || ! std::isfinite (o.r[i])) { ok = false; break; }
            mx = std::max (mx, (double) std::max (std::fabs (o.l[i]), std::fabs (o.r[i])));
        }
        CHECK (ok && mx < 16.0, "%.0f Hz: 30 s of random automation of every control every 32 samples, loud noise and square waves: finite and bounded (max %.2f)", sr, mx);
        std::printf ("random automation at %.0f Hz: max output %.2f\n", sr, mx);
    }
    // Settings changed one by one and held for a block (as Logic's automation does), notes, loud noise, 96 and 192 kHz
    // (where Quality 2x means no oversampling): finite and bounded
    for (double sr : { 96000.0, 192000.0 })
    {
        Params p;
        auto e = make (p, sr);
        std::mt19937 g (77u + (unsigned) sr);
        std::uniform_real_distribution<float> u (0.0f, 1.0f);
        std::uniform_int_distribution<int> d8 (0, 7);
        Out o;
        int blk = 0;
        run (*e, sr, 30.0, noise (3, 0.7f), o, 512, [&] (long)
        {
            if (d8 (g) == 0) p.inputMode = u (g) > 0.5f;   if (d8 (g) == 0) p.level = u (g);     if (d8 (g) == 0) p.freq = u (g);
            if (d8 (g) == 0) p.q = u (g);                   if (d8 (g) == 0) p.radiateL = u (g);  if (d8 (g) == 0) p.radiateR = u (g);
            if (d8 (g) == 0) p.bangSource[0] = (int) (u (g) * 7.99f);  if (d8 (g) == 0) p.bangAmount[0] = u (g);
            if (d8 (g) == 0) p.bangSource[1] = (int) (u (g) * 7.99f);  if (d8 (g) == 0) p.bangAmount[1] = u (g);
            if (d8 (g) == 0) p.ping = u (g) > 0.5f;         if (d8 (g) == 0) p.pingLevel = u (g); if (d8 (g) == 0) p.pingLength = u (g);
            if (d8 (g) == 0) p.outLeft = (int) (u (g) * 3.99f);  if (d8 (g) == 0) p.outRight = (int) (u (g) * 3.99f);
            if (d8 (g) == 0) p.outMode = u (g) > 0.5f;      if (d8 (g) == 0) p.mix = u (g);       if (d8 (g) == 0) p.outDb = -60.0f + 72.0f * u (g);
            if (d8 (g) == 0) p.limit = u (g) > 0.5f;        if (d8 (g) == 0) p.quality = (int) (u (g) * 2.99f);
            for (int t = 0; t < kNumModTargets; ++t)
            {
                if (d8 (g) == 0) p.modSource[t] = (int) (u (g) * 7.99f);
                if (d8 (g) == 0) p.modDepth[t] = 2.0f * u (g) - 1.0f;
            }
            if (d8 (g) == 0) p.lfoRate[0] = u (g);          if (d8 (g) == 0) p.lfoShape[1] = (int) (u (g) * 6.99f);
            e->setParams (p);
            if (blk % 3 == 0) e->noteOn (30 + blk % 60, 0.7f);
            if (blk % 5 == 0) e->noteOff (30 + blk % 60);
            ++blk;
        });
        double mx = std::max (peak (o.l), peak (o.r));
        CHECK (std::isfinite (mx) && mx < 12.0, "%.0f Hz: 30 s of held random settings, notes and loud noise: bounded (max %.2f)", sr, mx);
        std::printf ("held random settings at %.0f Hz: max output %.2f\n", sr, mx);
    }
    // Cutoff swept 20 Hz <-> 20 kHz every block at full Q, loud input: finite and bounded
    {
        const double sr = 48000.0;
        Params p = plain();
        p.q = 1.0f;
        auto e = make (p, sr);
        Out o;
        int k = 0;
        run (*e, sr, 10.0, noise (4, 0.9f), o, 64, [&] (long) { p.freq = (k++ % 2) ? 0.0f : 1.0f; p.radiateL = (k % 3) * 0.5f; e->setParams (p); });
        double mx = peak (o.l);
        CHECK (std::isfinite (mx) && mx < 8.0, "cutoff swept end to end every block at full Q: bounded (%.2f)", mx);
    }
    // Every switch flipped while a low sine plays: no clicks
    {
        const double sr = 48000.0;
        Params p = plain();
        p.radiateL = 0.3f; p.radiateR = 0.6f;
        auto e = make (p, sr);
        Out o;
        std::mt19937 g (12);
        std::uniform_int_distribution<int> four (0, 3);
        run (*e, sr, 20.0, sine (sr, 30.0, 0.5f), o, 256, [&] (long pos)
        {
            if (pos % 4096 == 0)
            {
                p.outLeft = four (g); p.outRight = four (g); p.outMode = four (g) % 2; p.inputMode = four (g) % 2;
                p.limit = four (g) % 2; e->setParams (p);
            }
        });
        const double step = std::max (maxStep (o.l, 4800), maxStep (o.r, 4800));
        CHECK (step < 0.01, "types, Mono, Input and Limit switched every 85 ms on a 30 Hz sine: no clicks (largest step %.4f)", step);
        std::printf ("switches flipped on a 30 Hz sine: largest step %.4f\n", step);
    }
    // Quality switched while playing: no click; the level and the latency stay
    {
        const double sr = 48000.0;
        Params p = plain();
        auto e = make (p, sr);
        const int lat = e->latencySamples();
        Out o;
        int k = 0;
        run (*e, sr, 6.0, sine (sr, 100.0, 0.4f), o, 256, [&] (long pos) { if (pos % 24000 == 0) { p.quality = (k++) % 3; e->setParams (p); } });
        CHECK (maxStep (o.l, 4800) < 0.02, "Quality switched every 0.5 s: no clicks (largest step %.4f)", maxStep (o.l, 4800));
        for (int q = 0; q < 3; ++q)
        {
            Params pq = plain();
            pq.quality = q;
            pq.mix = 0.0f;
            auto eq = make (pq, sr);
            Out oi;
            run (*eq, sr, 0.05, [] (long i, float& l, float& r) { l = r = i == 100 ? 1.0f : 0.0f; }, oi, 64);
            size_t at = 0;
            for (size_t i = 0; i < oi.l.size(); ++i) if (std::fabs (oi.l[i]) > std::fabs (oi.l[at])) at = i;
            CHECK ((int) at - 100 == lat && eq->latencySamples() == lat, "Quality %d: latency %d samples, the same at every Quality (%d)", q, (int) at - 100, lat);
        }
    }
    // Silence in, silence out (exactly), with the defaults
    {
        Params p;
        auto e = make (p, 48000.0);
        Out o;
        run (*e, 48000.0, 2.0, silence(), o);
        CHECK (peak (o.l) == 0.0 && peak (o.r) == 0.0, "the defaults with silence in: silence out");
    }
}

// ------------------------------------------------------------------------------------------------ 7. aliasing, defaults, CPU

static void testAliasing()
{
    const double sr = 48000.0, f = 7300.0;
    for (int q = 0; q < 3; ++q)
    {
        Params p = plain();
        p.freq = 1.0f;
        p.level = 1.0f;          // +18 dB of drive into the tanh
        p.quality = q;
        auto e = make (p, sr);
        Out o;
        run (*e, sr, 1.0, sine (sr, f, 0.7f), o);
        const size_t b0 = (size_t) (0.3 * sr), b1 = (size_t) (1.0 * sr);
        const double fund = amplitudeAt (o.l, b0, b1, f, sr);
        // Harmonics of the driven sine above the oversampled Nyquist fold back; where they land in the audible range
        // (and are not themselves harmonics) is aliasing.
        const double os = sr * Engine::factorFor (q, sr);
        double worst = 0.0;
        for (int h = 3; h <= 61; h += 2)
        {
            if (h * f < os / 2) continue;                      // not folded inside the oversampled part
            double a = std::fmod (h * f, os);
            if (a > os / 2) a = os - a;
            if (a > 19000.0 || a < 50.0) continue;
            const double nearHarm = std::fmod (a, f);
            if (nearHarm < 30.0 || f - nearHarm < 30.0) continue;
            worst = std::max (worst, amplitudeAt (o.l, b0, b1, a, sr));
        }
        const double rel = db (worst / fund);
        std::printf ("aliasing at Quality %dx (Level full, 7.3 kHz): %.1f dB\n", Engine::factorFor (q, sr), rel);
        CHECK (rel < (q == 0 ? -40.0 : (q == 1 ? -70.0 : -80.0)), "Quality %dx: fold-back of a driven 7.3 kHz sine %.1f dB", Engine::factorFor (q, sr), rel);
    }
}

static void testDefaults()
{
    const double sr = 48000.0;
    Params p;
    auto e = make (p, sr);
    Out o;
    auto in = noise (21, 0.25f);
    std::vector<float> inL;
    run (*e, sr, 2.0, [&] (long i, float& l, float& r) { in (i, l, r); inL.push_back (l); }, o);
    const double inLevel = rms (inL, 4800, 96000), outLevel = rms (o.l, 4800, 96000);
    const double hiIn = amplitudeAt (inL, 4800, 96000, 9000.0, sr), hiOut = amplitudeAt (o.l, 4800, 96000, 9000.0, sr);
    CHECK (db (outLevel / inLevel) > -20.0 && db (outLevel / inLevel) < 3.0, "first load: noise comes out at %.1f dB", db (outLevel / inLevel));
    CHECK (db (hiOut / hiIn) < -20.0, "first load: clearly filtered (9 kHz %.1f dB)", db (hiOut / hiIn));
    double diff = 0.0;
    for (size_t i = 4800; i < o.l.size(); ++i) diff += std::fabs (o.l[i] - o.r[i]);
    CHECK (diff / (double) o.l.size() > 1e-3, "first load: stereo (left and right peaks differ)");
}

static void testCpu()
{
    const double sr = 48000.0;
    double pcts[3] = {};
    for (int q = 0; q < 3; ++q)
    {
        // Worst case: both !!¡¡ fed with audio (drive and fold active), limiter on, stereo noise, Level driving; and
        // (0.2.0) every target modulated, by the audio sources where they cost most (worked out at the oversampled rate)
        Params p;
        p.quality = q;
        p.bangSource[0] = BangInput; p.bangSource[1] = BangInput;
        p.bangAmount[0] = p.bangAmount[1] = 0.8f;
        p.level = 0.9f;
        p.q = 0.7f;
        p.modSource[TargetLevel] = ModNoteSine; p.modDepth[TargetLevel] = 0.1f;
        p.modSource[TargetFreq] = ModFeedback;  p.modDepth[TargetFreq] = 0.3f;
        p.modSource[TargetRadL] = ModSide;      p.modDepth[TargetRadL] = 0.3f;
        p.modSource[TargetRadR] = 1 + ModLfo1;  p.modDepth[TargetRadR] = 0.5f;
        p.modSource[TargetQ] = ModFollow;       p.modDepth[TargetQ] = 0.3f;
        p.lfoShape[1] = ShapeRandomSmooth;
        auto e = make (p, sr);
        Out warm;
        run (*e, sr, 0.5, noise (1, 0.5f), warm, 512);
        const int block = 512;
        std::vector<float> il (block), ir (block), ol (block), orr (block);
        std::mt19937 g (3);
        std::uniform_real_distribution<float> u (-0.5f, 0.5f);
        for (int i = 0; i < block; ++i) { il[(size_t) i] = u (g); ir[(size_t) i] = u (g); }
        const double seconds = 10.0;
        const int blocks = (int) (seconds * sr / block);
        const auto t0 = std::chrono::steady_clock::now();
        for (int k = 0; k < blocks; ++k) e->process (il.data(), ir.data(), nullptr, nullptr, ol.data(), orr.data(), block);
        pcts[q] = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count() / seconds * 100.0;
    }
    std::printf ("CPU: worst case (both !!¡¡ on audio, drive, fold, limiter, stereo, every target modulated), %% of one core at 48 kHz: 2x %.2f, 4x %.2f, 8x %.2f\n",
                 pcts[0], pcts[1], pcts[2]);
    CHECK (pcts[0] < 10.0 && pcts[1] < 15.0 && pcts[2] < 30.0, "CPU limits (2x under 10%%, 4x under 15%%, 8x under 30%%): %.2f, %.2f, %.2f",
           pcts[0], pcts[1], pcts[2]);
}


// ------------------------------------------------------------------------------------------------ 8. modulation (0.2.0)

// A frozen copy of the 0.1.1 engine gets the same settings, notes and audio: with every modulation Off, the sound is
// the same, sample for sample.
static mq011::Params toFrozen (const Params& p)
{
    mq011::Params f;
    f.inputMode = p.inputMode; f.level = p.level; f.freq = p.freq; f.q = p.q; f.keyTrack = p.keyTrack;
    f.snap = p.snap; f.scale = p.scale; f.key = p.key; f.radiateL = p.radiateL; f.radiateR = p.radiateR;
    for (int b = 0; b < 2; ++b) { f.bangSource[b] = p.bangSource[b]; f.bangAmount[b] = p.bangAmount[b]; }
    f.ping = p.ping; f.pingLevel = p.pingLevel; f.pingLength = p.pingLength;
    f.outLeft = p.outLeft; f.outRight = p.outRight; f.outMode = p.outMode; f.mix = p.mix; f.outDb = p.outDb;
    f.limit = p.limit; f.quality = p.quality;
    for (int k = 0; k < 2; ++k) { f.lfoRate[k] = p.lfoRate[k]; f.lfoShape[k] = p.lfoShape[k]; f.lfoSync[k] = p.lfoSync[k]; }
    f.envAttack = p.envAttack; f.envDecay = p.envDecay; f.followSpeed = p.followSpeed;
    for (int t = 0; t < kNumModTargets; ++t) { f.modSource[t] = p.modSource[t]; f.modDepth[t] = p.modDepth[t]; }
    return f;
}

static void testFrozen()
{
    double worst = 0.0;
    long samples = 0;
    int runs = 0;
    for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
        for (int variant = 0; variant < 4; ++variant)
        {
            std::mt19937 g (500u + (unsigned) sr + (unsigned) variant * 7u);
            std::uniform_real_distribution<float> u (0.0f, 1.0f);
            auto randomOff = [&] ()
            {
                Params q;
                if (variant == 0) return q;                                   // the defaults
                q.inputMode = u (g) > 0.5f; q.level = u (g); q.freq = u (g); q.q = u (g); q.keyTrack = u (g) > 0.5f;
                q.snap = (int) (u (g) * 2.99f); q.scale = (int) (u (g) * 28.99f); q.key = (int) (u (g) * 11.99f);
                q.radiateL = u (g); q.radiateR = u (g);
                for (int b = 0; b < 2; ++b) { q.bangSource[b] = (int) (u (g) * 3.99f); q.bangAmount[b] = u (g); }  // Off .. Side chain
                q.ping = u (g) > 0.3f; q.pingLevel = u (g); q.pingLength = u (g);
                q.outLeft = (int) (u (g) * 3.99f); q.outRight = (int) (u (g) * 3.99f); q.outMode = u (g) > 0.5f;
                q.mix = u (g); q.outDb = -60.0f + 72.0f * u (g); q.limit = u (g) > 0.4f; q.quality = (int) (u (g) * 2.99f);
                // the modulation knobs anywhere, every source Off (Radiate R: "Off" and "Same as Rad L", which follows Off)
                for (int k = 0; k < 2; ++k) { q.lfoRate[k] = u (g); q.lfoShape[k] = (int) (u (g) * 6.99f); q.lfoSync[k] = u (g) > 0.5f; }
                q.envAttack = u (g); q.envDecay = u (g); q.followSpeed = u (g);
                for (int t = 0; t < kNumModTargets; ++t) { q.modSource[t] = ModOff; q.modDepth[t] = 2.0f * u (g) - 1.0f; }
                q.modSource[TargetRadR] = u (g) > 0.5f ? RadRSameAsL : 1;
                return q;
            };
            Params p = randomOff();
            Engine now;
            mq011::Engine old;
            now.setParams (p); old.setParams (toFrozen (p));
            now.prepare (sr, 4096); old.prepare (sr, 4096);
            auto in = noise (40u + (unsigned) variant, 0.5f);
            auto side = noise (90u + (unsigned) variant, 0.4f);
            std::vector<float> il (4096), ir (4096), sl (4096), srr (4096), al (4096), ar (4096), bl (4096), br (4096);
            const long total = (long) (2.5 * sr);
            long done = 0;
            int blk = 0;
            while (done < total)
            {
                const int n = (int) std::min<long> (variant == 3 ? 1 + (int) (u (g) * 700.0f) : 512, total - done);
                for (int i = 0; i < n; ++i)
                {
                    float a, b, c, d;
                    in (done + i, a, b); side (done + i, c, d);
                    const bool silentTrack = variant == 2 && done > (long) (0.3 * sr);   // the side chain takes over
                    il[(size_t) i] = silentTrack ? 0.0f : a; ir[(size_t) i] = silentTrack ? 0.0f : b;
                    if ((done + i) % 9000 < 40) il[(size_t) i] = ir[(size_t) i] = 0.9f;  // sharp hits for !!¡¡
                    sl[(size_t) i] = c; srr[(size_t) i] = d;
                }
                if (blk % 3 == 0) { const int note = 30 + (int) (u (g) * 60.0f); const float v = u (g); now.noteOn (note, v); old.noteOn (note, v); }
                if (blk % 5 == 1) { const int note = 30 + (int) (u (g) * 60.0f); now.noteOff (note); old.noteOff (note); }
                if (variant >= 1 && blk % 4 == 0) { p = randomOff(); now.setParams (p); old.setParams (toFrozen (p)); }
                now.setTransport (100.0 + 40.0 * u (g), u (g) > 0.5f, (double) done / sr * 2.0);
                const bool mono = variant == 1 && blk % 2 == 0;
                now.process (il.data(), mono ? nullptr : ir.data(), variant >= 2 ? sl.data() : nullptr, variant >= 2 ? srr.data() : nullptr, al.data(), ar.data(), n);
                old.process (il.data(), mono ? nullptr : ir.data(), variant >= 2 ? sl.data() : nullptr, variant >= 2 ? srr.data() : nullptr, bl.data(), br.data(), n);
                for (int i = 0; i < n; ++i)
                    worst = std::max (worst, (double) std::max (std::fabs (al[(size_t) i] - bl[(size_t) i]), std::fabs (ar[(size_t) i] - br[(size_t) i])));
                done += n;
                samples += n;
                ++blk;
            }
            ++runs;
        }
    CHECK (worst == 0.0, "every modulation Off: the same sound as the frozen 0.1.1 engine, sample for sample (%d runs, %ld samples; largest difference %.3g)",
           runs, samples, worst);
    std::printf ("modulation Off against the frozen 0.1.1 engine: %d runs, %ld samples, largest difference %.3g\n", runs, samples, worst);
}

// Runs an engine in short blocks (so the panel values can be read often), calling probe after each.
static void stepRun (Engine& e, double sr, double seconds, const Src& src, int block, const std::function<void (long)>& probe,
                     const std::function<void (long)>& before = {})
{
    Out o;
    long t = 0;
    run (e, sr, seconds, src, o, block, [&] (long pos) { if (pos > 0) probe (pos); if (before) before (pos); t = pos; });
}

static void testModSources()
{
    const double sr = 48000.0;
    // LFO rate (free): LFO 1 sine on Frequency; the cutoff swings at the rate the knob says
    {
        Params p = plain();
        p.keyTrack = false;
        p.freq = freqKnobFor (1000.0f);
        p.lfoRate[0] = 0.5f;                                       // lfoHz = 0.447 Hz
        p.modSource[TargetFreq] = ModLfo1;
        p.modDepth[TargetFreq] = 0.25f;                            // +-1 octave
        auto e = make (p, sr);
        std::vector<double> oct;
        stepRun (*e, sr, 12.0, silence(), 64, [&] (long) { oct.push_back (std::log2 (e->coreHz (L1) / 1000.0)); });
        int ups = 0; long first = -1, last = -1;
        for (size_t i = 1; i < oct.size(); ++i)
            if (oct[i - 1] < 0.0 && oct[i] >= 0.0) { if (first < 0) first = (long) i; else ++ups; last = (long) i; }
        const double hz = ups > 0 ? (double) ups / ((double) (last - first) * 64.0 / sr) : 0.0;
        double mx = -9.0, mn = 9.0;
        for (double v : oct) { mx = std::max (mx, v); mn = std::min (mn, v); }
        CHECK (std::fabs (hz / lfoHz (0.5f) - 1.0) < 0.01, "LFO 1 free: %.4f Hz (knob says %.4f)", hz, lfoHz (0.5f));
        CHECK (std::fabs (mx - 1.0) < 0.03 && std::fabs (mn + 1.0) < 0.03, "Frequency depth 25%%: +-1 octave (%.3f .. %.3f)", mn, mx);
        std::printf ("LFO free: %.4f Hz (knob %.4f), Frequency moved %.3f .. %.3f octaves\n", hz, lfoHz (0.5f), mn, mx);
    }
    // LFO sync: quarter notes at 132 bpm while Logic plays, locked to the song position (a cycle starts on each beat)
    {
        Params p = plain();
        p.lfoSync[0] = true;
        p.lfoShape[0] = ShapeSawUp;
        p.lfoRate[0] = presets::divisionKnob (7);                  // 1/4
        p.modSource[TargetQ] = ModLfo1;
        auto e = make (p, sr);
        const double bpm = 132.0, startPpq = 7.5;                  // starts half-way through a beat
        long pos = 0;
        std::vector<float> v;
        Out o;
        run (*e, sr, 3.0, silence(), o, 64, [&] (long at) { pos = at; e->setTransport (bpm, true, startPpq + (double) at / sr * bpm / 60.0); if (at > 0) v.push_back (e->sourceNow (ModLfo1)); });
        // the saw's falls (cycle starts) land on whole beats
        double worstBeat = 0.0;
        int falls = 0;
        for (size_t i = 1; i < v.size(); ++i)
            if (v[i] < v[i - 1] - 0.3f)
            {
                const double ppq = startPpq + (double) (i * 64) / sr * bpm / 60.0;
                worstBeat = std::max (worstBeat, std::fabs (ppq - std::round (ppq)));
                ++falls;
            }
        CHECK (falls >= 5 && worstBeat < 0.03, "LFO synced to 1/4 at 132 bpm: %d cycles, each starting on a beat (worst %.3f beats off)", falls, worstBeat);
        CHECK (std::fabs (v[2] - 0.0f) < 0.15f, "synced LFO starts where the song is (half-way through a beat: %.2f)", v[2]);
        std::printf ("LFO synced 1/4 at 132 bpm: %d cycles, worst %.3f beats off the beat\n", falls, worstBeat);
    }
    // Every shape stays within -1..1 and has no hard edge (band-limited), even at 20 Hz
    {
        double worstStep = 0.0, worstPeak = 0.0;
        for (int shape = 0; shape < kNumShapes; ++shape)
        {
            Params p = plain();
            p.lfoShape[0] = shape;
            p.lfoRate[0] = 1.0f;
            auto e = make (p, sr);
            float prev = 0.0f;
            Out o;
            run (*e, sr, 1.0, silence(), o, 1, [&] (long at)
            {
                const float v = e->sourceNow (ModLfo1);
                if (at > 1) worstStep = std::max (worstStep, (double) std::fabs (v - prev));
                worstPeak = std::max (worstPeak, (double) std::fabs (v));
                prev = v;
            });
        }
        CHECK (worstStep < 0.03 && worstPeak <= 1.0001, "all 7 LFO shapes at 20 Hz: no hard edges (largest step %.4f per sample), within -1..1 (%.4f)", worstStep, worstPeak);
        std::printf ("LFO shapes at 20 Hz: largest step %.4f per sample\n", worstStep);
    }
    // Envelope: a note starts it, as high as its velocity; Attack and Decay as the knobs say
    {
        Params p = plain();
        p.envAttack = 0.5f;                                         // 22.4 ms
        p.envDecay = 0.4f;                                          // 105 ms to 1%
        p.modSource[TargetQ] = ModEnv;
        auto e = make (p, sr);
        Out o;
        run (*e, sr, 0.05, silence(), o);
        e->noteOn (60, 0.8f);
        std::vector<float> v;
        run (*e, sr, 0.6, silence(), o, 16, [&] (long at) { if (at > 0) v.push_back (e->sourceNow (ModEnv)); });
        const double lat = e->latencySamples() > 0 ? 0.0 : 0.0;
        (void) lat;
        size_t top = 0;
        for (size_t i = 0; i < v.size(); ++i) if (v[i] > v[top]) top = i;
        size_t t90 = 0, t1 = 0;
        for (size_t i = 0; i < v.size(); ++i) if (v[i] >= 0.9f * v[top]) { t90 = i; break; }
        for (size_t i = top; i < v.size(); ++i) if (v[i] <= 0.01f * v[top]) { t1 = i; break; }
        const double attackMs = (double) (t90 * 16) / sr * 1000.0 / 0.9, decayMs = (double) ((t1 - top) * 16) / sr * 1000.0;
        CHECK (std::fabs (v[top] - 0.8f) < 0.01f, "Envelope peak = velocity (%.3f)", v[top]);
        CHECK (std::fabs (attackMs / envAttackMs (0.5f) - 1.0) < 0.15, "Envelope attack %.1f ms (knob says %.1f)", attackMs, envAttackMs (0.5f));
        CHECK (std::fabs (decayMs / envDecayMs (0.4f) - 1.0) < 0.1, "Envelope decay to 1%%: %.1f ms (knob says %.1f)", decayMs, envDecayMs (0.4f));
        std::printf ("envelope: peak %.3f (velocity 0.8), attack %.1f ms (%.1f), decay %.1f ms (%.1f)\n", v[top], attackMs, envAttackMs (0.5f), decayMs, envDecayMs (0.4f));
    }
    // Follower: silence 0; a -6 dB signal near 7/8; follows the Speed knob back down
    {
        Params p = plain();
        p.followSpeed = 0.4f;                                       // 12 ms
        p.modSource[TargetQ] = ModFollow;
        auto e = make (p, sr);
        std::vector<float> v;
        Out o;
        run (*e, sr, 1.0, [&] (long i, float& l, float& r) { l = r = i < (long) (0.5 * sr) ? 0.5f * (float) std::sin (2.0 * kPi * 200.0 * (double) i / sr) : 0.0f; },
             o, 48, [&] (long at) { if (at > 0) v.push_back (e->sourceNow (ModFollow)); });
        const float loud = v[(size_t) (0.45 * sr / 48)], after = v[(size_t) (0.6 * sr / 48)];
        CHECK (loud > 0.8f && loud < 0.9f && after < 0.05f, "Follower: a -6 dB sine reads %.2f (0 dB = 1, -48 dB = 0), 100 ms after it stops %.3f", loud, after);
    }
    // Note sine on Frequency: sidebands at the note's frequency around a sine through the filter (FM)
    {
        Params p = plain();
        p.keyTrack = false;
        p.freq = freqKnobFor (1000.0f);
        p.outLeft = TypeBP;
        p.q = 0.45f;
        auto side = [&] (bool on)
        {
            Params q = p;
            if (on) { q.modSource[TargetFreq] = ModNoteSine; q.modDepth[TargetFreq] = 0.1f; }
            auto e = make (q, sr);
            e->noteOn (69, 0.0f);                                   // A4: 440 Hz
            Out o;
            run (*e, sr, 1.0, sine (sr, 1000.0, 0.1f), o);
            const double f = amplitudeAt (o.l, 9600, 48000, 1000.0, sr);
            return db (std::max (amplitudeAt (o.l, 9600, 48000, 1440.0, sr), amplitudeAt (o.l, 9600, 48000, 560.0, sr)) / f);
        };
        const double off = side (false), on = side (true);
        CHECK (on > -40.0 && off < -80.0, "Note sine on Frequency: sidebands at 1 kHz +- 440 Hz (%.1f dB; without it %.1f dB)", on, off);
    }
    // Feedback on Frequency (the manual's Feedback Distortion): many more harmonics, bounded at any depth
    {
        Params p = plain();
        p.keyTrack = false;
        p.freq = 0.4f;
        p.q = 0.45f;
        p.outRight = TypeBP;
        auto harm = [&] (float depth, double& mx)
        {
            Params q = p;
            if (depth != 0.0f) { q.modSource[TargetFreq] = ModFeedback; q.modDepth[TargetFreq] = depth; }
            auto e = make (q, sr);
            Out o;
            run (*e, sr, 1.0, sine (sr, 110.0, 0.25f), o);
            mx = std::max (peak (o.l), peak (o.r));
            double h = 0.0;
            for (int k = 2; k <= 10; ++k) h += amplitudeAt (o.l, 9600, 48000, 110.0 * k, sr);
            return db (h / amplitudeAt (o.l, 9600, 48000, 110.0, sr));
        };
        double m0, m1, m2;
        const double clean = harm (0.0f, m0), dirty = harm (0.5f, m1);
        harm (-1.0f, m2);
        CHECK (dirty > clean + 15.0, "Feedback on Frequency (depth 50%%): harmonics %.1f dB (without %.1f dB)", dirty, clean);
        CHECK (std::isfinite (m2) && m2 < 4.0, "Feedback at full depth: bounded (%.2f)", m2);
        std::printf ("feedback distortion: harmonics %.1f dB, without %.1f dB\n", dirty, clean);
    }
    // Side chain on Level: the side chain's sine shapes the input (sidebands)
    {
        Params p = plain();
        p.freq = 1.0f;
        p.modSource[TargetLevel] = ModSide;
        p.modDepth[TargetLevel] = 0.3f;
        auto e = make (p, sr);
        std::vector<float> tr (256), sc (256), ol (256), orr (256), all;
        for (int blk = 0; blk < (int) (1.0 * sr / 256); ++blk)
        {
            for (int i = 0; i < 256; ++i)
            {
                const double t = (blk * 256 + i) / sr;
                tr[(size_t) i] = 0.2f * (float) std::sin (2.0 * kPi * 1000.0 * t);
                sc[(size_t) i] = 0.5f * (float) std::sin (2.0 * kPi * 100.0 * t);
            }
            e->process (tr.data(), tr.data(), sc.data(), sc.data(), ol.data(), orr.data(), 256);
            all.insert (all.end(), ol.begin(), ol.end());
        }
        const double sb = db (amplitudeAt (all, 9600, 48000, 1100.0, sr) / amplitudeAt (all, 9600, 48000, 1000.0, sr));
        CHECK (sb > -25.0, "Side chain on Level: sidebands at 1 kHz +- 100 Hz (%.1f dB)", sb);
    }
}

static void testModTargets()
{
    const double sr = 48000.0;
    // Level: from 0 (silent), the envelope opens it on a note
    {
        Params p = plain();
        p.freq = 1.0f;
        p.level = 0.0f;
        p.envAttack = 0.0f; p.envDecay = 0.5f;
        p.modSource[TargetLevel] = ModEnv;
        p.modDepth[TargetLevel] = 0.7f;
        auto e = make (p, sr);
        Out o;
        run (*e, sr, 0.3, sine (sr, 300.0, 0.3f), o);
        const double before = peak (o.l, 2400, o.l.size());
        e->noteOn (60, 1.0f);
        Out o2;
        run (*e, sr, 0.1, sine (sr, 300.0, 0.3f), o2);
        CHECK (before == 0.0 && peak (o2.l, 0, 1200) > 0.2, "Level 0 with the envelope on Level: silent, then a note opens it (%.3f)", peak (o2.l, 0, 1200));
    }
    // Radiate L moves the left pair only; Radiate R's "Same as Rad L" follows L's source with its own (here inverted) depth;
    // Radiate R set to Off does not move
    {
        Params p = plain();
        p.freq = freqKnobFor (800.0f);
        p.keyTrack = false;
        p.radiateL = p.radiateR = 0.4f;
        p.lfoRate[0] = 0.7f;
        p.modSource[TargetRadL] = ModLfo1;
        p.modDepth[TargetRadL] = 0.5f;
        p.modSource[TargetRadR] = RadRSameAsL;
        p.modDepth[TargetRadR] = -0.5f;
        auto e = make (p, sr);
        double corr = 0.0, l2Swing = 0.0;
        stepRun (*e, sr, 2.0, silence(), 64, [&] (long)
        {
            const double a = std::log2 (e->coreHz (L2) / 800.0) - radiateOctaves (0.4f), b = std::log2 (e->coreHz (R2) / 800.0) - radiateOctaves (0.4f);
            corr += a * b;
            l2Swing = std::max (l2Swing, std::fabs (a));
        });
        CHECK (corr < 0.0 && l2Swing > 0.3, "Same as Rad L, inverted depth: the right pair moves against the left (%.2f octaves swing)", l2Swing);
        p.modSource[TargetRadR] = 1;                                // Off
        auto e2 = make (p, sr);
        double rMove = 0.0;
        stepRun (*e2, sr, 1.0, silence(), 64, [&] (long) { rMove = std::max (rMove, std::fabs (std::log2 (e2->coreHz (R2) / 800.0) - radiateOctaves (0.4f))); });
        CHECK (rMove < 0.01, "Radiate R set to Off: the right pair stays (%.4f octaves)", rMove);
    }
    // Q: an LFO on Q moves the resonance (what the panel shows)
    {
        Params p = plain();
        p.q = 0.4f;
        p.lfoRate[1] = 0.8f;
        p.modSource[TargetQ] = ModLfo2;
        p.modDepth[TargetQ] = 0.3f;
        auto e = make (p, sr);
        double lo = 1e9, hi = 0.0;
        stepRun (*e, sr, 1.0, silence(), 64, [&] (long) { lo = std::min (lo, (double) e->qNow()); hi = std::max (hi, (double) e->qNow()); });
        CHECK (std::fabs (std::log2 (lo / qValue (0.1f))) < 0.3 && std::fabs (std::log2 (hi / qValue (0.7f))) < 0.3,
               "LFO 2 on Q, depth 30%% from 0.4: Q moves %.2f .. %.0f (knob 0.1 .. 0.7: %.2f .. %.0f)", lo, hi, qValue (0.1f), qValue (0.7f));
    }
    // !!¡¡ from the new sources: LFO 1 square fires !!¡¡ 1 on each cycle; the envelope fires on notes; the follower on hits
    {
        Params p = plain();
        p.freq = freqKnobFor (300.0f);
        p.keyTrack = false;
        p.lfoShape[0] = ShapeSquare;
        p.lfoRate[0] = presets::rateKnob (4.0f);
        p.bangSource[0] = BangLfo1;
        p.bangAmount[0] = 1.0f;
        auto e = make (p, sr);
        int jumps = 0;
        bool up = false;
        stepRun (*e, sr, 2.0, silence(), 32, [&] (long)
        {
            const bool now = std::log2 (e->coreHz (L1) / 300.0) > 1.5;
            if (now && ! up) ++jumps;
            up = now;
        });
        CHECK (jumps >= 7 && jumps <= 9, "!!¡¡ 1 from LFO 1 (square, 4 Hz): %d jumps in 2 s", jumps);
        p.bangSource[0] = BangEnv;
        p.envAttack = 0.0f;
        auto e2 = make (p, sr);
        Out o;
        run (*e2, sr, 0.05, silence(), o);
        const float base = e2->coreHz (L1);
        e2->noteOn (60, 1.0f);
        double best = 0.0;
        stepRun (*e2, sr, 0.05, silence(), 16, [&] (long) { best = std::max (best, std::log2 ((double) e2->coreHz (L1) / base)); });
        CHECK (best > 1.5, "!!¡¡ 1 from the envelope: a note makes it jump (%.2f octaves)", best);
        p.bangSource[0] = BangFollow;
        p.followSpeed = 0.1f;
        auto e3 = make (p, sr);
        int hits = 0;
        up = false;
        stepRun (*e3, sr, 2.0, [&] (long i, float& l, float& r) { l = r = (i % 24000) < 600 ? 0.7f * (float) std::sin ((double) i) : 0.0f; }, 32, [&] (long)
        {
            const bool now = std::log2 (e3->coreHz (L1) / 300.0) > 1.0;
            if (now && ! up) ++hits;
            up = now;
        });
        CHECK (hits == 4, "!!¡¡ 1 from the follower: a jump on each of 4 hits (%d)", hits);
    }
}

// Fast, deep modulation stays clean: square LFO at 20 Hz on Level and Frequency at full depth, depths flipped every
// block, source menus switched while playing
static void testModSmooth()
{
    const double sr = 48000.0;
    {
        Params p = plain();
        p.freq = 1.0f;
        p.lfoShape[0] = ShapeSquare;
        p.lfoRate[0] = 1.0f;
        p.modSource[TargetLevel] = ModLfo1;
        p.modDepth[TargetLevel] = -1.0f;
        auto e = make (p, sr);
        Out o;
        run (*e, sr, 2.0, sine (sr, 30.0, 0.5f), o);
        const double hz = sharpestHz (o.l, sr, 4800);
        CHECK (hz < 600.0, "square LFO at 20 Hz on Level at full depth (silence to +18 dB), a 30 Hz sine: no clicks (changes no faster than a %.0f Hz sine)", hz);
        std::printf ("square LFO at 20 Hz on Level, full depth: changes no faster than a %.0f Hz sine\n", hz);
    }
    {
        Params p = plain();
        p.freq = 1.0f;
        p.modSource[TargetLevel] = ModLfo1;
        p.lfoRate[0] = 0.0f;                                       // nearly still: what moves is the depth
        auto e = make (p, sr);
        Out o;
        int k = 0;
        run (*e, sr, 3.0, sine (sr, 30.0, 0.5f), o, 256, [&] (long) { p.modDepth[TargetLevel] = (k++ % 2) ? 1.0f : -1.0f; e->setParams (p); });
        CHECK (sharpestHz (o.l, sr, 4800) < 600.0, "Level depth flipped -100%% / +100%% every block: smoothed, no clicks (no faster than a %.0f Hz sine)", sharpestHz (o.l, sr, 4800));
    }
    {
        Params p = plain();
        p.freq = 1.0f;
        p.modDepth[TargetLevel] = 0.6f;
        p.lfoShape[0] = ShapeSquare; p.lfoRate[0] = 0.0f;
        auto e = make (p, sr);
        e->noteOn (60, 1.0f);
        Out o;
        int k = 0;
        const int order[5] = { ModLfo1, ModOff, ModFollow, ModLfo2, ModEnv };
        run (*e, sr, 4.0, sine (sr, 30.0, 0.4f), o, 256, [&] (long pos)
        {
            if (pos % 4096 == 0) { p.modSource[TargetLevel] = order[k++ % 5]; e->setParams (p); }
        });
        CHECK (sharpestHz (o.l, sr, 4800) < 600.0, "Level's source switched every 85 ms: cross-faded, no clicks (no faster than a %.0f Hz sine)", sharpestHz (o.l, sr, 4800));
    }
    {
        // the cutoff driven end to end at audio rate (Note sine, full depth, full Q), loud noise: bounded
        Params p = plain();
        p.q = 1.0f;
        p.modSource[TargetFreq] = ModNoteSine; p.modDepth[TargetFreq] = 1.0f;
        p.modSource[TargetRadL] = ModFeedback; p.modDepth[TargetRadL] = -1.0f;
        p.modSource[TargetQ] = ModNoteSine; p.modDepth[TargetQ] = 1.0f;
        auto e = make (p, sr);
        e->noteOn (90, 1.0f);
        Out o;
        run (*e, sr, 5.0, noise (6, 0.9f), o);
        double mx = std::max (peak (o.l), peak (o.r));
        CHECK (std::isfinite (mx) && mx < 8.0, "audio-rate modulation at full depth on Frequency, Radiate and Q, full Q, loud noise: bounded (%.2f)", mx);
    }
}

// ------------------------------------------------------------------------------------------------ 9. presets

// Test material for level matching, each at -18 dB RMS: pink noise, a drum loop and a bass line (120 bpm, deterministic).
static std::vector<float> material (int which, double sr, double seconds)
{
    const long n = (long) (seconds * sr);
    std::vector<float> v ((size_t) n);
    std::mt19937 g (1234u + (unsigned) which);
    std::uniform_real_distribution<float> u (-1.0f, 1.0f);
    if (which == 0)
    {
        auto src = pink (77, 1.0f);
        for (long i = 0; i < n; ++i) { float l, r; src (i, l, r); v[(size_t) i] = l; }
    }
    else if (which == 1)
    {
        const double beat = 0.5;                                   // 120 bpm
        double hpX = 0.0, hpY = 0.0, kPh = 0.0;
        for (long i = 0; i < n; ++i)
        {
            const double t = (double) i / sr, inBeat = std::fmod (t, beat), in8 = std::fmod (t, beat * 0.5);
            const int beatNo = (int) (t / beat) % 4;
            double x = 0.0;
            if (beatNo == 0 || beatNo == 2) { kPh += (45.0 + 80.0 * std::exp (-inBeat / 0.03)) / sr; x += 0.9 * std::sin (2.0 * kPi * kPh) * std::exp (-inBeat / 0.18); }
            if (beatNo == 1 || beatNo == 3) x += (0.45 * u (g) + 0.3 * std::sin (2.0 * kPi * 185.0 * inBeat)) * std::exp (-inBeat / 0.09);
            const double hat = u (g);
            hpY = 0.95 * (hpY + hat - hpX); hpX = hat;
            x += 0.25 * hpY * std::exp (-in8 / 0.025);
            v[(size_t) i] = (float) x;
        }
    }
    else
    {
        const int notes[16] = { 28, 28, 40, 28, 31, 31, 33, 28, 28, 28, 40, 35, 33, 31, 28, 26 };
        double ph = 0.0, lp = 0.0;
        for (long i = 0; i < n; ++i)
        {
            const double t = (double) i / sr, step = 0.125;          // sixteenths
            const int k = (int) (t / step) % 16;
            const double hz = 440.0 * std::exp2 ((notes[k] - 69) / 12.0), dt = hz / sr;
            ph += dt; if (ph >= 1.0) ph -= 1.0;
            double saw = 2.0 * ph - 1.0;                             // a band-limited saw (polyBLEP)
            if (ph < dt) { const double x = ph / dt; saw -= x + x - x * x - 1.0; }
            else if (ph > 1.0 - dt) { const double x = (ph - 1.0) / dt; saw -= x * x + x + x + 1.0; }
            const double env = std::exp (-std::fmod (t, step) / 0.09);
            lp += (1.0 - std::exp (-2.0 * kPi * 900.0 / sr)) * (saw * env - lp);
            v[(size_t) i] = (float) lp;
        }
    }
    const double r = rms (v, 0, v.size());
    for (auto& x : v) x = (float) (x * std::pow (10.0, -18.0 / 20.0) / r);
    return v;
}

// A preset's level against the dry input (dB), averaged over the three materials; each one's too.
static double presetLevel (const Params& p, double sr, double each[3])
{
    double sum = 0.0;
    for (int m = 0; m < 3; ++m)
    {
        const auto in = material (m, sr, 6.0);
        auto e = make (p, sr);
        Out o;
        run (*e, sr, 6.0, [&] (long i, float& l, float& r) { l = r = in[(size_t) i]; }, o);
        const size_t a = (size_t) (1.0 * sr);
        const double outPow = 0.5 * (std::pow (rms (o.l, a, o.l.size()), 2.0) + std::pow (rms (o.r, a, o.r.size()), 2.0));
        each[m] = db (std::sqrt (outPow) / rms (in, a, in.size()));
        sum += each[m];
    }
    return sum / 3.0;
}

static void testPresets (bool match)
{
    const double sr = 48000.0;
    using namespace presets;
    Params keep;
    keep.snap = 2; keep.scale = 17; keep.key = 9; keep.quality = 2;
    int kept = 0, matched = 0;
    double worst = 0.0;
    for (int i = 0; i < kNumPresets; ++i)
    {
        const Params p = presetParams (i, keep);
        if (p.snap == keep.snap && p.scale == keep.scale && p.key == keep.key && p.quality == keep.quality) ++kept;
        if (i == 0)
        {
            const Params d;
            CHECK (std::memcmp (&d.level, &p.level, sizeof (float)) == 0 && p.outDb == 0.0f && p.freq == d.freq, "Init = the first-load settings");
            continue;
        }
        Params q = p;
        q.quality = 1;
        double each[3];
        double lvl = presetLevel (q, sr, each);
        if (match)
        {
            double out = q.outDb;
            for (int it = 0; it < 4 && std::fabs (lvl) > 0.05; ++it) { out = std::clamp (out - lvl, -60.0, 12.0); q.outDb = (float) out; lvl = presetLevel (q, sr, each); }
            std::printf ("match %2d %-22s Out %.1f dB -> %.2f dB (pink %.1f, drums %.1f, bass %.1f)\n", i, kInfo[i].name, out, lvl, each[0], each[1], each[2]);
        }
        worst = std::max (worst, std::fabs (lvl));
        if (std::fabs (lvl) <= 1.0) ++matched;
        else std::printf ("  preset %s: %.2f dB from the dry level (pink %.1f, drums %.1f, bass %.1f)\n", kInfo[i].name, lvl, each[0], each[1], each[2]);
        double mx = 0.0;
        {
            auto e = make (p, sr);
            Out o;
            int k = 0;
            run (*e, sr, 4.0, noise (3, 0.7f), o, 512, [&] (long) { if (k++ % 20 == 0) e->noteOn (36 + k % 40, 0.9f); });
            mx = std::max (peak (o.l), peak (o.r));
        }
        CHECK (std::isfinite (mx) && mx < 1.5, "preset %s with loud noise and notes: bounded (%.2f)", kInfo[i].name, mx);
    }
    CHECK (kept == kNumPresets, "no preset changes Pitch Snap, Scale, Key or Quality (%d of %d)", kept, kNumPresets);
    CHECK (matched == kNumPresets - 1, "presets level matched to the dry input within 1 dB, averaged over pink noise, drums and bass (%d of %d; worst %.2f dB)",
           matched, kNumPresets - 1, worst);
    std::printf ("presets: %d level matched within 1 dB (worst %.2f dB)\n", matched, worst);
}

int main (int argc, char** argv)
{
    if (argc > 1 && std::string (argv[1]) == "--match") { testPresets (true); return 0; }
    testShapes();
    testTuning();
    testResonance();
    testLevelAndRouting();
    testBang();
    testStability();
    testAliasing();
    testDefaults();
    testFrozen();
    testModSources();
    testModTargets();
    testModSmooth();
    testPresets (false);
    testCpu();
    std::printf ("engine tests: %d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
