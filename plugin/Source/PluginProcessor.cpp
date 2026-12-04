#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    // The order of the fast-access table (the same as the control list).
    enum Slot
    {
        sInputMode, sLevel, sFreq, sQ, sKeyTrack, sSnap, sScale, sKey, sRadL, sRadR, sB1Src, sB1Amt, sB2Src, sB2Amt,
        sPing, sPingLevel, sPingLength, sOutLeft, sOutRight, sOutMode, sMix, sOutLevel, sLimit, sQuality,
        sLfo1Rate, sLfo1Shape, sLfo1Sync, sLfo2Rate, sLfo2Shape, sLfo2Sync, sEnvA, sEnvD, sFollow,
        sMod0Src, sMod0Depth, sMod1Src, sMod1Depth, sMod2Src, sMod2Depth, sMod3Src, sMod3Depth, sMod4Src, sMod4Depth,
        kSlots
    };
    static_assert (kSlots == MqParams::kNumControls, "every control has a slot");
}

ModuquadAudioProcessor::ModuquadAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",     juce::AudioChannelSet::stereo(), true)
                          .withInput  ("Sidechain", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output",    juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Parameters", MqParams::createLayout())
{
    int i = 0;
    for (auto* base : getParameters())
        if (auto* prm = dynamic_cast<juce::RangedAudioParameter*> (base))
            if (i < MqParams::kNumControls) p[i++] = apvts.getRawParameterValue (prm->paramID);
    jassert (i == MqParams::kNumControls);
    // So the panel shows the right frequencies even before Logic starts the audio (Logic prepares it again anyway).
    engine.setParams (readParams());
    engine.prepare (48000.0, 512);
}

mq::Params ModuquadAudioProcessor::readParams() const
{
    auto v = [this] (int s) { return p[s]->load (std::memory_order_relaxed); };
    auto n = [this] (int s) { return juce::roundToInt (p[s]->load (std::memory_order_relaxed)); };
    auto b = [this] (int s) { return p[s]->load (std::memory_order_relaxed) > 0.5f; };
    mq::Params P;
    P.inputMode = n (sInputMode); P.level = v (sLevel); P.freq = v (sFreq); P.q = v (sQ); P.keyTrack = b (sKeyTrack);
    P.snap = n (sSnap); P.scale = n (sScale); P.key = n (sKey); P.radiateL = v (sRadL); P.radiateR = v (sRadR);
    P.bangSource[0] = n (sB1Src); P.bangAmount[0] = v (sB1Amt); P.bangSource[1] = n (sB2Src); P.bangAmount[1] = v (sB2Amt);
    P.ping = b (sPing); P.pingLevel = v (sPingLevel); P.pingLength = v (sPingLength);
    P.outLeft = n (sOutLeft); P.outRight = n (sOutRight); P.outMode = n (sOutMode); P.mix = v (sMix); P.outDb = v (sOutLevel);
    P.limit = b (sLimit); P.quality = n (sQuality);
    P.lfoRate[0] = v (sLfo1Rate); P.lfoShape[0] = n (sLfo1Shape); P.lfoSync[0] = b (sLfo1Sync);
    P.lfoRate[1] = v (sLfo2Rate); P.lfoShape[1] = n (sLfo2Shape); P.lfoSync[1] = b (sLfo2Sync);
    P.envAttack = v (sEnvA); P.envDecay = v (sEnvD); P.followSpeed = v (sFollow);
    for (int t = 0; t < mq::kNumModTargets; ++t)
    {
        P.modSource[t] = n (sMod0Src + 2 * t);
        P.modDepth[t] = v (sMod0Depth + 2 * t);
    }
    return P;
}

void ModuquadAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.setParams (readParams());
    engine.prepare (sampleRate, samplesPerBlock);
    setLatencySamples (engine.latencySamples());
    const size_t n = (size_t) juce::jmax (samplesPerBlock, 16384);
    for (auto* v : { &inL, &inR, &scL, &scR, &outL, &outR }) v->assign (n, 0.0f);
}

bool ModuquadAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    auto okInput = [] (const juce::AudioChannelSet& s, bool mayBeOff)
    {
        return (mayBeOff && s.isDisabled()) || s == juce::AudioChannelSet::mono() || s == juce::AudioChannelSet::stereo();
    };
    // mono in -> stereo out is allowed: that is the QPAS's mono-to-stereo
    return layouts.inputBuses.size() == 2
        && okInput (layouts.getChannelSet (true, 0), false)
        && okInput (layouts.getChannelSet (true, 1), true);
}

void ModuquadAudioProcessor::handleMidi (const juce::MidiMessage& m)
{
    if (m.isNoteOn())                                engine.noteOn (m.getNoteNumber(), m.getFloatVelocity());
    else if (m.isNoteOff())                          engine.noteOff (m.getNoteNumber());
    else if (m.isAllNotesOff() || m.isAllSoundOff()) engine.allNotesOff();
}

void ModuquadAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    engine.setParams (readParams());

    const int n = buffer.getNumSamples();
    auto out = getBusBuffer (buffer, false, 0);
    const int numOut = out.getNumChannels();
    if (numOut == 0 || n > (int) outL.size()) { midi.clear(); return; }

    // The inputs and the output share memory, so the inputs are copied out first.
    auto copyIn = [n] (const juce::AudioBuffer<float>& in, std::vector<float>& l, std::vector<float>& r, bool& stereo) -> bool
    {
        if (in.getNumChannels() == 0) return false;
        juce::FloatVectorOperations::copy (l.data(), in.getReadPointer (0), n);
        stereo = in.getNumChannels() > 1;
        if (stereo) juce::FloatVectorOperations::copy (r.data(), in.getReadPointer (1), n);
        return true;
    };
    bool inStereo = false, scStereo = false;
    const bool haveIn = copyIn (getBusBuffer (buffer, true, 0), inL, inR, inStereo);
    bool haveSc = false;
    if (auto* sc = getBus (true, 1); sc != nullptr && sc->isEnabled())
        haveSc = copyIn (getBusBuffer (buffer, true, 1), scL, scR, scStereo);

    // Render up to each MIDI event, then apply it, so pings land exactly where they are in the bar.
    int pos = 0;
    auto renderTo = [&] (int end)
    {
        if (end <= pos) return;
        engine.process (haveIn ? inL.data() + pos : nullptr, haveIn && inStereo ? inR.data() + pos : nullptr,
                        haveSc ? scL.data() + pos : nullptr, haveSc && scStereo ? scR.data() + pos : nullptr,
                        outL.data() + pos, outR.data() + pos, end - pos);
        pos = end;
    };
    for (const auto meta : midi)
    {
        renderTo (juce::jlimit (0, n, meta.samplePosition));
        handleMidi (meta.getMessage());
    }
    renderTo (n);

    if (numOut == 1)
        for (int i = 0; i < n; ++i) out.getWritePointer (0)[i] = 0.5f * (outL[(size_t) i] + outR[(size_t) i]);
    else
    {
        juce::FloatVectorOperations::copy (out.getWritePointer (0), outL.data(), n);
        juce::FloatVectorOperations::copy (out.getWritePointer (1), outR.data(), n);
        for (int c = 2; c < numOut; ++c) out.clear (c, 0, n);
    }
    midi.clear();
}

juce::AudioProcessorEditor* ModuquadAudioProcessor::createEditor()
{
    return new ModuquadAudioProcessorEditor (*this);
}

void ModuquadAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("zoom", zoom.load(), nullptr);
    state.setProperty ("preset", 0, nullptr);          // the Preset menu's entry (milestone 2; 0 = Init)
    if (auto xml = state.createXml())
    {
        xml->setAttribute ("pluginVersion", JucePlugin_VersionString);
        copyXmlToBinary (*xml, destData);
    }
}

void ModuquadAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            const auto tree = juce::ValueTree::fromXml (*xml);
            apvts.replaceState (tree);
            if (tree.hasProperty ("zoom")) setZoom ((int) tree["zoom"]);
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ModuquadAudioProcessor();
}
