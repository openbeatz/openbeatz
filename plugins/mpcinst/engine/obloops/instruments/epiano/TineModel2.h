/*
 * Copyright (c) 2026 OpenBeatz contributors
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

// "Tine Model 2": a physical tine piano, simulated as it plays (no samples, no fitted envelopes).
//
// Per voice, 4x oversampled:
//   felt hammer   - a mass thrown at the tine; the contact force grows as (squeeze)^2.5 (felt),
//                   so a soft hit is a long, round push and a hard hit a short, bright one
//   tine          - its main mode plus the 2nd bending mode (6.27x, inharmonic), each with its
//                   own losses
//   tone bar      - a heavy second resonator a hair out of tune, coupled to the tine by a spring:
//                   the two trade energy, which gives the swell after the strike and the long ring
//   pickup        - the field of the magnet pole, (1 + u^2)^-q, with the tine tip resting off
//                   centre; the coil hears its rate of change. Bark (2nd harmonic) comes from the
//                   swing reaching into the curve, so it grows with touch and relaxes as the note
//                   fades, and in the bass the big swing folds the note into its octave
//   damper        - on key-up the felt adds losses to tine and tone bar
// The felt's thock and the key-up thup are the same as Tine Model's.
//
// Register settings come from a few anchor keys. A "voicing" holds one full set-up: voicing 0 is
// fitted to a Mark I (DI); voicings 1 and 2 ("Tine MK1", "Tine MK2") are voiced by ear and by
// measurement toward a polished, studio Mark I and a bright, punchy Mark II: even touch, a rounder
// strike, a two-stage key-up with a felt thump, a softer top and a little stereo.
// Plain C++17, no allocation or locks in render. Before any amp, cabinet or effects.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "obloops/instruments/epiano/ModelFeel.h"
#ifdef OBZ_BENCH
#include <cstdio>
#include <cstdlib>
#endif

namespace openbeat::epiano
{
    struct Tine2Anchor
    {
        float note, bias, swing, velExp, tineT60, barT60, q, gainDb;
        float bloomMs = 0.f;   // how long the strike takes to swell to full (0 = as struck)
        float touchComp = 0.f; // even touch here: 0.4 = soft and hard notes 40 % closer in level (bark unchanged); below 0 widens it
    };

    // A voicing: how one instrument is set up (register anchors, touch, key-up, tone, stereo).
    struct Tine2Voicing
    {
        Tine2Anchor anchors[6];
        int   numAnchors;
        float levelKeys[8], levelDb[8];
        float touchComp;   // added to every anchor's touchComp
        float chokeMs;     // damper, first stage: the felt chokes the tine this fast (time constant) ...
        float chokeTime;   // ... for this long (s), ...
        float tailMs;      // ... then the rest fades with this time constant (two-stage key-up)
        float relNoiseDb;  // key-up thump and felt noise (dB under the note's peak)
        float hfCutHz;     // gentle top roll-off (one pole), 0 = off
        float width;       // stereo: 0 = mono, 1 = the upper band fully decorrelated left/right
        float relFelt;     // key-up: felt noise (125..500 Hz) alongside the thump, 0 = none, 1 = as loud
    };

    class TineModel2Voice
    {
    public:
        // Voicings. 0 = Tine Model 2 (Mark I DI), 1 = Tine MK1, 2 = Tine MK2, 3 = Reed Model 2 (same physics with a reed pickup).
        static inline Tine2Voicing kVoicings[4] = {
            { { { 40.f, 0.50f, 2.50f, 1.50f, 13.0f, 6.0f, 1.50f, 0.f },
                { 60.f, 0.66f, 0.75f, 2.35f, 11.5f, 4.8f, 1.54f, 0.f },
                { 84.f, 0.48f, 0.26f, 2.88f, 9.8f, 6.7f, 1.50f, 0.f } },
              3,
              { 28.f, 36.f, 40.f, 48.f, 60.f, 72.f, 84.f, 96.f },
              { -11.1f, -7.3f, -3.2f, 3.3f, 8.7f, 14.4f, 16.5f, 17.7f },
              0.f, 90.f, 100.f, 90.f, -24.f, 0.f, 0.f, 0.f },
            // Tine MK1: fitted note by note and touch by touch to a real Mark-series DI recording (strike, overtones, touch, shimmer, key-up)
            { { { 34.f, 0.471f, 3.809f, 0.751f, 14.95f, 29.68f, 1.461f, 12.24f, 6.264f, -0.0979f },
                { 46.f, 0.2139f, 2.515f, 1.4f, 28.62f, 8.64f, 1.093f, -2.746f, 2.f, -0.3189f },
                { 58.f, 0.6153f, 1.35f, 1.89f, 13.5f, 6.565f, 3.044f, -8.405f, 6.25f, 0.0399f },
                { 70.f, 0.481f, 1.129f, 2.538f, 9.793f, 2.551f, 1.059f, -9.06f, 2.99f, 0.1905f },
                { 82.f, 0.6385f, 0.3519f, 1.193f, 8.72f, 9.534f, 1.117f, -3.616f, 0.386f, 0.1873f },
                { 97.f, 0.58f, 0.1189f, 3.584f, 8.486f, 7.554f, 1.65f, 5.994f, 0.5f, 0.37f } },
              6,
              { 28.f, 36.f, 40.f, 48.f, 60.f, 72.f, 84.f, 96.f },
              { -11.1f, -7.3f, -3.2f, 3.3f, 8.7f, 14.4f, 16.5f, 17.7f },
              0.f, 26.66f, 0.062f, 242.5f, -15.66f, 0.f, 0.6f, 2.857f },
            // Tine MK2: fitted the same way to a bright, punchy Mark II
            { { { 34.f, 0.5467f, 2.5f, 1.21f, 9.57f, 8.72f, 1.247f, 13.76f, 7.536f, -0.641f },
                { 46.f, 0.5175f, 2.718f, 1.758f, 10.49f, 4.041f, 1.333f, -1.053f, 2.142f, -0.7912f },
                { 58.f, 0.3843f, 1.633f, 1.902f, 14.35f, 13.66f, 3.455f, -8.28f, 5.28f, -0.6127f },
                { 70.f, 0.6123f, 2.674f, 2.785f, 11.82f, 9.956f, 1.48f, -16.22f, 0.6286f, -0.7813f },
                { 82.f, 1.065f, 0.7535f, 1.901f, 8.058f, 11.71f, 1.121f, -3.273f, 1.214f, -0.3299f },
                { 97.f, 0.72f, 0.2255f, 1.667f, 7.045f, 7.52f, 1.15f, -2.729f, 0.99f, 0.f } },
              6,
              { 28.f, 36.f, 40.f, 48.f, 60.f, 72.f, 84.f, 96.f },
              { -11.1f, -7.3f, -3.2f, 3.3f, 8.7f, 14.4f, 16.5f, 17.7f },
              0.f, 57.27f, 0.094f, 398.6f, -33.73f, 0.f, 0.6f, 0.5775f },
            // Reed Model 2: the same physics as a reed piano (reed + electrostatic pickup), fitted register by register to a 200-series reed piano (touch, H2/H3, fades, key-up)
            { { { 34.f, 0.4896f, 1.845f, 1.021f, 11.59f, 24.73f, 1.061f, 6.66f, 4.984f, 0.1997f },
                { 46.f, 0.0654f, 1.484f, 1.1f, 11.72f, 9.465f, 1.601f, 4.994f, 3.36f, -0.3317f },
                { 58.f, 0.9655f, 1.383f, 1.134f, 14.16f, 10.76f, 2.228f, -7.073f, 1.85f, -0.3179f },
                { 70.f, 0.2882f, 1.405f, 1.708f, 7.838f, 3.127f, 1.221f, -15.69f, 0.75f, 0.0273f },
                { 82.f, 1.034f, 0.4982f, 2.051f, 5.968f, 6.34f, 2.097f, -4.616f, 6.354f, 0.1073f },
                { 97.f, 0.768f, 0.2273f, 3.29f, 3.425f, 6.234f, 1.85f, 3.894f, 2.5f, 0.21f } },
              6,
              { 28.f, 36.f, 40.f, 48.f, 60.f, 72.f, 84.f, 96.f },
              { -11.1f, -7.3f, -3.2f, 3.3f, 8.7f, 14.4f, 16.5f, 17.7f },
              0.f, 21.75f, 0.0658f, 180.f, -27.52f, 0.f, 0.9f, 1.35f },
        };
        static inline float kBarDetune = 0.f, kMassRatio = 30.f, kCouple = 0.04f;
        static inline float kMode2Ratio = 6.267f, kMode2Part = 0.35f, kMode2T60 = 0.25f;
        static inline float kHamMass = 1.f, kHamK = 120.f, kHamExp = 2.5f;
        static inline float kOutGain = 0.3f;
        static inline float kBarkMove = 0.15f, kBarkSwing = 0.5f; // how far one doubling of Bark drive moves the tip (field widths)
        static inline float kThockLevel = 0.0025f, kReleaseLevel = 1.0f;
        // The strike, per voicing (Tine Model 2, MK1, MK2): where the tine's bending mode sits and how
        // much of it the hammer excites, the short bright ping of the next mode up (decays in about a
        // tenth of a second), the felt's low thud in the first few ms, and how slowly the strike may swell.
        static inline float kMode2RatioV[4] = { 6.267f, 7.12f, 7.43f, 6.5f };
        static inline float kMode2PartV[4]  = { 0.35f, 1.225f, 1.3f, 0.5f };
        static inline float kPingV[4]       = { 0.f, 0.02f, 0.0425f, 0.f };
        static inline float kPingT60V[4]    = { 0.12f, 0.145f, 0.12f, 0.12f };
        static inline float kPingRatio      = 2.8f; // the next bending mode, above the 2nd
        static inline float kThudV[4]       = { 0.f, 0.f, 1.1f, 0.5f };
        static inline float kThudHz = 140.f, kThudMs = 10.f;
        static inline float kBloomMaxV[4]   = { 100.f, 1.5f, 1.5f, 30.f };
        // How far the hardest hits move the tip's resting point (field widths, per register anchor;
        // 0 = not at all). Fitted so digging in barks the way the reference does instead of going hollow.
        static inline float kBiasVelA[4][6] = { {}, { 0.03f, -0.03f, 0.15f, 0.06f, -0.09f, 0.f }, { 0.06f, 0.27f, 0.12f, 0.f, -0.12f, 0.f }, {} };
        // Level keeps rising with touch to the very top: dB of extra range, rising evenly from velocity ~50
        // to the hardest hit (which stays where it was)
        static inline float kTopDbV[4]      = { 0.f, 3.f, 0.f, 0.f };
        // Rest the tine on the inner side of the pickup's null: the bark then rises steadily with touch
        // instead of dipping through a hollow spot on the way up. The value scales the soft-note bark
        // against the outer resting point (0.3 = about 10 dB cleaner; 0 = off)
        static inline float kInnerV[4]      = { 0.f, 0.4f, 0.3f, 0.3f };
        static inline float kHitSatV[4]     = { 0.f, 0.f, 0.f, 0.f }; // where the swing stops growing with touch (0 = never)
        // The pickup's 3rd harmonic (hollow, nasal, "honky"), trimmed per register anchor (dB at 3 x the
        // note) so the middle of the keyboard barks (2nd harmonic) the way the reference does.
        static inline float kH3DbA[4][6]    = { {}, { 0.f, -8.f, -8.f, -6.f, -3.f, 0.f }, { 0.f, -4.f, -5.f, -2.f, 0.f, 0.f }, {} };
        // Reed pickup: the reed swings through a slot in the charged plate, nearly centred, so its
        // field is close to symmetric about the reed's rest and odd harmonics (the reed's growl) lead.
        // How much of the even part (2nd-harmonic bark) is kept, per register anchor (1 = a tine pickup).
        static inline float kEvenA[4][6]    = { { 1.f, 1.f, 1.f, 1.f, 1.f, 1.f }, { 1.f, 1.f, 1.f, 1.f, 1.f, 1.f }, { 1.f, 1.f, 1.f, 1.f, 1.f, 1.f }, { 0.9656f, 0.004f, 0.14f, 0.304f, 0.98f, 0.7f } };
        static inline float kVaryV[4]       = { 0.f, 1.f, 1.f, 1.f }; // key-to-key regulation spread (0 = every key ideal)
        static inline float kVaryCents = 1.5f, kVaryT60 = 0.10f, kVaryBias = 0.015f, kVaryDb = 0.6f;
        static inline float kHitMakeupV[4]  = { 0.f, 0.f, 0.f, 0.f }; // how much of the lost level is given back (0..1)
        // Hard hits: the felt flattens and the tine can only swing so far, so the steady tone stops
        // getting brighter near the top of the touch range (the strike's ping still does).
        // A gentle two-pole roll-off from kHfTopHz, coming down to kHfTopHz * kHfDropV at full velocity.
        static inline float kHfTopHz = 16000.f, kHfVel0 = 0.55f;
        static inline float kHfDropV[4]     = { 1.f, 0.09f, 0.105f, 1.f };
        // Shimmer: on a real tine piano the low partials hold dead steady while the upper ones
        // (from about the 5th up) beat slowly, a few dB, as the tine's swing plane turns in front of
        // the pickup. The partials above kShimHarm x the note's pitch get a slow, per-key beating
        // of depth kShimV (0 = none).
        static inline float kShimV[4]       = { 0.f, 0.9f, 0.f, 0.f };
        static inline float kShimHarm = 7.f, kShimHz = 1.2f;

        static void warm() { log1pTable(); } // builds the field's table (call off the audio thread)
        void start( int Note, float Velocity, float SampleRate, const ModelFeel& Feel = ModelFeel{}, int Voicing = 0 )
        {
            feel = Feel;
#ifdef OBZ_BENCH
            static bool loaded = false;
            if( !loaded )
            { // bench only: voicing index and its numbers from the environment
                loaded = true;
                if( const char* f = std::getenv( "OBZ_TM2_FILE" ) )
                    if( FILE* fp = std::fopen( f, "rb" ) )
                    {
                        const char* sl = std::getenv( "OBZ_TM2_SLOT" );
                        std::fread( &kVoicings[sl ? std::clamp( std::atoi( sl ), 1, 3 ) : 1], sizeof( Tine2Voicing ), 1, fp ), std::fclose( fp );
                    }
            }
            if( const char* e = std::getenv( "OBZ_TM2_VC" ) ) Voicing = std::atoi( e );
            for( int k = 1; k <= 3; ++k )
            {
                char name[16];
                std::snprintf( name, sizeof( name ), "OBZ_STRIKE%d", k );
                if( const char* e = std::getenv( name ) )
                    std::sscanf( e, "%f,%f,%f,%f,%f,%f", &kMode2PartV[k], &kPingV[k], &kPingT60V[k], &kThudV[k], &kMode2RatioV[k], &kHfDropV[k] );
                std::snprintf( name, sizeof( name ), "OBZ_SAT%d", k );
                if( const char* e = std::getenv( name ) ) std::sscanf( e, "%f,%f", &kHitSatV[k], &kHitMakeupV[k] );
                std::snprintf( name, sizeof( name ), "OBZ_ODD%d", k );
                if( const char* e = std::getenv( name ) )
                    std::sscanf( e, "%f,%f,%f,%f,%f,%f", &kH3DbA[k][0], &kH3DbA[k][1], &kH3DbA[k][2], &kH3DbA[k][3], &kH3DbA[k][4], &kH3DbA[k][5] );
                std::snprintf( name, sizeof( name ), "OBZ_EVEN%d", k );
                if( const char* e = std::getenv( name ) )
                    std::sscanf( e, "%f,%f,%f,%f,%f,%f", &kEvenA[k][0], &kEvenA[k][1], &kEvenA[k][2], &kEvenA[k][3], &kEvenA[k][4], &kEvenA[k][5] );
                std::snprintf( name, sizeof( name ), "OBZ_INNER%d", k );
                if( const char* e = std::getenv( name ) ) std::sscanf( e, "%f", &kInnerV[k] );
                std::snprintf( name, sizeof( name ), "OBZ_TOP%d", k );
                if( const char* e = std::getenv( name ) ) std::sscanf( e, "%f", &kTopDbV[k] );
                std::snprintf( name, sizeof( name ), "OBZ_KU%d", k );
                if( const char* e = std::getenv( name ) )
                    std::sscanf( e, "%f,%f,%f,%f,%f", &kVoicings[k].chokeMs, &kVoicings[k].chokeTime, &kVoicings[k].tailMs, &kVoicings[k].relNoiseDb, &kVoicings[k].relFelt );
                std::snprintf( name, sizeof( name ), "OBZ_SHIM%d", k );
                if( const char* e = std::getenv( name ) ) std::sscanf( e, "%f,%f,%f", &kShimV[k], &kShimHarm, &kShimHz );
                std::snprintf( name, sizeof( name ), "OBZ_BV%d", k );
                if( const char* e = std::getenv( name ) )
                    std::sscanf( e, "%f,%f,%f,%f,%f,%f", &kBiasVelA[k][0], &kBiasVelA[k][1], &kBiasVelA[k][2], &kBiasVelA[k][3], &kBiasVelA[k][4], &kBiasVelA[k][5] );
            }
#endif
            vi   = std::clamp( Voicing, 0, 3 );
            vc   = &kVoicings[vi];
            fs   = SampleRate > 0 ? SampleRate : 48000.f;
            note = Note;
            vel  = std::clamp( Velocity, 0.f, 1.f );
            const Tine2Anchor a = anchor( *vc, (float)Note );

            const double f0 = 440.0 * std::pow( 2.0, ( Note - 69 ) / 12.0 );
            // (the spring to the tone bar raises the tine's mode by about sqrt(1 + couple (1 + 1/massRatio)):
            //  tune both a little flat so the note lands on pitch)
            // A real instrument is regulated key by key, never perfectly: each key gets its own small,
            // fixed offsets (tuning, decay, pickup position, level), so a chord sounds like several
            // tines rather than one copied sound.
            auto keyRand = [&]( uint32_t salt ) { uint32_t h = (uint32_t)Note * 2654435761u ^ salt * 2246822519u; h ^= h >> 15, h *= 2246822519u, h ^= h >> 13; return (float)( h & 0xFFFF ) / 32767.5f - 1.f; };
            const float vary = kVaryV[vi];
            keyCents = vary * kVaryCents * keyRand( 1 ), keyT60 = 1.f + vary * kVaryT60 * keyRand( 2 );
            keyBias = vary * kVaryBias * keyRand( 3 ), keyDb = vary * kVaryDb * keyRand( 4 );
            w1  = 2.0 * M_PI * f0 * std::pow( 2.0, keyCents / 1200.0 ) / std::sqrt( 1.0 + kCouple * ( 1.0 + 1.0 / kMassRatio ) );
            dt  = 1.0 / ( (double)fs * kOs );
            const double wb = w1 * ( 1.0 + kBarDetune ), w2 = w1 * kMode2RatioV[vi];
            kt = w1 * w1, kb = kMassRatio * wb * wb, kc = kCouple * kt, k2 = w2 * w2;
            const double decay = std::max( 0.05f, feel.decay );
            ct0 = 2.0 * 6.91 / ( a.tineT60 * keyT60 * std::pow( 2.0, -( Note - 60 ) / 24.0 ) / decay ), cb0 = 2.0 * kMassRatio * 6.91 / ( a.barT60 / decay );
            c2  = 2.0 * 6.91 / kMode2T60;
            ct = ct0, cb = cb0;
            m2 = kMode2PartV[vi] * std::min( 3.f, std::max( 0.f, feel.bell ) );
            if( w2 * dt > 1.2 ) m2 = 0.0; // above what the oversampled rate holds: leave the mode out

            // Bark = voicing the tine against its pickup: the tip's resting point moves away from where
            // the field's curve has no bend (no 2nd harmonic) toward where it bends hardest, so the
            // bark rises steadily. The level is kept as it was.
            q = a.q;
            const double nullU = 1.0 / std::sqrt( 2.0 * q + 1.0 );
            // Digging in pushes the tine's swing further to one side of the pickup: more bark (2nd
            // harmonic) rather than a hollow, honky (odd-harmonic) tone.
            const double biasHv = std::max( 0.0, ( (double)vel - 0.55 ) / 0.45 );
            const double d     = a.bias * ( 1.0 + keyBias ) + biasVel( vi, (float)Note ) * biasHv - nullU;
            const double dir   = d >= 0.0 ? 1.0 : -1.0;
            const double moved = std::max( 0.0, std::fabs( d ) + kBarkMove * ( std::log2( std::max( 0.05f, feel.drive ) ) ) );
            bias  = std::clamp( nullU + dir * moved, 0.02, 3.0 );
            if( kInnerV[vi] > 0.f && bias > nullU )
            {
                // the inner point with the wanted 2nd-harmonic-to-fundamental ratio for a small swing
                auto ratio = [&]( double u ) { return std::fabs( 1.0 - ( 2.0 * q + 1.0 ) * u * u ) / ( u * ( 1.0 + u * u ) ); };
                const double want = ratio( bias ) * kInnerV[vi];
                double lo = 1e-3, hi = nullU;
                for( int it = 0; it < 40; ++it ) { const double mid = 0.5 * ( lo + hi ); ( ratio( mid ) > want ? lo : hi ) = mid; }
                bias = 0.5 * ( lo + hi );
            }
            swing = a.swing * std::pow( (double)std::max( 0.05f, feel.drive ), (double)kBarkSwing );
            auto slope = [&]( double u ) { return std::fabs( 2.0 * q * u * std::pow( 1.0 + u * u, -q - 1.0 ) ); };
            gain  = kOutGain * std::pow( 10.f, ( a.gainDb + keyDb + levelDb( *vc, (float)Note ) ) / 20.f ) * (float)( slope( a.bias ) / std::max( 1e-6, slope( bias ) ) / std::pow( (double)std::max( 0.05f, feel.drive ), (double)kBarkSwing ) );
            x = v = xb = vb = y2 = v2 = 0.0;
            const double hit = 0.08 + std::pow( std::max( vel, 0.02f ), a.velExp );
            // Digging in: the felt flattens and the tine can only swing so far past the pickup, so the
            // hardest hits get louder and barkier without the swing running away into a thin, honky tone.
            const double sat  = kHitSatV[vi];
            const double hitT = sat > 0.0 ? hit / std::pow( 1.0 + std::pow( hit / sat, 4.0 ), 0.25 ) : hit;
            xh = -1e-3, vh = w1 * hitT;
            // even touch: soft and hard notes closer in level, the bark (set by the swing) unchanged
            gain *= (float)std::pow( hit / ( 0.08 + std::pow( 0.63, (double)a.velExp ) ), -(double)( a.touchComp + vc->touchComp ) );
            gain *= (float)std::pow( hit / hitT, (double)kHitMakeupV[vi] );
            if( kTopDbV[vi] != 0.f )
                gain *= std::pow( 10.f, kTopDbV[vi] * ( std::clamp( ( vel - 0.4f ) / 0.6f, 0.f, 1.f ) - 1.f ) / 20.f );
            const float bloomMs = std::min( a.bloomMs, kBloomMaxV[vi] );
            bloomK = bloomMs > 0.05f ? std::exp( -1.f / ( bloomMs * 0.001f * fs ) ) : 0.f;
            { // the strike's ping and the felt's thud (on top of the modelled tine; Bell scales the ping)
                const float h    = (float)hit;
                const float pf   = (float)f0 * kMode2RatioV[vi] * kPingRatio;
                const float hv = std::max( 0.f, ( vel - kHfVel0 ) / ( 1.f - kHfVel0 ) );
                hvK = vi > 0 ? 1.f - std::exp( -6.2831853f * std::min( 0.45f * fs, kHfTopHz * std::pow( kHfDropV[vi], hv ) ) / fs ) : 1.f;
                hvA = hvB = 0.f;
                pingAmp = pf < 0.45f * fs ? kPingV[vi] * gain * std::sqrt( h ) * std::min( 3.f, std::max( 0.f, feel.bell ) ) : 0.f;
                pingInc = 6.2831853f * pf / fs, pingPh = 0.f;
                kPing   = std::exp( -6.91f / ( kPingT60V[vi] * std::pow( 2.f, -( (float)Note - 60.f ) / 24.f ) * fs ) );
                thudAmp = kThudV[vi] * gain * 0.3f * std::pow( h, 0.3f );
                thudInc = 6.2831853f * kThudHz / fs, thudPh = 0.f;
                kThud   = std::exp( -1.f / ( kThudMs * 0.001f * fs ) );
            }
            bloom  = bloomK > 0.f ? 0.f : 1.f;
            hfK    = vc->hfCutHz > 0.f ? 1.f - std::exp( -6.2831853f * vc->hfCutHz / fs ) : 1.f;
            hfY    = 0.f;
            loK    = 1.f - std::exp( -6.2831853f * 250.f / fs );
            loY    = 0.f;
            std::fill( dly, dly + 32, 0.f );
            dlyPos = 0;
            dlyLen = 6 + ( Note * 37 ) % 19; // 0.13 .. 0.5 ms, different per key
            dlyLeft = ( Note & 1 ) != 0;
            hammerOn = true, contact = false;
            const double u0 = bias;
            even    = std::clamp( (double)perAnchor( kEvenA[vi], (float)Note ), 0.0, 1.0 );
            prevPhi = ( even < 1.0 ? even : 1.0 ) * std::pow( 1.0 + u0 * u0, -q ); // at rest only the even part is left
            lp = 0.0;

            // the felt's thock (low, a few ms) and its noise generator
            noiseAmp = feel.noise * kThockLevel * ( 0.15f + vel * vel );
            kNoise   = std::exp( -1.f / ( 0.004f * fs ) );
            bpF      = 2.f * std::sin( 3.14159265f * std::clamp( (float)f0 * 3.f, 300.f, 9000.f ) / fs );
            bpLow = bpBand = 0.f;
            rng   = 0x9E3779B9u ^ (uint32_t)( Note * 7919 );

            dcX = dcY = 0.f;
            dcK = std::exp( -6.2831853f * 20.f / fs );
            releasing = false, active = true;
            peakHeld = 0.f, thup = 0.f, quiet = 0;
            odd3.set( fs, (float)f0 * 3.f, 3.f, perAnchor( kH3DbA[vi], (float)Note ) );
            shim = kShimV[vi];
            if( shim > 0.f )
            {
                const float hz = std::min( (float)f0 * kShimHarm, 0.4f * fs );
                shimHp[0].set( fs, hz ), shimHp[1].set( fs, hz );
                // two slow beats per key, not in step with each other (golden ratio apart)
                const float h = (float)( ( Note * 2654435761u ) >> 16 & 0xffff ) / 65535.f;
                const float r1 = kShimHz * ( 0.6f + 1.2f * h ), r2 = r1 * 1.618f;
                shimC[0] = std::cos( 6.2831853f * r1 / fs ), shimS[0] = std::sin( 6.2831853f * r1 / fs );
                shimC[1] = std::cos( 6.2831853f * r2 / fs ), shimS[1] = std::sin( 6.2831853f * r2 / fs );
                shimX[0] = std::cos( 6.2831853f * h ), shimY[0] = std::sin( 6.2831853f * h );
                shimX[1] = std::cos( 4.f * h ), shimY[1] = std::sin( 4.f * h );
            }
            levelEnv = 0.f, levelK = std::exp( -1.f / ( 0.05f * fs ) );
        }

        // Key up: the damper felt lands on the tine and the tone bar.
        void release()
        {
            if( !active || releasing ) return;
            releasing = true;
            const float hi  = std::clamp( ( (float)note - 60.f ) / 48.f, -1.f, 1.f );
            const double rs  = std::max( 0.05f, feel.release ) * ( 1.0 - 0.45 * hi );
            const double tau = 0.001 * vc->chokeMs * rs;
            tailTau  = 0.001 * vc->tailMs * rs;
            chokeLeft = (int)( vc->chokeTime * rs * fs );
            ct = ct0 + 2.0 / tau, cb = cb0 + 2.0 * kMassRatio / tau;
            const float f0    = 440.f * std::pow( 2.f, ( (float)note - 69.f ) / 12.f );
            const float relDb = vc->relNoiseDb - 0.25f * std::max( 0.f, (float)note - 64.f );
            thup    = feel.noise * kReleaseLevel * peakHeld * std::pow( 10.f, relDb / 20.f );
            thupInc = 6.2831853f * std::min( f0 * 1.06f, 280.f ) / fs;
            thupPh  = 0.f;
            kThup   = std::exp( -1.f / ( 0.011f * fs ) );
            feltAmp = thup * vc->relFelt * 4.f;
            kFelt   = std::exp( -1.f / ( 0.035f * fs ) );
            feltF   = 2.f * std::sin( 3.14159265f * 260.f / fs );
            feltLow = feltBand = 0.f;
        }

        bool isActive() const { return active; }
        // How loud the voice is right now (a peak follower): picks which voice to give up when all are busy.
        float level() const { return levelEnv; }

        // Adds this voice's mono output into L and R.
        void render( float* L, float* R, int n )
        {
            if( !active ) return;
            if( releasing && chokeLeft > 0 && ( chokeLeft -= n ) <= 0 ) // damper: from the choke to the felt's slow tail
                ct = ct0 + 2.0 / tailTau, cb = cb0 + 2.0 * kMassRatio / tailTau;
            for( int k = 0; k < 2; ++k )
            { // keep the beat phasors on the unit circle
                const float r = 1.f / std::sqrt( shimX[k] * shimX[k] + shimY[k] * shimY[k] + 1e-12f );
                shimX[k] *= r, shimY[k] *= r;
            }
            for( int i = 0; i < n; ++i )
            {
                double acc = 0.0;
                for( int o = 0; o < kOs; ++o )
                {
                    const double xt = x + m2 * y2; // the tip, where hammer and pickup meet the tine
                    double F = 0.0;
                    if( hammerOn )
                    {
                        const double c = xh - xt;
                        if( c > 0.0 ) F = kHamK * kt * std::pow( c, (double)kHamExp ), contact = true;
                        else if( contact ) hammerOn = false; // bounced off
                    }
                    const double ax = -kt * x - ct * v - kc * ( x - xb ) + F;
                    const double ab = ( -kb * xb - cb * vb - kc * ( xb - x ) ) / kMassRatio;
                    const double a2 = -k2 * y2 - c2 * v2 + F * m2;
                    v += ax * dt, x += v * dt;
                    vb += ab * dt, xb += vb * dt;
                    v2 += a2 * dt, y2 += v2 * dt;
                    if( hammerOn ) vh -= F / kHamMass * dt, xh += vh * dt;
                    const double d   = ( x + m2 * y2 ) * swing;
                    const double u   = d + bias;
                    double       phi = field( u, q );
                    if( even < 1.0 )
                    { // keep the odd part about the rest point and only some of the even part
                        const double um = bias - d, pm = field( um, q );
                        phi = 0.5 * ( phi - pm ) + even * 0.5 * ( phi + pm );
                    }
                    const double e   = ( phi - prevPhi ) / ( dt * w1 ); // the coil: rate of change
                    prevPhi = phi;
                    lp += ( e - lp ) * 0.3;
                    acc += lp;
                }
                bloom = 1.f - ( 1.f - bloom ) * bloomK;
                float s = (float)( acc / kOs ) * gain * bloom;
                s = odd3.process( s );
                if( shim > 0.f )
                {
                    const float up = shimHp[1].process( shimHp[0].process( s ) );
                    for( int k = 0; k < 2; ++k )
                    { // slow rotating phasors
                        const float x2 = shimX[k] * shimC[k] - shimY[k] * shimS[k];
                        shimY[k] = shimX[k] * shimS[k] + shimY[k] * shimC[k], shimX[k] = x2;
                    }
                    s += up * shim * ( 0.65f * shimY[0] + 0.35f * shimY[1] );
                }
                if( hvK < 1.f ) hvA += ( s - hvA ) * hvK, hvB += ( hvA - hvB ) * hvK, s = hvB;
                if( pingAmp > 1e-7f ) s += pingAmp * std::sin( pingPh ), pingPh += pingInc, pingAmp *= kPing;
                if( thudAmp > 1e-7f ) s += thudAmp * std::sin( thudPh ), thudPh += thudInc, thudAmp *= kThud;

                // felt thock: band-passed noise, a few ms
                if( noiseAmp > 1e-7f )
                {
                    rng = rng * 1664525u + 1013904223u;
                    const float w = (float)( rng >> 9 ) / 4194304.f - 1.f;
                    bpLow += bpF * bpBand;
                    bpBand += bpF * ( w - bpLow - 1.2f * bpBand );
                    s += noiseAmp * bpBand;
                    noiseAmp *= kNoise;
                }
                if( feltAmp > 1e-7f )
                { // the damper felt's brush on key-up: low band-passed noise
                    rng = rng * 1664525u + 1013904223u;
                    const float w = (float)( rng >> 9 ) / 4194304.f - 1.f;
                    feltLow += feltF * feltBand;
                    feltBand += feltF * ( w - feltLow - 1.0f * feltBand );
                    s += feltAmp * feltBand;
                    feltAmp *= kFelt;
                }
                if( thup > 1e-7f )
                {
                    s += thup * std::sin( thupPh );
                    thupPh += thupInc, thup *= kThup;
                }
                // DC block (the field's resting value never reaches the coil, but rounding does)
                float y = s - dcX + dcK * dcY;
                dcX = s, dcY = y;
                hfY += ( y - hfY ) * hfK, y = hfY;
                if( vc->width > 0.f )
                { // stereo: the upper band reaches one side a fraction of a millisecond later
                    loY += ( y - loY ) * loK;
                    const float up = y - loY, late = dly[dlyPos];
                    dly[dlyPos] = up, dlyPos = ( dlyPos + 1 ) % dlyLen;
                    const float other = loY + up + vc->width * ( late - up );
                    if( dlyLeft ) L[i] += other, R[i] += y;
                    else L[i] += y, R[i] += other;
                }
                else L[i] += y, R[i] += y;

                const float a = std::fabs( y );
                if( !releasing ) peakHeld = std::max( peakHeld, a );
                levelEnv = std::max( a, levelEnv * levelK );
                quiet = a < 1e-5f ? quiet + 1 : 0;
            }
            if( releasing && quiet > (int)( 0.05f * fs ) && thup < 1e-6f && feltAmp < 1e-6f ) active = false;
        }

    private:
        static constexpr int kOs = 4;

        // The pickup's field (1 + u^2)^-q, worked out 8 times a sample for every voice: pow() there
        // was most of the MPC's time on fast playing. ln(1 + s) comes from a table (cubic Hermite
        // with exact slopes: smooth, so the coil's rate of change stays clean), then one exp.
        struct Log1pTable
        {
            static constexpr int    N = 4096;
            static constexpr double S = 64.0, H = S / N, InvH = N / S;
            double f[N + 1], d[N + 1];
            Log1pTable()
            {
                for( int i = 0; i <= N; ++i ) f[i] = std::log1p( i * H ), d[i] = H / ( 1.0 + i * H );
            }
        };
        static const Log1pTable& log1pTable()
        {
            static const Log1pTable t;
            return t;
        }
        static inline double field( double u, double q )
        {
            const double s = u * u;
            if( s >= Log1pTable::S ) return std::pow( 1.0 + s, -q );
            const auto&  T  = log1pTable();
            const double xi = s * Log1pTable::InvH;
            const int    i  = (int)xi;
            const double t  = xi - i, t2 = t * t, t3 = t2 * t;
            const double l  = ( 2 * t3 - 3 * t2 + 1 ) * T.f[i] + ( t3 - 2 * t2 + t ) * T.d[i] + ( -2 * t3 + 3 * t2 ) * T.f[i + 1] + ( t3 - t2 ) * T.d[i + 1];
            return std::exp( -q * l );
        }

        static float levelDb( const Tine2Voicing& V, float Note )
        {
            const float* K = V.levelKeys;
            const float* D = V.levelDb;
            if( Note <= K[0] ) return D[0];
            for( int i = 0; i < 7; ++i )
                if( Note <= K[i + 1] )
                    return D[i] + ( D[i + 1] - D[i] ) * ( Note - K[i] ) / ( K[i + 1] - K[i] );
            return D[7];
        }

        float biasVel( int Vi, float Note ) const { return perAnchor( kBiasVelA[Vi], Note ); }
        // A per-anchor table, in straight lines between the voicing's register anchors.
        float perAnchor( const float* B, float Note ) const
        {
            const auto* A = vc->anchors;
            const int   n = vc->numAnchors;
            if( Note <= A[0].note ) return B[0];
            if( Note >= A[n - 1].note ) return B[n - 1];
            int i = 0;
            while( i < n - 2 && Note > A[i + 1].note ) ++i;
            return B[i] + ( B[i + 1] - B[i] ) * ( Note - A[i].note ) / ( A[i + 1].note - A[i].note );
        }

        static Tine2Anchor anchor( const Tine2Voicing& V, float Note )
        {
            const auto* A = V.anchors;
            const int   n = V.numAnchors;
            if( Note <= A[0].note ) return A[0];
            if( Note >= A[n - 1].note ) return A[n - 1];
            int i = 0;
            while( i < n - 2 && Note > A[i + 1].note ) ++i;
            const float t = ( Note - A[i].note ) / ( A[i + 1].note - A[i].note );
            auto lin = [&]( float p, float r ) { return p + ( r - p ) * t; };
            auto lg  = [&]( float p, float r ) { return std::exp( std::log( p ) + ( std::log( r ) - std::log( p ) ) * t ); };
            return { Note, lin( A[i].bias, A[i + 1].bias ), lg( A[i].swing, A[i + 1].swing ), lin( A[i].velExp, A[i + 1].velExp ),
                     lg( A[i].tineT60, A[i + 1].tineT60 ), lg( A[i].barT60, A[i + 1].barT60 ), lin( A[i].q, A[i + 1].q ),
                     lin( A[i].gainDb, A[i + 1].gainDb ), lin( A[i].bloomMs, A[i + 1].bloomMs ),
                     lin( A[i].touchComp, A[i + 1].touchComp ) };
        }

        ModelFeel feel;
        const Tine2Voicing* vc{ &kVoicings[0] };
        double    tailTau{ 1 };
        int       chokeLeft{ 0 };
        float     bloom{ 1 }, bloomK{ 0 }, hfK{ 1 }, hfY{ 0 }, loK{ 0 }, loY{ 0 };
        float     dly[32]{};
        int       dlyPos{ 0 }, dlyLen{ 8 };
        bool      dlyLeft{ false };
        float     feltAmp{ 0 }, kFelt{ 0 }, feltF{ 0 }, feltLow{ 0 }, feltBand{ 0 };
        float     fs{ 48000 }, vel{ 0 };
        int       note{ 60 };
        double    w1{ 0 }, dt{ 0 }, kt{ 0 }, kb{ 0 }, kc{ 0 }, k2{ 0 }, ct0{ 0 }, cb0{ 0 }, ct{ 0 }, cb{ 0 }, c2{ 0 }, m2{ 0 };
        double    bias{ 0 }, q{ 1 }, swing{ 1 }, even{ 1 };
        double    x{ 0 }, v{ 0 }, xb{ 0 }, vb{ 0 }, y2{ 0 }, v2{ 0 }, xh{ 0 }, vh{ 0 }, prevPhi{ 0 }, lp{ 0 };
        bool      hammerOn{ false }, contact{ false };
        float     gain{ 1 };
        float     noiseAmp{ 0 }, kNoise{ 0 }, bpF{ 0 }, bpLow{ 0 }, bpBand{ 0 };
        uint32_t  rng{ 1 };
        float     thup{ 0 }, thupInc{ 0 }, thupPh{ 0 }, kThup{ 0 };
        float     dcX{ 0 }, dcY{ 0 }, dcK{ 0 };
        float     peakHeld{ 0 };
        float     pingAmp{ 0 }, pingInc{ 0 }, pingPh{ 0 }, kPing{ 0 }, thudAmp{ 0 }, thudInc{ 0 }, thudPh{ 0 }, kThud{ 0 };
        int       vi{ 0 };
        float     levelEnv{ 0 }, levelK{ 0.9995f };
        float     keyCents{ 0 }, keyT60{ 1 }, keyBias{ 0 }, keyDb{ 0 };
        struct Peak
        { // one peaking EQ band (off when its gain is 0 or it would sit above ~0.42 fs)
            float b0{ 1 }, b1{ 0 }, b2{ 0 }, a1{ 0 }, a2{ 0 }, z1{ 0 }, z2{ 0 };
            bool  on{ false };
            void  set( float Fs, float Hz, float Q, float Db )
            {
                z1 = z2 = 0.f;
                on = Db != 0.f && Hz < 0.42f * Fs;
                if( !on ) return;
                const float A = std::pow( 10.f, Db / 40.f ), w = 6.2831853f * Hz / Fs, al = std::sin( w ) / ( 2.f * Q ), c = std::cos( w );
                const float a0 = 1.f + al / A;
                b0 = ( 1.f + al * A ) / a0, b1 = -2.f * c / a0, b2 = ( 1.f - al * A ) / a0, a1 = -2.f * c / a0, a2 = ( 1.f - al / A ) / a0;
            }
            float process( float x )
            {
                if( !on ) return x;
                const float y = b0 * x + z1;
                z1 = b1 * x - a1 * y + z2, z2 = b2 * x - a2 * y;
                return y;
            }
        } odd3;
        struct HighPass
        { // 2nd-order Butterworth high-pass
            float b0{ 1 }, b1{ 0 }, b2{ 0 }, a1{ 0 }, a2{ 0 }, z1{ 0 }, z2{ 0 };
            void  set( float Fs, float Hz )
            {
                const float w = 6.2831853f * Hz / Fs, al = std::sin( w ) / 1.4142136f, c = std::cos( w ), a0 = 1.f + al;
                b0 = ( 1.f + c ) * 0.5f / a0, b1 = -( 1.f + c ) / a0, b2 = b0, a1 = -2.f * c / a0, a2 = ( 1.f - al ) / a0;
                z1 = z2 = 0.f;
            }
            float process( float x )
            {
                const float y = b0 * x + z1;
                z1 = b1 * x - a1 * y + z2, z2 = b2 * x - a2 * y;
                return y;
            }
        } shimHp[2];
        float     shim{ 0 }, shimC[2]{ 1, 1 }, shimS[2]{ 0, 0 }, shimX[2]{ 1, 1 }, shimY[2]{ 0, 0 };
        float     hvK{ 1 }, hvA{ 0 }, hvB{ 0 };
        int       quiet{ 0 };
        bool      releasing{ false }, active{ false };
    };
} // namespace openbeat::epiano
