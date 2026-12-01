#pragma once

#include "PluginProcessor.h"
#include "LookAndFeel.h"

namespace rz
{
/** MUNJA: the selected pad's FET compressor, drawn as a black two-unit rack in the style of the classic
    1176-type compressors.
    Upper unit: INPUT / OUTPUT (scale inf .. 0, with LINK), ATTACK / RELEASE (FAST 7 .. 1 SLOW), the RATIO keys
    (ALL / 20 / 12 / 8 / 4), the back-lit VU meter with its METER keys (GR / IN / OUT), ON / OFF and MIX (DRY .. COMP).
    Lower unit, ADVANCED SIDECHAIN CONTROL: SOURCE (INTERNAL / EXTERNAL pad, SC GAIN), DETECTION MODE, TIME WARP,
    the side-chain EQ (HIGH PASS, BAND, LOW PASS, with its own ON), COLOUR (REVISION, DRIVE, OVERSAMPLING),
    COMPRESSION RANGE and LISTEN. */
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
        enum Style { silver, black };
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

    /** A key in a recessed slot (RATIO, METER): light grey while it is pressed in. */
    struct SlotKey : public juce::Component, public juce::SettableTooltipClient
    {
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override { if (onClick) onClick(); }
        bool selected = false;
        std::function<void()> onClick;
    };

    /** A bat toggle switch (up = on). */
    struct ToggleSwitch : public juce::Component, public juce::SettableTooltipClient
    {
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override { on = ! on; repaint(); if (onChange) onChange (on); }
        bool on = false;
        std::function<void (bool)> onChange;
    };

    /** A small push button that stays in: LINK (the chain icon) and LISTEN (red). */
    struct LatchButton : public juce::Component, public juce::SettableTooltipClient
    {
        enum Look { link, listen };
        explicit LatchButton (Look l) : look (l) {}
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override { on = ! on; repaint(); if (onChange) onChange (on); }
        Look look;
        bool on = false;
        std::function<void (bool)> onChange;
    };

    /** The EXTERNAL side-chain pad: a small plate, click = choose the pad. */
    struct PadChooser : public juce::Component, public juce::SettableTooltipClient
    {
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override { if (onClick) onClick(); }
        int pad = -1;
        bool active = false;
        std::function<void()> onClick;
    };

    /** The back-lit VU meter, -20 .. +3 VU. GR: the gain reduction (0 VU = none); IN / OUT: the level (0 VU = -18 dBFS). */
    struct VuMeter : public juce::Component
    {
        void paint (juce::Graphics&) override;
        float vu = -20.0f;
        bool lit = false;
        int mode = 0;   // 0 = GR, 1 = IN, 2 = OUT
    };

private:
    void timerCallback() override;
    void syncFromPad();
    void updateButtons();
    void choosePad();
    PadMunja& mj();
    juce::Rectangle<float> faceplate() const;
    void renderBackground (juce::Graphics&);
    juce::Image background;

    RezalicaProcessor& processor;
    PanelKnob inputKnob { PanelKnob::silver, 0.0f, 1.0f, 0.5f }, outputKnob { PanelKnob::silver, 0.0f, 1.0f, 0.5f };
    // ATTACK / RELEASE: the knob position 1..7 runs from FAST (7, left) to SLOW (1, right), as printed
    PanelKnob attackKnob { PanelKnob::silver, 1.0f, 7.0f, 4.0f }, releaseKnob { PanelKnob::silver, 1.0f, 7.0f, 4.0f };
    PanelKnob mixKnob { PanelKnob::silver, 0.0f, 1.0f, 1.0f };
    // ADVANCED SIDECHAIN CONTROL
    PanelKnob scGainKnob { PanelKnob::silver, -24.0f, 24.0f, 0.0f }, detectionKnob { PanelKnob::black, 0.0f, 4.0f, 2.0f, 5 };
    PanelKnob timeWarpKnob { PanelKnob::silver, -1.0f, 1.0f, 0.0f };
    PanelKnob hpfKnob { PanelKnob::silver, 0.0f, 1.0f, 0.0f }, bandFreqKnob { PanelKnob::silver, 0.0f, 1.0f, 0.5f };
    PanelKnob bandGainKnob { PanelKnob::silver, -15.0f, 15.0f, 0.0f }, lpfKnob { PanelKnob::silver, 0.0f, 1.0f, 1.0f };
    PanelKnob revisionKnob { PanelKnob::silver, 0.0f, 2.0f, 0.0f, 3 }, driveKnob { PanelKnob::silver, 0.0f, 1.0f, 0.0f };
    PanelKnob oversamplingKnob { PanelKnob::silver, 0.0f, 2.0f, 1.0f, 3 }, rangeKnob { PanelKnob::silver, 0.0f, 6.0f, 0.0f, 7 };
    juce::OwnedArray<SlotKey> ratioKeys, meterKeys;
    ToggleSwitch power, sourceSwitch, eqSwitch;
    LatchButton linkButton { LatchButton::link }, listenButton { LatchButton::listen };
    PadChooser padChooser;
    VuMeter meter;
    int shownPad = -1;
    float needle = -20.0f;
};
} // namespace rz
