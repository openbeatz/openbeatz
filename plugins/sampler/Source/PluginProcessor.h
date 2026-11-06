// OB SPL3000 plugin: wraps the sampler engine (engine/SamplerEngine.h) for AUv3 / AU / VST3 and the
// standalone app. Handles MIDI (pads, keys, MIDI Learn, the KeyLab), saving, importing and exporting.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

#include "SamplerEngine.h"
#include "KeyLab.h"

#ifndef OBZ_VERSION
#define OBZ_VERSION "1.0"
#endif

class SplProcessor : public juce::AudioProcessor, private juce::Timer, private juce::AudioProcessorValueTreeState::Listener
{
public:
    SplProcessor();
    ~SplProcessor() override;

    void prepareToPlay( double sampleRate, int samplesPerBlock ) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported( const BusesLayout& layouts ) const override;
    void processBlock( juce::AudioBuffer<float>&, juce::MidiBuffer& ) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "OB SPL3000 " OBZ_VERSION; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram( int ) override {}
    const juce::String getProgramName( int ) override { return "Beat"; }
    void changeProgramName( int, const juce::String& ) override {}

    void getStateInformation( juce::MemoryBlock& destData ) override;
    void setStateInformation( const void* data, int sizeInBytes ) override;

    obzspl::SamplerEngine engine;
    juce::AudioProcessorValueTreeState params; // tempo, swing, master, character, quantize (host automation)

    // ---- what you're working on (screen + controllers) ----
    std::atomic<int> selectedPad{ 0 }, bank{ 0 };
    void selectPad( int pad );
    void setBank( int b );
    int  padForSlot( int slot ) const { return bank.load() * obzspl::PadsPerBank + slot; } // slot 0-15 on screen
    enum class KeysMode { Pads, Chromatic };
    std::atomic<int> keysMode{ (int)KeysMode::Pads }; // what a keyboard's keys (outside the pad notes) do
    void setSixteenLevels( obzspl::SixteenLevels m );
    juce::String padName( int pad ) const;
    std::atomic<int> uiChanged{ 0 }; // bumps when the screen should look again (pad picked, bank, map ...)

    // ---- getting sounds in and out (message thread) ----
    void importFile( const juce::File& f, int pad ); // in the background; status() says how it went
    void cropToTrim( int pad );                       // keeps just start-end (frees memory)
    void normalise( int pad );
    // Puts a built-in kit (obzspl::kits) on a bank. If the current sequence is empty, its beat goes
    // there too, with the tempo and swing it was made for. Returns true if the beat came along.
    bool loadKit( int kit, int bankIndex );
    void loadStarterKit( int bankIndex ) { loadKit( 0, bankIndex ); }
    std::atomic<int> lastKit{ 0 };                   // the kit last loaded (the menus start there)
    juce::String status() const;                     // last import / export message for the screen
    void setStatus( const juce::String& s );
    // Renders the current sequence (loops times, ready to loop) to a WAV file. Returns false on failure.
    bool exportBeat( const juce::File& f, int loops );
    int  firstEmptyPad() const;                       // in the current bank, or -1

    // ---- MIDI learn: what a controller knob / button / fader can drive ----
    enum Target
    {
        // the picked pad
        TTune, TFine, TLevel, TPan, TAttack, TDecay, TCutoff, TReso, TStart, TEnd,
        // the beat
        TSwing, TTempo, TMaster, TWheel,
        // faders: levels of 8 pads (1-8 or 9-16 of the bank, following the KeyLab's pad bank)
        TFader1, TFader2, TFader3, TFader4, TFader5, TFader6, TFader7, TFader8,
        // buttons
        TPlay, TStop, TRecord, TTap, TRepeat, TPrevSeq, TNextSeq, TClick, TFullLevel, TErase, TUndo, TRedo,
        TBankDown, TBankUp, TSixteen, TPrevPad, TNextPad,
        NumTargets
    };
    static const char* targetName( int t );
    static bool targetIsButton( int t ) { return t >= TPlay; }
    static bool targetIsHeld( int t ) { return t == TRepeat || t == TErase; } // active while held
    static int defaultCC( int t );
    int  getCC( int t ) const { return ccForTarget[(size_t)t].load(); }
    void setLearnTarget( int t ) { learnTarget.store( t ); }
    int  getLearnTarget() const { return learnTarget.load(); }
    void clearCC( int t );
    void resetCCs();
    std::atomic<int> mapVersion{ 0 };
    std::atomic<int> faderPage{ 0 }; // 0 = pads 1-8, 1 = pads 9-16

    // ---- which controller (profile): its pads, knobs, buttons and jobs ----
    enum class Profile { KeyLab, MpkMiniPlus };
    enum ControllerChoice { ChooseAuto, ChooseKeyLab, ChooseMpk, NumChoices };
    static const char* controllerChoiceName( int c );
    std::atomic<int> controllerChoice{ ChooseAuto };
    void setControllerChoice( int c );
    Profile profile() const { return (Profile)activeProfile.load(); }
    juce::String controllerMapText() const; // what every control does, for the Setup page
    bool mpkShiftShown() const { return mpkShiftActive(); }

    // ---- KeyLab (standalone) ----
    bool keyLabConnected() const { return link.isConnected(); }
    // The KeyLab's big knob, its press and the 4 buttons under its screen (also used by the tests).
    void handleKeyLab( keylab::Event e );
    // The menu on the KeyLab screen (press the big knob): every job the iPad screen can do, so the
    // iPad can stay on the stand. Two lines of text, also shown on the app's LCD while it's open.
    bool keyLabMenuOpen() const { return menuOpen || browseOpen; }
    bool browsing() const { return browseOpen; }
    // ---- the sample browser (KeyLab: Browse button, or the screen's Browse) ----
    // Turn = next / previous file (you hear it), press = load it onto the picked pad (or open a folder).
    void openBrowser();
    void closeBrowser();
    juce::File browseRoot() const; // your samples folder (picked once, e.g. iCloud Drive > Samples) or Documents/OB SPL3000
    void pickSamplesFolder( std::function<void()> done = {} ); // the system's folder picker (on the iPad screen)
    void previewFile( const juce::File& f ); // decode in the background, then play it once
    void stopPreview();
    // the same browser on the screen (Browse tab): tap = hear it, double-tap = open the folder / load it
    struct BrowseEntry { juce::File file; bool isDir = false; juce::String label; };
    const std::vector<BrowseEntry>& browseList() const { return browseEntries; }
    int browseSelected() const { return browseIndex; }
    juce::File browseFolder() const { return browseDir; }
    void screenBrowseOpen();             // opens the browser without playing anything yet
    void browseSelect( int index );      // and hear it
    void browseOpenEntry( int index );   // a folder: go in; a sound: load it onto the picked pad
    void browseUp();                     // one folder up (stays open at the top)
    void browseLoadToEmpty();            // the picked sound onto the next empty pad
    std::pair<juce::String, juce::String> keyLabLines();
    // Where "Save beat" puts WAVs and where "Load sample" looks (Documents/OB SPL3000; the Files app on iPad).
    static juce::File userFolder();
    juce::File saveBeatToFolder(); // renders the sequence into the folder; empty file on failure
    int  recordTarget() const;     // the pad a resample / recording goes to: the first empty one
    std::atomic<float> shownBend{ 0.f }, shownWheel{ 0.f };
    std::atomic<int> lastCC{ -1 }; // the last controller that came in (cc | value << 8 | channel << 16), for the status line
    juce::String lastMidiText() const;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    static BusesProperties splBuses();
    void timerCallback() override;
    void parameterChanged( const juce::String& id, float value ) override;
    void handleMidi( const juce::MidiMessage& m, int offset );
    void handleController( int cc, int value );
    void runTarget( int t, int value );
    void assignCC( int t, int cc );
    void pushParams();
    void startKeyLab();
    void showOnKeyLab();
    void showFooter();
    void menuEvent( keylab::Event e );
    void quickResample();
    void copyPad( int from, int to );

    // a line of the KeyLab menu: an action (press runs it), a switch (press flips it) or a value
    // (press, turn, press; run, if there is one, happens on that second press)
    struct MenuItem
    {
        juce::String name;
        std::function<juce::String()> value;   // shown after the name
        std::function<void( int )> change;     // turn / - + : by steps
        std::function<void()> run;
        std::function<void()> onEnter;         // before a value is edited (e.g. look in the folder)
        bool confirm = false;                  // asks for a second press (clearing things)
        bool isSwitch = false;
    };
    std::vector<MenuItem> menuItems();
    bool menuOpen = false, menuEdit = false;
    int footerShown = -1;
    int menuSel = 0, menuArmed = -1, menuChop = 4, menuFile = 0, menuKit = 0;
    juce::Array<juce::File> menuFiles;

    // browser
    void scanBrowseDir();
    void browseEvent( keylab::Event e );
    void loadBrowsed( int pad );
    bool browseOpen = false;
    std::atomic<bool> browseOpenA{ false }; // for the audio thread
    juce::File browseDir;
    std::vector<BrowseEntry> browseEntries;
    int browseIndex = 0, previewCountdown = -1;
    std::map<juce::String, int> browseMemory; // folder -> last file there
    // what was decoded last (pressing then loads it at once)
    juce::File cachedFile;
    obzspl::SamplePtr cachedSample;
    int previewGen = 0;

    // preview player: the message thread swaps the sample, the audio thread plays it once
    obzspl::SamplePtr previewHolder;
    std::vector<std::pair<obzspl::SamplePtr, juce::uint32>> previewRetired;
    std::atomic<const obzspl::Sample*> previewPtr{ nullptr }, previewSeen{ nullptr };
    std::atomic<int> previewStartCount{ 0 };
    int previewStartSeen = 0;
    double previewPos = 0;
    void setPreview( obzspl::SamplePtr s );
    void renderPreview( juce::AudioBuffer<float>& out, int n );
    juce::String sentLine1, sentLine2;
    void showPadsOnKeyLab();
    void popup( const juce::String& a, const juce::String& b );
    void openAllMidiInputs();

    std::array<std::atomic<int>, NumTargets> ccForTarget{};
    std::array<bool, NumTargets> buttonDown{};
    std::array<juce::uint32, NumTargets> lastPressMs{};
    int knobDelta( int t, int v );
    void nudgePad( int pad, int pp, int d, juce::uint32& lastMs, bool fine = false, bool absoluteKnob = false );
    enum { EditSwing = 100, EditTempo, EditMaster }; // editParam values that aren't pad settings

    // controller profiles (Controllers.cpp). The MPK handling runs on the audio thread; jobs that
    // need the message thread (files, chop, resample ...) go through a small queue.
    std::atomic<int> activeProfile{ (int)Profile::KeyLab };
    int profileTick = 0;
    juce::String lowLatencyDevice;
    void detectController();
    bool handleMpk( int cc, int value );
    bool mpkShiftActive() const;
    void mpkShiftUsed();
    void mpkShiftConsume();
    void applyMuffle();
    std::atomic<float> modWheel{ 0.f }, joyMuffle{ 0.f };
    bool joyRepeat = false;
    enum Action
    {
        ShiftPad1 = 0,                 // .. ShiftPad1 + 15
        ABrowseTurn = 100,             // + steps (-50 .. 50) around ABrowseTurn + 50
        ABrowsePress = 200, ABrowseUp, ABrowseToggle, AResample, ACrop, APrevSeq, ANextSeq
    };
    void pushAction( int a );
    void runActions();
    void runAction( int a );
    juce::AbstractFifo actionFifo{ 256 };
    std::array<int, 256> actionBuf{};
    // MPK state (audio thread)
    std::array<int, 8> mpkLast = [] { std::array<int, 8> a{}; a.fill( -1 ); return a; }();
    std::array<juce::uint32, 8> mpkMs{};
    std::array<int, 8> mpkJog{};
    std::atomic<bool> mpkShift{ false };
    std::atomic<juce::uint32> mpkShiftMs{ 0 };
    bool mpkShiftWasUsed = false, mpkMomentary = false;
    juce::uint32 clearHitsArmedMs = 0;
    std::array<int, NumTargets> knobLast = [] { std::array<int, NumTargets> a{}; a.fill( -1 ); return a; }();
    std::array<bool, NumTargets> knobRelative{};
    std::array<juce::uint32, NumTargets> knobMs{};
    std::atomic<int> editPad{ 0 }, editParam{ 0 }, editStamp{ 0 };
    int shownEditStamp = 0;
    bool auditioned = true;
    std::array<juce::uint32, 128> lastNoteOnMs{};
    std::atomic<int> learnTarget{ -1 };
    std::array<std::atomic<float>*, 5> raw{};

    std::vector<obzspl::SamplerEngine::LiveEvent> liveEvents;
    std::array<int, 128> noteToPad{}; // which pad a held note plays, so the note-off finds it
    juce::AudioBuffer<float> inputCopy;

    KeyLabLink link;
    std::array<juce::uint32, 16> padLit{};
    std::array<juce::uint32, 8> buttonLit{};
    int lightsTick = 0, midiScanTick = 0, shownSel = -1, shownSeq = -1, shownBankK = -1;
    std::atomic<int> pendingPopup{ 0 };
    juce::String popupA, popupB;
    juce::CriticalSection popupLock;

    juce::String statusText;
    juce::CriticalSection statusLock;
    std::atomic<int> importsRunning{ 0 };
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>>( true );
    double lastRate = 48000.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR( SplProcessor )
};
