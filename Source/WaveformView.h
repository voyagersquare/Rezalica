#pragma once

#include "PluginProcessor.h"
#include "TouchSupport.h"

namespace rz
{
/** A pad level meter in the top strip of the sample screen: two rows (L, R) of LED segments,
    green up to -9 dB, yellow to 0 dB, red above. IN = the pad as it plays (before its LEVELER / effects),
    OUT = after them. Falls back smoothly; the loudest segment of the last second stays lit. */
class PadLevelMeter : public juce::Component,
                      public juce::SettableTooltipClient,
                      private juce::Timer
{
public:
    PadLevelMeter (RezalicaProcessor& p, bool isOutput) : processor (p), output (isOutput)
    {
        setInterceptsMouseClicks (false, false);
        startTimerHz (30);
    }
    void paint (juce::Graphics&) override;

private:
    void timerCallback() override;
    RezalicaProcessor& processor;
    const bool output;
    std::array<float, 2> level { -100.0f, -100.0f }, hold { -100.0f, -100.0f };
    std::array<int, 2> holdTicks {};
    int lastPad = -1;
};

/** Shows the selected pad's sample, its chop markers and the selected slice.
    - drag the orange triangles to trim the selected pad
    - Shift+click or double-click adds a chop marker (switches to Manual), drag moves it, right-click deletes
    - mouse wheel zooms horizontally around the mouse (down to single samples),
      Shift+wheel or the scroll bar scrolls */
class WaveformView : public juce::Component,
                     public juce::FileDragAndDropTarget,
                     public juce::DragAndDropTarget,
                     private juce::ScrollBar::Listener
{
public:
    explicit WaveformView (RezalicaProcessor& p);

    /** focus: zoom to the part of the sample the pad plays (a little room on both sides) */
    void setPad (int pad, bool focus = false);
    int getShownPad() const noexcept { return pad; }
    void refresh();              // call when samples / regions changed
    void updatePlayhead();       // call from a timer
    void setVisibleRange (double start, double length) { setView (start, length); }

    std::function<void (int)> onPadSelected;
    std::function<void()> onRegionChanged;
    std::function<void (const juce::File&)> onFileDropped;
    std::function<void (int pad)> onOpenInstrument;   // the selected pad has a VST instrument: click opens its window

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void paintMarkerOverlay (juce::Graphics&);
    float crtRadius() const;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { dragOver = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dragOver = false; repaint(); }
    // drag & drop from Rezalica's sample browser (description "rzfile:<path>")
    bool isInterestedInDragSource (const SourceDetails& d) override { return d.description.toString().startsWith ("rzfile:"); }
    void itemDragEnter (const SourceDetails&) override { fileDragEnter ({}, 0, 0); }
    void itemDragExit (const SourceDetails&) override { fileDragExit ({}); }
    void itemDropped (const SourceDetails& d) override { filesDropped (juce::StringArray (d.description.toString().fromFirstOccurrenceOf ("rzfile:", false, false)), 0, 0); }

    void filesDropped (const juce::StringArray& files, int, int) override;

private:
    enum Drag { DragNone, DragStart, DragEnd, DragSlice, DragWarp };

    // warp markers (Ctrl + drag): the sample is stretched so the marker lands on the grid
    bool isWarpView() const { return sample != nullptr && sample->isWarped(); }
    double gridStepNorm() const;            // current grid resolution, as a fraction of the sample
    float snapToGrid (float v) const;
    int warpMarkerNear (float x) const;     // index into the shown warp markers, or -1
    const WarpSettings& shownWarp() const { return warpPreview ? warpWorking : sample->warp; }
    float displayPos (float v) const;       // stored position -> position shown during a pending warp
    void startWarpDrag (float x);
    bool beginPendingWarpMarker();          // creates the marker once the mouse really moves
    bool ensureWarped();                    // switches WARP on if needed
    juce::Rectangle<float> warpStrip() const { return waveArea().withHeight (18.0f); }
    void applyWarp();
    void drawWarpGrid (juce::Graphics&, juce::Rectangle<float> area);

    juce::Rectangle<float> waveArea() const;
    float xToNorm (float x) const;
    float normToX (float n) const;
    bool isChopSource() const { return sample != nullptr && sample == processor.getChopSource(); }
    bool isVisibleNorm (float n) const { return n >= viewStart && n <= viewStart + viewLength; }
    void setView (double start, double length);
    void zoomAround (float x, double factor);
    void scrollBarMoved (juce::ScrollBar*, double newRangeStart) override;
    double minViewLength() const;
    int sliceMarkerNear (float x) const;
    void showMenu (float x);

    RezalicaProcessor& processor;
    int pad = 0;
    SampleData::Ptr sample;
    Drag dragging = DragNone;
    int dragSlice = -1;
    bool dragOver = false;
    float playhead = -1.0f, previewHead = -1.0f;

    WarpSettings warpWorking;
    bool warpPreview = false;  // drawing warpWorking while the stretched sample is being computed
    int warpDragIndex = -1;
    bool warpPendingCreate = false, warpMoved = false, warpAwaiting = false;
    float warpPendingX = 0.0f;

    PadLevelMeter inMeter { processor, false }, outMeter { processor, true };   // (the mouse wheel zooms)
    touch::Pinch pinch;          // two fingers zoom (touch screens)
    juce::ScrollBar scrollBar { false };
    double viewStart = 0.0, viewLength = 1.0; // visible part of the sample (normalised)
};
} // namespace rz
