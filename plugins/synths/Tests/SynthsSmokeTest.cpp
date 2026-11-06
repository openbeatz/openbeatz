// Checks the combined plugin without a host or screen: every sound of every synth plays and goes
// quiet, each synth sounds the same as its own single plugin, switching while notes ring is clean,
// and a saved session restores the picked synth and its settings.
// Build with -DOBZ_BUILD_TESTS=ON, then run OpenBeatzSynthsTest  (or --screenshot out.png [synth W H]).
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "SynthsProcessor.h"
#include "../../mono/Source/PluginProcessor.h"
#include "../../poly/Source/PluginProcessor.h"
#include "../../penta/Source/PluginProcessor.h"
#include "../../fm/Source/PluginProcessor.h"

static constexpr int Block = 256;

static std::unique_ptr<juce::AudioProcessor> makeSingle( int i )
{
    switch( i )
    {
        case 0: return std::make_unique<MonoProcessor>();
        case 1: return std::make_unique<PolyProcessor>();
        case 2: return std::make_unique<PentaProcessor>();
        default: return std::make_unique<FMProcessor>();
    }
}

static void prepare( juce::AudioProcessor& p )
{
    p.setPlayConfigDetails( 0, 2, 48000.0, Block );
    p.prepareToPlay( 48000.0, Block );
}

// Plays a short phrase; returns everything it made (left channel, then right).
static std::vector<float> phrase( juce::AudioProcessor& p, float& peak, float& tail )
{
    std::vector<float> out;
    juce::AudioBuffer<float> buf( 2, Block );
    juce::MidiBuffer midi;
    peak = tail = 0;
    auto run = [&]( int blocks, bool isTail ) {
        for( int b = 0; b < blocks; ++b )
        {
            p.processBlock( buf, midi );
            midi.clear();
            const float m = juce::jmax( buf.getMagnitude( 0, 0, Block ), buf.getMagnitude( 1, 0, Block ) );
            if( isTail ) tail = m; else peak = juce::jmax( peak, m );
            for( int c = 0; c < 2; ++c ) out.insert( out.end(), buf.getReadPointer( c ), buf.getReadPointer( c ) + Block );
        }
    };
    for( int n : { 48, 55, 60, 64 } ) midi.addEvent( juce::MidiMessage::noteOn( 1, n, (juce::uint8)100 ), 10 );
    run( 48000 / Block, false );
    for( int n : { 48, 55, 60, 64 } ) midi.addEvent( juce::MidiMessage::noteOff( 1, n ), 0 );
    run( 48000 * 9 / Block, true );
    return out;
}

int main( int argc, char** argv )
{
    juce::ScopedJuceInitialiser_GUI init;
    SynthsProcessor proc;

    if( argc > 2 && juce::String( argv[1] ) == "--screenshot" )
    {
        proc.selectSynth( argc > 3 ? atoi( argv[3] ) : 0 );
        std::unique_ptr<juce::AudioProcessorEditor> ed( proc.createEditor() );
        ed->setSize( argc > 5 ? atoi( argv[4] ) : 1100, argc > 5 ? atoi( argv[5] ) : 826 );
        auto img = ed->createComponentSnapshot( ed->getLocalBounds(), true, 1.f );
        juce::File out( juce::File::getCurrentWorkingDirectory().getChildFile( argv[2] ) );
        out.deleteFile();
        juce::FileOutputStream os( out );
        juce::PNGImageFormat().writeImageToStream( img, os );
        return 0;
    }

    prepare( proc );
    int failures = 0;

    for( int s = 0; s < SynthsProcessor::NumSynths; ++s )
    {
        proc.selectSynth( s );
        { juce::AudioBuffer<float> b( 2, Block ); juce::MidiBuffer m; for( int i = 0; i < 48000 / Block; ++i ) proc.processBlock( b, m ); }
        int bad = 0;
        for( int i = 0; i < proc.getNumPrograms(); ++i )
        {
            proc.setCurrentProgram( i );
            float peak, tail;
            phrase( proc, peak, tail );
            const bool ok = std::isfinite( peak ) && peak > 0.01f && peak <= 1.2f && tail < 0.02f;
            if( !ok ) { std::printf( "  %s / %s: peak %.3f tail %.4f FAIL\n", SynthsProcessor::synthName( s ), proc.getProgramName( i ).toRawUTF8(), peak, tail ); ++bad; }
        }
        std::printf( "%-6s %2d sounds %s\n", SynthsProcessor::synthName( s ), proc.getNumPrograms(), bad ? "FAIL" : "ok" );
        failures += bad;

        // Same sound as the single plugin: same sound, same notes, compare the audio.
        auto single = makeSingle( s );
        prepare( *single );
        SynthsProcessor fresh;
        fresh.selectSynth( s );
        prepare( fresh );
        double worst = 0, energy = 0;
        for( int i = 0; i < juce::jmin( 4, single->getNumPrograms() ); ++i )
        {
            single->setCurrentProgram( i );
            fresh.setCurrentProgram( i );
            float p1, t1, p2, t2;
            auto a = phrase( *single, p1, t1 ), b = phrase( fresh, p2, t2 );
            for( size_t k = 0; k < a.size(); ++k ) { worst = std::max( worst, (double)std::abs( a[k] - b[k] ) ); energy += a[k] * a[k]; }
        }
        const bool same = worst < 1.0e-6 && energy > 0;
        std::printf( "       same as single %s plugin: %s (largest difference %.2g)\n", SynthsProcessor::synthName( s ), same ? "yes" : "NO", worst );
        failures += same ? 0 : 1;
    }

    // Switch while a chord rings: no jumps, the old synth fades.
    {
        proc.selectSynth( 1 );
        juce::AudioBuffer<float> buf( 2, Block );
        juce::MidiBuffer midi;
        for( int n : { 50, 57, 62 } ) midi.addEvent( juce::MidiMessage::noteOn( 1, n, (juce::uint8)110 ), 0 );
        float prev = 0, jump = 0;
        bool finite = true;
        for( int b = 0; b < 400; ++b )
        {
            if( b == 100 ) proc.selectSynth( 2 );
            if( b == 102 ) proc.selectSynth( 0 ); // quick double switch
            if( b == 200 ) proc.selectSynth( 3 );
            proc.processBlock( buf, midi );
            midi.clear();
            for( int i = 0; i < Block; ++i )
            {
                const float v = buf.getSample( 0, i );
                finite &= std::isfinite( v );
                jump = std::max( jump, std::abs( v - prev ) );
                prev = v;
            }
        }
        const bool ok = finite && jump < 0.5f;
        std::printf( "switching while playing: largest step %.3f %s\n", jump, ok ? "ok" : "FAIL" );
        failures += ok ? 0 : 1;
    }

    // Save and restore: picked synth plus a changed setting.
    {
        proc.selectSynth( 2 );
        proc.synth( 2 ).setCurrentProgram( 5 );
        int k = 0; // first fader (not a switch)
        while( dynamic_cast<juce::AudioParameterFloat*>( proc.synth( 2 ).getParameters()[k] ) == nullptr ) ++k;
        auto* p0 = proc.synth( 2 ).getParameters()[k];
        p0->setValueNotifyingHost( 0.123f );
        juce::MemoryBlock saved;
        proc.getStateInformation( saved );
        SynthsProcessor other;
        other.setStateInformation( saved.getData(), (int)saved.getSize() );
        const bool ok = other.getActiveSynth() == 2 && std::abs( other.synth( 2 ).getParameters()[k]->getValue() - p0->getValue() ) < 1e-6f && std::abs( p0->getValue() - 0.123f ) < 1e-3f
                        && other.synth( 2 ).getCurrentProgram() == 5;
        std::printf( "save and restore: %s (synth %d, value %.3f vs %.3f, sound %d)\n", ok ? "ok" : "FAIL", other.getActiveSynth(),
                     other.synth( 2 ).getParameters()[k]->getValue(), p0->getValue(), other.synth( 2 ).getCurrentProgram() );
        failures += ok ? 0 : 1;
    }

    // Screens: every synth's own screen opens inside the window.
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed( proc.createEditor() );
        for( int s = 0; s < SynthsProcessor::NumSynths; ++s ) proc.selectSynth( s );
        ed.reset();
        std::printf( "screens: ok\n" );
    }

    std::printf( failures ? "%d FAILED\n" : "all ok\n", failures );
    return failures ? 1 : 0;
}
