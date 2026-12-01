#include "MunjaPanel.h"

namespace rz
{
namespace
{
// a black anodised unit printed in white, with a little gold for the advanced section
const juce::Colour panelBlack (0xff1b1b1d), panelLight (0xff2a2a2d), printWhite (0xffeeeeea),
                   printInk (0xffe9e6dc), gold (0xffd9a441);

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
    const float r = juce::jmin (b.getWidth(), b.getHeight()) * 0.5f - 1.5f;
    // drop shadow (light from the upper left)
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.fillEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c.translated (r * 0.08f, r * 0.14f)));
    if (style == silver)
    {
        // a black fluted skirt under a brushed aluminium cap, a black line across the cap as pointer
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3c3c3e), c.x, c.y - r, juce::Colour (0xff050505), c.x, c.y + r, false));
        g.fillEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c));
        g.setColour (juce::Colours::white.withAlpha (0.08f));
        for (int i = 0; i < 40; ++i)
        {
            const float t = (float) i / 40.0f * juce::MathConstants<float>::twoPi;
            g.drawLine (c.x + std::sin (t) * r * 0.8f, c.y - std::cos (t) * r * 0.8f, c.x + std::sin (t) * r * 0.98f, c.y - std::cos (t) * r * 0.98f, 1.0f);
        }
        juce::Path rim;
        rim.addCentredArc (c.x, c.y, r * 0.97f, r * 0.97f, 0.0f, -2.3f, -0.3f, true);
        g.setColour (juce::Colours::white.withAlpha (0.35f));
        g.strokePath (rim, juce::PathStrokeType (juce::jmax (1.0f, r * 0.04f), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        // the cap: a steep side, then the flat brushed top
        const float cr = r * 0.74f;
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffe4e4e0), c.x - cr, c.y - cr, juce::Colour (0xff5c5c5a), c.x + cr, c.y + cr, false));
        g.fillEllipse (juce::Rectangle<float> (cr * 2.0f, cr * 2.0f).withCentre (c));
        const float tr = cr * 0.9f;
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xfff2f2ee), c.x - tr * 0.4f, c.y - tr * 0.5f, juce::Colour (0xff9a9a96), c.x + tr, c.y + tr, true));
        g.fillEllipse (juce::Rectangle<float> (tr * 2.0f, tr * 2.0f).withCentre (c));
        // spun-metal rings and the two bright wedges of the brushed top
        g.saveState();
        {
            juce::Path top;
            top.addEllipse (juce::Rectangle<float> (tr * 2.0f, tr * 2.0f).withCentre (c));
            g.reduceClipRegion (top);
            for (float rr = tr * 0.08f; rr < tr; rr += juce::jmax (1.0f, tr * 0.07f))
            {
                g.setColour ((((int) (rr * 7.0f)) % 2 == 0 ? juce::Colours::white : juce::Colours::black).withAlpha (0.06f));
                g.drawEllipse (juce::Rectangle<float> (rr * 2.0f, rr * 2.0f).withCentre (c), 0.8f);
            }
            for (float w : { -0.8f, 2.35f })
            {
                juce::Path wedge;
                wedge.addPieSegment (juce::Rectangle<float> (tr * 2.0f, tr * 2.0f).withCentre (c), w - 0.32f, w + 0.32f, 0.0f);
                g.setColour (juce::Colours::white.withAlpha (w < 0.0f ? 0.45f : 0.2f));
                g.fillPath (wedge);
            }
        }
        g.restoreState();
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.drawEllipse (juce::Rectangle<float> (cr * 2.0f, cr * 2.0f).withCentre (c), 0.8f);
        // pointer: a black groove on the cap
        g.setColour (juce::Colour (0xff141414));
        g.drawLine (c.x + std::sin (a) * tr * 0.15f, c.y - std::cos (a) * tr * 0.15f, c.x + std::sin (a) * tr * 0.95f, c.y - std::cos (a) * tr * 0.95f,
                    juce::jmax (1.6f, r * 0.09f));
    }
    else
    {
        // DETECTION MODE: a big glossy black knob with a white line
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff4a4a4c), c.x - r * 0.4f, c.y - r * 0.6f, juce::Colour (0xff030303), c.x + r * 0.6f, c.y + r, true));
        g.fillEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c));
        g.setColour (juce::Colours::white.withAlpha (0.07f));
        for (int i = 0; i < 48; ++i)
        {
            const float t = (float) i / 48.0f * juce::MathConstants<float>::twoPi;
            g.drawLine (c.x + std::sin (t) * r * 0.86f, c.y - std::cos (t) * r * 0.86f, c.x + std::sin (t) * r * 0.99f, c.y - std::cos (t) * r * 0.99f, 1.0f);
        }
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.28f), c.x - r * 0.3f, c.y - r * 0.55f,
                                                 juce::Colours::transparentWhite, c.x - r * 0.3f, c.y + r * 0.1f, false));
        g.fillEllipse (juce::Rectangle<float> (r * 1.3f, r * 0.9f).withCentre (c.translated (-r * 0.15f, -r * 0.35f)));
        g.setColour (printWhite);
        g.drawLine (c.x + std::sin (a) * r * 0.3f, c.y - std::cos (a) * r * 0.3f, c.x + std::sin (a) * r * 0.95f, c.y - std::cos (a) * r * 0.95f,
                    juce::jmax (2.0f, r * 0.08f));
    }
}

//==============================================================================
void MunjaPanel::SlotKey::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat().reduced (1.5f, 1.0f);
    // pressed in: lighter and a little lower; out: darker, standing up
    if (selected)
    {
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffd8d8d2), b.getX(), b.getY(), juce::Colour (0xff9c9c96), b.getX(), b.getBottom(), false));
        g.fillRect (b.withTrimmedTop (1.0f));
        g.setColour (juce::Colours::white.withAlpha (0.7f));
        g.drawLine (b.getX(), b.getY() + 1.5f, b.getRight(), b.getY() + 1.5f, 1.0f);
    }
    else
    {
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff6c6c6e), b.getX(), b.getY(), juce::Colour (0xff3a3a3c), b.getX(), b.getBottom(), false));
        g.fillRect (b);
        g.setColour (juce::Colours::white.withAlpha (0.35f));
        g.drawLine (b.getX(), b.getY() + 0.5f, b.getRight(), b.getY() + 0.5f, 1.0f);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.fillRect (b.withTop (b.getBottom() - juce::jmax (2.0f, b.getHeight() * 0.12f)));
    }
    g.setColour (juce::Colours::black.withAlpha (0.7f));
    g.drawRect (b, 1.0f);
}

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

void MunjaPanel::LatchButton::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat().reduced (1.0f);
    if (look == listen)
    {
        // a red square key, lit while LISTEN is on
        g.setColour (juce::Colours::black.withAlpha (0.7f));
        g.fillRect (b.translated (1.0f, 1.5f));
        if (on)
        {
            g.setGradientFill (juce::ColourGradient (juce::Colour (0x88ff3a20), b.getCentreX(), b.getCentreY(), juce::Colour (0x00ff3a20), b.getRight() + b.getWidth(), b.getCentreY(), true));
            g.fillEllipse (b.expanded (b.getWidth() * 0.6f));
        }
        g.setGradientFill (juce::ColourGradient (on ? juce::Colour (0xffff6040) : juce::Colour (0xffb0200e), b.getX(), b.getY(),
                                                 on ? juce::Colour (0xffd01808) : juce::Colour (0xff5a0c04), b.getX(), b.getBottom(), false));
        g.fillRect (b);
        g.setColour (juce::Colours::white.withAlpha (on ? 0.6f : 0.3f));
        g.drawLine (b.getX() + 1.0f, b.getY() + 1.0f, b.getRight() - 1.0f, b.getY() + 1.0f, 1.0f);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.drawRect (b, 1.0f);
        return;
    }
    // LINK: a small black oval key with a chain printed on it (gold while linked)
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.fillRoundedRectangle (b.translated (0.8f, 1.2f), b.getWidth() * 0.5f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3a3a3c), b.getX(), b.getY(), juce::Colour (0xff080808), b.getX(), b.getBottom(), false));
    g.fillRoundedRectangle (b, b.getWidth() * 0.5f);
    g.setColour (juce::Colours::white.withAlpha (0.25f));
    g.drawRoundedRectangle (b, b.getWidth() * 0.5f, 1.0f);
    const auto c = b.getCentre();
    const float lw = b.getWidth() * 0.32f, lh = b.getHeight() * 0.26f;
    g.setColour (on ? gold : printWhite.withAlpha (0.75f));
    g.drawRoundedRectangle (juce::Rectangle<float> (lw, lh).withCentre (c.translated (0.0f, -lh * 0.42f)), lw * 0.5f, juce::jmax (1.2f, lw * 0.22f));
    g.drawRoundedRectangle (juce::Rectangle<float> (lw, lh).withCentre (c.translated (0.0f, lh * 0.42f)), lw * 0.5f, juce::jmax (1.2f, lw * 0.22f));
}

void MunjaPanel::PadChooser::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (juce::Colour (0xff060606));
    g.fillRoundedRectangle (b, 2.0f);
    g.setColour (juce::Colours::white.withAlpha (0.3f));
    g.drawRoundedRectangle (b, 2.0f, 1.0f);
    g.setColour (active ? juce::Colour (0xffff6a3a) : juce::Colour (0xff7a4a3a));
    g.setFont (boldFont (b.getHeight() * 0.72f));
    g.drawText (pad >= 0 ? "PAD " + padLabel (pad) : juce::String ("PAD -"), b, juce::Justification::centred, false);
}

//==============================================================================
void MunjaPanel::VuMeter::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    const float w = b.getWidth(), h = b.getHeight();
    b = b.reduced (2.0f);
    g.setColour (juce::Colour (0xff050505));
    g.fillRect (b);
    metalRing (g, b, juce::jmax (2.5f, w * 0.018f), 2.0f);
    auto face = b.reduced (w * 0.03f, h * 0.05f);

    // the back-lit face: warm amber when MUNJA is on, dark when it is off
    if (lit)
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffffe6a6), face.getCentreX(), face.getY() + face.getHeight() * 0.6f,
                                                 juce::Colour (0xffe09024), face.getX(), face.getY(), true));
    else
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff5e5034), face.getCentreX(), face.getY() + face.getHeight() * 0.6f,
                                                 juce::Colour (0xff2a2216), face.getX(), face.getY(), true));
    g.fillRect (face);

    const float radius = face.getWidth() * 0.62f;
    const auto pivot = juce::Point<float> (face.getCentreX(), face.getY() + face.getHeight() * 0.24f + radius);
    const float aLeft = -0.7f, aRight = 0.7f;
    // the real VU scale: positions follow the voltage, so -20 .. -10 is squeezed on the left
    auto pos = [] (float db) { const float lo = std::pow (10.0f, -20.0f / 20.0f), hi = std::pow (10.0f, 3.0f / 20.0f);
                               return (std::pow (10.0f, juce::jlimit (-20.0f, 3.0f, db) / 20.0f) - lo) / (hi - lo); };
    auto angleFor = [&] (float db) { return aLeft + (aRight - aLeft) * pos (db); };
    const juce::Colour ink (0xff1b1408), red (0xffc8240e);
    g.saveState();
    g.reduceClipRegion (face.toNearestInt());
    {
        juce::Path arcBlack, arcRed;
        arcBlack.addCentredArc (pivot.x, pivot.y, radius * 0.9f, radius * 0.9f, 0.0f, aLeft, angleFor (0.0f), true);
        arcRed.addCentredArc (pivot.x, pivot.y, radius * 0.9f, radius * 0.9f, 0.0f, angleFor (0.0f), aRight, true);
        g.setColour (ink);
        g.strokePath (arcBlack, juce::PathStrokeType (1.3f));
        g.setColour (red);
        g.strokePath (arcRed, juce::PathStrokeType (face.getHeight() * 0.05f));
    }
    for (int dbi : { -20, -15, -10, -7, -5, -3, -2, -1, 0, 1, 2, 3 })
    {
        const float db = (float) dbi;
        const float a = angleFor (db);
        const float r0 = radius * 0.9f, r1 = radius * 0.98f;
        g.setColour (db > 0.0f ? red : ink);
        g.drawLine (pivot.x + std::sin (a) * r0, pivot.y - std::cos (a) * r0, pivot.x + std::sin (a) * r1, pivot.y - std::cos (a) * r1, 1.3f);
        if (dbi != -15 && dbi != -2 && dbi != 1)
        {
            g.setFont (boldFont (face.getHeight() * 0.1f));
            centredText (g, (db > 0.0f ? "+" : "") + juce::String ((int) std::abs (db)), { pivot.x + std::sin (a) * radius * 1.06f, pivot.y - std::cos (a) * radius * 1.06f },
                         face.getWidth() * 0.08f, face.getHeight() * 0.12f);
        }
    }
    // the "-" and "+" signs, VU in both upper corners, the lightning bolt in the middle
    g.setColour (ink);
    g.setFont (boldFont (face.getHeight() * 0.13f));
    g.drawText ("VU", juce::Rectangle<float> (face.getWidth() * 0.12f, face.getHeight() * 0.14f).withPosition (face.getX() + face.getWidth() * 0.03f, face.getY() + face.getHeight() * 0.05f), juce::Justification::centredLeft, false);
    g.setColour (red);
    g.drawText ("VU", juce::Rectangle<float> (face.getWidth() * 0.12f, face.getHeight() * 0.14f).withPosition (face.getRight() - face.getWidth() * 0.15f, face.getY() + face.getHeight() * 0.05f), juce::Justification::centredRight, false);
    {
        const auto c = juce::Point<float> (face.getCentreX(), face.getY() + face.getHeight() * 0.7f);
        const float s = face.getHeight() * 0.011f;
        g.setColour (ink.withAlpha (0.85f));
        g.drawEllipse (juce::Rectangle<float> (22.0f * s, 22.0f * s).withCentre (c), juce::jmax (1.0f, s));
        juce::Path bolt;
        bolt.startNewSubPath (c.x + 2 * s, c.y - 9 * s);
        bolt.lineTo (c.x - 5 * s, c.y + 1 * s);
        bolt.lineTo (c.x - 0.5f * s, c.y + 1 * s);
        bolt.lineTo (c.x - 3 * s, c.y + 9 * s);
        bolt.lineTo (c.x + 5 * s, c.y - 2 * s);
        bolt.lineTo (c.x + 0.5f * s, c.y - 2 * s);
        bolt.closeSubPath();
        g.fillPath (bolt);
    }
    g.setFont (boldFont (face.getHeight() * 0.08f));
    static const char* modeName[3] { "GR", "IN", "OUT" };
    g.drawText (modeName[juce::jlimit (0, 2, mode)], juce::Rectangle<float> (face.getWidth() * 0.15f, face.getHeight() * 0.1f)
                    .withPosition (face.getX() + face.getWidth() * 0.04f, face.getBottom() - face.getHeight() * 0.16f), juce::Justification::centredLeft, false);
    // the needle and its shadow
    const float a = angleFor (vu);
    g.setColour (juce::Colours::black.withAlpha (0.22f));
    g.drawLine (pivot.x + std::sin (a) * radius * 0.4f + 2.0f, pivot.y - std::cos (a) * radius * 0.4f + 3.0f,
                pivot.x + std::sin (a) * radius * 1.0f + 2.0f, pivot.y - std::cos (a) * radius * 1.0f + 3.0f, 1.5f);
    g.setColour (juce::Colour (0xff111111));
    g.drawLine (pivot.x + std::sin (a) * radius * 0.4f, pivot.y - std::cos (a) * radius * 0.4f,
                pivot.x + std::sin (a) * radius * 1.0f, pivot.y - std::cos (a) * radius * 1.0f, 1.5f);
    // the peak lamp on the right
    {
        const auto c = juce::Point<float> (face.getRight() - face.getWidth() * 0.09f, face.getY() + face.getHeight() * 0.68f);
        const float r = face.getHeight() * 0.045f;
        const bool hot = lit && vu > 0.0f && mode != 0;
        g.setColour (hot ? juce::Colour (0xffff3010) : juce::Colour (0xff3a0e06));
        g.fillEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c));
    }
    // the glass: a soft glare on top and a slanted streak, the bezel's shadow
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.3f), face.getX(), face.getY(),
                                             juce::Colours::transparentWhite, face.getX(), face.getY() + face.getHeight() * 0.35f, false));
    g.fillRect (face.withHeight (face.getHeight() * 0.35f));
    juce::Path streak;
    streak.startNewSubPath (face.getX() + face.getWidth() * 0.6f, face.getY());
    streak.lineTo (face.getX() + face.getWidth() * 0.7f, face.getY());
    streak.lineTo (face.getX() + face.getWidth() * 0.52f, face.getBottom());
    streak.lineTo (face.getX() + face.getWidth() * 0.45f, face.getBottom());
    streak.closeSubPath();
    g.setColour (juce::Colours::white.withAlpha (0.13f));
    g.fillPath (streak);
    g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.5f), face.getX(), face.getY(),
                                             juce::Colours::transparentBlack, face.getX(), face.getY() + face.getHeight() * 0.1f, false));
    g.fillRect (face);
    g.restoreState();
}

//==============================================================================
MunjaPanel::MunjaPanel (RezalicaProcessor& p) : processor (p)
{
    for (auto* k : { &inputKnob, &outputKnob, &attackKnob, &releaseKnob, &mixKnob, &scGainKnob, &detectionKnob, &timeWarpKnob,
                     &hpfKnob, &bandFreqKnob, &bandGainKnob, &lpfKnob, &revisionKnob, &driveKnob, &oversamplingKnob, &rangeKnob })
        addAndMakeVisible (*k);
    detectionKnob.startAngle = -2.2f; detectionKnob.endAngle = 2.2f;
    for (auto* k : { &revisionKnob, &oversamplingKnob }) { k->startAngle = -1.0f; k->endAngle = 1.0f; }
    rangeKnob.startAngle = -2.3f; rangeKnob.endAngle = 2.3f;

    inputKnob.setTooltip ("INPUT: drives the pad into the FET stage, whose threshold is fixed - more INPUT = more compression and more colour "
                          "(24 = 0 dB, 0 = +24 dB, inf = silence). Double-click: default");
    outputKnob.setTooltip ("OUTPUT: make-up gain after the compression (24 = 0 dB). Double-click: default");
    linkButton.setTooltip ("LINK: turning INPUT turns OUTPUT the other way - more compression at about the same level");
    attackKnob.setTooltip ("ATTACK: 7 = FAST (20 us) .. 1 = SLOW (800 us)");
    releaseKnob.setTooltip ("RELEASE: 7 = FAST (50 ms) .. 1 = SLOW (1.1 s); a little slower after heavy compression");
    mixKnob.setTooltip ("MIX: DRY .. COMP - blend the untouched pad with the compressed one (parallel compression). Double-click: all COMP");
    scGainKnob.setTooltip ("SC GAIN: the level into the detector, -24 .. +24 dB (with an EXTERNAL pad this sets how hard it drives the compression)");
    sourceSwitch.setTooltip ("SOURCE: up = INTERNAL (the pad compresses on its own level), down = EXTERNAL (another pad drives it, e.g. the kick)");
    padChooser.setTooltip ("The EXTERNAL side-chain pad - click to choose it");
    detectionKnob.setTooltip ("DETECTION MODE: REVERSED = each side is compressed by the other one; DUAL = left and right on their own; "
                              "LINKED = one gain for both; MID ONLY / SIDE ONLY = only the mid / the side is compressed");
    timeWarpKnob.setTooltip ("TIME WARP: scales ATTACK and RELEASE - SNAP = 4x faster, LOOSE = 4x slower");
    eqSwitch.setTooltip ("ON: the side-chain EQ (it changes only what the detector hears, not the sound)");
    hpfKnob.setTooltip ("HIGH PASS FILTER in the side chain: OFF, 20 Hz .. 1.2 kHz - the bass no longer pumps the whole pad");
    bandFreqKnob.setTooltip ("BAND EQUALIZER: the frequency (30 Hz .. 16 kHz) the detector hears more or less of, e.g. a de-esser at 6 kHz");
    bandGainKnob.setTooltip ("BAND EQUALIZER: GAIN -15 .. +15 dB");
    lpfKnob.setTooltip ("LOW PASS FILTER in the side chain: 3 kHz .. 20 kHz, OFF");
    revisionKnob.setTooltip ("REVISION: BLUE = the early, aggressive unit (more harmonics); BLACK = the later, cleaner one; CLEAN = no colour (only DRIVE)");
    driveKnob.setTooltip ("DRIVE: extra harmonic saturation of the FET stage");
    oversamplingKnob.setTooltip ("OVERSAMPLING: 1x / 2x / 4x for the compressor and its saturation - less aliasing at fast settings, more CPU");
    rangeKnob.setTooltip ("COMPRESSION RANGE: the most it may reduce - FULL, 36, 24, 12, 6, 3 dB or 0 dB (none)");
    listenButton.setTooltip ("LISTEN: hear what the detector hears (the side chain after SC GAIN and the EQ)");

    inputKnob.onChange = [this] (float v)
    {
        const float before = mj().input.load();
        mj().input = v;
        if (mj().ioLink.load()) outputKnob.setValue (outputKnob.getValue() - (v - before));
    };
    outputKnob.onChange       = [this] (float v) { mj().output = v; };
    attackKnob.onChange       = [this] (float v) { mj().attack = 8.0f - v; };
    releaseKnob.onChange      = [this] (float v) { mj().release = 8.0f - v; };
    mixKnob.onChange          = [this] (float v) { mj().mix = v; };
    scGainKnob.onChange       = [this] (float v) { mj().scGain = v; };
    detectionKnob.onChange    = [this] (float v) { mj().detection = juce::roundToInt (v); };
    timeWarpKnob.onChange     = [this] (float v) { mj().timeWarp = v; };
    hpfKnob.onChange          = [this] (float v) { mj().hpf = v; };
    bandFreqKnob.onChange     = [this] (float v) { mj().bandFreq = v; };
    bandGainKnob.onChange     = [this] (float v) { mj().bandGain = v; };
    lpfKnob.onChange          = [this] (float v) { mj().lpf = v; };
    revisionKnob.onChange     = [this] (float v) { mj().revision = juce::roundToInt (v); };
    driveKnob.onChange        = [this] (float v) { mj().drive = v; };
    oversamplingKnob.onChange = [this] (float v) { mj().oversampling = juce::roundToInt (v); };
    rangeKnob.onChange        = [this] (float v) { mj().range = juce::roundToInt (v); };

    const char* ratioTips[5] { "RATIO 4:1 - the gentlest, lowest threshold", "RATIO 8:1", "RATIO 12:1", "RATIO 20:1 - peak limiting",
                               "ALL (all buttons in): the famous aggressive mode - a hard, overshooting curve, the hit comes through, it pumps and distorts" };
    for (int i = 0; i < 5; ++i)
    {
        auto* k = ratioKeys.add (new SlotKey());
        k->setTooltip (ratioTips[i]);
        k->onClick = [this, i] { mj().ratio = i; updateButtons(); };
        addAndMakeVisible (k);
    }
    const char* meterTips[3] { "METER: gain reduction", "METER: the level going in", "METER: the level coming out (0 VU = -18 dBFS)" };
    for (int i = 0; i < 3; ++i)
    {
        auto* k = meterKeys.add (new SlotKey());
        k->setTooltip (meterTips[i]);
        k->onClick = [this, i] { mj().meter = i; updateButtons(); };
        addAndMakeVisible (k);
    }
    for (juce::Component* c : { (juce::Component*) &power, (juce::Component*) &sourceSwitch, (juce::Component*) &eqSwitch,
                                (juce::Component*) &linkButton, (juce::Component*) &listenButton, (juce::Component*) &padChooser, (juce::Component*) &meter })
        addAndMakeVisible (c);
    power.setTooltip ("ON / OFF: MUNJA on the selected pad");
    power.onChange = [this] (bool on) { processor.setMunjaOn (processor.selectedPad.load(), on); repaint(); };
    sourceSwitch.onChange = [this] (bool up)
    {
        mj().source = up ? 0 : 1;
        if (! up && mj().scPad.load() < 0) choosePad();
        updateButtons();
    };
    eqSwitch.onChange = [this] (bool on) { mj().scEqOn = on; repaint(); };
    linkButton.onChange = [this] (bool on) { mj().ioLink = on; };
    listenButton.onChange = [this] (bool on) { mj().listen = on; };
    padChooser.onClick = [this] { choosePad(); };
    syncFromPad();
    startTimerHz (30);
}

MunjaPanel::~MunjaPanel() { stopTimer(); }

PadMunja& MunjaPanel::mj() { return processor.getEngine().getPad (juce::jlimit (0, numPads - 1, processor.selectedPad.load())).munja; }

void MunjaPanel::choosePad()
{
    const int self = juce::jlimit (0, numPads - 1, processor.selectedPad.load());
    juce::PopupMenu menu;
    menu.addSectionHeader ("EXTERNAL side chain: which pad drives MUNJA on PAD " + padLabel (self));
    for (int bank = 0; bank < numBanks; ++bank)
    {
        juce::PopupMenu sub;
        for (int i = 0; i < padsPerBank; ++i)
        {
            const int pd = bank * padsPerBank + i;
            sub.addItem (pd + 1, "PAD " + padLabel (pd), pd != self, pd == mj().scPad.load());
        }
        menu.addSubMenu ("BANK " + juce::String::charToString ((juce::juce_wchar) ('A' + bank)), sub);
    }
    menu.addSeparator();
    menu.addItem (1000, "None");
    juce::Component::SafePointer<MunjaPanel> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&padChooser), [safe, self] (int r)
    {
        if (safe == nullptr || r == 0) return;
        safe->processor.setMunjaSidechain (self, r == 1000 ? -1 : r - 1);
        if (r != 1000) safe->processor.getEngine().getPad (self).munja.source = 1;
        safe->syncFromPad();
    });
}

void MunjaPanel::updateButtons()
{
    auto& m = mj();
    for (int i = 0; i < ratioKeys.size(); ++i) { ratioKeys[i]->selected = m.ratio.load() == i; ratioKeys[i]->repaint(); }
    for (int i = 0; i < meterKeys.size(); ++i) { meterKeys[i]->selected = m.meter.load() == i; meterKeys[i]->repaint(); }
    meter.mode = m.meter.load();
    meter.repaint();
    sourceSwitch.on = m.source.load() == 0;
    sourceSwitch.repaint();
    padChooser.pad = m.scPad.load();
    padChooser.active = m.source.load() == 1;
    padChooser.repaint();
}

void MunjaPanel::syncFromPad()
{
    shownPad = processor.selectedPad.load();
    auto& m = mj();
    inputKnob.setValue (m.input.load(), false);
    outputKnob.setValue (m.output.load(), false);
    attackKnob.setValue (8.0f - m.attack.load(), false);
    releaseKnob.setValue (8.0f - m.release.load(), false);
    mixKnob.setValue (m.mix.load(), false);
    scGainKnob.setValue (m.scGain.load(), false);
    detectionKnob.setValue ((float) m.detection.load(), false);
    timeWarpKnob.setValue (m.timeWarp.load(), false);
    hpfKnob.setValue (m.hpf.load(), false);
    bandFreqKnob.setValue (m.bandFreq.load(), false);
    bandGainKnob.setValue (m.bandGain.load(), false);
    lpfKnob.setValue (m.lpf.load(), false);
    revisionKnob.setValue ((float) m.revision.load(), false);
    driveKnob.setValue (m.drive.load(), false);
    oversamplingKnob.setValue ((float) m.oversampling.load(), false);
    rangeKnob.setValue ((float) m.range.load(), false);
    power.on = m.on.load();
    eqSwitch.on = m.scEqOn.load();
    linkButton.on = m.ioLink.load();
    listenButton.on = m.listen.load();
    for (juce::Component* c : { (juce::Component*) &power, (juce::Component*) &eqSwitch, (juce::Component*) &linkButton, (juce::Component*) &listenButton })
        c->repaint();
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
        if (mode == 0)      target = -processor.getMunjaReduction (shownPad) * (m.ratio.load() == 4 ? 1.5f : 1.0f);   // ALL: the meter pins, as on the hardware
        else if (mode == 1) target = juce::Decibels::gainToDecibels (inPk, -60.0f) + 18.0f;
        else                target = juce::Decibels::gainToDecibels (outPk, -60.0f) + 18.0f;
    }
    target = juce::jlimit (-21.0f, 3.5f, target);
    // VU ballistics: about 300 ms
    needle += (target - needle) * (target > needle ? 0.3f : 0.2f);
    if (meter.lit != on || std::abs (needle - meter.vu) > 0.02f) { meter.lit = on; meter.vu = needle; meter.repaint(); }
}

juce::Rectangle<float> MunjaPanel::faceplate() const
{
    // the two units keep their shape (900 : 440) and sit in the middle of the panel
    auto area = getLocalBounds().toFloat().reduced (6.0f);
    const float aspect = 900.0f / 440.0f;
    float w = area.getWidth(), h = w / aspect;
    if (h > area.getHeight()) { h = area.getHeight(); w = h * aspect; }
    return juce::Rectangle<float> (w, h).withCentre (area.getCentre());
}

void MunjaPanel::resized()
{
    background = {};
    const Map m { faceplate() };
    auto at = [&] (juce::Component& c, float x, float y, float wPx, float hPx)
    {
        c.setBounds (juce::Rectangle<float> (m.u (wPx), m.u (hPx)).withCentre (m.p (x, y)).toNearestInt());
    };
    // upper unit
    at (inputKnob, 140.0f, 118.0f, 78.0f, 78.0f);
    at (outputKnob, 272.0f, 118.0f, 78.0f, 78.0f);
    at (linkButton, 206.0f, 190.0f, 16.0f, 24.0f);
    at (attackKnob, 376.0f, 74.0f, 34.0f, 34.0f);
    at (releaseKnob, 376.0f, 166.0f, 34.0f, 34.0f);
    for (int i = 0; i < ratioKeys.size(); ++i)
        at (*ratioKeys[i], 466.0f, 54.0f + 32.0f * (float) (4 - i), 30.0f, 30.0f);
    at (meter, 588.0f, 96.0f, 196.0f, 124.0f);
    for (int i = 0; i < meterKeys.size(); ++i)
        at (*meterKeys[i], 712.0f, 54.0f + 32.0f * (float) i, 30.0f, 30.0f);
    at (power, 712.0f, 192.0f, 20.0f, 32.0f);
    at (mixKnob, 810.0f, 118.0f, 78.0f, 78.0f);
    // lower unit
    at (sourceSwitch, 97.0f, 309.0f, 16.0f, 26.0f);
    at (padChooser, 97.0f, 348.0f, 64.0f, 15.0f);
    at (scGainKnob, 97.0f, 379.0f, 28.0f, 28.0f);
    at (detectionKnob, 222.0f, 352.0f, 54.0f, 54.0f);
    at (timeWarpKnob, 343.0f, 346.0f, 34.0f, 34.0f);
    at (eqSwitch, 500.0f, 284.0f, 14.0f, 22.0f);
    at (hpfKnob, 425.0f, 352.0f, 32.0f, 32.0f);
    at (bandFreqKnob, 492.0f, 352.0f, 30.0f, 30.0f);
    at (bandGainKnob, 552.0f, 352.0f, 30.0f, 30.0f);
    at (lpfKnob, 616.0f, 352.0f, 32.0f, 32.0f);
    at (revisionKnob, 689.0f, 320.0f, 26.0f, 26.0f);
    at (driveKnob, 740.0f, 320.0f, 26.0f, 26.0f);
    at (oversamplingKnob, 711.0f, 381.0f, 26.0f, 26.0f);
    at (rangeKnob, 808.0f, 330.0f, 32.0f, 32.0f);
    at (listenButton, 790.0f, 392.0f, 18.0f, 18.0f);
}

void MunjaPanel::renderBackground (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff0b0f10));
    const auto f = faceplate();
    const Map m { f };
    const float upperH = m.u (226.0f), gap = m.u (6.0f);
    auto upper = f.withHeight (upperH);
    auto lower = f.withTop (upper.getBottom() + gap);

    // two black rack units with their ears, oval slots and screws
    for (auto unit : { upper, lower })
    {
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.fillRect (unit.translated (0.0f, m.u (4.0f)));
        brushed (g, unit, panelLight, panelBlack, (int) unit.getY());
        g.setColour (juce::Colours::white.withAlpha (0.16f));
        g.drawLine (unit.getX(), unit.getY() + 1.0f, unit.getRight(), unit.getY() + 1.0f, 1.0f);
        g.setColour (juce::Colours::black.withAlpha (0.8f));
        g.drawRect (unit, 1.0f);
        for (int side = 0; side < 2; ++side)
        {
            const float ex = side == 0 ? unit.getX() + m.u (20.0f) : unit.getRight() - m.u (20.0f);
            for (float fy : { 0.2f, 0.8f })
            {
                auto slot = juce::Rectangle<float> (m.u (14.0f), m.u (9.0f)).withCentre ({ ex, unit.getY() + unit.getHeight() * fy });
                g.setColour (juce::Colour (0xff050505));
                g.fillRoundedRectangle (slot, slot.getHeight() * 0.5f);
                g.setColour (juce::Colours::white.withAlpha (0.12f));
                g.drawLine (slot.getX() + 2.0f, slot.getBottom(), slot.getRight() - 2.0f, slot.getBottom(), 1.0f);
            }
            for (float fy : { 0.08f, 0.92f })
                screw (g, { side == 0 ? unit.getX() + m.u (44.0f) : unit.getRight() - m.u (44.0f), unit.getY() + unit.getHeight() * fy }, m.u (4.5f));
        }
    }

    auto text = [&] (const juce::String& s, float x, float y, float size, bool bold = false, float w = 120.0f)
    {
        g.setFont (bold ? boldFont (m.u (size)) : plainFont (m.u (size)));
        centredText (g, s, m.p (x, y), m.u (w), m.u (size * 1.3f));
    };
    // knob scales: dots plus labels
    auto scale = [&] (PanelKnob& k, const juce::StringArray& labels, int dots, float labelR, float size)
    {
        const auto c = k.getBounds().toFloat().getCentre();
        const float r = k.getWidth() * 0.5f;
        g.setColour (printInk);
        for (int i = 0; i < dots; ++i)
        {
            const float a = k.angleFor (k.minV + (k.maxV - k.minV) * (float) i / (float) juce::jmax (1, dots - 1));
            g.fillEllipse (juce::Rectangle<float> (m.u (2.6f), m.u (2.6f)).withCentre ({ c.x + std::sin (a) * r * 1.17f, c.y - std::cos (a) * r * 1.17f }));
        }
        g.setFont (plainFont (m.u (size)));
        for (int i = 0; i < labels.size(); ++i)
        {
            if (labels[i].isEmpty()) continue;
            const float a = k.angleFor (k.minV + (k.maxV - k.minV) * (float) i / (float) juce::jmax (1, labels.size() - 1));
            centredText (g, labels[i], { c.x + std::sin (a) * r * labelR, c.y - std::cos (a) * r * labelR }, m.u (50.0f), m.u (size * 1.3f));
        }
    };

    // ---- upper unit ----
    g.setColour (printInk);
    const juce::String inf = juce::String::charToString ((juce::juce_wchar) 0x221e);
    scale (inputKnob, { inf, "48", "36", "30", "24", "18", "12", "6", "0" }, 17, 1.45f, 11.0f);
    scale (outputKnob, { inf, "48", "36", "30", "24", "18", "12", "6", "0" }, 17, 1.45f, 11.0f);
    text ("INPUT", 140.0f, 194.0f, 12.0f);
    text ("OUTPUT", 272.0f, 194.0f, 12.0f);
    scale (attackKnob, { "7", "", "5", "", "3", "", "1" }, 7, 1.62f, 9.5f);
    scale (releaseKnob, { "7", "", "5", "", "3", "", "1" }, 7, 1.62f, 9.5f);
    text ("ATTACK", 376.0f, 30.0f, 12.0f);
    text ("RELEASE", 376.0f, 210.0f, 12.0f);
    for (float y : { 74.0f, 166.0f })
    {
        g.setFont (plainFont (m.u (9.0f)));
        g.drawText ("FAST", juce::Rectangle<float> (m.u (30.0f), m.u (12.0f)).withCentre (m.p (332.0f, y)), juce::Justification::centredRight, false);
        g.drawText ("SLOW", juce::Rectangle<float> (m.u (30.0f), m.u (12.0f)).withCentre (m.p (421.0f, y)), juce::Justification::centredLeft, false);
    }
    // the recessed slots for the RATIO and METER keys, with their labels
    auto slotFrame = [&] (float x, float y0, float y1)
    {
        auto r = juce::Rectangle<float> (m.p (x - 18.0f, y0), m.p (x + 18.0f, y1));
        g.setColour (juce::Colour (0xff050505));
        g.fillRect (r);
        g.setColour (juce::Colours::white.withAlpha (0.18f));
        g.drawLine (r.getX(), r.getBottom(), r.getRight(), r.getBottom(), 1.0f);
        g.drawLine (r.getRight(), r.getY(), r.getRight(), r.getBottom(), 1.0f);
        g.setColour (juce::Colours::black);
        g.drawRect (r, 1.0f);
    };
    slotFrame (466.0f, 36.0f, 200.0f);
    slotFrame (712.0f, 36.0f, 136.0f);
    g.setColour (printInk);
    text ("RATIO", 466.0f, 24.0f, 12.0f);
    text ("METER", 712.0f, 24.0f, 12.0f);
    {
        const char* rl[5] { "ALL", "20", "12", "8", "4" };
        g.setFont (plainFont (m.u (10.5f)));
        for (int i = 0; i < 5; ++i)
            g.drawText (rl[i], juce::Rectangle<float> (m.u (30.0f), m.u (14.0f)).withCentre (m.p (430.0f, 54.0f + 32.0f * (float) i)), juce::Justification::centredRight, false);
        const char* ml[3] { "GR", "IN", "OUT" };
        for (int i = 0; i < 3; ++i)
            g.drawText (ml[i], juce::Rectangle<float> (m.u (30.0f), m.u (14.0f)).withCentre (m.p (748.0f, 54.0f + 32.0f * (float) i)), juce::Justification::centredLeft, false);
    }
    text ("ON", 712.0f, 166.0f, 10.0f);
    text ("OFF", 712.0f, 218.0f, 10.0f);
    scale (mixKnob, { "DRY", "", "50%", "", "COMP" }, 11, 1.48f, 10.5f);
    text ("MIX", 810.0f, 194.0f, 12.0f);
    // the name over the meter, the model line under it
    {
        const auto c = m.p (588.0f, 18.0f);
        const float s = m.u (1.0f);
        juce::Path bolt;
        bolt.startNewSubPath (c.x - 44 * s, c.y - 10 * s);
        bolt.lineTo (c.x - 53 * s, c.y + 2 * s);
        bolt.lineTo (c.x - 47 * s, c.y + 2 * s);
        bolt.lineTo (c.x - 53 * s, c.y + 12 * s);
        bolt.lineTo (c.x - 39 * s, c.y - 3 * s);
        bolt.lineTo (c.x - 45 * s, c.y - 3 * s);
        bolt.lineTo (c.x - 39 * s, c.y - 10 * s);
        bolt.closeSubPath();
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffffe9a0), c.x - 52 * s, c.y - 10 * s, gold, c.x - 40 * s, c.y + 12 * s, false));
        g.fillPath (bolt);
        g.setColour (printInk);
        g.setFont (boldFont (m.u (20.0f)).withExtraKerningFactor (0.2f));
        g.drawText ("MUNJA", juce::Rectangle<float> (m.u (120.0f), m.u (24.0f)).withCentre (c.translated (m.u (12.0f), 0.0f)), juce::Justification::centred, false);
    }
    g.setColour (printInk);
    g.setFont (plainFont (m.u (9.5f)).withExtraKerningFactor (0.06f));
    centredText (g, "FET  COMPRESSOR    PEAK  LIMITER", m.p (588.0f, 172.0f), m.u (190.0f), m.u (13.0f));

    // ---- lower unit: ADVANCED SIDECHAIN CONTROL ----
    g.setColour (printInk);
    g.setFont (plainFont (m.u (11.0f)).withExtraKerningFactor (0.1f));
    g.drawText ("ADVANCED   SIDECHAIN   CONTROL", juce::Rectangle<float> (m.u (260.0f), m.u (14.0f)).withCentre (m.p (240.0f, 247.0f)), juce::Justification::centredLeft, false);
    auto box = [&] (float x0, float x1, float y0, float y1)
    {
        g.setColour (printInk.withAlpha (0.75f));
        g.drawRoundedRectangle (juce::Rectangle<float> (m.p (x0, y0), m.p (x1, y1)), m.u (6.0f), 1.2f);
    };
    const float by0 = 258.0f, by1 = 428.0f;
    box (56.0f, 138.0f, by0, by1);
    box (144.0f, 300.0f, by0, by1);
    box (306.0f, 380.0f, by0, by1);
    box (386.0f, 650.0f, by0 + 8.0f, by1);
    box (656.0f, 764.0f, by0, by1);
    box (770.0f, 846.0f, by0, by1);
    // SOURCE
    text ("SOURCE", 97.0f, 270.0f, 11.0f);
    text ("INTERNAL", 97.0f, 290.0f, 8.5f);
    {
        auto ext = juce::Rectangle<float> (m.p (62.0f, 326.0f), m.p (132.0f, 422.0f));
        g.setColour (printInk.withAlpha (0.6f));
        g.drawRoundedRectangle (ext, m.u (4.0f), 1.0f);
        g.setColour (printInk);
    }
    text ("EXTERNAL", 97.0f, 333.0f, 8.5f);
    scale (scGainKnob, { "-24", "", "0", "", "+24" }, 5, 1.7f, 7.5f);
    text ("SC GAIN", 97.0f, 412.0f, 8.0f);
    // DETECTION MODE: positions around the knob, the L/R and M/S arcs
    text ("DETECTION MODE", 222.0f, 270.0f, 11.0f, false, 150.0f);
    {
        const auto c = detectionKnob.getBounds().toFloat().getCentre();
        const float r = detectionKnob.getWidth() * 0.5f;
        const char* names[5] { "REVERSED", "DUAL", "LINKED", "MID ONLY", "SIDE ONLY" };
        g.setFont (plainFont (m.u (8.5f)));
        for (int i = 0; i < 5; ++i)
        {
            const float a = detectionKnob.angleFor ((float) i);
            g.drawLine (c.x + std::sin (a) * r * 1.08f, c.y - std::cos (a) * r * 1.08f, c.x + std::sin (a) * r * 1.2f, c.y - std::cos (a) * r * 1.2f, 1.2f);
            const float lr = i == 2 ? 1.95f : 1.75f;
            auto p = juce::Point<float> (c.x + std::sin (a) * r * lr, c.y - std::cos (a) * r * lr);
            if (i == 0 || i == 1) p.x -= m.u (12.0f);
            if (i == 3 || i == 4) p.x += m.u (12.0f);
            centredText (g, names[i], p, m.u (60.0f), m.u (11.0f));
        }
        for (int arcI = 0; arcI < 2; ++arcI)
        {
            const float a0 = detectionKnob.angleFor (arcI == 0 ? 0.6f : 2.4f), a1 = detectionKnob.angleFor (arcI == 0 ? 1.8f : 3.6f);
            juce::Path arc;
            arc.addCentredArc (c.x, c.y, r * 1.22f, r * 1.22f, 0.0f, a0, a1, true);
            g.strokePath (arc, juce::PathStrokeType (1.0f));
            const float am = (a0 + a1) * 0.5f;
            g.setFont (plainFont (m.u (7.5f)));
            centredText (g, arcI == 0 ? "L/R" : "M/S", { c.x + std::sin (am) * r * 1.4f, c.y - std::cos (am) * r * 1.4f }, m.u (24.0f), m.u (10.0f));
        }
    }
    // TIME WARP
    text ("TIME WARP", 343.0f, 270.0f, 11.0f);
    scale (timeWarpKnob, { "SNAP", "", "0", "", "LOOSE" }, 5, 1.75f, 8.0f);
    // the side-chain EQ
    text ("ON", 484.0f, 284.0f, 8.0f, false, 20.0f);
    text ("HIGH PASS", 425.0f, 298.0f, 9.5f);
    text ("FILTER", 425.0f, 310.0f, 9.5f);
    text ("BAND", 522.0f, 298.0f, 9.5f);
    text ("EQUALIZER", 522.0f, 310.0f, 9.5f);
    {
        g.setColour (printInk.withAlpha (0.8f));
        const auto l0 = m.p (474.0f, 318.0f), l1 = m.p (570.0f, 318.0f);
        g.drawLine (l0.x, l0.y, l1.x, l1.y, 1.0f);
        g.drawLine (l0.x, l0.y, l0.x, l0.y + m.u (6.0f), 1.0f);
        g.drawLine (l1.x, l1.y, l1.x, l1.y + m.u (6.0f), 1.0f);
        g.setColour (printInk);
    }
    text ("LOW PASS", 616.0f, 298.0f, 9.5f);
    text ("FILTER", 616.0f, 310.0f, 9.5f);
    scale (hpfKnob, { "OFF", "20", "", "320", "1.2k" }, 5, 1.72f, 7.5f);
    scale (bandFreqKnob, { "30", "250", "", "2k", "16k" }, 5, 1.72f, 7.5f);
    scale (bandGainKnob, { "-15", "", "0", "", "+15" }, 5, 1.72f, 7.5f);
    scale (lpfKnob, { "3k", "6k", "", "12k", "OFF" }, 5, 1.72f, 7.5f);
    text ("FREQ", 425.0f, 384.0f, 8.0f);
    text ("FREQ", 492.0f, 384.0f, 8.0f);
    text ("GAIN", 552.0f, 384.0f, 8.0f);
    text ("FREQ", 616.0f, 384.0f, 8.0f);
    // COLOUR
    text ("COLOUR", 710.0f, 270.0f, 11.0f);
    scale (revisionKnob, { "BLUE", "BLACK", "CLEAN" }, 3, 1.7f, 6.5f);
    scale (driveKnob, { "0", "", "10" }, 5, 1.75f, 7.0f);
    text ("REVISION", 689.0f, 345.0f, 8.0f);
    text ("DRIVE", 740.0f, 345.0f, 8.0f);
    scale (oversamplingKnob, { "1x", "2x", "4x" }, 3, 1.75f, 7.5f);
    text ("OVERSAMPLING", 711.0f, 406.0f, 8.0f);
    // COMPRESSION RANGE, LISTEN and the little speaker
    text ("COMPRESSION", 808.0f, 268.0f, 8.5f);
    text ("RANGE", 808.0f, 279.0f, 8.5f);
    scale (rangeKnob, { "FULL", "36", "24", "12", "6", "3", "0 dB" }, 7, 1.62f, 7.0f);
    text ("LISTEN", 790.0f, 373.0f, 8.0f);
    {
        const auto c = m.p (826.0f, 393.0f);
        const float r = m.u (14.0f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2a2a2c), c.x - r, c.y - r, juce::Colour (0xff050505), c.x + r, c.y + r, false));
        g.fillEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c));
        g.setColour (juce::Colour (0xff000000));
        for (float y = -r + m.u (3.0f); y < r; y += m.u (3.0f))
            for (float x = -r + m.u (3.0f); x < r; x += m.u (3.0f))
                if (x * x + y * y < (r - m.u (2.0f)) * (r - m.u (2.0f)))
                    g.fillEllipse (juce::Rectangle<float> (m.u (1.6f), m.u (1.6f)).withCentre (c.translated (x, y)));
        g.setColour (juce::Colours::white.withAlpha (0.2f));
        g.drawEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c), 1.0f);
    }
}

void MunjaPanel::paint (juce::Graphics& g)
{
    // the units themselves (brushed panels, scales, labels) are drawn once per size; the lamps and the plate change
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
    auto lamp = [&] (juce::Point<float> c, float r, bool on)
    {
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
    };
    lamp (m.p (686.0f, 192.0f), m.u (5.0f), mj().on.load());
    lamp (m.p (518.0f, 284.0f), m.u (4.0f), mj().scEqOn.load());
    // which pad this is: a red plate at the upper left
    {
        auto plate = juce::Rectangle<float> (m.u (78.0f), m.u (20.0f)).withCentre (m.p (206.0f, 24.0f));
        g.setColour (juce::Colour (0xff8a8a86));
        g.fillRect (plate.expanded (m.u (1.5f)));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffe5432c), plate.getX(), plate.getY(), juce::Colour (0xffb82a18), plate.getX(), plate.getBottom(), false));
        g.fillRect (plate);
        g.setColour (juce::Colour (0xff1a0a06));
        g.setFont (boldFont (m.u (13.0f)).withExtraKerningFactor (0.08f));
        g.drawText ("PAD " + padLabel (juce::jlimit (0, numPads - 1, processor.selectedPad.load())), plate, juce::Justification::centred, false);
    }
}
} // namespace rz
