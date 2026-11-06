// OpenBeatz Studio and the Akai APC40 MK2: pads, buttons, knobs and lights.
// Everything here follows Akai's own published "APC40 Mk2 Communications Protocol" (v1.2).
//
// The APC is switched to its clip-launch mode (mode 0x41 of the protocol's introduction message), so every pad
// and button lights up the way Studio tells it to:
//   - the 8 x 5 pad grid is a red box on the screen: tap a pad to launch / stop / record that clip;
//     the arrows (or Shift + arrows, or Bank + arrows for a whole page) move the box
//   - Shift + pad deletes that clip
//   - scene buttons launch a row, Clip Stop stops a track, Stop All Clips stops them all
//   - Track Select, Activator (mute), Solo and Record Arm per track, Master selects the master
//   - faders = volume, master fader = master volume, the 8 top knobs = pan (Pan mode), or MIDI CCs
//     48-55 to the picked track (User mode, for MIDI Learn); the 8 right knobs = the picked device's
//     first 8 settings (Bank arrows for the next 8; Device arrows for the next device on the track)
//   - Play, Record (= Take), Session (= session record), Metronome, Tap Tempo, the Tempo knob,
//     Nudge -/+ (tempo -1 / +1 BPM), the foot pedal (= session record)
//   - Shift + Track Select 1-5: launch quantize (none, beat, bar, 2 bars, 4 bars)
//
// Everything here runs on the message thread; MIDI from the APC never reaches the instruments
// (except the User-mode knobs). No screen and no MIDI ports in here, so it can be tested.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "StudioEngine.h"
#include <functional>
#include <map>

class Apc40
{
public:
    explicit Apc40( obzstudio::StudioEngine& e ) : engine( e ) {}

    static bool isApcName( const juce::String& portName ) { return portName.containsIgnoreCase( "APC40" ); }
    static juce::MidiMessage introduction(); // switches the APC to its clip-launch mode (0x41)
    static int paletteIndex( juce::Colour c ); // nearest pad colour
    static float faderToDb( int value );     // 0-127 to -70 (off) .. +6 dB, 0 dB at about 3/4
    static int dbToFader( float dB );

    std::function<void( const juce::MidiMessage& )> send; // to the APC
    std::function<void()> onTake, onSave;
    std::function<void( const juce::String& )> onSay;
    std::function<void( bool master )> onPicked;           // track or master picked from the APC
    std::function<void( int track, int slot )> onShowDevice;

    void connected();   // after the output opened: hello + every light
    void disconnected();
    bool isConnected() const { return connectedNow; }
    void handle( const juce::MidiMessage& m );
    void refresh();     // sends the lights that changed; call it often (20-30 times a second)
    void lightsOff();   // on quit

    int trackOffset() const { return trackOff; }
    int sceneOffset() const { return sceneOff; }
    static constexpr int Width = 8, Height = 5;

    bool masterPicked = false;
    enum class KnobMode { Pan, Sends, User };
    KnobMode knobMode = KnobMode::Pan;
    int deviceSlot() const { return devSlot; }  // InstrumentSlot or 0..MaxInserts-1
    int deviceBank() const { return bank; }
    int deviceTrack() const;                    // the track the right knobs control (MasterTrack too)
    juce::AudioProcessor* device() const;

    // MIDI numbers (Akai's APC40 Mk2 Communications Protocol v1.2)
    enum Note { Arm = 48, Solo = 49, Activator = 50, Select = 51, ClipStop = 52, DeviceButton = 58, Crossfade = 66,
                MasterSelect = 80, StopAll = 81, SceneLaunch = 82, Pan = 87, Sends = 88, User = 89, Metronome = 90,
                Play = 91, Record = 93, Up = 94, Down = 95, Right = 96, Left = 97, Shift = 98, Tap = 99,
                NudgeDown = 100, NudgeUp = 101, Session = 102, Bank = 103 };
    enum CC { Fader = 7, TempoKnob = 13, MasterFader = 14, Crossfader = 15, DeviceKnob = 16, DeviceRing = 24,
              CueKnob = 47, TrackKnob = 48, TrackRing = 56, FootPedal = 64 };

private:
    void press( int ch, int note );
    void release( int note );
    void knob( int ch, int cc, int value );
    void move( int dTracks, int dScenes );
    void pickTrack( int t );
    void pickDevice( int direction );
    void fixDevice();
    std::vector<int> slotsWithDevices( int track ) const;
    juce::Array<juce::AudioProcessorParameter*> params() const;
    void say( const juce::String& s ) { if( onSay ) onSay( s ); }
    void out( bool note, int ch, int num, int value );
    int padColour( int t, int s, double beatPos, bool blinkOn ) const;

    obzstudio::StudioEngine& engine;
    int trackOff = 0, sceneOff = 0, devSlot = obzstudio::InstrumentSlot, devTrack = -2, bank = 0, lockedTrack = -2;
    bool shift = false, bankMode = false, connectedNow = false, footDown = false;
    std::map<int, int> lights; // what the APC shows now (key: note/cc, channel, number)
};
