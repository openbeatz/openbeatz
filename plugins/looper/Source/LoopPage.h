// The looper's screen: transport on top (play, stop, overdub, tempo, click, quantize, length), then
// 8 track strips (clip A, clip B, audio / MIDI, source, mute, volume) and the loops' master fader.
// Laid out like the KeyLab: clip A = pad bank A, clip B = pad bank B, track faders = faders 1-8.
// Made for live use on small screens: big targets, clear colours, an icon next to every label.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "LoopEngine.h"
#include "OBZSkin.h"

class LoopPage : public juce::Component, private juce::Timer
{
public:
    // What the page needs from the app around it.
    struct Host
    {
        std::function<juce::Colour( int )> colour;           // an instrument's colour
        std::function<juce::String( int )> instrumentName;   // "Mono"
        std::function<bool()> hasInput;                      // an audio input to record from
        std::function<bool()> keyLabLinked;
    };

    LoopPage( obzloop::LoopEngine&, Host );
    ~LoopPage() override;

    void resized() override;
    void paint( juce::Graphics& ) override;
    void refresh(); // follows changes made from the KeyLab

    // A button with an icon next to (or instead of) its text.
    struct IconButton : public juce::TextButton
    {
        IconButton( const juce::String& text, const juce::String& icon );
        void paintButton( juce::Graphics&, bool over, bool down ) override;
        juce::String icon;
    };

    // One clip: tap to record / close / stop / play; hold to clear.
    struct ClipCell : public juce::Component
    {
        ClipCell( LoopPage&, int clip );
        void paint( juce::Graphics& ) override;
        void mouseDown( const juce::MouseEvent& ) override;
        void mouseUp( const juce::MouseEvent& ) override;
        LoopPage& page;
        const int clip;
    };

    struct Strip : public juce::Component
    {
        Strip( LoopPage&, int track );
        void refresh();
        void resized() override;
        void paint( juce::Graphics& ) override;
        LoopPage& page;
        const int track;
        IconButton typeButton{ "Audio", "wave" }, sourceButton{ "Keys", "keys" }, muteButton{ "Mute", "mute" };
        ClipCell a, b;
        obz::Fader fader;
    };

private:
    void timerCallback() override;

    obzloop::LoopEngine& loops;
    Host host;
    IconButton playButton{ "Play", "play" }, stopButton{ "Stop", "stop" }, dubButton{ "Overdub", "overdub" },
        undoButton{ "", "undo" }, redoButton{ "", "redo" }, tapButton{ "Tap", "tap" }, minusButton{ "", "minus" },
        plusButton{ "", "plus" }, clickButton{ "Click", "metronome" }, countInButton{ "Count-in", "countin" },
        hearButton{ "Hear input", "mic" }, clearButton{ "Clear all", "clear" };
    juce::OwnedArray<IconButton> quantButtons, lengthButtons; // Bar / Beat / Free;  Open / 1 / 2 / 4 / 8 bars
    juce::OwnedArray<Strip> strips;
    obz::Fader masterFader;
    juce::Rectangle<int> tempoBox, positionBox, messageBox, quantLabel, lengthLabel, masterBox;
    int seenChange = -1, seenMessage = 0, tick = 0;
    juce::String message;
    juce::uint32 messageTime = 0;

    friend struct ClipCell;
    friend struct Strip;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR( LoopPage )
};
