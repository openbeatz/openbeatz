// OpenBeatz FM plugin: wraps the 6-operator FM engine (engine/FMEngine.h) for AUv3 / AU / VST3.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

#include "FMPresets.h"

class FMProcessor : public juce::AudioProcessor
{
public:
    FMProcessor();

    static juce::String paramId( int macro ) { return openbeat::fm::macroKey( macro ); }
    static constexpr const char* voiceModeId = "voicemode";

    void prepareToPlay( double sampleRate, int samplesPerBlock ) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported( const BusesLayout& layouts ) const override;
    void processBlock( juce::AudioBuffer<float>&, juce::MidiBuffer& ) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "OpenBeatz FM"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 3.0; }

    // Programs = factory sounds, then the patches of the loaded .syx bank (if any).
    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram.load(); }
    void setCurrentProgram( int index ) override;
    const juce::String getProgramName( int index ) override;
    void changeProgramName( int, const juce::String& ) override {}
    int numFactoryPrograms() const { return (int)openbeat::fm::factoryPresets().size(); }

    void getStateInformation( juce::MemoryBlock& destData ) override;
    void setStateInformation( const void* data, int sizeInBytes ) override;

    // Loads a .syx file's patches as the user bank. Returns how many patches it found (0 = not a patch file).
    int loadBank( const void* data, size_t size, const juce::String& bankName );
    juce::String getBankName() const;
    // The bank to save as a .syx file: the loaded bank, or the factory sounds.
    std::vector<uint8_t> bankAsSysex();

    // What the screen shows (message thread only).
    openbeat::fm::Patch currentPatch() const;

    juce::AudioProcessorValueTreeState params;
    juce::MidiKeyboardState            keyboardState; // on-screen keys feed in here

    std::atomic<int>  programChanged{ 0 }; // bumped when the program changes, so the screen can follow
    std::atomic<bool> programListChanged{ false };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void handleMidi( const juce::MidiMessage& m );
    void pushParamsToEngine();
    void selectPatch( const openbeat::fm::Patch& p ); // queue for the audio thread

    openbeat::fm::Engine engine;
    std::array<std::atomic<float>*, openbeat::fm::NumMacros> raw{};
    std::atomic<float>* rawVoiceMode = nullptr;

    // Patch hand-over to the audio thread, and the user bank. Both guarded by the lock.
    mutable juce::SpinLock              lock;
    openbeat::fm::Patch                 pendingPatch, shownPatch;
    bool                                hasPending = false;
    std::vector<openbeat::fm::Patch>    userBank;
    juce::String                        userBankName;

    std::atomic<int> currentProgram{ 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR( FMProcessor )
};
