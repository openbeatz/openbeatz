// SPDX-License-Identifier: AGPL-3.0-or-later
#include "obloops/amp/PreampEngine.h"

namespace obzamp
{
    namespace
    {
        struct Band { char type; float hz, q, db; };
        struct PreVoice
        {
            const char* name;
            const char* blurb;
            float ironIn, ironOut;   // how much the input / output transformer saturates its lows
            float preLo, preHi;      // drive into the gain stage (dB) at Drive 0 / 1
            float lowHz;             // the transformers' low corner (the lows they saturate)
            Band  base[3];           // the type's own colour (always there)
            float toneHz, airHz;     // where Tone tilts and where its air shelf sits
            float makeup[11];        // measured (AmpTest calibrate) across Drive, dB to take off
        };
        const PreVoice kTypes[NumPreampTypes] = {
            { "Valve", "Warm valve channel: smooth, rich vocals", 0.5f, 0.6f, -6.f, 16.f, 140.f,
              { { 's', 110, 0.7f, 1.f }, { 'h', 12000, 0.7f, -1.5f }, { 'p', 3200, 0.8f, 0.5f } }, 2500.f, 12000.f,
              { -0.15f, -0.14f, -0.23f, -0.44f, -0.82f, -1.37f, -2.10f, -3.01f, -4.10f, -5.28f, -6.54f } },
            { "British", "Class-A console: thick lows, silky top", 1.f, 0.8f, -4.f, 22.f, 160.f,
              { { 's', 70, 0.7f, 1.5f }, { 'p', 3200, 0.7f, 1.f }, { 'h', 16000, 0.7f, 1.f } }, 3200.f, 12000.f,
              { -0.82f, -1.05f, -1.37f, -1.78f, -2.30f, -2.92f, -3.66f, -4.50f, -5.44f, -6.48f, -7.62f } },
            { "American", "Punchy console: forward, tight, cuts through", 0.6f, 0.5f, -4.f, 22.f, 110.f,
              { { 'H', 35, 0.7f, 0 }, { 'p', 3500, 1.1f, 1.5f }, { 'p', 180, 1.0f, 1.f } }, 3500.f, 10000.f,
              { 0.29f, 0.29f, 0.27f, 0.23f, 0.17f, 0.02f, -0.28f, -0.85f, -1.75f, -2.92f, -4.24f } },
            { "Clean", "Modern clean preamp: honest and open", 0.f, 0.f, -10.f, 14.f, 100.f,
              { { 'p', 1000, 1, 0 }, { 'p', 1000, 1, 0 }, { 'p', 1000, 1, 0 } }, 3000.f, 14000.f,
              { -0.18f, -0.18f, -0.18f, -0.18f, -0.18f, -0.18f, -0.18f, -0.18f, -0.19f, -0.19f, -0.19f } },
        };

        // transformer core: the lows saturate first (more flux at low frequencies)
        inline float iron( float x, float& low, OnePole& lp, float amount )
        {
            if( amount <= 0 ) return x;
            low = lp.lp( x );
            const float k = 1.f + 2.f * amount;
            return x - low + std::tanh( low * k ) / k;
        }
    }

    const char* preampName( int t ) { return kTypes[std::clamp( t, 0, NumPreampTypes - 1 )].name; }
    const char* preampBlurb( int t ) { return kTypes[std::clamp( t, 0, NumPreampTypes - 1 )].blurb; }

    void PreampEngine::prepare( double rate, int )
    {
        sr = rate > 0 ? (float)rate : 48000.f;
        fo = sr * obz::tube::Oversampler4x::kOver;
        os.prepare();
        v1.prepare( fo, 12.f, 22000.f );
        v2.prepare( fo, 15.f, 20000.f );
        dc.set( 8.f, fo );
        kAtt  = 1.f - std::exp( -1.f / ( 0.010f * sr ) );
        kFast = 1.f - std::exp( -1.f / ( 0.080f * sr ) );
        kSlow = 1.f - std::exp( -1.f / ( 1.4f * sr ) );
        kDet  = 1.f - std::exp( -1.f / ( 0.004f * sr ) );
        kSib  = 1.f - std::exp( -1.f / ( 0.003f * sr ) );
        sibBand.bandpass( 6500, 1.4, sr );
        sibHp.highpass( 4500, 0.7, sr );
        reset();
    }

    void PreampEngine::reset()
    {
        os.reset();
        v1.reset(), v2.reset();
        inLow.z = outLow.z = dc.z = 0;
        lowCut.clear();
        for( auto& b : eq ) b.clear();
        sibBand.clear(), sibHp.clear();
        env = grFast = grSlow = gr = sibEnv = fullEnv = dsGr = 0, dsGain = 1;
        type = -1;
    }

    void PreampEngine::setup( const PreampSettings& s, bool typeChanged )
    {
        const auto& v = kTypes[std::clamp( s.type, 0, NumPreampTypes - 1 )];
        if( typeChanged )
        {
            ironIn = v.ironIn, ironOut = v.ironOut;
            inLow.set( v.lowHz, fo ), outLow.set( v.lowHz * 0.7f, fo );
            v1.reset(), v2.reset();
            for( int i = 0; i < 3; ++i )
            {
                const auto& b = v.base[i];
                if( b.type == 's' ) eq[i].lowShelf( b.hz, b.db, sr );
                else if( b.type == 'h' ) eq[i].highShelf( b.hz, b.db, sr );
                else if( b.type == 'H' ) eq[i].highpass( b.hz, b.q, sr );
                else eq[i].peak( b.hz, b.q, b.db, sr );
                eq[i].clear();
            }
        }
        const float dDb = lerp( v.preLo, v.preHi, drive );
        pre = dbToGain( dDb );
        const float f = std::clamp( drive, 0.f, 1.f ) * 10.f;
        const int   i = std::min( 9, (int)f );
        post = dbToGain( -( v.makeup[i] + ( f - (float)i ) * ( v.makeup[i + 1] - v.makeup[i] ) ) ) / pre;
        // Body: lows (and, turned right down, a thinner, higher low cut); Tone: dark .. bright with air
        eq[3].lowShelf( 120, ( body - 0.5f ) * 12.f, sr );
        eq[4].highShelf( v.toneHz, ( tone - 0.5f ) * 10.f, sr );
        lowCut.highpass( body < 0.25f ? lerp( 160.f, 80.f, body * 4.f ) : 80.f, 0.7, sr );
    }

    float PreampEngine::colour( float x )
    {
        x = iron( x * pre, ironIn, inLow, kTypes[type].ironIn );
        float y;
        switch( type )
        {
            case Valve:
            {
                // two triode stages (the second fed inverted, as wired), scaled so Drive 0 is clean
                const float a = v1.process( x * 0.9f, 0.5f );
                y = -v2.process( -a * 0.8f, 0.5f ) / 0.72f;
                break;
            }
            case British:
            {
                // class-A transistor: one side of the wave gives way sooner than the other (2nd harmonic)
                const float u = x * 0.7f;
                y = ( u >= 0 ? u / ( 1.f + 0.55f * u ) : u / ( 1.f - 0.9f * u ) ) / 0.7f;
                break;
            }
            case American:
            {
                // discrete op-amp: even both ways and firmer at the top (3rd harmonic, punch)
                const float u = x * 0.6f, a = std::fabs( u );
                y = u / std::sqrt( std::sqrt( 1.f + a * a * a * a ) ) / 0.6f;
                break;
            }
            default:
            {
                const float u = x * 0.25f, a = u * u;
                y = u / std::cbrt( std::sqrt( 1.f + a * a * a ) ) / 0.25f;
                break;
            }
        }
        y = dc.hp( y );
        y = iron( y, ironOut, outLow, kTypes[type].ironOut );
        return y * post;
    }

    void PreampEngine::process( float* x, int n, const PreampSettings& s )
    {
        const bool changed = s.type != type;
        if( changed ) { type = std::clamp( s.type, 0, NumPreampTypes - 1 ); drive = s.drive, tone = s.tone, body = s.body; }
        const float d0 = drive, t0 = tone, b0 = body;
        drive = changed ? s.drive : glide( drive, s.drive );
        tone  = changed ? s.tone : glide( tone, s.tone );
        body  = changed ? s.body : glide( body, s.body );
        if( changed || d0 != drive || t0 != tone || b0 != body ) setup( s, changed );

        if( s.lowCut ) for( int i = 0; i < n; ++i ) x[i] = lowCut.run( x[i] );
        os.process( x, n, [this]( float u ) { return colour( u ); } );
        for( int i = 0; i < n; ++i )
        {
            float y = x[i];
            for( auto& b : eq ) y = b.run( y );
            x[i] = y;
        }

        if( s.compOn )
        {
            // opto-style vocal leveller: gentle knee, a quick release for the first part of the
            // recovery and a slow one for the rest, so it rides the voice without pumping
            const float thr = -8.f - 26.f * s.comp, ratio = 2.5f + 2.f * s.comp, knee = 10.f;
            const float makeup = ( -thr - 8.f ) * ( 1.f - 1.f / ratio ) * 0.55f;
            for( int i = 0; i < n; ++i )
            {
                env += ( std::fabs( x[i] ) - env ) * kDet;
                const float over = gainToDb( env * 1.41f ) - thr;
                float want = 0;
                if( over > knee * 0.5f ) want = -over * ( 1.f - 1.f / ratio );
                else if( over > -knee * 0.5f ) { const float k = over + knee * 0.5f; want = -( 1.f - 1.f / ratio ) * k * k / ( 2.f * knee ); }
                if( want < grFast ) grFast += ( want - grFast ) * kAtt; else grFast += ( want - grFast ) * kFast;
                if( want < grSlow ) grSlow += ( want - grSlow ) * kAtt; else grSlow += ( want - grSlow ) * kSlow;
                gr = 0.6f * grFast + 0.4f * grSlow;
                x[i] *= dbToGain( gr + makeup );
            }
        }
        else gr = 0;

        if( s.deessOn )
        {
            // turn the top down only while an "s" is louder than the rest of the voice
            const float range = 4.f + 10.f * s.deess, ratio = 1.f - 0.15f * s.deess;
            for( int i = 0; i < n; ++i )
            {
                const float sb = std::fabs( sibBand.run( x[i] ) );
                sibEnv += ( sb - sibEnv ) * ( sb > sibEnv ? kSib : kSib * 0.05f );
                fullEnv += ( std::fabs( x[i] ) - fullEnv ) * kDet * 0.25f;
                const float over = gainToDb( sibEnv ) - gainToDb( fullEnv * ratio );
                const float want = over > 0 ? -std::min( range, over * 1.5f ) : 0.f;
                dsGr += ( want - dsGr ) * ( want < dsGr ? 0.3f : 0.002f );
                dsGain = dbToGain( dsGr );
                const float hi = sibHp.run( x[i] );
                x[i] -= ( 1.f - dsGain ) * hi;
            }
        }
        else dsGr = 0;

        const float l0 = level;
        level = dbToGain( ( s.level - 0.5f ) * 24.f );
        for( int i = 0; i < n; ++i ) x[i] *= l0 + ( level - l0 ) * (float)( i + 1 ) / (float)n;
    }
}
