#include "PluginEditor.h"

using namespace ods::ui;
namespace ids = ods::ids;

namespace
{
const juce::Colour kPlateTop { 0xff0d0d10 }, kPlateBottom { 0xff040405 };
}

// =============================================================================
PlexisOdsEditor::PlexisOdsEditor (PlexisOdsProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    setLookAndFeel (&laf);

    initKnob (volume,   ids::volume);   initKnob (treble, ids::treble);   initKnob (middle, ids::middle);
    initKnob (bass,     ids::bass);     initKnob (odLevel, ids::odLevel); initKnob (odRatio, ids::odRatio);
    initKnob (master,   ids::master);   initKnob (presence, ids::presence);

    initSwitch (bright,   ids::bright,   true);
    initSwitch (deep,     ids::deep,     true);
    initSwitch (rockJazz, ids::rockJazz, false);   // levier haut = Rock
    initSwitch (odSwitch, ids::odOn,     true);
    initSwitch (pabSwitch, ids::pab,     true);
    initSwitch (power50,  ids::power50,  false);   // levier haut = 100 W

    // selecteur d'entree Normal / FET (parametre de type choix)
    inputSwitch.getProperties().set ("leverUpWhenOn", false);   // haut = Normal
    inputSwitch.setClickingTogglesState (true);
    inputAtt = std::make_unique<juce::ParameterAttachment> (*processor.apvts.getParameter (ids::inputSel),
        [this] (float v) { inputSwitch.setToggleState (v > 0.5f, juce::dontSendNotification); });
    inputSwitch.onClick = [this] { inputAtt->setValueAsCompleteGesture (inputSwitch.getToggleState() ? 1.0f : 0.0f); };
    inputAtt->sendInitialUpdate();
    addAndMakeVisible (inputSwitch);

    addAndMakeVisible (powerLed); powerLed.setOn (true);
    addAndMakeVisible (odLed);
    addAndMakeVisible (pabLed);

    // panneau interne
    initKnob (inputTrim, ids::inputTrim, true);  initKnob (fetTrim, ids::fetTrim, true);
    initKnob (odTrimmer, ids::odTrimmer, true);  initKnob (piBalance, ids::piBalance, true);
    initKnob (bias, ids::biasMa, true);          initKnob (sag, ids::sag, true);
    initKnob (outputLevel, ids::outputLevel, true);
    initKnob (rumbling, ids::rumbling, true);    initKnob (harsh, ids::harsh, true);
    initKnob (gateThreshold, ids::gateThresh, true); initKnob (gateRange, ids::gateRange, true);
    osBox.addItemList (juce::StringArray { "2x", "4x", "8x" }, 1);
    osAtt = std::make_unique<ComboAtt> (processor.apvts, ids::oversampling, osBox);
    addChildComponent (osBox);

    internalsButton.onClick = [this] { setInternalsOpen (! internalsOpen); };
    addAndMakeVisible (internalsButton);

    buildTolex();
    setInternalsOpen (false);
    timerCallback();
    startTimerHz (20);
}

PlexisOdsEditor::~PlexisOdsEditor() { setLookAndFeel (nullptr); }

void PlexisOdsEditor::initKnob (Knob& k, const char* id, bool trim)
{
    k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    k.slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    k.slider.setMouseDragSensitivity (200);
    if (trim)
    {
        k.slider.getProperties().set ("style", "trim");
        k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 74, 16);
    }
    else
    {
        k.slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        k.slider.setPopupDisplayEnabled (true, true, this);
    }
    k.att = std::make_unique<SliderAtt> (processor.apvts, id, k.slider);
    addChildComponent (k.slider);
    if (! trim) k.slider.setVisible (true);
}

void PlexisOdsEditor::initSwitch (Sw& s, const char* id, bool leverUpWhenOn)
{
    s.button.getProperties().set ("leverUpWhenOn", leverUpWhenOn);
    s.att = std::make_unique<ButtonAtt> (processor.apvts, id, s.button);
    addAndMakeVisible (s.button);
}

void PlexisOdsEditor::setInternalsOpen (bool open)
{
    internalsOpen = open;
    for (auto* k : { &inputTrim, &fetTrim, &odTrimmer, &piBalance, &bias, &sag, &outputLevel,
                     &rumbling, &harsh, &gateThreshold, &gateRange })
        k->slider.setVisible (open);
    osBox.setVisible (open);
    internalsButton.setButtonText (open ? "INTERNALS  -" : "INTERNALS  +");
    setSize (kW, open ? kOpenH : kClosedH);
}

void PlexisOdsEditor::timerCallback()
{
    odLed.setOn (odSwitch.button.getToggleState());
    pabLed.setOn (pabSwitch.button.getToggleState());
}

// ----------------------------------------------------------------------------- textures
void PlexisOdsEditor::buildTolex()
{
    tolex = juce::Image (juce::Image::RGB, 256, 256, false);
    juce::Random rng (1984);
    for (int y = 0; y < 256; ++y)
        for (int x = 0; x < 256; ++x)
        {
            const int base = 15 + rng.nextInt (9);
            const int v = (rng.nextInt (40) == 0) ? base + 14 : base;     // grain de cuir
            tolex.setPixelAt (x, y, juce::Colour ((juce::uint8) v, (juce::uint8) v, (juce::uint8) (v + 1)));
        }
}

void PlexisOdsEditor::buildGrille (int w, int h)
{
    grille = juce::Image (juce::Image::RGB, w, h, true);
    juce::Graphics g (grille);
    g.fillAll (juce::Colour (0xff09090a));
    for (int y = 0; y < h; y += 3)
        for (int x = 0; x < w; x += 3)
        {
            const bool alt = (((x / 3) + (y / 3)) & 1) != 0;
            g.setColour (alt ? juce::Colour (0xff171719) : juce::Colour (0xff0d0d0e));
            g.fillRect (x, y, 3, 3);
        }
    juce::Random rng (124);
    for (int i = 0; i < w * h / 90; ++i)                                  // paillettes argentees
    {
        g.setColour (juce::Colours::white.withAlpha (0.14f + 0.35f * rng.nextFloat()));
        g.fillRect (rng.nextInt (w), rng.nextInt (h), 1, 1);
    }
}

// ----------------------------------------------------------------------------- layout
void PlexisOdsEditor::label (const juce::String& s, float cx, int y, float size, bool bold, int w)
{
    texts.push_back ({ s, juce::Rectangle<int> ((int) cx - w / 2, y, w, (int) size + 4), size, bold });
}

void PlexisOdsEditor::resized()
{
    texts.clear(); sectionRects.clear(); sectionTitles.clear();

    faceplate = { 24.0f, 22.0f, (float) kW - 48.0f, 214.0f };
    const int secY = 44, secH = 170, knobCy = 114, swCy = 140, nameY = 188;

    auto placeKnob = [&] (Knob& k, float cx) { k.slider.setBounds ((int) cx - 38, knobCy - 38, 76, 76); };
    auto placeSw   = [&] (juce::Component& c, float cx) { c.setBounds ((int) cx - 20, swCy - 32, 40, 64); };

    // ---- sections
    auto section = [&] (float x, float w, const char* t) { sectionRects.push_back ({ x, (float) secY, w, (float) secH }); sectionTitles.push_back (t); };
    section (40, 120, "INPUTS");
    section (170, 440, "PREAMP");
    section (620, 200, "OVERDRIVE");
    section (830, 235, "POWER AMP");

    // ---- INPUTS
    jackCentre = { 72.0f, 118.0f };
    label ("INPUT", 72, nameY);
    placeSw (inputSwitch, 130);
    label ("NORMAL", 130, 94, 9.0f, true, 60);
    label ("FET", 130, 172, 9.0f, true, 60);

    // ---- PREAMP
    placeKnob (volume, 210);  label ("VOLUME", 210, nameY);
    placeSw (bright.button, 272);   label ("BRIGHT", 272, nameY, 10.0f, true, 50);
    placeSw (deep.button, 316);     label ("DEEP", 316, nameY, 10.0f, true, 40);
    placeSw (rockJazz.button, 360); label ("ROCK", 360, 94, 9.0f, true, 44); label ("JAZZ", 360, 172, 9.0f, true, 44);
    placeKnob (treble, 420);  label ("TREBLE", 420, nameY);
    placeKnob (middle, 496);  label ("MIDDLE", 496, nameY);
    placeKnob (bass,   572);  label ("BASS", 572, nameY);

    // ---- OVERDRIVE
    placeKnob (odLevel, 658); label ("LEVEL", 658, nameY);
    placeKnob (odRatio, 734); label ("RATIO", 734, nameY);
    placeSw (odSwitch.button, 796); label ("OD", 796, nameY);
    odLed.setBounds (796 - 14, 65, 28, 28);

    // ---- POWER AMP
    placeKnob (master,   868); label ("MASTER", 868, nameY);
    placeKnob (presence, 944); label ("PRESENCE", 944, nameY, 11.0f, true, 80);
    placeSw (pabSwitch.button, 1002); label ("PAB", 1002, nameY, 11.0f, true, 40);
    pabLed.setBounds (1002 - 14, 65, 28, 28);
    placeSw (power50.button, 1044);
    label ("100W", 1044, 94, 9.0f, true, 44); label ("50W", 1044, 172, 9.0f, true, 44);

    // ---- voyant d'alimentation
    powerLed.setBounds (1095 - 20, 100, 40, 40);
    label ("POWER", 1095, 188, 9.0f, true, 50);

    // ---- grille + plaque logo
    grilleRect = { 24.0f, 250.0f, (float) kW - 48.0f, 96.0f };
    platePlate = juce::Rectangle<float> (0, 0, 320, 58).withCentre ({ grilleRect.getCentreX(), grilleRect.getCentreY() });
    buildGrille ((int) grilleRect.getWidth(), (int) grilleRect.getHeight());
    internalsButton.setBounds ((int) grilleRect.getRight() - 140, (int) grilleRect.getBottom() - 34, 124, 24);

    // ---- tiroir : SIGNAL CLEANER & GATE (gauche) + INTERNALS (droite)
    cleanerRect   = { 24.0f, 360.0f, 400.0f, 170.0f };
    internalsRect = { 436.0f, 360.0f, (float) kW - 436.0f - 24.0f, 170.0f };
    {
        const float cw = (cleanerRect.getWidth() - 24.0f) / 4.0f;
        const char* nm[] = { "RUMBLING", "HARSH", "THRESHOLD", "RANGE" };
        Knob* kk[] = { &rumbling, &harsh, &gateThreshold, &gateRange };
        for (int i = 0; i < 4; ++i)
        {
            const float cx = cleanerRect.getX() + 12.0f + cw * ((float) i + 0.5f);
            label (nm[i], cx, (int) cleanerRect.getY() + 22, 10.0f, true, 90);
            kk[i]->slider.setBounds ((int) cx - 40, (int) cleanerRect.getY() + 46, 80, 90);
        }
        label ("LOW CUT", cleanerRect.getX() + 12.0f + cw * 0.5f, (int) cleanerRect.getBottom() - 22, 8.0f, false, 80);
        label ("HIGH CUT", cleanerRect.getX() + 12.0f + cw * 1.5f, (int) cleanerRect.getBottom() - 22, 8.0f, false, 80);
        label ("NOISE GATE", cleanerRect.getX() + 12.0f + cw * 3.0f, (int) cleanerRect.getBottom() - 22, 8.0f, false, 120);
    }
    const float cellW = (internalsRect.getWidth() - 24.0f) / 8.0f;
    const char* names[] = { "INPUT TRIM", "FET TRIM", "OD TRIMMER", "PI BALANCE", "BIAS", "SAG", "OUTPUT", "OVERSAMPLING" };
    Knob* ks[] = { &inputTrim, &fetTrim, &odTrimmer, &piBalance, &bias, &sag, &outputLevel };
    for (int i = 0; i < 8; ++i)
    {
        const float cx = internalsRect.getX() + 12.0f + cellW * ((float) i + 0.5f);
        label (names[i], cx, (int) internalsRect.getY() + 22, 9.0f, true, (int) cellW);
        if (i < 7) ks[i]->slider.setBounds ((int) cx - 40, (int) internalsRect.getY() + 46, 80, 90);
        else       osBox.setBounds ((int) cx - 36, (int) internalsRect.getY() + 70, 72, 26);
    }
    if (! internalsOpen) texts.erase (std::remove_if (texts.begin(), texts.end(),
        [this] (const Text& t) { return t.r.getY() >= (int) internalsRect.getY(); }), texts.end());
}

// ----------------------------------------------------------------------------- paint
void PlexisOdsEditor::drawSection (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& title)
{
    g.setColour (juce::Colours::white.withAlpha (0.92f));
    g.drawRoundedRectangle (r, 14.0f, 1.6f);
    const auto f = makeFont (12.0f, juce::Font::bold, 0.16f);
    const float tw = juce::GlyphArrangement::getStringWidth (f, title) + 16.0f;
    const juce::Rectangle<float> cut (r.getCentreX() - tw * 0.5f, r.getY() - 8.0f, tw, 16.0f);
    g.setColour (juce::Colour (0xff09090b));
    g.fillRect (cut);
    g.setColour (juce::Colours::white);
    g.setFont (f);
    g.drawText (title, cut.toNearestInt(), juce::Justification::centred);
}

void PlexisOdsEditor::paint (juce::Graphics& g)
{
    // tolex
    g.setTiledImageFill (tolex, 0, 0, 1.0f);
    g.fillAll();

    // facade anodisee
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.fillRoundedRectangle (faceplate.translated (2.0f, 4.0f), 18.0f);
    g.setGradientFill (juce::ColourGradient (kPlateTop, 0, faceplate.getY(), kPlateBottom, 0, faceplate.getBottom(), false));
    g.fillRoundedRectangle (faceplate, 18.0f);
    g.setColour (juce::Colours::white.withAlpha (0.012f));                      // stries de brossage
    for (float y = faceplate.getY() + 2; y < faceplate.getBottom() - 2; y += 2.0f)
        g.drawHorizontalLine ((int) y, faceplate.getX() + 8, faceplate.getRight() - 8);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xffb9b9bf), 0, faceplate.getY(), juce::Colour (0xff3a3a3f), 0, faceplate.getBottom(), false));
    g.drawRoundedRectangle (faceplate, 18.0f, 2.2f);

    for (int i = 0; i < (int) sectionRects.size(); ++i)
        drawSection (g, sectionRects[(size_t) i], sectionTitles[i]);

    // prise jack
    {
        const auto c = jackCentre;
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.fillEllipse (c.x - 17 + 1.5f, c.y - 17 + 2.5f, 34, 34);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xfff4f4f6), c.x - 17, c.y - 17, juce::Colour (0xff66666c), c.x + 17, c.y + 17, false));
        g.fillEllipse (c.x - 17, c.y - 17, 34, 34);
        g.setColour (juce::Colour (0xff1a1a1c));
        g.fillEllipse (c.x - 10, c.y - 10, 20, 20);
        g.setColour (juce::Colour (0xff050506));
        g.fillEllipse (c.x - 6.5f, c.y - 6.5f, 13, 13);
        g.setColour (juce::Colour (0xffbdbdc2));
        g.fillEllipse (c.x - 2.5f, c.y - 2.5f, 5, 5);
    }

    // textes de facade
    for (const auto& t : texts)
    {
        g.setFont (makeFont (t.size, t.bold ? juce::Font::bold : juce::Font::plain, 0.07f));
        g.setColour (juce::Colours::white.withAlpha (0.93f));
        g.drawText (t.s, t.r, juce::Justification::centred);
    }

    // grille + liseres blancs
    {
        juce::Path clip; clip.addRoundedRectangle (grilleRect, 8.0f);
        g.saveState();
        g.reduceClipRegion (clip);
        g.drawImageAt (grille, (int) grilleRect.getX(), (int) grilleRect.getY());
        g.restoreState();
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.drawRoundedRectangle (grilleRect.translated (0, 2.0f), 8.0f, 3.0f);
        g.setColour (juce::Colour (0xfff4f4f2));
        g.drawRoundedRectangle (grilleRect.reduced (1.5f), 8.0f, 3.2f);

        // plaque logo chromee
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.fillRoundedRectangle (platePlate.translated (2.0f, 3.0f), 7.0f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xfff2f2f4), 0, platePlate.getY(), juce::Colour (0xff6e6e74), 0, platePlate.getBottom(), false));
        g.fillRoundedRectangle (platePlate, 7.0f);
        g.setColour (juce::Colour (0xff09090b));
        g.fillRoundedRectangle (platePlate.reduced (3.5f), 5.0f);
        g.setColour (juce::Colours::white);
        g.setFont (makeFont (27.0f, juce::Font::bold | juce::Font::italic, 0.22f));
        g.drawText ("PLEXIS  ODS", platePlate.toNearestInt().withTrimmedBottom (10), juce::Justification::centred);
        g.setColour (juce::Colours::white.withAlpha (0.6f));
        g.setFont (makeFont (8.5f, juce::Font::plain, 0.3f));
        g.drawText ("OVERDRIVE SPECIAL  -  SCHEMATIC 124", platePlate.toNearestInt().withTrimmedTop (36), juce::Justification::centred);
    }

    if (internalsOpen)
    {
        g.setColour (juce::Colour (0xff0b0b0d));
        g.fillRoundedRectangle (cleanerRect, 12.0f);
        g.fillRoundedRectangle (internalsRect, 12.0f);
        drawSection (g, cleanerRect, "SIGNAL CLEANER & GATE");
        drawSection (g, internalsRect, "INTERNAL TRIMPOTS  (SERVICE)");
        for (const auto& t : texts)
            if (t.r.getY() >= (int) internalsRect.getY())
            {
                g.setFont (makeFont (t.size, juce::Font::bold, 0.07f));
                g.setColour (juce::Colours::white.withAlpha (0.8f));
                g.drawText (t.s, t.r, juce::Justification::centred);
            }
    }
}
