// OpenBeatz Reel: what is "recorded" on each tape set, and the wave tables made from it.
// Nothing here comes from anyone else's recordings: every tape is built from a description of
// the instrument (its overtones, its body resonances, how the players bow, blow or sing).
// Every key gets its own table with its own small differences, the way every key of the old
// machines had its own strip of tape with its own recorded note.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "obloops/instruments/reel/ReelParams.h"

#include <cmath>
#include <complex>
#include <cstdint>
#include <vector>

namespace openbeat::reel
{

namespace detail
{
    inline constexpr double kPi = 3.14159265358979323846;

    // Same answer every time for the same inputs: per-key differences that never change.
    inline double hash01( uint32_t a, uint32_t b, uint32_t c )
    {
        uint32_t h = a * 0x9E3779B1u ^ ( b + 0x7F4A7C15u ) * 0x85EBCA77u ^ ( c + 0x165667B1u ) * 0xC2B2AE3Du;
        h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
        return ( h & 0xFFFFFF ) / 16777216.0;
    }
    inline double hashPM( uint32_t a, uint32_t b, uint32_t c ) { return 2.0 * hash01( a, b, c ) - 1.0; }

    inline double keyHz( double key ) { return 440.0 * std::exp2( ( key - 69.0 ) / 12.0 ); }

    // In-place complex FFT (radix 2), sign = +1 for the inverse direction (unscaled).
    inline void fft( std::vector<std::complex<double>>& a, int sign )
    {
        const size_t n = a.size();
        for( size_t i = 1, j = 0; i < n; ++i )
        {
            size_t bit = n >> 1;
            for( ; j & bit; bit >>= 1 ) j ^= bit;
            j ^= bit;
            if( i < j ) std::swap( a[i], a[j] );
        }
        for( size_t len = 2; len <= n; len <<= 1 )
        {
            const double ang = sign * 2.0 * kPi / (double)len;
            const std::complex<double> wl( std::cos( ang ), std::sin( ang ) );
            for( size_t i = 0; i < n; i += len )
            {
                std::complex<double> w( 1.0, 0.0 );
                for( size_t k = 0; k < len / 2; ++k )
                {
                    const auto u = a[i + k], v = a[i + k + len / 2] * w;
                    a[i + k]           = u + v;
                    a[i + k + len / 2] = u - v;
                    w *= wl;
                }
            }
        }
    }
} // namespace detail

// How each tape's players play: the numbers behind the sound of a section.
struct Recipe
{
    int    players;       // how many players / singers on the tape
    double spreadCents;   // how far out of tune they are with each other
    double panSpread;     // how wide they sit (0 = all in the middle)
    double attack;        // seconds to full sound (bow, breath, voice)
    double attackJitter;  // players don't start together: up to this many seconds apart
    double vibRate;       // Hz
    double vibDepth;      // cents
    double vibOnset;      // seconds before the vibrato comes in
    double vibAM;         // how much the vibrato also moves the level (flute)
    double driftCents;    // slow wandering of each player's pitch
    double swell;         // how much the level breathes over the note
    double noise;         // bow / breath noise level
    double noiseAttack;   // extra noise at the start (bow bite, flute chiff, breath)
    int    noiseKind;     // 0 = hiss above the note (bow, breath), 1 = breath at the note's pitch (flute)
    double brightStart;   // filter at the start, in overtones of the note (0 = no filter)
    double brightPeak;    // ... at its brightest
    double brightSustain; // ... while the note holds
    double brightTime;    // seconds to the brightest point
    double gain;          // level match between tapes
};

inline const Recipe& recipe( int tape )
{
    static const Recipe r[NumTapes] = {
        //  pl  sprd  pan   atk   jit   vR   vD    vOn   vAM   drift swell noise nAtk  nK  bS    bP    bSus  bT    gain
        {   3,  7.0,  0.35, 0.16, 0.06, 5.6, 16.0, 0.35, 0.03, 3.0,  0.10, 0.030, 0.10, 0,  3.0,  40.0, 28.0, 0.18, 1.00 }, // Strings
        {   2,  5.0,  0.25, 0.13, 0.05, 5.1, 18.0, 0.30, 0.03, 2.5,  0.10, 0.030, 0.12, 0,  2.5,  30.0, 22.0, 0.16, 1.05 }, // Cello
        {   1,  0.0,  0.00, 0.06, 0.00, 5.0,  9.0, 0.30, 0.16, 2.0,  0.12, 0.110, 0.40, 1,  0.0,  0.0,  0.0,  0.0,  1.05 }, // Flute
        {   1,  0.0,  0.00, 0.04, 0.00, 4.8,  2.5, 0.60, 0.04, 1.5,  0.06, 0.030, 0.12, 1,  4.0,  30.0, 20.0, 0.06, 0.95 }, // Clarinet
        {   3,  6.0,  0.30, 0.05, 0.03, 5.3,  7.0, 0.55, 0.02, 2.5,  0.08, 0.015, 0.06, 0,  1.6,  16.0, 9.0,  0.08, 0.95 }, // Brass
        {   7, 11.0,  0.55, 0.22, 0.10, 5.4, 22.0, 0.25, 0.05, 4.0,  0.10, 0.040, 0.06, 0,  0.0,  0.0,  0.0,  0.0,  0.80 }, // Choir Ah
        {   7, 10.0,  0.55, 0.25, 0.10, 5.2, 20.0, 0.25, 0.05, 4.0,  0.10, 0.035, 0.05, 0,  0.0,  0.0,  0.0,  0.0,  0.95 }, // Choir Oo
        {   3,  0.0,  0.00, 0.00, 0.00, 5.2,  0.0, 0.00, 0.30, 0.0,  0.00, 0.000, 0.30, 0,  0.0,  0.0,  0.0,  0.0,  0.40 }, // Vibes
    };
    return r[( tape >= 0 && tape < NumTapes ) ? tape : 0];
}

// Body / room resonances of the instrument, as peaks (Hz, dB, Q) on the tape's own bus.
struct BodyPeak { double hz, db, q; };
struct Body { BodyPeak peak[5]; double shelfHz, shelfDb; };

inline const Body& body( int tape )
{
    static const Body b[NumTapes] = {
        { { { 280, 4, 1.4 }, { 470, 2.5, 1.6 }, { 1500, -3, 1.2 }, { 2900, 5, 1.1 }, { 4200, 1.5, 1.5 } }, 6500, -7 },  // Strings
        { { { 120, 3, 1.3 }, { 260, 4, 1.4 }, { 620, 2, 1.5 }, { 1250, -3, 1.2 }, { 2100, 2.5, 1.2 } }, 4500, -8 },     // Cello
        { { { 600, 1, 0.8 }, { 1800, 1.5, 1.0 }, { 3000, 0, 1 }, { 5000, 0, 1 }, { 8000, 0, 1 } }, 7000, -4 },          // Flute
        { { { 450, 2, 1.0 }, { 1500, 3.5, 1.6 }, { 2900, 2, 1.6 }, { 5000, 0, 1 }, { 8000, 0, 1 } }, 4500, -7 },        // Clarinet
        { { { 350, 1.5, 1.0 }, { 1150, 4, 0.9 }, { 2500, 3, 1.2 }, { 4000, 0, 1 }, { 8000, 0, 1 } }, 6000, -6 },        // Brass
        { { { 730, 13, 4.0 }, { 1150, 10, 5.0 }, { 2650, 8, 6.0 }, { 3300, 4, 7.0 }, { 300, -4, 1.0 } }, 4000, -6 },    // Choir Ah
        { { { 360, 13, 4.0 }, { 760, 9, 5.0 }, { 2450, 4, 6.0 }, { 3200, 2, 7.0 }, { 1400, -5, 1.5 } }, 2800, -10 },    // Choir Oo
        { { { 500, 1, 0.8 }, { 2000, 0, 1 }, { 3000, 0, 1 }, { 5000, 0, 1 }, { 8000, 0, 1 } }, 7000, -3 },              // Vibes
    };
    return b[( tape >= 0 && tape < NumTapes ) ? tape : 0];
}

// Overtone n of a note at f0 Hz, before the body (the bow, the reed, the voice itself).
inline double partial( int tape, int n, double f0 )
{
    const double f = n * f0;
    auto rolloff = []( double f, double corner, double octSlopeDb ) {
        return f <= corner ? 1.0 : std::pow( 10.0, -octSlopeDb * std::log2( f / corner ) / 20.0 );
    };
    switch( tape )
    {
        case TStrings: return ( 1.0 / n ) * rolloff( f, 4500, 6 );
        case TCello:   return ( 1.0 / std::pow( n, 0.9 ) ) * rolloff( f, 3000, 7 );
        case TFlute:
        {
            const double k = 0.9 + f0 / 900.0; // low flute is breathier and has more overtones
            return std::exp( -( n - 1 ) * k ) * ( n == 2 ? 1.4 : 1.0 );
        }
        case TClarinet:
        {
            const double even = f0 < 500 ? ( f < 1600 ? 0.08 : 0.5 ) : 0.4; // low clarinet: odd overtones only
            return ( n % 2 ? 1.0 : even ) / n * rolloff( f, 2500, 9 );
        }
        case TBrass: return ( 1.0 / std::pow( n, 0.6 ) ) * rolloff( f, 3500, 8 );
        case TChoirAh:
        case TChoirOo: return ( 1.0 / n ) * rolloff( f, 3500, 6 );
        default: return n == 1 ? 1.0 : 0.0;
    }
}

// All the wave tables: per tape, per key (0..127), one cycle of kTableSize samples (+1 guard).
// Built once (shared by every Reel in the process), about 7 MB.
inline constexpr int kTableSize = 2048;

class TableBank
{
public:
    static const TableBank& get()
    {
        static const TableBank bank;
        return bank;
    }
    const float* table( int tape, int key ) const
    {
        if( tape == TVibes ) return sine.data();
        key = key < 0 ? 0 : key > 127 ? 127 : key;
        return data.data() + ( (size_t)tape * 128 + (size_t)key ) * ( kTableSize + 1 );
    }
    const float* sineTable() const { return sine.data(); }

private:
    TableBank()
    {
        data.assign( (size_t)NumTapes * 128 * ( kTableSize + 1 ), 0.f );
        sine.resize( kTableSize + 1 );
        for( int i = 0; i <= kTableSize; ++i ) sine[(size_t)i] = (float)std::sin( 2.0 * detail::kPi * i / kTableSize );

        std::vector<std::complex<double>> spec( kTableSize );
        for( int tape = 0; tape < NumTapes; ++tape )
        {
            if( tape == TVibes ) continue;
            for( int key = 0; key < 128; ++key )
            {
                const double f0   = detail::keyHz( key );
                const int    nmax = std::max( 1, std::min( kTableSize / 2 - 1, (int)( 11000.0 / f0 ) ) ); // tape bandwidth
                std::fill( spec.begin(), spec.end(), std::complex<double>( 0, 0 ) );
                for( int n = 1; n <= nmax; ++n )
                {
                    // each key's strip: its own small differences in the overtones (+/- 1.5 dB)
                    const double jitter = std::pow( 10.0, 1.5 * detail::hashPM( (uint32_t)tape, (uint32_t)key, (uint32_t)n ) / 20.0 );
                    const double a      = partial( tape, n, f0 ) * ( n == 1 ? 1.0 : jitter );
                    const double ph     = 2.0 * detail::kPi * detail::hash01( (uint32_t)tape + 50, (uint32_t)key, (uint32_t)n );
                    spec[(size_t)n]              = std::polar( a, ph );
                    spec[(size_t)kTableSize - n] = std::conj( spec[(size_t)n] );
                }
                detail::fft( spec, +1 );
                float* t   = data.data() + ( (size_t)tape * 128 + (size_t)key ) * ( kTableSize + 1 );
                double rms = 0;
                for( int i = 0; i < kTableSize; ++i ) rms += spec[(size_t)i].real() * spec[(size_t)i].real();
                rms = std::sqrt( rms / kTableSize );
                const double g = rms > 0 ? 0.12 / rms : 0.0; // same loudness on every key
                for( int i = 0; i < kTableSize; ++i ) t[i] = (float)( spec[(size_t)i].real() * g );
                t[kTableSize] = t[0];
            }
        }
    }
    std::vector<float> data, sine;
};

} // namespace openbeat::reel
