/*
 * Copyright (c) 2026 OpenBeatz contributors
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

// "Tine Model": a fully modelled tine electric piano (no samples), fitted key by key and touch by
// touch to measurements of a Mark I.
//
// Per voice:
//   hammer (felt contact, smooth onset; harder = shorter, plus a short felt "thock")
//   -> tine swing a(t): two-stage decay (quick early drop, then a long ring), plus the tone bar
//      ringing a hair apart and the tine's 2nd bending mode (~6.3x) on hard hits
//   -> magnetic pickup: field 1 / (1 + u^2), u = bias + swing (the tip rests off-centre by
//      "bias"; a hard hit swings across the field peak and folds the fundamental into the 2nd and
//      3rd harmonics: the bark, which relaxes as the note decays)
//   -> the coil hears the field's rate of change
//   -> pickup inductance + cable capacitance: a gentle resonant low-pass
// Every parameter comes from kTineKeys (one row per key), so touch is continuous: no layers.
//
// Plain C++17, no allocation or locks in render. Mono, before any amp, cabinet or effects.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "obloops/instruments/epiano/ModelFeel.h"

namespace openbeat::epiano
{
    struct TineKeyParams
    {
        int   note;
        float bias;     // pickup: tine tip offset from the field peak
        float gainDb;   // pickup output level for this key
        float a0max;    // swing at full touch (in pickup units)
        float lateDbps; // long ring, dB per second (of the swing)
        float dropHard; // quick early drop of the swing, dB, at full touch
        float dropSoft; // ... at the softest touch
        float lpHz;     // pickup + cable resonance
        float lpQ;
    };

#include "obloops/instruments/epiano/TineModelData.inc"

    class TineModelVoice
    {
    public:
        // Velocity 0..1 (continuous). Note 0..127. Feel: the panel knobs (defaults = as fitted).
        void start( int Note, float Velocity, float SampleRate, const ModelFeel& Feel = ModelFeel{} )
        {
            feel = Feel;
            fs   = SampleRate > 0 ? SampleRate : 48000.f;
            note = Note;
            vel  = std::clamp( Velocity, 0.f, 1.f );
            const TineKeyParams& k = keyParams( Note );

            const float f0 = 440.f * std::pow( 2.f, ( (float)Note - 69.f ) / 12.f );
            w0             = 6.2831853f * f0 / fs;
            pickNorm       = 1.f / ( 2.f * std::sin( 0.5f * std::min( w0, 3.f ) ) );
            bias           = k.bias;
            outGain        = std::pow( 10.f, k.gainDb / 20.f );

            // Touch: the strike swing follows velocity continuously. The softest recorded touch
            // (about 14 dB less swing than full) lands near velocity 0.25.
            swing0 = k.a0max * std::pow( std::max( vel, 0.02f ), kTouchExp );
            // Bark: swing further into the pickup's field (more folding into the 2nd and 3rd
            // harmonics), with the pickup's output scaled back so the level stays about the same.
            swing0 *= feel.drive;
            pickGain = outGain / feel.drive;

            // Two-stage decay of the swing.
            const float dropDb = k.dropSoft + ( k.dropHard - k.dropSoft ) * vel;
            const float early  = 1.f - std::pow( 10.f, -dropDb / 20.f );
            envLate            = 1.f - early;
            envEarly           = early;
            kLate              = std::pow( 10.f, k.lateDbps * feel.decay / 20.f / fs );
            kEarly             = std::exp( -1.f / ( kEarlyTime * fs ) );

            // Tone bar: rings a hair apart from the tine. Through the middle it is a faint shimmer;
            // from about E5 up it rings strongly too and the two beat slowly (0.5 Hz at G5 rising
            // to ~1.2 Hz at D7, as measured on a Mark VII; depth set between that instrument's
            // 13-30 dB swings and two Mark Is' near-none), the live, moving treble.
            const float tr = std::clamp( ( (float)Note - kBarTrebleFrom ) / 6.f, 0.f, 1.f );
            barAmp  = kBarLevel + ( kBarTrebleLevel - kBarLevel ) * tr;
            const float beatHz = 0.45f + 0.035f * std::max( 0.f, (float)Note - 79.f );
            barInc  = w0 * ( 1.f + kBarDetune * ( 1.f - tr ) ) + tr * 6.2831853f * beatHz / fs;
            barPh   = 6.2831853f * hash01( Note ); // where in the beat cycle the note starts
            // (relative to the tine: a little faster in the middle, the same up top)
            kBar    = std::pow( 10.f, k.lateDbps * feel.decay * 0.15f * ( 1.f - tr ) / 20.f / fs );
            envBar  = 1.f;

            // Bell: a chime two octaves up, rung with the tine (the pickup lifts it, as on the
            // classic model), off unless Bell is turned past the preset's setting.
            chimeInc = 4.f * w0;
            chimeAmp = ( feel.chime > 0.f && chimeInc < 2.6f ) ? feel.chime * 0.1f * ( 0.3f + 0.7f * vel ) : 0.f;
            kChime   = std::exp( -1.f / ( std::max( 0.005f, feel.chimeTime * std::exp2( -( (float)Note - 60.f ) / 30.f ) ) * fs ) );
            chimePh  = 0.f;

            // 2nd bending mode: the brief "clang" of a hard hit.
            modeInc = w0 * kModeRatio;
            // (a real tine's strike is a faint broadband tick, not a ringing chime: keep the mode
            //  small, and smaller up top where it would sit in the most sensitive range)
            modeAmp = ( modeInc < 2.6f ) ? feel.bell * kModeLevel * vel * vel * vel * ( 1.f - 0.8f * std::clamp( ( (float)Note - 64.f ) / 16.f, 0.f, 1.f ) ) : 0.f;
            kMode   = std::exp( -1.f / ( kModeTime * fs ) );
            modePh  = 0.f;

            // Hammer contact: the felt pushes the tine into motion over ~2.5 ms (soft) to ~0.6 ms (hard).
            kAtt = std::exp( -1.f / ( 0.5f * ( 0.0025f - 0.0019f * vel ) * fs ) );
            att  = 0.f, att2 = 0.f;

            // Strike: the felt's soft "thock" in the low and middle range, a faint, bright tick of
            // tine and hammer in the treble (measured: centred around 4-11 kHz, a few ms).
            noiseAmp = feel.noise * kThockLevel * ( 0.15f + vel * vel );
            kNoise   = std::exp( -1.f / ( 0.004f * fs ) );
            const float bpHz = std::clamp( std::max( f0 * 3.f, 4000.f * tr + ( 1.f - tr ) * f0 * 3.f ), 300.f, 9000.f );
            bpF = 2.f * std::sin( 3.14159265f * std::min( bpHz, 0.2f * fs ) / fs );
            bpLow = bpBand = 0.f;
            rng   = 0x9E3779B9u ^ (uint32_t)( Note * 7919 );

            // Pickup + cable resonance (TPT state-variable low-pass).
            lpG  = std::tan( 3.14159265f * std::min( k.lpHz, 0.45f * fs ) / fs );
            lpK  = 1.f / std::max( 0.3f, k.lpQ );
            lp1 = lp2 = 0.f;

            phase    = 0.f;
            prevPhi  = 1.f / ( 1.f + bias * bias );
            phiRest  = prevPhi;
            dcX = dcY = 0.f;
            dcK      = std::exp( -6.2831853f * 20.f / fs );
            rel      = 1.f;
            kRel     = 1.f;
            releasing = false;
            active    = true;
            peakHeld  = 0.f, thup = 0.f;
        }

        // Key up: the damper stops the tine (faster in the treble), with the felt's short, low
        // "thup" (measured on a Mark I: about 26 dB under the note's peak, quieter up top, pitched
        // at the note in the bass and around 280 Hz above middle C, gone in ~25 ms).
        void release()
        {
            if( !active || releasing ) return;
            releasing     = true;
            const float hi = std::clamp( ( (float)note - 60.f ) / 48.f, -1.f, 1.f );
            kRel          = std::exp( -1.f / ( 0.09f * feel.release * ( 1.f - 0.45f * hi ) * fs ) );
            const float f0 = 440.f * std::pow( 2.f, ( (float)note - 69.f ) / 12.f );
            const float relDb = -24.f - 0.25f * std::max( 0.f, (float)note - 64.f );
            thup   = feel.noise * kReleaseLevel * peakHeld * std::pow( 10.f, relDb / 20.f );
            thupInc = 6.2831853f * std::min( f0 * 1.06f, 280.f ) / fs;
            thupPh = 0.f;
            kThup  = std::exp( -1.f / ( 0.011f * fs ) );
        }

        bool isActive() const { return active; }

        // Adds this voice's mono output into L and R.
        void render( float* L, float* R, int n )
        {
            if( !active ) return;
            for( int i = 0; i < n; ++i )
            {
                // felt contact: a smooth (2nd-order) push into motion, no click at the start
                att += ( 1.f - att ) * ( 1.f - kAtt );
                att2 += ( att - att2 ) * ( 1.f - kAtt );
                const float sw = swing0 * ( envLate + envEarly ) * att2;
                envLate *= kLate;
                envEarly *= kEarly;
                envBar *= kBar;

                float x = sw * ( std::sin( phase ) + barAmp * envBar * std::sin( barPh ) ) / ( 1.f + barAmp );
                x += swing0 * att2 * modeAmp * std::sin( modePh );
                if( chimeAmp > 1e-7f )
                {
                    x += swing0 * att2 * chimeAmp * std::sin( chimePh );
                    chimeAmp *= kChime;
                    chimePh += chimeInc;
                    if( chimePh > 6.2831853f ) chimePh -= 6.2831853f;
                }
                modeAmp *= kMode;
                phase += w0;
                barPh += barInc;
                modePh += modeInc;
                if( phase > 6.2831853f ) phase -= 6.2831853f;
                if( barPh > 6.2831853f ) barPh -= 6.2831853f;
                if( modePh > 6.2831853f ) modePh -= 6.2831853f;

                // pickup field and its rate of change
                const float u   = bias + x;
                const float phi = 1.f / ( 1.f + u * u );
                float       y   = ( phi - prevPhi ) * pickNorm;
                prevPhi         = phi;

                // pickup + cable resonance
                const float a1 = 1.f / ( 1.f + lpG * ( lpG + lpK ) );
                const float v3 = y - lp2;
                const float v1 = a1 * lp1 + lpG * a1 * v3;
                const float v2 = lp2 + lpG * v1;
                lp1 = 2.f * v1 - lp1;
                lp2 = 2.f * v2 - lp2;
                y   = v2;

                // felt thock
                rng = rng * 1664525u + 1013904223u;
                const float wn = ( (float)( rng >> 9 ) * ( 1.f / 4194304.f ) - 1.f ) * noiseAmp;
                noiseAmp *= kNoise;
                bpLow += bpF * bpBand;
                const float high = wn - bpLow - 1.f * bpBand;
                bpBand += bpF * high;

                float s = ( y * pickGain + bpBand * swing0Norm() ) * rel;
                if( releasing ) rel *= kRel;
                if( !releasing && std::fabs( s ) > peakHeld ) peakHeld = std::fabs( s );
                if( thup > 1e-7f )
                {
                    s += thup * std::sin( thupPh );
                    thupPh += thupInc;
                    thup *= kThup;
                }
                // DC block
                const float hp = s - dcX + dcK * dcY;
                dcX = s, dcY = hp;
                L[i] += hp;
                R[i] += hp;
            }
            const float level = swing0 * ( envLate + envEarly ) * rel * pickGain;
            if( ( ( releasing && rel < 1e-4f ) || level < 1e-6f ) && thup < 1e-7f ) active = false;
        }

        int noteNumber() const { return note; }

        // Tunables (set once, shared by every voice; the fitting tools adjust these).
        static inline float kTouchExp   = 1.2f;
        static inline float kEarlyTime  = 0.12f;
        static inline float kBarLevel   = 0.06f;
        static inline float kBarDetune  = 0.0005f;
        static inline float kModeRatio  = 6.27f;
        static inline float kModeLevel  = 0.02f;
        static inline float kModeTime   = 0.03f;
        static inline float kThockLevel = 0.005f;
        static inline float kBarTrebleFrom  = 74.f;
        static inline float kBarTrebleLevel = 0.45f;
        static inline float kReleaseLevel   = 1.0f;

    private:
        static float hash01( int n )
        {
            uint32_t h = 0x9E3779B9u * (uint32_t)( n + 3 );
            h ^= h >> 15, h *= 0x2C1B3C6Du, h ^= h >> 12;
            return (float)( h & 0xFFFFFF ) / 16777216.f;
        }
        static const TineKeyParams& keyParams( int Note )
        {
            constexpr int first = 21, count = (int)( sizeof( kTineKeys ) / sizeof( kTineKeys[0] ) );
            return kTineKeys[std::clamp( Note - first, 0, count - 1 )];
        }
        float swing0Norm() const { return outGain * 0.25f; }

        float fs{ 48000.f }, w0{ 0 }, pickNorm{ 1 }, bias{ 0.6f }, outGain{ 1 }, pickGain{ 1 };
        ModelFeel feel;
        float swing0{ 0 }, envLate{ 0 }, envEarly{ 0 }, kLate{ 1 }, kEarly{ 1 };
        float barAmp{ 0 }, barInc{ 0 }, barPh{ 0 }, kBar{ 1 }, envBar{ 1 };
        float modeInc{ 0 }, modeAmp{ 0 }, kMode{ 1 }, modePh{ 0 };
        float chimeInc{ 0 }, chimeAmp{ 0 }, kChime{ 1 }, chimePh{ 0 };
        float att{ 0 }, att2{ 0 }, kAtt{ 1 };
        float noiseAmp{ 0 }, kNoise{ 1 }, bpF{ 0 }, bpLow{ 0 }, bpBand{ 0 };
        uint32_t rng{ 1 };
        float lpG{ 0 }, lpK{ 1 }, lp1{ 0 }, lp2{ 0 };
        float phase{ 0 }, prevPhi{ 0 }, phiRest{ 0 }, dcX{ 0 }, dcY{ 0 }, dcK{ 0 };
        float rel{ 1 }, kRel{ 1 };
        float peakHeld{ 0 }, thup{ 0 }, thupInc{ 0 }, thupPh{ 0 }, kThup{ 1 };
        int   note{ 60 };
        float vel{ 0 };
        bool  releasing{ false }, active{ false };
    };

} // namespace openbeat::epiano
