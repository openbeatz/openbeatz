// The OpenBeatz Synths screen: a strip of synth buttons on top, the picked synth's own screen below.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "SynthsProcessor.h"
#include "OBZSkin.h"

class SynthsEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SynthsEditor( SynthsProcessor& );
    ~SynthsEditor() override;

    void paint( juce::Graphics& ) override;
    void resized() override;

    static constexpr int BarHeight = 46;

private:
    void timerCallback() override;
    void showSynth( int index );

    SynthsProcessor& proc;
    obz::SkinLook    look{ obz::house() };
    std::array<juce::TextButton, SynthsProcessor::NumSynths> buttons;
    std::unique_ptr<juce::AudioProcessorEditor> inner; // the picked synth's own screen
    int shown = -1, seenChange = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR( SynthsEditor )
};
