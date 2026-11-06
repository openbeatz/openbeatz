// Talks to an Arturia KeyLab Essential mk3 over its "DAW" USB-MIDI port: writes the sound name on its
// screen, labels the four buttons under the screen, and reads the big knob and those buttons.
// The messages are the keyboard's own DAW-mode protocol, as written up in the community
// "arturia-keylab-essential-mk3-programming-guide"; the keyboard must be in DAW mode (Prog button).
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <juce_audio_devices/juce_audio_devices.h>

namespace keylab
{
    // ---- messages we send ----
    juce::MidiMessage connect();         // "a DAW is here": the keyboard hands its screen and lights to us
    juce::MidiMessage disconnect();      // give the screen back
    juce::MidiMessage requestProgram();  // asks which program it is in (Arturia / DAW / User)
    juce::MidiMessage selectDawProgram(); // switch the keyboard to its DAW program
    // Icon on top, two lines under it (line 1 fits ~11 characters, line 2 ~18). icon 0 = no icon.
    juce::MidiMessage screen( const juce::String& line1, const juce::String& line2, int icon );
    // Short pop-up over the screen (two lines).
    juce::MidiMessage popup( const juce::String& line1, const juce::String& line2 );
    // Labels for the four buttons under the screen (max 6 characters each; longer ones are cut).
    juce::MidiMessage footer( const juce::StringArray& labels );
    // Pads (DAW mode, MIDI channel 11): pad 0-7 = bank A, 8-15 = bank B. The note each pad plays, and its light.
    constexpr int PadChannel = 11;
    int padNote( int pad );
    juce::MidiMessage padColour( int pad, juce::Colour c );

    // A few of the keyboard's built-in icons.
    enum Icon { NoIcon = 0, Bass = 0x03, Brass = 0x05, EPiano = 0x0D, Keys = 0x18, Lead = 0x1A, Organ = 0x1F, Pads = 0x21, Strings = 0x31 };

    // ---- messages we read (control changes on the DAW port) ----
    enum Control
    {
        None,
        Turn,       // big knob turned; value = steps (+ right, - left)
        Press,      // big knob pressed
        Context1, Context2, Context3, Context4, // the four buttons under the screen
        Bank, Part,
        ProgramChanged // value = 1 when the keyboard is now in DAW mode
    };
    struct Event { Control control = None; int value = 0; };
    Event parse( const juce::MidiMessage& );

    // Transport and edit buttons (DAW mode, channel 1; numbers from the keyboard's DAW-mode protocol). OB Stage's
    // looper uses them; like the browse controls they're kept away from the instruments.
    enum Transport { StopButton = 20, PlayButton, RecordButton, TapButton, LoopButton, RewindButton, ForwardButton, MetronomeButton,
                     SaveButton = 40, PunchButton, UndoButton, RedoButton };
    bool isTransportCC( const juce::MidiMessage& );
    juce::MidiMessage buttonLight( int transportCC, juce::Colour c ); // lights a transport / edit button
    int padForNote( int note );   // which pad (0-15) plays this note on channel 11, or -1
    int faderIndex( const juce::MidiMessage& ); // faders 1-9 -> 0-8 (CC 105-113), or -1

    // Knobs and faders on the DAW port (passed on to the instruments so MIDI Learn can use them).
    bool isKnobOrFader( const juce::MidiMessage& );
    // Controls the stage uses for browsing; kept away from the instruments while a KeyLab is linked.
    bool isNavigationCC( const juce::MidiMessage& );

    // Finds the KeyLab's DAW port among the computer's / iPad's MIDI ports. Empty id = not found.
    juce::MidiDeviceInfo findDawPort( const juce::Array<juce::MidiDeviceInfo>& ports );
    // The KeyLab port(s) the link uses (just the DAW one for now).
    juce::Array<juce::MidiDeviceInfo> findKeyLabPorts( const juce::Array<juce::MidiDeviceInfo>& ports );
    juce::String describe( const juce::MidiMessage& ); // short text for the status line, e.g. "CC116=65"
}

// Keeps the KeyLab connected: finds it (and finds it again after unplugging), forwards its events.
// Lives on the message thread. Events arrive through onEvent on the message thread too.
class KeyLabLink : private juce::MidiInputCallback, private juce::Timer
{
public:
    KeyLabLink();
    ~KeyLabLink() override;

    void start(); // starts looking for the keyboard (checks every 2 seconds)
    void stop();
    bool isConnected() const { return !outputs.empty() && !inputs.empty(); }
    bool isInDawMode() const { return dawMode; }
    juce::String portName() const { return connectedName; }
    juce::String lastReceived() const; // what the keyboard last sent (for checking it works)

    void send( const juce::MidiMessage& m );

    std::function<void( keylab::Event )> onEvent;
    std::function<void()> onConnected;   // redraw the screen
    std::function<void()> onStatusChanged;
    // Knob and fader moves, for the instruments' MIDI Learn. Called on the MIDI thread: keep it quick.
    std::function<void( const juce::MidiMessage& )> onKnob;

    // For tests and for "fake keyboard" use: feeds a message as if it came from the KeyLab.
    void handleFromKeyboard( const juce::MidiMessage& m );

private:
    void timerCallback() override;
    void handleIncomingMidiMessage( juce::MidiInput*, const juce::MidiMessage& ) override;
    void tryConnect();
    void dropConnection();

    std::vector<std::unique_ptr<juce::MidiInput>> inputs;
    std::vector<std::unique_ptr<juce::MidiOutput>> outputs;
    juce::StringArray inputIds;
    juce::String connectedName, lastText;
    bool dawMode = true, running = false, askedForDaw = false;
    int scanTick = 0;

    juce::CriticalSection lock;
    std::vector<juce::MidiMessage> pending; // from the MIDI thread, handled on the message thread

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR( KeyLabLink )
};
