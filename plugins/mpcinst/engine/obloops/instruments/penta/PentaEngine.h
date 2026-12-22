// OpenBeatz Penta: a warm analog-style polysynth in the classic late-70s two-oscillator layout,
// the sound of a thousand soul, jazz-funk and hip hop records.
// Each voice: oscillator A (saw / pulse, can be hard-synced to B) and oscillator B (saw, triangle,
// pulse; can run slow as a modulator), noise, a 4-pole low-pass filter with two characters,
// separate filter and amp envelopes, and Poly-Mod: the filter envelope and oscillator B can bend
// oscillator A's pitch or width and the filter, per voice (bells, clangs, sync sweeps).
// After the voices: optional stereo chorus, a lofi tape stage and a small reverb ("Space").
//
// Warmth comes from small differences: every voice is slightly different (tuning, filter,
// envelope times, pulse width) and drifts slowly, scaled by the Vintage fader.
//
// Written from scratch for OpenBeatz. Filter: zero-delay-feedback 4-pole cascade (the method in
// Vadim Zavalishin's free book "The Art of VA Filter Design") with soft saturation in each stage.
// Oscillators use polyBLEP anti-aliasing, also on sync resets. Voices run at 2x the sample rate.
//
// Plain C++17, no JUCE. render() is real-time safe: buffers are made in prepare().
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "obloops/instruments/penta/PentaParams.h"

#include <atomic>
#include <algorithm>
#include <cstdint>
#include <vector>

namespace openbeat::penta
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

    // One oscillator with saw, pulse and triangle mixed, anti-aliased with polyBLEP. The output is
    // one sample late, so every jump (wrap, pulse edge, sync reset) is smoothed on both sides.
    struct Osc
    {
        double phase = 0, pw = 0.5, dt = 0.001;
        double lvSaw = 1, lvPulse = 0, lvTri = 0;
        double held = 0, cPrev = 0, cNew = 0;

        double wave( double ph ) const
        {
            const double saw   = 2.0 * ph - 1.0;
            const double pulse = ( ph < pw ? 1.0 : -1.0 ) - ( 2.0 * pw - 1.0 );
            const double tri   = 1.0 - 4.0 * std::fabs( ph - 0.5 );
            return lvSaw * saw + lvPulse * pulse + lvTri * tri;
        }
        // a jump of height h, d samples before the newest sample (0..1)
        void edge( double h, double d )
        {
            d = clamp( d, 0.0, 1.0 );
            cPrev += h * d * d * 0.5;
            cNew -= h * ( 1.0 - d ) * ( 1.0 - d ) * 0.5;
        }
        // move on by inc; the move ends `ago` samples before the newest sample
        bool run( double inc, double ago, double& wrapAgo )
        {
            bool   wrapped = false;
            double p       = phase + inc;
            if( phase < pw && p >= pw ) edge( -2.0 * lvPulse, ago + ( p - pw ) / dt );
            if( p >= 1.0 )
            {
                p -= 1.0;
                wrapAgo = ago + p / dt;
                edge( -2.0 * lvSaw + 2.0 * lvPulse, wrapAgo );
                if( p >= pw ) edge( -2.0 * lvPulse, ago + ( p - pw ) / dt );
                wrapped = true;
            }
            phase = p;
            return wrapped;
        }
        // syncAgo >= 0: reset to the start that many samples ago (hard sync from the other oscillator)
        double tick( double newDt, double syncAgo, bool& wrapped, double& wrapAgo )
        {
            dt      = newDt;
            cPrev   = cNew = 0;
            wrapped = false;
            if( syncAgo >= 0.0 )
            {
                double w = 0;
                run( dt * ( 1.0 - syncAgo ), syncAgo, w );
                edge( wave( 0.0 ) - wave( phase ), syncAgo );
                phase = 0;
                run( dt * syncAgo, 0.0, w );
            }
            else
                wrapped = run( dt, 0.0, wrapAgo );
            const double out = held + cPrev;
            held             = wave( phase ) + cNew;
            return out;
        }
    };

    // The voice filter: 4 one-pole stages with feedback, zero-delay solved. "Creamy" saturates
    // softly in every stage and loses a little bass as resonance rises (round, vocal); "Bright"
    // is cleaner between stages, bites harder at the input and keeps more low end.
    struct Filter
    {
        double s[4] = { 0, 0, 0, 0 };
        void   reset() { s[0] = s[1] = s[2] = s[3] = 0; }
        double tick( double x, double g, double k, bool bright )
        {
            const double G  = g / ( 1.0 + g );
            const double ig = 1.0 / ( 1.0 + g );
            const double S  = G * G * G * s[0] * ig + G * G * s[1] * ig + G * s[2] * ig + s[3] * ig;
            const double G4 = G * G * G * G;
            const double y4 = ( G4 * x + S ) / ( 1.0 + k * G4 );
            const double fb = bright ? x * ( 1.0 + 0.3 * k ) - k * y4 : x - k * y4;
            double u = bright ? sat( 1.05 * fb ) * 0.95 : sat( 0.8 * fb ) * 1.25;
            for( int i = 0; i < 4; ++i )
            {
                const double v = ( u - s[i] ) * G;
                const double y = v + s[i];
                s[i] = y + v;
                u    = i < 3 ? ( bright ? y : sat( y * 0.9 ) * 1.111 ) : y;
            }
            return u;
        }
    };
} // namespace detail

class Engine
{
public:
    Engine()
    {
        values = defaultValues();
        detail::Rng r( 0x5e7a5u ); // fixed, so every voice keeps its own character
        int i = 0;
        for( auto& v : voices )
        {
            v.tuneA = r.next(); v.tuneB = r.next(); v.cutOff = r.next(); v.envOff = r.next(); v.pwOff = r.next();
            v.rng = detail::Rng( (uint32_t)( r.uni() * 4e9 ) + 1u );
            v.a.phase = r.uni();
            v.b.phase = r.uni();
            v.pan = std::fmod( i * 0.618034 + 0.31, 1.0 ) * 2.0 - 1.0; // spread over the stereo field
            ++i;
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
        for( auto& v : voices )
        {
            v.fenv = detail::Env{}; v.aenv = detail::Env{}; v.vcf.reset();
            v.gate = false; v.held = false; v.note = -1;
            v.a.held = v.b.held = 0;
        }
        decM.reset();
        decS.reset();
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
            double m, s;
            tickVoices( m, s );
            decM.push( m ); decS.push( s );
            tickVoices( m, s );
            decM.push( m ); decS.push( s );
            const double x = decM.out(), side = decS.out();

            // how much is playing (for the hiss): follows the signal, lets go over ~2 s
            activity = std::max( std::fabs( x ) * 40.0 > 1.0 ? 1.0 : std::fabs( x ) * 40.0, activity * actDecay );

            double l, r;
            chorus.tick( x, 0.0003 * activity, l, r );
            l += side;
            r -= side;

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
        int      note = -1;
        bool     gate = false, held = false;
        uint32_t age = 0;
        double   vel = 1, pitch = 60, target = 60, uni = 0, pan = 0;
        double   tuneA = 0, tuneB = 0, cutOff = 0, envOff = 0, pwOff = 0, drift = 0, driftTarget = 0;
        double   bOut = 0;
        detail::Osc    a, b;
        detail::Env    fenv, aenv;
        detail::Filter vcf;
        detail::Rng    rng;
        bool active() const { return gate || aenv.stage != detail::Env::Idle; }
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
        v.fenv.release();
        v.aenv.release();
    }
    void releaseAll()
    {
        for( auto& v : voices ) { v.held = false; release( v ); }
    }

    void start( Voice& v, int note, double vel, double fromPitch, bool glide )
    {
        if( !anyGate() ) lfoDelayT = 0; // the LFO delay starts again once all keys were up
        if( !v.active() || v.aenv.level < 1e-4 ) v.vcf.reset();
        v.note   = note;
        v.target = note;
        v.pitch  = glide ? fromPitch : note;
        v.vel    = vel;
        v.gate   = true;
        v.held   = true;
        v.age    = ++ageCounter;
        v.fenv.trigger();
        v.aenv.trigger();
        // the oscillators run free, like the hardware: no phase reset, so no two notes start alike
    }

    void polyOn( int note, double vel )
    {
        const int    lim   = std::min( voiceLimit(), cpuCap.load( std::memory_order_relaxed ) );
        for( int i = lim; i < kMaxVoices; ++i ) // past the CPU guard's limit: those notes let go
            if( voices[(size_t)i].gate ) release( voices[(size_t)i] );
        const bool   glide = glideSec( v_f( Glide ) ) > 0 && lastNote >= 0;
        const double from  = lastNote >= 0 ? lastNote : note;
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
            {   // legato: slide to the new note, envelopes keep going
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
        const double an = v_f( Vintage );
        vintage = an;
        {
            const double a = attackSec( v_f( FAttack ) ), d = decaySec( v_f( FDecay ) ), s = v_f( FSustain ), r = decaySec( v_f( FRelease ) );
            const double a2 = attackSec( v_f( AAttack ) ), d2 = decaySec( v_f( ADecay ) ), s2 = v_f( ASustain ), r2 = decaySec( v_f( ARelease ) );
            for( auto& v : voices )
            {
                const double k = 1.0 + 0.15 * an * v.envOff;
                v.fenv.set( a * k, d * k, s, r * k, osr );
                v.aenv.set( a2 * k, d2 * k, s2, r2 * k, osr );
            }
        }
        const double gs = glideSec( v_f( Glide ) );
        glideCoef = gs > 0 ? 1.0 - std::exp( -2.3 / ( gs * osr ) ) : 1.0;

        static const double octs[4] = { -12, 0, 12, 24 };
        octA   = octs[detail::clamp( v_i( AOct ), 0, 3 )];
        octB   = octs[detail::clamp( v_i( BOct ), 0, 3 )];
        tuneB  = bTuneSemis( v_f( BTune ) ) + bFineCents( v_f( BFine ) ) * 0.01;
        bLow   = v_i( BLow ) == 1;
        bLowF  = bLowHz( v_f( BTune ) );
        bKeys  = v_i( BKey ) == 0;
        syncOn = v_i( ASync ) == 1;

        static const double aw[3][2] = { { 1, 0 }, { 0, 1 }, { 0.72, 0.72 } };
        static const double bw[5][3] = { { 1, 0, 0 }, { 0, 0, 1.15 }, { 0, 1, 0 }, { 0.75, 0, 0.85 }, { 0.72, 0.72, 0 } };
        const auto& wa = aw[detail::clamp( v_i( AShape ), 0, 2 )];
        const auto& wb = bw[detail::clamp( v_i( BShape ), 0, 4 )];
        for( auto& v : voices )
        {
            v.a.lvSaw = wa[0]; v.a.lvPulse = wa[1]; v.a.lvTri = 0;
            v.b.lvSaw = wb[0]; v.b.lvPulse = wb[1]; v.b.lvTri = wb[2];
        }

        const int pd = detail::clamp( v_i( PmDest ), 0, 4 );
        pmToFreq   = pd == PmFreqA || pd == PmFreqFilter || pd == PmAll;
        pmToPw     = pd == PmPwA || pd == PmAll;
        pmToFilter = pd == PmFilter || pd == PmFreqFilter || pd == PmAll;
        pmEnv      = std::pow( v_f( PmEnv ), 2.0 );
        pmOsc      = std::pow( v_f( PmOscB ), 2.0 );

        bright    = v_i( FilterType ) == FilterBright;
        keyTrack  = v_f( KeyTrack );
        velAmt    = v_f( Velocity );
        bendSemi  = kBendRanges[detail::clamp( v_i( BendRange ), 0, kNumBendRanges - 1 )];
        wheelMode = v_i( WheelMode );
        lfoShape  = v_i( LfoShape );
        unisonMode = v_i( VoiceMode ) == ModeUnison;
        uniCents  = unisonMode ? detuneCents( v_f( Detune ) ) : 0.0;
        uniGain   = v_i( VoiceMode ) == ModeUnison ? 2.0 / std::sqrt( (double)std::min( voiceLimit(), 8 ) ) : 1.0;
        lfoPitch  = 1.5 * std::pow( v_f( LfoPitch ), 1.6 ); // up to +/-1.5 semitones
        lfoPw     = 0.42 * v_f( LfoPw );
        lfoFilt   = 3.0 * v_f( LfoFilter );                  // up to +/-3 octaves
        envOct    = 8.0 * v_f( FEnvAmount );
        spread    = v_f( Spread );

        target.lvA   = 0.5 * v_f( ALevel );
        target.lvB   = 0.5 * v_f( BLevel );
        target.noise = 0.45 * v_f( Noise ) * v_f( Noise );
        target.pwA   = 0.5 - 0.45 * ( 1.0 - v_f( APw ) );
        target.pwB   = 0.5 - 0.45 * ( 1.0 - v_f( BPw ) );
        target.cutOct = v_f( Cutoff ) * 10.0;
        target.k      = ( bright ? 4.5 : 4.2 ) * std::pow( v_f( Resonance ), 0.8 );
        target.drive  = 1.0 + 3.5 * std::pow( v_f( Drive ), 1.5 );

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
    }

    void tickVoices( double& mid, double& side )
    {
        cur.lvA += ( target.lvA - cur.lvA ) * smoothCoef;
        cur.lvB += ( target.lvB - cur.lvB ) * smoothCoef;
        cur.noise += ( target.noise - cur.noise ) * smoothCoef;
        cur.pwA += ( target.pwA - cur.pwA ) * smoothCoef;
        cur.pwB += ( target.pwB - cur.pwB ) * smoothCoef;
        cur.cutOct += ( target.cutOct - cur.cutOct ) * smoothCoef;
        cur.k += ( target.k - cur.k ) * smoothCoef;
        cur.drive += ( target.drive - cur.drive ) * smoothCoef;

        // one LFO for all voices (like the hardware), faded in after the delay
        lfoPhase += lfoInc;
        if( lfoPhase >= 1.0 ) { lfoPhase -= 1.0; shValue = lfoRng.next(); }
        double lfo;
        switch( lfoShape )
        {
            case LfoSaw: lfo = 1.0 - 2.0 * lfoPhase; break;
            case LfoSquare: lfo = lfoPhase < 0.5 ? 1.0 : -1.0; break;
            case LfoSampleHold: lfo = shValue; break;
            default: lfo = 1.0 - 4.0 * std::fabs( lfoPhase - 0.5 ); break;
        }
        lfoSmooth += ( lfo - lfoSmooth ) * 0.01;
        lfoDelayT += 1.0 / osr;
        const double fade = lfoDelay <= 0.0 ? 1.0 : detail::clamp( ( lfoDelayT - 0.4 * lfoDelay ) / ( 0.6 * lfoDelay ), 0.0, 1.0 );
        const double lfoD = lfoSmooth * fade;

        // the mod wheel's own move (no delay, so it answers the hand at once)
        double wheelPitch = 0, wheelOct = 0, wheelAmp = 1, wheelSyncSemi = 0;
        switch( wheelMode )
        {
            case WheelVibrato: wheelPitch = lfoSmooth * wheelAmt * 0.6; break;
            case WheelWah: wheelOct = ( 0.5 + 0.5 * lfoSmooth ) * wheelAmt * 3.5; break;
            case WheelOpen: wheelOct = wheelAmt * 4.0; break;
            case WheelTremolo: wheelAmp = 1.0 - 0.85 * wheelAmt * ( 0.5 + 0.5 * lfoSmooth ); break;
            case WheelSync: wheelSyncSemi = wheelAmt * 30.0; break;
            default: break;
        }

        if( ++driftCount >= 1024 )
        {
            driftCount = 0;
            for( auto& v : voices ) v.driftTarget = v.rng.next();
        }

        const double pitchMod = bend * bendSemi + lfoD * lfoPitch + wheelPitch;
        const double pwLfo    = lfoD * lfoPw;
        const double maxDt    = 0.22;

        mid = side = 0;
        for( auto& v : voices )
        {
            if( !v.active() ) continue;
            v.pitch += ( v.target - v.pitch ) * glideCoef;
            v.drift += ( v.driftTarget - v.drift ) * 0.00003;

            const double fe = v.fenv.tick();
            const double ae = v.aenv.tick();

            // Poly-Mod source: filter envelope plus oscillator B (last sample), per voice
            const double pm = pmEnv * fe + pmOsc * v.bOut;

            const double uni   = uniCents * v.uni * 0.01;
            const double slop  = vintage * ( 3.0 * v.drift ) * 0.01;
            const double pA    = v.pitch + octA + pitchMod + uni + slop + vintage * 0.04 * v.tuneA + wheelSyncSemi
                                 + ( pmToFreq ? pm * 48.0 : 0.0 );
            double       hzB;
            if( bLow ) hzB = bLowF;
            else
            {
                const double pB = ( bKeys ? v.pitch + pitchMod : 48.0 ) + octB + tuneB + uni + slop + vintage * 0.04 * v.tuneB;
                hzB = 440.0 * std::exp2( ( pB - 69.0 ) / 12.0 );
            }
            const double hzA = 440.0 * std::exp2( ( detail::clamp( pA, -60.0, 140.0 ) - 69.0 ) / 12.0 );

            v.b.pw = detail::clamp( cur.pwB + pwLfo + 0.015 * vintage * v.pwOff, 0.04, 0.96 );
            v.a.pw = detail::clamp( cur.pwA + pwLfo + ( pmToPw ? pm * 0.45 : 0.0 ) + 0.015 * vintage * v.pwOff, 0.04, 0.96 );

            bool   bWrapped = false, aw = false;
            double bAgo = 0, aAgo = 0;
            const double ob = v.b.tick( std::min( hzB / osr, maxDt ), -1.0, bWrapped, bAgo );
            const double oa = v.a.tick( std::min( hzA / osr, maxDt ), ( syncOn && bWrapped ) ? bAgo : -1.0, aw, aAgo );
            v.bOut = ob;

            const double x = oa * cur.lvA + ob * cur.lvB + v.rng.next() * cur.noise;

            const double velF = 1.0 - velAmt * ( 1.0 - v.vel );
            const double oct  = cur.cutOct + envOct * fe * velF + lfoFilt * lfoD + keyTrack * ( v.pitch - 60.0 ) / 12.0
                               + wheelOct + ( pmToFilter ? pm * 4.0 : 0.0 ) + vintage * ( 0.15 * v.cutOff + 0.05 * v.drift );
            const double fc = detail::clamp( 20.0 * std::exp2( oct ), 15.0, osr * 0.42 );
            const double g  = std::tan( detail::kPi * fc / osr );
            const double y  = v.vcf.tick( x * cur.drive * ( 1.0 + 0.25 * cur.k ), g, cur.k, bright ) / ( 0.6 + 0.4 * cur.drive );

            const double velA = 1.0 - velAmt * 0.7 * ( 1.0 - v.vel );
            const double out  = detail::sat( y * ae * velA * 1.1 ) * 0.9;
            mid += out;
            side += out * ( unisonMode ? v.uni : v.pan ) * spread * 0.5;
        }
        const double g = 0.8 * wheelAmp * uniGain;
        mid *= g;
        side *= g;
    }

    struct Smoothed
    {
        double lvA = 0, lvB = 0, noise = 0, pwA = 0.5, pwB = 0.5, cutOct = 5, k = 0, drive = 1;
    };

    Values values;
    double sr = 48000, osr = 96000;

    Voice             voices[kMaxVoices];
    Keys              keys;
    detail::Decimator decM, decS;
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
    double   smoothCoef = 0.01, glideCoef = 1;
    double   octA = 0, octB = 0, tuneB = 0, bLowF = 1;
    bool     bLow = false, bKeys = true, syncOn = false, bright = false, unisonMode = false;
    bool     pmToFreq = true, pmToPw = false, pmToFilter = false;
    double   pmEnv = 0, pmOsc = 0;
    double   vintage = 0, keyTrack = 0, velAmt = 0, bendSemi = 2, uniCents = 0, spread = 0;
    double   lfoPitch = 0, lfoPw = 0, lfoFilt = 0, envOct = 0, wheelAmt = 0, uniGain = 1;
    int      wheelMode = 0, lfoShape = 0, driftCount = 0;
    double   lfoPhase = 0, lfoInc = 0, lfoSmooth = 0, shValue = 0, lfoDelay = 0, lfoDelayT = 0;
    double   wow = 0, warmth = 0, toneN = 1, hissN = 0, crushN = 0, spaceMix = 0, actDecay = 0.9999, activity = 0;
    double   outGain = 0.5, dcX[2]{}, dcY[2]{};
};

} // namespace openbeat::penta
