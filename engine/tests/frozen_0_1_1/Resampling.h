// FROZEN COPY of MODUQUAD 0.1.1's engine (commit 936c56a), renamed to namespace mq011. Never edit: the engine test
// compares 0.2.0 and later against it to prove that sounds with every modulation set to Off are unchanged.

// MODUQUAD engine (from PEDWAR): up to the oversampled rate and back down.
//
// Both use the same linear-phase low-pass filter (windowed sinc, Kaiser window), designed for the actual sample rate:
// everything up to 20 kHz is kept, and everything that would fold back into the audible range is removed by about
// 100 dB. The Decimator is the one from COMPLICATOR; the Upsampler is its mirror image (polyphase).
// MODUQUAD: a factor of 1 (no oversampling, used at 176.4 and 192 kHz) is a plain copy with no delay, and the filter's
// length is a whole number of factors, so the latency is a whole number of project-rate samples.

#pragma once
#include <vector>

namespace mq011
{
    std::vector<float> designLowpass (double baseRate, int factor);   // the shared low-pass taps (sum = 1)

    class Upsampler
    {
    public:
        void prepare (double baseRate, int factor);
        void reset();
        // One project-rate sample in, 'factor' oversampled samples out.
        void process (float x, float* out);
        // One project-rate sample in, nothing out: keeps an idle Upsampler's memory up to date, so it can take over at
        // once when Quality changes (no gap in the signal the filters hear).
        void push (float x);
        double latency() const { return ((double) numTaps - 1.0) * 0.5 / (double) fac; }   // in project-rate samples

    private:
        int fac = 4, numTaps = 0, perPhase = 0;
        std::vector<float> phases;   // fac rows of perPhase taps
        std::vector<float> hist;     // twice perPhase, so the newest samples are one straight run
        int pos = 0;
        int zeroRun = 0;             // how many silent samples in a row went in
    };

    class Decimator
    {
    public:
        void prepare (double baseRate, int factor);
        void reset();
        // Feed exactly 'factor' oversampled samples; returns one output sample.
        float process (const float* in);
        int factor() const { return fac; }
        double latency() const { return ((double) taps.size() - 1.0) * 0.5 / (double) fac; }

    private:
        int fac = 4;
        std::vector<float> taps;
        std::vector<float> buf;
        int pos = 0;
    };
} // namespace mq011
