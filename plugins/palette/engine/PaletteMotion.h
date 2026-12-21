// OB Palette, MOTION module (yellow): Double, Vibrato, Phaser, Tremolo, Pitch.
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// Knobs: Rate (speed, or for Double the spacing, for Pitch the interval), Amount (depth / mix),
// Drift (each effect gets its own kind of instability).
#pragma once

#include "PaletteDSP.h"

namespace obp
{
    class MotionModule
    {
    public:
        enum Type { Double = 0, Vibrato, Phaser, Tremolo, Pitch, kNumTypes };

        void prepare( float sampleRate, int /*maxBlock*/ )
        {
            fs = sampleRate;
            for( auto& d : dl ) d.prepare( (int)( 0.25f * fs ) );
            for( auto& c : crush ) c.set( 5000.f, fs );
            reset();
        }
        void reset()
        {
            for( auto& d : dl ) d.reset();
            for( auto& c : ch )
                for( auto& a : c.ap ) a.z = 0;
            for( auto& c : crush ) c.reset();
            fb[0] = fb[1] = 0;
            lfo.ph = 0, lfoR = 0.f;
            jumpLeft = 0, jumpAmt = 0, jumpCur = 0;
            for( auto& p : pitchPh ) p = 0;
            holdL = holdR = 0, holdCnt = 0;
            first = true;
        }

        // rate, amount, drift 0..1; bpm > 0 and sync = lock the LFO effects to tempo
        void process( float* L, float* R, int n, int type, float rate, float amount, float drift, double bpm = 0, bool sync = false )
        {
            if( n <= 0 ) return;
            const int nn = first ? 0 : n;
            first        = false;
            rRate.set( clamp01( rate ), nn ), rAmt.set( clamp01( amount ), nn ), rDrift.set( clamp01( drift ), nn );
            switch( type )
            {
                case Double: doubler( L, R, n ); break;
                case Vibrato: vibrato( L, R, n, bpm, sync ); break;
                case Phaser: phaser( L, R, n, bpm, sync ); break;
                case Tremolo: tremolo( L, R, n, bpm, sync ); break;
                case Pitch: pitch( L, R, n ); break;
                default: break;
            }
        }

    private:
        // tempo-locked rates: knob picks a note value (1 bar .. 1/32)
        static float syncedHz( float rate, double bpm )
        {
            static const float beats[] = { 4.f, 2.f, 1.5f, 1.f, 0.75f, 2.f / 3.f, 0.5f, 1.f / 3.f, 0.375f, 0.25f, 1.f / 6.f, 0.125f };
            const int i = std::min( 11, (int)( rate * 12.f ) );
            return (float)( bpm / 60.0 ) / beats[i];
        }

        // ---- Double: two extra "takes" a few ms behind, each wandering in time and pitch ----
        void doubler( float* L, float* R, int n )
        {
            const float r = rRate.tgt, d = rDrift.tgt;
            const float baseMs = expMap( r, 9.f, 70.f ); // tight double .. slap
            wA.setRate( 0.7f, fs ), wB.setRate( 0.55f, fs );
            for( int i = 0; i < n; ++i )
            {
                const float a = rAmt.next();
                rRate.next(), rDrift.next();
                const float mono = 0.5f * ( L[i] + R[i] );
                dl[0].push( L[i] ), dl[1].push( R[i] );
                (void)mono;
                // random momentary pitch shifts (drift): a sudden lean of the delay, then back
                if( d > 0.01f )
                {
                    if( jumpLeft <= 0 && rng.uni() < d * d * 2.5f / fs ) { jumpLeft = (int)( ( 0.08f + 0.25f * rng.uni() ) * fs ), jumpAmt = rng.bi() * ( 0.6f + 2.4f * d ) * 0.001f * fs; }
                }
                float jt = 0.f;
                if( jumpLeft > 0 ) { --jumpLeft; jt = jumpAmt; }
                jumpCur += ( jt - jumpCur ) * 0.0015f;
                const float m1 = wA.next() * 0.0012f * fs, m2 = wB.next() * 0.0012f * fs;
                const float d1 = baseMs * 0.001f * fs + m1 + jumpCur;
                const float d2 = baseMs * 1.41f * 0.001f * fs + m2 - jumpCur * 0.7f;
                const float t1 = dl[0].read( d1 ), t2 = dl[1].read( d2 );
                // takes sit left and right of the original
                L[i] = L[i] + a * ( 0.85f * t1 - 0.15f * t2 ) * 0.9f;
                R[i] = R[i] + a * ( 0.85f * t2 - 0.15f * t1 ) * 0.9f;
                const float gk = 1.f / ( 1.f + 0.45f * a );
                L[i] *= gk, R[i] *= gk;
            }
        }

        // ---- Vibrato: pitch only (fully wet), sine with drift = wobbly shape + stereo spread ----
        void vibrato( float* L, float* R, int n, double bpm, bool sync )
        {
            const float r = rRate.tgt, d = rDrift.tgt;
            const float hz = sync && bpm > 0 ? syncedHz( r, bpm ) : expMap( r, 0.25f, 11.f );
            lfo.setRate( hz, fs ), wA.setRate( hz * 0.9f, fs ), wB.setRate( hz * 0.83f, fs );
            for( int i = 0; i < n; ++i )
            {
                const float a = rAmt.next();
                rRate.next(), rDrift.next();
                dl[0].push( L[i] ), dl[1].push( R[i] );
                const float p  = lfo.next();
                // keep the pitch swing musical at any speed: up to ~0.9 semitone peak
                const float maxDev = 0.052f * a * a + 0.004f * a;       // fractional pitch deviation
                const float depthS = std::min( maxDev / ( kTwoPi * hz ) * fs, 0.009f * fs );
                const float sL = lerpf( Lfo::sine( p ), wA.next(), d * 0.8f );
                const float sR = lerpf( Lfo::sine( p + 0.5f * d ), wB.next(), d * 0.8f );
                const float c  = depthS + 0.0015f * fs;
                L[i] = dl[0].read( c + depthS * sL );
                R[i] = dl[1].read( c + depthS * sR );
            }
        }

        // ---- Phaser: 2..12 all-pass stages (Amount), feedback, drift = wobbly sweep ----
        void phaser( float* L, float* R, int n, double bpm, bool sync )
        {
            const float r = rRate.tgt, d = rDrift.tgt, a = rAmt.tgt;
            const float hz = sync && bpm > 0 ? syncedHz( r, bpm ) : expMap( r, 0.04f, 7.f );
            lfo.setRate( hz, fs ), wA.setRate( std::max( 0.2f, hz * 1.7f ), fs );
            const float stagesF = 2.f + a * 10.f; // 2..12
            const int   s0      = std::min( 12, 2 * (int)( stagesF * 0.5f ) );
            const int   s1      = std::min( 12, s0 + 2 );
            const float frac    = clamp01( ( stagesF - (float)s0 ) * 0.5f );
            const float fbk     = 0.15f + 0.45f * a;
            float*      io[2]   = { L, R };
            for( int i = 0; i < n; ++i )
            {
                rAmt.next(), rRate.next(), rDrift.next();
                const float p = lfo.next();
                const float w = wA.next();
                for( int c = 0; c < 2; ++c )
                {
                    float sw = Lfo::tri( p + 0.25f * (float)c ) ; // classic triangle sweep
                    sw       = lerpf( sw, w, d * 0.7f );
                    // sweep notch frequencies exponentially, 180 Hz .. 3.2 kHz
                    const float hzAp = 180.f * std::pow( 17.8f, 0.5f + 0.5f * sw );
                    const float tn   = std::tan( kPi * std::min( hzAp, fs * 0.45f ) / fs );
                    const float ac   = ( tn - 1.f ) / ( tn + 1.f );
                    float       x    = io[c][i] + fb[c] * fbk;
                    float       o0 = x, o1 = x;
                    for( int k = 0; k < s1; ++k )
                    {
                        x = ch[c].ap[k].process( x, ac );
                        if( k + 1 == s0 ) o0 = x;
                        if( k + 1 == s1 ) o1 = x;
                    }
                    const float wet = lerpf( o0, o1, frac );
                    fb[c]           = softSat( wet );
                    io[c][i]        = 0.5f * ( io[c][i] + wet ) * 1.15f;
                }
            }
        }

        // ---- Tremolo: soft flutter at low Amount, square chop at full. Drift = uneven rate / depth ----
        void tremolo( float* L, float* R, int n, double bpm, bool sync )
        {
            const float r = rRate.tgt, d = rDrift.tgt;
            const float hz = sync && bpm > 0 ? syncedHz( r, bpm ) : expMap( r, 0.6f, 16.f );
            wA.setRate( 0.6f + hz * 0.25f, fs ), wB.setRate( hz * 0.6f + 0.3f, fs );
            for( int i = 0; i < n; ++i )
            {
                const float a = rAmt.next();
                rRate.next(), rDrift.next();
                const float rateVar = 1.f + d * 0.35f * wA.next();
                lfo.setRate( hz * rateVar, fs );
                const float p     = lfo.next();
                const float k     = 1.f + 22.f * a * a * a; // sine -> square
                const float shape = std::tanh( k * Lfo::sine( p ) ) / std::tanh( k );
                const float depth = std::min( 1.f, 0.15f + 0.95f * a ) * ( 1.f - d * 0.4f * ( 0.5f + 0.5f * wB.next() ) );
                const float g     = 1.f - depth * ( 0.5f + 0.5f * shape );
                const float comp  = 1.f / ( 1.f - 0.5f * depth ); // keep the average level
                L[i] *= g * std::min( comp, 1.6f ), R[i] *= g * std::min( comp, 1.6f );
            }
        }

        // ---- Pitch: -1 .. +1 octave (Rate, centre = none, snaps to semitones), Amount = mix ----
        // Three overlapping read heads with smooth windows (cleaner than two). Drift = lo-fi and unstable.
        void pitch( float* L, float* R, int n )
        {
            const float r    = rRate.tgt, d = rDrift.tgt;
            float       semi = std::round( ( r - 0.5f ) * 24.f );
            const float win  = 0.045f * fs; // window length
            wA.setRate( 3.f, fs ), wB.setRate( 0.4f, fs );
            crush[0].set( 12000.f - 9000.f * d, fs ), crush[1].set( 12000.f - 9000.f * d, fs );
            const int holdN = 1 + (int)( d * d * 5.f );
            for( int i = 0; i < n; ++i )
            {
                const float a = rAmt.next();
                rRate.next(), rDrift.next();
                dl[0].push( L[i] ), dl[1].push( R[i] );
                const float wob   = d * ( 0.35f * wA.next() + 0.6f * wB.next() );
                const float ratio = std::pow( 2.f, ( semi + wob ) / 12.f );
                const float inc   = ( 1.f - ratio ) / win; // phase step per sample
                float wl = 0, wr = 0;
                for( int h = 0; h < 3; ++h )
                {
                    float& ph = pitchPh[h];
                    if( h == 0 ) { ph += inc; ph -= std::floor( ph ); }
                    const float hp  = ph + (float)h / 3.f;
                    const float f   = hp - std::floor( hp );
                    const float dly = 2.f + f * win;
                    const float g   = 0.5f - 0.5f * std::cos( kTwoPi * f ); // Hann: 3 heads sum to 1.5
                    wl += g * dl[0].read( dly ), wr += g * dl[1].read( dly );
                }
                wl *= 1.f / 1.5f, wr *= 1.f / 1.5f;
                if( d > 0.02f )
                {
                    // lo-fi: sample-and-hold + gentle low-pass + a few bits less
                    if( ++holdCnt >= holdN ) { holdCnt = 0, holdL = wl, holdR = wr; }
                    const float q = 1.f / ( 2048.f - 1900.f * d );
                    wl = crush[0].lp( std::round( holdL / q ) * q ), wr = crush[1].lp( std::round( holdR / q ) * q );
                }
                // equal-power mix, 100% wet fully clockwise
                const float gd = std::cos( a * kPi * 0.5f ), gw = std::sin( a * kPi * 0.5f );
                L[i] = L[i] * gd + wl * gw, R[i] = R[i] * gd + wr * gw;
            }
        }

        struct Ch
        {
            Allpass1 ap[12];
        };
        Ch        ch[2];
        DelayLine dl[2];
        OnePole   crush[2];
        Lfo       lfo;
        Wander    wA{ 11 }, wB{ 23 };
        Rng       rng{ 77 };
        float     fb[2]{}, lfoR{ 0 };
        int       jumpLeft{ 0 };
        float     jumpAmt{ 0 }, jumpCur{ 0 };
        float     pitchPh[3]{};
        float     holdL{ 0 }, holdR{ 0 };
        int       holdCnt{ 0 };
        Ramp      rRate, rAmt, rDrift;
        float     fs{ 48000 };
        bool      first{ true };
    };
} // namespace obp
