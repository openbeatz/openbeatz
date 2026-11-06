// OpenBeatz EPiano plugin: wraps the shared KICK e-piano engine (EPianoEngine.h) for AUv3/AU/VST3.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

#include "EPianoEngine.h"

class EPianoProcessor : public juce::AudioProcessor
{
public:
    EPianoProcessor();

    // Parameter ids match the property keys KICK saves, so presets can move between the two.
    static juce::String paramId( int Id ) { return openbeat::epiano::paramKey( Id ); }

    void prepareToPlay( double sampleRate, int samplesPerBlock ) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported( const BusesLayout& layouts ) const override;
    void processBlock( juce::AudioBuffer<float>&, juce::MidiBuffer& ) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "OpenBeatz EPiano"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }

    int getNumPrograms() override;
    int getCurrentProgram() override { return currentPreset; }
    void setCurrentProgram( int index ) override;
    const juce::String getProgramName( int index ) override;
    void changeProgramName( int, const juce::String& ) override {}

    void getStateInformation( juce::MemoryBlock& destData ) override;
    void setStateInformation( const void* data, int sizeInBytes ) override;

    juce::AudioProcessorValueTreeState params;
    juce::MidiKeyboardState            keyboardState; // on-screen keys feed in here

    // Lets the editor's preset menu follow program changes made by the host or MIDI.
    std::atomic<int> presetChangedTo{ -1 };

    // ---- MIDI learn: which controller (CC) moves which setting ----
    static int defaultCC( int Id ) { return Id >= openbeat::epiano::Tone && Id <= openbeat::epiano::Chorus ? 69 + Id : -1; }
    int  getCC( int Id ) const { return ccForParam[(size_t)Id].load(); }
    void setLearnTarget( int Id ) { learnTarget.store( Id ); }  // -1 = not learning
    int  getLearnTarget() const { return learnTarget.load(); }
    void clearCC( int Id );
    void resetCCs();
    std::atomic<int> mapVersion{ 0 }; // bumps whenever the map changes, so the screen can refresh

    // Studio / Studio Reed models: recorded sample banks (.obzbank) shipped inside the app/plugin
    // bundle on local builds only. Without them, they play the modelled Tine / Reed.
    bool hasStudioBank( int Slot = 0 ) const { return juce::isPositiveAndBelow( Slot, 2 ) && banksLoaded[(size_t)Slot]; }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void handleMidi( const juce::MidiMessage& m );
    void pushParamsToEngine();

    openbeat::epiano::Engine engine;
    std::array<std::atomic<float>*, openbeat::epiano::NumParams> raw{};
    int currentPreset = 0;
    void assignCC( int Id, int Cc );
    void loadStudioBanks();
    std::array<bool, 2> banksLoaded{};

    std::array<std::atomic<int>, openbeat::epiano::NumParams> ccForParam{};
    std::atomic<int> learnTarget{ -1 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR( EPianoProcessor )
};
