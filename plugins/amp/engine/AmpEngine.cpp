// SPDX-License-Identifier: AGPL-3.0-or-later
#include "AmpEngine.h"
#include <cstring>

namespace obzamp
{
    namespace
    {
        // One amp type: the circuit around the tubes.
        struct Voice
        {
            const char* name;
            const char* blurb;
            double R1, R2, R3, R4, C1, C2, C3; // tone stack parts
            float  mid;                        // mid pot (fixed, as most amps have no mid knob or it sits here)
            float  tLo, tHi, lLo, lHi;         // Tone knob -> treble pot range, Body knob -> bass pot range
            int    stages, stackAfter, volAfter;
            float  mu[4];                      // gain after each stage (tube gain and the divider after it)
            float  capHz[4], millerHz[4];      // coupling cap and Miller roll-off of each stage
            float  potLoDb;                    // volume pot at Gain 0 (dB); Gain 1 is 0 dB
            float  bright;                     // bright cap on the volume pot (highs pass at low settings)
            float  tightHz;                    // high-pass between stages 1 and 2 (0 = none)
            float  pwrLo, pwrHi;               // drive into the power tubes at Gain 0 / Gain 1 (no master: the power stage breaks up too)
            float  sag, feel, asym;            // supply sag, bias-shift feel, class-A unevenness
            float  presence;                   // presence boost (less negative feedback in the highs)
            float  otLpHz;                     // output transformer top end
            float  di;                         // clean low end blended in (bass amps)
            int    cab;
            float  makeup[11];                 // measured (AmpTest calibrate): level across the Gain knob, in dB to take off
                                       // so a guitar comes out 6 dB above its DI level whatever the Gain
        };

        // Stack parts: Fender-style (250k/1M/25k/56k, 250p/20n/20n), Marshall-style (220k/1M/22k/33k,
        // 470p/22n/22n), and voicings of the same network for the others.
        const Voice kVoices[NumAmpModels] = {
            // Clean: American blackface-style clean. Sparkly top, scooped mids, lots of headroom; past
            // about 3/4 the power tubes start to sing. For neo-soul chords, funk rhythm, R&B.
            { "Clean", "Sparkly American clean: neo-soul, funk, R&B",
              250e3, 1e6, 25e3, 100e3, 250e-12, 100e-9, 47e-9, 0.45f, 0.25f, 0.95f, 0.15f, 0.8f,
              2, 0, 0, { 45.f, 45.f, 0, 0 }, { 18.f, 22.f, 0, 0 }, { 12000.f, 10000.f, 0, 0 },
              -30.f, 0.5f, 0.f, 0.035f, 0.075f, 0.5f, 0.5f, 0.f, 3.f, 9000.f, 0.f, CabOpen12,
              { 1.25f, 3.15f, 5.27f, 7.62f, 10.16f, 12.87f, 15.66f, 18.37f, 20.74f, 22.58f, 23.89f } },
            // Chime: British class-A "top boost" combo. Jangly upper mids, the power tubes compress
            // early and unevenly (warm 2nd harmonic). Indie, soul, chimey arpeggios.
            { "Chime", "British class-A jangle: chime, soul, indie",
              220e3, 1e6, 22e3, 100e3, 56e-12, 22e-9, 22e-9, 0.6f, 0.2f, 0.9f, 0.1f, 0.6f,
              2, 1, 0, { 35.f, 40.f, 0, 0 }, { 30.f, 40.f, 0, 0 }, { 11000.f, 9000.f, 0, 0 },
              -32.f, 0.2f, 0.f, 0.05f, 0.11f, 0.65f, 0.6f, 0.25f, 0.f, 8000.f, 0.f, CabOpen212,
              { -13.26f, -10.59f, -7.66f, -4.55f, -1.34f, 1.87f, 4.96f, 7.84f, 10.47f, 12.87f, 15.04f } },
            // Crunch: British plexi-style head. Mids forward, chewy breakup that cleans up when you
            // play softer or roll back. Blues, classic rock, crunchy rhythm.
            { "Crunch", "British plexi crunch: blues, rock, rhythm",
              220e3, 1e6, 22e3, 33e3, 470e-12, 22e-9, 22e-9, 0.6f, 0.2f, 0.9f, 0.15f, 0.75f,
              2, 1, 0, { 55.f, 45.f, 0, 0 }, { 40.f, 30.f, 0, 0 }, { 10000.f, 8000.f, 0, 0 },
              -26.f, 0.35f, 0.f, 0.04f, 0.13f, 0.55f, 0.5f, 0.05f, 2.f, 7500.f, 0.f, CabVintage412,
              { 7.05f, 8.93f, 11.16f, 13.64f, 16.28f, 18.82f, 20.90f, 22.28f, 23.07f, 23.51f, 23.72f } },
            // Lead: four cascaded stages with tight low end between them and a master volume, so the
            // power stage stays firm. Smooth singing sustain for solos and heavy rhythm.
            { "Lead", "Smooth high gain: solos, sustain, heavy rhythm",
              220e3, 1e6, 22e3, 47e3, 470e-12, 22e-9, 22e-9, 0.45f, 0.2f, 0.85f, 0.1f, 0.65f,
              4, 3, 1, { 50.f, 14.f, 9.f, 2.5f }, { 60.f, 25.f, 30.f, 30.f }, { 9000.f, 8000.f, 7000.f, 9000.f },
              -42.f, 0.15f, 650.f, 0.03f, 0.05f, 0.4f, 0.4f, 0.f, 3.f, 7000.f, 0.f, CabModern412,
              { -8.77f, -7.64f, -6.51f, -5.32f, -4.06f, -2.90f, -2.48f, -2.40f, -2.18f, -1.79f, -1.17f } },
            // Jazz: a warm, dark clean with deep headroom; round and soft on top.
            { "Jazz", "Warm dark clean: jazz chords, mellow lines",
              250e3, 1e6, 25e3, 100e3, 250e-12, 100e-9, 47e-9, 0.6f, 0.05f, 0.55f, 0.3f, 0.9f,
              2, 0, 0, { 35.f, 35.f, 0, 0 }, { 15.f, 20.f, 0, 0 }, { 7000.f, 6000.f, 0, 0 },
              -32.f, 0.f, 0.f, 0.03f, 0.05f, 0.35f, 0.4f, 0.f, 0.f, 6500.f, 0.f, CabJazz,
              { -21.44f, -18.18f, -14.81f, -11.33f, -7.76f, -4.11f, -0.40f, 3.32f, 7.01f, 10.62f, 14.09f } },
            // Bass: a valve bass amp, round and warm, with clean lows blended in so the bottom stays
            // solid when it growls. Funk, soul, hip hop bass.
            { "Bass", "Valve bass amp: round, warm, growls when pushed",
              100e3, 1e6, 10e3, 47e3, 470e-12, 47e-9, 22e-9, 0.55f, 0.2f, 0.8f, 0.2f, 0.85f,
              2, 0, 0, { 40.f, 35.f, 0, 0 }, { 8.f, 12.f, 0, 0 }, { 9000.f, 8000.f, 0, 0 },
              -28.f, 0.f, 0.f, 0.035f, 0.09f, 0.6f, 0.5f, 0.1f, 0.f, 7000.f, 0.35f, CabBass410,
              { -8.38f, -5.59f, -2.50f, 0.82f, 4.29f, 7.84f, 11.49f, 15.02f, 17.07f, 18.07f, 18.46f } },
        };

        // A speaker cabinet with its microphone, as a short chain of filters: the speaker's
        // resonance in its box, the cone's breakup peaks and dips, the steep top roll-off of a
        // guitar speaker, and for closed boxes the sound bouncing off the back panel.
        struct Band { char type; float hz, q, db; }; // 'h' high-pass, 'l' low-pass, 'p' peak, 's' low shelf
        struct CabVoice { const char* name; Band b[7]; float reflMs, reflDb; };
        const CabVoice kCabs[NumCabinets] = {
            { "Open 1x12", { { 'h', 90, 0.9f, 0 }, { 'p', 180, 1.0f, 1.5f }, { 'p', 450, 1.2f, -2.5f }, { 'p', 2300, 1.6f, 4.f },
                             { 'p', 4200, 2.f, 2.f }, { 'l', 5600, 0.8f, 0 }, { 'l', 7000, 0.6f, 0 } }, 0.f, -60.f },
            { "Open 2x12", { { 'h', 85, 0.9f, 0 }, { 'p', 700, 1.0f, -3.f }, { 'p', 1300, 1.5f, 2.f }, { 'p', 3000, 2.0f, 5.f },
                             { 'p', 160, 1.2f, 1.f }, { 'l', 6200, 0.8f, 0 }, { 'l', 7500, 0.6f, 0 } }, 0.f, -60.f },
            { "Vintage 4x12", { { 'h', 85, 1.5f, 0 }, { 'p', 120, 1.0f, 2.f }, { 'p', 450, 1.0f, -3.f }, { 'p', 1800, 1.2f, 4.f },
                                { 'p', 3600, 2.5f, -2.f }, { 'l', 4600, 0.85f, 0 }, { 'l', 5400, 0.65f, 0 } }, 0.6f, -11.f },
            { "Modern 4x12", { { 'h', 80, 1.4f, 0 }, { 'p', 110, 1.0f, 2.5f }, { 'p', 600, 0.9f, -4.f }, { 'p', 2600, 1.4f, 5.5f },
                               { 'p', 4800, 3.f, 2.f }, { 'l', 5600, 0.85f, 0 }, { 'l', 6600, 0.65f, 0 } }, 0.7f, -10.f },
            { "Jazz 1x15", { { 'h', 65, 1.1f, 0 }, { 'p', 220, 1.0f, 2.f }, { 'p', 1500, 1.0f, -2.f }, { 'p', 2800, 2.f, 1.f },
                             { 's', 120, 0.7f, 1.f }, { 'l', 3800, 0.75f, 0 }, { 'l', 4800, 0.6f, 0 } }, 0.5f, -14.f },
            { "Bass 4x10", { { 'h', 50, 1.2f, 0 }, { 'p', 80, 1.2f, 3.f }, { 'p', 500, 1.0f, -3.f }, { 'p', 2500, 1.5f, 3.f },
                             { 'p', 1200, 1.5f, 1.f }, { 'l', 4800, 0.8f, 0 }, { 'l', 5800, 0.6f, 0 } }, 0.6f, -12.f },
            { "Bass 1x15", { { 'h', 42, 1.3f, 0 }, { 'p', 70, 1.2f, 4.f }, { 'p', 800, 1.0f, -2.5f }, { 'p', 1800, 1.5f, 1.5f },
                             { 's', 200, 0.7f, 1.f }, { 'l', 2900, 0.8f, 0 }, { 'l', 3600, 0.6f, 0 } }, 0.7f, -12.f },
            { "No cabinet", { { 'h', 20, 0.7f, 0 }, { 'p', 1000, 1, 0 }, { 'p', 1000, 1, 0 }, { 'p', 1000, 1, 0 },
                              { 'p', 1000, 1, 0 }, { 'p', 1000, 1, 0 }, { 'p', 1000, 1, 0 } }, 0.f, -60.f },
        };
    }

    const char* ampName( int m ) { return kVoices[std::clamp( m, 0, NumAmpModels - 1 )].name; }
    const char* ampBlurb( int m ) { return kVoices[std::clamp( m, 0, NumAmpModels - 1 )].blurb; }
    const char* cabName( int c ) { return kCabs[std::clamp( c, 0, NumCabinets - 1 )].name; }
    int defaultCab( int m ) { return kVoices[std::clamp( m, 0, NumAmpModels - 1 )].cab; }

    void AmpEngine::prepare( double rate, int maxBlock )
    {
        sr = rate > 0 ? (float)rate : 48000.f;
        fo = sr * obz::tube::Oversampler4x::kOver;
        maxN = maxBlock;
        os.prepare();
        pp.prepare( fo );
        drivePedal.prepare( sr );
        gateEnv.set( 0.5f, 30.f, sr );
        compEnv.set( 8.f, 160.f, sr );
        wahEnv.set( 3.f, 120.f, sr );
        driveHp.highpass( 600, 0.5, sr );
        driveLp.lowpass( 5200, 0.6, sr );
        reset();
    }

    void AmpEngine::reset()
    {
        os.reset();
        for( auto& s : st ) s.reset();
        pp.reset();
        stack.clear();
        for( auto* o : { &inHp, &brightHp, &presence, &otHp, &otLp, &dcOut, &bassDi } ) o->z = 0;
        tight.clear();
        for( auto& b : cab ) b.clear();
        refl.fill( 0 );
        gateGain = 1, gateHold = 0, compGr = 0, compGain = 1, svfLow = svfBand = 0;
        gateEnv.env = compEnv.env = wahEnv.env = 0;
        drivePedal.reset();
        driveHp.clear(), driveLp.clear();
        curModel = curCab = -1;
    }

    void AmpEngine::voice( const AmpSettings& s, bool force )
    {
        const auto& v = kVoices[std::clamp( s.model, 0, NumAmpModels - 1 )];
        if( force )
        {
            stages = v.stages, stackAfter = v.stackAfter, volAfter = v.volAfter;
            for( int i = 0; i < 4; ++i )
            {
                if( i < stages ) st[i].prepare( fo, v.capHz[i], v.millerHz[i] );
                st[i].reset();
                stageGain[i] = v.mu[i];
            }
            stack.parts( v.R1, v.R2, v.R3, v.R4, v.C1, v.C2, v.C3 );
            stack.clear();
            inHp.set( 20.f, fo );
            brightHp.set( 1500.f, fo );
            presence.set( 2500.f, fo );
            otHp.set( v.di > 0 ? 25.f : 45.f, fo );
            otLp.set( v.otLpHz, fo );
            bassDi.set( 160.f, fo );
            if( v.tightHz > 0 ) tight.highpass( v.tightHz, 0.6, fo ); else tight.flat();
            tight.clear();
            pp.reset();
            sagAmt = v.sag, feel = v.feel, asym = v.asym, brightAmt = v.bright, diBlend = v.di;
            presenceAmt = dbToGain( v.presence ) - 1.f;
        }
        // knobs
        const float g = gain;
        volPot  = dbToGain( v.potLoDb * ( 1.f - g ) ); // audio-taper pot: half way is about -20 dB
        inGain  = 1.f; // full scale = 1 V at the first grid (a hot pickup peaks about there)
        pwrDrive = lerp( v.pwrLo, v.pwrHi, g * g );
        brightPot = std::sqrt( volPot );
        const float t = lerp( v.tLo, v.tHi, tone );
        const float bk = lerp( v.lLo, v.lHi, body );
        const float l = ( std::pow( 10.f, 2.f * bk ) - 1.f ) / 99.f; // audio-taper bass pot
        stack.set( t, v.mid, l, fo );
        const float f = std::clamp( g, 0.f, 1.f ) * 10.f;
        const int   i = std::min( 9, (int)f );
        outGain = dbToGain( -( v.makeup[i] + ( f - (float)i ) * ( v.makeup[i + 1] - v.makeup[i] ) ) );
    }

    float AmpEngine::tubes( float x )
    {
        float v = inHp.hp( x ) * inGain;
        const float low = diBlend > 0 ? bassDi.lp( v ) : 0.f;
        for( int i = 0; i < stages; ++i )
        {
            v = -st[i].process( v, feel ) * stageGain[i]; // each stage inverts
            if( i == 0 ) v = tight.run( v );
            if( i == stackAfter ) v = stack.run( v );
            if( i == volAfter ) v = v * volPot + brightAmt * ( brightPot - volPot ) * brightHp.hp( v ); // bright cap: highs skip part of the pot
        }
        const float u = v * pwrDrive;
        float y = pp.process( u + asym * std::fabs( u ) * 0.5f, sagAmt );
        y = dcOut.hp( y );
        y += presenceAmt * presence.hp( y );
        y = otLp.lp( otHp.hp( y ) );
        return y + diBlend * low * 0.5f;
    }

    void AmpEngine::pedals( float* x, int n, const AmpSettings& s )
    {
        if( s.gateOn )
        {
            const float open = dbToGain( -78.f + 42.f * s.gate ), close = open * 0.5f;
            const float kOpen = 1.f - std::exp( -1.f / ( 0.001f * sr ) ), kClose = 1.f - std::exp( -1.f / ( 0.07f * sr ) );
            const float hold = 0.04f * sr;
            for( int i = 0; i < n; ++i )
            {
                const float e = gateEnv.run( x[i] );
                bool on;
                if( e > open ) on = true, gateHold = hold;
                else if( e < close ) on = ( gateHold -= 1.f ) > 0.f;
                else on = gateGain > 0.5f;
                gateGain += ( ( on ? 1.f : 0.f ) - gateGain ) * ( on ? kOpen : kClose );
                x[i] *= gateGain;
            }
        }
        else gateGain = 1.f;

        if( s.compOn )
        {
            // squash and sustain, like a guitar compressor pedal: soft knee, auto make-up
            const float thr = -14.f - 26.f * s.comp, ratio = 2.f + 6.f * s.comp, knee = 8.f;
            const float makeup = ( -thr - 14.f ) * ( 1.f - 1.f / ratio ) * 0.7f + 2.f * s.comp;
            for( int i = 0; i < n; ++i )
            {
                const float e = gainToDb( compEnv.run( x[i] ) * 1.4f ), over = e - thr;
                float gr = 0;
                if( over > knee * 0.5f ) gr = -over * ( 1.f - 1.f / ratio );
                else if( over > -knee * 0.5f ) { const float k = over + knee * 0.5f; gr = -( 1.f - 1.f / ratio ) * k * k / ( 2.f * knee ); }
                compGr = gr;
                x[i] *= dbToGain( gr + makeup );
            }
        }
        else compGr = 0;

        if( s.wahOn )
        {
            // envelope filter: the harder you pick, the higher it sweeps (funk "quack")
            const float range = 2.f + 9.f * s.wah;
            for( int i = 0; i < n; ++i )
            {
                const float e  = wahEnv.run( x[i] );
                const float oc = std::min( 3.6f, e * range * 6.f );
                const float fc = 280.f * std::pow( 2.f, oc );
                const float f  = 2.f * std::sin( (float)kPi * std::min( fc, sr * 0.16f ) / sr );
                const float q  = 0.22f; // damping (resonance about 4.5)
                const float hi = x[i] - svfLow - q * svfBand;
                svfBand += f * hi;
                svfLow += f * svfBand;
                x[i] = 2.f * q * svfBand + 0.35f * svfLow; // q * band: unity at the peak
            }
        }

        if( s.driveOn )
        {
            // overdrive pedal: the mids go through the shared tube model, some clean signal mixed back
            drivePedal.setDrive( 0.35f + 0.6f * s.drive );
            drivePedal.setWarmth( 0.35f );
            drivePedal.setFeel( 0.4f );
            const int lat = obz::TubeAmp::latency();
            for( int done = 0; done < n; )
            {
                const int m = std::min( n - done, (int)tmp.size() );
                for( int i = 0; i < m; ++i ) tmp[(size_t)i] = driveHp.run( x[done + i] ) * ( 1.f + 3.f * s.drive );
                drivePedal.process( tmp.data(), nullptr, m );
                for( int i = 0; i < m; ++i )
                {
                    // the clean part waits for the oversampled path so the two line up
                    refl[(size_t)( ( reflPos + 128 ) & 127 )] = x[done + i];
                    const float dry = refl[(size_t)( ( reflPos + 128 - lat ) & 127 )];
                    reflPos = ( reflPos + 1 ) & 127;
                    x[done + i] = driveLp.run( 0.35f * dry + tmp[(size_t)i] );
                }
                done += m;
            }
        }
    }

    void AmpEngine::buildCab( int c )
    {
        const auto& cv = kCabs[std::clamp( c, 0, NumCabinets - 1 )];
        for( int i = 0; i < kCabBq; ++i )
        {
            const auto& b = cv.b[i];
            switch( b.type )
            {
                case 'h': cab[i].highpass( b.hz, b.q, sr ); break;
                case 'l': cab[i].lowpass( b.hz, b.q, sr ); break;
                case 's': cab[i].lowShelf( b.hz, b.db, sr ); break;
                default:  cab[i].peak( b.hz, b.q, b.db, sr ); break;
            }
            cab[i].clear();
        }
        reflDelay = std::clamp( (int)( cv.reflMs * 0.001f * sr ), 1, 120 );
        reflGain  = cv.reflMs > 0 ? dbToGain( cv.reflDb ) : 0.f;
    }

    void AmpEngine::cabinet( float* x, int n )
    {
        for( int i = 0; i < n; ++i )
        {
            float y = x[i];
            for( auto& b : cab ) y = b.run( y );
            x[i] = y;
        }
    }

    void AmpEngine::process( float* x, int n, const AmpSettings& s )
    {
        const bool newModel = s.model != curModel;
        if( newModel ) { curModel = s.model; gain = s.gain, tone = s.tone, body = s.body; }
        const float g0 = gain, t0 = tone, b0 = body;
        gain = newModel ? s.gain : glide( gain, s.gain );
        tone = newModel ? s.tone : glide( tone, s.tone );
        body = newModel ? s.body : glide( body, s.body );
        if( newModel || g0 != gain || t0 != tone || b0 != body ) voice( s, newModel );
        if( s.cab != curCab ) { curCab = s.cab; buildCab( s.cab ); }

        pedals( x, n, s );
        os.process( x, n, [this]( float u ) { return tubes( u ); } );
        if( curCab != CabOff ) cabinet( x, n );
        // closed-back cabinets: the back panel's bounce (a very short echo) thickens the low mids
        const float target = dbToGain( ( s.level - 0.5f ) * 24.f ) * outGain;
        const float l0 = outLevel;
        outLevel = target;
        for( int i = 0; i < n; ++i )
        {
            float y = x[i];
            if( reflGain > 0 )
            {
                refl[(size_t)( 128 + ( reflPos2 & 127 ) )] = y;
                y += reflGain * refl[(size_t)( 128 + ( ( reflPos2 - reflDelay ) & 127 ) )];
                ++reflPos2;
            }
            x[i] = y * ( l0 + ( outLevel - l0 ) * (float)( i + 1 ) / (float)n );
        }
    }
}
