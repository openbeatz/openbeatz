/*
 * Copyright (c) 2026 OpenBeatz contributors
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

// "Grand Model": a fully modelled electric grand (struck strings read by piezo pickups under the
// bridge), fitted key by key and touch by touch to measurements of a real one. No samples.
//
// Per voice:
//   felt hammer: contact over ~1-4 ms (harder = shorter), a soft "thump", and each partial's
//   level as measured (strike position, felt and pickup together); a harder hit is brighter
//   (felt stiffens), so upper partials grow faster than the fundamental with touch
//   -> two strings per note, a hair apart (slow beating, the "alive" shimmer of a piano)
//   -> stiff strings: partial n rings at n f0 sqrt(1 + B n^2), slightly sharp
//   -> each partial decays in two stages: a fast "prompt" part and a slow "aftersound" (the unison
//      strings and the two directions of vibration coupling through the bridge)
//   -> piezo pickups: flat; damper on key-up (the top keys have none, as on a real grand)
// Every parameter comes from kGrandKeys (one row per key), so touch is continuous: no layers.
//
// Plain C++17, no allocation or locks in render. Mono, before any amp, cabinet or effects.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace openbeat::epiano
{
    static constexpr int kGrandPartials = 12; // partials measured per key; higher ones are extrapolated

    struct GrandKeyParams
    {
        int   note;
        float B;       // string inharmonicity
        float gainDb;  // fundamental level at full touch (0.1 s after the strike)
        float p1Touch; // fundamental level follows touchDb (= 40 log10 velocity) times this
        float relHard[kGrandPartials];  // partial level vs the fundamental at full touch, dB
        float relTouch[kGrandPartials]; // ... change per touch dB (soft felt: fewer upper partials)
        float dE[kGrandPartials];       // prompt decay, dB/s
        float dL[kGrandPartials];       // aftersound decay, dB/s
        float af[kGrandPartials];       // aftersound level vs the prompt part at the strike, dB
    };

#include "obloops/instruments/epiano/GrandModelData.inc"

    class GrandModelVoice
    {
    public:
        static constexpr int kMaxPartials = 32;

        void start( int Note, float Velocity, float SampleRate )
        {
            fs   = SampleRate > 0 ? SampleRate : 48000.f;
            note = Note;
            vel  = std::clamp( Velocity, 0.f, 1.f );
            const GrandKeyParams& k = keyParams( Note );

            const float f0      = 440.f * std::pow( 2.f, ( (float)Note - 69.f ) / 12.f );
            const float touchDb = 40.f * std::log10( std::max( vel, 0.01f ) );
            const float p1Db    = k.gainDb + k.p1Touch * touchDb;
            const float detune  = kUnisonCents * ( 0.7f + 0.6f * hash01( Note ) ) / 1200.f * 0.6931472f; // ln(2)/1200 per cent
            const int   last    = kGrandPartials - 1;
            const float f12     = (float)kGrandPartials * f0 * std::sqrt( 1.f + k.B * (float)( kGrandPartials * kGrandPartials ) );
            // beyond the measured partials: continue the last ones' trend per octave
            const float tailSlope = ( k.relHard[last] - k.relHard[last - 4] ) / std::log2( (float)kGrandPartials / (float)( kGrandPartials - 4 ) );

            nPart = 0;
            for( int n = 1; n <= kMaxPartials; ++n )
            {
                const float fn = (float)n * f0 * std::sqrt( 1.f + k.B * (float)( n * n ) );
                if( fn > 0.45f * fs || fn > 18000.f ) break;
                const int   i   = std::min( n - 1, last );
                float rel = k.relHard[i] + k.relTouch[i] * touchDb;
                float dE = k.dE[i], dL = k.dL[i], af = k.af[i];
                if( n > kGrandPartials )
                {
                    rel += std::min( 0.f, tailSlope ) * std::log2( (float)n / (float)kGrandPartials ) - 3.f * std::log2( (float)n / (float)kGrandPartials );
                    dE *= fn / f12, dL *= fn / f12;
                }
                if( n > 1 ) rel = std::min( rel, 12.f );
                // level 0.1 s after the strike, taken back to the strike (prompt part)
                const float levDb = p1Db + rel - dE * 0.1f;
                if( levDb < p1Db - 70.f ) continue;
                Partial& p = part[nPart++];
                const float a = std::pow( 10.f, levDb / 20.f );
                p.a[0] = a, p.a[1] = a * std::pow( 10.f, af / 20.f );
                const float d[2] = { dE, dL };
                for( int s = 0; s < 2; ++s )
                {
                    const float r = std::pow( 10.f, std::min( -0.2f, d[s] ) / 20.f / fs );
                    const float w = 6.2831853f * fn * std::exp( ( s ? 0.5f : -0.5f ) * detune ) / fs;
                    p.cr[s] = r * std::cos( w ), p.ci[s] = r * std::sin( w );
                    p.zr[s] = 1.f, p.zi[s] = 0.f; // starts at rest: output is the sine part
                }
            }

            const float contact = ( 0.004f - 0.003f * vel ) * ( 1.f - 0.5f * std::clamp( ( (float)Note - 40.f ) / 50.f, 0.f, 1.f ) );
            kAtt    = std::exp( -1.f / ( contact * fs ) );
            att     = 0.f;

            thump   = kThumpLevel * std::pow( 10.f, p1Db / 20.f ) * ( 0.3f + vel );
            kThump  = std::exp( -1.f / ( 0.005f * fs ) );
            const float tHz = std::clamp( f0 * 2.f, 120.f, 900.f );
            tF      = 2.f * std::sin( 3.14159265f * tHz / fs );
            tLow = tBand = 0.f;
            rng     = 0x2545F491u ^ (uint32_t)( Note * 7919 );

            rel = 1.f, kRel = 1.f;
            releasing = false;
            active    = nPart > 0;
            renorm    = 0;
        }

        void release()
        {
            if( !active || releasing ) return;
            releasing = true;
            if( note >= kUndampedFrom ) return; // the top keys have no dampers
            const float hi = std::clamp( ( (float)note - 40.f ) / 48.f, 0.f, 1.f );
            kRel = std::exp( -1.f / ( ( 0.16f - 0.09f * hi ) * fs ) );
        }

        bool isActive() const { return active; }
        int  noteNumber() const { return note; }

        void render( float* L, float* R, int n )
        {
            if( !active ) return;
            for( int i = 0; i < n; ++i )
            {
                float s = 0.f;
                for( int j = 0; j < nPart; ++j )
                {
                    Partial& p = part[j];
                    for( int k = 0; k < 2; ++k )
                    {
                        const float zr = p.zr[k] * p.cr[k] - p.zi[k] * p.ci[k];
                        const float zi = p.zr[k] * p.ci[k] + p.zi[k] * p.cr[k];
                        p.zr[k] = zr, p.zi[k] = zi;
                        s += zi * p.a[k];
                    }
                }
                att = 1.f - ( 1.f - att ) * kAtt;
                const float env = att;

                rng = rng * 1664525u + 1013904223u;
                const float wn = ( (float)( rng >> 9 ) * ( 1.f / 4194304.f ) - 1.f ) * thump;
                thump *= kThump;
                tLow += tF * tBand;
                const float high = wn - tLow - 1.2f * tBand;
                tBand += tF * high;

                const float out = ( s * env + tLow ) * rel;
                if( releasing ) rel *= kRel;
                L[i] += out;
                R[i] += out;
            }
            // finished? (checked every 8 blocks)
            if( ++renorm >= 8 )
            {
                renorm = 0;
                float level = 0.f;
                for( int j = 0; j < nPart; ++j )
                    for( int k = 0; k < 2; ++k )
                        level = std::max( level, std::hypot( part[j].zr[k], part[j].zi[k] ) * part[j].a[k] );
                if( level * rel < 1e-6f ) active = false;
            }
            if( releasing && rel < 1e-4f ) active = false;
        }

        static inline float kUnisonCents = 0.5f;
        static inline float kThumpLevel  = 0.15f;
        static inline int   kUndampedFrom = 90;

    private:
        struct Partial
        {
            float a[2]{};   // prompt and aftersound amplitudes
            float cr[2]{}, ci[2]{}, zr[2]{}, zi[2]{};
        };
        static float hash01( int n )
        {
            uint32_t h = 0x9E3779B9u * (uint32_t)( n + 7 );
            h ^= h >> 15, h *= 0x2C1B3C6Du, h ^= h >> 12;
            return (float)( h & 0xFFFFFF ) / 16777216.f;
        }
        static const GrandKeyParams& keyParams( int Note )
        {
            constexpr int first = 21, count = (int)( sizeof( kGrandKeys ) / sizeof( kGrandKeys[0] ) );
            return kGrandKeys[std::clamp( Note - first, 0, count - 1 )];
        }

        Partial part[kMaxPartials];
        int     nPart{ 0 }, renorm{ 0 };
        float   fs{ 48000.f }, vel{ 0 };
        float   att{ 0 }, kAtt{ 1 };
        float   thump{ 0 }, kThump{ 1 }, tF{ 0 }, tLow{ 0 }, tBand{ 0 };
        uint32_t rng{ 1 };
        float   rel{ 1 }, kRel{ 1 };
        int     note{ 60 };
        bool    releasing{ false }, active{ false };
    };

} // namespace openbeat::epiano
