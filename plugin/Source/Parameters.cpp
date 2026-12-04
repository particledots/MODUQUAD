#include "Parameters.h"
#include <moduquad/Params.h>
#include <moduquad/Scales.h>

namespace MqParams
{
namespace
{
    using Layout = juce::AudioProcessorValueTreeState::ParameterLayout;
    using TextFn = std::function<juce::String (float, int)>;

    juce::String u8 (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }

    void addFloat (Layout& l, const char* id, const juce::String& name, float lo, float hi, float def, TextFn text)
    {
        l.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { id, 1 }, name, juce::NormalisableRange<float> (lo, hi, 0.0f), def,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction (std::move (text))));
    }
    void addChoice (Layout& l, const char* id, const juce::String& name, const juce::StringArray& items, int def)
    {
        l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id, 1 }, name, items, def));
    }
    void addBool (Layout& l, const char* id, const juce::String& name, bool def)
    {
        l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 1 }, name, def));
    }
}

juce::StringArray bangSources()
{
    return { "Off", "Notes", "Input", "Side chain", "LFO 1", "LFO 2", "Envelope", "Follower" };
}

juce::StringArray modSources (bool forRadiateR)
{
    juce::StringArray s { "Off", "LFO 1", "LFO 2", "Envelope", "Follower", "Note sine", "Feedback", "Side chain" };
    if (forRadiateR) s.insert (0, "Same as Rad L");
    return s;
}

juce::StringArray scaleNames()
{
    juce::StringArray s { "Off" };
    for (const auto& sc : mq::scales::kScales) s.add (sc.name);
    return s;
}

juce::StringArray keyNames() { return { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }; }

juce::String levelText (float v)
{
    const float db = mq::levelDb (v);
    if (db <= -119.0f) return "-inf dB";
    return (db > 0.05f ? "+" : "") + (std::fabs (db) < 9.95f ? juce::String (db, 1) : juce::String (juce::roundToInt (db))) + " dB";
}

juce::String freqText (float v)
{
    char buf[32];
    mq::formatHz (mq::freqHz (v), buf, (int) sizeof (buf));
    return buf;
}

juce::String qText (float v)
{
    const float db = mq::qPeakDb (v);
    if (std::fabs (db) < 0.05f) return "0 dB";
    return (db > 0.0f ? "+" : "") + (std::fabs (db) < 9.95f ? juce::String (db, 1) : juce::String (juce::roundToInt (db))) + " dB";
}

juce::String percentText (float v) { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; }

juce::String pingLevelText (float v)
{
    const float db = mq::pingDb (v);
    return (db > 0.05f ? "+" : "") + juce::String (juce::roundToInt (db)) + " dB";
}

juce::String pingLengthText (float v)
{
    const float ms = mq::pingMs (v);
    return (ms < 9.95f ? juce::String (ms, ms < 0.995f ? 2 : 1) : juce::String (juce::roundToInt (ms))) + " ms";
}

juce::String outLevelText (float db)
{
    if (db <= -59.95f) return "-inf dB";
    return (db > 0.05f ? "+" : "") + juce::String (db, 1) + " dB";
}

juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    Layout l;
    const mq::Params d;
    auto textOf = [] (juce::String (*fn) (float)) { return [fn] (float v, int) { return fn (v); }; };

    // milestone 1
    addChoice (l, inputMode, "Input", { "Stereo", "Mono" }, d.inputMode);
    addFloat (l, level, "Level", 0.0f, 1.0f, d.level, textOf (levelText));
    addFloat (l, freq, "Frequency", 0.0f, 1.0f, d.freq, textOf (freqText));
    addFloat (l, q, "Q", 0.0f, 1.0f, d.q, textOf (qText));
    addBool (l, keyTrack, "Key track", d.keyTrack);
    addChoice (l, pitchSnap, "Pitch Snap", { "Off", "Semitones", "Steps" }, 0);
    addChoice (l, pitchScale, "Pitch Scale", scaleNames(), 0);
    addChoice (l, pitchKey, "Key", keyNames(), 0);
    addFloat (l, radiateL, "Radiate L", 0.0f, 1.0f, d.radiateL, textOf (percentText));
    addFloat (l, radiateR, "Radiate R", 0.0f, 1.0f, d.radiateR, textOf (percentText));
    addChoice (l, bang1Source, u8 ("!!\xc2\xa1\xc2\xa1 1 source"), bangSources(), d.bangSource[0]);
    addFloat (l, bang1Amount, u8 ("!!\xc2\xa1\xc2\xa1 1 amount"), 0.0f, 1.0f, d.bangAmount[0], textOf (percentText));
    addChoice (l, bang2Source, u8 ("!!\xc2\xa1\xc2\xa1 2 source"), bangSources(), d.bangSource[1]);
    addFloat (l, bang2Amount, u8 ("!!\xc2\xa1\xc2\xa1 2 amount"), 0.0f, 1.0f, d.bangAmount[1], textOf (percentText));
    addBool (l, ping, "Notes ping", d.ping);
    addFloat (l, pingLevel, "Ping level", 0.0f, 1.0f, d.pingLevel, textOf (pingLevelText));
    addFloat (l, pingLength, "Ping length", 0.0f, 1.0f, d.pingLength, textOf (pingLengthText));
    addChoice (l, outLeft, "Left out", { "LP", "BP", "HP", "SP" }, d.outLeft);
    addChoice (l, outRight, "Right out", { "LP", "BP", "HP", "SP" }, d.outRight);
    addChoice (l, outMode, "Output", { "Stereo", "Mono" }, d.outMode);
    addFloat (l, mix, "Mix", 0.0f, 1.0f, d.mix, textOf (percentText));
    addFloat (l, outLevel, "Out level", -60.0f, 12.0f, d.outDb, textOf (outLevelText));
    addBool (l, limit, "Limit", d.limit);
    addChoice (l, quality, "Quality", { "2x", "4x", "8x" }, d.quality);

    // milestone 2 (modulation)
    const juce::StringArray shapes { "Sine", "Triangle", "Saw up", "Saw down", "Square", "Random steps", "Random smooth" };
    auto hzText = [] (float v, int) { const float hz = mq::lfoHz (v); return juce::String (hz, hz < 1.0f ? 2 : 1) + " Hz"; };
    auto msText = [] (float ms) { return ms < 1000.0f ? (ms < 9.95f ? juce::String (ms, 1) : juce::String (juce::roundToInt (ms))) + " ms" : juce::String (ms / 1000.0f, 2) + " s"; };
    auto depthText = [] (float v, int) { return (v > 0.004f ? "+" : "") + juce::String (juce::roundToInt (v * 100.0f)) + "%"; };
    addFloat (l, lfo1Rate, "LFO 1 rate", 0.0f, 1.0f, d.lfoRate[0], hzText);
    addChoice (l, lfo1Shape, "LFO 1 shape", shapes, d.lfoShape[0]);
    addBool (l, lfo1Sync, "LFO 1 sync", d.lfoSync[0]);
    addFloat (l, lfo2Rate, "LFO 2 rate", 0.0f, 1.0f, d.lfoRate[1], hzText);
    addChoice (l, lfo2Shape, "LFO 2 shape", shapes, d.lfoShape[1]);
    addBool (l, lfo2Sync, "LFO 2 sync", d.lfoSync[1]);
    addFloat (l, envAttack, "Envelope attack", 0.0f, 1.0f, d.envAttack, [msText] (float v, int) { return msText (mq::envAttackMs (v)); });
    addFloat (l, envDecay, "Envelope decay", 0.0f, 1.0f, d.envDecay, [msText] (float v, int) { return msText (mq::envDecayMs (v)); });
    addFloat (l, followSpeed, "Follower speed", 0.0f, 1.0f, d.followSpeed, [msText] (float v, int) { return msText (mq::followMs (v)); });
    const char* names[5] = { "Level", "Frequency", "Radiate L", "Radiate R", "Q" };
    for (int t = 0; t < 5; ++t)
    {
        addChoice (l, modSourceIds[t], juce::String (names[t]) + " mod source", modSources (t == mq::TargetRadR), d.modSource[t]);
        addFloat (l, modDepthIds[t], juce::String (names[t]) + " mod depth", -1.0f, 1.0f, d.modDepth[t], depthText);
    }
    return l;
}
}
