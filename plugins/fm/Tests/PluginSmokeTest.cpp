// Plays a chord through the plugin (no host, no screen) on every sound and checks it makes sound
// and goes quiet; checks .syx bank loading and that a saved session restores.
// Build with -DOBZ_BUILD_TESTS=ON, then run OpenBeatzFMTest.
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginProcessor.h"

namespace fm = openbeat::fm;

static bool playChord( FMProcessor& proc, const juce::String& label )
{
    const int block = 256;
    juce::AudioBuffer<float> buf( 2, block );
    float peak = 0, tail = 0;
    for( int b = 0; b < 48000 * 7 / block; ++b )
    {
        juce::MidiBuffer midi;
        if( b == 0 )
            for( int n : { 48, 55, 60, 64 } ) midi.addEvent( juce::MidiMessage::noteOn( 1, n, (juce::uint8)100 ), 17 );
        if( b == 48000 / block )
            for( int n : { 48, 55, 60, 64 } ) midi.addEvent( juce::MidiMessage::noteOff( 1, n ), 3 );
        proc.processBlock( buf, midi );
        const float m = buf.getMagnitude( 0, block );
        if( !std::isfinite( m ) ) { peak = -1; break; }
        if( b < 48000 / block ) peak = std::max( peak, m );
        if( b >= 48000 * 6 / block ) tail = std::max( tail, m );
    }
    const bool ok = peak > 0.02f && peak < 1.01f && tail < 0.01f;
    std::printf( "%-20s peak %.3f  tail %.5f  %s\n", label.toRawUTF8(), peak, tail, ok ? "ok" : "FAIL" );
    return ok;
}

int main( int argc, char** argv )
{
    juce::ScopedJuceInitialiser_GUI init;
    FMProcessor proc;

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
        failures += playChord( proc, proc.getProgramName( i ) ) ? 0 : 1;
    }

    // Load a bank (the factory sounds exported as .syx) and play its patches.
    const auto bank = proc.bankAsSysex();
    const int  n    = proc.loadBank( bank.data(), bank.size(), "Test Bank" );
    const bool loaded = n == fm::kBankVoices && proc.getNumPrograms() == proc.numFactoryPrograms() + n
                        && proc.getProgramName( proc.numFactoryPrograms() ) == "GLASS KEYS";
    std::printf( "bank load %s (%d patches)\n", loaded ? "ok" : "FAIL", n );
    failures += loaded ? 0 : 1;
    proc.setCurrentProgram( proc.numFactoryPrograms() + 6 );
    failures += playChord( proc, "bank patch 7" ) ? 0 : 1;

    const char junk[] = "not a patch file";
    if( proc.loadBank( junk, sizeof junk, "junk" ) != 0 ) { std::printf( "junk accepted: FAIL\n" ); ++failures; }

    // Pitch bend: with the range at +/-12, full bend up plays an octave higher.
    {
        proc.setCurrentProgram( 19 ); // Sine Whistle Lead
        auto* bendParam = proc.params.getParameter( FMProcessor::bendRangeId );
        bendParam->setValueNotifyingHost( bendParam->convertTo0to1( 5.f ) ); // index 5 = +/-12
        auto crossings = [&]( int bendValue ) {
            juce::AudioBuffer<float> buf( 2, 256 );
            juce::MidiBuffer         midi;
            midi.addEvent( juce::MidiMessage::pitchWheel( 1, bendValue ), 0 );
            midi.addEvent( juce::MidiMessage::noteOn( 1, 57, (juce::uint8)100 ), 0 );
            int   zc = 0;
            float prev = 0;
            for( int b = 0; b < 60; ++b )
            {
                proc.processBlock( buf, midi );
                midi.clear();
                if( b >= 20 )
                    for( int i = 0; i < 256; ++i ) { const float x = buf.getSample( 0, i ); zc += ( x > 0 ) != ( prev > 0 ); prev = x; }
            }
            midi.addEvent( juce::MidiMessage::noteOff( 1, 57 ), 0 );
            proc.processBlock( buf, midi );
            for( int b = 0; b < 400; ++b ) { juce::MidiBuffer none; proc.processBlock( buf, none ); }
            return zc;
        };
        const int flat = crossings( 8192 ), up = crossings( 16383 );
        const bool ok = up > flat * 1.8 && up < flat * 2.2;
        std::printf( "pitch bend %s (%d -> %d crossings)\n", ok ? "ok" : "FAIL", flat, up );
        failures += ok ? 0 : 1;
    }

    // MIDI learn: pick Tone, move CC 20, then CC 20 drives Tone (and no longer its old CC 70).
    auto sendCC = [&]( int cc, int v ) {
        juce::AudioBuffer<float> buf( 2, 256 );
        juce::MidiBuffer         midi;
        midi.addEvent( juce::MidiMessage::controllerEvent( 1, cc, v ), 0 );
        proc.processBlock( buf, midi );
    };
    {
        proc.setLearnTarget( fm::Tone );
        sendCC( 20, 10 );
        sendCC( 20, 127 );
        const float tone = proc.params.getRawParameterValue( "tone" )->load();
        sendCC( 70, 0 );
        const float toneAfterOld = proc.params.getRawParameterValue( "tone" )->load();
        const bool  ok = proc.getCC( fm::Tone ) == 20 && proc.getLearnTarget() == -1 && tone > 0.99f && toneAfterOld > 0.99f;
        std::printf( "midi learn %s\n", ok ? "ok" : "FAIL" );
        failures += ok ? 0 : 1;

        // Learning a CC already in use moves it: CC 71 (Attack) onto the mod wheel mode.
        proc.setLearnTarget( FMProcessor::WheelModeParam );
        sendCC( 71, 127 );
        const bool moveOk = proc.getCC( FMProcessor::WheelModeParam ) == 71 && proc.getCC( fm::Attack ) == -1
                            && juce::roundToInt( proc.params.getRawParameterValue( "wheel" )->load() ) == 0;
        sendCC( 71, 127 );
        const bool driveOk = juce::roundToInt( proc.params.getRawParameterValue( "wheel" )->load() ) == fm::NumWheelModes - 1;
        std::printf( "midi learn move %s\n", moveOk && driveOk ? "ok" : "FAIL" );
        failures += moveOk && driveOk ? 0 : 1;
    }

    // Save/restore keeps the knobs, the chosen sound and the loaded bank.
    proc.setCurrentProgram( proc.numFactoryPrograms() + 3 );
    proc.params.getParameter( "wobble" )->setValueNotifyingHost( 0.8f );
    juce::MemoryBlock state;
    proc.getStateInformation( state );

    FMProcessor other;
    other.setStateInformation( state.getData(), (int)state.getSize() );
    const bool restored = other.getCurrentProgram() == proc.numFactoryPrograms() + 3
                          && other.getNumPrograms() == proc.getNumPrograms()
                          && std::abs( other.params.getRawParameterValue( "wobble" )->load() - 0.8f ) < 1e-4f
                          && other.currentPatch().displayName() == proc.currentPatch().displayName()
                          && other.getCC( fm::Tone ) == 20 && other.getCC( FMProcessor::WheelModeParam ) == 71
                          && other.getCC( fm::Decay ) == 72;
    std::printf( "state restore %s\n", restored ? "ok" : "FAIL" );
    failures += restored ? 0 : 1;

    std::printf( failures ? "%d FAILED\n" : "all ok\n", failures );
    return failures == 0 ? 0 : 1;
}
