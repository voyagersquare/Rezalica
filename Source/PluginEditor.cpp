#include "PluginEditor.h"
#include "BinaryData.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>

/** Asked by the standalone app (RezalicaApp.cpp) before it quits: the editor asks to save changes. */
std::function<void (std::function<void()>)> rezalicaConfirmQuit;

namespace
{
const char* const padKeys = "1234qwerasdfzxcv"; // computer keyboard -> pads 1..16

void styleToggle (juce::TextButton& b, juce::Colour on = rz::colours::accent)
{
    b.setClickingTogglesState (true);
    b.setWantsKeyboardFocus (false);
    b.setColour (juce::TextButton::buttonOnColourId, on);
}
} // namespace

RezalicaEditor::RezalicaEditor (RezalicaProcessor& p)
    : AudioProcessorEditor (&p), processor (p), metronome (p.getSequencer()), ledBpm (p.getSequencer()), waveform (p)
{
    // the standalone sampler always starts empty: no samples, no steps, no notes
    // (JUCE's standalone wrapper would bring back the last session; saved work is in the project files,
    //  FILE > Open Recent and the crash recovery)
    if (processor.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
    {
        static bool startedFresh = false;
        if (! startedFresh)
        {
            startedFresh = true;
            processor.newProject();
        }
    }

    setLookAndFeel (&lnf);
    setWantsKeyboardFocus (true);

    auto& apvts = processor.getApvts();
    auto attachSlider = [&] (rz::Knob& k, const juce::String& id)
    {
        sliderAttachments.push_back (std::make_unique<SliderAttachment> (apvts, id, k.slider));
        k.slider.textFromValueFunction = nullptr;
        k.slider.setNumDecimalPlacesToDisplay (2);
        addAndMakeVisible (k);
    };

    // ---- header ----
    for (auto* b : { &loadChopButton, &lazyButton, &seqButton, &pianoRollButton, &stopButton, &undoButton, &redoButton })
    {
        b->setWantsKeyboardFocus (false);
        addAndMakeVisible (*b);
    }
    styleToggle (seqButton, rz::colours::accent2);
    loadChopButton.onClick = [this] { chooseChopFile(); };
    styleToggle (lazyButton, juce::Colour (0xffe0413a));
    lazyButton.setTooltip ("Lazy Chop: waits in silence; the first pad / key / MIDI note you hit starts the selected pad's sample "
                           "(first marker), every next hit sets a marker there. Slices fill A1, A2, A3... Click again to stop.");
    lazyButton.onClick = [this]
    {
        if (processor.isLazyChopActive())
            processor.stopLazyChop();
        else if (processor.pushUndo ("Lazy chop"), processor.startLazyChop())
            selectPad (0);
        lazyButton.setToggleState (processor.isLazyChopActive(), juce::dontSendNotification);
        refreshChopControls();
        waveform.refresh();
    };
    sliceCountLabel.setJustificationType (juce::Justification::centredLeft);
    sliceCountLabel.setColour (juce::Label::textColourId, rz::colours::dim);
    addAndMakeVisible (sliceCountLabel);

    for (int b = 0; b < rz::numBanks; ++b)
    {
        auto& bb = bankButtons[(size_t) b];
        bb.setButtonText (juce::String::charToString ((juce::juce_wchar) ('A' + b)));
        bb.setClickingTogglesState (true);
        bb.setRadioGroupId (4711);
        bb.setWantsKeyboardFocus (false);
        bb.setTooltip ("Bank " + bb.getButtonText() + " (pads " + rz::padLabel (b * rz::padsPerBank) + "-" + rz::padLabel (b * rz::padsPerBank + 15) + ")"
                       "   Ctrl+click: bank volume   right-click: mute / copy / paste");
        bb.onClick = [this, b] { if (bankButtons[(size_t) b].getToggleState()) setBank (b); };
        bb.processor = &processor;
        bb.bank = b;
        bb.onCtrlClick = [this, b] { showBankVolume (b); };
        bb.onRightClick = [this, b] { showBankMenu (b); };
        addAndMakeVisible (bb);
    }
    seqButton.onClick = [this] { toggleSequencerWindow(); };

    // standalone app: project files and audio device settings (in a DAW the DAW does this)
    isStandalone = processor.wrapperType == juce::AudioProcessor::wrapperType_Standalone;
    for (auto* b : { &fileButton, &sceneButton, &deckButton, &munjaButton, &samplingButton, &browserButton, &masterFxButton })
    {
        b->setWantsKeyboardFocus (false);
        addChildComponent (*b);
        b->setVisible (isStandalone);
    }
    // transport keys (symbols) next to the LED tempo display
    for (auto* k : { &recKey, &playKey, &pauseKey, &stopKey, &clickKey })
    {
        addChildComponent (*k);
        k->setVisible (isStandalone);
    }
    metronome.setShowClickButton (false); // the metronome key sits next to the transport now
    clickKey.onClick = [this]
    {
        auto& s = processor.getSequencer();
        s.metronome = ! s.metronome.load();
        grabKeyboardFocus();
    };
    clickKey.onRightClick = [this]
    {
        auto& s = processor.getSequencer();
        juce::PopupMenu m;
        m.addSectionHeader ("Click volume");
        for (int i = 1; i <= 10; ++i)
            m.addItem (i, juce::String (i * 10) + " %", true, juce::roundToInt (s.metronomeLevel.load() * 10.0f) == i);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&clickKey), [this] (int r)
        {
            if (r > 0) processor.getSequencer().metronomeLevel = (float) r / 10.0f;
        });
    };
    recKey.onClick = [this]
    {
        auto& s = processor.getSequencer();
        s.recording = ! s.recording.load();
        grabKeyboardFocus();
    };
    playKey.onClick = [this]
    {
        auto& s = processor.getSequencer();
        if (s.isPaused()) s.resumePlayback();
        else if (! s.internalPlay.load()) s.playPattern();
        grabKeyboardFocus();
    };
    pauseKey.onClick = [this]
    {
        auto& s = processor.getSequencer();
        if (s.isPaused()) s.resumePlayback(); else s.pausePlayback();
        grabKeyboardFocus();
    };
    stopKey.onClick = [this] { processor.getSequencer().stopPressed(); grabKeyboardFocus(); }; // twice = hard stop
    addChildComponent (metronome);
    metronome.setVisible (isStandalone);
    addChildComponent (autosaveLabel);
    autosaveLabel.setVisible (isStandalone);
    autosaveLabel.setColour (juce::Label::textColourId, rz::colours::dim);
    autosaveLabel.setFont (juce::FontOptions (11.0f));
    autosaveLabel.setJustificationType (juce::Justification::centredLeft);
    autosaveLabel.setFont (juce::FontOptions (10.0f));
    styleToggle (samplingButton, juce::Colour (0xffe0413a));
    styleToggle (browserButton, rz::colours::accent2);
    styleToggle (masterFxButton, rz::colours::accent);
    samplingButton.setTooltip ("Record from the audio input or resample Rezalica's output onto the selected pad");
    browserButton.setTooltip ("Sample browser: preview files and load them onto pads");
    masterFxButton.setTooltip ("EQ, compressor and limiter on Rezalica's output");
    samplingButton.onClick = [this] { toggleToolWindow (samplingWindow, samplingButton, 0); };
    browserButton.onClick = [this] { toggleBrowser(); };
    sceneButton.setButtonText ("SONG");
    sceneButton.setTooltip ("Song: chain patterns into the scene, the scene into a song");
    tempoSlider.setSliderStyle (juce::Slider::LinearBar);
    tempoSlider.setRange (40.0, 240.0, 0.1);
    tempoSlider.setTextValueSuffix (" BPM");
    tempoSlider.setWantsKeyboardFocus (false);
    tempoSlider.setColour (juce::Slider::trackColourId, rz::colours::panelLight.brighter (0.15f));
    tempoSlider.setTooltip ("Project tempo: the sequencer, song, metronome and warped samples follow it (drag or double-click to type)");
    tempoSlider.onValueChange = [this] { processor.getSequencer().bpm = (float) tempoSlider.getValue(); };
    tempoSlider.setValue (processor.getSequencer().bpm.load(), juce::dontSendNotification);
    addChildComponent (tempoSlider);   // kept for its callbacks; the LED display shows the tempo now
    addAndMakeVisible (ledBpm);

    // ---- MIDI: learn names of the controls, the MIDI key and its manager ----
    rz::setLearnId (gainKnob.slider, "pad.gain");       rz::setLearnId (panKnob.slider, "pad.pan");
    rz::setLearnId (pitchKnob.slider, "pad.pitch");     rz::setLearnId (attackKnob.slider, "pad.attack");
    rz::setLearnId (releaseKnob.slider, "pad.release"); rz::setLearnId (startKnob.slider, "pad.start");
    rz::setLearnId (endKnob.slider, "pad.end");
    rz::setLearnId (loopButton, "pad.loop");     rz::setLearnId (reverseButton, "pad.reverse");
    rz::setLearnId (gateButton, "pad.gate");     rz::setLearnId (muteButton, "pad.mute");
    rz::setLearnId (recKey, "transport.rec");    rz::setLearnId (playKey, "transport.play");
    rz::setLearnId (pauseKey, "transport.pause"); rz::setLearnId (stopKey, "transport.stop");
    rz::setLearnId (clickKey, "transport.metronome");
    for (int b = 0; b < rz::numBanks; ++b)
        rz::setLearnId (bankButtons[(size_t) b], "bank." + juce::String::charToString ((juce::juce_wchar) ('A' + b)));
    rz::setLearnId (ledBpm, "tempo");
    midiControl = std::make_unique<rz::MidiControl> (processor, *this, isStandalone);
    midiControl->onMessage = [this] (const juce::String& m) { showStatus (m); };
    midiControl->exitButton = &midiButton;
    midiControl->onPadNotesChanged = [this] { repaint(); for (auto& p : pads) p->repaint(); };
    midiControl->onLearnModeChanged = [this] (bool on)
    {
        midiButton.setToggleState (on, juce::dontSendNotification);
        midiButton.setButtonText (on ? "MIDI LEARN" : "MIDI");
        resized();
    };
    midiButton.setWantsKeyboardFocus (false);
    midiButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffffd23a));
    midiButton.setTooltip ("MIDI: MIDI Learn (knobs, faders, buttons, DECK), which notes play the pads, controllers, "
                           "presets per controller, MIDI clock in / out. Blinks when MIDI comes in.");
    midiButton.onClick = [this] { midiControl->showMenu (&midiButton); };
    addAndMakeVisible (midiButton);
    if (isStandalone)
    {
        loadChopButton.setVisible (false); // the BROWSER loads samples in the standalone app
        stopButton.setVisible (false);
    }
    masterFxButton.onClick = [this] { toggleToolWindow (masterFxWindow, masterFxButton, 2); };
    if (isStandalone)
        if (auto* holder = juce::StandalonePluginHolder::getInstance())
        {
            holder->getMuteInputValue().setValue (false); // the input is only recorded, never sent to the output
            // MIDI keyboards / controllers work right away: if no MIDI input is switched on yet, switch them all on
            auto& dm = holder->deviceManager;
            const auto inputs = juce::MidiInput::getAvailableDevices();
            bool anyOn = false;
            for (auto& d : inputs) anyOn = anyOn || dm.isMidiInputDeviceEnabled (d.identifier);
            if (! anyOn)
                for (auto& d : inputs) dm.setMidiInputDeviceEnabled (d.identifier, true);
        }
    if (isStandalone && ! rz::isMobile)
    {
        // a quick look for newly installed plug-ins a few seconds after the start (only new / changed files are loaded)
        juce::Component::SafePointer<RezalicaEditor> safeScan (this);
        juce::Timer::callAfterDelay (4000, [safeScan]
        {
            if (safeScan != nullptr && ! safeScan->processor.pluginHost->isScanning())
                safeScan->processor.pluginHost->startScan (true);
        });
    }
    fileButton.setTooltip ("New / Open / Save / Save As project, Export Song, Audio Settings");
    sceneButton.setTooltip ("Scenes and song: chain patterns into scenes, scenes into a song");
    styleToggle (sceneButton, juce::Colour (0xffffc94a));
    sceneButton.getProperties().set ("rockerRed", true);
    seqButton.getProperties().set ("rockerRed", true);
    pianoRollButton.getProperties().set ("rockerRed", true);
    deckButton.getProperties().set ("rockerRed", true);
    munjaButton.getProperties().set ("rockerRed", true);
    samplingButton.getProperties().set ("rockerRed", true);
    lazyButton.getProperties().set ("rockerRed", true);
    stopButton.getProperties().set ("rockerRed", true);
    for (auto* b : { &fileButton, &browserButton, &midiButton, &samplingButton, &masterFxButton,
                     &lazyButton, &undoButton, &redoButton, &seqButton, &pianoRollButton,
                     &sceneButton, &deckButton, &munjaButton, &stopButton, &loadChopButton })
        b->getProperties().set ("onMetal", true);
    styleToggle (playButton, juce::Colour (0xff6fd36f));
    playButton.setTooltip ("Play the selected pattern: step sequencer + piano roll (space bar). Independent of scenes / song");
    stopPlayButton.setTooltip ("Stop (space bar)");
    playButton.onClick = [this]
    {
        auto& s = processor.getSequencer();
        if (playButton.getToggleState()) s.playPattern(); else s.stopPlayback();
        grabKeyboardFocus();
    };
    stopPlayButton.onClick = [this] { processor.getSequencer().stopPlayback(); grabKeyboardFocus(); };
    fileButton.onClick = [this] { showFileMenu(); };
    sceneButton.onClick = [this] { toggleSceneWindow(); };
    styleToggle (deckButton, juce::Colour (0xff9fd3ff));
    deckButton.setTooltip ("DECK: a turntable for scratching samples (drag one from the BROWSER onto the record)");
    deckButton.onClick = [this] { showDock (dockDeck); };
    styleToggle (munjaButton, juce::Colour (0xffff8a6a));
    munjaButton.setTooltip ("COMP: MUNJA, a FET compressor / peak limiter (1176 style) on every pad, ON / OFF per pad - it shows the selected pad's");
    munjaButton.onClick = [this] { showDock (dockMunja); };
    undoButton.onClick = [this] { if (processor.undo()) selectPad (processor.selectedPad.load()); };
    redoButton.onClick = [this] { if (processor.redo()) selectPad (processor.selectedPad.load()); };
    styleToggle (pianoRollButton, rz::colours::accent2);
    pianoRollButton.setTooltip ("Piano roll: draw notes for melodic samples and drums");
    pianoRollButton.onClick = [this] { togglePianoRoll(); };
    stopButton.onClick = [this] { processor.stopAll(); };
    loadChopButton.setTooltip ("Load an audio file onto the selected pad. Choose a chop mode to slice it.");

    chopModeBox.addItem ("Off (no chop)", 7);
    chopModeBox.addSeparator();
    chopModeBox.addItem ("2 slices", 1);
    chopModeBox.addItem ("4 slices", 2);
    chopModeBox.addItem ("8 slices", 3);
    chopModeBox.addItem ("16 slices", 4);
    chopModeBox.addItem ("Transients", 5);
    chopModeBox.addItem ("Manual", 6);
    chopModeBox.setWantsKeyboardFocus (false);
    chopModeBox.setTooltip ("Changing this re-chops the selected pad's sample automatically");
    chopModeBox.onChange = [this] { processor.pushUndo ("Chop mode"); processor.setChopMode (chopModeFromBox()); refreshChopControls(); };
    addAndMakeVisible (chopModeBox);

    sensitivitySlider.setSliderStyle (juce::Slider::LinearBar);
    sensitivitySlider.setRange (0.0, 100.0, 1.0);
    sensitivitySlider.textFromValueFunction = [] (double v) { return "Sens " + juce::String ((int) v) + "%"; };
    sensitivitySlider.setWantsKeyboardFocus (false);
    sensitivitySlider.setColour (juce::Slider::trackColourId, rz::colours::accent2.withAlpha (0.5f));
    sensitivitySlider.setTooltip ("Transient sensitivity: higher finds more slices (up to 64)");
    sensitivitySlider.onDragStart = [this] { processor.pushUndo ("Transient sensitivity"); };
    sensitivitySlider.onValueChange = [this]
    {
        processor.setTransientSensitivity ((float) sensitivitySlider.getValue() / 100.0f);
        refreshChopControls();
    };
    addAndMakeVisible (sensitivitySlider);

    attachSlider (masterKnob, "master");
    masterKnob.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    masterKnob.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 14);
    masterKnob.slider.setColour (juce::Slider::textBoxTextColourId, rz::colours::ink);
    masterKnob.label.setColour (juce::Label::textColourId, rz::colours::ink);
    masterKnob.label.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    masterKnob.slider.setNumDecimalPlacesToDisplay (1);
    masterKnob.slider.setTextValueSuffix (" dB");
    masterKnob.slider.setColour (juce::Slider::trackColourId, rz::colours::accent.withAlpha (0.5f));

    // ---- waveform ----
    addAndMakeVisible (waveform);
    waveform.onPadSelected = [this] (int pad) { selectPad (pad); };
    waveform.onRegionChanged = [this] { refreshPadControls(); };
    waveform.onOpenInstrument = [this] (int pad) { openInstrumentWindow (pad); };
    waveform.onFileDropped = [this] (const juce::File& f)
    {
        processor.pushUndo ("Load sample");
        if (processor.loadFileForChopping (f))
            selectPad (processor.selectedPad.load());
        refreshChopControls();
    };

    // ---- selected pad controls ----
    // the pad's name sits in the sample view (top left), in the amber of the waveform
    padTitle.setFont (juce::FontOptions (17.0f, juce::Font::bold));
    padTitle.setColour (juce::Label::textColourId, rz::colours::accent2);
    padTitle.setInterceptsMouseClicks (false, false);
    waveform.addAndMakeVisible (padTitle);

    auto setupPadKnob = [this] (rz::Knob& k, double lo, double hi, double step, double def, const juce::String& suffix,
                                std::function<void (rz::PadSettings&, float)> apply)
    {
        k.slider.setRange (lo, hi, step);
        k.slider.setDoubleClickReturnValue (true, def);
        k.slider.setTextValueSuffix (suffix);
        k.slider.onDragStart = [this, &k] { processor.pushUndo ("Pad " + k.label.getText().toLowerCase()); };
        k.slider.onValueChange = [this, &k, apply]
        {
            apply (processor.getEngine().getPad (processor.selectedPad.load()), (float) k.slider.getValue());
            waveform.repaint();
        };
        addAndMakeVisible (k);
    };

    setupPadKnob (gainKnob, -36.0, 12.0, 0.1, 0.0, " dB", [] (rz::PadSettings& s, float v) { s.gainDb = v; });
    setupPadKnob (panKnob, -1.0, 1.0, 0.01, 0.0, "", [] (rz::PadSettings& s, float v) { s.pan = v; });
    setupPadKnob (pitchKnob, -24.0, 24.0, 0.01, 0.0, " st", [] (rz::PadSettings& s, float v) { s.pitch = v; });
    setupPadKnob (attackKnob, 0.0, 2000.0, 0.1, 1.0, " ms", [] (rz::PadSettings& s, float v) { s.attackMs = v; });
    setupPadKnob (releaseKnob, 0.0, 4000.0, 0.1, 30.0, " ms", [] (rz::PadSettings& s, float v) { s.releaseMs = v; });
    setupPadKnob (startKnob, 0.0, 1.0, 0.0001, 0.0, "", [] (rz::PadSettings& s, float v) { s.start = juce::jmin (v, s.end.load() - 0.0001f); });
    setupPadKnob (endKnob, 0.0, 1.0, 0.0001, 1.0, "", [] (rz::PadSettings& s, float v) { s.end = juce::jmax (v, s.start.load() + 0.0001f); });
    attackKnob.slider.setSkewFactorFromMidPoint (100.0);
    releaseKnob.slider.setSkewFactorFromMidPoint (300.0);
    pitchKnob.slider.setNumDecimalPlacesToDisplay (1);
    panKnob.slider.getProperties().set ("bipolar", true);
    pitchKnob.slider.getProperties().set ("bipolar", true);

    auto setupPadToggle = [this] (juce::TextButton& b, std::function<void (rz::PadSettings&, bool)> apply, juce::Colour on)
    {
        styleToggle (b, on);
        b.onClick = [this, &b, apply]
        {
            processor.pushUndo ("Pad " + b.getButtonText().toLowerCase());
            apply (processor.getEngine().getPad (processor.selectedPad.load()), b.getToggleState());
        };
        addAndMakeVisible (b);
    };
    setupPadToggle (loopButton, [] (rz::PadSettings& s, bool v) { s.loop = v; }, rz::colours::accent);
    setupPadToggle (reverseButton, [] (rz::PadSettings& s, bool v) { s.reverse = v; }, rz::colours::accent);
    setupPadToggle (gateButton, [] (rz::PadSettings& s, bool v) { s.gate = v; }, rz::colours::accent);
    setupPadToggle (muteButton, [] (rz::PadSettings& s, bool v) { s.mute = v; }, juce::Colour (0xffe0413a));
    gateButton.setTooltip ("Play only while the pad / key / MIDI note is held");

    chokeBox.addItem ("No choke", 1);
    for (int g = 1; g <= 8; ++g)
        chokeBox.addItem ("Choke " + juce::String (g), g + 1);
    chokeBox.setWantsKeyboardFocus (false);
    chokeBox.setTooltip ("Choke group: a hit on this pad stops the other pads of the same group (e.g. open / closed hi-hat)");
    chokeBox.onChange = [this]
    {
        processor.pushUndo ("Choke group");
        processor.getEngine().getPad (processor.selectedPad.load()).chokeGroup = chokeBox.getSelectedId() - 1;
        for (auto& p : pads) p->repaint();
    };
    addAndMakeVisible (chokeBox);

    normalizeButton.setWantsKeyboardFocus (false);
    normalizeButton.setTooltip ("NORMALIZE (peak): turns what the pad plays up or down so its loudest peak reaches the chosen level, "
                                "without changing the dynamics, then BOUNCES it to a new WAV that is loaded back here for more work. "
                                "-1 dBFS is a good default; -3 dBFS or lower leaves room for mixing.");
    normalizeButton.onClick = [this] { showNormalizeMenu(); };
    addAndMakeVisible (normalizeButton);

    trimButton.setTooltip ("Trim / truncate: keep only the orange part between the markers as a new sample on this pad "
                           "(saved in Documents/Rezalica/Trimmed)");
    trimButton.onClick = [this]
    {
        const int pad = processor.selectedPad.load();
        processor.pushUndo ("Trim");
        if (processor.trimPad (pad))
            selectPad (pad);
    };
    loopButton.setTooltip ("Loop: plays the part between the markers over and over while you hold the pad / key / MIDI note");
    styleToggle (warpButton);
    warpButton.setTooltip ("Time stretch / warp this pad's sample on or off (settings: STRETCH...)");
    warpButton.onClick = [this]
    {
        const int pad = processor.selectedPad.load();
        auto ws = processor.getWarpSettings (pad);
        ws.enabled = warpButton.getToggleState();
        if (processor.getEngine().getPadSample (pad) == nullptr)
            warpButton.setToggleState (false, juce::dontSendNotification);
        else
        {
            processor.pushUndo (ws.enabled ? "Warp on" : "Warp off");
            processor.requestWarp (pad, ws); // stretches in the background
        }
    };
    stretchButton.setTooltip ("Open the time stretch / warp window");
    stretchButton.onClick = [this] { showStretchWindow(); };
    for (auto* b : { &renderButton, &clearPadButton, &trimButton, &warpButton, &stretchButton })
    {
        b->setWantsKeyboardFocus (false);
        addAndMakeVisible (*b);
    }
    renderButton.setButtonText ("BOUNCE");
    renderButton.setTooltip ("Bounce: saves the warped (time-stretched) sample as a new WAV "
                             "(Documents/Rezalica/Bounced) and uses it instead of the original. NORMALIZE bounces its result too.");
    renderButton.onClick = [this]
    {
        const int pad = processor.selectedPad.load();
        processor.pushUndo ("Bounce");
        if (processor.consolidatePad (pad))
            selectPad (pad);
    };
    clearPadButton.onClick = [this] { processor.pushUndo ("Clear pad"); processor.clearPad (processor.selectedPad.load()); };

    // ---- pads ----
    const int startBank = juce::jlimit (0, rz::numBanks - 1, processor.currentBank.load());
    for (int i = 0; i < rz::padsPerBank; ++i)
    {
        auto pad = std::make_unique<rz::PadButton> (processor, startBank * rz::padsPerBank + i, juce::String::charToString ((juce::juce_wchar) padKeys[i]));
        pad->onSelect = [this] (int idx)
        {
            // a plain click: one pad, and the start of a Shift+click range
            multiSelection.fill (false);
            selectionAnchor = idx;
            refreshMultiSelection();
            selectPad (idx);
        };
        pad->onMultiSelect = [this] (int idx, juce::ModifierKeys mods)
        {
            if (mods.isShiftDown())
            {
                multiSelection.fill (false);
                for (int i = juce::jmin (selectionAnchor, idx); i <= juce::jmax (selectionAnchor, idx); ++i)
                    multiSelection[(size_t) i] = true;
            }
            else
            {
                if (multiSelectedCount() == 0)
                    multiSelection[(size_t) selectionAnchor] = true;
                multiSelection[(size_t) idx] = ! multiSelection[(size_t) idx];
            }
            refreshMultiSelection();
            return true;
        };
        pad->getMultiCount = [this] { return multiSelectedCount(); };
        pad->onClearSelected = [this] { clearSelectedPads(); };
        pad->onChokeGroup = [this] (int idx, int group) { setChokeGroup (idx, group); };
        pad->onDeselect = [this] { multiSelection.fill (false); refreshMultiSelection(); };
        pad->onLoadRequest = [this] (int idx) { choosePadFile (idx); };
        pad->onInstrument = [this] (int idx, const juce::String& id) { loadInstrumentToPad (idx, id); };
        pad->onOpenInstrument = [this] (int idx) { openInstrumentWindow (idx); };
        pad->onRemoveInstrument = [this] (int idx) { processor.clearInstrument (idx); };
        pad->onLoadPendingInstrument = [this] (int idx)
        {
            juce::String err;
            const auto name = processor.getPendingInstrumentName (idx);
            if (processor.loadPendingInstrument (idx, err)) { selectPad (idx); openInstrumentWindow (idx); }
            else juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "VST instrument", name + ": " + err);
        };
        pad->onClear = [this] (int idx) { processor.pushUndo ("Clear pad"); processor.clearPad (idx); processor.clearInstrument (idx); };
        pad->onCopy = [this] (int idx) { processor.copyPad (idx); };
        pad->onPaste = [this] (int idx) { processor.pushUndo ("Paste pad"); processor.pastePad (idx); selectPad (idx); };
        pad->onChop = [this] (int idx, int mode) { processor.pushUndo ("Chop"); processor.chopPadSample (idx, mode); selectPad (0); refreshChopControls(); };
        addAndMakeVisible (*pad);
        rz::setLearnId (*pad, "padnote"); // in MIDI Learn a pad learns the note that plays it
        pads.push_back (std::move (pad));
    }
    for (int i = 0; i < rz::numPads; ++i)
        lastHits[(size_t) i] = processor.getEngine().hitCounter[(size_t) i].load();

    // ---- effects (per pad: they always edit the selected pad) ----
    auto fxKnob = [this] (rz::Knob& k, double lo, double hi, double def, double skewMid, int decimals,
                          const juce::String& suffix, std::atomic<float> rz::PadFx::* member)
    {
        k.slider.setRange (lo, hi, 0.0);
        if (skewMid > 0.0) k.slider.setSkewFactorFromMidPoint (skewMid);
        k.slider.setDoubleClickReturnValue (true, def);
        k.slider.setNumDecimalPlacesToDisplay (decimals);
        k.slider.setTextValueSuffix (suffix);
        k.slider.onDragStart = [this, &k] { processor.pushUndo ("Effect " + k.label.getText().toLowerCase()); };
        k.slider.onValueChange = [this, &k, member]
        {
            processor.getEngine().getPad (processor.selectedPad.load()).effects.*member = (float) k.slider.getValue();
        };
        fxKnobBindings.push_back ({ &k, member });
        addAndMakeVisible (k);
    };
    auto fxToggle = [this] (juce::TextButton& b, std::atomic<bool> rz::PadFx::* member)
    {
        styleToggle (b);
        b.onClick = [this, &b, member]
        {
            processor.pushUndo ("Effect " + b.getButtonText().toLowerCase());
            processor.getEngine().getPad (processor.selectedPad.load()).effects.*member = b.getToggleState();
            refreshPadNames(); // FX badge on the pad
        };
        fxToggleBindings.push_back ({ &b, member });
        addAndMakeVisible (b);
    };

    fxToggle (filterOnButton, &rz::PadFx::filterOn);
    fxKnob (cutoffKnob, 20.0, 20000.0, 20000.0, 1000.0, 0, " Hz", &rz::PadFx::cutoff);
    fxKnob (resoKnob, 0.0, 1.0, 0.0, 0.0, 2, "", &rz::PadFx::resonance);
    fxToggle (satOnButton, &rz::PadFx::satOn);
    fxKnob (tubeKnob, 0.0, 1.0, 0.0, 0.0, 2, "", &rz::PadFx::tube);
    fxKnob (tapeKnob, 0.0, 1.0, 0.0, 0.0, 2, "", &rz::PadFx::tape);
    fxKnob (solidKnob, 0.0, 1.0, 0.0, 0.0, 2, "", &rz::PadFx::solid);
    tubeKnob.slider.setTooltip ("Tube: warm, mostly even harmonics");
    tapeKnob.slider.setTooltip ("Tape: soft compression and gently rounded highs");
    solidKnob.slider.setTooltip ("Solid state: firmer transistor-style clipping, odd harmonics");

    filterTypeBox.addItemList (rz::FxChain::filterTypeNames(), 1);
    filterTypeBox.setWantsKeyboardFocus (false);
    filterTypeBox.setTooltip ("Analog ladder filter: low-pass, high-pass or band-pass, 12 or 24 dB/oct");
    filterTypeBox.onChange = [this]
    {
        processor.pushUndo ("Filter type");
        auto& fx = processor.getEngine().getPad (processor.selectedPad.load()).effects;
        const int type = filterTypeBox.getSelectedId() - 1;
        fx.filterType = type;
        // sensible cutoff when switching between low-pass / high-pass / band-pass
        const float c = fx.cutoff.load();
        if (type >= 2 && type <= 3 && c > 15000.0f) fx.cutoff = 20.0f;
        if (type <= 1 && c < 30.0f)                 fx.cutoff = 20000.0f;
        if (type >= 4 && (c < 30.0f || c > 15000.0f)) fx.cutoff = 1000.0f;
        cutoffKnob.slider.setValue (fx.cutoff.load(), juce::dontSendNotification);
    };
    addAndMakeVisible (filterTypeBox);
    filterTypeLabel.setText ("TYPE", juce::dontSendNotification);
    filterTypeLabel.setJustificationType (juce::Justification::centred);
    filterTypeLabel.setColour (juce::Label::textColourId, rz::colours::dim);
    addAndMakeVisible (filterTypeLabel);
    fxToggle (delayOnButton, &rz::PadFx::delayOn);
    fxKnob (timeKnob, 10.0, 2000.0, 375.0, 400.0, 0, " ms", &rz::PadFx::delayTime);
    fxKnob (feedbackKnob, 0.0, 0.95, 0.35, 0.0, 2, "", &rz::PadFx::feedback);
    fxKnob (mixKnob, 0.0, 1.0, 0.3, 0.0, 2, "", &rz::PadFx::delayMix);
    fxToggle (reverbOnButton, &rz::PadFx::reverbOn);
    fxKnob (reverbSizeKnob, 0.0, 1.0, 0.6, 0.0, 2, "", &rz::PadFx::reverbSize);
    fxKnob (reverbDampKnob, 0.0, 1.0, 0.4, 0.0, 2, "", &rz::PadFx::reverbDamp);
    fxKnob (reverbWidthKnob, 0.0, 1.0, 1.0, 0.0, 2, "", &rz::PadFx::reverbWidth);
    fxKnob (reverbMixKnob, 0.0, 1.0, 0.3, 0.0, 2, "", &rz::PadFx::reverbMix);

    delayDivBox.addItemList (RezalicaProcessor::getDelayDivisionNames(), 1);
    delayDivBox.setWantsKeyboardFocus (false);
    delayDivBox.onChange = [this]
    {
        processor.pushUndo ("Delay sync");
        processor.getEngine().getPad (processor.selectedPad.load()).effects.delayDiv = delayDivBox.getSelectedId() - 1;
        timeKnob.setEnabled (delayDivBox.getSelectedId() == 1);
    };
    addAndMakeVisible (delayDivBox);
    delayDivLabel.setText ("SYNC", juce::dontSendNotification);
    delayDivLabel.setJustificationType (juce::Justification::centred);
    delayDivLabel.setColour (juce::Label::textColourId, rz::colours::dim);
    addAndMakeVisible (delayDivLabel);

    fxTitle.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    fxTitle.setColour (juce::Label::textColourId, rz::colours::accent);
    addAndMakeVisible (fxTitle);

    for (auto* b : { &copyFxButton, &pasteFxButton, &fxToAllButton })
    {
        b->setWantsKeyboardFocus (false);
        addAndMakeVisible (*b);
    }
    copyFxButton.setTooltip ("Copy the selected pad's effects");
    pasteFxButton.setTooltip ("Paste copied effects onto the selected pad");
    fxToAllButton.setTooltip ("Copy the selected pad's effects to every pad of the current bank");
    copyFxButton.onClick = [this]
    {
        fxClipboard = processor.getEngine().getPad (processor.selectedPad.load()).effects.toValueTree();
        pasteFxButton.setEnabled (true);
    };
    pasteFxButton.setEnabled (false);
    pasteFxButton.onClick = [this]
    {
        if (fxClipboard.isValid())
        {
            processor.pushUndo ("Paste effects");
            processor.getEngine().getPad (processor.selectedPad.load()).effects.fromValueTree (fxClipboard);
            refreshFxControls();
            refreshPadNames();
        }
    };
    fxToAllButton.onClick = [this]
    {
        processor.pushUndo ("Effects to bank");
        const auto fx = processor.getEngine().getPad (processor.selectedPad.load()).effects.toValueTree();
        const int first = processor.currentBank.load() * rz::padsPerBank;
        for (int i = first; i < first + rz::padsPerBank; ++i)
            processor.getEngine().getPad (i).effects.fromValueTree (fx);
        refreshPadNames();
    };

    processor.padsChanged.addChangeListener (this);
    processor.instrumentsChanged.addChangeListener (this);
    processor.pluginsAboutToChange[&instrumentWindow] = [this] { instrumentWindow = nullptr; };

    lastPlayedCounter = processor.getEngine().playedCounter.load();

    // on the silver faceplate the print is dark
    sliceCountLabel.setColour (juce::Label::textColourId, rz::colours::dim); // in the dark sample panel now
    autosaveLabel.setColour (juce::Label::textColourId, rz::colours::ink.withAlpha (0.7f));
    fxTitle.setColour (juce::Label::textColourId, juce::Colours::white);
    if (isStandalone)
    {
        // the window can be resized and maximised (full screen); the layout grows with it
        setResizable (true, false);
        setResizeLimits (rz::isMobile ? 400 : 1400, rz::isMobile ? 480 : 740, 8000, 5000);
    }
    // the built-in effects are gone: the mixer below hosts third-party effects on BUS A-D and MASTER
    for (auto* c : builtInFxComponents())
        c->setVisible (false);
    masterFxButton.setVisible (false);
    mixer = std::make_unique<rz::MixerPanel> (processor);
    addAndMakeVisible (*mixer);
    // the selected pad's own effects (6 slots), next to its knobs
    padFx = std::make_unique<rz::MixerPanel> (processor, rz::padChainBase + processor.selectedPad.load());
    addAndMakeVisible (*padFx);
    fxTitle.setText (rz::isMobile ? "MIXER   BUS A-D are sends: the fader = effect amount"
                                  : "MIXER   BUS A-D are sends: the fader = effect amount   drag effects from BROWSER > EFFECTS", juce::dontSendNotification);

    // (for testing on a computer: REZALICA_LAYOUT=phone shows the phone layout)
    const auto testLayout = rz::isMobile ? juce::String() : juce::SystemStats::getEnvironmentVariable ("REZALICA_LAYOUT", {});
    const bool testPortrait = testLayout.startsWith ("portrait");
    const bool testPhone = testPortrait || (! rz::isMobile && juce::SystemStats::getEnvironmentVariable ("REZALICA_LAYOUT", {}) == "phone");
    if (testPortrait) portraitMode = true;
    if constexpr (rz::isMobile)
    {
        // a tablet / phone: the whole desktop layout is scaled to fit the screen (landscape)
        // (the app scaled the whole interface to the screen already - JUCE's global scale - and chose the layout)
        phoneMode = rz::touch::mobileLayout().phone;
        portraitMode = rz::touch::mobileLayout().portrait;
    }
    if (testPhone) phoneMode = true;
    {
        if (phoneMode || rz::isMobile)
        {
            for (auto [b, page] : { std::pair<juce::TextButton*, int> { &phonePadsButton, phonePads }, { &phoneEditButton, phoneEdit }, { &phoneMixButton, phoneMix } })
            {
                b->setClickingTogglesState (false);
                b->setWantsKeyboardFocus (false);
                b->setColour (juce::TextButton::buttonOnColourId, rz::colours::accent2);
                b->onClick = [this, page] { setPhonePage (page); };
                addChildComponent (*b);
                b->setVisible (phoneMode);
            }
            phonePadsButton.setTooltip ("HOME: the sample and the pads (closes any open window)");
            closePageButton.setWantsKeyboardFocus (false);
            closePageButton.setTooltip ("Close this window (back to HOME)");
            closePageButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xffe0413a));
            closePageButton.onClick = [this] { setPhonePage (phonePads); };
            addChildComponent (closePageButton);
            phoneEditButton.setTooltip ("The selected pad: sample, knobs, keys and its EFFECTS");
            phoneMixButton.setTooltip ("The mixer: BUS A-D and MASTER");
        }
        if (rz::isMobile || testPhone)
        {
            if (rz::isMobile) longPress = std::make_unique<rz::touch::LongPress> (*this);
            touchKeys = std::make_unique<rz::touch::TouchKeys> (*this);
            addAndMakeVisible (*touchKeys);
        }
    }
    setSize (isStandalone ? 1530 : 1240, isStandalone ? 784 : 772);
    if (testPhone && ! testPortrait) { setResizeLimits (900, 480, 8000, 5000); setSize (1245, 560); }
    if (testPortrait) { setResizeLimits (400, 700, 8000, 5000); setSize (testLayout == "portrait-phone" ? 430 : 600, testLayout == "portrait-phone" ? 955 : 1000); }
    if (isStandalone)
    {
        lastAutosaveTime = lastVersionTime = juce::Time::getMillisecondCounterHiRes();
        processor.markProjectSaved(); // a fresh start has nothing to save
        juce::Component::SafePointer<RezalicaEditor> safeVersion (this);
        processor.beforeRiskyStep = [safeVersion] (const juce::String& reason) { if (safeVersion != nullptr) safeVersion->saveVersion (reason); };
        juce::Component::SafePointer<RezalicaEditor> safeQuit (this);
        rezalicaConfirmQuit = [safeQuit] (std::function<void()> quit)
        {
            if (safeQuit != nullptr) safeQuit->confirmDiscardChanges ("closing Rezalica", quit);
            else quit();
        };
        if (rz::AppSettings::get().getBoolValue ("browserOpen", false) && ! phoneMode)
            toggleBrowser(); // the docked browser stays open between sessions
        juce::Component::SafePointer<RezalicaEditor> safe (this);
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->checkCrashRecovery(); });
    }
    setBank (startBank);
    selectPad (juce::jlimit (0, rz::numPads - 1, processor.selectedPad.load()));
    refreshPadNames();
    refreshChopControls();
    startTimerHz (30);
}

RezalicaEditor::~RezalicaEditor()
{
    stopTimer();
    midiControl = nullptr;
    processor.padsChanged.removeChangeListener (this);
    processor.instrumentsChanged.removeChangeListener (this);
    processor.pluginsAboutToChange.erase (&instrumentWindow);
    instrumentWindow = nullptr;
    sequencerWindow = nullptr;
    dockedSequencer = nullptr;
    dockedPianoRoll = nullptr;
    dockedSong = nullptr;
    dockedDeck = nullptr;
    dockedMunja = nullptr;
    samplingWindow = nullptr;
    browserPanel = nullptr;
    masterFxWindow = nullptr;
    if (isStandalone)
    {
        rezalicaConfirmQuit = nullptr;
        rz::AppSettings::getRunningFlag().deleteFile(); // a clean exit: nothing to recover next time
    }
    stretchWindow = nullptr;
    sceneWindow = nullptr;
    pianoRollWindow = nullptr;
    setLookAndFeel (nullptr);
}

//==============================================================================
void RezalicaEditor::setBank (int bank)
{
    bank = juce::jlimit (0, rz::numBanks - 1, bank);
    processor.currentBank = bank;
    for (int i = 0; i < (int) pads.size(); ++i)
        pads[(size_t) i]->setIndex (bank * rz::padsPerBank + i);
    for (int b = 0; b < rz::numBanks; ++b)
        bankButtons[(size_t) b].setToggleState (b == bank, juce::dontSendNotification);
    refreshPadNames();
    for (auto& p : pads)
        p->setSelected (p->getIndex() == processor.selectedPad.load());
    refreshMultiSelection();
    repaint (padArea);
}

void RezalicaEditor::selectPad (int pad, bool grabFocus)
{
    processor.selectedPad = pad;
    waveformPad = pad;
    if (processor.padHasInstrument (pad))
        processor.aimMelodicAt (pad); // an instrument pad: the piano roll plays it (when its MELODIC pad was empty)
    if (padFx != nullptr) padFx->showChain (rz::padChainBase + pad); // EFFECTS shows this pad's chain
    if (pad / rz::padsPerBank != processor.currentBank.load())
        setBank (pad / rz::padsPerBank);
    for (auto& p : pads)
        p->setSelected (p->getIndex() == pad);
    waveform.setPad (pad, true);   // (jumps to the part of the sample this pad plays)
    refreshPadControls();
    refreshFxControls();
    if (grabFocus)
        grabKeyboardFocus();
}

void RezalicaEditor::refreshChopControls()
{
    const int mode = processor.getChopMode();
    const int id = mode == RezalicaProcessor::chop2 ? 1 : mode == RezalicaProcessor::chop4 ? 2
                 : mode == RezalicaProcessor::chop8 ? 3 : mode == RezalicaProcessor::chopTransients ? 5
                 : mode == RezalicaProcessor::chopManual ? 6 : mode == RezalicaProcessor::chopOff ? 7 : 4;
    chopModeBox.setSelectedId (id, juce::dontSendNotification);

    const bool transient = mode == RezalicaProcessor::chopTransients;
    if (sensitivitySlider.isVisible() != transient)
    {
        sensitivitySlider.setVisible (transient);
        resized();
    }
    if (! sensitivitySlider.isMouseButtonDown())
        sensitivitySlider.setValue (processor.getTransientSensitivity() * 100.0, juce::dontSendNotification);

    const int n = processor.getNumSlices();
    juce::String text;
    if (n > rz::padsPerBank)
        text = juce::String (n) + " slices  A-" + juce::String::charToString ((juce::juce_wchar) ('A' + (n - 1) / rz::padsPerBank));
    else if (n > 0)
        text = juce::String (n) + " slices";
    if (processor.isLazyChopWaiting())
        text = "LAZY: hit a pad to start";
    else if (processor.isLazyChopActive())
        text = "LAZY: " + juce::String (n) + " slices";
    sliceCountLabel.setText (text, juce::dontSendNotification);
}

void RezalicaEditor::refreshPadControls()
{
    const int pad = processor.selectedPad.load();
    auto& s = processor.getEngine().getPad (pad);

    auto name = processor.getPadName (pad);
    padTitle.setText ("PAD " + rz::padLabel (pad) + (name.isNotEmpty() ? "  -  " + name : juce::String ("  -  empty")),
                      juce::dontSendNotification);

    gainKnob.slider.setValue (s.gainDb.load(), juce::dontSendNotification);
    panKnob.slider.setValue (s.pan.load(), juce::dontSendNotification);
    pitchKnob.slider.setValue (s.pitch.load(), juce::dontSendNotification);
    attackKnob.slider.setValue (s.attackMs.load(), juce::dontSendNotification);
    releaseKnob.slider.setValue (s.releaseMs.load(), juce::dontSendNotification);
    startKnob.slider.setValue (s.start.load(), juce::dontSendNotification);
    endKnob.slider.setValue (s.end.load(), juce::dontSendNotification);

    loopButton.setToggleState (s.loop.load(), juce::dontSendNotification);
    reverseButton.setToggleState (s.reverse.load(), juce::dontSendNotification);
    gateButton.setToggleState (s.gate.load(), juce::dontSendNotification);
    muteButton.setToggleState (s.mute.load(), juce::dontSendNotification);
    chokeBox.setSelectedId (juce::jlimit (0, 8, s.chokeGroup.load()) + 1, juce::dontSendNotification);
    warpButton.setToggleState (processor.isPadWarped (pad), juce::dontSendNotification);
    renderButton.setEnabled (processor.isPadWarped (pad));
}

void RezalicaEditor::refreshFxControls()
{
    const int pad = processor.selectedPad.load();
    const auto& fx = processor.getEngine().getPad (pad).effects;
    for (auto& b : fxKnobBindings)
        b.knob->slider.setValue ((fx.*(b.member)).load(), juce::dontSendNotification);
    for (auto& b : fxToggleBindings)
        b.button->setToggleState ((fx.*(b.member)).load(), juce::dontSendNotification);
    delayDivBox.setSelectedId (fx.delayDiv.load() + 1, juce::dontSendNotification);
    filterTypeBox.setSelectedId (fx.filterType.load() + 1, juce::dontSendNotification);
    timeKnob.setEnabled (fx.delayDiv.load() == 0);
    fxTitle.setText (rz::isMobile ? "MIXER" : "MIXER   drag effects from BROWSER > EFFECTS into the slots", juce::dontSendNotification);
}

//==============================================================================
/** The window of a pad's VST instrument (its own editor, or generic sliders). */
struct RezalicaEditor::InstrumentWindow : public juce::DocumentWindow
{
    std::unique_ptr<rz::StayOnTopOfRezalica> onTopHelper;
    InstrumentWindow (RezalicaEditor& o, int padIndex, juce::AudioProcessor& p)
        : juce::DocumentWindow ("PAD " + rz::padLabel (padIndex) + "  -  " + p.getName(), rz::colours::background,
                                juce::DocumentWindow::closeButton),
          owner (o), pad (padIndex)
    {
        juce::AudioProcessorEditor* ed = nullptr;
        {
            rz::AppSettings::PluginActivity activity ("opening the window of " + p.getName());
            ed = p.createEditorIfNeeded();
        }
        if (ed == nullptr)
            ed = new juce::GenericAudioProcessorEditor (p);
        setUsingNativeTitleBar (true);
        setContentOwned (ed, true);
        setResizable (ed->isResizable(), false);
        onTopHelper = std::make_unique<rz::StayOnTopOfRezalica> (*this);
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
    }
    void closeButtonPressed() override
    {
        juce::Component::SafePointer<RezalicaEditor> safe (&owner);
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->instrumentWindow = nullptr; });
        setVisible (false);
    }
    RezalicaEditor& owner;
    int pad;
};

void RezalicaEditor::openInstrumentWindow (int pad)
{
    instrumentWindow = nullptr;
    if (auto* p = processor.getInstrument (pad))
        instrumentWindow = std::make_unique<InstrumentWindow> (*this, pad, *p);
}

void RezalicaEditor::loadInstrumentToPad (int pad, const juce::String& identifier)
{
    const auto* d = processor.pluginHost->findByIdentifier (identifier);
    if (d == nullptr) return;
    const auto desc = *d;
    processor.safetySave ("before loading " + desc.name);
    juce::String error;
    if (! processor.loadInstrument (pad, desc, error))
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "VST instrument", desc.name + ": " + error);
        return;
    }
    processor.aimMelodicAt (pad); // the piano roll plays it (when its MELODIC pad was empty)
    selectPad (pad);
    openInstrumentWindow (pad);
}

void RezalicaEditor::refreshPadNames()
{
    for (auto& p : pads)
    {
        p->setSampleName (processor.getPadName (p->getIndex()));
        // badge: the mixer bus of the pad when it is not MASTER
        const int bus = processor.getEngine().busForPad (p->getIndex());
        p->setBusBadge (bus > 0 ? juce::String::charToString ((juce::juce_wchar) ('A' + bus - 1)) : juce::String());
    }

    for (int b = 0; b < rz::numBanks; ++b)
    {
        bool used = false;
        for (int i = 0; i < rz::padsPerBank && ! used; ++i)
            used = processor.getEngine().getPadSample (b * rz::padsPerBank + i) != nullptr;
        const auto letter = juce::String::charToString ((juce::juce_wchar) ('A' + b));
        const bool muted = processor.isBankMuted (b);
        bankButtons[(size_t) b].setButtonText (letter + (used ? " *" : "") + (muted ? " M" : ""));
        if (muted) bankButtons[(size_t) b].setColour (juce::TextButton::buttonColourId, juce::Colour (0xff8a2a26));
        else       bankButtons[(size_t) b].removeColour (juce::TextButton::buttonColourId); // grey rubber
        bankButtons[(size_t) b].setColour (juce::TextButton::buttonOnColourId, muted ? juce::Colour (0xffe0413a) : rz::colours::accent);
        bankButtons[(size_t) b].repaint();
    }
}

void RezalicaEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    refreshPadNames();
    refreshChopControls();
    waveform.refresh();
    refreshPadControls();
    refreshFxControls();
    if (processor.currentBank.load() != pads[0]->getIndex() / rz::padsPerBank)
        setBank (processor.currentBank.load());
    for (auto& p : pads)
        p->setSelected (p->getIndex() == processor.selectedPad.load());
}

void RezalicaEditor::timerCallback()
{
    // the FX mark on the pads that have effects of their own
    if (++fxMarkTick % 10 == 0)
        for (auto& p : pads)
            p->setHasFx (processor.padHasEffects (p->getIndex()) || processor.getEngine().getPad (p->getIndex()).munja.on.load());
    // the MIDI key blinks when MIDI comes in
    if (const int a = processor.midiActivity.load(); a != lastMidiActivity) { lastMidiActivity = a; midiBlink = 3; }
    if (midiBlink > 0 && --midiBlink == 0) midiButton.removeColour (juce::TextButton::buttonColourId);
    else if (midiBlink > 0) midiButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff6fd36f));
    if (messageTicks > 0 && --messageTicks == 0) autosaveLabel.setText ({}, juce::dontSendNotification);
    // a double STOP also clears the reverb / delay tails of the mixer's plug-ins
    if (const int hs = processor.getSequencer().hardStops.load(); hs != lastHardStops)
    {
        lastHardStops = hs;
        processor.clearEffectTails();
    }
    // the sound card's output delay (driver latency + one buffer): the playheads show what is heard
    if (isStandalone && ++latencyPoll % 15 == 0)
        if (auto* holder = juce::StandalonePluginHolder::getInstance())
            if (auto* dev = holder->deviceManager.getCurrentAudioDevice())
                processor.deviceOutputLatencySamples = juce::jmax (0, dev->getOutputLatencyInSamples()) + juce::jmax (0, dev->getCurrentBufferSizeSamples());
    for (int i = 0; i < rz::numPads; ++i)
    {
        const int h = processor.getEngine().hitCounter[(size_t) i].load();
        const bool hit = h != lastHits[(size_t) i];
        lastHits[(size_t) i] = h;
        for (auto& p : pads)
            if (p->getIndex() == i)
                hit ? p->flash() : p->decay();
    }

    // Lazy Chop: collect the slice markers the audio thread recorded
    if (processor.isLazyChopActive() || lastLazyState)
    {
        processor.updateLazyChop();
        const bool lazy = processor.isLazyChopActive();
        lazyButton.setToggleState (lazy, juce::dontSendNotification);
        if (lazy != lastLazyState)
            refreshChopControls();
        lastLazyState = lazy;
        lastPlayedCounter = processor.getEngine().playedCounter.load(); // pads hits are markers now, don't follow them
    }

    // the sample view shows the selected pad, or the pad last played by hand (MIDI / computer keyboard / mouse) -
    // and jumps to the part of the sample that pad plays (not for the sequencer / piano roll: no jumping while it plays)
    if (waveformPad < 0) waveformPad = processor.selectedPad.load();
    if (waveform.getShownPad() != waveformPad && ! processor.isLazyChopActive())
        waveform.setPad (waveformPad, true);

    // sampling, SP style: while REC waits for a pad, the empty pads blink; the next pad hit gets the take
    {
        const bool armed = processor.padChoiceArmed.load();
        const bool blinkOn = (juce::Time::getMillisecondCounter() / 250) % 2 == 0;
        for (auto& p : pads)
            p->setArmed (armed && blinkOn && processor.getEngine().getPadSample (p->getIndex()) == nullptr);
    }

    // follow pads played from MIDI / computer keyboard: show them in the waveform
    const int played = processor.getEngine().playedCounter.load();
    if (played != lastPlayedCounter)
    {
        lastPlayedCounter = played;
        const int pad = processor.getEngine().lastPlayedPad.load();
        if (processor.padChoiceArmed.load() && pad >= 0 && pad < rz::numPads)
        {
            // the hit chooses the pad that gets the take (it does not sound); the take itself
            // started with REC and waits for the input above the threshold
            processor.padChoiceArmed = false;
            selectPad (pad, false);
            if (! processor.getRecorder().isBusy() && ! processor.hasTake())
                processor.startRecording (processor.armedRecordOptions);
        }
        // a pad played from MIDI / the computer keyboard is selected too (knobs, EFFECTS, the sample view zoomed to its part)
        else if (pad >= 0 && pad < rz::numPads && ! processor.isLazyChopActive())
        {
            if (pad != processor.selectedPad.load())
                selectPad (pad, false);
            else
                waveform.setPad (pad, true);
        }
    }

    waveform.updatePlayhead();

    // the selected pad can also be changed from the sequencer window or the browser
    const int sel = processor.selectedPad.load();
    if (lastSelectedPad >= 0 && sel != lastSelectedPad)
        selectPad (sel, false);
    lastSelectedPad = sel;
    if (processor.currentBank.load() != pads[0]->getIndex() / rz::padsPerBank)
        setBank (processor.currentBank.load()); // bank changed from the sequencer window
    for (auto& p : pads)
        p->setSelected (p->getIndex() == sel);

    if (isStandalone)
    {
        seqButton.setToggleState (dockView == dockSequencer, juce::dontSendNotification);
        pianoRollButton.setToggleState (dockView == dockPianoRoll, juce::dontSendNotification);
        sceneButton.setToggleState (dockView == dockSong, juce::dontSendNotification);
        deckButton.setToggleState (dockView == dockDeck, juce::dontSendNotification);
        munjaButton.setToggleState (dockView == dockMunja, juce::dontSendNotification);
    }
    else if (sequencerWindow != nullptr)
        seqButton.setToggleState (sequencerWindow->isVisible(), juce::dontSendNotification);

    warpButton.setButtonText (processor.isWarpBusy() ? "WARP..." : "WARP");

    if (isStandalone)
    {
        {
            auto& sq = processor.getSequencer();
            const bool blinkOn = (juce::Time::getMillisecondCounter() / 300) % 2 == 0;
            playKey.setActive (sq.internalPlay.load());
            pauseKey.setActive (sq.isPaused());
            pauseKey.setBlink (sq.isPaused() && ! blinkOn);
            recKey.setActive (sq.recording.load());
            clickKey.setActive (sq.metronome.load() || sq.countingIn.load());
            {
                // the pendulum swings with the beat while playing
                const double ppqPerMs = juce::jmax (20.0f, sq.effectiveBpm.load()) / 60000.0;
                const auto beat = (juce::int64) (juce::Time::getMillisecondCounterHiRes() * ppqPerMs);
                clickKey.setSwing (sq.internalPlay.load() ? (beat % 2) == 0 : true);
            }
            recKey.setBlink (sq.recording.load() && (sq.countingIn.load() || ! sq.internalPlay.load()) && ! blinkOn); // blinks while armed / counting in
        }
        if (! titleButtonsDone)
            if (auto* dw = dynamic_cast<juce::DocumentWindow*> (getTopLevelComponent()); dw != nullptr && dw != (juce::Component*) this)
            {
                // minimise + maximise (full screen) + close, like every window
                dw->setTitleBarButtonsRequired (juce::DocumentWindow::allButtons, false);
                titleButtonsDone = true;
            }
        if (samplingWindow != nullptr) samplingButton.setToggleState (samplingWindow->isVisible(), juce::dontSendNotification);
        browserButton.setToggleState (browserPanel != nullptr && browserPanel->isVisible(), juce::dontSendNotification);
        if (! tempoSlider.isMouseButtonDown())
        {
            auto& sq = processor.getSequencer();
            tempoSlider.setValue (sq.syncToHost.load() ? sq.effectiveBpm.load() : sq.bpm.load(), juce::dontSendNotification);
        }
        if (masterFxWindow != nullptr) masterFxButton.setToggleState (masterFxWindow->isVisible(), juce::dontSendNotification);
        if (juce::Time::getMillisecondCounterHiRes() - lastAutosaveTime > 60000.0)
            autosave();
        // keep the space bar working: if nothing in the app has the keyboard focus, take it back
        // (only when the main window itself is the active one: never steal the keyboard from the piano roll,
        //  step sequencer or song window, which play / record from the computer keyboard themselves)
        auto* focused = juce::Component::getCurrentlyFocusedComponent();
        if ((focused == nullptr || focused->getPeer() != getPeer()) && isShowing() && juce::Process::isForegroundProcess()
            && juce::ModalComponentManager::getInstance()->getNumModalComponents() == 0)
            if (auto* peer = getPeer(); peer != nullptr && peer->isFocused())
                grabKeyboardFocus();
    }
    undoButton.setEnabled (processor.canUndo());
    redoButton.setEnabled (processor.canRedo());
    undoButton.setTooltip (processor.canUndo() ? "Undo: " + processor.getUndoName() + "  (Ctrl+Z)" : "Nothing to undo");
    redoButton.setTooltip (processor.canRedo() ? "Redo: " + processor.getRedoName() + "  (Ctrl+Y)" : "Nothing to redo");
    renderButton.setEnabled (processor.isPadWarped (processor.selectedPad.load()) && ! processor.isWarpBusy());
}

int RezalicaEditor::chopModeFromBox() const
{
    switch (chopModeBox.getSelectedId())
    {
        case 1: return RezalicaProcessor::chop2;
        case 2: return RezalicaProcessor::chop4;
        case 3: return RezalicaProcessor::chop8;
        case 5: return RezalicaProcessor::chopTransients;
        case 6: return RezalicaProcessor::chopManual;
        case 7: return RezalicaProcessor::chopOff;
        default: return RezalicaProcessor::chop16;
    }
}

//==============================================================================
void RezalicaEditor::askSaveFile (const juce::String& title, const juce::File& suggestion, const juce::String& wildcard,
                                  std::function<void (juce::File)> onChosen)
{
    if constexpr (rz::isMobile)
    {
        // a tablet / phone: just a name - the file goes into Rezalica's own folder (then it can be shared)
        auto* w = new juce::AlertWindow (title, "Name:", juce::MessageBoxIconType::NoIcon, this);
        w->addTextEditor ("name", suggestion.getFileNameWithoutExtension());
        w->addButton ("SAVE", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("CANCEL", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->setLookAndFeel (&lnf);
        const auto folder = suggestion.getParentDirectory();
        const auto ext = suggestion.getFileExtension();
        w->enterModalState (true, juce::ModalCallbackFunction::create ([w, folder, ext, onChosen] (int r)
        {
            const auto name = juce::File::createLegalFileName (w->getTextEditorContents ("name").trim());
            if (r != 1 || name.isEmpty()) { onChosen ({}); return; }
            folder.createDirectory();
            onChosen (folder.getChildFile (name + ext));
        }), true);
        return;
    }
    fileChooser = std::make_unique<juce::FileChooser> (title, suggestion, wildcard);
    fileChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                | juce::FileBrowserComponent::warnAboutOverwriting,
                              [onChosen] (const juce::FileChooser& fc) { onChosen (fc.getResult()); });
}

juce::File RezalicaEditor::importedFile (const juce::FileChooser& fc)
{
    const auto url = fc.getURLResult();
    if (url.isEmpty()) return {};
    if (url.isLocalFile()) return url.getLocalFile();
    // Android: a document of another app (Drive, Files ...) - copied into Rezalica's "Imported" folder first
    juce::String name;
    std::unique_ptr<juce::InputStream> in;
   #if JUCE_ANDROID
    const auto doc = juce::AndroidDocument::fromDocument (url);
    name = doc.getInfo().getName();
    in = doc.createInputStream();
   #else
    name = url.getFileName();
    in = url.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress));
   #endif
    if (in == nullptr) return {};
    if (name.isEmpty()) name = "Imported.wav";
    auto folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Rezalica").getChildFile ("Imported");
    folder.createDirectory();
    auto dest = folder.getChildFile (juce::File::createLegalFileName (name));
    if (dest.existsAsFile() && dest.getSize() != in->getTotalLength()) dest = dest.getNonexistentSibling();
    if (! dest.existsAsFile())
    {
        juce::FileOutputStream out (dest);
        if (! out.openedOk()) return {};
        out.writeFromInputStream (*in, -1);
    }
    return dest;
}

void RezalicaEditor::revealOrShare (const juce::File& f)
{
    if constexpr (rz::isMobile)
        shareBox = juce::ContentSharer::shareFilesScoped ({ juce::URL (f) }, [] (bool, const juce::String&) {}, this);
    else
        f.revealToUser();
}

void RezalicaEditor::choosePadFile (int pad)
{
    fileChooser = std::make_unique<juce::FileChooser> ("Load sample to pad " + juce::String (pad + 1), juce::File(),
                                                       processor.getFormatManager().getWildcardForAllFormats());
    fileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this, pad] (const juce::FileChooser& fc)
    {
        auto f = importedFile (fc);
        if (f.existsAsFile() && (processor.pushUndo ("Load sample"), processor.loadFileToPad (pad, f)))
            selectPad (pad);
    });
}

void RezalicaEditor::chooseChopFile()
{
    fileChooser = std::make_unique<juce::FileChooser> ("Load a sample (choose a chop mode afterwards)", juce::File(),
                                                       processor.getFormatManager().getWildcardForAllFormats());
    fileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc)
    {
        auto f = importedFile (fc);
        if (f.existsAsFile() && (processor.pushUndo ("Load sample"), processor.loadFileForChopping (f)))
        {
            selectPad (processor.selectedPad.load());
            refreshChopControls();
        }
    });
}

void RezalicaEditor::showBankVolume (int bank)
{
    auto popup = std::make_unique<rz::BankVolumePopup> (processor, bank, [this, bank] { bankButtons[(size_t) bank].repaint(); });
    juce::CallOutBox::launchAsynchronously (std::move (popup), bankButtons[(size_t) bank].getBounds(), this);
}

void RezalicaEditor::showBankMenu (int bank)
{
    const auto letter = juce::String::charToString ((juce::juce_wchar) ('A' + bank));
    juce::PopupMenu m;
    m.addSectionHeader ("BANK " + letter);
    m.addItem (1, "Mute bank " + letter, ! processor.isBankMuted (bank));
    m.addItem (2, "Unmute bank " + letter, processor.isBankMuted (bank));
    m.addSeparator();
    m.addItem (3, "Copy bank " + letter);
    m.addItem (4, "Paste bank to " + letter, processor.canPasteBank());
    m.addSeparator();
    m.addItem (5, "Bank volume...");
    m.addItem (6, "Reset bank volume (0 dB)", std::abs (processor.getBankGainDb (bank)) > 0.01f);
    m.addSeparator();
    {
        juce::PopupMenu send;
        const int cur = processor.getEngine().bankBus[(size_t) bank].load();
        for (int bi = 0; bi < rz::numBuses; ++bi)
            send.addItem (20 + bi, rz::busName (bi) + (bi == 0 ? "   (default)" : ""), true, cur == bi);
        m.addSubMenu ("Send bank " + letter + " to", send);
    }

    juce::Component::SafePointer<RezalicaEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&bankButtons[(size_t) bank]), [safe, bank] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& proc = safe->processor;
        switch (r)
        {
            case 1: proc.pushUndo ("Mute bank");   proc.setBankMute (bank, true);  break;
            case 2: proc.pushUndo ("Unmute bank"); proc.setBankMute (bank, false); break;
            case 3: proc.copyBank (bank); break;
            case 4: proc.pushUndo ("Paste bank");  proc.pasteBank (bank); break;
            case 5: safe->showBankVolume (bank); return;
            case 6: proc.pushUndo ("Bank volume"); proc.setBankGainDb (bank, 0.0f); break;
            default:
                if (r >= 20 && r < 20 + rz::numBuses) proc.getEngine().bankBus[(size_t) bank] = r - 20; // pads that follow the bank go there
                break;
        }
        safe->refreshPadNames();
        safe->selectPad (proc.selectedPad.load());
    });
}

//==============================================================================
void RezalicaEditor::showFileMenu()
{
    juce::PopupMenu m;
    m.addItem (1, "New Project            Ctrl+N");
    m.addItem (2, "Open Project...        Ctrl+O");
    const auto recent = rz::AppSettings::getRecentProjects();
    {
        juce::PopupMenu rm;
        for (int i = 0; i < recent.size(); ++i)
            rm.addItem (100 + i, juce::File (recent[i]).getFileNameWithoutExtension() + "    (" + juce::File (recent[i]).getParentDirectory().getFullPathName() + ")",
                        juce::File (recent[i]).existsAsFile());
        if (recent.isEmpty())
            rm.addItem (99, "(no recent projects)", false);
        else
        {
            rm.addSeparator();
            rm.addItem (99, "Clear the list");
        }
        m.addSubMenu ("Open Recent", rm);
    }
    m.addSeparator();
    m.addItem (3, "Save Project           Ctrl+S");
    m.addItem (4, "Save Project As...     Ctrl+Shift+S");
    if (isStandalone)
        m.addItem (9, "Restore Version...     (autosaved every 5 min)");
    m.addSeparator();
    m.addItem (7, "Export Song (WAV / MP3)...");
    m.addItem (8, "Export Song as MIDI...");
    m.addSeparator();
    m.addItem (5, "Audio Settings...");
    if (rz::isMobile && ! portraitMode)
    {
        // phones / tablets: the full desktop layout (smaller) or the compact one with pages (bigger)
        juce::PopupMenu lm;
        const auto choice = rz::AppSettings::get().getValue ("mobileLayout", "auto");
        lm.addItem (40, "Automatic (phone: compact, tablet: full)", true, choice == "auto");
        lm.addItem (41, "Full (everything at once, smaller)", true, choice == "full");
        lm.addItem (42, "Compact (pages, bigger keys)", true, choice == "compact");
        m.addSubMenu ("Layout", lm);
    }
    if (processor.currentProjectFile.existsAsFile())
    {
        m.addSeparator();
        m.addItem (6, "Show project in folder");
    }
    juce::Component::SafePointer<RezalicaEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&fileButton), [safe, recent] (int r)
    {
        if (safe == nullptr) return;
        if (r == 99) { rz::AppSettings::clearRecentProjects(); return; }
        if (r >= 100 && r < 100 + recent.size())
        {
            const juce::File f (recent[r - 100]);
            safe->confirmDiscardChanges ("opening another project", [safe, f] { if (safe != nullptr) safe->openProjectFile (f); });
            return;
        }
        switch (r)
        {
            case 1: safe->newProject(); break;
            case 2: safe->openProject(); break;
            case 3: safe->saveProject (false); break;
            case 4: safe->saveProject (true); break;
            case 5: safe->showAudioSettings(); break;
            case 6: safe->processor.currentProjectFile.revealToUser(); break;
            case 7: safe->exportSong (false); break;
            case 8: safe->exportSong (true); break;
            case 9: safe->showVersionsMenu(); break;
            case 40: case 41: case 42:
                rz::AppSettings::get().setValue ("mobileLayout", r == 40 ? "auto" : r == 41 ? "full" : "compact");
                rz::AppSettings::get().saveIfNeeded();
                safe->fitToParent();
                break;
            default: break;
        }
    });
}

void RezalicaEditor::toggleSceneWindow()
{
    if (isStandalone) { showDock (dockSong); return; } // inside the main window, like STEP SEQ / PIANO ROLL
    if (sceneWindow == nullptr)
    {
        sceneWindow = std::make_unique<rz::SceneWindow> (processor, lnf);
        sceneWindow->onClose = [this] { sceneButton.setToggleState (false, juce::dontSendNotification); };
    }
    const bool show = ! sceneWindow->isVisible();
    sceneWindow->setVisible (show);
    if (show)
        sceneWindow->toFront (true);
    sceneButton.setToggleState (show, juce::dontSendNotification);
}

void RezalicaEditor::exportSong (bool asMidi)
{
    if (processor.getSequencer().songLengthSteps() == 0)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Export song",
                                                "The song is empty. Open SONG and put the scene on the song steps first.");
        return;
    }
    if (! asMidi)
    {
        // audio: the export window with the options first
        juce::Component::SafePointer<RezalicaEditor> safe (this);
        juce::DialogWindow::LaunchOptions o;
        o.content.setOwned (new rz::ExportDialog (processor, [safe] (const RezalicaProcessor::ExportSettings& s)
        {
            if (safe != nullptr) safe->chooseExportFile (s);
        }));
        o.dialogTitle = "Export Song";
        o.dialogBackgroundColour = rz::colours::background;
        o.useNativeTitleBar = true;
        o.resizable = false;
        o.componentToCentreAround = this;
        if (auto* dw = o.launchAsync())
            dw->setLookAndFeel (&lnf);
        return;
    }
    auto folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Rezalica").getChildFile ("Export");
    folder.createDirectory();
    const auto name = processor.currentProjectFile != juce::File() ? processor.currentProjectFile.getFileNameWithoutExtension() : juce::String ("Rezalica Song");
    askSaveFile ("Export the song as MIDI", folder.getChildFile (name + ".mid"), "*.mid", [this] (juce::File f)
    {
        if (f == juce::File()) return;
        if (! f.hasFileExtension ("mid")) f = f.withFileExtension (".mid");
        if (processor.exportSongMidi (f)) revealOrShare (f);
        else juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Export song", "The song could not be exported.");
    });
}

void RezalicaEditor::chooseExportFile (const RezalicaProcessor::ExportSettings& settings)
{
    const bool mp3 = settings.format == RezalicaProcessor::ExportSettings::mp3;
    const juce::String ext = mp3 ? ".mp3" : ".wav";
    auto folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Rezalica").getChildFile ("Export");
    folder.createDirectory();
    const auto name = settings.title.isNotEmpty() ? juce::File::createLegalFileName (settings.title) : juce::String ("Rezalica Song");
    askSaveFile (mp3 ? "Export the song as MP3" : "Export the song as WAV", folder.getChildFile (name + ext), "*" + ext, [this, settings, ext] (juce::File f)
    {
        if (f == juce::File()) return;
        if (! f.hasFileExtension (ext.substring (1))) f = f.withFileExtension (ext);
        juce::MouseCursor::showWaitCursor();
        juce::String err;
        const bool ok = processor.exportSong (f, settings, err);
        juce::MouseCursor::hideWaitCursor();
        if (ok) revealOrShare (f);
        else juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Export song", "The song could not be exported.\n" + err);
    });
}

void RezalicaEditor::showAudioSettings()
{
    // JUCE's audio settings: device type (ASIO incl. ASIO4ALL and interface drivers, Windows Audio,
    // Windows Audio exclusive / low latency, DirectSound), output / input device, sample rate,
    // buffer size, active channels, test tone and MIDI inputs
    if (auto* holder = juce::StandalonePluginHolder::getInstance())
        holder->showAudioSettingsDialog();
}

void RezalicaEditor::newProject()
{
    juce::Component::SafePointer<RezalicaEditor> safe (this);
    confirmDiscardChanges ("starting a new project", [safe]
    {
        if (safe == nullptr) return;
        safe->processor.newProject();
        safe->updateWindowTitle();
        safe->selectPad (0);
    });
}

void RezalicaEditor::openProject()
{
    juce::Component::SafePointer<RezalicaEditor> safe (this);
    confirmDiscardChanges ("opening another project", [safe] { if (safe != nullptr) safe->chooseProjectToOpen(); });
}

void RezalicaEditor::chooseProjectToOpen()
{
    if constexpr (rz::isMobile)
    {
        // a tablet / phone: Rezalica's own projects, newest first, or a .rezalica file from another app
        auto folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Rezalica").getChildFile ("Projects");
        auto files = folder.findChildFiles (juce::File::findFiles, false, "*.rezalica");
        std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b) { return a.getLastModificationTime() > b.getLastModificationTime(); });
        juce::PopupMenu m;
        m.addSectionHeader ("Open a project");
        for (int i = 0; i < files.size(); ++i)
            m.addItem (1 + i, files[i].getFileNameWithoutExtension() + "      " + files[i].getLastModificationTime().formatted ("%d.%m.%Y %H:%M"));
        if (files.isEmpty()) m.addItem (999, "(no projects saved yet)", false);
        m.addSeparator();
        m.addItem (1000, "Import a project file from the device...");
        juce::Component::SafePointer<RezalicaEditor> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&fileButton), [safe, files] (int r)
        {
            if (safe == nullptr || r == 0) return;
            if (r >= 1 && r <= files.size()) { safe->openProjectFile (files[r - 1]); return; }
            if (r != 1000) return;
            safe->fileChooser = std::make_unique<juce::FileChooser> ("Open a Rezalica project", juce::File(), "*.rezalica");
            safe->fileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                            [safe] (const juce::FileChooser& fc)
            {
                if (safe == nullptr) return;
                auto f = importedFile (fc);
                if (f.existsAsFile()) safe->openProjectFile (f);
            });
        });
        return;
    }
    auto start = processor.currentProjectFile.existsAsFile() ? processor.currentProjectFile.getParentDirectory()
                                                             : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Rezalica");
    fileChooser = std::make_unique<juce::FileChooser> ("Open a Rezalica project", start, "*.rezalica");
    fileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc)
    {
        auto f = importedFile (fc);
        if (f.existsAsFile())
            openProjectFile (f);
    });
}

void RezalicaEditor::openProjectFile (const juce::File& f)
{
    processor.safetySave ("before opening " + f.getFileNameWithoutExtension());
    if (processor.loadProjectFromFile (f))
    {
        rz::AppSettings::addRecentProject (f);
        updateWindowTitle();
        selectPad (processor.selectedPad.load());
        refreshChopControls();
    }
    else
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Open project",
                                                "This file could not be opened as a Rezalica project.");
    }
}

void RezalicaEditor::toggleToolWindow (std::unique_ptr<rz::ToolWindow>& w, juce::TextButton& button, int which)
{
    if (w == nullptr)
    {
        juce::Component* content = nullptr;
        juce::String name;
        if (which == 0)
        {
            auto* panel = new rz::RecorderPanel (processor);
            panel->onAudioSettings = [this] { showAudioSettings(); };
            panel->onRecorded = [this] { selectPad (processor.selectedPad.load(), false); refreshChopControls(); };
            content = panel;
            name = "Rezalica - Sampling";
        }
        else if (which == 1)
        {
            content = new rz::BrowserPanel (processor);
            name = "Rezalica - Sample Browser";
        }
        else
        {
            content = new rz::MasterFxPanel (processor);
            name = "Rezalica - Master FX";
        }
        w = std::make_unique<rz::ToolWindow> (name, content, lnf, which == 1);
        juce::Component::SafePointer<juce::TextButton> safeButton (&button);
        w->onClose = [safeButton] { if (safeButton != nullptr) safeButton->setToggleState (false, juce::dontSendNotification); };
    }
    const bool show = ! w->isVisible();
    w->setVisible (show);
    if (show)
        w->toFront (true);
    button.setToggleState (show, juce::dontSendNotification);
}

int RezalicaEditor::multiSelectedCount() const
{
    int n = 0;
    for (auto m : multiSelection) if (m) ++n;
    return n;
}

void RezalicaEditor::refreshMultiSelection()
{
    for (auto& p : pads)
        p->setMultiSelected (multiSelection[(size_t) p->getIndex()]);
}

void RezalicaEditor::setChokeGroup (int clickedPad, int group)
{
    // several pads selected (Shift+click): all of them go into the group, else just the clicked pad
    std::vector<int> targets;
    if (multiSelectedCount() > 1)
    {
        for (int i = 0; i < rz::numPads; ++i)
            if (multiSelection[(size_t) i]) targets.push_back (i);
    }
    else
        targets.push_back (clickedPad);
    processor.pushUndo ("Choke group"); // one UNDO for all of them
    juce::StringArray names;
    for (int p : targets)
    {
        processor.getEngine().getPad (p).chokeGroup = group;
        names.add (rz::padLabel (p));
    }
    if (std::find (targets.begin(), targets.end(), processor.selectedPad.load()) != targets.end())
        chokeBox.setSelectedId (group + 1, juce::dontSendNotification);
    for (auto& p : pads) p->repaint();
    showStatus ((group > 0 ? "Choke " + juce::String (group) + ": " : juce::String ("No choke: ")) + names.joinIntoString (", "));
}

void RezalicaEditor::clearSelectedPads()
{
    const int n = multiSelectedCount();
    if (n == 0) return;
    processor.pushUndo ("Clear " + juce::String (n) + " pads"); // one UNDO brings them all back
    for (int i = 0; i < rz::numPads; ++i)
        if (multiSelection[(size_t) i])
            processor.clearPad (i);
    multiSelection.fill (false);
    refreshMultiSelection();
    selectPad (processor.selectedPad.load(), false);
    refreshPadNames();
}

void RezalicaEditor::toggleBrowser()
{
    if (browserPanel == nullptr)
    {
        browserPanel = std::make_unique<rz::BrowserPanel> (processor);
        addChildComponent (*browserPanel);
    }
    browserPanel->setVisible (! browserPanel->isVisible());
    browserButton.setToggleState (browserPanel->isVisible(), juce::dontSendNotification);
    rz::AppSettings::get().setValue ("browserOpen", browserPanel->isVisible());
    rz::AppSettings::get().saveIfNeeded();
    resized();
    repaint();
}

bool RezalicaEditor::shouldDropFilesWhenDraggedExternally (const juce::DragAndDropTarget::SourceDetails& d, juce::StringArray& files, bool& canMove)
{
    // browser files can also be dragged out of Rezalica (into a DAW or a folder)
    const auto desc = d.description.toString();
    if (! desc.startsWith ("rzfile:")) return false;
    files.add (desc.fromFirstOccurrenceOf ("rzfile:", false, false));
    canMove = false;
    return true;
}

void RezalicaEditor::autosave()
{
    lastAutosaveTime = juce::Time::getMillisecondCounterHiRes();
    juce::MemoryBlock state;
    processor.getStateInformation (state);
    if (state == lastAutosavedState)
        return; // nothing changed since the last autosave
    auto file = rz::AppSettings::getAutosaveFile();
    file.getParentDirectory().createDirectory();
    if (auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize()))
    {
        xml->setAttribute ("autosaveOf", processor.currentProjectFile.getFullPathName());
        if (xml->writeTo (file))
        {
            lastAutosavedState = state;
            autosaveLabel.setText ("Autosaved " + juce::Time::getCurrentTime().formatted ("%H:%M"), juce::dontSendNotification);
        }
    }
    // every 5 minutes (when something changed) a version of the work is kept as well
    if (juce::Time::getMillisecondCounterHiRes() - lastVersionTime >= 5.0 * 60000.0 && state != lastVersionState)
        saveVersion ("autosave");
}

void RezalicaEditor::saveVersion (const juce::String& reason)
{
    if (! isStandalone) return;
    lastVersionTime = juce::Time::getMillisecondCounterHiRes();
    juce::MemoryBlock state;
    processor.getStateInformation (state);
    if (state == lastVersionState)
        return; // the newest version already is this
    auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
    if (xml == nullptr) return;
    const auto song = processor.currentProjectFile != juce::File() ? processor.currentProjectFile.getFileNameWithoutExtension() : juce::String ("Untitled");
    xml->setAttribute ("autosaveOf", processor.currentProjectFile.getFullPathName());
    xml->setAttribute ("versionOf", song);
    xml->setAttribute ("versionReason", reason);
    auto folder = rz::AppSettings::getVersionsFolder();
    folder.createDirectory();
    const auto now = juce::Time::getCurrentTime();
    auto file = folder.getChildFile (now.formatted ("%Y-%m-%d_%H-%M-%S") + "  " + juce::File::createLegalFileName (song) + ".rezalica")
                      .getNonexistentSibling();
    if (! xml->writeTo (file)) return;
    lastVersionState = state;

    // keep the newest 50, and nothing older than 7 days (but always the newest 10)
    auto files = folder.findChildFiles (juce::File::findFiles, false, "*.rezalica");
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b) { return a.getFileName() > b.getFileName(); });
    for (int i = 10; i < files.size(); ++i)
        if (i >= 50 || (now - files[i].getLastModificationTime()).inDays() > 7.0)
            files[i].deleteFile();
}

void RezalicaEditor::showVersionsMenu()
{
    auto files = rz::AppSettings::getVersionsFolder().findChildFiles (juce::File::findFiles, false, "*.rezalica");
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b) { return a.getFileName() > b.getFileName(); });
    juce::PopupMenu m;
    m.addSectionHeader ("Versions of your work (newest first)");
    for (int i = 0; i < files.size(); ++i)
    {
        juce::String song, reason;
        if (auto xml = juce::parseXMLIfTagMatches (files[i], "REZALICA"))
        {
            song = xml->getStringAttribute ("versionOf");
            reason = xml->getStringAttribute ("versionReason");
        }
        const auto t = files[i].getLastModificationTime();
        m.addItem (1 + i, t.formatted ("%d.%m.  %H:%M") + "     " + (song.isNotEmpty() ? song : files[i].getFileNameWithoutExtension())
                              + (reason.isNotEmpty() && reason != "autosave" ? "     (" + reason + ")" : juce::String()));
    }
    if (files.isEmpty())
        m.addItem (999, "(no versions yet: one is kept every 5 minutes)", false);
    m.addSeparator();
    m.addItem (1000, "Show the versions folder");
    juce::Component::SafePointer<RezalicaEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&fileButton), [safe, files] (int r)
    {
        if (safe == nullptr || r == 0) return;
        if (r == 1000) { auto f = rz::AppSettings::getVersionsFolder(); f.createDirectory(); f.revealToUser(); return; }
        if (r < 1 || r > files.size()) return;
        const auto f = files[r - 1];
        safe->offerRestore (f, "Restore version",
                            "Open the version from " + f.getLastModificationTime().formatted ("%d.%m.%Y %H:%M") + "?\n"
                            "What you have now is kept as a version too (FILE > Restore Version).", true);
    });
}

void RezalicaEditor::offerRestore (const juce::File& file, const juce::String& title, const juce::String& message, bool saveCurrentFirst)
{
    juce::Component::SafePointer<RezalicaEditor> safe (this);
    juce::AlertWindow::showYesNoCancelBox (juce::MessageBoxIconType::QuestionIcon, title,
                                           message + "\n\n\"Without plug-ins\": effects and instruments are not loaded (if one of them crashed Rezalica); "
                                                     "each stays in the project and loads when you click it.",
                                           "Restore", "Without plug-ins", "Cancel", this,
                                           juce::ModalCallbackFunction::create ([safe, file, saveCurrentFirst] (int r)
    {
        if (safe == nullptr || r == 0) return;
        if (saveCurrentFirst) safe->saveVersion ("before restoring a version");
        safe->restoreFrom (file, r == 2);
    }));
}

void RezalicaEditor::restoreFrom (const juce::File& file, bool withoutPlugins)
{
    auto xml = juce::XmlDocument::parse (file);
    const juce::File original (xml != nullptr ? xml->getStringAttribute ("autosaveOf") : juce::String());
    if (processor.loadProjectFromFile (file, withoutPlugins))
    {
        processor.currentProjectFile = original; // Save goes back to the real project file
        processor.markProjectSaved();
        lastAutosavedState.reset();             // (so it is autosaved again)
        updateWindowTitle();
        selectPad (processor.selectedPad.load());
        refreshChopControls();
        refreshPadNames();
        if (const int skipped = processor.countPendingPlugins(); skipped > 0)
            showStatus (juce::String (skipped) + " plug-ins not loaded: click a \"(not loaded)\" slot / pad to load it");
    }
    else
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Restore", "This version could not be opened.");
    }
}

void RezalicaEditor::checkCrashRecovery()
{
    if (! isShowing())
    {
        // the main window opens after the splash screen: ask when it can be seen
        juce::Component::SafePointer<RezalicaEditor> safe (this);
        juce::Timer::callAfterDelay (250, [safe] { if (safe != nullptr) safe->checkCrashRecovery(); });
        return;
    }
    auto flag = rz::AppSettings::getRunningFlag();
    auto autosaved = rz::AppSettings::getAutosaveFile();
    const bool crashed = flag.existsAsFile() && autosaved.existsAsFile();
    flag.getParentDirectory().createDirectory();
    flag.replaceWithText (juce::Time::getCurrentTime().toISO8601 (true)); // removed again on a clean exit
    // which plug-in was Rezalica busy with when it stopped? (the file is removed after every plug-in step)
    auto activityFile = rz::AppSettings::getActivityFile();
    const auto culprit = activityFile.existsAsFile() ? activityFile.loadFileAsString().trim() : juce::String();
    activityFile.deleteFile();
    if (! crashed)
        return;

    // the newest of the autosave and the versions
    auto newest = autosaved;
    for (auto& f : rz::AppSettings::getVersionsFolder().findChildFiles (juce::File::findFiles, false, "*.rezalica"))
        if (f.getLastModificationTime() > newest.getLastModificationTime()) newest = f;

    offerRestore (newest, "Rezalica was not closed properly",
                  "Rezalica did not close normally last time (crash or power cut).\n"
                  + (culprit.isNotEmpty() ? "It happened while " + culprit + ".\n" : juce::String())
                  + "Restore your work from " + newest.getLastModificationTime().formatted ("%d.%m.%Y %H:%M") + "?\n"
                  "(Older versions: FILE > Restore Version.)", false);
}

void RezalicaEditor::saveProject (bool saveAs, std::function<void (bool)> done)
{
    if (! saveAs && processor.currentProjectFile != juce::File())
    {
        const bool ok = processor.saveProjectToFile (processor.currentProjectFile);
        if (! ok)
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Save project", "The project could not be saved.");
        else
            rz::AppSettings::addRecentProject (processor.currentProjectFile);
        updateWindowTitle();
        if (done) done (ok);
        return;
    }

    auto folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Rezalica").getChildFile ("Projects");
    folder.createDirectory();
    auto suggestion = processor.currentProjectFile != juce::File() ? processor.currentProjectFile
                                                                   : folder.getNonexistentChildFile ("Rezalica Project", ".rezalica", false);
    askSaveFile ("Save the Rezalica project", suggestion, "*.rezalica", [this, done] (juce::File f)
    {
        if (f == juce::File()) { if (done) done (false); return; }
        if (! f.hasFileExtension ("rezalica"))
            f = f.withFileExtension ("rezalica");
        const bool ok = processor.saveProjectToFile (f);
        if (! ok)
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Save project", "The project could not be saved.");
        else
            rz::AppSettings::addRecentProject (f);
        updateWindowTitle();
        if (done) done (ok);
    });
}

void RezalicaEditor::confirmDiscardChanges (const juce::String& what, std::function<void()> proceed)
{
    if (! processor.hasUnsavedChanges())
    {
        proceed();
        return;
    }
    const auto name = processor.currentProjectFile != juce::File() ? "\"" + processor.currentProjectFile.getFileNameWithoutExtension() + "\""
                                                                   : juce::String ("this project");
    auto* w = new juce::AlertWindow ("Save changes?", "Do you want to save the changes to " + name + " before " + what + "?\n"
                                     "If you don't save, your changes will be lost.", juce::MessageBoxIconType::QuestionIcon, this);
    w->addButton ("YES", 1, juce::KeyPress (juce::KeyPress::returnKey));  // save, then go on
    w->addButton ("NO", 2);                                                // don't save, go on
    w->addButton ("CANCEL", 0, juce::KeyPress (juce::KeyPress::escapeKey)); // stay
    juce::Component::SafePointer<RezalicaEditor> safe (this);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, proceed] (int r)
    {
        if (safe == nullptr || r == 0) return;   // Cancel: stay
        if (r == 2) { safe->askAboutSessionFiles (proceed); return; } // Don't Save: and the audio files made meanwhile?
        safe->saveProject (false, [proceed] (bool ok) { if (ok) proceed(); }); // Save (asks for a file the first time)
    }), true);
}

void RezalicaEditor::askAboutSessionFiles (std::function<void()> proceed)
{
    // like Ableton: the changes are not saved, so what about the audio files made for them?
    const auto files = processor.getUnsavedSessionFiles();
    if (files.isEmpty())
    {
        proceed();
        return;
    }
    juce::String list;
    for (int i = 0; i < juce::jmin (8, files.size()); ++i)
        list << "   " << files[i].getFileName() << "\n";
    if (files.size() > 8)
        list << "   ... and " << (files.size() - 8) << " more\n";
    auto* w = new juce::AlertWindow ("Audio files from this session",
                                     "In this session Rezalica made " + juce::String (files.size()) + " audio file" + (files.size() == 1 ? "" : "s")
                                     + " (bounce, normalize, trim, warp, recordings) that no saved project uses:\n\n" + list
                                     + "\nDELETE moves them to the Recycle Bin. KEEP leaves them in Documents/Rezalica.\n"
                                       "(Your own samples are never touched.)",
                                     juce::MessageBoxIconType::QuestionIcon, this);
    w->addButton ("DELETE", 1);
    w->addButton ("KEEP", 2, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<RezalicaEditor> safe (this);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, proceed] (int r)
    {
        if (safe == nullptr) return;
        if (r == 1) safe->processor.trashSessionFiles();
        else safe->processor.forgetSessionFiles();
        proceed();
    }), true);
}

void RezalicaEditor::updateWindowTitle()
{
    if (! isStandalone) return;
    if (auto* top = getTopLevelComponent(); top != nullptr && top != this)
        top->setName ("Rezalica" + (processor.currentProjectFile != juce::File()
                                        ? " - " + processor.currentProjectFile.getFileNameWithoutExtension() : juce::String()));
}

juce::Component* RezalicaEditor::dockedPanel() const
{
    if (dockView == dockSequencer) return dockedSequencer.get();
    if (dockView == dockPianoRoll) return dockedPianoRoll.get();
    if (dockView == dockSong) return dockedSong.get();
    if (dockView == dockDeck) return dockedDeck.get();
    if (dockView == dockMunja) return dockedMunja.get();
    return nullptr;
}

std::vector<juce::Component*> RezalicaEditor::builtInFxComponents()
{
    return { &copyFxButton, &pasteFxButton, &fxToAllButton,
             &filterOnButton, &filterTypeBox, &filterTypeLabel, &cutoffKnob, &resoKnob,
             &satOnButton, &tubeKnob, &tapeKnob, &solidKnob,
             &delayOnButton, &delayDivLabel, &delayDivBox, &timeKnob, &feedbackKnob, &mixKnob,
             &reverbOnButton, &reverbSizeKnob, &reverbDampKnob, &reverbWidthKnob, &reverbMixKnob };
}

std::vector<juce::Component*> RezalicaEditor::stripAndFxComponents()
{
    // (the pad title row with WARP / STRETCH / TRIM / BOUNCE / CLEAR stays)
    return { &gainKnob, &panKnob, &pitchKnob, &attackKnob, &releaseKnob, &startKnob, &endKnob,
             &loopButton, &reverseButton, &gateButton, &muteButton, &chokeBox, &normalizeButton,
             &fxTitle, mixer.get(), padFx.get() };
}

void RezalicaEditor::showStatus (const juce::String& text)
{
    autosaveLabel.setText (text, juce::dontSendNotification);
    messageTicks = 30 * 5; // a few seconds
}

void RezalicaEditor::showNormalizeMenu()
{
    const int pad = processor.selectedPad.load();
    if (processor.getEngine().getPadSample (pad) == nullptr)
        return;
    // peak normalization: the loudest peak goes to this level (dBFS)
    static const std::array<std::pair<float, const char*>, 6> targets {{
        { 0.0f, "0 dBFS  (full scale)" }, { -0.1f, "-0.1 dBFS" }, { -1.0f, "-1 dBFS  (recommended)" },
        { -2.0f, "-2 dBFS" }, { -3.0f, "-3 dBFS  (room for mixing)" }, { -6.0f, "-6 dBFS  (more room for mixing)" } }};
    juce::PopupMenu m;
    m.addSectionHeader ("Normalize " + rz::padLabel (pad) + ": loudest peak to");
    for (int i = 0; i < (int) targets.size(); ++i)
        m.addItem (i + 1, targets[(size_t) i].second, true, std::abs (targets[(size_t) i].first - normalizeTargetDb) < 0.01f);
    juce::Component::SafePointer<RezalicaEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&normalizeButton), [safe, pad] (int r)
    {
        if (safe == nullptr || r <= 0) return;
        auto& ed = *safe;
        ed.normalizeTargetDb = targets[(size_t) (r - 1)].first;
        ed.processor.pushUndo ("Normalize");
        const double change = ed.processor.normalizePad (pad, ed.normalizeTargetDb);
        if (std::isnan (change)) return;
        ed.selectPad (pad);
        // a moment of feedback on the key: how much it was turned up / down
        ed.normalizeButton.setButtonText ((change >= 0.0 ? "+" : "") + juce::String (change, 1) + " dB");
        juce::Timer::callAfterDelay (1800, [safe] { if (safe != nullptr) safe->normalizeButton.setButtonText ("NORMALIZE"); });
    });
}

void RezalicaEditor::showDock (int view)
{
    if (view == dockView) view = dockNone;   // the same button again closes it
    if (auto* old = dockedPanel()) old->setVisible (false);

    if (view != dockNone && dockView == dockNone)
    {
        // the pad controls and effects make room for the sequencer; remember what was showing
        hiddenByDock.clear();
        for (auto* c : stripAndFxComponents())
            if (c->isVisible()) { hiddenByDock.push_back (c); c->setVisible (false); }
    }
    else if (view == dockNone)
    {
        for (auto* c : hiddenByDock) c->setVisible (true);
        hiddenByDock.clear();
    }

    dockView = view;
    if (view == dockSequencer)
    {
        if (dockedSequencer == nullptr) { dockedSequencer = std::make_unique<rz::SequencerPanel> (processor); addChildComponent (*dockedSequencer); }
        dockedSequencer->setVisible (true);
    }
    else if (view == dockPianoRoll)
    {
        if (dockedPianoRoll == nullptr) { dockedPianoRoll = std::make_unique<rz::PianoRollPanel> (processor); addChildComponent (*dockedPianoRoll); }
        dockedPianoRoll->showDrums();
        dockedPianoRoll->setVisible (true);
    }
    else if (view == dockSong)
    {
        if (dockedSong == nullptr) { dockedSong = std::make_unique<rz::ScenePanel> (processor); addChildComponent (*dockedSong); }
        dockedSong->setVisible (true);
    }
    else if (view == dockDeck)
    {
        if (dockedDeck == nullptr) { dockedDeck = std::make_unique<rz::DeckPanel> (processor); addChildComponent (*dockedDeck); }
        dockedDeck->setVisible (true);
    }
    else if (view == dockMunja)
    {
        if (dockedMunja == nullptr) { dockedMunja = std::make_unique<rz::MunjaPanel> (processor); addChildComponent (*dockedMunja); }
        dockedMunja->setVisible (true);
    }
    seqButton.setToggleState (view == dockSequencer, juce::dontSendNotification);
    pianoRollButton.setToggleState (view == dockPianoRoll, juce::dontSendNotification);
    sceneButton.setToggleState (view == dockSong, juce::dontSendNotification);
    deckButton.setToggleState (view == dockDeck, juce::dontSendNotification);
    munjaButton.setToggleState (view == dockMunja, juce::dontSendNotification);
    resized();
    repaint();
    if (view == dockPianoRoll) dockedPianoRoll->focusEditor();
    else if (view == dockSequencer) dockedSequencer->grabKeyboardFocus();
    else if (view == dockSong) dockedSong->grabKeyboardFocus();
    else if (view == dockDeck) dockedDeck->grabKeyboardFocus();
}

void RezalicaEditor::togglePianoRoll()
{
    if (isStandalone) { showDock (dockPianoRoll); return; }
    if (pianoRollWindow == nullptr)
    {
        pianoRollWindow = std::make_unique<rz::PianoRollWindow> (processor, lnf);
        pianoRollWindow->onClose = [this] { pianoRollButton.setToggleState (false, juce::dontSendNotification); };
    }
    const bool show = ! pianoRollWindow->isVisible();
    if (show)
        if (auto* panel = dynamic_cast<rz::PianoRollPanel*> (pianoRollWindow->getContentComponent()))
            panel->showDrums();
    pianoRollWindow->setVisible (show);
    if (show)
        pianoRollWindow->toFront (true);
    pianoRollButton.setToggleState (show, juce::dontSendNotification);
}

void RezalicaEditor::showStretchWindow()
{
    if (stretchWindow == nullptr)
        stretchWindow = std::make_unique<rz::StretchWindow> (processor, lnf);
    stretchWindow->setVisible (true);
    stretchWindow->toFront (true);
}

void RezalicaEditor::toggleSequencerWindow()
{
    if (isStandalone) { showDock (dockSequencer); return; }
    if (sequencerWindow == nullptr)
    {
        sequencerWindow = std::make_unique<rz::SequencerWindow> (processor, lnf);
        sequencerWindow->onClose = [this] { seqButton.setToggleState (false, juce::dontSendNotification); };
    }

    const bool show = ! sequencerWindow->isVisible();
    sequencerWindow->setVisible (show);
    if (show)
        sequencerWindow->toFront (true);
    seqButton.setToggleState (show, juce::dontSendNotification);
}

//==============================================================================
bool RezalicaEditor::keyPressed (const juce::KeyPress& key)
{
    if (key.getModifiers().isCommandDown())
    {
        const int code = key.getKeyCode();
        const auto ch = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());
        if (isStandalone)
        {
            if (code == 'S' || ch == 's' || ch == 19) { saveProject (key.getModifiers().isShiftDown()); return true; }
            if (code == 'O' || ch == 'o' || ch == 15) { openProject(); return true; }
            if (code == 'N' || ch == 'n' || ch == 14) { newProject(); return true; }
        }
        if (code == 'Z' || ch == 'z' || ch == 26)
        {
            if (key.getModifiers().isShiftDown() ? processor.redo() : processor.undo())
                selectPad (processor.selectedPad.load());
            return true;
        }
        if (code == 'Y' || ch == 'y' || ch == 25)
        {
            if (processor.redo())
                selectPad (processor.selectedPad.load());
            return true;
        }
        return false;
    }

    const auto c = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());
    for (int i = 0; padKeys[i] != 0; ++i)
        if (c == (juce::juce_wchar) padKeys[i] || c == 'y')
            return true; // handled in keyStateChanged

    if (key == juce::KeyPress::spaceKey)
    {
        // the sampler's PLAY / STOP: the selected pattern, whatever the scenes / song contain
        processor.getSequencer().togglePatternPlay();
        return true;
    }
    if (key == juce::KeyPress::escapeKey && midiControl != nullptr && midiControl->isLearnMode())
    {
        midiControl->setLearnMode (false); // ESC ends MIDI Learn
        return true;
    }
    if (key == juce::KeyPress::escapeKey)
    {
        multiSelection.fill (false); // ESC also drops a multi-selection of pads
        refreshMultiSelection();
        processor.stopAll();
        return true;
    }
    return false;
}

bool RezalicaEditor::keyStateChanged (bool)
{
    bool used = false;
    // the docked step sequencer / piano roll play the computer keyboard themselves
    if (auto* panel = dockedPanel(); panel != nullptr && dockView != dockSong && dockView != dockDeck && panel->hasKeyboardFocus (true))
        return false; // (the SONG view leaves the pad keys to the main window)
    // Ctrl / Cmd shortcuts (Ctrl+Z ...) must not play the pads on those keys
    if (juce::ModifierKeys::getCurrentModifiers().isCommandDown())
        return false;
    for (int i = 0; i < rz::padsPerBank; ++i)
    {
        bool down = juce::KeyPress::isKeyCurrentlyDown ((int) padKeys[i]);
        if (padKeys[i] == 'z') down = down || juce::KeyPress::isKeyCurrentlyDown ((int) 'y'); // QWERTZ: bottom row is Y X C V
        if (down != keyDown[(size_t) i])
        {
            keyDown[(size_t) i] = down;
            if (down)
                keyPad[(size_t) i] = processor.currentBank.load() * rz::padsPerBank + i;
            processor.triggerPadFromUi (keyPad[(size_t) i], down ? 1.0f : 0.0f, down);
            used = true;
        }
    }
    return used;
}

//==============================================================================
void RezalicaEditor::renderFaceplate()
{
    const int w = juce::jmax (1, getWidth()), h = juce::jmax (1, getHeight());
    // rendered at the screen's real pixel density (Windows display scaling 125 %, 150 %, 4K ...),
    // so the texture stays as sharp as the vector-drawn keys and text
    const float s = juce::jlimit (1.0f, 4.0f, faceplateScale);
    faceplate = juce::Image (juce::Image::RGB, juce::roundToInt ((float) w * s), juce::roundToInt ((float) h * s), false);
    juce::Graphics g (faceplate);
    g.addTransform (juce::AffineTransform::scale ((float) faceplate.getWidth() / (float) w, (float) faceplate.getHeight() / (float) h));
    using namespace rz::colours;

    // 1) Base brushed anodized metal texture rendered in Blender Cycles
    const auto& plateImg = rz::uiAssets::metalPlate();
    g.setGradientFill (juce::ColourGradient (silver.brighter (0.10f), 0.0f, 0.0f, silverDark.darker (0.12f), 0.0f, (float) h, false));
    g.fillAll();
    if (plateImg.isValid())
    {
        g.setTiledImageFill (plateImg, 0, 0, 0.52f);
        g.fillAll();
    }

    // 2) Subtle studio sheen + hairline machined brushing overlay
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.20f), (float) w * 0.25f, 0.0f,
                                             juce::Colours::transparentWhite, (float) w * 0.72f, (float) h * 0.85f, false));
    g.fillAll();
    juce::Random rnd (303);
    const int rows = faceplate.getHeight();
    const float rowH = (float) h / (float) rows;
    for (int y = 0; y < rows; ++y)
    {
        const float a = rnd.nextFloat() * 0.045f;
        g.setColour ((rnd.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha (a));
        const int x0 = rnd.nextInt (juce::jmax (1, w / 3));
        g.fillRect (juce::Rectangle<float> ((float) x0, (float) y * rowH, (float) (w / 2 + rnd.nextInt (juce::jmax (1, w / 2))), rowH));
    }

    // 3) Room light from upper left: deeper metallic falloff & hardware box vignette
    g.setGradientFill (juce::ColourGradient (juce::Colours::transparentBlack, (float) w * 0.12f, 0.0f,
                                             juce::Colours::black.withAlpha (0.28f), (float) w, (float) h, false));
    g.fillAll();
    {
        juce::ColourGradient vignette (juce::Colours::transparentBlack, (float) w * 0.44f, (float) h * 0.38f,
                                       juce::Colours::black.withAlpha (0.30f), 0.0f, 0.0f, true);
        vignette.addColour (0.64, juce::Colours::transparentBlack);
        g.setGradientFill (vignette);
        g.fillAll();
    }

    // 4) Recessed machined horizontal seam separating the top control bar from the main deck
    if (! headerArea.isEmpty())
    {
        const float seamY = (float) headerArea.getBottom() + 4.0f;
        g.setColour (juce::Colours::black.withAlpha (0.42f));
        g.fillRect (0.0f, seamY, (float) w, 1.5f);
        g.setColour (juce::Colours::white.withAlpha (0.35f));
        g.fillRect (0.0f, seamY + 1.5f, (float) w, 1.0f);
    }

    // 5) Everything that stands on the metal faceplate casts a rich room + contact shadow
    juce::Image shapes (juce::Image::ARGB, w, h, true), headerShapes (juce::Image::ARGB, w, h, true);
    {
        juce::Graphics sg (shapes), hg (headerShapes);
        sg.setColour (juce::Colours::black);
        hg.setColour (juce::Colours::black);
        const int headerBottom = headerArea.getBottom() + 2;
        auto cast = [&sg, &hg, headerBottom] (juce::Rectangle<int> r, float radius)
        {
            if (r.isEmpty()) return;
            (r.getBottom() <= headerBottom ? hg : sg).fillRoundedRectangle (r.toFloat(), radius);
        };
        for (auto r : { sampleArea, filterArea, satArea, delayArea, reverbArea })
            cast (r, 8.0f);
        std::function<void (juce::Component&, juce::Point<int>, int)> addChildren;
        addChildren = [&] (juce::Component& parent, juce::Point<int> origin, int depth)
        {
            for (auto* c : parent.getChildren())
            {
                if (! c->isVisible() || c == &waveform || dynamic_cast<juce::Label*> (c) != nullptr
                    || dynamic_cast<rz::LedBpmDisplay*> (c) != nullptr)
                    continue;
                const auto r = c->getBounds() + origin;
                if (dynamic_cast<rz::PadButton*> (c) != nullptr)
                    cast (r.reduced (3), 7.0f);
                else if (auto* tb = dynamic_cast<juce::TextButton*> (c); tb != nullptr && rz::buttonHasLabelBelow (*tb))
                    cast (rz::rockerSwitchBounds (*tb).translated ((float) r.getX(), (float) r.getY()).toNearestInt(), 4.0f);
                else if (dynamic_cast<juce::Button*> (c) != nullptr || dynamic_cast<juce::ComboBox*> (c) != nullptr)
                    cast (r.reduced (1), 4.0f);
                else if (c == browserPanel.get() || c == dockedPanel() || c == mixer.get())
                    cast (r, 8.0f);
                else if (depth == 0 && c->getNumChildComponents() > 0)
                    addChildren (*c, r.getPosition(), depth + 1);
            }
        };
        addChildren (*this, {}, 0);
    }
    juce::DropShadow (juce::Colours::black.withAlpha (0.85f), 24, { 7, 15 }).drawForImage (g, shapes);
    juce::DropShadow (juce::Colours::black.withAlpha (0.50f), 7, { 1, 4 }).drawForImage (g, headerShapes);
    juce::DropShadow (juce::Colours::black.withAlpha (0.72f), 6, { 2, 3 }).drawForImage (g, shapes);
}

void RezalicaEditor::paint (juce::Graphics& g)
{
    if (! paintedOnce) { paintedOnce = true; rz::mobileLog ("first paint " + getBounds().toString()); }
    using namespace rz::colours;

    // ---- 3D hardware box ("kutija"): thick dark anodized outer housing with chamfered edges ----
    const auto full = getLocalBounds().toFloat();
    g.fillAll (juce::Colour (0xff070809));
    // outer machined side wall bevel
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2c2f36), full.getX(), full.getY(),
                                             juce::Colour (0xff0c0d0f), full.getRight(), full.getBottom(), false));
    g.fillRoundedRectangle (full.reduced (0.5f), 11.0f);
    // crisp top-left chamfer catchlight along the box edge
    g.setColour (juce::Colours::white.withAlpha (0.22f));
    g.drawRoundedRectangle (full.reduced (1.5f), 10.5f, 1.0f);

    const auto plateBounds = full.reduced (6.0f);
    // deep recessed shadow lip around the brushed metal faceplate inside the box
    g.setColour (juce::Colours::black.withAlpha (0.85f));
    g.fillRoundedRectangle (plateBounds.expanded (1.5f), 10.5f);
    {
        juce::Graphics::ScopedSaveState ss (g);
        juce::Path face;
        face.addRoundedRectangle (plateBounds, 9.0f);
        g.reduceClipRegion (face);
        const float physical = g.getInternalContext().getPhysicalPixelScaleFactor();
        if (std::abs (physical - faceplateScale) > 0.01f)
        {
            faceplateScale = physical;
            renderFaceplate();
        }
        if (faceplate.isValid())
            g.drawImage (faceplate, full);
        else
            g.fillAll (silver);

        // inner beveled edge around the faceplate (bright upper-left, dark lower-right)
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.48f), plateBounds.getX(), plateBounds.getY(),
                                                 juce::Colours::black.withAlpha (0.55f), plateBounds.getRight(), plateBounds.getBottom(), false));
        g.drawRoundedRectangle (plateBounds.reduced (0.75f), 8.5f, 1.5f);
    }
    g.setColour (juce::Colours::black.withAlpha (0.72f));
    g.drawRoundedRectangle (plateBounds, 9.0f, 1.2f);

    // Blender-rendered stainless steel Phillips screws in the four corners of the hardware box
    const auto& screwImg = rz::uiAssets::chassisScrew();
    auto drawScrew = [&] (float cx, float cy, float sz)
    {
        if (! screwImg.isValid()) return;
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.setOpacity (0.95f);
        g.drawImage (screwImg, juce::Rectangle<float> (sz, sz).withCentre ({ cx, cy }), juce::RectanglePlacement::stretchToFit);
    };
    drawScrew (11.5f, 11.5f, 11.5f);
    drawScrew (full.getRight() - 11.5f, 11.5f, 11.5f);
    drawScrew (11.5f, full.getBottom() - 11.5f, 11.5f);
    drawScrew (full.getRight() - 11.5f, full.getBottom() - 11.5f, 11.5f);

    // black display panels with metallic bevel and red print (like modules mounted in a hardware box)
    auto drawPanel = [&] (juce::Rectangle<int> r, const juce::String& title)
    {
        if (r.isEmpty()) return;
        auto f = r.toFloat();
        for (int i = 4; i > 0; --i)
        {
            g.setColour (juce::Colours::black.withAlpha (0.11f * (float) i));
            g.fillRoundedRectangle (f.translated (0.5f, (float) (5 - i)).expanded ((float) (5 - i) * 0.65f), 8.0f);
        }
        g.setGradientFill (juce::ColourGradient (panel.brighter (0.18f), f.getX(), f.getY(), panel.darker (0.42f), f.getX(), f.getBottom(), false));
        g.fillRoundedRectangle (f, 6.0f);
        // subtle metallic sheen across top of dark panel
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.06f), f.getX(), f.getY(),
                                                 juce::Colours::transparentWhite, f.getX(), f.getY() + 36.0f, false));
        g.fillRoundedRectangle (f, 6.0f);
        g.setColour (juce::Colours::white.withAlpha (0.20f));
        g.drawHorizontalLine ((int) f.getY() + 1, f.getX() + 6.0f, f.getRight() - 6.0f);
        g.setColour (juce::Colours::black.withAlpha (0.72f));
        g.drawRoundedRectangle (f.reduced (0.5f), 6.0f, 1.2f);
        g.setColour (accent.withAlpha (0.52f));
        g.drawRoundedRectangle (f.reduced (3.5f), 4.0f, 1.0f);
        if (f.getWidth() > 140.0f && f.getHeight() > 80.0f)
        {
            // subtle corner mounting screws on each module panel
            drawScrew (f.getX() + 7.5f, f.getY() + 7.5f, 7.5f);
            drawScrew (f.getRight() - 7.5f, f.getY() + 7.5f, 7.5f);
            drawScrew (f.getX() + 7.5f, f.getBottom() - 7.5f, 7.5f);
            drawScrew (f.getRight() - 7.5f, f.getBottom() - 7.5f, 7.5f);
        }
        if (title.isNotEmpty())
        {
            g.setColour (accent);
            g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
            g.drawText (title, r.reduced (14, 6).removeFromTop (14), juce::Justification::topLeft);
        }
    };

    // logo: the saw-and-waveform icon on the far left, then the name in the pixel font,
    // pressed into the metal faceplate (a light edge under the dark letters)
    {
        static const juce::Image icon = juce::ImageCache::getFromMemory (BinaryData::RezalicaIcon_png, BinaryData::RezalicaIcon_pngSize);
        auto iconBox = logoArea.withWidth (logoIconSize).withSizeKeepingCentre (logoIconSize, logoIconSize).toFloat();
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (iconBox.translated (0.5f, 2.5f), logoIconSize * 0.23f);
        g.setOpacity (1.0f); // drawImage uses the current colour's alpha
        g.drawImage (icon, iconBox, juce::RectanglePlacement::stretchToFit);

        static const juce::Typeface::Ptr pixelFont = juce::Typeface::createSystemTypefaceFor (BinaryData::PressStart2PRegular_ttf,
                                                                                             BinaryData::PressStart2PRegular_ttfSize);
        auto area = logoArea.withTrimmedLeft (logoIconSize + 10).withSizeKeepingCentre (logoArea.getWidth() - logoIconSize - 10, 32).toFloat();
        juce::Font f { juce::FontOptions (pixelFont).withHeight (17.0f) };
        while (f.getHeight() > 10.0f && juce::GlyphArrangement::getStringWidth (f, "REZALICA") > area.getWidth() - 2.0f)
            f = f.withHeight (f.getHeight() - 1.0f);
        g.setFont (f);
        g.setColour (juce::Colours::white.withAlpha (0.72f));
        g.drawText ("REZALICA", area.translated (0.0f, 1.5f), juce::Justification::centredLeft);
        g.setColour (ink);
        g.drawText ("REZALICA", area, juce::Justification::centredLeft);
    }

    // red band behind the effects title
    if (fxTitle.isVisible())
    {
        auto t = fxTitle.getBounds().toFloat();
        const float tw = juce::GlyphArrangement::getStringWidth (fxTitle.getFont(), fxTitle.getText()) + 24.0f;
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillRoundedRectangle (t.withWidth (juce::jmin (t.getWidth(), tw)).withX (t.getX() - 4.0f).translated (0.0f, 2.0f), 4.0f);
        g.setColour (accent);
        g.fillRoundedRectangle (t.withWidth (juce::jmin (t.getWidth(), tw)).withX (t.getX() - 4.0f), 4.0f);
    }

    drawPanel (sampleArea, {});
    if (waveform.isVisible())
    {
        // the cream plastic frame of an old TV around the sample screen
        auto screen = waveform.getBounds().toFloat();
        const float rScreen = juce::jlimit (8.0f, 26.0f, juce::jmin (screen.getWidth(), screen.getHeight()) * 0.07f);
        auto frame = screen.expanded ((float) tvBezel);
        const float rFrame = rScreen + (float) tvBezel * 0.8f;
        for (int i = 5; i > 0; --i)
        {
            g.setColour (juce::Colours::black.withAlpha (0.14f * (float) i));
            g.fillRoundedRectangle (frame.translated ((float) (6 - i) * 0.5f, (float) (8 - i)).expanded ((float) (5 - i) * 0.9f), rFrame);
        }
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xfff1ecdf), frame.getX(), frame.getY(),
                                                 juce::Colour (0xffb2aa96), frame.getX(), frame.getBottom(), false));
        g.fillRoundedRectangle (frame, rFrame);
        g.setColour (juce::Colours::white.withAlpha (0.72f));
        g.drawRoundedRectangle (frame.reduced (1.5f), rFrame - 1.0f, 1.2f);
        g.setColour (juce::Colours::black.withAlpha (0.40f));
        g.drawRoundedRectangle (frame.reduced (0.5f), rFrame, 1.0f);
        // the dark lip where the glass sits in the frame
        auto lip = screen.expanded (4.0f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1a1a1a), lip.getX(), lip.getY(),
                                                 juce::Colour (0xff6d675a), lip.getX(), lip.getBottom(), false));
        g.fillRoundedRectangle (lip, rScreen + 3.0f);
    }
    if (! padArea.isEmpty())
    {
        // pads sit inside a deeply recessed machined well in the metal box
        auto pf = padArea.toFloat();
        g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.52f), pf.getX(), pf.getY(),
                                                 juce::Colours::black.withAlpha (0.14f), pf.getX(), pf.getY() + 58.0f, false));
        g.fillRoundedRectangle (pf, 8.0f);
        g.setColour (juce::Colours::black.withAlpha (0.58f));
        g.drawRoundedRectangle (pf.reduced (0.5f), 8.0f, 1.6f);
        g.setColour (juce::Colours::white.withAlpha (0.50f));
        g.drawHorizontalLine ((int) pf.getBottom(), pf.getX() + 8.0f, pf.getRight() - 8.0f);
        const int bank = processor.currentBank.load();
        const int lo = RezalicaProcessor::midiBaseNote + bank * rz::padsPerBank;
        auto info = padArea.reduced (10).removeFromTop (34).withSizeKeepingCentre (padArea.reduced (10).getWidth(), 24);
        info.setRight (bankButtons[0].getX() - 6);
        g.setColour (text);
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        const int layout = processor.getPadNoteLayout();
        const juce::String midiText = layout == RezalicaProcessor::layoutRezalica
                                        ? "MIDI " + juce::MidiMessage::getMidiNoteName (lo, true, true, 3) + "-" + juce::MidiMessage::getMidiNoteName (lo + 15, true, true, 3)
                                    : layout == RezalicaProcessor::layoutMpc ? juce::String ("MIDI: MPC notes")
                                    : layout == RezalicaProcessor::layoutGm  ? juce::String ("MIDI: GM drums")
                                                                             : juce::String ("MIDI: custom");
        g.drawFittedText ("BANK " + juce::String::charToString ((juce::juce_wchar) ('A' + bank)) + "   " + midiText,
                          info.removeFromTop (12), juce::Justification::centredLeft, 1, 1.0f);
        g.setColour (text.withAlpha (0.72f));
        g.setFont (juce::FontOptions (10.5f));
        g.drawFittedText ("keys 1-4  Q-R  A-F  Z-V", info, juce::Justification::centredLeft, 1, 1.0f);
    }
    drawPanel (filterArea, {});
    drawPanel (satArea, {});
    drawPanel (delayArea, {});
    drawPanel (reverbArea, {});
}

void RezalicaEditor::resized()
{
    layoutComponents();
    // the pad's name: top left inside the sample view
    padTitle.setBounds (juce::Rectangle<int> (20, 8, juce::jmax (100, juce::roundToInt (waveform.getWidth() * (waveform.getWidth() < 520 ? 0.5f : 0.31f)) - 10), 24));
    renderFaceplate(); // after the layout: the shadows under the keys and panels are baked into it
}

void RezalicaEditor::layoutComponents()
{
    if (portraitMode) { layoutPortrait(); return; }
    if (phoneMode) { layoutPhone(); return; }
    auto b = getLocalBounds().reduced (14);

    // top block: one row of keys, the LED tempo display and the master volume knob on the right
    auto topBlock = b.removeFromTop (64);
    logoArea = topBlock.withWidth (logoIconSize + 10 + 140);
    {
        // standalone: the LED tempo display at the right edge, the transport keys next to it;
        // plug-in: the master knob at the right edge, then the tempo display
        auto right = topBlock.removeFromRight (isStandalone ? 310 : 196);
        masterKnob.setVisible (! isStandalone);
        if (! isStandalone)
        {
            masterKnob.setBounds (right.removeFromRight (92));
            right.removeFromRight (10);
        }
        ledBpm.setBounds (right.removeFromRight (88).withSizeKeepingCentre (88, 48));
        if (isStandalone)
        {
            // REC  PLAY  PAUSE  STOP  METRONOME next to the tempo display
            right.removeFromRight (10);
            const int key = 39, keyGap = 4;   // (3 % bigger than before)
            auto keys = right.removeFromRight (5 * key + 4 * keyGap).withSizeKeepingCentre (5 * key + 4 * keyGap, 37);
            transportCentreY = keys.getCentreY();
            for (auto* k : { &clickKey, &stopKey, &pauseKey, &playKey, &recKey })
            {
                k->setBounds (keys.removeFromRight (key));
                keys.removeFromRight (keyGap);
            }
        }
        topBlock.removeFromRight (14);
    }
    headerArea = topBlock;
    {
        auto row = topBlock.withTrimmedLeft (logoArea.getWidth() + 12);
        row = row.withY ((isStandalone ? transportCentreY : row.getCentreY()) - 13).withHeight (40); // room for the silkscreen label below each rocker
        // the header keys are 3 % bigger than their base size
        auto sz = [] (int w) { return juce::roundToInt ((float) w * 1.03f); };
        auto put = [&row, sz] (juce::Component& c, int w, int gap = 3)
        {
            auto slot = row.removeFromLeft (sz (w));
            if (dynamic_cast<juce::TextButton*> (&c) == nullptr)
                slot = slot.withHeight (26);
            c.setBounds (slot);
            row.removeFromLeft (gap);
        };
        auto putRight = [&row, sz] (juce::Component& c, int w, int gap = 3)
        {
            auto slot = row.removeFromRight (sz (w));
            if (dynamic_cast<juce::TextButton*> (&c) == nullptr)
                slot = slot.withHeight (26);
            c.setBounds (slot);
            row.removeFromRight (gap);
        };
        if (isStandalone)
        {
            // FILE + BROWSER next to the name; everything else to the right, up to the transport keys
            put (fileButton, 38);
            put (browserButton, 64);
            put (midiButton, midiControl != nullptr && midiControl->isLearnMode() ? 86 : 44);
            if (touchKeys != nullptr) put (*touchKeys, 170, 6);
            putRight (pianoRollButton, 80);
            putRight (seqButton, 68);
            putRight (sceneButton, 54);
            putRight (deckButton, 52);
            putRight (munjaButton, 68, 12);
            putRight (metronome, 92, 12);               // count-in
            putRight (redoButton, 44);
            putRight (undoButton, 44);
            putRight (lazyButton, 76);
            putRight (chopModeBox, 92, 12);
            if (masterFxButton.isVisible()) putRight (masterFxButton, 70, 12);
            putRight (samplingButton, 76);
        }
        else
        {
            if (loadChopButton.isVisible()) put (loadChopButton, 100, 6);
            put (chopModeBox, 100, 6);
            put (lazyButton, 88, 8);
            put (undoButton, 52);
            put (redoButton, 52, 8);
            if (stopButton.isVisible()) putRight (stopButton, 84, 6);
            putRight (pianoRollButton, 98, 6);
            putRight (seqButton, 88, 6);
        }
        autosaveLabel.setBounds (logoArea.withTrimmedLeft (logoIconSize + 10).withTrimmedTop (47).withHeight (13).translated (1, 0));
    }
    b.removeFromTop (12);

    if (isStandalone)
    {

        if (browserPanel != nullptr && browserPanel->isVisible())
        {
            browserArea = b.removeFromLeft (340);
            browserPanel->setBounds (browserArea);
            b.removeFromLeft (10);
        }
    }

    if (auto* panel = dockedPanel())
    {
        // sample view + pads on top, the step sequencer / piano roll below them across the whole width
        auto top = b.removeFromTop (juce::jlimit (250, 370, b.getHeight() * 42 / 100));
        b.removeFromTop (10);
        dockArea = b;
        panel->setBounds (dockArea);
        padArea = top.removeFromRight (juce::jmax (420, getWidth() * 27 / 100));
        top.removeFromRight (10);
        sampleArea = top;
        fxArea = filterArea = satArea = delayArea = reverbArea = {};
        {
            auto s = sampleArea.reduced (10);
            auto titleRow = s.removeFromBottom (34);
            s.removeFromBottom (4);
            waveform.setBounds (s.reduced (tvBezel)); // room for the TV frame
            clearPadButton.setBounds (titleRow.removeFromRight (70)); titleRow.removeFromRight (6);
            renderButton.setBounds (titleRow.removeFromRight (80));   titleRow.removeFromRight (6);
            trimButton.setBounds (titleRow.removeFromRight (70));     titleRow.removeFromRight (6);
            stretchButton.setBounds (titleRow.removeFromRight (90));  titleRow.removeFromRight (6);
            warpButton.setBounds (titleRow.removeFromRight (70));
            layoutChopInfo (titleRow);

        }
        layoutPads();
        return;
    }
    dockArea = {};

    fxArea = b.removeFromBottom (juce::jmax (176, getHeight() * 24 / 100)); // the mixer grows in full screen
    b.removeFromBottom (10);

    padArea = b.removeFromRight (juce::jmax (420, getWidth() * 27 / 100)); // bigger pads when the window is bigger
    b.removeFromRight (10);
    sampleArea = b;

    // ---- sample + pad strip ----
    {
        auto s = sampleArea.reduced (10);
        waveform.setBounds (s.removeFromTop (s.getHeight() - 208).reduced (tvBezel)); // room for the TV frame + label-below rockers
        s.removeFromTop (8);
        // the pad's own EFFECTS (6 slots) on the right, from the title row down
        if (padFx != nullptr)
        {
            auto fx = s.removeFromRight (juce::jlimit (230, 460, s.getWidth() * 34 / 100));
            padFx->setBounds (fx);
            s.removeFromRight (12);
        }
        // the title row: the pad's name, then the keys (a little smaller, on the left)
        auto titleRow = s.removeFromTop (34);
        for (auto [c, w] : std::initializer_list<std::pair<juce::Component*, int>> {
                 { &warpButton, 58 }, { &stretchButton, 78 }, { &trimButton, 54 }, { &renderButton, 70 }, { &clearPadButton, 58 } })
        {
            c->setBounds (titleRow.removeFromLeft (juce::jmin (w, titleRow.getWidth())));
            titleRow.removeFromLeft (5);
        }
        layoutChopInfo (titleRow);

        // the knobs: all seven together on the left
        s.removeFromTop (6);
        auto knobs = s.removeFromTop (100);
        const int kw = juce::jmin (96, knobs.getWidth() / 7);
        for (auto* k : { &gainKnob, &panKnob, &pitchKnob, &attackKnob, &releaseKnob, &startKnob, &endKnob })
            k->setBounds (knobs.removeFromLeft (kw).reduced (2, 0));

        s.removeFromTop (6);
        // the keys in one row on the left, a little smaller
        auto toggles = s.removeFromTop (34);
        for (auto [t, w] : std::initializer_list<std::pair<juce::Component*, int>> {
                 { &loopButton, 60 }, { &reverseButton, 80 }, { &gateButton, 60 }, { &muteButton, 60 } })
            t->setBounds (toggles.removeFromLeft (w).reduced (2, 0));
        chokeBox.setBounds (toggles.removeFromLeft (86).reduced (2, 0).withHeight (23));
        normalizeButton.setBounds (toggles.removeFromLeft (100).reduced (2, 0));
    }

    layoutPads();

    // ---- effects ----
    layoutEffects();
}

//==============================================================================
//==============================================================================
void RezalicaEditor::fitToParent()
{
    // FILE > Layout changed: a new global scale and layout for the same screen
    if constexpr (! rz::isMobile) return;
    auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
    if (d == nullptr) return;
    const float oldScale = rz::touch::mobileLayout().scale;
    rz::touch::chooseMobileLayout ((float) d->totalArea.getWidth() * oldScale, (float) d->totalArea.getHeight() * oldScale,
                                   rz::AppSettings::get().getValue ("mobileLayout", "auto"));
    const bool phone = rz::touch::mobileLayout().phone;
    if (phoneMode && ! phone)
    {
        // back to the full layout: everything the pages had hidden shows again (the dock hides its part itself)
        for (auto* c : std::initializer_list<juce::Component*> { &waveform, &warpButton, &stretchButton, &trimButton, &renderButton,
                                                                  &clearPadButton, &sliceCountLabel })
            c->setVisible (true);
        for (auto& pd : pads) pd->setVisible (true);
        for (auto& bb : bankButtons) bb.setVisible (true);
        if (dockedPanel() == nullptr)
            for (auto* c : stripAndFxComponents()) if (c != nullptr) c->setVisible (true);
        else
        {
            hiddenByDock.clear();
            for (auto* c : stripAndFxComponents()) if (c != nullptr) { c->setVisible (false); hiddenByDock.push_back (c); }
        }
    }
    phoneMode = phone;
    for (auto* b : { &phonePadsButton, &phoneEditButton, &phoneMixButton }) b->setVisible (phoneMode);
    resized();
    repaint();
}

//==============================================================================
void RezalicaEditor::layoutPortrait()
{
    // Android, upright: every key big enough for a finger, in rows; below them one page at a time
    auto b = getLocalBounds().reduced (6);
    const bool narrow = getWidth() < 520;            // a phone: a little lower keys, fewer rows
    const int keyH = narrow ? 40 : 46, gap = narrow ? 5 : 6;

    // row 1: logo ... transport keys and the tempo display
    {
        auto row = b.removeFromTop (58);
        logoArea = row.withWidth (logoIconSize + 4);
        ledBpm.setBounds (row.removeFromRight (100).withSizeKeepingCentre (100, 52));
        row.removeFromRight (gap);
        const int key = juce::jmin (54, (row.getWidth() - logoArea.getWidth() - 10 - 4 * gap) / 5);
        auto keys = row.removeFromRight (5 * key + 4 * gap).withSizeKeepingCentre (5 * key + 4 * gap, key);
        transportCentreY = keys.getCentreY();
        for (auto* k : { &clickKey, &stopKey, &pauseKey, &playKey, &recKey })
        {
            k->setBounds (keys.removeFromRight (key));
            keys.removeFromRight (gap);
        }
        masterKnob.setVisible (false);
        masterFxButton.setVisible (false);
        autosaveLabel.setBounds ({});
    }
    headerArea = b.withHeight (0);
    b.removeFromTop (gap);

    // the keys flow into rows, each row filled edge to edge
    auto flow = [&] (std::initializer_list<std::pair<juce::Component*, int>> items)
    {
        std::vector<std::pair<juce::Component*, int>> row;
        int used = 0;
        auto place = [&]
        {
            if (row.empty()) return;
            auto r = b.removeFromTop (keyH);
            b.removeFromTop (gap);
            int total = 0;
            for (auto& it : row) total += it.second;
            const float stretch = (float) (r.getWidth() - gap * ((int) row.size() - 1)) / (float) juce::jmax (1, total);
            for (size_t i = 0; i < row.size(); ++i)
            {
                const int w = i + 1 == row.size() ? r.getWidth() : juce::roundToInt ((float) row[i].second * stretch);
                row[i].first->setBounds (r.removeFromLeft (w));
                r.removeFromLeft (gap);
            }
            row.clear();
            used = 0;
        };
        for (auto& it : items)
        {
            if (it.first == nullptr) continue;
            if (used + it.second > b.getWidth() && ! row.empty()) place();
            row.push_back (it);
            used += it.second + gap;
        }
        place();
    };
    if (narrow)
    {
        // phone: 2 + 2 + 1 rows of keys
        flow ({ { &fileButton, 60 }, { &browserButton, 95 }, { &midiButton, 60 }, { &undoButton, 62 }, { &redoButton, 62 } });
        flow ({ { touchKeys.get(), 200 }, { &samplingButton, 100 }, { &lazyButton, 100 } });
        flow ({ { &chopModeBox, 200 }, { &metronome, 200 } });
        flow ({ { &phonePadsButton, 70 }, { &phoneEditButton, 70 }, { &phoneMixButton, 64 }, { &munjaButton, 96 }, { &deckButton, 70 } });
        flow ({ { &sceneButton, 80 }, { &seqButton, 110 }, { &pianoRollButton, 130 } });
    }
    else
    {
        flow ({ { &fileButton, 80 }, { &browserButton, 110 }, { &midiButton, 80 }, { &undoButton, 80 }, { &redoButton, 80 },
                { touchKeys.get(), 240 }, { &samplingButton, 120 }, { &lazyButton, 120 }, { &chopModeBox, 150 }, { &metronome, 150 } });
        flow ({ { &phonePadsButton, 90 }, { &phoneEditButton, 90 }, { &phoneMixButton, 90 }, { &munjaButton, 110 },
                { &deckButton, 90 }, { &sceneButton, 90 }, { &seqButton, 110 }, { &pianoRollButton, 130 } });
    }

    const bool docked = dockedPanel() != nullptr;
    const bool browsing = browserPanel != nullptr && browserPanel->isVisible();
    for (auto [btn, page] : { std::pair<juce::TextButton*, int> { &phonePadsButton, phonePads }, { &phoneEditButton, phoneEdit }, { &phoneMixButton, phoneMix } })
        btn->setToggleState (! docked && ! browsing && phonePage == page, juce::dontSendNotification);

    // ---- the page ----
    std::vector<juce::Component*> sampleGroup { &waveform, &warpButton, &stretchButton, &trimButton, &renderButton, &clearPadButton, &sliceCountLabel };
    std::vector<juce::Component*> stripGroup { &gainKnob, &panKnob, &pitchKnob, &attackKnob, &releaseKnob, &startKnob, &endKnob,
                                               &loopButton, &reverseButton, &gateButton, &muteButton, &chokeBox, &normalizeButton, padFx.get() };
    std::vector<juce::Component*> padGroup;
    for (auto& p : pads) padGroup.push_back (p.get());
    for (auto& bb : bankButtons) padGroup.push_back (&bb);
    std::vector<juce::Component*> mixGroup { &fxTitle, mixer.get() };
    auto show = [] (const std::vector<juce::Component*>& g, bool v) { for (auto* c : g) if (c != nullptr) c->setVisible (v); };

    sampleArea = padArea = fxArea = dockArea = browserArea = {};
    filterArea = satArea = delayArea = reverbArea = {};

    if (browsing || docked)
    {
        show (sampleGroup, false); show (stripGroup, false); show (padGroup, false); show (mixGroup, false);
        hiddenByDock.clear();
        // a bar with the big X on top of the window: back to HOME
        auto bar = b.removeFromTop (keyH);
        b.removeFromTop (gap);
        closePageButton.setVisible (true);
        closePageButton.setBounds (bar.removeFromRight (170));
        closePageButton.toFront (false);
        if (browsing) { browserArea = b; browserPanel->setBounds (b); }
        else          { dockArea = b; dockedPanel()->setBounds (b); }
        return;
    }
    closePageButton.setVisible (phonePage != phonePads);
    if (phonePage != phonePads)
    {
        auto bar = b.removeFromTop (keyH);
        b.removeFromTop (gap);
        closePageButton.setBounds (bar.removeFromRight (170));
    }

    show (sampleGroup, phonePage != phoneMix);
    show (stripGroup, phonePage == phoneEdit);
    show (padGroup, phonePage == phonePads);
    show (mixGroup, phonePage == phoneMix);

    if (phonePage == phoneMix)
    {
        fxArea = b;
        layoutEffects();
        return;
    }

    // the sample screen (smaller) with its keys under it
    auto sampleKeys = [&] (juce::Rectangle<int> r)
    {
        const int w = (r.getWidth() - 4 * gap) / 5;
        for (auto* c : std::initializer_list<juce::Component*> { &warpButton, &stretchButton, &trimButton, &renderButton, &clearPadButton })
        {
            c->setBounds (r.removeFromLeft (w));
            r.removeFromLeft (gap);
        }
        juce::ignoreUnused (keyH);
        sliceCountLabel.setBounds ({});
    };

    if (phonePage == phonePads)
    {
        auto top = b.removeFromTop (juce::jmax (narrow ? 130 : 180, b.getHeight() * (narrow ? 24 : 30) / 100));
        sampleArea = top;
        auto s = top.reduced (6);
        auto keys = s.removeFromBottom (keyH);
        s.removeFromBottom (gap);
        waveform.setBounds (s.reduced (tvBezel));
        sampleKeys (keys);
        b.removeFromTop (gap);
        padArea = b;
        // bigger bank keys over the pads
        auto p = padArea.reduced (8);
        auto bankRow = p.removeFromTop (keyH);
        const int bw = (bankRow.getWidth() - 3 * gap) / 4;
        for (auto& bb : bankButtons) { bb.setBounds (bankRow.removeFromLeft (bw)); bankRow.removeFromLeft (gap); }
        p.removeFromTop (gap);
        const int cw = p.getWidth() / 4, ch = p.getHeight() / 4;
        for (int i = 0; i < rz::padsPerBank; ++i)
            pads[(size_t) i]->setBounds (p.getX() + (i % 4) * cw, p.getY() + (i / 4) * ch, cw, ch);
        return;
    }

    // EDIT: sample on top, the pad's knobs (two rows), its keys, then its EFFECTS
    sampleArea = b;
    auto s = b.reduced (6);
    auto top = s.removeFromTop (juce::jmax (160, s.getHeight() * 26 / 100));
    auto keys = top.removeFromBottom (keyH);
    top.removeFromBottom (gap);
    waveform.setBounds (top.reduced (tvBezel));
    sampleKeys (keys);
    s.removeFromTop (gap * 2);
    auto knobRow1 = s.removeFromTop (120);
    auto knobRow2 = s.removeFromTop (120);
    {
        const int kw = knobRow1.getWidth() / 4;
        for (auto* k : { &gainKnob, &panKnob, &pitchKnob, &attackKnob })
            k->setBounds (knobRow1.removeFromLeft (kw).reduced (4, 0));
        for (auto* k : { &releaseKnob, &startKnob, &endKnob })
            k->setBounds (knobRow2.removeFromLeft (kw).reduced (4, 0));
    }
    s.removeFromTop (gap);
    {
        auto r1 = s.removeFromTop (keyH); s.removeFromTop (gap);
        auto r2 = s.removeFromTop (keyH); s.removeFromTop (gap);
        const int w1 = (r1.getWidth() - 3 * gap) / 4;
        for (auto* t : std::initializer_list<juce::Component*> { &loopButton, &reverseButton, &gateButton, &muteButton })
        { t->setBounds (r1.removeFromLeft (w1)); r1.removeFromLeft (gap); }
        const int w2 = (r2.getWidth() - gap) / 2;
        chokeBox.setBounds (r2.removeFromLeft (w2)); r2.removeFromLeft (gap);
        normalizeButton.setBounds (r2);
    }
    if (padFx != nullptr) padFx->setBounds (s);
}

void RezalicaEditor::setPhonePage (int page)
{
    phonePage = page;
    if (dockView != dockNone) showDock (dockView);              // (the same view again closes the dock)
    if (browserPanel != nullptr && browserPanel->isVisible()) toggleBrowser();
    resized();
    repaint();
}

void RezalicaEditor::layoutPhone()
{
    auto b = getLocalBounds().reduced (8);

    // ---- header row 1: logo, FILE / BROWSER / MIDI, touch keys ... transport keys and the tempo display ----
    auto row1 = b.removeFromTop (50);
    logoArea = row1.withWidth (logoIconSize + 6);
    row1.removeFromLeft (logoArea.getWidth() + 6);
    {
        auto right = row1.removeFromRight (290);
        ledBpm.setBounds (right.removeFromRight (84).withSizeKeepingCentre (84, 44));
        right.removeFromRight (8);
        const int key = 38, keyGap = 4;
        auto keys = right.removeFromRight (5 * key + 4 * keyGap).withSizeKeepingCentre (5 * key + 4 * keyGap, 36);
        transportCentreY = keys.getCentreY();
        for (auto* k : { &clickKey, &stopKey, &pauseKey, &playKey, &recKey })
        {
            k->setBounds (keys.removeFromRight (key));
            keys.removeFromRight (keyGap);
        }
        masterKnob.setVisible (false);
    }
    auto line1 = row1.withSizeKeepingCentre (row1.getWidth(), 28);
    auto put = [] (juce::Rectangle<int>& r, juce::Component& c, int w, int gap = 4) { c.setBounds (r.removeFromLeft (w)); r.removeFromLeft (gap); };
    put (line1, fileButton, 52);
    put (line1, browserButton, 82);
    put (line1, midiButton, midiControl != nullptr && midiControl->isLearnMode() ? 96 : 56, 10);
    if (touchKeys != nullptr) put (line1, *touchKeys, 220, 10);
    put (line1, undoButton, 56);
    put (line1, redoButton, 56);
    autosaveLabel.setBounds ({});
    headerArea = b.withHeight (0);

    // ---- header row 2: the pages ... sampling, chop, count-in, the docked views ----
    b.removeFromTop (6);
    auto row2 = b.removeFromTop (30);
    const bool docked = dockedPanel() != nullptr;
    const bool browsing = browserPanel != nullptr && browserPanel->isVisible();
    for (auto [btn, page] : { std::pair<juce::TextButton*, int> { &phonePadsButton, phonePads }, { &phoneEditButton, phoneEdit }, { &phoneMixButton, phoneMix } })
    {
        btn->setToggleState (! docked && ! browsing && phonePage == page, juce::dontSendNotification);
        put (row2, *btn, page == phonePads ? 66 : 62);
    }
    row2.removeFromLeft (8);
    auto putR = [&row2] (juce::Component& c, int w, int gap = 4) { c.setBounds (row2.removeFromRight (w)); row2.removeFromRight (gap); };
    putR (pianoRollButton, 98);
    putR (seqButton, 84);
    putR (sceneButton, 66);
    putR (deckButton, 62);
    putR (munjaButton, 84, 10);
    put (row2, samplingButton, 92);
    put (row2, chopModeBox, juce::jmin (120, juce::jmax (60, row2.getWidth() - 200)));
    put (row2, lazyButton, 86);
    metronome.setBounds (row2.withSizeKeepingCentre (row2.getWidth(), 28).removeFromLeft (juce::jmin (110, row2.getWidth())));
    masterFxButton.setVisible (false);
    b.removeFromTop (8);

    // ---- the page ----
    auto setVis = [] (std::initializer_list<juce::Component*> cs, bool v) { for (auto* c : cs) if (c != nullptr) c->setVisible (v); };
    std::vector<juce::Component*> sampleGroup { &waveform, &warpButton, &stretchButton, &trimButton, &renderButton, &clearPadButton, &sliceCountLabel };
    std::vector<juce::Component*> stripGroup { &gainKnob, &panKnob, &pitchKnob, &attackKnob, &releaseKnob, &startKnob, &endKnob,
                                               &loopButton, &reverseButton, &gateButton, &muteButton, &chokeBox, &normalizeButton, padFx.get() };
    std::vector<juce::Component*> padGroup;
    for (auto& p : pads) padGroup.push_back (p.get());
    for (auto& bb : bankButtons) padGroup.push_back (&bb);
    std::vector<juce::Component*> mixGroup { &fxTitle, mixer.get() };
    auto show = [] (const std::vector<juce::Component*>& g, bool v) { for (auto* c : g) if (c != nullptr) c->setVisible (v); };
    juce::ignoreUnused (setVis);

    sampleArea = padArea = fxArea = dockArea = browserArea = {};
    filterArea = satArea = delayArea = reverbArea = {};

    if (browsing || docked)
    {
        show (sampleGroup, false); show (stripGroup, false); show (padGroup, false); show (mixGroup, false);
        hiddenByDock.clear();   // (the page decides what shows when the dock closes)
        if (browsing) { browserArea = b; browserPanel->setBounds (b); }
        else          { dockArea = b; dockedPanel()->setBounds (b); }
        return;
    }

    show (sampleGroup, phonePage != phoneMix);
    show (stripGroup, phonePage == phoneEdit);
    show (padGroup, phonePage == phonePads);
    show (mixGroup, phonePage == phoneMix);

    if (phonePage == phoneMix)
    {
        fxArea = b;
        layoutEffects();
        return;
    }
    if (phonePage == phonePads)
    {
        padArea = b.removeFromRight (juce::jmin (b.getWidth() * 46 / 100, b.getHeight() + 40));
        b.removeFromRight (8);
        sampleArea = b;
        auto s = sampleArea.reduced (8);
        auto titleRow = s.removeFromBottom (28);
        s.removeFromBottom (6);
        waveform.setBounds (s.reduced (tvBezel));
        for (auto [c, w] : std::initializer_list<std::pair<juce::Component*, int>> {
                 { &warpButton, 66 }, { &stretchButton, 90 }, { &trimButton, 62 }, { &renderButton, 80 }, { &clearPadButton, 66 } })
        {
            c->setBounds (titleRow.removeFromLeft (juce::jmin (w, titleRow.getWidth())));
            titleRow.removeFromLeft (5);
        }
        layoutChopInfo (titleRow);
        layoutPads();
        return;
    }
    // EDIT: the sample on top, the pad's knobs and keys below, its EFFECTS on the right
    sampleArea = b;
    auto s = sampleArea.reduced (8);
    if (padFx != nullptr)
    {
        padFx->setBounds (s.removeFromRight (juce::jlimit (240, 380, s.getWidth() * 30 / 100)));
        s.removeFromRight (10);
    }
    auto toggles = s.removeFromBottom (32);
    s.removeFromBottom (6);
    auto knobs = s.removeFromBottom (110);
    s.removeFromBottom (6);
    auto titleRow = s.removeFromBottom (28);
    s.removeFromBottom (6);
    waveform.setBounds (s.reduced (tvBezel));
    for (auto [c, w] : std::initializer_list<std::pair<juce::Component*, int>> {
             { &warpButton, 66 }, { &stretchButton, 90 }, { &trimButton, 62 }, { &renderButton, 80 }, { &clearPadButton, 66 } })
    {
        c->setBounds (titleRow.removeFromLeft (juce::jmin (w, titleRow.getWidth())));
        titleRow.removeFromLeft (5);
    }
    layoutChopInfo (titleRow);
    const int kw = knobs.getWidth() / 7;
    for (auto* k : { &gainKnob, &panKnob, &pitchKnob, &attackKnob, &releaseKnob, &startKnob, &endKnob })
        k->setBounds (knobs.removeFromLeft (kw).reduced (2, 0));
    for (auto [t, w] : std::initializer_list<std::pair<juce::Component*, int>> {
             { &loopButton, 70 }, { &reverseButton, 92 }, { &gateButton, 70 }, { &muteButton, 70 } })
        t->setBounds (toggles.removeFromLeft (w).reduced (2, 0));
    chokeBox.setBounds (toggles.removeFromLeft (100).reduced (2, 0));
    normalizeButton.setBounds (toggles.removeFromLeft (116).reduced (2, 0));
}

void RezalicaEditor::layoutChopInfo (juce::Rectangle<int>& titleRow)
{
    // transient sensitivity and the number of slices sit in the pad title row, left of WARP
    const int infoH = juce::jmin (23, titleRow.getHeight());
    titleRow.removeFromRight (8);
    if (sensitivitySlider.isVisible())
    {
        sensitivitySlider.setBounds (titleRow.removeFromRight (110).withHeight (infoH));
        titleRow.removeFromRight (6);
    }
    sliceCountLabel.setBounds (titleRow.removeFromRight (70).withHeight (infoH));
}

void RezalicaEditor::layoutPads()
{
    {
        auto p = padArea.reduced (10);
        auto bankRow = p.removeFromTop (34);
        for (int bi = rz::numBanks; --bi >= 0;)
        {
            bankButtons[(size_t) bi].setBounds (bankRow.removeFromRight (50));
            bankRow.removeFromRight (4);
        }
        p.removeFromTop (4);
        const int cw = p.getWidth() / 4, ch = p.getHeight() / 4;
        for (int i = 0; i < rz::padsPerBank; ++i)
            pads[(size_t) i]->setBounds (p.getX() + (i % 4) * cw, p.getY() + (i / 4) * ch, cw, ch);
    }
}

void RezalicaEditor::layoutEffects()
{
    {
        auto f = fxArea;
        fxTitle.setBounds (f.removeFromTop (22));
        f.removeFromTop (4);
        if (mixer != nullptr) mixer->setBounds (f);
        filterArea = satArea = delayArea = reverbArea = {};
        return;
    }
    {
        auto f = fxArea;
        auto titleRow = f.removeFromTop (22);
        fxToAllButton.setBounds (titleRow.removeFromRight (130));
        titleRow.removeFromRight (6);
        pasteFxButton.setBounds (titleRow.removeFromRight (90));
        titleRow.removeFromRight (6);
        copyFxButton.setBounds (titleRow.removeFromRight (90));
        fxTitle.setBounds (titleRow);
        f.removeFromTop (4);
        const int w = (f.getWidth() - 30) / 4;
        filterArea = f.removeFromLeft (w); f.removeFromLeft (10);
        satArea = f.removeFromLeft (w);   f.removeFromLeft (10);
        delayArea = f.removeFromLeft (w);  f.removeFromLeft (10);
        reverbArea = f;

        auto layoutGroup = [] (juce::Rectangle<int> area, juce::TextButton& onButton, std::initializer_list<juce::Component*> items, int buttonWidth = 150)
        {
            auto a = area.reduced (10);
            onButton.setBounds (a.removeFromTop (26).withWidth (juce::jmin (buttonWidth, a.getWidth())));
            a.removeFromTop (6);
            const int iw = a.getWidth() / (int) items.size();
            for (auto* c : items)
                c->setBounds (a.removeFromLeft (iw).reduced (2, 0));
        };

        layoutGroup (filterArea, filterOnButton, { &cutoffKnob, &resoKnob }, 90);
        {
            auto top = filterArea.reduced (10).removeFromTop (26);
            top.removeFromLeft (98);
            filterTypeLabel.setBounds (top.removeFromLeft (40));
            filterTypeBox.setBounds (top.removeFromLeft (juce::jmin (100, top.getWidth())));
        }
        layoutGroup (satArea, satOnButton, { &tubeKnob, &tapeKnob, &solidKnob });
        layoutGroup (reverbArea, reverbOnButton, { &reverbSizeKnob, &reverbDampKnob, &reverbWidthKnob, &reverbMixKnob });

        auto d = delayArea.reduced (10);
        auto top = d.removeFromTop (26);
        delayOnButton.setBounds (top.removeFromLeft (90));
        top.removeFromLeft (4);
        delayDivLabel.setBounds (top.removeFromLeft (40));
        delayDivBox.setBounds (top.removeFromLeft (juce::jmin (110, top.getWidth())));
        d.removeFromTop (6);
        const int iw = d.getWidth() / 3;
        for (auto* c : { &timeKnob, &feedbackKnob, &mixKnob })
            c->setBounds (d.removeFromLeft (iw).reduced (2, 0));
    }
}
