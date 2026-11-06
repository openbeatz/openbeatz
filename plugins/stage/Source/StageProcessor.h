// OpenBeatz Stage: every OpenBeatz instrument in one app, like a stage keyboard. Pick the instrument
// and sound on screen, or from an Arturia KeyLab Essential mk3: its big knob browses every sound,
// pressing it loads, and the keyboard's screen shows the instrument and sound name.
// Each instrument is its own unchanged plugin code (plugins/epiano, mono, poly, penta, fm) running
// inside this one, so sounds, wheels and MIDI Learn are exactly the same as the single apps.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "KeyLab.h"
#include "StageFX.h"
#include "LoopEngine.h"

class StageProcessor : public juce::AudioProcessor
{
public:
    StageProcessor();
    ~StageProcessor() override;

    // To add an instrument later: add it to the table in StageProcessor.cpp and to the CMake list.
    static constexpr int NumInstruments = 7;
    struct Info { const char* name; const char* blurb; juce::uint32 colour; int keylabIcon; };
    static const Info& info( int i ); // "E-Piano", "Mono", "Poly", "Penta", "FM", "Organ", "Piano"
    // Each instrument's colour (screen and KeyLab pads); you can pick your own (saved with the app).
    juce::Colour instrumentColour( int i ) const { return juce::Colour( colours[(size_t)juce::jlimit( 0, NumInstruments - 1, i )].load() ); }
    void setInstrumentColour( int i, juce::Colour c );

    // Pick an instrument / a sound (message thread). The audio swap happens at the next audio block.
    void selectInstrument( int index );
    void selectSound( int instrument, int sound );
    void stepSound( int delta );      // next / previous sound of the current instrument
    void stepInstrument( int delta ); // next / previous instrument (keeps each one's sound)
    int getActiveInstrument() const { return active.load(); }
    juce::AudioProcessor& instrument( int i ) { return *instruments[(size_t)i]; }
    int numSounds( int i ) { return juce::jmax( 1, instrument( i ).getNumPrograms() ); }
    std::atomic<int> changed{ 0 }; // bumped when the instrument or sound changes, so the screen can follow

    // KeyLab browsing (the knob moves a cursor through every sound; pressing loads it).
    KeyLabLink& keyLab() { return link; }
    void startKeyLab(); // the standalone app does this; plugins inside a host leave the keyboard alone
    void handleKeyLab( keylab::Event e );
    bool isBrowsing() const { return browsing; }
    int browseInstrument() const { return cursorInst; }
    int browseSound() const { return cursorSound; }
    std::atomic<int> keyLabLoads{ 0 }; // bumped when the knob press loads a sound (the screen closes the list)

    // ---- Favorites: 16 slots (one per KeyLab pad, both pad banks), each an instrument + sound ----
    static constexpr int NumFavorites = 16;
    struct Favorite { int inst = -1, sound = 0; bool isEmpty() const { return inst < 0; } };
    const Favorite& favorite( int slot ) const { return favs[(size_t)juce::jlimit( 0, NumFavorites - 1, slot )]; }
    juce::String favoriteName( int slot ); // sound name, or "" when empty
    void saveFavorite( int slot );         // the playing sound goes into this slot
    void clearFavorite( int slot );
    void recallFavorite( int slot );
    void stepFavorite( int delta );        // next / previous filled slot
    int currentFavorite();                 // slot holding what's playing, or -1

    // Screen options, saved with the app: the instruments' on-screen keyboards and the favorites row
    // can be hidden to leave more room for the controls (you play from the KeyLab anyway).
    std::atomic<bool> showKeys{ false }, showFavorites{ true };

    // ---- Effects: each instrument has its own chain (drive, mod, delay, reverb), see StageFX.h ----
    float fxValue( int inst, int param ) const;
    void setFxValue( int inst, int param, float v ); // any thread; the audio picks it up next block
    void resetFx( int inst );                       // back to the defaults (all off)

    // ---- Looper (plugins/looper): 8 tracks x 2 clips of audio or MIDI, driven from the KeyLab ----
    // Loop mode: the KeyLab pads launch clips (bank A = clip A of tracks 1-8, bank B = clip B) and
    // faders 1-8 set the track volumes (fader 9 = all loops). The transport buttons work in any mode.
    obzloop::LoopEngine& looper() { return loops; }
    bool isLoopMode() const { return loopMode.load(); }
    void setLoopMode( bool on );
    static int clipForPad( int pad ) { return pad < 8 ? obzloop::clipIndex( pad, 0 ) : obzloop::clipIndex( pad - 8, 1 ); }
    static int padForClip( int clip ) { return obzloop::slotOf( clip ) * 8 + obzloop::trackOf( clip ); }
    bool hasAudioInput() const { return getTotalNumInputChannels() > 0; }

    // ---- Stage MIDI Learn: any note, CC or program change can pick a favorite or step ----
    // Targets 0-15 = favorite 1-16, then the steps below. Mapped messages don't reach the instruments.
    enum StageTarget { NextFav = NumFavorites, PrevFav, NextSound, PrevSound, NextInst, PrevInst, NumTargets };
    static juce::String targetName( int target );
    void learnTarget( int target );        // the next note / CC that comes in gets this job; -1 = stop
    int learningTarget() const { return learning.load(); }
    void forgetTarget( int target );
    void resetStageMidi();                 // back to the defaults (KeyLab pads -> favorites)
    juce::String describeTarget( int target ) const; // e.g. "note 36 ch11"
    void runPendingStageActions() { runStageActions(); } // normally a timer does this (tests call it)

    void prepareToPlay( double sampleRate, int samplesPerBlock ) override;
    void releaseResources() override;
    bool isBusesLayoutSupported( const BusesLayout& layouts ) const override;
    void processBlock( juce::AudioBuffer<float>&, juce::MidiBuffer& ) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "OpenBeatz Stage"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 5.0; }

    // The host's program list is the picked instrument's sounds.
    int getNumPrograms() override { return numSounds( active ); }
    int getCurrentProgram() override { return instrument( active ).getCurrentProgram(); }
    void setCurrentProgram( int index ) override { selectSound( active, index ); }
    const juce::String getProgramName( int index ) override { return instrument( active ).getProgramName( index ); }
    void changeProgramName( int, const juce::String& ) override {}

    void getStateInformation( juce::MemoryBlock& destData ) override;
    void setStateInformation( const void* data, int sizeInBytes ) override;

private:
    void prepareChild( juce::AudioProcessor& p );
    void showOnKeyLab();
    void moveCursor( int steps );
    void watch(); // notices sound changes made on an instrument's own screen
    void runStageActions(); // message thread: favorites / steps triggered from MIDI, finished learns
    void runTarget( int target );
    void showPads();
    void openAllMidiInputs();
    void handleTransport( int cc, bool down ); // audio thread: a KeyLab transport button was pressed / let go
    bool padCombo( int pad );                  // a pad pressed while Stop / Punch is held
    static bool isTempoKnob( const juce::MidiMessage& m ) { return m.isController() && m.getControllerNumber() == 104; }
    std::array<juce::uint32, 128> heldSince{};
    std::array<bool, 128> comboUsed{};
    void showLoopsOnKeyLab();         // pads and transport lights in Loop mode
    void loopsInAudio( juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi, int want );
    void fadeOutOld( juce::AudioBuffer<float>& buffer, int n );
    bool sendOffPending = false;
    static BusesProperties stageBuses();
    int midiScanTick = 29; // first check right away
    static int keyFor( const juce::MidiMessage& ); // note / CC / program change -> a number, 0 = not mappable

    std::array<std::unique_ptr<juce::AudioProcessor>, NumInstruments> instruments;
    std::atomic<int> active{ 0 }, wanted{ 0 };
    int fadingOut = -1, fadeLeft = 0, fadeTotal = 1, quietBlocks = 0; // the instrument you just left fades out
    juce::AudioBuffer<float> fadeBuffer;
    juce::MidiBuffer offMidi, stageMidi;
    double rate = 48000.0;
    int blockSize = 512;
    bool prepared = false;

    KeyLabLink link;
    std::atomic<bool> keyLabActive{ false };
    juce::SpinLock knobLock;
    juce::MidiBuffer knobMidi; // KeyLab knob / fader moves waiting for the audio thread

    stagefx::Settings fxSettings( int inst ) const;
    std::array<std::array<std::atomic<float>, stagefx::NumParams>, NumInstruments> fxParams;
    std::array<stagefx::Effects, NumInstruments> fx;

    obzloop::LoopEngine loops;
    std::atomic<bool> loopMode{ false };
    std::array<juce::MidiBuffer, obzloop::MaxInstruments> loopMidi;
    juce::AudioBuffer<float> keysBuffer, inputBuffer, backBuffer;
    std::atomic<int> toggleLoopMode{ 0 }; // Loop button pressed (audio thread -> message thread)
    std::array<juce::uint32, 16> padLit{};   // what each KeyLab light shows now (1 = unknown)
    std::array<juce::uint32, 8> buttonLit{};
    int lightsTick = 0, loopMsgSeen = 0;
    void watchAudioInput();

    std::array<Favorite, NumFavorites> favs;
    std::array<std::atomic<juce::uint32>, NumInstruments> colours;
    std::array<std::atomic<int>, NumTargets> stageMap; // key per target (see keyFor), 0 = none
    std::atomic<int> learning{ -1 };
    juce::AbstractFifo actionFifo{ 64 };
    std::array<int, 64> actions{}; // target index, or 1000000 + key for a finished learn
    int padsShownFor = -2;

    bool browsing = false;
    int cursorInst = 0, cursorSound = 0;
    int shownInst = -1, shownSound = -1;
    juce::TimedCallback browseTimeout{ [this] { browsing = false; browseTimeout.stopTimer(); ++changed; showOnKeyLab(); } };
    juce::TimedCallback watcher{ [this] { watch(); } };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR( StageProcessor )
};
