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
        };

        const char* modNames[] = { "Phaser", "Flanger", "Chorus", "Tremolo", "Auto-Pan" };
        const char* delayNames[] = { "Tape", "Digital", "Ping-Pong" };
        const char* reverbNames[] = { "Spring", "Room", "Hall", "Studio Plate" };

        // knob -> real units
        float driveGain( float v ) { return juce::Decibels::decibelsToGain( 36.f * v ); }
        float driveToneHz( float v ) { return 1000.f * std::pow( 12.f, v ); }
        float driveLevelGain( float v ) { return juce::Decibels::decibelsToGain( -18.f + 24.f * v ); }
        float modRateHz( float v ) { return 0.05f * std::pow( 160.f, v ); }
        float delaySeconds( float v ) { return 0.03f * std::pow( 50.f, v ); }
        float delayToneHz( float v ) { return 1500.f * std::pow( 10.f, v ); }
        float reverbToneHz( float v ) { return 1500.f * std::pow( 10.f, v ); }

        int choice( float v, int n ) { return juce::jlimit( 0, n - 1, (int)std::lround( v * (float)( n - 1 ) ) ); }

        // tube-ish: asymmetric soft clip (even harmonics), the DC it makes is removed afterwards
        inline float tube( float x )
        {
            constexpr float bias = 0.25f;
            return std::tanh( x + bias ) - 0.244918662f; // tanh(bias)
        }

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
            case DriveAmount: return "+" + juce::String( juce::roundToInt( 36.f * v ) ) + " dB";
            case DriveTone: return hz( driveToneHz( v ) );
            case DriveLevel: { const int db = juce::roundToInt( -18.f + 24.f * v ); return ( db > 0 ? "+" : "" ) + juce::String( db ) + " dB"; }
            case ModRate: { const float r = modRateHz( v ); return juce::String( r, r < 1.f ? 2 : 1 ) + " Hz"; }
            case DelayTime: return juce::String( juce::roundToInt( 1000.f * delaySeconds( v ) ) ) + " ms";
            case DelayTone: return hz( delayToneHz( v ) );
            case ReverbTone: return hz( reverbToneHz( v ) );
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
        reset();
    }

    void Effects::reset()
    {
        for( int c = 0; c < 2; ++c )
        {
            driveTone[c].z = driveDc[c].z = 0;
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
        for( auto p : { DriveOn, ModOn, DelayOn, ReverbOn } )
            any |= s[(size_t)p] > 0.5f || ( !first && cur[(size_t)p] > 0.0005f );
        if( !any )
        {
            if( !first ) { reset(); }
            return;
        }
        if( first )
        {
            cur = s;
            for( auto p : { DriveOn, ModOn, DelayOn, ReverbOn } ) cur[(size_t)p] = 0.f; // fade in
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
    }

    // Ramp from the old value to the new across the chunk.
    struct Ramp
    {
        float v, step;
        Ramp( float a, float b, int n ) : v( a ), step( ( b - a ) / (float)juce::jmax( 1, n ) ) {}
        float next() { v += step; return v; }
    };

    // ---- Drive: tube overdrive ----------------------------------------------------------------
    void Effects::drive( float* l, float* r, int n, const Settings& from )
    {
        Ramp on( from[DriveOn], cur[DriveOn], n );
        Ramp gain( driveGain( from[DriveAmount] ), driveGain( cur[DriveAmount] ), n );
        Ramp level( driveLevelGain( from[DriveLevel] ), driveLevelGain( cur[DriveLevel] ), n );
        for( int c = 0; c < 2; ++c )
        {
            driveTone[c].set( driveToneHz( cur[DriveTone] ), sr );
            driveDc[c].set( 12.f, sr );
        }
        for( int i = 0; i < n; ++i )
        {
            const float w = on.next(), g = gain.next(), lv = level.next();
            // keep the loudness about the same as the knob turns: a 0.25 peak comes out at 0.25
            const float comp = 0.25f / std::tanh( 0.25f * g );
            float* ch[2] = { l, r };
            for( int c = 0; c < 2; ++c )
            {
                const float x = ch[c][i];
                float y = tube( x * g ) * comp;
                y = y - driveDc[c].lp( y ); // DC block
                y = driveTone[c].lp( y ) * lv;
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
}
