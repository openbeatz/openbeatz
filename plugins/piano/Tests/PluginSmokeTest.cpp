// Plays every sound through the plugin (no host, no screen) and checks it makes sound, stays in range
// and goes quiet; checks dampers, the sustain pedal, pitch bend, MIDI learn and that a saved session
// restores. Needs the recordings: set OBZ_PIANO_BANK=/path/to/piano.obzpiano.
// Build with -DOBZ_BUILD_TESTS=ON, then run OpenBeatzPianoTest [--screenshot file.png W H [learn]].
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginEditor.h"
#include "PluginProcessor.h"

namespace pn = obz::piano;

static void run( PianoProcessor& proc, juce::MidiBuffer& midi, int blocks, std::function<void( const juce::AudioBuffer<float>& )> each = {} )
{
    juce::AudioBuffer<float> buf( 2, 256 );
    for( int b = 0; b < blocks; ++b )
    {
        proc.processBlock( buf, midi );
        midi.clear();
        if( each ) each( buf );
    }
}

static bool playPhrase( PianoProcessor& proc, const juce::String& label )
{
    float peak = 0, tail = 0;
    bool  finite = true;
    juce::MidiBuffer midi;
    for( int n : { 48, 52, 55, 60, 64 } ) midi.addEvent( juce::MidiMessage::noteOn( 1, n, (juce::uint8)100 ), 10 );
    run( proc, midi, 48000 / 256, [&]( auto& buf ) { const float m = buf.getMagnitude( 0, 256 ); finite &= std::isfinite( m ); peak = std::max( peak, m ); } );
    for( int n : { 48, 52, 55, 60, 64 } ) midi.addEvent( juce::MidiMessage::noteOff( 1, n ), 0 );
    run( proc, midi, 48000 * 4 / 256, [&]( auto& buf ) { tail = buf.getMagnitude( 0, 256 ); } );
    const bool ok = finite && peak > 0.05f && peak <= 1.0f && tail < 0.003f;
    std::printf( "%-18s peak %.3f  tail %.5f  %s\n", label.toRawUTF8(), peak, tail, ok ? "ok" : "FAIL" );
    return ok;
}

int main( int argc, char** argv )
{
    juce::ScopedJuceInitialiser_GUI init;
    PianoProcessor proc;

    // --screenshot file.png [width height [learn]]: draw the screen to a picture and stop.
    if( argc > 2 && juce::String( argv[1] ) == "--screenshot" )
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed( proc.createEditor() );
        ed->setSize( argc > 4 ? atoi( argv[3] ) : 1024, argc > 4 ? atoi( argv[4] ) : 640 );
        if( argc > 5 && juce::String( argv[5] ) == "learn" )
            for( auto* c : ed->getChildren() )
                if( auto* b = dynamic_cast<juce::TextButton*>( c ) )
                    if( b->getButtonText() == "MIDI Learn" ) { b->setToggleState( true, juce::dontSendNotification ); b->onClick(); proc.setLearnTarget( pn::Felt ); }
        auto img = ed->createComponentSnapshot( ed->getLocalBounds(), true, 2.f );
        juce::File out( juce::File::getCurrentWorkingDirectory().getChildFile( argv[2] ) );
        out.deleteFile();
        juce::FileOutputStream os( out );
        juce::PNGImageFormat().writeImageToStream( img, os );
        return 0;
    }

    if( !proc.hasBank() )
    {
        std::printf( "No piano bank found: set OBZ_PIANO_BANK=/path/to/piano.obzpiano\n" );
        return 1;
    }

    proc.setPlayConfigDetails( 0, 2, 48000.0, 256 );
    proc.prepareToPlay( 48000.0, 256 );

    int failures = 0;
    for( int p = 0; p < proc.getNumPrograms(); ++p )
    {
        proc.setCurrentProgram( p );
        failures += playPhrase( proc, proc.getProgramName( p ) ) ? 0 : 1;
    }

    // dampers: a released key stops within a second; with the pedal down it keeps ringing
    {
        proc.setCurrentProgram( 0 );
        proc.params.getParameter( "room" )->setValueNotifyingHost( 0.f );
        auto level = [&]( bool pedal ) {
            juce::MidiBuffer midi;
            if( pedal ) midi.addEvent( juce::MidiMessage::controllerEvent( 1, 64, 127 ), 0 );
            midi.addEvent( juce::MidiMessage::noteOn( 1, 48, (juce::uint8)100 ), 1 );
            run( proc, midi, 48000 / 2 / 256 );
            midi.addEvent( juce::MidiMessage::noteOff( 1, 48 ), 0 );
            float l = 0;
            run( proc, midi, 48000 / 256 );
            run( proc, midi, 8, [&]( auto& buf ) { l = std::max( l, buf.getMagnitude( 0, 256 ) ); } );
            midi.addEvent( juce::MidiMessage::controllerEvent( 1, 64, 0 ), 0 );
            run( proc, midi, 48000 * 3 / 256 );
            return l;
        };
        const float free = level( false ), held = level( true );
        const bool  ok   = free < 0.002f && held > 0.01f;
        std::printf( "dampers / pedal     released %.5f  held %.4f  %s\n", free, held, ok ? "ok" : "FAIL" );
        failures += ok ? 0 : 1;
    }

    // pitch bend moves the pitch (zero crossings of a held note)
    {
        auto crossings = [&]( int bend ) {
            juce::MidiBuffer midi;
            midi.addEvent( juce::MidiMessage::pitchWheel( 1, bend ), 0 );
            midi.addEvent( juce::MidiMessage::noteOn( 1, 69, (juce::uint8)90 ), 1 );
            int   c = 0;
            float last = 0, z1 = 0, z2 = 0, z3 = 0;
            const float a = 1.f - std::exp( -6.2831853f * 500.f / 48000.f ); // keep the fundamental only
            run( proc, midi, 20 );
            run( proc, midi, 80, [&]( auto& buf ) {
                for( int i = 0; i < 256; ++i )
                {
                    z1 += a * ( buf.getSample( 0, i ) - z1 ), z2 += a * ( z1 - z2 ), z3 += a * ( z2 - z3 );
                    c += ( last < 0 && z3 >= 0 ) ? 1 : 0;
                    last = z3;
                }
            } );
            midi.addEvent( juce::MidiMessage::noteOff( 1, 69 ), 0 );
            midi.addEvent( juce::MidiMessage::pitchWheel( 1, 8192 ), 0 );
            run( proc, midi, 48000 * 2 / 256 );
            return c;
        };
        const int plain = crossings( 8192 ), up = crossings( 16383 );
        const bool ok = up > plain * 1.08;
        std::printf( "pitch bend          %d -> %d  %s\n", plain, up, ok ? "ok" : "FAIL" );
        failures += ok ? 0 : 1;
    }

    // MIDI learn and saved sessions
    {
        proc.setLearnTarget( pn::Felt );
        juce::MidiBuffer midi;
        midi.addEvent( juce::MidiMessage::controllerEvent( 1, 21, 100 ), 0 );
        run( proc, midi, 1 );
        midi.addEvent( juce::MidiMessage::controllerEvent( 1, 21, 64 ), 0 );
        run( proc, midi, 1 );
        const float felt = proc.params.getRawParameterValue( "felt" )->load();
        proc.setCurrentProgram( 3 );
        juce::MemoryBlock state;
        proc.getStateInformation( state );
        PianoProcessor other;
        other.setStateInformation( state.getData(), (int)state.getSize() );
        const bool ok = proc.getCC( pn::Felt ) == 21 && std::abs( felt - 64 / 127.f ) < 0.01f && other.getCC( pn::Felt ) == 21
                        && other.getCurrentProgram() == 3
                        && std::abs( other.params.getRawParameterValue( "felt" )->load() - pn::presets()[3].v[pn::Felt] ) < 0.001f;
        std::printf( "MIDI learn / state  %s\n", ok ? "ok" : "FAIL" );
        failures += ok ? 0 : 1;
    }

    std::printf( failures ? "%d FAILED\n" : "all ok\n", failures );
    return failures;
}
