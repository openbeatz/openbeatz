// OpenBeatz channel strip: a simple EQ and compressor for every track, and a "glue" compressor for
// the master. SPDX-License-Identifier: AGPL-3.0-or-later
//
// Made to be quick to use: few knobs, each one already sounds good, and turning a knob up never
// makes the track jump in level (the compressors make up the level they take away).
//
//   obz::ChannelEQ   Low Cut (off / 20 .. 500 Hz, 12 dB per octave), Low (shelf at 100 Hz),
//                    Mid (bell, 200 Hz .. 5 kHz, broad), High (shelf at 8 kHz); each +-12 dB.
//                    All flat = untouched (bit for bit) and costs nothing.
//   obz::Compressor  one knob, Comp 0..1. A little: gentle levelling (2:1, slow, soft knee). More:
//                    the threshold comes down and the ratio goes up (to about 6:1), with the attack
//                    left slow enough that hits keep their snap. Output level stays about the same.
//   obz::Glue        one knob, Glue 0..1, for the whole mix: the classic console bus compressor
//                    move. 2:1 rising to 4:1, 10 ms attack, a release that follows the music, and
//                    a side-chain that ignores the deep lows so the kick doesn't pump the mix.
//
// Plain C++17, no JUCE, nothing allocated while playing. Stereo, linked (both sides turned down the
// same, so the stereo picture doesn't move). Every call is for one thread (the audio thread); set
// the knobs from anywhere with the atomics in your own code and pass the values in each block.
#pragma once

#include <algorithm>
#include <cmath>

namespace obz
{
namespace channel
{
    constexpr double pi = 3.14159265358979323846;
    inline float dbToGain( float db ) { return std::pow( 10.f, db * 0.05f ); }
    inline float gainToDb( float g ) { return 20.f * std::log10( std::max( g, 1.0e-9f ) ); }

    // One biquad section (RBJ cookbook), transposed direct form II, stereo.
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        double z1[2]{}, z2[2]{};

        void reset() { z1[0] = z1[1] = z2[0] = z2[1] = 0; }
        inline float run( float x, int ch )
        {
            const double y = b0 * x + z1[ch];
            z1[ch] = b1 * x - a1 * y + z2[ch];
            z2[ch] = b2 * x - a2 * y;
            return (float)y;
        }
        void set( double nb0, double nb1, double nb2, double na0, double na1, double na2 )
        {
            b0 = nb0 / na0; b1 = nb1 / na0; b2 = nb2 / na0; a1 = na1 / na0; a2 = na2 / na0;
        }
        void highPass( double sr, double f, double q )
        {
            const double w = 2 * pi * f / sr, c = std::cos( w ), al = std::sin( w ) / ( 2 * q );
            set( ( 1 + c ) / 2, -( 1 + c ), ( 1 + c ) / 2, 1 + al, -2 * c, 1 - al );
        }
        void bell( double sr, double f, double q, double db )
        {
            const double A = std::pow( 10.0, db / 40 ), w = 2 * pi * f / sr, c = std::cos( w ), al = std::sin( w ) / ( 2 * q );
            set( 1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A );
        }
        void shelf( double sr, double f, double db, bool high ) // slope 1 (smooth, musical)
        {
            const double A = std::pow( 10.0, db / 40 ), w = 2 * pi * f / sr, c = std::cos( w ), s = std::sin( w );
            const double al = s / 2 * std::sqrt( 2.0 ), sa = 2 * std::sqrt( A ) * al;
            if( high )
                set( A * ( ( A + 1 ) + ( A - 1 ) * c + sa ), -2 * A * ( ( A - 1 ) + ( A + 1 ) * c ), A * ( ( A + 1 ) + ( A - 1 ) * c - sa ),
                     ( A + 1 ) - ( A - 1 ) * c + sa, 2 * ( ( A - 1 ) - ( A + 1 ) * c ), ( A + 1 ) - ( A - 1 ) * c - sa );
            else
                set( A * ( ( A + 1 ) - ( A - 1 ) * c + sa ), 2 * A * ( ( A - 1 ) - ( A + 1 ) * c ), A * ( ( A + 1 ) - ( A - 1 ) * c - sa ),
                     ( A + 1 ) + ( A - 1 ) * c + sa, -2 * ( ( A - 1 ) + ( A + 1 ) * c ), ( A + 1 ) + ( A - 1 ) * c - sa );
        }
    };

    // Moves a knob value towards its target in small steps, so turning a knob never clicks.
    struct Glide
    {
        float now = 0, target = 0;
        bool step( float k ) // true while still moving
        {
            if( now == target ) return false;
            now += ( target - now ) * k;
            if( std::abs( target - now ) < 1.0e-3f ) now = target;
            return true;
        }
    };
} // namespace channel

// ---- EQ ------------------------------------------------------------------------------------------
class ChannelEQ
{
public:
    struct Settings
    {
        float lowCut = 0;      // Hz; below 20 = off
        float low = 0;         // dB, -12 .. 12 (shelf at 100 Hz)
        float mid = 0;         // dB, -12 .. 12
        float midFreq = 1000;  // Hz, 200 .. 5000
        float high = 0;        // dB, -12 .. 12 (shelf at 8 kHz)
        bool flat() const { return lowCut < 20 && low == 0 && mid == 0 && high == 0; }
    };
    static constexpr float LowShelfHz = 100, HighShelfHz = 8000, MinCut = 20, MaxCut = 500, MinMid = 200, MaxMid = 5000;

    void prepare( double sampleRate ) { sr = sampleRate; reset(); }
    void reset()
    {
        for( auto* b : { &cut, &lo, &md, &hi } ) b->reset();
        for( auto* g : { &gCut, &gLow, &gMid, &gFreq, &gHigh } ) g->now = g->target;
        design();
    }

    // Runs in place. Knobs glide to their new values over about 20 ms.
    void process( float* l, float* r, int n, const Settings& s )
    {
        gCut.target = s.lowCut < MinCut ? 0.f : std::clamp( s.lowCut, MinCut, MaxCut );
        gLow.target = std::clamp( s.low, -12.f, 12.f );
        gMid.target = std::clamp( s.mid, -12.f, 12.f );
        gFreq.target = std::clamp( s.midFreq, MinMid, MaxMid );
        gHigh.target = std::clamp( s.high, -12.f, 12.f );
        // a band that was off starts from silence-free state (its memory may be stale)
        if( gCut.now == 0 && gCut.target != 0 ) { cut.reset(); gCut.now = gCut.target; design(); }
        if( gLow.now == 0 && gLow.target != 0 ) lo.reset();
        if( gMid.now == 0 && gMid.target != 0 ) md.reset();
        if( gHigh.now == 0 && gHigh.target != 0 ) hi.reset();
        if( gCut.target == 0 ) gCut.now = 0; // the cut switches off at once (it's at 20 Hz by then)

        for( int done = 0; done < n; done += Chunk )
        {
            const int m = std::min( Chunk, n - done );
            bool moved = false;
            const float k = 1.f - std::exp( -(float)m / (float)( 0.006 * sr ) );
            for( auto* g : { &gCut, &gLow, &gMid, &gFreq, &gHigh } ) moved |= g->step( k );
            if( moved ) design();
            float* L = l + done; float* R = r != nullptr ? r + done : nullptr;
            if( gCut.now >= MinCut ) run( cut, L, R, m );
            if( gLow.now != 0 ) run( lo, L, R, m );
            if( gMid.now != 0 ) run( md, L, R, m );
            if( gHigh.now != 0 ) run( hi, L, R, m );
        }
    }

    // The curve (dB at f Hz) for drawing.
    static float responseDb( const Settings& s, float f, double sampleRate = 48000 )
    {
        ChannelEQ e; e.sr = sampleRate;
        e.gCut.now = s.lowCut < MinCut ? 0.f : std::clamp( s.lowCut, MinCut, MaxCut );
        e.gLow.now = s.low; e.gMid.now = s.mid; e.gFreq.now = s.midFreq; e.gHigh.now = s.high;
        e.design();
        double db = 0;
        if( e.gCut.now >= MinCut ) db += mag( e.cut, f, sampleRate );
        if( s.low != 0 ) db += mag( e.lo, f, sampleRate );
        if( s.mid != 0 ) db += mag( e.md, f, sampleRate );
        if( s.high != 0 ) db += mag( e.hi, f, sampleRate );
        return (float)db;
    }

private:
    static constexpr int Chunk = 32;
    double sr = 48000;
    channel::Biquad cut, lo, md, hi;
    channel::Glide gCut, gLow, gMid, gFreq, gHigh;

    void design()
    {
        const double nyq = sr * 0.45;
        if( gCut.now >= MinCut ) cut.highPass( sr, std::min<double>( gCut.now, nyq ), 0.7071 );
        lo.shelf( sr, LowShelfHz, gLow.now, false );
        // broad when boosting, a little narrower when cutting (cuts are for removing one thing)
        md.bell( sr, std::min<double>( gFreq.now, nyq ), gMid.now >= 0 ? 0.7 : 1.1, gMid.now );
        hi.shelf( sr, std::min<double>( HighShelfHz, nyq ), gHigh.now, true );
    }
    static void run( channel::Biquad& b, float* l, float* r, int n )
    {
        for( int i = 0; i < n; ++i ) l[i] = b.run( l[i], 0 );
        if( r != nullptr ) for( int i = 0; i < n; ++i ) r[i] = b.run( r[i], 1 );
    }
    static double mag( const channel::Biquad& b, double f, double sr )
    {
        const double w = 2 * channel::pi * f / sr;
        const double cr = std::cos( w ), ci = -std::sin( w ), c2r = std::cos( 2 * w ), c2i = -std::sin( 2 * w );
        const double nr = b.b0 + b.b1 * cr + b.b2 * c2r, ni = b.b1 * ci + b.b2 * c2i;
        const double dr = 1 + b.a1 * cr + b.a2 * c2r, di = b.a1 * ci + b.a2 * c2i;
        return 10 * std::log10( ( nr * nr + ni * ni ) / std::max( dr * dr + di * di, 1e-30 ) );
    }
};

// ---- the compressors -------------------------------------------------------------------------------
// Shared core: a feed-forward, log-domain compressor with a soft knee, a smooth attack / release and
// a two-speed release (a fast one that recovers after single hits, a slow one that holds steady under
// sustained level), so it never "breathes" on its own.
namespace channel
{
    struct CompCore
    {
        double sr = 48000;
        float env = 0;          // current gain reduction, dB (>= 0)
        float slow = 0;
        float hpZ[2]{};         // side-chain high-pass memory
        float rms = 0;          // detector power (Glue)

        void reset() { env = slow = fast = 0; hpZ[0] = hpZ[1] = 0; rms = 0; }

        static float curve( float inDb, float thr, float ratio, float knee ) // gain reduction (dB, >= 0)
        {
            const float over = inDb - thr;
            if( 2 * over < -knee ) return 0;
            if( 2 * std::abs( over ) <= knee )
            {
                const float x = over + knee / 2;
                return ( 1 - 1 / ratio ) * x * x / ( 2 * knee );
            }
            return ( 1 - 1 / ratio ) * over;
        }

        // Moves the gain reduction towards target (dB): a fast follower (the attack, a quick release
        // after single hits) and a slow one that builds up under steady level and lets go slowly.
        // The deeper of the two wins, so sustained parts don't pump and lone peaks recover fast.
        float fast = 0;
        inline float follow( float target, float aCoef, float rFast, float rSlow )
        {
            fast += ( target - fast ) * ( target > fast ? aCoef : rFast );
            slow += ( target - slow ) * ( target > slow ? aCoef * 0.05f : rSlow );
            env = std::max( fast, slow );
            return env;
        }
        float coef( double ms ) const { return 1.f - (float)std::exp( -1000.0 / ( ms * sr ) ); }
    };
}

class Compressor
{
public:
    void prepare( double sampleRate ) { core.sr = sampleRate; reset(); }
    void reset() { core.reset(); amt.now = amt.target; }

    // amount 0..1 (0 = off). Runs in place, stereo linked. r may be null (mono).
    void process( float* l, float* r, int n, float amount )
    {
        amt.target = std::clamp( amount, 0.f, 1.f );
        if( amt.now == 0 && amt.target == 0 && core.env < 0.01f ) { core.reset(); reduction = 0; return; }
        const float atk = core.coef( 12.0 ), relF = core.coef( 90.0 ), relS = core.coef( 600.0 );
        const float glide = 1.f - std::exp( -1.f / (float)( 0.02 * core.sr ) );
        float most = 0;
        for( int i = 0; i < n; ++i )
        {
            amt.now += ( amt.target - amt.now ) * glide;
            if( std::abs( amt.target - amt.now ) < 1.0e-5f ) amt.now = amt.target;
            const float a = amt.now;
            const float thr = -8.f - 22.f * a;                  // -8 dB .. -30 dB
            const float ratio = 2.f + 4.f * a * a;              // 2:1 .. 6:1
            const float knee = 10.f - 4.f * a;
            const float x = std::max( std::abs( l[i] ), r != nullptr ? std::abs( r[i] ) : 0.f );
            const float gr = a > 0 ? CC::curve( channel::gainToDb( x ), thr, ratio, knee ) : 0.f;
            const float e = core.follow( gr, atk, relF, relS );
            // make-up: most of what it takes off a typical loud part (-8 dBFS peaks)
            const float makeup = 0.75f * CC::curve( -8.f, thr, ratio, knee ) * std::min( 1.f, a * 10.f ); // none at 0
            const float g = channel::dbToGain( makeup - e );
            l[i] *= g;
            if( r != nullptr ) r[i] *= g;
            most = std::max( most, e );
        }
        reduction = most;
    }
    float reductionDb() const { return reduction; } // the most it turned down in the last block

private:
    using CC = channel::CompCore;
    CC core;
    channel::Glide amt;
    float reduction = 0;
};

class Glue
{
public:
    void prepare( double sampleRate )
    {
        core.sr = sampleRate;
        const double w = 2 * channel::pi * 90.0 / sampleRate;
        hpA = (float)std::exp( -w );
        reset();
    }
    void reset() { core.reset(); amt.now = amt.target; }

    // amount 0..1 (0 = off). Runs in place on the stereo mix.
    void process( float* l, float* r, int n, float amount )
    {
        amt.target = std::clamp( amount, 0.f, 1.f );
        if( amt.now == 0 && amt.target == 0 && core.env < 0.01f ) { core.reset(); reduction = 0; return; }
        const float atk = core.coef( 10.0 ), relF = core.coef( 120.0 ), relS = core.coef( 800.0 );
        const float avg = core.coef( 5.0 ); // a short RMS: follows the music, not single samples
        const float glide = 1.f - std::exp( -1.f / (float)( 0.02 * core.sr ) );
        float most = 0;
        for( int i = 0; i < n; ++i )
        {
            amt.now += ( amt.target - amt.now ) * glide;
            if( std::abs( amt.target - amt.now ) < 1.0e-5f ) amt.now = amt.target;
            const float a = amt.now;
            const float thr = -6.f - 18.f * a;                  // -6 dB .. -24 dB (RMS)
            const float ratio = 2.f + 2.f * a;                  // 2:1 .. 4:1
            const float knee = 6.f;
            // side-chain: the mix without its deep lows
            const float hl = l[i] - hpZ( 0, l[i] ), hr = r[i] - hpZ( 1, r[i] );
            const float p = 0.5f * ( hl * hl + hr * hr );
            core.rms += ( p - core.rms ) * avg;
            const float lvl = 10.f * std::log10( std::max( core.rms, 1.0e-12f ) ) + 3.f; // ~ peak-ish of a sine
            const float gr = a > 0 ? CC::curve( lvl, thr, ratio, knee ) : 0.f;
            const float e = core.follow( gr, atk, relF, relS );
            const float makeup = 0.7f * CC::curve( -9.f, thr, ratio, knee );
            const float g = channel::dbToGain( makeup - e );
            l[i] *= g;
            r[i] *= g;
            most = std::max( most, e );
        }
        reduction = most;
    }
    float reductionDb() const { return reduction; }

private:
    using CC = channel::CompCore;
    CC core;
    channel::Glide amt;
    float hpA = 0.99f;
    float reduction = 0;
    inline float hpZ( int ch, float x ) { core.hpZ[ch] = x + ( core.hpZ[ch] - x ) * hpA; return core.hpZ[ch]; } // one-pole low-pass
};

// A track's whole strip: Low Cut + EQ, then the compressor.
struct ChannelStrip
{
    ChannelEQ eq;
    Compressor comp;
    void prepare( double sr ) { eq.prepare( sr ); comp.prepare( sr ); }
    void reset() { eq.reset(); comp.reset(); }
    void process( float* l, float* r, int n, const ChannelEQ::Settings& s, float compAmount )
    {
        eq.process( l, r, n, s );
        comp.process( l, r, n, compAmount );
    }
};
} // namespace obz
