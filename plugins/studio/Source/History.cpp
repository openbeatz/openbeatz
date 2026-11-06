// SPDX-License-Identifier: AGPL-3.0-or-later

#include "History.h"

using namespace obzstudio;

History::History( StudioEngine& e, PluginHost& h ) : engine( e ), host( h )
{
    engine.beforeClipChange = [this]( int t, int s, const char* what ) {
        if( restoring > 0 ) return;
        auto& st = step( what );
        for( auto& i : st.items )
            if( i.kind == Kind::Clip && i.t == t && i.s == s ) return; // already kept in this step
        Item i;
        i.kind = Kind::Clip;
        i.t = t;
        i.s = s;
        i.clip = snapClip( t, s );
        st.items.push_back( std::move( i ) );
    };
    engine.beforeTrackChange = [this]( int t, const char* what ) {
        if( restoring > 0 ) return;
        const auto now = juce::Time::getMillisecondCounter();
        // a fader or knob being moved: one step for the whole move
        if( !collecting && !undos.empty() )
        {
            auto& last = undos.back();
            if( last.items.size() == 1 && last.items[0].kind == Kind::Props && last.items[0].t == t && last.items[0].what == what
                && now - last.touched < 1500 )
            {
                last.touched = now;
                return;
            }
        }
        auto& st = step( what );
        st.touched = now;
        for( auto& i : st.items )
            if( i.kind == Kind::Props && i.t == t ) return;
        Item i;
        i.kind = Kind::Props;
        i.t = t;
        i.what = what;
        i.props = snapProps( t );
        st.items.push_back( std::move( i ) );
    };
}

History::~History()
{
    *alive = false;
    engine.beforeClipChange = nullptr;
    engine.beforeTrackChange = nullptr;
}

void History::clear()
{
    undos.clear();
    redos.clear();
    collecting = false;
    ++changes;
}

History::Step& History::step( const juce::String& name )
{
    if( !collecting )
    {
        collecting = true;
        undos.push_back( Step{ name, {}, juce::Time::getMillisecondCounter() } );
        if( (int)undos.size() > MaxSteps ) undos.erase( undos.begin() );
        redos.clear();
        ++changes;
        juce::MessageManager::callAsync( [this, alive = alive] {
            if( !*alive || !collecting ) return;
            collecting = false;
            if( !undos.empty() && undos.back().items.empty() ) undos.pop_back();
            ++changes;
        } );
    }
    return undos.back();
}

// ---- undo / redo ----------------------------------------------------------------------------------

bool History::isNoop( const Step& s )
{
    for( const auto& i : s.items )
    {
        if( i.kind != Kind::Clip || !i.clip.empty ) return false;
        const auto now = engine.clip( i.t, i.s );
        if( now.state != ClipState::Empty || now.pending != Pending::None ) return false;
    }
    return true; // e.g. a recording that was asked for and then cancelled
}

bool History::canUndo()
{
    while( !undos.empty() && isNoop( undos.back() ) )
    {
        undos.pop_back();
        collecting = false; // (the step being filled may be the one dropped)
    }
    return !undos.empty();
}

juce::String History::undoName()
{
    return canUndo() ? undos.back().name : juce::String();
}

bool History::undo()
{
    collecting = false;
    if( !canUndo() ) return false;
    auto st = std::move( undos.back() );
    undos.pop_back();
    bool rebuild = false;
    ++restoring;
    for( auto it = st.items.rbegin(); it != st.items.rend(); ++it )
    {
        rebuild |= it->kind == Kind::Track || it->kind == Kind::Move || it->kind == Kind::Plugin;
        swap( *it );
    }
    --restoring;
    if( say ) say( "Undo: " + st.name );
    redos.push_back( std::move( st ) );
    finish( rebuild );
    return true;
}

bool History::redo()
{
    collecting = false;
    if( redos.empty() ) return false;
    auto st = std::move( redos.back() );
    redos.pop_back();
    bool rebuild = false;
    ++restoring;
    for( auto& i : st.items )
    {
        rebuild |= i.kind == Kind::Track || i.kind == Kind::Move || i.kind == Kind::Plugin;
        swap( i );
    }
    --restoring;
    if( say ) say( "Redo: " + st.name );
    undos.push_back( std::move( st ) );
    finish( rebuild );
    return true;
}

void History::finish( bool rebuild )
{
    ++changes;
    if( rebuild && rebuilt ) rebuilt();
}

void History::swap( Item& i )
{
    switch( i.kind )
    {
        case Kind::Clip:
        {
            auto now = snapClip( i.t, i.s );
            putClip( i.t, i.s, i.clip );
            i.clip = std::move( now );
            break;
        }
        case Kind::Props:
        {
            auto now = snapProps( i.t );
            putProps( i.t, i.props );
            i.props = now;
            break;
        }
        case Kind::Plugin:
        {
            auto now = snapPlugin( i.t, i.s );
            restorePlugin( i.t, i.s, i.plugin );
            i.plugin = std::move( now );
            break;
        }
        case Kind::Track:
        {
            if( i.track == nullptr ) return;
            std::unique_ptr<TrackSnap> now;
            if( i.track->present ) now = std::make_unique<TrackSnap>(); // the track isn't there now
            else now = snapTrack( i.t );
            putTrack( i.t, *i.track );
            i.track = std::move( now );
            break;
        }
        case Kind::Move:
            engine.moveTrack( i.s, i.t );
            std::swap( i.t, i.s );
            break;
    }
}

// ---- edits the app reports --------------------------------------------------------------------------

void History::beforePlugin( int track, int slot )
{
    if( restoring > 0 ) return;
    auto& st = step( slot == InstrumentSlot ? "instrument" : "effect" );
    Item i;
    i.kind = Kind::Plugin;
    i.t = track;
    i.s = slot;
    i.plugin = snapPlugin( track, slot );
    st.items.push_back( std::move( i ) );
}

void History::trackAdded( int track )
{
    if( restoring > 0 ) return;
    auto& st = step( "add track" );
    Item i;
    i.kind = Kind::Track;
    i.t = track;
    i.track = std::make_unique<TrackSnap>(); // before: no track
    st.items.push_back( std::move( i ) );
}

void History::beforeTrackRemoved( int track )
{
    if( restoring > 0 || track < 0 || track >= engine.numTracks() ) return;
    auto& st = step( "delete track" );
    Item i;
    i.kind = Kind::Track;
    i.t = track;
    i.track = snapTrack( track );
    st.items.push_back( std::move( i ) );
}

void History::trackMoved( int from, int to )
{
    if( restoring > 0 || from == to ) return;
    auto& st = step( "move track" );
    Item i;
    i.kind = Kind::Move;
    i.t = from;
    i.s = to;
    st.items.push_back( std::move( i ) );
}

// ---- snapshots ------------------------------------------------------------------------------------

History::ClipSnap History::snapClip( int t, int s )
{
    ClipSnap c;
    const auto st = engine.clip( t, s );
    if( st.state == ClipState::Empty || st.state == ClipState::Recording ) return c; // a recording in progress can't be kept
    c.name = engine.clipName( t, s );
    if( st.midi )
    {
        c.events = engine.clipMidi( t, s, c.beats );
        c.midi = true;
        c.empty = c.beats <= 0;
    }
    else
        c.empty = !engine.clipAudio( t, s, c.audio, c.beats );
    return c;
}

void History::putClip( int t, int s, const ClipSnap& c )
{
    if( c.empty ) { engine.deleteClip( t, s ); return; }
    const bool ok = c.midi ? engine.setClipMidi( t, s, c.events, c.beats ) : engine.setClipAudio( t, s, c.audio, c.beats );
    if( ok ) engine.setClipName( t, s, c.name );
}

History::Props History::snapProps( int t ) const
{
    Props p;
    p.volume = engine.volume( t );
    if( t == MasterTrack ) p.glue = engine.glue();
    if( t < 0 ) return p; // master or a send bus: just its level (and the master's Glue)
    p.name = engine.trackName( t );
    p.colour = engine.trackColour( t );
    p.pan = engine.pan( t );
    for( int b = 0; b < NumReturns; ++b ) p.sends[(size_t)b] = engine.send( t, b );
    for( int k = 0; k < (int)p.strip.size(); ++k ) p.strip[(size_t)k] = engine.strip( t, (Strip)k );
    return p;
}

void History::putProps( int t, const Props& p )
{
    engine.setVolume( t, p.volume );
    if( t == MasterTrack ) engine.setGlue( p.glue );
    if( t < 0 ) return;
    engine.setTrackName( t, p.name );
    engine.setTrackColour( t, p.colour );
    engine.setPan( t, p.pan );
    for( int b = 0; b < NumReturns; ++b ) engine.setSend( t, b, p.sends[(size_t)b] );
    for( int k = 0; k < (int)p.strip.size(); ++k ) engine.setStrip( t, (Strip)k, p.strip[(size_t)k] );
}

History::PluginSnap History::snapPlugin( int t, int slot ) const
{
    PluginSnap p;
    if( auto* proc = engine.processor( t, slot ) )
    {
        p.xml = host.describe( *proc );
        p.bypass = engine.bypass( t, slot );
    }
    return p;
}

void History::restorePlugin( int t, int slot, const PluginSnap& p )
{
    if( p.xml == nullptr ) { if( putPlugin ) putPlugin( t, slot, nullptr ); return; }
    const bool bypass = p.bypass;
    host.restore( *p.xml, engine.sampleRate(), engine.blockSize(),
                       [this, t, slot, bypass, alive = alive]( std::unique_ptr<juce::AudioProcessor> proc, const juce::String& err ) {
                           if( !*alive ) return;
                           if( proc == nullptr ) { if( say ) say( "Couldn't bring the plugin back: " + err ); return; }
                           if( putPlugin ) putPlugin( t, slot, std::move( proc ) );
                           engine.setBypass( t, slot, bypass );
                           if( rebuilt ) rebuilt();
                       } );
}

std::unique_ptr<History::TrackSnap> History::snapTrack( int t )
{
    auto k = std::make_unique<TrackSnap>();
    if( t < 0 || t >= engine.numTracks() ) return k;
    k->present = true;
    k->type = engine.trackType( t );
    k->props = snapProps( t );
    k->mute = engine.mute( t );
    k->solo = engine.solo( t );
    k->input = engine.input( t );
    k->monitor = engine.monitor( t );
    for( int s = 0; s < NumScenes; ++s ) k->clips[(size_t)s] = snapClip( t, s );
    for( int slot = InstrumentSlot; slot < MaxInserts; ++slot )
        if( engine.processor( t, slot ) != nullptr ) k->plugins.emplace_back( slot, snapPlugin( t, slot ) );
    return k;
}

void History::putTrack( int t, const TrackSnap& k )
{
    if( !k.present ) { if( removeTrack ) removeTrack( t ); return; }
    const int n = engine.addTrack( k.type, k.props.name );
    if( n < 0 ) return;
    if( n != t ) engine.moveTrack( n, t );
    putProps( t, k.props );
    engine.setMute( t, k.mute );
    engine.setSolo( t, k.solo );
    engine.setInput( t, k.input );
    engine.setMonitor( t, k.monitor );
    for( int s = 0; s < NumScenes; ++s ) putClip( t, s, k.clips[(size_t)s] );
    for( const auto& [slot, p] : k.plugins ) restorePlugin( t, slot, p );
}
