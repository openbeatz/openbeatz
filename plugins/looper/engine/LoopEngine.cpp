// SPDX-License-Identifier: AGPL-3.0-or-later

#include "LoopEngine.h"

namespace obzloop
{
namespace
{
    constexpr int FadeOut = 480, FadeIn = 96, SeamLen = 480, MaxEvents = 8192;
    constexpr double LongPressSeconds = 0.6, MidiTailSeconds = 6.0;

    juce::int64 wrap( juce::int64 v, juce::int64 len ) { return len <= 0 ? 0 : ( ( v % len ) + len ) % len; }

    enum Msg { MsgNone, MsgRecording, MsgWaitRecord, MsgLooped, MsgPlaying, MsgWaitPlay, MsgStopping, MsgStopped, MsgCleared,
               MsgOverdubOn, MsgOverdubOff, MsgUndo, MsgRedo, MsgNothingToUndo, MsgTempo, MsgTempoLocked, MsgTrackFull,
               MsgMemoryFull, MsgCancelled, MsgPaused, MsgStarted, MsgAllStopped, MsgCountIn, MsgTrack, MsgAllCleared,
               MsgLength, MsgQuantize, MsgClick, MsgCountInSetting, MsgMute, MsgSource };
}

LoopEngine::LoopEngine()
{
    for( int t = 0; t < NumTracks; ++t )
    {
        trackMidi[(size_t)t] = false;
        trackMute[(size_t)t] = false;
        trackSource[(size_t)t] = (int)Source::Keys;
        trackVolume[(size_t)t] = 0.8f;
        lastClip[(size_t)t] = t;
    }
    for( int c = 0; c < NumClips; ++c )
    {
        statusState[(size_t)c] = 0;
        statusPending[(size_t)c] = 0;
        statusBars[(size_t)c] = 0;
        statusInst[(size_t)c] = -1;
        statusProgress[(size_t)c] = 0.f;
        statusOverdub[(size_t)c] = false;
        statusMidi[(size_t)c] = false;
    }
    setBarLength( 90.0 );
}

void LoopEngine::prepare( double sampleRate, int maxBlockSize, double poolSeconds )
{
    const bool rateChanged = sampleRate != sr;
    sr = sampleRate;
    maxBlock = maxBlockSize;
    const int wantBlocks = juce::jmax( 8, (int)( poolSeconds * sr / BlockLen ) );
    if( wantBlocks != numPoolBlocks || rateChanged )
    {
        // a new pool: loops recorded at another rate are gone
        for( auto& k : clips ) k = Clip{};
        numPoolBlocks = wantBlocks;
        pool.assign( (size_t)numPoolBlocks * 2 * BlockLen, 0.f );
        freeBlocks.clear();
        freeBlocks.reserve( (size_t)numPoolBlocks );
        for( int b = numPoolBlocks - 1; b >= 0; --b ) freeBlocks.push_back( b );
        running = false;
        pos = 0;
    }
    for( int c = 0; c < NumClips; ++c ) clips[(size_t)c].track = trackOf( c );
    for( auto& k : clips )
    {
        k.blocks.reserve( (size_t)numPoolBlocks );
        k.undoBlocks.reserve( (size_t)numPoolBlocks );
        k.events.reserve( MaxEvents );
        k.backupEvents.reserve( MaxEvents );
        k.seam.resize( 2 * SeamLen );
    }
    taps.reserve( 8 );
    for( int t = 0; t < NumTracks; ++t )
    {
        gainRamp[(size_t)t].assign( (size_t)juce::jmax( 1, maxBlockSize ), 0.f );
        trackGain[(size_t)t] = trackMute[(size_t)t].load() ? 0.f : trackVolume[(size_t)t].load();
    }
    masterGain = master.load();
    setBarLength( bpm.load() );
    publish();
}

// ---- small helpers -----------------------------------------------------------------------------

void LoopEngine::setBarLength( double wanted )
{
    // a bar is a whole number of samples, divisible by 4, so every loop is exactly in time forever
    wanted = juce::jlimit( 40.0, 220.0, wanted );
    barLen = juce::jmax<juce::int64>( 4, (juce::int64)std::llround( sr * 240.0 / wanted / 4.0 ) * 4 );
    beatLen = barLen / 4;
    bpm = sr * 240.0 / (double)barLen;
}

double LoopEngine::unitLength() const { return quantize.load() == (int)Quantize::Beat ? (double)beatLen : (double)barLen; }

juce::int64 LoopEngine::nextBoundary( juce::int64 from, bool ) const
{
    if( quantize.load() == (int)Quantize::Off ) return from;
    const auto unit = (juce::int64)unitLength();
    const auto k = from >= 0 ? ( from + unit - 1 ) / unit : -( ( -from ) / unit );
    return k * unit;
}

void LoopEngine::say( int code, int arg )
{
    msgCode = code;
    msgArg = arg;
    ++msgSeq;
}

juce::String LoopEngine::newMessage( int& seen ) const
{
    const int seq = msgSeq.load();
    if( seq == seen ) return {};
    seen = seq;
    const int a = msgArg.load();
    const auto tr = "Track " + juce::String( a + 1 );
    switch( msgCode.load() )
    {
        case MsgRecording: return tr + ": recording";
        case MsgWaitRecord: return tr + ": records on the bar";
        case MsgLooped: return tr + ": looping";
        case MsgPlaying: return tr + ": playing";
        case MsgWaitPlay: return tr + ": plays on the bar";
        case MsgStopping: return tr + ": stops on the bar";
        case MsgStopped: return tr + ": stopped";
        case MsgCleared: return tr + ": cleared";
        case MsgOverdubOn: return tr + ": overdub on";
        case MsgOverdubOff: return tr + ": overdub off";
        case MsgUndo: return tr + ": undone";
        case MsgRedo: return tr + ": redone";
        case MsgNothingToUndo: return tr + ": nothing to undo";
        case MsgTempo: return juce::String( a ) + " BPM";
        case MsgTempoLocked: return "Tempo: clear the loops first";
        case MsgTrackFull: return tr + ": both clips used";
        case MsgMemoryFull: return "Loop memory full";
        case MsgCancelled: return tr + ": cancelled";
        case MsgPaused: return "Paused";
        case MsgStarted: return "Playing";
        case MsgAllStopped: return "All stopped";
        case MsgCountIn: return "Count-in...";
        case MsgTrack: return tr + ( trackIsMidi( a ) ? " (MIDI)" : " (audio)" );
        case MsgAllCleared: return "All loops cleared";
        case MsgLength: return a == 0 ? juce::String( "Length: open (tap to close)" ) : "Length: " + juce::String( a ) + ( a == 1 ? " bar" : " bars" );
        case MsgQuantize: return a == 0 ? "Start on: bar" : a == 1 ? "Start on: beat" : "Start on: right away";
        case MsgClick: return a ? "Click on" : "Click off";
        case MsgCountInSetting: return a ? "Count-in on" : "Count-in off";
        case MsgMute: return "Track " + juce::String( ( a & 0xff ) + 1 ) + ( a >> 8 ? ": muted" : ": unmuted" );
        case MsgSource:
        {
            const auto src = trackSourceOf( a );
            return tr + " records " + ( src == Source::Keys ? "keys" : src == Source::Input ? "input" : "keys + input" );
        }
        default: return {};
    }
}

ClipStatus LoopEngine::clip( int c ) const
{
    ClipStatus s;
    if( !juce::isPositiveAndBelow( c, NumClips ) ) return s;
    s.state = (ClipState)statusState[(size_t)c].load();
    s.pending = (Pending)statusPending[(size_t)c].load();
    s.overdub = statusOverdub[(size_t)c].load();
    s.midi = statusMidi[(size_t)c].load();
    s.instrument = statusInst[(size_t)c].load();
    s.bars = statusBars[(size_t)c].load();
    s.progress = statusProgress[(size_t)c].load();
    return s;
}

bool LoopEngine::isRecordingAnything() const
{
    for( int c = 0; c < NumClips; ++c )
        if( statusState[(size_t)c].load() == (int)ClipState::Recording || statusOverdub[(size_t)c].load() ) return true;
    return false;
}

bool LoopEngine::hasAnyClips() const
{
    for( int c = 0; c < NumClips; ++c )
        if( statusState[(size_t)c].load() != (int)ClipState::Empty || statusPending[(size_t)c].load() == (int)Pending::Record ) return true;
    return false;
}

bool LoopEngine::instrumentInUse( int i ) const
{
    if( !juce::isPositiveAndBelow( i, MaxInstruments ) ) return false;
    if( instrumentTail[(size_t)i] > 0 ) return true;
    for( const auto& k : clips )
        if( k.midi && k.instrument == i && k.state == ClipState::Playing && running.load() ) return true;
    return false;
}

// ---- one-press controls --------------------------------------------------------------------------

void LoopEngine::cycleRecordLength()
{
    static const int steps[] = { 0, 1, 2, 4, 8 };
    int next = 0;
    for( int i = 0; i < 5; ++i )
        if( steps[i] == recordBars.load() ) next = steps[( i + 1 ) % 5];
    recordBars = next;
    say( MsgLength, next );
}

void LoopEngine::cycleQuantize()
{
    quantize = ( quantize.load() + 1 ) % 3;
    say( MsgQuantize, quantize.load() );
}

void LoopEngine::toggleClick() { click = !click.load(); say( MsgClick, click.load() ? 1 : 0 ); }
void LoopEngine::toggleCountIn() { countIn = !countIn.load(); say( MsgCountInSetting, countIn.load() ? 1 : 0 ); }

void LoopEngine::toggleMute( int t )
{
    if( !valid( t ) ) return;
    trackMute[(size_t)t] = !trackMute[(size_t)t].load();
    say( MsgMute, t | ( trackMute[(size_t)t].load() ? 0x100 : 0 ) );
}

void LoopEngine::toggleTrackType( int t )
{
    if( !valid( t ) ) return;
    trackMidi[(size_t)t] = !trackMidi[(size_t)t].load();
    selected = t;
    say( MsgTrack, t );
}

void LoopEngine::cycleSource( int t )
{
    if( !valid( t ) ) return;
    trackSource[(size_t)t] = ( trackSource[(size_t)t].load() + 1 ) % 3;
    say( MsgSource, t );
}

void LoopEngine::nudgeTempo( double b ) { setTempo( b ); }

// ---- commands ----------------------------------------------------------------------------------

void LoopEngine::post( Cmd c, int a, double v )
{
    const juce::SpinLock::ScopedLockType sl( writeLock );
    int s1, n1, s2, n2;
    fifo.prepareToWrite( 1, s1, n1, s2, n2 );
    if( n1 > 0 ) commands[(size_t)s1] = { c, a, v };
    fifo.finishedWrite( n1 );
}

void LoopEngine::pressPad( int c ) { post( Cmd::Press, c ); }
void LoopEngine::releasePad( int c ) { post( Cmd::Release, c ); }
void LoopEngine::clearClip( int c ) { post( Cmd::Clear, c ); }
void LoopEngine::clearAll() { post( Cmd::ClearAll ); }
void LoopEngine::togglePlay() { post( Cmd::Play ); }
void LoopEngine::stopAll() { post( Cmd::Stop ); }
void LoopEngine::toggleOverdub() { post( Cmd::Overdub ); }
void LoopEngine::undo() { post( Cmd::Undo ); }
void LoopEngine::redo() { post( Cmd::Redo ); }
void LoopEngine::tapTempo() { post( Cmd::Tap ); }
void LoopEngine::setTempo( double b ) { post( Cmd::Tempo, 0, b ); }
void LoopEngine::selectTrack( int t ) { post( Cmd::Select, t ); }
void LoopEngine::stepTrack( int d ) { post( Cmd::Step, d ); }

void LoopEngine::startTransport()
{
    pos = 0;
    running = true;
    pausing = false;
    loopGain = 1.f;
    stopPressed = false;
}

void LoopEngine::stopTransport()
{
    running = false;
    countingIn = false;
    pausing = false;
    pos = 0;
    for( int c = 0; c < NumClips; ++c )
    {
        auto& k = clips[(size_t)c];
        if( k.pending == Pending::Record ) k.state = ClipState::Empty;
        k.pending = Pending::None;
        k.fade = 0;
        k.anySounding = false;
        for( auto& ch : k.sounding ) ch.fill( false );
    }
}

void LoopEngine::run( const Command& cmd )
{
    switch( cmd.cmd )
    {
        case Cmd::Press: press( cmd.a ); break;
        case Cmd::Release:
            if( juce::isPositiveAndBelow( cmd.a, NumClips ) ) pressedDown[(size_t)cmd.a] = false;
            break;
        case Cmd::Clear: clear( cmd.a ); say( MsgCleared, trackOf( cmd.a ) ); break;
        case Cmd::ClearAll:
            for( int c = 0; c < NumClips; ++c ) clear( c );
            say( MsgAllCleared );
            break;
        case Cmd::Play:
            if( running && !pausing )
            {
                // recordings are closed (rounded up to whole bars), then everything fades out and pauses
                for( auto& k : clips )
                {
                    if( k.state == ClipState::Recording ) closeRecording( k, pos );
                    if( k.pending != Pending::Record ) k.pending = Pending::None;
                    endOverdub( k );
                }
                pausing = true;
                say( MsgPaused );
            }
            else
            {
                startTransport();
                for( auto& k : clips )
                    if( k.state == ClipState::Playing ) { k.anchor = 0; k.fade = -FadeIn; }
                say( MsgStarted );
            }
            break;
        case Cmd::Stop:
        {
            if( !running ) { stopTransport(); break; }
            bool anyPending = false, anyPlaying = false;
            for( auto& k : clips )
            {
                anyPending |= k.pending == Pending::Stop || k.stopAfterClose;
                anyPlaying |= k.state == ClipState::Playing || k.state == ClipState::Recording;
            }
            if( stopPressed && anyPending ) // second press: stop at once
            {
                for( auto& k : clips )
                {
                    if( k.state == ClipState::Recording ) closeRecording( k, pos );
                    if( k.state == ClipState::Playing ) k.pending = Pending::Stop, k.pendingAt = pos;
                    k.stopAfterClose = false;
                }
                stopPressed = false;
                say( MsgAllStopped );
                break;
            }
            if( !anyPlaying ) { pausing = true; say( MsgAllStopped ); break; }
            const auto at = nextBoundary( pos, false );
            for( auto& k : clips )
            {
                if( k.state == ClipState::Recording )
                {
                    k.stopAfterClose = true;
                    if( k.pending != Pending::Close )
                    {
                        const auto unit = (juce::int64)unitLength();
                        const auto done = juce::jmax<juce::int64>( 1, ( pos - k.recStart + unit - 1 ) / unit );
                        k.pending = Pending::Close;
                        k.pendingAt = k.recStart + done * unit;
                    }
                }
                else if( k.state == ClipState::Playing ) { k.pending = Pending::Stop; k.pendingAt = at; }
                else if( k.pending == Pending::Play || k.pending == Pending::Record )
                {
                    if( k.pending == Pending::Record ) k.state = ClipState::Empty;
                    k.pending = Pending::None;
                }
            }
            stopPressed = true;
            say( MsgStopping, selected.load() );
            break;
        }
        case Cmd::Overdub:
        {
            const int t = selected.load();
            for( int s = 0; s < NumSlots; ++s )
            {
                auto& k = clips[(size_t)clipIndex( t, s )];
                if( k.state == ClipState::Recording ) { press( clipIndex( t, s ) ); return; }
                if( k.state == ClipState::Playing && running )
                {
                    if( k.overdub ) endOverdub( k );
                    else
                    {
                        k.overdub = true;
                        for( auto& ch : k.held ) ch.fill( false );
                        // keep what's there so the pass can be undone
                        releaseUndo( k );
                        if( k.midi ) k.backupEvents = k.events; // (reserved: no allocation)
                        else k.undoBlocks.assign( k.blocks.size(), -1 );
                        k.hasUndo = true;
                        k.undoIsRedo = false;
                        lastClip[(size_t)t] = clipIndex( t, s );
                    }
                    say( k.overdub ? MsgOverdubOn : MsgOverdubOff, t );
                    return;
                }
            }
            for( int s = 0; s < NumSlots; ++s )
                if( clips[(size_t)clipIndex( t, s )].state == ClipState::Empty ) { press( clipIndex( t, s ) ); return; }
            say( MsgTrackFull, t );
            break;
        }
        case Cmd::Undo:
        case Cmd::Redo:
        {
            const int t = selected.load();
            auto& k = clips[(size_t)lastClip[(size_t)t]];
            const bool wantRedo = cmd.cmd == Cmd::Redo;
            if( k.state == ClipState::Recording && !wantRedo ) // still recording: throw it away
            {
                clear( lastClip[(size_t)t] );
                say( MsgUndo, t );
                break;
            }
            if( k.hasUndo && k.undoIsRedo == wantRedo )
            {
                k.overdub = false;
                if( k.midi )
                {
                    std::swap( k.events, k.backupEvents );
                    instrumentTail[(size_t)juce::jlimit( 0, MaxInstruments - 1, k.instrument )] = (int)( sr * MidiTailSeconds );
                }
                else
                    for( size_t b = 0; b < k.undoBlocks.size() && b < k.blocks.size(); ++b )
                        if( k.undoBlocks[b] >= 0 ) std::swap( k.blocks[b], k.undoBlocks[b] );
                k.undoIsRedo = !k.undoIsRedo;
                say( wantRedo ? MsgRedo : MsgUndo, t );
            }
            else if( !wantRedo && k.state != ClipState::Empty && !k.hasUndo ) // a fresh loop: undo takes it away
            {
                clear( lastClip[(size_t)t] );
                say( MsgUndo, t );
            }
            else
                say( MsgNothingToUndo, t );
            break;
        }
        case Cmd::Tap:
        {
            if( hasAnyClips() ) { say( MsgTempoLocked ); break; }
            if( !taps.empty() && clock - taps.back() > (juce::int64)( sr * 2.0 ) ) taps.clear();
            if( taps.size() >= 5 ) taps.erase( taps.begin() );
            taps.push_back( clock );
            if( taps.size() >= 2 )
            {
                const double gap = (double)( taps.back() - taps.front() ) / (double)( taps.size() - 1 );
                setBarLength( 60.0 * sr / gap );
                say( MsgTempo, (int)std::lround( bpm.load() ) );
            }
            break;
        }
        case Cmd::Tempo:
            if( hasAnyClips() ) { say( MsgTempoLocked ); break; }
            setBarLength( cmd.v );
            say( MsgTempo, (int)std::lround( bpm.load() ) );
            break;
        case Cmd::Select:
            if( valid( cmd.a ) ) { selected = cmd.a; say( MsgTrack, cmd.a ); }
            break;
        case Cmd::Step:
            selected = ( ( selected.load() + cmd.a ) % NumTracks + NumTracks ) % NumTracks;
            say( MsgTrack, selected.load() );
            break;
    }
}

void LoopEngine::press( int c )
{
    if( !juce::isPositiveAndBelow( c, NumClips ) ) return;
    auto& k = clips[(size_t)c];
    const int t = trackOf( c );
    selected = t;
    pressedDown[(size_t)c] = true;
    pressedAt[(size_t)c] = clock;

    if( k.state == ClipState::Recording ) // close the loop at the end of this bar (or beat)
    {
        const auto unit = (juce::int64)unitLength();
        const auto done = juce::jmax<juce::int64>( 1, ( pos - k.recStart + unit - 1 ) / unit );
        k.pending = Pending::Close;
        k.pendingAt = k.recStart + done * unit;
        if( k.pendingAt < pos ) k.pendingAt = pos;
        say( MsgLooped, t );
        return;
    }
    if( k.pending != Pending::None && running ) // queued: a second press takes it back
    {
        if( k.pending == Pending::Record ) k.state = ClipState::Empty;
        k.pending = Pending::None;
        say( MsgCancelled, t );
        bool anything = false;
        for( auto& o : clips ) anything |= o.state != ClipState::Empty || o.pending != Pending::None;
        if( countingIn && !anything ) stopTransport();
        return;
    }
    switch( k.state )
    {
        case ClipState::Empty:
            if( !running || pausing )
            {
                if( running ) stopTransport();
                startTransport();
                if( countIn )
                {
                    pos = -barLen;
                    countingIn = true;
                    k.pending = Pending::Record;
                    k.pendingAt = 0;
                    say( MsgCountIn );
                }
                else
                {
                    k.pending = Pending::Record;
                    k.pendingAt = 0;
                    say( MsgRecording, t );
                }
                for( auto& o : clips ) // anything already looping starts again with it
                    if( o.state == ClipState::Playing ) { o.anchor = 0; o.fade = -FadeIn; }
            }
            else
            {
                k.pending = Pending::Record;
                k.pendingAt = nextBoundary( pos, true );
                say( k.pendingAt == pos ? MsgRecording : MsgWaitRecord, t );
            }
            break;
        case ClipState::Playing:
            if( k.overdub ) { endOverdub( k ); say( MsgOverdubOff, t ); break; }
            if( !running ) { k.state = ClipState::Stopped; say( MsgStopped, t ); break; }
            k.pending = Pending::Stop;
            k.pendingAt = nextBoundary( pos, false );
            say( MsgStopping, t );
            break;
        case ClipState::Stopped:
            if( !running || pausing )
            {
                if( running ) stopTransport();
                startTransport();
                for( auto& o : clips )
                    if( o.state == ClipState::Playing ) { o.anchor = 0; o.fade = -FadeIn; }
                k.pending = Pending::Play;
                k.pendingAt = 0;
                say( MsgPlaying, t );
            }
            else
            {
                k.pending = Pending::Play;
                k.pendingAt = nextBoundary( pos, false );
                say( k.pendingAt == pos ? MsgPlaying : MsgWaitPlay, t );
            }
            break;
        case ClipState::Recording: break;
    }
}

void LoopEngine::startRecording( int c, juce::int64 at )
{
    auto& k = clips[(size_t)c];
    // the other clip on this track stops: one clip per track at a time
    auto& other = clips[(size_t)clipIndex( trackOf( c ), 1 - slotOf( c ) )];
    if( other.state == ClipState::Playing ) { other.pending = Pending::Stop; other.pendingAt = at; }

    for( int b : k.blocks ) freeBlock( b );
    k.blocks.clear();
    releaseUndo( k );
    k.events.clear();
    for( auto& ch : k.held ) ch.fill( false );
    k.state = ClipState::Recording;
    k.midi = trackMidi[(size_t)trackOf( c )].load();
    k.instrument = liveInst;
    k.recStart = at;
    k.anchor = at;
    k.length = 0;
    k.overdub = k.stopAfterClose = k.clearAfterFade = false;
    k.tail = 0;
    k.fade = 0;
    k.pending = Pending::None;
    if( recordBars.load() > 0 ) // fixed length: it closes by itself
    {
        k.pending = Pending::Close;
        k.pendingAt = at + (juce::int64)recordBars.load() * barLen;
    }
    lastClip[(size_t)trackOf( c )] = c;
}

void LoopEngine::closeRecording( Clip& k, juce::int64 at )
{
    const auto unit = (juce::int64)unitLength();
    auto len = at - k.recStart;
    if( len <= 0 || len % unit != 0 ) len = juce::jmax<juce::int64>( 1, ( len + unit - 1 ) / unit ) * unit;
    k.length = len;
    k.state = k.stopAfterClose ? ClipState::Stopped : ClipState::Playing;
    k.stopAfterClose = false;
    k.anchor = k.recStart;
    k.overdub = false;
    k.pending = Pending::None;
    k.hasUndo = false;
    if( k.midi )
    {
        // notes still held when the loop closed end just before its end
        for( int ch = 0; ch < 16; ++ch )
            for( int n = 0; n < 128; ++n )
                if( k.held[(size_t)ch][(size_t)n] )
                {
                    recordMidi( k, juce::MidiMessage::noteOff( ch + 1, n ), k.length - 1, false );
                    k.held[(size_t)ch][(size_t)n] = false;
                }
        // anything that landed past the end (a rounded-up close) folds back in
        for( auto& e : k.events ) e.at = wrap( e.at, k.length );
        std::stable_sort( k.events.begin(), k.events.end(), []( const Event& a, const Event& b ) { return a.at < b.at; } );
        k.tail = 0;
    }
    else
    {
        ensureBlocks( k, k.length );
        std::fill( k.seam.begin(), k.seam.end(), 0.f );
        k.tail = inputLatency.load() + SeamLen; // keep listening a moment: the seam crossfade and the input's delay
    }
}

void LoopEngine::startPlaying( int c, juce::int64 at )
{
    auto& k = clips[(size_t)c];
    auto& other = clips[(size_t)clipIndex( trackOf( c ), 1 - slotOf( c ) )];
    if( other.state == ClipState::Playing ) { other.pending = Pending::Stop; other.pendingAt = at; }
    if( other.state == ClipState::Recording ) { other.pending = Pending::Close; other.pendingAt = at; }
    k.state = ClipState::Playing;
    k.anchor = at;
    k.pending = Pending::None;
    k.fade = -FadeIn;
}

void LoopEngine::stopClip( Clip& k, bool )
{
    k.state = ClipState::Stopped;
    k.overdub = false;
    k.pending = Pending::None;
    k.fade = k.midi ? 0 : FadeOut;
}

void LoopEngine::clear( int c )
{
    if( !juce::isPositiveAndBelow( c, NumClips ) ) return;
    auto& k = clips[(size_t)c];
    if( !k.midi && k.state == ClipState::Playing && running && k.fade == 0 )
    {
        stopClip( k, true ); // fade out first, then let go of the memory
        k.clearAfterFade = true;
        return;
    }
    if( k.midi && k.anySounding ) instrumentTail[(size_t)juce::jlimit( 0, MaxInstruments - 1, k.instrument )] = (int)( sr * MidiTailSeconds );
    for( int b : k.blocks ) freeBlock( b );
    k.blocks.clear();
    releaseUndo( k );
    k.events.clear();
    k.backupEvents.clear();
    k.state = ClipState::Empty;
    k.pending = Pending::None;
    k.length = 0;
    k.overdub = k.stopAfterClose = k.clearAfterFade = false;
    k.tail = k.fade = 0;
    // notes it left hanging are switched off on the next block (see beginBlock)
}

void LoopEngine::releaseUndo( Clip& k )
{
    for( int b : k.undoBlocks )
        if( b >= 0 ) freeBlock( b );
    k.undoBlocks.clear();
    k.backupEvents.clear();
    k.hasUndo = false;
}

// ---- audio memory ------------------------------------------------------------------------------

int LoopEngine::allocBlock()
{
    if( freeBlocks.empty() ) return -1;
    const int b = freeBlocks.back();
    freeBlocks.pop_back();
    juce::FloatVectorOperations::clear( blockData( b, 0 ), 2 * BlockLen );
    return b;
}

void LoopEngine::freeBlock( int b )
{
    if( b >= 0 ) freeBlocks.push_back( b );
}

bool LoopEngine::ensureBlocks( Clip& k, juce::int64 samples )
{
    const auto need = (size_t)( ( samples + BlockLen - 1 ) / BlockLen );
    while( k.blocks.size() < need )
    {
        const int b = allocBlock();
        if( b < 0 ) return false;
        k.blocks.push_back( b );
    }
    return true;
}

float* LoopEngine::sampleAt( Clip& k, juce::int64 offset, int ch )
{
    const auto bi = (size_t)( offset / BlockLen );
    if( offset < 0 || bi >= k.blocks.size() ) return nullptr;
    return blockData( k.blocks[bi], ch ) + offset % BlockLen;
}

void LoopEngine::writeSample( Clip& k, juce::int64 offset, float l, float r, bool keepUndo )
{
    if( offset < 0 ) return;
    const auto bi = (size_t)( offset / BlockLen );
    if( bi >= k.blocks.size() )
    {
        if( !ensureBlocks( k, offset + 1 ) )
        {
            if( k.state == ClipState::Recording && k.pending != Pending::Close )
            {
                k.pending = Pending::Close;
                k.pendingAt = pos; // (closes at the start of the next block)
                say( MsgMemoryFull );
            }
            return;
        }
    }
    if( keepUndo && bi < k.undoBlocks.size() && k.undoBlocks[bi] < 0 )
    {
        const int copy = allocBlock();
        if( copy < 0 ) { k.overdub = false; say( MsgMemoryFull ); return; }
        juce::FloatVectorOperations::copy( blockData( copy, 0 ), blockData( k.blocks[bi], 0 ), 2 * BlockLen );
        k.undoBlocks[bi] = copy;
    }
    const auto i = (size_t)( offset % BlockLen );
    blockData( k.blocks[bi], 0 )[i] += l;
    blockData( k.blocks[bi], 1 )[i] += r;
}

// ---- MIDI --------------------------------------------------------------------------------------

void LoopEngine::recordMidi( Clip& k, const juce::MidiMessage& m, juce::int64 offset, bool intoLoop )
{
    if( !( m.isNoteOnOrOff() || m.isController() || m.isPitchWheel() || m.isAftertouch() || m.isChannelPressure() ) ) return;
    if( m.getRawDataSize() > 3 || (int)k.events.size() >= MaxEvents ) return;
    if( intoLoop ) offset = wrap( offset, k.length );
    if( m.isNoteOnOrOff() )
        k.held[(size_t)( m.getChannel() - 1 )][(size_t)m.getNoteNumber()] = m.isNoteOn();
    Event e;
    e.at = offset;
    e.size = m.getRawDataSize();
    std::memcpy( e.data, m.getRawData(), (size_t)e.size );
    auto it = std::upper_bound( k.events.begin(), k.events.end(), e, []( const Event& a, const Event& b ) { return a.at < b.at; } );
    k.events.insert( it, e ); // (capacity is reserved: no allocation)
}

void LoopEngine::endOverdub( Clip& k )
{
    if( !k.overdub ) return;
    k.overdub = false;
    if( !k.midi ) return;
    // keys still held when the overdub ends get let go here, so no note hangs in the loop
    const auto at = pos - k.anchor;
    for( int ch = 0; ch < 16; ++ch )
        for( int n = 0; n < 128; ++n )
            if( k.held[(size_t)ch][(size_t)n] ) recordMidi( k, juce::MidiMessage::noteOff( ch + 1, n ), at, true );
}

void LoopEngine::midiNotesOff( Clip& k, juce::MidiBuffer& out, int samplePos )
{
    if( !k.anySounding ) return;
    for( int ch = 0; ch < 16; ++ch )
    {
        bool used = false;
        for( int n = 0; n < 128; ++n )
            if( k.sounding[(size_t)ch][(size_t)n] )
            {
                out.addEvent( juce::MidiMessage::noteOff( ch + 1, n ), samplePos );
                k.sounding[(size_t)ch][(size_t)n] = false;
                used = true;
            }
        if( used ) out.addEvent( juce::MidiMessage::controllerEvent( ch + 1, 64, 0 ), samplePos );
    }
    k.anySounding = false;
    instrumentTail[(size_t)juce::jlimit( 0, MaxInstruments - 1, k.instrument )] = (int)( sr * MidiTailSeconds );
}

void LoopEngine::playMidi( Clip& k, juce::MidiBuffer& out, juce::int64 from, int n, int startSample )
{
    if( k.length <= 0 || k.events.empty() ) return;
    const int t = juce::jlimit( 0, NumTracks - 1, k.track );
    const float velScale = trackMute[(size_t)t].load() ? 0.f : juce::jlimit( 0.f, 1.f, trackVolume[(size_t)t].load() / 0.8f * master.load() / 0.8f );
    auto emit = [&]( juce::int64 a, juce::int64 b, int sampleBase ) { // loop offsets [a, b)
        auto it = std::lower_bound( k.events.begin(), k.events.end(), a, []( const Event& e, juce::int64 v ) { return e.at < v; } );
        for( ; it != k.events.end() && it->at < b; ++it )
        {
            const auto m = juce::MidiMessage( it->data, it->size );
            if( m.isNoteOn() )
            {
                // a MIDI track's fader (and mute) sets how hard its notes play
                const int vel = juce::roundToInt( (float)m.getVelocity() * velScale );
                if( vel < 1 ) continue;
                k.sounding[(size_t)( m.getChannel() - 1 )][(size_t)m.getNoteNumber()] = true;
                k.anySounding = true;
                out.addEvent( juce::MidiMessage::noteOn( m.getChannel(), m.getNoteNumber(), (juce::uint8)juce::jmin( 127, vel ) ), sampleBase + (int)( it->at - a ) );
                continue;
            }
            else if( m.isNoteOff() ) k.sounding[(size_t)( m.getChannel() - 1 )][(size_t)m.getNoteNumber()] = false;
            out.addEvent( m, sampleBase + (int)( it->at - a ) );
        }
    };
    juce::int64 o = wrap( from - k.anchor, k.length );
    int done = 0;
    while( done < n )
    {
        const auto chunk = (int)juce::jmin<juce::int64>( n - done, k.length - o );
        emit( o, o + chunk, startSample + done );
        done += chunk;
        o = 0;
    }
}

void LoopEngine::midiSegment( int c, int from, int to, const juce::MidiBuffer& live, std::array<juce::MidiBuffer, MaxInstruments>& loopMidi )
{
    auto& k = clips[(size_t)c];
    if( !k.midi || to <= from ) return;
    const int inst = juce::jlimit( 0, MaxInstruments - 1, k.instrument );
    const bool recording = k.state == ClipState::Recording, dub = k.state == ClipState::Playing && k.overdub;
    // play the loop's own notes first; notes played into it now are added after, so they don't sound twice
    if( k.state == ClipState::Playing )
    {
        playMidi( k, loopMidi[(size_t)inst], pos + from, to - from, from );
        instrumentTail[(size_t)inst] = (int)( sr * MidiTailSeconds );
    }
    if( ( recording || dub ) && k.instrument == liveInst )
        for( const auto meta : live )
            if( meta.samplePosition >= from && meta.samplePosition < to )
            {
                const auto at = pos + meta.samplePosition;
                if( recording ) recordMidi( k, meta.getMessage(), at - k.recStart, false );
                else recordMidi( k, meta.getMessage(), at - k.anchor, true );
            }
}

void LoopEngine::applyPending( int c, int sample, std::array<juce::MidiBuffer, MaxInstruments>& loopMidi )
{
    auto& k = clips[(size_t)c];
    const auto at = pos + sample;
    const int t = trackOf( c );
    switch( k.pending )
    {
        case Pending::Record:
            startRecording( c, at );
            say( MsgRecording, t );
            break;
        case Pending::Close:
            closeRecording( k, at );
            break;
        case Pending::Play:
            startPlaying( c, at );
            break;
        case Pending::Stop:
            if( k.midi ) midiNotesOff( k, loopMidi[(size_t)juce::jlimit( 0, MaxInstruments - 1, k.instrument )], sample );
            stopClip( k, false );
            say( MsgStopped, t );
            break;
        case Pending::None: break;
    }
}

// ---- audio thread ------------------------------------------------------------------------------

void LoopEngine::beginBlock( int n, const juce::MidiBuffer& live, int liveInstrument, std::array<juce::MidiBuffer, MaxInstruments>& loopMidi )
{
    for( auto& b : loopMidi ) b.clear();
    liveInst = liveInstrument;
    blockLen = n;

    // MIDI loops that were cleared or stopped switch their notes off
    for( auto& k : clips )
        if( k.midi && k.anySounding && ( k.state != ClipState::Playing || !running ) )
            midiNotesOff( k, loopMidi[(size_t)juce::jlimit( 0, MaxInstruments - 1, k.instrument )], 0 );

    {
        int s1, n1, s2, n2;
        fifo.prepareToRead( fifo.getNumReady(), s1, n1, s2, n2 );
        for( int i = 0; i < n1; ++i ) run( commands[(size_t)( s1 + i )] );
        for( int i = 0; i < n2; ++i ) run( commands[(size_t)( s2 + i )] );
        fifo.finishedRead( n1 + n2 );
    }
    for( int c = 0; c < NumClips; ++c )
    {
        auto& k = clips[(size_t)c];
        if( pressedDown[(size_t)c] && clock - pressedAt[(size_t)c] > (juce::int64)( sr * LongPressSeconds ) ) // held: clear
        {
            pressedDown[(size_t)c] = false;
            clear( c );
            say( MsgCleared, trackOf( c ) );
        }
        if( k.clearAfterFade && k.fade == 0 ) clear( c );
        if( k.midi && k.anySounding && k.state != ClipState::Playing )
            midiNotesOff( k, loopMidi[(size_t)juce::jlimit( 0, MaxInstruments - 1, k.instrument )], 0 );
    }

    if( pausing && loopGain <= 0.f ) stopTransport();
    blockStart = pos;
    blockRunning = running.load();
    if( !blockRunning )
    {
        for( auto& s : numSegments ) s = 0;
        return;
    }
    if( countingIn && pos >= 0 ) countingIn = false;

    for( int c = 0; c < NumClips; ++c )
    {
        auto& k = clips[(size_t)c];
        auto& segs = segments[(size_t)c];
        int ns = 0, cur = 0;
        for( int guard = 0; guard < 3; ++guard )
        {
            if( k.pending == Pending::None || k.pendingAt >= pos + n ) break;
            const int t = (int)juce::jlimit<juce::int64>( cur, n, k.pendingAt - pos );
            if( t > cur )
            {
                segs[(size_t)ns++] = { cur, t, k.state, k.overdub, k.anchor };
                midiSegment( c, cur, t, live, loopMidi );
            }
            applyPending( c, t, loopMidi );
            cur = t;
        }
        if( cur < n )
        {
            segs[(size_t)ns++] = { cur, n, k.state, k.overdub, k.anchor };
            midiSegment( c, cur, n, live, loopMidi );
        }
        numSegments[(size_t)c] = ns;
    }
}

void LoopEngine::endBlock( const juce::AudioBuffer<float>& keys, const juce::AudioBuffer<float>* input, juce::AudioBuffer<float>& out )
{
    const int n = juce::jmin( blockLen, out.getNumSamples() );
    const int outCh = out.getNumChannels();
    auto chan = []( const juce::AudioBuffer<float>* b, int ch ) -> const float* {
        if( b == nullptr || b->getNumChannels() == 0 ) return nullptr;
        return b->getReadPointer( juce::jmin( ch, b->getNumChannels() - 1 ) );
    };
    const float* kl = chan( &keys, 0 );
    const float* kr = chan( &keys, 1 );
    const float* il = chan( input, 0 );
    const float* ir = chan( input, 1 );
    const int keyLen = keys.getNumSamples(), inLen = input != nullptr ? input->getNumSamples() : 0;
    auto keyAt = [&]( const float* p, int i ) { return p != nullptr && i < keyLen ? p[i] : 0.f; };
    auto inAt = [&]( const float* p, int i ) { return p != nullptr && i < inLen ? p[i] : 0.f; };
    const juce::int64 lat = inputLatency.load();

    // each track's volume glides (about 30 ms) to where its fader is now
    {
        const float coef = 1.f - std::exp( -1.f / (float)( 0.03 * sr ) );
        const float masterTarget = master.load();
        for( int t = 0; t < NumTracks; ++t )
        {
            auto& ramp = gainRamp[(size_t)t];
            if( (int)ramp.size() < n ) ramp.resize( (size_t)n ); // (only if the host sends a bigger block than promised)
            const float target = trackMute[(size_t)t].load() ? 0.f : trackVolume[(size_t)t].load();
            float g = trackGain[(size_t)t], m = masterGain;
            for( int i = 0; i < n; ++i )
            {
                g += ( target - g ) * coef;
                m += ( masterTarget - m ) * coef;
                ramp[(size_t)i] = g * m;
            }
            trackGain[(size_t)t] = g;
            if( t == NumTracks - 1 ) masterGain = m;
        }
    }

    if( blockRunning )
    {
        // loop gain: fades everything out when pausing
        float g0 = loopGain;
        const float gStep = pausing ? -1.f / (float)FadeOut : 0.f;
        for( int c = 0; c < NumClips; ++c )
        {
            auto& k = clips[(size_t)c];
            if( k.midi ) continue;
            const int t = trackOf( c );
            const auto src = (Source)trackSource[(size_t)t].load();
            const bool useKeys = src != Source::Input, useInput = src != Source::Keys;
            const float* vol = gainRamp[(size_t)t].data();
            for( int si = 0; si < numSegments[(size_t)c]; ++si )
            {
                const auto& sg = segments[(size_t)c][(size_t)si];
                for( int i = sg.from; i < sg.to; ++i )
                {
                    const auto now = blockStart + i;
                    const float g = juce::jmax( 0.f, g0 + gStep * (float)i );
                    if( sg.state == ClipState::Recording )
                    {
                        const auto off = now - k.recStart;
                        if( useKeys ) writeSample( k, off, keyAt( kl, i ), keyAt( kr, i ), false );
                        if( useInput && off - lat >= 0 ) writeSample( k, off - lat, inAt( il, i ), inAt( ir, i ), false );
                        continue;
                    }
                    if( k.length <= 0 ) continue;
                    // after closing: catch the seam (what came right after the end) and the late input
                    if( k.tail > 0 )
                    {
                        const auto since = now - ( k.recStart + k.length );
                        if( since >= 0 )
                        {
                            if( useKeys && since < SeamLen )
                            {
                                k.seam[(size_t)( 2 * since )] += keyAt( kl, i );
                                k.seam[(size_t)( 2 * since + 1 )] += keyAt( kr, i );
                            }
                            const auto si2 = since - lat;
                            if( useInput )
                            {
                                if( si2 < 0 ) writeSample( k, k.length + si2, inAt( il, i ), inAt( ir, i ), false );
                                else if( si2 < SeamLen )
                                {
                                    k.seam[(size_t)( 2 * si2 )] += inAt( il, i );
                                    k.seam[(size_t)( 2 * si2 + 1 )] += inAt( ir, i );
                                }
                            }
                            if( --k.tail <= 0 )
                            {
                                // crossfade the start of the loop with what followed its end: no click at the seam
                                for( int j = 0; j < SeamLen && j < k.length; ++j )
                                {
                                    const float w = (float)j / (float)SeamLen;
                                    for( int ch = 0; ch < 2; ++ch )
                                        if( auto* s = sampleAt( k, j, ch ) ) *s = *s * w + k.seam[(size_t)( 2 * j + ch )] * ( 1.f - w );
                                }
                            }
                        }
                    }
                    float fg = 1.f;
                    if( sg.state == ClipState::Stopped )
                    {
                        if( k.fade <= 0 ) continue;
                        fg = (float)k.fade / (float)FadeOut;
                        --k.fade;
                    }
                    else if( sg.state != ClipState::Playing ) continue;
                    else if( k.fade < 0 )
                    {
                        fg = 1.f - (float)( -k.fade ) / (float)FadeIn;
                        ++k.fade;
                    }
                    const auto off = wrap( now - sg.anchor, k.length );
                    const float* l = sampleAt( k, off, 0 );
                    const float* r = sampleAt( k, off, 1 );
                    if( l == nullptr ) continue;
                    const float gain = vol[i] * fg * g;
                    const float lv = *l * gain, rv = *r * gain;
                    if( outCh > 0 ) out.getWritePointer( 0 )[i] += lv;
                    if( outCh > 1 ) out.getWritePointer( 1 )[i] += rv;
                    if( sg.state == ClipState::Playing && sg.overdub )
                    {
                        if( useKeys ) writeSample( k, off, keyAt( kl, i ), keyAt( kr, i ), true );
                        if( useInput ) writeSample( k, wrap( off - lat, k.length ), inAt( il, i ), inAt( ir, i ), true );
                    }
                }
            }
        }
        loopGain = juce::jmax( 0.f, g0 + gStep * (float)n );

        // metronome (always during the count-in)
        if( click.load() || countingIn.load() )
        {
            for( int i = 0; i < n; ++i )
            {
                const auto now = blockStart + i;
                if( wrap( now, beatLen ) == 0 )
                {
                    clickEnv = 0.5f;
                    clickFreq = wrap( now, barLen ) == 0 ? 1600.f : 1000.f;
                    clickPhase = 0.f;
                }
                if( clickEnv > 1.0e-4f )
                {
                    const float v = std::sin( clickPhase ) * clickEnv;
                    clickPhase += juce::MathConstants<float>::twoPi * clickFreq / (float)sr;
                    clickEnv *= 0.9985f;
                    for( int ch = 0; ch < juce::jmin( 2, outCh ); ++ch ) out.getWritePointer( ch )[i] += v;
                }
            }
        }
        pos += n;
    }

    if( monitor.load() && input != nullptr )
        for( int ch = 0; ch < juce::jmin( 2, outCh ); ++ch )
            if( const float* p = chan( input, ch ) ) out.addFrom( ch, 0, p, juce::jmin( n, inLen ) );

    for( auto& tl : instrumentTail )
        if( tl > 0 ) tl = juce::jmax( 0, tl - n );
    clock += n;
    publish();
}

void LoopEngine::publish()
{
    bool any = false;
    for( int c = 0; c < NumClips; ++c )
    {
        const auto& k = clips[(size_t)c];
        auto set = [&]( auto& a, auto v ) { if( a.load() != v ) { a.store( v ); any = true; } };
        set( statusState[(size_t)c], (int)k.state );
        set( statusPending[(size_t)c], (int)k.pending );
        set( statusOverdub[(size_t)c], k.overdub );
        set( statusMidi[(size_t)c], k.state == ClipState::Empty ? trackMidi[(size_t)trackOf( c )].load() : k.midi );
        set( statusInst[(size_t)c], k.instrument );
        const auto len = k.state == ClipState::Recording ? pos - k.recStart : k.length;
        set( statusBars[(size_t)c], (int)( len > 0 ? ( len + barLen - 1 ) / barLen : 0 ) );
        float prog = 0.f;
        if( running && k.length > 0 && k.state == ClipState::Playing ) prog = (float)wrap( pos - k.anchor, k.length ) / (float)k.length;
        else if( k.state == ClipState::Recording && recordBars.load() > 0 ) prog = (float)( pos - k.recStart ) / (float)( recordBars.load() * barLen );
        statusProgress[(size_t)c].store( prog );
    }
    const int b = running ? (int)( pos >= 0 ? pos / barLen + 1 : -( ( -pos + barLen - 1 ) / barLen ) ) : 0;
    const int bt = running ? (int)( wrap( pos, barLen ) / beatLen ) + 1 : 0;
    if( b != barNow.load() || bt != beatNow.load() ) any = true;
    barNow = b;
    beatNow = bt;
    memUsed = numPoolBlocks > 0 ? 1.f - (float)freeBlocks.size() / (float)numPoolBlocks : 0.f;
    if( any ) ++changed;
}
} // namespace obzloop
