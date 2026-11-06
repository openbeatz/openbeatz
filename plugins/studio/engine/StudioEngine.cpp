// SPDX-License-Identifier: AGPL-3.0-or-later

#include "StudioEngine.h"

namespace obzstudio
{
namespace
{
    juce::int64 wrap( juce::int64 v, juce::int64 len ) { return len <= 0 ? 0 : ( ( v % len ) + len ) % len; }
    float dbToGain( float db ) { return db <= -69.9f ? 0.f : juce::Decibels::decibelsToGain( db ); }
    bool recordable( const juce::MidiMessage& m )
    {
        return m.isNoteOnOrOff() || m.isController() || m.isPitchWheel() || m.isChannelPressure() || m.isAftertouch();
    }
}

juce::Colour defaultTrackColour( int i )
{
    // OpenBeatz brand accents (plugins/common/OBZSkin.h, obz::brandc), plus one yellow
    static const juce::uint32 palette[] = { 0xffe3af79, 0xffc4d85b, 0xff2f8fff, 0xffee7f9c, 0xffb58ee8, 0xff35d1cc,
                                            0xffe68c61, 0xff829fff, 0xff23c9e8, 0xff9b30ff, 0xfff4d35e, 0xff6255ff };
    return juce::Colour( palette[(size_t)( ( i % 12 ) + 12 ) % 12] );
}

StudioEngine::StudioEngine()
{
    setBarLength( 110.0 );
    writerThread.startThread();
}

StudioEngine::~StudioEngine()
{
    stopTake();
    writerThread.stopThread( 2000 );
}

// ---- setup ----------------------------------------------------------------------------------------

void StudioEngine::prepare( double sampleRate, int maxBlockSize, double poolMinutes )
{
    const juce::ScopedLock sl( lock );
    const double oldBpm = bpm.load();
    sr = sampleRate > 0 ? sampleRate : 48000.0;
    maxBlock = juce::jmax( 16, maxBlockSize );

    const int want = juce::jmax( 16, (int)( poolMinutes * 60.0 * 48000.0 / BlockLen ) ); // sized in 48 kHz minutes
    if( want != numBlocks )
    {
        // a new pool: every audio clip is gone (only happens when the memory setting changes)
        for( auto& k : tracks )
            if( k != nullptr )
                for( auto& c : k->clips )
                    if( !c.midi ) c = Clip{};
        numBlocks = want;
        pool.assign( (size_t)numBlocks * 2 * BlockLen, 0.f );
        freeList.clear();
        freeList.reserve( (size_t)numBlocks );
        for( int b = numBlocks - 1; b >= 0; --b ) freeList.push_back( b );
    }
    seam.assign( 2 * SeamLen, 0.f );
    mix.setSize( 2, maxBlock );
    cueMix.setSize( 2, maxBlock );
    clickBuf.setSize( 2, maxBlock );
    clockOut.ensureSize( 512 );
    inputScratch.setSize( 2, maxBlock );
    live.ensureSize( 4096 );
    keyboardMidi.ensureSize( 1024 );
    collector.reset( sr );
    taps.reserve( 8 );
    masterGain.reset( sr, 0.03 );
    glueComp.prepare( sr );
    masterGain.setCurrentAndTargetValue( dbToGain( masterDb ) );

    for( auto& h : masterFx )
        if( h != nullptr ) { h->proc->releaseResources(); prepareHosted( *h ); }
    for( auto& r : returns )
    {
        r.buffer.setSize( 2, maxBlock );
        r.gain.reset( sr, 0.03 );
        r.gain.setCurrentAndTargetValue( dbToGain( r.db ) );
        for( auto& h : r.fx )
            if( h != nullptr ) { h->proc->releaseResources(); prepareHosted( *h ); }
    }
    limLen = juce::jmax( 8, (int)std::lround( sr * 0.001 ) );
    limDelay.assign( (size_t)limLen * 2, 0.f );
    limTarget.assign( (size_t)limLen + 1, 1.f ); // the samples in the delay and the one leaving it
    limTargetPos = 0;
    limSmooth.assign( (size_t)limLen, 1.f );
    limPos = 0;
    limHeld = limRelease = 1.f;
    limSum = (float)limLen;
    for( int t = 0; t < trackCount.load(); ++t ) prepareTrack( *tracks[(size_t)t] );

    setBarLength( oldBpm );
    prepared = true;
    bump();
}

void StudioEngine::release()
{
    const juce::ScopedLock sl( lock );
    for( auto& h : masterFx )
        if( h != nullptr ) h->proc->releaseResources();
    for( auto& r : returns )
        for( auto& h : r.fx )
            if( h != nullptr ) h->proc->releaseResources();
    for( int t = 0; t < trackCount.load(); ++t )
    {
        auto& k = *tracks[(size_t)t];
        if( k.instrument != nullptr ) k.instrument->proc->releaseResources();
        for( auto& h : k.inserts )
            if( h != nullptr ) h->proc->releaseResources();
    }
    prepared = false;
}

void StudioEngine::prepareTrack( Track& k )
{
    k.buffer.setSize( 2, maxBlock );
    k.midi.ensureSize( 4096 );
    k.gainL.reset( sr, 0.03 );
    k.gainR.reset( sr, 0.03 );
    k.strip.prepare( sr );
    for( size_t b = 0; b < k.sendGain.size(); ++b ) { k.sendGain[b].reset( sr, 0.03 ); k.sendGain[b].setCurrentAndTargetValue( k.sends[b] ); }
    for( auto& c : k.clips )
    {
        c.blocks.reserve( (size_t)numBlocks );
        c.events.reserve( MaxEvents );
        if( c.midi ) c.length = (juce::int64)std::llround( c.beats * (double)beatLen );
    }
    if( k.instrument != nullptr ) { k.instrument->proc->releaseResources(); prepareHosted( *k.instrument ); }
    for( auto& h : k.inserts )
        if( h != nullptr ) { h->proc->releaseResources(); prepareHosted( *h ); }
}

void StudioEngine::prepareHosted( Hosted& h )
{
    auto& p = *h.proc;
    p.enableAllBuses();
    auto layout = p.getBusesLayout();
    if( !layout.outputBuses.isEmpty() ) layout.outputBuses.getReference( 0 ) = juce::AudioChannelSet::stereo();
    if( !layout.inputBuses.isEmpty() ) layout.inputBuses.getReference( 0 ) = juce::AudioChannelSet::stereo();
    if( p.checkBusesLayoutSupported( layout ) ) p.setBusesLayout( layout );
    p.setPlayHead( this );
    p.setRateAndBufferSizeDetails( sr, maxBlock );
    p.prepareToPlay( sr, maxBlock );
    const int ch = juce::jmax( 2, p.getTotalNumInputChannels(), p.getTotalNumOutputChannels() );
    h.buffer.setSize( ch, maxBlock );
    h.midi.ensureSize( 2048 );
}

// ---- tracks ---------------------------------------------------------------------------------------

int StudioEngine::addTrack( TrackType type, const juce::String& name )
{
    auto k = std::make_unique<Track>();
    k->type = type;
    const int n = trackCount.load();
    if( n >= MaxTracks ) return -1;
    k->name = name.isNotEmpty() ? name : juce::String( type == TrackType::Midi ? "MIDI " : "Audio " ) + juce::String( n + 1 );
    k->colour = defaultTrackColour( n );
    k->inputSel = type == TrackType::Audio ? 0 : NoInput;
    for( auto& c : k->clips ) c.midi = type == TrackType::Midi;
    prepareTrack( *k );
    k->gainL.setCurrentAndTargetValue( 1.f );
    k->gainR.setCurrentAndTargetValue( 1.f );
    {
        const juce::ScopedLock sl( lock );
        tracks[(size_t)n] = std::move( k );
        trackCount = n + 1;
    }
    bump();
    return n;
}

std::vector<std::unique_ptr<juce::AudioProcessor>> StudioEngine::removeTrack( int t )
{
    std::vector<std::unique_ptr<juce::AudioProcessor>> plugins;
    std::unique_ptr<Track> gone;
    {
        const juce::ScopedLock sl( lock );
        if( tr( t ) == nullptr ) return plugins;
        for( auto& c : tracks[(size_t)t]->clips ) freeBlocks( c );
        gone = std::move( tracks[(size_t)t] );
        const int n = trackCount.load();
        for( int i = t; i < n - 1; ++i ) tracks[(size_t)i] = std::move( tracks[(size_t)i + 1] );
        trackCount = n - 1;
        if( selected.load() >= n - 1 ) selected = juce::jmax( 0, n - 2 );
    }
    if( gone->instrument != nullptr ) plugins.push_back( std::move( gone->instrument->proc ) );
    for( auto& h : gone->inserts )
        if( h != nullptr ) plugins.push_back( std::move( h->proc ) );
    bump();
    return plugins;
}

void StudioEngine::moveTrack( int from, int to )
{
    const juce::ScopedLock sl( lock );
    const int n = trackCount.load();
    if( !juce::isPositiveAndBelow( from, n ) || !juce::isPositiveAndBelow( to, n ) || from == to ) return;
    auto k = std::move( tracks[(size_t)from] );
    if( from < to ) for( int i = from; i < to; ++i ) tracks[(size_t)i] = std::move( tracks[(size_t)i + 1] );
    else            for( int i = from; i > to; --i ) tracks[(size_t)i] = std::move( tracks[(size_t)i - 1] );
    tracks[(size_t)to] = std::move( k );
    bump();
}

TrackType StudioEngine::trackType( int t ) const { auto* k = tr( t ); return k != nullptr ? k->type : TrackType::Audio; }
juce::String StudioEngine::trackName( int t ) const { auto* k = tr( t ); return k != nullptr ? k->name : juce::String( t == MasterTrack ? "Master" : "" ); }
void StudioEngine::setTrackName( int t, const juce::String& n ) { if( auto* k = tr( t ); k != nullptr && k->name != n ) { willChangeTrack( t, "rename track" ); k->name = n; bump(); } }
juce::Colour StudioEngine::trackColour( int t ) const { auto* k = tr( t ); return k != nullptr ? k->colour : juce::Colour( 0xfff3f0ea ); }
void StudioEngine::setTrackColour( int t, juce::Colour c ) { if( auto* k = tr( t ); k != nullptr && k->colour != c ) { willChangeTrack( t, "track colour" ); k->colour = c; bump(); } }

void StudioEngine::setVolume( int t, float dB )
{
    dB = juce::jlimit( -70.f, 6.f, dB );
    if( ( t == MasterTrack || returnIndex( t ) >= 0 || tr( t ) != nullptr ) && volume( t ) != dB ) willChangeTrack( t, "volume" );
    const juce::ScopedLock sl( lock );
    if( t == MasterTrack ) masterDb = dB;
    else if( const int b = returnIndex( t ); b >= 0 ) returns[(size_t)b].db = dB;
    else if( auto* k = tr( t ) ) k->volumeDb = dB;
    bump();
}
float StudioEngine::volume( int t ) const
{
    if( t == MasterTrack ) return masterDb;
    if( const int b = returnIndex( t ); b >= 0 ) return returns[(size_t)b].db;
    auto* k = tr( t );
    return k != nullptr ? k->volumeDb : 0.f;
}
void StudioEngine::setPan( int t, float p )
{
    p = juce::jlimit( -1.f, 1.f, p );
    if( auto* k = tr( t ); k != nullptr && k->panPos != p ) willChangeTrack( t, "pan" );
    const juce::ScopedLock sl( lock );
    if( auto* k = tr( t ) ) k->panPos = p;
    bump();
}
float StudioEngine::pan( int t ) const { auto* k = tr( t ); return k != nullptr ? k->panPos : 0.f; }
void StudioEngine::setMute( int t, bool m ) { const juce::ScopedLock sl( lock ); if( auto* k = tr( t ) ) k->muted = m; bump(); }
bool StudioEngine::mute( int t ) const { auto* k = tr( t ); return k != nullptr && k->muted; }
void StudioEngine::setSolo( int t, bool s ) { const juce::ScopedLock sl( lock ); if( auto* k = tr( t ) ) k->soloed = s; bump(); }
bool StudioEngine::solo( int t ) const { auto* k = tr( t ); return k != nullptr && k->soloed; }
void StudioEngine::setArm( int t, bool a ) { const juce::ScopedLock sl( lock ); if( auto* k = tr( t ) ) k->armed = a; bump(); }
bool StudioEngine::arm( int t ) const { auto* k = tr( t ); return k != nullptr && k->armed; }
void StudioEngine::setInput( int t, int in ) { const juce::ScopedLock sl( lock ); if( auto* k = tr( t ) ) k->inputSel = in; bump(); }
int StudioEngine::input( int t ) const { auto* k = tr( t ); return k != nullptr ? k->inputSel : NoInput; }
void StudioEngine::setMonitor( int t, Monitor m ) { const juce::ScopedLock sl( lock ); if( auto* k = tr( t ) ) k->mon = m; bump(); }
Monitor StudioEngine::monitor( int t ) const { auto* k = tr( t ); return k != nullptr ? k->mon : Monitor::Off; }
float StudioEngine::peak( int t ) const
{
    if( t == MasterTrack ) return masterMeter.load();
    if( const int b = returnIndex( t ); b >= 0 ) return returns[(size_t)b].meter.load();
    auto* k = tr( t );
    return k != nullptr ? k->meter.load() : 0.f;
}

void StudioEngine::setCue( int t, bool on ) { const juce::ScopedLock sl( lock ); if( auto* k = tr( t ) ) k->cued = on; bump(); }
bool StudioEngine::cue( int t ) const { auto* k = tr( t ); return k != nullptr && k->cued; }

// MIDI clock for this block: ticks where the beat grid says, Start when the clock passes 0, Stop
// when it stops. While stopped it keeps ticking (drum machines show the tempo).
void StudioEngine::makeClock( int n )
{
    clockOut.clear();
    if( !sendClock.load() || beatLen <= 0 ) { clockStarted = false; return; }
    const double tick = (double)beatLen / 24.0;
    if( running.load() )
    {
        const juce::int64 from = juce::jmax<juce::int64>( pos, 0 );
        if( pos + n <= 0 ) return; // counting in
        if( !clockStarted )
        {
            const int at = (int)( from - pos );
            clockOut.addEvent( juce::MidiMessage::songPositionPointer( 0 ), at );
            clockOut.addEvent( juce::MidiMessage::midiStart(), at );
            clockStarted = true;
        }
        for( auto k = (juce::int64)std::ceil( (double)from / tick - 1.0e-9 );; ++k )
        {
            const auto p = (juce::int64)std::llround( (double)k * tick );
            if( p >= pos + n ) break;
            if( p >= from ) clockOut.addEvent( juce::MidiMessage::midiClock(), (int)( p - pos ) );
        }
    }
    else
    {
        if( clockStarted ) { clockOut.addEvent( juce::MidiMessage::midiStop(), 0 ); clockStarted = false; }
        for( auto k = (juce::int64)std::ceil( (double)clock / tick - 1.0e-9 );; ++k )
        {
            const auto p = (juce::int64)std::llround( (double)k * tick );
            if( p >= clock + n ) break;
            if( p >= clock ) clockOut.addEvent( juce::MidiMessage::midiClock(), (int)( p - clock ) );
        }
    }
}

void StudioEngine::setSend( int t, int bus, float level )
{
    level = juce::jlimit( 0.f, 1.f, level );
    if( !juce::isPositiveAndBelow( bus, NumReturns ) ) return;
    if( auto* k = tr( t ); k != nullptr && k->sends[(size_t)bus] != level ) willChangeTrack( t, bus == 0 ? "send A" : "send B" );
    const juce::ScopedLock sl( lock );
    if( auto* k = tr( t ) ) k->sends[(size_t)bus] = level;
    bump();
}

void StudioEngine::setStrip( int t, Strip knob, float v )
{
    auto* k = tr( t );
    if( k == nullptr ) return;
    switch( knob )
    {
        case Strip::LowCut:  v = v < obz::ChannelEQ::MinCut ? 0.f : juce::jlimit( obz::ChannelEQ::MinCut, obz::ChannelEQ::MaxCut, v ); break;
        case Strip::MidFreq: v = juce::jlimit( obz::ChannelEQ::MinMid, obz::ChannelEQ::MaxMid, v ); break;
        case Strip::Comp:    v = juce::jlimit( 0.f, 1.f, v ); break;
        default:             v = juce::jlimit( -12.f, 12.f, v ); break;
    }
    if( strip( t, knob ) == v ) return;
    willChangeTrack( t, knob == Strip::Comp ? "compressor" : "EQ" );
    const juce::ScopedLock sl( lock );
    switch( knob )
    {
        case Strip::LowCut:  k->eq.lowCut = v; break;
        case Strip::Low:     k->eq.low = v; break;
        case Strip::Mid:     k->eq.mid = v; break;
        case Strip::MidFreq: k->eq.midFreq = v; break;
        case Strip::High:    k->eq.high = v; break;
        case Strip::Comp:    k->comp = v; break;
    }
    bump();
}

float StudioEngine::strip( int t, Strip knob ) const
{
    auto* k = tr( t );
    if( k == nullptr ) return knob == Strip::MidFreq ? 1000.f : 0.f;
    switch( knob )
    {
        case Strip::LowCut:  return k->eq.lowCut;
        case Strip::Low:     return k->eq.low;
        case Strip::Mid:     return k->eq.mid;
        case Strip::MidFreq: return k->eq.midFreq;
        case Strip::High:    return k->eq.high;
        case Strip::Comp:    return k->comp;
    }
    return 0.f;
}

obz::ChannelEQ::Settings StudioEngine::eqSettings( int t ) const { auto* k = tr( t ); return k != nullptr ? k->eq : obz::ChannelEQ::Settings{}; }
float StudioEngine::compReduction( int t ) const { auto* k = tr( t ); return k != nullptr ? k->compDb.load() : 0.f; }

void StudioEngine::setGlue( float a )
{
    a = juce::jlimit( 0.f, 1.f, a );
    if( glueAmt.load() == a ) return;
    willChangeTrack( MasterTrack, "glue" );
    glueAmt = a;
    bump();
}

float StudioEngine::send( int t, int bus ) const
{
    auto* k = tr( t );
    return k != nullptr && juce::isPositiveAndBelow( bus, NumReturns ) ? k->sends[(size_t)bus] : 0.f;
}
void StudioEngine::selectTrack( int t ) { selected = juce::jlimit( 0, juce::jmax( 0, trackCount.load() - 1 ), t ); bump(); }

// ---- plugins --------------------------------------------------------------------------------------

std::unique_ptr<StudioEngine::Hosted>* StudioEngine::slotPtr( int track, int slot ) const
{
    auto* self = const_cast<StudioEngine*>( this );
    if( track == MasterTrack )
        return juce::isPositiveAndBelow( slot, MaxInserts ) ? &self->masterFx[(size_t)slot] : nullptr;
    if( const int b = returnIndex( track ); b >= 0 )
        return juce::isPositiveAndBelow( slot, MaxInserts ) ? &self->returns[(size_t)b].fx[(size_t)slot] : nullptr;
    auto* k = tr( track );
    if( k == nullptr ) return nullptr;
    if( slot == InstrumentSlot ) return &k->instrument;
    return juce::isPositiveAndBelow( slot, MaxInserts ) ? &k->inserts[(size_t)slot] : nullptr;
}

std::unique_ptr<juce::AudioProcessor> StudioEngine::setProcessor( int track, int slot, std::unique_ptr<juce::AudioProcessor> p )
{
    std::unique_ptr<Hosted> fresh;
    if( p != nullptr )
    {
        fresh = std::make_unique<Hosted>();
        fresh->proc = std::move( p );
        prepareHosted( *fresh );
    }
    std::unique_ptr<Hosted> old;
    {
        const juce::ScopedLock sl( lock );
        auto* ptr = slotPtr( track, slot );
        if( ptr == nullptr ) return fresh != nullptr ? std::move( fresh->proc ) : nullptr;
        old = std::move( *ptr );
        *ptr = std::move( fresh );
    }
    bump();
    if( old == nullptr ) return nullptr;
    old->proc->releaseResources();
    return std::move( old->proc );
}

juce::AudioProcessor* StudioEngine::processor( int track, int slot ) const
{
    auto* ptr = slotPtr( track, slot );
    return ptr != nullptr && *ptr != nullptr ? ( *ptr )->proc.get() : nullptr;
}

void StudioEngine::setBypass( int track, int slot, bool b )
{
    const juce::ScopedLock sl( lock );
    if( auto* ptr = slotPtr( track, slot ) )
        if( *ptr != nullptr ) ( *ptr )->bypass = b;
    bump();
}

bool StudioEngine::bypass( int track, int slot ) const
{
    auto* ptr = slotPtr( track, slot );
    return ptr != nullptr && *ptr != nullptr && ( *ptr )->bypass;
}

// ---- timing ---------------------------------------------------------------------------------------

void StudioEngine::setBarLength( double wanted )
{
    // a bar is a whole number of samples (divisible by 4), so loops never drift
    wanted = juce::jlimit( 40.0, 240.0, wanted );
    barLen = juce::jmax<juce::int64>( 16, (juce::int64)std::llround( sr * 240.0 / wanted / 4.0 ) * 4 );
    beatLen = barLen / 4;
    bpm = sr * 240.0 / (double)barLen;
}

juce::int64 StudioEngine::unitLength() const
{
    switch( (Quantize)quant.load() )
    {
        case Quantize::Beat: return beatLen;
        case Quantize::TwoBars: return barLen * 2;
        case Quantize::FourBars: return barLen * 4;
        default: return barLen;
    }
}

juce::int64 StudioEngine::nextBoundary( juce::int64 from ) const
{
    if( quant.load() == (int)Quantize::None ) return from;
    const auto unit = unitLength();
    const auto k = from >= 0 ? ( from + unit - 1 ) / unit : -( ( -from ) / unit );
    return k * unit;
}

void StudioEngine::startClock( bool withCountIn )
{
    running = true;
    pos = withCountIn ? -barLen : 0;
    for( int t = 0; t < trackCount.load(); ++t )
        for( auto& c : tracks[(size_t)t]->clips )
            if( c.pending == Pending::Record && c.pendingAt == WaitForPlay ) c.pendingAt = 0;
    countingIn = withCountIn;
    clickEnv = 0.f;
}

float StudioEngine::sourceSample( const Clip& c, juce::int64 at, int ch ) const
{
    if( at < 0 || at >= c.length || at / BlockLen >= (juce::int64)c.blocks.size() ) return 0.f;
    return blockData( c.blocks[(size_t)( at / BlockLen )], ch )[(size_t)( at % BlockLen )];
}

bool StudioEngine::nextStretchJob( StretchJob& job )
{
    std::vector<std::unique_ptr<Clip::Stretched>> unused;
    bool found = false;
    {
        const juce::ScopedLock sl( lock );
        for( int t = 0; t < trackCount.load() && !found; ++t )
            for( int s = 0; s < NumScenes && !found; ++s )
            {
                auto& c = tracks[(size_t)t]->clips[(size_t)s];
                if( c.midi || c.state == ClipState::Empty || c.state == ClipState::Recording || c.tail > 0 ) continue;
                const auto loop = loopLength( c );
                if( std::abs( loop - c.length ) <= 1 ) { if( c.stretched != nullptr ) unused.push_back( std::move( c.stretched ) ); continue; }
                if( c.stretched != nullptr && c.stretched->beatLen == beatLen ) continue;
                job.t = t;
                job.s = s;
                job.version = c.version;
                job.beatLen = beatLen;
                job.outLength = loop;
                found = true;
            }
    }
    unused.clear(); // freed here, not on the audio thread
    if( !found ) return false;
    double beats = 0;
    return clipAudio( job.t, job.s, job.source, beats );
}

void StudioEngine::stretchDone( const StretchJob& job, juce::AudioBuffer<float>&& audio )
{
    auto fresh = std::make_unique<Clip::Stretched>();
    fresh->beatLen = job.beatLen;
    fresh->audio = std::move( audio );
    {
        const juce::ScopedLock sl( lock );
        auto* k = tr( job.t );
        if( k == nullptr || !juce::isPositiveAndBelow( job.s, NumScenes ) ) return;
        auto& c = k->clips[(size_t)job.s];
        if( c.version != job.version || job.beatLen != beatLen || fresh->audio.getNumSamples() < loopLength( c ) ) return; // changed meanwhile
        std::swap( c.stretched, fresh );
    }
    bump();
    // the old copy (in fresh now) is freed here, on the message thread
}

bool StudioEngine::isStretched( int t, int s ) const
{
    auto* k = tr( t );
    if( k == nullptr || !juce::isPositiveAndBelow( s, NumScenes ) ) return true;
    const juce::ScopedLock sl( lock );
    const auto& c = k->clips[(size_t)s];
    if( c.midi || c.state == ClipState::Empty ) return true;
    return std::abs( loopLength( c ) - c.length ) <= 1 || ( c.stretched != nullptr && c.stretched->beatLen == beatLen );
}

bool StudioEngine::hasAudioClips() const
{
    for( int t = 0; t < trackCount.load(); ++t )
        for( auto& c : tracks[(size_t)t]->clips )
            if( !c.midi && c.state != ClipState::Empty ) return true;
    return false;
}

bool StudioEngine::setTempo( double wanted )
{
    const juce::ScopedLock sl( lock );
    for( int t = 0; t < trackCount.load(); ++t )
        for( auto& c : tracks[(size_t)t]->clips )
            if( !c.midi && ( c.state == ClipState::Recording || c.tail > 0 ) )
            {
                say( "Change the tempo after the audio recording" );
                return false;
            }
    const auto oldBeat = (double)beatLen;
    setBarLength( wanted );
    const double ratio = (double)beatLen / oldBeat;
    auto scale = [ratio]( juce::int64 v ) { return (juce::int64)std::llround( (double)v * ratio ); };
    pos = scale( pos );
    for( int t = 0; t < trackCount.load(); ++t )
        for( auto& c : tracks[(size_t)t]->clips )
        {
            c.anchor = scale( c.anchor );
            c.recStart = scale( c.recStart );
            c.pendingAt = scale( c.pendingAt );
            if( c.midi ) c.length = c.state == ClipState::Recording ? 0 : (juce::int64)std::llround( c.beats * (double)beatLen );
            // audio keeps its own length: it is stretched to the tempo as it plays
        }
    bump();
    return true;
}

void StudioEngine::tapTempo()
{
    const juce::ScopedLock sl( lock );
    const auto t = clock;
    if( !taps.empty() && t - taps.back() > (juce::int64)( sr * 2.0 ) ) taps.clear();
    if( taps.size() >= 6 ) taps.erase( taps.begin() );
    taps.push_back( t );
    if( taps.size() >= 2 )
    {
        const double avg = (double)( taps.back() - taps.front() ) / (double)( taps.size() - 1 );
        const juce::ScopedUnlock ul( lock );
        setTempo( 60.0 * sr / avg );
    }
}

void StudioEngine::say( const juce::String& s )
{
    const juce::ScopedLock sl( msgLock );
    message = s;
}

juce::String StudioEngine::takeMessage()
{
    if( memFullSeen.exchange( false ) ) return "Recording memory is full: the recording was stopped (Settings > Recording memory)";
    const juce::ScopedLock sl( msgLock );
    auto s = message;
    message.clear();
    return s;
}

// ---- clips ----------------------------------------------------------------------------------------

ClipStatus StudioEngine::clip( int t, int s ) const
{
    ClipStatus st;
    auto* k = tr( t );
    if( k == nullptr || !juce::isPositiveAndBelow( s, NumScenes ) ) return st;
    const juce::ScopedLock sl( lock );
    const auto& c = k->clips[(size_t)s];
    st.state = c.state;
    st.pending = c.pending;
    st.midi = c.midi;
    st.overdub = c.overdub;
    st.beats = c.beats;
    if( c.state == ClipState::Playing && loopLength( c ) > 0 )
        st.progress = (float)wrap( pos - c.anchor, loopLength( c ) ) / (float)loopLength( c );
    else if( c.state == ClipState::Recording )
    {
        const auto unit = (double)barLen;
        const auto done = (double)juce::jmax<juce::int64>( 0, pos - c.recStart );
        st.progress = (float)( std::fmod( done, unit ) / unit );
    }
    return st;
}

int StudioEngine::playingSlot( const Track& k ) const
{
    for( int s = 0; s < NumScenes; ++s )
    {
        const auto& c = k.clips[(size_t)s];
        if( c.state == ClipState::Recording || c.state == ClipState::Playing ) return s;
    }
    return -1;
}

void StudioEngine::launchClip( int t, int s )
{
    const juce::ScopedLock sl( lock );
    launch( t, s, false );
    bump();
}

void StudioEngine::launch( int t, int s, bool fromScene )
{
    auto* k = tr( t );
    if( k == nullptr || !juce::isPositiveAndBelow( s, NumScenes ) ) return;
    auto& c = k->clips[(size_t)s];

    // tapping a clip that is waiting for the bar cancels it
    if( c.pending != Pending::None && !fromScene )
    {
        if( c.pending == Pending::Record ) clearClip( c );
        c.pending = Pending::None;
        return;
    }

    auto boundary = [this] { return running.load() ? nextBoundary( pos ) : (juce::int64)0; };
    switch( c.state )
    {
        case ClipState::Empty:
            if( !k->armed )
            {
                // an empty slot on a track that isn't armed stops the track
                const int ps = playingSlot( *k );
                if( ps >= 0 && running.load() )
                {
                    auto& p = k->clips[(size_t)ps];
                    if( p.state == ClipState::Recording ) { p.pending = Pending::Close; p.pendingAt = juce::jmax( nextBoundary( pos ), p.recStart + 1 ); }
                    else { p.pending = Pending::Stop; p.pendingAt = boundary(); }
                }
                return;
            }
            c.midi = k->type == TrackType::Midi;
            willChangeClip( t, s, "recording" );
            if( !running.load() && recordOnPlay.load() && !countIn.load() )
            {
                // the clock waits for you: the first note (or sound on the input) starts it and the recording
                c.pending = Pending::Record;
                c.pendingAt = WaitForPlay;
                say( "Play to start recording" );
                return;
            }
            if( !running.load() ) startClock( countIn.load() );
            c.pending = Pending::Record;
            c.pendingAt = juce::jmax<juce::int64>( 0, boundary() );
            if( countingIn.load() ) c.pendingAt = 0;
            return;

        case ClipState::Recording:
        {
            auto at = nextBoundary( pos );
            if( at <= c.recStart ) at = c.recStart + unitLength();
            c.pending = Pending::Close;
            c.pendingAt = at;
            return;
        }

        case ClipState::Playing:
            if( fromScene ) { c.pending = Pending::Play; c.pendingAt = boundary(); return; } // scenes restart their clips
            c.pending = Pending::Stop;
            c.pendingAt = boundary();
            return;

        case ClipState::Stopped:
            if( !running.load() ) startClock( false );
            c.pending = Pending::Play;
            c.pendingAt = boundary();
            return;
    }
}

void StudioEngine::launchScene( int s )
{
    const juce::ScopedLock sl( lock );
    if( !juce::isPositiveAndBelow( s, NumScenes ) ) return;
    selectedScene = s;
    // start the clock once for everyone (so they all land on the same bar)
    bool anything = false;
    for( int t = 0; t < trackCount.load(); ++t )
    {
        const auto& c = tracks[(size_t)t]->clips[(size_t)s];
        anything |= c.state != ClipState::Empty || tracks[(size_t)t]->armed;
    }
    if( !anything ) return;
    for( int t = 0; t < trackCount.load(); ++t )
    {
        auto& k = *tracks[(size_t)t];
        auto& c = k.clips[(size_t)s];
        if( c.state == ClipState::Empty && !k.armed )
        {
            launch( t, s, true ); // stops the track
            continue;
        }
        if( c.state == ClipState::Recording ) continue;
        launch( t, s, true );
    }
    bump();
}

void StudioEngine::stopTrack( int t )
{
    const juce::ScopedLock sl( lock );
    auto* k = tr( t );
    if( k == nullptr ) return;
    for( auto& c : k->clips )
    {
        if( c.pending == Pending::Record ) { clearClip( c ); continue; }
        if( c.pending == Pending::Play ) c.pending = Pending::None;
        if( c.state == ClipState::Recording )
        {
            c.pending = Pending::Close;
            c.pendingAt = juce::jmax( nextBoundary( pos ), c.recStart + 1 );
            c.overdub = true; // re-used as "stop after closing" while recording
        }
        else if( c.state == ClipState::Playing && running.load() )
        {
            c.pending = Pending::Stop;
            c.pendingAt = nextBoundary( pos );
        }
    }
    bump();
}

void StudioEngine::stopAllClips()
{
    for( int t = 0; t < trackCount.load(); ++t ) stopTrack( t );
}

void StudioEngine::sessionRecord()
{
    const juce::ScopedLock sl( lock );
    bool anyArmed = false;
    for( int t = 0; t < trackCount.load(); ++t )
    {
        auto& k = *tracks[(size_t)t];
        if( !k.armed ) continue;
        anyArmed = true;
        const int ps = playingSlot( k );
        if( ps >= 0 && k.clips[(size_t)ps].state == ClipState::Recording ) { launch( t, ps, false ); continue; }
        if( ps >= 0 && k.clips[(size_t)ps].midi )
        {
            if( !k.clips[(size_t)ps].overdub ) willChangeClip( t, ps, "overdub" );
            k.clips[(size_t)ps].overdub = !k.clips[(size_t)ps].overdub;
            continue;
        }
        bool pendingRecord = false;
        for( auto& c : k.clips ) pendingRecord |= c.pending == Pending::Record;
        if( pendingRecord ) continue;
        for( int i = 0; i < NumScenes; ++i )
        {
            const int s = ( selectedScene.load() + i ) % NumScenes;
            if( k.clips[(size_t)s].state == ClipState::Empty ) { launch( t, s, false ); break; }
        }
    }
    if( !anyArmed ) say( "Arm a track first (the record button on the track)" );
    bump();
}

void StudioEngine::clearClip( Clip& c )
{
    freeBlocks( c );
    const bool midi = c.midi;
    auto name = c.name;
    c.state = ClipState::Empty;
    c.pending = Pending::None;
    c.overdub = false;
    c.length = 0;
    c.beats = 0;
    c.tail = 0;
    c.fade = 0;
    c.events.clear();
    for( auto& ch : c.held ) ch.fill( false );
    c.midi = midi;
    c.name.clear();
    c.stretched.reset(); // (message thread in practice: audio-thread clears only meet clips that never had one)
    c.version = ++stamps;
    juce::ignoreUnused( name );
}

void StudioEngine::deleteClip( int t, int s )
{
    if( tr( t ) == nullptr || !juce::isPositiveAndBelow( s, NumScenes ) ) return;
    const auto st = clip( t, s );
    if( st.state != ClipState::Empty || st.pending != Pending::None ) willChangeClip( t, s, "delete clip" );
    const juce::ScopedLock sl( lock );
    auto* k = tr( t );
    if( k == nullptr ) return;
    auto& c = k->clips[(size_t)s];
    if( c.midi && c.anySounding ) { notesOff( c, k->midi, 0 ); }
    clearClip( c );
    c.midi = k->type == TrackType::Midi;
    bump();
}

void StudioEngine::duplicateClip( int t, int s )
{
    auto* k = tr( t );
    if( k == nullptr || !juce::isPositiveAndBelow( s, NumScenes ) ) return;
    int target = -1;
    for( int i = s + 1; i < NumScenes; ++i )
        if( k->clips[(size_t)i].state == ClipState::Empty ) { target = i; break; }
    if( target < 0 ) { say( "No empty slot below this clip" ); return; }
    double beats = 0;
    if( k->clips[(size_t)s].midi )
    {
        auto ev = clipMidi( t, s, beats );
        if( beats > 0 ) setClipMidi( t, target, ev, beats );
    }
    else
    {
        juce::AudioBuffer<float> audio;
        if( clipAudio( t, s, audio, beats ) ) setClipAudio( t, target, audio, beats );
    }
    setClipName( t, target, clipName( t, s ) );
}

juce::String StudioEngine::clipName( int t, int s ) const
{
    auto* k = tr( t );
    if( k == nullptr || !juce::isPositiveAndBelow( s, NumScenes ) ) return {};
    return k->clips[(size_t)s].name;
}

void StudioEngine::setClipName( int t, int s, const juce::String& n )
{
    if( auto* k = tr( t ) )
        if( juce::isPositiveAndBelow( s, NumScenes ) && k->clips[(size_t)s].name != n )
        {
            if( k->clips[(size_t)s].state != ClipState::Empty ) willChangeClip( t, s, "rename clip" );
            k->clips[(size_t)s].name = n;
            k->clips[(size_t)s].version = ++stamps;
            bump();
        }
}

bool StudioEngine::editClipMidi( int t, int s, const std::vector<MidiEvent>& events, double beats )
{
    auto* k = tr( t );
    if( k == nullptr || !juce::isPositiveAndBelow( s, NumScenes ) || k->type != TrackType::Midi || beats <= 0 ) return false;
    {
        const auto st = clip( t, s );
        if( st.state == ClipState::Empty || st.state == ClipState::Recording ) return setClipMidi( t, s, events, beats );
    }
    willChangeClip( t, s, "edit notes" );
    auto sorted = events;
    std::stable_sort( sorted.begin(), sorted.end(), []( const MidiEvent& a, const MidiEvent& b ) { return a.beat < b.beat; } );
    if( (int)sorted.size() > MaxEvents ) sorted.resize( (size_t)MaxEvents );
    sorted.reserve( MaxEvents );
    {
        const juce::ScopedLock sl( lock );
        auto& c = k->clips[(size_t)s];
        c.events.swap( sorted ); // the old list is freed below, outside the lock
        c.beats = beats;
        c.length = (juce::int64)std::llround( beats * (double)beatLen );
        c.flush = true;
        c.version = ++stamps;
    }
    bump();
    return true;
}

bool StudioEngine::editClipAudio( int t, int s, const juce::AudioBuffer<float>& audio, double beats )
{
    auto* k = tr( t );
    if( k == nullptr || !juce::isPositiveAndBelow( s, NumScenes ) || k->type != TrackType::Audio || audio.getNumSamples() == 0 ) return false;
    {
        const auto st = clip( t, s );
        if( st.state == ClipState::Empty || st.state == ClipState::Recording ) return setClipAudio( t, s, audio, beats );
    }
    willChangeClip( t, s, "edit audio" );
    const juce::int64 len = audio.getNumSamples();
    const int need = (int)( ( len + BlockLen - 1 ) / BlockLen );
    std::vector<int> blocks;
    {
        const juce::ScopedLock sl( lock );
        if( (int)freeList.size() < need ) { say( "Not enough recording memory for this edit (Settings)" ); return false; }
        for( int i = 0; i < need; ++i ) blocks.push_back( allocBlock() );
    }
    for( int ch = 0; ch < 2; ++ch )
    {
        const float* src = audio.getReadPointer( juce::jmin( ch, audio.getNumChannels() - 1 ) );
        for( juce::int64 i = 0; i < len; i += BlockLen )
            std::memcpy( blockData( blocks[(size_t)( i / BlockLen )], ch ), src + i, sizeof( float ) * (size_t)juce::jmin<juce::int64>( BlockLen, len - i ) );
    }
    std::unique_ptr<Clip::Stretched> oldCopy;
    {
        const juce::ScopedLock sl( lock );
        auto& c = k->clips[(size_t)s];
        freeBlocks( c );
        c.blocks = std::move( blocks );
        c.blocks.reserve( (size_t)numBlocks );
        c.length = len;
        c.beats = beats > 0 ? beats : (double)len / (double)beatLen;
        oldCopy = std::move( c.stretched );
        c.version = ++stamps;
    }
    bump();
    return true;
}

juce::uint32 StudioEngine::clipVersion( int t, int s ) const
{
    auto* k = tr( t );
    if( k == nullptr || !juce::isPositiveAndBelow( s, NumScenes ) ) return 0;
    const juce::ScopedLock sl( lock );
    return k->clips[(size_t)s].version;
}

bool StudioEngine::clipAudio( int t, int s, juce::AudioBuffer<float>& out, double& beats ) const
{
    auto* k = tr( t );
    if( k == nullptr || !juce::isPositiveAndBelow( s, NumScenes ) ) return false;
    juce::int64 len = 0;
    std::vector<int> blocks;
    {
        const juce::ScopedLock sl( lock );
        const auto& c = k->clips[(size_t)s];
        if( c.midi || c.state == ClipState::Empty || c.state == ClipState::Recording || c.tail > 0 ) return false;
        len = c.length;
        beats = c.beats;
        blocks = c.blocks;
    }
    // the blocks of a finished clip only change when the message thread deletes it, so copy without the lock
    out.setSize( 2, (int)len );
    for( int ch = 0; ch < 2; ++ch )
        for( juce::int64 i = 0; i < len; i += BlockLen )
        {
            const int n = (int)juce::jmin<juce::int64>( BlockLen, len - i );
            const auto b = blocks[(size_t)( i / BlockLen )];
            std::memcpy( out.getWritePointer( ch, (int)i ), blockData( b, ch ), sizeof( float ) * (size_t)n );
        }
    return true;
}

bool StudioEngine::setClipAudio( int t, int s, const juce::AudioBuffer<float>& audio, double beats )
{
    auto* k = tr( t );
    if( k == nullptr || !juce::isPositiveAndBelow( s, NumScenes ) || k->type != TrackType::Audio || audio.getNumSamples() == 0 ) return false;
    willChangeClip( t, s, "audio" );
    const juce::int64 len = audio.getNumSamples();
    const int need = (int)( ( len + BlockLen - 1 ) / BlockLen );
    std::vector<int> blocks;
    {
        const juce::ScopedLock sl( lock );
        if( (int)freeList.size() < need ) { say( "Not enough recording memory for this audio (Settings)" ); return false; }
        for( int i = 0; i < need; ++i ) blocks.push_back( allocBlock() );
    }
    // fill outside the lock: nobody else knows these blocks yet
    for( int ch = 0; ch < 2; ++ch )
    {
        const float* src = audio.getReadPointer( juce::jmin( ch, audio.getNumChannels() - 1 ) );
        for( juce::int64 i = 0; i < len; i += BlockLen )
        {
            const int n = (int)juce::jmin<juce::int64>( BlockLen, len - i );
            std::memcpy( blockData( blocks[(size_t)( i / BlockLen )], ch ), src + i, sizeof( float ) * (size_t)n );
        }
    }
    {
        const juce::ScopedLock sl( lock );
        auto& c = k->clips[(size_t)s];
        clearClip( c );
        c.midi = false;
        c.blocks = std::move( blocks );
        c.blocks.reserve( (size_t)numBlocks );
        c.length = len;
        c.beats = beats > 0 ? beats : (double)len / (double)beatLen;
        c.state = ClipState::Stopped;
        c.version = ++stamps;
    }
    bump();
    return true;
}

std::vector<MidiEvent> StudioEngine::clipMidi( int t, int s, double& beats ) const
{
    auto* k = tr( t );
    if( k == nullptr || !juce::isPositiveAndBelow( s, NumScenes ) ) return {};
    const juce::ScopedLock sl( lock );
    const auto& c = k->clips[(size_t)s];
    if( !c.midi || c.state == ClipState::Empty || c.state == ClipState::Recording ) { beats = 0; return {}; }
    beats = c.beats;
    return c.events;
}

bool StudioEngine::setClipMidi( int t, int s, const std::vector<MidiEvent>& events, double beats )
{
    auto* k = tr( t );
    if( k == nullptr || !juce::isPositiveAndBelow( s, NumScenes ) || k->type != TrackType::Midi || beats <= 0 ) return false;
    willChangeClip( t, s, "notes" );
    auto sorted = events;
    std::stable_sort( sorted.begin(), sorted.end(), []( const MidiEvent& a, const MidiEvent& b ) { return a.beat < b.beat; } );
    if( (int)sorted.size() > MaxEvents ) sorted.resize( (size_t)MaxEvents );
    sorted.reserve( MaxEvents );
    {
        const juce::ScopedLock sl( lock );
        auto& c = k->clips[(size_t)s];
        clearClip( c );
        c.midi = true;
        c.events.swap( sorted );
        c.beats = beats;
        c.length = (juce::int64)std::llround( beats * (double)beatLen );
        c.state = ClipState::Stopped;
        c.version = ++stamps;
    }
    bump();
    return true;
}

// lock held from here on (audio thread or a public call) -------------------------------------------

void StudioEngine::startRecording( Track& k, Clip& c, juce::int64 at )
{
    clearClip( c );
    c.midi = k.type == TrackType::Midi;
    c.state = ClipState::Recording;
    c.recStart = c.anchor = at;
    if( recordBars.load() > 0 )
    {
        c.pending = Pending::Close;
        c.pendingAt = at + barLen * recordBars.load();
    }
    if( c.name.isEmpty() ) c.name = k.name + " " + juce::String( (int)( std::find_if( k.clips.begin(), k.clips.end(), [&c]( const Clip& x ) { return &x == &c; } ) - k.clips.begin() ) + 1 );
    // one clip per track: whatever played on this track stops now
    for( auto& o : k.clips )
        if( &o != &c && o.state == ClipState::Playing ) stopClip( o, false );
}

void StudioEngine::closeRecording( Track& k, Clip& c, juce::int64 at )
{
    juce::ignoreUnused( k );
    const auto len = at - c.recStart;
    if( len <= 0 ) { clearClip( c ); return; }
    const bool stopAfter = c.overdub;
    c.overdub = false;
    c.length = len;
    c.beats = (double)len / (double)beatLen;
    c.anchor = c.recStart;
    if( !c.midi )
    {
        if( !ensureBlocks( c, len ) )
        {
            c.length = (juce::int64)c.blocks.size() * BlockLen;
            c.beats = (double)c.length / (double)beatLen;
            if( c.length <= 0 ) { clearClip( c ); return; }
        }
        c.tail = latency.load() + SeamLen; // keep catching the input for its delay and the seam
        std::fill( seam.begin(), seam.end(), 0.f );
    }
    else
    {
        // notes still held: let go of them at the loop end
        const double end = juce::jmax( 0.0, c.beats - 1.0e-4 );
        for( int ch = 0; ch < 16; ++ch )
            for( int n = 0; n < 128; ++n )
                if( c.held[(size_t)ch][(size_t)n] && (int)c.events.size() < MaxEvents )
                {
                    MidiEvent e;
                    e.beat = end;
                    auto off = juce::MidiMessage::noteOff( ch + 1, n );
                    std::memcpy( e.data, off.getRawData(), 3 );
                    e.size = 3;
                    c.events.push_back( e );
                    c.held[(size_t)ch][(size_t)n] = false;
                }
        std::stable_sort( c.events.begin(), c.events.end(), []( const MidiEvent& a, const MidiEvent& b ) { return a.beat < b.beat; } );
        // events past the end (a late note-off) wrap round
        for( auto& e : c.events )
            if( e.beat >= c.beats ) e.beat = std::fmod( e.beat, c.beats );
        std::stable_sort( c.events.begin(), c.events.end(), []( const MidiEvent& a, const MidiEvent& b ) { return a.beat < b.beat; } );
    }
    c.state = stopAfter ? ClipState::Stopped : ClipState::Playing;
    c.version = ++stamps;
}

void StudioEngine::startPlaying( Track& k, int s, juce::int64 at )
{
    for( int i = 0; i < NumScenes; ++i )
    {
        auto& o = k.clips[(size_t)i];
        if( i != s && o.state == ClipState::Playing ) stopClip( o, false );
        if( i != s && o.state == ClipState::Recording ) closeRecording( k, o, at );
    }
    auto& c = k.clips[(size_t)s];
    if( c.midi && c.anySounding ) notesOff( c, k.midi, 0 );
    c.state = ClipState::Playing;
    c.anchor = at;
    c.fade = 0;
}

void StudioEngine::stopClip( Clip& c, bool )
{
    if( c.state != ClipState::Playing ) return;
    c.state = ClipState::Stopped;
    c.overdub = false;
    c.fade = c.midi ? 1 : FadeLen; // MIDI: send the note-offs at the next render
}

void StudioEngine::applyPending( Track& k, int s, juce::int64 at )
{
    auto& c = k.clips[(size_t)s];
    const auto p = c.pending;
    c.pending = Pending::None;
    switch( p )
    {
        case Pending::Record: startRecording( k, c, at ); break;
        case Pending::Close: closeRecording( k, c, at ); break;
        case Pending::Play: startPlaying( k, s, at ); break;
        case Pending::Stop: stopClip( c, false ); break;
        case Pending::None: break;
    }
    bump();
}

// ---- transport ------------------------------------------------------------------------------------

void StudioEngine::play()
{
    const juce::ScopedLock sl( lock );
    if( !running.load() ) startClock( false );
    bump();
}

void StudioEngine::stop()
{
    {
        const juce::ScopedLock sl( lock );
        // Stop while already stopped: silence every instrument (stuck notes, hanging pedals)
        if( !running.load() && !countingIn.load() )
            for( int t = 0; t < trackCount.load(); ++t ) tracks[(size_t)t]->panic = true;
        for( int t = 0; t < trackCount.load(); ++t )
        {
            auto& k = *tracks[(size_t)t];
            for( auto& c : k.clips )
            {
                if( c.pending == Pending::Record ) clearClip( c );
                c.pending = Pending::None;
                if( c.state == ClipState::Recording )
                {
                    // keep what was played, rounded to the beat it reached
                    auto end = pos;
                    if( quant.load() != (int)Quantize::None ) end = juce::jmax( c.recStart + beatLen, ( ( pos - c.recStart + beatLen - 1 ) / beatLen ) * beatLen + c.recStart );
                    c.overdub = true;
                    closeRecording( k, c, end );
                }
                else if( c.state == ClipState::Playing ) stopClip( c, true );
            }
        }
        running = false;
        countingIn = false;
        barNow = 0;
        beatNow = 0;
    }
    stopTake();
    bump();
}

// ---- take recorder --------------------------------------------------------------------------------

bool StudioEngine::startTake( const juce::File& file, bool stems )
{
    stopTake();
    file.getParentDirectory().createDirectory();
    auto makeWriter = [this]( const juce::File& f ) -> std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> {
        f.deleteFile();
        f.getParentDirectory().createDirectory();
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream>( f );
        if( !static_cast<juce::FileOutputStream*>( out.get() )->openedOk() ) return nullptr;
        auto opts = juce::AudioFormatWriterOptions{}.withSampleRate( sr ).withNumChannels( 2 ).withBitsPerSample( 32 )
                        .withSampleFormat( juce::AudioFormatWriterOptions::SampleFormat::floatingPoint );
        auto w = juce::WavAudioFormat().createWriterFor( out, opts );
        if( w == nullptr ) return nullptr;
        return std::make_unique<juce::AudioFormatWriter::ThreadedWriter>( w.release(), writerThread, 1 << 18 );
    };
    auto master = makeWriter( file );
    if( master == nullptr ) { say( "Couldn't create " + file.getFullPathName() ); return false; }
    std::vector<std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter>> stemWriters( (size_t)MaxTracks );
    if( stems )
        for( int t = 0; t < trackCount.load(); ++t )
        {
            const auto safe = juce::File::createLegalFileName( juce::String( t + 1 ).paddedLeft( '0', 2 ) + " " + trackName( t ) );
            stemWriters[(size_t)t] = makeWriter( file.getSiblingFile( file.getFileNameWithoutExtension() + " stems" ).getChildFile( safe + ".wav" ) );
        }
    {
        const juce::ScopedLock sl( lock );
        take = std::move( master );
        for( int t = 0; t < trackCount.load(); ++t ) tracks[(size_t)t]->stem = std::move( stemWriters[(size_t)t] );
        takeFile = file;
        takeSamples = 0;
        takeOn = true;
        if( !running.load() ) startClock( false );
    }
    bump();
    return true;
}

void StudioEngine::stopTake()
{
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> old;
    std::vector<std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter>> oldStems;
    {
        const juce::ScopedLock sl( lock );
        if( !takeOn.load() ) return;
        takeOn = false;
        old = std::move( take );
        for( int t = 0; t < trackCount.load(); ++t )
            if( tracks[(size_t)t]->stem != nullptr ) oldStems.push_back( std::move( tracks[(size_t)t]->stem ) );
    }
    old.reset();      // flushes and closes the files
    oldStems.clear();
    bump();
}

// ---- live MIDI ------------------------------------------------------------------------------------

void StudioEngine::addLiveMidi( const juce::MidiMessage& m )
{
    auto copy = m;
    copy.setTimeStamp( juce::Time::getMillisecondCounterHiRes() * 0.001 );
    collector.addMessageToQueue( copy );
}

// ---- audio pool -----------------------------------------------------------------------------------

int StudioEngine::allocBlock()
{
    if( freeList.empty() ) return -1;
    const int b = freeList.back();
    freeList.pop_back();
    return b;
}

void StudioEngine::freeBlocks( Clip& c )
{
    for( int b : c.blocks ) freeList.push_back( b );
    c.blocks.clear();
}

bool StudioEngine::ensureBlocks( Clip& c, juce::int64 samples )
{
    while( (juce::int64)c.blocks.size() * BlockLen < samples )
    {
        const int b = allocBlock();
        if( b < 0 ) return false;
        c.blocks.push_back( b );
    }
    return true;
}

// ---- audio thread ---------------------------------------------------------------------------------

void StudioEngine::recordMidi( Clip& c, const juce::MidiMessage& m, juce::int64 at, juce::int64 )
{
    if( !recordable( m ) || (int)c.events.size() >= MaxEvents ) return;
    double b = 0;
    if( c.state == ClipState::Recording )
    {
        b = (double)( at - c.recStart ) / (double)beatLen;
        if( b < 0 ) { if( b > -0.25 && m.isNoteOn() ) b = 0; else return; } // a hair early for the first beat
    }
    else b = (double)wrap( at - c.anchor, c.length ) / (double)beatLen;

    const int ch = juce::jlimit( 1, 16, m.getChannel() ) - 1;
    static constexpr double grids[] = { 0.0, 0.5, 0.25, 0.125 };
    const double g = grids[juce::jlimit( 0, 3, noteGrid.load() )];
    if( m.isNoteOn() )
    {
        const int n = m.getNoteNumber();
        if( g > 0 )
        {
            const double q = std::round( b / g ) * g;
            c.shift[(size_t)ch][(size_t)n] = (float)( q - b );
            b = q;
        }
        c.held[(size_t)ch][(size_t)n] = true;
    }
    else if( m.isNoteOff() )
    {
        const int n = m.getNoteNumber();
        if( !c.held[(size_t)ch][(size_t)n] ) return; // its note-on was before the recording
        c.held[(size_t)ch][(size_t)n] = false;
        b += c.shift[(size_t)ch][(size_t)n];
        c.shift[(size_t)ch][(size_t)n] = 0.f;
    }
    if( c.state != ClipState::Recording && c.beats > 0 ) b = std::fmod( b + c.beats, c.beats );
    b = juce::jmax( 0.0, b );

    MidiEvent e;
    e.beat = b;
    e.size = (juce::uint8)juce::jmin( 3, m.getRawDataSize() );
    std::memcpy( e.data, m.getRawData(), e.size );
    auto it = std::upper_bound( c.events.begin(), c.events.end(), b, []( double v, const MidiEvent& x ) { return v < x.beat; } );
    c.events.insert( it, e ); // capacity is reserved, so no allocation
    c.version = ++stamps;
}

void StudioEngine::notesOff( Clip& c, juce::MidiBuffer& out, int samplePos )
{
    for( int ch = 0; ch < 16; ++ch )
        for( int n = 0; n < 128; ++n )
            if( c.sounding[(size_t)ch][(size_t)n] )
            {
                out.addEvent( juce::MidiMessage::noteOff( ch + 1, n ), samplePos );
                c.sounding[(size_t)ch][(size_t)n] = false;
            }
    c.anySounding = false;
}

void StudioEngine::playMidi( Clip& c, juce::MidiBuffer& out, juce::int64 from, int n, int startSample )
{
    if( c.length <= 0 || c.events.empty() ) return;
    auto emit = [&]( juce::int64 a, juce::int64 b, int base ) {
        // events with sample times in [a, b) of the loop
        const double ba = (double)a / (double)beatLen;
        auto it = std::lower_bound( c.events.begin(), c.events.end(), ba, []( const MidiEvent& x, double v ) { return x.beat < v; } );
        for( ; it != c.events.end(); ++it )
        {
            auto t = (juce::int64)( it->beat * (double)beatLen );
            if( t < a ) t = a;
            if( t >= b ) break;
            juce::MidiMessage m( it->data, it->size );
            const int ch = juce::jlimit( 1, 16, m.getChannel() ) - 1;
            if( m.isNoteOn() )
            {
                if( c.sounding[(size_t)ch][(size_t)m.getNoteNumber()] ) out.addEvent( juce::MidiMessage::noteOff( ch + 1, m.getNoteNumber() ), base + (int)( t - a ) );
                c.sounding[(size_t)ch][(size_t)m.getNoteNumber()] = true;
                c.anySounding = true;
            }
            else if( m.isNoteOff() )
            {
                if( !c.sounding[(size_t)ch][(size_t)m.getNoteNumber()] ) continue;
                c.sounding[(size_t)ch][(size_t)m.getNoteNumber()] = false;
            }
            out.addEvent( m, base + (int)( t - a ) );
        }
    };
    const auto phase = wrap( from - c.anchor, c.length );
    const auto end = phase + n;
    if( end <= c.length ) emit( phase, end, startSample );
    else
    {
        emit( phase, c.length, startSample );
        emit( 0, juce::jmin( end - c.length, c.length ), startSample + (int)( c.length - phase ) );
    }
}

void StudioEngine::renderSegment( Track& k, int from, int to, const float* inL, const float* inR, const juce::MidiBuffer& liveIn )
{
    const int len = to - from;
    if( len <= 0 ) return;
    const auto lat = (juce::int64)latency.load();
    float* outL = k.buffer.getWritePointer( 0 );
    float* outR = k.buffer.getWritePointer( 1 );

    for( auto& c : k.clips )
    {
        if( c.state == ClipState::Empty ) continue;
        if( !c.midi )
        {
            // ---- record the input (and its delayed tail after closing) ----
            if( c.state == ClipState::Recording || c.tail > 0 )
            {
                for( int i = from; i < to; ++i )
                {
                    const auto off = pos + i - lat - c.recStart;
                    if( off < 0 ) continue;
                    const float l = inL != nullptr ? inL[i] : 0.f, r = inR != nullptr ? inR[i] : 0.f;
                    if( c.state == ClipState::Recording )
                    {
                        if( !ensureBlocks( c, off + 1 ) )
                        {
                            memFull = true;
                            closeRecording( k, c, juce::jmax( c.recStart + 1, pos + i ) );
                            break;
                        }
                    }
                    else if( off >= c.length )
                    {
                        const auto so = off - c.length;
                        if( so < SeamLen ) { seam[(size_t)so * 2] = l; seam[(size_t)so * 2 + 1] = r; }
                        continue;
                    }
                    const auto b = c.blocks[(size_t)( off / BlockLen )];
                    const auto o = (size_t)( off % BlockLen );
                    blockData( b, 0 )[o] = l;
                    blockData( b, 1 )[o] = r;
                }
                if( c.state != ClipState::Recording && c.tail > 0 )
                {
                    c.tail -= len;
                    if( c.tail <= 0 )
                    {
                        // crossfade what followed the loop's end into its start: no click at the seam
                        c.tail = 0;
                        const auto m = juce::jmin<juce::int64>( SeamLen, c.length );
                        for( juce::int64 s = 0; s < m; ++s )
                        {
                            const float w = (float)s / (float)m;
                            const auto b = c.blocks[(size_t)( s / BlockLen )];
                            const auto o = (size_t)( s % BlockLen );
                            blockData( b, 0 )[o] = blockData( b, 0 )[o] * w + seam[(size_t)s * 2] * ( 1.f - w );
                            blockData( b, 1 )[o] = blockData( b, 1 )[o] * w + seam[(size_t)s * 2 + 1] * ( 1.f - w );
                        }
                    }
                }
            }
            // ---- play ----
            if( ( c.state == ClipState::Playing || c.fade > 0 ) && c.length > 0 && !c.blocks.empty() )
            {
                const auto covered = juce::jmin<juce::int64>( c.length, (juce::int64)c.blocks.size() * BlockLen );
                const auto loop = juce::jmax<juce::int64>( 1, loopLength( c ) );
                const bool native = std::abs( loop - c.length ) <= 1;
                const auto* st = !native && c.stretched != nullptr && c.stretched->beatLen == beatLen
                                         && c.stretched->audio.getNumSamples() >= loop ? c.stretched.get() : nullptr;
                const double speed = (double)c.length / (double)loop; // until the stretched copy is ready
                for( int i = from; i < to; ++i )
                {
                    float g = 1.f;
                    if( c.state != ClipState::Playing )
                    {
                        if( c.fade <= 0 ) break;
                        g = (float)c.fade / (float)FadeLen;
                        --c.fade;
                    }
                    const auto off = wrap( pos + i - c.anchor, loop );
                    if( native )
                    {
                        if( off >= covered ) continue;
                        const auto b = c.blocks[(size_t)( off / BlockLen )];
                        const auto o = (size_t)( off % BlockLen );
                        outL[i] += blockData( b, 0 )[o] * g;
                        outR[i] += blockData( b, 1 )[o] * g;
                    }
                    else if( st != nullptr )
                    {
                        outL[i] += st->audio.getSample( 0, (int)off ) * g;
                        outR[i] += st->audio.getSample( 1, (int)off ) * g;
                    }
                    else
                    {
                        const double sp = (double)off * speed;
                        const auto i0 = (juce::int64)sp;
                        const float f = (float)( sp - (double)i0 );
                        for( int ch = 0; ch < 2; ++ch )
                        {
                            const float a = sourceSample( c, i0, ch ), b2 = sourceSample( c, i0 + 1 < c.length ? i0 + 1 : 0, ch );
                            ( ch == 0 ? outL : outR )[i] += ( a + ( b2 - a ) * f ) * g;
                        }
                    }
                }
            }
        }
        else
        {
            if( c.fade > 0 || c.flush ) { notesOff( c, k.midi, from ); c.fade = 0; c.flush = false; }
            if( c.state == ClipState::Playing ) playMidi( c, k.midi, pos + from, len, from );
            if( c.state == ClipState::Recording || ( c.state == ClipState::Playing && c.overdub ) )
                for( const auto meta : liveIn )
                    if( meta.samplePosition >= from && meta.samplePosition < to )
                        recordMidi( c, meta.getMessage(), pos + meta.samplePosition, 0 );
        }
    }
}

void StudioEngine::runHosted( Hosted& h, juce::AudioBuffer<float>& io, juce::MidiBuffer& midi, int n )
{
    auto& p = *h.proc;
    if( h.bypass ) return;
    const int ins = p.getTotalNumInputChannels(), outs = p.getTotalNumOutputChannels();
    const int chans = h.buffer.getNumChannels();
    for( int ch = 0; ch < chans; ++ch )
    {
        if( ch < 2 && ch < ins ) h.buffer.copyFrom( ch, 0, io, ch, 0, n );
        else h.buffer.clear( ch, 0, n );
    }
    if( ins == 1 )
    {
        h.buffer.copyFrom( 0, 0, io.getReadPointer( 0 ), n, 0.5f );
        h.buffer.addFrom( 0, 0, io.getReadPointer( 1 ), n, 0.5f );
    }
    juce::AudioBuffer<float> view( h.buffer.getArrayOfWritePointers(), chans, n );
    {
        const juce::ScopedTryLock pl( p.getCallbackLock() );
        if( !pl.isLocked() || p.isSuspended() ) return;
        p.processBlock( view, midi );
    }
    if( outs >= 2 ) { io.copyFrom( 0, 0, view, 0, 0, n ); io.copyFrom( 1, 0, view, 1, 0, n ); }
    else if( outs == 1 ) { io.copyFrom( 0, 0, view, 0, 0, n ); io.copyFrom( 1, 0, view, 0, 0, n ); }
}

// Clips waiting for you to play (clock stopped): the first note on an armed MIDI track, or the first
// sound on an armed audio track's input, starts the clock and every waiting recording right there.
void StudioEngine::startOnPlay( const float* const* inputs, int numInputs, int n )
{
    int trigger = -1;
    bool fromAudio = false;
    bool waiting = false;
    for( int t = 0; t < trackCount.load(); ++t )
    {
        auto& k = *tracks[(size_t)t];
        for( auto& c : k.clips )
        {
            if( c.pending != Pending::Record || c.pendingAt != WaitForPlay ) continue;
            waiting = true;
            int at = -1;
            if( k.type == TrackType::Midi )
            {
                for( const auto meta : live )
                    if( meta.getMessage().isNoteOn() ) { at = meta.samplePosition; break; }
            }
            else if( k.inputSel != NoInput && inputs != nullptr )
            {
                const int a = k.inputSel >= StereoBase ? k.inputSel - StereoBase : k.inputSel;
                for( int ch = a; ch <= ( k.inputSel >= StereoBase ? a + 1 : a ) && at < 0; ++ch )
                    if( ch < numInputs && inputs[ch] != nullptr )
                        for( int i = 0; i < n; ++i )
                            if( std::abs( inputs[ch][i] ) > SoundThreshold ) { at = i; break; }
            }
            if( at >= 0 && ( trigger < 0 || at < trigger ) ) { trigger = at; fromAudio = k.type == TrackType::Audio; }
        }
    }
    if( !waiting || trigger < 0 ) return;
    // bar 1 starts on that note; for sound, a hair before it (and the interface's delay) so no attack is lost
    running = true;
    countingIn = false;
    clickEnv = 0.f;
    pos = fromAudio ? (juce::int64)latency.load() + (juce::int64)( sr * 0.004 ) - trigger : -(juce::int64)trigger;
    for( int t = 0; t < trackCount.load(); ++t )
    {
        auto& k = *tracks[(size_t)t];
        for( auto& c : k.clips )
            if( c.pending == Pending::Record && c.pendingAt == WaitForPlay )
            {
                c.pending = Pending::None;
                startRecording( k, c, 0 );
            }
    }
    bump();
}

void StudioEngine::renderTrack( Track& k, int ti, int n, const float* const* inputs, int numInputs )
{
    k.buffer.clear( 0, 0, n );
    k.buffer.clear( 1, 0, n );
    k.midi.clear();

    // the track's input
    const float* inL = nullptr;
    const float* inR = nullptr;
    if( k.type == TrackType::Audio && k.inputSel != NoInput && inputs != nullptr )
    {
        if( k.inputSel >= StereoBase )
        {
            const int a = k.inputSel - StereoBase;
            if( a < numInputs ) inL = inputs[a];
            if( a + 1 < numInputs ) inR = inputs[a + 1];
            if( inR == nullptr ) inR = inL;
        }
        else if( k.inputSel < numInputs ) inL = inR = inputs[k.inputSel];
    }

    // live notes: armed MIDI tracks, or the picked track when none is armed
    bool anyMidiArmed = false;
    for( int t = 0; t < trackCount.load(); ++t ) anyMidiArmed |= tracks[(size_t)t]->armed && tracks[(size_t)t]->type == TrackType::Midi;
    const bool hearsLive = k.type == TrackType::Midi && ( k.armed || ( !anyMidiArmed && selected.load() == ti ) );
    static const juce::MidiBuffer none;
    const auto& liveIn = hearsLive ? live : none;

    if( running.load() )
    {
        int at = 0;
        for( ;; )
        {
            for( bool again = true; again; )
            {
                again = false;
                for( int s = 0; s < NumScenes; ++s )
                {
                    auto& c = k.clips[(size_t)s];
                    if( c.pending != Pending::None && c.pendingAt <= pos + at ) { applyPending( k, s, pos + at ); again = true; }
                }
            }
            int next = n;
            for( auto& c : k.clips )
                if( c.pending != Pending::None ) next = (int)juce::jmin<juce::int64>( next, c.pendingAt - pos );
            next = juce::jmax( next, at + 1 );
            renderSegment( k, at, juce::jmin( next, n ), inL, inR, liveIn );
            if( next >= n ) break;
            at = next;
        }
    }
    else renderSegment( k, 0, n, inL, inR, liveIn );

    for( const auto meta : live )
    {
        const auto m = meta.getMessage();
        const int ch = juce::jlimit( 1, 16, m.getChannel() ) - 1;
        if( hearsLive )
        {
            if( m.isNoteOn() ) k.liveHeld[(size_t)ch].set( (size_t)m.getNoteNumber() );
            else if( m.isNoteOff() ) k.liveHeld[(size_t)ch].reset( (size_t)m.getNoteNumber() );
            else if( m.isSustainPedalOn() ) k.liveSustain.set( (size_t)ch );
            else if( m.isSustainPedalOff() ) k.liveSustain.reset( (size_t)ch );
            k.midi.addEvent( m, meta.samplePosition );
        }
        else if( m.isNoteOff() && k.liveHeld[(size_t)ch].test( (size_t)m.getNoteNumber() ) )
        {
            k.liveHeld[(size_t)ch].reset( (size_t)m.getNoteNumber() ); // the note started here: it ends here
            k.midi.addEvent( m, meta.samplePosition );
        }
        else if( m.isSustainPedalOff() && k.liveSustain.test( (size_t)ch ) )
        {
            k.liveSustain.reset( (size_t)ch );
            k.midi.addEvent( m, meta.samplePosition );
        }
        else if( m.isAllNotesOff() || m.isAllSoundOff() ) k.midi.addEvent( m, meta.samplePosition );
    }
    if( k.panic )
    {
        k.panic = false;
        for( int ch = 1; ch <= 16; ++ch )
        {
            k.midi.addEvent( juce::MidiMessage::controllerEvent( ch, 64, 0 ), 0 );
            k.midi.addEvent( juce::MidiMessage::allNotesOff( ch ), 0 );
            k.midi.addEvent( juce::MidiMessage::allSoundOff( ch ), 0 );
            for( int n = 0; n < 128; ++n )
                if( k.liveHeld[(size_t)ch - 1].test( (size_t)n ) ) k.midi.addEvent( juce::MidiMessage::noteOff( ch, n ), 0 );
        }
        for( auto& h : k.liveHeld ) h.reset();
        k.liveSustain.reset();
    }

    // input monitoring
    const bool hearInput = k.type == TrackType::Audio && inL != nullptr
                           && ( k.mon == Monitor::In || ( k.mon == Monitor::Auto && k.armed ) );
    if( hearInput )
    {
        k.buffer.addFrom( 0, 0, inL, n );
        k.buffer.addFrom( 1, 0, inR, n );
    }

    if( k.instrument != nullptr ) runHosted( *k.instrument, k.buffer, k.midi, n );
    for( auto& h : k.inserts )
        if( h != nullptr ) { h->midi.clear(); runHosted( *h, k.buffer, h->midi, n ); }
}

void StudioEngine::addClick( float* l, float* r, int n )
{
    const bool on = click.load() || countingIn.load();
    for( int i = 0; i < n; ++i )
    {
        const auto p = pos + i;
        if( on && running.load() && p % beatLen == 0 )
        {
            const bool downbeat = wrap( p, barLen ) == 0;
            clickFreq = downbeat ? 1600.f : 1000.f;
            clickEnv = downbeat ? 0.55f : 0.35f;
            clickPhase = 0.f;
        }
        if( clickEnv > 1.0e-4f )
        {
            const float s = std::sin( clickPhase ) * clickEnv;
            clickPhase += juce::MathConstants<float>::twoPi * clickFreq / (float)sr;
            clickEnv *= 0.9985f;
            l[i] += s;
            r[i] += s;
        }
    }
}

void StudioEngine::process( const float* const* inputs, int numInputs, float* const* outputs, int numOutputs, int n )
{
    for( int ch = 0; ch < numOutputs; ++ch )
        if( outputs[ch] != nullptr ) juce::FloatVectorOperations::clear( outputs[ch], n );

    const juce::ScopedLock sl( lock );
    if( !prepared || n <= 0 ) return;
    if( n > maxBlock )
    {
        // never expected (the device told us its size); split to stay safe
        for( int done = 0; done < n; done += maxBlock )
        {
            const int m = juce::jmin( maxBlock, n - done );
            const float* in[64];
            float* out[64];
            for( int c = 0; c < juce::jmin( 64, numInputs ); ++c ) in[c] = inputs[c] != nullptr ? inputs[c] + done : nullptr;
            for( int c = 0; c < juce::jmin( 64, numOutputs ); ++c ) out[c] = outputs[c] != nullptr ? outputs[c] + done : nullptr;
            const juce::ScopedUnlock ul( lock );
            process( in, juce::jmin( 64, numInputs ), out, juce::jmin( 64, numOutputs ), m );
        }
        return;
    }

    // live MIDI for this block (your keyboards + the on-screen keyboard)
    live.clear();
    collector.removeNextBlockOfMessages( live, n );
    keyboardState.processNextMidiBuffer( live, 0, n, true );

    if( !running.load() ) startOnPlay( inputs, numInputs, n );
    blockPos = pos;
    if( running.load() )
    {
        const double b = (double)pos / (double)beatLen;
        beatPos = b;
        barNow = pos >= 0 ? (int)( pos / barLen ) + 1 : -1;
        beatNow = (int)( wrap( pos, barLen ) / beatLen ) + 1;
        if( countingIn.load() && pos >= 0 ) countingIn = false;
    }

    // tracks
    mix.clear( 0, 0, n );
    mix.clear( 1, 0, n );
    for( auto& r : returns ) r.buffer.clear( 0, n );
    cueMix.clear( 0, n );
    bool anyCued = false;
    bool anySolo = false;
    for( int t = 0; t < trackCount.load(); ++t ) anySolo |= tracks[(size_t)t]->soloed;
    for( int t = 0; t < trackCount.load(); ++t )
    {
        auto& k = *tracks[(size_t)t];
        renderTrack( k, t, n, inputs, numInputs );
        // channel strip: after the effects, before the fader
        k.strip.process( k.buffer.getWritePointer( 0 ), k.buffer.getWritePointer( 1 ), n, k.eq, k.comp );
        k.compDb = k.strip.comp.reductionDb();

        const bool silent = k.muted || ( anySolo && !k.soloed );
        const float g = silent ? 0.f : dbToGain( k.volumeDb );
        const float pl = juce::jmin( 1.f, 1.f - k.panPos ), pr = juce::jmin( 1.f, 1.f + k.panPos );
        k.gainL.setTargetValue( g * pl );
        k.gainR.setTargetValue( g * pr );
        k.gainL.applyGain( k.buffer.getWritePointer( 0 ), n );
        k.gainR.applyGain( k.buffer.getWritePointer( 1 ), n );

        const float pk = juce::jmax( k.buffer.getMagnitude( 0, 0, n ), k.buffer.getMagnitude( 1, 0, n ) );
        k.meter = juce::jmax( pk, k.meter.load() * 0.92f );
        mix.addFrom( 0, 0, k.buffer, 0, 0, n );
        mix.addFrom( 1, 0, k.buffer, 1, 0, n );
        if( k.cued ) { anyCued = true; cueMix.addFrom( 0, 0, k.buffer, 0, 0, n ); cueMix.addFrom( 1, 0, k.buffer, 1, 0, n ); }
        // sends (after the fader, so muting a track mutes its reverb too)
        for( int b = 0; b < NumReturns; ++b )
        {
            auto& sg = k.sendGain[(size_t)b];
            sg.setTargetValue( k.sends[(size_t)b] );
            if( !sg.isSmoothing() && sg.getTargetValue() <= 0.f ) continue;
            auto& rb = returns[(size_t)b].buffer;
            for( int i = 0; i < n; ++i )
            {
                const float g = sg.getNextValue();
                rb.getWritePointer( 0 )[i] += k.buffer.getSample( 0, i ) * g;
                rb.getWritePointer( 1 )[i] += k.buffer.getSample( 1, i ) * g;
            }
        }
        if( takeOn.load() && k.stem != nullptr ) k.stem->write( k.buffer.getArrayOfReadPointers(), n );
    }

    // send effects come back into the mix
    static juce::MidiBuffer busMidi;
    for( auto& r : returns )
    {
        bool any = false;
        for( auto& h : r.fx )
            if( h != nullptr ) { any = true; busMidi.clear(); runHosted( *h, r.buffer, busMidi, n ); }
        if( !any ) { r.meter = r.meter.load() * 0.92f; continue; } // nothing on the bus: dry sends go nowhere
        r.gain.setTargetValue( dbToGain( r.db ) );
        r.gain.applyGain( r.buffer, n );
        const float rp = juce::jmax( r.buffer.getMagnitude( 0, 0, n ), r.buffer.getMagnitude( 1, 0, n ) );
        r.meter = juce::jmax( rp, r.meter.load() * 0.92f );
        mix.addFrom( 0, 0, r.buffer, 0, 0, n );
        mix.addFrom( 1, 0, r.buffer, 1, 0, n );
    }

    // master
    static juce::MidiBuffer noMidi;
    for( auto& h : masterFx )
        if( h != nullptr ) { noMidi.clear(); runHosted( *h, mix, noMidi, n ); }
    glueComp.process( mix.getWritePointer( 0 ), mix.getWritePointer( 1 ), n, glueAmt.load() );
    glueDb = glueComp.reductionDb();
    masterGain.setTargetValue( dbToGain( masterDb ) );
    masterGain.applyGain( mix, n );
    if( limiterOn.load() ) limit( mix, n );
    else limitDb = 0.f;
    const float pk = juce::jmax( mix.getMagnitude( 0, 0, n ), mix.getMagnitude( 1, 0, n ) );
    masterMeter = juce::jmax( pk, masterMeter.load() * 0.92f );

    if( takeOn.load() && take != nullptr )
    {
        take->write( mix.getArrayOfReadPointers(), n );
        takeSamples += n;
    }

    // cue: the tracks you cue, or else what the room hears
    const int cb = cueBase.load();
    const bool cueOn = cb >= 2 && cb + 1 < numOutputs && outputs[cb] != nullptr && outputs[cb + 1] != nullptr;
    if( cueOn && !anyCued ) { cueMix.copyFrom( 0, 0, mix, 0, 0, n ); cueMix.copyFrom( 1, 0, mix, 1, 0, n ); }

    // the click is for you, not for the recording (with a cue output it can go only to your headphones)
    clickBuf.clear( 0, n );
    addClick( clickBuf.getWritePointer( 0 ), clickBuf.getWritePointer( 1 ), n );
    const auto ct = cueOn ? clickGoesTo() : ClickTo::Main;
    if( ct != ClickTo::Cue ) { mix.addFrom( 0, 0, clickBuf, 0, 0, n ); mix.addFrom( 1, 0, clickBuf, 1, 0, n ); }
    if( cueOn && ct != ClickTo::Main ) { cueMix.addFrom( 0, 0, clickBuf, 0, 0, n ); cueMix.addFrom( 1, 0, clickBuf, 1, 0, n ); }
    makeClock( n );

    if( numOutputs >= 2 && outputs[0] != nullptr && outputs[1] != nullptr )
    {
        juce::FloatVectorOperations::copy( outputs[0], mix.getReadPointer( 0 ), n );
        juce::FloatVectorOperations::copy( outputs[1], mix.getReadPointer( 1 ), n );
    }
    else if( numOutputs == 1 && outputs[0] != nullptr )
    {
        juce::FloatVectorOperations::copyWithMultiply( outputs[0], mix.getReadPointer( 0 ), 0.5f, n );
        juce::FloatVectorOperations::addWithMultiply( outputs[0], mix.getReadPointer( 1 ), 0.5f, n );
    }
    if( cueOn )
    {
        juce::FloatVectorOperations::copy( outputs[cb], cueMix.getReadPointer( 0 ), n );
        juce::FloatVectorOperations::copy( outputs[cb + 1], cueMix.getReadPointer( 1 ), n );
    }

    pos += n;
    clock += n;
    memUsed = numBlocks > 0 ? 1.f - (float)freeList.size() / (float)numBlocks : 0.f;
    if( memFull.exchange( false ) ) memFullSeen = true;
}

// A look-ahead peak limiter: each sample's gain is the smallest needed anywhere in the next 1 ms,
// smoothed over that 1 ms, so the gain is already down when a peak arrives (no clicks, no overs).
void StudioEngine::limit( juce::AudioBuffer<float>& b, int n )
{
    constexpr float ceiling = 0.966f; // -0.3 dBFS
    const float release = 1.f - std::exp( -1.f / (float)( sr * 0.08 ) ); // 80 ms back up
    float* l = b.getWritePointer( 0 );
    float* r = b.getWritePointer( 1 );
    float lowest = 1.f;
    limSum = 0.f;
    for( float v : limSmooth ) limSum += v; // no drift
    for( int i = 0; i < n; ++i )
    {
        const float pk = juce::jmax( std::abs( l[i] ), std::abs( r[i] ) );
        const float want = pk > ceiling ? ceiling / pk : 1.f;
        limTarget[(size_t)limTargetPos] = want;
        if( ++limTargetPos >= (int)limTarget.size() ) limTargetPos = 0;
        float m = 1.f;
        for( float v : limTarget ) m = juce::jmin( m, v ); // the lowest gain wanted in the next 1 ms
        limRelease = m < limRelease ? m : limRelease + ( m - limRelease ) * release;
        limSum += limRelease - limSmooth[(size_t)limPos];
        limSmooth[(size_t)limPos] = limRelease;
        const float g = juce::jmin( 1.f, limSum / (float)limLen );
        lowest = juce::jmin( lowest, g );

        // out comes the sample from 1 ms ago, turned down
        const size_t d = (size_t)limPos * 2;
        const float outL = limDelay[d] * g, outR = limDelay[d + 1] * g;
        limDelay[d] = l[i];
        limDelay[d + 1] = r[i];
        l[i] = juce::jlimit( -ceiling, ceiling, outL );
        r[i] = juce::jlimit( -ceiling, ceiling, outR );
        if( ++limPos >= limLen ) limPos = 0;
    }
    limitDb = lowest < 0.999f ? juce::Decibels::gainToDecibels( lowest ) : 0.f;
}

juce::Optional<juce::AudioPlayHead::PositionInfo> StudioEngine::getPosition() const
{
    PositionInfo info;
    const auto bl = (double)juce::jmax<juce::int64>( 1, beatLen );
    const auto p = juce::jmax<juce::int64>( 0, blockPos );
    info.setBpm( bpm.load() );
    info.setTimeSignature( juce::AudioPlayHead::TimeSignature{ 4, 4 } );
    info.setTimeInSamples( p );
    info.setTimeInSeconds( (double)p / sr );
    info.setPpqPosition( (double)p / bl );
    info.setPpqPositionOfLastBarStart( (double)( ( p / juce::jmax<juce::int64>( 1, barLen ) ) * barLen ) / bl );
    info.setBarCount( p / juce::jmax<juce::int64>( 1, barLen ) );
    info.setIsPlaying( running.load() && blockPos >= 0 );
    info.setIsRecording( takeOn.load() );
    return info;
}
} // namespace obzstudio
