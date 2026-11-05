// Plays every sound through the plugin (no host, no screen) and checks it makes sound and goes
// quiet; checks the three MIDI channels (upper, lower, pedals), the mod wheel and pedal as rotary
// switch, percussion single trigger, pitch bend, MIDI learn and that a saved session restores.
// Build with -DOBZ_BUILD_TESTS=ON, then run OpenBeatzTonewheelTest [--screenshot file.png W H [page]].
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginEditor.h"
#include "PluginProcessor.h"

namespace organ = openbeat::organ;

static void run( OrganProcessor& proc, juce::MidiBuffer& midi, int blocks, std::function<void( const juce::AudioBuffer<float>& )> each = {} )
{
    juce::AudioBuffer<float> buf( 2, 256 );
    for( int b = 0; b < blocks; ++b )
    {
        proc.processBlock( buf, midi );
        midi.clear();
        if( each ) each( buf );
    }
}

static float peakOf( OrganProcessor& proc, juce::MidiBuffer& midi, int blocks )
{
    float peak = 0;
    run( proc, midi, blocks, [&]( auto& buf ) { peak = std::max( peak, buf.getMagnitude( 0, 256 ) ); } );
    return peak;
}

static bool playPhrase( OrganProcessor& proc, const juce::String& label )
{
    float peak = 0, tail = 0;
    bool  finite = true;
    juce::MidiBuffer midi;
    for( int n : { 48, 52, 55, 60 } ) midi.addEvent( juce::MidiMessage::noteOn( 1, n, (juce::uint8)100 ), 10 );
    midi.addEvent( juce::MidiMessage::noteOn( 3, 36, (juce::uint8)100 ), 10 );
    run( proc, midi, 48000 / 256, [&]( auto& buf ) { const float m = buf.getMagnitude( 0, 256 ); finite &= std::isfinite( m ); peak = std::max( peak, m ); } );
    for( int n : { 48, 52, 55, 60 } ) midi.addEvent( juce::MidiMessage::noteOff( 1, n ), 0 );
    midi.addEvent( juce::MidiMessage::noteOff( 3, 36 ), 0 );
    run( proc, midi, 48000 * 4 / 256, [&]( auto& buf ) { tail = buf.getMagnitude( 0, 256 ); } );
    const bool ok = finite && peak > 0.05f && peak <= 1.0f && tail < 0.01f;
    std::printf( "%-24s peak %.3f  tail %.5f  %s\n", label.toRawUTF8(), peak, tail, ok ? "ok" : "FAIL" );
    return ok;
}

static void setParam( OrganProcessor& proc, int p, float v ) { proc.setParamValue( p, v ); }

int main( int argc, char** argv )
{
    juce::ScopedJuceInitialiser_GUI init;
    OrganProcessor proc;

    // --screenshot file.png [width height [page]]: draw the screen to a picture and stop.
    if( argc > 2 && juce::String( argv[1] ) == "--screenshot" )
    {
        if( argc > 5 && juce::String( argv[5] ) == "learn" ) proc.setLearnTarget( organ::U8 );
        std::unique_ptr<juce::AudioProcessorEditor> ed( proc.createEditor() );
        ed->setSize( argc > 4 ? atoi( argv[3] ) : 1024, argc > 4 ? atoi( argv[4] ) : 700 );
        if( argc > 5 )
            if( auto* oe = dynamic_cast<OrganEditor*>( ed.get() ) )
            {
                const juce::String what( argv[5] );
                for( auto* c : oe->getChildren() )
                    if( auto* b = dynamic_cast<juce::TextButton*>( c ) )
                        if( ( what == "voice" && b->getButtonText() == "Voice" ) || ( what == "learn" && b->getButtonText() == "MIDI Learn" ) )
                        { if( what == "learn" ) b->setToggleState( true, juce::dontSendNotification ); b->onClick(); }

            }
        auto img = ed->createComponentSnapshot( ed->getLocalBounds(), true, 2.f );
        juce::File out( juce::File::getCurrentWorkingDirectory().getChildFile( argv[2] ) );
        out.deleteFile();
        juce::FileOutputStream os( out );
        juce::PNGImageFormat().writeImageToStream( img, os );
        return 0;
    }

    proc.setPlayConfigDetails( 0, 2, 48000.0, 256 );
    proc.prepareToPlay( 48000.0, 256 );

    int failures = 0;
    for( int i = 0; i < proc.getNumPrograms(); ++i )
    {
        proc.setCurrentProgram( i );
        failures += playPhrase( proc, proc.getProgramName( i ) ) ? 0 : 1;
    }
    auto check = [&]( bool ok, const char* what ) {
        std::printf( "%-48s %s\n", what, ok ? "ok" : "FAIL" );
        failures += ok ? 0 : 1;
    };

    // Each manual answers on its own channel: upper drawbars off -> channel 1 silent, lower still plays.
    {
        proc.setCurrentProgram( 0 );
        for( int i = organ::U16; i <= organ::U1; ++i ) setParam( proc, i, 0.f );
        setParam( proc, organ::PercOn, 0.f );
        juce::MidiBuffer midi;
        run( proc, midi, 200 );
        midi.addEvent( juce::MidiMessage::noteOn( 1, 60, (juce::uint8)100 ), 0 );
        const float upper = peakOf( proc, midi, 60 );
        midi.addEvent( juce::MidiMessage::noteOff( 1, 60 ), 0 );
        run( proc, midi, 200 );
        midi.addEvent( juce::MidiMessage::noteOn( 2, 60, (juce::uint8)100 ), 0 );
        const float lower = peakOf( proc, midi, 60 );
        midi.addEvent( juce::MidiMessage::noteOff( 2, 60 ), 0 );
        midi.addEvent( juce::MidiMessage::noteOn( 3, 36, (juce::uint8)100 ), 0 );
        const float pedal = peakOf( proc, midi, 60 );
        midi.addEvent( juce::MidiMessage::noteOff( 3, 36 ), 0 );
        run( proc, midi, 200 );
        check( upper < 0.005f && lower > 0.05f && pedal > 0.05f, "channels: 1 upper / 2 lower / 3 pedals" );
    }

    // Mod wheel and sustain pedal flip the rotary speed; the rotors follow.
    {
        proc.setCurrentProgram( 0 );
        juce::MidiBuffer midi;
        midi.addEvent( juce::MidiMessage::controllerEvent( 1, 1, 127 ), 0 );
        run( proc, midi, 48000 * 2 / 256 );
        const bool fast = (int)proc.getParamValue( organ::Speed ) == organ::SpeedFast && proc.hornHz.load() > 5.f;
        midi.addEvent( juce::MidiMessage::controllerEvent( 1, 1, 0 ), 0 );
        run( proc, midi, 4 );
        const bool slow = (int)proc.getParamValue( organ::Speed ) == organ::SpeedSlow;
        midi.addEvent( juce::MidiMessage::controllerEvent( 1, 64, 127 ), 0 );
        run( proc, midi, 4 );
        const bool pedalFast = (int)proc.getParamValue( organ::Speed ) == organ::SpeedFast;
        midi.addEvent( juce::MidiMessage::controllerEvent( 1, 64, 0 ), 0 );
        midi.addEvent( juce::MidiMessage::controllerEvent( 1, 64, 127 ), 10 );
        run( proc, midi, 4 );
        const bool pedalSlow = (int)proc.getParamValue( organ::Speed ) == organ::SpeedSlow;
        check( fast && slow && pedalFast && pedalSlow, "mod wheel and pedal switch the rotary" );
    }

    // Percussion: single trigger. A second key held legato does not strike again.
    {
        proc.setCurrentProgram( 0 );
        for( int i = organ::U16; i <= organ::U1; ++i ) setParam( proc, i, 0.f );
        setParam( proc, organ::PercOn, 1.f );
        setParam( proc, organ::Rotary, 0.f );
        setParam( proc, organ::Drive, 0.f );
        juce::MidiBuffer midi;
        run( proc, midi, 300 );
        midi.addEvent( juce::MidiMessage::noteOn( 1, 60, (juce::uint8)100 ), 0 );
        const float first = peakOf( proc, midi, 20 );
        run( proc, midi, 200 );
        midi.addEvent( juce::MidiMessage::noteOn( 1, 64, (juce::uint8)100 ), 0 );
        const float legato = peakOf( proc, midi, 20 );
        midi.addEvent( juce::MidiMessage::noteOff( 1, 60 ), 0 );
        midi.addEvent( juce::MidiMessage::noteOff( 1, 64 ), 0 );
        run( proc, midi, 100 );
        midi.addEvent( juce::MidiMessage::noteOn( 1, 64, (juce::uint8)100 ), 0 );
        const float again = peakOf( proc, midi, 20 );
        midi.addEvent( juce::MidiMessage::noteOff( 1, 64 ), 0 );
        run( proc, midi, 200 );
        std::printf( "  perc first %.3f legato %.3f detached %.3f\n", first, legato, again );
        check( first > 0.05f && legato < first * 0.2f && again > 0.05f, "percussion single trigger" );
    }

    // Pitch bend bends the whole generator: +2 semitones is ~12% higher.
    {
        proc.setCurrentProgram( 0 );
        for( int i = organ::U16; i <= organ::U1; ++i ) setParam( proc, i, i == organ::U8 ? 8.f : 0.f );
        setParam( proc, organ::PercOn, 0.f );
        setParam( proc, organ::Rotary, 0.f );
        setParam( proc, organ::VibUpper, 0.f );
        setParam( proc, organ::BendRange, 2.f ); // +/-2
        auto crossings = [&]( int bend ) {
            juce::MidiBuffer midi;
            midi.addEvent( juce::MidiMessage::pitchWheel( 1, bend ), 0 );
            midi.addEvent( juce::MidiMessage::noteOn( 1, 69, (juce::uint8)100 ), 0 );
            run( proc, midi, 40 );
            int   n = 0;
            float prev = 0;
            run( proc, midi, 188, [&]( auto& buf ) {
                const float* d = buf.getReadPointer( 0 );
                for( int i = 0; i < 256; ++i ) { if( prev < 0 && d[i] >= 0 ) ++n; prev = d[i]; }
            } );
            midi.addEvent( juce::MidiMessage::noteOff( 1, 69 ), 0 );
            run( proc, midi, 100 );
            return n;
        };
        const int a = crossings( 8192 ), b = crossings( 16383 );
        std::printf( "  bend: %d -> %d crossings/s\n", a, b );
        check( a > 430 && a < 450 && b > 485 && b < 505, "pitch bend" );
        juce::MidiBuffer midi;
        midi.addEvent( juce::MidiMessage::pitchWheel( 1, 8192 ), 0 );
        run( proc, midi, 4 );
    }

    // MIDI learn: learn CC 21 to the lower 8' drawbar; then CC 21 moves it.
    {
        proc.setLearnTarget( organ::L8 );
        juce::MidiBuffer midi;
        midi.addEvent( juce::MidiMessage::controllerEvent( 1, 21, 10 ), 0 );
        run( proc, midi, 1 );
        midi.addEvent( juce::MidiMessage::controllerEvent( 1, 21, 0 ), 0 );
        run( proc, midi, 1 );
        const bool zero = proc.getParamValue( organ::L8 ) < 0.5f;
        midi.addEvent( juce::MidiMessage::controllerEvent( 1, 21, 127 ), 0 );
        run( proc, midi, 1 );
        check( proc.getCC( organ::L8 ) == 21 && zero && proc.getParamValue( organ::L8 ) > 7.5f, "MIDI learn" );
    }

    // Saved session restores settings, sound and the MIDI map.
    {
        proc.setCurrentProgram( 4 );
        setParam( proc, organ::U4, 3.f );
        juce::MemoryBlock state;
        proc.getStateInformation( state );
        OrganProcessor other;
        other.setStateInformation( state.getData(), (int)state.getSize() );
        check( other.getCurrentProgram() == 4 && (int)other.getParamValue( organ::U4 ) == 3 && other.getCC( organ::L8 ) == 21,
               "save and restore" );
    }

    std::printf( failures ? "%d FAILED\n" : "all ok\n", failures );
    return failures ? 1 : 0;
}
