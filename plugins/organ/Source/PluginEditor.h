// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "PluginProcessor.h"
#include "OBZFader.h"
#include "OBZSkin.h"

// "Tonewheel" skin: warm dark panel, amber valve-glow accent, an italic badge for the name.
// The one nod to the real thing is the drawbars: brown, white and black tips.
namespace obz
{
    inline const Skin& tonewheel()
    {
        static const Skin s{ juce::Colour( 0xff161412 ), juce::Colour( 0xff221f1c ), juce::Colour( 0xff35302b ), juce::Colour( 0xfff2ece1 ),
                             juce::Colour( 0xff928a7e ), juce::Colour( 0xffe2a24c ),
                             juce::Colour( 0xffe2a24c ), juce::Colour( 0xff35302b ), juce::Colour( 0xff121110 ), juce::Colour( 0xfff2ece1 ),
                             juce::Colour( 0xffeee7da ), juce::Colour( 0xff171513 ),
                             // drawbar tips: brown, white, black; then the rotor marks
                             { juce::Colour( 0xff6e4128 ), juce::Colour( 0xffece5d6 ), juce::Colour( 0xff1b1a19 ), juce::Colour( 0xffe2a24c ), {} },
                             KnobStyle::Black, 0.06f, 3.f,
                             { "InstrumentSansSemiBold_ttf", "FrauncesLightItalic_ttf", "InstrumentSansSemiBold_ttf", "InstrumentSansRegular_ttf",
                               "InstrumentSansRegular_ttf", "ShareTechMonoRegular_ttf", "FrauncesLightItalic_ttf" },
                             { 0.f, 0.f, 0.2f, 0.02f, 0.02f, 0.f, 0.f } };
        return s;
    }
    inline juce::Colour tonewheelAccent() { return tonewheel().accent; }
}

class OrganLook : public obz::SkinLook
{
public:
    OrganLook() : obz::SkinLook( obz::tonewheel() ) {}
};

// A drawbar: pulled down = louder, 0..8. Touch anywhere on it and it jumps to that step; drag to pull.
class Drawbar : public juce::Component
{
public:
    Drawbar( juce::RangedAudioParameter& p, juce::Colour tipColour, juce::Colour numberColour );
    void paint( juce::Graphics& ) override;
    void mouseDown( const juce::MouseEvent& ) override;
    void mouseDrag( const juce::MouseEvent& ) override;
    void mouseUp( const juce::MouseEvent& ) override;
    int  value = 0;

private:
    int  stepAt( float y ) const;
    juce::Colour tip, number;
    juce::ParameterAttachment attachment;
};

// A rotor seen from above: horn (two arms) and drum (one scoop) turning at the real speed.
class RotorView : public juce::Component
{
public:
    void advance( float hornHz, float drumHz, float dt );
    void paint( juce::Graphics& ) override;

private:
    float hornAngle = 0.f, drumAngle = 1.f, hornHz = 0.f;
};

class OrganEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit OrganEditor( OrganProcessor& );
    ~OrganEditor() override;

    void paint( juce::Graphics& ) override;
    void paintOverChildren( juce::Graphics& ) override;
    void resized() override;
    void mouseDown( const juce::MouseEvent& ) override;

private:
    void timerCallback() override;
    void setLearnMode( bool on );
    void showPage( int page );

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAttachment  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    // A switch on the panel. Cycle: each tap moves to the next choice. Set: a tap picks one choice
    // (a row of these makes a selector).
    struct Switch
    {
        int                                        param = 0, setTo = -1, onIndex = 1;
        juce::TextButton                           button;
        std::unique_ptr<juce::ParameterAttachment> attachment;
        int                                        value = 0;
        bool                                       showChoice = false; // label = the current choice
    };

    // A knob or a drop-down with its label and icon.
    struct Control
    {
        int                               param = 0;
        juce::Rectangle<int>              cell;
        juce::Label                       label;
        obz::Icon                         icon;
        std::unique_ptr<obz::Fader>       knob;
        std::unique_ptr<juce::ComboBox>   box;
        std::unique_ptr<SliderAttachment> knobAttachment;
        std::unique_ptr<ComboAttachment>  boxAttachment;
        juce::Component*                  component() { return knob ? (juce::Component*)knob.get() : box.get(); }
    };

    struct Section
    {
        juce::String         title;
        juce::Rectangle<int> bounds;
    };

    Switch&  addSwitch( int param, const juce::String& text, int setTo = -1, int onIndex = 1, bool showChoice = false );
    Control& addControl( int param );
    void     layoutControls( juce::Rectangle<int> r, const std::vector<int>& params, const juce::String& title );

    OrganProcessor& proc;
    OrganLook       look;

    juce::ComboBox                         programBox;
    juce::TextButton                       playTab{ "Play" }, voiceTab{ "Voice" };
    int                                    page = 0;
    std::vector<std::unique_ptr<Drawbar>>  drawbars; // by param U16..P8
    std::vector<std::unique_ptr<Switch>>   switches;
    std::vector<std::unique_ptr<Control>>  controls;
    std::vector<Section>                   sections;
    juce::Rectangle<int>                   drawbarArea;
    Switch*                                speedSwitch = nullptr;
    RotorView                              rotor;

    juce::MidiKeyboardComponent keyboard;
    juce::Slider                bendWheel, modWheel;
    juce::Label                 bendLabel, modLabel;
    juce::TextButton            octDown{ "Oct -" }, octUp{ "Oct +" };
    int                         lowestKey = 36;
    int                         seenProgramChange = -1;
    double                      lastTick = 0;

    // MIDI learn: tap "MIDI Learn", tap a setting, move a control on the keyboard.
    juce::TextButton learnButton{ "MIDI Learn" }, clearButton{ "Clear" }, resetButton{ "Reset all" };
    juce::Label      learnHint;
    bool             learning    = false;
    int              shownTarget = -2, shownVersion = -1;
    // every learnable thing on the screen, with its setting
    std::vector<std::pair<int, juce::Component*>> learnables() const;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR( OrganEditor )
};
