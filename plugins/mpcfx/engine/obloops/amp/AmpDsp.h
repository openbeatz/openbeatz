// Small filters and helpers shared by OB Amp and OB Preamp. Plain C++17, no JUCE.
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cmath>

namespace obzamp
{
    constexpr double kPi = 3.14159265358979323846;

    // a . b over n floats, four lanes at a time (NEON on the MPC, SSE on a desktop): the FIR filters'
    // and the speaker's inner loop. Two sets of sums so an in-order core keeps both busy.
    typedef float V4 __attribute__( ( vector_size( 16 ) ) );
    inline float dot( const float* a, const float* b, int n )
    {
        V4 s0 = { 0, 0, 0, 0 }, s1 = { 0, 0, 0, 0 };
        int k = 0;
        for( ; k + 8 <= n; k += 8 )
        {
            V4 a0, b0, a1, b1;
            __builtin_memcpy( &a0, a + k, 16 ), __builtin_memcpy( &b0, b + k, 16 );
            __builtin_memcpy( &a1, a + k + 4, 16 ), __builtin_memcpy( &b1, b + k + 4, 16 );
            s0 += a0 * b0, s1 += a1 * b1;
        }
        s0 += s1;
        float r = s0[0] + s0[1] + s0[2] + s0[3];
        for( ; k < n; ++k ) r += a[k] * b[k];
        return r;
    }

    // tanh to about 1e-6 (a rational fit), without the library call: the amp's clippers run it
    // hundreds of thousands of times a second
    inline float fastTanh( float x )
    {
        if( x > 4.97f ) return 1.f;
        if( x < -4.97f ) return -1.f;
        const float x2 = x * x;
        return x * ( 135135.f + x2 * ( 17325.f + x2 * ( 378.f + x2 ) ) ) / ( 135135.f + x2 * ( 62370.f + x2 * ( 3150.f + x2 * 28.f ) ) );
    }

    inline float dbToGain( float db ) { return std::pow( 10.f, db / 20.f ); }
    inline float gainToDb( float g ) { return 20.f * std::log10( std::max( g, 1e-9f ) ); }
    inline float lerp( float a, float b, float t ) { return a + ( b - a ) * t; }

    // Two-pole filter (RBJ cookbook), transposed direct form II.
    struct Biquad
    {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        float run( float x )
        {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
        void clear() { z1 = z2 = 0; }
        void flat() { b0 = 1, b1 = b2 = a1 = a2 = 0; }

        void set( double B0, double B1, double B2, double A0, double A1, double A2 )
        {
            b0 = (float)( B0 / A0 ), b1 = (float)( B1 / A0 ), b2 = (float)( B2 / A0 ), a1 = (float)( A1 / A0 ), a2 = (float)( A2 / A0 );
        }
        static double w( double hz, double sr ) { return 2 * kPi * std::min( hz, sr * 0.49 ) / sr; }
        void lowpass( double hz, double q, double sr )
        {
            const double c = std::cos( w( hz, sr ) ), al = std::sin( w( hz, sr ) ) / ( 2 * q );
            set( ( 1 - c ) / 2, 1 - c, ( 1 - c ) / 2, 1 + al, -2 * c, 1 - al );
        }
        void highpass( double hz, double q, double sr )
        {
            const double c = std::cos( w( hz, sr ) ), al = std::sin( w( hz, sr ) ) / ( 2 * q );
            set( ( 1 + c ) / 2, -( 1 + c ), ( 1 + c ) / 2, 1 + al, -2 * c, 1 - al );
        }
        void bandpass( double hz, double q, double sr ) // peak gain 1
        {
            const double c = std::cos( w( hz, sr ) ), al = std::sin( w( hz, sr ) ) / ( 2 * q );
            set( al, 0, -al, 1 + al, -2 * c, 1 - al );
        }
        void peak( double hz, double q, double db, double sr )
        {
            const double A = std::pow( 10, db / 40 ), c = std::cos( w( hz, sr ) ), al = std::sin( w( hz, sr ) ) / ( 2 * q );
            set( 1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A );
        }
        void lowShelf( double hz, double db, double sr )
        {
            const double A = std::pow( 10, db / 40 ), c = std::cos( w( hz, sr ) ), s = std::sin( w( hz, sr ) );
            const double al = s / 2 * std::sqrt( 2.0 ), k = 2 * std::sqrt( A ) * al;
            set( A * ( ( A + 1 ) - ( A - 1 ) * c + k ), 2 * A * ( ( A - 1 ) - ( A + 1 ) * c ), A * ( ( A + 1 ) - ( A - 1 ) * c - k ),
                 ( A + 1 ) + ( A - 1 ) * c + k, -2 * ( ( A - 1 ) + ( A + 1 ) * c ), ( A + 1 ) + ( A - 1 ) * c - k );
        }
        void highShelf( double hz, double db, double sr )
        {
            const double A = std::pow( 10, db / 40 ), c = std::cos( w( hz, sr ) ), s = std::sin( w( hz, sr ) );
            const double al = s / 2 * std::sqrt( 2.0 ), k = 2 * std::sqrt( A ) * al;
            set( A * ( ( A + 1 ) + ( A - 1 ) * c + k ), -2 * A * ( ( A - 1 ) + ( A + 1 ) * c ), A * ( ( A + 1 ) + ( A - 1 ) * c - k ),
                 ( A + 1 ) - ( A - 1 ) * c + k, 2 * ( ( A - 1 ) - ( A + 1 ) * c ), ( A + 1 ) - ( A - 1 ) * c - k );
        }
    };

    struct OnePole
    {
        float a = 0, z = 0;
        void  set( float hz, float rate ) { a = 1.f - std::exp( -6.2831853f * hz / rate ); }
        float lp( float x ) { return z += a * ( x - z ); }
        float hp( float x ) { return x - lp( x ); }
    };

    // A two-pole filter in double precision, for low frequencies at the oversampled rate.
    struct BiquadD
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        float run( float xf )
        {
            const double x = xf, y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return (float)y;
        }
        void clear() { z1 = z2 = 0; }
        void from( const Biquad& ) = delete;
        void set( double B0, double B1, double B2, double A0, double A1, double A2 ) { b0 = B0 / A0, b1 = B1 / A0, b2 = B2 / A0, a1 = A1 / A0, a2 = A2 / A0; }
        void peak( double hz, double q, double db, double sr )
        {
            const double w = 2 * kPi * hz / sr, A = std::pow( 10, db / 40 ), c = std::cos( w ), al = std::sin( w ) / ( 2 * q );
            set( 1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A );
        }
        void highShelf( double hz, double db, double sr )
        {
            const double w = 2 * kPi * hz / sr, A = std::pow( 10, db / 40 ), c = std::cos( w ), s = std::sin( w );
            const double al = s / 2 * std::sqrt( 2.0 ), k = 2 * std::sqrt( A ) * al;
            set( A * ( ( A + 1 ) + ( A - 1 ) * c + k ), -2 * A * ( ( A - 1 ) + ( A + 1 ) * c ), A * ( ( A + 1 ) + ( A - 1 ) * c - k ),
                 ( A + 1 ) - ( A - 1 ) * c + k, 2 * ( ( A - 1 ) - ( A + 1 ) * c ), ( A + 1 ) - ( A - 1 ) * c - k );
        }
    };

    // Attack/release envelope follower on |x|.
    struct Follower
    {
        float env = 0, ka = 0, kr = 0;
        void  set( float attackMs, float releaseMs, float rate )
        {
            ka = 1.f - std::exp( -1.f / ( attackMs * 0.001f * rate ) );
            kr = 1.f - std::exp( -1.f / ( releaseMs * 0.001f * rate ) );
        }
        float run( float x )
        {
            const float m = std::fabs( x );
            env += ( m - env ) * ( m > env ? ka : kr );
            return env;
        }
    };

    // The passive bass/mid/treble tone stack of a valve guitar amp (the circuit after the first
    // tube), solved exactly: the third-order transfer function of D. Yeh's analysis, turned into a
    // digital filter with the bilinear transform. t, m, l are the treble, mid and bass pot
    // positions 0..1. Checked against a nodal solution of the circuit (Tests/AmpTest.cpp).
    struct ToneStack
    {
        double R1 = 250e3, R2 = 1e6, R3 = 25e3, R4 = 56e3, C1 = 250e-12, C2 = 20e-9, C3 = 20e-9;
        double b[4]{ 1, 0, 0, 0 }, a[4]{ 1, 0, 0, 0 }, z[3]{};

        void parts( double r1, double r2, double r3, double r4, double c1, double c2, double c3 )
        {
            R1 = r1, R2 = r2, R3 = r3, R4 = r4, C1 = c1, C2 = c2, C3 = c3;
        }
        // Analog coefficients, highest power of s first: H(s) = (B3 s^3 + B2 s^2 + B1 s) / (A3 s^3 + A2 s^2 + A1 s + 1)
        void analog( double t, double m, double l, double* B, double* A ) const
        {
            const double b1 = t * C1 * R1 + m * C3 * R3 + l * ( C1 * R2 + C2 * R2 ) + ( C1 * R3 + C2 * R3 );
            const double b2 = t * ( C1 * C2 * R1 * R4 + C1 * C3 * R1 * R4 ) - m * m * ( C1 * C3 * R3 * R3 + C2 * C3 * R3 * R3 )
                            + m * ( C1 * C3 * R1 * R3 + C1 * C3 * R3 * R3 + C2 * C3 * R3 * R3 )
                            + l * ( C1 * C2 * R1 * R2 + C1 * C2 * R2 * R4 + C1 * C3 * R2 * R4 )
                            + l * m * ( C1 * C3 * R2 * R3 + C2 * C3 * R2 * R3 ) + ( C1 * C2 * R1 * R3 + C1 * C2 * R3 * R4 + C1 * C3 * R3 * R4 );
            const double b3 = l * m * ( C1 * C2 * C3 * R1 * R2 * R3 + C1 * C2 * C3 * R2 * R3 * R4 )
                            - m * m * ( C1 * C2 * C3 * R1 * R3 * R3 + C1 * C2 * C3 * R3 * R3 * R4 )
                            + m * ( C1 * C2 * C3 * R1 * R3 * R3 + C1 * C2 * C3 * R3 * R3 * R4 ) + t * C1 * C2 * C3 * R1 * R3 * R4
                            - t * m * C1 * C2 * C3 * R1 * R3 * R4 + t * l * C1 * C2 * C3 * R1 * R2 * R4;
            const double a1 = ( C1 * R1 + C1 * R3 + C2 * R3 + C2 * R4 + C3 * R4 ) + m * C3 * R3 + l * ( C1 * R2 + C2 * R2 );
            const double a2 = m * ( C1 * C3 * R1 * R3 - C2 * C3 * R3 * R4 + C1 * C3 * R3 * R3 + C2 * C3 * R3 * R3 )
                            + l * m * ( C1 * C3 * R2 * R3 + C2 * C3 * R2 * R3 ) - m * m * ( C1 * C3 * R3 * R3 + C2 * C3 * R3 * R3 )
                            + l * ( C1 * C2 * R2 * R4 + C1 * C2 * R1 * R2 + C1 * C3 * R2 * R4 + C2 * C3 * R2 * R4 )
                            + ( C1 * C2 * R1 * R4 + C1 * C3 * R1 * R4 + C1 * C2 * R3 * R4 + C1 * C2 * R1 * R3 + C1 * C3 * R3 * R4 + C2 * C3 * R3 * R4 );
            const double a3 = l * m * ( C1 * C2 * C3 * R1 * R2 * R3 + C1 * C2 * C3 * R2 * R3 * R4 )
                            - m * m * ( C1 * C2 * C3 * R1 * R3 * R3 + C1 * C2 * C3 * R3 * R3 * R4 )
                            + m * ( C1 * C2 * C3 * R3 * R3 * R4 + C1 * C2 * C3 * R1 * R3 * R3 - C1 * C2 * C3 * R1 * R3 * R4 )
                            + l * C1 * C2 * C3 * R1 * R2 * R4 + C1 * C2 * C3 * R1 * R3 * R4;
            B[0] = b3, B[1] = b2, B[2] = b1, B[3] = 0;
            A[0] = a3, A[1] = a2, A[2] = a1, A[3] = 1;
        }
        void set( double t, double m, double l, double rate )
        {
            t = std::clamp( t, 0.0, 1.0 ), m = std::clamp( m, 0.0, 1.0 ), l = std::clamp( l, 0.0, 1.0 );
            double B[4], A[4];
            analog( t, m, l, B, A );
            const double c = 2 * rate, c2 = c * c, c3 = c2 * c;
            const double b3 = B[0], b2 = B[1], b1 = B[2], a3 = A[0], a2 = A[1], a1 = A[2], a0 = 1;
            // bilinear transform, s = c (1 - z^-1) / (1 + z^-1)
            const double nb0 = b1 * c + b2 * c2 + b3 * c3, nb1 = b1 * c - b2 * c2 - 3 * b3 * c3;
            const double nb2 = -b1 * c - b2 * c2 + 3 * b3 * c3, nb3 = -b1 * c + b2 * c2 - b3 * c3;
            const double na0 = a0 + a1 * c + a2 * c2 + a3 * c3, na1 = 3 * a0 + a1 * c - a2 * c2 - 3 * a3 * c3;
            const double na2 = 3 * a0 - a1 * c - a2 * c2 + 3 * a3 * c3, na3 = a0 - a1 * c + a2 * c2 - a3 * c3;
            b[0] = nb0 / na0, b[1] = nb1 / na0, b[2] = nb2 / na0, b[3] = nb3 / na0;
            a[0] = 1, a[1] = na1 / na0, a[2] = na2 / na0, a[3] = na3 / na0;
        }
        float run( float xf )
        {
            const double x = xf, y = b[0] * x + z[0];
            z[0] = b[1] * x - a[1] * y + z[1];
            z[1] = b[2] * x - a[2] * y + z[2];
            z[2] = b[3] * x - a[3] * y;
            return (float)y;
        }
        void clear() { z[0] = z[1] = z[2] = 0; }
    };

    // Short smoothing for knob values (per block).
    inline float glide( float cur, float target, float k = 0.25f )
    {
        const float d = target - cur;
        return std::fabs( d ) < 1e-4f ? target : cur + k * d;
    }
}
