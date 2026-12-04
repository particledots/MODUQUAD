// ModuquadCheck: runs the plugin layer without a host.
//
//   1. The list of controls is exactly the one fixed in 0.1.0 (same ids, order, ranges, defaults, menu lists), so saved
//      projects and automation keep working. Anything added later must be at the end, version 2.
//   2. Saved projects: this version's state comes back exactly (with the zoom); a project saved by every earlier version
//      (from the golden lists) loads with every control as saved; missing controls get their defaults.
//   3. First load: the defaults make a clearly filtered, stereo sound.
//   4. Hosting like Logic: mono, stereo and mono-to-stereo, every sample rate, odd block sizes, bypass, preparing again,
//      MIDI notes landing on their exact sample, the side chain as a MIDI-controlled effect gets it, the latency Logic is
//      told is the real one.
//   5. The panel: every zoom size; "MODUQUAD" fits between its ornaments (measured, and in the drawn pixels, at five
//      sizes); every text it draws fits and touches no other (also every knob value over its whole range and every
//      menu entry); no two controls overlap; every control is live at first load except those that do nothing at the
//      moment, which are dimmed (also the modulation's: a depth with its source Off, a source's knobs while nothing uses
//      it); the fixed artwork is a stored picture; the live update is much lighter than drawing the whole panel.
//   6. Heavy random automation of every control stays finite and bounded.
//   7. CPU of the whole plugin layer (information).
//   8. (0.2.0) The factory presets: Logic's list, each one sets the controls as the engine's table says, never Pitch
//      Snap, Scale, Key or Quality; the choice is saved with the project; the panel's menu follows Logic's.
//   9. (0.2.0) A synced LFO follows Logic's tempo and bar through the plugin.
//
// The build workflow runs it on every push and fails if any check fails. "--snapshot <folder>" writes pictures of the
// panel; "--write-golden" writes the 0.1.0 control list (once, for the first build).

#include "PluginEditor.h"
#include "PluginProcessor.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <random>
#include <vector>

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
using Proc = ModuquadAudioProcessor;

static std::vector<juce::RangedAudioParameter*> allParams (Proc& proc)
{
    std::vector<juce::RangedAudioParameter*> v;
    for (auto* base : proc.getParameters())
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (base))
            v.push_back (p);
    return v;
}
static float realValue (juce::RangedAudioParameter* p) { return p->convertFrom0to1 (p->getValue()); }
static void setReal (juce::RangedAudioParameter* p, float v) { p->setValueNotifyingHost (p->convertTo0to1 (v)); }
static juce::RangedAudioParameter* param (Proc& proc, const char* id)
{
    return dynamic_cast<juce::RangedAudioParameter*> (proc.getValueTreeState().getParameter (id));
}

// Runs the processor like Logic does: main input (mono or stereo), side chain (optional), stereo or mono output, MIDI.
struct Runner
{
    Proc proc;
    double rate;
    int inCh, outCh;
    bool side;
    std::vector<float> outL, outR;

    Runner (double sr, int inChannels = 2, int outChannels = 2, bool sideChain = false, int block = 512)
        : rate (sr), inCh (inChannels), outCh (outChannels), side (sideChain)
    {
        juce::AudioProcessor::BusesLayout layout;
        layout.inputBuses.add (inCh == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo());
        layout.inputBuses.add (side ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::disabled());
        layout.outputBuses.add (outCh == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo());
        const bool ok = proc.setBusesLayout (layout);
        CHECK (ok, "the layout %d in (side chain %d) -> %d out is accepted", inCh, (int) side, outCh);
        proc.setRateAndBufferSizeDetails (sr, block);
        proc.prepareToPlay (sr, block);
    }

    // in (i, l, r, sl, sr): the input and side chain at absolute sample i. notes: MIDI to add to a block (offset, message).
    void run (double seconds, const std::function<void (long, float&, float&, float&, float&)>& in, int block = 512,
              const std::function<void (long, juce::MidiBuffer&, int)>& midiFor = {}, bool bypassed = false,
              const std::function<void (long)>& before = {})
    {
        const long total = (long) (seconds * rate);
        const int chans = std::max (inCh + (side ? 2 : 0), outCh);
        juce::AudioBuffer<float> buf (chans, block);
        long done = 0;
        while (done < total)
        {
            const int n = (int) std::min<long> (block, total - done);
            if (before) before (done);
            buf.setSize (chans, n, false, false, true);
            buf.clear();
            const long start = (long) outL.size();
            for (int i = 0; i < n; ++i)
            {
                float l = 0, r = 0, sl = 0, sr = 0;
                if (in) in (start + i, l, r, sl, sr);
                buf.setSample (0, i, inCh == 1 ? 0.5f * (l + r) : l);
                if (inCh == 2) buf.setSample (1, i, r);
                if (side) { buf.setSample (inCh, i, sl); buf.setSample (inCh + 1, i, sr); }
            }
            juce::MidiBuffer midi;
            if (midiFor) midiFor (start, midi, n);
            if (bypassed) proc.processBlockBypassed (buf, midi);
            else proc.processBlock (buf, midi);
            for (int i = 0; i < n; ++i)
            {
                outL.push_back (buf.getSample (0, i));
                outR.push_back (buf.getSample (outCh == 1 ? 0 : 1, i));
            }
            done += n;
        }
    }
    bool finite (double limit, double& mx) const
    {
        mx = 0.0;
        for (size_t i = 0; i < outL.size(); ++i)
        {
            if (! std::isfinite (outL[i]) || ! std::isfinite (outR[i])) return false;
            mx = std::max (mx, (double) std::max (std::fabs (outL[i]), std::fabs (outR[i])));
        }
        return mx < limit;
    }
};

using In = std::function<void (long, float&, float&, float&, float&)>;
static In tone (double sr, double hz, float amp)
{
    return [=] (long i, float& l, float& r, float&, float&) { l = r = amp * (float) std::sin (2.0 * kPi * hz * (double) i / sr); };
}
static In noiseIn (unsigned seed, float amp)
{
    auto g = std::make_shared<std::mt19937> (seed);
    return [=] (long, float& l, float& r, float&, float&) { std::uniform_real_distribution<float> u (-amp, amp); l = u (*g); r = u (*g); };
}
static double rmsOf (const std::vector<float>& v, size_t a, size_t b)
{
    b = std::min (b, v.size());
    double s = 0.0;
    for (size_t i = a; i < b; ++i) s += (double) v[i] * v[i];
    return b > a ? std::sqrt (s / (double) (b - a)) : 0.0;
}
static double amplitudeAt (const std::vector<float>& v, size_t a, size_t b, double hz, double sr)
{
    b = std::min (b, v.size());
    double re = 0.0, im = 0.0, ws = 0.0;
    for (size_t i = a; i < b; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (2.0 * kPi * (double) (i - a) / (double) (b - a - 1));
        re += w * v[i] * std::cos (2.0 * kPi * hz * (double) i / sr);
        im += w * v[i] * std::sin (2.0 * kPi * hz * (double) i / sr);
        ws += w;
    }
    return 2.0 * std::sqrt (re * re + im * im) / ws;
}

// ------------------------------------------------------------------------------------------------ 1. the control list

// A value written the same on every computer (4 decimals; the last float digit and "-0" differ between compilers).
static juce::String tidy (float v)
{
    double r = std::round ((double) v * 10000.0) / 10000.0;
    if (r == 0.0) r = 0.0;
    return juce::String (r, 4);
}

static juce::StringArray dumpLayout (Proc& proc)
{
    juce::StringArray lines;
    int i = 0;
    for (auto* p : allParams (proc))
    {
        const auto& r = p->getNormalisableRange();
        juce::String line;
        line << i++ << " " << p->paramID << " v" << p->getVersionHint() << " | " << p->getName (100)
             << " | range " << juce::String (r.start, 4) << ".." << juce::String (r.end, 4) << " step " << juce::String (r.interval, 4)
             << " | default " << tidy (p->convertFrom0to1 (p->getDefaultValue()));
        if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (p)) line << " | choices " << c->choices.joinIntoString (";");
        if (dynamic_cast<juce::AudioParameterBool*> (p) != nullptr) line << " | switch";
        lines.add (line);
    }
    return lines;
}

static juce::Array<juce::File> goldenFiles (const juce::File& dir)
{
    auto files = dir.findChildFiles (juce::File::findFiles, false, "layout-*.txt");
    files.sort();
    return files;
}

static void testControlList (Proc& proc, const juce::File& goldenDir, bool writeGolden)
{
    const auto now = dumpLayout (proc);
    const juce::File first = goldenDir.getChildFile ("layout-0.1.0.txt");
    if (writeGolden)
    {
        first.replaceWithText (now.joinIntoString ("\n") + "\n");
        std::printf ("wrote %s (%d controls)\n", first.getFullPathName().toRawUTF8(), now.size());
        return;
    }
    CHECK (first.existsAsFile(), "the 0.1.0 control list is stored");
    CHECK (now.size() == MqParams::kNumControls, "%d controls", now.size());
    for (const auto& f : goldenFiles (goldenDir))
    {
        juce::StringArray old;
        old.addLines (f.loadFileAsString());
        old.removeEmptyStrings();
        CHECK (now.size() >= old.size(), "%s: control count %d is smaller than the shipped %d", f.getFileName().toRawUTF8(), now.size(), old.size());
        int same = 0;
        for (int i = 0; i < old.size() && i < now.size(); ++i)
        {
            if (old[i] == now[i]) ++same;
            else std::printf ("control %d differs from %s:\n   shipped: %s\n   now:     %s\n", i, f.getFileName().toRawUTF8(), old[i].toRawUTF8(), now[i].toRawUTF8());
        }
        CHECK (same == old.size(), "%s: %d of %d controls identical (ids, order, version, range, default, menus)", f.getFileName().toRawUTF8(), same, old.size());
        for (int i = old.size(); i < now.size(); ++i)
            CHECK (! now[i].contains (" v1 "), "control added after %s must be version 2 or later: %s", f.getFileName().toRawUTF8(), now[i].toRawUTF8());
        std::printf ("control list: %d controls, first %d identical to %s\n", now.size(), same, f.getFileName().toRawUTF8());
    }
    // the identifiers are plain (no hyphens, accents or spaces)
    for (auto* p : allParams (proc))
        CHECK (p->paramID.containsOnly ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"), "plain id: %s", p->paramID.toRawUTF8());
}

// ------------------------------------------------------------------------------------------------ 2. saved projects

static void compareAll (Proc& a, Proc& b, const char* what)
{
    auto pa = allParams (a), pb = allParams (b);
    CHECK (pa.size() == pb.size(), "%s: control count", what);
    int different = 0;
    for (size_t i = 0; i < pa.size() && i < pb.size(); ++i)
        if (std::fabs (realValue (pa[i]) - realValue (pb[i])) > 1.0e-5f)
        {
            ++different;
            std::printf ("  %s: %s is %g, expected %g\n", what, pb[i]->paramID.toRawUTF8(), realValue (pb[i]), realValue (pa[i]));
        }
    CHECK (different == 0, "%s: %d controls changed", what, different);
}

static void testSavedProjects (const juce::File& goldenDir)
{
    {
        Proc a;
        std::mt19937 g (31);
        for (auto* p : allParams (a)) p->setValueNotifyingHost (std::uniform_real_distribution<float> (0.0f, 1.0f) (g));
        a.setZoom (4);
        juce::MemoryBlock block;
        a.getStateInformation (block);
        Proc b;
        b.setStateInformation (block.getData(), (int) block.getSize());
        compareAll (a, b, "project saved by this version");
        CHECK (b.getZoom() == 4, "zoom saved with the project (%d)", b.getZoom());
        if (auto xml = juce::AudioProcessor::getXmlFromBinary (block.getData(), (int) block.getSize()))
            CHECK (xml->hasTagName ("Parameters") && xml->getNumChildElements() == MqParams::kNumControls, "state layout: %d entries", xml->getNumChildElements());
    }
    for (const auto& f : goldenFiles (goldenDir))
    {
        juce::StringArray old;
        old.addLines (f.loadFileAsString());
        old.removeEmptyStrings();
        const juce::String version = f.getFileNameWithoutExtension().fromFirstOccurrenceOf ("layout-", false, false);
        Proc source;
        std::mt19937 g ((unsigned) version.hashCode());
        juce::XmlElement xml ("Parameters");
        xml.setAttribute ("pluginVersion", version);
        auto ps = allParams (source);
        for (int i = 0; i < old.size() && i < (int) ps.size(); ++i)
        {
            setReal (ps[(size_t) i], ps[(size_t) i]->convertFrom0to1 (std::uniform_real_distribution<float> (0.0f, 1.0f) (g)));
            auto* e = xml.createNewChildElement ("PARAM");
            e->setAttribute ("id", ps[(size_t) i]->paramID);
            e->setAttribute ("value", (double) realValue (ps[(size_t) i]));
        }
        juce::MemoryBlock block;
        juce::AudioProcessor::copyXmlToBinary (xml, block);
        Proc loaded;
        loaded.setStateInformation (block.getData(), (int) block.getSize());
        const juce::String what = "project saved by " + version;
        compareAll (source, loaded, what.toRawUTF8());
        CHECK (loaded.getZoom() == Proc::kDefaultZoom, "%s: default zoom", what.toRawUTF8());
    }
    {
        juce::XmlElement xml ("Parameters");
        auto* e = xml.createNewChildElement ("PARAM"); e->setAttribute ("id", "level"); e->setAttribute ("value", 0.25);
        auto* u = xml.createNewChildElement ("PARAM"); u->setAttribute ("id", "somethingElse"); u->setAttribute ("value", 3.0);
        juce::MemoryBlock block;
        juce::AudioProcessor::copyXmlToBinary (xml, block);
        Proc loaded;
        loaded.setStateInformation (block.getData(), (int) block.getSize());
        CHECK (std::fabs (realValue (param (loaded, "level")) - 0.25f) < 1e-6f, "the saved control comes back");
        CHECK (std::fabs (realValue (param (loaded, "radiateR")) - mq::Params().radiateR) < 1e-6f && realValue (param (loaded, "limit")) > 0.5f,
               "missing controls get their defaults");
    }
}

// ------------------------------------------------------------------------------------------------ 3. first load

static void testDefaults()
{
    Runner r (48000.0);
    r.run (2.0, noiseIn (5, 0.3f));
    std::vector<float> in;
    auto src = noiseIn (5, 0.3f);
    for (long i = 0; i < (long) r.outL.size(); ++i) { float l, rr, a, b; src (i, l, rr, a, b); in.push_back (l); }
    const double lvl = 20.0 * std::log10 (rmsOf (r.outL, 4800, 96000) / rmsOf (in, 4800, 96000));
    const double hi = 20.0 * std::log10 (amplitudeAt (r.outL, 4800, 96000, 9000.0, 48000.0) / amplitudeAt (in, 4800, 96000, 9000.0, 48000.0));
    double diff = 0.0;
    for (size_t i = 4800; i < r.outL.size(); ++i) diff += std::fabs (r.outL[i] - r.outR[i]);
    CHECK (lvl > -20.0 && lvl < 3.0 && hi < -20.0, "first load: noise comes out clearly filtered (%.1f dB overall, 9 kHz %.1f dB)", lvl, hi);
    CHECK (diff / (double) r.outL.size() > 1e-3, "first load: a stereo result (left and right peaks differ)");
    std::printf ("first load: noise %.1f dB, 9 kHz %.1f dB\n", lvl, hi);
}

// ------------------------------------------------------------------------------------------------ 4. hosting like Logic

static void testHosting()
{
    struct L { int in, out; };
    for (const L l : { L { 1, 1 }, L { 1, 2 }, L { 2, 2 } })
        for (double sr : { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 })
        {
            Runner r (sr, l.in, l.out);
            std::mt19937 g ((unsigned) sr + (unsigned) (l.in * 3 + l.out));
            std::uniform_int_distribution<int> u (1, 4096);
            const long total = (long) (1.5 * sr);
            long done = 0;
            while (done < total)
            {
                const int n = (int) std::min<long> (u (g), total - done);
                r.run ((double) n / sr + 0.1 / sr, tone (sr, 330.0, 0.4f), n, [] (long start, juce::MidiBuffer& m, int len)
                {
                    if (start % 7 == 0) m.addEvent (juce::MidiMessage::noteOn (1, 48 + (int) (start % 24), (juce::uint8) 100), len / 2);
                });
                done += n;
            }
            double mx;
            CHECK (r.finite (4.0, mx), "%d in -> %d out at %.0f Hz, odd block sizes, notes: finite (max %.2f)", l.in, l.out, sr, mx);
            if (l.in == 1 && l.out == 2)
            {
                double d = 0.0;
                for (size_t i = r.outL.size() / 2; i < r.outL.size(); ++i) d += std::fabs (r.outL[i] - r.outR[i]);
                CHECK (d > 1.0, "mono in -> stereo out at %.0f Hz: a stereo result", sr);
            }
        }

    // Logic's bypass and preparing again
    {
        Runner r (48000.0);
        r.run (0.5, tone (48000.0, 200.0, 0.5f));
        r.run (0.5, tone (48000.0, 200.0, 0.5f), 512, {}, true);
        r.proc.prepareToPlay (96000.0, 256);
        r.rate = 96000.0;
        r.run (0.5, tone (96000.0, 200.0, 0.5f), 256);
        double mx;
        CHECK (r.finite (4.0, mx), "bypass and a new sample rate: finite (max %.2f)", mx);
    }

    // The latency Logic is told is the real one, at every Quality
    for (int q = 0; q < 3; ++q)
    {
        Runner r (48000.0);
        setReal (param (r.proc, MqParams::mix), 0.0f);
        setReal (param (r.proc, MqParams::quality), (float) q);
        r.proc.prepareToPlay (48000.0, 512);
        r.run (0.1, [] (long i, float& l, float& rr, float&, float&) { l = rr = i == 1000 ? 1.0f : 0.0f; });
        size_t at = 0;
        for (size_t i = 0; i < r.outL.size(); ++i) if (std::fabs (r.outL[i]) > std::fabs (r.outL[at])) at = i;
        CHECK ((int) at - 1000 == r.proc.getLatencySamples() && r.proc.getLatencySamples() > 0,
               "Quality %d: Logic is told %d samples of latency, the sound is %d late", q, r.proc.getLatencySamples(), (int) at - 1000);
    }

    // MIDI: a note pings on its exact sample (Ping on, Level 0, nothing else in)
    {
        Runner r (48000.0);
        setReal (param (r.proc, MqParams::level), 0.0f);
        setReal (param (r.proc, MqParams::q), 0.7f);
        setReal (param (r.proc, MqParams::bang1Source), 0.0f);
        setReal (param (r.proc, MqParams::bang2Source), 0.0f);
        r.run (0.05, {}, 512, [] (long start, juce::MidiBuffer& m, int) { if (start == 1024) m.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 127), 300); });
        size_t first = 0;
        for (size_t i = 0; i < r.outL.size(); ++i) if (std::fabs (r.outL[i]) > 1.0e-4f) { first = i; break; }
        const long expect = 1024 + 300 + r.proc.getLatencySamples();
        CHECK (std::labs ((long) first - expect) <= 3, "a note pings where it is in the block (sound starts at %zu, note at %ld)", first, expect);
    }

    // A MIDI-controlled effect in Logic: no track audio, the side chain's audio is filtered (after the 2 s hold)
    {
        Runner r (48000.0, 2, 2, true);
        r.run (3.0, [] (long i, float& l, float& rr, float& sl, float& sr)
        {
            l = rr = 0.0f;
            sl = sr = 0.3f * (float) std::sin (2.0 * kPi * 300.0 * (double) i / 48000.0);
        });
        CHECK (r.proc.getBus (true, 1)->isEnabled() && r.proc.getEngine().sidechainFeeding(), "the side chain bus is on and feeding the cores");
        CHECK (amplitudeAt (r.outL, 120000, 144000, 300.0, 48000.0) > 0.1, "side chain only: it is filtered (%.3f)", amplitudeAt (r.outL, 120000, 144000, 300.0, 48000.0));
    }
}

// ------------------------------------------------------------------------------------------------ 5. the panel

static juce::Component* findById (juce::Component& c, const juce::String& id)
{
    if (c.getComponentID() == id) return &c;
    for (auto* child : c.getChildren())
        if (auto* f = findById (*child, id)) return f;
    return nullptr;
}

// Draws the whole panel once with the text recorder on; checks every text fits the panel and touches no other.
static int checkTexts (Proc& proc, const char* state)
{
    std::vector<MqStyle::DrawnText> rec;
    MqStyle::textRecorder() = &rec;
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        auto* e = dynamic_cast<ModuquadAudioProcessorEditor*> (ed.get());
        e->getPanel().refresh();
        juce::Image img (juce::Image::ARGB, ed->getWidth(), ed->getHeight(), true);
        juce::Graphics g (img);
        ed->paintEntireComponent (g, true);
    }
    MqStyle::textRecorder() = nullptr;
    int bad = 0;
    for (size_t i = 0; i < rec.size(); ++i)
    {
        const auto& a = rec[i];
        if (a.box.getX() < 2.0f || a.box.getRight() > MqStyle::panelW - 2.0f || a.box.getY() < 2.0f || a.box.getBottom() > MqStyle::panelH - 2.0f)
        {
            if (++bad < 6) std::printf ("  %s: text \"%s\" leaves the panel\n", state, a.text.toRawUTF8());
        }
        for (size_t j = i + 1; j < rec.size(); ++j)
            if (a.box.expanded (0.5f).intersects (rec[j].box) && ! (a.box == rec[j].box && a.text == rec[j].text))
                if (++bad < 12)
                    std::printf ("  %s: \"%s\" (%.1f,%.1f %.1fx%.1f) touches \"%s\" (%.1f,%.1f %.1fx%.1f)\n", state, a.text.toRawUTF8(),
                                 a.box.getX(), a.box.getY(), a.box.getWidth(), a.box.getHeight(), rec[j].text.toRawUTF8(),
                                 rec[j].box.getX(), rec[j].box.getY(), rec[j].box.getWidth(), rec[j].box.getHeight());
    }
    CHECK (bad == 0 && rec.size() > 60, "%s: all %zu texts drawn fit the panel and none touches another (%d problems)", state, rec.size(), bad);
    return (int) rec.size();
}

static void testPanel()
{
    using namespace MqStyle;
    const float tw = titleWidth();
    CHECK (tw > 60.0f && tw <= titleRight - titleLeft, "title width %.1f fits the title area (%.0f)", tw, titleRight - titleLeft);
    std::printf ("title \"MODUQUAD\": %.1f of %.0f panel units\n", tw, titleRight - titleLeft);

    for (int z = 0; z < Proc::kNumZooms; ++z)
    {
        Proc proc;
        proc.setZoom (z);
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        const float s = Proc::kZooms[z];
        CHECK (ed != nullptr && ed->getWidth() == juce::roundToInt (panelW * s) && ed->getHeight() == juce::roundToInt (panelH * s),
               "zoom %.0f%%: window %d x %d", s * 100.0f, ed->getWidth(), ed->getHeight());
        const auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        CHECK (img.isValid() && img.getWidth() == ed->getWidth(), "zoom %.0f%%: the panel draws", s * 100.0f);
        int spill = 0, inside = 0;
        for (int y = (int) (10 * s); y < (int) (40 * s); ++y)
        {
            for (int x = (int) std::ceil (titleLeft * s); x < (int) (titleRight * s); ++x)
                if (img.getPixelAt (x, y).getBrightness() > 0.6f) ++inside;
            for (int x = (int) std::ceil ((ornamentLeftEnd + 1.5f) * s); x < (int) ((titleLeft - 0.5f) * s); ++x)
                if (img.getPixelAt (x, y).getBrightness() > 0.6f) ++spill;
            for (int x = (int) std::ceil ((titleRight + 0.5f) * s); x < (int) ((ornamentRightStart - 1.5f) * s); ++x)
                if (img.getPixelAt (x, y).getBrightness() > 0.6f) ++spill;
        }
        CHECK (inside > 60 && spill == 0, "zoom %.0f%%: title drawn between its ornaments (%d lit pixels inside, %d outside)", s * 100.0f, inside, spill);
    }

    Proc proc;
    std::unique_ptr<juce::AudioProcessorEditor> edBase (proc.createEditor());
    auto* ed = dynamic_cast<ModuquadAudioProcessorEditor*> (edBase.get());
    CHECK (ed != nullptr, "the panel opens");
    if (ed == nullptr) return;
    auto& panel = ed->getPanel();

    // No two controls overlap
    {
        std::vector<juce::Component*> cs;
        for (auto* c : panel.getChildren()) if (c != &panel.getBackdrop()) cs.push_back (c);
        int overlaps = 0;
        for (size_t i = 0; i < cs.size(); ++i)
            for (size_t j = i + 1; j < cs.size(); ++j)
                if (cs[i]->getBounds().intersects (cs[j]->getBounds()))
                    if (++overlaps < 5) std::printf ("  %s overlaps %s\n", cs[i]->getComponentID().toRawUTF8(), cs[j]->getComponentID().toRawUTF8());
        CHECK (overlaps == 0 && cs.size() > 40, "no two of the %zu controls overlap (%d overlaps)", cs.size(), overlaps);
        int outside = 0;
        for (auto* c : cs) if (! juce::Rectangle<int> (0, 0, panelW, panelH).contains (c->getBounds())) ++outside;
        CHECK (outside == 0, "every control is inside the panel");
    }

    // First load: every control that does something is live; the modulation's knobs are dimmed while their source is
    // Off or nothing uses them (all of them, at first load); the source menus and the Preset menu are live
    {
        using namespace MqParams;
        int live = 0, n = 0;
        for (const char* id : { inputMode, level, freq, q, keyTrack, pitchSnap, pitchScale, radiateL, radiateR, bang1Source,
                                bang1Amount, bang2Source, bang2Amount, ping, pingLevel, pingLength, outLeft, outRight, outMode,
                                mix, outLevel, limit, quality, levelModSource, freqModSource, radLModSource, radRModSource,
                                qModSource, "preset" })
        {
            auto* c = findById (panel, id);
            ++n;
            if (c != nullptr && c->isEnabled()) ++live;
        }
        CHECK (live == n, "every control that does something is live at first load, the source and Preset menus too (%d of %d)", live, n);
        int dimmed = 0, m = 0;
        for (const char* id : { lfo1Rate, lfo1Shape, lfo1Sync, lfo2Rate, lfo2Shape, lfo2Sync, envAttack, envDecay, followSpeed,
                                levelModDepth, freqModDepth, radLModDepth, radRModDepth, qModDepth })
        {
            auto* c = findById (panel, id);
            ++m;
            if (c != nullptr && ! c->isEnabled()) ++dimmed;
        }
        CHECK (dimmed == m, "first load (every source Off): the %d modulation knobs are on the panel and dimmed (%d)", m, dimmed);
        // a source chosen lights up its depth and that source's own controls, and nothing else
        setReal (param (proc, freqModSource), (float) mq::ModLfo2);
        setReal (param (proc, radLModSource), (float) mq::ModEnv);
        panel.refresh();
        CHECK (findById (panel, freqModDepth)->isEnabled() && findById (panel, radLModDepth)->isEnabled() && ! findById (panel, levelModDepth)->isEnabled(),
               "a target's depth is live once it has a source");
        CHECK (findById (panel, lfo2Rate)->isEnabled() && findById (panel, lfo2Shape)->isEnabled() && findById (panel, lfo2Sync)->isEnabled()
                   && ! findById (panel, lfo1Rate)->isEnabled() && findById (panel, envDecay)->isEnabled() && ! findById (panel, followSpeed)->isEnabled(),
               "a source's controls are live while something uses it (LFO 2, Envelope), dimmed otherwise (LFO 1, Follower)");
        CHECK (findById (panel, radRModDepth)->isEnabled(), "Radiate R's \"Same as Rad L\" follows Rad L's source: its depth is live");
        setReal (param (proc, radRModSource), 1.0f);                // Off
        setReal (param (proc, bang1Source), (float) mq::BangFollow);
        panel.refresh();
        CHECK (! findById (panel, radRModDepth)->isEnabled() && findById (panel, followSpeed)->isEnabled() && findById (panel, bang1Amount)->isEnabled(),
               "Radiate R set to Off dims its depth; the follower as a !!¡¡ source lights its Speed and the !!¡¡ knob");
        for (const char* id : { freqModSource, radLModSource, radRModSource }) setReal (param (proc, id), param (proc, id)->convertFrom0to1 (param (proc, id)->getDefaultValue()));
        setReal (param (proc, bang1Source), (float) mq::BangNotes);
        CHECK (findById (panel, pitchKey) != nullptr && ! findById (panel, pitchKey)->isEnabled(), "Key is dimmed while Scale is Off");

        // Controls that do nothing at the moment are dimmed
        setReal (param (proc, ping), 0.0f);
        setReal (param (proc, pitchScale), 3.0f);
        setReal (param (proc, outLeft), (float) mq::TypeSP);
        setReal (param (proc, outMode), 1.0f);
        setReal (param (proc, bang1Source), 0.0f);
        setReal (param (proc, bang2Source), (float) mq::BangLfo1);
        panel.refresh();
        CHECK (! findById (panel, pingLevel)->isEnabled() && ! findById (panel, pingLength)->isEnabled(), "Ping off dims Ping level and length");
        CHECK (findById (panel, pitchKey)->isEnabled(), "a scale lights up Key");
        CHECK (! findById (panel, outMode)->isEnabled() && findById (panel, outRight)->isEnabled(), "Left SP: Mono is dimmed (and the Right row is live)");
        CHECK (! findById (panel, bang1Amount)->isEnabled() && findById (panel, bang2Amount)->isEnabled() && findById (panel, MqParams::lfo1Rate)->isEnabled(),
               "!!¡¡ Off: its knob is dimmed; !!¡¡ from LFO 1: its knob and LFO 1's controls are live");
        setReal (param (proc, outLeft), (float) mq::TypeBP);
        panel.refresh();
        CHECK (findById (panel, outMode)->isEnabled() && ! findById (panel, outRight)->isEnabled(), "Mono with Left BP: the Right row is dimmed");
    }

    // The fixed artwork is stored as a picture
    CHECK (panel.getBackdrop().getCachedComponentImage() != nullptr, "the panel's fixed artwork is stored as a picture");

    // Every knob's value text fits its room over the whole range
    {
        int tooWide = 0;
        float widest = 0.0f;
        for (const auto& k : ModuquadPanel::knobInfo())
        {
            auto* p = param (proc, k.id);
            juce::StringArray texts;
            for (int i = 0; i <= 200; ++i) texts.add (p->getText ((float) i / 200.0f, 100));
            const juce::String id (k.id);
            if (id == MqParams::lfo1Rate || id == MqParams::lfo2Rate)            // a synced LFO shows its length
                for (const char* d : mq::kDivisionNames) texts.add (juce::String (d).toUpperCase());
            for (const auto& t : texts)
            {
                const float tw2 = textWidth (t, k.r > 20.0f ? 10.5f : (k.bipolar ? 9.0f : 9.5f));
                widest = std::max (widest, tw2 / k.room);
                if (tw2 > k.room && ++tooWide < 5) std::printf ("  %s: \"%s\" is %.1f wide, room %.0f\n", k.id, t.toRawUTF8(), tw2, k.room);
            }
        }
        CHECK (tooWide == 0, "every knob's value fits its room over its whole range (%d too wide; fullest %.0f%%)", tooWide, widest * 100.0f);
    }
    // Every menu entry fits its pill
    {
        int tooWide = 0, entries = 0;
        for (auto* m : panel.getMenus())
            for (int i = 0; i < m->numEntries(); ++i)
            {
                ++entries;
                const float tw2 = widthOf (m->shownTextFor (i), m->menuFont());
                if (tw2 > m->textRoom() && ++tooWide < 12)
                    std::printf ("  menu %s: \"%s\" is %.1f wide, room %.1f\n", m->getComponentID().toRawUTF8(), m->shownTextFor (i).toRawUTF8(),
                                 tw2, m->textRoom());
            }
        CHECK (tooWide == 0, "all %d menu entries fit their pills (%d too wide)", entries, tooWide);
    }

    // Every text drawn fits and touches no other: first load, and a busy state
    checkTexts (proc, "first load (after changes)");
    {
        Proc fresh;
        const int n = checkTexts (fresh, "first load");
        std::printf ("panel texts: %d drawn at first load, none touching\n", n);
    }
    {
        Runner r (48000.0);
        using namespace MqParams;
        setReal (param (r.proc, radiateL), 0.0f);
        setReal (param (r.proc, radiateR), 0.0f);
        setReal (param (r.proc, outLevel), -59.0f);
        setReal (param (r.proc, freq), 1.0f);
        setReal (param (r.proc, pitchScale), 13.0f);
        setReal (param (r.proc, bang1Source), 3.0f);
        r.run (0.3, noiseIn (2, 0.5f), 512, [] (long s, juce::MidiBuffer& m, int) { if (s == 0) m.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 127), 0); });
        checkTexts (r.proc, "Radiate 0, top frequency, long scale, side chain");
        setReal (param (r.proc, radiateL), 1.0f);
        setReal (param (r.proc, radiateR), 1.0f);
        setReal (param (r.proc, freq), 0.0f);
        setReal (param (r.proc, q), 1.0f);
        setReal (param (r.proc, outMode), 1.0f);
        r.run (0.2, noiseIn (2, 0.5f));
        checkTexts (r.proc, "Radiate full, lowest frequency, full Q, Mono");
        // every modulation working, synced LFOs, the longest texts
        setReal (param (r.proc, lfo1Sync), 1.0f);
        setReal (param (r.proc, lfo1Rate), 0.84f);                  // 1/16 TRIP
        setReal (param (r.proc, envAttack), 1.0f);
        setReal (param (r.proc, envDecay), 1.0f);
        setReal (param (r.proc, followSpeed), 0.0f);
        for (int t = 0; t < 5; ++t) { setReal (param (r.proc, modSourceIds[t]), (float) (t + 1)); setReal (param (r.proc, modDepthIds[t]), t % 2 ? -1.0f : 1.0f); }
        setReal (param (r.proc, bang2Source), (float) mq::BangFollow);
        r.proc.setCurrentProgram (3);                               // the longest preset name
        for (int t = 0; t < 5; ++t) setReal (param (r.proc, modSourceIds[t]), (float) (t + 1));
        r.run (0.3, noiseIn (2, 0.5f), 512, [] (long s, juce::MidiBuffer& m, int) { if (s == 0) m.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 127), 0); });
        checkTexts (r.proc, "every modulation working, LFO 1 synced, the longest preset name");
    }

    // Zoom menu
    auto& zoom = panel.getZoomMenu();
    CHECK (zoom.getNumItems() == 5 && zoom.shownText() == "ZOOM 100%", "Zoom menu: %d entries, shows %s", zoom.getNumItems(), zoom.shownText().toRawUTF8());
    zoom.setSelectedId (4, juce::sendNotificationSync);
    CHECK (proc.getZoom() == 3 && ed->getWidth() == juce::roundToInt (panelW * 1.5f), "choosing Zoom 150%% resizes the window (%d)", ed->getWidth());
}

// ------------------------------------------------------------------------------------------------ 8. presets, 9. tempo

static void testPresets()
{
    using namespace MqParams;
    Proc proc;
    CHECK (proc.getNumPrograms() == mq::presets::kNumPresets && proc.getProgramName (0) == "Init" && proc.getProgramName (5) == "Transient Resonator",
           "Logic's preset list: %d presets (%s, .., %s)", proc.getNumPrograms(), proc.getProgramName (0).toRawUTF8(), proc.getProgramName (12).toRawUTF8());
    for (const char* name : { "Pings", "Feedback Distortion", "Spectral Crossfader", "Transient Resonator" })
    {
        bool found = false;
        for (int i = 0; i < proc.getNumPrograms(); ++i) found = found || proc.getProgramName (i) == name;
        CHECK (found, "the manual's patch \"%s\" is a preset", name);
    }
    // Pitch Snap, Scale, Key and Quality set by hand stay through every preset; every other control is as the table says
    setReal (param (proc, pitchSnap), 2.0f);
    setReal (param (proc, pitchScale), 19.0f);
    setReal (param (proc, pitchKey), 4.0f);
    setReal (param (proc, quality), 0.0f);
    int kept = 0, exact = 0;
    for (int i = 0; i < proc.getNumPrograms(); ++i)
    {
        const mq::Params before = proc.readParams();
        proc.setCurrentProgram (i);
        const mq::Params now = proc.readParams();
        const mq::Params want = mq::presets::presetParams (i, before);
        if (now.snap == 2 && now.scale == 19 && now.key == 4 && now.quality == 0) ++kept;
        bool same = std::fabs (now.level - want.level) < 1e-5f && std::fabs (now.freq - want.freq) < 1e-5f && std::fabs (now.q - want.q) < 1e-5f
                 && std::fabs (now.radiateL - want.radiateL) < 1e-5f && std::fabs (now.radiateR - want.radiateR) < 1e-5f
                 && now.outLeft == want.outLeft && now.outRight == want.outRight && now.outMode == want.outMode && now.inputMode == want.inputMode
                 && std::fabs (now.outDb - want.outDb) < 1e-4f && now.bangSource[0] == want.bangSource[0] && now.bangSource[1] == want.bangSource[1]
                 && std::fabs (now.envDecay - want.envDecay) < 1e-5f && std::fabs (now.followSpeed - want.followSpeed) < 1e-5f;
        for (int k = 0; k < 2; ++k)
            same = same && now.lfoShape[k] == want.lfoShape[k] && now.lfoSync[k] == want.lfoSync[k] && std::fabs (now.lfoRate[k] - want.lfoRate[k]) < 1e-5f;
        for (int t = 0; t < 5; ++t)
            same = same && now.modSource[t] == want.modSource[t] && std::fabs (now.modDepth[t] - want.modDepth[t]) < 1e-5f;
        if (same) ++exact; else std::printf ("  preset %d (%s) differs from the table\n", i, proc.getProgramName (i).toRawUTF8());
        CHECK (proc.getCurrentProgram() == i, "preset %d is the current one", i);
    }
    CHECK (kept == proc.getNumPrograms(), "no preset changes Pitch Snap, Scale, Key or Quality (%d of %d)", kept, proc.getNumPrograms());
    CHECK (exact == proc.getNumPrograms(), "every preset sets the controls as the engine's table says (%d of %d)", exact, proc.getNumPrograms());
    // the preset chosen is saved with the project
    proc.setCurrentProgram (7);
    juce::MemoryBlock block;
    proc.getStateInformation (block);
    Proc b;
    b.setStateInformation (block.getData(), (int) block.getSize());
    compareAll (proc, b, "project with a preset");
    CHECK (b.getCurrentProgram() == 7, "the preset chosen comes back with the project (%d)", b.getCurrentProgram());
    // the panel's Preset menu: lists them all, follows Logic's choice, and choosing in it loads the preset
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        auto& panel = dynamic_cast<ModuquadAudioProcessorEditor&> (*ed).getPanel();
        auto* menu = dynamic_cast<MqMenu*> (findById (panel, "preset"));
        CHECK (menu != nullptr && menu->getNumItems() == mq::presets::kNumPresets && menu->shownText() == "WOBBLE",
               "the panel's Preset menu: %d entries, shows %s", menu != nullptr ? menu->getNumItems() : 0, menu != nullptr ? menu->shownText().toRawUTF8() : "-");
        proc.setCurrentProgram (5);
        panel.refresh();
        CHECK (menu->shownText() == "TRANS RES", "a preset chosen in Logic shows on the panel (%s)", menu->shownText().toRawUTF8());
        menu->setSelectedId (2, juce::sendNotificationSync);
        CHECK (proc.getCurrentProgram() == 1 && std::fabs (realValue (param (proc, q)) - mq::presets::presetParams (1, proc.readParams()).q) < 1e-5f,
               "choosing Pings on the panel loads it");
    }
    // first-load sound is the same as Init's
    {
        Proc a;
        a.setCurrentProgram (0);
        Proc d;
        compareAll (d, a, "Init against the first load");
    }
}

// Logic's play head, for the synced LFOs
struct PlayHead : public juce::AudioPlayHead
{
    double bpm = 120.0, ppq = 0.0;
    bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setBpm (bpm);
        p.setPpqPosition (ppq);
        p.setIsPlaying (playing);
        return p;
    }
};

static void testTempo()
{
    using namespace MqParams;
    Runner r (48000.0);
    PlayHead ph;
    ph.bpm = 96.0;
    ph.ppq = 3.25;
    r.proc.setPlayHead (&ph);
    setReal (param (r.proc, lfo1Sync), 1.0f);
    setReal (param (r.proc, lfo1Shape), (float) mq::ShapeSawUp);
    setReal (param (r.proc, lfo1Rate), mq::presets::divisionKnob (3));    // 1 bar
    setReal (param (r.proc, freqModSource), (float) mq::ModLfo1);
    std::vector<float> v;
    std::vector<double> at;
    r.run (8.0, noiseIn (3, 0.2f), 480, {}, false, [&] (long pos)
    {
        ph.ppq = 3.25 + (double) pos / 48000.0 * ph.bpm / 60.0;
        if (pos > 0) { v.push_back (r.proc.getEngine().sourceNow (mq::ModLfo1)); at.push_back (ph.ppq); }
    });
    int falls = 0;
    double worst = 0.0;
    double lastFall = -10.0;
    for (size_t i = 1; i < v.size(); ++i)
        if (v[i] < v[i - 1] - 0.3f)
        {
            worst = std::max (worst, std::fabs (at[i] / 4.0 - std::round (at[i] / 4.0)) * 4.0);
            if (at[i] - lastFall > 1.0) ++falls;                        // a fall takes a few ms: count it once
            lastFall = at[i];
        }
    CHECK (falls == 4 && worst < 0.1, "LFO 1 synced to 1 bar at 96 bpm in Logic, beats 3.25 to 16.05: %d cycles (bar lines 4, 8, 12, 16), each starting on its bar line (worst %.3f beats off)", falls, worst);
    std::printf ("tempo: LFO synced to 1 bar at 96 bpm: %d cycles in 8 s, worst %.3f beats off the bar line\n", falls, worst);
    r.proc.setPlayHead (nullptr);
}

// ------------------------------------------------------------------------------------------------ drawing cost

static void testDrawingCost()
{
    Runner r (48000.0);
    r.run (2.0, noiseIn (4, 0.4f));
    for (int z : { 1, 4 })
    {
        r.proc.setZoom (z);
        std::unique_ptr<juce::AudioProcessorEditor> edBase (r.proc.createEditor());
        auto* ed = dynamic_cast<ModuquadAudioProcessorEditor*> (edBase.get());
        if (ed == nullptr) { CHECK (false, "the panel opens"); return; }
        const float s = Proc::kZooms[z];
        juce::Image img (juce::Image::ARGB, ed->getWidth(), ed->getHeight(), true);
        juce::RectangleList<int> live;
        for (const auto& a : ModuquadPanel::liveAreas())
            live.add (a.toFloat().transformedBy (juce::AffineTransform::scale (s)).getSmallestIntegerContainer());
        auto timeIt = [&] (bool liveOnly, int n)
        {
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < n; ++i)
            {
                juce::Graphics g (img);
                if (liveOnly) g.reduceClipRegion (live);
                ed->paintEntireComponent (g, true);
            }
            return std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count() / n;
        };
        auto& backdrop = ed->getPanel().getBackdrop();
        backdrop.setBufferedToImage (false);
        timeIt (false, 3);
        const double whole = timeIt (false, 20);
        backdrop.setBufferedToImage (true);
        timeIt (true, 3);
        const double tick = timeIt (true, 60);
        std::printf ("drawing at zoom %.0f%%: live update %.2f ms, whole panel every time %.2f ms\n", s * 100.0f, tick, whole);
        CHECK (tick < 0.6 * whole, "zoom %.0f%%: the live update (%.2f ms) is much lighter than drawing the whole panel (%.2f ms)", s * 100.0f, tick, whole);
        CHECK (tick < 8.0, "zoom %.0f%%: the live update takes %.2f ms (limit 8 ms; 30 updates a second)", s * 100.0f, tick);
    }
}

// ------------------------------------------------------------------------------------------------ 6. automation, 7. CPU

static void testAutomation()
{
    for (double sr : { 44100.0, 96000.0, 192000.0 })
    {
        Runner r (sr);
        std::mt19937 g (77u + (unsigned) sr);
        auto ps = allParams (r.proc);
        r.run (30.0, noiseIn (3, 0.7f), 512, [&] (long start, juce::MidiBuffer& m, int len)
        {
            if (start % 3 == 0) m.addEvent (juce::MidiMessage::noteOn (1, 30 + (int) (start % 60), (juce::uint8) 90), len / 3);
            if (start % 5 == 0) m.addEvent (juce::MidiMessage::noteOff (1, 30 + (int) (start % 60)), len / 2);
        }, false, [&] (long)
        {
            for (auto* p : ps)
                if (std::uniform_int_distribution<int> (0, 7) (g) == 0)
                    p->setValueNotifyingHost (std::uniform_real_distribution<float> (0.0f, 1.0f) (g));
        });
        double mx;
        CHECK (r.finite (16.0, mx), "heavy automation of every control and notes for 30 s at %.0f Hz: finite and bounded (max %.2f)", sr, mx);
        std::printf ("heavy automation, every control, %.0f Hz: max output %.2f\n", sr, mx);
    }
}

static void testCpu()
{
    Runner r (48000.0);
    setReal (param (r.proc, MqParams::bang1Source), 2.0f);
    setReal (param (r.proc, MqParams::bang2Source), 2.0f);
    const auto t0 = std::chrono::steady_clock::now();
    r.run (10.0, noiseIn (1, 0.5f));
    const double pct = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count() / 10.0 * 100.0;
    std::printf ("plugin cpu, 4x, both !!¡¡ on the input, 48 kHz stereo, 512 block: %.2f%% of one core (includes this test's own bookkeeping)\n", pct);
    CHECK (pct < 20.0, "plugin CPU %.2f%%", pct);
}

// (a separate function, so a profiler can be pointed at it)
__attribute__ ((noinline)) void profiledLivePaint (juce::Component& c, juce::Graphics& g) { c.paintEntireComponent (g, true); }

// ------------------------------------------------------------------------------------------------ pictures of the panel

static void writeSnapshots (const juce::File& dir)
{
    dir.createDirectory();
    auto shoot = [&] (Proc& proc, const char* name)
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
        if (auto* e = dynamic_cast<ModuquadAudioProcessorEditor*> (editor.get())) e->getPanel().refresh();
        const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
        juce::PNGImageFormat png;
        juce::FileOutputStream out (dir.getChildFile (name));
        out.setPosition (0);
        out.truncate();
        png.writeImageToStream (image, out);
    };
    using namespace MqParams;
    {
        Proc p;
        shoot (p, "panel-first-load-100.png");
    }
    {
        Runner r (48000.0);
        r.run (1.0, noiseIn (8, 0.4f), 512, [] (long s, juce::MidiBuffer& m, int len) { if (s >= 47000 && s < 47000 + len) m.addEvent (juce::MidiMessage::noteOn (1, 62, (juce::uint8) 120), 0); });
        shoot (r.proc, "panel-noise-and-a-note-100.png");
        r.proc.setZoom (0); shoot (r.proc, "panel-zoom-75.png");
        r.proc.setZoom (4); shoot (r.proc, "panel-zoom-200.png");
        r.proc.setZoom (1);
    }
    {
        Runner r (48000.0);
        setReal (param (r.proc, outLeft), (float) mq::TypeBP);
        setReal (param (r.proc, outRight), (float) mq::TypeSP);
        setReal (param (r.proc, q), 0.6f);
        setReal (param (r.proc, radiateL), 0.7f);
        setReal (param (r.proc, radiateR), 0.9f);
        setReal (param (r.proc, pitchSnap), 1.0f);
        setReal (param (r.proc, pitchScale), 6.0f);
        r.run (0.5, noiseIn (9, 0.3f));
        shoot (r.proc, "panel-bp-and-smile-pass-wide-100.png");
        setReal (param (r.proc, outMode), 1.0f);
        r.run (0.2, noiseIn (9, 0.3f));
        shoot (r.proc, "panel-mono-bp-100.png");
    }
    {
        // 0.2.0: modulation working (LFO 1 on Frequency, the envelope on Radiate L, Same as Rad L inverted, the follower
        // on Q, a note), and two presets
        Runner r (48000.0);
        setReal (param (r.proc, freqModSource), (float) mq::ModLfo1);
        setReal (param (r.proc, freqModDepth), 0.4f);
        setReal (param (r.proc, lfo1Rate), 0.62f);
        setReal (param (r.proc, radLModSource), (float) mq::ModEnv);
        setReal (param (r.proc, radLModDepth), 0.6f);
        setReal (param (r.proc, radRModDepth), -0.6f);
        setReal (param (r.proc, qModSource), (float) mq::ModFollow);
        setReal (param (r.proc, qModDepth), 0.5f);
        setReal (param (r.proc, lfo2Sync), 1.0f);
        setReal (param (r.proc, bang2Source), (float) mq::BangLfo2);
        r.run (0.6, noiseIn (8, 0.4f), 512, [] (long s, juce::MidiBuffer& m, int len) { if (s >= 24000 && s < 24000 + len) m.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 120), 0); });
        shoot (r.proc, "panel-modulation-100.png");
    }
    for (int i : { 3, 5 })
    {
        Runner r (48000.0);
        r.proc.setCurrentProgram (i);
        r.run (1.0, noiseIn (8, 0.3f));
        shoot (r.proc, i == 3 ? "panel-preset-feedback-distortion-100.png" : "panel-preset-transient-resonator-100.png");
    }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;

    bool writeGolden = false;
    juce::File goldenDir (MODUQUAD_GOLDEN_DIR);
    for (int i = 1; i < argc; ++i)
    {
        if (juce::String (argv[i]) == "--write-golden") writeGolden = true;
        if (juce::String (argv[i]) == "--snapshot" && i + 1 < argc) { writeSnapshots (juce::File (argv[i + 1])); return 0; }
        if (juce::String (argv[i]) == "--profile")
        {
            // Where the drawing time goes (for looking into the drawing cost; not a check)
            Runner r (48000.0);
            r.run (1.0, noiseIn (4, 0.4f));
            std::unique_ptr<juce::AudioProcessorEditor> edBase (r.proc.createEditor());
            auto& panel = dynamic_cast<ModuquadAudioProcessorEditor&> (*edBase).getPanel();
            juce::Image img (juce::Image::ARGB, MqStyle::panelW, MqStyle::panelH, true);
            auto timeIt = [&] (const char* what, const std::function<void (juce::Graphics&)>& fn)
            {
                const auto t0 = std::chrono::steady_clock::now();
                for (int k = 0; k < 20; ++k) { juce::Graphics g (img); fn (g); }
                std::printf ("%s: %.2f ms\n", what, std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count() / 20);
            };
            timeIt ("overlay (paintOverChildren)", [&] (juce::Graphics& g) { panel.paintOverChildren (g); });
            {
                juce::RectangleList<int> live;
                for (const auto& a : ModuquadPanel::liveAreas()) live.add (a);
                juce::Image full (juce::Image::ARGB, edBase->getWidth(), edBase->getHeight(), true);
                { juce::Graphics g (full); edBase->paintEntireComponent (g, true); }
                timeIt ("live update (editor, live areas only)", [&] (juce::Graphics&) { juce::Graphics g (full); g.reduceClipRegion (live); profiledLivePaint (*edBase, g); });
            }
            timeIt ("backdrop", [&] (juce::Graphics& g) { panel.getBackdrop().paintEntireComponent (g, true); });
            for (auto* c : panel.getChildren())
                if (c != &panel.getBackdrop())
                {
                    const auto t0 = std::chrono::steady_clock::now();
                    for (int k = 0; k < 20; ++k) { juce::Graphics g (img); c->paintEntireComponent (g, true); }
                    const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count() / 20;
                    if (ms > 0.2) std::printf ("  %s: %.2f ms\n", c->getComponentID().toRawUTF8(), ms);
                }
            return 0;
        }
    }

    {
        Proc proc;
        testControlList (proc, goldenDir, writeGolden);
    }
    if (writeGolden) return 0;

    testSavedProjects (goldenDir);
    testDefaults();
    testHosting();
    testPanel();
    testDrawingCost();
    testAutomation();
    testPresets();
    testTempo();
    testCpu();

    std::printf ("plugin checks: %d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
