// OpenBeatz Tonewheel: small DSP building blocks (filters, delay lines, noise).
// Plain C++17, no JUCE. Own code.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace openbeat::organ::dsp
{

inline constexpr double kPi    = 3.14159265358979323846;
inline constexpr double kTwoPi = 2.0 * kPi;

// Small fast random numbers (fixed seed per use, so every run sounds the same).
struct Rng
{
    uint32_t s = 0x9e3779b9u;
    explicit Rng( uint32_t seed = 0x9e3779b9u ) : s( seed ? seed : 1u ) {}
    uint32_t next()
    {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return s;
    }
    float uni() { return (float)( next() >> 8 ) * ( 1.0f / 16777216.0f ); } // 0..1
    float bi() { return uni() * 2.0f - 1.0f; }                              // -1..1
};

// One-pole low-pass (and high-pass as input minus low-pass).
struct OnePole
{
    float a = 0.f, z = 0.f;
    void  setHz( double hz, double sr ) { a = (float)( 1.0 - std::exp( -kTwoPi * hz / sr ) ); }
    float lp( float x ) { return z += a * ( x - z ); }
    float hp( float x ) { return x - lp( x ); }
    void  reset() { z = 0.f; }
};

// Biquad, RBJ cookbook shapes, transposed direct form II.
struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

    float process( float x )
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void reset() { z1 = z2 = 0; }

    void set( double nb0, double nb1, double nb2, double na0, double na1, double na2 )
    {
        b0 = (float)( nb0 / na0 ); b1 = (float)( nb1 / na0 ); b2 = (float)( nb2 / na0 );
        a1 = (float)( na1 / na0 ); a2 = (float)( na2 / na0 );
    }
    void lowpass( double hz, double q, double sr )
    {
        const double w = kTwoPi * std::min( hz, sr * 0.45 ) / sr, c = std::cos( w ), al = std::sin( w ) / ( 2 * q );
        set( ( 1 - c ) / 2, 1 - c, ( 1 - c ) / 2, 1 + al, -2 * c, 1 - al );
    }
    void highpass( double hz, double q, double sr )
    {
        const double w = kTwoPi * std::min( hz, sr * 0.45 ) / sr, c = std::cos( w ), al = std::sin( w ) / ( 2 * q );
        set( ( 1 + c ) / 2, -( 1 + c ), ( 1 + c ) / 2, 1 + al, -2 * c, 1 - al );
    }
    void bandpass( double hz, double q, double sr ) // 0 dB peak
    {
        const double w = kTwoPi * std::min( hz, sr * 0.45 ) / sr, c = std::cos( w ), al = std::sin( w ) / ( 2 * q );
        set( al, 0, -al, 1 + al, -2 * c, 1 - al );
    }
    void peak( double hz, double q, double db, double sr )
    {
        const double A = std::pow( 10.0, db / 40.0 ), w = kTwoPi * std::min( hz, sr * 0.45 ) / sr, c = std::cos( w ),
                     al = std::sin( w ) / ( 2 * q );
        set( 1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A );
    }
    void lowShelf( double hz, double db, double sr )
    {
        const double A = std::pow( 10.0, db / 40.0 ), w = kTwoPi * std::min( hz, sr * 0.45 ) / sr, c = std::cos( w ),
                     s = std::sin( w ), al = s / 2 * std::sqrt( 2.0 ), sa = 2 * std::sqrt( A ) * al;
        set( A * ( ( A + 1 ) - ( A - 1 ) * c + sa ), 2 * A * ( ( A - 1 ) - ( A + 1 ) * c ), A * ( ( A + 1 ) - ( A - 1 ) * c - sa ),
             ( A + 1 ) + ( A - 1 ) * c + sa, -2 * ( ( A - 1 ) + ( A + 1 ) * c ), ( A + 1 ) + ( A - 1 ) * c - sa );
    }
    void highShelf( double hz, double db, double sr )
    {
        const double A = std::pow( 10.0, db / 40.0 ), w = kTwoPi * std::min( hz, sr * 0.45 ) / sr, c = std::cos( w ),
                     s = std::sin( w ), al = s / 2 * std::sqrt( 2.0 ), sa = 2 * std::sqrt( A ) * al;
        set( A * ( ( A + 1 ) + ( A - 1 ) * c + sa ), -2 * A * ( ( A - 1 ) + ( A + 1 ) * c ), A * ( ( A + 1 ) + ( A - 1 ) * c - sa ),
             ( A + 1 ) - ( A - 1 ) * c + sa, 2 * ( ( A - 1 ) - ( A + 1 ) * c ), ( A + 1 ) - ( A - 1 ) * c - sa );
    }
};

// Delay line with a smooth (4-point Hermite) fractional read, for Doppler without zipper noise.
struct DelayLine
{
    std::vector<float> buf;
    int                mask = 0, w = 0;

    void prepare( int minSize )
    {
        int n = 1;
        while( n < minSize + 4 ) n <<= 1;
        buf.assign( (size_t)n, 0.f );
        mask = n - 1;
        w    = 0;
    }
    void reset() { std::fill( buf.begin(), buf.end(), 0.f ); }
    void push( float x )
    {
        buf[(size_t)w] = x;
        w              = ( w + 1 ) & mask;
    }
    // delay in samples (>= 1) behind the newest sample written
    float read( float delay ) const
    {
        const float pos = (float)w - 1.0f - delay;
        const int   i   = (int)std::floor( pos );
        const float f   = pos - (float)i;
        const float xm1 = buf[(size_t)( ( i - 1 ) & mask )], x0 = buf[(size_t)( i & mask )];
        const float x1 = buf[(size_t)( ( i + 1 ) & mask )], x2 = buf[(size_t)( ( i + 2 ) & mask )];
        const float c1 = 0.5f * ( x1 - xm1 );
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * ( x2 - xm1 ) + 1.5f * ( x0 - x1 );
        return ( ( c3 * f + c2 ) * f + c1 ) * f + x0;
    }
    float tap( int delay ) const { return buf[(size_t)( ( w - 1 - delay ) & mask )]; }
};

// tanh soft clip with first-order anti-aliasing (no oversampling needed for a tube-style drive).
struct AdaaTanh
{
    double xPrev = 0.0, fPrev = 0.0;
    static double F( double x ) // antiderivative of tanh: log(cosh(x))
    {
        const double a = std::fabs( x );
        return a > 18.0 ? a - 0.6931471805599453 : std::log( std::cosh( x ) );
    }
    float process( double x )
    {
        const double fx = F( x );
        const double d  = x - xPrev;
        const double y  = std::fabs( d ) < 1e-5 ? std::tanh( 0.5 * ( x + xPrev ) ) : ( fx - fPrev ) / d;
        xPrev = x;
        fPrev = fx;
        return (float)y;
    }
    void reset() { xPrev = fPrev = 0.0; }
};

} // namespace openbeat::organ::dsp
