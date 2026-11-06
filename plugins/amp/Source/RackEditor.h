// The screen of OB Amp and OB Preamp: pick the amp (or preamp) type, four big knobs, then a row of
// one-knob pedals. Starting sounds at the top. A tuner on OB Amp.
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "RackProcessor.h"
#include "OBZSkin.h"

namespace obz
{
    // OB Amp: warm valve orange. OB Preamp: soft studio green.
    inline const Skin& ampSkin()
    {
        static const Skin s = [] { auto k = house(); k.accent = k.arc = juce::Colour( 0xffff9a4a ); return k; }();
        return s;
    }
    inline const Skin& preampSkin()
    {
        static const Skin s = [] { auto k = house(); k.accent = k.arc = juce::Colour( 0xff52d6a4 ); return k; }();
        return s;
    }
}

class RackLook : public obz::SkinLook
{
public:
    explicit RackLook( const obz::Skin& s ) : obz::SkinLook( s ) {}
};

// Note and how far off it is, from the input (YIN pitch detection on the screen's timer).
class TunerView : public juce::Component
{
public:
    explicit TunerView( const obz::Skin& s ) : skin( s ) {}
    void update( const obzrack::Scope& scope, double rate );
    void paint( juce::Graphics& ) override;

private:
    const obz::Skin& skin;
    float hz = 0, cents = 0, shown = 0;
    int   note = -1, quiet = 0;
};

class RackEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit RackEditor( RackProcessor& );
    ~RackEditor() override;
    void paint( juce::Graphics& ) override;
    void resized() override;

private:
    void timerCallback() override;
    void pickType( int index );
    void refreshTypes();
    void refreshPresets();
    void showLatency();      // app only: the round-trip delay, tap to change the buffer
    void pickBuffer();

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboAttachment  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    struct Knob
    {
        juce::Slider slider;
        juce::String label, icon;
        std::unique_ptr<SliderAttachment> att;
    };
    struct Pedal
    {
        juce::TextButton on;
        juce::Slider     knob;
        juce::TextButton type; // Mod / Delay / Reverb: tap to change the kind
        juce::String     typeId, icon;
        std::unique_ptr<ButtonAttachment> onAtt;
        std::unique_ptr<SliderAttachment> knobAtt;
    };

    void makeKnob( Knob& k, const char* id, const char* label, const char* icon, bool big );
    void makePedal( Pedal& p, const char* onId, const char* knobId, const char* label, const char* icon, const char* typeId = nullptr );

    RackProcessor& proc;
    const bool     isAmp;
    const obz::Skin& skin;
    RackLook look;

    juce::ComboBox sounds;
    juce::TextButton prevB{ "<" }, nextB{ ">" }, tunerB{ "Tuner" }, latencyB;
    juce::OwnedArray<juce::TextButton> types;
    juce::String typeParam;
    std::array<Knob, 4> knobs;
    juce::ComboBox cab;
    std::unique_ptr<ComboAttachment> cabAtt;
    juce::TextButton lowCut{ "Low cut" }, setLevel{ "Set level" };
    void showLevel();        // amp: the input level, or the countdown while it listens
    std::unique_ptr<ButtonAttachment> lowCutAtt;
    juce::OwnedArray<Pedal> pedals;
    TunerView tuner;
    juce::Rectangle<int> header, typeArea, knobArea, pedalArea, meterArea;
    int lastPreset = -1, lastType = -1;
    float inShown = 0, outShown = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR( RackEditor )
};
