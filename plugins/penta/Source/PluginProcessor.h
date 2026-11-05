// OpenBeatz Penta plugin: wraps the two-oscillator polysynth engine (engine/PentaEngine.h) for AUv3 / AU / VST3.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

#include "PentaEngine.h"
#include "PentaPresets.h"

class PentaProcessor : public juce::AudioProcessor
{
public:
    PentaProcessor();

    static constexpr int NumParams = openbeat::penta::NumParams;
    static juce::String paramId( int i ) { return openbeat::penta::paramInfo( i ).key; }
    static juce::String paramLabel( int i ) { return openbeat::penta::paramInfo( i ).label; }

    void prepareToPlay( double sampleRate, int samplesPerBlock ) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported( const BusesLayout& layouts ) const override;
    void processBlock( juce::AudioBuffer<float>&, juce::MidiBuffer& ) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "OpenBeatz Penta"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 8.0; }
    int activeVoices() const { return engine.activeVoices(); }

    int getNumPrograms() override { return (int)openbeat::penta::factoryPresets().size(); }
    int getCurrentProgram() override { return currentProgram.load(); }
    void setCurrentProgram( int index ) override;
    const juce::String getProgramName( int index ) override;
    void changeProgramName( int, const juce::String& ) override {}

    void getStateInformation( juce::MemoryBlock& destData ) override;
    void setStateInformation( const void* data, int sizeInBytes ) override;

    juce::AudioProcessorValueTreeState params;
    juce::MidiKeyboardState            keyboardState; // on-screen keys feed in here

    std::atomic<int> programChanged{ 0 }; // bumped when the program changes, so the screen can follow

    // ---- on-screen wheels (and what the keyboard's wheels are doing, to show it) ----
    void setScreenBend( int value14 ) { screenBend.store( value14 ); }
    void setScreenWheel( int value7 ) { screenWheel.store( value7 ); }
    std::atomic<int> shownBend{ 8192 }, shownWheel{ 0 };

    // ---- MIDI learn: which controller (CC) moves which setting (same as the e-piano and FM) ----
    static int defaultCC( int i );
    int  getCC( int i ) const { return ccForParam[(size_t)i].load(); }
    void setLearnTarget( int i ) { learnTarget.store( i ); } // -1 = not learning
    int  getLearnTarget() const { return learnTarget.load(); }
    void clearCC( int i );
    void resetCCs();
    std::atomic<int> mapVersion{ 0 }; // bumps whenever the map changes, so the screen can refresh

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void handleMidi( const juce::MidiMessage& m );
    void pushParamsToEngine();
    void assignCC( int i, int cc );

    openbeat::penta::Engine engine;
    std::array<std::atomic<float>*, NumParams> raw{};
    std::array<std::atomic<int>, NumParams>    ccForParam{};
    std::atomic<int> learnTarget{ -1 };
    std::atomic<int> currentProgram{ 0 };
    std::atomic<int> screenBend{ -1 }, screenWheel{ -1 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR( PentaProcessor )
};
