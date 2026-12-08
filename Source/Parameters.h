// =============================================================================
//  PLEXIS ODS - Parameters.h : identifiants et layout APVTS
//  Les potentiometres vont de 0 a 10 comme sur la facade.
// =============================================================================
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

namespace ods::ids
{
// INPUTS
inline constexpr const char* inputSel   = "input_select";   // Normal / FET
inline constexpr const char* inputTrim  = "input_trim";     // dB
inline constexpr const char* fetTrim    = "fet_trim";       // trimpot interne 10k du FET
// PREAMP
inline constexpr const char* volume     = "volume";
inline constexpr const char* bright     = "bright";
inline constexpr const char* deep       = "deep";
inline constexpr const char* rockJazz   = "rock_jazz";      // false = Rock, true = Jazz
inline constexpr const char* treble     = "treble";
inline constexpr const char* middle     = "middle";
inline constexpr const char* bass       = "bass";
// OVERDRIVE
inline constexpr const char* odOn       = "od_on";
inline constexpr const char* odLevel    = "od_level";
inline constexpr const char* odRatio    = "od_ratio";
inline constexpr const char* odTrimmer  = "od_trimmer";     // trimpot interne 100k
// POWER AMP
inline constexpr const char* master     = "master";
inline constexpr const char* presence   = "presence";
inline constexpr const char* pab        = "pab";
inline constexpr const char* power50    = "power_50w";      // false = 100W, true = 50W
// Etape suivante (declares maintenant, utilises par l'etage de puissance complet)
inline constexpr const char* piBalance  = "pi_balance";
inline constexpr const char* biasMa     = "bias_ma";
inline constexpr const char* sag        = "sag";
// SIGNAL CLEANER & GATE (outils de confort, hors circuit Dumble)
inline constexpr const char* rumbling    = "rumbling_hz";    // passe-haut 12 dB/oct, 20 Hz = Off
inline constexpr const char* harsh       = "harsh_hz";       // passe-bas 12 dB/oct, 20 kHz = Off
inline constexpr const char* gateThresh  = "gate_threshold"; // dB, -90 = Off
inline constexpr const char* gateRange   = "gate_range";     // attenuation maximale, dB
// GLOBAL
inline constexpr const char* outputLevel = "output_level";
inline constexpr const char* oversampling = "oversampling"; // 2x / 4x / 8x
}

namespace ods
{
inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    using namespace juce;
    using P = AudioProcessorValueTreeState;
    std::vector<std::unique_ptr<RangedAudioParameter>> v;
    auto id = [] (const char* s) { return ParameterID { s, 1 }; };

    auto knob = [&] (const char* pid, const char* name, float def)
    {
        v.push_back (std::make_unique<AudioParameterFloat> (id (pid), name, NormalisableRange<float> (0.0f, 10.0f, 0.01f), def,
                     AudioParameterFloatAttributes().withStringFromValueFunction ([] (float x, int) { return String (x, 1); })));
    };
    auto sw = [&] (const char* pid, const char* name, bool def) { v.push_back (std::make_unique<AudioParameterBool> (id (pid), name, def)); };
    auto db = [&] (const char* pid, const char* name, float lo, float hi, float def)
    {
        v.push_back (std::make_unique<AudioParameterFloat> (id (pid), name, NormalisableRange<float> (lo, hi, 0.1f), def,
                     AudioParameterFloatAttributes().withLabel ("dB")));
    };

    v.push_back (std::make_unique<AudioParameterChoice> (id (ids::inputSel), "Input", StringArray { "Normal", "FET" }, 0));
    db   (ids::inputTrim, "Input Trim", -12.0f, 12.0f, 0.0f);
    knob (ids::fetTrim,   "FET Trim", 5.0f);

    knob (ids::volume, "Volume", 5.0f);
    sw   (ids::bright, "Bright", false);
    sw   (ids::deep,   "Deep", false);
    sw   (ids::rockJazz, "Rock/Jazz", false);
    knob (ids::treble, "Treble", 5.0f);
    knob (ids::middle, "Middle", 5.0f);
    knob (ids::bass,   "Bass", 5.0f);

    sw   (ids::odOn,   "OD", false);
    knob (ids::odLevel, "OD Level", 5.0f);
    knob (ids::odRatio, "OD Ratio", 5.0f);
    knob (ids::odTrimmer, "OD Trimmer", 5.0f);

    knob (ids::master,   "Master", 5.0f);
    knob (ids::presence, "Presence", 5.0f);
    sw   (ids::pab,      "PAB", false);
    sw   (ids::power50,  "50W", false);

    v.push_back (std::make_unique<AudioParameterFloat> (id (ids::piBalance), "PI Balance", NormalisableRange<float> (-1.0f, 1.0f, 0.01f), 0.0f));
    v.push_back (std::make_unique<AudioParameterFloat> (id (ids::biasMa), "Bias", NormalisableRange<float> (25.0f, 45.0f, 0.1f), 33.5f,
                 AudioParameterFloatAttributes().withLabel ("mA")));
    v.push_back (std::make_unique<AudioParameterFloat> (id (ids::sag), "Sag", NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.5f));

    // Cleaner & Gate : valeurs par defaut transparentes (Off)
    {
        NormalisableRange<float> rr (20.0f, 250.0f, 0.1f);  rr.setSkewForCentre (70.0f);
        v.push_back (std::make_unique<AudioParameterFloat> (id (ids::rumbling), "Rumbling", rr, 20.0f,
                     AudioParameterFloatAttributes().withStringFromValueFunction ([] (float x, int) { return x <= 20.05f ? String ("Off") : String (roundToInt (x)) + " Hz"; })));
        NormalisableRange<float> hr (4000.0f, 20000.0f, 10.0f);  hr.setSkewForCentre (10000.0f);
        v.push_back (std::make_unique<AudioParameterFloat> (id (ids::harsh), "Harsh", hr, 20000.0f,
                     AudioParameterFloatAttributes().withStringFromValueFunction ([] (float x, int) { return x >= 19990.0f ? String ("Off") : String (x / 1000.0f, 1) + " kHz"; })));
        v.push_back (std::make_unique<AudioParameterFloat> (id (ids::gateThresh), "Gate Threshold", NormalisableRange<float> (-90.0f, 0.0f, 0.1f), -90.0f,
                     AudioParameterFloatAttributes().withStringFromValueFunction ([] (float x, int) { return x <= -89.5f ? String ("Off") : String (x, 1) + " dB"; })));
        v.push_back (std::make_unique<AudioParameterFloat> (id (ids::gateRange), "Gate Range", NormalisableRange<float> (0.0f, 60.0f, 0.1f), 40.0f,
                     AudioParameterFloatAttributes().withStringFromValueFunction ([] (float x, int) { return String (x, 0) + " dB"; })));
    }

    db (ids::outputLevel, "Output", -24.0f, 12.0f, 0.0f);
    v.push_back (std::make_unique<AudioParameterChoice> (id (ids::oversampling), "Oversampling", StringArray { "2x", "4x", "8x" }, 1));

    return { v.begin(), v.end() };
}
}
