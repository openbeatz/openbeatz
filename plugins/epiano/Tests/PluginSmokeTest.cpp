// Plays a chord through the plugin (no host, no screen) and checks it makes sound and goes quiet.
// Build with -DOBZ_BUILD_TESTS=ON, then run OpenBeatzEPianoTest.
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginProcessor.h"

int main( int argc, char** argv )
{
    juce::ScopedJuceInitialiser_GUI init;
    EPianoProcessor proc;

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
    const int block = 256;
    proc.setPlayConfigDetails( 0, 2, 48000.0, block );
    proc.prepareToPlay( 48000.0, block );

    int failures = 0;
    for( int preset = 0; preset < proc.getNumPrograms(); ++preset )
    {
        proc.setCurrentProgram( preset );
        juce::AudioBuffer<float> buf( 2, block );
        float peak = 0, tail = 0;
        for( int b = 0; b < 48000 * 6 / block; ++b )
        {
            juce::MidiBuffer midi;
            if( b == 0 )
                for( int n : { 53, 57, 60, 64 } ) midi.addEvent( juce::MidiMessage::noteOn( 1, n, (juce::uint8)100 ), 17 );
            if( b == 48000 / block )
                for( int n : { 53, 57, 60, 64 } ) midi.addEvent( juce::MidiMessage::noteOff( 1, n ), 3 );
            proc.processBlock( buf, midi );
            const float m = buf.getMagnitude( 0, block );
            if( !std::isfinite( m ) ) { peak = -1; break; }
            if( b < 48000 / block ) peak = std::max( peak, m );
            if( b >= 48000 * 5 / block ) tail = std::max( tail, m );
        }
        const bool ok = peak > 0.02f && peak < 1.5f && tail < 0.01f;
        std::printf( "%-14s peak %.3f  tail %.5f  %s\n", proc.getProgramName( preset ).toRawUTF8(), peak, tail, ok ? "ok" : "FAIL" );
        failures += ok ? 0 : 1;
    }

    // Each preset's model (Tine, Reed, Grand) reaches the plugin's Model choice.
    for( int preset = 0; preset < proc.getNumPrograms(); ++preset )
    {
        proc.setCurrentProgram( preset );
        const int want = openbeat::epiano::paramToModel( openbeat::epiano::factoryPresets()[(size_t)preset].values[openbeat::epiano::Model] );
        const int got  = juce::roundToInt( proc.params.getRawParameterValue( "model" )->load() );
        if( want != got )
        {
            std::printf( "model mismatch on %s: want %d got %d\n", proc.getProgramName( preset ).toRawUTF8(), want, got );
            ++failures;
        }
    }

    // MIDI learn: pick Bark, move CC 20, then CC 20 drives Bark (and no longer its old CC 71).
    {
        namespace ep = openbeat::epiano;
        auto sendCC = [&]( int cc, int v ) {
            juce::AudioBuffer<float> buf( 2, block );
            juce::MidiBuffer         midi;
            midi.addEvent( juce::MidiMessage::controllerEvent( 1, cc, v ), 0 );
            proc.processBlock( buf, midi );
        };
        proc.setLearnTarget( ep::Bark );
        sendCC( 20, 10 );
        sendCC( 20, 127 );
        const float bark = proc.params.getRawParameterValue( "bark" )->load();
        sendCC( 71, 0 );
        const float barkAfterOld = proc.params.getRawParameterValue( "bark" )->load();
        const bool  learnOk      = proc.getCC( ep::Bark ) == 20 && proc.getLearnTarget() == -1 && bark > 0.99f && barkAfterOld > 0.99f;
        std::printf( "midi learn %s\n", learnOk ? "ok" : "FAIL" );
        failures += learnOk ? 0 : 1;

        // Learning a CC already in use moves it: CC 70 (Filter) onto Decay.
        proc.setLearnTarget( ep::Decay );
        sendCC( 70, 1 );
        const bool moveOk = proc.getCC( ep::Decay ) == 70 && proc.getCC( ep::Tone ) == -1;
        std::printf( "midi learn move %s\n", moveOk ? "ok" : "FAIL" );
        failures += moveOk ? 0 : 1;
    }

    // State save/restore keeps the knob settings.
    proc.setCurrentProgram( 7 );
    juce::MemoryBlock state;
    proc.getStateInformation( state );
    proc.setCurrentProgram( 0 );
    proc.setStateInformation( state.getData(), (int)state.getSize() );
    const bool restored = proc.getCurrentProgram() == 7
                          && std::abs( proc.params.getRawParameterValue( "bark" )->load() - openbeat::epiano::factoryPresets()[7].values[openbeat::epiano::Bark] ) < 1e-4f;
    std::printf( "state restore %s\n", restored ? "ok" : "FAIL" );

    // The MIDI map is saved with the session too.
    proc.resetCCs();
    proc.setStateInformation( state.getData(), (int)state.getSize() );
    const bool mapRestored = proc.getCC( openbeat::epiano::Bark ) == 20 && proc.getCC( openbeat::epiano::Decay ) == 70;
    std::printf( "midi map restore %s\n", mapRestored ? "ok" : "FAIL" );
    failures += mapRestored ? 0 : 1;
    failures += restored ? 0 : 1;

    return failures == 0 ? 0 : 1;
}
