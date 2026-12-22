/*
 * Copyright (c) 2026 OpenBeatz contributors
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

// "Reed Model": a fully modelled reed electric piano (no samples), fitted key by key and touch by
// touch to measurements of a 200-series reed piano's line output.
//
// Per voice:
//   hammer (felt on steel: short contact, harder = shorter, plus a short felt "thock")
//   -> reed swing a(t): two-stage decay, plus the reed's 2nd bending mode (~6.3-6.8x) on hard hits
//   -> electrostatic pickup: the reed swings between the fingers of a charged plate. Toward the
//      plate the capacitance rises as 1 / (1 - u) (one-sided: the warm 2nd-harmonic bark); it
//      can't reach the plate (soft limit cp), and swinging the other way it leaves the fingers'
//      band (soft limit cn), where the plate stops seeing it.
//   -> the amplifier: coupling capacitors (2nd-order high-pass) and a resonant low-pass, the same
//      for every key
// Every parameter comes from kReedKeys (one row per key), and touch is continuous: no layers.
//
// Plain C++17, no allocation or locks in render. Mono, before any amp, cabinet or effects.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "obloops/instruments/epiano/ModelFeel.h"

namespace openbeat::epiano
{
    struct ReedKeyParams
    {
        int   note;
        float cp;       // plate: how close the reed can get (soft limit toward the plate)
        float cn;       // plate: width of the fingers' band (soft limit away from it)
        float gainDb;   // output level for this key
        float a0max;    // swing at full touch
        float touchExp; // swing = a0max * velocity^touchExp
        float lateDbps; // long ring, dB per second (of the swing)
        float dropHard; // quick early drop of the swing, dB, at full touch
        float dropSoft; // ... at the softest touch
    };

#include "obloops/instruments/epiano/ReedModelData.inc"

    class ReedModelVoice
    {
    public:
        // Velocity 0..1 (continuous). Note 0..127. Feel: the panel knobs (defaults = as fitted).
        void start( int Note, float Velocity, float SampleRate, const ModelFeel& Feel = ModelFeel{} )
        {
            feel = Feel;
            fs   = SampleRate > 0 ? SampleRate : 48000.f;
            note = Note;
            vel  = std::clamp( Velocity, 0.f, 1.f );
            const ReedKeyParams& k = keyParams( Note );

            const float f0 = 440.f * std::pow( 2.f, ( (float)Note - 69.f ) / 12.f );
            w0      = 6.2831853f * f0 / fs;
            cp      = k.cp;
            cn      = k.cn;
            outGain = std::pow( 10.f, k.gainDb / 20.f );
            swing0  = k.a0max * std::pow( std::max( vel, 0.02f ), k.touchExp );
            // Bark: the reed swings closer to the plate (more 2nd harmonic, the growl), with the
            // output scaled back so the level stays about the same.
            swing0 *= feel.drive;
            pickGain = outGain / feel.drive;

            const float dropDb = k.dropSoft + ( k.dropHard - k.dropSoft ) * vel;
            const float early  = 1.f - std::pow( 10.f, -dropDb / 20.f );
            envLate  = 1.f - early;
            envEarly = early;
            kLate    = std::pow( 10.f, k.lateDbps * feel.decay / 20.f / fs );
            kEarly   = std::exp( -1.f / ( kEarlyTime * fs ) );

            // 2nd bending mode of the reed (a cantilever with a solder tip mass): 6.3x in the bass,
            // up to 6.8x in the middle, back to 6.3x in the treble. A short "clang" on hard hits.
            const float mid = 1.f - std::clamp( std::fabs( (float)Note - 56.f ) / 20.f, 0.f, 1.f );
            modeInc = w0 * ( 6.3f + 0.5f * mid );
            modeAmp = ( modeInc < 2.6f ) ? feel.bell * kModeLevel * vel * vel : 0.f;
            kMode   = std::exp( -1.f / ( kModeTime * fs ) );
            modePh  = 0.f;

            // Bell: a chime an octave and a fifth up, off unless Bell is turned past the preset's setting.
            chimeInc = 3.f * w0;
            chimeAmp = ( feel.chime > 0.f && chimeInc < 2.6f ) ? feel.chime * 0.25f * ( 0.3f + 0.7f * vel ) : 0.f;
            kChime   = std::exp( -1.f / ( std::max( 0.005f, feel.chimeTime * std::exp2( -( (float)Note - 60.f ) / 30.f ) ) * fs ) );
            chimePh  = 0.f;

            // Hammer contact: felt on steel, ~1.5 ms soft to ~0.4 ms hard.
            kAtt = std::exp( -1.f / ( ( 0.0015f - 0.0011f * vel ) * fs ) );
            att  = 0.f;

            // Felt "thock": a short band of noise near 4x the note.
            noiseAmp = feel.noise * kThockLevel * ( 0.1f + vel * vel );
            kNoise   = std::exp( -1.f / ( 0.003f * fs ) );
            const float bpHz = std::clamp( f0 * 4.f, 200.f, 2500.f );
            bpF   = 2.f * std::sin( 3.14159265f * std::min( bpHz, 0.2f * fs ) / fs );
            bpLow = bpBand = 0.f;
            rng   = 0x85EBCA6Bu ^ (uint32_t)( Note * 7919 );

            // Amplifier: 2nd-order high-pass (coupling caps) then resonant low-pass (TPT SVFs).
            hpG = std::tan( 3.14159265f * std::min( kReedAmpHighPassHz, 0.45f * fs ) / fs );
            lpG = std::tan( 3.14159265f * std::min( kReedAmpLowPassHz, 0.45f * fs ) / fs );
            lpK = 1.f / std::max( 0.3f, kReedAmpLowPassQ );
            hp1 = hp2 = lp1 = lp2 = 0.f;

            phase = 0.f;
            rel = 1.f, kRel = 1.f;
            releasing = false;
            active    = true;
        }

        void release()
        {
            if( !active || releasing ) return;
            releasing      = true;
            const float hi = std::clamp( ( (float)note - 60.f ) / 48.f, -1.f, 1.f );
            kRel           = std::exp( -1.f / ( 0.07f * feel.release * ( 1.f - 0.4f * hi ) * fs ) );
        }

        bool isActive() const { return active; }
        int  noteNumber() const { return note; }

        // Adds this voice's mono output into L and R.
        void render( float* L, float* R, int n )
        {
            if( !active ) return;
            for( int i = 0; i < n; ++i )
            {
                att = 1.f - ( 1.f - att ) * kAtt;
                const float sw = swing0 * ( envLate + envEarly ) * att;
                envLate *= kLate;
                envEarly *= kEarly;
                float u = sw * std::sin( phase ) + swing0 * att * modeAmp * std::sin( modePh );
                if( chimeAmp > 1e-7f )
                {
                    u += swing0 * att * chimeAmp * std::sin( chimePh );
                    chimeAmp *= kChime;
                    chimePh += chimeInc;
                    if( chimePh > 6.2831853f ) chimePh -= 6.2831853f;
                }
                modeAmp *= kMode;
                phase += w0;
                modePh += modeInc;
                if( phase > 6.2831853f ) phase -= 6.2831853f;
                if( modePh > 6.2831853f ) modePh -= 6.2831853f;

                // the plate
                const float v = u > 0.f ? cp * std::tanh( u / cp ) : cn * std::tanh( u / cn );
                float       y = v / ( 1.f - v );

                // amplifier high-pass
                {
                    const float a1 = 1.f / ( 1.f + hpG * ( hpG + 1.41421356f ) );
                    const float v3 = y - hp2;
                    const float v1 = a1 * hp1 + hpG * a1 * v3;
                    const float v2 = hp2 + hpG * v1;
                    hp1 = 2.f * v1 - hp1;
                    hp2 = 2.f * v2 - hp2;
                    y   = y - 1.41421356f * v1 - v2;
                }
                // amplifier low-pass
                {
                    const float a1 = 1.f / ( 1.f + lpG * ( lpG + lpK ) );
                    const float v3 = y - lp2;
                    const float v1 = a1 * lp1 + lpG * a1 * v3;
                    const float v2 = lp2 + lpG * v1;
                    lp1 = 2.f * v1 - lp1;
                    lp2 = 2.f * v2 - lp2;
                    y   = v2;
                }

                rng = rng * 1664525u + 1013904223u;
                const float wn = ( (float)( rng >> 9 ) * ( 1.f / 4194304.f ) - 1.f ) * noiseAmp;
                noiseAmp *= kNoise;
                bpLow += bpF * bpBand;
                const float high = wn - bpLow - 1.f * bpBand;
                bpBand += bpF * high;

                const float s = ( y * pickGain + bpBand * outGain * 0.25f ) * rel;
                if( releasing ) rel *= kRel;
                L[i] += s;
                R[i] += s;
            }
            const float level = swing0 * ( envLate + envEarly ) * rel * pickGain;
            if( ( releasing && rel < 1e-4f ) || level < 1e-6f ) active = false;
        }

        static inline float kEarlyTime  = 0.10f;
        static inline float kModeLevel  = 0.03f;
        static inline float kModeTime   = 0.02f;
        static inline float kThockLevel = 0.03f;

    private:
        static const ReedKeyParams& keyParams( int Note )
        {
            constexpr int first = 21, count = (int)( sizeof( kReedKeys ) / sizeof( kReedKeys[0] ) );
            return kReedKeys[std::clamp( Note - first, 0, count - 1 )];
        }

        float fs{ 48000.f }, w0{ 0 }, cp{ 0.88f }, cn{ 0.6f }, outGain{ 1 }, pickGain{ 1 };
        ModelFeel feel;
        float swing0{ 0 }, envLate{ 0 }, envEarly{ 0 }, kLate{ 1 }, kEarly{ 1 };
        float modeInc{ 0 }, modeAmp{ 0 }, kMode{ 1 }, modePh{ 0 };
        float chimeInc{ 0 }, chimeAmp{ 0 }, kChime{ 1 }, chimePh{ 0 };
        float att{ 0 }, kAtt{ 1 };
        float noiseAmp{ 0 }, kNoise{ 1 }, bpF{ 0 }, bpLow{ 0 }, bpBand{ 0 };
        uint32_t rng{ 1 };
        float hpG{ 0 }, hp1{ 0 }, hp2{ 0 }, lpG{ 0 }, lpK{ 1 }, lp1{ 0 }, lp2{ 0 };
        float phase{ 0 }, rel{ 1 }, kRel{ 1 };
        int   note{ 60 };
        float vel{ 0 };
        bool  releasing{ false }, active{ false };
    };

} // namespace openbeat::epiano
