#include "MunjaPanel.h"
#include "BinaryData.h"

namespace rz
{
namespace
{
// a black anodised unit printed in white, with a little gold for the advanced section
const juce::Colour panelBlack (0xff1b1b1d), panelLight (0xff2a2a2d), panelDark (0xff0d0d0f), printWhite (0xffeeeeea),
                   printInk (0xffe9e6dc), gold (0xffd9a441), amber (0xffffc35a);

/** Brushed finish like Rezalica's faceplate: a soft sheen plus fine horizontal hairlines. */
void brushed (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour top, juce::Colour bottom, int seed)
{
    g.setGradientFill (juce::ColourGradient (top, r.getX(), r.getY(), bottom, r.getX(), r.getBottom(), false));
    g.fillRect (r);
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.22f), r.getX() + r.getWidth() * 0.3f, r.getY(),
                                             juce::Colours::transparentWhite, r.getX() + r.getWidth() * 0.75f, r.getBottom(), false));
    g.fillRect (r);
    juce::Random rnd (seed);
    for (float y = r.getY(); y < r.getBottom(); y += 1.0f)
    {
        const float a = rnd.nextFloat() * 0.05f;
        g.setColour ((rnd.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha (a));
        const float x0 = r.getX() + rnd.nextFloat() * r.getWidth() * 0.33f;
        g.fillRect (juce::Rectangle<float> (x0, y, r.getWidth() * (0.5f + rnd.nextFloat() * 0.5f), 1.0f).getIntersection (r));
    }
    // the room light from the upper left: the lower right falls off a little
    g.setGradientFill (juce::ColourGradient (juce::Colours::transparentBlack, r.getX() + r.getWidth() * 0.15f, r.getY(),
                                             juce::Colours::black.withAlpha (0.14f), r.getRight(), r.getBottom(), false));
    g.fillRect (r);
}

/** A polished metal ring (bezel) lit from the upper left. */
void metalRing (juce::Graphics& g, juce::Rectangle<float> outer, float thickness, float corner)
{
    juce::Path ring;
    ring.addRoundedRectangle (outer, corner);
    ring.addRoundedRectangle (outer.reduced (thickness), juce::jmax (0.0f, corner - thickness));
    ring.setUsingNonZeroWinding (false);
    juce::ColourGradient cg (juce::Colour (0xfffbfbf8), outer.getX(), outer.getY(), juce::Colour (0xff505050), outer.getRight(), outer.getBottom(), false);
    cg.addColour (0.22, juce::Colour (0xffcfcfcc));
    cg.addColour (0.45, juce::Colour (0xff8d8d8a));
    cg.addColour (0.62, juce::Colour (0xffe6e6e2));
    cg.addColour (0.8, juce::Colour (0xff6d6d6a));
    g.setGradientFill (cg);
    g.fillPath (ring);
    g.setColour (juce::Colours::white.withAlpha (0.75f));
    g.drawRoundedRectangle (outer.reduced (0.5f), corner, 1.0f);
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.drawRoundedRectangle (outer.reduced (thickness - 0.5f), juce::jmax (0.0f, corner - thickness), 1.0f);
}

/** Positions on the faceplate in the units of a 900 x 400 px front. */
struct Map
{
    juce::Rectangle<float> f;
    juce::Point<float> p (float x, float y) const { return { f.getX() + x * f.getWidth() / 900.0f, f.getY() + y * f.getWidth() / 900.0f }; }
    float u (float px) const { return px * f.getWidth() / 900.0f; }
};

void screw (juce::Graphics& g, juce::Point<float> c, float r)
{
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillEllipse (juce::Rectangle<float> (r * 2.0f + 2.0f, r * 2.0f + 2.0f).withCentre (c.translated (0.8f, 1.2f)));
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xffd9d9d4), c.x - r, c.y - r, juce::Colour (0xff6e6e6a), c.x + r, c.y + r, false));
    g.fillEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c));
    g.setColour (juce::Colour (0xff3a3a38));
    g.drawLine (c.x - r * 0.7f, c.y - r * 0.15f, c.x + r * 0.7f, c.y + r * 0.15f, juce::jmax (1.0f, r * 0.28f));
}

juce::Font boldFont (float h)   { return juce::Font (juce::FontOptions (h, juce::Font::bold)); }
juce::Font plainFont (float h)  { return juce::Font (juce::FontOptions (h)); }

juce::Font scriptFont (float h)
{
    static const juce::Typeface::Ptr script = juce::Typeface::createSystemTypefaceFor (BinaryData::GreatVibesRegular_ttf,
                                                                                      BinaryData::GreatVibesRegular_ttfSize);
    return juce::Font (juce::FontOptions (script).withHeight (h));
}

void centredText (juce::Graphics& g, const juce::String& s, juce::Point<float> c, float w, float h)
{
    g.drawText (s, juce::Rectangle<float> (w, h).withCentre (c), juce::Justification::centred, false);
}
} // namespace

//==============================================================================
float MunjaPanel::PanelKnob::angleFor (float v) const
{
    const float t = maxV > minV ? (v - minV) / (maxV - minV) : 0.0f;
    return startAngle + t * (endAngle - startAngle);
}

void MunjaPanel::PanelKnob::setValue (float v, bool notify)
{
    v = juce::jlimit (minV, maxV, v);
    if (steps > 1)
    {
        const float st = (maxV - minV) / (float) (steps - 1);
        v = minV + std::round ((v - minV) / st) * st;
    }
    if (std::abs (v - value) < 1.0e-6f) return;
    value = v;
    repaint();
    if (notify && onChange) onChange (value);
}

void MunjaPanel::PanelKnob::mouseDown (const juce::MouseEvent&) { dragStartValue = value; }

void MunjaPanel::PanelKnob::mouseDrag (const juce::MouseEvent& e)
{
    const float range = maxV - minV;
    const float delta = (float) (-e.getDistanceFromDragStartY() + e.getDistanceFromDragStartX() * 0.5f) / (steps > 1 ? 40.0f : 180.0f);
    setValue (dragStartValue + delta * range);
}

void MunjaPanel::PanelKnob::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    const auto c = b.getCentre();
    const float a = angleFor (value);
    if (style == big)
    {
        // a big black knob with a fluted skirt and a polished chrome cap, a white line as pointer
        const float r = juce::jmin (b.getWidth(), b.getHeight()) * 0.5f - 2.0f;
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.fillEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c.translated (r * 0.06f, r * 0.12f)));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3a3a3a), c.x, c.y - r, juce::Colour (0xff050505), c.x, c.y + r, false));
        g.fillEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c));
        // flutes around the skirt
        g.setColour (juce::Colours::white.withAlpha (0.07f));
        for (int i = 0; i < 36; ++i)
        {
            const float t = (float) i / 36.0f * juce::MathConstants<float>::twoPi;
            g.drawLine (c.x + std::sin (t) * r * 0.78f, c.y - std::cos (t) * r * 0.78f, c.x + std::sin (t) * r * 0.97f, c.y - std::cos (t) * r * 0.97f, 1.2f);
        }
        // chrome cap
        const float cr = r * 0.52f;
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffe8e8e6), c.x - cr * 0.5f, c.y - cr * 0.7f, juce::Colour (0xff2a2a2a), c.x + cr * 0.6f, c.y + cr, true));
        g.fillEllipse (juce::Rectangle<float> (cr * 2.0f, cr * 2.0f).withCentre (c));
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.6f), c.x - cr * 0.35f, c.y - cr * 0.45f,
                                                 juce::Colours::transparentWhite, c.x - cr * 0.35f + cr * 0.9f, c.y - cr * 0.45f + cr * 0.9f, true));
        g.fillEllipse (juce::Rectangle<float> (cr * 2.0f, cr * 2.0f).withCentre (c));
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.drawEllipse (juce::Rectangle<float> (cr * 2.0f, cr * 2.0f).withCentre (c), 1.0f);
        // metal reflections: a bright arc on the upper-left rim, a faint one lower right
        {
            juce::Path rim;
            rim.addCentredArc (c.x, c.y, r * 0.985f, r * 0.985f, 0.0f, -2.2f, -0.2f, true);
            g.setColour (juce::Colours::white.withAlpha (0.45f));
            g.strokePath (rim, juce::PathStrokeType (juce::jmax (1.2f, r * 0.04f), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            juce::Path rim2;
            rim2.addCentredArc (c.x, c.y, r * 0.985f, r * 0.985f, 0.0f, 1.2f, 2.4f, true);
            g.setColour (juce::Colours::white.withAlpha (0.15f));
            g.strokePath (rim2, juce::PathStrokeType (juce::jmax (1.0f, r * 0.03f)));
            // spun-metal streaks across the chrome cap
            g.saveState();
            juce::Path cap;
            cap.addEllipse (juce::Rectangle<float> (cr * 2.0f, cr * 2.0f).withCentre (c));
            g.reduceClipRegion (cap);
            for (int i = 0; i < 4; ++i)
            {
                const float t = -0.9f + (float) i * 0.5f;
                g.setColour (juce::Colours::white.withAlpha (i == 1 ? 0.55f : 0.25f));
                g.drawLine (c.x - std::cos (t) * cr, c.y - std::sin (t) * cr, c.x + std::cos (t) * cr, c.y + std::sin (t) * cr, cr * (i == 1 ? 0.16f : 0.07f));
            }
            g.restoreState();
            // the cap's bright rim
            g.setGradientFill (juce::ColourGradient (juce::Colours::white, c.x - cr, c.y - cr, juce::Colour (0xff202020), c.x + cr, c.y + cr, false));
            g.drawEllipse (juce::Rectangle<float> (cr * 2.0f, cr * 2.0f).withCentre (c).reduced (0.6f), juce::jmax (1.0f, cr * 0.06f));
        }
        // pointer line on the skirt
        g.setColour (printWhite);
        g.drawLine (c.x + std::sin (a) * r * 0.70f, c.y - std::cos (a) * r * 0.70f, c.x + std::sin (a) * r * 0.97f, c.y - std::cos (a) * r * 0.97f, juce::jmax (2.0f, r * 0.07f));
    }
    else
    {
        // a small black pointer knob (a "chicken head" style bar)
        const float r = juce::jmin (b.getWidth(), b.getHeight()) * 0.5f - 2.0f;
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.fillEllipse (juce::Rectangle<float> (r * 1.6f, r * 1.6f).withCentre (c.translated (1.0f, 2.0f)));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff444444), c.x, c.y - r, juce::Colour (0xff080808), c.x, c.y + r, false));
        g.fillEllipse (juce::Rectangle<float> (r * 1.6f, r * 1.6f).withCentre (c));
        juce::Path bar;
        bar.addRoundedRectangle (-r * 0.22f, -r, r * 0.44f, r * 2.0f, r * 0.2f);
        bar.applyTransform (juce::AffineTransform::rotation (a).translated (c));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff4a4a4a), c.x - r, c.y - r, juce::Colour (0xff0a0a0a), c.x + r, c.y + r, false));
        g.fillPath (bar);
        g.setColour (printWhite);
        g.drawLine (c.x + std::sin (a) * r * 0.35f, c.y - std::cos (a) * r * 0.35f, c.x + std::sin (a) * r * 0.92f, c.y - std::cos (a) * r * 0.92f, juce::jmax (1.5f, r * 0.12f));
        juce::Path rim;
        rim.addCentredArc (c.x, c.y, r * 0.78f, r * 0.78f, 0.0f, -2.2f, -0.2f, true);
        g.setColour (juce::Colours::white.withAlpha (0.6f));
        g.strokePath (rim, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (juce::Colours::white.withAlpha (0.25f));
        g.drawEllipse (juce::Rectangle<float> (r * 1.6f, r * 1.6f).withCentre (c).reduced (1.0f), 1.0f);
    }
}

//==============================================================================
void MunjaPanel::ToggleSwitch::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    const auto c = b.getCentre();
    const float w = b.getWidth();
    // the round chrome nut and the bat lever (up = ON)
    const float nut = w * 0.36f;
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xffeeeeea), c.x - nut, c.y - nut, juce::Colour (0xff5a5a58), c.x + nut, c.y + nut, false));
    g.fillEllipse (juce::Rectangle<float> (nut * 2.0f, nut * 2.0f).withCentre (c));
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.drawEllipse (juce::Rectangle<float> (nut * 2.0f, nut * 2.0f).withCentre (c), 1.0f);
    const float len = b.getHeight() * 0.42f, bw = w * 0.16f;
    const float dir = on ? -1.0f : 1.0f;
    juce::Path bat;
    bat.startNewSubPath (c.x - bw * 0.5f, c.y);
    bat.lineTo (c.x - bw * 0.75f, c.y + dir * len);
    bat.lineTo (c.x + bw * 0.75f, c.y + dir * len);
    bat.lineTo (c.x + bw * 0.5f, c.y);
    bat.closeSubPath();
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xfffafaf8), c.x - bw, c.y, juce::Colour (0xff7a7a78), c.x + bw, c.y, false));
    g.fillPath (bat);
    g.fillEllipse (juce::Rectangle<float> (bw * 1.7f, bw * 1.7f).withCentre ({ c.x, c.y + dir * len }));
    g.setColour (juce::Colours::black.withAlpha (0.4f));
    g.strokePath (bat, juce::PathStrokeType (0.8f));
}

//==============================================================================
void MunjaPanel::RackButton::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat().reduced (1.0f);
    // the lamp on the left, the cap on the right
    const float lampD = juce::jmin (b.getHeight() * 0.42f, b.getWidth() * 0.18f);
    const auto lc = juce::Point<float> (b.getX() + lampD * 0.7f, b.getCentreY());
    g.setColour (juce::Colours::black.withAlpha (0.7f));
    g.fillEllipse (juce::Rectangle<float> (lampD * 1.3f, lampD * 1.3f).withCentre (lc));
    if (selected)
    {
        g.setGradientFill (juce::ColourGradient (juce::Colour (0x88ff5a2a), lc.x, lc.y, juce::Colour (0x00ff5a2a), lc.x + lampD * 1.6f, lc.y, true));
        g.fillEllipse (juce::Rectangle<float> (lampD * 3.2f, lampD * 3.2f).withCentre (lc));
    }
    g.setGradientFill (juce::ColourGradient (selected ? juce::Colour (0xffffa080) : juce::Colour (0xff5a1a10), lc.x - lampD * 0.2f, lc.y - lampD * 0.3f,
                                             selected ? juce::Colour (0xffd0200c) : juce::Colour (0xff200805), lc.x + lampD * 0.5f, lc.y + lampD * 0.5f, true));
    g.fillEllipse (juce::Rectangle<float> (lampD, lampD).withCentre (lc));

    auto cap = b.withTrimmedLeft (lampD * 1.6f);
    const float corner = cap.getHeight() * 0.14f;
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.fillRoundedRectangle (cap.translated (0.0f, down ? 0.5f : 1.5f), corner);
    if (down) cap = cap.translated (0.0f, 1.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xfff4f2ec), cap.getX(), cap.getY(), juce::Colour (0xffb9b6ad), cap.getX(), cap.getBottom(), false));
    g.fillRoundedRectangle (cap, corner);
    g.setColour (juce::Colours::white.withAlpha (0.8f));
    g.drawLine (cap.getX() + corner, cap.getY() + 0.8f, cap.getRight() - corner, cap.getY() + 0.8f, 1.0f);
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.drawRoundedRectangle (cap, corner, 1.0f);
    g.setColour (juce::Colour (0xff1a1a1a));
    g.setFont (boldFont (cap.getHeight() * 0.56f));
    g.drawText (text, cap, juce::Justification::centred, false);
}

//==============================================================================
void MunjaPanel::VuMeter::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    const float w = b.getWidth(), h = b.getHeight();
    b = b.reduced (2.0f);
    for (int i = 4; i >= 1; --i)
    {
        g.setColour (juce::Colours::black.withAlpha (0.12f));
        g.fillRoundedRectangle (b.translated ((float) i * 0.7f, (float) i * 1.2f), w * 0.04f);
    }
    g.setColour (juce::Colour (0xff050505));
    g.fillRoundedRectangle (b, w * 0.04f);
    metalRing (g, b, juce::jmax (3.0f, w * 0.03f), w * 0.04f);
    auto face = b.reduced (w * 0.055f, h * 0.07f);

    // the back-lit face: warm amber when MUNJA is on, dark when it is off
    g.setColour (juce::Colours::black);
    g.fillRect (face.expanded (2.0f));
    if (lit)
    {
        juce::ColourGradient cg (juce::Colour (0xffffe3a0), face.getCentreX(), face.getY() + face.getHeight() * 0.55f,
                                 juce::Colour (0xffd9861c), face.getX(), face.getY(), true);
        g.setGradientFill (cg);
    }
    else
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff6a5a3a), face.getCentreX(), face.getY() + face.getHeight() * 0.55f,
                                                 juce::Colour (0xff2e2618), face.getX(), face.getY(), true));
    g.fillRect (face);

    const float radius = face.getWidth() * 0.78f;
    const auto pivot = juce::Point<float> (face.getCentreX(), face.getY() + face.getHeight() * 0.3f + radius);
    const float aLeft = -0.62f, aRight = 0.62f;
    // the real VU scale: positions follow the voltage, so -20 .. -10 is squeezed on the left
    auto pos = [] (float db) { const float lo = std::pow (10.0f, -20.0f / 20.0f), hi = std::pow (10.0f, 3.0f / 20.0f);
                               return (std::pow (10.0f, juce::jlimit (-20.0f, 3.0f, db) / 20.0f) - lo) / (hi - lo); };
    auto angleFor = [&] (float db) { return aLeft + (aRight - aLeft) * pos (db); };
    const juce::Colour ink (0xff1b1408), red (0xffc8240e);
    g.saveState();
    g.reduceClipRegion (face.toNearestInt());
    {
        juce::Path arcBlack, arcRed;
        arcBlack.addCentredArc (pivot.x, pivot.y, radius * 0.86f, radius * 0.86f, 0.0f, aLeft, angleFor (0.0f), true);
        arcRed.addCentredArc (pivot.x, pivot.y, radius * 0.86f, radius * 0.86f, 0.0f, angleFor (0.0f), aRight, true);
        g.setColour (ink);
        g.strokePath (arcBlack, juce::PathStrokeType (1.4f));
        g.setColour (red);
        g.strokePath (arcRed, juce::PathStrokeType (face.getHeight() * 0.045f));
    }
    for (float db : { -20.0f, -10.0f, -7.0f, -5.0f, -3.0f, -2.0f, -1.0f, 0.0f, 1.0f, 2.0f, 3.0f })
    {
        const float a = angleFor (db);
        const float r0 = radius * 0.86f, r1 = radius * 0.95f;
        g.setColour (db > 0.0f ? red : ink);
        g.drawLine (pivot.x + std::sin (a) * r0, pivot.y - std::cos (a) * r0, pivot.x + std::sin (a) * r1, pivot.y - std::cos (a) * r1, 1.4f);
        if (db < -2.5f || db == 0.0f || db > 2.5f) // (-2, -1, +1, +2 only as ticks: no room for their numbers)
        {
            g.setFont (boldFont (face.getHeight() * 0.1f));
            centredText (g, (db > 0.0f ? "+" : "") + juce::String ((int) db), { pivot.x + std::sin (a) * radius * 1.02f, pivot.y - std::cos (a) * radius * 1.02f },
                         face.getWidth() * 0.12f, face.getHeight() * 0.12f);
        }
    }
    g.setColour (ink);
    g.setFont (boldFont (face.getHeight() * 0.16f));
    centredText (g, "VU", { face.getCentreX(), face.getY() + face.getHeight() * 0.56f }, face.getWidth() * 0.3f, face.getHeight() * 0.18f);
    g.setFont (boldFont (face.getHeight() * 0.085f));
    static const char* modeName[4] { "GAIN REDUCTION", "INPUT", "OUTPUT", "" };
    centredText (g, modeName[juce::jlimit (0, 3, mode)], { face.getCentreX(), face.getY() + face.getHeight() * 0.7f }, face.getWidth(), face.getHeight() * 0.1f);
    // the needle and its shadow
    const float a = angleFor (vu);
    g.setColour (juce::Colours::black.withAlpha (0.25f));
    g.drawLine (pivot.x + std::sin (a) * radius * 0.5f + 2.0f, pivot.y - std::cos (a) * radius * 0.5f + 3.0f,
                pivot.x + std::sin (a) * radius * 0.97f + 2.0f, pivot.y - std::cos (a) * radius * 0.97f + 3.0f, 1.6f);
    g.setColour (juce::Colour (0xff111111));
    g.drawLine (pivot.x + std::sin (a) * radius * 0.5f, pivot.y - std::cos (a) * radius * 0.5f,
                pivot.x + std::sin (a) * radius * 0.97f, pivot.y - std::cos (a) * radius * 0.97f, 1.6f);
    // the pivot's black cover at the bottom
    {
        auto cover = face.withTop (face.getBottom() - face.getHeight() * 0.17f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2a2a2a), cover.getX(), cover.getY(), juce::Colour (0xff060606), cover.getX(), cover.getBottom(), false));
        g.fillRect (cover);
        g.setColour (juce::Colours::white.withAlpha (0.25f));
        g.drawLine (cover.getX(), cover.getY() + 0.5f, cover.getRight(), cover.getY() + 0.5f, 1.0f);
        g.setColour (printWhite.withAlpha (0.8f));
        g.setFont (boldFont (cover.getHeight() * 0.42f).withExtraKerningFactor (0.12f));
        g.drawText ("MUNJA", cover, juce::Justification::centred, false);
    }
    // the glass: a soft glare on top and two slanted streaks
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.35f), face.getX(), face.getY(),
                                             juce::Colours::transparentWhite, face.getX(), face.getY() + face.getHeight() * 0.4f, false));
    g.fillRect (face.withHeight (face.getHeight() * 0.4f));
    juce::Path streak;
    streak.startNewSubPath (face.getX() + face.getWidth() * 0.66f, face.getY());
    streak.lineTo (face.getX() + face.getWidth() * 0.78f, face.getY());
    streak.lineTo (face.getX() + face.getWidth() * 0.5f, face.getBottom());
    streak.lineTo (face.getX() + face.getWidth() * 0.42f, face.getBottom());
    streak.closeSubPath();
    g.setColour (juce::Colours::white.withAlpha (0.16f));
    g.fillPath (streak);
    // inner shadow along the top and left: the face sits behind the bezel
    g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.5f), face.getX(), face.getY(),
                                             juce::Colours::transparentBlack, face.getX(), face.getY() + face.getHeight() * 0.12f, false));
    g.fillRect (face);
    g.restoreState();
    g.setColour (juce::Colours::white.withAlpha (0.4f));
    g.drawLine (face.getX(), face.getBottom() + 0.5f, face.getRight(), face.getBottom() + 0.5f, 1.0f);
}

//==============================================================================
MunjaPanel::MunjaPanel (RezalicaProcessor& p) : processor (p)
{
    for (auto* k : { &inputKnob, &outputKnob, &attackKnob, &releaseKnob, &mixKnob, &hpfKnob, &stereoKnob, &revisionKnob, &driveKnob, &oversamplingKnob })
        addAndMakeVisible (*k);
    attackKnob.startAngle = releaseKnob.startAngle = -2.3f;
    attackKnob.endAngle = releaseKnob.endAngle = 2.3f;
    hpfKnob.startAngle = driveKnob.startAngle = -2.3f;
    hpfKnob.endAngle = driveKnob.endAngle = 2.3f;
    for (auto* k : { &stereoKnob, &revisionKnob, &oversamplingKnob }) { k->startAngle = -1.0f; k->endAngle = 1.0f; }

    inputKnob.setTooltip ("INPUT: drives the pad into the FET stage (fixed threshold) - more INPUT = more compression and more colour. Double-click: default");
    outputKnob.setTooltip ("OUTPUT: make-up gain after the compression (5 = 0 dB). Double-click: default");
    attackKnob.setTooltip ("ATTACK: 1 = 800 us .. 7 = 20 us (like the original: clockwise is FASTER)");
    releaseKnob.setTooltip ("RELEASE: 1 = 1.1 s .. 7 = 50 ms (clockwise is FASTER); a little slower after heavy compression");
    mixKnob.setTooltip ("MIX: DRY .. WET - blend the untouched pad with the compressed one (parallel compression). Double-click: all WET");
    hpfKnob.setTooltip ("SC HPF: a high-pass filter in the detector only (OFF, 20 .. 500 Hz) - the kick / bass no longer pump the whole pad");
    stereoKnob.setTooltip ("STEREO: LINK = one gain for both sides; DUAL = left and right compress on their own; M-S = mid and side compress on their own");
    revisionKnob.setTooltip ("REVISION: BLUE = the early, aggressive unit (more harmonics); BLACK = the later, cleaner one; CLEAN = no colour (only DRIVE)");
    driveKnob.setTooltip ("DRIVE: extra harmonic saturation of the FET stage");
    oversamplingKnob.setTooltip ("OVERSAMPLING: 1x / 2x / 4x for the compressor and its saturation - less aliasing at fast settings, more CPU");

    inputKnob.onChange        = [this] (float v) { mj().input = v; };
    outputKnob.onChange       = [this] (float v) { mj().output = v; };
    attackKnob.onChange       = [this] (float v) { mj().attack = v; };
    releaseKnob.onChange      = [this] (float v) { mj().release = v; };
    mixKnob.onChange          = [this] (float v) { mj().mix = v; };
    hpfKnob.onChange          = [this] (float v) { mj().scHpf = v; };
    stereoKnob.onChange       = [this] (float v) { mj().stereo = juce::roundToInt (v); };
    revisionKnob.onChange     = [this] (float v) { mj().revision = juce::roundToInt (v); };
    driveKnob.onChange        = [this] (float v) { mj().drive = v; };
    oversamplingKnob.onChange = [this] (float v) { mj().oversampling = juce::roundToInt (v); };

    const char* ratios[5] { "4", "8", "12", "20", "ALL" };
    const char* ratioTips[5] { "RATIO 4:1 - the gentlest, lowest threshold", "RATIO 8:1", "RATIO 12:1",
                               "RATIO 20:1 - peak limiting", "ALL (all buttons in): the famous aggressive mode - a hard, overshooting curve, "
                               "the hit comes through, it pumps and distorts" };
    for (int i = 0; i < 5; ++i)
    {
        auto* b = ratioButtons.add (new RackButton (ratios[i]));
        b->setTooltip (ratioTips[i]);
        b->onClick = [this, i] { mj().ratio = i; updateButtons(); };
        addAndMakeVisible (b);
    }
    const char* meters[4] { "GR", "IN", "OUT", "OFF" };
    const char* meterTips[4] { "METER: gain reduction", "METER: the level going in", "METER: the level coming out", "METER: off" };
    for (int i = 0; i < 4; ++i)
    {
        auto* b = meterButtons.add (new RackButton (meters[i]));
        b->setTooltip (meterTips[i]);
        b->onClick = [this, i] { mj().meter = i; updateButtons(); };
        addAndMakeVisible (b);
    }
    addAndMakeVisible (power);
    addAndMakeVisible (meter);
    power.setTooltip ("ON / OFF: MUNJA on the selected pad");
    power.onChange = [this] (bool on) { processor.setMunjaOn (processor.selectedPad.load(), on); repaint(); };
    syncFromPad();
    startTimerHz (30);
}

MunjaPanel::~MunjaPanel() { stopTimer(); }

PadMunja& MunjaPanel::mj() { return processor.getEngine().getPad (juce::jlimit (0, numPads - 1, processor.selectedPad.load())).munja; }

void MunjaPanel::updateButtons()
{
    auto& m = mj();
    for (int i = 0; i < ratioButtons.size(); ++i) { ratioButtons[i]->selected = m.ratio.load() == i; ratioButtons[i]->repaint(); }
    for (int i = 0; i < meterButtons.size(); ++i) { meterButtons[i]->selected = m.meter.load() == i; meterButtons[i]->repaint(); }
    meter.mode = m.meter.load();
    meter.repaint();
}

void MunjaPanel::syncFromPad()
{
    shownPad = processor.selectedPad.load();
    auto& m = mj();
    inputKnob.setValue (m.input.load(), false);
    outputKnob.setValue (m.output.load(), false);
    attackKnob.setValue (m.attack.load(), false);
    releaseKnob.setValue (m.release.load(), false);
    mixKnob.setValue (m.mix.load(), false);
    hpfKnob.setValue (m.scHpf.load(), false);
    stereoKnob.setValue ((float) m.stereo.load(), false);
    revisionKnob.setValue ((float) m.revision.load(), false);
    driveKnob.setValue (m.drive.load(), false);
    oversamplingKnob.setValue ((float) m.oversampling.load(), false);
    power.on = m.on.load();
    power.repaint();
    updateButtons();
    repaint();
}

void MunjaPanel::timerCallback()
{
    if (processor.selectedPad.load() != shownPad || power.on != mj().on.load())
        syncFromPad();
    auto& m = mj();
    const bool on = m.on.load();
    const int mode = m.meter.load();
    float target = -20.0f;
    const float inPk = processor.takeMunjaPeak (shownPad, false), outPk = processor.takeMunjaPeak (shownPad, true);
    if (on)
    {
        if (mode == 0)      target = -processor.getMunjaReduction (shownPad);
        else if (mode == 1) target = juce::Decibels::gainToDecibels (inPk, -60.0f) + 18.0f;
        else if (mode == 2) target = juce::Decibels::gainToDecibels (outPk, -60.0f) + 18.0f;
    }
    target = juce::jlimit (-21.0f, 3.5f, target);
    // VU ballistics: about 300 ms both ways (a little quicker up for GR, as the FET's meter)
    needle += (target - needle) * (target > needle ? 0.3f : 0.2f);
    if (meter.lit != on || std::abs (needle - meter.vu) > 0.02f) { meter.lit = on; meter.vu = needle; meter.repaint(); }
}

juce::Rectangle<float> MunjaPanel::faceplate() const
{
    // the unit keeps its shape (900 : 400) and sits in the middle of the panel
    auto area = getLocalBounds().toFloat().reduced (8.0f);
    const float aspect = 900.0f / 400.0f;
    float w = area.getWidth(), h = w / aspect;
    if (h > area.getHeight()) { h = area.getHeight(); w = h * aspect; }
    return juce::Rectangle<float> (w, h).withCentre (area.getCentre());
}

void MunjaPanel::resized()
{
    background = {};
    const Map m { faceplate() };
    auto at = [&] (juce::Component& c, float x, float y, float sizePx)
    {
        const float s = m.u (sizePx);
        c.setBounds (juce::Rectangle<float> (s, s).withCentre (m.p (x, y)).toNearestInt());
    };
    at (inputKnob, 126.0f, 128.0f, 80.0f);
    at (outputKnob, 262.0f, 128.0f, 80.0f);
    at (attackKnob, 360.0f, 84.0f, 38.0f);
    at (releaseKnob, 360.0f, 184.0f, 38.0f);
    for (int i = 0; i < ratioButtons.size(); ++i)
        ratioButtons[i]->setBounds (juce::Rectangle<float> (m.u (62.0f), m.u (28.0f)).withCentre (m.p (437.0f, 62.0f + 34.0f * (float) i)).toNearestInt());
    meter.setBounds (juce::Rectangle<float> (m.u (186.0f), m.u (142.0f)).withCentre (m.p (568.0f, 116.0f)).toNearestInt());
    power.setBounds (juce::Rectangle<float> (m.u (26.0f), m.u (40.0f)).withCentre (m.p (568.0f, 218.0f)).toNearestInt());
    for (int i = 0; i < meterButtons.size(); ++i)
        meterButtons[i]->setBounds (juce::Rectangle<float> (m.u (62.0f), m.u (28.0f)).withCentre (m.p (697.0f, 75.0f + 34.0f * (float) i)).toNearestInt());
    at (mixKnob, 785.0f, 128.0f, 78.0f);
    // the advanced row
    at (hpfKnob, 150.0f, 330.0f, 40.0f);
    at (stereoKnob, 268.0f, 330.0f, 40.0f);
    at (revisionKnob, 386.0f, 330.0f, 40.0f);
    at (driveKnob, 504.0f, 330.0f, 40.0f);
    at (oversamplingKnob, 622.0f, 330.0f, 40.0f);
}

void MunjaPanel::renderBackground (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff0b0f10));
    const auto f = faceplate();
    const Map m { f };

    // rack ears with their mounting slots
    const float earW = m.u (48.0f);
    for (int side = 0; side < 2; ++side)
    {
        auto ear = side == 0 ? f.withWidth (earW) : f.withLeft (f.getRight() - earW);
        brushed (g, ear, juce::Colour (0xff3a3a3d), juce::Colour (0xff1c1c1e), 77 + side);
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.drawRect (ear, 1.0f);
        for (float y : { 0.14f, 0.5f, 0.86f })
        {
            auto slot = juce::Rectangle<float> (earW * 0.5f, f.getHeight() * 0.05f)
                            .withCentre ({ side == 0 ? ear.getX() + earW * 0.42f : ear.getRight() - earW * 0.42f, f.getY() + f.getHeight() * y });
            g.setColour (juce::Colour (0xff0b0f10));
            g.fillRoundedRectangle (slot, slot.getHeight() * 0.5f);
        }
    }
    // the main front and the advanced section below it
    auto front = f.reduced (earW * 0.8f, 0.0f);
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.fillRect (front.translated (0.0f, m.u (4.0f)));
    auto top = front.withHeight (m.u (262.0f));
    auto bottom = front.withTop (top.getBottom() + m.u (8.0f));
    brushed (g, top, panelLight, panelBlack, 1234);
    brushed (g, bottom, panelBlack, panelDark, 4321);
    for (auto r : { top, bottom })
    {
        g.setColour (juce::Colours::white.withAlpha (0.18f));
        g.drawLine (r.getX(), r.getY() + 1.0f, r.getRight(), r.getY() + 1.0f, 1.0f);
        g.setColour (juce::Colours::black.withAlpha (0.7f));
        g.drawRect (r, 1.0f);
    }
    // screws in the four corners of each section
    for (auto r : { top, bottom })
        for (float x : { r.getX() + m.u (14.0f), r.getRight() - m.u (14.0f) })
            for (float y : { r.getY() + m.u (14.0f), r.getBottom() - m.u (14.0f) })
                screw (g, { x, y }, m.u (5.0f));

    // the name: a lightning bolt and MUNJA, the model line under the meter
    {
        const auto c = m.p (568.0f, 26.0f);
        juce::Path bolt;
        const float s = m.u (1.0f);
        bolt.startNewSubPath (c.x - 52 * s, c.y - 12 * s);
        bolt.lineTo (c.x - 62 * s, c.y + 2 * s);
        bolt.lineTo (c.x - 55 * s, c.y + 2 * s);
        bolt.lineTo (c.x - 62 * s, c.y + 14 * s);
        bolt.lineTo (c.x - 46 * s, c.y - 3 * s);
        bolt.lineTo (c.x - 53 * s, c.y - 3 * s);
        bolt.lineTo (c.x - 46 * s, c.y - 12 * s);
        bolt.closeSubPath();
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffffe9a0), c.x - 60 * s, c.y - 12 * s, gold, c.x - 46 * s, c.y + 14 * s, false));
        g.fillPath (bolt);
        g.setColour (printInk);
        g.setFont (boldFont (m.u (24.0f)).withExtraKerningFactor (0.18f));
        g.drawText ("MUNJA", juce::Rectangle<float> (m.u (150.0f), m.u (28.0f)).withCentre (c.translated (m.u (16.0f), 0.0f)), juce::Justification::centred, false);
    }
    g.setColour (printInk.withAlpha (0.85f));
    g.setFont (boldFont (m.u (10.5f)).withExtraKerningFactor (0.1f));
    centredText (g, "FET COMPRESSOR  -  PEAK LIMITER", m.p (568.0f, 248.0f), m.u (240.0f), m.u (14.0f));
    g.setFont (plainFont (m.u (9.5f)));
    centredText (g, "OFF", m.p (595.0f, 230.0f), m.u (30.0f), m.u (12.0f));
    centredText (g, "ON", m.p (595.0f, 205.0f), m.u (30.0f), m.u (12.0f));

    // big knobs: INPUT / OUTPUT 0 .. 10, MIX DRY .. WET
    auto bigScale = [&] (PanelKnob& k, const juce::String& title, const juce::StringArray& labels, int dots)
    {
        const auto c = k.getBounds().toFloat().getCentre();
        const float r = k.getWidth() * 0.5f;
        g.setColour (printInk);
        for (int i = 0; i < dots; ++i)
        {
            const float v = k.minV + (k.maxV - k.minV) * (float) i / (float) (dots - 1);
            const float a = k.angleFor (v);
            g.fillEllipse (juce::Rectangle<float> (m.u (3.2f), m.u (3.2f)).withCentre ({ c.x + std::sin (a) * r * 1.16f, c.y - std::cos (a) * r * 1.16f }));
        }
        g.setFont (plainFont (m.u (12.0f)));
        for (int i = 0; i < labels.size(); ++i)
        {
            const float v = k.minV + (k.maxV - k.minV) * (float) i / (float) (labels.size() - 1);
            const float a = k.angleFor (v);
            centredText (g, labels[i], { c.x + std::sin (a) * r * 1.42f, c.y - std::cos (a) * r * 1.42f }, m.u (36.0f), m.u (14.0f));
        }
        g.setFont (boldFont (m.u (14.0f)).withExtraKerningFactor (0.06f));
        centredText (g, title, { c.x, c.y + r * 1.72f }, m.u (110.0f), m.u (16.0f));
    };
    bigScale (inputKnob, "INPUT", { "0", "2", "4", "6", "8", "10" }, 11);
    bigScale (outputKnob, "OUTPUT", { "0", "2", "4", "6", "8", "10" }, 11);
    bigScale (mixKnob, "MIX", { "DRY", "", "50", "", "WET" }, 9);

    // small knobs with their numbers / marks
    auto smallScale = [&] (PanelKnob& k, const juce::String& title, const juce::StringArray& marks, bool titleAbove, float markFont)
    {
        const auto c = k.getBounds().toFloat().getCentre();
        const float r = k.getWidth() * 0.5f;
        g.setColour (printInk);
        g.setFont (boldFont (m.u (12.0f)).withExtraKerningFactor (0.05f));
        centredText (g, title, { c.x, titleAbove ? c.y - r * 1.9f : c.y + r * 1.75f }, m.u (120.0f), m.u (14.0f));
        g.setFont (plainFont (m.u (markFont)));
        for (int i = 0; i < marks.size(); ++i)
        {
            const float v = marks.size() > 1 ? k.minV + (k.maxV - k.minV) * (float) i / (float) (marks.size() - 1) : k.minV;
            const float a = k.angleFor (v);
            g.fillEllipse (juce::Rectangle<float> (m.u (2.6f), m.u (2.6f)).withCentre ({ c.x + std::sin (a) * r * 1.2f, c.y - std::cos (a) * r * 1.2f }));
            centredText (g, marks[i], { c.x + std::sin (a) * r * 1.75f, c.y - std::cos (a) * r * 1.55f }, m.u (44.0f), m.u (12.0f));
        }
    };
    smallScale (attackKnob, "ATTACK", { "1", "2", "3", "4", "5", "6", "7" }, true, 9.5f);
    smallScale (releaseKnob, "RELEASE", { "1", "2", "3", "4", "5", "6", "7" }, false, 9.5f);
    {
        g.setFont (plainFont (m.u (8.5f)));
        const auto ac = attackKnob.getBounds().toFloat().getCentre();
        centredText (g, "SLOW  -  FAST", { ac.x, ac.y + attackKnob.getHeight() * 0.95f }, m.u (80.0f), m.u (10.0f));
        const auto rc = releaseKnob.getBounds().toFloat().getCentre();
        centredText (g, "SLOW  -  FAST", { rc.x, rc.y - releaseKnob.getHeight() * 0.95f }, m.u (80.0f), m.u (10.0f));
    }
    g.setFont (boldFont (m.u (12.0f)).withExtraKerningFactor (0.05f));
    centredText (g, "RATIO", m.p (437.0f, 34.0f), m.u (80.0f), m.u (14.0f));
    centredText (g, "METER", m.p (697.0f, 47.0f), m.u (80.0f), m.u (14.0f));

    // the advanced section: a gold title line, then its knobs
    {
        const auto l0 = m.p (64.0f, 288.0f), l1 = m.p (836.0f, 288.0f);
        g.setColour (gold);
        g.setFont (boldFont (m.u (11.0f)).withExtraKerningFactor (0.12f));
        const float tw = m.u (300.0f);
        g.drawText ("ADVANCED  SIDECHAIN  &  COLOUR", juce::Rectangle<float> (tw, m.u (14.0f)).withCentre ({ f.getCentreX(), l0.y }), juce::Justification::centred, false);
        g.drawLine (l0.x + m.u (20.0f), l0.y, f.getCentreX() - tw * 0.5f - m.u (6.0f), l0.y, 1.0f);
        g.drawLine (f.getCentreX() + tw * 0.5f + m.u (6.0f), l0.y, l1.x - m.u (20.0f), l1.y, 1.0f);
        // separators between the knobs
        for (float x : { 209.0f, 327.0f, 445.0f, 563.0f, 681.0f })
        {
            const auto a = m.p (x, 300.0f), b = m.p (x, 380.0f);
            g.setColour (juce::Colours::black.withAlpha (0.6f));
            g.drawLine (a.x, a.y, b.x, b.y, 1.0f);
            g.setColour (juce::Colours::white.withAlpha (0.08f));
            g.drawLine (a.x + 1.0f, a.y, b.x + 1.0f, b.y, 1.0f);
        }
    }
    smallScale (hpfKnob, "SC HPF", { "OFF", "", "", "", "500" }, false, 8.5f);
    smallScale (stereoKnob, "STEREO", { "LINK", "DUAL", "M-S" }, false, 8.5f);
    smallScale (revisionKnob, "REVISION", { "BLUE", "BLACK", "CLEAN" }, false, 8.5f);
    smallScale (driveKnob, "DRIVE", { "0", "", "5", "", "10" }, false, 8.5f);
    smallScale (oversamplingKnob, "OVERSAMPLING", { "1x", "2x", "4x" }, false, 8.5f);
    // the maker's signature in the advanced section
    g.setColour (printInk.withAlpha (0.7f));
    g.setFont (scriptFont (m.u (20.0f)));
    centredText (g, "Rezalica", m.p (760.0f, 372.0f), m.u (140.0f), m.u (22.0f));
}

void MunjaPanel::paint (juce::Graphics& g)
{
    // the unit itself (brushed panel, scales, labels) is drawn once per size; the lamp and the plate change
    const float scale = juce::jlimit (1.0f, 3.0f, (float) g.getInternalContext().getPhysicalPixelScaleFactor());
    if (background.isNull() || background.getWidth() != juce::roundToInt ((float) getWidth() * scale)
        || background.getHeight() != juce::roundToInt ((float) getHeight() * scale))
    {
        background = juce::Image (juce::Image::RGB, juce::jmax (1, juce::roundToInt ((float) getWidth() * scale)),
                                  juce::jmax (1, juce::roundToInt ((float) getHeight() * scale)), true);
        juce::Graphics bg (background);
        bg.addTransform (juce::AffineTransform::scale (scale));
        renderBackground (bg);
    }
    g.setOpacity (1.0f);
    g.drawImage (background, getLocalBounds().toFloat());
    const Map m { faceplate() };
    const bool on = mj().on.load();
    // the POWER lamp next to the switch
    {
        const auto c = m.p (530.0f, 218.0f);
        const float r = m.u (7.0f);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.fillEllipse (juce::Rectangle<float> (r * 2.5f, r * 2.5f).withCentre (c));
        if (on)
        {
            g.setGradientFill (juce::ColourGradient (juce::Colour (0x66ff2a1a), c.x, c.y, juce::Colour (0x00ff2a1a), c.x + r * 3.0f, c.y, true));
            g.fillEllipse (juce::Rectangle<float> (r * 6.0f, r * 6.0f).withCentre (c));
        }
        g.setGradientFill (juce::ColourGradient (on ? juce::Colour (0xffff6a50) : juce::Colour (0xff6a1a14), c.x - r * 0.3f, c.y - r * 0.4f,
                                                 on ? juce::Colour (0xffc0100a) : juce::Colour (0xff2a0806), c.x + r, c.y + r, true));
        g.fillEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c));
        g.setColour (juce::Colours::white.withAlpha (on ? 0.55f : 0.18f));
        g.fillEllipse (juce::Rectangle<float> (r * 0.7f, r * 0.5f).withCentre (c.translated (-r * 0.25f, -r * 0.3f)));
    }
    // the pad's name plate in the advanced section
    {
        auto plate = juce::Rectangle<float> (m.u (96.0f), m.u (26.0f)).withCentre (m.p (760.0f, 326.0f));
        g.setColour (juce::Colour (0xff8a8a86));
        g.fillRect (plate.expanded (m.u (2.0f)));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffe5432c), plate.getX(), plate.getY(), juce::Colour (0xffb82a18), plate.getX(), plate.getBottom(), false));
        g.fillRect (plate);
        g.setColour (juce::Colour (0xff1a0a06));
        g.setFont (boldFont (m.u (17.0f)).withExtraKerningFactor (0.08f));
        g.drawText ("PAD " + padLabel (juce::jlimit (0, numPads - 1, processor.selectedPad.load())), plate, juce::Justification::centred, false);
    }
}
} // namespace rz
