// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "PluginProcessor.h"

class EPianoLook : public juce::LookAndFeel_V4
{
public:
    EPianoLook();
    void drawRotarySlider( juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& ) override;
};

class EPianoEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit EPianoEditor( EPianoProcessor& );
    ~EPianoEditor() override;

    void paint( juce::Graphics& ) override;
    void resized() override;
    void mouseDown( const juce::MouseEvent& ) override;

private:
    void timerCallback() override;
    void setLearnMode( bool On );
    void refreshLearnLabels();

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAttachment  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    struct Knob
    {
        int                               param = 0;
        juce::Rectangle<int>              cell;
        juce::Slider                      slider;
        juce::Label                       label;
        std::unique_ptr<SliderAttachment> attachment;
    };

    EPianoProcessor& proc;
    EPianoLook       look;

    juce::ComboBox                   presetBox, modelBox;
    std::unique_ptr<ComboAttachment> modelAttachment;
    std::vector<std::unique_ptr<Knob>> knobs;
    juce::MidiKeyboardComponent      keyboard;

    // MIDI learn: tap "MIDI Learn", tap a setting, move a control on the keyboard.
    juce::TextButton learnButton{ "MIDI Learn" }, clearButton{ "Clear" }, resetButton{ "Reset all" };
    juce::Label      learnHint;
    bool             learning    = false;
    int              shownTarget = -2, shownVersion = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR( EPianoEditor )
};
