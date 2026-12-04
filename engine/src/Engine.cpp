#include "moduquad/Engine.h"

#include <algorithm>
#include <cstring>

namespace mq
{
namespace
{
    constexpr double kPi = 3.14159265358979323846;

    // Keeps the filter states inside "rails" (a safety net only; the feedback limit keeps them far below).
    inline double rail (double x)
    {
        const double a = std::fabs (x);
        if (a <= 3.0) return x;
        const double over = a - 3.0;
        const double y = 3.0 + over / (1.0 + 0.5 * over);
        return x < 0.0 ? -y : y;
    }

    inline float onePoleCoef (double seconds, double rate) { return (float) (1.0 - std::exp (-1.0 / (seconds * rate))); }

    // Which !!¡¡ input acts on a core: 0 on the lower cores (L1, R1), 1 on the upper ones (L2, R2).
    inline int bangOf (int c) { return (c == L1 || c == R1) ? 0 : 1; }
}

Engine::Engine()
{
    for (auto& h : shownHz) h.store (1000.0f);
    for (auto& a : shownAct) a.store (0.0f);
    for (auto& b : shownBang) b.store (0.0f);
    shownQ.store (1.0f);
    shownF.store (1000.0f);
    for (auto& m : inMeter) m.store (0.0f);
    for (auto& m : outMeter) m.store (0.0f);
    for (auto& l : lim) l.fn = { 0.6, 0.4 };           // the PEDWAR master limiter: linear to 0.6, flat at 1.0
    for (auto& a : shownSrc) a.store (0.0f);
    for (auto& a : shownMod) a.store (0.0f);
    for (int i = 0; i <= kQTable; ++i) qTable[i] = std::log2 (qValue ((float) i / (float) kQTable));
    lfo[0].seed = 0x9E3779B9u;
    lfo[1].seed = 0x7F4A7C15u;
}

float Engine::targetHz (float freqKnob, bool keyTrack, int note, int snap, int scale, int key)
{
    const float hz = freqHz (freqKnob);
    const float kt = keyTrack ? (float) (note - 60) : 0.0f;
    if (! pitch::active (snap, scale))
        return hz * std::exp2 (kt / 12.0f);
    const int base = keyTrack ? note : pitch::kBaseNote;
    const float off = pitch::quantize (pitch::offsetOf (hz, 0.0f), snap, scale, key, base);
    return pitch::hzOf (off + kt);
}

void Engine::prepare (double sampleRate, int)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    // Every Quality's filters are made now (never on the audio thread), and the latency is made the same for all three.
    latencyAll = 0;
    int own[kNumQualities] = {};
    for (int q = 0; q < kNumQualities; ++q)
    {
        const int f = factorFor (q, sr);
        for (auto& u : up[q]) u.prepare (sr, f);
        for (auto& d : dec[q]) d.prepare (sr, f);
        own[q] = (int) std::lround (up[q][0].latency() + dec[q][0].latency() - (double) (f - 1) / f);
        latencyAll = std::max (latencyAll, own[q]);
    }
    for (int q = 0; q < kNumQualities; ++q) extraDelay[q] = std::min (kDelayLen - 1, latencyAll - own[q]);
    qStep = (float) (1.0 / (kQualityFade * sr));

    smoothPitch  = onePoleCoef (0.003, sr);
    smoothKnob   = onePoleCoef (0.010, sr);
    rampStep     = (float) (1.0 / (0.020 * sr));     // switches cross-fade over 20 ms
    slowStep     = (float) (1.0 / (0.020 * sr));
    bangDecayMul = (float) std::exp (-1.0 / (kBangDecay * sr));
    actUp        = onePoleCoef (0.001, sr);
    actDown      = onePoleCoef (0.040, sr);
    histLen      = std::clamp ((int) std::lround (0.001 * sr), 1, 255);
    maxHz        = (float) std::min (20000.0, 0.45 * sr);
    holdSamples  = (int) (kSidechainHold * sr);
    lfoSmooth    = onePoleCoef (0.001, sr);          // two of these: the LFOs' band limit (about 160 Hz)
    levelModCoef = onePoleCoef (0.001, sr);
    reset();
}

void Engine::reset()
{
    for (auto& set : up) for (auto& u : set) u.reset();
    for (auto& set : dec) for (auto& d : set) d.reset();
    setQuality (std::clamp (params.quality, 0, kNumQualities - 1));
    qPhase = 0; qGain = 1.0f; qWait = 0;
    std::fill (std::begin (delL), std::end (delL), 0.0f);
    std::fill (std::begin (delR), std::end (delR), 0.0f);
    delPos = 0;

    updatePitch();
    logF = tLogF;
    radL = radiateOctaves (params.radiateL);
    radR = radiateOctaves (params.radiateR);
    logQ = std::log2 (qValue (params.q));
    level = levelGain (params.level);
    mix = std::clamp (params.mix, 0.0f, 1.0f);
    outGain = dbToGain (params.outDb);
    pingGain = dbToGain (pingDb (params.pingLevel));
    for (auto& c : cores) c = Core();
    for (auto& b : bang) b = Bang();
    for (auto& d : drive) d.unprime();
    for (auto& f : fold) f.unprime();
    for (auto& l : lim) l.unprime();
    side.v = 0.0f;
    monoIn.v = params.inputMode == InputMono ? 1.0f : 0.0f;
    monoOut.v = (params.outMode == OutMono && params.outLeft != TypeSP) ? 1.0f : 0.0f;
    limitOn.v = params.limit ? 1.0f : 0.0f;
    foldOn.v = 0.0f;
    for (int t = 0; t < kNumTypes; ++t)
    {
        typeL[t].v = t == params.outLeft ? 1.0f : 0.0f;
        typeR[t].v = t == params.outRight ? 1.0f : 0.0f;
    }
    pulseAmp = 0.0; pulsePos = pulseLen = 0; pendingPing = 0.0f;
    evHead = evCount = 0;
    clock = 0;
    for (auto& d : bangDelay) std::fill (std::begin (d), std::end (d), 0.0f);
    bangPos = 0;
    scHold = trackHold = 0;
    scFeeding.store (false);
    resetModulation();
    // what the panel shows, before the first sound
    const float spread[kNumCores] = { -radL, radL, -radR, radR };
    for (int c = 0; c < kNumCores; ++c)
        shownHz[c].store (std::exp2 (std::clamp (logF + spread[c], std::log2 (kMinHz), std::log2 (maxHz))));
    shownQ.store ((float) std::exp2 ((double) logQ));
    shownF.store (std::exp2 (logF));
}

void Engine::setQuality (int q)
{
    qActive = q;
    fac = factorFor (q, sr);
    osRate = sr * fac;
    envAttack = 1.0 - std::exp (-1.0 / (0.0005 * osRate));   // the resonance limit's power follower: 0.5 ms up,
    envRelease = 1.0 - std::exp (-1.0 / (0.010 * osRate));  // 10 ms down
    trigDelay = std::clamp ((int) std::lround (up[q][0].latency()), 0, 250);
    for (auto& d : dec[q]) d.reset();
    for (auto& c : cores) c.cLogHz = -100.0f;        // worked out again for the new rate
}

void Engine::updatePitch()
{
    const float hz = targetHz (params.freq, params.keyTrack, noteNow, params.snap, params.scale, params.key);
    tLogF = std::log2 (std::max (1.0f, hz));
}

// ------------------------------------------------------------------------------------------------ notes

void Engine::noteOn (int note, float velocity)
{
    note = std::clamp (note, 0, 127);
    for (int i = 0; i < stackSize; ++i)
        if (noteStack[i] == note)
        {
            std::memmove (noteStack + i, noteStack + i + 1, sizeof (int) * (size_t) (stackSize - i - 1));
            --stackSize;
            break;
        }
    if (stackSize < 128) noteStack[stackSize++] = note;
    noteNow = note;                                               // last note wins
    updatePitch();
    const float v = std::clamp (velocity, 0.0f, 1.0f);
    gateVel = v;
    schedule (params.ping ? v : 0.0f, params.bangSource[0] == BangNotes ? v : 0.0f, params.bangSource[1] == BangNotes ? v : 0.0f, v);
}

void Engine::schedule (float ping, float bang0, float bang1, float env)
{
    if (ping <= 0.0f && bang0 <= 0.0f && bang1 <= 0.0f && env <= 0.0f) return;
    if (evCount == kMaxEvents) { evHead = (evHead + 1) % kMaxEvents; --evCount; }      // (never in practice)
    events[(evHead + evCount) % kMaxEvents] = { clock + trigDelay, ping, { bang0, bang1 }, env };
    ++evCount;
}

void Engine::noteOff (int note)
{
    for (int i = 0; i < stackSize; ++i)
        if (noteStack[i] == note)
        {
            std::memmove (noteStack + i, noteStack + i + 1, sizeof (int) * (size_t) (stackSize - i - 1));
            --stackSize;
            break;
        }
    // Releasing the sounding note goes back to a note still held; with none held, the pitch stays where it was.
    if (note == noteNow && stackSize > 0) { noteNow = noteStack[stackSize - 1]; updatePitch(); }
    if (stackSize == 0) gateVel = 0.0f;
}

void Engine::allNotesOff()
{
    stackSize = 0;
    gateVel = 0.0f;
}

// ------------------------------------------------------------------------------------------------ modulation

void Engine::setTransport (double tempo, bool playing, double ppq)
{
    bpm = (tempo > 1.0 && tempo < 2000.0) ? tempo : 120.0;
    hostPlaying = playing;
    ppqNow = ppq;
    transportNew = true;
}

float Engine::Lfo::random()
{
    seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
    return (float) ((double) seed / 4294967295.0 * 2.0 - 1.0);
}

float Engine::Lfo::raw (int shape) const
{
    const float p = (float) phase;
    switch (shape)
    {
        case ShapeTriangle:     return p < 0.25f ? 4.0f * p : (p < 0.75f ? 2.0f - 4.0f * p : 4.0f * p - 4.0f);
        case ShapeSawUp:        return 2.0f * p - 1.0f;
        case ShapeSawDown:      return 1.0f - 2.0f * p;
        case ShapeSquare:       return p < 0.5f ? 1.0f : -1.0f;
        case ShapeRandomSteps:  return r1;
        case ShapeRandomSmooth: return r0 + (r1 - r0) * (0.5f - 0.5f * (float) std::cos (kPi * (double) p));
        default:                return (float) std::sin (2.0 * kPi * phase);
    }
}

void Engine::resetModulation()
{
    for (int k = 0; k < 2; ++k)
    {
        auto& L = lfo[k];
        L.phase = 0.0;
        L.seed = k == 0 ? 0x9E3779B9u : 0x7F4A7C15u;
        L.r0 = L.random();
        L.r1 = L.random();
        L.s1 = L.s2 = lfoOut[k] = L.raw (std::clamp (params.lfoShape[k], 0, kNumShapes - 1));
    }
    envVal = envPeak = pendingEnv = 0.0f;
    envStage = 0;
    follow = followOut = 0.0f;
    nsPhase = 0.0;
    nsNow = 0.0f;
    fbLast = 0.0;
    sideNow = sidePrev = 0.0f;
    for (int t = 0; t < kNumModTargets; ++t)
    {
        slot[t].cur = slot[t].prev = modSourceOf (params, t);
        slot[t].w = 1.0f;
        slot[t].depth = std::clamp (params.modDepth[t], -1.0f, 1.0f);
    }
    levelKnob = std::clamp (params.level, 0.0f, 1.0f);
    radLKnob = std::clamp (params.radiateL, 0.0f, 1.0f);
    radRKnob = std::clamp (params.radiateR, 0.0f, 1.0f);
    qKnob = std::clamp (params.q, 0.0f, 1.0f);
    levelMod = levelGain (params.level);
    levelSettling = false;
    for (auto& a : shownSrc) a.store (0.0f);
    for (auto& a : shownMod) a.store (0.0f);
}

// Once per block: what the time knobs mean now, and the synced LFOs' place in the bar.
void Engine::startBlockModulation()
{
    const Params& P = params;
    const double atk = std::max (1.0, envAttackMs (P.envAttack) * 0.001 * sr);
    envAttackStep = (float) (1.0 / atk);
    envDecayMul = (float) std::exp (std::log (0.01) / std::max (1.0, envDecayMs (P.envDecay) * 0.001 * sr));   // 1% at Decay
    const double fms = followMs (P.followSpeed) * 0.001;
    followRel = onePoleCoef (fms, sr);
    followAtt = onePoleCoef (std::max (0.0003, 0.25 * fms), sr);
    for (int k = 0; k < 2; ++k)
        lfoInc[k] = (P.lfoSync[k] ? bpm / 60.0 / kDivisionBeats[divisionIndex (P.lfoRate[k])] : (double) lfoHz (P.lfoRate[k])) / sr;
    if (transportNew)
    {
        transportNew = false;
        if (hostPlaying && ppqNow >= 0.0)
            for (int k = 0; k < 2; ++k)
                if (P.lfoSync[k])
                {
                    auto& L = lfo[k];
                    const double beats = kDivisionBeats[divisionIndex (P.lfoRate[k])];
                    const double ph = ppqNow / beats - std::floor (ppqNow / beats);
                    if (std::fabs (ph - L.phase) > 0.5) { L.r0 = L.r1; L.r1 = L.random(); }   // a new cycle began
                    L.phase = ph;
                }
    }
}

float Engine::sourceValue (int s) const
{
    switch (s)
    {
        case ModLfo1:     return lfoOut[0];
        case ModLfo2:     return lfoOut[1];
        case ModEnv:      return envVal;
        case ModFollow:   return followOut;
        case ModNoteSine: return nsNow;
        case ModFeedback: return (float) fbLast;
        case ModSide:     return sideNow;
        default:          return 0.0f;
    }
}

float Engine::qLog2 (float knob) const
{
    const float x = std::clamp (knob, 0.0f, 1.0f) * (float) kQTable;
    const int i = std::min (kQTable - 1, (int) x);
    return qTable[i] + (x - (float) i) * (qTable[i + 1] - qTable[i]);
}

// ------------------------------------------------------------------------------------------------ !!¡¡

void Engine::stepBang (int b, float s, bool fromAudio)
{
    auto& B = bang[b];
    B.amount += smoothKnob * (std::clamp (params.bangAmount[b], 0.0f, 1.0f) - B.amount);
    B.env *= bangDecayMul;
    if (B.env < 1.0e-6f) B.env = 0.0f;
    B.sNow = s;

    float trigger = 0.0f;
    if (fromAudio)
    {
        // how far it rose over the last millisecond: a gate or a drum hit fires at full depth, a slow rise barely
        const float old = B.hist[(B.pos + 256 - histLen) & 255];
        B.hist[B.pos] = s;
        B.pos = (B.pos + 1) & 255;
        if (B.armed && s > kBangThreshold)
        {
            B.armed = false;
            trigger = std::clamp ((s - old) / 0.5f, 0.0f, 1.0f);
        }
        else if (! B.armed && s < kBangRearm)
            B.armed = true;
    }
    if (B.pending > 0.0f) { trigger = std::max (trigger, B.pending); B.pending = 0.0f; }

    const float a = std::fabs (s);
    B.act += (a > B.act ? actUp : actDown) * (a - B.act);
    if (B.act < 1.0e-7f) B.act = 0.0f;

    if (trigger > 0.0f && B.amount > 0.0f)
    {
        B.env = std::max (B.env, trigger);
        const double kick = (double) (kBangKick * trigger * B.amount);
        for (int c = 0; c < kNumCores; ++c)
            if (bangOf (c) == b) cores[c].kick += kick;
    }
}

// ------------------------------------------------------------------------------------------------ audio

void Engine::process (const float* inL, const float* inR, const float* sideL, const float* sideR, float* outL, float* outR,
                      int numSamples)
{
    float xLo[kMaxFactor], xRo[kMaxFactor], yL[kMaxFactor], yR[kMaxFactor];
    const Params& P = params;
    updatePitch();
    const int wantQ = std::clamp (P.quality, 0, kNumQualities - 1);
    const float tRadL = radiateOctaves (P.radiateL), tRadR = radiateOctaves (P.radiateR);
    const float tLogQ = std::log2 (qValue (P.q));
    const float tLevel = levelGain (P.level), tMix = std::clamp (P.mix, 0.0f, 1.0f), tOut = dbToGain (P.outDb);
    const float tPing = dbToGain (pingDb (P.pingLevel));
    const bool monoOutWanted = P.outMode == OutMono && P.outLeft != TypeSP;
    const float lo = std::log2 (kMinHz), hi = std::log2 (maxHz);
    float peakIn[2] = {}, peakOut[2] = {};
    startBlockModulation();
    const double nsHz = std::min ((double) maxHz, 440.0 * std::exp2 ((double) (noteNow - 69) / 12.0));
    float total[kNumModTargets] = {}, lastLogQ = logQ, lastFOff = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        // ---- inputs (project rate)
        const float tl = inL != nullptr ? inL[i] : 0.0f;
        const float tr = inR != nullptr ? inR[i] : tl;
        const float sl = sideL != nullptr ? sideL[i] : 0.0f;
        const float sr_ = sideR != nullptr ? sideR[i] : sl;
        if (std::fabs (sl) + std::fabs (sr_) > 1.0e-6f) scHold = holdSamples; else if (scHold > 0) --scHold;
        if (std::fabs (tl) + std::fabs (tr) > 1.0e-6f) trackHold = holdSamples; else if (trackHold > 0) --trackHold;
        side.to ((scHold > 0 && trackHold == 0) ? 1.0f : 0.0f, slowStep);
        float xl = tl + side.v * (sl - tl), xr = tr + side.v * (sr_ - tr);
        monoIn.to (P.inputMode == InputMono ? 1.0f : 0.0f, rampStep);
        if (monoIn.v > 0.0f)
        {
            const float m = 0.5f * (xl + xr);
            xl += monoIn.v * (m - xl);
            xr += monoIn.v * (m - xr);
        }
        peakIn[0] = std::max (peakIn[0], std::fabs (xl));
        peakIn[1] = std::max (peakIn[1], std::fabs (xr));

        // ---- notes' triggers that are due now
        while (evCount > 0 && events[evHead].due <= clock)
        {
            const auto& ev = events[evHead];
            pendingPing = std::max (pendingPing, ev.ping);
            for (int b = 0; b < 2; ++b) bang[b].pending = std::max (bang[b].pending, ev.bang[b]);
            pendingEnv = std::max (pendingEnv, ev.env);
            evHead = (evHead + 1) % kMaxEvents;
            --evCount;
        }
        ++clock;

        // ---- modulation sources (project rate). None of this touches the sound unless a source is chosen somewhere.
        for (int k = 0; k < 2; ++k)
        {
            auto& L = lfo[k];
            L.phase += lfoInc[k];
            if (L.phase >= 1.0) { L.phase -= std::floor (L.phase); L.r0 = L.r1; L.r1 = L.random(); }
            const float r = L.raw (std::clamp (P.lfoShape[k], 0, kNumShapes - 1));
            L.s1 += lfoSmooth * (r - L.s1);                  // two one-poles at about 160 Hz: no shape has a hard edge
            L.s2 += lfoSmooth * (L.s1 - L.s2);
            lfoOut[k] = L.s2;
        }
        if (pendingEnv > 0.0f) { envPeak = pendingEnv; pendingEnv = 0.0f; envStage = 1; }
        if (envStage == 1)
        {
            envVal += envAttackStep * envPeak;
            if (envVal >= envPeak) { envVal = envPeak; envStage = 2; }
        }
        else if (envStage == 2)
        {
            envVal *= envDecayMul;
            if (envVal < 1.0e-5f) { envVal = 0.0f; envStage = 0; }
        }
        {
            const float a = std::max (std::fabs (xl), std::fabs (xr));
            follow += (a > follow ? followAtt : followRel) * (a - follow);
            if (follow < 1.0e-9f) follow = 0.0f;
            followOut = follow > 0.0039810717f ? std::min (1.0f, (20.0f * std::log10 (follow) + 48.0f) / 48.0f) : 0.0f;
        }
        sidePrev = sideNow;
        sideNow = 0.5f * (sl + sr_);
        nsInc = nsHz / osRate;
        const double nsPhase0 = nsPhase;
        nsPhase += nsInc * (double) fac;
        nsPhase -= std::floor (nsPhase);

        // the five targets: source cross-fades, depths, the knobs they move
        bool fastOf[kNumModTargets] = {}, activeOf[kNumModTargets] = {}, needSine = false;
        float slowOf[kNumModTargets] = {};
        for (int t = 0; t < kNumModTargets; ++t)
        {
            auto& S = slot[t];
            const int want = modSourceOf (P, t);
            if (want != S.cur) { S.prev = S.cur; S.cur = want; S.w = 0.0f; }
            if (S.w < 1.0f) S.w = std::min (1.0f, S.w + rampStep);
            S.depth += smoothKnob * (std::clamp (P.modDepth[t], -1.0f, 1.0f) - S.depth);
            activeOf[t] = S.active();
            needSine = needSine || S.cur == ModNoteSine || (S.w < 1.0f && S.prev == ModNoteSine);
        }
        nsNow = needSine ? (float) std::sin (2.0 * kPi * nsPhase0) : 0.0f;
        for (int t = 0; t < kNumModTargets; ++t)
        {
            if (! activeOf[t]) { total[t] = 0.0f; continue; }
            const auto& S = slot[t];
            const float cw = S.depth * S.w, pw = S.depth * (1.0f - S.w);
            float slow = 0.0f, fast = 0.0f;
            (isAudioSource (S.cur) ? fast : slow) += cw * sourceValue (S.cur);
            if (S.w < 1.0f) (isAudioSource (S.prev) ? fast : slow) += pw * sourceValue (S.prev);
            fastOf[t] = isAudioSource (S.cur) || (S.w < 1.0f && isAudioSource (S.prev));
            slowOf[t] = slow;
            total[t] = slow + fast;
        }
        levelKnob += smoothKnob * (std::clamp (P.level, 0.0f, 1.0f) - levelKnob);
        radLKnob += smoothKnob * (std::clamp (P.radiateL, 0.0f, 1.0f) - radLKnob);
        radRKnob += smoothKnob * (std::clamp (P.radiateR, 0.0f, 1.0f) - radRKnob);
        qKnob += smoothKnob * (std::clamp (P.q, 0.0f, 1.0f) - qKnob);

        // ---- !!¡¡ (project rate; its signal held back like the audio, see trigDelay)
        bangPos = (bangPos + 1) & 255;
        for (int b = 0; b < 2; ++b)
        {
            float s = 0.0f;
            bool audio = false;
            switch (P.bangSource[b])
            {
                case BangNotes: s = gateVel; break;
                case BangInput: s = 0.5f * (xl + xr); audio = true; break;
                case BangSide:  s = 0.5f * (sl + sr_); audio = true; break;
                case BangLfo1:  s = lfoOut[0]; audio = true; break;   // 0.2.0: through the same threshold as audio
                case BangLfo2:  s = lfoOut[1]; audio = true; break;
                case BangEnv:   s = envVal; audio = true; break;
                case BangFollow: s = followOut; audio = true; break;
                default: break;                                      // Off
            }
            bangDelay[b][bangPos] = s;
            stepBang (b, bangDelay[b][(bangPos - trigDelay) & 255], audio);
        }

        // ---- controls (project rate, smoothed)
        logF += smoothPitch * (tLogF - logF);
        radL += smoothKnob * (tRadL - radL);
        radR += smoothKnob * (tRadR - radR);
        logQ += smoothKnob * (tLogQ - logQ);
        level += smoothKnob * (tLevel - level);
        mix += smoothKnob * (tMix - mix);
        outGain += smoothKnob * (tOut - outGain);
        pingGain += smoothKnob * (tPing - pingGain);
        monoOut.to (monoOutWanted ? 1.0f : 0.0f, rampStep);
        limitOn.to (P.limit ? 1.0f : 0.0f, rampStep);
        for (int t = 0; t < kNumTypes; ++t)
        {
            typeL[t].to (t == P.outLeft ? 1.0f : 0.0f, rampStep);
            typeR[t].to (t == P.outRight ? 1.0f : 0.0f, rampStep);
        }

        float logQUse = logQ;
        if (activeOf[TargetQ]) logQUse = qLog2 (qKnob + total[TargetQ]);          // Q modulated (audio sources: per sample)
        lastLogQ = logQUse;
        const double Q = std::exp2 ((double) logQUse);
        const double fb = kK0 - 1.0 / Q;                     // the band-pass feedback (negative: the peaks dip)
        // Frequency and Radiate modulated by the slow sources: added here (nothing added when they are Off)
        const float fOff = activeOf[TargetFreq] ? kFreqModOct * slowOf[TargetFreq] : 0.0f;
        const float rL = activeOf[TargetRadL] ? radiateOctaves (radLKnob + slowOf[TargetRadL]) : radL;
        const float rR = activeOf[TargetRadR] ? radiateOctaves (radRKnob + slowOf[TargetRadR]) : radR;
        lastFOff = activeOf[TargetFreq] ? kFreqModOct * total[TargetFreq] : 0.0f;
        const bool freqFast = (activeOf[TargetFreq] && fastOf[TargetFreq]) || (activeOf[TargetRadL] && fastOf[TargetRadL])
                           || (activeOf[TargetRadR] && fastOf[TargetRadR]);
        const bool levelFast = activeOf[TargetLevel] && fastOf[TargetLevel];
        float bangOct[kNumCores];
        const float spread[kNumCores] = { -rL, rL, -rR, rR };
        for (int c = 0; c < kNumCores; ++c)
        {
            auto& C = cores[c];
            const auto& B = bang[bangOf (c)];
            bangOct[c] = B.env * B.amount * kBangMaxOct;
            if (freqFast) continue;                          // worked out per oversampled sample below
            const float lf = std::clamp (logF + fOff + spread[c] + B.env * B.amount * kBangMaxOct, lo, hi);
            if (lf != C.cLogHz)
            {
                C.g = std::tan (kPi * std::exp2 ((double) lf) / osRate);
                C.cLogHz = lf;
            }
        }

        // the MIDI ping: a raised-cosine pulse, Ping length long, as loud as Ping level x velocity
        if (pendingPing > 0.0f)
        {
            pulseLen = std::max (2, (int) std::lround (pingMs (P.pingLength) * 0.001 * osRate));
            pulsePos = 0;
            pulseAmp = (double) (pendingPing * pingGain);
            pendingPing = 0.0f;
            pings.fetch_add (1, std::memory_order_relaxed);
        }

        // The !!¡¡ distortion: 1 drives harder (gentle), 2 folds (harsh) with its own signal's level as sidebands.
        const float a1 = bang[0].amount * bang[0].act, a2 = bang[1].amount * bang[1].act;
        const double driveMul = 1.0 + 3.0 * (double) std::min (1.0f, a1);
        const double driveOut = 1.0 / (kDrive * std::sqrt (driveMul));
        foldOn.to (a2 > 1.0e-4f ? 1.0f : 0.0f, rampStep);
        const double w2 = std::min (1.0, (double) a2);
        const double sideband = 1.0 + 2.0 * (double) bang[1].amount * std::fabs ((double) bang[1].sNow);
        for (auto& f : fold)
        {
            const double a = 1.8 * (1.0 + 2.0 * w2);
            if (a != f.fn.a) { f.fn.a = a; f.retune(); }
        }

        // kicks (from !!¡¡ triggers) go into the band-pass state
        for (auto& C : cores)
            if (C.kick != 0.0) { C.ic1 += C.kick; C.kick = 0.0; }

        // ---- the oversampled part
        for (int q = 0; q < kNumQualities; ++q)
        {
            if (q == qActive) { up[q][0].process (xl, xLo); up[q][1].process (xr, xRo); }
            else              { up[q][0].push (xl);        up[q][1].push (xr); }
        }

        double lvl = level;
        if (activeOf[TargetLevel] && ! levelFast)
        {
            levelMod += (double) levelModCoef * ((double) levelGain (levelKnob + total[TargetLevel]) - levelMod);
            lvl = levelMod;
        }
        if (activeOf[TargetLevel]) levelSettling = true;
        else
        {
            if (levelSettling)
            {
                levelMod += (double) levelModCoef * ((double) level - levelMod);
                if (std::fabs (levelMod - (double) level) < 1.0e-6 * std::max (1.0, (double) level)) levelSettling = false;
                else lvl = levelMod;
            }
            if (! levelSettling) levelMod = level;
        }
        const double mx = mix, og = outGain, wl = limitOn.v, wFold = foldOn.v, wMono = monoOut.v;
        // an audio source's value at oversampled sample s (Note sine, Feedback, Side chain), weighted for target t
        auto fastAt = [&] (int t, int s, double sine) -> float
        {
            const auto& S = slot[t];
            auto val = [&] (int src) -> float
            {
                if (src == ModNoteSine) return (float) sine;
                if (src == ModFeedback) return (float) fbLast;
                if (src == ModSide) return sidePrev + (sideNow - sidePrev) * (float) (s + 1) / (float) fac;
                return 0.0f;
            };
            float v = 0.0f;
            if (isAudioSource (S.cur)) v += S.depth * S.w * val (S.cur);
            if (S.w < 1.0f && isAudioSource (S.prev)) v += S.depth * (1.0f - S.w) * val (S.prev);
            return v;
        };
        double wtL[kNumTypes], wtR[kNumTypes];
        for (int t = 0; t < kNumTypes; ++t) { wtL[t] = typeL[t].v; wtR[t] = typeR[t].v; }

        for (int s = 0; s < fac; ++s)
        {
            double ping = 0.0;
            if (pulsePos < pulseLen)
            {
                ping = pulseAmp * 0.5 * (1.0 - std::cos (2.0 * kPi * (double) pulsePos / (double) pulseLen));
                ++pulsePos;
            }

            if (freqFast || levelFast)
            {
                const double sine = needSine ? std::sin (2.0 * kPi * (nsPhase0 + (double) s * nsInc)) : 0.0;
                if (levelFast) levelMod = lvl = levelGain (levelKnob + slowOf[TargetLevel] + fastAt (TargetLevel, s, sine));
                if (freqFast)
                {
                    const float fo = activeOf[TargetFreq] ? kFreqModOct * (slowOf[TargetFreq] + fastAt (TargetFreq, s, sine)) : 0.0f;
                    const float rl = activeOf[TargetRadL] ? radiateOctaves (radLKnob + slowOf[TargetRadL] + fastAt (TargetRadL, s, sine)) : radL;
                    const float rr = activeOf[TargetRadR] ? radiateOctaves (radRKnob + slowOf[TargetRadR] + fastAt (TargetRadR, s, sine)) : radR;
                    const float sp[kNumCores] = { -rl, rl, -rr, rr };
                    for (int c = 0; c < kNumCores; ++c)
                    {
                        const float lf = std::clamp (logF + fo + sp[c] + bangOct[c], lo, hi);
                        cores[c].g = std::tan (kPi * std::exp2 ((double) lf) / osRate);
                        cores[c].cLogHz = lf;
                    }
                }
            }

            double sideOut[2][kNumTypes] = {};
            for (int sd = 0; sd < 2; ++sd)
            {
                const double dry = sd == 0 ? xLo[s] : xRo[s];
                double u = drive[sd].next (dry * lvl * kDrive * driveMul) * driveOut;
                if (wFold > 0.0)
                    u += wFold * (fold[sd].next (u * sideband) - u);
                else
                    fold[sd].unprime();
                u += ping;

                for (int k = 0; k < 2; ++k)
                {
                    auto& C = cores[sd * 2 + k];
                    // the feedback eases off as the band-pass's power (smoothed, so it never pumps) rises
                    const double b2 = C.env * (1.0 / (kFeedbackLimit * kFeedbackLimit));
                    const double r = 1.0 / std::sqrt (1.0 + b2 * b2);
                    const double kEff = kK0 - fb * r;
                    const double g = C.g;
                    const double a1d = 1.0 / (1.0 + g * (g + kEff));
                    const double a2d = g * a1d;
                    const double a3d = g * a2d;
                    const double v3 = u - C.ic2;
                    const double v1 = a1d * C.ic1 + a2d * v3;          // band-pass
                    const double v2 = C.ic2 + a2d * C.ic1 + a3d * v3;  // low-pass
                    C.ic1 = rail (2.0 * v1 - C.ic1);
                    C.ic2 = rail (2.0 * v2 - C.ic2);
                    C.bpPrev = v1;
                    const double pw = v1 * v1;
                    C.env += (pw > C.env ? envAttack : envRelease) * (pw - C.env);
                    sideOut[sd][TypeLP] += v2;
                    sideOut[sd][TypeBP] += v1;
                    sideOut[sd][TypeHP] += u - kEff * v1 - v2;
                    sideOut[sd][TypeSP] += u - kK0 * v1;
                }
            }

            double wetL = 0.0, wetR = 0.0, wetM = 0.0;
            for (int t = 0; t < kNumTypes; ++t)
            {
                wetL += wtL[t] * sideOut[0][t];
                wetR += wtR[t] * sideOut[1][t];
                wetM += wtL[t] * (sideOut[0][t] + sideOut[1][t]);
            }
            wetL *= 0.5; wetR *= 0.5; wetM *= 0.25;
            fbLast = std::clamp (wetR, -2.0, 2.0);           // the Feedback source (the right side, in the Right type)
            wetL += wMono * (wetM - wetL);
            wetR += wMono * (wetM - wetR);

            double l = (double) xLo[s] + mx * (wetL - (double) xLo[s]);
            double r = (double) xRo[s] + mx * (wetR - (double) xRo[s]);
            l *= og; r *= og;
            if (wl > 0.0)
            {
                l += wl * (lim[0].next (l) - l);
                r += wl * (lim[1].next (r) - r);
            }
            else { lim[0].unprime(); lim[1].unprime(); }
            yL[s] = (float) l;
            yR[s] = (float) r;
        }

        float ol = dec[qActive][0].process (yL);
        float orr = dec[qActive][1].process (yR);

        // Quality change: fade out, switch, let the new down-sampling filter fill, fade in (as in PEDWAR).
        if (qPhase != 0 || wantQ != qActive)
        {
            const float sm = qGain * qGain * (3.0f - 2.0f * qGain);
            ol *= sm; orr *= sm;
            if (qPhase == 0) qPhase = 1;
            if (qPhase == 1)
            {
                qGain -= qStep;
                if (qGain <= 0.0f)
                {
                    qGain = 0.0f;
                    setQuality (wantQ);
                    qWait = (int) std::ceil (2.0 * dec[qActive][0].latency()) + 2;
                    qPhase = 2;
                }
            }
            else if (qPhase == 2) { if (--qWait <= 0) qPhase = 3; }
            else if (qPhase == 3)
            {
                if (wantQ != qActive) qPhase = 1;
                else if ((qGain += qStep) >= 1.0f) { qGain = 1.0f; qPhase = 0; }
            }
        }

        // the extra delay that makes the latency the same at every Quality
        delL[delPos] = ol;
        delR[delPos] = orr;
        const int rd = (delPos - extraDelay[qActive] + kDelayLen) % kDelayLen;
        outL[i] = delL[rd];
        outR[i] = delR[rd];
        delPos = (delPos + 1) % kDelayLen;
        peakOut[0] = std::max (peakOut[0], std::fabs (outL[i]));
        peakOut[1] = std::max (peakOut[1], std::fabs (outR[i]));
    }

    // Safety: never keep a broken or vanishing state (denormals).
    for (auto& C : cores)
    {
        if (! std::isfinite (C.ic1) || ! std::isfinite (C.ic2) || ! std::isfinite (C.env)) { C.ic1 = C.ic2 = C.bpPrev = C.env = 0.0; }
        if (C.env < 1.0e-30) C.env = 0.0;
        if (std::fabs (C.ic1) < 1.0e-30) C.ic1 = 0.0;
        if (std::fabs (C.ic2) < 1.0e-30) C.ic2 = 0.0;
        if (std::fabs (C.bpPrev) < 1.0e-30) C.bpPrev = 0.0;
    }

    // For the panel
    for (int c = 0; c < kNumCores; ++c)
    {
        shownHz[c].store (std::exp2 (cores[c].cLogHz > -50.0f ? cores[c].cLogHz : logF), std::memory_order_relaxed);
        const auto& B = bang[bangOf (c)];
        shownAct[c].store (B.env * (B.amount > 0.0f ? 1.0f : 0.0f), std::memory_order_relaxed);
    }
    for (int b = 0; b < 2; ++b)
        shownBang[b].store (std::max (bang[b].env, std::min (1.0f, bang[b].act)) * (bang[b].amount > 0.0f ? 1.0f : 0.0f),
                            std::memory_order_relaxed);
    shownQ.store ((float) std::exp2 ((double) lastLogQ), std::memory_order_relaxed);
    shownF.store ((float) std::exp2 ((double) (logF + lastFOff)), std::memory_order_relaxed);
    for (int t = 0; t < kNumModTargets; ++t) shownMod[t].store (std::clamp (total[t], -1.0f, 1.0f), std::memory_order_relaxed);
    for (int sIdx = 0; sIdx < kNumModSources; ++sIdx) shownSrc[sIdx].store (sourceValue (sIdx), std::memory_order_relaxed);
    if (! std::isfinite (fbLast)) fbLast = 0.0;
    for (int sd = 0; sd < 2; ++sd)
    {
        inMeter[sd].store (peakIn[sd], std::memory_order_relaxed);
        outMeter[sd].store (peakOut[sd], std::memory_order_relaxed);
    }
    scFeeding.store (side.v > 0.5f, std::memory_order_relaxed);
}

} // namespace mq
