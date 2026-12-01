#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Scales.h"

namespace sp::ids
{
inline constexpr const char* pitchCorrection = "pitchCorrection";
inline constexpr const char* retuneSpeed     = "retuneSpeed";
inline constexpr const char* humanize        = "humanize";
inline constexpr const char* detune          = "detune";
inline constexpr const char* inputGain       = "inputGain";
inline constexpr const char* outputGain      = "outputGain";
inline constexpr const char* mix             = "mix";
inline constexpr const char* bypass          = "bypass";
inline constexpr const char* key             = "key";
inline constexpr const char* scale           = "scale";
inline constexpr const char* autoKey         = "autoKey";
inline constexpr const char* midiControl     = "midiControl";
inline constexpr const char* formant         = "formant";
inline constexpr const char* flex            = "flexTune";
inline constexpr const char* transition      = "transition";
inline constexpr const char* vibrato         = "vibrato";
inline constexpr const char* refA4           = "refA4";
inline constexpr const char* quality         = "quality";
inline constexpr const char* monitor         = "monitor";
inline juce::String custom (int pc) { return "custom" + juce::String (pc); }   // custom note mask, pc 0 = C
}

namespace sp
{
inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    using namespace juce;
    using PF = AudioParameterFloat; using PA = AudioParameterFloatAttributes;
    auto pid = [] (const char* s) { return ParameterID { s, 1 }; };
    auto fmt = [] (const char* unit, int dec)
    { return PA().withStringFromValueFunction ([=] (float v, int) { return String (v, dec) + unit; })
                 .withValueFromStringFunction ([] (const String& t) { return t.getFloatValue(); }); };

    AudioProcessorValueTreeState::ParameterLayout l;
    l.add (std::make_unique<PF> (pid (ids::pitchCorrection), "Pitch Correction", NormalisableRange<float> (0.f, 100.f, 0.1f), 100.f, fmt (" %", 0)));
    NormalisableRange<float> retune (0.f, 400.f, 0.1f); retune.setSkewForCentre (80.f);   // fine control at the fast end
    l.add (std::make_unique<PF> (pid (ids::retuneSpeed), "Retune Speed", retune, 20.f, fmt (" ms", 0)));
    l.add (std::make_unique<PF> (pid (ids::humanize), "Humanize", NormalisableRange<float> (0.f, 100.f, 0.1f), 30.f, fmt (" %", 0)));
    l.add (std::make_unique<PF> (pid (ids::detune), "Detune", NormalisableRange<float> (-100.f, 100.f, 0.1f), 0.f, fmt (" ct", 1)));
    l.add (std::make_unique<PF> (pid (ids::inputGain), "Input Gain", NormalisableRange<float> (-24.f, 24.f, 0.1f), 0.f, fmt (" dB", 1)));
    l.add (std::make_unique<PF> (pid (ids::outputGain), "Output Gain", NormalisableRange<float> (-24.f, 24.f, 0.1f), 0.f, fmt (" dB", 1)));
    l.add (std::make_unique<PF> (pid (ids::mix), "Dry/Wet", NormalisableRange<float> (0.f, 100.f, 0.1f), 100.f, fmt (" %", 0)));
    l.add (std::make_unique<AudioParameterBool> (pid (ids::bypass), "Bypass", false));

    StringArray keys; for (auto* k : kKeyNames) keys.add (k);
    StringArray scales; for (auto* s : kScaleNames) scales.add (s);
    l.add (std::make_unique<AudioParameterChoice> (pid (ids::key), "Key", keys, 0));
    l.add (std::make_unique<AudioParameterChoice> (pid (ids::scale), "Scale", scales, 13));   // Chromatic by default
    l.add (std::make_unique<AudioParameterBool> (pid (ids::autoKey), "Auto Key", false));
    l.add (std::make_unique<AudioParameterBool> (pid (ids::midiControl), "MIDI Control", false));
    for (int i = 0; i < 12; ++i)
    {
        static String names[12]; names[i] = "Custom Note " + String (kKeyNames[i]);
        l.add (std::make_unique<AudioParameterBool> (ParameterID { ids::custom (i), 1 }, names[i], true));
    }

    l.add (std::make_unique<PF> (pid (ids::formant), "Formant Preservation", NormalisableRange<float> (0.f, 100.f, 0.1f), 100.f, fmt (" %", 0)));
    l.add (std::make_unique<PF> (pid (ids::flex), "Flex Tune", NormalisableRange<float> (0.f, 100.f, 0.1f), 0.f, fmt (" %", 0)));
    l.add (std::make_unique<PF> (pid (ids::transition), "Transition Smoothness", NormalisableRange<float> (0.f, 100.f, 0.1f), 0.f, fmt (" %", 0)));
    l.add (std::make_unique<PF> (pid (ids::vibrato), "Vibrato Preservation", NormalisableRange<float> (0.f, 100.f, 0.1f), 50.f, fmt (" %", 0)));
    l.add (std::make_unique<PF> (pid (ids::refA4), "Reference A4", NormalisableRange<float> (415.f, 466.f, 0.1f), 440.f, fmt (" Hz", 1)));
    l.add (std::make_unique<AudioParameterChoice> (pid (ids::quality), "Quality", StringArray { "Low Latency", "Standard", "High Quality" }, 1));
    l.add (std::make_unique<AudioParameterBool> (pid (ids::monitor), "Low-Latency Monitor", false));
    return l;
}
} // namespace sp
