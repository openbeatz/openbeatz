// SPDX-License-Identifier: AGPL-3.0-or-later

#include "SamplerEngine.h"

#include <algorithm>
#include <cmath>

namespace obzspl
{
namespace
{
    const char* const modeNames[] = { "One shot", "Note on" };
    const char* const offOn[] = { "Off", "On" };
    const char* const chokeNames[] = { "None", "1", "2", "3", "4" };
    const char* const voicingNames[] = { "Poly", "Mono" };

    const ParamInfo padInfos[NumPadParams] = {
        { "start", "Start", 0.f, 1.f, 0.f, nullptr, 0, false },
        { "end", "End", 0.f, 1.f, 1.f, nullptr, 0, false },
        { "tune", "Tune", -24.f, 24.f, 0.f, nullptr, 0, true },
        { "fine", "Fine", -50.f, 50.f, 0.f, nullptr, 0, false },
        { "level", "Level", 0.f, 1.f, 0.8f, nullptr, 0, false },
        { "pan", "Pan", -1.f, 1.f, 0.f, nullptr, 0, false },
        { "attack", "Attack", 0.f, 1.f, 0.f, nullptr, 0, false },
        { "decay", "Decay", 0.f, 1.f, 1.f, nullptr, 0, false },
        { "cutoff", "Filter", 0.f, 1.f, 1.f, nullptr, 0, false },
        { "reso", "Reso", 0.f, 1.f, 0.1f, nullptr, 0, false },
        { "velsens", "Velocity", 0.f, 1.f, 0.85f, nullptr, 0, false },
        { "mode", "Mode", 0.f, 1.f, 0.f, modeNames, 2, true },
        { "loop", "Loop", 0.f, 1.f, 0.f, offOn, 2, true },
        { "reverse", "Reverse", 0.f, 1.f, 0.f, offOn, 2, true },
        { "choke", "Choke", 0.f, 4.f, 0.f, chokeNames, 5, true },
        { "voicing", "Voicing", 0.f, 1.f, 0.f, voicingNames, 2, true },
    };

    const char* const characterNames[] = { "Clean", "Warm 16", "Gritty 12", "Dusty 26k" };
    const char* const gridNames[] = { "Off", "1/8", "1/8T", "1/16", "1/16T", "1/32" };

    constexpr float GlowSeconds = 0.18f, ChokeSeconds = 0.004f, EndFadeSeconds = 0.002f, MinAttack = 0.0004f;
    constexpr float InputThreshold = 0.03f; // about -30 dB

    float attackSeconds( float a ) { return juce::jmax( MinAttack, 2.f * a * a ); }
    float decaySeconds( float d ) { return 0.03f + 3.97f * d * d; }  // one-shot: time to fade away
    float releaseSeconds( float d ) { return 0.01f + 0.6f * d * d; } // note-on: after letting go
    float cutoffHz( float c ) { return 20.f * std::pow( 2.f, c * 10.f ); }

    inline float hermite( const float* d, int frames, double pos )
    {
        const int i = (int)pos;
        const float f = (float)( pos - i );
        auto at = [&]( int k ) { return d[juce::jlimit( 0, frames - 1, k )]; };
        const float xm1 = at( i - 1 ), x0 = at( i ), x1 = at( i + 1 ), x2 = at( i + 2 );
        const float c1 = 0.5f * ( x1 - xm1 );
        const float c2 = xm1 - 2.5f * x0 + 2.f * x1 - 0.5f * x2;
        const float c3 = 0.5f * ( x2 - xm1 ) + 1.5f * ( x0 - x1 );
        return ( ( c3 * f + c2 ) * f + c1 ) * f + x0;
    }
}

const ParamInfo& padParamInfo( int p ) { return padInfos[juce::jlimit( 0, NumPadParams - 1, p )]; }
const char* characterName( int c ) { return characterNames[juce::jlimit( 0, 3, c )]; }
const char* gridName( int g ) { return gridNames[juce::jlimit( 0, 5, g )]; }

int gridTicks( Grid g )
{
    switch( g )
    {
        case Grid::Eighth: return PPQ / 2;
        case Grid::EighthTriplet: return PPQ / 3;
        case Grid::Sixteenth: return PPQ / 4;
        case Grid::SixteenthTriplet: return PPQ / 6;
        case Grid::ThirtySecond: return PPQ / 8;
        default: return 0;
    }
}

juce::String padValueText( int p, float v )
{
    const auto& info = padParamInfo( p );
    if( info.choices ) return info.choices[juce::jlimit( 0, info.numChoices - 1, (int)std::lround( v ) )];
    switch( p )
    {
        case Tune: { const int st = (int)std::lround( v ); return ( st > 0 ? "+" : "" ) + juce::String( st ) + " st"; }
        case Fine: { const int ct = (int)std::lround( v ); return ( ct > 0 ? "+" : "" ) + juce::String( ct ) + " ct"; }
        case Pan:
            if( std::abs( v ) < 0.02f ) return "C";
            return ( v < 0 ? "L" : "R" ) + juce::String( (int)std::lround( std::abs( v ) * 100 ) );
        case Attack: { const float s = attackSeconds( v ); return s < 1.f ? juce::String( (int)std::lround( s * 1000 ) ) + " ms" : juce::String( s, 2 ) + " s"; }
        case Decay:
            if( v >= 0.995f ) return "Full";
            return juce::String( decaySeconds( v ), 2 ) + " s";
        case Cutoff:
            if( v >= 0.995f ) return "Open";
            { const float hz = cutoffHz( v ); return hz < 1000.f ? juce::String( (int)hz ) + " Hz" : juce::String( hz / 1000.f, 1 ) + " k"; }
        case Start: case End: return juce::String( v * 100.f, 1 ) + "%";
        default: return juce::String( (int)std::lround( v * 100 ) ) + "%";
    }
}

// =================================================================================================

SamplerEngine::SamplerEngine()
{
    for( int p = 0; p < NumPads; ++p )
    {
        for( int k = 0; k < NumPadParams; ++k ) params[(size_t)p][(size_t)k].store( padInfos[k].def );
        glow[(size_t)p] = 0.f;
        progress[(size_t)p] = -1.f;
        pendingSample[(size_t)p] = nullptr;
        postSeq[(size_t)p] = 0;
        appliedSeq[(size_t)p] = 0;
    }
    for( int s = 0; s < NumSequences; ++s )
    {
        sequences[(size_t)s].events.reserve( MaxEvents );
        views[(size_t)s].events.reserve( MaxEvents );
        seqBars[(size_t)s] = sequences[(size_t)s].bars;
        seqCount[(size_t)s] = 0;
    }
    for( auto& u : undoStack ) u.reserve( MaxEvents );
    for( auto& r : redoStack ) r.reserve( MaxEvents );
    taps.reserve( 16 );
    publish();
}

void SamplerEngine::prepare( double sampleRate, int maxBlockSize )
{
    sr = sampleRate;
    maxBlock = juce::jmax( 16, maxBlockSize );
    scratchR.assign( (size_t)maxBlock, 0.f );
    const int recFrames = (int)( MaxRecordSeconds * sr );
    if( recBuf.getNumSamples() != recFrames ) recBuf.setSize( 2, recFrames );
    recRate = sr;
    for( auto& v : voices ) v.active = false;
}

// ---- samples ------------------------------------------------------------------------------------

void SamplerEngine::assignSample( int pad, SamplePtr s, bool resetTrim )
{
    if( !juce::isPositiveAndBelow( pad, NumPads ) ) return;
    auto old = owner[(size_t)pad];
    owner[(size_t)pad] = s;
    const int seqNo = postSeq[(size_t)pad].load() + 1;
    retired.push_back( { old, pad, seqNo } );
    pendingSample[(size_t)pad].store( s.get(), std::memory_order_release );
    postSeq[(size_t)pad].store( seqNo, std::memory_order_release );
    if( resetTrim )
    {
        setPadParam( pad, Start, 0.f );
        setPadParam( pad, End, 1.f );
    }
    ++changed;
}

void SamplerEngine::collectGarbage()
{
    retired.erase( std::remove_if( retired.begin(), retired.end(),
                                   [this]( const Retired& r ) { return r.s == nullptr || appliedSeq[(size_t)r.pad].load() >= r.seq; } ),
                   retired.end() );
}

void SamplerEngine::applySwaps()
{
    for( int p = 0; p < NumPads; ++p )
    {
        const int want = postSeq[(size_t)p].load( std::memory_order_acquire );
        if( want == appliedLocal[(size_t)p] ) continue;
        const Sample* s = pendingSample[(size_t)p].load( std::memory_order_acquire );
        for( auto& v : voices )
            if( v.active && v.pad == p && v.s != s ) v.active = false;
        live[(size_t)p] = s;
        appliedLocal[(size_t)p] = want;
        appliedSeq[(size_t)p].store( want, std::memory_order_release );
    }
}

void SamplerEngine::chop( int pad, int slices )
{
    auto s = sampleOn( pad );
    if( s == nullptr || slices < 2 ) return;
    const float a = padParam( pad, Start ), b = padParam( pad, End );
    const float lo = juce::jmin( a, b ), hi = juce::jmax( a, b );
    // copy the source pad's sound settings onto every slice, then give each its own part
    std::array<float, NumPadParams> src{};
    for( int k = 0; k < NumPadParams; ++k ) src[(size_t)k] = padParam( pad, k );
    for( int i = 0; i < slices; ++i )
    {
        const int target = ( pad + i ) % NumPads;
        if( target != pad ) assignSample( target, s, false );
        for( int k = 0; k < NumPadParams; ++k ) setPadParam( target, k, src[(size_t)k] );
        setPadParam( target, Start, lo + ( hi - lo ) * (float)i / (float)slices );
        setPadParam( target, End, lo + ( hi - lo ) * (float)( i + 1 ) / (float)slices );
        setPadParam( target, Loop, 0.f );
    }
    ++changed;
}

// ---- pad settings -------------------------------------------------------------------------------

void SamplerEngine::setPadParam( int pad, int p, float v )
{
    if( !juce::isPositiveAndBelow( pad, NumPads ) || !juce::isPositiveAndBelow( p, (int)NumPadParams ) ) return;
    const auto& info = padInfos[p];
    v = juce::jlimit( info.min, info.max, v );
    if( info.stepped ) v = std::round( v );
    params[(size_t)pad][(size_t)p].store( v, std::memory_order_relaxed );
}

void SamplerEngine::resetPad( int pad )
{
    for( int k = 0; k < NumPadParams; ++k ) setPadParam( pad, k, padInfos[k].def );
}

// ---- commands -----------------------------------------------------------------------------------

void SamplerEngine::post( Cmd c, int a, int b, int cc )
{
    const juce::SpinLock::ScopedLockType sl( writeLock );
    int s1, n1, s2, n2;
    fifo.prepareToWrite( 1, s1, n1, s2, n2 );
    if( n1 > 0 ) commands[(size_t)s1] = { c, a, b, cc };
    else if( n2 > 0 ) commands[(size_t)s2] = { c, a, b, cc };
    fifo.finishedWrite( n1 + n2 );
}

void SamplerEngine::hit( int pad, int velocity, int semis ) { post( Cmd::Hit, pad, velocity, semis ); }
void SamplerEngine::release( int pad ) { post( Cmd::Release, pad ); }
void SamplerEngine::allSoundOff() { post( Cmd::AllOff ); }
void SamplerEngine::play() { post( Cmd::Play ); }
void SamplerEngine::stop() { post( Cmd::Stop ); }
void SamplerEngine::toggleRecord() { post( Cmd::Record ); }
void SamplerEngine::selectSequence( int s ) { post( Cmd::SelectSeq, juce::jlimit( 0, NumSequences - 1, s ) ); }
void SamplerEngine::setBars( int bars ) { post( Cmd::SetBars, juce::jlimit( 1, MaxBars, bars ) ); }
void SamplerEngine::doubleSequence() { post( Cmd::Double ); }
void SamplerEngine::clearSequence() { post( Cmd::ClearSeq ); }
void SamplerEngine::undo() { post( Cmd::Undo ); }
void SamplerEngine::redo() { post( Cmd::Redo ); }
void SamplerEngine::toggleStep( int pad, int t, int velocity ) { post( Cmd::Step, pad, t, velocity ); }
void SamplerEngine::clearPadEvents( int pad ) { post( Cmd::ClearPad, pad ); }
void SamplerEngine::setNoteRepeat( bool on ) { noteRepeat = on; post( Cmd::Repeat, on ? 1 : 0 ); }
void SamplerEngine::setErase( bool on ) { erase = on; post( Cmd::Erase, on ? 1 : 0 ); }
void SamplerEngine::tapTempo() { post( Cmd::Tap ); }
void SamplerEngine::resample( int pad ) { post( Cmd::Resample, pad ); }
void SamplerEngine::recordInput( int pad, bool waitForSound ) { post( Cmd::RecordInput, pad, waitForSound ? 1 : 0 ); }
void SamplerEngine::stopRecording() { post( Cmd::RecStop ); }
void SamplerEngine::cancelRecording() { post( Cmd::RecCancel ); }

void SamplerEngine::setTempo( double b ) { bpm = juce::jlimit( 30.0, 300.0, b ); ++changed; }

void SamplerEngine::runCommands()
{
    int s1, n1, s2, n2;
    fifo.prepareToRead( fifo.getNumReady(), s1, n1, s2, n2 );
    for( int i = 0; i < n1; ++i ) run( commands[(size_t)( s1 + i )] );
    for( int i = 0; i < n2; ++i ) run( commands[(size_t)( s2 + i )] );
    fifo.finishedRead( n1 + n2 );
}

void SamplerEngine::run( const Command& c )
{
    switch( c.cmd )
    {
        case Cmd::Hit: handleLive( c.a, c.b, c.c, true, tick ); break;
        case Cmd::Release: handleLive( c.a, 0, 0, false, tick ); break;
        case Cmd::AllOff:
            for( auto& v : voices ) if( v.active ) chokeVoice( v );
            break;
        case Cmd::Play: startTransport( recording.load() && countIn.load() ); break;
        case Cmd::Stop:
            if( running.load() || followingHost ) stopTransport();
            else for( auto& v : voices ) if( v.active ) chokeVoice( v ); // stop twice: silence
            break;
        case Cmd::Record:
            if( !recording.load() )
            {
                recording = true;
                passHadRecording = false;
                if( !running.load() ) startTransport( countIn.load() );
            }
            else
                recording = false;
            ++changed;
            break;
        case Cmd::SelectSeq:
            if( running.load() && c.a != seqIndex ) seqPending = c.a;
            else if( c.a != seqIndex )
            {
                seqIndex = c.a;
                seqNow = c.a;
                seqPending = -1;
                undoCount = 0; redoCount = 0;
                publish();
            }
            ++changed;
            break;
        case Cmd::SetBars:
            if( c.a != seq().bars )
            {
                pushUndo();
                seq().bars = c.a;
                auto& ev = seq().events;
                ev.erase( std::remove_if( ev.begin(), ev.end(), [&]( const Event& e ) { return e.tick >= c.a * TicksPerBar; } ), ev.end() );
                if( tick >= seqLength() ) { tick = std::fmod( tick, (double)seqLength() ); scanStart = tick; }
                publish();
            }
            break;
        case Cmd::Double:
            if( seq().bars * 2 <= MaxBars )
            {
                pushUndo();
                const int len = seqLength();
                const size_t n = seq().events.size();
                for( size_t i = 0; i < n && seq().events.size() < (size_t)MaxEvents; ++i )
                {
                    auto e = seq().events[i];
                    e.tick += len;
                    e.id = nextId++;
                    e.skipPass = -1;
                    seq().events.push_back( e );
                }
                seq().bars *= 2;
                publish();
            }
            break;
        case Cmd::ClearSeq:
            if( !seq().events.empty() ) { pushUndo(); seq().events.clear(); publish(); }
            break;
        case Cmd::Undo:
            if( undoCount.load() > 0 )
            {
                redoStack[(size_t)redoTop] = seq().events;
                redoBars[(size_t)redoTop] = seq().bars;
                redoTop = ( redoTop + 1 ) % UndoDepth;
                redoCount = juce::jmin( UndoDepth, redoCount.load() + 1 );
                undoTop = ( undoTop + UndoDepth - 1 ) % UndoDepth;
                seq().events = undoStack[(size_t)undoTop];
                seq().bars = undoBars[(size_t)undoTop];
                undoCount = undoCount.load() - 1;
                passHadRecording = false;
                publish();
            }
            break;
        case Cmd::Redo:
            if( redoCount.load() > 0 )
            {
                undoStack[(size_t)undoTop] = seq().events;
                undoBars[(size_t)undoTop] = seq().bars;
                undoTop = ( undoTop + 1 ) % UndoDepth;
                undoCount = juce::jmin( UndoDepth, undoCount.load() + 1 );
                redoTop = ( redoTop + UndoDepth - 1 ) % UndoDepth;
                seq().events = redoStack[(size_t)redoTop];
                seq().bars = redoBars[(size_t)redoTop];
                redoCount = redoCount.load() - 1;
                publish();
            }
            break;
        case Cmd::Step:
        {
            const int step = gridTicks( Grid::Sixteenth );
            if( c.b < 0 || c.b >= seqLength() || !juce::isPositiveAndBelow( c.a, NumPads ) ) break;
            pushUndo();
            auto& ev = seq().events;
            const auto before = ev.size();
            ev.erase( std::remove_if( ev.begin(), ev.end(), [&]( const Event& e ) { return e.pad == c.a && e.tick >= c.b && e.tick < c.b + step; } ),
                      ev.end() );
            if( ev.size() == before )
            {
                Event e;
                e.tick = c.b; e.pad = (short)c.a; e.vel = (unsigned char)juce::jlimit( 1, 127, c.c ); e.length = step; e.id = nextId++;
                addEvent( e );
            }
            publish();
            break;
        }
        case Cmd::ClearPad:
        {
            auto& ev = seq().events;
            if( std::none_of( ev.begin(), ev.end(), [&]( const Event& e ) { return e.pad == c.a; } ) ) break;
            pushUndo();
            ev.erase( std::remove_if( ev.begin(), ev.end(), [&]( const Event& e ) { return e.pad == c.a; } ), ev.end() );
            publish();
            break;
        }
        case Cmd::Repeat:
            if( c.a ) repeatClock = 0.0;
            break;
        case Cmd::Erase: eraseUndone = false; break;
        case Cmd::Tap:
        {
            const double secs = 2.0 * sr;
            if( !taps.empty() && (double)( clock - taps.back() ) > secs ) taps.clear();
            if( taps.size() >= 8 ) taps.erase( taps.begin() );
            taps.push_back( clock );
            if( taps.size() >= 2 )
            {
                const double avg = (double)( taps.back() - taps.front() ) / (double)( taps.size() - 1 );
                if( avg > 0 ) { bpm = juce::jlimit( 30.0, 300.0, std::round( 60.0 * sr / avg * 10.0 ) / 10.0 ); ++changed; }
            }
            break;
        }
        case Cmd::Resample:
            if( recBuf.getNumSamples() == 0 || !juce::isPositiveAndBelow( c.a, NumPads ) ) break;
            recSourceA = (int)RecSource::Output;
            recPadA = c.a;
            recPos = 0;
            recSecondsA = 0.f;
            if( running.load() && !countingIn.load() )
                recStateA = (int)RecState::Armed; // starts at the top of the next loop
            else
            {
                startTransport( false );
                recWant = (juce::int64)std::llround( seqLength() * samplesPerTick() );
                recStartOffset = 0;
                recStateA = (int)RecState::Recording;
            }
            ++changed;
            break;
        case Cmd::RecordInput:
            if( recBuf.getNumSamples() == 0 || !juce::isPositiveAndBelow( c.a, NumPads ) ) break;
            recSourceA = (int)RecSource::Input;
            recPadA = c.a;
            recPos = 0;
            recSecondsA = 0.f;
            recWant = recBuf.getNumSamples();
            recWaitSound = c.b != 0;
            recStartOffset = 0;
            recStateA = (int)( recWaitSound ? RecState::Armed : RecState::Recording );
            ++changed;
            break;
        case Cmd::RecStop:
            if( recStateA.load() == (int)RecState::Recording && recPos > 0 ) recStateA = (int)RecState::Done;
            else if( recStateA.load() != (int)RecState::Done ) recStateA = (int)RecState::Idle;
            ++changed;
            break;
        case Cmd::RecCancel:
            if( recStateA.load() != (int)RecState::Done ) recStateA = (int)RecState::Idle;
            ++changed;
            break;
    }
}

// ---- sequences ----------------------------------------------------------------------------------

void SamplerEngine::addEvent( const Event& e )
{
    auto& ev = seq().events;
    if( ev.size() >= (size_t)MaxEvents ) return;
    auto it = std::upper_bound( ev.begin(), ev.end(), e.tick, []( int t, const Event& x ) { return t < x.tick; } );
    ev.insert( it, e );
}

void SamplerEngine::pushUndo()
{
    undoStack[(size_t)undoTop] = seq().events;
    undoBars[(size_t)undoTop] = seq().bars;
    undoTop = ( undoTop + 1 ) % UndoDepth;
    undoCount = juce::jmin( UndoDepth, undoCount.load() + 1 );
    redoCount = 0;
}

void SamplerEngine::publish()
{
    seqBars[(size_t)seqIndex] = seq().bars;
    seqCount[(size_t)seqIndex] = (int)seq().events.size();
    viewDirty = true;
    if( viewLock.tryEnter() )
    {
        auto& v = views[(size_t)seqIndex];
        v.bars = seq().bars;
        v.events = seq().events; // capacity reserved: no allocation
        v.version = ++viewVersion;
        viewLock.exit();
        viewDirty = false;
    }
    ++changed;
}

bool SamplerEngine::getView( SequenceView& out ) const
{
    const juce::SpinLock::ScopedLockType sl( viewLock );
    const auto& v = views[(size_t)juce::jlimit( 0, NumSequences - 1, seqNow.load() )];
    if( v.version == out.version && out.version >= 0 ) return false;
    out.bars = v.bars;
    out.events = v.events;
    out.version = v.version;
    return true;
}

std::vector<SequenceView> SamplerEngine::getSequences() const
{
    const juce::SpinLock::ScopedLockType sl( viewLock );
    return std::vector<SequenceView>( views.begin(), views.end() );
}

void SamplerEngine::setSequences( const std::vector<SequenceView>& all )
{
    {
        const juce::SpinLock::ScopedLockType sl( loadLock );
        pendingLoad = all;
        for( auto& s : pendingLoad )
        {
            s.bars = juce::jlimit( 1, MaxBars, s.bars );
            s.events.erase( std::remove_if( s.events.begin(), s.events.end(),
                                            [&]( const Event& e ) { return e.tick < 0 || e.tick >= s.bars * TicksPerBar || e.pad < 0 || e.pad >= NumPads; } ),
                            s.events.end() );
            std::stable_sort( s.events.begin(), s.events.end(), []( const Event& a, const Event& b ) { return a.tick < b.tick; } );
            if( s.events.size() > (size_t)MaxEvents ) s.events.resize( (size_t)MaxEvents );
        }
        pendingLoad.resize( NumSequences );
    }
    {
        // the saved copy follows at once (so saving again before any audio ran keeps it)
        const juce::SpinLock::ScopedLockType sl( viewLock );
        for( int i = 0; i < NumSequences; ++i )
        {
            views[(size_t)i].bars = pendingLoad[(size_t)i].bars;
            views[(size_t)i].events = pendingLoad[(size_t)i].events;
            views[(size_t)i].version = ++viewVersion;
            seqBars[(size_t)i] = views[(size_t)i].bars;
            seqCount[(size_t)i] = (int)views[(size_t)i].events.size();
        }
    }
    loadPending = true;
    ++changed;
}

void SamplerEngine::copyFrom( const SamplerEngine& o )
{
    for( int p = 0; p < NumPads; ++p )
    {
        for( int k = 0; k < NumPadParams; ++k ) params[(size_t)p][(size_t)k].store( o.padParam( p, k ) );
        owner[(size_t)p] = o.owner[(size_t)p];
        live[(size_t)p] = owner[(size_t)p].get();
        pendingSample[(size_t)p] = live[(size_t)p];
        postSeq[(size_t)p] = appliedLocal[(size_t)p] = 0;
        appliedSeq[(size_t)p] = 0;
    }
    bpm = o.bpm.load();
    swing = o.swing.load();
    quantize = o.quantize.load();
    character = o.character.load();
    master = o.master.load();
    const auto all = o.getSequences();
    for( int i = 0; i < NumSequences; ++i )
    {
        sequences[(size_t)i].bars = all[(size_t)i].bars;
        sequences[(size_t)i].events = all[(size_t)i].events;
        for( auto& e : sequences[(size_t)i].events ) e.skipPass = -1;
    }
    seqIndex = o.seqNow.load();
    seqNow = seqIndex;
    for( int i = 0; i < NumSequences; ++i ) { const int keep = seqIndex; seqIndex = i; publish(); seqIndex = keep; }
}

double SamplerEngine::swungTick( const Event& e ) const
{
    const float sw = swing.load( std::memory_order_relaxed );
    if( sw <= 50.01f ) return e.tick;
    const int unit = quantize.load( std::memory_order_relaxed ) == (int)Grid::Eighth ? PPQ / 2 : PPQ / 4;
    if( e.tick % ( 2 * unit ) != unit ) return e.tick;
    return e.tick + ( sw / 100.0 * 2.0 * unit - unit );
}

void SamplerEngine::recordHit( int pad, int vel, int semis, double atTick )
{
    if( !passHadRecording ) { pushUndo(); passHadRecording = true; }
    const int len = seqLength();
    const int grid = gridTicks( quantizeGrid() );
    int q = grid > 0 ? (int)std::lround( atTick / grid ) * grid : (int)std::lround( atTick );
    Event e;
    e.pad = (short)pad;
    e.vel = (unsigned char)juce::jlimit( 1, 127, vel );
    e.semis = (signed char)juce::jlimit( -48, 48, semis );
    e.length = juce::jmax( 1, grid > 0 ? grid / 2 : PPQ / 8 );
    e.id = nextId++;
    if( q >= len ) { q -= len; e.tick = q; e.skipPass = pass + 1; }
    else
    {
        e.tick = juce::jmax( 0, q );
        if( swungTick( e ) > atTick ) e.skipPass = pass; // already heard it: not again in this pass
    }
    addEvent( e );
    publish();
}

// ---- playing ------------------------------------------------------------------------------------

void SamplerEngine::mapPad( int& pad, int& vel, int& semis ) const
{
    const auto mode = (SixteenLevels)sixteen.load();
    if( mode != SixteenLevels::Off )
    {
        const int i = pad % PadsPerBank;
        pad = sixteenSource.load();
        if( mode == SixteenLevels::Tune ) semis += i - 8; // pad 9 = the sound as it is
        else vel = 8 * ( i + 1 ) - 1;                     // pad 16 = hardest
    }
    if( fullLevel.load() && mode != SixteenLevels::Velocity ) vel = 127;
    vel = juce::jlimit( 1, 127, vel );
}

void SamplerEngine::handleLive( int phys, int vel, int semis, bool on, double atTick )
{
    if( !juce::isPositiveAndBelow( phys, NumPads ) ) return;
    if( on )
    {
        int pad = phys;
        mapPad( pad, vel, semis );
        padHeld[(size_t)phys] = true;
        heldPad[(size_t)phys] = pad;
        heldVel[(size_t)phys] = vel;
        heldSemis[(size_t)phys] = semis;
        openRecId[(size_t)phys] = 0;
        glow[(size_t)phys] = 1.f;
        if( noteRepeat.load() )
        {
            if( running.load() ) return; // plays on the grid
            repeatClock = 0.0;
        }
        startVoice( pad, vel, semis, -1, true );
        if( recording.load() && running.load() && atTick >= 0.0 )
        {
            recordHit( pad, vel, semis, atTick );
            // remember it, so letting go of the pad sets how long it's held
            openRecId[(size_t)phys] = nextId - 1;
            openRecTick[(size_t)phys] = atTick;
        }
    }
    else
    {
        if( !padHeld[(size_t)phys] ) return;
        padHeld[(size_t)phys] = false;
        releasePad( heldPad[(size_t)phys], heldSemis[(size_t)phys] );
        if( openRecId[(size_t)phys] != 0 )
        {
            const int len = seqLength();
            double held = atTick - openRecTick[(size_t)phys];
            if( held < 0 ) held += len;
            for( auto& e : seq().events )
                if( e.id == openRecId[(size_t)phys] ) { e.length = juce::jlimit( 1, len, (int)std::lround( held ) ); break; }
            openRecId[(size_t)phys] = 0;
            publish();
        }
    }
}

void SamplerEngine::repeatHit( int phys, double atTick )
{
    const int pad = heldPad[(size_t)phys], vel = heldVel[(size_t)phys], semis = heldSemis[(size_t)phys];
    const int grid = juce::jmax( 1, gridTicks( quantizeGrid() ) );
    glow[(size_t)phys] = 1.f;
    startVoice( pad, vel, semis, (juce::int64)( grid * 0.5 * samplesPerTick() ), false );
    if( recording.load() && running.load() && atTick >= 0.0 )
    {
        if( !passHadRecording ) { pushUndo(); passHadRecording = true; }
        Event e;
        e.pad = (short)pad; e.vel = (unsigned char)vel; e.semis = (signed char)semis; e.length = juce::jmax( 1, grid / 2 ); e.id = nextId++;
        e.tick = juce::jlimit( 0, seqLength() - 1, (int)std::lround( atTick ) );
        e.skipPass = pass;
        addEvent( e );
        publish();
    }
}

void SamplerEngine::startVoice( int pad, int vel, int semis, juce::int64 gateSamples, bool byFinger )
{
    const Sample* s = live[(size_t)pad];
    glow[(size_t)pad] = 1.f;
    if( s == nullptr || s->frames() < 2 ) return;
    const auto P = [&]( int k ) { return params[(size_t)pad][(size_t)k].load( std::memory_order_relaxed ); };

    // mono pads and choke groups cut what's already sounding
    const int group = (int)P( Choke );
    const bool mono = P( Voicing ) >= 0.5f;
    for( auto& v : voices )
    {
        if( !v.active || v.stage == 4 ) continue;
        if( ( mono && v.pad == pad ) || ( group > 0 && v.pad != pad && (int)params[(size_t)v.pad][(size_t)Choke].load() == group ) ) chokeVoice( v );
    }

    Voice* v = nullptr;
    for( auto& c : voices ) if( !c.active ) { v = &c; break; }
    if( v == nullptr ) // all busy: take the oldest
    {
        v = &voices[0];
        for( auto& c : voices ) if( c.age < v->age ) v = &c;
    }

    const int frames = s->frames();
    double a = P( Start ) * ( frames - 1 ), b = P( End ) * ( frames - 1 );
    if( b < a ) std::swap( a, b );
    if( b - a < 2.0 ) return;

    Voice& x = *v;
    x = Voice{};
    x.active = true;
    x.pad = pad;
    x.semis = semis;
    x.age = ++voiceAge;
    x.s = s;
    x.from = a;
    x.to = b;
    x.reverse = P( Reverse ) >= 0.5f;
    x.loop = P( Loop ) >= 0.5f;
    x.gate = P( Mode ) >= 0.5f || x.loop;
    x.held = byFinger;
    x.gateLeft = byFinger ? -1 : gateSamples;
    x.pos = x.reverse ? b : a;
    const double pitch = P( Tune ) + semis + P( Fine ) / 100.0;
    x.inc = s->rate / sr * std::pow( 2.0, pitch / 12.0 );

    const float att = attackSeconds( P( Attack ) );
    x.attackStep = 1.f / juce::jmax( 1.f, att * (float)sr );
    x.env = 0.f;
    x.stage = 0;
    const float d = P( Decay );
    x.decayMul = ( !x.gate && d < 0.995f ) ? std::exp( std::log( 0.001f ) / ( decaySeconds( d ) * (float)sr ) ) : 1.f;
    x.releaseMul = std::exp( std::log( 0.001f ) / ( releaseSeconds( d ) * (float)sr ) );
    x.endFade = EndFadeSeconds * sr;

    const float sens = P( VelSens );
    const float vg = ( 1.f - sens ) + sens * std::pow( (float)vel / 127.f, 1.5f );
    const float lvl = P( Level ) * vg;
    const float pan = P( Pan );
    const float ang = ( pan + 1.f ) * juce::MathConstants<float>::pi * 0.25f;
    x.gainL = lvl * std::cos( ang ) * juce::MathConstants<float>::sqrt2;
    x.gainR = lvl * std::sin( ang ) * juce::MathConstants<float>::sqrt2;

    const float cut = P( Cutoff );
    x.filter = cut < 0.995f;
    if( x.filter )
    {
        const float fc = juce::jmin( cutoffHz( cut ), (float)sr * 0.45f );
        x.g = std::tan( juce::MathConstants<float>::pi * fc / (float)sr );
        x.k = 2.f - 1.9f * P( Resonance );
    }
}

void SamplerEngine::chokeVoice( Voice& v )
{
    v.stage = 4;
    v.chokeStep = v.env / juce::jmax( 1.f, ChokeSeconds * (float)sr );
}

void SamplerEngine::releasePad( int pad, int semis )
{
    for( auto& v : voices )
        if( v.active && v.held && v.pad == pad && v.semis == semis )
        {
            v.held = false;
            if( v.gate && v.stage < 3 ) v.stage = 3;
        }
}

void SamplerEngine::renderVoices( float* L, float* R, int from, int to )
{
    if( to <= from ) return;
    const int ch = character.load( std::memory_order_relaxed );
    const float holdRate = ch == (int)Character::Gritty ? 40000.f : ch == (int)Character::Dusty ? 26040.f : 0.f;
    const float holdInc = holdRate > 0 ? holdRate / (float)sr : 0.f;
    const bool crush = ch == (int)Character::Gritty || ch == (int)Character::Dusty;
    const double bendMul = std::pow( 2.0, bend.load( std::memory_order_relaxed ) / 12.0 );

    for( auto& v : voices )
    {
        if( !v.active ) continue;
        const float* dL = v.s->audio.getReadPointer( 0 );
        const float* dR = v.s->audio.getNumChannels() > 1 ? v.s->audio.getReadPointer( 1 ) : dL;
        const int frames = v.s->frames();
        for( int i = from; i < to; ++i )
        {
            // envelope
            switch( v.stage )
            {
                case 0: v.env += v.attackStep; if( v.env >= 1.f ) { v.env = 1.f; v.stage = v.decayMul < 1.f ? 2 : 1; } break;
                case 1: break;
                case 2: v.env *= v.decayMul; break;
                case 3: v.env *= v.releaseMul; break;
                case 4: v.env -= v.chokeStep; break;
            }
            if( v.gateLeft >= 0 && --v.gateLeft < 0 && v.gate && v.stage < 3 ) v.stage = 3;
            if( ( v.stage >= 2 && v.env < 0.0005f ) || v.env <= 0.f ) { v.active = false; break; }

            // read the sample (an old sampler holds each value at its own rate, in 12 bits)
            float sL, sR;
            if( holdInc > 0.f )
            {
                v.holdPhase += holdInc;
                if( v.holdPhase >= 1.f )
                {
                    v.holdPhase -= 1.f;
                    v.heldL = hermite( dL, frames, v.pos );
                    v.heldR = dR == dL ? v.heldL : hermite( dR, frames, v.pos );
                    if( crush ) { v.heldL = std::round( v.heldL * 2048.f ) / 2048.f; v.heldR = std::round( v.heldR * 2048.f ) / 2048.f; }
                }
                sL = v.heldL; sR = v.heldR;
            }
            else
            {
                sL = hermite( dL, frames, v.pos );
                sR = dR == dL ? sL : hermite( dR, frames, v.pos );
            }

            if( v.filter )
            {
                const float a1 = 1.f / ( 1.f + v.g * ( v.g + v.k ) ), a2 = v.g * a1, a3 = v.g * a2;
                auto svf = [&]( float x, float& ic1, float& ic2 ) {
                    const float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
                    ic1 = 2.f * v1 - ic1;
                    ic2 = 2.f * v2 - ic2;
                    return v2;
                };
                sL = svf( sL, v.ic1L, v.ic2L );
                sR = svf( sR, v.ic1R, v.ic2R );
            }

            // a short fade where the sample (or its trim) ends, so cut ends never click
            float g = v.env;
            if( !v.loop )
            {
                const double left = ( v.reverse ? v.pos - v.from : v.to - v.pos ) / v.inc;
                if( left < v.endFade ) g *= (float)juce::jmax( 0.0, left / v.endFade );
            }
            L[i] += sL * g * v.gainL;
            R[i] += sR * g * v.gainR;

            // move on
            if( v.reverse )
            {
                v.pos -= v.inc * bendMul;
                if( v.pos <= v.from ) { if( v.loop ) v.pos += v.to - v.from; else { v.active = false; break; } }
            }
            else
            {
                v.pos += v.inc * bendMul;
                if( v.pos >= v.to ) { if( v.loop ) v.pos -= v.to - v.from; else { v.active = false; break; } }
            }
        }
    }
}

// ---- transport ----------------------------------------------------------------------------------

void SamplerEngine::startTransport( bool withCountIn )
{
    if( seqPending.load() >= 0 )
    {
        seqIndex = seqPending.load();
        seqNow = seqIndex;
        seqPending = -1;
        undoCount = 0; redoCount = 0;
        publish();
    }
    running = true;
    pass = 0;
    tick = withCountIn ? -(double)TicksPerBar : 0.0;
    scanStart = tick;
    countingIn = withCountIn;
    passHadRecording = false;
    for( auto& e : seq().events ) e.skipPass = -1;
    ++changed;
}

void SamplerEngine::stopTransport()
{
    running = false;
    countingIn = false;
    recording = false;
    followingHost = false;
    for( auto& v : voices )
        if( v.active && v.gateLeft >= 0 ) { v.gateLeft = -1; if( v.gate && v.stage < 3 ) v.stage = 3; }
    if( recSourceA.load() == (int)RecSource::Output && recStateA.load() != (int)RecState::Done ) recStateA = (int)RecState::Idle;
    for( auto& id : openRecId ) id = 0;
    tick = 0.0;
    scanStart = 0.0;
    tickNow = 0.0;
    ++changed;
}

void SamplerEngine::finishPass()
{
    ++pass;
    passHadRecording = false;
    if( seqPending.load() >= 0 )
    {
        seqIndex = seqPending.load();
        seqNow = seqIndex;
        seqPending = -1;
        undoCount = 0; redoCount = 0;
        for( auto& e : seq().events ) e.skipPass = -1;
        publish();
    }
    ++changed;
}

void SamplerEngine::crossBoundary( int atSample )
{
    if( tick < 0.0 || countingIn.load() )
    {
        tick = juce::jmax( 0.0, tick );
        countingIn = false;
        ++changed;
    }
    else
    {
        tick -= seqLength();
        if( tick < 0.0 ) tick = 0.0;
        finishPass();
        if( tick >= seqLength() ) tick = 0.0; // (new sequence shorter)
    }
    scanStart = 0.0;
    if( recStateA.load() == (int)RecState::Armed && recSourceA.load() == (int)RecSource::Output )
    {
        recPos = 0;
        recWant = (juce::int64)std::llround( seqLength() * samplesPerTick() );
        recStartOffset = atSample;
        recStateA = (int)RecState::Recording;
        ++changed;
    }
}

int SamplerEngine::bar() const
{
    if( !running.load() ) return 0;
    const double t = tickNow.load();
    return t < 0 ? -1 : (int)( t / TicksPerBar ) + 1;
}

int SamplerEngine::beat() const
{
    const double t = tickNow.load();
    const double inBar = t < 0 ? t + TicksPerBar : std::fmod( t, (double)TicksPerBar );
    return juce::jlimit( 1, 4, (int)( inBar / TicksPerBeat ) + 1 );
}

// ---- the audio block ----------------------------------------------------------------------------

void SamplerEngine::render( juce::AudioBuffer<float>& out, int n, const juce::AudioBuffer<float>* input, const LiveEvent* liveEv, int numLive,
                            const HostTime* host )
{
    out.clear( 0, n );
    applySwaps();
    if( loadPending.load() && loadLock.tryEnter() )
    {
        for( int i = 0; i < NumSequences && i < (int)pendingLoad.size(); ++i )
        {
            sequences[(size_t)i].bars = pendingLoad[(size_t)i].bars;
            sequences[(size_t)i].events = pendingLoad[(size_t)i].events;
        }
        loadPending = false;
        loadLock.exit();
        undoCount = 0; redoCount = 0;
        const int keep = seqIndex;
        for( int i = 0; i < NumSequences; ++i ) { seqIndex = i; publish(); }
        seqIndex = keep;
        if( tick >= seqLength() ) tick = scanStart = 0.0;
    }
    runCommands();
    if( viewDirty ) publish();

    // follow the host's transport when it plays (in a DAW / AUM)
    if( host != nullptr && host->playing )
    {
        if( host->bpm > 0 ) bpmLocal = host->bpm;
        const double len = seqLength();
        double t = std::fmod( host->ppq * PPQ, len );
        if( t < 0 ) t += len;
        if( !followingHost || !running.load() )
        {
            running = true; countingIn = false; followingHost = true; pass = 0;
            scanStart = t;
            ++changed;
        }
        else if( t + 1.0 < tick ) { finishPass(); scanStart = 0.0; } // the host looped round
        tick = t;
        if( std::abs( scanStart - tick ) > 4.0 ) scanStart = tick; // the host jumped
    }
    else
    {
        if( followingHost ) stopTransport();
        bpmLocal = bpm.load();
    }

    float* L = out.getWritePointer( 0 );
    float* R;
    if( out.getNumChannels() > 1 ) R = out.getWritePointer( 1 );
    else
    {
        if( (int)scratchR.size() < n ) scratchR.resize( (size_t)n );
        std::fill( scratchR.begin(), scratchR.begin() + n, 0.f );
        R = scratchR.data();
    }

    numClicks = 0;
    const int recStateBefore = recStateA.load();
    int pos = 0, guard = 0;
    while( pos < n && guard++ < 16 )
    {
        int segEnd = n;
        double boundary = 0;
        if( running.load() )
        {
            boundary = tick < 0.0 ? 0.0 : (double)seqLength();
            const double toBoundary = ( boundary - tick ) * samplesPerTick();
            const int b = pos + (int)std::ceil( toBoundary - 1e-7 );
            if( b <= pos ) { crossBoundary( pos ); continue; }
            if( b < n ) segEnd = b;
        }
        processSegment( L, R, pos, segEnd, liveEv, numLive );
        pos = segEnd;
        if( running.load() && tick >= boundary - 1e-7 && segEnd < n ) crossBoundary( pos );
        else if( running.load() && tick >= boundary - 1e-7 && segEnd == n ) crossBoundary( n );
    }
    if( pos < n ) processSegment( L, R, pos, n, liveEv, numLive );

    // the machine's character: converters' filter and a little saturation
    const int ch = character.load( std::memory_order_relaxed );
    if( ch != (int)Character::Clean )
    {
        const float fc = ch == (int)Character::Warm ? 16000.f : ch == (int)Character::Gritty ? 12500.f : 9000.f;
        const float drive = ch == (int)Character::Warm ? 1.15f : ch == (int)Character::Gritty ? 1.5f : 1.9f;
        const float makeup = ch == (int)Character::Warm ? 1.1f : ch == (int)Character::Gritty ? 1.3f : 1.5f; // same loudness as Clean
        const float a = 1.f - std::exp( -juce::MathConstants<float>::twoPi * juce::jmin( fc, (float)sr * 0.45f ) / (float)sr );
        float* chans[2] = { L, R };
        for( int c = 0; c < 2; ++c )
        {
            float lp = charLP[c], lp2 = charLP2[c];
            float* d = chans[c];
            for( int i = 0; i < n; ++i )
            {
                lp += a * ( d[i] - lp );
                lp2 += a * ( lp - lp2 );
                d[i] = std::tanh( lp2 * drive ) / drive * makeup;
            }
            charLP[c] = lp; charLP2[c] = lp2;
        }
    }

    // mod wheel: a low-pass closing over the whole beat
    {
        const float target = wheel.load( std::memory_order_relaxed );
        const float before = wheelSmooth;
        wheelSmooth += ( target - wheelSmooth ) * juce::jmin( 1.f, (float)n / ( 0.02f * (float)sr ) );
        if( wheelSmooth > 0.002f || before > 0.002f )
        {
            const float fc = 20000.f * std::pow( 250.f / 20000.f, wheelSmooth );
            const float a = 1.f - std::exp( -juce::MathConstants<float>::twoPi * juce::jmin( fc, (float)sr * 0.45f ) / (float)sr );
            float* chans[2] = { L, R };
            for( int c = 0; c < 2; ++c )
            {
                float lp = wheelLP[c], lp2 = wheelLP2[c];
                for( int i = 0; i < n; ++i ) { lp += a * ( chans[c][i] - lp ); lp2 += a * ( lp - lp2 ); chans[c][i] = lp2; }
                wheelLP[c] = lp; wheelLP2[c] = lp2;
            }
        }
        else
            for( int c = 0; c < 2; ++c ) wheelLP[c] = wheelLP2[c] = ( c == 0 ? L : R )[n - 1];
    }

    // recorder (before the master level and the click)
    juce::ignoreUnused( recStateBefore );
    recordBlock( L, R, input, 0, n );

    // master level, then a soft ceiling so a busy beat never hard-clips
    const float m = master.load( std::memory_order_relaxed );
    auto ceiling = []( float x ) {
        const float a = std::abs( x );
        if( a <= 0.75f ) return x;
        const float over = ( a - 0.75f ) / 0.25f;
        return std::copysign( 0.75f + 0.25f * std::tanh( over ), x );
    };
    for( int i = 0; i < n; ++i ) { L[i] = ceiling( L[i] * m ); R[i] = ceiling( R[i] * m ); }

    // click
    int ci = 0;
    for( int i = 0; i < n; ++i )
    {
        while( ci < numClicks && clicks[(size_t)ci].offset <= i )
        {
            clickEnv = 0.35f;
            clickFreq = clicks[(size_t)ci].down ? 1600.f : 1100.f;
            clickPhase = 0.f;
            ++ci;
        }
        if( clickEnv > 0.0005f )
        {
            const float s = std::sin( clickPhase ) * clickEnv;
            clickPhase += juce::MathConstants<float>::twoPi * clickFreq / (float)sr;
            clickEnv *= 0.9985f;
            L[i] += s; R[i] += s;
        }
    }

    // status for the screen
    const float glowFall = std::exp( -(float)n / ( GlowSeconds * (float)sr ) );
    for( int p = 0; p < NumPads; ++p )
    {
        glow[(size_t)p] = glow[(size_t)p].load( std::memory_order_relaxed ) * glowFall;
        progress[(size_t)p].store( -1.f, std::memory_order_relaxed );
    }
    for( auto& v : voices )
        if( v.active ) progress[(size_t)v.pad].store( (float)( v.pos / juce::jmax( 1, v.s->frames() - 1 ) ), std::memory_order_relaxed );
    tickNow = tick;
    clock += n;
}

void SamplerEngine::processSegment( float* L, float* R, int from, int to, const LiveEvent* liveEv, int numLive )
{
    const double spt = samplesPerTick();
    const bool run = running.load();
    const double t0 = scanStart, tAt = tick, t1 = tick + ( to - from ) / spt;
    // what this segment may trigger stops at the loop end (or at bar 1 while counting in), so a hit
    // right on the boundary isn't played twice (once here, once after the wrap)
    const double tLimit = tAt < 0.0 ? juce::jmin( t1, 0.0 ) : juce::jmin( t1, (double)seqLength() );

    struct Trig { int offset; int kind; int idx; double atTick; }; // kind 0 live, 1 event, 2 repeat (idx = phys pad)
    std::array<Trig, 160> trig;
    int nt = 0;
    auto add = [&]( int offset, int kind, int idx, double at ) { if( nt < (int)trig.size() ) trig[(size_t)nt++] = { juce::jlimit( from, to - 1, offset ), kind, idx, at }; };
    auto offsetOf = [&]( double t ) { return from + (int)std::floor( juce::jmax( 0.0, t - tAt ) * spt ); };

    for( int i = 0; i < numLive; ++i )
        if( liveEv[i].offset >= from && liveEv[i].offset < to ) add( liveEv[i].offset, 0, i, tAt + ( liveEv[i].offset - from ) / spt );

    auto& ev = seq().events;
    if( run && t1 > 0.0 )
    {
        const double lo = juce::jmax( 0.0, t0 );
        // erase: held pads lose their hits as the sequence passes over them
        if( erase.load() )
        {
            bool any = false;
            for( int p = 0; p < NumPads; ++p ) any |= padHeld[(size_t)p];
            if( any )
            {
                auto doomed = [&]( const Event& e ) {
                    if( e.tick < lo || e.tick >= t1 ) return false;
                    for( int p = 0; p < NumPads; ++p ) if( padHeld[(size_t)p] && heldPad[(size_t)p] == e.pad ) return true;
                    return false;
                };
                if( std::any_of( ev.begin(), ev.end(), doomed ) )
                {
                    if( !eraseUndone ) { pushUndo(); eraseUndone = true; } // one erase = one undo
                    ev.erase( std::remove_if( ev.begin(), ev.end(), doomed ), ev.end() );
                    publish();
                }
            }
        }
        auto it = std::lower_bound( ev.begin(), ev.end(), (int)std::floor( lo ) - PPQ / 4, []( const Event& e, int t ) { return e.tick < t; } );
        for( ; it != ev.end() && it->tick < tLimit; ++it )
        {
            const double st = swungTick( *it );
            if( st >= lo && st < tLimit && it->skipPass != pass ) add( offsetOf( st ), 1, (int)( it - ev.begin() ), st );
        }
        // the click, on every beat while recording / counting in
        if( click.load() && ( recording.load() || countingIn.load() ) )
            for( double b = std::ceil( t0 / TicksPerBeat ) * TicksPerBeat; b < tLimit; b += TicksPerBeat )
                if( numClicks < (int)clicks.size() )
                {
                    const double inBar = b < 0 ? b + TicksPerBar : std::fmod( b, (double)TicksPerBar );
                    clicks[(size_t)numClicks++] = { juce::jlimit( 0, to - 1, offsetOf( b ) ), inBar < 0.5 };
                }
    }
    else if( run && click.load() && countingIn.load() )
        for( double b = std::ceil( t0 / TicksPerBeat ) * TicksPerBeat; b < tLimit; b += TicksPerBeat )
            if( numClicks < (int)clicks.size() )
            {
                const double inBar = b < 0 ? b + TicksPerBar : std::fmod( b, (double)TicksPerBar );
                clicks[(size_t)numClicks++] = { juce::jlimit( 0, to - 1, offsetOf( b ) ), inBar < 0.5 };
            }

    // note repeat: held pads hit on every grid step (swung like the rest)
    double repEnd = repeatClock;
    if( noteRepeat.load() )
    {
        const int grid = juce::jmax( 1, gridTicks( quantizeGrid() ) == 0 ? PPQ / 4 : gridTicks( quantizeGrid() ) );
        bool any = false;
        for( int p = 0; p < NumPads; ++p ) any |= padHeld[(size_t)p];
        if( any )
        {
            if( run )
            {
                const double lo = juce::jmax( 0.0, t0 );
                for( double g = std::ceil( lo / grid ) * grid; g < tLimit; g += grid )
                {
                    Event probe; probe.tick = (int)g;
                    const double st = swungTick( probe );
                    if( st < tLimit )
                        for( int p = 0; p < NumPads; ++p ) if( padHeld[(size_t)p] ) add( offsetOf( st ), 2, p, st );
                }
            }
            else
            {
                const double r0 = repeatClock, r1 = repeatClock + ( to - from ) / spt;
                for( double g = std::floor( r0 / grid ) * grid + grid; g < r1; g += grid )
                    for( int p = 0; p < NumPads; ++p )
                        if( padHeld[(size_t)p] ) add( from + (int)( ( g - r0 ) * spt ), 2, p, -1.0 );
                repEnd = r1;
            }
        }
    }

    // apply in time order, rendering the voices up to each one
    std::stable_sort( trig.begin(), trig.begin() + nt, []( const Trig& a, const Trig& b ) { return a.offset < b.offset; } );
    // events found now refer to positions in ev; recording may insert into it, so take copies first
    std::array<Event, 160> evCopy;
    for( int i = 0; i < nt; ++i ) if( trig[(size_t)i].kind == 1 ) evCopy[(size_t)i] = ev[(size_t)trig[(size_t)i].idx];

    int cur = from;
    for( int i = 0; i < nt; ++i )
    {
        const auto& t = trig[(size_t)i];
        renderVoices( L, R, cur, t.offset );
        cur = t.offset;
        if( t.kind == 0 )
        {
            const auto& e = liveEv[t.idx];
            handleLive( e.pad, e.vel, e.semis, e.on, run ? t.atTick : -1.0 );
        }
        else if( t.kind == 1 )
        {
            const auto& e = evCopy[(size_t)i];
            int gateSamples = (int)( e.length * spt );
            startVoice( e.pad, e.vel, e.semis, gateSamples, false );
        }
        else
            repeatHit( t.idx, t.atTick );
    }
    renderVoices( L, R, cur, to );

    if( !run ) repeatClock = repEnd;
    else repeatClock = 0.0;
    tick = t1;
    scanStart = t1;
}

// ---- recorder -----------------------------------------------------------------------------------

void SamplerEngine::recordBlock( const float* L, const float* R, const juce::AudioBuffer<float>* input, int from, int n )
{
    const bool haveInput = input != nullptr && input->getNumChannels() > 0 && input->getNumSamples() >= n;
    if( haveInput )
    {
        const float pk = input->getMagnitude( 0, n );
        inputLevelA = juce::jmax( pk, inputLevelA.load() * 0.9f );
    }
    else
        inputLevelA = 0.f;

    const auto st = (RecState)recStateA.load();
    const auto src = (RecSource)recSourceA.load();
    if( st != RecState::Armed && st != RecState::Recording ) return;

    int start = from;
    if( st == RecState::Armed )
    {
        if( src != RecSource::Input || !haveInput ) return;
        // wait for sound
        const float* in0 = input->getReadPointer( 0 );
        const float* in1 = input->getNumChannels() > 1 ? input->getReadPointer( 1 ) : in0;
        int found = -1;
        for( int i = from; i < from + n; ++i )
            if( std::abs( in0[i] ) > InputThreshold || std::abs( in1[i] ) > InputThreshold ) { found = i; break; }
        if( found < 0 ) return;
        // keep a few ms before the sound
        start = juce::jmax( from, found - (int)( 0.003 * sr ) );
        recPos = 0;
        recStateA = (int)RecState::Recording;
        ++changed;
    }
    else if( src == RecSource::Output && recPos == 0 )
    {
        start = juce::jlimit( from, from + n, recStartOffset );
        recStartOffset = 0;
    }

    const juce::int64 room = juce::jmin( recWant, (juce::int64)recBuf.getNumSamples() ) - recPos;
    const int count = (int)juce::jmin( (juce::int64)( from + n - start ), room );
    if( count > 0 )
    {
        float* w0 = recBuf.getWritePointer( 0, (int)recPos );
        float* w1 = recBuf.getWritePointer( 1, (int)recPos );
        if( src == RecSource::Output )
        {
            std::copy( L + start, L + start + count, w0 );
            std::copy( R + start, R + start + count, w1 );
        }
        else if( haveInput )
        {
            const float* in0 = input->getReadPointer( 0 );
            const float* in1 = input->getNumChannels() > 1 ? input->getReadPointer( 1 ) : in0;
            std::copy( in0 + start, in0 + start + count, w0 );
            std::copy( in1 + start, in1 + start + count, w1 );
        }
        else
        {
            std::fill( w0, w0 + count, 0.f );
            std::fill( w1, w1 + count, 0.f );
        }
        recPos += count;
        recSecondsA = (float)( recPos / sr );
    }
    if( recPos >= juce::jmin( recWant, (juce::int64)recBuf.getNumSamples() ) )
    {
        recStateA = (int)RecState::Done;
        ++changed;
    }
}

int SamplerEngine::collectRecording()
{
    if( recStateA.load() != (int)RecState::Done ) return -1;
    const int pad = recPadA.load();
    const int frames = (int)juce::jmin( recPos, (juce::int64)recBuf.getNumSamples() );
    if( frames > 16 && juce::isPositiveAndBelow( pad, NumPads ) )
    {
        auto s = std::make_shared<Sample>();
        s->audio.setSize( 2, frames );
        s->audio.copyFrom( 0, 0, recBuf, 0, 0, frames );
        s->audio.copyFrom( 1, 0, recBuf, 1, 0, frames );
        s->rate = recRate;
        s->name = recSourceA.load() == (int)RecSource::Output ? "Resample" : "Recording";
        if( recSourceA.load() == (int)RecSource::Input )
        {
            // a short fade-out at the end
            const int fade = juce::jmin( frames, (int)( 0.005 * recRate ) );
            for( int c = 0; c < 2; ++c ) s->audio.applyGainRamp( c, frames - fade, fade, 1.f, 0.f );
        }
        assignSample( pad, s );
        resetPad( pad );
    }
    recStateA = (int)RecState::Idle;
    ++changed;
    return pad;
}
} // namespace obzspl
