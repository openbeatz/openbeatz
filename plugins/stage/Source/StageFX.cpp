// OpenBeatz Stage effects (see StageFX.h).
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "StageFX.h"
#include <cmath>

namespace stagefx
{
    namespace
    {
        constexpr float pi = juce::MathConstants<float>::pi;
        constexpr float twoPi = juce::MathConstants<float>::twoPi;

        struct ParamInfo { const char* name; const char* key; float def; int choices; bool sw; };
        const ParamInfo table[NumParams] = {
            { "Drive", "driveOn", 0.f, 0, true },
            { "Drive", "driveAmount", 0.35f, 0, false },
            { "Tone", "driveTone", 0.6f, 0, false },
            { "Level", "driveLevel", 0.75f, 0, false },
            { "Mod", "modOn", 0.f, 0, true },
            { "Type", "modType", 0.f, NumModKinds, false },
            { "Rate", "modRate", 0.35f, 0, false },
            { "Depth", "modDepth", 0.6f, 0, false },
            { "Mix", "modMix", 0.5f, 0, false },
            { "Delay", "delayOn", 0.f, 0, true },
            { "Type", "delayType", 0.f, NumDelayKinds, false },
            { "Time", "delayTime", 0.6f, 0, false },
            { "Repeats", "delayFeedback", 0.35f, 0, false },
            { "Tone", "delayTone", 0.5f, 0, false },
            { "Mix", "delayMix", 0.25f, 0, false },
            { "Reverb", "reverbOn", 0.f, 0, true },
            { "Type", "reverbType", 1.f / 3.f, NumReverbKinds, false },
            { "Decay", "reverbDecay", 0.5f, 0, false },
            { "Tone", "reverbTone", 0.55f, 0, false },
            { "Mix", "reverbMix", 0.25f, 0, false },
            { "Lofi", "lofiOn", 0.f, 0, true },
            { "Type", "lofiType", 0.f, NumLofiKinds, false },
            { "Age", "lofiAge", 0.4f, 0, false },
            { "Wobble", "lofiWobble", 0.3f, 0, false },
            { "Noise", "lofiNoise", 0.3f, 0, false },
            { "Tone", "lofiTone", 0.75f, 0, false },
        };

        const char* modNames[] = { "Phaser", "Flanger", "Chorus", "Tremolo", "Auto-Pan" };
        const char* delayNames[] = { "Tape", "Digital", "Ping-Pong" };
        const char* reverbNames[] = { "Spring", "Room", "Hall", "Studio Plate" };
        const char* lofiNames[] = { "Tape", "Vinyl", "Sampler" };

        // knob -> real units
        float driveToneHz( float v ) { return 1000.f * std::pow( 12.f, v ); }
        float driveLevelGain( float v ) { return juce::Decibels::decibelsToGain( -18.f + 24.f * v ); }
        float modRateHz( float v ) { return 0.05f * std::pow( 160.f, v ); }
        float delaySeconds( float v ) { return 0.03f * std::pow( 50.f, v ); }
        float delayToneHz( float v ) { return 1500.f * std::pow( 10.f, v ); }
        float reverbToneHz( float v ) { return 1500.f * std::pow( 10.f, v ); }
        float lofiToneHz( float v ) { return 1800.f * std::pow( 12.f, v ); } // 1.8 kHz .. 21.6 kHz (open)

        int choice( float v, int n ) { return juce::jlimit( 0, n - 1, (int)std::lround( v * (float)( n - 1 ) ) ); }

        // first-order all-pass
        inline float allpass( float x, float a, float& z )
        {
            const float y = a * x + z;
            z = x - a * y;
            return y;
        }

        // Freeverb tunings (at 44.1 kHz), our own implementation
        const int combTune[8] = { 1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617 };
        const int apTune[4] = { 556, 441, 341, 225 };
        constexpr int stereoSpread = 23;
        constexpr float maxRoomScale = 1.5f;
    }

    const char* paramName( int p ) { return juce::isPositiveAndBelow( p, (int)NumParams ) ? table[p].name : ""; }
    const char* paramKey( int p ) { return juce::isPositiveAndBelow( p, (int)NumParams ) ? table[p].key : ""; }
    float defaultValue( int p ) { return juce::isPositiveAndBelow( p, (int)NumParams ) ? table[p].def : 0.f; }
    bool isSwitch( int p ) { return juce::isPositiveAndBelow( p, (int)NumParams ) && table[p].sw; }
    int numChoices( int p ) { return juce::isPositiveAndBelow( p, (int)NumParams ) ? table[p].choices : 0; }

    const char* choiceName( int p, int index )
    {
        switch( p )
        {
            case ModType: return modNames[juce::jlimit( 0, (int)NumModKinds - 1, index )];
            case DelayType: return delayNames[juce::jlimit( 0, (int)NumDelayKinds - 1, index )];
            case ReverbType: return reverbNames[juce::jlimit( 0, (int)NumReverbKinds - 1, index )];
            case LofiType: return lofiNames[juce::jlimit( 0, (int)NumLofiKinds - 1, index )];
            default: return "";
        }
    }

    int choiceIndex( int p, float v ) { return numChoices( p ) > 0 ? choice( v, numChoices( p ) ) : 0; }
    float choiceValue( int p, int index ) { const int n = numChoices( p ); return n > 1 ? (float)juce::jlimit( 0, n - 1, index ) / (float)( n - 1 ) : 0.f; }

    juce::String valueText( int p, float v )
    {
        auto pct = [&] { return juce::String( juce::roundToInt( v * 100.f ) ) + "%"; };
        auto hz = []( float f ) { return f >= 1000.f ? juce::String( f / 1000.f, 1 ) + " kHz" : juce::String( juce::roundToInt( f ) ) + " Hz"; };
        if( isSwitch( p ) ) return v > 0.5f ? "On" : "Off";
        if( numChoices( p ) > 0 ) return choiceName( p, choice( v, numChoices( p ) ) );
        switch( p )
        {
            case DriveAmount: return pct();
            case DriveTone: return hz( driveToneHz( v ) );
            case DriveLevel: { const int db = juce::roundToInt( -18.f + 24.f * v ); return ( db > 0 ? "+" : "" ) + juce::String( db ) + " dB"; }
            case ModRate: { const float r = modRateHz( v ); return juce::String( r, r < 1.f ? 2 : 1 ) + " Hz"; }
            case DelayTime: return juce::String( juce::roundToInt( 1000.f * delaySeconds( v ) ) ) + " ms";
            case DelayTone: return hz( delayToneHz( v ) );
            case ReverbTone: return hz( reverbToneHz( v ) );
            case LofiTone: return v > 0.97f ? juce::String( "Open" ) : hz( lofiToneHz( v ) );
            default: return pct();
        }
    }

    Settings defaults()
    {
        Settings s{};
        for( int p = 0; p < NumParams; ++p ) s[(size_t)p] = defaultValue( p );
        return s;
    }

    // ---- building blocks ----------------------------------------------------------------------
    void Delay::setMax( int samples )
    {
        int size = 16;
        while( size < samples + 4 ) size <<= 1;
        buf.assign( (size_t)size, 0.f );
        mask = size - 1;
        w = 0;
    }

    void Delay::clear() { std::fill( buf.begin(), buf.end(), 0.f ); }

    float Delay::tap( float samplesAgo ) const
    {
        const int i = (int)samplesAgo;
        const float f = samplesAgo - (float)i;
        const float a = tapInt( i ), b = tapInt( i + 1 );
        return a + f * ( b - a );
    }

    // ---- the chain ----------------------------------------------------------------------------
    void Effects::prepare( double sampleRate, int maxBlock )
    {
        sr = (float)sampleRate;
        juce::ignoreUnused( maxBlock );
        monoScratch.assign( 256, 0.f );
        driveAmp.prepare( sr );
        wetL.assign( (size_t)juce::jmax( 256, maxBlock ), 0.f ), wetR.assign( (size_t)juce::jmax( 256, maxBlock ), 0.f );
        const float k = sr / 44100.f;
        for( int c = 0; c < 2; ++c )
        {
            modLine[c].setMax( (int)( sr * 0.05f ) );
            dl[c].setMax( (int)( sr * 1.6f ) );
            for( int i = 0; i < 8; ++i ) comb[c][(size_t)i].d.setMax( (int)( ( combTune[i] + stereoSpread ) * k * maxRoomScale ) );
            for( int i = 0; i < 4; ++i ) ap[c][(size_t)i].d.setMax( (int)( ( apTune[i] + stereoSpread ) * k * maxRoomScale ) );
            preDelay[c].setMax( (int)( sr * 0.05f ) );
            springLoop[c].setMax( (int)( sr * 0.06f ) );
        }
        reverbKindBuilt = -1;
        lofi.prepare( sr );
        reset();
    }

    void Effects::reset()
    {
        for( int c = 0; c < 2; ++c )
        {
            driveTone[c].z = driveDc[c].z = 0;
        driveAmp.reset();
            std::fill( std::begin( apState[c] ), std::end( apState[c] ), 0.f );
            phaserFb[c] = 0;
            modLine[c].clear();
            dl[c].clear();
            dlTone[c].z = 0;
            for( auto& cb : comb[c] ) { cb.d.clear(); cb.store = 0; }
            for( auto& a : ap[c] ) a.d.clear();
            preDelay[c].clear();
            std::fill( std::begin( springAp[c] ), std::end( springAp[c] ), 0.f );
            springLoop[c].clear();
            springLp[c].z = springHp[c].z = 0;
            springFb[c] = 0;
        }
        lofi.reset();
        first = true;
    }

    bool Effects::isIdle() const
    {
        return first; // process() resets once everything is off and faded out
    }

    void Effects::process( juce::AudioBuffer<float>& buffer, const Settings& s )
    {
        const int chans = buffer.getNumChannels();
        if( chans == 0 ) return;
        // nothing on and nothing still fading out: leave the sound exactly as it is
        bool any = false;
        for( auto p : { DriveOn, ModOn, DelayOn, ReverbOn, LofiOn } )
            any |= s[(size_t)p] > 0.5f || ( !first && cur[(size_t)p] > 0.0005f );
        if( !any )
        {
            if( !first ) { reset(); }
            return;
        }
        if( first )
        {
            cur = s;
            for( auto p : { DriveOn, ModOn, DelayOn, ReverbOn, LofiOn } ) cur[(size_t)p] = 0.f; // fade in
            dlTime = delaySeconds( s[DelayTime] );
            first = false;
        }

        const int n = buffer.getNumSamples();
        for( int start = 0; start < n; start += 256 )
        {
            const int len = juce::jmin( 256, n - start );
            float* l = buffer.getWritePointer( 0, start );
            if( chans > 1 )
                processChunk( l, buffer.getWritePointer( 1, start ), len, s );
            else
            {
                std::copy( l, l + len, monoScratch.data() );
                processChunk( l, monoScratch.data(), len, s );
                for( int i = 0; i < len; ++i ) l[i] = 0.5f * ( l[i] + monoScratch[(size_t)i] );
            }
        }
    }

    void Effects::processChunk( float* l, float* r, int n, const Settings& target )
    {
        // knobs glide (about 30 ms); "from" is where each knob was at the start of this chunk
        const Settings from = cur;
        const float k = 1.f - std::exp( -(float)n / ( sr * 0.03f ) );
        for( int p = 0; p < NumParams; ++p )
        {
            if( numChoices( p ) > 0 ) { cur[(size_t)p] = target[(size_t)p]; continue; }
            if( isSwitch( p ) ) // switches fade in / out in a straight line over 20 ms
            {
                const float step = (float)n / ( sr * 0.02f );
                cur[(size_t)p] = juce::jlimit( cur[(size_t)p] - step, cur[(size_t)p] + step, target[(size_t)p] > 0.5f ? 1.f : 0.f );
                continue;
            }
            const float t = target[(size_t)p];
            cur[(size_t)p] += ( t - cur[(size_t)p] ) * k;
            if( std::abs( cur[(size_t)p] - t ) < 1.0e-4f ) cur[(size_t)p] = t;
        }

        if( from[DriveOn] > 0.f || cur[DriveOn] > 0.f ) drive( l, r, n, from );
        if( from[ModOn] > 0.f || cur[ModOn] > 0.f ) mod( l, r, n, from );
        if( from[DelayOn] > 0.f || cur[DelayOn] > 0.f ) delay( l, r, n, from );
        if( from[ReverbOn] > 0.f || cur[ReverbOn] > 0.f ) reverb( l, r, n, from );
        if( from[LofiOn] > 0.f || cur[LofiOn] > 0.f ) lofi.process( l, r, n, from[LofiOn], cur[LofiOn], from, cur );
    }

    // Ramp from the old value to the new across the chunk.
    struct Ramp
    {
        float v, step;
        Ramp( float a, float b, int n ) : v( a ), step( ( b - a ) / (float)juce::jmax( 1, n ) ) {}
        float next() { v += step; return v; }
    };

    // ---- Drive: tube overdrive ----------------------------------------------------------------
    // The OpenBeatz tube amp (plugins/common/OBZTube.h): two 12AX7 stages, push-pull power stage
    // with sag, 4x oversampled. Drive is its Drive (clean and warm at the bottom, real crunch past
    // ~70%, level kept even), Tone is bright-and-tight to warm-and-round (the amp's Warmth, plus a
    // gentle top roll-off after it), Level trims the output.
    void Effects::drive( float* l, float* r, int n, const Settings& from )
    {
        if( (size_t)n > wetL.size() ) { wetL.resize( (size_t)n ), wetR.resize( (size_t)n ); } // only if a host breaks its promise
        Ramp on( from[DriveOn], cur[DriveOn], n );
        Ramp level( driveLevelGain( from[DriveLevel] ), driveLevelGain( cur[DriveLevel] ), n );
        driveAmp.setDrive( cur[DriveAmount] );
        driveAmp.setWarmth( 1.f - cur[DriveTone] );
        for( int c = 0; c < 2; ++c ) driveTone[c].set( driveToneHz( 0.35f + 0.65f * cur[DriveTone] ), sr );
        std::copy( l, l + n, wetL.data() ), std::copy( r, r + n, wetR.data() );
        driveAmp.process( wetL.data(), r == l ? nullptr : wetR.data(), n );
        float* wet[2] = { wetL.data(), r == l ? wetL.data() : wetR.data() };
        for( int i = 0; i < n; ++i )
        {
            const float w = on.next(), lv = level.next();
            float* ch[2] = { l, r };
            for( int c = 0; c < ( r == l ? 1 : 2 ); ++c )
            {
                const float x = ch[c][i];
                const float y = driveTone[c].lp( wet[c][i] ) * lv;
                ch[c][i] = x + w * ( y - x );
            }
        }
    }

    // ---- Mod: phaser, flanger, chorus, tremolo, auto-pan --------------------------------------
    void Effects::mod( float* l, float* r, int n, const Settings& from )
    {
        const int kind = choice( cur[ModType], NumModKinds );
        Ramp on( from[ModOn], cur[ModOn], n );
        Ramp mix( from[ModMix], cur[ModMix], n );
        Ramp depth( from[ModDepth], cur[ModDepth], n );
        const double inc = modRateHz( cur[ModRate] ) / sr;
        float* ch[2] = { l, r };

        for( int i = 0; i < n; ++i )
        {
            const float w = on.next(), m = mix.next(), d = depth.next();
            lfo += inc;
            if( lfo >= 1.0 ) lfo -= 1.0;
            const float ph = (float)lfo;

            if( kind == Phaser )
            {
                for( int c = 0; c < 2; ++c )
                {
                    const float s = 0.5f + 0.5f * std::sin( twoPi * ( ph + 0.25f * (float)c ) );
                    const float f = 180.f * std::pow( 1.f + 22.f * d, s ); // 180 Hz up to ~4 kHz
                    const float t = std::tan( pi * juce::jmin( f, sr * 0.45f ) / sr );
                    const float a = ( t - 1.f ) / ( t + 1.f );
                    const float x = ch[c][i];
                    float y = x + 0.55f * phaserFb[c];
                    for( int st = 0; st < 6; ++st ) y = allpass( y, a, apState[c][st] );
                    phaserFb[c] = y;
                    const float wet = x * ( 1.f - 0.5f * m ) + y * 0.5f * m;
                    ch[c][i] = x + w * ( wet - x );
                }
            }
            else if( kind == Flanger || kind == Chorus )
            {
                for( int c = 0; c < 2; ++c )
                {
                    const float x = ch[c][i];
                    float wet;
                    if( kind == Flanger )
                    {
                        const float s = 0.5f - 0.5f * std::cos( twoPi * ( ph + 0.25f * (float)c ) );
                        const float ms = 0.4f + 6.f * d * s;
                        wet = modLine[c].tap( juce::jmax( 1.f, ms * 0.001f * sr ) );
                        modLine[c].push( x + 0.6f * wet );
                    }
                    else
                    {
                        // two voices per side, spread across the stereo field
                        const float s1 = std::sin( twoPi * ( ph + 0.33f * (float)c ) );
                        const float s2 = std::sin( twoPi * ( ph * 0.8f + 0.5f + 0.33f * (float)c ) );
                        const float a = ( 9.f + 5.f * d * s1 ) * 0.001f * sr;
                        const float b = ( 14.f + 6.f * d * s2 ) * 0.001f * sr;
                        modLine[c].push( x );
                        wet = 0.5f * ( modLine[c].tap( a ) + modLine[c].tap( b ) ) * 1.4f;
                    }
                    const float out = x * ( 1.f - 0.5f * m ) + wet * 0.5f * m;
                    ch[c][i] = x + w * ( out - x );
                }
            }
            else if( kind == Tremolo )
            {
                const float s = 0.5f - 0.5f * std::cos( twoPi * ph );
                const float g = 1.f - w * d * juce::jlimit( 0.f, 1.f, 0.4f + m ) * s;
                l[i] *= g;
                r[i] *= g;
            }
            else // AutoPan
            {
                const float s = std::sin( twoPi * ph ) * d * juce::jlimit( 0.f, 1.f, 0.4f + m ) * w;
                const float mono = 0.5f * ( l[i] + r[i] );
                const float gl = std::sqrt( 0.5f * ( 1.f - s ) ), gr = std::sqrt( 0.5f * ( 1.f + s ) );
                const float amt = std::abs( s );
                l[i] = l[i] * ( 1.f - amt ) + mono * 1.41421356f * gl * amt;
                r[i] = r[i] * ( 1.f - amt ) + mono * 1.41421356f * gr * amt;
            }
        }
    }

    // ---- Delay: tape echo, clean digital, ping-pong ---------------------------------------------
    void Effects::delay( float* l, float* r, int n, const Settings& from )
    {
        const int kind = choice( cur[DelayType], NumDelayKinds );
        Ramp on( from[DelayOn], cur[DelayOn], n );
        Ramp mix( from[DelayMix], cur[DelayMix], n );
        const float target = delaySeconds( cur[DelayTime] );
        const float fb = juce::jmin( 0.95f, cur[DelayFeedback] * 0.95f );
        const float toneHz = delayToneHz( cur[DelayTone] ) * ( kind == Tape ? 0.45f : 1.f );
        for( auto& t : dlTone ) t.set( toneHz, sr );
        // the time glides to a new setting (on tape you hear the pitch bend, like turning the knob of a real echo)
        const float glide = 1.f - std::exp( -1.f / ( sr * ( kind == Tape ? 0.25f : 0.06f ) ) );

        for( int i = 0; i < n; ++i )
        {
            const float w = on.next(), m = mix.next();
            dlTime += ( target - dlTime ) * glide;
            float t = dlTime * sr;
            if( kind == Tape )
            {
                wow += 0.6 / sr;
                if( wow >= 1.0 ) wow -= 1.0;
                t *= 1.f + 0.0018f * std::sin( twoPi * (float)wow ) + 0.0006f * std::sin( twoPi * (float)wow * 7.3f );
            }
            t = juce::jlimit( 1.f, (float)dl[0].mask - 2.f, t );
            const float x0 = l[i], x1 = r[i];
            float e0 = dl[0].tap( t ), e1 = dl[1].tap( kind == PingPong ? t : t * 1.0f );
            float f0 = dlTone[0].lp( e0 ), f1 = dlTone[1].lp( e1 );
            if( kind == Tape ) { f0 = std::tanh( f0 * 1.2f ) / 1.2f; f1 = std::tanh( f1 * 1.2f ) / 1.2f; }
            if( kind == PingPong )
            {
                // the input goes in on the left, then each repeat swaps sides
                dl[0].push( 0.5f * ( x0 + x1 ) * w + f1 * fb );
                dl[1].push( f0 * fb );
            }
            else
            {
                dl[0].push( x0 * w + f0 * fb );
                dl[1].push( x1 * w + f1 * fb );
            }
            l[i] = x0 + w * m * e0;
            r[i] = x1 + w * m * e1;
        }
    }

    // ---- Reverb: spring, room, hall, studio plate -----------------------------------------------
    void Effects::buildReverb( int kind )
    {
        const float k = sr / 44100.f;
        const float scale = kind == Room ? 0.55f : kind == Hall ? 1.45f : kind == Plate ? 0.85f : 0.3f;
        for( int c = 0; c < 2; ++c )
        {
            const int spread = c == 0 ? 0 : stereoSpread;
            for( int i = 0; i < 8; ++i )
            {
                auto& cb = comb[c][(size_t)i];
                cb.len = juce::jlimit( 2, cb.d.mask - 2, (int)( ( combTune[i] + spread ) * k * scale ) );
                cb.d.clear();
                cb.store = 0;
            }
            for( int i = 0; i < 4; ++i )
            {
                auto& a = ap[c][(size_t)i];
                a.len = juce::jlimit( 2, a.d.mask - 2, (int)( ( apTune[i] + spread ) * k * ( kind == Spring ? 0.35f : scale ) ) );
                a.d.clear();
            }
            preDelay[c].clear();
            springLoop[c].clear();
            std::fill( std::begin( springAp[c] ), std::end( springAp[c] ), 0.f );
            springFb[c] = 0;
        }
        reverbKindBuilt = kind;
    }

    void Effects::reverb( float* l, float* r, int n, const Settings& from )
    {
        const int kind = choice( cur[ReverbType], NumReverbKinds );
        if( kind != reverbKindBuilt ) buildReverb( kind );
        Ramp on( from[ReverbOn], cur[ReverbOn], n );
        Ramp mix( from[ReverbMix], cur[ReverbMix], n );
        const float decay = cur[ReverbDecay], tone = cur[ReverbTone];
        float* ch[2] = { l, r };

        if( kind == Spring )
        {
            // A spring tank: the sound runs round a loop of "dispersive" all-passes (the boingy chirp)
            // and a short delay, losing highs and lows each trip.
            const float fb = 0.55f + 0.37f * decay;
            const float level = 0.45f * std::sqrt( 1.f - fb * fb ) / 0.527f; // longer decay builds up: keep the level even
            const int loopLen[2] = { (int)( sr * 0.0337f ), (int)( sr * 0.0391f ) };
            for( int c = 0; c < 2; ++c )
            {
                springLp[c].set( 2500.f + 3500.f * tone, sr );
                springHp[c].set( 140.f, sr );
            }
            for( int i = 0; i < n; ++i )
            {
                const float w = on.next(), m = mix.next();
                const float in = 0.5f * ( l[i] + r[i] ) * w;
                for( int c = 0; c < 2; ++c )
                {
                    float y = in * 0.6f + springFb[c] * fb;
                    for( int st = 0; st < 12; ++st ) y = allpass( y, 0.62f, springAp[c][st] );
                    springLoop[c].push( y );
                    float out = springLoop[c].tapInt( loopLen[c] );
                    out = springLp[c].lp( out );
                    out = out - springHp[c].lp( out );
                    springFb[c] = std::tanh( out );
                    // a little diffusion so it isn't too metallic
                    for( auto& a : ap[c] )
                    {
                        const float b = a.d.tapInt( a.len );
                        a.d.push( out + b * 0.5f );
                        out = b - out;
                    }
                    ch[c][i] += w * m * out * level;
                }
            }
            return;
        }

        // Room / hall / plate: 8 parallel damped combs + 4 all-passes per side (Freeverb-style).
        const float fbase = kind == Room ? 0.70f : kind == Hall ? 0.78f : 0.76f;
        const float fspan = kind == Room ? 0.20f : kind == Hall ? 0.195f : 0.215f;
        const float fb = fbase + fspan * decay;
        const float toneCut = reverbToneHz( tone );
        const float damp = juce::jlimit( 0.f, 0.9f, std::exp( -twoPi * toneCut / sr * 8.f ) * ( kind == Plate ? 0.6f : 1.f ) );
        const float apg = kind == Plate ? 0.65f : 0.5f;
        const int pre = (int)( sr * ( kind == Room ? 0.006f : kind == Hall ? 0.028f : 0.012f ) );
        const float inGain = 0.03f * std::sqrt( 1.f - fb * fb ) / 0.527f; // keep the level even as the decay grows

        for( int i = 0; i < n; ++i )
        {
            const float w = on.next(), m = mix.next();
            for( int c = 0; c < 2; ++c )
            {
                preDelay[c].push( ch[c][i] * w );
                const float in = preDelay[c].tapInt( juce::jmax( 1, pre ) ) * inGain;
                float out = 0;
                for( auto& cb : comb[c] )
                {
                    const float y = cb.d.tapInt( cb.len );
                    cb.store = y * ( 1.f - damp ) + cb.store * damp;
                    cb.d.push( in + cb.store * fb );
                    out += y;
                }
                for( auto& a : ap[c] )
                {
                    const float b = a.d.tapInt( a.len );
                    a.d.push( out + b * apg );
                    out = b - out;
                }
                ch[c][i] += w * m * out;
            }
        }
    }

    // ---- two-pole filters ------------------------------------------------------------------------
    namespace
    {
        struct Coef { float w, cs, sn; };
        Coef coef( float hz, float sr )
        {
            const float w = twoPi * juce::jlimit( 10.f, sr * 0.45f, hz ) / sr;
            return { w, std::cos( w ), std::sin( w ) };
        }
    }

    void Biquad::lowpass( float hz, float q, float sr )
    {
        const auto k = coef( hz, sr );
        const float al = k.sn / ( 2.f * q ), a0 = 1.f + al;
        b0 = ( 1.f - k.cs ) * 0.5f / a0; b1 = ( 1.f - k.cs ) / a0; b2 = b0;
        a1 = -2.f * k.cs / a0; a2 = ( 1.f - al ) / a0;
    }

    void Biquad::highpass( float hz, float q, float sr )
    {
        const auto k = coef( hz, sr );
        const float al = k.sn / ( 2.f * q ), a0 = 1.f + al;
        b0 = ( 1.f + k.cs ) * 0.5f / a0; b1 = -( 1.f + k.cs ) / a0; b2 = b0;
        a1 = -2.f * k.cs / a0; a2 = ( 1.f - al ) / a0;
    }

    void Biquad::bandpass( float hz, float q, float sr )
    {
        const auto k = coef( hz, sr );
        const float al = k.sn / ( 2.f * q ), a0 = 1.f + al;
        b0 = al / a0; b1 = 0; b2 = -al / a0;
        a1 = -2.f * k.cs / a0; a2 = ( 1.f - al ) / a0;
    }

    void Biquad::peak( float hz, float q, float db, float sr )
    {
        const auto k = coef( hz, sr );
        const float A = std::pow( 10.f, db / 40.f ), al = k.sn / ( 2.f * q ), a0 = 1.f + al / A;
        b0 = ( 1.f + al * A ) / a0; b1 = -2.f * k.cs / a0; b2 = ( 1.f - al * A ) / a0;
        a1 = b1; a2 = ( 1.f - al / A ) / a0;
    }

    void Biquad::highShelf( float hz, float db, float sr )
    {
        const auto k = coef( hz, sr );
        const float A = std::pow( 10.f, db / 40.f ), sq = std::sqrt( A ), al = k.sn * 0.70710678f;
        const float a0 = ( A + 1.f ) - ( A - 1.f ) * k.cs + 2.f * sq * al;
        b0 = A * ( ( A + 1.f ) + ( A - 1.f ) * k.cs + 2.f * sq * al ) / a0;
        b1 = -2.f * A * ( ( A - 1.f ) + ( A + 1.f ) * k.cs ) / a0;
        b2 = A * ( ( A + 1.f ) + ( A - 1.f ) * k.cs - 2.f * sq * al ) / a0;
        a1 = 2.f * ( ( A - 1.f ) - ( A + 1.f ) * k.cs ) / a0;
        a2 = ( ( A + 1.f ) - ( A - 1.f ) * k.cs - 2.f * sq * al ) / a0;
    }

    // ---- Lofi: tape deck, vinyl record, old sampler ---------------------------------------------
    // Everything here copies what the real machines do to a sound, not a "bit crusher" effect:
    //  Tape:    the record head boosts the highs (pre-emphasis), the tape squashes them first as it
    //           saturates, playback takes the boost back off, so loud highs soften and round like on
    //           a real deck. Plus the low "head bump", gap loss in the highs, wow and flutter that
    //           drift instead of looping, hiss that breathes with the music, and dropouts on old tape.
    //  Vinyl:   bass folded to mono (as records are cut), worn-groove distortion that only touches the
    //           highs, the slow pitch sway of an off-centre record (33 1/3 rpm = 0.56 Hz), crackle,
    //           the odd pop, surface noise and rumble. Every click is different (random size, pitch, side).
    //  Sampler: a 12-bit-era sampler: input compressor that squashes and pumps a little, a soft input
    //           filter that still lets some grit through, sample-and-hold at a low rate, coarse levels,
    //           then the warm analog output filter those machines had. As if sampled off a record.
    // Age = how worn / how hard (tape drive, groove wear, bits and rate), Wobble = wow and flutter,
    // Noise = hiss / crackle, Tone = playback brightness.

    namespace
    {
        // 4-point Hermite read: smooth enough that wow and flutter never add their own fizz
        inline float hermite( const Delay& d, float samplesAgo )
        {
            const int i = (int)samplesAgo;
            const float f = samplesAgo - (float)i;
            const float xm1 = d.tapInt( i - 1 ), x0 = d.tapInt( i ), x1 = d.tapInt( i + 1 ), x2 = d.tapInt( i + 2 );
            const float c1 = 0.5f * ( x1 - xm1 );
            const float c2 = xm1 - 2.5f * x0 + 2.f * x1 - 0.5f * x2;
            const float c3 = 0.5f * ( x2 - xm1 ) + 1.5f * ( x0 - x1 );
            return ( ( c3 * f + c2 ) * f + c1 ) * f + x0;
        }
        inline float db( float d ) { return std::pow( 10.f, d / 20.f ); }
    }

    float Lofi::uni()
    {
        seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
        return (float)( seed >> 8 ) * ( 1.f / 16777216.f );
    }

    float Lofi::noise() { return 2.f * uni() - 1.f; }

    void Lofi::prepare( float sampleRate )
    {
        sr = sampleRate;
        for( auto& d : line ) d.setMax( (int)( sr * 0.03f ) );
        reset();
    }

    void Lofi::reset()
    {
        for( int c = 0; c < 2; ++c )
        {
            line[c].clear();
            for( auto* b : { &preEmph[c], &deEmph[c], &headBump[c], &gapLoss[c], &rumbleHp[c], &wearLoss[c], &clickRes[c],
                             &popRes[c], &aaf[c], &recon[c], &toneLp[c] } )
                b->clear();
            satPrev[c] = 0; satDc[c].z = 0; dropLp[c].z = 0; wearLp[c].z = 0;
            hissLp[c].z = hissHp[c].z = surfLp[c].z = 0;
            held[c] = 0;
        }
        sideLp.z = rumbleLp.z = 0;
        rumbleState = 0;
        clickEnv = popEnv = 0;
        compEnv = 0;
        holdPh = 0;
        dropGain = dropTarget = 1.f; dropLeft = 0;
        follow = silence = 0; noiseGate = 1.f;
        kindBuilt = -1;
    }

    void Lofi::process( float* l, float* r, int n, float onFrom, float onTo, const Settings& from, const Settings& to )
    {
        const int kind = choice( to[LofiType], NumLofiKinds );
        if( kind != kindBuilt )
        {
            const auto keepLine0 = line[0].buf, keepLine1 = line[1].buf; // the transport keeps running
            reset();
            line[0].buf = keepLine0; line[1].buf = keepLine1;
            kindBuilt = kind;
        }
        const float age = to[LofiAge];

        // filters for this chunk (they follow the knobs every 256 samples at most)
        for( int c = 0; c < 2; ++c )
        {
            toneLp[c].lowpass( lofiToneHz( to[LofiTone] ), 0.707f, sr );
            hissLp[c].set( 7500.f, sr );
            hissHp[c].set( 350.f, sr );
            surfLp[c].set( 2200.f, sr );
            if( kind == TapeDeck )
            {
                preEmph[c].highShelf( 2800.f, 9.f, sr );
                deEmph[c].highShelf( 2800.f, -9.f, sr );
                headBump[c].peak( 62.f + 20.f * age, 0.9f, 1.2f + 2.8f * age, sr );
                gapLoss[c].lowpass( 17000.f * std::pow( 0.38f, age ), 0.62f, sr );
                dropLp[c].set( 1800.f, sr );
                satDc[c].set( 8.f, sr );
            }
            else if( kind == Vinyl )
            {
                wearLp[c].set( 3000.f, sr );
                wearLoss[c].lowpass( 18000.f * std::pow( 0.45f, age ), 0.6f, sr );
                rumbleHp[c].highpass( 24.f, 0.6f, sr );
            }
            else
            {
                const float rate = juce::jmin( sr, 44100.f * std::pow( 0.18f, age ) );
                aaf[c].lowpass( 0.5f * rate, 0.75f, sr );
                recon[c].lowpass( 0.42f * rate, 0.95f, sr );
            }
        }
        sideLp.set( 150.f, sr );
        rumbleLp.set( 30.f, sr );

        // sampler: rate and bits
        const float holdRate = juce::jmin( sr, 44100.f * std::pow( 0.18f, age ) );
        const float levels = std::pow( 2.f, 15.f - 8.5f * age ); // 16 bits .. about 7.5
        const float thr = db( -9.f - 14.f * age );
        const float makeup = std::pow( 1.f / thr, 0.22f );
        const float atk = 1.f - std::exp( -1.f / ( sr * 0.002f ) ), rel = 1.f - std::exp( -1.f / ( sr * 0.12f ) );

        // transport: wow (slow sway) and flutter (fast shimmer), as pitch deviation
        const float wowHz = kind == TapeDeck ? 0.62f : kind == Vinyl ? 0.5556f : 0.3f;
        const float wowMax = kind == TapeDeck ? 0.011f : kind == Vinyl ? 0.008f : 0.004f;
        const float flutHz = 7.3f, flutMax = kind == TapeDeck ? 0.0016f : kind == Vinyl ? 0.0005f : 0.f;
        const float driftGlide = 1.f / ( sr * 0.45f ), driftChance = 1.f / ( sr * 0.8f );

        // noise levels
        const float followRel = std::exp( -1.f / ( sr * 0.3f ) );
        const float gateGlide = 1.f / ( sr * 0.6f );

        Ramp on( onFrom, onTo, n );
        Ramp wob( from[LofiWobble], to[LofiWobble], n );
        Ramp nzr( from[LofiNoise], to[LofiNoise], n );
        Ramp ager( from[LofiAge], to[LofiAge], n );
        float* ch[2] = { l, r };

        for( int i = 0; i < n; ++i )
        {
            const float w = on.next(), wb = wob.next(), nz = nzr.next(), ag = ager.next();
            const float x[2] = { l[i], r[i] };
            float y[2] = { x[0], x[1] };

            // the noise rests (down to a third) after a few seconds of silence, like a gate on a stage rig
            const float lvl = juce::jmax( std::abs( x[0] ), std::abs( x[1] ) );
            follow = lvl > follow ? lvl : follow * followRel;
            silence = follow > 0.001f ? 0.f : silence + 1.f / sr;
            noiseGate += ( ( silence < 2.5f ? 1.f : 0.35f ) - noiseGate ) * gateGlide;

            if( kind == TapeDeck )
            {
                const float g = db( 16.f * ag );
                const float comp = 0.3f / std::tanh( 0.3f * g );
                // dropouts: worn tape now and then loses touch with the head for a moment
                if( dropLeft > 0 ) { if( --dropLeft == 0 ) dropTarget = 1.f; }
                else if( ag > 0.55f && uni() < ( ag - 0.55f ) * 1.4f / sr )
                {
                    dropLeft = (int)( sr * ( 0.025f + 0.09f * uni() ) );
                    dropTarget = 0.3f + 0.45f * uni();
                }
                dropGain += ( dropTarget - dropGain ) * ( 1.f / ( sr * 0.006f ) );
                for( int c = 0; c < 2; ++c )
                {
                    const float u = preEmph[c].run( y[c] ) * g;
                    // magnetic saturation: soft, a touch lopsided (bias), and a little slow to follow
                    // (hysteresis): the core reacts to where it was a moment ago, not only to now
                    const float m = u + 0.1f * ( u - satPrev[c] );
                    satPrev[c] = u;
                    float s = std::tanh( m + 0.06f ) - 0.05992810f; // tanh(0.06)
                    s -= satDc[c].lp( s );
                    s = deEmph[c].run( s * comp );
                    s = headBump[c].run( s );
                    s = gapLoss[c].run( s );
                    y[c] = dropGain * s + ( 1.f - dropGain ) * 0.6f * dropLp[c].lp( s );
                }
            }
            else if( kind == Vinyl )
            {
                // bass in the middle (records are cut that way)
                const float mid = 0.5f * ( y[0] + y[1] );
                float side = 0.5f * ( y[0] - y[1] );
                side -= sideLp.lp( side );
                y[0] = mid + side; y[1] = mid - side;
                const float k = 1.f + 9.f * ag;
                for( int c = 0; c < 2; ++c )
                {
                    // worn grooves: the stylus can't trace loud highs cleanly any more
                    const float low = wearLp[c].lp( y[c] );
                    const float hf = std::tanh( ( y[c] - low ) * k ) / k;
                    float s = low + hf;
                    s = std::tanh( s * 1.15f ) / 1.15f;
                    s = wearLoss[c].run( s );
                    y[c] = rumbleHp[c].run( s );
                }
            }
            else
            {
                // input compressor (linked)
                const float a = juce::jmax( std::abs( y[0] ), std::abs( y[1] ) );
                compEnv += ( a - compEnv ) * ( a > compEnv ? atk : rel );
                const float gr = compEnv > thr ? std::pow( thr / compEnv, 0.72f ) : 1.f;
                for( int c = 0; c < 2; ++c ) y[c] = aaf[c].run( y[c] * gr * makeup );
                holdPh += holdRate / sr;
                if( holdPh >= 1.0 )
                {
                    holdPh -= 1.0;
                    for( int c = 0; c < 2; ++c )
                        held[c] = std::round( juce::jlimit( -1.2f, 1.2f, y[c] ) * levels ) / levels;
                }
                for( int c = 0; c < 2; ++c )
                {
                    const float s = recon[c].run( held[c] );
                    y[c] = std::tanh( s * 1.1f ) / 1.1f;
                }
            }

            // transport: wow and flutter drift like a real motor and belt, never a clean loop
            if( uni() < driftChance ) wowDrift2 = noise();
            if( uni() < driftChance * 6.f ) flutDrift2 = noise();
            wowDrift += ( wowDrift2 - wowDrift ) * driftGlide;
            flutDrift += ( flutDrift2 - flutDrift ) * driftGlide * 4.f;
            wowPh += wowHz * ( 1.f + ( kind == Vinyl ? 0.02f : 0.3f ) * wowDrift ) / sr;
            flutPh += flutHz * ( 1.f + 0.25f * flutDrift ) / sr;
            flut2Ph += 11.7f * ( 1.f - 0.2f * flutDrift ) / sr;
            if( wowPh >= 1.0 ) wowPh -= 1.0;
            if( flutPh >= 1.0 ) flutPh -= 1.0;
            if( flut2Ph >= 1.0 ) flut2Ph -= 1.0;
            float wowShape;
            if( kind == TapeDeck ) wowShape = std::sin( twoPi * (float)wowPh ) * ( 0.7f + 0.3f * wowDrift );
            else if( kind == Vinyl ) wowShape = std::sin( twoPi * (float)wowPh );
            else wowShape = 0.6f * std::sin( twoPi * (float)wowPh ) + 0.4f * wowDrift;
            const float flutShape = 0.7f * std::sin( twoPi * (float)flutPh ) + 0.3f * std::sin( twoPi * (float)flut2Ph );
            const float wDepth = wowMax * wb * std::sqrt( wb ) / ( twoPi * wowHz ) * sr;
            const float fDepth = flutMax * wb / ( twoPi * flutHz ) * sr;
            const float d = juce::jlimit( 2.f, (float)line[0].mask - 4.f, 2.f + wDepth * ( 1.f + wowShape ) + fDepth * ( 1.f + flutShape ) );
            for( int c = 0; c < 2; ++c )
            {
                line[c].push( y[c] );
                y[c] = hermite( line[c], d );
            }

            // noise
            float nsum[2] = { 0, 0 };
            if( nz > 0.f )
            {
                const float hissAmp = kind == TapeDeck ? db( -76.f + 42.f * nz ) * ( 1.f + 2.5f * juce::jmin( follow, 0.3f ) )
                                    : kind == Vinyl ? db( -84.f + 34.f * nz ) : db( -84.f + 32.f * nz );
                for( int c = 0; c < 2; ++c )
                {
                    float h = hissLp[c].lp( noise() );
                    h -= hissHp[c].lp( h );
                    nsum[c] += h * hissAmp * 2.f;
                }
                if( kind != TapeDeck )
                {
                    const float scale = kind == Vinyl ? 1.f : 0.6f;
                    // crackle: little clicks, each one a different size, pitch and place
                    const float rate = nz * ( 3.f + 45.f * nz + 25.f * ag ) * scale;
                    if( uni() < rate / sr )
                    {
                        const float u = juce::jmax( 1.0e-4f, uni() );
                        clickAmp = db( -42.f + 20.f * nz ) * juce::jmin( 5.f, 0.25f - 0.8f * std::log( u ) ) * ( uni() < 0.5f ? -1.f : 1.f );
                        const float f = 1000.f * std::pow( 7.f, uni() );
                        const float q = 0.8f + 1.5f * uni();
                        for( auto& b : clickRes ) b.bandpass( f, q, sr );
                        clickEnv = 1.f;
                        clickDecay = std::exp( -1.f / ( sr * ( 0.00015f + 0.0007f * uni() ) ) );
                        const float pan = uni();
                        clickPanL = std::sqrt( 1.f - 0.7f * pan ); clickPanR = std::sqrt( 0.3f + 0.7f * pan );
                    }
                    // pops: the rare bigger thump of dust or a scratch
                    if( uni() < nz * nz * 0.5f * scale / sr )
                    {
                        popAmp = db( -32.f + 12.f * nz ) * ( 0.5f + uni() ) * ( uni() < 0.5f ? -1.f : 1.f );
                        const float f = 220.f + 700.f * uni();
                        for( auto& b : popRes ) b.bandpass( f, 0.9f, sr );
                        popEnv = 1.f;
                        popDecay = std::exp( -1.f / ( sr * ( 0.0015f + 0.004f * uni() ) ) );
                    }
                    if( clickEnv > 1.0e-4f )
                    {
                        const float e = noise() * clickEnv * clickAmp;
                        clickEnv *= clickDecay;
                        nsum[0] += clickRes[0].run( e ) * clickPanL * 3.f;
                        nsum[1] += clickRes[1].run( e ) * clickPanR * 3.f;
                    }
                    else { nsum[0] += clickRes[0].run( 0.f ) * 3.f * clickPanL; nsum[1] += clickRes[1].run( 0.f ) * 3.f * clickPanR; }
                    {
                        const float e = popEnv > 1.0e-4f ? ( 0.6f + 0.4f * noise() ) * popEnv * popAmp : 0.f;
                        popEnv *= popDecay;
                        const float p = popRes[0].run( e ) * 2.f;
                        nsum[0] += p; nsum[1] += p;
                    }
                    // surface noise and rumble (records only)
                    if( kind == Vinyl )
                    {
                        const float surf = db( -78.f + 30.f * nz );
                        for( int c = 0; c < 2; ++c ) nsum[c] += surfLp[c].lp( noise() ) * surf * 2.f;
                        rumbleState = rumbleState * 0.9995f + noise() * 0.03f;
                        const float rb = rumbleLp.lp( rumbleState ) * db( -50.f + 14.f * nz );
                        nsum[0] += rb; nsum[1] += rb;
                    }
                }
            }

            for( int c = 0; c < 2; ++c )
            {
                const float s = toneLp[c].run( y[c] + nsum[c] * noiseGate );
                ch[c][i] = x[c] + w * ( s - x[c] );
            }
        }
    }
}
