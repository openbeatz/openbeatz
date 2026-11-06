// Loads OB Amp and OB Preamp as plugins, plays every starting sound, saves and restores, and draws
// each screen to a PNG (RackPluginTest [folder for screenshots]).
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "RackProcessor.h"
#include "RackEditor.h"

static int check( RackProcessor& p, const juce::File& shots, const juce::String& name )
{
    int fails = 0;
    p.setPlayConfigDetails( 2, 2, 48000, 512 );
    p.prepareToPlay( 48000, 512 );
    juce::AudioBuffer<float> b( 2, 512 );
    juce::MidiBuffer midi;
    juce::Random rnd( 1 );
    for( int pr = 0; pr < p.getNumPrograms(); ++pr )
    {
        p.setCurrentProgram( pr );
        float pk = 0;
        for( int blk = 0; blk < 200; ++blk )
        {
            for( int i = 0; i < 512; ++i )
            {
                const float v = 0.2f * std::sin( (float)( blk * 512 + i ) * 0.03f ) * ( blk % 40 < 20 ? 1.f : 0.f ) + 0.001f * ( rnd.nextFloat() - 0.5f );
                b.setSample( 0, i, v ), b.setSample( 1, i, v );
            }
            p.processBlock( b, midi );
            for( int c = 0; c < 2; ++c )
                for( int i = 0; i < 512; ++i )
                {
                    const float y = b.getSample( c, i );
                    if( !std::isfinite( y ) ) { ++fails; std::printf( "FAIL %s %s: not finite\n", name.toRawUTF8(), p.getProgramName( pr ).toRawUTF8() ); blk = 1000; break; }
                    pk = std::max( pk, std::fabs( y ) );
                }
        }
        std::printf( "%-10s %-22s peak %5.2f\n", name.toRawUTF8(), p.getProgramName( pr ).toRawUTF8(), pk );
        if( pk > 4.f || pk < 0.01f ) { ++fails; std::printf( "FAIL level\n" ); }
    }
    // save, change, restore
    p.setCurrentProgram( 1 );
    juce::MemoryBlock st;
    p.getStateInformation( st );
    p.setCurrentProgram( 0 );
    p.setStateInformation( st.getData(), (int)st.getSize() );
    if( p.getCurrentProgram() != 1 ) { ++fails; std::printf( "FAIL restore\n" ); }

    if( shots != juce::File() )
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed( p.createEditor() );
        ed->setSize( 980, 600 );
        const auto img = ed->createComponentSnapshot( ed->getLocalBounds(), true, 2.f );
        juce::FileOutputStream out( shots.getChildFile( name + ".png" ) );
        out.setPosition( 0 ), out.truncate();
        juce::PNGImageFormat().writeImageToStream( img, out );
    }
    return fails;
}

int main( int argc, char** argv )
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File shots = argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile( argv[1] ) : juce::File();
    if( shots != juce::File() ) shots.createDirectory();
    int fails = 0;
    { ObAmpProcessor a; a.setCurrentProgram( 0 ); fails += check( a, shots, "OB_Amp" ); }
    { ObPreampProcessor a; fails += check( a, shots, "OB_Preamp" ); }
    std::printf( fails ? "%d FAILED\n" : "all good\n", fails );
    return fails ? 1 : 0;
}
