// OpenBeatz Poly: a warm 80s-style polysynth in the classic one-oscillator-per-voice layout:
// a rock-steady oscillator (saw, pulse with PWM, sub one octave down, noise) into a smooth
// 4-pole resonant low-pass, one envelope shared by filter and amp, one LFO with delay, a
// high-pass after the voices and the famous stereo bucket-brigade chorus (I, II, I+II).
// Extras for lofi, neo soul and jazz: Age (each voice slightly different and drifting, like an
// old analog synth), Warmth (soft tape-style saturation and a gentle top roll-off), Wow (tape
// pitch wobble), velocity, glide, unison and mod wheel modes.
//
// Written from scratch for OpenBeatz. The filter is a zero-delay-feedback 4-pole (the method in
// Vadim Zavalishin's free book "The Art of VA Filter Design") with saturating stages, like the
// OTA filter chips of the era. Oscillators use polyBLEP anti-aliasing and the voices run at 2x
// the sample rate. The chorus timings follow published measurements of the classic units.
//
// Plain C++17, no JUCE, real-time safe (no allocation or locks in render()).
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "PolyParams.h"

#include <algorithm>
#include <cstdint>

namespace openbeat::poly
{

namespace detail
{
    constexpr double kPi = 3.141592653589793;

    template <typename T> inline T clamp( T v, T lo, T hi ) { return v < lo ? lo : ( v > hi ? hi : v ); }

    inline double polyBlep( double t, double dt )
    {
        if( t < dt ) { t /= dt; return t + t - t * t - 1.0; }
        if( t > 1.0 - dt ) { t = ( t - 1.0 ) / dt; return t * t + t + t + 1.0; }
        return 0.0;
    }

    // Smooth tanh-like saturation.
    inline double sat( double x )
    {
        if( x > 3.0 ) return 1.0;
        if( x < -3.0 ) return -1.0;
        const double x2 = x * x;
        return x * ( 27.0 + x2 ) / ( 27.0 + 9.0 * x2 );
    }

    struct Rng
    {
        uint32_t s = 0x9e3779b9u;
        explicit Rng( uint32_t seed = 0x9e3779b9u ) : s( seed ? seed : 1u ) {}
        float next() // -1..1
        {
            s ^= s << 13; s ^= s >> 17; s ^= s << 5;
            return (float)( (int32_t)s ) * ( 1.0f / 2147483648.0f );
        }
    };

    // Analog-style contour: exponential segments, attack aims past 1 like a capacitor charging.
    struct Env
    {
        enum Stage { Idle, Attack, Decay, Release };
        Stage  stage = Idle;
        double level = 0, aCoef = 0, dCoef = 0, rCoef = 0, sustain = 1;

        void set( double a, double d, double s, double r, double rate )
        {
            aCoef   = 1.0 - std::exp( -1.466 / std::max( 1.0, a * rate ) );
            dCoef   = 1.0 - std::exp( -4.6 / std::max( 1.0, d * rate ) );
            rCoef   = 1.0 - std::exp( -4.6 / std::max( 1.0, r * rate ) );
            sustain = s;
        }
        void trigger() { stage = Attack; }
        void release() { if( stage != Idle ) stage = Release; }
        double tick()
        {
            switch( stage )
            {
                case Attack:
                    level += ( 1.3 - level ) * aCoef;
                    if( level >= 1.0 ) { level = 1.0; stage = Decay; }
                    break;
                case Decay: level += ( sustain - level ) * dCoef; break;
                case Release:
                    level -= level * rCoef;
                    if( level < 1e-5 ) { level = 0; stage = Idle; }
                    break;
                case Idle: break;
            }
            return level;
        }
    };

    // 4-pole resonant low-pass, zero-delay feedback. The input and each stage saturate softly,
    // like the transconductance (OTA) filter chips in 80s polys: smooth, round, never harsh.
    // k = 0..~4.3 (4 = self-oscillation).
    struct OtaFilter
    {
        double s[4] = { 0, 0, 0, 0 };
        void   reset() { s[0] = s[1] = s[2] = s[3] = 0; }
        double tick( double x, double g, double k )
        {
            const double G  = g / ( 1.0 + g );
            const double ig = 1.0 / ( 1.0 + g );
            const double S  = G * G * G * s[0] * ig + G * G * s[1] * ig + G * s[2] * ig + s[3] * ig;
            const double G4 = G * G * G * G;
            const double y4 = ( G4 * x + S ) / ( 1.0 + k * G4 );
            double u = sat( x - k * y4 );
            for( int i = 0; i < 4; ++i )
            {
                const double v = ( u - s[i] ) * G;
                const double y = v + s[i];
                s[i] = y + v;
                u    = i < 3 ? y - 0.04 * y * y * y / ( 1.0 + 0.04 * y * y ) : y; // gentle stage saturation
            }
            return u;
        }
    };

    // Low-pass to come back down from 2x (windowed sinc, 63 taps).
    struct Decimator
    {
        static constexpr int N = 63;
        double taps[N]{};
        double buf[N * 2]{};
        int    pos = 0;
        Decimator()
        {
            double sum = 0;
            for( int i = 0; i < N; ++i )
            {
                const double m    = i - ( N - 1 ) / 2.0;
                const double sinc = m == 0 ? 0.5 : std::sin( kPi * 0.5 * m ) / ( kPi * m );
                const double w    = 0.42 - 0.5 * std::cos( 2 * kPi * i / ( N - 1 ) ) + 0.08 * std::cos( 4 * kPi * i / ( N - 1 ) );
                taps[i] = sinc * w;
                sum += taps[i];
            }
            for( auto& t : taps ) t /= sum;
        }
        void push( double x )
        {
            buf[pos] = buf[pos + N] = x;
            pos = ( pos + 1 ) % N;
        }
        double out() const
        {
            double y = 0;
            const double* b = buf + pos;
            for( int i = 0; i < N; ++i ) y += taps[i] * b[i];
            return y;
        }
        void reset() { std::fill( std::begin( buf ), std::end( buf ), 0.0 ); }
    };

    // Plain 2-pole low-pass (RBJ cookbook).
    struct LowPass2
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        void set( double hz, double q, double rate )
        {
            const double w = 2 * kPi * clamp( hz, 20.0, rate * 0.45 ) / rate, c = std::cos( w ), al = std::sin( w ) / ( 2 * q );
            const double a0 = 1 + al;
            b0 = b2 = ( 1 - c ) / 2 / a0;
            b1 = ( 1 - c ) / a0;
            a1 = -2 * c / a0;
            a2 = ( 1 - al ) / a0;
        }
        double tick( double x )
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
        void reset() { z1 = z2 = 0; }
    };

    // The stereo bucket-brigade chorus: one delay line, read twice with opposite LFO phases,
    // dark like the real chips, with a touch of their hiss. Mode I slow and wide, II faster and
    // deeper-sounding, I+II a fast shimmer.
    struct Chorus
    {
        static constexpr int Size = 8192;
        float    buf[Size]{};
        int      pos = 0;
        double   rate = 48000, phase = 0, wet = 0;
        LowPass2 inLp, outL, outR;
        Rng      rng{ 0x51ed270bu };

        void prepare( double r )
        {
            rate = r;
            inLp.set( 9000, 0.6, r );
            outL.set( 8000, 0.7, r );
            outR.set( 8000, 0.7, r );
            reset();
        }
        void reset()
        {
            std::fill( std::begin( buf ), std::end( buf ), 0.f );
            inLp.reset(); outL.reset(); outR.reset();
        }
        double read( double delaySamples ) const
        {
            double rp = pos - delaySamples;
            while( rp < 0 ) rp += Size;
            const int    i = (int)rp;
            const double f = rp - i;
            const double y0 = buf[( i - 1 + Size ) % Size], y1 = buf[i % Size], y2 = buf[( i + 1 ) % Size],
                         y3 = buf[( i + 2 ) % Size];
            // 4-point Hermite
            const double c1 = 0.5 * ( y2 - y0 ), c2 = y0 - 2.5 * y1 + 2 * y2 - 0.5 * y3, c3 = 0.5 * ( y3 - y0 ) + 1.5 * ( y1 - y2 );
            return ( ( c3 * f + c2 ) * f + c1 ) * f + y1;
        }
        // Writes into newest slot and reads the two taps. hiss = noise level of the wet path.
        void tick( double x, int mode, double hiss, double& L, double& R )
        {
            double hz = 0.513, lo = 1.66, hi = 5.35; // ms
            if( mode == ChorusII ) hz = 0.863;
            else if( mode == ChorusBoth ) { hz = 9.75; lo = 3.3; hi = 3.7; }
            wet += ( ( mode == ChorusOff ? 0.0 : 1.0 ) - wet ) * 0.0005; // fade in or out, no click

            buf[pos] = (float)inLp.tick( x );
            phase += hz / rate;
            if( phase >= 1.0 ) phase -= 1.0;
            const double tri = 1.0 - 4.0 * std::fabs( phase - 0.5 ); // -1..1
            const double mid = 0.5 * ( lo + hi ), dep = 0.5 * ( hi - lo );
            const double ms  = rate / 1000.0;
            double wl = read( ( mid + dep * tri ) * ms ), wr = read( ( mid - dep * tri ) * ms );
            pos = ( pos + 1 ) % Size;

            // the chips squash big peaks a little and hiss quietly
            wl = outL.tick( sat( wl * 1.15 ) / 1.15 + hiss * rng.next() );
            wr = outR.tick( sat( wr * 1.15 ) / 1.15 + hiss * rng.next() );
            const double dryG = 1.0 - 0.3 * wet; // keep the level about the same with chorus on or off
            L = x * dryG + wl * 0.85 * wet;
            R = x * dryG + wr * 0.85 * wet;
        }
    };
} // namespace detail

class Engine
{
public:
    Engine()
    {
        values = defaultValues();
        // Each voice gets its own small differences, the way no two analog voice cards matched.
        detail::Rng r( 0x2545f491u );
        for( auto& v : voices )
        {
            v.pitchOff = r.next();
            v.cutOff   = r.next();
            v.envScale = r.next();
            v.ampOff   = r.next();
            v.phase    = 0.5 + 0.5 * r.next();
            v.rng      = detail::Rng( (uint32_t)( 1 + 7919 * ( &v - voices ) ) );
        }
    }

    void prepare( double sampleRate )
    {
        sr  = sampleRate > 0 ? sampleRate : 48000.0;
        osr = sr * 2.0;
        chorus.prepare( sr );
        reset();
    }

    void reset()
    {
        for( auto& v : voices )
        {
            v.env = v.gate = detail::Env{};
            v.filt.reset();
            v.keyDown = v.sustained = false;
            v.note = -1;
        }
        dec.reset();
        chorus.reset();
        held.n = 0;
        sustainPedal = false;
        dcX = dcY = hpZ = shelfZ = 0;
        warmLp.reset();
        firstSmooth = true;
    }

    void  setParam( int p, float v ) { if( p >= 0 && p < NumParams ) values[(size_t)p] = v; }
    float getParam( int p ) const { return values[(size_t)p]; }
    void  setValues( const Values& v ) { values = v; }

    // ---- playing ----
    void noteOn( int note, int velocity )
    {
        if( velocity <= 0 ) { noteOff( note ); return; }
        if( !anyKeyDown() ) lfoDelayLevel = 0; // the LFO delay starts again from silence
        const int mode = v_i( VoiceMode );
        const double vel = velocity / 127.0;
        if( mode == ModePoly )
        {
            Voice& v = pickVoice( note );
            v.uniOff = 0;
            startVoice( v, note, vel, lastNote );
        }
        else
        {
            held.remove( note );
            held.add( note, velocity );
            playMono( note, vel );
        }
        lastNote = note;
    }

    void noteOff( int note )
    {
        const int mode = v_i( VoiceMode );
        if( mode == ModePoly )
        {
            for( auto& v : voices )
                if( v.keyDown && v.note == note )
                {
                    v.keyDown = false;
                    if( sustainPedal ) v.sustained = true;
                    else releaseVoice( v );
                }
            return;
        }
        if( sustainPedal ) { held.markUp( note ); return; }
        held.remove( note );
        if( held.n > 0 ) { const int top = held.n - 1; if( held.note[top] != monoNote ) playMono( held.note[top], held.vel[top] / 127.0 ); }
        else
            for( auto& v : voices ) if( v.keyDown ) { v.keyDown = false; releaseVoice( v ); }
    }

    void setSustain( bool down )
    {
        sustainPedal = down;
        if( down ) return;
        for( auto& v : voices )
            if( v.sustained ) { v.sustained = false; releaseVoice( v ); }
        if( v_i( VoiceMode ) != ModePoly )
        {
            held.removeUp();
            if( held.n == 0 )
                for( auto& v : voices ) if( v.keyDown ) { v.keyDown = false; releaseVoice( v ); }
        }
    }

    void allNotesOff()
    {
        held.n = 0;
        sustainPedal = false;
        for( auto& v : voices ) { v.keyDown = v.sustained = false; releaseVoice( v ); }
    }

    void setPitchBend( int value14 ) { bend = detail::clamp( ( value14 - 8192 ) / 8192.0, -1.0, 1.0 ); }
    void setModWheel( int v ) { wheel = detail::clamp( v / 127.0, 0.0, 1.0 ); }
    void setAftertouch( int v ) { touch = detail::clamp( v / 127.0, 0.0, 1.0 ); }
    void setTempo( double newBpm, double ppq, bool playing )
    {
        if( newBpm > 20 && newBpm < 999 ) bpm = newBpm;
        hostPlaying = playing;
        hostPpq     = ppq;
    }

    bool isSounding() const
    {
        for( auto& v : voices ) if( v.active() ) return true;
        return false;
    }
    int activeVoices() const
    {
        int n = 0;
        for( auto& v : voices ) n += v.active() ? 1 : 0;
        return n;
    }

    void render( float* L, float* R, int n )
    {
        prepareBlock();
        for( int i = 0; i < n; ++i )
        {
            dec.push( tick2x() );
            dec.push( tick2x() );
            double y = dec.out();

            // high-pass section (0 = bass boost, 1 = flat, 2 and 3 = thinner), always DC-free
            const double hp = y - dcX + 0.9995 * dcY;
            dcX = y; dcY = hp; y = hp;
            if( hpfPos == 0 ) { shelfZ += ( y - shelfZ ) * shelfCoef; y += 0.7 * shelfZ; }
            else if( hpfPos >= 2 ) { hpZ += ( y - hpZ ) * hpCoef; y -= hpZ; }

            // Warmth: soft tape-style saturation and a gentle top roll-off
            curWarm += ( warmDrive - curWarm ) * 0.002;
            y = detail::sat( y * curWarm ) / std::sqrt( curWarm );
            y = warmLp.tick( y );

            double l, r;
            chorus.tick( y, chorusMode, hiss, l, r );
            l *= outGain; r *= outGain;
            L[i] = (float)ceiling( l );
            if( R ) R[i] = (float)ceiling( r );
        }
    }

private:
    struct Voice
    {
        int         note = -1;
        bool        keyDown = false, sustained = false;
        double      vel = 1, pitch = 60, targetPitch = 60, glideCoef = 1;
        double      phase = 0, uniOff = 0;
        bool        subUp = true;
        detail::Env env, gate;
        detail::OtaFilter filt;
        double      pitchOff = 0, cutOff = 0, envScale = 0, ampOff = 0; // fixed per-voice character
        double      drift = 0, driftTarget = 0;
        detail::Rng rng;
        uint64_t    startedAt = 0, releasedAt = 0;
        bool        active() const { return env.stage != detail::Env::Idle || gate.stage != detail::Env::Idle; }
    };

    struct Held
    {
        int  note[32]{}, vel[32]{};
        bool up[32]{};
        int  n = 0;
        void add( int nt, int v )
        {
            if( n == 32 ) remove( note[0] );
            note[n] = nt; vel[n] = v; up[n] = false; ++n;
        }
        void remove( int nt )
        {
            for( int i = 0; i < n; ++i )
                if( note[i] == nt )
                {
                    for( int j = i; j < n - 1; ++j ) { note[j] = note[j + 1]; vel[j] = vel[j + 1]; up[j] = up[j + 1]; }
                    --n;
                    return;
                }
        }
        void markUp( int nt ) { for( int i = 0; i < n; ++i ) if( note[i] == nt ) up[i] = true; }
        void removeUp()
        {
            int k = 0;
            for( int i = 0; i < n; ++i )
                if( !up[i] ) { note[k] = note[i]; vel[k] = vel[i]; up[k] = false; ++k; }
            n = k;
        }
    };

    int   v_i( int p ) const { return (int)std::lround( values[(size_t)p] ); }
    float v_f( int p ) const { return values[(size_t)p]; }

    bool anyKeyDown() const
    {
        for( auto& v : voices ) if( v.keyDown || v.sustained ) return true;
        return held.n > 0;
    }

    static double ceiling( double y )
    {
        const double a = std::fabs( y );
        if( a > 0.7 ) y = ( y > 0 ? 1 : -1 ) * ( 0.7 + 0.3 * detail::sat( ( a - 0.7 ) / 0.3 ) );
        return y;
    }

    // Poly: same key again uses its own voice; otherwise the voice that has been quiet longest,
    // then the one released longest ago, and only then steals the oldest held note.
    Voice& pickVoice( int note )
    {
        for( auto& v : voices ) if( v.note == note && v.active() ) return v;
        Voice* best = nullptr;
        for( auto& v : voices )
            if( !v.active() && ( !best || v.releasedAt < best->releasedAt ) ) best = &v;
        if( best ) return *best;
        for( auto& v : voices )
            if( !v.keyDown && !v.sustained && ( !best || v.releasedAt < best->releasedAt ) ) best = &v;
        if( best ) return *best;
        for( auto& v : voices )
            if( !best || v.startedAt < best->startedAt ) best = &v;
        return *best;
    }

    void startVoice( Voice& v, int note, double vel, double fromPitch )
    {
        const double gs = glideSec( v_f( Glide ) );
        v.pitch = gs > 0 && fromPitch >= 0 ? fromPitch : (double)note;
        v.targetPitch = note;
        v.glideCoef   = gs > 0 ? 1.0 - std::exp( -2.3 / ( gs * osr ) ) : 1.0;
        if( !v.active() ) v.filt.reset();
        v.note      = note;
        v.vel       = vel;
        v.keyDown   = true;
        v.sustained = false;
        v.startedAt = ++clock;
        v.env.trigger();
        v.gate.trigger();
    }

    void releaseVoice( Voice& v )
    {
        v.env.release();
        v.gate.release();
        v.releasedAt = ++clock;
    }

    // Unison and Mono: the newest key plays; unison stacks six detuned voices on it.
    void playMono( int note, double vel )
    {
        const int  mode = v_i( VoiceMode );
        const int  n    = mode == ModeUnison ? kUnison : 1;
        const bool legato = monoGate();
        for( int i = 0; i < kNumVoices; ++i )
        {
            Voice& v = voices[i];
            if( i >= n ) { if( v.keyDown ) { v.keyDown = false; releaseVoice( v ); } continue; }
            v.uniOff = n > 1 ? ( 2.0 * i / ( n - 1 ) - 1.0 ) : 0.0;
            // glide from the note before; slurred notes keep the voice going, so it slides smoothly
            const double from = legato && v.active() ? v.pitch : (double)monoNote;
            startVoice( v, note, vel, monoNote >= 0 ? from : -1.0 );
        }
        monoNote = note;
    }
    bool monoGate() const
    {
        for( auto& v : voices ) if( v.keyDown ) return true;
        return false;
    }

    // Per block: read the faders into the numbers the voice loop uses.
    void prepareBlock()
    {
        const double a = attackSec( v_f( Attack ) ), d = decaySec( v_f( Decay ) ), r = decaySec( v_f( Release ) );
        const double age = v_f( Age );
        for( auto& v : voices )
        {
            const double sc = 1.0 + 0.14 * age * v.envScale; // envelopes a little different per voice
            v.env.set( a * sc, d * sc, v_f( Sustain ), r * sc, osr );
            v.gate.set( 0.0015, 0.01, 1.0, 0.006, osr );
        }

        static const double rangeOct[3] = { -1, 0, 1 };
        rangeSemi = 12.0 * rangeOct[detail::clamp( v_i( Range ), 0, 2 )];
        target.saw   = v_i( SawOn ) ? 0.75 : 0.0;
        target.pulse = v_i( PulseOn ) ? 0.75 : 0.0;
        target.sub   = 0.8 * v_f( SubLevel );
        target.noise = 0.6 * v_f( NoiseLevel ) * v_f( NoiseLevel );
        target.pw    = v_f( PulseWidth );
        target.cutOct = v_f( Cutoff ) * 10.3;
        target.k      = 4.25 * std::pow( v_f( Resonance ), 0.9 );
        pwmSrc   = v_i( PwmSource );
        envOct   = ( v_i( EnvPolarity ) == PolInverted ? -1.0 : 1.0 ) * v_f( EnvAmount ) * 8.0;
        lfoFiltOct  = 3.0 * std::pow( v_f( LfoFilter ), 1.5 );
        lfoPitchSt  = lfoPitchSemis( v_f( LfoPitch ) );
        keyTrack = v_f( KeyTrack );
        gateMode = v_i( VcaMode ) == VcaGate;
        velAmt   = v_f( Velocity );
        ageAmt   = age;
        detuneSt = detuneCents( v_f( Detune ) ) / 100.0;
        bendSemi = kBendRanges[detail::clamp( v_i( BendRange ), 0, kNumBendRanges - 1 )];
        wheelMode = v_i( WheelMode );
        lfoShape  = v_i( LfoShape );
        unisonGain = v_i( VoiceMode ) == ModeUnison ? 0.5 : 1.0;

        const int    sync  = detail::clamp( v_i( LfoSync ), 0, 6 );
        const double beats = kSyncBeats[sync];
        if( sync > 0 )
        {
            lfoInc = bpm / 60.0 / beats / osr;
            if( hostPlaying )
            {
                const double want = std::fmod( hostPpq / beats, 1.0 );
                if( std::fabs( want - lfoPhase ) > 0.02 && std::fabs( want - lfoPhase ) < 0.98 ) lfoPhase = want;
            }
        }
        else
            lfoInc = lfoHz( v_f( LfoRate ) ) / osr;
        const double ds = lfoDelaySec( v_f( LfoDelay ) );
        lfoDelayInc = ds > 0.001 ? 1.0 / ( ds * osr ) : 1.0;
        modAmt = detail::clamp( wheel + touch, 0.0, 1.0 ) * v_f( ModDepth );

        const double w = v_f( Wow );
        wowSemi = 0.4 * std::pow( w, 1.5 );

        // after the voices
        hpfPos    = detail::clamp( v_i( Hpf ), 0, 3 );
        shelfCoef = 1.0 - std::exp( -2 * detail::kPi * 90.0 / sr );
        hpCoef    = 1.0 - std::exp( -2 * detail::kPi * ( hpfPos == 2 ? 240.0 : 720.0 ) / sr );
        const double wm = v_f( Warmth );
        warmDrive = 1.0 + 3.5 * wm * wm;
        warmLp.set( 19000.0 * std::pow( 6000.0 / 19000.0, wm ), 0.6, sr );
        chorusMode = detail::clamp( v_i( Chorus ), 0, 3 );
        hiss       = 0.0004 * ( 0.3 + age );
        const double vol = v_f( Volume );
        outGain    = 1.1 * vol * vol;

        if( firstSmooth ) { cur = target; curWarm = warmDrive; firstSmooth = false; }
        smoothCoef = 1.0 - std::exp( -1.0 / ( 0.004 * osr ) );
    }

    // One sample at 2x: the LFO and wow, then every sounding voice.
    double tick2x()
    {
        cur.saw += ( target.saw - cur.saw ) * smoothCoef;
        cur.pulse += ( target.pulse - cur.pulse ) * smoothCoef;
        cur.sub += ( target.sub - cur.sub ) * smoothCoef;
        cur.noise += ( target.noise - cur.noise ) * smoothCoef;
        cur.pw += ( target.pw - cur.pw ) * smoothCoef;
        cur.cutOct += ( target.cutOct - cur.cutOct ) * smoothCoef;
        cur.k += ( target.k - cur.k ) * smoothCoef;

        // LFO with delay (fades in after you start playing)
        lfoPhase += lfoInc;
        if( lfoPhase >= 1.0 ) { lfoPhase -= 1.0; shValue = rng.next(); }
        double lfo;
        switch( lfoShape )
        {
            case LfoSine: lfo = std::sin( 2 * detail::kPi * lfoPhase ); break;
            case LfoSquare: lfo = lfoPhase < 0.5 ? 1.0 : -1.0; break;
            case LfoSampleHold: lfo = shValue; break;
            default: lfo = 1.0 - 4.0 * std::fabs( lfoPhase - 0.5 ); break;
        }
        lfoSmooth += ( lfo - lfoSmooth ) * 0.02;
        lfoDelayLevel = std::min( 1.0, lfoDelayLevel + lfoDelayInc );
        const double lfoD = lfoSmooth * lfoDelayLevel;

        // tape wow (slow, a little uneven) and flutter (fast, tiny)
        wowPhase += 0.55 / osr;
        if( wowPhase >= 1.0 ) { wowPhase -= 1.0; wowWander = rng.next(); }
        flutPhase += 6.3 / osr;
        if( flutPhase >= 1.0 ) flutPhase -= 1.0;
        wowSmooth += ( wowWander - wowSmooth ) * 0.00001;
        const double wow = wowSemi * ( 0.7 * std::sin( 2 * detail::kPi * wowPhase ) + 0.3 * wowSmooth
                                       + 0.08 * std::sin( 2 * detail::kPi * flutPhase ) );

        double globalPitch = bend * bendSemi + lfoD * lfoPitchSt + wow + rangeSemi;
        double globalOct   = cur.cutOct + lfoD * lfoFiltOct;
        double trem        = 1.0;
        switch( wheelMode )
        {
            case WheelWah: globalOct += ( 0.5 + 0.5 * lfoSmooth ) * modAmt * 3.0; break;
            case WheelTremolo: trem = 1.0 - modAmt * 0.7 * ( 0.5 + 0.5 * lfoSmooth ); break;
            case WheelOpen: globalOct += modAmt * 4.0; break;
            default: globalPitch += lfoSmooth * modAmt * 0.6; break;
        }

        if( ++driftCount >= 1024 )
        {
            driftCount = 0;
            for( auto& v : voices ) v.driftTarget = v.rng.next();
        }

        double sum = 0;
        for( auto& v : voices )
        {
            if( !v.active() ) continue;
            v.pitch += ( v.targetPitch - v.pitch ) * v.glideCoef;
            v.drift += ( v.driftTarget - v.drift ) * 0.00002;

            const double p  = v.pitch + globalPitch + v.uniOff * detuneSt
                             + ageAmt * ( 0.07 * v.pitchOff + 0.05 * v.drift );
            const double hz = std::min( 440.0 * std::exp2( ( p - 69.0 ) / 12.0 ), osr * 0.45 );
            const double dt = hz / osr;

            // oscillator: saw, pulse from the same ramp, sub square one octave down
            const double ph = v.phase;
            v.phase += dt;
            const bool wrapped = v.phase >= 1.0;
            if( wrapped ) v.phase -= 1.0;

            const double eLevel = v.env.tick();
            const double gLevel = v.gate.tick();

            double mix = 0;
            if( cur.saw > 1e-4 ) mix += cur.saw * ( 2.0 * ph - 1.0 - detail::polyBlep( ph, dt ) );
            if( cur.pulse > 1e-4 )
            {
                double depth = cur.pw;
                if( pwmSrc == PwmLfo ) depth *= 0.5 + 0.5 * lfoD;
                else if( pwmSrc == PwmEnv ) depth *= eLevel;
                const double pw = detail::clamp( 0.5 - 0.45 * depth, 2.0 * dt + 0.01, 0.98 );
                double y = ph < pw ? 1.0 : -1.0;
                y += detail::polyBlep( ph, dt );
                double q = ph - pw;
                if( q < 0 ) q += 1.0;
                y -= detail::polyBlep( q, dt );
                mix += cur.pulse * ( y - ( 2.0 * pw - 1.0 ) );
            }
            if( cur.sub > 1e-4 )
            {
                const double s = v.subUp ? 1.0 : -1.0;
                double y = s;
                if( ph < dt ) y += s * detail::polyBlep( ph, dt );
                else if( ph > 1.0 - dt ) y -= s * detail::polyBlep( ph, dt );
                mix += cur.sub * y;
            }
            if( wrapped ) v.subUp = !v.subUp;
            if( cur.noise > 1e-5 ) mix += cur.noise * v.rng.next();

            const double velF = 1.0 - velAmt * ( 1.0 - v.vel );
            double oct = globalOct + envOct * eLevel * velF + keyTrack * ( v.pitch - 60.0 ) / 12.0
                         + velAmt * ( v.vel - 0.75 ) * 1.2 + ageAmt * ( 0.22 * v.cutOff + 0.1 * v.drift );
            const double fc = detail::clamp( 16.0 * std::exp2( oct ), 12.0, osr * 0.42 );
            const double g  = std::tan( detail::kPi * fc / osr );
            // a 4-pole loses bass as resonance goes up; give some of it back
            const double y = v.filt.tick( mix * 0.85 * ( 1.0 + 0.3 * cur.k ), g, cur.k );

            const double amp  = gateMode ? gLevel : eLevel;
            const double velA = 1.0 - velAmt * 0.8 * ( 1.0 - v.vel );
            sum += y * amp * velA * ( 1.0 + 0.06 * ageAmt * v.ampOff );
        }
        return sum * 0.75 * trem * unisonGain;
    }

    struct Smoothed
    {
        double saw = 0, pulse = 0, sub = 0, noise = 0, pw = 0, cutOct = 5, k = 0;
    };

    static constexpr int kUnison = 6;

    Values values;
    double sr = 48000, osr = 96000;

    Voice             voices[kNumVoices];
    detail::Decimator dec;
    detail::Chorus    chorus;
    detail::LowPass2  warmLp;
    detail::Rng       rng{ 0x1234567u };
    Held              held;
    bool              sustainPedal = false;
    int               monoNote = -1, lastNote = -1;
    uint64_t          clock = 0;

    double bend = 0, wheel = 0, touch = 0;
    double bpm = 120, hostPpq = 0;
    bool   hostPlaying = false;

    Smoothed cur, target;
    bool     firstSmooth = true;
    double   smoothCoef = 0.01;
    double   rangeSemi = 0, envOct = 0, lfoFiltOct = 0, lfoPitchSt = 0, keyTrack = 0.5, velAmt = 0, ageAmt = 0;
    double   detuneSt = 0, bendSemi = 2, modAmt = 0, unisonGain = 1, wowSemi = 0;
    int      pwmSrc = 0, wheelMode = 0, lfoShape = 0;
    bool     gateMode = false;
    double   lfoPhase = 0, lfoInc = 0, lfoSmooth = 0, shValue = 0, lfoDelayLevel = 1, lfoDelayInc = 1;
    double   wowPhase = 0, flutPhase = 0, wowWander = 0, wowSmooth = 0;
    int      driftCount = 0;

    int    hpfPos = 1, chorusMode = 1;
    double shelfCoef = 0, hpCoef = 0, shelfZ = 0, hpZ = 0;
    double warmDrive = 1, curWarm = 1, hiss = 0, outGain = 0.5, dcX = 0, dcY = 0;
};

} // namespace openbeat::poly
