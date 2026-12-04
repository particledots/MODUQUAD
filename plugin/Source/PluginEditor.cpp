#include "PluginEditor.h"
#include <complex>

using namespace MqStyle;
using Kind = MqSegments::Kind;

namespace
{
    juce::String u8 (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }
    const juce::String& bangs() { static const juce::String s = u8 ("!!\xc2\xa1\xc2\xa1"); return s; }

    const juce::Font& capsFont()  { static const juce::Font f = font (11.0f, false, 2.0f); return f; }
    const juce::Font& smallCaps() { static const juce::Font f = font (9.5f, false, 1.3f); return f; }
    const juce::Font& rowFont()   { static const juce::Font f = font (9.5f, true, 1.4f); return f; }

    // ---- layout (panel units, from the approved draft)
    constexpr float kStripX0 = 34.0f, kStripX1 = 806.0f, kStripY0 = 64.0f, kStripY1 = 124.0f;
    constexpr float kDbTop = 18.0f, kDbBottom = -24.0f;
    constexpr float kBoxX[4] = { 252.0f, 342.0f, 440.0f, 530.0f };     // core boxes' centres: L1 L2 R1 R2
    constexpr float kBoxTop = 398.0f, kBoxBottom = 434.0f, kBoxHalfW = 32.0f;
    constexpr float kRadLane = 356.0f, kBang1Lane = 369.0f, kBang2Lane = 382.0f;
    constexpr float kLaneL = 462.0f, kLaneR = 484.0f;
    constexpr float kRowBottom = 326.0f, kCoresTop = 338.0f, kOutputsX = 616.0f;
    constexpr float kRadLX = 326.0f, kRadRX = 406.0f, kBang1X = 505.0f, kBang2X = 600.0f, kLevelY = 424.0f;
    constexpr float kCols[4] = { 676.0f, 712.0f, 748.0f, 784.0f };     // the Outputs grid: LP BP HP SP
    constexpr float kMeterInX = 30.0f, kMeterOutX = 806.0f;

    float stripX (float hz) { return kStripX0 + (kStripX1 - kStripX0) * std::log10 (hz / 20.0f) / 3.0f; }
    float stripY (float db) { return kStripY1 - (juce::jlimit (kDbBottom, kDbTop, db) - kDbBottom) / (kDbTop - kDbBottom) * (kStripY1 - kStripY0); }

    void stroke (juce::Graphics& g, const juce::Path& p, float w = 0.9f)
    {
        g.setColour (gold());
        g.strokePath (p, juce::PathStrokeType (w, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));
    }
    void node (juce::Graphics& g, float x, float y)
    {
        g.setColour (panel());
        g.fillEllipse (x - 2.4f, y - 2.4f, 4.8f, 4.8f);
        g.setColour (gold());
        g.drawEllipse (x - 2.4f, y - 2.4f, 4.8f, 4.8f, 0.9f);
    }
    // A straight line that hops over the lines crossing it (each hop a small arch).
    juce::Path hLine (float y, float x0, float x1, std::initializer_list<float> hops)
    {
        std::vector<float> h;
        for (float x : hops) if (x > std::min (x0, x1) + 6.0f && x < std::max (x0, x1) - 6.0f) h.push_back (x);
        const float dir = x1 > x0 ? 1.0f : -1.0f;
        std::sort (h.begin(), h.end(), [dir] (float a, float b) { return dir > 0 ? a < b : a > b; });
        juce::Path p;
        p.startNewSubPath (x0, y);
        for (float x : h)
        {
            p.lineTo (x - 5.0f * dir, y);
            p.quadraticTo (x, y - 9.0f, x + 5.0f * dir, y);
        }
        p.lineTo (x1, y);
        return p;
    }
    juce::Path vLine (float x, float y0, float y1, std::initializer_list<float> hops)
    {
        std::vector<float> h;
        for (float y : hops) if (y > std::min (y0, y1) + 6.0f && y < std::max (y0, y1) - 6.0f) h.push_back (y);
        std::sort (h.begin(), h.end());
        juce::Path p;
        p.startNewSubPath (x, y0);
        for (float y : h)
        {
            p.lineTo (x, y - 5.0f);
            p.quadraticTo (x + 9.0f, y, x, y + 5.0f);
        }
        p.lineTo (x, y1);
        return p;
    }

    // The response of one core (the shape a quiet signal sees), from its frequency and Q.
    std::complex<double> coreResponse (int type, double f, double fc, double q)
    {
        const std::complex<double> s (0.0, f / fc);
        const double k = 1.0 / q;
        const auto den = s * s + k * s + 1.0;
        switch (type)
        {
            case mq::TypeLP: return 1.0 / den;
            case mq::TypeBP: return s / den;
            case mq::TypeHP: return s * s / den;
            default:         return (s * s + (k - mq::Engine::kK0) * s + 1.0) / den;   // Smile Pass
        }
    }

    const char* kTypeNames[4] = { "LP", "BP", "HP", "SP" };
    const char* kCoreNames[4] = { "L1", "L2", "R1", "R2" };
}

// ================================================================================================ the controls

const std::vector<ModuquadPanel::KnobInfo>& ModuquadPanel::knobInfo()
{
    using namespace MqParams;
    static const std::vector<KnobInfo> k = {
        { freq,        80.0f, 224.0f, 31.0f, "FREQUENCY", false, false, 110.0f },
        { q,          204.0f, 224.0f, 31.0f, "Q",         false, false, 110.0f },
        { radiateL,   kRadLX, 224.0f, 31.0f, "RADIATE L", false, false, 76.0f },
        { radiateR,   kRadRX, 224.0f, 31.0f, "RADIATE R", false, false, 76.0f },
        { bang1Amount, kBang1X, 224.0f, 31.0f, "!!\xc2\xa1\xc2\xa1 1", false, false, 86.0f },
        { bang2Amount, kBang2X, 224.0f, 31.0f, "!!\xc2\xa1\xc2\xa1 2", false, false, 86.0f },
        { pingLevel,  708.0f, 262.0f, 18.0f, "LEVEL",  false, false, 70.0f },
        { pingLength, 784.0f, 262.0f, 18.0f, "LENGTH", false, false, 70.0f },
        { level,      104.0f, kLevelY, 31.0f, "LEVEL", false, false, 100.0f },
        { mix,        650.0f, 378.0f, 16.0f, "MIX", false, false, 56.0f },
        { outLevel,   710.0f, 378.0f, 16.0f, "OUT", false, false, 56.0f },
        // milestone 2 (dimmed)
        { lfo1Rate,    48.0f, 584.0f, 14.0f, "RATE", false, true, 0.0f },
        { lfo2Rate,   166.0f, 584.0f, 14.0f, "RATE", false, true, 0.0f },
        { envAttack,  280.0f, 584.0f, 14.0f, "ATTACK", false, true, 0.0f },
        { envDecay,   338.0f, 584.0f, 14.0f, "DECAY", false, true, 0.0f },
        { followSpeed, 392.0f, 584.0f, 14.0f, "SPEED", false, true, 0.0f },
        { levelModDepth, 470.0f, 580.0f, 13.0f, nullptr, true, true, 0.0f },
        { freqModDepth,  522.0f, 580.0f, 13.0f, nullptr, true, true, 0.0f },
        { radLModDepth,  574.0f, 580.0f, 13.0f, nullptr, true, true, 0.0f },
        { radRModDepth,  626.0f, 580.0f, 13.0f, nullptr, true, true, 0.0f },
        { qModDepth,     678.0f, 580.0f, 13.0f, nullptr, true, true, 0.0f },
    };
    return k;
}

ModuquadPanel::ModuquadPanel (ModuquadAudioProcessor& p) : proc (p)
{
    setLookAndFeel (&lnf);
    using namespace MqParams;

    backdrop.setBounds (0, 0, panelW, panelH);
    backdrop.setInterceptsMouseClicks (false, false);
    backdrop.setBufferedToImage (true);
    addAndMakeVisible (backdrop);

    // Header: Quality and Zoom
    menuFor (quality, "QUALITY", { "2x", "4x", "8x" }, { 628, 15, 100, 20 });
    {
        juce::StringArray zooms;
        for (float z : ModuquadAudioProcessor::kZooms) zooms.add (juce::String (juce::roundToInt (z * 100.0f)) + "%");
        menus.push_back (std::make_unique<MqMenu> ("ZOOM", zooms));
        zoomMenu = menus.back().get();
        for (int i = 0; i < zooms.size(); ++i) zoomMenu->addItem ("Zoom " + zooms[i], i + 1);
        zoomMenu->setSelectedId (proc.getZoom() + 1, juce::dontSendNotification);
        zoomMenu->setBounds (734, 15, 92, 20);
        zoomMenu->setComponentID ("zoom");
        zoomMenu->onChange = [this]
        {
            const int z = zoomMenu->getSelectedId() - 1;
            if (z >= 0 && onZoomChosen) onZoomChosen (z);
        };
        addAndMakeVisible (*zoomMenu);
    }

    for (const auto& k : knobInfo()) knob (k);

    // Frequency · Q: Pitch Snap, Scale, Key
    menuFor (pitchSnap, "SNAP", { "OFF", "SEMI", "STEP" }, { 22, 296, 82, 20 });
    menuFor (pitchScale, "", { "SCALE OFF", "MAJOR", "DORIAN", "PHRYGIAN", "LYDIAN", "MIXOLYD", "MINOR", "LOCRIAN",
                              "HARM MIN", "MEL MIN", "HARM MAJ", "HUNG MIN", "PHRYG DOM", "DBL HARM", "NEAP MIN", "NEAP MAJ",
                              "ENIGMATIC", "MAJ PENTA", "MIN PENTA", "BLUES", "HIRAJOSHI", "IN SEN", "KUMOI", "IWATO",
                              "WHOLE TONE", "OCT W-H", "OCT H-W", "PROMETH", "CHROMATIC" }, { 108, 296, 92, 20 });
    menuFor (pitchKey, "KEY", { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, { 204, 296, 62, 20 });

    // !!¡¡ sources
    const juce::StringArray bangShort { "OFF", "NOTES", "INPUT", "SIDECHAIN", "LFO 1 M2", "LFO 2 M2", "ENV M2", "FOLLOW M2" };
    menuFor (bang1Source, "", bangShort, { 464, 298, 88, 20 });
    menuFor (bang2Source, "", bangShort, { 556, 298, 88, 20 });

    // Ping · Notes
    segs (ping, { "NOTES PING" }, { 668, 184, (int) MqSegments::naturalWidth ("NOTES PING") + 2, 20 }, Kind::Option);
    segs (keyTrack, { "KEY TRACK" }, { 668, 206, (int) MqSegments::naturalWidth ("KEY TRACK") + 2, 20 }, Kind::Option);

    // Input · Level
    segs (inputMode, { "STEREO", "MONO" }, { 34, 354, 120, 22 }, Kind::Pill);

    // Outputs
    segs (limit, { "LIMIT" }, { 740, 364, (int) MqSegments::naturalWidth ("LIMIT") + 2, 20 }, Kind::Option);
    segs (outMode, { "MONO" }, { 740, 386, (int) MqSegments::naturalWidth ("MONO") + 2, 20 }, Kind::Option);
    segs (outLeft, { "LP", "BP", "HP", "SP" }, { 658, (int) kLaneL - 10, 144, 20 }, Kind::Lamps);
    segs (outRight, { "LP", "BP", "HP", "SP" }, { 658, (int) kLaneR - 10, 144, 20 }, Kind::Lamps);

    // Modulation (milestone 2): there, dimmed, not yet working
    const juce::StringArray shapes { "SINE", "TRI", "SAW UP", "SAW DN", "SQUARE", "RND STEP", "RND SMTH" };
    dim (&menuFor (lfo1Shape, "", shapes, { 70, 566, 66, 18 }, true), true);
    dim (&menuFor (lfo2Shape, "", shapes, { 188, 566, 66, 18 }, true), true);
    dim (&segs (lfo1Sync, { "SYNC" }, { 70, 588, 56, 18 }, Kind::Option), true);
    dim (&segs (lfo2Sync, { "SYNC" }, { 188, 588, 56, 18 }, Kind::Option), true);
    const juce::StringArray modShort { "OFF", "LFO1", "LFO2", "ENV", "FOLW", "SINE", "FDBK", "SIDE" };
    juce::StringArray modShortR (modShort);
    modShortR.insert (0, "= L");
    for (int t = 0; t < 5; ++t)
        dim (&menuFor (modSourceIds[t], "", t == 3 ? modShortR : modShort, { 446 + t * 52, 603, 48, 16 }, true), true);
    for (auto& k : knobs) for (const auto& info : knobInfo()) if (info.m2 && k->getComponentID() == info.id) dim (k.get(), true);

    // Presets (milestone 2)
    menus.push_back (std::make_unique<MqMenu> ("", juce::StringArray { "INIT" }));
    presetMenu = menus.back().get();
    presetMenu->addItem ("Init", 1);
    presetMenu->setSelectedId (1, juce::dontSendNotification);
    presetMenu->setBounds (726, 566, 86, 20);
    presetMenu->setComponentID ("preset");
    addAndMakeVisible (*presetMenu);
    dim (presetMenu, true);

    timerCallback();
    startTimerHz (30);
}

ModuquadPanel::~ModuquadPanel()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void ModuquadPanel::dim (juce::Component* c, bool dimmed)
{
    if (c == nullptr || c->isEnabled() == ! dimmed) return;
    c->setEnabled (! dimmed);                 // drawn dimmed by the control itself (see Controls.h)
}

MqKnob& ModuquadPanel::knob (const KnobInfo& k)
{
    knobs.push_back (std::make_unique<MqKnob> (proc.getValueTreeState(), k.id));
    auto& s = *knobs.back();
    const int d = juce::roundToInt (k.r * 2.0f);
    s.setBounds (juce::roundToInt (k.x - k.r), juce::roundToInt (k.y - k.r), d, d);
    s.setComponentID (k.id);
    addAndMakeVisible (s);
    return s;
}

MqSegments& ModuquadPanel::segs (const char* id, juce::StringArray labels, juce::Rectangle<int> r, Kind kind)
{
    auto* prm = dynamic_cast<juce::RangedAudioParameter*> (proc.getValueTreeState().getParameter (id));
    jassert (prm != nullptr);
    segments.push_back (std::make_unique<MqSegments> (*prm, std::move (labels), kind));
    auto& s = *segments.back();
    s.setBounds (r);
    s.setComponentID (id);
    addAndMakeVisible (s);
    return s;
}

MqMenu& ModuquadPanel::menuFor (const char* id, const juce::String& prefix, juce::StringArray shortNames, juce::Rectangle<int> r,
                                bool compact)
{
    menus.push_back (std::make_unique<MqMenu> (prefix, std::move (shortNames), compact));
    auto& m = *menus.back();
    m.bind (proc.getValueTreeState(), id);
    m.setBounds (r);
    addAndMakeVisible (m);
    return m;
}

std::vector<MqMenu*> ModuquadPanel::getMenus()
{
    std::vector<MqMenu*> v;
    for (auto& m : menus) v.push_back (m.get());
    return v;
}

juce::Array<juce::Rectangle<int>> ModuquadPanel::liveAreas()
{
    juce::Array<juce::Rectangle<int>> a;
    a.add ({ 15, 53, 810, 94 });            // the peaks strip
    a.add ({ 16, 282, 640, 13 });           // the big knobs' values (row 1)
    a.add ({ 662, 182, 162, 20 });          // the HIT lamp
    a.add ({ 662, 298, 162, 16 });          // the Ping knobs' values
    a.add ({ 16, 481, 156, 15 });           // Level's value
    a.add ({ 24, 392, 26, 84 });            // the input level lights
    a.add ({ 188, 398, 414, 38 });          // the cores' frequencies and lamps
    a.add ({ 520, 188, 120, 20 });          // the !!¡¡ lamps
    a.add ({ 620, 404, 120, 26 });          // Mix and Out values
    a.add ({ 800, 352, 24, 64 });           // the output level lights
    return a;
}

void ModuquadPanel::timerCallback()
{
    shown = proc.readParams();
    const auto& eng = proc.getEngine();
    for (int s = 0; s < 2; ++s)
    {
        meterIn[s] = std::max (eng.inPeak (s), meterIn[s] * 0.85f);
        meterOut[s] = std::max (eng.outPeak (s), meterOut[s] * 0.85f);
    }
    const int pc = eng.pingCount();
    if (pc != lastPings) { lastPings = pc; hitFrames = 5; }
    else if (hitFrames > 0) --hitFrames;

    // Controls that do nothing at the moment are dimmed.
    auto byId = [this] (const char* id) -> juce::Component*
    {
        for (auto* c : getChildren()) if (c->getComponentID() == id) return c;
        return nullptr;
    };
    using namespace MqParams;
    const bool bangLive[2] = { shown.bangSource[0] >= mq::BangNotes && shown.bangSource[0] <= mq::BangSide,
                               shown.bangSource[1] >= mq::BangNotes && shown.bangSource[1] <= mq::BangSide };
    dim (byId (bang1Amount), ! bangLive[0]);
    dim (byId (bang2Amount), ! bangLive[1]);
    dim (byId (pingLevel), ! shown.ping);
    dim (byId (pingLength), ! shown.ping);
    dim (byId (pitchKey), shown.scale == 0);
    dim (byId (outMode), shown.outLeft == mq::TypeSP);
    dim (byId (outRight), shown.outMode == mq::OutMono && shown.outLeft != mq::TypeSP);

    for (const auto& r : liveAreas()) repaint (r);
}

// ------------------------------------------------------------------------------------------------ fixed artwork

void ModuquadPanel::paintBackdrop (juce::Graphics& g)
{
    g.setColour (panel());
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 12.0f);

    // Header
    textIn (g, "MODUQUAD", titleFont(), 420.0f, titleBaseline, goldText(), juce::Justification::centred);
    g.setColour (gold());
    g.fillRect (226.0f, 24.6f, ornamentLeftEnd - 226.0f, 0.8f);
    g.fillRect (ornamentRightStart, 24.6f, 614.0f - ornamentRightStart, 0.8f);
    g.fillEllipse (224.2f, 23.2f, 3.6f, 3.6f);
    g.fillEllipse (612.2f, 23.2f, 3.6f, 3.6f);
    textAt (g, "PARTICLEDOTS", 22.0f, 29.0f, muted(), 11.0f, juce::Justification::centredLeft, false, 2.5f);

    // Section frames, each with its title set into the top line
    struct Frame { float x, y, w, h; juce::String title; bool centred; bool m2; };
    const Frame frames[] = {
        { 14.5f, 52.5f, 811, 96, u8 ("PEAKS  \xc2\xb7  LIVE"), true, false },
        { 14.5f, 164.5f, 260, 162, u8 ("FREQUENCY  \xc2\xb7  Q"), false, false },
        { 286.5f, 164.5f, 160, 162, "RADIATE", false, false },
        { 458.5f, 164.5f, 190, 162, bangs(), false, false },
        { 660.5f, 164.5f, 166, 162, u8 ("PING  \xc2\xb7  NOTES"), false, false },
        { 14.5f, 338.5f, 160, 172, u8 ("INPUT  \xc2\xb7  LEVEL"), false, false },
        { 186.5f, 338.5f, 418, 172, "CORES", false, false },
        { 616.5f, 338.5f, 210, 172, "OUTPUTS", false, false },
        { 14.5f, 528.5f, 686, 106, u8 ("MODULATION  \xc2\xb7  ARRIVES IN MILESTONE 2"), false, true },
        { 712.5f, 528.5f, 114, 106, "PRESETS", false, true } };
    for (const auto& f : frames)
    {
        const float a = f.m2 ? dimAlpha : 1.0f;
        g.setColour (gold().withMultipliedAlpha (a));
        g.drawRoundedRectangle (f.x, f.y, f.w, f.h, 10.0f, 0.9f);
        const float tw = widthOf (f.title, capsFont());
        const float tx = f.centred ? f.x + f.w * 0.5f - tw * 0.5f : f.x + 18.0f;
        g.setColour (panel());
        g.fillRect (tx - 6.0f, f.y - 5.0f, tw + 12.0f, 10.0f);
        textIn (g, f.title, capsFont(), tx, f.y + 4.0f, goldText().withMultipliedAlpha (a), juce::Justification::centredLeft);
    }

    // The peaks strip: its box, the frequency grid and labels, the 0 dB line, the legend
    g.setColour (gold().withAlpha (0.6f));
    g.drawRoundedRectangle (kStripX0 - 3.5f, kStripY0 - 3.5f, kStripX1 - kStripX0 + 7.0f, kStripY1 - kStripY0 + 7.0f, 5.0f, 0.6f);
    struct Mark { float hz; const char* t; };
    const Mark marks[] = { { 20, "20" }, { 100, "100" }, { 1000, "1k" }, { 10000, "10k" }, { 20000, "20k" } };
    for (const auto& m : marks)
    {
        const float x = stripX (m.hz);
        g.setColour (faint().withAlpha (0.6f));
        g.fillRect (x - 0.25f, kStripY0, 0.5f, kStripY1 - kStripY0);
        textAt (g, m.t, juce::jlimit (kStripX0 + 8.0f, kStripX1 - 10.0f, x), 141.0f, muted(), 10.0f, juce::Justification::centred, false, 1.0f);
    }
    {
        juce::Path zero;
        zero.startNewSubPath (kStripX0, stripY (0.0f));
        zero.lineTo (kStripX1, stripY (0.0f));
        juce::Path d;
        const float dash[2] = { 1.0f, 3.0f };
        juce::PathStrokeType (0.5f).createDashedStroke (d, zero, dash, 2);
        g.setColour (faint());
        g.fillPath (d);
    }
    g.setColour (text());
    g.fillRect (700.0f, 73.5f, 16.0f, 1.1f);
    textAt (g, "LEFT", 720.0f, 77.0f, muted(), 9.5f, juce::Justification::centredLeft, false, 1.0f);
    for (float x = 752.0f; x < 768.0f; x += 7.0f) g.fillRect (x, 73.5f, 4.0f, 1.1f);
    textAt (g, "RIGHT", 772.0f, 77.0f, muted(), 9.5f, juce::Justification::centredLeft, false, 1.0f);

    // Knob arcs (7:30 round to 4:30) with a dot at each end (and the centre for the attenuverters), and their labels
    for (const auto& k : knobInfo())
    {
        const float a = k.m2 ? dimAlpha : 1.0f;
        juce::Path arc;
        arc.addCentredArc (k.x, k.y, k.r, k.r, 0.0f, juce::degreesToRadians (-135.0f), juce::degreesToRadians (135.0f), true);
        g.setColour (gold().withMultipliedAlpha (a));
        g.strokePath (arc, juce::PathStrokeType (0.9f));
        const float d = k.r * 0.70710678f;
        g.fillEllipse (k.x - d - 1.8f, k.y + d - 1.8f, 3.6f, 3.6f);
        g.fillEllipse (k.x + d - 1.8f, k.y + d - 1.8f, 3.6f, 3.6f);
        if (k.bipolar) g.fillEllipse (k.x - 1.5f, k.y - k.r - 1.5f, 3.0f, 3.0f);
        if (k.label == nullptr) continue;
        if (k.r > 20.0f) textIn (g, u8 (k.label), capsFont(), k.x, k.y + k.r + 21.0f, text(), juce::Justification::centred);
        else             textIn (g, k.label, smallCaps(), k.x, k.y + k.r + 15.0f, text().withMultipliedAlpha (a), juce::Justification::centred);
    }

    // Ping · Notes: the HIT lamp's label
    textAt (g, "HIT", 796.0f, 197.5f, muted(), 9.0f, juce::Justification::centredLeft, false, 0.6f);

    // Input · Level: the level lights' label
    textAt (g, "IN", 39.0f, 490.0f, muted(), 9.0f, juce::Justification::centred, false, 1.0f);

    // Outputs: the grid's column and row titles, the level lights' label
    for (int t = 0; t < 4; ++t) textIn (g, kTypeNames[t], rowFont(), kCols[t], 446.0f, goldText(), juce::Justification::centred);
    textIn (g, "L", font (10.0f, false, 1.6f), 640.0f, kLaneL + 3.5f, text(), juce::Justification::centred);
    textIn (g, "R", font (10.0f, false, 1.6f), 640.0f, kLaneR + 3.5f, text(), juce::Justification::centred);
    textAt (g, "OUT", 812.0f, 428.0f, muted(), 9.0f, juce::Justification::centred, false, 1.0f);

    // Cores: the flow lines (true connections only; a line crossing another hops over it), then the boxes
    {
        const float dropRad[4] = { kBoxX[0] - 14, kBoxX[1] - 14, kBoxX[2] - 14, kBoxX[3] - 14 };
        const float dropBang[4] = { kBoxX[0] + 14, kBoxX[1] + 14, kBoxX[2] + 14, kBoxX[3] + 14 };
        // Radiate L -> L1, L2;  Radiate R -> R1, R2
        stroke (g, vLine (kRadLX, kRowBottom, kRadLane, {}));
        stroke (g, hLine (kRadLane, dropRad[0], dropRad[1], {}));
        stroke (g, vLine (dropRad[0], kRadLane, kBoxTop, {}));
        stroke (g, vLine (dropRad[1], kRadLane, kBoxTop, { kBang1Lane }));
        stroke (g, vLine (kRadRX, kRowBottom, kRadLane, {}));
        stroke (g, hLine (kRadLane, kRadRX, dropRad[3], {}));
        stroke (g, vLine (dropRad[2], kRadLane, kBoxTop, {}));
        stroke (g, vLine (dropRad[3], kRadLane, kBoxTop, {}));
        // !!¡¡ 1 -> L1, R1 (the lower peaks);  !!¡¡ 2 -> L2, R2 (the upper peaks)
        stroke (g, vLine (kBang1X, kRowBottom, kBang1Lane, { kRadLane }));
        stroke (g, hLine (kBang1Lane, kBang1X, dropBang[0], { dropRad[1], dropRad[2] }));
        stroke (g, vLine (dropBang[0], kBang1Lane, kBoxTop, {}));
        stroke (g, vLine (dropBang[2], kBang1Lane, kBoxTop, { kBang2Lane }));
        stroke (g, vLine (kBang2X, kRowBottom, kBang2Lane, {}));
        stroke (g, hLine (kBang2Lane, kBang2X, dropBang[1], { dropRad[2], dropRad[3] }));
        stroke (g, vLine (dropBang[1], kBang2Lane, kBoxTop, {}));
        stroke (g, vLine (dropBang[3], kBang2Lane, kBoxTop, {}));
        for (float x : { kRadLX, kRadRX, kBang1X, kBang2X }) node (g, x, kRowBottom);
        // L1, L2 -> the left output; R1, R2 -> the right output (the right pair's lines hop over the left lane)
        stroke (g, vLine (kBoxX[0], kBoxBottom, kLaneL, {}));
        stroke (g, vLine (kBoxX[1], kBoxBottom, kLaneL, {}));
        stroke (g, hLine (kLaneL, kBoxX[0], kOutputsX, { kBoxX[2], kBoxX[3] }));
        stroke (g, vLine (kBoxX[2], kBoxBottom, kLaneR, {}));
        stroke (g, vLine (kBoxX[3], kBoxBottom, kLaneR, {}));
        stroke (g, hLine (kLaneR, kBoxX[2], kOutputsX, {}));
        node (g, kOutputsX, kLaneL);
        node (g, kOutputsX, kLaneR);
        // the input, through Level, into the cores
        stroke (g, hLine (kLevelY, 104.0f + 31.0f, 186.5f, {}));
        node (g, 186.5f, kLevelY);
        // the boxes
        for (int c = 0; c < 4; ++c)
        {
            const juce::Rectangle<float> r (kBoxX[c] - kBoxHalfW, kBoxTop, kBoxHalfW * 2.0f, kBoxBottom - kBoxTop);
            g.setColour (panel());
            g.fillRoundedRectangle (r, 6.0f);
            g.setColour (gold());
            g.drawRoundedRectangle (r, 6.0f, 0.8f);
            textIn (g, kCoreNames[c], font (11.5f, true, 1.0f), kBoxX[c] - 22.0f, kBoxTop + 16.0f, text(), juce::Justification::centredLeft);
        }
        textAt (g, "ALL FOUR SHARE ONE FREQUENCY AND ONE Q", 395.0f, 500.0f, muted(), 8.5f, juce::Justification::centred, false, 1.0f);
    }

    // Modulation (milestone 2, dimmed): group titles, the divider, the target titles
    {
        const auto c = goldText().withMultipliedAlpha (dimAlpha);
        textIn (g, "LFO 1", rowFont(), 30.0f, 552.0f, c, juce::Justification::centredLeft);
        textIn (g, "LFO 2", rowFont(), 148.0f, 552.0f, c, juce::Justification::centredLeft);
        textIn (g, "ENVELOPE", rowFont(), 266.0f, 552.0f, c, juce::Justification::centredLeft);
        textIn (g, "FOLLOWER", rowFont(), 366.0f, 552.0f, c, juce::Justification::centredLeft);
        g.setColour (gold().withMultipliedAlpha (dimAlpha * 0.7f));
        g.fillRect (432.0f, 548.0f, 0.6f, 72.0f);
        const char* targets[5] = { "LEVEL", "FREQ", "RAD L", "RAD R", "Q" };
        for (int t = 0; t < 5; ++t) textIn (g, targets[t], rowFont(), 470.0f + 52.0f * (float) t, 552.0f, c, juce::Justification::centred);
        textAt (g, "MILESTONE 2", 769.0f, 608.0f, muted().withMultipliedAlpha (dimAlpha), 9.0f, juce::Justification::centred, false, 1.0f);
    }
}

// ------------------------------------------------------------------------------------------------ live drawing

void ModuquadPanel::paintStrip (juce::Graphics& g)
{
    const auto& eng = proc.getEngine();
    const double q = juce::jlimit (0.1, 1000.0, (double) eng.qNow());
    double hz[4];
    for (int c = 0; c < 4; ++c) hz[c] = juce::jlimit (5.0, 30000.0, (double) eng.coreHz (c));
    const bool mono = shown.outMode == mq::OutMono && shown.outLeft != mq::TypeSP;

    auto curve = [&] (int side, bool dashed)
    {
        juce::Path p;
        const int n = 220;
        for (int i = 0; i < n; ++i)
        {
            const double f = 20.0 * std::pow (1000.0, (double) i / (n - 1));
            std::complex<double> h;
            if (mono)
            {
                for (int c = 0; c < 4; ++c) h += coreResponse (shown.outLeft, f, hz[c], q);
                h *= 0.25;
            }
            else
            {
                const int type = side == 0 ? shown.outLeft : shown.outRight;
                h = 0.5 * (coreResponse (type, f, hz[side * 2], q) + coreResponse (type, f, hz[side * 2 + 1], q));
            }
            const float y = stripY ((float) (20.0 * std::log10 (std::max (1.0e-9, std::abs (h)))));
            const float x = stripX ((float) f);
            if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        g.setColour (text().withAlpha (0.85f));
        if (! dashed) { g.strokePath (p, juce::PathStrokeType (1.1f)); return; }
        juce::Path d;
        const float dash[2] = { 4.0f, 3.0f };
        juce::PathStrokeType (1.1f).createDashedStroke (d, p, dash, 2);
        g.fillPath (d);
    };
    g.saveState();
    g.reduceClipRegion (juce::Rectangle<int> ((int) kStripX0, (int) kStripY0 - 2, (int) (kStripX1 - kStripX0), (int) (kStripY1 - kStripY0) + 4));
    curve (0, false);
    if (! mono) curve (1, true);
    g.restoreState();

    // What is shown: the two types (or Mono)
    const juce::String what = mono ? juce::String ("MONO  ") + kTypeNames[shown.outLeft]
                                   : juce::String (kTypeNames[shown.outLeft]) + u8 ("  \xc2\xb7  ") + kTypeNames[shown.outRight];
    textAt (g, what, kStripX0 + 4.0f, 77.0f, muted(), 9.5f, juce::Justification::centredLeft, false, 1.0f);

    // Frequency's marker, then the four peaks with their names (a name that would collide with another is moved
    // below its peak, or left out)
    std::vector<juce::Rectangle<float>> taken;
    taken.push_back ({ kStripX0, 68.0f, widthOf (what, font (9.5f, false, 1.0f)) + 8.0f, 12.0f });
    taken.push_back ({ 696.0f, 68.0f, 110.0f, 12.0f });                       // the legend
    const float fX = stripX (juce::jlimit (20.0f, 20000.0f, eng.frequencyNow()));
    g.setColour (gold());
    g.fillRect (fX - 0.5f, kStripY1 - 6.0f, 1.0f, 10.0f);
    const auto freqFont = font (8.5f, true, 1.2f);
    const float freqW = widthOf ("FREQ", freqFont);
    const juce::Rectangle<float> freqBox (juce::jlimit (kStripX0, kStripX1 - freqW, fX - freqW * 0.5f), kStripY1 - 16.0f, freqW, 9.0f);
    textIn (g, "FREQ", freqFont, freqBox.getX(), kStripY1 - 9.0f, goldText(), juce::Justification::centredLeft);
    taken.push_back (freqBox.expanded (2.0f));

    const auto nameFont = font (9.5f, false, 0.6f);
    for (int c = 0; c < 4; ++c)
    {
        const int side = c / 2;
        std::complex<double> h;
        if (mono)
        {
            for (int k = 0; k < 4; ++k) h += coreResponse (shown.outLeft, hz[c], hz[k], q);
            h *= 0.25;
        }
        else
        {
            const int type = side == 0 ? shown.outLeft : shown.outRight;
            h = 0.5 * (coreResponse (type, hz[c], hz[side * 2], q) + coreResponse (type, hz[c], hz[side * 2 + 1], q));
        }
        const float x = stripX ((float) juce::jlimit (20.0, 20000.0, hz[c]));
        const float y = stripY ((float) (20.0 * std::log10 (std::max (1.0e-9, std::abs (h)))));
        if (side == 0 || mono) { g.setColour (text()); g.fillEllipse (x - 2.6f, y - 2.6f, 5.2f, 5.2f); }
        else { g.setColour (panel()); g.fillEllipse (x - 2.6f, y - 2.6f, 5.2f, 5.2f); g.setColour (text()); g.drawEllipse (x - 2.6f, y - 2.6f, 5.2f, 5.2f, 1.0f); }
        const float w = widthOf (kCoreNames[c], nameFont);
        for (float ty : { y - 6.0f, y + 14.0f })
        {
            juce::Rectangle<float> box (juce::jlimit (kStripX0, kStripX1 - w, x - w * 0.5f), ty - 8.0f, w, 9.0f);
            if (box.getY() < kStripY0 - 6.0f || box.getBottom() > kStripY1 + 2.0f) continue;
            bool clash = false;
            for (const auto& t : taken) clash = clash || t.intersects (box.expanded (1.5f));
            if (clash) continue;
            textIn (g, kCoreNames[c], nameFont, box.getX(), ty, muted(), juce::Justification::centredLeft);
            taken.push_back (box);
            break;
        }
    }
}

void ModuquadPanel::paintOverChildren (juce::Graphics& g)
{
    paintStrip (g);
    const auto& eng = proc.getEngine();
    using namespace MqParams;

    // Values under the knobs
    auto value = [&] (float x, float y, const juce::String& t, bool dimmed, float size)
    {
        textAt (g, t, x, y, muted().withMultipliedAlpha (dimmed ? dimAlpha : 1.0f), size);
    };
    const bool bangLive[2] = { shown.bangSource[0] >= mq::BangNotes && shown.bangSource[0] <= mq::BangSide,
                               shown.bangSource[1] >= mq::BangNotes && shown.bangSource[1] <= mq::BangSide };
    value (80.0f, 292.0f, freqText (shown.freq), false, 10.5f);
    value (204.0f, 292.0f, qText (shown.q), false, 10.5f);
    value (kRadLX, 292.0f, percentText (shown.radiateL), false, 10.5f);
    value (kRadRX, 292.0f, percentText (shown.radiateR), false, 10.5f);
    value (kBang1X, 292.0f, percentText (shown.bangAmount[0]), ! bangLive[0], 10.5f);
    value (kBang2X, 292.0f, percentText (shown.bangAmount[1]), ! bangLive[1], 10.5f);
    value (708.0f, 308.0f, pingLevelText (shown.pingLevel), ! shown.ping, 9.5f);
    value (784.0f, 308.0f, pingLengthText (shown.pingLength), ! shown.ping, 9.5f);
    value (104.0f, 492.0f, levelText (shown.level), false, 10.5f);
    value (650.0f, 422.0f, percentText (shown.mix), false, 9.5f);
    value (710.0f, 422.0f, outLevelText (shown.outDb), false, 9.5f);

    // The cores: their frequencies now, and a lamp lit while their !!¡¡ envelope moves them
    for (int c = 0; c < 4; ++c)
    {
        char buf[32];
        const float hz = eng.coreHz (c);
        if (hz >= 1000.0f) std::snprintf (buf, sizeof (buf), "%.2fk", hz / 1000.0f);
        else std::snprintf (buf, sizeof (buf), "%.0f", hz);
        textAt (g, buf, kBoxX[c] - 22.0f, kBoxTop + 31.0f, muted(), 9.5f, juce::Justification::centredLeft, false, 0.4f);
        drawLamp (g, kBoxX[c] + 21.0f, kBoxTop + 10.0f, eng.coreActivity (c) > 0.05f, 2.6f);
    }
    // !!¡¡ lamps (lit while that input is moving), the HIT lamp (flashes on each ping)
    drawLamp (g, kBang1X + 31.0f, 198.0f, bangLive[0] && eng.bangActivity (0) > 0.05f, 2.8f);
    drawLamp (g, kBang2X + 31.0f, 198.0f, bangLive[1] && eng.bangActivity (1) > 0.05f, 2.8f);
    drawLamp (g, 788.0f, 194.0f, hitFrames > 0, 2.6f);

    // Level lights: input (left of Level) and output (right of Outputs). Each light is 3 dB.
    auto meter = [&] (float x, float bottom, int n, float step, float h, float level)
    {
        const float db = 20.0f * std::log10 (std::max (1.0e-6f, level));
        for (int s = 0; s < n; ++s)
        {
            const bool lit = db > -3.0f * (float) (n - s);
            g.setColour (lit ? text().withAlpha (0.75f) : faint().withAlpha (0.5f));
            g.fillRoundedRectangle (x, bottom - step * (float) s, 6.0f, h, 1.0f);
        }
    };
    meter (kMeterInX, 470.0f, 10, 8.0f, 5.5f, meterIn[0]);
    meter (kMeterInX + 10.0f, 470.0f, 10, 8.0f, 5.5f, meterIn[1]);
    meter (kMeterOutX - 4.0f, 406.0f, 7, 7.0f, 5.0f, meterOut[0]);
    meter (kMeterOutX + 6.0f, 406.0f, 7, 7.0f, 5.0f, meterOut[1]);
}

// ================================================================================================ editor

ModuquadAudioProcessorEditor::ModuquadAudioProcessorEditor (ModuquadAudioProcessor& p)
    : juce::AudioProcessorEditor (p), proc (p), panel (p)
{
    addAndMakeVisible (panel);
    panel.setBounds (0, 0, panelW, panelH);
    panel.onZoomChosen = [this] (int z) { applyZoom (z); };
    setResizable (false, false);
    applyZoom (proc.getZoom());
}

void ModuquadAudioProcessorEditor::applyZoom (int z)
{
    proc.setZoom (z);
    const float s = ModuquadAudioProcessor::kZooms[proc.getZoom()];
    setSize (juce::roundToInt ((float) panelW * s), juce::roundToInt ((float) panelH * s));
}

void ModuquadAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (window());
}

void ModuquadAudioProcessorEditor::resized()
{
    const float s = (float) getWidth() / (float) panelW;
    panel.setTransform (juce::AffineTransform::scale (s));
}
