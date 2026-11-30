#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "LookAndFeel.h"

namespace rz
{
#if JUCE_ANDROID || JUCE_IOS
inline constexpr bool isMobile = true;
#else
inline constexpr bool isMobile = false;
#endif

/** Touch screens (Android): everything that needs a right-click, Ctrl or Shift on the desktop.
    - a LONG PRESS works as a right-click (except where a press and hold draws or drags: knobs, the piano roll,
      the step grid, the sample view - those use the R-CLICK key);
    - the touch keys: R-CLICK (the next tap is a right-click), CTRL and SHIFT (they stay on until tapped again). */
/** A line in the Android log (adb logcat, tag "JUCE") - how far Rezalica got while starting. */
inline void mobileLog (const juce::String& s) { if constexpr (isMobile) juce::Logger::outputDebugString ("Rezalica: " + s); }

namespace touch
{
    /** Phones / tablets: how big the whole interface is drawn (JUCE's global scale) and whether the compact
        phone layout is used. Worked out from the screen size and FILE > Layout. */
    struct MobileLayout
    {
        bool phone = false;
        bool portrait = false;   // upright: big keys in several rows, one page at a time
        float scale = 1.0f;
    };
    inline MobileLayout& mobileLayout() { static MobileLayout m; return m; }

    /** Applies the layout for a screen of w x h logical pixels (at scale 1). choice: "auto" / "full" / "compact". */
    inline void chooseMobileLayout (float w, float h, const juce::String& choice)
    {
        auto& m = mobileLayout();
        if (h > w)
        {
            // upright (portrait): the layout is about 600 points wide on a tablet, 430 on a phone - big keys
            m.portrait = true;
            m.phone = true;
            const float target = w >= 560.0f ? 600.0f : 430.0f;
            m.scale = juce::jlimit (0.5f, 1.25f, w / target);
            juce::Desktop::getInstance().setGlobalScaleFactor (m.scale);
            return;
        }
        m.portrait = false;
        const float lw = juce::jmax (w, h), lh = juce::jmin (w, h);   // (landscape)
        m.phone = choice == "compact" || (choice != "full" && lh < 520.0f);
        m.scale = m.phone ? juce::jmin (1.0f, lh / 560.0f) : juce::jmin (1.0f, lw / 1400.0f, lh / 740.0f);
        juce::Desktop::getInstance().setGlobalScaleFactor (m.scale);
    }

    /** A right-click on the component under 'pos' (in 'root' coordinates). */
    inline void rightClickAt (juce::Component& root, juce::Point<int> pos)
    {
        auto* target = root.getComponentAt (pos);
        if (target == nullptr) return;
        const auto p = target->getLocalPoint (&root, pos).toFloat();
        const auto mods = juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier
                                              | (juce::ModifierKeys::currentModifiers.getRawFlags() & juce::ModifierKeys::allKeyboardModifiers));
        const auto now = juce::Time::getCurrentTime();
        juce::MouseEvent e (juce::Desktop::getInstance().getMainMouseSource(), p, mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                            target, target, now, p, now, 1, false);
        juce::Component::SafePointer<juce::Component> safe (target);
        target->mouseDown (e);
        if (safe != nullptr) target->mouseUp (e);
    }

    /** Components where holding the finger down is part of the gesture: no long-press right-click there. */
    inline bool holdIsAGesture (juce::Component* c)
    {
        for (; c != nullptr; c = c->getParentComponent())
        {
            if (dynamic_cast<juce::Slider*> (c) != nullptr || dynamic_cast<juce::ScrollBar*> (c) != nullptr) return true;
            if ((bool) c->getProperties().getWithDefault ("rzHoldGesture", false)) return true;
        }
        return false;
    }

    /** Watches every touch: a finger held still for about half a second becomes a right-click. */
    class LongPress : private juce::MouseListener, private juce::Timer
    {
    public:
        explicit LongPress (juce::Component& rootComponent) : root (rootComponent) { juce::Desktop::getInstance().addGlobalMouseListener (this); }
        ~LongPress() override { juce::Desktop::getInstance().removeGlobalMouseListener (this); stopTimer(); }

    private:
        void mouseDown (const juce::MouseEvent& e) override
        {
            stopTimer();
            if (! e.mods.isLeftButtonDown() || ! root.isParentOf (e.eventComponent) || holdIsAGesture (e.eventComponent)) return;
            downPos = e.getEventRelativeTo (&root).getPosition();
            startTimer (550);
        }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (isTimerRunning() && e.getEventRelativeTo (&root).getPosition().getDistanceFrom (downPos) > 12) stopTimer();
        }
        void mouseUp (const juce::MouseEvent&) override { stopTimer(); }
        void timerCallback() override
        {
            stopTimer();
            rightClickAt (root, downPos);
        }

        juce::Component& root;
        juce::Point<int> downPos;
    };

    /** While R-CLICK is armed it lies over everything and turns the next tap into a right-click. */
    class RightClickCatcher : public juce::Component
    {
    public:
        std::function<void()> onDone;
        void mouseDown (const juce::MouseEvent& e) override
        {
            auto* root = getParentComponent();
            setVisible (false);
            if (root != nullptr) rightClickAt (*root, e.getEventRelativeTo (root).getPosition());
            if (onDone) onDone();
        }
        void paint (juce::Graphics& g) override
        {
            g.setColour (juce::Colour (0xffffd23a).withAlpha (0.08f));
            g.fillAll();
        }
    };

    /** Two fingers on a view: spreading / pinching zooms around the point between them.
        The view passes its mouse events here first; when this returns true the event belongs to the pinch. */
    struct Pinch
    {
        bool active = false;
        std::array<bool, 2> held {};
        std::array<juce::Point<float>, 2> pos {};
        float lastDistance = 0.0f;

        bool down (const juce::MouseEvent& e)
        {
            const int i = e.source.getIndex();
            if (i > 1) return active;
            held[(size_t) i] = true;
            pos[(size_t) i] = e.position;
            if (held[0] && held[1]) { active = true; lastDistance = pos[0].getDistanceFrom (pos[1]); }
            return active;
        }
        /** zoom (factor > 1 = the fingers spread, centre x) */
        bool drag (const juce::MouseEvent& e, const std::function<void (float, float)>& zoom)
        {
            if (! active) return false;
            const int i = e.source.getIndex();
            if (i <= 1) pos[(size_t) i] = e.position;
            const float d = pos[0].getDistanceFrom (pos[1]);
            if (lastDistance > 8.0f && d > 8.0f && std::abs (d - lastDistance) > 2.0f)
            {
                zoom (d / lastDistance, (pos[0].x + pos[1].x) * 0.5f);
                lastDistance = d;
            }
            return true;
        }
        bool up (const juce::MouseEvent& e)
        {
            const int i = e.source.getIndex();
            if (i <= 1) held[(size_t) i] = false;
            const bool was = active;
            if (! held[0] && ! held[1]) active = false;
            return was;
        }
    };

    /** The three touch keys: R-CLICK, CTRL, SHIFT. */
    class TouchKeys : public juce::Component
    {
    public:
        explicit TouchKeys (juce::Component& root) : rootComponent (root)
        {
            for (auto* b : { &rightKey, &ctrlKey, &shiftKey })
            {
                b->setClickingTogglesState (true);
                b->setWantsKeyboardFocus (false);
                b->setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffffd23a));
                addAndMakeVisible (*b);
            }
            rightKey.setTooltip ("R-CLICK: the next tap works as a right-click (menus, delete). A long press does the same.");
            ctrlKey.setTooltip ("CTRL: stays on until tapped again (Ctrl+click functions)");
            shiftKey.setTooltip ("SHIFT: stays on until tapped again (Shift+click / Shift+drag functions)");
            rightKey.onClick = [this]
            {
                catcher.onDone = [this] { rightKey.setToggleState (false, juce::dontSendNotification); };
                if (rightKey.getToggleState())
                {
                    rootComponent.addAndMakeVisible (catcher);
                    catcher.setBounds (rootComponent.getLocalBounds());
                    catcher.toFront (false);
                    toFront (false);   // (the keys stay usable)
                }
                else catcher.setVisible (false);
            };
            ctrlKey.onClick  = [this] { setFlag (juce::ModifierKeys::ctrlModifier,  ctrlKey.getToggleState()); };
            shiftKey.onClick = [this] { setFlag (juce::ModifierKeys::shiftModifier, shiftKey.getToggleState()); };
        }
        void resized() override
        {
            auto b = getLocalBounds();
            const int w = (b.getWidth() - 6) / 3;
            rightKey.setBounds (b.removeFromLeft (w + 8)); b.removeFromLeft (3);
            ctrlKey.setBounds (b.removeFromLeft (w - 4)); b.removeFromLeft (3);
            shiftKey.setBounds (b);
        }

    private:
        static void setFlag (int flag, bool on)
        {
            auto& m = juce::ModifierKeys::currentModifiers;
            m = on ? m.withFlags (flag) : m.withoutFlags (flag);
        }
        juce::Component& rootComponent;
        juce::TextButton rightKey { "R-CLICK" }, ctrlKey { "CTRL" }, shiftKey { "SHIFT" };
        RightClickCatcher catcher;
    };
} // namespace touch
} // namespace rz
