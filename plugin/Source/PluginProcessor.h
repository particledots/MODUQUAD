// The plugin wrapper. It talks to Logic, reads the control values, the MIDI notes, the audio and the side chain, and
// passes them to the engine. It contains no sound-making code.
//
// One plugin, two ways to use it in Logic (as with PEDWAR): in an Audio FX slot as a plain filter, and in the instrument
// slot of a Software Instrument track as an AU MIDI-controlled effect, with the audio chosen in its Side Chain menu.

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <moduquad/Engine.h>
#include "Parameters.h"

class ModuquadAudioProcessor : public juce::AudioProcessor
{
public:
    ModuquadAudioProcessor();

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 12.0; }     // full Q rings for seconds

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Init"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getValueTreeState() { return apvts; }
    mq::Params readParams() const;                                     // what the engine is given
    const mq::Engine& getEngine() const { return engine; }

    // The panel's zoom (saved with the project). Index into kZooms.
    static constexpr int kNumZooms = 5;
    static constexpr float kZooms[kNumZooms] = { 0.75f, 1.0f, 1.25f, 1.5f, 2.0f };
    static constexpr int kDefaultZoom = 1;
    int getZoom() const { return zoom.load(); }
    void setZoom (int z) { zoom = juce::jlimit (0, kNumZooms - 1, z); }

private:
    void handleMidi (const juce::MidiMessage&);

    juce::AudioProcessorValueTreeState apvts;
    mq::Engine engine;
    std::atomic<int> zoom { kDefaultZoom };
    std::vector<float> inL, inR, scL, scR, outL, outR;

    // Fast access to the current control values (audio thread).
    std::atomic<float>* p[MqParams::kNumControls] {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ModuquadAudioProcessor)
};
