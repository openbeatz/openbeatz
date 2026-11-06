// Checks that every OpenBeatz app makes and plays inside Studio, and that a session with them saves and
// opens again, without a screen or sound card.
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "StudioEngine.h"
#include "PluginHost.h"
#include "SessionFile.h"
#include "ObFx.h"
#include <iostream>

using namespace obzstudio;

static int failures = 0;
#define CHECK( cond ) do { if( !( cond ) ) { std::cerr << "FAIL line " << __LINE__ << ": " #cond << std::endl; ++failures; } } while( 0 )

static float runAndPeak( StudioEngine& e, int blocks, int n = 256 )
{
    juce::AudioBuffer<float> in( 2, n ), out( 2, n );
    in.clear();
    float pk = 0.f;
    for( int b = 0; b < blocks; ++b )
    {
        e.process( in.getArrayOfReadPointers(), 2, out.getArrayOfWritePointers(), 2, n );
        pk = juce::jmax( pk, out.getMagnitude( 0, n ) );
    }
    return pk;
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::PropertiesFile::Options o;
    o.applicationName = "OBStudioHostTest";
    o.filenameSuffix = ".settings";
    o.folderName = "OBStudioHostTest";
    juce::PropertiesFile props( o );
    PluginHost host( props );
    StudioEngine e;
    e.prepare( 48000.0, 256, 1.0 );

    // OBZ_DEMO=<folder>: writes a small demo session there (for screenshots) and stops.
    if( auto demo = juce::SystemStats::getEnvironmentVariable( "OBZ_DEMO", "" ); demo.isNotEmpty() )
    {
        struct T { const char* name; TrackType type; const char* inst; int clips; };
        const T list[] = { { "Drums", TrackType::Midi, "spl3000", 4 }, { "Keys", TrackType::Midi, "epiano", 5 }, { "Bass", TrackType::Midi, "mono", 3 },
                           { "Organ", TrackType::Midi, "organ", 2 }, { "Guitar", TrackType::Audio, nullptr, 3 }, { "Vocals", TrackType::Audio, nullptr, 2 } };
        const char* names[] = { "Intro", "Verse", "Hook", "Bridge", "Outro" };
        for( const auto& d : list )
        {
            const int t = e.addTrack( d.type, d.name );
            if( d.inst != nullptr )
                host.createInternal( d.inst, [&]( std::unique_ptr<juce::AudioProcessor> p, const juce::String& ) { e.setProcessor( t, InstrumentSlot, std::move( p ) ); } );
            for( int c = 0; c < d.clips; ++c )
            {
                if( d.type == TrackType::Midi )
                {
                    std::vector<MidiEvent> ev;
                    for( int k = 0; k < 8; ++k )
                    {
                        MidiEvent on, off;
                        on.beat = k * 2.0; on.size = 3; on.data[0] = 0x90; on.data[1] = (juce::uint8)( 48 + k ); on.data[2] = 100;
                        off = on; off.beat += 1.0; off.data[0] = 0x80; off.data[2] = 0;
                        ev.push_back( on ); ev.push_back( off );
                    }
                    e.setClipMidi( t, c, ev, 16.0 );
                }
                else
                {
                    juce::AudioBuffer<float> a( 2, 48000 * 4 );
                    a.clear();
                    e.setClipAudio( t, c, a, 0 );
                }
                e.setClipName( t, c, names[c] );
            }
        }
        e.setArm( 5, true );
        e.setVolume( 0, -3.0f );
        e.setVolume( 2, -6.0f );
        e.setPan( 4, -0.4f );
        host.createInternal( "obfx", [&]( std::unique_ptr<juce::AudioProcessor> p, const juce::String& ) { e.setProcessor( 1, 0, std::move( p ) ); } );
        const auto err = sessionfile::save( e, host, juce::File( demo ), 24 );
        std::cout << "demo session: " << ( err.isEmpty() ? demo : err ) << std::endl;
        sessionfile::clear( e, host );
        return 0;
    }

    for( const auto& in : PluginHost::internals() )
    {
        std::unique_ptr<juce::AudioProcessor> made;
        host.createInternal( in.id, [&made]( std::unique_ptr<juce::AudioProcessor> p, const juce::String& ) { made = std::move( p ); } );
        CHECK( made != nullptr );
        if( made == nullptr ) continue;
        auto* raw = made.get();
        const int t = e.addTrack( in.instrument ? TrackType::Midi : TrackType::Audio, in.name );
        e.setProcessor( t, in.instrument ? InstrumentSlot : 0, std::move( made ) );
        CHECK( e.processor( t, in.instrument ? InstrumentSlot : 0 ) == raw );
        CHECK( host.displayName( raw ) == in.name );
        float pk = 0.f;
        if( in.instrument )
        {
            e.selectTrack( t );
            const int note = in.id == "spl3000" ? 36 : 60;
            e.keyboardState.noteOn( in.id == "spl3000" ? 10 : 1, note, 0.9f );
            pk = runAndPeak( e, 60 );
            e.keyboardState.allNotesOff( 0 );
            runAndPeak( e, 200 );
        }
        std::cout << in.name << ( in.instrument ? " plays, peak " + juce::String( pk, 3 ) : juce::String( " loads" ) ) << std::endl;
        if( in.instrument && in.id != "stage" ) CHECK( pk > 0.001f ); // Stage's sounds go through its own picker
        // the editor opens
        std::unique_ptr<juce::AudioProcessorEditor> ed( raw->createEditorIfNeeded() );
        CHECK( ed != nullptr );
        ed.reset();
    }

    // save, clear, open again
    auto dir = juce::File::getSpecialLocation( juce::File::tempDirectory ).getChildFile( "obstudio-host-test" );
    dir.deleteRecursively();
    const int a = e.addTrack( TrackType::Audio, "Vox" );
    juce::AudioBuffer<float> clip( 2, 48000 );
    for( int i = 0; i < clip.getNumSamples(); ++i ) clip.setSample( 0, i, 0.3f * std::sin( i * 0.05f ) ), clip.setSample( 1, i, 0.2f );
    CHECK( e.setClipAudio( a, 2, clip, 2.0 ) );
    e.setClipName( a, 2, "Hook" );
    e.setSend( a, 0, 0.4f );
    e.setSend( a, 1, 0.2f );
    e.setLimiter( false );
    host.createInternal( "obfx", [&]( std::unique_ptr<juce::AudioProcessor> p, const juce::String& ) {
        if( auto* fx = dynamic_cast<ObFxProcessor*>( p.get() ) ) fx->makeSend( true );
        e.setProcessor( ReturnA, 0, std::move( p ) );
    } );
    e.setVolume( ReturnB, -6.f );
    const int tracksBefore = e.numTracks();
    std::map<juce::String, juce::uint32> cache;
    auto err = sessionfile::save( e, host, dir, 24, &cache );
    CHECK( err.isEmpty() );
    // saving again with nothing changed doesn't write the audio again
    const auto wav = dir.getChildFile( "Audio" ).getChildFile( "T" + juce::String( a + 1 ) + "-S3.wav" );
    CHECK( wav.existsAsFile() );
    wav.setLastModificationTime( juce::Time( 2001, 0, 1, 0, 0 ) );
    err = sessionfile::save( e, host, dir, 24, &cache );
    CHECK( wav.getLastModificationTime().getYear() == 2001 );
    CHECK( sessionfile::hasSends( dir ) );
    CHECK( err.isEmpty() );
    std::cout << "saved " << tracksBefore << " tracks: " << err << std::endl;
    sessionfile::clear( e, host );
    CHECK( e.numTracks() == 0 );
    bool done = false;
    juce::String problems;
    sessionfile::load( e, host, dir, [&]( const juce::String& p ) { done = true; problems = p; } );
    for( int i = 0; i < 400 && !done; ++i ) juce::MessageManager::getInstance()->runDispatchLoopUntil( 10 );
    CHECK( done );
    CHECK( problems.isEmpty() );
    if( problems.isNotEmpty() ) std::cerr << problems << std::endl;
    CHECK( e.numTracks() == tracksBefore );
    const int vox = tracksBefore - 1;
    CHECK( e.trackName( vox ) == "Vox" );
    CHECK( e.clipName( vox, 2 ) == "Hook" );
    CHECK( std::abs( e.send( vox, 0 ) - 0.4f ) < 1e-4f && std::abs( e.send( vox, 1 ) - 0.2f ) < 1e-4f );
    CHECK( !e.limiter() );
    CHECK( e.processor( ReturnA, 0 ) != nullptr && host.displayName( e.processor( ReturnA, 0 ) ) == "OB FX" );
    CHECK( std::abs( e.volume( ReturnB ) + 6.f ) < 1e-4f );
    juce::AudioBuffer<float> back;
    double beats = 0;
    CHECK( e.clipAudio( vox, 2, back, beats ) && back.getNumSamples() == 48000 && beats == 2.0 );
    CHECK( std::abs( back.getSample( 0, 100 ) - clip.getSample( 0, 100 ) ) < 1.0e-4f );
    int plugins = 0;
    for( int t = 0; t < e.numTracks(); ++t ) plugins += ( e.processor( t, InstrumentSlot ) != nullptr ) + ( e.processor( t, 0 ) != nullptr );
    CHECK( plugins == (int)PluginHost::internals().size() );
    sessionfile::clear( e, host );
    dir.deleteRecursively();
    props.getFile().deleteFile();
    std::cout << ( failures == 0 ? "ALL PASSED" : "FAILURES: " + std::to_string( failures ) ) << std::endl;
    return failures == 0 ? 0 : 1;
}
