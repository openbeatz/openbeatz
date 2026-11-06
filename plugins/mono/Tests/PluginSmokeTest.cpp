// Plays every sound through the plugin (no host, no screen) and checks it makes sound and goes
// quiet; checks pitch bend, glide, MIDI learn and that a saved session restores.
// Build with -DOBZ_BUILD_TESTS=ON, then run OpenBeatzMonoTest.
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginProcessor.h"

namespace mono = openbeat::mono;

static void run( MonoProcessor& proc, juce::MidiBuffer& midi, int blocks, std::function<void( const juce::AudioBuffer<float>& )> each = {} )
{
    juce::AudioBuffer<float> buf( 2, 256 );
    for( int b = 0; b < blocks; ++b )
    {
        proc.processBlock( buf, midi );
        midi.clear();
        if( each ) each( buf );
    }
}

static bool playPhrase( MonoProcessor& proc, const juce::String& label )
{
    float peak = 0, tail = 0;
    bool  finite = true;
    juce::MidiBuffer midi;
    midi.addEvent( juce::MidiMessage::noteOn( 1, 48, (juce::uint8)110 ), 10 );
    int b = 0;
    run( proc, midi, 48000 / 256, [&]( auto& buf ) { const float m = buf.getMagnitude( 0, 256 ); finite &= std::isfinite( m ); peak = std::max( peak, m ); ++b; } );
    midi.addEvent( juce::MidiMessage::noteOn( 1, 55, (juce::uint8)90 ), 0 );  // legato step
    midi.addEvent( juce::MidiMessage::noteOff( 1, 48 ), 100 );
    run( proc, midi, 48000 / 512 );
    midi.addEvent( juce::MidiMessage::noteOff( 1, 55 ), 0 );
    run( proc, midi, 48000 * 6 / 256, [&]( auto& buf ) { tail = buf.getMagnitude( 0, 256 ); } );
    const bool ok = finite && peak > 0.02f && peak <= 1.0f && tail < 0.01f;
    std::printf( "%-26s peak %.3f  tail %.5f  %s\n", label.toRawUTF8(), peak, tail, ok ? "ok" : "FAIL" );
    return ok;
}

static void setParam( MonoProcessor& proc, int p, float v )
{
    auto* param = proc.params.getParameter( MonoProcessor::paramId( p ) );
    param->setValueNotifyingHost( param->convertTo0to1( v ) );
}

int main( int argc, char** argv )
{
    juce::ScopedJuceInitialiser_GUI init;
    MonoProcessor proc;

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

    // Pitch bend: a pure sine at +/-12 (index 5), full bend up is an octave higher.
    {
        proc.setCurrentProgram( 6 ); // Long 808 Sustain (a sine)
        setParam( proc, mono::Punch, 0.f );
        setParam( proc, mono::Glide, 0.f );
        setParam( proc, mono::BendRange, 5.f );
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

    // MIDI learn: pick Cutoff, move CC 20, then CC 20 drives Cutoff (and no longer its old CC 70).
    auto sendCC = [&]( int cc, int v ) {
        juce::MidiBuffer midi;
        midi.addEvent( juce::MidiMessage::controllerEvent( 1, cc, v ), 0 );
        run( proc, midi, 1 );
    };
    {
        proc.setLearnTarget( mono::Cutoff );
        sendCC( 20, 10 );
        sendCC( 20, 127 );
        const float cut = proc.params.getRawParameterValue( "cutoff" )->load();
        sendCC( 70, 0 );
        const float cutAfterOld = proc.params.getRawParameterValue( "cutoff" )->load();
        const bool  ok = proc.getCC( mono::Cutoff ) == 20 && proc.getLearnTarget() == -1 && cut > 0.99f && cutAfterOld > 0.99f;
        std::printf( "midi learn %s\n", ok ? "ok" : "FAIL" );
        failures += ok ? 0 : 1;

        // A switch can be learned too, and learning a CC already in use moves it.
        proc.setLearnTarget( mono::WheelMode );
        sendCC( 71, 127 ); // 71 was Emphasis
        sendCC( 71, 127 );
        const bool moveOk = proc.getCC( mono::WheelMode ) == 71 && proc.getCC( mono::Resonance ) == -1
                            && juce::roundToInt( proc.params.getRawParameterValue( "wheel" )->load() ) == 3;
        std::printf( "midi learn switch %s\n", moveOk ? "ok" : "FAIL" );
        failures += moveOk ? 0 : 1;
    }

    // Save/restore keeps the knobs, the chosen sound and the MIDI map.
    proc.setCurrentProgram( 3 );
    proc.params.getParameter( "drift" )->setValueNotifyingHost( 0.8f );
    juce::MemoryBlock state;
    proc.getStateInformation( state );

    MonoProcessor other;
    other.setStateInformation( state.getData(), (int)state.getSize() );
    const bool restored = other.getCurrentProgram() == 3
                          && std::abs( other.params.getRawParameterValue( "drift" )->load() - 0.8f ) < 1e-4f
                          && other.getCC( mono::Cutoff ) == 20 && other.getCC( mono::WheelMode ) == 71
                          && other.getCC( mono::EnvAmount ) == 72;
    std::printf( "state restore %s\n", restored ? "ok" : "FAIL" );
    failures += restored ? 0 : 1;

    std::printf( failures ? "%d FAILED\n" : "all ok\n", failures );
    return failures == 0 ? 0 : 1;
}
