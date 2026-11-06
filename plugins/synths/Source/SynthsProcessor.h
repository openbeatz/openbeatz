// OpenBeatz Synths: Mono, Poly, Penta and FM in one plugin, with a picker on top.
// Each synth is its own unchanged plugin code (plugins/mono, poly, penta, fm) running inside this
// one, so the sound, sounds list, wheels and MIDI Learn are exactly the same as the single apps.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

class SynthsProcessor : public juce::AudioProcessor
{
public:
    SynthsProcessor();
    ~SynthsProcessor() override;

    static constexpr int NumSynths = 4;
    static const char* synthName( int i ); // "Mono", "Poly", "Penta", "FM"
    static const char* synthBlurb( int i );

    // Pick a synth (any thread; the swap happens at the start of the next audio block).
    void selectSynth( int index );
    int  getActiveSynth() const { return active.load(); }
    juce::AudioProcessor& synth( int i ) { return *synths[(size_t)i]; }
    std::atomic<int> synthChanged{ 0 }; // bumped when the synth changes, so the screen can follow

    void prepareToPlay( double sampleRate, int samplesPerBlock ) override;
    void releaseResources() override;
    bool isBusesLayoutSupported( const BusesLayout& layouts ) const override;
    void processBlock( juce::AudioBuffer<float>&, juce::MidiBuffer& ) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "OpenBeatz Synths"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 3.0; }

    // The host's program list is the picked synth's sounds.
    int getNumPrograms() override { return juce::jmax( 1, synth( active ).getNumPrograms() ); }
    int getCurrentProgram() override { return synth( active ).getCurrentProgram(); }
    void setCurrentProgram( int index ) override { synth( active ).setCurrentProgram( index ); }
    const juce::String getProgramName( int index ) override { return synth( active ).getProgramName( index ); }
    void changeProgramName( int, const juce::String& ) override {}

    void getStateInformation( juce::MemoryBlock& destData ) override;
    void setStateInformation( const void* data, int sizeInBytes ) override;

private:
    void prepareChild( juce::AudioProcessor& p );

    std::array<std::unique_ptr<juce::AudioProcessor>, NumSynths> synths;
    std::atomic<int> active{ 0 }, wanted{ 0 };
    int fadingOut = -1, fadeLeft = 0, fadeTotal = 1, quietBlocks = 0; // the synth you just left fades out
    juce::AudioBuffer<float> fadeBuffer;
    juce::MidiBuffer offMidi;
    double rate = 48000.0;
    int blockSize = 512;
    bool prepared = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR( SynthsProcessor )
};
