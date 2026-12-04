// The MODUQUAD panel. Laid out at 840 x 650 units like the approved draft (2026-12-04, the gold "sections" look of
// Anamnesis 0.3.1) and scaled to the window by the Zoom menu (75% to 200%, proportions locked, saved with the project).
//
// Drawing is split in two so the panel stays light to draw (as in Anamnesis 0.3.1):
//   - the fixed artwork (frames, titles, labels, knob arcs, the flow lines, the core boxes) is a child component drawn
//     once into a stored picture (redrawn only when the window opens or the zoom changes);
//   - 30 times a second only the live areas are redrawn: the peaks strip, the value texts, the cores' frequencies and
//     lamps, the !!¡¡ and HIT lamps, the level lights, and (0.2.0) the modulation sources' lamps, the targets' meters and
//     the preset's name. Nothing is drawn while the window is closed.

#pragma once

#include "PluginProcessor.h"
#include "Controls.h"

class ModuquadPanel : public juce::Component, private juce::Timer
{
public:
    explicit ModuquadPanel (ModuquadAudioProcessor&);
    ~ModuquadPanel() override;

    void paintOverChildren (juce::Graphics&) override;

    std::function<void (int)> onZoomChosen;
    MqMenu& getZoomMenu() { return *zoomMenu; }
    // For the check program: the fixed artwork layer, the areas redrawn 30 times a second (panel units), the menus,
    // the knobs and their value texts' room.
    juce::Component& getBackdrop() { return backdrop; }
    static juce::Array<juce::Rectangle<int>> liveAreas();
    std::vector<MqMenu*> getMenus();
    struct KnobInfo { const char* id; float x, y, r; const char* label; bool bipolar; float room; };
    static const std::vector<KnobInfo>& knobInfo();
    void refresh() { timerCallback(); }

private:
    struct Backdrop : public juce::Component
    {
        explicit Backdrop (ModuquadPanel& p) : owner (p) {}
        void paint (juce::Graphics& g) override { owner.paintBackdrop (g); }
        ModuquadPanel& owner;
    };

    void timerCallback() override;
    MqKnob& knob (const KnobInfo&);
    MqSegments& segs (const char* id, juce::StringArray labels, juce::Rectangle<int> r, MqSegments::Kind kind);
    MqMenu& menuFor (const char* id, const juce::String& prefix, juce::StringArray shortNames, juce::Rectangle<int> r, bool compact = false);
    void paintBackdrop (juce::Graphics&);
    void paintStrip (juce::Graphics&);
    void dim (juce::Component*, bool dimmed);

    ModuquadAudioProcessor& proc;
    MqLookAndFeel lnf;
    Backdrop backdrop { *this };
    std::vector<std::unique_ptr<MqKnob>> knobs;
    std::vector<std::unique_ptr<MqSegments>> segments;
    std::vector<std::unique_ptr<MqMenu>> menus;
    MqMenu* zoomMenu = nullptr;
    MqMenu* presetMenu = nullptr;

    // the live state shown (updated 30 times a second)
    mq::Params shown;
    bool sourceUsed[mq::kNumModSources] = {};
    float meterIn[2] = {}, meterOut[2] = {};
    int lastPings = 0, hitFrames = 0;
};

class ModuquadAudioProcessorEditor : public juce::AudioProcessorEditor
{
public:
    explicit ModuquadAudioProcessorEditor (ModuquadAudioProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    ModuquadPanel& getPanel() { return panel; }
    void applyZoom (int zoomIndex);

private:
    ModuquadAudioProcessor& proc;
    ModuquadPanel panel;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ModuquadAudioProcessorEditor)
};
