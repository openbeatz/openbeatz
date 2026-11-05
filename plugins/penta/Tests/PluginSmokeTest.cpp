// Plays every sound through the plugin (no host, no screen) and checks it makes sound and goes
// quiet; checks the voice limit, pitch bend, mod wheel, MIDI learn and that a saved session restores.
// Build with -DOBZ_BUILD_TESTS=ON, then run OpenBeatzPentaTest.
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginProcessor.h"

namespace penta = openbeat::penta;

static void run( PentaProcessor& proc, juce::MidiBuffer& midi, int blocks, std::function<void( const juce::AudioBuffer<float>& )> each = {} )
{
    juce::AudioBuffer<float> buf( 2, 256 );
    for( int b = 0; b < blocks; ++b )
    {
        proc.processBlock( buf, midi );
        midi.clear();
        if( each ) each( buf );
    }
}

static bool playPhrase( PentaProcessor& proc, const juce::String& label )
{
    float peak = 0, tail = 0;
    bool  finite = true;
    juce::MidiBuffer midi;
    for( int n : { 50, 53, 60, 64, 69 } ) midi.addEvent( juce::MidiMessage::noteOn( 1, n, (juce::uint8)105 ), 10 );
    auto watch = [&]( auto& buf ) {
        const float m = juce::jmax( buf.getMagnitude( 0, 0, 256 ), buf.getMagnitude( 1, 0, 256 ) );
        finite &= std::isfinite( m );
        peak = std::max( peak, m );
    };
    run( proc, midi, 48000 / 256, watch );
    for( int n : { 50, 53, 60, 64, 69 } ) midi.addEvent( juce::MidiMessage::noteOff( 1, n ), 0 );
    for( int n : { 43, 53, 59, 64 } ) midi.addEvent( juce::MidiMessage::noteOn( 1, n, (juce::uint8)90 ), 5 );
    run( proc, midi, 48000 / 256, watch );
    for( int n : { 43, 53, 59, 64 } ) midi.addEvent( juce::MidiMessage::noteOff( 1, n ), 0 );
    run( proc, midi, 48000 * 9 / 256, [&]( auto& buf ) { tail = juce::jmax( buf.getMagnitude( 0, 0, 256 ), buf.getMagnitude( 1, 0, 256 ) ); } );
    const bool ok = finite && peak > 0.02f && peak <= 1.0f && tail < 0.01f && proc.activeVoices() == 0;
    std::printf( "%-24s peak %.3f  tail %.5f  %s\n", label.toRawUTF8(), peak, tail, ok ? "ok" : "FAIL" );
    return ok;
}

static void setParam( PentaProcessor& proc, int p, float v )
{
    auto* param = proc.params.getParameter( PentaProcessor::paramId( p ) );
    param->setValueNotifyingHost( param->convertTo0to1( v ) );
}

int main( int argc, char** argv )
{
    juce::ScopedJuceInitialiser_GUI init;
    PentaProcessor proc;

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

    auto setClean = [&] { // one plain saw, filter tracking the key, no effects: close to a sine
        proc.setCurrentProgram( 0 );
        for( auto [p, v] : std::initializer_list<std::pair<int, float>>{
                 { penta::AShape, (float)penta::ASaw }, { penta::ALevel, 0.8f }, { penta::BLevel, 0.f }, { penta::Noise, 0.f },
                 { penta::ASync, 0.f }, { penta::PmEnv, 0.f }, { penta::PmOscB, 0.f }, { penta::AOct, 1.f },
                 { penta::Cutoff, 0.42f }, { penta::KeyTrack, 1.f }, { penta::Resonance, 0.f }, { penta::FEnvAmount, 0.f },
                 { penta::Drive, 0.f }, { penta::AAttack, 0.f }, { penta::ASustain, 1.f }, { penta::ARelease, 0.2f },
                 { penta::ChorusMode, 0.f }, { penta::Wow, 0.f }, { penta::Crush, 0.f }, { penta::Hiss, 0.f },
                 { penta::SpaceMix, 0.f }, { penta::Vintage, 0.f }, { penta::Glide, 0.f }, { penta::LfoPitch, 0.f },
                 { penta::LfoPw, 0.f }, { penta::LfoFilter, 0.f }, { penta::VoiceMode, 0.f } } )
            setParam( proc, p, v );
    };

    // Voice limit: 10 keys at 5 voices never sound more than 5 voices.
    {
        setClean();
        setParam( proc, penta::Voices, 0.f ); // 5
        juce::MidiBuffer midi;
        for( int k = 0; k < 10; ++k ) midi.addEvent( juce::MidiMessage::noteOn( 1, 48 + k * 2, (juce::uint8)100 ), k );
        run( proc, midi, 20 );
        const int n5 = proc.activeVoices();
        for( int k = 0; k < 10; ++k ) midi.addEvent( juce::MidiMessage::noteOff( 1, 48 + k * 2 ), 0 );
        run( proc, midi, 400 );
        setParam( proc, penta::Voices, 3.f ); // 16
        for( int k = 0; k < 10; ++k ) midi.addEvent( juce::MidiMessage::noteOn( 1, 48 + k * 2, (juce::uint8)100 ), k );
        run( proc, midi, 20 );
        const int n16 = proc.activeVoices();
        for( int k = 0; k < 10; ++k ) midi.addEvent( juce::MidiMessage::noteOff( 1, 48 + k * 2 ), 0 );
        run( proc, midi, 400 );
        const bool ok = n5 == 5 && n16 == 10 && proc.activeVoices() == 0;
        std::printf( "voice limit %s (5 -> %d, 16 -> %d)\n", ok ? "ok" : "FAIL", n5, n16 );
        failures += ok ? 0 : 1;
        setParam( proc, penta::Voices, 1.f );
    }

    // Pitch bend: at +/-12 (index 5), full bend up is an octave higher.
    auto crossings = [&]( int bendValue, int note ) {
        juce::MidiBuffer midi;
        midi.addEvent( juce::MidiMessage::pitchWheel( 1, bendValue ), 0 );
        midi.addEvent( juce::MidiMessage::noteOn( 1, note, (juce::uint8)100 ), 0 );
        int   zc = 0, b = 0;
        float prev = 0;
        run( proc, midi, 60, [&]( auto& buf ) {
            if( b++ >= 20 )
                for( int i = 0; i < 256; ++i ) { const float x = buf.getSample( 0, i ); zc += ( x > 0 ) != ( prev > 0 ); prev = x; }
        } );
        midi.addEvent( juce::MidiMessage::noteOff( 1, note ), 0 );
        midi.addEvent( juce::MidiMessage::pitchWheel( 1, 8192 ), 1 );
        run( proc, midi, 400 );
        return zc;
    };
    {
        setClean();
        setParam( proc, penta::BendRange, 5.f );
        const int flat = crossings( 8192, 57 ), up = crossings( 16383, 57 );
        const bool ok = up > flat * 1.9 && up < flat * 2.1;
        std::printf( "pitch bend %s (%d -> %d crossings)\n", ok ? "ok" : "FAIL", flat, up );
        failures += ok ? 0 : 1;
        setParam( proc, penta::BendRange, 1.f );
    }

    // Mod wheel: in Tremolo mode, wheel up makes the level move; wheel down leaves it steady.
    {
        setClean();
        setParam( proc, penta::WheelMode, (float)penta::WheelTremolo );
        setParam( proc, penta::WheelDepth, 1.f );
        setParam( proc, penta::LfoRate, 0.6f );
        auto spread = [&]( int wheel ) {
            juce::MidiBuffer midi;
            midi.addEvent( juce::MidiMessage::controllerEvent( 1, 1, wheel ), 0 );
            midi.addEvent( juce::MidiMessage::noteOn( 1, 60, (juce::uint8)100 ), 0 );
            float lo = 1e9f, hi = 0;
            int   b = 0;
            run( proc, midi, 200, [&]( auto& buf ) { if( b++ > 20 ) { const float r = buf.getRMSLevel( 0, 0, 256 ); lo = std::min( lo, r ); hi = std::max( hi, r ); } } );
            midi.addEvent( juce::MidiMessage::noteOff( 1, 60 ), 0 );
            midi.addEvent( juce::MidiMessage::controllerEvent( 1, 1, 0 ), 1 );
            run( proc, midi, 400 );
            return hi / std::max( lo, 1e-6f );
        };
        const float still = spread( 0 ), moving = spread( 127 );
        const bool  ok    = still < 1.15f && moving > 1.8f && moving < 20.f;
        std::printf( "mod wheel %s (level swing %.2f -> %.2f)\n", ok ? "ok" : "FAIL", still, moving );
        failures += ok ? 0 : 1;
        setParam( proc, penta::WheelMode, 0.f );
    }

    // MIDI learn: pick Cutoff, move CC 20, then CC 20 drives Cutoff (and no longer its old CC 70).
    auto sendCC = [&]( int cc, int v ) {
        juce::MidiBuffer midi;
        midi.addEvent( juce::MidiMessage::controllerEvent( 1, cc, v ), 0 );
        run( proc, midi, 1 );
    };
    {
        proc.setLearnTarget( penta::Cutoff );
        sendCC( 20, 10 );
        sendCC( 20, 127 );
        const float cut = proc.params.getRawParameterValue( "cutoff" )->load();
        sendCC( 70, 0 );
        const float cutAfterOld = proc.params.getRawParameterValue( "cutoff" )->load();
        const bool  ok = proc.getCC( penta::Cutoff ) == 20 && proc.getLearnTarget() == -1 && cut > 0.99f && cutAfterOld > 0.99f;
        std::printf( "midi learn %s\n", ok ? "ok" : "FAIL" );
        failures += ok ? 0 : 1;

        // A switch can be learned too, and learning a CC already in use moves it.
        proc.setLearnTarget( penta::WheelMode );
        sendCC( 71, 127 ); // 71 was Resonance
        sendCC( 71, 127 );
        const bool moveOk = proc.getCC( penta::WheelMode ) == 71 && proc.getCC( penta::Resonance ) == -1
                            && juce::roundToInt( proc.params.getRawParameterValue( "wheel" )->load() ) == 4;
        std::printf( "midi learn switch %s\n", moveOk ? "ok" : "FAIL" );
        failures += moveOk ? 0 : 1;
    }

    // Save/restore keeps the knobs, the chosen sound and the MIDI map.
    proc.setCurrentProgram( 3 );
    proc.params.getParameter( "vintage" )->setValueNotifyingHost( 0.8f );
    juce::MemoryBlock state;
    proc.getStateInformation( state );

    PentaProcessor other;
    other.setStateInformation( state.getData(), (int)state.getSize() );
    const bool restored = other.getCurrentProgram() == 3
                          && std::abs( other.params.getRawParameterValue( "vintage" )->load() - 0.8f ) < 1e-4f
                          && other.getCC( penta::Cutoff ) == 20 && other.getCC( penta::WheelMode ) == 71
                          && other.getCC( penta::FEnvAmount ) == 72;
    std::printf( "state restore %s\n", restored ? "ok" : "FAIL" );
    failures += restored ? 0 : 1;

    std::printf( failures ? "%d FAILED\n" : "all ok\n", failures );
    return failures == 0 ? 0 : 1;
}
