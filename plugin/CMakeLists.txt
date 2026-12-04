# The MODUQUAD plugin wrapper: what Logic sees (AU, and VST3), the controls and the panel.
# The sound itself lives in ../engine.
#
# The identifiers below were chosen once, for the first build (0.1.0), and must never change
# (Logic finds saved projects' plugins by them). Plugin code Mqud is used by no other particledots plugin.

juce_add_plugin(Moduquad
    COMPANY_NAME                "particledots"
    BUNDLE_ID                   com.particledots.moduquad
    PLUGIN_MANUFACTURER_CODE    Pdot
    PLUGIN_CODE                 Mqud
    FORMATS                     AU VST3
    PRODUCT_NAME                "MODUQUAD"
    PLUGIN_NAME                 "MODUQUAD"
    DESCRIPTION                 "Four-peak stereo filter (inspired by the Make Noise QPAS; not affiliated)"
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    COPY_PLUGIN_AFTER_BUILD     FALSE
    VST3_CATEGORIES             Fx Filter
    # A MIDI-controlled effect: Logic lists it in Audio FX slots (Audio Units > particledots) and in the instrument slot
    # (AU MIDI-controlled Effects > particledots), as with PEDWAR.
    AU_MAIN_TYPE                kAudioUnitType_MusicEffect
)

target_sources(Moduquad PRIVATE
    Source/Parameters.h
    Source/Parameters.cpp
    Source/PluginProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginEditor.h
    Source/PluginEditor.cpp
    Source/Controls.h
    Source/Controls.cpp
    Source/Style.h
)

target_compile_definitions(Moduquad PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(Moduquad
    PRIVATE
        moduquad_engine
        ModuquadFonts
        juce::juce_audio_processors
        juce::juce_gui_basics
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)
