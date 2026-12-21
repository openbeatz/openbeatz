// OB Palette, TEXTURE module (blue): Filter, Squash, Cassette, Warp, Static.
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// One knob: Amount. Filter also has a Style (low-pass, tilt, high-pass).
#pragma once

#include "PaletteDSP.h"
#include "../../common/OBZTube.h"

namespace obp
{
    class TextureModule
    {
    public:
        enum Type { Filter = 0, Squash, Cassette, Warp, Static, kNumTypes };
        enum Style { LowPass = 0, TiltStyle, HighPass };

        void prepare( float sampleRate, int /*maxBlock*/ )
        {
            fs = sampleRate;
            for( int c = 0; c < 2; ++c )
            {
                dl[c].prepare( (int)( 0.6f * fs ) );
                ch[c].tilt.prepare( fs );
                ch[c].os.prepare(), ch[c].osLp.set( 9000.f, fs * 4.f ), ch[c].dc.set( 12.f, fs );
            }
            env.set( 0.003f, 0.09f, fs );
            reset();
        }
        void reset()
        {
            for( auto& d : dl ) d.reset();
            for( auto& c : ch ) { c.svf.reset(), c.svf2.reset(), c.lp1.reset(), c.lp2.reset(), c.hp.reset(), c.tilt.reset(), c.tel1.reset(), c.tel2.reset(), c.osLp.reset(), c.dc.reset(), c.os.reset(), c.hold = 0; }
            env.reset();
            gain = 1, warpDelay = -1, warpSpeed = 1, warpLeft = 0, warpCountdown = 0;
            crackle = 0, burstLeft = 0, buzzPh = 0, dropLeft = 0, dropG = 1, holdCnt = 0;
            first = true;
        }

        void process( float* L, float* R, int n, int type, float amount, int style = LowPass )
        {
            if( n <= 0 ) return;
            if( type != curType ) { reset(); curType = type; }
            const int nn = first ? 0 : n;
            first        = false;
            rAmt.set( clamp01( amount ), nn );
            switch( type )
            {
                case Filter: filter( L, R, n, style ); break;
                case Squash: squash( L, R, n ); break;
                case Cassette: cassette( L, R, n ); break;
                case Warp: warp( L, R, n ); break;
                case Static: stat( L, R, n ); break;
                default: break;
            }
        }

    private:
        // ---- Filter: Amount = cutoff. LP: closes down, HP: thins out, Tilt: dark <-> bright ----
        void filter( float* L, float* R, int n, int style )
        {
            float* io[2] = { L, R };
            for( int i = 0; i < n; ++i )
            {
                const float a = rAmt.next();
                if( ( i & 15 ) == 0 )
                {
                    for( auto& c : ch )
                    {
                        if( style == LowPass ) c.svf.set( expMap( a, 90.f, 20000.f ), 0.9f, fs );
                        else if( style == HighPass ) c.svf.set( expMap( a, 20.f, 7000.f ), 0.9f, fs );
                        else c.tilt.setTilt( a * 2.f - 1.f, 14.f );
                    }
                }
                for( int c = 0; c < 2; ++c )
                {
                    if( style == TiltStyle ) { io[c][i] = ch[c].tilt.process( io[c][i] ); continue; }
                    ch[c].svf.tick( io[c][i] );
                    io[c][i] = style == LowPass ? ch[c].svf.lp : ch[c].svf.hp;
                }
            }
        }

        // ---- Squash: heavy compressor slammed into an overdrive ----
        void squash( float* L, float* R, int n )
        {
            const float a = rAmt.tgt;
            const float thrDb = -8.f - 30.f * a, ratio = 3.f + 17.f * a;
            const float makeupDb = ( -thrDb ) * ( 1.f - 1.f / ratio ) * 0.5f;
            for( int i = 0; i < n; ++i )
            {
                rAmt.next();
                const float e    = env.process( std::max( std::fabs( L[i] ), std::fabs( R[i] ) ) );
                const float over = gainToDb( e ) - thrDb;
                const float gr   = over > 0 ? -over * ( 1.f - 1.f / ratio ) : 0.f;
                const float tgt  = dbToGain( gr + makeupDb );
                gain += ( tgt - gain ) * ( tgt < gain ? 0.02f : 0.0012f ); // fast grab, pumpy let-go
                L[i] *= gain, R[i] *= gain;
            }
            // overdrive after the squeeze: 4x oversampled asymmetric clipper (lighter than the full tube)
            const float drv = 1.2f + 5.f * a, post = 0.72f / ( 0.6f + 0.4f * drv ) * dbToGain( -3.f * a );
            float*      io[2] = { L, R };
            for( int c = 0; c < 2; ++c )
            {
                Ch& s = ch[c];
                for( int i = 0; i < n; ++i )
                    io[c][i] = s.os.processSample( io[c][i], [&]( float x )
                    {
                        const float y = softSat( x * drv + 0.15f ) - softSat( 0.15f );
                        return s.osLp.lp( y );
                    } ) * post;
                for( int i = 0; i < n; ++i ) io[c][i] = s.dc.hp( io[c][i] );
            }
        }

        // ---- Cassette: saturation, squeeze, lost highs, wow / flutter / warble, hiss ----
        void cassette( float* L, float* R, int n )
        {
            const float a = rAmt.tgt;
            for( auto& c : ch ) c.lp1.set( expMap( 1.f - a, 3800.f, 15000.f ), fs ), c.lp2.set( expMap( 1.f - a, 5500.f, 18000.f ), fs ), c.hp.set( 30.f + 70.f * a, fs );
            wA.setRate( 0.45f + 0.5f * a, fs ), wB.setRate( 9.f, fs ), wC.setRate( 2.3f, fs );
            const float drive = 1.f + 3.5f * a;
            float*      io[2] = { L, R };
            for( int i = 0; i < n; ++i )
            {
                rAmt.next();
                const float wowS = ( 0.0004f + 0.0035f * a * a ) * fs * wA.next() + ( 0.00004f + 0.00018f * a ) * fs * wB.next() + 0.0006f * a * fs * wC.next();
                const float e    = env.process( 0.5f * ( std::fabs( L[i] ) + std::fabs( R[i] ) ) );
                const float comp = 1.f / ( 1.f + a * 2.5f * e );
                for( int c = 0; c < 2; ++c )
                {
                    float x = io[c][i] * comp * drive;
                    x       = softSat( x + 0.06f * x * x ) / drive * ( 1.f + 0.6f * a ); // tape: soft, a bit of even
                    dl[c].push( x );
                    float y = dl[c].read( 0.008f * fs + wowS );
                    y       = ch[c].hp.hp( ch[c].lp2.lp( ch[c].lp1.lp( y ) ) );
                    y += ( 0.0003f + 0.0035f * a * a ) * rng.bi();
                    io[c][i] = y;
                }
            }
        }

        // ---- Warp: a broken player. Every so often the pitch sags and recovers, with wobbly
        // speed and level in between. Amount = how often and how badly. ----
        void warp( float* L, float* R, int n )
        {
            const float a = rAmt.tgt;
            wA.setRate( 4.5f, fs ), wB.setRate( 1.1f, fs );
            const float base = 0.02f * fs;
            if( warpDelay < 0 ) warpDelay = base;
            float* io[2] = { L, R };
            for( int i = 0; i < n; ++i )
            {
                rAmt.next();
                // schedule a drop
                if( --warpCountdown <= 0 )
                {
                    warpCountdown = (int)( expMap( 1.f - a, 0.35f, 3.5f ) * fs * ( 0.6f + 0.8f * rng.uni() ) );
                    warpLeft      = (int)( ( 0.06f + 0.22f * a ) * fs );
                    warpDepth     = 0.2f + 0.75f * a * ( 0.5f + 0.5f * rng.uni() ); // how far the speed falls
                }
                float target = 1.f;
                if( warpLeft > 0 ) { --warpLeft; target = 1.f - warpDepth; }
                else if( warpDelay > base + 1.f ) target = 1.f + 0.35f * a; // catch back up, a little sharp
                warpSpeed += ( target - warpSpeed ) * 0.0025f;
                const float fm = a * 0.012f * wA.next(); // constant small wobble
                warpDelay += 1.f - ( warpSpeed + fm );
                warpDelay = clampf( warpDelay, 2.f, 0.55f * fs );
                const float am = 1.f - a * 0.35f * ( 0.5f + 0.5f * wB.next() ) - ( 1.f - warpSpeed ) * 0.6f * a;
                for( int c = 0; c < 2; ++c )
                {
                    dl[c].push( io[c][i] );
                    io[c][i] = dl[c].read( warpDelay ) * clampf( am, 0.2f, 1.f );
                }
            }
        }

        // ---- Static: interference layers. Amount walks through them and turns them up: hiss and
        // crackle, then phone-line band-limiting and buzzing radio bursts, then dropouts and glitches. ----
        void stat( float* L, float* R, int n )
        {
            const float a = rAmt.tgt;
            for( auto& c : ch )
            {
                c.tel1.set( 380.f, fs ), c.tel2.set( 3200.f, fs );
                c.svf2.set( 1800.f + 2400.f * a, 2.5f, fs );
            }
            wA.setRate( 3.f, fs ), wB.setRate( 0.7f, fs );
            const float hissAmt   = 0.002f + 0.03f * a;
            const float crackRate = 3.f + 60.f * a;
            const float telAmt    = clamp01( ( a - 0.3f ) * 2.2f );  // phone line from 30%
            const float burstAmt  = clamp01( ( a - 0.45f ) * 2.f );  // GSM-style buzz bursts from 45%
            const float glitchAmt = clamp01( ( a - 0.7f ) * 3.3f );  // dropouts and stutter from 70%
            float*      io[2]     = { L, R };
            for( int i = 0; i < n; ++i )
            {
                rAmt.next();
                // crackle: random pops
                if( rng.uni() < crackRate / fs ) crackle = rng.bi() * ( 0.05f + 0.25f * a );
                crackle *= 0.86f;
                const float hissMod = 0.6f + 0.4f * wA.next();
                // radio burst: 217 Hz pulse train, on and off
                if( burstAmt > 0 && burstLeft <= 0 && rng.uni() < burstAmt * 0.8f / fs ) burstLeft = (int)( ( 0.15f + 0.6f * rng.uni() ) * fs );
                float buzz = 0;
                if( burstLeft > 0 )
                {
                    --burstLeft;
                    buzzPh += 217.f / fs;
                    if( buzzPh >= 1.f ) buzzPh -= 1.f;
                    buzz = ( buzzPh < 0.12f ? 1.f : 0.f ) * 0.09f * burstAmt * ( ( (int)( buzzPh * 9000.f ) & 1 ) ? 1.f : -1.f );
                }
                // dropout / stutter
                if( glitchAmt > 0 && dropLeft <= 0 && rng.uni() < glitchAmt * 1.5f / fs ) dropLeft = (int)( ( 0.02f + 0.15f * rng.uni() ) * fs ), holdCnt = (int)( 0.004f * fs + rng.uni() * 0.02f * fs );
                float dg = 1.f;
                if( dropLeft > 0 ) { --dropLeft; dg = 0.f; }
                dropG += ( dg - dropG ) * 0.05f;
                for( int c = 0; c < 2; ++c )
                {
                    float x = io[c][i];
                    if( telAmt > 0 )
                    {
                        // phone line: band-limited and a little crushed
                        float t = ch[c].tel1.hp( ch[c].tel2.lp( x ) );
                        t       = softSat( t * 2.f ) * 0.7f;
                        x       = lerpf( x, t, telAmt * 0.85f );
                    }
                    if( dropLeft > 0 && holdCnt > 0 ) { x = ch[c].hold; } // stutter on the held sample
                    else ch[c].hold = x;
                    x *= lerpf( 1.f, dropG, glitchAmt );
                    ch[c].svf2.tick( rng.bi() );
                    const float hiss = ( rng.bi() * 0.6f + ch[c].svf2.bp * 0.8f ) * hissAmt * hissMod;
                    io[c][i] = x + hiss + crackle * ( c ? 0.8f : 1.f ) + buzz;
                }
            }
        }

        struct Ch
        {
            Svf     svf, svf2;
            OnePole lp1, lp2, hp, tel1, tel2, osLp, dc;
            obz::tube::Oversampler4x os;
            Tilt    tilt;
            float   hold{ 0 };
        };
        Ch           ch[2];
        DelayLine    dl[2];
        EnvFollow    env;
        Wander       wA{ 71 }, wB{ 73 }, wC{ 79 };
        Rng          rng{ 313 };
        float        gain{ 1 }, warpDelay{ -1 }, warpSpeed{ 1 }, warpDepth{ 0 };
        int          warpLeft{ 0 }, warpCountdown{ 0 };
        float        crackle{ 0 }, buzzPh{ 0 }, dropG{ 1 };
        int          burstLeft{ 0 }, dropLeft{ 0 }, holdCnt{ 0 };
        Ramp         rAmt;
        float        fs{ 48000 };
        int          curType{ -1 };
        bool         first{ true };
    };
} // namespace obp
