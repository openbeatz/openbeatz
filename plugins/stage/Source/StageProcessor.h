// OpenBeatz Stage: every OpenBeatz instrument in one app, like a stage keyboard. Pick the instrument
// and sound on screen, or from an Arturia KeyLab Essential mk3: its big knob browses every sound,
// pressing it loads, and the keyboard's screen shows the instrument and sound name.
// Each instrument is its own unchanged plugin code (plugins/epiano, mono, poly, penta, fm) running
// inside this one, so sounds, wheels and MIDI Learn are exactly the same as the single apps.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "KeyLab.h"

class StageProcessor : public juce::AudioProcessor
{
public:
    StageProcessor();
    ~StageProcessor() override;

    // To add an instrument later: add it to the table in StageProcessor.cpp and to the CMake list.
    static constexpr int NumInstruments = 5;
    struct Info { const char* name; const char* blurb; juce::uint32 colour; int keylabIcon; };
    static const Info& info( int i ); // "E-Piano", "Mono", "Poly", "Penta", "FM"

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
    double getTailLengthSeconds() const override { return 3.0; }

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

    std::array<std::unique_ptr<juce::AudioProcessor>, NumInstruments> instruments;
    std::atomic<int> active{ 0 }, wanted{ 0 };
    int fadingOut = -1, fadeLeft = 0, fadeTotal = 1, quietBlocks = 0; // the instrument you just left fades out
    juce::AudioBuffer<float> fadeBuffer;
    juce::MidiBuffer offMidi;
    double rate = 48000.0;
    int blockSize = 512;
    bool prepared = false;

    KeyLabLink link;
    std::atomic<bool> keyLabActive{ false };
    juce::SpinLock knobLock;
    juce::MidiBuffer knobMidi; // KeyLab knob / fader moves waiting for the audio thread

    bool browsing = false;
    int cursorInst = 0, cursorSound = 0;
    int shownInst = -1, shownSound = -1;
    juce::TimedCallback browseTimeout{ [this] { browsing = false; browseTimeout.stopTimer(); ++changed; showOnKeyLab(); } };
    juce::TimedCallback watcher{ [this] { watch(); } };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR( StageProcessor )
};
