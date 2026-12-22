// OB Palette, TONE module (red): Drive, Polish, Fuzz, Growl, Swell.
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// Knobs: Amount (how much), Tilt (dark <-> bright, centre flat; also changes how some of them break
// up), Sense (input sensitivity: trims how hard the effect is hit, and is the trigger level for
// Swell). Everything keeps roughly the same loudness across Amount.
#pragma once

#include "PaletteDSP.h"
#include "../../common/OBZTube.h"

namespace obp
{
    class ToneModule
    {
    public:
        enum Type { Drive = 0, Polish, Fuzz, Growl, Swell, kNumTypes };

        void prepare( float sampleRate, int /*maxBlock*/ )
        {
            fs = sampleRate;
            tube.prepare( fs );
            for( int c = 0; c < 2; ++c )
            {
                Ch& s = ch[c];
                s.os.prepare();
                s.tilt.prepare( fs );
                s.preTilt.prepare( fs * 4.f );
                s.fuzzIn.set( 60.f, fs * 4.f );
                s.fuzzOut.set( 5200.f, fs * 4.f );
                s.fuzzOut2.set( 7000.f, fs * 4.f );
                s.lowSh.lowShelf( 110.f, 2.f, fs );
                s.mud.peak( 380.f, 0.9f, -1.5f, fs );
                s.pres.peak( 3200.f, 0.8f, 1.2f, fs );
                s.air.highShelf( 9000.f, 2.5f, fs );
                s.growlEnv.set( 0.002f, 0.05f, fs * 4.f );
                s.cab.set( 6500.f, fs );
                s.dc.set( 12.f, fs );
            }
            swellFast.set( 0.001f, 0.02f, fs );
            swellSlow.set( 0.03f, 0.25f, fs );
            compEnv.set( 0.008f, 0.16f, fs );
            reset();
        }

        void reset()
        {
            tube.reset();
            for( auto& s : ch )
            {
                s.os.reset(), s.tilt.reset(), s.preTilt.reset(), s.fuzzIn.reset(), s.fuzzOut.reset(), s.fuzzOut2.reset();
                s.lowSh.reset(), s.mud.reset(), s.pres.reset(), s.air.reset(), s.svf.reset(), s.growlEnv.reset(), s.cab.reset(), s.dc.reset();
                s.fuzzBias = 0, s.stab = 0;
            }
            swellFast.reset(), swellSlow.reset(), compEnv.reset();
            swellGain = 1.f, swellArmed = true, swellHold = 0, compGain = 1.f;
            first = true;
        }

        // amount, tilt (0..1, 0.5 flat), sense (0..1, 0.5 neutral) all per block
        void process( float* L, float* R, int n, int type, float amount, float tilt, float sense )
        {
            if( n <= 0 ) return;
            const int nn = first ? 0 : n;
            first        = false;
            rAmt.set( clamp01( amount ), nn ), rTilt.set( clampf( tilt * 2.f - 1.f, -1.f, 1.f ), nn ), rSense.set( clamp01( sense ), nn );
            if( type != lastType ) { lastType = type; }
            const float t = rTilt.tgt;
            for( auto& s : ch ) s.tilt.setTilt( t, 6.f );
            const float senseDb = ( rSense.tgt - 0.5f ) * 24.f; // -12..+12 dB into the effect

            switch( type )
            {
                case Drive: drive( L, R, n, senseDb ); break;
                case Polish: polish( L, R, n, senseDb ); break;
                case Fuzz: fuzz( L, R, n, senseDb ); break;
                case Growl: growl( L, R, n, senseDb ); break;
                case Swell: swell( L, R, n ); break;
                default: break;
            }
            // tone tilt after the effect (Drive / Fuzz / Growl also tilt inside, before the clipping)
            if( type == Fuzz || type == Growl )
                for( int i = 0; i < n; ++i ) L[i] = ch[0].dc.hp( L[i] ), R[i] = ch[1].dc.hp( R[i] );
            for( int i = 0; i < n; ++i ) L[i] = ch[0].tilt.process( L[i] ), R[i] = ch[1].tilt.process( R[i] );
        }

    private:
        // ---- Drive: the shared OpenBeatz 12AX7 preamp, warm preamp at 0 up to a full cooking amp ----
        void drive( float* L, float* R, int n, float senseDb )
        {
            const float a = rAmt.tgt, t = rTilt.tgt;
            for( int i = 0; i < n; ++i ) rAmt.next(), rTilt.next(), rSense.next();
            const float g = dbToGain( senseDb );
            for( int i = 0; i < n; ++i ) L[i] *= g, R[i] *= g;
            tube.setDrive( 0.32f + 0.68f * a ); // never fully clean: "warm preamp" at the bottom
            tube.setWarmth( clamp01( 0.5f - 0.45f * t ) );
            tube.setFeel( 0.55f );
            tube.process( L, R, n );
            // hotter input stays a little louder, as in a real amp; Amount itself stays about level
            const float back = 1.f / std::sqrt( g ) * dbToGain( -( 3.f * a + 6.5f * a * a ) );
            for( int i = 0; i < n; ++i ) L[i] *= back, R[i] *= back;
        }

        // ---- Polish: studio preamp voicing + leveling compression + a touch of tube colour ----
        void polish( float* L, float* R, int n, float senseDb )
        {
            const float g = dbToGain( senseDb );
            for( int i = 0; i < n; ++i )
            {
                const float a   = rAmt.next();
                rTilt.next(), rSense.next();
                float l = ch[0].air.process( ch[0].pres.process( ch[0].mud.process( ch[0].lowSh.process( L[i] * g ) ) ) );
                float r = ch[1].air.process( ch[1].pres.process( ch[1].mud.process( ch[1].lowSh.process( R[i] * g ) ) ) );
                // compressor (linked stereo, soft knee): more amount = lower threshold, higher ratio
                const float e     = compEnv.process( std::max( std::fabs( l ), std::fabs( r ) ) );
                const float thrDb = -12.f - 20.f * a, ratio = 1.5f + 4.5f * a;
                const float over  = gainToDb( e ) - thrDb;
                float       grDb  = 0.f;
                if( over > -6.f ) grDb = over < 6.f ? -( 1.f - 1.f / ratio ) * ( over + 6.f ) * ( over + 6.f ) / 24.f : -( 1.f - 1.f / ratio ) * over;
                const float makeup = ( 1.f - 1.f / ratio ) * ( -thrDb - 14.f ) * 0.55f;
                const float target = dbToGain( grDb + std::max( 0.f, makeup ) );
                compGain += ( target - compGain ) * 0.02f;
                l *= compGain, r *= compGain;
                // gentle, mostly-even saturation (tube-like asymmetry)
                const float d = 1.f + 2.5f * a;
                l = ( softSat( l * d + 0.08f * l * l * d ) - 0.0f ) / d * ( 1.f + 0.25f * a );
                r = ( softSat( r * d + 0.08f * r * r * d ) - 0.0f ) / d * ( 1.f + 0.25f * a );
                L[i] = ch[0].dc.hp( l / g ), R[i] = ch[1].dc.hp( r / g );
            }
        }

        // ---- Fuzz: two-transistor style fuzz, 4x oversampled. Tilt = input coupling + bias ----
        // Left: fat, full bass in, sputtery starved bias. Right: tight, bright, symmetric and saturated.
        void fuzz( float* L, float* R, int n, float senseDb )
        {
            const float g = dbToGain( senseDb );
            const float t = rTilt.tgt, a = rAmt.tgt;
            for( int c = 0; c < 2; ++c )
            {
                Ch& s = ch[c];
                s.fuzzIn.set( 40.f * std::pow( 8.f, 0.5f + 0.5f * t ), fs * 4.f ); // 40 .. 320 Hz coupling
                s.fuzzOut.set( 2600.f * std::pow( 3.f, 0.5f + 0.5f * t ), fs * 4.f );
            }
            const float gain   = 6.f * std::pow( 90.f, a ); // 6 .. 540
            const float starve = clamp01( -t ) * 0.55f;      // gated, splatty bias when dark
            const float asym   = 0.25f + 0.2f * ( 1.f - a );
            const float level  = 0.09f; // fully saturated output sits around -20 dB RMS
            float*      io[2]  = { L, R };
            for( int c = 0; c < 2; ++c )
            {
                Ch& s = ch[c];
                for( int i = 0; i < n; ++i )
                {
                    io[c][i] = s.os.processSample( io[c][i] * g, [&]( float x )
                    {
                        x = s.fuzzIn.hp( x ) * gain;
                        // first transistor: soft, asymmetric, with bias that the signal pushes around
                        const float env = std::fabs( x );
                        s.fuzzBias += ( std::min( env, 4.f ) * 0.12f - s.fuzzBias ) * 0.0004f;
                        float y = softSat( x + asym - s.fuzzBias ) - softSat( asym - s.fuzzBias );
                        // starved: small signals fall into a dead zone, which gives the sputter
                        if( starve > 0 ) { const float dz = starve * 0.35f; y = y > dz ? y - dz : ( y < -dz ? y + dz : 0.f ); y *= 1.f / ( 1.f - dz ); }
                        // second transistor: harder, nearly square
                        y = softSat( y * ( 1.5f + 2.5f * a ) );
                        y = s.fuzzOut2.lp( s.fuzzOut.lp( y ) );
                        return y;
                    } ) * level;
                }
            }
            for( int i = 0; i < n; ++i ) rAmt.next(), rTilt.next(), rSense.next();
        }

        // ---- Growl: fuzz into a screaming resonant filter. Tilt left = sustained howl, right = stabs ----
        void growl( float* L, float* R, int n, float senseDb )
        {
            const float g = dbToGain( senseDb );
            const float a = rAmt.tgt, t = rTilt.tgt;
            const float stabAmt  = clamp01( 0.5f + 0.5f * t );                 // 0 sustained .. 1 stabby
            const float decayS   = expMap( 1.f - stabAmt, 0.07f, 1.6f );       // filter sweep fall time
            const float q        = 3.f + 14.f * a * ( 1.f - 0.45f * stabAmt ); // resonance
            const float baseHz   = expMap( 0.3f + 0.4f * ( 1.f - stabAmt ), 220.f, 1800.f );
            const float sweepOct = 1.5f + 2.5f * stabAmt;
            const float decK     = std::exp( -1.f / ( decayS * fs * 4.f ) );
            const float gain     = 8.f * std::pow( 30.f, a );
            float*      io[2]    = { L, R };
            for( int c = 0; c < 2; ++c )
            {
                Ch& s = ch[c];
                for( int i = 0; i < n; ++i )
                {
                    io[c][i] = s.os.processSample( io[c][i] * g, [&]( float x )
                    {
                        const float e = s.growlEnv.process( x );
                        // retrigger the sweep on new hits
                        if( e > 0.02f && e > s.stab * 1.8f ) s.stab = std::min( 1.f, e * 6.f );
                        s.stab *= decK;
                        float y = softSat( s.fuzzIn.hp( x ) * gain + 0.2f ) - softSat( 0.2f );
                        const float hz = baseHz * std::pow( 2.f, sweepOct * s.stab );
                        s.svf.set( hz, q, fs * 4.f );
                        s.svf.tick( y );
                        // mostly band-pass (the "voice"), with some low-pass body
                        float o = s.svf.bp * 0.75f + s.svf.lp * 0.35f;
                        o       = softSat( o * 0.8f );
                        return s.fuzzOut.lp( o );
                    } ) * 0.2f;
                }
            }
            for( int i = 0; i < n; ++i ) rAmt.next(), rTilt.next(), rSense.next();
        }

        // ---- Swell: each new note fades in. Amount = attack / decay length, Sense = trigger level ----
        void swell( float* L, float* R, int n )
        {
            const float a       = rAmt.tgt;
            const float attackS = expMap( a, 0.04f, 2.2f );
            const float relS    = expMap( a, 0.15f, 3.f );
            const float thr     = dbToGain( -30.f - ( rSense.tgt ) * 30.f + 15.f ); // sense right = more sensitive
            const float up      = 1.f / ( attackS * fs );
            const float relK    = std::exp( -1.f / ( relS * fs ) );
            for( int i = 0; i < n; ++i )
            {
                rAmt.next(), rTilt.next(), rSense.next();
                const float m  = 0.5f * ( std::fabs( L[i] ) + std::fabs( R[i] ) );
                const float ef = swellFast.process( m ), es = swellSlow.process( m );
                // a new note: a fast rise well above the recent level (or out of silence)
                if( ef > thr && ef > es * 2.2f && swellArmed ) { swellPhase = 0.f, swellArmed = false, swellHold = (int)( 0.06f * fs ); }
                if( swellHold > 0 ) --swellHold;
                else if( ef < es * 1.3f ) swellArmed = true;
                float gain;
                if( swellPhase < 1.f )
                {
                    swellPhase = std::min( 1.f, swellPhase + up );
                    const float p = swellPhase;
                    gain = p * p * ( 3.f - 2.f * p ); // s-curve, like a volume pedal rolled on by foot
                    swellGain = gain;
                }
                else
                {
                    gain = swellGain;
                    if( ef < thr * 0.5f ) swellGain *= relK; // fades away after the note
                }
                L[i] *= gain, R[i] *= gain;
            }
        }

        struct Ch
        {
            obz::tube::Oversampler4x os;
            Tilt                     tilt, preTilt;
            OnePole                  fuzzIn, fuzzOut, fuzzOut2, cab, dc;
            Biquad                   lowSh, mud, pres, air;
            Svf                      svf;
            EnvFollow                growlEnv;
            float                    fuzzBias{ 0 }, stab{ 0 };
        };
        Ch            ch[2];
        obz::TubeAmp  tube;
        EnvFollow     swellFast, swellSlow, compEnv;
        float         swellGain{ 1 }, swellPhase{ 1 }, compGain{ 1 };
        bool          swellArmed{ true };
        int           swellHold{ 0 };
        Ramp          rAmt, rTilt, rSense;
        float         fs{ 48000 };
        int           lastType{ -1 };
        bool          first{ true };
    };
} // namespace obp
