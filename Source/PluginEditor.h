#pragma once

#include "PluginProcessor.h"
#include "LookAndFeel.h"
#include "PadButton.h"
#include "WaveformView.h"
#include "SequencerWindow.h"
#include "StretchWindow.h"
#include "PianoRollWindow.h"
#include "BankControls.h"
#include "SceneWindow.h"
#include "DeckPanel.h"
#include "LevelerPanel.h"
#include "TouchSupport.h"
#include "MidiControl.h"
#include "ToolWindows.h"
#include "AppSettings.h"
#include "LedDisplay.h"
#include "TransportButton.h"
#include "MixerPanel.h"
#include "ExportDialog.h"
#include "MetronomeControls.h"

class RezalicaEditor : public juce::AudioProcessorEditor,
                       public juce::DragAndDropContainer,   // files dragged from the docked sample browser
                       private juce::Timer,
                       private juce::ChangeListener
{
public:
    explicit RezalicaEditor (RezalicaProcessor&);
    ~RezalicaEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isKeyDown) override;
    void mouseDown (const juce::MouseEvent&) override { grabKeyboardFocus(); }

private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboAttachment  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    void selectPad (int pad, bool grabFocus = true);
    void setBank (int bank);
    void refreshChopControls();
    void refreshPadControls();
    void refreshFxControls();
    void refreshPadNames();
    void choosePadFile (int pad);
    // file dialogs that also work on Android (where a chosen document is not a plain file)
    void askSaveFile (const juce::String& title, const juce::File& suggestion, const juce::String& wildcard, std::function<void (juce::File)> onChosen);
    static juce::File importedFile (const juce::FileChooser&);
    void revealOrShare (const juce::File&);
    juce::ScopedMessageBox shareBox;
    // VST instruments on pads
    void loadInstrumentToPad (int pad, const juce::String& identifier);
    void openInstrumentWindow (int pad);
    struct InstrumentWindow;
    std::unique_ptr<InstrumentWindow> instrumentWindow;
    void chooseChopFile();
    int chopModeFromBox() const;
    void toggleSequencerWindow();

    RezalicaProcessor& processor;
    rz::RezalicaLookAndFeel lnf;

    // header
    juce::TextButton loadChopButton { "LOAD SAMPLE" }, lazyButton { "LAZY CHOP" }, seqButton { "STEP SEQ" }, pianoRollButton { "PIANO ROLL" }, stopButton { "STOP ALL" },
                     undoButton { "UNDO" }, redoButton { "REDO" },
                     fileButton { "FILE" }, sceneButton { "SCENE" }, deckButton { "DECK" }, levelerButton { "LEVELER" },  // FILE / SCENE / PLAY / STOP: standalone app only
                     playButton { "PLAY" }, stopPlayButton { "STOP" },
                     samplingButton { "SAMPLING" }, browserButton { "BROWSER" }, masterFxButton { "MASTER FX" }; // standalone tool row
    rz::MetronomeControls metronome;
    juce::Label autosaveLabel;
    juce::Rectangle<int> toolRowArea;
    std::unique_ptr<rz::ToolWindow> samplingWindow, masterFxWindow;
    std::unique_ptr<rz::BrowserPanel> browserPanel;   // docked on the left of the main window
    juce::Rectangle<int> browserArea;
    void toggleBrowser();
    juce::Slider tempoSlider;                          // (replaced by the LED display)
    rz::LedBpmDisplay ledBpm;
    rz::TransportButton recKey { rz::TransportButton::record, "REC: record what you play into the selected pattern (uses the count-in)" },
                        playKey { rz::TransportButton::play, "PLAY the selected pattern (space bar). After PAUSE it carries on" },
                        pauseKey { rz::TransportButton::pause, "PAUSE: stop here, PLAY carries on from the same place" },
                        stopKey { rz::TransportButton::stop, "STOP (back to the start)" },
                        clickKey { rz::TransportButton::metronome, "Metronome: a click on every beat at the project tempo (right-click: click volume)" };
    bool titleButtonsDone = false;
    int transportCentreY = 0;                          // project tempo: red LED display, drag / wheel / double-click
    juce::Rectangle<int> logoArea;
    static constexpr int logoIconSize = 50;
    juce::Image faceplate;                             // brushed silver texture, rendered on resize
    float faceplateScale = 1.0f;
    int latencyPoll = 0, fxMarkTick = 0;
    int lastHardStops = 0;                       // physical pixels per point it was rendered at
    void renderFaceplate();
    void layoutComponents();
    bool shouldDropFilesWhenDraggedExternally (const juce::DragAndDropTarget::SourceDetails&, juce::StringArray&, bool&) override;
    void toggleToolWindow (std::unique_ptr<rz::ToolWindow>& w, juce::TextButton& button, int which);
    // autosave / crash recovery / recent projects (standalone)
    void autosave();
    void checkCrashRecovery();
    // versions of the work (every 5 minutes and before risky steps), FILE > Restore Version
    void saveVersion (const juce::String& reason);
    void showVersionsMenu();
    /** Asks: restore / restore without plug-ins / cancel, then opens the file (an autosave or a version). */
    void offerRestore (const juce::File& file, const juce::String& title, const juce::String& message, bool saveCurrentFirst);
    void restoreFrom (const juce::File& file, bool withoutPlugins);
    double lastVersionTime = 0.0;
    juce::MemoryBlock lastVersionState;
    void openProjectFile (const juce::File& f);
    void chooseProjectToOpen();
    void chooseExportFile (const RezalicaProcessor::ExportSettings&);
    double lastAutosaveTime = 0.0;
    juce::MemoryBlock lastAutosavedState;
    int lastSelectedPad = -1;
    // multi-select of pads (Shift+click = range, Ctrl+click = add / remove one pad)
    std::array<bool, rz::numPads> multiSelection {};
    int selectionAnchor = 0;
    int multiSelectedCount() const;
    void refreshMultiSelection();
    void clearSelectedPads();
    void setChokeGroup (int clickedPad, int group);
    bool isStandalone = false;
    void showFileMenu();
    void showAudioSettings();
    void newProject();
    void openProject();
    void saveProject (bool saveAs, std::function<void (bool)> done = nullptr);
    /** "Save changes?" with Save / Don't Save / Cancel; calls proceed unless cancelled. */
    void confirmDiscardChanges (const juce::String& what, std::function<void()> proceed);
    void updateWindowTitle();
    void toggleSceneWindow();
    void exportSong (bool asMidi);
    std::unique_ptr<rz::SceneWindow> sceneWindow;
    bool lastLazyState = false;
    juce::ComboBox chopModeBox;
    juce::Slider sensitivitySlider;
    juce::Label sliceCountLabel;
    std::array<rz::BankButton, rz::numBanks> bankButtons;
    void showBankVolume (int bank);
    void showBankMenu (int bank);
    int lastPlayedCounter = 0, lastSequencedCounter = 0;
    int waveformPad = -1;   // the pad the sample view shows: the selected one, or the last one played by hand
    rz::Knob masterKnob { "MASTER" };

    // sample view + selected pad
    rz::WaveformView waveform;
    /** The pad's name in the sample view: drawn at its own size (the look-and-feel keeps labels small). */
    struct ScreenTitle : public juce::Label
    {
        void paint (juce::Graphics& g) override
        {
            g.setFont (getFont());
            g.setColour (juce::Colours::black.withAlpha (0.6f));
            g.drawText (getText(), getLocalBounds().translated (1, 1), juce::Justification::centredLeft, true);
            g.setColour (findColour (juce::Label::textColourId));
            g.drawText (getText(), getLocalBounds(), juce::Justification::centredLeft, true);
        }
    } padTitle;
    rz::Knob gainKnob { "GAIN" }, panKnob { "PAN" }, pitchKnob { "PITCH" }, attackKnob { "ATTACK" },
             releaseKnob { "RELEASE" }, startKnob { "START" }, endKnob { "END" };
    juce::TextButton normalizeButton { "NORMALIZE" };
    juce::TextButton midiButton { "MIDI" };            // MIDI Learn, pad notes, controllers, presets, clock
    std::unique_ptr<rz::MidiControl> midiControl;
    int lastMidiActivity = 0, midiBlink = 0, messageTicks = 0;
    void showStatus (const juce::String&);
    float normalizeTargetDb = -1.0f;                   // the last NORMALIZE target (dBFS)
    void showNormalizeMenu();
    /** After "don't save": delete or keep the audio files this session made. */
    void askAboutSessionFiles (std::function<void()> proceed);
    juce::TextButton loopButton { "LOOP" }, reverseButton { "REVERSE" }, gateButton { "GATE" },
                     muteButton { "MUTE" }, renderButton { "BOUNCE" }, clearPadButton { "CLEAR" }, trimButton { "TRIM" },
                     warpButton { "WARP" }, stretchButton { "STRETCH..." };
    juce::ComboBox chokeBox;
    std::unique_ptr<rz::MixerPanel> mixer;            // BUS A-D + MASTER with third-party effects (replaces the built-in effects)
    std::unique_ptr<rz::MixerPanel> padFx;            // the selected pad's own 6 effect slots
    std::vector<juce::Component*> builtInFxComponents();

    // pads
    std::vector<std::unique_ptr<rz::PadButton>> pads;
    std::array<int, rz::numPads> lastHits {};
    std::array<bool, rz::padsPerBank> keyDown {};
    std::array<int, rz::padsPerBank> keyPad {};   // which pad each held key started

    // effects
    juce::TextButton filterOnButton { "FILTER" }, satOnButton { "SATURATION" }, delayOnButton { "DELAY" }, reverbOnButton { "REVERB" };
    juce::ComboBox filterTypeBox;
    juce::Label filterTypeLabel;
    rz::Knob reverbSizeKnob { "SIZE" }, reverbDampKnob { "DAMP" }, reverbWidthKnob { "WIDTH" }, reverbMixKnob { "MIX" };
    rz::Knob cutoffKnob { "CUTOFF" }, resoKnob { "RESONANCE" },
             tubeKnob { "TUBE" }, tapeKnob { "TAPE" }, solidKnob { "SOLID STATE" },
             timeKnob { "TIME" }, feedbackKnob { "FEEDBACK" }, mixKnob { "MIX" };
    juce::ComboBox delayDivBox;
    juce::Label delayDivLabel;

    std::vector<std::unique_ptr<SliderAttachment>> sliderAttachments;
    std::vector<std::unique_ptr<ButtonAttachment>> buttonAttachments;

    // effects of the selected pad
    struct FxKnobBinding   { rz::Knob* knob; std::atomic<float> rz::PadFx::* member; };
    struct FxToggleBinding { juce::TextButton* button; std::atomic<bool> rz::PadFx::* member; };
    std::vector<FxKnobBinding> fxKnobBindings;
    std::vector<FxToggleBinding> fxToggleBindings;
    juce::Label fxTitle;
    juce::TextButton copyFxButton { "COPY FX" }, pasteFxButton { "PASTE FX" }, fxToAllButton { "FX TO BANK" };
    juce::ValueTree fxClipboard;

    std::unique_ptr<rz::SequencerWindow> sequencerWindow;
    // standalone: the step sequencer / piano roll open inside the main window, below the sample view and pads
    enum DockView { dockNone = 0, dockSequencer = 1, dockPianoRoll = 2, dockSong = 3, dockDeck = 4, dockLeveler = 5 };
    int dockView = dockNone;
    std::unique_ptr<rz::SequencerPanel> dockedSequencer;
    std::unique_ptr<rz::PianoRollPanel> dockedPianoRoll;
    std::unique_ptr<rz::ScenePanel> dockedSong;
    std::unique_ptr<rz::DeckPanel> dockedDeck;
    std::unique_ptr<rz::LevelerPanel> dockedLeveler;
    // touch screens (Android): long press = right-click, the R-CLICK / CTRL / SHIFT keys
    std::unique_ptr<rz::touch::LongPress> longPress;
    std::unique_ptr<rz::touch::TouchKeys> touchKeys;
    // phones: a compact layout - two header rows and one page at a time (PADS / EDIT / MIX, or a docked panel)
    bool phoneMode = false;
    enum PhonePage { phonePads = 0, phoneEdit, phoneMix };
    int phonePage = phonePads;
    juce::TextButton phonePadsButton { "HOME" }, phoneEditButton { "EDIT" }, phoneMixButton { "MIX" };
    juce::TextButton closePageButton { "X   CLOSE" };   // back to HOME
    void layoutPhone();
    bool portraitMode = false;   // Android upright: big keys in rows, one page below
    void layoutPortrait();
    /** Phone / tablet: scale the layout to the window it fills (called when that size is known or changes). */
    void fitToParent();
    float mobileScale = 1.0f;
    bool paintedOnce = false;
    void setPhonePage (int page);
    juce::Rectangle<int> dockArea;
    std::vector<juce::Component*> hiddenByDock;
    void showDock (int view);
    void layoutPads();
    void layoutChopInfo (juce::Rectangle<int>& titleRow);
    static constexpr int tvBezel = 13;
    void layoutEffects();
    std::vector<juce::Component*> stripAndFxComponents();
    juce::Component* dockedPanel() const;
    std::unique_ptr<rz::StretchWindow> stretchWindow;
    std::unique_ptr<rz::PianoRollWindow> pianoRollWindow;
    void togglePianoRoll();
    void showStretchWindow();
    std::unique_ptr<juce::FileChooser> fileChooser;

    juce::Rectangle<int> headerArea, sampleArea, padArea, fxArea;
    juce::Rectangle<int> filterArea, satArea, delayArea, reverbArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RezalicaEditor)
};
