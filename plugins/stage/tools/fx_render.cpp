// Renders a WAV file through the Stage effects, for listening tests and before/after demos.
//   OpenBeatzFxRender in.wav out.wav key=value ...      (keys as saved, e.g. lofiOn=1 lofiType=0.5 lofiAge=0.6)
// Built with -DOBZ_BUILD_TESTS=ON. Two seconds of silence are added at the end so tails and noise are heard.
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "StageFX.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <cstdio>

int main( int argc, char** argv )
{
    if( argc < 3 ) { std::printf( "usage: %s in.wav out.wav key=value ...\n", argv[0] ); return 1; }
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> rd( fm.createReaderFor( juce::File{ juce::String( argv[1] ) } ) );
    if( !rd ) { std::printf( "can't read %s\n", argv[1] ); return 1; }
    const int len = (int)rd->lengthInSamples, tail = (int)( rd->sampleRate * 2.0 );
    juce::AudioBuffer<float> in( 2, len + tail );
    in.clear();
    rd->read( &in, 0, len, 0, true, true );
    if( rd->numChannels == 1 ) in.copyFrom( 1, 0, in, 0, 0, len );

    auto s = stagefx::defaults();
    for( int a = 3; a < argc; ++a )
    {
        const juce::String kv( argv[a] );
        for( int p = 0; p < stagefx::NumParams; ++p )
            if( kv.upToFirstOccurrenceOf( "=", false, false ) == stagefx::paramKey( p ) )
                s[(size_t)p] = kv.fromFirstOccurrenceOf( "=", false, false ).getFloatValue();
    }
    stagefx::Effects fx;
    fx.prepare( rd->sampleRate, 256 );
    for( int start = 0; start < in.getNumSamples(); start += 256 )
    {
        const int n = juce::jmin( 256, in.getNumSamples() - start );
        juce::AudioBuffer<float> blk( in.getArrayOfWritePointers(), 2, start, n );
        fx.process( blk, s );
    }
    const juce::File out{ juce::String( argv[2] ) };
    out.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> wr( wav.createWriterFor( new juce::FileOutputStream( out ), rd->sampleRate, 2, 24, {}, 0 ) );
    if( !wr ) { std::printf( "can't write %s\n", argv[2] ); return 1; }
    wr->writeFromAudioSampleBuffer( in, 0, in.getNumSamples() );
    std::printf( "%s: peak %.3f\n", argv[2], in.getMagnitude( 0, in.getNumSamples() ) );
    return 0;
}
