/*
 * Copyright (c) 2026 OpenBeatz contributors
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

// "Clav Model": a funk clav, simulated as it plays (no samples).
//
// How the real instrument works: each key pushes a rubber tip up into a steel string and holds the
// string against a metal anvil while the key is down. That end of the string is pinned by the tip;
// the far end sits on the bridge. Two magnetic pickups under the strings near the bridge hear the
// string's speed. On key-up the tip drops away, the string's full length (wrapped in yarn at the far
// end) is free for a moment and the yarn chokes it: the clav's key-off "pluck".
//
// Per voice:
//   string   - a travelling-wave loop (velocity waves) tuned to the note, with a loss filter (the
//              high overtones fade much faster than the fundamental) and two all-pass sections for
//              the steel's stiffness (upper partials run slightly sharp)
//   tip      - the strike is a smooth push of the string's end; its rise time is the rubber's
//              contact time: soft touch = long and round, hard touch = short and biting
//   tension  - a hard strike stretches the string, so the note starts a little sharp and settles
//              (and pressing on a held key bends it up, as on the real one)
//   pickups  - each pickup is a comb: it hears overtone n as sin(n pi p) of its position p along
//              the string, so the upper pickup (close to the bridge) is thin and bright, the lower
//              one rounder; both together, or both out of phase (thin, quacky)
//   key-up   - the tip leaves (a reverse push, a touch faster), the loop grows to the full string
//              length and the yarn adds heavy losses: a short, lower "plunk"
//   mute     - the damper slider: shorter, plunkier notes
// Plain C++17, no allocation or locks in render. Mono, before any amp or effects.

#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstring>

#include "obloops/instruments/epiano/ModelFeel.h"

namespace openbeat::epiano
{
    // The clav's own switches, shared by all voices (set from the panel, read every block).
    struct ClavControls
    {
        float pickup   = 0.5f; // 0 = lower pickup (warm), 0.5 = both, 0.75 = upper (bright), 1 = both out of phase (thin, quacky)
        float tone     = 0.5f; // 0 = soft (dark), 0.5 = plain, 1 = brilliant
        float mute     = 0.f;  // damper slider: 0 open, 1 fully muted
        float pressure = 0.f;  // pressing on held keys: bends up to kPressCents
        float tip      = 0.5f; // rubber tip hardness: 0 soft and round, 1 hard and biting (0.5 = fitted)
    };

    struct ClavAnchor
    {
        float note;
        float t60;     // fundamental's ring time, seconds
        float hfRatio; // T60 of the 10th overtone / T60 of the fundamental
        float stiff;   // all-pass coefficient (negative = upper partials sharp)
        float riseMs;  // rubber contact time at full touch, ms
        float gainDb;
    };

    class ClavModelVoice
    {
    public:
        static constexpr int kNumAnchors = 5;
        static inline ClavAnchor kAnchors[kNumAnchors] = {
            { 34.f, 15.00f, 0.592f, -0.85f, 0.030f, 0.f },
            { 54.f, 8.15f, 0.937f, -0.60f, 0.828f, 0.f },
            { 69.f, 5.32f, 0.467f, -0.40f, 0.239f, 0.f },
            { 79.f, 4.14f, 0.379f, -0.25f, 0.099f, 0.f },
            { 84.f, 4.37f, 1.000f, -0.20f, 0.462f, 0.f },
        };
        // Pickups sit at fixed distances from the bridge, so on shorter (higher) strings they are a larger
        // fraction of the string: p = (distance / C4's string length) * 2^((note-60)/(12*kLenOct)).
        static inline float kPU60 = 0.150f, kPL60 = 0.206f, kLenOct = 4.59f;
        static inline float kCoilHz     = 4587.f; // pickup coil + cable resonance (a 2-pole low-pass)
        static inline float kCoil2D     = 1.478f;  // second, damped section: the steep roll-off above the coil peak
        static inline float kCoilQ      = 0.4186f;
        static inline float kRelT60b    = 0.75f;  // the yarn's slower tail after kRelSplit seconds
        static inline float kRelSplit   = 0.05f;
        static inline float kSoftRise   = 3.5f;   // contact time multiplier at the softest touch
        static inline float kVelExp     = 1.25f;   // strike strength vs touch
        static inline float kTension    = 6.f;    // how sharp a full-touch strike starts, cents
        static inline float kPressCents = 35.f;
        static inline float kRelLen     = 1.0f;   // full string length / vibrating length
        static inline float kRelT60     = 0.10f;  // the yarn's choke, seconds (x Release)
        static inline float kRelLevel   = 0.13f;  // the tip leaving vs the strike
        static inline float kRelRise    = 0.6f;   // release push rise vs strike rise
        static inline float kOutPhaseLift = 1.0f; // out of phase cancels the lows: lift it back to about even
        // v0.3: the parts that make it sound alive
        static inline float kSnap      = 0.2818f;  // the hard rubber's first contact: a sharp kick to every overtone (dies fast: the snap)
        static inline float kSnapExp   = 2.0f;  // ... grows with touch
        static inline float kPolMix    = 0.06489f;  // the string's sideways swing, heard faintly by the pickups
        static inline float kPolExc    = 0.3f;  // ... how much of the strike goes sideways
        static inline float kPolCents  = 1.751f;  // ... its tuning offset (slow beating with the main swing)
        static inline float kPolT60    = 1.4f;  // ... its ring time vs the main one
        static inline float kSnarl     = 0.0f;  // the string snarling against the tip when you dig in (amplitude-dependent all-pass)
        static inline float kMuteLevel  = 0.8f;  // a fully muted strike: the felt takes this much of it
        static inline float kThwackHz   = 800.f; // ... its centre
        static inline float kThwackMs   = 19.58f;   // ... and how long it lasts
        static inline float kThwack     = 0.06041f; // the tip's click on the anvil
        static inline float kOutGain    = 0.5f;

        void start( int Note, float Velocity, float SampleRate, const ModelFeel& Feel, const ClavControls& Ctl )
        {
            feel = Feel;
            fs   = SampleRate > 0 ? SampleRate : 48000.f;
            note = Note;
            vel  = std::clamp( Velocity, 0.f, 1.f );
            a    = anchor( (float)Note );
            f0   = 440.0 * std::pow( 2.0, ( Note - 69 ) / 12.0 );

            std::memset( buf, 0, sizeof( buf ) );
            polMix = kPolMix;
            if( polMix > 0.f ) std::memset( buf2, 0, sizeof( buf2 ) );
            lp2 = 0.0, snX = snY = 0.0;
            polRatio = std::exp2( -kPolCents / 1200.0 );
            wp = 0;
            lpY = 0.0, ap1x = ap1y = ap2x = ap2y = 0.0;
            releasing = false, active = true, quiet = 0;
            relMix = 0.f;

            setupLoop( Ctl.mute, false );
            curLen = targetLen = 1.0;

            // the strike: a raised-cosine push (the derivative of a smooth step) of the string's end
            const float tipHard = std::exp2( ( 0.5f - Ctl.tip ) * 2.f ); // 0.5 = fitted, 1 = half the contact time
            const float rise    = a.riseMs * tipHard * ( 1.f + ( kSoftRise - 1.f ) * std::pow( 1.f - vel, 2.f ) );
            exLen = std::max( 2, (int)std::lround( rise * 1e-3f * fs ) );
            exPos = 0;
            exAmp = std::pow( std::max( vel, 0.02f ), kVelExp ) / exLen;
            exAmp *= 1.f - kMuteLevel * Ctl.mute; // the damper felt already rests on the string
            strikeAmp = exAmp * exLen;
            exSign = 1.f;
            snapAmp = kSnap * std::pow( std::max( vel, 0.02f ), kSnapExp ) * std::sqrt( 1.f / tipHard ) * ( 1.f - kMuteLevel * Ctl.mute );
            snapPos = 0;

            {
                const float fullRise = a.riseMs * tipHard * 1e-3f * fs;
                eRef = 1.0 / ( std::max( 2.f, fullRise ) * fs / f0 );
                snarl = kSnarl * feel.drive * std::max( 2.f, fullRise ) / 2.0; // 1 / (the loop's peak at full touch)
            }
            gain = kOutGain * std::pow( 10.f, a.gainDb / 20.f ) * std::sqrt( (float)( 261.6 / f0 ) );
            energy = 0.0;

            // thwack: the tip on the anvil, bright band-passed noise, ~2 ms
            noiseAmp = feel.noise * feel.bell * kThwack * vel * vel; // Bell: the tip's click on the anvil
            kNoise   = std::exp( -1.f / ( kThwackMs * 1e-3f * fs ) );
            bpF      = 2.f * std::sin( 3.14159265f * std::min( kThwackHz, 0.2f * fs ) / fs );
            bpLow = bpBand = 0.f;
            rng = 0x9E3779B9u ^ (uint32_t)( Note * 7919 );

            period = fs / f0;
            {
                const double sc = std::pow( 2.0, ( Note - 60 ) / ( 12.0 * kLenOct ) );
                pU = std::min( 0.5, kPU60 * sc ), pL = std::min( 0.5, kPL60 * sc );
            }
            coilF = 2.f * std::sin( 3.14159265f * std::min( kCoilHz, 0.2f * fs ) / fs ), coilD = 1.f / kCoilQ;
            coilLow = coilBand = coil2Low = coil2Band = 0.f, relCount = 0;
            aperture = 0.f, toneLp = 0.f, toneHp = 0.f, dcX = dcY = 0.f;
            dcK = std::exp( -6.2831853f * 20.f / fs );
            update( Ctl );
        }

        // The panel changed (pickup, tone, mute, pressure): picked up every block.
        void update( const ClavControls& Ctl )
        {
            ctl = Ctl;
            if( !releasing ) setupLoop( ctl.mute, false );
        }

        // Key up: the tip drops away from the string, the yarn chokes it.
        void release()
        {
            if( !active || releasing ) return;
            releasing = true;
            setupLoop( 1.f, true );
            targetLen = kRelLen;
            const int rl = std::max( 2, (int)std::lround( exLen * kRelRise ) );
            // the reverse push, scaled by how far the string still rings: a long-held, faded note plucks softer
            const float ring = std::min( 1.f, (float)std::sqrt( energy ) * 8.f + 0.15f );
            exAmp = feel.noise * kRelLevel * strikeAmp * ring / rl;
            exLen = rl, exPos = 0, exSign = -1.f;
        }

        bool isActive() const { return active; }

        // Adds this voice's mono output into L and R.
        void render( float* L, float* R, int n )
        {
            if( !active ) return;
            // pickup selector, one knob: lower -> both -> upper -> both out of phase, about even in level
            const float pu = std::clamp( ctl.pickup, 0.f, 1.f );
            float       wU, wL;
            if( pu < 0.5f ) wL = 1.f, wU = pu * 2.f;
            else if( pu < 0.75f ) wU = 1.f, wL = 1.f - ( pu - 0.5f ) * 4.f;
            else wU = 1.f, wL = -( pu - 0.75f ) * 4.f;
            {
                const float norm = 1.41421356f / std::sqrt( wU * wU + wL * wL ) * ( 1.f + kOutPhaseLift * std::max( 0.f, -wL ) );
                wU *= norm, wL *= norm;
            }
            const double press = std::exp2( ctl.pressure * kPressCents / 1200.0 );
            const float  apK   = 1.f - std::exp( -6.2831853f * 7000.f / fs );
            const float  toneF = 1.f - std::exp( -6.2831853f * ( 500.f + 6000.f * ctl.tone * ctl.tone ) / fs );
            const float  hpF   = 1.f - std::exp( -6.2831853f * ( 40.f + 260.f * std::max( 0.f, ctl.tone - 0.5f ) * 2.f ) / fs );
            const float  soft  = std::clamp( 1.f - 2.f * ctl.tone, 0.f, 1.f ), bril = std::clamp( 2.f * ctl.tone - 1.f, 0.f, 1.f );

            if( releasing && relCount >= 0 )
            {
                relCount += n;
                if( relCount > (int)( kRelSplit * fs ) ) relCount = -1, setupLoop( 1.f, true, true );
            }
            for( int i = 0; i < n; ++i )
            {
                curLen += ( targetLen - curLen ) * 0.004;
                const double tens = std::exp2( kTension * feel.drive / 1200.0 * std::min( 3.0, energy / eRef ) );
                const double D    = std::clamp( baseDelay * curLen / ( tens * press ), 4.0, (double)kBuf - 4.0 );

                double s = readFrac( D );
                // loss: gain per trip + one-pole low-pass (overtones fade faster)
                lpY = ( 1.0 - lpA ) * s + lpA * lpY;
                s   = g * lpY;
                // stiffness: two all-passes
                double y1 = apC * s + ap1x - apC * ap1y; ap1x = s, ap1y = y1;
                double y2 = apC * y1 + ap2x - apC * ap2y; ap2x = y1, ap2y = y2;
                s = y2;

                // snarl: an all-pass whose coefficient follows the swing (energy-neutral, adds overtones when loud)
                if( snarl > 0.0 )
                {
                    const double c  = std::clamp( snarl * s, -0.6, 0.6 );
                    const double ys = c * s + snX - c * snY;
                    snX = s, snY = ys, s = ys;
                }
                double ex = 0.0;
                if( exPos < exLen )
                {
                    const double ph = ( exPos + 0.5 ) / exLen;
                    ex = exSign * exAmp * ( 1.0 - std::cos( 6.283185307 * ph ) );
                    ++exPos;
                }
                if( snapPos < 2 ) ex += ( snapPos == 0 ? snapAmp : -snapAmp ), ++snapPos;
                s += ex;
                buf[wp] = (float)s;

                // the sideways swing: a second, plainer loop a hair out of tune
                double sh = 0.0;
                if( polMix > 0.f )
                {
                    sh = readFrac2( D * polRatio );
                    lp2 = ( 1.0 - lpA ) * sh + lpA * lp2;
                    sh  = g2 * lp2 + ex * kPolExc;
                    buf2[wp] = (float)sh;
                }

                // pickups: combs at their positions along the string
                const double N  = period * curLen / ( tens * press );
                double sU = s - readFrac( std::max( 0.5, N * pU ) );
                double sL = s - readFrac( std::max( 0.5, N * pL ) );
                if( polMix > 0.f )
                {
                    sU += polMix * ( sh - readFrac2( std::max( 0.5, N * pU ) ) );
                    sL += polMix * ( sh - readFrac2( std::max( 0.5, N * pL ) ) );
                }
                wp = ( wp + 1 ) & ( kBuf - 1 );

                float y = (float)( wU * sU + wL * sL );
                aperture += apK * ( y - aperture );
                // the coil and its cable: a resonant low-pass (the clav's honk, and why its top end is soft)
                coilLow += coilF * coilBand;
                coilBand += coilF * ( aperture - coilLow - coilD * coilBand );
                coil2Low += coilF * coil2Band;
                coil2Band += coilF * ( coilLow - coil2Low - kCoil2D * coil2Band );
                y = coil2Low;

                // tone switches: soft = low-pass, brilliant = cut the lows and lift the top
                toneLp += toneF * ( y - toneLp );
                toneHp += hpF * ( y - toneHp );
                y = soft > 0.f ? y + soft * ( toneLp - y ) : y + bril * ( ( y - toneHp ) * 1.4f - y );
                y *= gain;

                if( noiseAmp > 1e-7f )
                {
                    rng = rng * 1664525u + 1013904223u;
                    const float w = (float)( rng >> 9 ) / 4194304.f - 1.f;
                    bpLow += bpF * bpBand;
                    bpBand += bpF * ( w - bpLow - 0.9f * bpBand );
                    y += noiseAmp * bpBand;
                    noiseAmp *= kNoise;
                }

                const float o = y - dcX + dcK * dcY;
                dcX = y, dcY = o;
                L[i] += o, R[i] += o;

                energy += ( s * s - energy ) * 0.0005;
                quiet = std::fabs( o ) < 1e-5f ? quiet + 1 : 0;
            }
            if( ( releasing && quiet > (int)( 0.03f * fs ) ) || quiet > (int)( 2.0f * fs ) ) active = false;
        }

        // for tools: the loop delay the tuning asked for (samples)
        double loopDelay() const { return baseDelay; }

    private:
        static constexpr int kBuf = 8192;

        double readFrac( double D ) const { return lagrange( buf, D ); }
        double readFrac2( double D ) const { return lagrange( buf2, D ); }
        double lagrange( const float* b, double D ) const
        {
            // 3rd-order Lagrange, D samples back from the next write position
            const double pos = (double)wp - D;
            const int    i0  = (int)std::floor( pos );
            const double fr  = pos - i0;
            const float  x0 = b[( i0 - 1 ) & ( kBuf - 1 )], x1 = b[i0 & ( kBuf - 1 )], x2 = b[( i0 + 1 ) & ( kBuf - 1 )], x3 = b[( i0 + 2 ) & ( kBuf - 1 )];
            const double d = fr + 1.0; // Lagrange over points at -1,0,1,2 relative to i0
            const double c0 = -( d - 1 ) * ( d - 2 ) * ( d - 3 ) / 6.0, c1 = d * ( d - 2 ) * ( d - 3 ) / 2.0, c2 = -d * ( d - 1 ) * ( d - 3 ) / 2.0, c3 = d * ( d - 1 ) * ( d - 2 ) / 6.0;
            return c0 * x0 + c1 * x1 + c2 * x2 + c3 * x3;
        }

        // Loop filters for this note (and the mute / the yarn after key-up), tuned so the loop rings at f0.
        void setupLoop( float mute, bool yarn, bool tail = false )
        {
            const double P = fs / f0;
            double t60 = a.t60 / std::max( 0.05f, feel.decay ), hf = a.hfRatio;
            if( yarn ) t60 = ( tail ? kRelT60b : kRelT60 ) * std::max( 0.05f, feel.release ), hf = 0.3;
            else
            {
                t60 *= 1.0 - 0.85 * mute;
                hf  *= 1.0 - 0.6 * mute;
            }
            g = std::pow( 10.0, -3.0 * P / ( t60 * fs ) );
            // one-pole a: loss at the 10th overtone per trip should be 10^(-3 P/(t60*hf*fs)) / g
            const double want = std::pow( 10.0, -3.0 * P / ( t60 * hf * fs ) ) / g;
            const double w10  = std::min( 3.0, 2.0 * M_PI * 10.0 * f0 / fs );
            double lo = 0.0, hi = 0.99;
            for( int k = 0; k < 40; ++k )
            {
                const double m   = 0.5 * ( lo + hi );
                const double mag = ( 1.0 - m ) / std::abs( std::complex<double>( 1.0 - m * std::cos( w10 ), m * std::sin( w10 ) ) );
                if( mag > want ) lo = m; else hi = m;
            }
            lpA = 0.5 * ( lo + hi );
            apC = a.stiff;
            // tuning: subtract the filters' phase delay at f0 from the loop
            const double w = 2.0 * M_PI * f0 / fs;
            const std::complex<double> z1 = std::polar( 1.0, -w );
            const std::complex<double> Hlp = ( 1.0 - lpA ) / ( 1.0 - lpA * z1 );
            const std::complex<double> Hap = ( apC + z1 ) / ( 1.0 + apC * z1 );
            double ph = std::arg( Hlp ) + 2.0 * std::arg( Hap );
            const double filtDelay = -ph / w;
            if( !yarn ) baseDelay = P - filtDelay;
            g /= std::abs( Hlp ); // the low-pass's own loss at f0 is already part of the fade
            g2 = std::pow( g, 1.0 / kPolT60 ); // the sideways swing rings kPolT60 x as long
        }

        static ClavAnchor anchor( float Note )
        {
            const auto& A = kAnchors;
            const int   n = kNumAnchors;
            if( Note <= A[0].note ) return A[0];
            if( Note >= A[n - 1].note ) return A[n - 1];
            int i = 0;
            while( i < n - 2 && Note > A[i + 1].note ) ++i;
            const float t = ( Note - A[i].note ) / ( A[i + 1].note - A[i].note );
            auto lin = [&]( float p, float r ) { return p + ( r - p ) * t; };
            auto lg  = [&]( float p, float r ) { return std::exp( std::log( p ) + ( std::log( r ) - std::log( p ) ) * t ); };
            return { Note, lg( A[i].t60, A[i + 1].t60 ), lg( A[i].hfRatio, A[i + 1].hfRatio ), lin( A[i].stiff, A[i + 1].stiff ),
                     lg( A[i].riseMs, A[i + 1].riseMs ), lin( A[i].gainDb, A[i + 1].gainDb ) };
        }

        ModelFeel    feel;
        ClavControls ctl;
        ClavAnchor   a{};
        float        fs{ 48000 }, vel{ 0 };
        int          note{ 60 };
        double       f0{ 261.6 };
        float        buf[kBuf]{}, buf2[kBuf]{};
        double       lp2{ 0 }, g2{ 0.999 }, polRatio{ 1 }, snarl{ 0 }, snX{ 0 }, snY{ 0 };
        float        polMix{ 0 }, snapAmp{ 0 };
        int          snapPos{ 2 };
        int          wp{ 0 };
        double       g{ 0.999 }, lpA{ 0.1 }, apC{ 0 }, baseDelay{ 100 }, curLen{ 1 }, targetLen{ 1 };
        double       lpY{ 0 }, ap1x{ 0 }, ap1y{ 0 }, ap2x{ 0 }, ap2y{ 0 };
        double       energy{ 0 }, eRef{ 1 }, period{ 100 }, pU{ 0.1 }, pL{ 0.25 };
        float        coilLow{ 0 }, coilBand{ 0 }, coil2Low{ 0 }, coil2Band{ 0 }, coilF{ 0.4f }, coilD{ 0.8f };
        int          relCount{ 0 };
        int          exLen{ 2 }, exPos{ 0 };
        float        exAmp{ 0 }, exSign{ 1 }, strikeAmp{ 0 };
        float        gain{ 1 };
        float        noiseAmp{ 0 }, kNoise{ 0 }, bpF{ 0 }, bpLow{ 0 }, bpBand{ 0 };
        uint32_t     rng{ 1 };
        float        aperture{ 0 }, toneLp{ 0 }, toneHp{ 0 }, dcX{ 0 }, dcY{ 0 }, dcK{ 0 };
        float        relMix{ 0 };
        int          quiet{ 0 };
        bool         releasing{ false }, active{ false };
    };
} // namespace openbeat::epiano
