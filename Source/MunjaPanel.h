#pragma once

#include "PluginProcessor.h"
#include "LookAndFeel.h"

namespace rz
{
/** MUNJA: the selected pad's FET compressor, drawn as a black rack unit in the style of the classic
    1176-type compressors: big INPUT / OUTPUT knobs, ATTACK and RELEASE, the RATIO buttons (4 / 8 / 12 / 20 / ALL),
    a back-lit VU meter with its METER buttons (GR / IN / OUT / OFF), MIX and the ON / OFF switch; below it the
    advanced row: SC HPF, STEREO (LINK / DUAL / M-S), REVISION (BLUE / BLACK / CLEAN), DRIVE and OVERSAMPLING. */
class MunjaPanel : public juce::Component,
                   private juce::Timer
{
public:
    explicit MunjaPanel (RezalicaProcessor& p);
    ~MunjaPanel() override;
    void paint (juce::Graphics&) override;
    void resized() override;

    /** A knob of the panel: drag up / down (or turn the wheel), double-click = default. */
    struct PanelKnob : public juce::Component, public juce::SettableTooltipClient
    {
        enum Style { big, pointer };
        PanelKnob (Style s, float lo, float hi, float def, int detents = 0) : style (s), minV (lo), maxV (hi), defV (def), steps (detents)
        { getProperties().set ("rzHoldGesture", true); /* touch: no long-press right-click here */ }
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override { setValue (defV); }
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
        {
            const float step = steps > 0 ? (w.deltaY > 0 ? 1.0f : -1.0f) * (maxV - minV) / (float) (steps - 1) : w.deltaY * (maxV - minV) * 0.3f;
            setValue (value + step);
        }
        void setValue (float v, bool notify = true);
        float getValue() const noexcept { return value; }
        float angleFor (float v) const;   // radians, 0 = up
        std::function<void (float)> onChange;
        Style style;
        float minV, maxV, defV, value = 0.0f, dragStartValue = 0.0f;
        int steps;
        float startAngle = -2.4f, endAngle = 2.4f;
    };

    /** A push button with its label and a lamp that lights while it is selected (RATIO, METER). */
    struct RackButton : public juce::Component, public juce::SettableTooltipClient
    {
        explicit RackButton (const juce::String& t) : text (t) {}
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override { down = true; repaint(); }
        void mouseUp (const juce::MouseEvent& e) override
        {
            down = false; repaint();
            if (getLocalBounds().contains (e.getPosition()) && onClick) onClick();
        }
        juce::String text;
        bool selected = false, down = false;
        std::function<void()> onClick;
    };

    /** The ON / OFF bat toggle switch. */
    struct ToggleSwitch : public juce::Component, public juce::SettableTooltipClient
    {
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override { on = ! on; repaint(); if (onChange) onChange (on); }
        bool on = false;
        std::function<void (bool)> onChange;
    };

    /** The back-lit VU meter, -20 .. +3 VU. GR: the gain reduction (0 VU = none); IN / OUT: the level (0 VU = -18 dBFS). */
    struct VuMeter : public juce::Component
    {
        void paint (juce::Graphics&) override;
        float vu = -20.0f;
        bool lit = false;
        int mode = 0;   // 0 = GR, 1 = IN, 2 = OUT, 3 = OFF
    };

private:
    void timerCallback() override;
    void syncFromPad();
    void updateButtons();
    PadMunja& mj();
    juce::Rectangle<float> faceplate() const;
    void renderBackground (juce::Graphics&);
    juce::Image background;

    RezalicaProcessor& processor;
    PanelKnob inputKnob { PanelKnob::big, 0.0f, 10.0f, 3.0f }, outputKnob { PanelKnob::big, 0.0f, 10.0f, 5.0f };
    PanelKnob attackKnob { PanelKnob::pointer, 1.0f, 7.0f, 4.0f }, releaseKnob { PanelKnob::pointer, 1.0f, 7.0f, 4.0f };
    PanelKnob mixKnob { PanelKnob::big, 0.0f, 1.0f, 1.0f };
    // the advanced row
    PanelKnob hpfKnob { PanelKnob::pointer, 0.0f, 1.0f, 0.0f }, stereoKnob { PanelKnob::pointer, 0.0f, 2.0f, 0.0f, 3 };
    PanelKnob revisionKnob { PanelKnob::pointer, 0.0f, 2.0f, 0.0f, 3 }, driveKnob { PanelKnob::pointer, 0.0f, 1.0f, 0.0f };
    PanelKnob oversamplingKnob { PanelKnob::pointer, 0.0f, 2.0f, 1.0f, 3 };
    juce::OwnedArray<RackButton> ratioButtons, meterButtons;
    ToggleSwitch power;
    VuMeter meter;
    int shownPad = -1;
    float needle = -20.0f;
};
} // namespace rz
