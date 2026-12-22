#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "BinaryData.h"

namespace rz::colours
{
// hardware-sampler palette: black panels, red print, silver brushed metal faceplate, cream pads
inline const juce::Colour background { 0xff111214 };
inline const juce::Colour panel { 0xff17181b };
inline const juce::Colour panelLight { 0xff282a2f };
inline const juce::Colour outline { 0xff3b3e44 };
inline const juce::Colour accent { 0xffe0322b };   // hardware red print / LEDs / rocker
inline const juce::Colour accent2 { 0xffffb54a };  // amber
inline const juce::Colour text { 0xfff3efe6 };     // crisp cream silkscreen
inline const juce::Colour dim { 0xff9b9a96 };
inline const juce::Colour silver { 0xffb8bcc2 };   // brushed metal faceplate
inline const juce::Colour silverDark { 0xff8c9199 };
inline const juce::Colour ink { 0xff1b1b1d };      // dark print on the metal faceplate
inline const juce::Colour screen { 0xff0b0f10 };   // the dark edge of the TV screen (menus, DECK)
inline const juce::Colour screenLight { 0xff141b1e }; // the same glass a little further in
inline const juce::Colour padCream { 0xffe6e2d6 }; // rubber pads
inline const juce::Colour ledRed { 0xffff2d2d };
inline const juce::Colour buttonFace { 0xff2d3035 }; // dark gunmetal rocker fallback
} // namespace rz::colours

namespace rz
{
namespace uiAssets
{
inline const juce::Image& rockerRedOff()
{
    static const auto img = juce::ImageCache::getFromMemory (BinaryData::rocker_red_off_png, BinaryData::rocker_red_off_pngSize);
    return img;
}
inline const juce::Image& rockerRedOn()
{
    static const auto img = juce::ImageCache::getFromMemory (BinaryData::rocker_red_on_png, BinaryData::rocker_red_on_pngSize);
    return img;
}
inline const juce::Image& rockerDarkOff()
{
    static const auto img = juce::ImageCache::getFromMemory (BinaryData::rocker_dark_off_png, BinaryData::rocker_dark_off_pngSize);
    return img;
}
inline const juce::Image& rockerDarkOn()
{
    static const auto img = juce::ImageCache::getFromMemory (BinaryData::rocker_dark_on_png, BinaryData::rocker_dark_on_pngSize);
    return img;
}
inline const juce::Image& knobMetal()
{
    static const auto img = juce::ImageCache::getFromMemory (BinaryData::knob_metal_png, BinaryData::knob_metal_pngSize);
    return img;
}
inline const juce::Image& chassisScrew()
{
    static const auto img = juce::ImageCache::getFromMemory (BinaryData::chassis_screw_png, BinaryData::chassis_screw_pngSize);
    return img;
}
inline const juce::Image& metalPlate()
{
    static const auto img = juce::ImageCache::getFromMemory (BinaryData::metal_plate_png, BinaryData::metal_plate_pngSize);
    return img;
}
} // namespace uiAssets

inline bool buttonHasLabelBelow (const juce::Button& b)
{
    if (dynamic_cast<const juce::TextButton*> (&b) == nullptr || b.getButtonText().isEmpty())
        return false;
    return (bool) b.getProperties().getWithDefault ("labelBelow", b.getHeight() >= 30);
}

inline int buttonLabelHeight (const juce::Button& b)
{
    return juce::jlimit (11, 14, juce::roundToInt ((float) b.getHeight() * 0.34f));
}

inline juce::Rectangle<float> rockerSwitchBounds (const juce::Button& b)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f, 0.5f);
    if (buttonHasLabelBelow (b))
    {
        r.removeFromBottom ((float) buttonLabelHeight (b));
        const float maxW = juce::jmax (r.getHeight() * 2.95f, 28.0f);
        if (r.getWidth() > maxW)
            r = r.withSizeKeepingCentre (maxW, r.getHeight());
    }
    return r;
}

class RezalicaLookAndFeel : public juce::LookAndFeel_V4
{
public:
    RezalicaLookAndFeel()
    {
        using namespace colours;
        setColour (juce::ResizableWindow::backgroundColourId, background);
        setColour (juce::DocumentWindow::backgroundColourId, background);
        setColour (juce::TextButton::buttonColourId, buttonFace);
        setColour (juce::TextButton::buttonOnColourId, accent);
        setColour (juce::TextButton::textColourOffId, text);
        setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        setColour (juce::ComboBox::backgroundColourId, screen);
        setColour (juce::ComboBox::outlineColourId, outline);
        setColour (juce::ComboBox::textColourId, text);
        setColour (juce::ComboBox::arrowColourId, accent);
        // drop-down menus: the colour of the TV screen, the row under the mouse in the red of the rockers
        setColour (juce::PopupMenu::backgroundColourId, screen);
        setColour (juce::PopupMenu::textColourId, text);
        setColour (juce::PopupMenu::headerTextColourId, accent2);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, accent);
        setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
        setColour (juce::Label::textColourId, text);
        setColour (juce::Slider::textBoxTextColourId, text);
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::trackColourId, accent);
        setColour (juce::Slider::backgroundColourId, panelLight);
        setColour (juce::Slider::thumbColourId, text);
        setColour (juce::ToggleButton::textColourId, text);
        setColour (juce::ToggleButton::tickColourId, accent);
        setColour (juce::AlertWindow::backgroundColourId, panel);
        setColour (juce::AlertWindow::textColourId, text);
        setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff0d0d0e));
        setColour (juce::TextEditor::textColourId, text);
        setColour (juce::TextEditor::outlineColourId, outline);
        setColour (juce::ListBox::backgroundColourId, panel);
        setColour (juce::ScrollBar::thumbColourId, dim);
    }

    // ---- 3D hardware rocker switches rendered in Blender (matte black bezel + concave red / dark actuator) ----
    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&,
                               bool highlighted, bool down) override
    {
        using namespace colours;
        auto r = rockerSwitchBounds (b);
        const bool on = b.getToggleState();
        const bool redStyle = (bool) b.getProperties().getWithDefault ("rockerRed", false);
        const bool customBg = b.isColourSpecified (juce::TextButton::buttonColourId);
        const bool useRed = redStyle || on || (customBg && b.findColour (juce::TextButton::buttonColourId).getRed() > 140
                                               && b.findColour (juce::TextButton::buttonColourId).getGreen() < 90);
        const bool pressedVisual = on || down;

        // soft chassis contact shadow beneath the switch bezel (light from upper left)
        g.setColour (juce::Colours::black.withAlpha (down ? 0.45f : 0.65f));
        g.fillRoundedRectangle (r.translated (0.8f, down ? 1.0f : 2.0f).reduced (0.5f), 3.0f);

        const auto& sprite = useRed
            ? (pressedVisual ? uiAssets::rockerRedOn() : uiAssets::rockerRedOff())
            : (pressedVisual ? uiAssets::rockerDarkOn() : uiAssets::rockerDarkOff());

        if (sprite.isValid())
        {
            g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
            const float alpha = b.isEnabled() ? 1.0f : 0.52f;
            g.setOpacity (alpha);
            g.drawImage (sprite, r, juce::RectanglePlacement::stretchToFit);

            if (highlighted && b.isEnabled())
            {
                g.setColour (juce::Colours::white.withAlpha (down ? 0.04f : 0.09f));
                g.fillRoundedRectangle (r.reduced (2.5f, 2.0f), 2.5f);
            }
            if (down)
            {
                g.setColour (juce::Colours::black.withAlpha (0.14f));
                g.fillRoundedRectangle (r.reduced (2.0f, 1.5f), 2.5f);
            }
            // tint the molded I-slit on the left edge when a toggle button specifies a non-red LED colour (amber, green, blue)
            if (on && b.getClickingTogglesState() && b.isColourSpecified (juce::TextButton::buttonOnColourId))
            {
                const auto led = b.findColour (juce::TextButton::buttonOnColourId);
                const bool isRedLed = led.getRed() > 180 && led.getGreen() < 90 && led.getBlue() < 90;
                if (! isRedLed)
                {
                    const float lx = r.getX() + r.getWidth() * 0.165f;
                    auto slit = juce::Rectangle<float> (lx - 1.5f, r.getCentreY() - r.getHeight() * 0.14f, 3.0f, r.getHeight() * 0.28f);
                    g.setColour (led.withAlpha (0.50f));
                    g.fillRoundedRectangle (slit.expanded (3.0f, 2.5f), 2.0f);
                    g.setColour (led.brighter (0.45f));
                    g.fillRoundedRectangle (slit, 1.0f);
                }
            }
        }
        else
        {
            g.setColour (useRed ? accent : buttonFace);
            g.fillRoundedRectangle (r, 3.5f);
            g.setColour (juce::Colours::black.withAlpha (0.6f));
            g.drawRoundedRectangle (r, 3.5f, 1.2f);
        }
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool down) override
    {
        using namespace colours;
        if (buttonHasLabelBelow (b))
        {
            // hardware silkscreen legend printed beneath the 3D rocker switch
            const int labelH = buttonLabelHeight (b);
            auto r = b.getLocalBounds().removeFromBottom (labelH);
            const bool onMetal = (bool) b.getProperties().getWithDefault ("onMetal", false);
            const float fontH = juce::jlimit (8.5f, 10.5f, (float) labelH * 0.88f);
            g.setFont (juce::Font (juce::FontOptions (fontH, juce::Font::bold)));

            auto txt = onMetal ? juce::Colour (0xff191a1d) : juce::Colour (0xfff0ebe0);
            auto shd = onMetal ? juce::Colours::white.withAlpha (0.55f) : juce::Colours::black.withAlpha (0.80f);
            if (! b.isEnabled()) { txt = txt.withAlpha (0.42f); shd = shd.withAlpha (0.18f); }

            g.setColour (shd);
            g.drawFittedText (b.getButtonText(), r.translated (0, 1), juce::Justification::centred, 1, 0.72f);
            g.setColour (txt);
            g.drawFittedText (b.getButtonText(), r, juce::Justification::centred, 1, 0.72f);
            return;
        }

        // compact switches (e.g. Mixer M/S): text stays centered on the switch face
        const bool on = b.getToggleState();
        const bool pressedVisual = on || down;
        auto txt = juce::Colour (0xfff6f2e8);
        if (! b.isEnabled()) txt = txt.withAlpha (0.45f);
        g.setFont (getTextButtonFont (b, b.getHeight()));
        auto r = b.getLocalBounds().reduced (3, 1);
        if (pressedVisual) r = r.translated (0, 1);
        g.setColour (juce::Colours::black.withAlpha (b.isEnabled() ? 0.65f : 0.25f));
        g.drawFittedText (b.getButtonText(), r.translated (0, 1), juce::Justification::centred, 1, 0.75f);
        g.setColour (txt);
        g.drawFittedText (b.getButtonText(), r, juce::Justification::centred, 1, 0.75f);
    }

    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        using namespace colours;
        auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) w, (float) h).reduced (0.5f);
        // recessed metal bezel around the dark LCD combo slot
        g.setColour (juce::Colours::black.withAlpha (0.75f));
        g.fillRoundedRectangle (r.translated (0.0f, 1.0f), 3.0f);
        g.setColour (box.findColour (juce::ComboBox::backgroundColourId));
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (juce::Colours::black);
        g.drawRoundedRectangle (r, 3.0f, 1.1f);
        g.setColour (juce::Colours::white.withAlpha (0.14f));
        g.drawHorizontalLine (1, 3.0f, (float) w - 3.0f);
        g.setColour (juce::Colours::white.withAlpha (0.20f));
        g.drawHorizontalLine (h - 1, 3.0f, (float) w - 3.0f);
        juce::Path arrow;
        const float ax = (float) w - 14.0f, ay = (float) h * 0.5f;
        arrow.addTriangle (ax - 4.0f, ay - 2.0f, ax + 4.0f, ay - 2.0f, ax, ay + 3.0f);
        g.setColour (box.findColour (juce::ComboBox::arrowColourId));
        g.fillPath (arrow);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider& slider) override
    {
        using namespace colours;
        auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (2.0f);
        const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto c = bounds.getCentre();
        const float angle = startAngle + pos * (endAngle - startAngle);
        const float arcR = radius - 2.0f;

        // soft room shadow cast down-right (light from upper left)
        {
            const float kr = radius * 0.72f;
            for (int i = 6; i >= 0; --i)
            {
                const float spread = (float) i * 1.4f;
                g.setColour (juce::Colours::black.withAlpha (i == 0 ? 0.65f : 0.12f));
                g.fillEllipse (c.x - kr - spread + 2.5f + (float) i * 0.85f,
                               c.y - kr - spread + 4.0f + (float) i * 1.15f,
                               (kr + spread) * 2.0f, (kr + spread) * 2.0f);
            }
        }

        // recessed metallic scale track
        juce::Path track;
        track.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, startAngle, endAngle, true);
        g.setColour (juce::Colours::black.withAlpha (0.65f));
        g.strokePath (track, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // active value arc (pan/pitch from center, others from left)
        const bool bipolar = (bool) slider.getProperties().getWithDefault ("bipolar", false);
        const float from = bipolar ? (startAngle + endAngle) * 0.5f : startAngle;
        juce::Path value;
        value.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, from, angle, true);
        g.setColour (slider.isEnabled() ? accent : dim);
        g.strokePath (value, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // machined tick dots around the dial
        for (int i = 0; i <= 10; ++i)
        {
            const float a = startAngle + (endAngle - startAngle) * (float) i / 10.0f;
            const auto p = c.getPointOnCircumference (radius - 1.5f, a);
            const bool lit = (bipolar ? (a >= juce::jmin (from, angle) - 0.02f && a <= juce::jmax (from, angle) + 0.02f)
                                      : (a <= angle + 0.02f));
            g.setColour ((lit ? accent.brighter (0.15f) : juce::Colour (0xff6c7078)).withAlpha (slider.isEnabled() ? 0.92f : 0.35f));
            g.fillEllipse (p.x - 1.25f, p.y - 1.25f, 2.5f, 2.5f);
        }

        // Blender Cycles 3D machined brushed metal knob body (static studio lighting from upper left)
        const float knobR = radius * 0.72f;
        const auto& metal = uiAssets::knobMetal();
        if (metal.isValid())
        {
            // knob mesh radius 1.075 inside ortho_scale 2.45 -> sprite diameter * 0.878 fills knobR * 2
            const float imgSize = knobR * 2.26f;
            g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
            g.setOpacity (slider.isEnabled() ? 1.0f : 0.55f);
            g.drawImage (metal, juce::Rectangle<float> (imgSize, imgSize).withCentre (c),
                         juce::RectanglePlacement::centred | juce::RectanglePlacement::onlyReduceInSize
                             | juce::RectanglePlacement::stretchToFit);
        }
        else
        {
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff8a8f96), c.x - knobR * 0.4f, c.y - knobR,
                                                     juce::Colour (0xff2b2e33), c.x + knobR * 0.4f, c.y + knobR, false));
            g.fillEllipse (c.x - knobR, c.y - knobR, knobR * 2.0f, knobR * 2.0f);
        }

        // dynamic rotating machined indicator groove (dark recess + vivid red/cream inlay line)
        const auto xf = juce::AffineTransform::rotation (angle).translated (c.x, c.y);
        juce::Path groove;
        groove.addRoundedRectangle (-1.8f, -knobR * 0.76f, 3.6f, knobR * 0.56f, 1.4f);
        g.setColour (juce::Colours::black.withAlpha (0.78f));
        g.fillPath (groove, xf);

        juce::Path inlay;
        inlay.addRoundedRectangle (-1.0f, -knobR * 0.72f, 2.0f, knobR * 0.48f, 0.9f);
        g.setColour (slider.isEnabled() ? accent.brighter (0.15f) : dim);
        g.fillPath (inlay, xf);

        // tiny bright dot right at the tip of the pointer for instant visual readability
        g.setColour (juce::Colours::white.withAlpha (slider.isEnabled() ? 0.92f : 0.35f));
        juce::Path tip;
        tip.addEllipse (-1.1f, -knobR * 0.73f, 2.2f, 2.2f);
        g.fillPath (tip, xf);
    }

    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override
    {
       #if JUCE_ANDROID || JUCE_IOS
        return juce::Font (juce::FontOptions (juce::jmin (19.0f, (float) buttonHeight * 0.42f), juce::Font::bold));   // (touch: bigger keys)
       #else
        return juce::Font (juce::FontOptions (juce::jmin (12.5f, (float) buttonHeight * 0.46f), juce::Font::bold));
       #endif
    }

    juce::Font getLabelFont (juce::Label& l) override
    {
        return juce::Font (juce::FontOptions (juce::jmin (13.0f, (float) l.getHeight() * 0.85f)));
    }
};

/** A rotary knob with a caption above it. */
class Knob : public juce::Component
{
public:
    explicit Knob (const juce::String& caption)
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 15);
        slider.setWantsKeyboardFocus (false);
        label.setText (caption, juce::dontSendNotification);
        label.setJustificationType (juce::Justification::centred);
        label.setColour (juce::Label::textColourId, colours::text.withAlpha (0.85f));
        addAndMakeVisible (slider);
        addAndMakeVisible (label);
    }

    void resized() override
    {
        auto b = getLocalBounds();
        label.setBounds (b.removeFromTop (15));
        slider.setBounds (b);
    }

    juce::Slider slider;
    juce::Label label;
};

/** Keeps a Rezalica window above the others only while Rezalica is the active program:
    click another program (a browser ...) and the window goes behind it like any other. */
class StayOnTopOfRezalica : private juce::Timer
{
public:
    explicit StayOnTopOfRezalica (juce::TopLevelWindow& w) : window (w) { timerCallback(); startTimerHz (4); }
    ~StayOnTopOfRezalica() override { stopTimer(); }

private:
    void timerCallback() override
    {
        const bool front = juce::Process::isForegroundProcess();
        if (window.isAlwaysOnTop() != front)
            window.setAlwaysOnTop (front);
    }
    juce::TopLevelWindow& window;
};
} // namespace rz
