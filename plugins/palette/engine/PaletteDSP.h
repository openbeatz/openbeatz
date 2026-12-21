// OB Palette: small DSP building blocks shared by the four modules.
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// Plain C++17, no JUCE, no allocation outside prepare(). Every block runs at the host rate unless
// it says otherwise.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace obp
{
    constexpr float kPi    = 3.14159265358979f;
    constexpr float kTwoPi = 6.28318530717959f;

    inline float clampf( float x, float lo, float hi ) { return x < lo ? lo : ( x > hi ? hi : x ); }
    inline float clamp01( float x ) { return clampf( x, 0.f, 1.f ); }
    inline float lerpf( float a, float b, float t ) { return a + ( b - a ) * t; }
    inline float dbToGain( float db ) { return std::pow( 10.f, db * 0.05f ); }
    inline float gainToDb( float g ) { return 20.f * std::log10( std::max( g, 1e-9f ) ); }
    // 0..1 -> lo..hi on a log scale
    inline float expMap( float t, float lo, float hi ) { return lo * std::pow( hi / lo, clamp01( t ) ); }
    // fast, smooth saturator (unit slope at 0, limits at +-1)
    inline float softSat( float x )
    {
        x = clampf( x, -3.f, 3.f );
        return x * ( 27.f + x * x ) / ( 27.f + 9.f * x * x );
    }
    inline float flushDenorm( float x ) { return std::fabs( x ) < 1e-15f ? 0.f : x; }

    // ---- per-block linear ramp for a parameter (no zipper noise) ----
    struct Ramp
    {
        float cur{ 0 }, tgt{ 0 }, step{ 0 };
        int   left{ 0 };
        void  snap( float v ) { cur = tgt = v, step = 0, left = 0; }
        void  set( float v, int n )
        {
            tgt = v;
            if( n <= 0 || v == cur ) { cur = v, step = 0, left = 0; return; }
            step = ( v - cur ) / (float)n, left = n;
        }
        float next()
        {
            if( left > 0 ) { cur += step; if( --left == 0 ) cur = tgt; }
            return cur;
        }
    };

    // ---- one-pole low/high pass ----
    struct OnePole
    {
        float a{ 1 }, z{ 0 };
        void  set( float hz, float fs ) { a = 1.f - std::exp( -kTwoPi * clampf( hz, 1.f, fs * 0.49f ) / fs ); }
        float lp( float x ) { return z += a * ( x - z ); }
        float hp( float x ) { return x - lp( x ); }
        void  reset() { z = 0; }
    };

    // ---- envelope follower with separate attack / release (seconds) ----
    struct EnvFollow
    {
        float a{ 0 }, r{ 0 }, e{ 0 };
        void  set( float attS, float relS, float fs )
        {
            a = 1.f - std::exp( -1.f / ( std::max( attS, 1e-5f ) * fs ) );
            r = 1.f - std::exp( -1.f / ( std::max( relS, 1e-5f ) * fs ) );
        }
        float process( float x )
        {
            const float m = std::fabs( x );
            e += ( m - e ) * ( m > e ? a : r );
            return e;
        }
        void reset() { e = 0; }
    };

    // ---- state-variable filter (topology-preserving transform) ----
    struct Svf
    {
        float g{ 0 }, k{ 1 }, a1{ 0 }, a2{ 0 }, a3{ 0 }, ic1{ 0 }, ic2{ 0 };
        float lp{ 0 }, bp{ 0 }, hp{ 0 };
        void  set( float hz, float q, float fs )
        {
            hz = clampf( hz, 10.f, fs * 0.47f );
            g  = std::tan( kPi * hz / fs );
            k  = 1.f / std::max( q, 0.05f );
            a1 = 1.f / ( 1.f + g * ( g + k ) ), a2 = g * a1, a3 = g * a2;
        }
        void tick( float v0 )
        {
            const float v3 = v0 - ic2;
            const float v1 = a1 * ic1 + a2 * v3;
            const float v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = flushDenorm( 2.f * v1 - ic1 ), ic2 = flushDenorm( 2.f * v2 - ic2 );
            lp = v2, bp = v1, hp = v0 - k * v1 - v2;
        }
        void reset() { ic1 = ic2 = 0; }
    };

    // ---- RBJ biquad (shelves and peaks for fixed voicing EQs) ----
    struct Biquad
    {
        float b0{ 1 }, b1{ 0 }, b2{ 0 }, a1{ 0 }, a2{ 0 }, z1{ 0 }, z2{ 0 };
        float process( float x )
        {
            const float y = b0 * x + z1;
            z1 = flushDenorm( b1 * x - a1 * y + z2 );
            z2 = flushDenorm( b2 * x - a2 * y );
            return y;
        }
        void reset() { z1 = z2 = 0; }
        void norm( float a0 ) { b0 /= a0, b1 /= a0, b2 /= a0, a1 /= a0, a2 /= a0; }
        void peak( float hz, float q, float db, float fs )
        {
            const float A = std::pow( 10.f, db / 40.f ), w = kTwoPi * hz / fs, al = std::sin( w ) / ( 2 * q ), c = std::cos( w );
            b0 = 1 + al * A, b1 = -2 * c, b2 = 1 - al * A, a1 = -2 * c, a2 = 1 - al / A;
            norm( 1 + al / A );
        }
        void lowShelf( float hz, float db, float fs )
        {
            const float A = std::pow( 10.f, db / 40.f ), w = kTwoPi * hz / fs, c = std::cos( w ), s = std::sin( w );
            const float al = s / 2 * std::sqrt( 2.f ), sa = 2 * std::sqrt( A ) * al;
            b0 = A * ( ( A + 1 ) - ( A - 1 ) * c + sa ), b1 = 2 * A * ( ( A - 1 ) - ( A + 1 ) * c ), b2 = A * ( ( A + 1 ) - ( A - 1 ) * c - sa );
            a1 = -2 * ( ( A - 1 ) + ( A + 1 ) * c ), a2 = ( A + 1 ) + ( A - 1 ) * c - sa;
            norm( ( A + 1 ) + ( A - 1 ) * c + sa );
        }
        void highShelf( float hz, float db, float fs )
        {
            const float A = std::pow( 10.f, db / 40.f ), w = kTwoPi * hz / fs, c = std::cos( w ), s = std::sin( w );
            const float al = s / 2 * std::sqrt( 2.f ), sa = 2 * std::sqrt( A ) * al;
            b0 = A * ( ( A + 1 ) + ( A - 1 ) * c + sa ), b1 = -2 * A * ( ( A - 1 ) + ( A + 1 ) * c ), b2 = A * ( ( A + 1 ) + ( A - 1 ) * c - sa );
            a1 = 2 * ( ( A - 1 ) - ( A + 1 ) * c ), a2 = ( A + 1 ) - ( A - 1 ) * c - sa;
            norm( ( A + 1 ) - ( A - 1 ) * c + sa );
        }
    };

    // ---- tilt EQ: one knob, dark <-> bright around ~700 Hz. t in -1..1, 0 = flat ----
    struct Tilt
    {
        OnePole split;
        float   gl{ 1 }, gh{ 1 };
        void    prepare( float fs ) { split.set( 700.f, fs ); }
        void    setTilt( float t, float maxDb = 9.f )
        {
            gl = dbToGain( -t * maxDb ), gh = dbToGain( t * maxDb );
            const float n = 2.f / ( gl + gh ); // keep the overall level steady
            gl *= n, gh *= n;
        }
        float process( float x )
        {
            const float l = split.lp( x );
            return gl * l + gh * ( x - l );
        }
        void reset() { split.reset(); }
    };

    // ---- fractional delay line (power-of-two ring, Hermite read) ----
    struct DelayLine
    {
        std::vector<float> buf;
        int                mask{ 0 }, w{ 0 };
        void               prepare( int maxSamples )
        {
            int n = 16;
            while( n < maxSamples + 8 ) n <<= 1;
            buf.assign( (size_t)n, 0.f ), mask = n - 1, w = 0;
        }
        void  reset() { std::fill( buf.begin(), buf.end(), 0.f ), w = 0; }
        int   size() const { return mask + 1; }
        void  push( float x ) { buf[(size_t)w] = x, w = ( w + 1 ) & mask; }
        // d samples behind the newest sample (d >= 0)
        float tap( int d ) const { return buf[(size_t)( ( w - 1 - d ) & mask )]; }
        float read( float d ) const
        {
            d = clampf( d, 1.f, (float)( mask - 4 ) );
            const int   i = (int)d;
            const float f = d - (float)i;
            const float y0 = tap( i - 1 ), y1 = tap( i ), y2 = tap( i + 1 ), y3 = tap( i + 2 );
            const float c1 = 0.5f * ( y2 - y0 ), c2 = y0 - 2.5f * y1 + 2.f * y2 - 0.5f * y3, c3 = 0.5f * ( y3 - y0 ) + 1.5f * ( y1 - y2 );
            return ( ( c3 * f + c2 ) * f + c1 ) * f + y1;
        }
        // absolute position read (pos counts samples written, wraps)
        float readAbs( double pos ) const
        {
            const double fl = std::floor( pos );
            const int    i  = (int)( (int64_t)fl & mask );
            const float  f  = (float)( pos - fl );
            const float  a = buf[(size_t)i], b = buf[(size_t)( ( i + 1 ) & mask )];
            return a + f * ( b - a );
        }
    };

    // ---- random numbers ----
    struct Rng
    {
        uint32_t s{ 0x9E3779B9u };
        explicit Rng( uint32_t seed = 0x9E3779B9u ) : s( seed ? seed : 1u ) {}
        uint32_t next()
        {
            s ^= s << 13, s ^= s >> 17, s ^= s << 5;
            return s;
        }
        float uni() { return (float)( next() >> 8 ) * ( 1.f / 16777216.f ); } // 0..1
        float bi() { return uni() * 2.f - 1.f; }                              // -1..1
    };

    // smooth random wander, -1..1, new target every 1/rate seconds, glided with a cosine
    struct Wander
    {
        Rng   rng;
        float from{ 0 }, to{ 0 }, ph{ 1 }, inc{ 0 };
        explicit Wander( uint32_t seed = 1 ) : rng( seed ) {}
        void  setRate( float hz, float fs ) { inc = hz / fs; }
        float next()
        {
            ph += inc;
            if( ph >= 1.f ) { ph -= std::floor( ph ), from = to, to = rng.bi(); }
            const float s = 0.5f - 0.5f * std::cos( kPi * ph );
            return from + ( to - from ) * s;
        }
    };

    // sine LFO with phase access
    struct Lfo
    {
        float ph{ 0 }, inc{ 0 };
        void  setRate( float hz, float fs ) { inc = hz / fs; }
        float next()
        {
            ph += inc;
            if( ph >= 1.f ) ph -= 1.f;
            return ph;
        }
        static float sine( float p ) { return std::sin( kTwoPi * p ); }
        static float tri( float p ) { return 4.f * std::fabs( p - std::floor( p + 0.5f ) ) - 1.f; }
    };

    // first-order allpass with coefficient a (for phasers and diffusers)
    struct Allpass1
    {
        float z{ 0 };
        float process( float x, float a )
        {
            const float y = a * x + z;
            z = flushDenorm( x - a * y );
            return y;
        }
    };

    // Schroeder allpass on a delay line (reverb diffusion)
    struct DiffuserAP
    {
        DelayLine d;
        float     len{ 100 }, g{ 0.6f };
        void      prepare( int maxS ) { d.prepare( maxS ); }
        float     process( float x, float lenS )
        {
            const float del = d.read( lenS );
            const float v   = x + g * del;
            d.push( v );
            return del - g * v;
        }
        void reset() { d.reset(); }
    };
} // namespace obp
