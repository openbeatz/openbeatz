// Undo / Redo: clips, mixer moves, plugins and whole tracks come back as they were.
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "StudioEngine.h"
#include "PluginHost.h"
#include "History.h"
#include <iostream>

using namespace obzstudio;

static int failures = 0;
#define CHECK( cond ) do { if( !( cond ) ) { std::cerr << "FAIL line " << __LINE__ << ": " #cond << std::endl; ++failures; } } while( 0 )

static void tap() { juce::MessageManager::getInstance()->runDispatchLoopUntil( 5 ); } // one tap ends: its step closes

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::PropertiesFile::Options o;
    o.applicationName = "OBStudioHistoryTest";
    o.filenameSuffix = ".settings";
    o.folderName = "OBStudioHistoryTest";
    juce::PropertiesFile props( o );
    PluginHost host( props );
    StudioEngine e;
    e.prepare( 48000.0, 256, 1.0 );
    e.setRecordOnPlay( true );

    History h( e, host );
    h.putPlugin = [&]( int t, int slot, std::unique_ptr<juce::AudioProcessor> p ) { auto old = e.setProcessor( t, slot, std::move( p ) ); if( old ) host.forget( old.get() ); };
    h.removeTrack = [&]( int t ) { for( auto& p : e.removeTrack( t ) ) host.forget( p.get() ); };

    // a MIDI track with a clip
    const int m = e.addTrack( TrackType::Midi, "Keys" );
    h.trackAdded( m );
    tap();
    std::vector<MidiEvent> notes( 2 );
    notes[0].beat = 0; notes[0].size = 3; notes[0].data[0] = 0x90; notes[0].data[1] = 60; notes[0].data[2] = 100;
    notes[1].beat = 1; notes[1].size = 3; notes[1].data[0] = 0x80; notes[1].data[1] = 60;
    CHECK( e.setClipMidi( m, 0, notes, 4.0 ) );
    tap();
    CHECK( h.canUndo() );
    CHECK( h.undo() );
    CHECK( e.clip( m, 0 ).state == ClipState::Empty );
    CHECK( h.redo() );
    double beats = 0;
    CHECK( e.clipMidi( m, 0, beats ).size() == 2 && beats == 4.0 );

    // an edit in the clip editor is one step
    {
        auto edited = notes;
        edited[0].data[1] = 72; edited[1].data[1] = 72;
        CHECK( e.editClipMidi( m, 0, edited, 8.0 ) );
        tap();
        CHECK( h.undoName() == "edit notes" );
        h.undo();
        auto back = e.clipMidi( m, 0, beats );
        CHECK( back.size() == 2 && back[0].data[1] == 60 && beats == 4.0 );
        h.redo();
        back = e.clipMidi( m, 0, beats );
        CHECK( back.size() == 2 && back[0].data[1] == 72 && beats == 8.0 );
        h.undo();
    }

    // delete, rename
    e.setClipName( m, 0, "Chords" );
    tap();
    e.deleteClip( m, 0 );
    tap();
    CHECK( e.clip( m, 0 ).state == ClipState::Empty );
    CHECK( h.undoName() == "delete clip" );
    h.undo();
    CHECK( e.clip( m, 0 ).state == ClipState::Stopped && e.clipName( m, 0 ) == "Chords" );
    h.undo(); // the rename
    CHECK( e.clipName( m, 0 ).isEmpty() );
    h.redo();
    CHECK( e.clipName( m, 0 ) == "Chords" );

    // a fader move is one step, however many messages it sends
    for( int i = 1; i <= 20; ++i ) { e.setVolume( m, -1.f * (float)i ); tap(); }
    CHECK( std::abs( e.volume( m ) + 20.f ) < 0.01f );
    h.undo();
    CHECK( std::abs( e.volume( m ) ) < 0.01f );
    h.redo();
    CHECK( std::abs( e.volume( m ) + 20.f ) < 0.01f );

    // a recording asked for and then cancelled leaves nothing to undo
    e.setArm( m, true );
    const auto before = h.undoName();
    e.launchClip( m, 1 ); // waits for you to play
    tap();
    CHECK( e.clip( m, 1 ).pending == Pending::Record );
    e.launchClip( m, 1 ); // changed my mind
    tap();
    CHECK( h.undoName() == before );
    e.setArm( m, false );

    // a plugin swap
    bool made = false;
    host.createInternal( "mono", [&]( std::unique_ptr<juce::AudioProcessor> p, const juce::String& ) {
        h.beforePlugin( m, InstrumentSlot );
        e.setProcessor( m, InstrumentSlot, std::move( p ) );
        made = true;
    } );
    tap();
    CHECK( made && e.processor( m, InstrumentSlot ) != nullptr );
    h.undo();
    CHECK( e.processor( m, InstrumentSlot ) == nullptr );
    h.redo();
    CHECK( e.processor( m, InstrumentSlot ) != nullptr && host.displayName( e.processor( m, InstrumentSlot ) ) == "OB Mono" );

    // an audio track: delete its clip and the whole track, then get both back
    const int a = e.addTrack( TrackType::Audio, "Vox" );
    h.trackAdded( a );
    tap();
    juce::AudioBuffer<float> sound( 2, 48000 );
    for( int i = 0; i < 48000; ++i ) sound.setSample( 0, i, 0.5f * std::sin( (float)i * 0.05f ) ), sound.setSample( 1, i, 0.25f );
    CHECK( e.setClipAudio( a, 2, sound, 2.0 ) );
    tap();
    e.setTrackColour( a, juce::Colours::red );
    tap();
    h.beforeTrackRemoved( a );
    h.removeTrack( a );
    tap();
    CHECK( e.numTracks() == 1 );
    h.undo();
    CHECK( e.numTracks() == 2 && e.trackName( a ) == "Vox" && e.trackColour( a ) == juce::Colours::red );
    juce::AudioBuffer<float> back;
    double b2 = 0;
    CHECK( e.clipAudio( a, 2, back, b2 ) && back.getNumSamples() == 48000 && std::abs( back.getSample( 1, 100 ) - 0.25f ) < 1e-6f );
    h.redo();
    CHECK( e.numTracks() == 1 );
    h.undo();
    CHECK( e.numTracks() == 2 );

    // moving tracks
    e.moveTrack( 1, 0 );
    h.trackMoved( 1, 0 );
    tap();
    CHECK( e.trackName( 0 ) == "Vox" );
    h.undo();
    CHECK( e.trackName( 0 ) == "Keys" && e.trackName( 1 ) == "Vox" );

    // undo all the way back to an empty session, then redo it all
    while( h.undo() ) {}
    CHECK( e.numTracks() == 0 );
    while( h.redo() ) {}
    CHECK( e.numTracks() == 2 && e.trackName( 0 ) == "Vox" && e.trackName( 1 ) == "Keys" ); // the move is redone too
    CHECK( e.processor( 1, InstrumentSlot ) != nullptr );
    CHECK( e.clip( 1, 0 ).state != ClipState::Empty && e.clipName( 1, 0 ) == "Chords" );
    CHECK( e.clip( 0, 2 ).state != ClipState::Empty );

    // a new edit after undo drops the redo list
    h.undo();
    e.setPan( 0, 0.5f );
    tap();
    CHECK( !h.canRedo() );

    while( e.numTracks() > 0 ) h.removeTrack( 0 );
    std::cout << ( failures == 0 ? "ALL PASSED" : "FAILED" ) << std::endl;
    return failures == 0 ? 0 : 1;
}
