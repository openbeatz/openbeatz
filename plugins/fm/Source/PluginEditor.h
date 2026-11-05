// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "PluginProcessor.h"
#include "OBZSkin.h"

// Membrane skin (see plugins/common/OBZSkin.h).
class FMLook : public obz::SkinLook
{
public:
    FMLook() : obz::SkinLook( obz::membrane() ) {}
};

// The patch "screen": name, algorithm number and a drawing of how the six operators connect.
class PatchDisplay : public juce::Component
{
public:
    void setPatch( const openbeat::fm::Patch& p, const juce::String& title, const juce::String& source );
    void paint( juce::Graphics& ) override;

private:
    openbeat::fm::Patch patch;
    juce::String        title, source;
};

class FMEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit FMEditor( FMProcessor& );
    ~FMEditor() override;

    void paint( juce::Graphics& ) override;
    void resized() override;
    void mouseDown( const juce::MouseEvent& ) override;

private:
    void timerCallback() override;
    void refreshPrograms();
    void refreshDisplay();
    void loadFile();
    void saveFile();
    void setLearnMode( bool on );
    void refreshLearnLabels();
    juce::Component* learnableFor( int param ); // what you tap to pick a setting while learning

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

    FMProcessor& proc;
    FMLook       look;

    juce::ComboBox                   programBox, modeBox, bendBox, wheelBox;
    std::unique_ptr<ComboAttachment> modeAttachment, bendAttachment, wheelAttachment;
    juce::Label                      modeLabel, bendLabel, wheelLabel;
    juce::TextButton                 loadButton{ "Load .syx" }, saveButton{ "Save bank" };
    PatchDisplay                     display;
    std::vector<std::unique_ptr<Knob>> knobs;
    juce::MidiKeyboardComponent      keyboard;
    std::unique_ptr<juce::FileChooser> chooser;
    int                              seenProgramChange = -1;
    juce::String                     status;

    // MIDI learn: tap "MIDI Learn", tap a setting, move a control on the keyboard.
    juce::TextButton learnButton{ "MIDI Learn" }, clearButton{ "Clear" }, resetButton{ "Reset all" };
    juce::Label      learnHint;
    bool             learning    = false;
    int              shownTarget = -2, shownVersion = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR( FMEditor )
};
