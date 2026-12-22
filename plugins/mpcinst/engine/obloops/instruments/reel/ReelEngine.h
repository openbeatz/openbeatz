// OpenBeatz Reel: the sound engine of a tape-replay keyboard. Plain C++17, no JUCE, no samples.
//
// How it works, like the old machines:
//  - Every key has its own strip of tape. Pressing the key presses the tape onto a turning
//    capstan and the head plays what is recorded: a player bowing, blowing or singing that note.
//  - The strip lasts about eight seconds (Length). Hold the key longer and the note simply ends.
//  - Let go and a spring pulls the strip back. Press again before it is all the way back and the
//    note starts from where the tape is, without its attack (fast repeats sound like the real thing).
//  - One capstan turns every strip, so the wow and flutter move all notes together; each strip's
//    pinch roller adds a little of its own. Speed changes pitch and length together.
//  - The tape adds hiss (only while a strip is moving), soft saturation, a warm low bump and
//    lost highs; Age makes all of that more, with little dropouts on worn strips.
//
// The "recordings" are made here: wave tables per key (ReelTapes.h), several players per tape
// with their own tuning, vibrato and timing, bow/breath noise, and each instrument's body
// resonances on its own bus.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "obloops/instruments/reel/ReelParams.h"
#include "obloops/instruments/reel/ReelTapes.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace openbeat::reel
{

namespace detail
{
    template <typename T> inline T clampv( T x, T lo, T hi ) { return x < lo ? lo : ( x > hi ? hi : x ); }
    inline double smooth01( double x ) { x = clampv( x, 0.0, 1.0 ); return x * x * ( 3.0 - 2.0 * x ); }
    inline float fastTanh( float x )
    {
        x = clampv( x, -3.f, 3.f );
        const float x2 = x * x;
        return x * ( 27.f + x2 ) / ( 27.f + 9.f * x2 );
    }

    struct Rng
    {
        uint32_t s = 0x12345678u;
        float next() // -1 .. 1
        {
            s ^= s << 13; s ^= s >> 17; s ^= s << 5;
            return (float)( (int32_t)s ) * ( 1.0f / 2147483648.0f );
        }
        double uni() { return 0.5 + 0.5 * next(); }
    };

    struct Biquad
    {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        float z1 = 0, z2 = 0;
        float tick( float x )
        {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
        void clear() { z1 = z2 = 0; }
        void copyCoefs( const Biquad& o ) { b0 = o.b0; b1 = o.b1; b2 = o.b2; a1 = o.a1; a2 = o.a2; }
        void set( double nb0, double nb1, double nb2, double a0, double na1, double na2 )
        {
            b0 = (float)( nb0 / a0 ); b1 = (float)( nb1 / a0 ); b2 = (float)( nb2 / a0 );
            a1 = (float)( na1 / a0 ); a2 = (float)( na2 / a0 );
        }
        void peak( double sr, double hz, double db, double q )
        {
            hz = std::min( hz, sr * 0.45 );
            const double A = std::pow( 10.0, db / 40.0 ), w = 2 * kPi * hz / sr, al = std::sin( w ) / ( 2 * q ), c = std::cos( w );
            set( 1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A );
        }
        void highShelf( double sr, double hz, double db )
        {
            hz = std::min( hz, sr * 0.45 );
            const double A = std::pow( 10.0, db / 40.0 ), w = 2 * kPi * hz / sr, c = std::cos( w ), s = std::sin( w );
            const double al = s / 2 * std::sqrt( 2.0 ), sA = 2 * std::sqrt( A ) * al;
            set( A * ( ( A + 1 ) + ( A - 1 ) * c + sA ), -2 * A * ( ( A - 1 ) + ( A + 1 ) * c ), A * ( ( A + 1 ) + ( A - 1 ) * c - sA ),
                 ( A + 1 ) - ( A - 1 ) * c + sA, 2 * ( ( A - 1 ) - ( A + 1 ) * c ), ( A + 1 ) - ( A - 1 ) * c - sA );
        }
        void lowpass( double sr, double hz, double q )
        {
            hz = std::min( hz, sr * 0.45 );
            const double w = 2 * kPi * hz / sr, al = std::sin( w ) / ( 2 * q ), c = std::cos( w );
            set( ( 1 - c ) / 2, 1 - c, ( 1 - c ) / 2, 1 + al, -2 * c, 1 - al );
        }
    };

    // State-variable filter (Simper), for the per-note brightness and the flute's breath.
    struct Svf
    {
        float ic1 = 0, ic2 = 0;
        // returns low pass; band pass in bp
        float tick( float x, float g, float k, float& bp )
        {
            const float a1 = 1.f / ( 1.f + g * ( g + k ) ), a2 = g * a1, a3 = g * a2;
            const float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.f * v1 - ic1;
            ic2 = 2.f * v2 - ic2;
            bp = v1;
            return v2;
        }
        void clear() { ic1 = ic2 = 0; }
    };

    // A small, warm room (a few combs and all-passes), mono in, stereo out.
    class Room
    {
    public:
        void prepare( double sr )
        {
            static const int combs[4] = { 1116, 1188, 1277, 1356 }, aps[2] = { 556, 441 };
            const double sc = sr / 44100.0 * 0.8;
            for( int c = 0; c < 2; ++c )
            {
                for( int i = 0; i < 4; ++i ) comb[c][i].init( (int)( ( combs[i] + c * 23 ) * sc ) );
                for( int i = 0; i < 2; ++i ) ap[c][i].init( (int)( ( aps[i] + c * 23 ) * sc ) );
            }
        }
        void clear()
        {
            for( auto& ch : comb ) for( auto& d : ch ) d.clear();
            for( auto& ch : ap ) for( auto& d : ch ) d.clear();
        }
        void tick( float in, float fb, float& outL, float& outR )
        {
            float o[2];
            for( int c = 0; c < 2; ++c )
            {
                float s = 0;
                for( auto& d : comb[c] )
                {
                    const float y = d.buf[(size_t)d.pos];
                    d.lp += 0.4f * ( y - d.lp );
                    d.buf[(size_t)d.pos] = in + d.lp * fb;
                    if( ++d.pos >= (int)d.buf.size() ) d.pos = 0;
                    s += y;
                }
                for( auto& d : ap[c] )
                {
                    const float y = d.buf[(size_t)d.pos];
                    d.buf[(size_t)d.pos] = s + y * 0.5f;
                    if( ++d.pos >= (int)d.buf.size() ) d.pos = 0;
                    s = y - s * 0.5f;
                }
                o[c] = s * 0.25f;
            }
            outL = o[0];
            outR = o[1];
        }

    private:
        struct Delay
        {
            std::vector<float> buf;
            int pos = 0;
            float lp = 0;
            void init( int n ) { buf.assign( (size_t)std::max( 1, n ), 0.f ); pos = 0; lp = 0; }
            void clear() { std::fill( buf.begin(), buf.end(), 0.f ); lp = 0; }
        };
        Delay comb[2][4], ap[2][2];
    };
} // namespace detail

class Engine
{
public:
    static constexpr int kMaxVoices = 24;           // notes at once (fading notes don't count)
    static constexpr int kSlots     = kMaxVoices + 8;
    static constexpr int kChunk     = 16;           // control rate: every 16 samples

    Engine()
    {
        values = defaultValues();
        TableBank::get(); // build the tables now, not on the first note
    }

    void prepare( double sampleRate )
    {
        sr = sampleRate;
        room.prepare( sr );
        for( int t = 0; t < NumTapes; ++t )
        {
            const auto& b = body( t );
            for( int k = 0; k < 5; ++k ) bodyProto[t][k].peak( sr, b.peak[k].hz, b.peak[k].db, b.peak[k].q );
            bodyProto[t][5].highShelf( sr, b.shelfHz, b.shelfDb );
            for( int c = 0; c < 2; ++c )
                for( int k = 0; k < 6; ++k ) bodyF[t][c][k].copyCoefs( bodyProto[t][k] );
        }
        for( int c = 0; c < 2; ++c ) bump[c].peak( sr, 95.0, 2.5, 0.9 );
        toneA = (float)( 1.0 - std::exp( -2 * detail::kPi * 900.0 / sr ) );
        reset();
    }

    void reset()
    {
        for( auto& v : voices ) v.active = false;
        for( auto& t : bodyF ) for( auto& c : t ) for( auto& f : c ) f.clear();
        for( auto& f : tapeLp ) f.clear();
        for( auto& f : bump ) f.clear();
        toneLp[0] = toneLp[1] = 0;
        room.clear();
        for( int k = 0; k < 128; ++k ) { relPos[k] = 0; relAt[k] = 0; }
        sustainPedal = false;
        lastLpHz = -1;
    }

    void  setParam( int p, float v ) { if( p >= 0 && p < NumParams ) values[(size_t)p] = v; }
    float getParam( int p ) const { return values[(size_t)p]; }
    void  setValues( const Values& v ) { values = v; }
    // Fewer notes at once on small machines (the MPC): 4 .. kMaxVoices.
    void  setMaxVoices( int n ) { maxVoices = detail::clampv( n, 4, kMaxVoices ); }

    void noteOn( int note, int velocity )
    {
        if( velocity <= 0 ) { noteOff( note ); return; }
        note = detail::clampv( note, 0, 127 );

        // The same key is the same strip: a note still fading on it lets go now, and the new one
        // starts from wherever the strip has rewound to.
        double start = 0;
        for( auto& v : voices )
            if( v.active && v.key == note )
            {
                if( !v.released ) releaseVoice( v );
                v.ending = true;
                v.endTau = 0.012;
            }
        if( relAt[note] > 0 )
        {
            const double since = ( clock - relAt[note] ) / sr;
            start = std::max( 0.0, relPos[note] - kRewindSpeed * since );
        }

        // Too many notes: the oldest lets go quickly (released ones first).
        int live = 0;
        for( auto& v : voices ) live += v.active && !v.ending;
        if( live >= maxVoices )
        {
            Voice* oldest = nullptr;
            for( auto& v : voices )
                if( v.active && !v.ending && ( !oldest || ( v.released && !oldest->released ) || ( v.released == oldest->released && v.age < oldest->age ) ) )
                    oldest = &v;
            if( oldest ) { oldest->ending = true; oldest->endTau = 0.008; if( !oldest->released ) releaseVoice( *oldest ); }
        }

        Voice* slot = nullptr;
        for( auto& v : voices ) if( !v.active ) { slot = &v; break; }
        if( !slot ) // all busy: the quietest goes
            for( auto& v : voices ) if( !slot || v.amp < slot->amp ) slot = &v;
        startVoice( *slot, note, velocity / 127.0, start );
    }

    void noteOff( int note )
    {
        for( auto& v : voices )
            if( v.active && v.key == note && !v.released && !v.sustained )
            {
                if( sustainPedal ) v.sustained = true;
                else releaseVoice( v );
            }
    }

    void setSustain( bool down )
    {
        sustainPedal = down;
        if( !down )
            for( auto& v : voices )
                if( v.active && v.sustained ) { v.sustained = false; releaseVoice( v ); }
    }

    void allNotesOff()
    {
        sustainPedal = false;
        for( auto& v : voices )
            if( v.active ) { v.sustained = false; if( !v.released ) releaseVoice( v ); }
    }

    void setPitchBend( int value14 ) { bend = detail::clampv( ( value14 - 8192 ) / 8192.0, -1.0, 1.0 ); }
    void setModWheel( int v ) { wheel = detail::clampv( v / 127.0, 0.0, 1.0 ); }
    void setAftertouch( int v ) { touch = detail::clampv( v / 127.0, 0.0, 1.0 ); }
    void setTempo( double, double, bool ) {} // nothing here follows the tempo

    bool isSounding() const
    {
        for( auto& v : voices ) if( v.active ) return true;
        return false;
    }
    int activeVoices() const
    {
        int n = 0;
        for( auto& v : voices ) n += v.active;
        return n;
    }

    void render( float* L, float* R, int n )
    {
        int pos = 0;
        while( pos < n )
        {
            const int len = std::min( kChunk, n - pos );
            renderChunk( L + pos, R ? R + pos : nullptr, len );
            pos += len;
        }
    }

private:
    static constexpr int    kMaxPlayers = 8;
    static constexpr double kRewindSpeed = 10.0; // the spring pulls a strip back 10x faster than it plays

    struct Player
    {
        double phase = 0, inc = 0;
        float  g = 0, dg = 0;          // level, ramped per sample
        float  panL = 0.7f, panR = 0.7f;
        double detune = 0, gain = 1, offset = 0, ratio = 1, decay = 0;
        double vibRate = 5, vibDepth = 0, vibPhase = 0;
        double drift = 0, driftTarget = 0, driftTimer = 0;
        double shim = 0; // small fast level wobble: bow pressure, breath
    };

    struct Layer
    {
        int    tape = -1;
        int    np   = 0;
        Player p[kMaxPlayers];
        const float* table = nullptr;
        float  g = 0, dg = 0;          // layer level, ramped
        float  nz = 0, dnz = 0;        // noise level, ramped
        float  nLp = 0;                // noise filter state
        detail::Svf breath, lpL, lpR;
        float  lpG = 1, lpK = 1.4f, bG = 0.1f, bK = 0.5f;
        bool   useLp = false;
        double keyGain = 1, keyDetune = 0, swellA = 0, swellT = 8, swellPh = 0, trend = 0, vibOnset = 0.3;
    };

    struct Voice
    {
        bool   active = false, released = false, sustained = false, ending = false;
        int    key = 60;
        double vel = 1, age = 0;
        double tapeT = 0, realT = 0, relT = 0;
        double relGain = 1, endGain = 1, endTau = 0.03, amp = 0;
        double ownWow = 0, ownWowTarget = 0, ownWowTimer = 0;
        double drop = 1, dropTarget = 1, dropTimer = 0;
        float  hissG = 0, dHiss = 0, hissLp[2] = { 0, 0 };
        // mechanics: the key's clunk on the way down, a click on the way up
        double thumpPh = 0;
        float  thumpEnv = 0, clickEnv = 0, clickLp = 0, mechLevel = 0;
        detail::Rng rng;
        Layer  layer[2];
    };

    Values values{};
    double sr = 48000;
    Voice  voices[kSlots];
    int    maxVoices = kMaxVoices;
    double clock = 0, ageCounter = 0;
    double relPos[128]{}, relAt[128]{};
    bool   sustainPedal = false;
    double bend = 0, wheel = 0, touch = 0;

    // the capstan
    double wowPh = 0, wowRnd = 0, wowRndTarget = 0, wowRndTimer = 0, flPh1 = 0, flPh2 = 0, flRnd = 0;
    double capstan = 0; // tape speed error now (fraction)
    detail::Rng globalRng;

    // buses and output
    float busL[NumTapes][kChunk]{}, busR[NumTapes][kChunk]{};
    bool  busUsed[NumTapes]{}, busTail[NumTapes]{};
    float hissL[kChunk]{}, hissR[kChunk]{}, mechL[kChunk]{}, mechR[kChunk]{};
    detail::Biquad bodyProto[NumTapes][6], bodyF[NumTapes][2][6];
    detail::Biquad tapeLp[2], bump[2];
    float  toneA = 0.1f, toneLp[2]{ 0, 0 };
    double lastLpHz = -1;
    detail::Room room;
    float  smTone = 0.5f, smVol = 0.7f, smRoom = 0.25f;

    int    v_i( int p ) const { return (int)std::lround( values[(size_t)p] ); }
    double v_f( int p ) const { return values[(size_t)p]; }
    double mod() const { return detail::clampv( wheel + touch, 0.0, 1.0 ); }

    void releaseVoice( Voice& v )
    {
        v.released = true;
        v.relT     = 0;
        relPos[v.key] = v.tapeT;
        relAt[v.key]  = clock + 1; // +1 so 0 still means "never played"
        v.clickEnv = std::max( v.clickEnv, 0.45f );
    }

    void startLayer( Voice& v, Layer& l, int tape, double startT )
    {
        l     = Layer{};
        l.tape = tape;
        if( tape < 0 ) return;
        const auto&    rc = recipe( tape );
        const uint32_t t = (uint32_t)tape, k = (uint32_t)v.key;
        using detail::hash01; using detail::hashPM;
        l.table     = TableBank::get().table( tape, v.key );
        l.keyGain   = std::pow( 10.0, 1.2 * hashPM( t, k, 2 ) / 20.0 ); // each strip a little louder or softer
        l.keyDetune = 3.0 * hashPM( t, k, 1 );                           // ... and a little out of tune
        l.swellA    = rc.swell * ( 0.4 + 0.6 * hash01( t, k, 3 ) );
        l.swellT    = 5.0 + 7.0 * hash01( t, k, 4 );
        l.swellPh   = hash01( t, k, 5 );
        l.trend     = rc.swell * 1.2 * hashPM( t, k, 6 );                // some notes were played growing, some fading
        l.vibOnset  = rc.vibOnset * ( 0.7 + 0.6 * hash01( t, k, 7 ) );
        l.np        = tape == TVibes ? 3 : std::min( rc.players, kMaxPlayers );
        const double f0 = detail::keyHz( v.key );
        for( int i = 0; i < l.np; ++i )
        {
            auto& p = l.p[i];
            const uint32_t s = 10 + (uint32_t)i * 7;
            p.phase    = hash01( t, k, s ) * kTableSize;
            p.detune   = l.np > 1 ? rc.spreadCents * hashPM( t, k, s + 1 ) : 0.0;
            p.offset   = rc.attackJitter * hash01( t, k, s + 2 );
            p.vibRate  = rc.vibRate * ( 1.0 + 0.09 * hashPM( t, k, s + 3 ) );
            p.vibDepth = rc.vibDepth * ( 0.65 + 0.7 * hash01( t, k, s + 4 ) );
            p.vibPhase = hash01( t, k, s + 5 ) + v.rng.uni() * 0.1;
            p.gain     = ( 0.85 + 0.3 * hash01( t, k, s + 6 ) ) / std::sqrt( (double)l.np );
            const double pan = l.np > 1 ? rc.panSpread * ( 2.0 * i / ( l.np - 1 ) - 1.0 ) : 0.0;
            p.panL = (float)std::cos( ( pan + 1.0 ) * detail::kPi * 0.25 );
            p.panR = (float)std::sin( ( pan + 1.0 ) * detail::kPi * 0.25 );
            p.drift = rc.driftCents * hashPM( t, k, s + 8 );
            p.driftTarget = p.drift;
            if( tape == TVibes )
            {
                // a tuned bar: the note, two octaves up, and a high ring, each dying away faster
                static const double ratio[3] = { 1.0, 3.98, 9.95 }, amp[3] = { 1.0, 0.22, 0.07 };
                const double tau = std::min( 7.0, 3.4 * std::sqrt( 261.6 / f0 ) );
                p.ratio = ratio[i];
                p.gain  = f0 * ratio[i] < 11000 ? amp[i] : 0.0;
                p.decay = i == 0 ? tau : i == 1 ? tau / 4.5 : tau / 18.0;
                p.detune = 0;
                p.offset = 0;
                p.panL = p.panR = 0.7071f;
                p.phase = 0;
            }
        }
        (void)startT;
    }

    void startVoice( Voice& v, int note, double vel, double startT )
    {
        v = Voice{};
        v.active = true;
        v.key    = note;
        v.vel    = vel;
        v.age    = ++ageCounter;
        v.tapeT  = startT;
        v.rng.s  = 0x9E3779B9u * (uint32_t)( ageCounter + 1 ) ^ 0xA5A5A5A5u;
        v.ownWow = v.ownWowTarget = 0;
        v.mechLevel = (float)( v_f( Mechanics ) * v_f( Mechanics ) );
        v.thumpEnv  = 1.f;
        v.clickEnv  = 1.f;
        const int a = v_i( TapeA ), b = v_i( TapeB );
        startLayer( v, v.layer[0], detail::clampv( a, 0, NumTapes - 1 ), startT );
        startLayer( v, v.layer[1], ( b >= 0 && b < NumTapes ) ? b : -1, startT );
    }

    // ---- control rate -------------------------------------------------------------------------

    void controlGlobal( double dt )
    {
        // the capstan: one slow wow, a faster flutter, a little randomness, more with age
        const double age  = v_f( Age );
        const double wowW = v_i( WheelMode ) == WheelWow ? 1.0 + 5.0 * mod() : 1.0;
        wowPh += 0.55 * dt;
        wowPh -= std::floor( wowPh );
        wowRndTimer -= dt;
        if( wowRndTimer <= 0 ) { wowRndTarget = globalRng.next(); wowRndTimer = 0.6 + 1.2 * globalRng.uni(); }
        wowRnd += ( wowRndTarget - wowRnd ) * std::min( 1.0, dt / 0.7 );
        flPh1 += 6.8 * dt; flPh1 -= std::floor( flPh1 );
        flPh2 += 11.3 * dt; flPh2 -= std::floor( flPh2 );
        flRnd += ( globalRng.next() - flRnd ) * std::min( 1.0, dt * 2 * detail::kPi * 20.0 );
        const double wowAmt = 0.008 * std::pow( v_f( Wow ), 1.3 ) * wowW;
        const double flAmt  = 0.0025 * std::pow( v_f( Flutter ), 1.3 ) * ( 1.0 + 0.6 * age );
        capstan = wowAmt * ( 0.65 * std::sin( 2 * detail::kPi * wowPh ) + ( 0.35 + 0.4 * age ) * wowRnd )
                  + flAmt * ( 0.55 * std::sin( 2 * detail::kPi * flPh1 ) + 0.25 * std::sin( 2 * detail::kPi * flPh2 + 1.0 ) + 0.5 * flRnd );

        // output tone and the tape's lost highs
        double tone = v_f( Tone );
        if( v_i( WheelMode ) == WheelTone ) tone = std::min( 1.0, tone + 0.6 * mod() );
        smTone += (float)( ( tone - smTone ) * std::min( 1.0, dt / 0.03 ) );
        smVol  += (float)( ( v_f( Volume ) - smVol ) * std::min( 1.0, dt / 0.03 ) );
        smRoom += (float)( ( v_f( Room ) - smRoom ) * std::min( 1.0, dt / 0.05 ) );
        const double lpHz = 15500.0 * std::pow( 0.38, age ) * ( 0.55 + 0.9 * smTone );
        if( std::fabs( lpHz - lastLpHz ) > 1.0 )
        {
            lastLpHz = lpHz;
            for( auto& f : tapeLp ) f.lowpass( sr, lpHz, 0.6 );
        }
    }

    void controlVoice( Voice& v, double dt )
    {
        using detail::clampv;
        const double age      = v_f( Age );
        const double len      = lengthSec( (float)v_f( Length ) );
        const bool   forever  = endless( (float)v_f( Length ) );
        const double speedR   = std::exp2( speedSemis( (float)v_f( Speed ) ) / 12.0 );
        const double bendR    = std::exp2( bend * kBendRanges[clampv( v_i( BendRange ), 0, kNumBendRanges - 1 )] / 12.0 );

        // each strip's own pinch roller
        v.ownWowTimer -= dt;
        if( v.ownWowTimer <= 0 ) { v.ownWowTarget = v.rng.next(); v.ownWowTimer = 0.4 + 0.8 * v.rng.uni(); }
        v.ownWow += ( v.ownWowTarget - v.ownWow ) * std::min( 1.0, dt / 0.35 );
        const double own = ( 0.0005 + 0.0025 * age ) * v.ownWow;

        // the head swoops up to speed as the roller grabs the tape; the tape sags a touch as it lets go
        const double swoop = -18.0 * std::exp( -v.realT / 0.035 );
        const double sag   = v.released ? -25.0 * ( 1.0 - v.relGain ) : 0.0;
        const double rate  = speedR * bendR * ( 1.0 + capstan + own ) * std::exp2( ( swoop + sag ) / 1200.0 );

        v.realT += dt;
        v.tapeT += rate * dt;
        if( v.released ) v.relT += dt;

        if( !forever && !v.ending && v.tapeT >= len ) { v.ending = true; v.endTau = 0.025; } // the strip has run out
        if( v.released ) v.relGain *= std::exp( -dt * 6.9 / releaseSec( (float)v_f( Release ) ) );
        if( v.ending ) v.endGain *= std::exp( -dt / v.endTau );

        // worn strips: now and then the level and highs dip for a moment
        v.dropTimer -= dt;
        if( v.dropTimer <= 0 )
        {
            const double chance = age * age * 0.6; // per second
            if( v.dropTarget < 1.0 ) { v.dropTarget = 1.0; v.dropTimer = 0.5 + v.rng.uni(); }
            else if( v.rng.uni() < chance * 0.25 ) { v.dropTarget = 0.35 + 0.4 * v.rng.uni(); v.dropTimer = 0.03 + 0.09 * v.rng.uni(); }
            else v.dropTimer = 0.25;
        }
        v.drop += ( v.dropTarget - v.drop ) * std::min( 1.0, dt / 0.012 );

        const double head  = std::min( 1.0, v.realT / 0.006 );
        const double atkS  = attackSec( (float)v_f( Attack ) );
        const double userA = atkS > 0 ? detail::smooth01( v.realT / atkS ) : 1.0;
        const double velA  = v_f( Velocity );
        const double velG  = 1.0 - velA * ( 1.0 - v.vel ) * 0.85;
        const double tapeG = head * v.relGain * v.endGain;
        const double amp   = tapeG * userA * velG * v.drop;
        v.amp = amp;

        // hiss comes off a strip only while it moves
        const float hissT = (float)( tapeG * ( 0.0006 + 0.009 * age * age + 0.0012 * age ) );
        v.dHiss = ( hissT - v.hissG ) / kChunk;

        if( ( v.released || v.ending ) && tapeG < 1e-4 )
        {
            if( !v.released ) { relPos[v.key] = v.tapeT; relAt[v.key] = clock + 1; }
            v.active = false;
            return;
        }

        // mechanics
        v.thumpEnv *= (float)std::exp( -dt / 0.03 );
        v.clickEnv *= (float)std::exp( -dt / 0.004 );

        // the blend between the two tapes
        double blend = v_f( Blend );
        if( v_i( WheelMode ) == WheelBlend ) blend = std::min( 1.0, blend + mod() );
        const bool   hasB = v.layer[1].tape >= 0;
        const double gA = hasB ? std::cos( blend * detail::kPi * 0.5 ) : 1.0;
        const double gB = hasB ? std::sin( blend * detail::kPi * 0.5 ) : 0.0;
        const double extraVib = v_i( WheelMode ) == WheelVibrato ? 28.0 * mod() : 0.0;

        for( int li = 0; li < 2; ++li )
        {
            auto& l = v.layer[li];
            if( l.tape < 0 ) continue;
            const auto&  rc = recipe( l.tape );
            const double t  = v.tapeT;
            const double f0 = detail::keyHz( v.key );
            const double perf = clampv( 1.0 + l.swellA * std::sin( 2 * detail::kPi * ( t / l.swellT + l.swellPh ) ) + l.trend * std::min( t, 8.0 ) / 8.0, 0.4, 1.6 );
            const double layerT = amp * ( li ? gB : gA ) * perf * rc.gain * l.keyGain;
            l.dg = (float)( ( layerT - l.g ) / kChunk );

            for( int i = 0; i < l.np; ++i )
            {
                auto& p = l.p[i];
                double env;
                if( l.tape == TVibes )
                    env = std::exp( -t / p.decay ) * ( 1.0 - ( rc.vibAM + 0.5 * extraVib / 28.0 ) * ( 0.5 + 0.5 * std::sin( 2 * detail::kPi * 5.2 * v.realT ) ) );
                else
                {
                    env = detail::smooth01( ( t - p.offset ) / rc.attack );
                    // a player who starts late on a fresh strip: the strip skipped ahead still has them
                }
                p.vibPhase += p.vibRate * rate * dt;
                p.vibPhase -= std::floor( p.vibPhase );
                const double vibS  = std::sin( 2 * detail::kPi * p.vibPhase );
                const double depth = p.vibDepth * detail::smooth01( ( t - l.vibOnset ) / 0.7 ) + extraVib;
                if( l.tape != TVibes ) env *= 1.0 + rc.vibAM * vibS * ( p.vibDepth > 0 ? std::min( 1.0, depth / p.vibDepth ) : 0.0 );

                if( l.tape != TVibes )
                {
                    // nobody bows or breathes perfectly evenly
                    p.shim += ( v.rng.next() - p.shim ) * std::min( 1.0, dt * 2 * detail::kPi * 7.0 );
                    env *= 1.0 + 0.1 * p.shim;
                }
                p.driftTimer -= dt;
                if( p.driftTimer <= 0 ) { p.driftTarget = rc.driftCents * v.rng.next(); p.driftTimer = 0.5 + v.rng.uni(); }
                p.drift += ( p.driftTarget - p.drift ) * std::min( 1.0, dt / 0.6 );

                const double cents = l.keyDetune + p.detune + p.drift + depth * vibS;
                const double hz    = f0 * p.ratio * rate * std::exp2( cents / 1200.0 );
                p.inc = hz / sr * kTableSize;
                const double target = p.gain * env;
                p.dg = (float)( ( target - p.g ) / kChunk );
            }

            // noise: bow hair, breath, mallet
            const double nzT = layerT * ( rc.noise * detail::smooth01( t / std::max( 0.01, rc.attack ) ) + rc.noiseAttack * std::exp( -t / ( l.tape == TVibes ? 0.004 : 0.06 ) ) );
            l.dnz = (float)( ( nzT - l.nz ) / kChunk );
            if( rc.noiseKind == 1 )
            {
                const double bhz = std::min( f0 * rate, sr * 0.4 );
                l.bG = (float)std::tan( detail::kPi * bhz / sr );
                l.bK = (float)( 1.0 / ( 1.5 + 5.0 * ( 1.0 - std::exp( -t / 0.05 ) ) ) ); // chiff: wide, then narrow
            }

            // brightness: bow and lip "bite" opening up, then settling; softer playing is darker
            l.useLp = rc.brightStart > 0;
            if( l.useLp )
            {
                double mult = t < rc.brightTime ? rc.brightStart + ( rc.brightPeak - rc.brightStart ) * detail::smooth01( t / rc.brightTime )
                                                : rc.brightSustain + ( rc.brightPeak - rc.brightSustain ) * std::exp( -( t - rc.brightTime ) / 0.25 );
                mult *= 1.0 - velA * ( 1.0 - v.vel ) * 0.5;
                mult *= 0.6 + 0.4 * v.drop;
                const double hz = std::min( f0 * rate * mult, sr * 0.42 );
                l.lpG = (float)std::tan( detail::kPi * hz / sr );
                l.lpK = 1.3f;
            }
        }
    }

    // ---- audio rate -------------------------------------------------------------------------

    void renderVoice( Voice& v, int n )
    {
        for( int li = 0; li < 2; ++li )
        {
            auto& l = v.layer[li];
            if( l.tape < 0 ) continue;
            if( l.g < 1e-6f && l.dg <= 0.f ) { for( int i = 0; i < l.np; ++i ) { l.p[i].g += l.p[i].dg * n; } continue; }
            busUsed[l.tape] = true;
            float* bl = busL[l.tape];
            float* br = busR[l.tape];
            const float* tab = l.table;
            const int    noiseKind = recipe( l.tape ).noiseKind;
            for( int s = 0; s < n; ++s )
            {
                float sl = 0, sr_ = 0;
                for( int i = 0; i < l.np; ++i )
                {
                    auto& p = l.p[i];
                    p.phase += p.inc;
                    if( p.phase >= kTableSize ) p.phase -= kTableSize * std::floor( p.phase / kTableSize );
                    const int   idx = (int)p.phase;
                    const float fr  = (float)( p.phase - idx );
                    const float x   = ( tab[idx] + fr * ( tab[idx + 1] - tab[idx] ) ) * p.g;
                    p.g += p.dg;
                    sl += x * p.panL;
                    sr_ += x * p.panR;
                }
                // noise
                const float w = v.rng.next();
                float nzs;
                if( noiseKind == 1 ) { float bp; l.breath.tick( w, l.bG, l.bK, bp ); nzs = bp * 2.0f; }
                else { l.nLp += 0.25f * ( w - l.nLp ); nzs = w - l.nLp; } // hiss above ~2 kHz
                nzs *= l.nz;
                l.nz += l.dnz;
                sl += nzs * 0.7071f;
                sr_ += nzs * 0.7071f;
                if( l.useLp )
                {
                    float bp;
                    sl  = l.lpL.tick( sl, l.lpG, l.lpK, bp );
                    sr_ = l.lpR.tick( sr_, l.lpG, l.lpK, bp );
                }
                bl[s] += sl * l.g;
                br[s] += sr_ * l.g;
                l.g += l.dg;
            }
        }
        // tape hiss off this strip, and the key mechanics
        for( int s = 0; s < n; ++s )
        {
            const float a = v.rng.next(), b = v.rng.next();
            hissL[s] += a * v.hissG;
            hissR[s] += b * v.hissG;
            v.hissG += v.dHiss;
            if( v.mechLevel > 0 && ( v.thumpEnv > 1e-4f || v.clickEnv > 1e-4f ) )
            {
                v.thumpPh += 72.0 / sr;
                if( v.thumpPh >= 1 ) v.thumpPh -= 1;
                v.clickLp += 0.35f * ( v.rng.next() - v.clickLp );
                const float m = ( (float)std::sin( 2 * detail::kPi * v.thumpPh ) * v.thumpEnv * 0.6f + v.clickLp * v.clickEnv * 0.9f ) * v.mechLevel * 0.10f;
                mechL[s] += m;
                mechR[s] += m;
            }
        }
    }

    void renderChunk( float* L, float* R, int n )
    {
        const double dt = n / sr;
        controlGlobal( dt );
        for( int t = 0; t < NumTapes; ++t )
        {
            busTail[t] = busUsed[t];
            busUsed[t] = false;
            std::fill( busL[t], busL[t] + n, 0.f );
            std::fill( busR[t], busR[t] + n, 0.f );
        }
        std::fill( hissL, hissL + n, 0.f ); std::fill( hissR, hissR + n, 0.f );
        std::fill( mechL, mechL + n, 0.f ); std::fill( mechR, mechR + n, 0.f );

        for( auto& v : voices )
            if( v.active )
            {
                controlVoice( v, dt );
                if( v.active ) renderVoice( v, n );
            }

        const float toneHi = (float)std::pow( 10.0, ( smTone - 0.5 ) * 14.0 / 20.0 );
        const float toneLo = (float)std::pow( 10.0, -( smTone - 0.5 ) * 6.0 / 20.0 );
        const float roomAmt = smRoom;
        const float fb     = 0.70f + 0.2f * roomAmt;
        const float vol    = 2.2f * smVol * smVol;
        for( int s = 0; s < n; ++s )
        {
            float x[2] = { hissL[s] + 1e-15f, hissR[s] - 1e-15f }; // the tiny offset keeps the filters out of slow denormal numbers
            for( int t = 0; t < NumTapes; ++t )
            {
                if( !busUsed[t] && !busTail[t] ) continue;
                float a = busL[t][s], b = busR[t][s];
                for( int k = 0; k < 6; ++k ) { a = bodyF[t][0][k].tick( a ); b = bodyF[t][1][k].tick( b ); }
                x[0] += a;
                x[1] += b;
            }
            float y[2];
            for( int c = 0; c < 2; ++c )
            {
                toneLp[c] += toneA * ( x[c] - toneLp[c] );
                float z = toneLp[c] * toneLo + ( x[c] - toneLp[c] ) * toneHi;
                z = bump[c].tick( z );
                z = tapeLp[c].tick( z );
                y[c] = detail::fastTanh( z * 1.5f ) / 1.5f; // the tape's soft ceiling
            }
            float rl = 0, rr = 0;
            room.tick( ( y[0] + y[1] ) * 0.5f * 0.35f + 1e-20f, fb, rl, rr );
            const float dry = 1.f - 0.25f * roomAmt, wet = 0.9f * roomAmt;
            const float outL = ( y[0] * dry + rl * wet + mechL[s] ) * vol;
            const float outR = ( y[1] * dry + rr * wet + mechR[s] ) * vol;
            if( R ) { L[s] = outL; R[s] = outR; }
            else L[s] = 0.5f * ( outL + outR );
        }
        clock += n;
    }
};

} // namespace openbeat::reel
