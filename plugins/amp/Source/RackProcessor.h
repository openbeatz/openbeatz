// OB Amp and OB Preamp as plugins (AUv3 on iPad, AU + app on Mac, inside OB Studio).
// One base class holds what both share: parameters, starting sounds, the effects after them,
// level meters and the tuner's input copy.
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "RackParams.h"
#include "AmpEngine.h"
#include "PreampEngine.h"

#ifndef OBZ_AMP_VERSION
#define OBZ_AMP_VERSION "1.1"
#endif

class RackProcessor : public juce::AudioProcessor
{
public:
    enum class Kind { Amp, Preamp };
    RackProcessor( Kind, juce::AudioProcessorValueTreeState::ParameterLayout );

    const Kind kind;
    juce::AudioProcessorValueTreeState params;
    obzrack::Reader reader{ params };

    // meters (peak, linear) and the tuner's copy of the input (every 4th sample)
    std::atomic<float> inPeak{ 0 }, outPeak{ 0 }, reduction{ 0 };
    obzrack::Scope scope;
    double scopeRate() const { return getSampleRate() / 4.0; }

    virtual const std::vector<obzrack::Preset>& presets() const = 0;
    std::atomic<int> presetChanged{ 0 };

    // ---- AudioProcessor ----
    void prepareToPlay( double sampleRate, int samplesPerBlock ) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported( const BusesLayout& ) const override;
    void processBlock( juce::AudioBuffer<float>&, juce::MidiBuffer& ) override;
    using AudioProcessor::processBlock;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 6.0; }
    int getNumPrograms() override { return (int)presets().size(); }
    int getCurrentProgram() override { return current; }
    void setCurrentProgram( int index ) override;
    const juce::String getProgramName( int index ) override;
    void changeProgramName( int, const juce::String& ) override {}
    void getStateInformation( juce::MemoryBlock& ) override;
    void setStateInformation( const void*, int ) override;

protected:
    virtual void prepareMain( double sr, int block ) = 0;
    virtual void processMain( juce::AudioBuffer<float>& b, int numIn ) = 0; // in place, stereo out
    virtual float mainReduction() const { return 0.f; }

private:
    obzrack::FxRack fx;
    int current = 0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR( RackProcessor )
};

class ObAmpProcessor : public RackProcessor
{
public:
    ObAmpProcessor();
    const juce::String getName() const override { return "OB Amp " OBZ_AMP_VERSION; }
    const std::vector<obzrack::Preset>& presets() const override;
    float gateOpen() const { return engine.gateOpen(); }

    // "Set level": listen to your playing for a few seconds and set the input level from it
    void startLevelLearn() { learnPeak = 0, levelLearn = (int)( 4.0 * getSampleRate() ); }
    bool learningLevel() const { return levelLearn.load() > 0; }
    static float trimDb( float v ) { return -12.f + 36.f * v; }
    static constexpr float kPickupPeak = 0.7f; // hard playing from typical pickups, in the engine's volts

protected:
    void prepareMain( double sr, int block ) override;
    void processMain( juce::AudioBuffer<float>& b, int numIn ) override;
    float mainReduction() const override { return engine.reduction(); }

private:
    obzamp::AmpEngine engine;
    std::atomic<int> levelLearn{ 0 };
    float learnPeak = 0;
};

class ObPreampProcessor : public RackProcessor
{
public:
    ObPreampProcessor();
    const juce::String getName() const override { return "OB Preamp " OBZ_AMP_VERSION; }
    const std::vector<obzrack::Preset>& presets() const override;

protected:
    void prepareMain( double sr, int block ) override;
    void processMain( juce::AudioBuffer<float>& b, int numIn ) override;
    float mainReduction() const override { return engine[0].reduction(); }

private:
    obzamp::PreampEngine engine[2];
};
