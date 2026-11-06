// Checks the OB SPL3000 engine without a screen or host: pads sound and stop, trim / tune / reverse,
// choke groups, the sequencer (step grid, live recording with quantize, swing, undo / redo, double,
// sequence switching on the loop), note repeat, erase, resampling the beat onto a pad, recording the
// input with "wait for sound", and the sample hand-over.
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "SamplerEngine.h"
#include "Kits.h"

#include <cstdio>

using namespace obzspl;

static int failures = 0;
static void check( bool ok, const char* what )
{
    std::printf( "%-58s %s\n", what, ok ? "ok" : "FAIL" );
    if( !ok ) ++failures;
}

constexpr double SR = 48000.0;
constexpr int Block = 256;

struct Runner
{
    explicit Runner( SamplerEngine& eng ) : e( eng ) {}
    SamplerEngine& e;
    juce::AudioBuffer<float> buf{ 2, Block };
    juce::AudioBuffer<float> in{ 2, Block };
    std::vector<SamplerEngine::LiveEvent> live;
    float peak = 0;
    bool finite = true;
    std::vector<float> outL;

    void blocks( int count, const juce::AudioBuffer<float>* input = nullptr )
    {
        for( int b = 0; b < count; ++b )
        {
            e.render( buf, Block, input, live.data(), (int)live.size() );
            live.clear();
            const float m = buf.getMagnitude( 0, Block );
            finite &= std::isfinite( m );
            peak = std::max( peak, m );
            for( int i = 0; i < Block; ++i ) outL.push_back( buf.getSample( 0, i ) );
            e.collectGarbage();
        }
    }
    void seconds( double s, const juce::AudioBuffer<float>* input = nullptr ) { blocks( (int)( s * SR / Block ) + 1, input ); }
    void reset() { peak = 0; outL.clear(); }
    float tailPeak( int lastSamples ) const
    {
        float p = 0;
        for( size_t i = outL.size() > (size_t)lastSamples ? outL.size() - (size_t)lastSamples : 0; i < outL.size(); ++i ) p = std::max( p, std::abs( outL[i] ) );
        return p;
    }
    // sample indexes where a new hit starts (the level jumps up)
    std::vector<int> onsets( float thr = 0.05f ) const
    {
        std::vector<int> r;
        constexpr int W = 32;
        float prev = 0;
        std::vector<float> hist( 48, 0.f ); // the last ~1500 samples (longer than a low kick's cycle)
        size_t hi = 0;
        int last = -100000;
        for( size_t k = 0; k + W <= outL.size(); k += W )
        {
            float w = 0;
            for( size_t i = k; i < k + W; ++i ) w = std::max( w, std::abs( outL[i] ) );
            prev = 0; // loudest window before the last few (a hit takes a few windows to rise)
            for( size_t j = 4; j < hist.size(); ++j ) prev = std::max( prev, hist[( hi + hist.size() - j ) % hist.size()] );
            hist[hi++ % hist.size()] = w;
            if( w > thr && w > prev * 1.8f + 0.01f && (int)k - last > 2400 )
            {
                int at = (int)k;
                for( size_t i = k >= (size_t)( 4 * W ) ? k - 4 * W : 0; i < k + W; ++i ) if( std::abs( outL[i] ) > 0.004f && std::abs( outL[i] ) > prev * 1.05f + 0.004f ) { at = (int)i; break; }
                r.push_back( at );
                last = (int)k;
            }
        }
        return r;
    }
};

int main()
{
    // ---- starter kit ----
    {
        bool allOk = true;
        for( auto& k : kit::sounds() )
        {
            auto s = kit::make( k.id, SR );
            allOk &= s != nullptr && s->frames() > 1000 && s->audio.getMagnitude( 0, 0, s->frames() ) > 0.5f;
        }
        check( allOk, "starter kit: 16 sounds built" );
    }
    // ---- the built-in kits ----
    {
        bool allOk = true, finite = true, names = true;
        for( int k = 0; k < kits::count(); ++k )
            for( auto& p : kits::padsOf( k ) )
            {
                auto s = kits::make( p.id, SR );
                allOk &= s != nullptr && s->frames() > 1000 && s->builtin == p.id;
                if( s == nullptr ) { std::printf( "   missing %s\n", p.id ); continue; }
                names &= s->name == p.name;
                for( int c = 0; c < s->audio.getNumChannels(); ++c )
                    for( int i = 0; i < s->frames(); ++i ) finite &= std::isfinite( s->audio.getSample( c, i ) );
                const float pk = s->audio.getMagnitude( 0, s->frames() );
                allOk &= pk > 0.5f && pk < 0.95f;
            }
        check( kits::count() == 5 && allOk, "kits: 5 kits x 16 sounds, all built, peak about -1 dB" );
        check( finite && names, "...every sample finite, every name right" );
        check( kits::make( "no-such-sound" ) == nullptr, "...an unknown id builds nothing" );
        bool beatsOk = true;
        for( int k = 0; k < kits::count(); ++k )
        {
            const auto v = kits::beat( k, 16 );
            beatsOk &= v.bars == 2 && v.events.size() > 12;
            for( auto& ev : v.events ) beatsOk &= ev.pad >= 16 && ev.pad < 32 && ev.tick >= 0 && ev.tick < v.bars * TicksPerBar;
            for( size_t i = 1; i < v.events.size(); ++i ) beatsOk &= v.events[i - 1].tick <= v.events[i].tick;
        }
        check( beatsOk, "...each kit has a two-bar beat on its own bank" );
    }

    SamplerEngine e;
    e.prepare( SR, Block );
    e.setCharacter( Character::Clean );
    e.setClick( false );
    kit::load( e, SR );
    Runner r( e );
    r.blocks( 2 );

    // ---- a pad sounds and stops ----
    e.hit( 0, 120 ); e.release( 0 );
    r.reset();
    r.seconds( 1.5 );
    check( r.finite && r.peak > 0.3f && r.peak < 1.5f, "pad 1 (kick) sounds" );
    check( r.tailPeak( 4800 ) < 0.001f, "...and goes quiet" );

    // ---- velocity ----
    {
        r.reset(); e.hit( 2, 127 ); e.release( 2 ); r.seconds( 0.3 ); const float loud = r.peak;
        r.reset(); e.hit( 2, 30 ); e.release( 2 ); r.seconds( 0.3 ); const float soft = r.peak;
        check( soft < loud * 0.7f, "softer hits are quieter" );
    }

    // ---- empty pad is silent ----
    r.seconds( 1.0 );
    r.reset(); e.hit( 40, 127 ); e.release( 40 ); r.seconds( 0.2 );
    check( r.peak == 0.f, "empty pad is silent" );

    // ---- trim: end at 10% makes it much shorter ----
    {
        r.reset(); e.hit( 12, 127 ); e.release( 12 ); r.seconds( 2.5 );
        int lastLoud = 0; for( size_t i = 0; i < r.outL.size(); ++i ) if( std::abs( r.outL[i] ) > 0.01f ) lastLoud = (int)i;
        e.setPadParam( 12, End, 0.1f );
        r.reset(); e.hit( 12, 127 ); e.release( 12 ); r.seconds( 2.5 );
        int lastLoud2 = 0; for( size_t i = 0; i < r.outL.size(); ++i ) if( std::abs( r.outL[i] ) > 0.01f ) lastLoud2 = (int)i;
        check( lastLoud2 < lastLoud / 3, "trimming the end shortens the sound" );
        e.setPadParam( 12, End, 1.f );
    }

    // ---- tune up an octave: half as long ----
    {
        e.setPadParam( 12, Tune, 12.f );
        r.reset(); e.hit( 12, 127 ); e.release( 12 ); r.seconds( 2.5 );
        int lastLoud = 0; for( size_t i = 0; i < r.outL.size(); ++i ) if( std::abs( r.outL[i] ) > 0.01f ) lastLoud = (int)i;
        e.setPadParam( 12, Tune, 0.f );
        check( lastLoud < (int)( 2.2 * SR * 0.55 ), "tune +12 plays twice as fast" );
    }

    // ---- reverse starts quiet and ends loud ----
    {
        e.setPadParam( 0, Reverse, 1.f );
        r.reset(); e.hit( 0, 127 ); e.release( 0 ); r.seconds( 1.0 );
        e.setPadParam( 0, Reverse, 0.f );
        float early = 0, late = 0;
        for( int i = 0; i < 4800; ++i ) early = std::max( early, std::abs( r.outL[(size_t)i] ) );
        const int len = (int)( 0.9 * SR );
        for( int i = len - 4800; i < len - 200; ++i ) late = std::max( late, std::abs( r.outL[(size_t)i] ) );
        check( early < late, "reverse plays backwards" );
    }

    // ---- choke: closed hat cuts the open hat ----
    {
        r.reset(); e.hit( 5, 127 ); e.release( 5 ); r.seconds( 0.05 ); e.hit( 4, 1 ); e.release( 4 ); r.seconds( 0.4 );
        check( r.tailPeak( 9600 ) < 0.002f, "closed hat chokes the open hat" );
    }

    // ---- sequencer: steps ----
    e.setTempo( 120.0 ); // one beat = 0.5 s, one 16th = 6000 samples
    e.setSwing( 50.f );
    for( int s = 0; s < 4; ++s ) e.toggleStep( 0, s * TicksPerBeat ); // kick on every beat
    r.blocks( 1 );
    SequenceView v;
    e.getView( v );
    check( v.events.size() == 4 && v.bars == 2, "step grid adds hits" );
    e.toggleStep( 0, 3 * TicksPerBeat );
    r.blocks( 1 );
    e.getView( v );
    check( v.events.size() == 3, "tapping a step again removes it" );
    e.undo(); r.blocks( 1 ); e.getView( v );
    check( v.events.size() == 4, "undo brings it back" );
    e.redo(); r.blocks( 1 ); e.getView( v );
    check( v.events.size() == 3, "redo takes it away again" );
    e.undo(); r.blocks( 1 );

    e.play();
    r.reset();
    r.seconds( 2.05 );
    {
        auto on = r.onsets( 0.1f );
        bool timing = on.size() >= 4;
        for( size_t i = 0; i < on.size() && i < 4; ++i ) timing &= std::abs( on[i] - (int)( i * 24000 ) ) < 64;
        check( timing, "sequence plays the kicks on the beat (sample-accurate)" );
    }

    // ---- loops round ----
    r.reset(); r.seconds( 2.0 ); // bar 2 is empty
    r.reset(); r.seconds( 0.6 );
    check( !r.onsets( 0.1f ).empty(), "loops back to the start after 2 bars" );
    e.stop(); r.seconds( 1.0 );

    // ---- swing moves the off-beat 16ths ----
    {
        e.clearSequence();
        e.toggleStep( 2, PPQ / 4 ); // second 16th
        e.setSwing( 66.f );
        e.play();
        r.reset(); r.seconds( 0.4 );
        auto on = r.onsets( 0.1f );
        const int expected = (int)( ( PPQ / 4 + ( 0.66 * 2 * PPQ / 4 - PPQ / 4 ) ) * 500.0 / 1000.0 * SR / PPQ * 1.0 );
        check( !on.empty() && std::abs( on[0] - expected ) < 80, "swing 66% delays the off-beat 16th" );
        e.stop(); e.setSwing( 50.f ); r.seconds( 0.5 );
    }

    // ---- live recording with quantize ----
    {
        e.clearSequence();
        r.blocks( 1 );
        e.setQuantize( Grid::Sixteenth );
        e.toggleRecord(); // starts playing (no count-in)
        r.blocks( 1 );
        check( e.isRunning() && e.isRecording(), "Rec starts the sequence recording" );
        // hit the snare 300 samples late for beat 2 (offset 24000 from the start)
        const int target = 24000;
        int done = 256;
        while( done + Block <= target + 300 ) { r.blocks( 1 ); done += Block; }
        r.live.push_back( { target + 300 - done, 2, 110, 0, true } );
        r.blocks( 1 );
        r.live.push_back( { 0, 2, 0, 0, false } );
        r.blocks( 1 );
        e.getView( v );
        check( v.events.size() == 1 && v.events[0].tick == TicksPerBeat && v.events[0].pad == 2, "a late hit is quantized onto the beat" );
        // play on through the loop: it plays once more, at the right place
        r.reset();
        r.seconds( 4.1 - (double)( done + 2 * Block ) / SR );
        e.toggleRecord();
        auto on = r.onsets( 0.1f );
        check( on.size() == 1, "the recorded hit plays back once per loop (not doubled)" );
        e.stop(); r.seconds( 0.5 );
    }

    // ---- double and sequence switching ----
    {
        e.doubleSequence(); r.blocks( 1 ); e.getView( v );
        check( v.bars == 4 && v.events.size() == 2, "double copies the content" );
        e.selectSequence( 1 ); r.blocks( 1 ); e.getView( v );
        check( e.currentSequence() == 1 && v.events.empty(), "sequence 2 is empty" );
        e.setBars( 1 );
        e.toggleStep( 6, 0 );
        e.play();
        r.blocks( 4 );
        e.selectSequence( 0 );
        r.blocks( 4 );
        check( e.currentSequence() == 1 && e.pendingSequence() == 0, "switching while playing waits for the loop" );
        r.seconds( 2.1 );
        check( e.currentSequence() == 0, "...and switches at the end of the loop" );
        e.stop(); r.seconds( 0.3 );
    }

    // ---- note repeat ----
    {
        e.selectSequence( 2 ); e.setBars( 1 ); r.blocks( 1 );
        e.setNoteRepeat( true );
        e.setQuantize( Grid::Eighth ); // 8ths at 120 = every 0.25 s
        e.play();
        r.blocks( 1 );
        e.hit( 4, 100 );
        r.reset(); r.seconds( 1.0 );
        e.release( 4 );
        r.seconds( 0.6 );
        auto on = r.onsets( 0.05f );
        check( on.size() >= 4 && on.size() <= 5, "note repeat hits the held pad on every 8th" );
        // recording note repeat
        e.toggleRecord(); r.blocks( 1 );
        e.hit( 4, 100 ); r.seconds( 2.0 ); e.release( 4 ); r.blocks( 2 );
        e.toggleRecord();
        e.getView( v );
        check( v.events.size() == 8, "note repeat records a hit on every 8th of the bar" );
        e.setNoteRepeat( false );
        // erase while playing: hold the pad
        e.setErase( true );
        e.hit( 4, 100 ); r.seconds( 2.1 ); e.release( 4 ); r.blocks( 2 );
        e.setErase( false );
        e.getView( v );
        check( v.events.empty(), "erase + holding the pad removes its hits" );
        e.undo(); r.blocks( 1 ); e.getView( v );
        check( v.events.size() == 8, "undo brings the erased hits back" );
        e.stop(); r.seconds( 0.5 );
        e.setQuantize( Grid::Sixteenth );
    }

    // ---- 16 levels (tune) ----
    {
        e.setSixteenLevels( SixteenLevels::Tune, 12 );
        r.reset(); e.hit( 15, 127 ); e.release( 15 ); r.seconds( 0.3 ); // pad 16 = +7 semitones of pad 13
        e.release( 15 );
        e.setSixteenLevels( SixteenLevels::Off, 0 );
        check( r.peak > 0.2f, "16 levels plays the source pad from every pad" );
        r.seconds( 2.5 );
    }

    // ---- resample the beat onto a pad ----
    {
        e.selectSequence( 0 ); r.blocks( 1 );
        e.setBars( 1 ); r.blocks( 1 );
        e.resample( 30 );
        r.blocks( 1 );
        check( e.recState() == RecState::Recording && e.isRunning(), "resample starts the beat and records it" );
        r.seconds( 2.1 );
        check( e.recState() == RecState::Done, "...stops after exactly the sequence" );
        const int pad = e.collectRecording();
        auto s = e.sampleOn( 30 );
        check( pad == 30 && s != nullptr && std::abs( s->frames() - 96000 ) <= 1 && s->audio.getMagnitude( 0, s->frames() ) > 0.1f,
               "...and lands on the pad, one bar long" );
        e.stop(); r.seconds( 2.0 );
        r.reset(); e.hit( 30, 127 ); e.release( 30 ); r.seconds( 0.5 );
        check( r.peak > 0.1f, "the resampled loop plays from its pad" );
        e.allSoundOff(); r.seconds( 0.1 );
    }

    // ---- record the input, waiting for sound ----
    {
        e.recordInput( 31, true );
        juce::AudioBuffer<float> silent( 2, Block ); silent.clear();
        r.blocks( 10, &silent );
        check( e.recState() == RecState::Armed, "input record waits for sound" );
        juce::AudioBuffer<float> tone( 2, Block );
        double ph = 0;
        for( int b = 0; b < 40; ++b )
        {
            for( int i = 0; i < Block; ++i ) { const float x = 0.5f * (float)std::sin( ph ); ph += 0.05; tone.setSample( 0, i, x ); tone.setSample( 1, i, x ); }
            r.blocks( 1, &tone );
        }
        check( e.recState() == RecState::Recording, "...and starts when it hears it" );
        e.stopRecording(); r.blocks( 1 );
        e.collectRecording();
        auto s = e.sampleOn( 31 );
        check( s != nullptr && s->frames() > 9000 && s->frames() < 11000, "the recording lands on its pad" );
    }

    // ---- hand-over: a new sample replaces the old one while it plays ----
    {
        e.hit( 0, 127 ); e.release( 0 ); r.blocks( 4 );
        auto s = std::make_shared<Sample>();
        s->audio.setSize( 2, 4800 );
        for( int i = 0; i < 4800; ++i ) { s->audio.setSample( 0, i, 0.3f * (float)std::sin( i * 0.1 ) ); s->audio.setSample( 1, i, 0.f ); }
        s->rate = SR;
        e.assignSample( 0, s );
        r.blocks( 4 );
        e.collectGarbage();
        r.reset(); e.hit( 0, 127 ); e.release( 0 ); r.seconds( 0.2 );
        check( r.peak > 0.15f && r.peak < 0.5f, "a handed-over sample plays (old one let go)" );
    }

    // ---- chop ----
    {
        auto s = std::make_shared<Sample>();
        s->audio.setSize( 1, 48000 );
        s->audio.clear();
        for( int k = 0; k < 4; ++k ) for( int i = 0; i < 2000; ++i ) s->audio.setSample( 0, k * 12000 + i, ( k + 1 ) * 0.2f * (float)std::sin( i * 0.07 ) );
        s->rate = SR;
        e.assignSample( 48, s );
        e.chop( 48, 4 );
        r.blocks( 2 );
        bool ok = true;
        for( int k = 0; k < 4; ++k )
        {
            r.reset(); e.hit( 48 + k, 127 ); r.seconds( 0.3 );
            ok &= std::abs( r.peak - ( k + 1 ) * 0.2f * 0.8f ) < 0.08f;
        }
        check( ok, "chop puts each slice on its own pad" );
    }

    // ---- save / load sequences ----
    {
        auto all = e.getSequences();
        SamplerEngine other;
        other.prepare( SR, Block );
        other.setSequences( all );
        auto again = other.getSequences();
        bool same = again.size() == all.size();
        for( size_t i = 0; same && i < all.size(); ++i ) same &= again[i].events.size() == all[i].events.size() && again[i].bars == all[i].bars;
        check( same, "sequences save and load" );
    }

    check( r.finite, "no NaN / inf anywhere" );
    std::printf( failures == 0 ? "\nall good\n" : "\n%d FAILED\n", failures );
    return failures == 0 ? 0 : 1;
}
