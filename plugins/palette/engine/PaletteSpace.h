// OB Palette, SPACE module (green): Bucket, Tape, Verb, Splice, Reverse.
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// Knobs: Time, Amount (repeats, or wet/dry for Verb and Reverse), Drift (each its own instability).
// The module's Level only scales the wet signal, so the echoes can be balanced against the dry.
#pragma once

#include "PaletteDSP.h"

namespace obp
{
    class SpaceModule
    {
    public:
        enum Type { Bucket = 0, Tape, Verb, Splice, Reverse, kNumTypes };

        void prepare( float sampleRate, int /*maxBlock*/ )
        {
            fs = sampleRate;
            for( auto& d : dl ) d.prepare( (int)( 2.6f * fs ) );
            for( int i = 0; i < 8; ++i ) fdn[i].prepare( (int)( 0.32f * fs ) );
            for( int i = 0; i < 4; ++i ) inAp[i].prepare( (int)( 0.05f * fs ) );
            for( int c = 0; c < 2; ++c ) pre[c].prepare( (int)( 0.12f * fs ) );
            reset();
        }
        void reset()
        {
            for( auto& d : dl ) d.reset();
            for( auto& f : fdn ) f.reset();
            for( auto& a : inAp ) a.reset();
            for( auto& p : pre ) p.reset();
            for( auto& c : ch ) c = Ch{};
            for( auto& z : damp ) z = 0;
            for( auto& z : verbLen ) z = 0;
            curDelay = -1;
            segPos = 0, segLen = 0, segSpeed = 1, nextLen = 0;
            revAge[0] = revAge[1] = 1e9f, revStart[0] = revStart[1] = 0, revClock = 0, revOff[0] = revOff[1] = 0, speedS = 1;
            writes = 0;
            first = true;
        }

        // time, amount, drift 0..1, wetLevel = linear gain on the echoes. bpm for Splice subdivisions.
        void process( float* L, float* R, int n, int type, float time, float amount, float drift, float wetLevel, double bpm = 0,
                      bool sync = false )
        {
            if( n <= 0 ) return;
            if( type != curType ) { reset(); curType = type; }
            const int nn = first ? 0 : n;
            first        = false;
            rTime.set( clamp01( time ), nn ), rAmt.set( clamp01( amount ), nn ), rDrift.set( clamp01( drift ), nn ), rWet.set( wetLevel, nn );
            switch( type )
            {
                case Bucket: bucket( L, R, n, bpm, sync ); break;
                case Tape: tape( L, R, n, bpm, sync ); break;
                case Verb: verb( L, R, n ); break;
                case Splice: splice( L, R, n, bpm ); break;
                case Reverse: reverse( L, R, n, bpm, sync ); break;
                default: break;
            }
        }

        // tail length in seconds the host should keep running after silence
        static float tailSeconds() { return 14.f; }

    private:
        static float syncedSec( float t, double bpm, float minS, float maxS )
        {
            static const float beats[] = { 0.125f, 1.f / 6.f, 0.25f, 1.f / 3.f, 0.375f, 0.5f, 2.f / 3.f, 0.75f, 1.f, 1.5f, 2.f };
            const int   i = std::min( 10, (int)( t * 11.f ) );
            float       s = (float)( 60.0 / bpm ) * beats[i];
            while( s > maxS ) s *= 0.5f;
            while( s < minS ) s *= 2.f;
            return s;
        }

        // glide the delay time like a real delay when the knob moves (pitch bend on the repeats)
        float glideDelay( float target, float glideS )
        {
            if( curDelay < 0 ) curDelay = target;
            curDelay += ( target - curDelay ) * ( 1.f - std::exp( -1.f / ( glideS * fs ) ) );
            return curDelay;
        }

        // ---- Bucket: bucket-brigade analog delay. Longer = darker (the chip clocks slower). ----
        void bucket( float* L, float* R, int n, double bpm, bool sync )
        {
            const float t  = rTime.tgt, d = rDrift.tgt;
            const float sec = sync && bpm > 0 ? syncedSec( t, bpm, 0.03f, 0.75f ) : expMap( t, 0.028f, 0.65f );
            // 4096-stage BBD: bandwidth = clock / 2 = 4096 / (2 * delay) / 2, minus the filters' margin
            const float bw = clampf( 4096.f / ( 4.f * sec ) * 0.62f, 900.f, 9000.f ) * ( 1.f - 0.35f * d );
            for( auto& c : ch ) c.lp1.set( bw, fs ), c.lp2.set( bw * 1.25f, fs ), c.hp.set( 90.f, fs );
            wA.setRate( 0.45f, fs ), wB.setRate( 3.1f, fs );
            float* io[2] = { L, R };
            for( int i = 0; i < n; ++i )
            {
                const float a = rAmt.next(), wet = rWet.next();
                rTime.next(), rDrift.next();
                const float fbk  = a < 0.85f ? a * 0.95f / 0.85f : 0.95f + ( a - 0.85f ) * 0.55f; // self-oscillates at the top
                const float mod  = ( 0.00025f + 0.0028f * d ) * fs * wA.next() + 0.00008f * fs * ( 1.f + 3.f * d ) * wB.next();
                const float dlS  = glideDelay( sec * fs, 0.12f );
                for( int c = 0; c < 2; ++c )
                {
                    Ch&   s   = ch[c];
                    float rd  = dl[c].read( dlS + mod * ( c ? -1.f : 1.f ) );
                    rd        = s.lp2.lp( s.lp1.lp( rd ) );
                    // compander + chip saturation: soft, slightly fuzzy when pushed
                    float w   = softSat( rd * 1.1f ) / 1.1f;
                    float nz  = d * 0.0025f * rng.bi(); // clock hiss when worn
                    dl[c].push( s.hp.hp( io[c][i] * 0.9f + w * fbk ) + nz );
                    io[c][i] += w * wet;
                }
            }
        }

        // ---- Tape: worn tape echo. Wow, flutter, saturating repeats, self-oscillation at 100%. ----
        void tape( float* L, float* R, int n, double bpm, bool sync )
        {
            const float t   = rTime.tgt, d = rDrift.tgt;
            const float sec = sync && bpm > 0 ? syncedSec( t, bpm, 0.06f, 1.2f ) : expMap( t, 0.06f, 1.1f );
            const float lpHz = 5200.f - 3200.f * d;
            for( auto& c : ch ) c.lp1.set( lpHz, fs ), c.lp2.set( lpHz * 1.6f, fs ), c.hp.set( 140.f, fs );
            wA.setRate( 0.55f + 0.3f * d, fs ), wB.setRate( 7.5f, fs ), wC.setRate( 0.15f, fs );
            float* io[2] = { L, R };
            for( int i = 0; i < n; ++i )
            {
                const float a = rAmt.next(), wet = rWet.next();
                rTime.next(), rDrift.next();
                const float fbk  = a < 0.9f ? a * 0.92f / 0.9f : 0.92f + ( a - 0.9f ) * 1.2f;
                const float wow  = ( 0.0006f + 0.0045f * d ) * fs * wA.next();
                const float flut = ( 0.00006f + 0.00025f * d ) * fs * wB.next();
                const float dlS  = glideDelay( sec * fs, 0.35f ); // tape motor is slow to change speed
                // drop-outs: worn tape loses contact now and then
                if( d > 0.3f && dropLeft <= 0 && rng.uni() < ( d - 0.3f ) * 1.2f / fs ) dropLeft = (int)( ( 0.03f + 0.12f * rng.uni() ) * fs );
                float dropG = 1.f;
                if( dropLeft > 0 ) { --dropLeft; dropG = 0.25f; }
                dropS += ( dropG - dropS ) * 0.004f;
                for( int c = 0; c < 2; ++c )
                {
                    Ch&   s  = ch[c];
                    float rd = dl[c].read( dlS + wow + flut * ( c ? 0.7f : 1.f ) );
                    rd       = s.lp2.lp( s.lp1.lp( rd ) ) * dropS;
                    // tape saturation (asymmetric, compresses the loud repeats)
                    const float w = softSat( rd * 1.4f + 0.05f * rd * rd ) / 1.4f;
                    const float hiss = ( 0.0006f + 0.004f * d ) * rng.bi();
                    dl[c].push( s.hp.hp( io[c][i] + w * fbk ) + hiss );
                    io[c][i] += w * wet;
                }
            }
        }

        // ---- Verb: one knob morphs chamber -> room -> plate -> hall -> cloud. Amount = wet/dry. ----
        // 8-line feedback delay network with input diffusion, damping and modulated lines.
        void verb( float* L, float* R, int n )
        {
            const float t = rTime.tgt, d = rDrift.tgt;
            // five anchor voicings: size (line scale), decay (s), damping (Hz), pre-delay (ms), diffusion, mod
            struct V { float size, decay, damp, preMs, diff, mod; };
            static const V anchors[5] = {
                { 0.22f, 0.55f, 7000.f, 2.f, 0.55f, 0.1f },  // chamber
                { 0.42f, 1.1f, 6000.f, 6.f, 0.62f, 0.15f },  // room
                { 0.55f, 2.2f, 10000.f, 0.f, 0.75f, 0.2f },  // plate (bright, dense)
                { 0.85f, 3.8f, 5200.f, 22.f, 0.7f, 0.3f },   // hall
                { 1.0f, 14.f, 3800.f, 40.f, 0.78f, 0.6f },   // cloud (huge, sustaining)
            };
            const float pos = t * 4.f;
            const int   k   = std::min( 3, (int)pos );
            const float f   = pos - (float)k;
            const V& A = anchors[k];
            const V& B = anchors[k + 1];
            V v{ lerpf( A.size, B.size, f ), std::exp( lerpf( std::log( A.decay ), std::log( B.decay ), f ) ), expMap( f, A.damp, B.damp ),
                 lerpf( A.preMs, B.preMs, f ), lerpf( A.diff, B.diff, f ), lerpf( A.mod, B.mod, f ) };
            static const float base[8] = { 0.0297f, 0.0371f, 0.0411f, 0.0437f, 0.0533f, 0.0611f, 0.0673f, 0.0731f };
            static const float apLen[4] = { 0.0047f, 0.0036f, 0.0127f, 0.0093f };
            float len[8], g[8];
            for( int i = 0; i < 8; ++i )
            {
                const float want = base[i] * ( 0.35f + 3.3f * v.size ) * fs;
                if( verbLen[i] <= 0 ) verbLen[i] = want;
                len[i] = want;
                g[i]   = std::pow( 10.f, -3.f * len[i] / ( v.decay * fs ) ); // -60 dB after decay seconds
            }
            const float dampA = 1.f - std::exp( -kTwoPi * v.damp / fs );
            for( int i = 0; i < 4; ++i ) inAp[i].g = v.diff;
            const float preS = std::max( 1.f, v.preMs * 0.001f * fs );
            const float modDepth = ( v.mod + 1.6f * d ) * 0.0009f * fs;
            for( int i = 0; i < 8; ++i ) wv[i].setRate( 0.13f + 0.071f * (float)i, fs );
            const float outG = 0.6f * ( 2.f - t ); // small rooms are quieter: even them out
            float* io[2] = { L, R };
            for( int s = 0; s < n; ++s )
            {
                const float a = rAmt.next(), wet = rWet.next();
                rTime.next(), rDrift.next();
                pre[0].push( io[0][s] ), pre[1].push( io[1][s] );
                float inL = pre[0].read( preS ), inR = pre[1].read( preS );
                // input diffusion (mono-ish core, keeps stereo through injection)
                float m = 0.5f * ( inL + inR );
                for( int i = 0; i < 4; ++i ) m = inAp[i].process( m, apLen[i] * fs * ( 0.6f + 0.6f * v.size ) );
                const float side = 0.5f * ( inL - inR );
                float y[8];
                for( int i = 0; i < 8; ++i )
                {
                    const float md = modDepth * wv[i].next();
                    verbLen[i] += ( len[i] - verbLen[i] ) * 0.00012f; // size glides (~170 ms), no zipper
                    float       o  = fdn[i].read( verbLen[i] + md );
                    damp[i] += dampA * ( o - damp[i] );
                    y[i] = flushDenorm( damp[i] ) * g[i];
                }
                // Hadamard 8x8 mixing (fast, lossless)
                float h[8];
                for( int i = 0; i < 8; ++i ) h[i] = y[i];
                for( int len2 = 1; len2 < 8; len2 <<= 1 )
                    for( int i = 0; i < 8; i += 2 * len2 )
                        for( int j = i; j < i + len2; ++j )
                        {
                            const float u = h[j], w = h[j + len2];
                            h[j] = u + w, h[j + len2] = u - w;
                        }
                const float nrm = 0.35355339f; // 1/sqrt(8)
                for( int i = 0; i < 8; ++i )
                {
                    const float inj = m * 0.5f + ( ( i & 1 ) ? -side : side ) * 0.35f;
                    fdn[i].push( h[i] * nrm + inj );
                }
                float wl = ( y[0] + y[2] + y[4] + y[6] ) * outG;
                float wr = ( y[1] + y[3] + y[5] + y[7] ) * outG;
                // equal-power wet/dry, 100% wet at full
                const float gd = std::cos( a * kPi * 0.5f ), gw = std::sin( a * kPi * 0.5f );
                io[0][s] = io[0][s] * gd + wl * gw * wet;
                io[1][s] = io[1][s] * gd + wr * gw * wet;
            }
        }

        // ---- Splice: a loop-delay that cuts the delay line into pieces. Time = subdivision (grains
        // up to bar-long loops); new lengths land on the next cut, so moving Time edits the loop.
        // Amount = repeats (evolving at max). Drift = random double-speed loops + pitch wobble. ----
        void splice( float* L, float* R, int n, double bpm )
        {
            const float t = rTime.tgt, d = rDrift.tgt;
            float sec;
            if( bpm > 0 )
            {
                static const float beats[] = { 1.f / 32, 1.f / 24, 1.f / 16, 1.f / 12, 0.125f, 1.f / 6, 0.25f, 1.f / 3, 0.5f, 2.f / 3, 0.75f, 1.f, 1.5f, 2.f };
                const int i = std::min( 13, (int)( t * 14.f ) );
                sec         = (float)( 60.0 / bpm ) * beats[i];
                while( sec > 2.f ) sec *= 0.5f;
            }
            else sec = expMap( t, 0.02f, 1.6f );
            nextLen = std::max( 64.f, sec * fs );
            if( segLen <= 0 ) segLen = nextLen;
            wA.setRate( 1.3f, fs );
            const float fade = std::min( 0.004f * fs, segLen * 0.25f );
            float* io[2] = { L, R };
            for( int s = 0; s < n; ++s )
            {
                const float a = rAmt.next(), wet = rWet.next();
                rTime.next(), rDrift.next();
                if( segPos >= segLen )
                {
                    // a cut: pick up the new length and maybe a double-speed pass
                    segPos   = 0;
                    segLen   = nextLen;
                    segSpeed = ( d > 0.02f && rng.uni() < d * 0.45f ) ? 2.f : 1.f;
                    segStart = writes - (double)segLen;
                }
                const float fbk = a < 0.9f ? a * 0.9f / 0.9f : 0.9f + ( a - 0.9f ) * 0.9f;
                const float fadeL = std::min( 0.004f * fs, segLen * 0.25f );
                (void)fade;
                const float env = std::min( 1.f, std::min( segPos, segLen - segPos ) / std::max( 1.f, fadeL ) );
                const float wob = d * 0.0012f * fs * wA.next();
                double rp = std::fmod( (double)( segPos * segSpeed ), (double)segLen ) + segStart + wob;
                // stay inside what has been written
                if( rp > writes - 2 ) rp -= segLen;
                for( int c = 0; c < 2; ++c )
                {
                    const float rd = dl[c].readAbs( rp ) * env;
                    const float w  = softSat( rd );
                    dl[c].push( ch[c].hp.hp( io[c][s] + w * fbk ) );
                    io[c][s] += w * wet;
                }
                ++writes;
                segPos += 1.f;
            }
            for( auto& c : ch ) c.hp.set( 60.f, fs );
        }

        // ---- Reverse: backwards echoes. Time = speed / pitch: half speed (-1 oct) .. normal (centre)
        // .. double (+1 oct). Amount = wet/dry. Drift = pitch wobble on the repeats. ----
        void reverse( float* L, float* R, int n, double bpm, bool sync )
        {
            const float t = rTime.tgt, d = rDrift.tgt;
            float       tt = t;
            if( std::fabs( tt - 0.5f ) < 0.04f ) tt = 0.5f; // a notch at normal speed
            const float speed = std::pow( 2.f, ( tt - 0.5f ) * 2.f );
            const float grain = sync && bpm > 0 ? syncedSec( 0.55f, bpm, 0.25f, 0.8f ) * fs : 0.42f * fs;
            wA.setRate( 2.2f, fs );
            float* io[2] = { L, R };
            for( int s = 0; s < n; ++s )
            {
                const float a = rAmt.next(), wet = rWet.next();
                rTime.next(), rDrift.next();
                const float wob = 1.f + d * 0.03f * wA.next();
                speedS += ( speed - speedS ) * 0.0005f;
                // two heads half a grain apart; each restarts at the write head and runs backwards
                float ol = 0, orr = 0;
                for( int h = 0; h < 2; ++h )
                {
                    const float age = std::fmod( revClock + 0.5f * grain * (float)h, grain );
                    if( age < revAge[h] ) revStart[h] = writes, revOff[h] = 0; // wrapped: a new backwards grain
                    revAge[h] = age;
                    revOff[h] += speedS * wob; // integrate, so speed changes never jump the read head
                    const float  win = std::sin( kPi * age / grain ); // sine windows half a grain apart: ~flat power
                    const double rp  = revStart[h] - 1.0 - (double)revOff[h];
                    ol += dl[0].readAbs( rp ) * win, orr += dl[1].readAbs( rp ) * win;
                }
                revClock += 1.f;
                if( revClock >= grain * 2.f ) revClock -= grain * 2.f;
                // a few backwards repeats
                const float fbk = 0.35f * a;
                dl[0].push( io[0][s] + ol * fbk * 0.7f ), dl[1].push( io[1][s] + orr * fbk * 0.7f );
                ++writes;
                ol *= 0.72f, orr *= 0.72f;
                const float gd = std::cos( a * kPi * 0.5f ), gw = std::sin( a * kPi * 0.5f );
                io[0][s] = io[0][s] * gd + ol * gw * wet;
                io[1][s] = io[1][s] * gd + orr * gw * wet;
            }
        }

        struct Ch
        {
            OnePole lp1, lp2, hp;
        };
        Ch         ch[2];
        DelayLine  dl[2], fdn[8], pre[2];
        DiffuserAP inAp[4];
        float      damp[8]{}, verbLen[8]{};
        Wander     wA{ 5 }, wB{ 9 }, wC{ 13 };
        Wander     wv[8]{ Wander{ 31 }, Wander{ 37 }, Wander{ 41 }, Wander{ 43 }, Wander{ 47 }, Wander{ 53 }, Wander{ 59 }, Wander{ 61 } };
        Rng        rng{ 101 };
        float      curDelay{ -1 };
        int        dropLeft{ 0 };
        float      dropS{ 1 };
        // splice
        double     writes{ 0 }, segStart{ 0 };
        float      segPos{ 0 }, segLen{ 0 }, segSpeed{ 1 }, nextLen{ 0 };
        // reverse
        double     revStart[2]{};
        float      revAge[2]{}, revClock{ 0 }, revOff[2]{}, speedS{ 1 };
        Ramp       rTime, rAmt, rDrift, rWet;
        float      fs{ 48000 };
        int        curType{ -1 };
        bool       first{ true };
    };
} // namespace obp
