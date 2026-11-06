// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "PluginProcessor.h"
#include "OBZFader.h"
#include "OBZSkin.h"

// "Grand" skin: the brand's dark canvas, black lacquer knobs, an ivory accent like the keys.
namespace obz
{
    inline const Skin& grand()
    {
        static const Skin s{ OBZ_BRAND_NEUTRALS, juce::Colour( 0xffeadcc0 ),
                             juce::Colour( 0xffeadcc0 ), juce::Colour( 0xff363b46 ), juce::Colour( 0xff111214 ), juce::Colour( 0xfff4efe4 ),
                             juce::Colour( 0xfff3ede0 ), juce::Colour( 0xff141416 ),
                             { juce::Colour( 0xff8c2f2a ), {}, {}, {}, {} }, // extra[0]: the red felt
                             KnobStyle::Black, 0.06f, 3.f,
                             OBZ_BRAND_FONTS, OBZ_BRAND_TRACKING };
        return s;
    }
    inline juce::Colour pianoAccent() { return grand().accent; }
}

class PianoLook : public obz::SkinLook
{
public:
    PianoLook() : obz::SkinLook( obz::grand() ) {}
};

class PianoEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit PianoEditor( PianoProcessor& );
    ~PianoEditor() override;

    void paint( juce::Graphics& ) override;
    void paintOverChildren( juce::Graphics& ) override;
    void resized() override;
    void mouseDown( const juce::MouseEvent& ) override;

private:
    void timerCallback() override;
    void setLearnMode( bool on );
    void syncSoundButtons();

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;

    struct Knob
    {
        int                               param = 0;
        juce::Label                       label;
        obz::Icon                         icon;
        obz::Fader                        knob;
        std::unique_ptr<SliderAttachment> attachment;
    };

    PianoProcessor& proc;
    PianoLook       look;

    std::vector<std::unique_ptr<juce::TextButton>> sounds; // one tap per sound
    std::vector<std::unique_ptr<Knob>>             knobs;
    juce::Rectangle<int>                           soundArea, knobArea, infoArea;

    juce::MidiKeyboardComponent keyboard;
    juce::Slider                bendWheel, modWheel;
    juce::Label                 bendLabel, modLabel;
    juce::TextButton            octDown{ "Oct -" }, octUp{ "Oct +" };
    int                         lowestKey = 36;
    int                         seenProgramChange = -1;
    bool                        shownSustain = false;

    // MIDI learn: tap "MIDI Learn", tap a knob, move a control on the keyboard.
    juce::TextButton learnButton{ "MIDI Learn" }, clearButton{ "Clear" }, resetButton{ "Reset all" };
    juce::Label      learnHint;
    bool             learning    = false;
    int              shownTarget = -2, shownVersion = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR( PianoEditor )
};
