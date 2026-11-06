// SPDX-License-Identifier: AGPL-3.0-or-later

#include "SessionFile.h"
#include "Exporter.h"

using namespace obzstudio;

namespace sessionfile
{
juce::File sessionsFolder()
{
    auto f = juce::File::getSpecialLocation( juce::File::userDocumentsDirectory ).getChildFile( "OB Studio" );
    f.createDirectory();
    return f;
}

juce::File newSessionFolder( const juce::String& name )
{
    auto base = juce::File::createLegalFileName( name.trim().isEmpty() ? juce::String( "Session" ) : name.trim() );
    auto f = sessionsFolder().getChildFile( base );
    for( int i = 2; f.exists(); ++i ) f = sessionsFolder().getChildFile( base + " " + juce::String( i ) );
    return f;
}

namespace
{
    // the channel strip's knobs, by obzstudio::Strip
    constexpr int NumStripKeys = 6;
    const char* const stripKeys[NumStripKeys] = { "lowCut", "eqLow", "eqMid", "eqMidFreq", "eqHigh", "comp" };

    juce::String eventsToText( const std::vector<MidiEvent>& ev )
    {
        juce::String s;
        s.preallocateBytes( ev.size() * 20 );
        for( const auto& e : ev )
        {
            s << juce::String( e.beat, 5 ) << ":";
            for( int i = 0; i < e.size; ++i ) s << juce::String::toHexString( (int)e.data[i] ).paddedLeft( '0', 2 );
            s << ";";
        }
        return s;
    }

    std::vector<MidiEvent> textToEvents( const juce::String& text )
    {
        std::vector<MidiEvent> out;
        for( const auto& item : juce::StringArray::fromTokens( text, ";", "" ) )
        {
            if( !item.containsChar( ':' ) ) continue;
            MidiEvent e;
            e.beat = item.upToFirstOccurrenceOf( ":", false, false ).getDoubleValue();
            const auto hex = item.fromFirstOccurrenceOf( ":", false, false );
            e.size = (juce::uint8)juce::jmin( 3, hex.length() / 2 );
            for( int i = 0; i < e.size; ++i ) e.data[i] = (juce::uint8)hex.substring( i * 2, i * 2 + 2 ).getHexValue32();
            if( e.size > 0 ) out.push_back( e );
        }
        return out;
    }

    void addPlugin( juce::XmlElement& parent, PluginHost& host, juce::AudioProcessor* p, int slot, bool bypass )
    {
        if( p == nullptr ) return;
        auto e = host.describe( *p );
        e->setAttribute( "slot", slot );
        e->setAttribute( "bypass", bypass );
        parent.addChildElement( e.release() );
    }
}

juce::String save( StudioEngine& engine, PluginHost& host, const juce::File& folder, int clipBits, std::map<juce::String, juce::uint32>* cache )
{
    if( !folder.createDirectory() ) return "Can't make the folder " + folder.getFullPathName();
    auto audioDir = folder.getChildFile( "Audio" );
    audioDir.createDirectory();

    juce::XmlElement root( "OBStudioSession" );
    root.setAttribute( "version", 1 );
    root.setAttribute( "tempo", engine.tempo() );
    root.setAttribute( "quantize", (int)engine.quantize() );
    root.setAttribute( "recordBars", engine.recordLength() );
    root.setAttribute( "noteGrid", (int)engine.noteGrid_() );
    root.setAttribute( "metronome", engine.metronome() );
    root.setAttribute( "countIn", engine.countInOn() );
    root.setAttribute( "sampleRate", engine.sampleRate() );
    root.setAttribute( "limiter", engine.limiter() );

    juce::StringArray written;
    juce::String problems;
    for( int t = 0; t < engine.numTracks(); ++t )
    {
        auto* tx = root.createNewChildElement( "Track" );
        tx->setAttribute( "type", engine.trackType( t ) == TrackType::Midi ? "midi" : "audio" );
        tx->setAttribute( "name", engine.trackName( t ) );
        tx->setAttribute( "colour", engine.trackColour( t ).toString() );
        tx->setAttribute( "volume", engine.volume( t ) );
        tx->setAttribute( "pan", engine.pan( t ) );
        tx->setAttribute( "sendA", engine.send( t, 0 ) );
        tx->setAttribute( "sendB", engine.send( t, 1 ) );
        for( int k = 0; k < NumStripKeys; ++k ) tx->setAttribute( stripKeys[k], engine.strip( t, (Strip)k ) );
        tx->setAttribute( "mute", engine.mute( t ) );
        tx->setAttribute( "solo", engine.solo( t ) );
        tx->setAttribute( "arm", engine.arm( t ) );
        tx->setAttribute( "input", engine.input( t ) );
        tx->setAttribute( "monitor", (int)engine.monitor( t ) );
        addPlugin( *tx, host, engine.processor( t, InstrumentSlot ), InstrumentSlot, engine.bypass( t, InstrumentSlot ) );
        for( int s = 0; s < MaxInserts; ++s ) addPlugin( *tx, host, engine.processor( t, s ), s, engine.bypass( t, s ) );

        for( int s = 0; s < NumScenes; ++s )
        {
            const auto st = engine.clip( t, s );
            if( st.state == ClipState::Empty ) continue;
            auto* cx = tx->createNewChildElement( "Clip" );
            cx->setAttribute( "slot", s );
            cx->setAttribute( "name", engine.clipName( t, s ) );
            double beats = 0;
            if( st.midi )
            {
                const auto ev = engine.clipMidi( t, s, beats );
                cx->setAttribute( "beats", beats );
                cx->setAttribute( "events", eventsToText( ev ) );
            }
            else
            {
                const auto fname = "T" + juce::String( t + 1 ) + "-S" + juce::String( s + 1 ) + ".wav";
                const auto version = engine.clipVersion( t, s );
                if( cache != nullptr && cache->count( fname ) > 0 && ( *cache )[fname] == version && audioDir.getChildFile( fname ).existsAsFile() )
                {
                    written.add( fname ); // same audio as last time
                    cx->setAttribute( "beats", st.beats );
                    cx->setAttribute( "file", "Audio/" + fname );
                    continue;
                }
                juce::AudioBuffer<float> audio;
                if( !engine.clipAudio( t, s, audio, beats ) ) { problems << "Clip " << ( s + 1 ) << " on " << engine.trackName( t ) << " was still recording\n"; continue; }
                ExportSettings es;
                es.type = FileType::Wav;
                es.bits = clipBits == 32 ? 32 : 24;
                es.sampleRate = engine.sampleRate();
                es.dither = false;
                const auto tmp = audioDir.getChildFile( fname + ".tmp" );
                const auto err = exportBuffer( audio, engine.sampleRate(), tmp, es );
                if( err.isNotEmpty() ) { problems << err << "\n"; continue; }
                tmp.moveFileTo( audioDir.getChildFile( fname ) );
                written.add( fname );
                if( cache != nullptr ) ( *cache )[fname] = version;
                cx->setAttribute( "beats", beats );
                cx->setAttribute( "file", "Audio/" + fname );
            }
        }
    }
    auto* mx = root.createNewChildElement( "Master" );
    mx->setAttribute( "volume", engine.volume( MasterTrack ) );
    mx->setAttribute( "glue", engine.glue() );
    for( int s = 0; s < MaxInserts; ++s ) addPlugin( *mx, host, engine.processor( MasterTrack, s ), s, engine.bypass( MasterTrack, s ) );
    for( int b = 0; b < NumReturns; ++b )
    {
        auto* rx = root.createNewChildElement( "Return" );
        rx->setAttribute( "index", b );
        rx->setAttribute( "volume", engine.volume( returnTrack( b ) ) );
        for( int s = 0; s < MaxInserts; ++s ) addPlugin( *rx, host, engine.processor( returnTrack( b ), s ), s, engine.bypass( returnTrack( b ), s ) );
    }

    // audio files of clips that are gone
    for( const auto& f : audioDir.findChildFiles( juce::File::findFiles, false, "*.wav" ) )
        if( !written.contains( f.getFileName() ) ) f.deleteFile();

    const auto file = folder.getChildFile( FileName );
    const auto tmp = file.getSiblingFile( juce::String( FileName ) + ".tmp" );
    if( !root.writeTo( tmp ) || !tmp.moveFileTo( file ) ) return "Can't write " + file.getFullPathName();
    return problems;
}

bool hasSends( const juce::File& folder )
{
    auto xml = juce::XmlDocument::parse( folder.getChildFile( FileName ) );
    return xml != nullptr && xml->getChildByName( "Return" ) != nullptr;
}

void clear( StudioEngine& engine, PluginHost& host )
{
    engine.stop();
    engine.setGlue( 0.f );
    while( engine.numTracks() > 0 )
        for( auto& p : engine.removeTrack( engine.numTracks() - 1 ) ) { host.forget( p.get() ); p.reset(); }
    for( int bus : { MasterTrack, ReturnA, ReturnB } )
    {
        for( int s = 0; s < MaxInserts; ++s )
            if( auto old = engine.setProcessor( bus, s, nullptr ) ) { host.forget( old.get() ); old.reset(); }
        engine.setVolume( bus, 0.f );
    }
}

void load( StudioEngine& engine, PluginHost& host, const juce::File& folder, std::function<void( const juce::String& )> done )
{
    auto xml = juce::XmlDocument::parse( folder.getChildFile( FileName ) );
    if( xml == nullptr || !xml->hasTagName( "OBStudioSession" ) ) { done( "Not an OB Studio session: " + folder.getFullPathName() ); return; }
    clear( engine, host );

    engine.setTempo( xml->getDoubleAttribute( "tempo", 110.0 ) );
    engine.setQuantize( (Quantize)xml->getIntAttribute( "quantize", (int)Quantize::Bar ) );
    engine.setRecordBars( xml->getIntAttribute( "recordBars", 0 ) );
    engine.setNoteGrid( (NoteGrid)xml->getIntAttribute( "noteGrid", 0 ) );
    engine.setMetronome( xml->getBoolAttribute( "metronome", false ) );
    engine.setCountIn( xml->getBoolAttribute( "countIn", false ) );
    engine.setLimiter( xml->getBoolAttribute( "limiter", true ) );

    struct Job { int track, slot; bool bypass; std::unique_ptr<juce::XmlElement> xml; };
    auto jobs = std::make_shared<std::vector<Job>>();
    auto problems = std::make_shared<juce::String>();

    for( auto* tx : xml->getChildWithTagNameIterator( "Track" ) )
    {
        const auto type = tx->getStringAttribute( "type" ) == "midi" ? TrackType::Midi : TrackType::Audio;
        const int t = engine.addTrack( type, tx->getStringAttribute( "name" ) );
        if( t < 0 ) break;
        engine.setTrackColour( t, juce::Colour::fromString( tx->getStringAttribute( "colour", defaultTrackColour( t ).toString() ) ) );
        engine.setVolume( t, (float)tx->getDoubleAttribute( "volume", 0.0 ) );
        engine.setPan( t, (float)tx->getDoubleAttribute( "pan", 0.0 ) );
        engine.setSend( t, 0, (float)tx->getDoubleAttribute( "sendA", 0.0 ) );
        engine.setSend( t, 1, (float)tx->getDoubleAttribute( "sendB", 0.0 ) );
        for( int k = 0; k < NumStripKeys; ++k ) engine.setStrip( t, (Strip)k, (float)tx->getDoubleAttribute( stripKeys[k], k == (int)Strip::MidFreq ? 1000.0 : 0.0 ) );
        engine.setMute( t, tx->getBoolAttribute( "mute" ) );
        engine.setSolo( t, tx->getBoolAttribute( "solo" ) );
        engine.setArm( t, tx->getBoolAttribute( "arm" ) );
        engine.setInput( t, tx->getIntAttribute( "input", type == TrackType::Audio ? 0 : NoInput ) );
        engine.setMonitor( t, (Monitor)tx->getIntAttribute( "monitor", 0 ) );
        for( auto* cx : tx->getChildWithTagNameIterator( "Clip" ) )
        {
            const int s = cx->getIntAttribute( "slot" );
            const double beats = cx->getDoubleAttribute( "beats" );
            bool ok = false;
            if( type == TrackType::Midi ) ok = engine.setClipMidi( t, s, textToEvents( cx->getStringAttribute( "events" ) ), beats );
            else
            {
                juce::AudioBuffer<float> audio;
                const auto f = folder.getChildFile( cx->getStringAttribute( "file" ) );
                ok = loadAudioFile( f, engine.sampleRate(), audio, 3600.0 ) && engine.setClipAudio( t, s, audio, beats );
            }
            if( ok ) engine.setClipName( t, s, cx->getStringAttribute( "name" ) );
            else *problems << "Clip " << ( s + 1 ) << " on " << engine.trackName( t ) << " couldn't be loaded\n";
        }
        for( auto* px : tx->getChildWithTagNameIterator( "Plugin" ) )
            jobs->push_back( { t, px->getIntAttribute( "slot" ), px->getBoolAttribute( "bypass" ), std::make_unique<juce::XmlElement>( *px ) } );
    }
    if( auto* mx = xml->getChildByName( "Master" ) )
    {
        engine.setVolume( MasterTrack, (float)mx->getDoubleAttribute( "volume", 0.0 ) );
        engine.setGlue( (float)mx->getDoubleAttribute( "glue", 0.0 ) );
        for( auto* px : mx->getChildWithTagNameIterator( "Plugin" ) )
            jobs->push_back( { MasterTrack, px->getIntAttribute( "slot" ), px->getBoolAttribute( "bypass" ), std::make_unique<juce::XmlElement>( *px ) } );
    }
    for( auto* rx : xml->getChildWithTagNameIterator( "Return" ) )
    {
        const int b = rx->getIntAttribute( "index" );
        if( !juce::isPositiveAndBelow( b, NumReturns ) ) continue;
        engine.setVolume( returnTrack( b ), (float)rx->getDoubleAttribute( "volume", 0.0 ) );
        for( auto* px : rx->getChildWithTagNameIterator( "Plugin" ) )
            jobs->push_back( { returnTrack( b ), px->getIntAttribute( "slot" ), px->getBoolAttribute( "bypass" ), std::make_unique<juce::XmlElement>( *px ) } );
    }

    // plugins one after another (some load asynchronously)
    auto next = std::make_shared<std::function<void( size_t )>>();
    *next = [&engine, &host, jobs, problems, done, next]( size_t i ) {
        if( i >= jobs->size() ) { done( *problems ); *next = nullptr; return; }
        auto& j = ( *jobs )[i];
        host.restore( *j.xml, engine.sampleRate(), engine.blockSize(), [&engine, &host, jobs, problems, next, i]( std::unique_ptr<juce::AudioProcessor> p, const juce::String& err ) {
            auto& job = ( *jobs )[i];
            if( p == nullptr ) *problems << "Plugin not loaded: " << err << "\n";
            else
            {
                if( auto old = engine.setProcessor( job.track, job.slot, std::move( p ) ) ) { host.forget( old.get() ); }
                engine.setBypass( job.track, job.slot, job.bypass );
            }
            juce::MessageManager::callAsync( [next, i] { if( *next ) ( *next )( i + 1 ); } );
        } );
    };
    ( *next )( 0 );
}
} // namespace sessionfile
