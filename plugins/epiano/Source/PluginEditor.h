// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "PluginProcessor.h"
#include "OBZSkin.h"

// Felt skin (see plugins/common/OBZSkin.h).
class EPianoLook : public obz::SkinLook
{
public:
    EPianoLook() : obz::SkinLook( obz::felt() ) {}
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
        obz::Icon                         icon;
        std::unique_ptr<SliderAttachment> attachment;
    };

    EPianoProcessor& proc;
    EPianoLook       look;

    juce::ComboBox                   presetBox, modelBox;
    std::unique_ptr<ComboAttachment> modelAttachment;
    std::vector<std::unique_ptr<Knob>> knobs;

    // The models as words you tap (the drop-down stays hidden underneath and does the work).
    std::vector<std::unique_ptr<juce::TextButton>> modelTabs;
    void syncModelTabs();
    void refreshCharacter();
    juce::String knobLabel( int param ) const;

    // Knobs in small named groups.
    struct Group
    {
        juce::String         title;
        std::vector<int>     params;
        juce::Rectangle<int> bounds;
    };
    std::vector<std::vector<Group>> groups;
    Knob* knobFor( int param );
    juce::MidiKeyboardComponent      keyboard;

    // MIDI learn: tap "MIDI Learn", tap a setting, move a control on the keyboard.
    juce::TextButton learnButton{ "MIDI Learn" }, clearButton{ "Clear" }, resetButton{ "Reset all" };
    juce::Label      learnHint;
    bool             learning    = false;
    int              shownTarget = -2, shownVersion = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR( EPianoEditor )
};
