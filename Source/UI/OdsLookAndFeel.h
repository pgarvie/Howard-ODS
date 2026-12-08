// =============================================================================
//  PLEXIS ODS - OdsLookAndFeel.h
//  Facade noire anodisee, boutons "chicken-head" blancs, mini-switchs chromes,
//  voyants a cabochon. Tout est dessine en vectoriel (aucune image externe).
// =============================================================================
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace ods::ui
{
inline juce::Font makeFont (float h, int style = juce::Font::plain, float kerning = 0.0f)
{
    juce::Font f (juce::FontOptions (h, style));
    return kerning != 0.0f ? f.withExtraKerningFactor (kerning) : f;
}

// ----------------------------------------------------------------------------- voyant
class JewelLed : public juce::Component
{
public:
    explicit JewelLed (juce::Colour c) : colour (c) { setInterceptsMouseClicks (false, false); }
    void setOn (bool b) { if (b != on) { on = b; repaint(); } }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (2.0f);
        const auto c = r.getCentre();
        const float R = std::min (r.getWidth(), r.getHeight()) * 0.5f;

        if (on)   // halo
        {
            const float H = std::min (R * 2.2f, (float) std::min (getWidth(), getHeight()) * 0.5f);   // reste dans les limites du composant
            g.setGradientFill (juce::ColourGradient (colour.withAlpha (0.45f), c.x, c.y, colour.withAlpha (0.0f), c.x, c.y - H, true));
            g.fillEllipse (c.x - H, c.y - H, H * 2, H * 2);
        }
        // bague chromee
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xfff2f2f2), c.x - R, c.y - R, juce::Colour (0xff6b6b70), c.x + R, c.y + R, false));
        g.fillEllipse (c.x - R, c.y - R, R * 2, R * 2);
        // cabochon
        const float rj = R * 0.74f;
        const auto base = on ? colour.brighter (0.25f) : colour.darker (0.85f);
        g.setGradientFill (juce::ColourGradient (base.brighter (on ? 0.7f : 0.1f), c.x - rj * 0.35f, c.y - rj * 0.4f, base.darker (0.5f), c.x + rj, c.y + rj, true));
        g.fillEllipse (c.x - rj, c.y - rj, rj * 2, rj * 2);
        g.setColour (juce::Colours::white.withAlpha (on ? 0.65f : 0.18f));      // reflet
        g.fillEllipse (c.x - rj * 0.55f, c.y - rj * 0.72f, rj * 0.55f, rj * 0.32f);
    }

private:
    juce::Colour colour;
    bool on = false;
};

// ----------------------------------------------------------------------------- look & feel
class OdsLookAndFeel : public juce::LookAndFeel_V4
{
public:
    OdsLookAndFeel()
    {
        setColour (juce::Slider::textBoxTextColourId, juce::Colours::white.withAlpha (0.85f));
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff111113));
        setColour (juce::ComboBox::textColourId, juce::Colours::white);
        setColour (juce::ComboBox::outlineColourId, juce::Colours::white.withAlpha (0.6f));
        setColour (juce::ComboBox::arrowColourId, juce::Colours::white);
        setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff111113));
        setColour (juce::PopupMenu::textColourId, juce::Colours::white);
        setColour (juce::TextButton::buttonColourId, juce::Colour (0xff101012));
        setColour (juce::TextButton::textColourOffId, juce::Colours::white.withAlpha (0.85f));
        setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    }

    // ---- potentiometres
    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider& s) override
    {
        const auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
        const auto c = bounds.getCentre();
        const float angle = startAngle + pos * (endAngle - startAngle);

        if (s.getProperties()["style"].toString() == "trim")
        {
            const float R = std::min (bounds.getWidth(), bounds.getHeight()) * 0.5f - 2.0f;
            g.setColour (juce::Colours::black.withAlpha (0.6f));
            g.fillEllipse (c.x - R + 1.5f, c.y - R + 2.5f, R * 2, R * 2);
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xffd8d8dc), c.x - R, c.y - R, juce::Colour (0xff55555a), c.x + R, c.y + R, false));
            g.fillEllipse (c.x - R, c.y - R, R * 2, R * 2);
            const float r2 = R * 0.78f;
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3a3a3f), c.x - r2, c.y - r2, juce::Colour (0xff0f0f11), c.x + r2, c.y + r2, false));
            g.fillEllipse (c.x - r2, c.y - r2, r2 * 2, r2 * 2);
            juce::Path p; p.addRoundedRectangle (-1.5f, -R * 0.78f, 3.0f, R * 0.62f, 1.2f);
            g.setColour (juce::Colours::white);
            g.fillPath (p, juce::AffineTransform::rotation (angle).translated (c.x, c.y));
            return;
        }

        const float R = 23.0f;                       // rayon de la tete
        // graduations (11 reperes, flechettes comme sur la face avant de reference)
        for (int i = 0; i <= 10; ++i)
        {
            const float a = startAngle + (float) i / 10.0f * (endAngle - startAngle);
            const bool major = (i == 0 || i == 5 || i == 10);
            const float r0 = R * 1.34f, r1 = R * (major ? 1.62f : 1.50f);
            const float sx = std::sin (a), sy = -std::cos (a);
            g.setColour (juce::Colours::white.withAlpha (major ? 0.95f : 0.7f));
            g.drawLine (c.x + sx * r0, c.y + sy * r0, c.x + sx * r1, c.y + sy * r1, major ? 1.8f : 1.2f);
        }
        drawChickenHead (g, c, R, angle);
    }

    static void drawChickenHead (juce::Graphics& g, juce::Point<float> c, float R, float angle)
    {
        const float rb = R * 0.64f;

        // ombre portee
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.fillEllipse (c.x - rb * 1.12f + 2.0f, c.y - rb * 1.12f + 3.0f, rb * 2.24f, rb * 2.24f);

        // jupe sombre sous le bouton
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3b3b3e), c.x - rb, c.y - rb, juce::Colour (0xff070708), c.x + rb, c.y + rb, false));
        g.fillEllipse (c.x - rb * 1.14f, c.y - rb * 1.14f, rb * 2.28f, rb * 2.28f);

        // corps : disque + bec (pointeur)
        juce::Path body;
        body.addEllipse (-rb, -rb, rb * 2, rb * 2);
        juce::Path beak;
        beak.startNewSubPath (-rb * 0.86f, -rb * 0.30f);
        beak.lineTo (-rb * 0.30f, -R * 1.10f);
        beak.quadraticTo (0.0f, -R * 1.32f, rb * 0.30f, -R * 1.10f);
        beak.lineTo (rb * 0.86f, -rb * 0.30f);
        beak.closeSubPath();
        body.addPath (beak);
        body.setUsingNonZeroWinding (true);

        const auto tf = juce::AffineTransform::rotation (angle).translated (c.x, c.y);
        juce::Path shape (body); shape.applyTransform (tf);

        g.setGradientFill (juce::ColourGradient (juce::Colour (0xfffbfaf4), c.x - R, c.y - R, juce::Colour (0xffbdbbb0), c.x + R, c.y + R, false));
        g.fillPath (shape);
        g.setColour (juce::Colour (0xff8d8b82));
        g.strokePath (shape, juce::PathStrokeType (1.1f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // reflet superieur
        juce::Path hi; hi.addEllipse (-rb * 0.62f, -rb * 0.82f, rb * 1.24f, rb * 0.72f);
        g.setColour (juce::Colours::white.withAlpha (0.55f));
        g.fillPath (hi, juce::AffineTransform::rotation (angle).translated (c.x, c.y));

        // nervure du pointeur
        juce::Path ridge; ridge.addRoundedRectangle (-0.9f, -R * 1.18f, 1.8f, R * 1.18f - rb * 0.2f, 0.8f);
        g.setColour (juce::Colour (0xff6e6c64).withAlpha (0.8f));
        g.fillPath (ridge, tf);

        // vis centrale
        g.setColour (juce::Colour (0xffa9a79d));
        g.fillEllipse (c.x - 2.2f, c.y - 2.2f, 4.4f, 4.4f);
    }

    // ---- mini-switchs chromes
    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool, bool) override
    {
        const auto r = b.getLocalBounds().toFloat();
        const auto c = r.getCentre();
        const bool leverUpWhenOn = ! b.getProperties().contains ("leverUpWhenOn") || (bool) b.getProperties()["leverUpWhenOn"];
        const bool up = (b.getToggleState() == leverUpWhenOn);

        // ecrou hexagonal chrome
        juce::Path hex;
        hex.addPolygon (c, 6, 13.5f, juce::MathConstants<float>::pi / 6.0f);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.fillPath (hex, juce::AffineTransform::translation (1.5f, 2.5f));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xfff7f7f9), c.x - 13, c.y - 13, juce::Colour (0xff6a6a70), c.x + 13, c.y + 13, false));
        g.fillPath (hex);
        g.setColour (juce::Colour (0xff3d3d42));
        g.strokePath (hex, juce::PathStrokeType (0.8f));
        // trou / rondelle
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff202023), c.x, c.y - 8, juce::Colour (0xff0a0a0b), c.x, c.y + 8, false));
        g.fillEllipse (c.x - 8, c.y - 8, 16, 16);

        // levier
        const float dir = up ? -1.0f : 1.0f, len = 23.0f;
        const float tipY = c.y + dir * len;
        juce::Path lever;
        lever.startNewSubPath (c.x - 3.6f, c.y);
        lever.lineTo (c.x - 2.8f, tipY);
        lever.lineTo (c.x + 2.8f, tipY);
        lever.lineTo (c.x + 3.6f, c.y);
        lever.closeSubPath();
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.fillPath (lever, juce::AffineTransform::translation (2.0f, 1.5f));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff5d5d63), c.x - 3.6f, c.y, juce::Colour (0xff5d5d63), c.x + 3.6f, c.y, false));
        {
            auto gr = juce::ColourGradient (juce::Colour (0xff6c6c72), c.x - 3.6f, 0, juce::Colour (0xff6c6c72), c.x + 3.6f, 0, false);
            gr.addColour (0.35, juce::Colour (0xfffdfdfe));
            gr.addColour (0.7, juce::Colour (0xffb9b9be));
            g.setGradientFill (gr);
        }
        g.fillPath (lever);
        // boule du bout
        g.setGradientFill (juce::ColourGradient (juce::Colours::white, c.x - 2.5f, tipY - 2.5f, juce::Colour (0xff75757b), c.x + 4, tipY + 4, true));
        g.fillEllipse (c.x - 4.6f, tipY - 4.6f, 9.2f, 9.2f);

        if (b.hasKeyboardFocus (false))
        {
            g.setColour (juce::Colours::white.withAlpha (0.4f));
            g.drawRoundedRectangle (r.reduced (1.0f), 4.0f, 1.0f);
        }
    }
};

} // namespace ods::ui
