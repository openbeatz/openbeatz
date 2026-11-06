// A stand-in DI guitar for tests and demos (no recordings needed): plucked strings
// (Karplus-Strong with a pick-position comb and a pickup), at a typical DI level.
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include <cmath>
#include <cstdint>
#include <vector>

namespace obzamp::test
{
    struct Note { double at; int midi; float vel; double len; };

    inline std::vector<float> renderGuitar( const std::vector<Note>& notes, double seconds, double sr, float peakDb = -10.f, bool bass = false )
    {
        std::vector<float> out( (size_t)( seconds * sr ), 0.f );
        uint32_t seed = 12345;
        auto rnd = [&] { seed = seed * 1664525u + 1013904223u; return (float)( (int32_t)seed ) / 2147483648.f; };
        for( const auto& n : notes )
        {
            const double f = 440.0 * std::pow( 2.0, ( n.midi - 69 ) / 12.0 );
            const int    len = std::max( 2, (int)std::lround( sr / f ) );
            std::vector<float> line( (size_t)len );
            // pick: a short noise burst, brighter when harder
            float lp = 0;
            const float bright = 0.25f + 0.6f * n.vel;
            for( int i = 0; i < len; ++i ) { lp += bright * ( rnd() - lp ); line[(size_t)i] = lp * n.vel; }
            // pick position comb (about 1/6 of the string)
            const int pp = std::max( 1, len / 6 );
            std::vector<float> l2( line );
            for( int i = 0; i < len; ++i ) line[(size_t)i] = l2[(size_t)i] - l2[(size_t)( ( i + pp ) % len )];
            const size_t start = (size_t)( n.at * sr ), total = (size_t)( ( n.len + 0.25 ) * sr );
            const float  loss = bass ? 0.9995f : 0.9965f + 0.0025f * (float)std::min( 1.0, 110.0 / f );
            const float  damp = 0.5f;
            float prev = 0, pick = 0;
            int   p = 0;
            for( size_t i = 0; i < total && start + i < out.size(); ++i )
            {
                const float cur = line[(size_t)p];
                const float nx  = line[(size_t)( ( p + 1 ) % len )];
                float v = loss * ( damp * cur + ( 1 - damp ) * nx );
                if( (double)i > n.len * sr ) v *= 0.995f; // fret hand lets go
                line[(size_t)p] = v;
                p = ( p + 1 ) % len;
                // pickup: a soft resonant low-pass (single-coil-ish, ~4 kHz)
                pick += 0.55f * ( cur - pick );
                out[start + i] += 0.6f * pick + 0.4f * prev;
                prev = cur;
            }
        }
        float pk = 1e-9f;
        for( float v : out ) pk = std::max( pk, std::fabs( v ) );
        const float g = std::pow( 10.f, peakDb / 20.f ) / pk;
        for( auto& v : out ) v *= g;
        return out;
    }

    // A stand-in voice: a glottal pulse train through vowel formants, sung syllables with vibrato,
    // and "s" noise between them (for the de-esser).
    inline std::vector<float> renderVoice( double seconds, double sr, float peakDb = -8.f )
    {
        std::vector<float> out( (size_t)( seconds * sr ), 0.f );
        uint32_t seed = 777;
        auto rnd = [&] { seed = seed * 1664525u + 1013904223u; return (float)( (int32_t)seed ) / 2147483648.f; };
        const int   notes[] = { 57, 60, 62, 64, 62, 60, 59, 57 };
        const float F[3][3] = { { 730, 1090, 2440 }, { 530, 1840, 2480 }, { 300, 870, 2240 } }; // a, e, u
        double ph = 0;
        struct R { double b1, b2, a1, a2, z1 = 0, z2 = 0; } fr[3];
        for( size_t i = 0; i < out.size(); ++i )
        {
            const double t = i / sr, beat = 0.6;
            const int    k = (int)( t / beat ) % 8;
            const double in = std::fmod( t, beat ) / beat;
            const float  vowelEnv = (float)( in < 0.08 ? in / 0.08 : in > 0.8 ? std::max( 0.0, ( 0.92 - in ) / 0.12 ) : 1.0 ) * ( k % 2 ? 0.6f : 1.f );
            const float  sEnv = (float)( k % 3 == 2 && in > 0.86 ? std::sin( ( in - 0.86 ) / 0.14 * 3.14159 ) : 0.0 );
            const double f0 = 440.0 * std::pow( 2.0, ( notes[k] - 69 ) / 12.0 ) * ( 1 + 0.012 * std::sin( 2 * 3.14159 * 5.5 * t ) * std::min( 1.0, in * 3 ) );
            ph += f0 / sr;
            if( ph >= 1 ) ph -= 1;
            const double pulse = ph < 0.4 ? std::sin( ph / 0.4 * 3.14159 ) : 0.0; // open phase of the folds
            const float* fv = F[k % 3];
            double y = 0;
            for( int j = 0; j < 3; ++j )
            {
                const double r = std::exp( -3.14159 * ( 60 + 40 * j ) / sr ), w = 2 * 3.14159 * fv[j] / sr;
                fr[j].a1 = -2 * r * std::cos( w ), fr[j].a2 = r * r;
                const double o = pulse - fr[j].a1 * fr[j].z1 - fr[j].a2 * fr[j].z2;
                fr[j].z2 = fr[j].z1, fr[j].z1 = o;
                y += o * ( j == 0 ? 1.0 : j == 1 ? 0.5 : 0.25 ) * ( 1 - r );
            }
            static float hp = 0;
            const float  nz = rnd();
            hp += 0.25f * ( nz - hp );
            out[i] = (float)y * vowelEnv + 0.04f * sEnv * ( nz - hp );
        }
        float pk = 1e-9f;
        for( float v : out ) pk = std::max( pk, std::fabs( v ) );
        const float g = std::pow( 10.f, peakDb / 20.f ) / pk;
        for( auto& v : out ) v *= g;
        return out;
    }

    // A neo-soul style progression (strummed 4-note voicings) and a single-note line.
    inline std::vector<Note> chords( double bpm = 84 )
    {
        const double beat = 60.0 / bpm;
        const int    v[4][4] = { { 50, 57, 60, 64 }, { 47, 55, 59, 62 }, { 45, 52, 55, 60 }, { 43, 50, 53, 57 } }; // Dm9-ish, G, Am, F
        std::vector<Note> ns;
        for( int bar = 0; bar < 4; ++bar )
            for( int hit = 0; hit < 2; ++hit )
            {
                const double t = ( bar * 4 + hit * 2.5 ) * beat;
                for( int s = 0; s < 4; ++s ) ns.push_back( { t + s * 0.012, v[bar][s], hit == 0 ? 0.85f : 0.55f, hit == 0 ? 2.3 * beat : 1.3 * beat } );
            }
        return ns;
    }
    inline std::vector<Note> lead( double bpm = 92 )
    {
        const double beat = 60.0 / bpm;
        const int    m[] = { 64, 67, 69, 67, 72, 69, 67, 64, 62, 64, 67, 64, 62, 60, 57, 60 };
        std::vector<Note> ns;
        for( int i = 0; i < 16; ++i ) ns.push_back( { i * 0.5 * beat, m[i], i % 4 == 0 ? 0.95f : 0.7f, i == 15 ? 3 * beat : 0.48 * beat } );
        return ns;
    }
    inline std::vector<Note> bassline( double bpm = 90 )
    {
        const double beat = 60.0 / bpm;
        const int    m[] = { 28, 28, 40, 31, 33, 33, 35, 38, 28, 28, 40, 43, 45, 43, 40, 38 };
        std::vector<Note> ns;
        for( int i = 0; i < 16; ++i ) ns.push_back( { i * 0.5 * beat, m[i], i % 2 == 0 ? 0.9f : 0.6f, 0.42 * beat } );
        return ns;
    }
}
