// OpenBeatz Poly: a warm analog-style polysynth in the classic 80s one-oscillator layout.
// Each voice: one oscillator (saw + pulse with PWM + sub one octave down + noise), a 4-pole
// OTA-style low-pass filter, one envelope for filter and loudness (or gate). After the voices:
// a high-pass/bass-boost switch, the bucket-brigade style stereo chorus (I, II, I+II) that makes
// this kind of synth sound the way it does, then a lofi tape stage (wow, warmth, tone, hiss,
// crush) and a small reverb ("Space").
//
// Warmth comes from small differences: every voice is slightly different (tuning, filter,
// envelope, pulse width) and drifts a little, scaled by the Analog fader.
//
// Written from scratch for OpenBeatz. Filter: zero-delay-feedback 4-pole cascade (the method in
// Vadim Zavalishin's free book "The Art of VA Filter Design") with soft saturation in each stage.
// Oscillators use polyBLEP anti-aliasing. Voices run at 2x the sample rate.
//
// Plain C++17, no JUCE. render() is real-time safe: buffers are made in prepare().
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "obloops/instruments/poly/PolyParams.h"

#include <atomic>
#include <algorithm>
#include <cstdint>
#include <vector>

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
        float uni() { return 0.5f + 0.5f * next(); } // 0..1
    };

    // Analog-style envelope: exponential segments, the attack aims past 1 like a capacitor charging.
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

    // 4-pole low-pass made of four one-pole stages with feedback, zero-delay solved, with gentle
    // OTA-like saturation in every stage. Softer and rounder than a transistor ladder; the bass
    // thins out a little as the resonance goes up, as on the real thing. k = 0..~4.3.
    struct Cascade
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
            double u = sat( 0.8 * ( x - k * y4 ) ) * 1.25;
            for( int i = 0; i < 4; ++i )
            {
                const double v = ( u - s[i] ) * G;
                const double y = v + s[i];
                s[i] = y + v;
                u    = i < 3 ? sat( y * 0.9 ) * 1.111 : y;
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
                const double m = i - ( N - 1 ) / 2.0;
                const double sinc = m == 0 ? 0.5 : std::sin( kPi * 0.5 * m ) / ( kPi * m );
                const double w = 0.42 - 0.5 * std::cos( 2 * kPi * i / ( N - 1 ) ) + 0.08 * std::cos( 4 * kPi * i / ( N - 1 ) );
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

    // State-variable filter (zero-delay), used for the HPF switch and the tape tone.
    struct Svf
    {
        double ic1 = 0, ic2 = 0, a1 = 0, a2 = 0, a3 = 0, k = 1.4;
        void set( double hz, double q, double rate )
        {
            const double g = std::tan( kPi * clamp( hz, 10.0, rate * 0.45 ) / rate );
            k  = 1.0 / q;
            a1 = 1.0 / ( 1.0 + g * ( g + k ) );
            a2 = g * a1;
            a3 = g * a2;
        }
        // returns low-pass; high-pass via hp()
        double lp = 0, bp = 0, hpv = 0;
        void tick( double v0 )
        {
            const double v3 = v0 - ic2;
            const double v1 = a1 * ic1 + a2 * v3;
            const double v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2 * v1 - ic1;
            ic2 = 2 * v2 - ic2;
            lp  = v2;
            bp  = v1;
            hpv = v0 - k * v1 - v2;
        }
        void reset() { ic1 = ic2 = 0; }
    };

    // Delay line with cubic (Hermite) reading, for the chorus, wow and reverb.
    struct DelayLine
    {
        std::vector<float> buf;
        int mask = 0, w = 0;
        void prepare( int minSize )
        {
            int n = 1;
            while( n < minSize ) n <<= 1;
            buf.assign( (size_t)n, 0.f );
            mask = n - 1;
            w    = 0;
        }
        void clear() { std::fill( buf.begin(), buf.end(), 0.f ); }
        void push( double x ) { buf[(size_t)w] = (float)x; w = ( w + 1 ) & mask; }
        double at( int d ) const { return buf[(size_t)( ( w - 1 - d ) & mask )]; }
        double read( double d ) const // d in samples, >= 1
        {
            const int    i = (int)d;
            const double f = d - i;
            const double y0 = at( i - 1 ), y1 = at( i ), y2 = at( i + 1 ), y3 = at( i + 2 );
            const double c1 = 0.5 * ( y2 - y0 );
            const double c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
            const double c3 = 0.5 * ( y3 - y0 ) + 1.5 * ( y1 - y2 );
            return ( ( c3 * f + c2 ) * f + c1 ) * f + y1;
        }
    };

    // Bucket-brigade style stereo chorus: one delay, swept by a triangle in opposite directions
    // for left and right, dulled and slightly gritty like the analog chips, mixed with the dry.
    struct Chorus
    {
        DelayLine line;
        Svf       pre, postL, postR;
        double    phase = 0, rate = 0, centre = 0, half = 0, wet = 0;
        double    tRate = 0.5, tCentre = 0, tHalf = 0, tWet = 0;
        double    sr = 48000;
        Rng       rng{ 0x51ed27u };

        void prepare( double rate_ )
        {
            sr = rate_;
            line.prepare( (int)( 0.03 * sr ) + 8 );
            pre.set( 9000, 0.7, sr );
            postL.set( 8500, 0.7, sr );
            postR.set( 8500, 0.7, sr );
            centre = tCentre = 0.0035 * sr;
        }
        void reset() { line.clear(); pre.reset(); postL.reset(); postR.reset(); }
        void setMode( int mode, double depth )
        {
            // rate, shortest and longest delay (ms)
            static const double m[4][3] = { { 0.5, 1.66, 5.35 }, { 0.513, 1.66, 5.35 }, { 0.863, 1.66, 5.35 }, { 9.75, 3.25, 3.75 } };
            const auto&  c  = m[clamp( mode, 0, 3 )];
            const double lo = c[1] * 0.001 * sr, hi = c[2] * 0.001 * sr;
            tRate   = c[0];
            tCentre = 0.5 * ( lo + hi );
            tHalf   = 0.5 * ( hi - lo ) * clamp( depth, 0.0, 1.0 );
            tWet    = mode == ChorusOff ? 0.0 : 1.0;
        }
        void tick( double x, double noiseAmt, double& L, double& R )
        {
            const double sm = 0.0005;
            rate += ( tRate - rate ) * 0.002;
            centre += ( tCentre - centre ) * sm;
            half += ( tHalf - half ) * sm;
            wet += ( tWet - wet ) * 0.0007;

            pre.tick( x );
            line.push( sat( pre.lp * 0.9 ) * 1.111 + rng.next() * noiseAmt );
            if( wet < 1e-4 ) { L = R = x; return; }

            phase += rate / sr;
            if( phase >= 1.0 ) phase -= 1.0;
            const double tri = 1.0 - 4.0 * std::fabs( phase - 0.5 ); // -1..1
            postL.tick( line.read( centre + half * tri ) );
            postR.tick( line.read( centre - half * tri ) );
            const double g = 1.0 / ( 1.0 + 0.55 * wet );
            L = ( x + wet * postL.lp ) * g;
            R = ( x + wet * postR.lp ) * g;
        }
    };

    // Lofi tape: wow and flutter, warm saturation, tone, hiss with a little vinyl crackle, and
    // a sample-rate / bit crusher. Each part is off at zero.
    struct Tape
    {
        DelayLine dl[2];
        Svf       tone[2];
        double    sr = 48000, wowPh = 0, flutPh = 0, walk = 0, walkTarget = 0, depth = 0, tDepth = 0;
        double    hold[2]{}, holdCount = 0, hissLp = 0, hissHp = 0, crackle = 0, toneHz = 20000;
        int       walkCount = 0;
        Rng       rng{ 0x7a9e11u };

        void prepare( double rate_ )
        {
            sr = rate_;
            for( auto& d : dl ) d.prepare( (int)( 0.02 * sr ) + 8 );
            for( auto& t : tone ) t.set( 20000, 0.6, sr );
        }
        void reset()
        {
            for( auto& d : dl ) d.clear();
            for( auto& t : tone ) t.reset();
            hold[0] = hold[1] = 0;
        }

        // wow, warmth, tone, hiss, crush: the faders (0..1). activity: 0..1, how much is playing.
        void process( double& L, double& R, double wow, double warmth, double toneN, double hiss, double crush, double activity )
        {
            // wow and flutter: a slowly moving delay (pitch wobble)
            tDepth = 0.0026 * sr * std::pow( wow, 1.5 );
            depth += ( tDepth - depth ) * 0.0002;
            if( depth > 0.5 || tDepth > 0 )
            {
                wowPh += 0.55 / sr;
                if( wowPh >= 1 ) wowPh -= 1;
                flutPh += 6.3 / sr;
                if( flutPh >= 1 ) flutPh -= 1;
                if( ++walkCount >= 2400 ) { walkCount = 0; walkTarget = rng.next(); }
                walk += ( walkTarget - walk ) * 0.00006;
                const double mod = 0.65 * std::sin( 2 * kPi * wowPh ) + 0.35 * walk + 0.08 * std::sin( 2 * kPi * flutPh );
                const double d   = 2.0 + depth * ( 1.15 + mod );
                dl[0].push( L );
                dl[1].push( R );
                L = dl[0].read( d );
                R = dl[1].read( d );
            }

            // warmth: soft, slightly uneven saturation (adds low even harmonics), level kept similar
            if( warmth > 0.001 )
            {
                const double g = 1.0 + 5.0 * warmth * warmth, bias = 0.12 * warmth, comp = 1.0 / ( 0.75 + 0.25 * g );
                const double off = sat( bias );
                L = ( sat( g * L + bias ) - off ) * comp;
                R = ( sat( g * R + bias ) - off ) * comp;
            }

            // crush: hold samples (lower sample rate) and fewer bits
            if( crush > 0.001 )
            {
                const double len = std::exp2( crush * 2.6 );
                holdCount += 1.0;
                if( holdCount >= len )
                {
                    holdCount -= len;
                    const double steps = std::exp2( 15.0 - crush * 10.0 );
                    hold[0] = std::round( L * steps ) / steps;
                    hold[1] = std::round( R * steps ) / steps;
                }
                L = hold[0];
                R = hold[1];
            }

            // tone: darkens the top end
            const double want = toneN > 0.99 ? 20000.0 : 1200.0 * std::exp2( toneN * 4.1 );
            if( std::fabs( want - toneHz ) > 1.0 )
            {
                toneHz += ( want - toneHz ) * 0.02;
                for( auto& t : tone ) t.set( toneHz, 0.6, sr );
            }
            if( toneHz < 19000.0 )
            {
                tone[0].tick( L ); tone[1].tick( R );
                L = tone[0].lp; R = tone[1].lp;
            }

            // hiss and crackle, only while something is playing (fades out after)
            if( hiss > 0.001 && activity > 1e-4 )
            {
                const double n = rng.next();
                hissLp += ( n - hissLp ) * 0.35;
                hissHp += ( hissLp - hissHp ) * 0.01;
                double h = ( hissLp - hissHp ) * 0.03 * hiss * hiss;
                if( rng.uni() < hiss * 4.0 / sr ) crackle = rng.next() * 0.12 * hiss;
                h += crackle;
                crackle *= 0.6;
                h *= activity;
                L += h;
                R += h * 0.9 + rng.next() * 0.002 * hiss * hiss * activity;
            }
        }
    };

    // Small stereo reverb: 8 delay lines mixed through a Householder matrix, damped.
    struct Space
    {
        static constexpr int N = 8;
        DelayLine lines[N], preL, preR;
        double    len[N]{}, gain[N]{}, lp[N]{}, damp = 0.3, sr = 48000, lastT = -1;

        void prepare( double rate_ )
        {
            sr = rate_;
            static const double ms[N] = { 31.7, 37.1, 41.3, 47.9, 53.3, 59.9, 67.1, 73.7 };
            for( int i = 0; i < N; ++i )
            {
                len[i] = ms[i] * 0.001 * sr;
                lines[i].prepare( (int)len[i] + 8 );
            }
            preL.prepare( (int)( 0.05 * sr ) );
            preR.prepare( (int)( 0.05 * sr ) );
            lastT = -1;
        }
        void reset()
        {
            for( auto& l : lines ) l.clear();
            preL.clear(); preR.clear();
            std::fill( std::begin( lp ), std::end( lp ), 0.0 );
        }
        void set( double t60 )
        {
            if( std::fabs( t60 - lastT ) < 1e-3 ) return;
            lastT = t60;
            for( int i = 0; i < N; ++i ) gain[i] = std::pow( 10.0, -3.0 * len[i] / ( t60 * sr ) );
            damp = clamp( 0.55 - 0.05 * t60, 0.15, 0.5 ); // longer rooms a bit darker
        }
        void tick( double inL, double inR, double& outL, double& outR )
        {
            preL.push( inL );
            preR.push( inR );
            const double a = preL.at( (int)( 0.012 * sr ) ), b = preR.at( (int)( 0.017 * sr ) );
            double y[N], sum = 0;
            for( int i = 0; i < N; ++i )
            {
                double v = lines[i].at( (int)len[i] );
                lp[i] += ( v - lp[i] ) * ( 1.0 - damp );
                y[i] = lp[i] * gain[i];
                sum += y[i];
            }
            sum *= 2.0 / N;
            outL = outR = 0;
            for( int i = 0; i < N; ++i )
            {
                const double in = ( i & 1 ) ? b : a;
                lines[i].push( y[i] - sum + in * 0.35 );
                if( i & 1 ) outR += y[i]; else outL += y[i];
            }
            outL *= 0.5;
            outR *= 0.5;
        }
    };
} // namespace detail

class Engine
{
public:
    Engine()
    {
        values = defaultValues();
        detail::Rng r( 0x2468aceu ); // fixed, so every voice keeps its own character
        for( auto& v : voices )
        {
            v.tuneOff = r.next(); v.cutOff = r.next(); v.envOff = r.next(); v.pwOff = r.next();
            v.rng = detail::Rng( (uint32_t)( r.uni() * 4e9 ) + 1u );
            v.subPhase = r.uni();
        }
    }

    void prepare( double sampleRate )
    {
        sr  = sampleRate > 0 ? sampleRate : 48000.0;
        osr = sr * 2.0;
        chorus.prepare( sr );
        tape.prepare( sr );
        space.prepare( sr );
        reset();
    }

    void reset()
    {
        for( auto& v : voices ) { v.env = detail::Env{}; v.vcf.reset(); v.gate = false; v.held = false; v.note = -1; v.gateLvl = 0; }
        dec.reset();
        hpf.reset();
        chorus.reset();
        tape.reset();
        space.reset();
        keys.n = 0;
        dcX[0] = dcX[1] = dcY[0] = dcY[1] = 0;
        activity = 0;
        firstSmooth = true;
    }

    void  setParam( int p, float v ) { if( p >= 0 && p < NumParams ) values[(size_t)p] = v; }
    float getParam( int p ) const { return values[(size_t)p]; }
    void  setValues( const Values& v ) { values = v; }

    // ---- playing ----
    void noteOn( int note, int velocity )
    {
        if( velocity <= 0 ) { noteOff( note ); return; }
        const int mode = v_i( VoiceMode );
        if( mode != lastMode ) { releaseAll(); lastMode = mode; }
        if( mode == ModePoly ) polyOn( note, velocity / 127.0 );
        else
        {
            keys.remove( note );
            keys.add( note, velocity );
            monoUpdate( true );
        }
    }
    void noteOff( int note )
    {
        if( v_i( VoiceMode ) == ModePoly )
        {
            for( auto& v : voices )
                if( v.note == note && v.held )
                {
                    v.held = false;
                    if( !sustainPedal ) release( v );
                }
        }
        else
        {
            if( sustainPedal ) { keys.markUp( note ); return; }
            keys.remove( note );
            monoUpdate( false );
        }
    }
    void setSustain( bool down )
    {
        sustainPedal = down;
        if( down ) return;
        if( v_i( VoiceMode ) == ModePoly )
        {
            for( auto& v : voices )
                if( v.gate && !v.held ) release( v );
        }
        else
        {
            keys.removeUp();
            monoUpdate( false );
        }
    }
    void allNotesOff()
    {
        keys.n = 0;
        sustainPedal = false;
        releaseAll();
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

    int activeVoices() const
    {
        int n = 0;
        for( const auto& v : voices ) n += v.active() ? 1 : 0;
        return n;
    }

    void render( float* L, float* R, int n )
    {
        prepareBlock();
        for( int i = 0; i < n; ++i )
        {
            dec.push( tickVoices() );
            dec.push( tickVoices() );
            double x = dec.out();

            // HPF switch: bass boost, flat, or two high-pass settings
            if( hpfMode != 1 )
            {
                hpf.tick( x );
                x = hpfMode == 0 ? x + 0.55 * hpf.lp : hpf.hpv;
            }

            // how much is playing (for the hiss): follows the signal, lets go over ~2 s
            activity = std::max( std::fabs( x ) * 40.0 > 1.0 ? 1.0 : std::fabs( x ) * 40.0, activity * actDecay );

            double l, r;
            chorus.tick( x, 0.0004 * activity, l, r );

            if( spaceMix > 0.001 )
            {
                double wl, wr;
                space.tick( l, r, wl, wr );
                const double dry = 1.0 - 0.35 * spaceMix;
                l = l * dry + wl * spaceMix * 0.9;
                r = r * dry + wr * spaceMix * 0.9;
            }

            tape.process( l, r, wow, warmth, toneN, hissN, crushN, activity );

            double out[2] = { l * outGain, r * outGain };
            for( int c = 0; c < 2; ++c )
            {
                const double hp = out[c] - dcX[c] + 0.9995 * dcY[c];
                dcX[c] = out[c];
                dcY[c] = hp;
                double y = hp;
                const double a = std::fabs( y );
                if( a > 0.7 ) y = ( y > 0 ? 1 : -1 ) * ( 0.7 + 0.3 * detail::sat( ( a - 0.7 ) / 0.3 ) );
                out[c] = y;
            }
            if( R )
            {
                L[i] = (float)out[0];
                R[i] = (float)out[1];
            }
            else
                L[i] = (float)( 0.5 * ( out[0] + out[1] ) );
        }
    }

private:
    struct Voice
    {
        int    note = -1;
        bool   gate = false, held = false;
        uint32_t age = 0;
        double vel = 1, pitch = 60, target = 60, uni = 0;
        double subPhase = 0, gateLvl = 0;
        double tuneOff = 0, cutOff = 0, envOff = 0, pwOff = 0, drift = 0, driftTarget = 0;
        detail::Env     env;
        detail::Cascade vcf;
        detail::Rng     rng;
        bool active() const { return gate || env.stage != detail::Env::Idle || gateLvl > 1e-5; }
    };

    struct Keys // held keys for Unison and Mono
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
public:
    // The CPU guard (the MPC): the most notes that start at once in Poly mode.
    void  setCpuCap( int n ) { cpuCap.store( detail::clamp( n, 4, kMaxVoices ), std::memory_order_relaxed ); }
    std::atomic<int> cpuCap{ kMaxVoices };
private:
    int   voiceLimit() const { return kVoiceCounts[detail::clamp( v_i( Voices ), 0, 3 )]; }

    bool anyGate() const
    {
        for( const auto& v : voices ) if( v.gate ) return true;
        return false;
    }

    void release( Voice& v )
    {
        v.gate = false;
        v.env.release();
    }
    void releaseAll()
    {
        for( auto& v : voices ) { v.held = false; release( v ); }
    }

    void start( Voice& v, int note, double vel, double fromPitch, bool glide )
    {
        if( !anyGate() ) lfoDelayT = 0; // the LFO delay starts again once all keys were up
        if( !v.active() || v.env.level < 1e-4 ) v.vcf.reset();
        v.note   = note;
        v.target = note;
        v.pitch  = glide ? fromPitch : note;
        v.vel    = vel;
        v.gate   = true;
        v.held   = true;
        v.age    = ++ageCounter;
        v.env.trigger();
    }

    void polyOn( int note, double vel )
    {
        const int  lim   = std::min( voiceLimit(), cpuCap.load( std::memory_order_relaxed ) );
        for( int i = lim; i < kMaxVoices; ++i ) // past the CPU guard's limit: those notes let go
            if( voices[(size_t)i].gate ) release( voices[(size_t)i] );
        const bool glide = glideSec( v_f( Glide ) ) > 0 && lastNote >= 0;
        const double from = lastNote >= 0 ? lastNote : note;
        lastNote = note;

        // same key again: play it on the voice that already has it
        for( int i = 0; i < lim; ++i )
            if( voices[(size_t)i].note == note && voices[(size_t)i].active() )
            {
                start( voices[(size_t)i], note, vel, voices[(size_t)i].pitch, false );
                return;
            }
        // a free voice, the one that rested longest (spreads notes over all voices, like the hardware)
        int best = -1;
        for( int i = 0; i < lim; ++i )
            if( !voices[(size_t)i].active() && ( best < 0 || voices[(size_t)i].age < voices[(size_t)best].age ) ) best = i;
        // else the oldest released voice, else the oldest held one
        if( best < 0 )
            for( int i = 0; i < lim; ++i )
                if( !voices[(size_t)i].gate && ( best < 0 || voices[(size_t)i].age < voices[(size_t)best].age ) ) best = i;
        if( best < 0 )
            for( int i = 0; i < lim; ++i )
                if( best < 0 || voices[(size_t)i].age < voices[(size_t)best].age ) best = i;
        start( voices[(size_t)best], note, vel, from, glide );
    }

    // Unison (stacked, detuned voices) and Mono (one voice): last key wins.
    void monoUpdate( bool newKey )
    {
        const bool unison = v_i( VoiceMode ) == ModeUnison;
        const int  count  = unison ? std::min( voiceLimit(), 8 ) : 1;
        if( keys.n == 0 )
        {
            for( int i = 0; i < count; ++i ) if( voices[(size_t)i].gate ) release( voices[(size_t)i] );
            for( auto& v : voices ) v.held = false;
            return;
        }
        const int    note    = keys.note[keys.n - 1];
        const double vel     = keys.vel[keys.n - 1] / 127.0;
        const bool   wasGate = voices[0].gate;
        if( wasGate && note == voices[0].note ) return;
        const bool glide = glideSec( v_f( Glide ) ) > 0 && voices[0].note >= 0;
        lastNote = note;
        for( int i = 0; i < count; ++i )
        {
            auto& v = voices[(size_t)i];
            v.uni = count > 1 ? ( 2.0 * i / ( count - 1 ) - 1.0 ) : 0.0;
            if( wasGate && !( unison && newKey ) )
            {   // legato: slide to the new note, envelope keeps going
                v.note   = note;
                v.target = note;
                if( !glide ) v.pitch = note;
            }
            else
                start( v, note, vel, v.note >= 0 ? v.pitch : note, glide );
        }
    }

    // Per block: read the faders into the numbers the voice loop uses.
    void prepareBlock()
    {
        const double a = attackSec( v_f( Attack ) ), d = decaySec( v_f( Decay ) ), s = v_f( Sustain ), r = decaySec( v_f( Release ) );
        const double an = v_f( Analog );
        for( auto& v : voices )
        {
            const double k = 1.0 + 0.12 * an * v.envOff;
            v.env.set( a * k, d * k, s, r * k, osr );
        }
        const double gs = glideSec( v_f( Glide ) );
        glideCoef = gs > 0 ? 1.0 - std::exp( -2.3 / ( gs * osr ) ) : 1.0;

        static const double ranges[3] = { -12, 0, 12 };
        rangeSemi = ranges[detail::clamp( v_i( Range ), 0, 2 )];
        analog    = an;
        pwmMode   = v_i( PwmMode );
        vcaGate   = v_i( VcaMode ) == VcaGate;
        envSign   = v_i( EnvPolarity ) == PolNegative ? -1.0 : 1.0;
        keyTrack  = v_f( KeyTrack );
        velAmt    = v_f( Velocity );
        bendSemi  = kBendRanges[detail::clamp( v_i( BendRange ), 0, kNumBendRanges - 1 )];
        wheelMode = v_i( WheelMode );
        lfoShape  = v_i( LfoShape );
        uniCents  = v_i( VoiceMode ) == ModeUnison ? detuneCents( v_f( Detune ) ) : 0.0;
        uniGain   = v_i( VoiceMode ) == ModeUnison ? 2.0 / std::sqrt( (double)std::min( voiceLimit(), 8 ) ) : 1.0;
        dcoLfo    = 0.9 * std::pow( v_f( DcoLfo ), 1.6 ); // up to ~ +/-0.9 semitone
        vcfLfo    = 3.0 * v_f( VcfLfo );                  // up to +/-3 octaves
        envOct    = 8.0 * v_f( EnvAmount );

        target.lvl[0] = 0.6 * v_f( SawLevel );
        target.lvl[1] = 0.6 * v_f( PulseLevel );
        target.lvl[2] = 0.6 * v_f( SubLevel );
        target.lvl[3] = 0.5 * v_f( NoiseLevel ) * v_f( NoiseLevel );
        target.pwm    = v_f( Pwm );
        target.cutOct = v_f( Cutoff ) * 10.0;
        target.k      = 4.3 * std::pow( v_f( Resonance ), 0.8 );

        const int hm = detail::clamp( v_i( Hpf ), 0, 3 );
        if( hm != hpfMode || firstSmooth )
        {
            hpfMode = hm;
            if( hm == 0 ) hpf.set( 110.0, 0.7, sr );
            if( hm == 2 ) hpf.set( 190.0, 0.65, sr );
            if( hm == 3 ) hpf.set( 560.0, 0.65, sr );
        }

        chorus.setMode( v_i( ChorusMode ), v_f( ChorusDepth ) );
        wow      = v_f( Wow );
        warmth   = v_f( Saturate );
        toneN    = v_f( Tone );
        hissN    = v_f( Hiss );
        crushN   = v_f( Crush );
        spaceMix = v_f( SpaceMix );
        space.set( spaceSec( v_f( SpaceSize ) ) );
        actDecay = std::exp( -1.0 / ( 1.5 * sr ) );

        const double vol = v_f( Volume );
        outGain = 1.4 * vol * vol;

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
        lfoDelay = lfoDelaySec( v_f( LfoDelay ) );
        wheelAmt = detail::clamp( wheel + touch, 0.0, 1.0 ) * v_f( WheelDepth );

        if( firstSmooth ) { cur = target; firstSmooth = false; }
        smoothCoef = 1.0 - std::exp( -1.0 / ( 0.004 * osr ) );
        gateCoef   = 1.0 - std::exp( -1.0 / ( 0.002 * osr ) );
    }

    double tickVoices()
    {
        for( int o = 0; o < 4; ++o ) cur.lvl[o] += ( target.lvl[o] - cur.lvl[o] ) * smoothCoef;
        cur.pwm += ( target.pwm - cur.pwm ) * smoothCoef;
        cur.cutOct += ( target.cutOct - cur.cutOct ) * smoothCoef;
        cur.k += ( target.k - cur.k ) * smoothCoef;

        // one LFO for all voices (like the hardware), faded in after the delay
        lfoPhase += lfoInc;
        if( lfoPhase >= 1.0 ) { lfoPhase -= 1.0; shValue = lfoRng.next(); }
        double lfo;
        switch( lfoShape )
        {
            case LfoSine: lfo = std::sin( 2 * detail::kPi * lfoPhase ); break;
            case LfoSquare: lfo = lfoPhase < 0.5 ? 1.0 : -1.0; break;
            case LfoSampleHold: lfo = shValue; break;
            default: lfo = 1.0 - 4.0 * std::fabs( lfoPhase - 0.5 ); break;
        }
        lfoSmooth += ( lfo - lfoSmooth ) * 0.01;
        lfoDelayT += 1.0 / osr;
        const double fade = lfoDelay <= 0.0 ? 1.0 : detail::clamp( ( lfoDelayT - 0.4 * lfoDelay ) / ( 0.6 * lfoDelay ), 0.0, 1.0 );
        const double lfoD = lfoSmooth * fade;

        // the mod wheel's own LFO move (no delay, so it answers the hand at once)
        double wheelPitch = 0, wheelOct = 0, wheelAmp = 1;
        switch( wheelMode )
        {
            case WheelVibrato: wheelPitch = lfoSmooth * wheelAmt * 0.6; break;
            case WheelWah: wheelOct = ( 0.5 + 0.5 * lfoSmooth ) * wheelAmt * 3.5; break;
            case WheelOpen: wheelOct = wheelAmt * 4.0; break;
            case WheelTremolo: wheelAmp = 1.0 - 0.85 * wheelAmt * ( 0.5 + 0.5 * lfoSmooth ); break;
            default: break;
        }

        if( ++driftCount >= 1024 )
        {
            driftCount = 0;
            for( auto& v : voices ) v.driftTarget = v.rng.next();
        }

        const double pitchMod = rangeSemi + bend * bendSemi + lfoD * dcoLfo + wheelPitch;
        const double pwBase   = pwmMode == PwmManual ? cur.pwm : 0.0;

        double mix = 0;
        for( auto& v : voices )
        {
            if( !v.active() ) continue;
            v.pitch += ( v.target - v.pitch ) * glideCoef;
            v.drift += ( v.driftTarget - v.drift ) * 0.00003;

            const double cents = analog * ( 4.0 * v.tuneOff + 3.0 * v.drift ) + uniCents * v.uni;
            const double p     = v.pitch + pitchMod + cents * 0.01;
            const double hz    = std::min( 440.0 * std::exp2( ( p - 69.0 ) / 12.0 ), osr * 0.22 );
            const double dsub  = hz / osr * 0.5;

            // sub runs at half speed; the main oscillator is locked to it (always in tune together)
            v.subPhase += dsub;
            if( v.subPhase >= 1.0 ) v.subPhase -= 1.0;
            double ph = v.subPhase * 2.0;
            if( ph >= 1.0 ) ph -= 1.0;
            const double dt = dsub * 2.0;

            const double fe = v.env.tick();

            double pwAmt;
            if( pwmMode == PwmLfo ) pwAmt = cur.pwm * ( 0.5 + 0.5 * lfoD );
            else if( pwmMode == PwmEnv ) pwAmt = cur.pwm * fe;
            else pwAmt = pwBase;
            const double pw = detail::clamp( 0.5 - 0.45 * pwAmt + 0.015 * analog * v.pwOff, 0.04, 0.96 );

            const double saw = 2.0 * ph - 1.0 - detail::polyBlep( ph, dt );
            double pulse = ph < pw ? 1.0 : -1.0;
            pulse += detail::polyBlep( ph, dt );
            double q = ph - pw;
            if( q < 0 ) q += 1.0;
            pulse -= detail::polyBlep( q, dt );
            pulse -= 2.0 * pw - 1.0; // no DC
            double sub = v.subPhase < 0.5 ? 1.0 : -1.0;
            sub += detail::polyBlep( v.subPhase, dsub );
            double qs = v.subPhase - 0.5;
            if( qs < 0 ) qs += 1.0;
            sub -= detail::polyBlep( qs, dsub );

            const double x = saw * cur.lvl[0] + pulse * cur.lvl[1] + sub * cur.lvl[2] + v.rng.next() * cur.lvl[3];

            const double velF = 1.0 - velAmt * ( 1.0 - v.vel );
            const double oct  = cur.cutOct + envSign * envOct * fe * velF + vcfLfo * lfoD + keyTrack * ( v.pitch - 60.0 ) / 12.0
                               + wheelOct + analog * ( 0.12 * v.cutOff + 0.05 * v.drift );
            const double fc = detail::clamp( 20.0 * std::exp2( oct ), 15.0, osr * 0.42 );
            const double g  = std::tan( detail::kPi * fc / osr );
            const double y  = v.vcf.tick( x * ( 1.0 + 0.25 * cur.k ), g, cur.k );

            v.gateLvl += ( ( v.gate ? 1.0 : 0.0 ) - v.gateLvl ) * gateCoef;
            if( v.gateLvl < 1e-6 && !v.gate ) v.gateLvl = 0;
            const double amp  = vcaGate ? ( v.env.stage == detail::Env::Idle && !v.gate ? 0.0 : v.gateLvl ) : fe;
            const double velA = 1.0 - velAmt * 0.7 * ( 1.0 - v.vel );
            mix += detail::sat( y * amp * velA * 1.1 ) * 0.9;
            if( vcaGate && !v.gate && v.gateLvl < 1e-5 ) v.env = detail::Env{}; // gate closed: voice is free
        }
        return mix * 0.8 * wheelAmp * uniGain;
    }

    struct Smoothed
    {
        double lvl[4]{}, pwm = 0, cutOct = 5, k = 0;
    };

    Values values;
    double sr = 48000, osr = 96000;

    Voice             voices[kMaxVoices];
    Keys              keys;
    detail::Decimator dec;
    detail::Svf       hpf;
    detail::Chorus    chorus;
    detail::Tape      tape;
    detail::Space     space;
    detail::Rng       lfoRng{ 0x1357bdfu };

    bool     sustainPedal = false;
    int      lastNote = -1, lastMode = ModePoly;
    uint32_t ageCounter = 0;
    double   bend = 0, wheel = 0, touch = 0;
    double   bpm = 120, hostPpq = 0;
    bool     hostPlaying = false;

    Smoothed cur, target;
    bool     firstSmooth = true;
    double   smoothCoef = 0.01, gateCoef = 0.01, glideCoef = 1;
    double   rangeSemi = 0, analog = 0, envSign = 1, keyTrack = 0, velAmt = 0, bendSemi = 2, uniCents = 0;
    double   dcoLfo = 0, vcfLfo = 0, envOct = 0, wheelAmt = 0, uniGain = 1;
    int      pwmMode = 0, wheelMode = 0, lfoShape = 0, hpfMode = 1, driftCount = 0;
    bool     vcaGate = false;
    double   lfoPhase = 0, lfoInc = 0, lfoSmooth = 0, shValue = 0, lfoDelay = 0, lfoDelayT = 0;
    double   wow = 0, warmth = 0, toneN = 1, hissN = 0, crushN = 0, spaceMix = 0, actDecay = 0.9999, activity = 0;
    double   outGain = 0.5, dcX[2]{}, dcY[2]{};
};

} // namespace openbeat::poly
