// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "PluginProcessor.h"
#include "OBZSkin.h"

// Program skin (see plugins/common/OBZSkin.h).
class PentaLook : public obz::SkinLook
{
public:
    PentaLook() : obz::SkinLook( obz::program() ) {}
};

// A wheel next to the keys: pitch springs back to the middle when you let go, mod stays.
class WheelSlider : public juce::Slider
{
public:
    bool springBack = false;
    void mouseUp( const juce::MouseEvent& e ) override
    {
        juce::Slider::mouseUp( e );
        if( springBack ) setValue( 0.5, juce::sendNotificationSync );
    }
};

class PentaEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit PentaEditor( PentaProcessor& );
    ~PentaEditor() override;

    void paint( juce::Graphics& ) override;
    void resized() override;
    void mouseDown( const juce::MouseEvent& ) override;

private:
    void timerCallback() override;
    void setLearnMode( bool on );
    void refreshLearnLabels();

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAttachment  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    // One setting on the panel: a knob or a switch (drop-down).
    struct Control
    {
        int                               param = 0;
        juce::Rectangle<int>              cell;
        juce::Label                       label;
        obz::Icon                         icon;
        std::unique_ptr<juce::Slider>     knob;
        std::unique_ptr<juce::ComboBox>   box;
        std::unique_ptr<SliderAttachment> knobAttachment;
        std::unique_ptr<ComboAttachment>  boxAttachment;
        juce::Component*                  component() { return knob ? (juce::Component*)knob.get() : box.get(); }
    };

    struct Section
    {
        juce::String         title;
        std::vector<int>     params;
        juce::Colour         colour;
        juce::Rectangle<int> bounds;
    };

    PentaProcessor& proc;
    PentaLook       look;

    juce::ComboBox                         programBox;
    std::vector<std::unique_ptr<Control>>  controls; // by param index
    std::vector<std::vector<Section>>      rows;
    juce::MidiKeyboardComponent            keyboard;
    WheelSlider                            bendWheel, modWheel;
    juce::Label                            bendLabel, modLabel;
    juce::TextButton                       octDown{ "Oct -" }, octUp{ "Oct +" };
    int                                    lowestKey = 36;
    int                                    seenProgramChange = -1;

    // MIDI learn: tap "MIDI Learn", tap a setting, move a control on the keyboard.
    juce::TextButton learnButton{ "MIDI Learn" }, clearButton{ "Clear" }, resetButton{ "Reset all" };
    juce::Label      learnHint;
    bool             learning    = false;
    int              shownTarget = -2, shownVersion = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR( PentaEditor )
};
