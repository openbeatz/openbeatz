// Checks the APC40 MK2 support with a pretend APC: what its pads, buttons, faders and knobs do, and
// which lights Studio sends back.
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "StudioEngine.h"
#include "Apc40.h"
#include <iostream>

using namespace obzstudio;

static int failures = 0;
#define CHECK( cond ) do { if( !( cond ) ) { std::cerr << "FAIL line " << __LINE__ << ": " #cond << std::endl; ++failures; } } while( 0 )

struct ParamProc : juce::AudioProcessor
{
    ParamProc()
    {
        for( int i = 0; i < 12; ++i ) addParameter( new juce::AudioParameterFloat( juce::ParameterID( "p" + juce::String( i ), 1 ), "P" + juce::String( i ), 0.f, 1.f, 0.f ) );
    }
    const juce::String getName() const override { return "Params"; }
    void prepareToPlay( double, int ) override {}
    void releaseResources() override {}
    void processBlock( juce::AudioBuffer<float>& b, juce::MidiBuffer& ) override { b.clear(); }
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram( int ) override {}
    const juce::String getProgramName( int ) override { return {}; }
    void changeProgramName( int, const juce::String& ) override {}
    void getStateInformation( juce::MemoryBlock& ) override {}
    void setStateInformation( const void*, int ) override {}
};

struct Rig
{
    StudioEngine e;
    Apc40 apc{ e };
    std::vector<juce::MidiMessage> sent;
    juce::AudioBuffer<float> in{ 2, 256 }, out{ 2, 256 };
    int takes = 0;

    Rig()
    {
        e.prepare( 48000.0, 256, 1.0 );
        e.setRecordOnPlay( false ); // pads record at once here
        apc.send = [this]( const juce::MidiMessage& m ) { sent.push_back( m ); };
        apc.onTake = [this] { ++takes; };
    }
    void run( double seconds )
    {
        in.clear();
        for( int b = 0; b < (int)( seconds * 48000.0 / 256 ) + 1; ++b )
            e.process( in.getArrayOfReadPointers(), 2, out.getArrayOfWritePointers(), 2, 256 );
    }
    void press( int note, int ch = 1 ) { apc.handle( juce::MidiMessage::noteOn( ch, note, (juce::uint8)127 ) ); apc.handle( juce::MidiMessage::noteOff( ch, note ) ); }
    void hold( int note ) { apc.handle( juce::MidiMessage::noteOn( 1, note, (juce::uint8)127 ) ); }
    void letGo( int note ) { apc.handle( juce::MidiMessage::noteOff( 1, note ) ); }
    void cc( int num, int value, int ch = 1 ) { apc.handle( juce::MidiMessage::controllerEvent( ch, num, value ) ); }
    // the last value Studio sent to a light (-1: never)
    int light( int note, int ch = 1 ) const
    {
        for( auto it = sent.rbegin(); it != sent.rend(); ++it )
            if( it->isNoteOnOrOff() && it->getChannel() == ch && it->getNoteNumber() == note ) return it->isNoteOn() ? it->getVelocity() : 0;
        return -1;
    }
    int ccSent( int num ) const
    {
        for( auto it = sent.rbegin(); it != sent.rend(); ++it )
            if( it->isController() && it->getChannel() == 1 && it->getControllerNumber() == num ) return it->getControllerValue();
        return -1;
    }
    static int pad( int col, int row ) { return 32 + col - 8 * row; }
};

static void hello()
{
    Rig r;
    r.e.addTrack( TrackType::Midi );
    r.apc.connected();
    CHECK( !r.sent.empty() && r.sent.front().isSysEx() );
    const auto& sx = r.sent.front();
    const juce::uint8 want[] = { 0xf0, 0x47, 0x7f, 0x29, 0x60, 0x00, 0x04, 0x41 };
    CHECK( sx.getRawDataSize() == 12 && std::memcmp( sx.getRawData(), want, sizeof( want ) ) == 0 && sx.getRawData()[11] == 0xf7 );
    // every pad gets a colour message on connect, even the dark ones
    for( int row = 0; row < 5; ++row )
        for( int col = 0; col < 8; ++col ) CHECK( r.light( Rig::pad( col, row ) ) == 0 );
    CHECK( r.light( Apc40::Select, 1 ) == 127 ); // track 1 is picked
    CHECK( r.light( Apc40::Activator, 1 ) == 127 ); // not muted
    // nothing changes: nothing is sent
    const auto n = r.sent.size();
    r.apc.refresh();
    CHECK( r.sent.size() == n );
    std::cout << "hello + first lights: ok" << std::endl;
}

static void padsAndScenes()
{
    Rig r;
    auto& e = r.e;
    const int a = e.addTrack( TrackType::Midi ), b = e.addTrack( TrackType::Midi );
    e.setRecordBars( 1 );
    r.apc.connected();

    r.press( Apc40::Arm, 2 );               // arm track 2 (channel 2)
    CHECK( e.arm( b ) && !e.arm( a ) );
    r.apc.refresh();
    CHECK( r.light( Apc40::Arm, 2 ) == 127 );
    CHECK( r.light( Rig::pad( 1, 0 ) ) == 7 ); // empty slot on an armed track: faint red

    r.press( Rig::pad( 1, 2 ) );             // top row = scene 1, so row 2 = scene 3
    CHECK( e.selectedTrack() == b && e.selectedSceneIndex() == 2 );
    r.run( 0.05 );
    CHECK( e.clip( b, 2 ).state == ClipState::Recording );
    r.apc.refresh();
    const int recColour = r.light( Rig::pad( 1, 2 ) );
    CHECK( recColour == 5 || recColour == 6 );
    CHECK( r.light( Apc40::Session ) == 127 );
    r.run( 2.6 );                            // one bar at 110 BPM
    CHECK( e.clip( b, 2 ).state == ClipState::Playing );
    r.apc.refresh();
    const int playColour = r.light( Rig::pad( 1, 2 ) );
    CHECK( playColour == 21 || playColour == 22 );
    CHECK( r.light( Apc40::ClipStop, 2 ) == 1 );
    CHECK( r.light( Apc40::Play ) == 127 );

    r.press( Apc40::ClipStop, 2 );
    r.apc.refresh();
    CHECK( e.clip( b, 2 ).pending == Pending::Stop );
    CHECK( r.light( Apc40::ClipStop, 2 ) == 2 ); // blinks until it stops
    r.run( 2.6 );
    CHECK( e.clip( b, 2 ).state == ClipState::Stopped );
    r.apc.refresh();
    CHECK( r.light( Rig::pad( 1, 2 ) ) == Apc40::paletteIndex( e.trackColour( b ) ) );

    r.press( Apc40::SceneLaunch + 2 );       // scene 3 again
    r.run( 2.6 );
    CHECK( e.clip( b, 2 ).state == ClipState::Playing );
    r.press( Apc40::StopAll );
    r.run( 2.6 );
    CHECK( e.clip( b, 2 ).state == ClipState::Stopped );

    // Shift + pad deletes the clip (an empty slot is only picked)
    r.hold( Apc40::Shift );
    r.press( Rig::pad( 1, 2 ) );
    r.press( Rig::pad( 0, 4 ) );
    r.letGo( Apc40::Shift );
    CHECK( e.clip( b, 2 ).state == ClipState::Empty );
    CHECK( e.selectedTrack() == a && e.selectedSceneIndex() == 4 && e.clip( a, 4 ).state == ClipState::Empty );
    r.apc.refresh();
    CHECK( r.light( Rig::pad( 1, 2 ) ) == 7 ); // empty again (track 2 is still armed)
    // pads past the last track do nothing
    r.press( Rig::pad( 5, 0 ) );
    CHECK( e.selectedTrack() == a );
    std::cout << "pads, scenes, clip stop: ok" << std::endl;
}

static void mixerAndBox()
{
    Rig r;
    auto& e = r.e;
    for( int i = 0; i < 12; ++i ) e.addTrack( TrackType::Audio );
    r.apc.connected();

    r.cc( Apc40::Fader, 0, 3 );
    CHECK( e.volume( 2 ) <= -69.9f );
    r.cc( Apc40::Fader, 108, 3 );
    CHECK( std::abs( e.volume( 2 ) ) < 0.3f );
    r.cc( Apc40::Fader, 127, 3 );
    CHECK( std::abs( e.volume( 2 ) - 6.f ) < 0.01f );
    r.cc( Apc40::MasterFader, 64 );
    CHECK( e.volume( MasterTrack ) < -10.f && e.volume( MasterTrack ) > -16.f ); // about -14 dB at the middle
    for( int v = 8; v <= 127; ++v ) CHECK( std::abs( Apc40::dbToFader( Apc40::faderToDb( v ) ) - v ) <= 1 );

    r.cc( Apc40::TrackKnob + 1, 0 );         // pan mode: knob 2 = track 2 pan
    CHECK( e.pan( 1 ) < -0.99f );
    r.press( Apc40::Solo, 4 );
    r.press( Apc40::Activator, 5 );
    CHECK( e.solo( 3 ) && e.mute( 4 ) );
    r.apc.refresh();
    CHECK( r.light( Apc40::Activator, 5 ) == 0 && r.light( Apc40::Solo, 4 ) == 127 );
    CHECK( r.ccSent( Apc40::TrackRing ) == 3 ); // pan ring

    // move the box: right by one, then a page (Shift); 12 tracks = offsets 0..4
    r.press( Apc40::Right );
    CHECK( r.apc.trackOffset() == 1 );
    r.hold( Apc40::Shift );
    r.press( Apc40::Right );
    r.letGo( Apc40::Shift );
    CHECK( r.apc.trackOffset() == 4 );
    r.cc( Apc40::Fader, 0, 1 );              // fader 1 is now track 5
    CHECK( e.volume( 4 ) <= -69.9f );
    r.press( Apc40::Select, 8 );             // select 8 = track 12
    CHECK( e.selectedTrack() == 11 );
    r.press( Apc40::Down ); r.press( Apc40::Down ); r.press( Apc40::Down ); r.press( Apc40::Down );
    CHECK( r.apc.sceneOffset() == 3 );       // 8 scenes, 5 rows
    r.press( Apc40::SceneLaunch + 4 );       // bottom scene button = scene 8
    CHECK( e.selectedSceneIndex() == 7 );

    // Shift + Track Select = launch quantize
    r.hold( Apc40::Shift );
    r.press( Apc40::Select, 1 );
    r.letGo( Apc40::Shift );
    CHECK( e.quantize() == Quantize::None );
    CHECK( e.selectedTrack() == 11 );
    std::cout << "mixer + box: ok" << std::endl;
}

static void transportAndDevices()
{
    Rig r;
    auto& e = r.e;
    const int t = e.addTrack( TrackType::Midi );
    e.setProcessor( t, InstrumentSlot, std::make_unique<ParamProc>() );
    e.setProcessor( t, 1, std::make_unique<ParamProc>() );
    r.apc.connected();

    r.press( Apc40::Play );
    CHECK( e.isPlaying() );
    r.press( Apc40::Play );
    CHECK( !e.isPlaying() );
    r.press( Apc40::Metronome );
    CHECK( e.metronome() );
    r.press( Apc40::Record );
    CHECK( r.takes == 1 );
    const double bpm = e.tempo();
    r.cc( Apc40::TempoKnob, 3 );
    CHECK( std::abs( e.tempo() - ( bpm + 3 ) ) < 0.01 );
    r.cc( Apc40::TempoKnob, 127 );
    CHECK( std::abs( e.tempo() - ( bpm + 2 ) ) < 0.01 );
    r.press( Apc40::NudgeDown );
    CHECK( std::abs( e.tempo() - ( bpm + 1 ) ) < 0.01 );

    // right knobs = the instrument's settings
    r.cc( Apc40::DeviceKnob + 2, 127 );
    auto* inst = e.processor( t, InstrumentSlot );
    CHECK( inst->getParameters()[2]->getValue() > 0.99f );
    r.apc.refresh();
    CHECK( r.ccSent( Apc40::DeviceRing ) == 2 );
    CHECK( r.light( Apc40::DeviceButton + 3 ) == 127 ); // there's a second bank
    r.press( Apc40::DeviceButton + 3 );                 // next bank: settings 9-16
    r.cc( Apc40::DeviceKnob + 1, 127 );
    CHECK( inst->getParameters()[9]->getValue() > 0.99f );
    r.apc.refresh();
    CHECK( r.ccSent( Apc40::DeviceRing + 4 ) == 0 );     // only 12 settings
    r.press( Apc40::DeviceButton + 1 );                 // next device: the effect in slot 2
    CHECK( r.apc.deviceSlot() == 1 && r.apc.deviceBank() == 0 );
    r.cc( Apc40::DeviceKnob + 0, 127 );
    CHECK( e.processor( t, 1 )->getParameters()[0]->getValue() > 0.99f );
    r.press( Apc40::DeviceButton + 4 );                 // device on / off
    CHECK( e.bypass( t, 1 ) );
    r.apc.refresh();
    CHECK( r.light( Apc40::DeviceButton + 4 ) == 0 );
    r.press( Apc40::DeviceButton + 0 );
    CHECK( r.apc.deviceSlot() == InstrumentSlot );

    // the APC's notes never reach the instrument: only User-mode knobs do
    r.press( Apc40::User );
    r.cc( Apc40::TrackKnob + 0, 99 );
    r.apc.refresh();
    CHECK( r.ccSent( Apc40::TrackRing ) == 1 );
    r.apc.lightsOff();
    CHECK( r.light( Apc40::Select, 1 ) == 0 );
    std::cout << "transport + devices: ok" << std::endl;
}

static void colours()
{
    CHECK( Apc40::paletteIndex( juce::Colour( 0xffff0000 ) ) == 5 || Apc40::paletteIndex( juce::Colour( 0xffff0000 ) ) == 72 );
    CHECK( Apc40::paletteIndex( juce::Colours::black ) == 0 );
    for( int i = 0; i < 12; ++i ) CHECK( Apc40::paletteIndex( defaultTrackColour( i ) ) > 0 );
    std::cout << "colours: ok" << std::endl;
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    hello();
    padsAndScenes();
    mixerAndBox();
    transportAndDevices();
    colours();
    std::cout << ( failures == 0 ? "ALL PASSED" : "FAILURES: " + std::to_string( failures ) ) << std::endl;
    return failures == 0 ? 0 : 1;
}
