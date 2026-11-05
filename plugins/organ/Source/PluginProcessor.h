// OpenBeatz Tonewheel plugin: wraps the organ engine (engine/OrganEngine.h) for AUv3 / AU / VST3.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

#include "OrganEngine.h"
#include "OrganPresets.h"

#ifndef OBZ_VERSION
#define OBZ_VERSION "1.0"
#endif

class OrganProcessor : public juce::AudioProcessor
{
public:
    OrganProcessor();

    static constexpr int NumParams = openbeat::organ::NumParams;
    static juce::String paramId( int i ) { return openbeat::organ::paramInfo( i ).key; }
    static juce::String paramLabel( int i ) { return openbeat::organ::paramInfo( i ).label; }

    void prepareToPlay( double sampleRate, int samplesPerBlock ) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported( const BusesLayout& layouts ) const override;
    void processBlock( juce::AudioBuffer<float>&, juce::MidiBuffer& ) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "OpenBeatz Tonewheel " OBZ_VERSION; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 1.0; }

    int getNumPrograms() override { return (int)openbeat::organ::factoryPresets().size(); }
    int getCurrentProgram() override { return currentProgram.load(); }
    void setCurrentProgram( int index ) override;
    const juce::String getProgramName( int index ) override;
    void changeProgramName( int, const juce::String& ) override {}

    void getStateInformation( juce::MemoryBlock& destData ) override;
    void setStateInformation( const void* data, int sizeInBytes ) override;

    juce::AudioProcessorValueTreeState params;
    juce::MidiKeyboardState            keyboardState; // on-screen keys feed in here (upper manual)

    std::atomic<int> programChanged{ 0 }; // bumped when the program changes, so the screen can follow

    // Set a setting from the screen or from MIDI (tells the host, so automation and the screen follow).
    void setParamValue( int i, float plainValue );
    float getParamValue( int i ) const { return raw[(size_t)i]->load(); }
    // Slow <-> Fast, as the half-moon switch does (from Stop it goes to Fast).
    void toggleSpeed();

    // ---- on-screen wheels (and what the keyboard's wheels are doing, to show it) ----
    void setScreenBend( int value14 ) { screenBend.store( value14 ); }
    void setScreenWheel( int value7 ) { screenWheel.store( value7 ); }
    std::atomic<int> shownBend{ 8192 }, shownWheel{ 0 };
    std::atomic<float> hornHz{ 0.f }, drumHz{ 0.f }; // rotor speeds now, for the screen

    // ---- MIDI learn: which controller (CC) moves which setting (same as the other OpenBeatz instruments) ----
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
    void handleWheel( int value );
    void pushParamsToEngine();
    void assignCC( int i, int cc );

    openbeat::organ::Engine engine;
    std::array<std::atomic<float>*, NumParams> raw{};
    std::array<std::atomic<int>, NumParams>    ccForParam{};
    std::atomic<int> learnTarget{ -1 };
    std::atomic<int> currentProgram{ 0 };
    std::atomic<int> screenBend{ -1 }, screenWheel{ -1 };
    int  lastWheel = -1;
    bool pedalDown = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR( OrganProcessor )
};
