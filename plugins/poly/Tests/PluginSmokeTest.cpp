// Plays every sound through the plugin (no host, no screen) and checks it makes sound and goes
// quiet; checks chords, voice stealing, the sustain pedal, pitch bend, MIDI learn and that a saved
// session restores.
// Build with -DOBZ_BUILD_TESTS=ON, then run OpenBeatzPolyTest.
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginProcessor.h"

namespace poly = openbeat::poly;

static void run( PolyProcessor& proc, juce::MidiBuffer& midi, int blocks, std::function<void( const juce::AudioBuffer<float>& )> each = {} )
{
    juce::AudioBuffer<float> buf( 2, 256 );
    for( int b = 0; b < blocks; ++b )
    {
        proc.processBlock( buf, midi );
        midi.clear();
        if( each ) each( buf );
    }
}

static bool playPhrase( PolyProcessor& proc, const juce::String& label )
{
    float peak = 0, tail = 0;
    bool  finite = true;
    juce::MidiBuffer midi;
    for( int n : { 50, 57, 60, 64 } ) midi.addEvent( juce::MidiMessage::noteOn( 1, n, (juce::uint8)110 ), 10 );
    run( proc, midi, 48000 / 256, [&]( auto& buf ) { const float m = buf.getMagnitude( 0, 256 ); finite &= std::isfinite( m ); peak = std::max( peak, m ); } );
    midi.addEvent( juce::MidiMessage::noteOn( 1, 67, (juce::uint8)90 ), 0 );
    for( int n : { 50, 57, 60, 64 } ) midi.addEvent( juce::MidiMessage::noteOff( 1, n ), 100 );
    run( proc, midi, 48000 / 512, [&]( auto& buf ) { finite &= std::isfinite( buf.getMagnitude( 0, 256 ) ); } );
    midi.addEvent( juce::MidiMessage::noteOff( 1, 67 ), 0 );
    run( proc, midi, 48000 * 8 / 256, [&]( auto& buf ) { tail = buf.getMagnitude( 0, 256 ); } );
    const bool ok = finite && peak > 0.02f && peak <= 1.0f && tail < 0.01f;
    std::printf( "%-28s peak %.3f  tail %.5f  %s\n", label.toRawUTF8(), peak, tail, ok ? "ok" : "FAIL" );
    return ok;
}

static void setParam( PolyProcessor& proc, int p, float v )
{
    auto* param = proc.params.getParameter( PolyProcessor::paramId( p ) );
    param->setValueNotifyingHost( param->convertTo0to1( v ) );
}

int main( int argc, char** argv )
{
    juce::ScopedJuceInitialiser_GUI init;
    PolyProcessor proc;

    // --screenshot file.png [width height]: draw the screen to a picture and stop.
    if( argc > 2 && juce::String( argv[1] ) == "--screenshot" )
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed( proc.createEditor() );
        ed->setSize( argc > 4 ? atoi( argv[3] ) : 1024, argc > 4 ? atoi( argv[4] ) : 700 );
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

    // Many fast notes (more than there are voices) with the pedal down: voices get reused, nothing breaks,
    // and the pedal holds the sound until it is lifted.
    {
        proc.setCurrentProgram( 0 );
        juce::MidiBuffer midi;
        midi.addEvent( juce::MidiMessage::controllerEvent( 1, 64, 127 ), 0 );
        bool  finite = true;
        float peak = 0, held = 0, after = 0;
        for( int i = 0; i < 24; ++i )
        {
            midi.addEvent( juce::MidiMessage::noteOn( 1, 40 + i * 2, (juce::uint8)( 60 + i * 2 ) ), 0 );
            midi.addEvent( juce::MidiMessage::noteOff( 1, 40 + i * 2 ), 200 );
            run( proc, midi, 4, [&]( auto& buf ) { const float m = buf.getMagnitude( 0, 256 ); finite &= std::isfinite( m ); peak = std::max( peak, m ); } );
        }
        run( proc, midi, 20, [&]( auto& buf ) { held = buf.getMagnitude( 0, 256 ); } );
        midi.addEvent( juce::MidiMessage::controllerEvent( 1, 64, 0 ), 0 );
        run( proc, midi, 48000 * 4 / 256, [&]( auto& buf ) { after = buf.getMagnitude( 0, 256 ); } );
        const bool ok = finite && peak <= 1.0f && held > 0.01f && after < 0.01f;
        std::printf( "voice stealing + sustain %s (held %.3f, after %.5f)\n", ok ? "ok" : "FAIL", held, after );
        failures += ok ? 0 : 1;
    }

    // Pitch bend at +/-12 (index 5): full bend up is an octave higher.
    {
        proc.setCurrentProgram( 0 );
        setParam( proc, poly::SawOn, 0.f );
        setParam( proc, poly::PulseOn, 0.f );
        setParam( proc, poly::SubLevel, 1.f );
        setParam( proc, poly::Cutoff, 0.45f );
        setParam( proc, poly::Chorus, 0.f );
        setParam( proc, poly::Wow, 0.f );
        setParam( proc, poly::Glide, 0.f );
        setParam( proc, poly::Sustain, 1.f );
        setParam( proc, poly::BendRange, 5.f );
        auto crossings = [&]( int bendValue ) {
            juce::MidiBuffer midi;
            midi.addEvent( juce::MidiMessage::pitchWheel( 1, bendValue ), 0 );
            midi.addEvent( juce::MidiMessage::noteOn( 1, 57, (juce::uint8)100 ), 0 );
            int   zc = 0, b = 0;
            float prev = 0;
            run( proc, midi, 60, [&]( auto& buf ) {
                if( b++ >= 20 )
                    for( int i = 0; i < 256; ++i ) { const float x = buf.getSample( 0, i ); zc += ( x > 0 ) != ( prev > 0 ); prev = x; }
            } );
            midi.addEvent( juce::MidiMessage::noteOff( 1, 57 ), 0 );
            run( proc, midi, 400 );
            return zc;
        };
        const int flat = crossings( 8192 ), up = crossings( 16383 );
        const bool ok = up > flat * 1.9 && up < flat * 2.1;
        std::printf( "pitch bend %s (%d -> %d crossings)\n", ok ? "ok" : "FAIL", flat, up );
        failures += ok ? 0 : 1;
        juce::MidiBuffer reset;
        reset.addEvent( juce::MidiMessage::pitchWheel( 1, 8192 ), 0 );
        run( proc, reset, 1 );
    }

    // MIDI learn: pick Freq (cutoff), move CC 20, then CC 20 drives it (and no longer its old CC 70).
    auto sendCC = [&]( int cc, int v ) {
        juce::MidiBuffer midi;
        midi.addEvent( juce::MidiMessage::controllerEvent( 1, cc, v ), 0 );
        run( proc, midi, 1 );
    };
    {
        proc.setLearnTarget( poly::Cutoff );
        sendCC( 20, 10 );
        sendCC( 20, 127 );
        const float cut = proc.params.getRawParameterValue( "cutoff" )->load();
        sendCC( 70, 0 );
        const float cutAfterOld = proc.params.getRawParameterValue( "cutoff" )->load();
        const bool  ok = proc.getCC( poly::Cutoff ) == 20 && proc.getLearnTarget() == -1 && cut > 0.99f && cutAfterOld > 0.99f;
        std::printf( "midi learn %s\n", ok ? "ok" : "FAIL" );
        failures += ok ? 0 : 1;

        // A switch can be learned too, and learning a CC already in use moves it.
        proc.setLearnTarget( poly::WheelMode );
        sendCC( 71, 127 ); // 71 was Resonance
        sendCC( 71, 127 );
        const bool moveOk = proc.getCC( poly::WheelMode ) == 71 && proc.getCC( poly::Resonance ) == -1
                            && juce::roundToInt( proc.params.getRawParameterValue( "wheel" )->load() ) == 3;
        std::printf( "midi learn switch %s\n", moveOk ? "ok" : "FAIL" );
        failures += moveOk ? 0 : 1;
    }

    // Save/restore keeps the knobs, the chosen sound and the MIDI map.
    proc.setCurrentProgram( 3 );
    proc.params.getParameter( "age" )->setValueNotifyingHost( 0.8f );
    juce::MemoryBlock state;
    proc.getStateInformation( state );

    PolyProcessor other;
    other.setStateInformation( state.getData(), (int)state.getSize() );
    const bool restored = other.getCurrentProgram() == 3
                          && std::abs( other.params.getRawParameterValue( "age" )->load() - 0.8f ) < 1e-4f
                          && other.getCC( poly::Cutoff ) == 20 && other.getCC( poly::WheelMode ) == 71
                          && other.getCC( poly::EnvAmount ) == 72;
    std::printf( "state restore %s\n", restored ? "ok" : "FAIL" );
    failures += restored ? 0 : 1;

    std::printf( failures ? "%d FAILED\n" : "all ok\n", failures );
    return failures == 0 ? 0 : 1;
}
