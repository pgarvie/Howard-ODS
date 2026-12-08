// =============================================================================
//  PLEXIS ODS - PluginEditor.h
//  Facade : INPUTS | PREAMP | OVERDRIVE | POWER AMP, + tiroir : SIGNAL CLEANER & GATE (a gauche) et INTERNALS (trimpots).
// =============================================================================
#pragma once
#include "PluginProcessor.h"
#include "UI/OdsLookAndFeel.h"

class PlexisOdsEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit PlexisOdsEditor (PlexisOdsProcessor&);
    ~PlexisOdsEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    void setInternalsOpen (bool open);

private:
    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboAtt  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    struct Knob  { juce::Slider slider; std::unique_ptr<SliderAtt> att; };
    struct Sw    { juce::ToggleButton button; std::unique_ptr<ButtonAtt> att; };
    struct Text  { juce::String s; juce::Rectangle<int> r; float size; bool bold; };

    void timerCallback() override;
    void initKnob (Knob&, const char* paramId, bool trim = false);
    void initSwitch (Sw&, const char* paramId, bool leverUpWhenOn);
    void buildTolex();
    void buildGrille (int w, int h);
    void label (const juce::String& s, float cx, int y, float size = 11.0f, bool bold = true, int w = 90);
    void drawSection (juce::Graphics&, juce::Rectangle<float> r, const juce::String& title);

    PlexisOdsProcessor& processor;
    ods::ui::OdsLookAndFeel laf;

    // faceplate
    Knob volume, treble, middle, bass, odLevel, odRatio, master, presence;
    Sw   bright, deep, rockJazz, odSwitch, pabSwitch, power50;
    juce::ToggleButton inputSwitch;
    std::unique_ptr<juce::ParameterAttachment> inputAtt;
    ods::ui::JewelLed powerLed { juce::Colour (0xffff2a1a) }, odLed { juce::Colour (0xffff3b1f) }, pabLed { juce::Colour (0xffff7a00) };

    // internals
    Knob inputTrim, fetTrim, odTrimmer, piBalance, bias, sag, outputLevel;
    Knob rumbling, harsh, gateThreshold, gateRange;      // SIGNAL CLEANER & GATE
    juce::ComboBox osBox;
    std::unique_ptr<ComboAtt> osAtt;
    juce::TextButton internalsButton { "INTERNALS" };
    bool internalsOpen = false;

    // geometry cache (filled in resized)
    std::vector<juce::Rectangle<float>> sectionRects;
    std::vector<juce::String> sectionTitles;
    std::vector<Text> texts;
    juce::Rectangle<float> faceplate, grilleRect, platePlate, internalsRect, cleanerRect;
    juce::Point<float> jackCentre;
    juce::Image tolex, grille;

    static constexpr int kW = 1160, kClosedH = 366, kOpenH = 548;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PlexisOdsEditor)
};
