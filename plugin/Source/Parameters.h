// Every control of MODUQUAD, as Logic sees it.
//
// IMPORTANT: these ids, their order, ranges and menu lists were fixed in the first build (0.1.0, milestone 1) and must
// never change. Saved projects and automation refer to them. The milestone 2 controls (modulation) are already here (they
// are stored, and shown dimmed on the panel) so nothing has to be added in between. If something must be added one day,
// add it at the END with ParameterID version 2.
//
// Not controls: Zoom (saved with the project), the Preset menu (milestone 2, Logic's own preset list).

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace MqParams
{
    // milestone 1
    inline constexpr const char* inputMode   = "inputMode";     // Stereo / Mono
    inline constexpr const char* level       = "level";
    inline constexpr const char* freq        = "freq";
    inline constexpr const char* q           = "q";
    inline constexpr const char* keyTrack    = "keyTrack";
    inline constexpr const char* pitchSnap   = "pitchSnap";     // Off / Semitones / Steps
    inline constexpr const char* pitchScale  = "pitchScale";    // Off + 28 scales
    inline constexpr const char* pitchKey    = "pitchKey";      // C .. B
    inline constexpr const char* radiateL    = "radiateL";
    inline constexpr const char* radiateR    = "radiateR";
    inline constexpr const char* bang1Source = "bang1Source";   // the !!¡¡ inputs
    inline constexpr const char* bang1Amount = "bang1Amount";
    inline constexpr const char* bang2Source = "bang2Source";
    inline constexpr const char* bang2Amount = "bang2Amount";
    inline constexpr const char* ping        = "ping";
    inline constexpr const char* pingLevel   = "pingLevel";
    inline constexpr const char* pingLength  = "pingLength";
    inline constexpr const char* outLeft     = "outLeft";       // LP / BP / HP / SP
    inline constexpr const char* outRight    = "outRight";
    inline constexpr const char* outMode     = "outMode";       // Stereo / Mono
    inline constexpr const char* mix         = "mix";
    inline constexpr const char* outLevel    = "outLevel";
    inline constexpr const char* limit       = "limit";
    inline constexpr const char* quality     = "quality";       // 2x / 4x / 8x
    // milestone 2 (modulation)
    inline constexpr const char* lfo1Rate    = "lfo1Rate";
    inline constexpr const char* lfo1Shape   = "lfo1Shape";
    inline constexpr const char* lfo1Sync    = "lfo1Sync";
    inline constexpr const char* lfo2Rate    = "lfo2Rate";
    inline constexpr const char* lfo2Shape   = "lfo2Shape";
    inline constexpr const char* lfo2Sync    = "lfo2Sync";
    inline constexpr const char* envAttack   = "envAttack";
    inline constexpr const char* envDecay    = "envDecay";
    inline constexpr const char* followSpeed = "followSpeed";
    inline constexpr const char* levelModSource = "levelModSource";
    inline constexpr const char* levelModDepth  = "levelModDepth";
    inline constexpr const char* freqModSource  = "freqModSource";
    inline constexpr const char* freqModDepth   = "freqModDepth";
    inline constexpr const char* radLModSource  = "radLModSource";
    inline constexpr const char* radLModDepth   = "radLModDepth";
    inline constexpr const char* radRModSource  = "radRModSource";
    inline constexpr const char* radRModDepth   = "radRModDepth";
    inline constexpr const char* qModSource     = "qModSource";
    inline constexpr const char* qModDepth      = "qModDepth";

    inline constexpr int kNumControls = 43;

    // The five modulation targets' ids, in the engine's order (TargetLevel .. TargetQ).
    inline constexpr const char* modSourceIds[5] = { levelModSource, freqModSource, radLModSource, radRModSource, qModSource };
    inline constexpr const char* modDepthIds[5]  = { levelModDepth, freqModDepth, radLModDepth, radRModDepth, qModDepth };

    // Menu lists (also used by the panel).
    juce::StringArray bangSources();
    juce::StringArray modSources (bool forRadiateR);
    juce::StringArray scaleNames();     // "Off" + the 28 scales
    juce::StringArray keyNames();

    // The texts Logic shows (and the panel), for the knobs.
    juce::String levelText (float v);
    juce::String freqText (float v);
    juce::String qText (float v);
    juce::String percentText (float v);
    juce::String pingLevelText (float v);
    juce::String pingLengthText (float v);
    juce::String outLevelText (float db);

    juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
}
