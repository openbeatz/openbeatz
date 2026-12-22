// OpenBeatz Mono: a 3-oscillator analog-style mono synth in the classic 70s bass/lead layout:
// three oscillators and noise into a mixer that can be driven hard, a 4-pole transistor-ladder
// style low-pass filter with its own contour, an amp contour, glide and note priority.
// Extras for hip hop and neosoul: Punch (808-style pitch drop), tempo-synced LFO, mod wheel modes
// (vibrato, wobble, audio-rate growl, open filter), analog drift.
//
// Written from scratch for OpenBeatz. The filter is a zero-delay-feedback ladder (the method in
// Vadim Zavalishin's free book "The Art of VA Filter Design") with a saturating input stage.
// Oscillators use polyBLEP anti-aliasing. The voice runs at 2x the sample rate.
//
// Plain C++17, no JUCE, real-time safe (no allocation or locks in render()).
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "obloops/instruments/mono/MonoParams.h"

#include <algorithm>
#include <cstdint>

namespace openbeat::mono
{

namespace detail
{
    inline double polyBlep( double t, double dt )
    {
        if( t < dt ) { t /= dt; return t + t - t * t - 1.0; }
        if( t > 1.0 - dt ) { t = ( t - 1.0 ) / dt; return t * t + t + t + 1.0; }
        return 0.0;
    }

    // Smooth tanh-like saturation, cheap and exact enough for audio.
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
        float next() // -1..1
        {
            s ^= s << 13; s ^= s >> 17; s ^= s << 5;
            return (float)( (int32_t)s ) * ( 1.0f / 2147483648.0f );
        }
    };

    struct Osc
    {
        double phase = 0;
        // One sample of the chosen wave at phase increment dt (cycles per sample).
        double tick( int wave, double dt )
        {
            const double p = phase;
            phase += dt;
            if( phase >= 1.0 ) phase -= 1.0;
            auto pulse = [&]( double pw ) {
                double y = p < pw ? 1.0 : -1.0;
                y += polyBlep( p, dt );
                double q = p - pw;
                if( q < 0 ) q += 1.0;
                y -= polyBlep( q, dt );
                return y;
            };
            switch( wave )
            {
                case Sine: return std::sin( 6.283185307179586 * p );
                case Triangle: return 1.0 - 4.0 * std::fabs( p - 0.5 );
                case Shark: // half triangle, half ramp: the rounded "shark fin"
                {
                    const double tri = 1.0 - 4.0 * std::fabs( p - 0.5 );
                    const double saw = 2.0 * p - 1.0 - polyBlep( p, dt );
                    return 0.55 * tri + 0.45 * saw;
                }
                case Saw: return 2.0 * p - 1.0 - polyBlep( p, dt );
                case Square: return pulse( 0.5 );
                case WidePulse: return pulse( 0.30 ) + 0.4;  // remove most of the DC offset
                case NarrowPulse: return pulse( 0.13 ) + 0.74;
                default: return 0.0;
            }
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
            aCoef   = 1.0 - std::exp( -1.466 / std::max( 1.0, a * rate ) ); // 0 -> 1 in a seconds
            dCoef   = 1.0 - std::exp( -4.6 / std::max( 1.0, d * rate ) );   // -40 dB in d seconds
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

    // 4-pole ladder low-pass, zero-delay feedback, saturating input. k = 0..~4.2 (4 = self-oscillation).
    struct Ladder
    {
        double s[4] = { 0, 0, 0, 0 };
        void   reset() { s[0] = s[1] = s[2] = s[3] = 0; }
        double tick( double x, double g, double k )
        {
            const double G  = g / ( 1.0 + g );
            const double ig = 1.0 / ( 1.0 + g );
            // Output of the 4 stages written as G^4 * input + what the stored states add.
            const double S = G * G * G * s[0] * ig + G * G * s[1] * ig + G * s[2] * ig + s[3] * ig;
            const double G4 = G * G * G * G;
            const double y4 = ( G4 * x + S ) / ( 1.0 + k * G4 );
            double u = sat( x - k * y4 );
            for( int i = 0; i < 4; ++i )
            {
                const double v = ( u - s[i] ) * G;
                const double y = v + s[i];
                s[i] = y + v;
                u    = y;
            }
            return u;
        }
    };

    // Half-band style low-pass to come back down from 2x (windowed sinc, 63 taps).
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
                const double sinc = m == 0 ? 0.5 : std::sin( 3.141592653589793 * 0.5 * m ) / ( 3.141592653589793 * m );
                const double w = 0.42 - 0.5 * std::cos( 2 * 3.141592653589793 * i / ( N - 1 ) )
                                 + 0.08 * std::cos( 4 * 3.141592653589793 * i / ( N - 1 ) );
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
            const double* b = buf + pos; // oldest .. newest
            for( int i = 0; i < N; ++i ) y += taps[i] * b[i];
            return y;
        }
        void reset() { std::fill( std::begin( buf ), std::end( buf ), 0.0 ); }
    };
} // namespace detail

class Engine
{
public:
    Engine() { values = defaultValues(); }

    void prepare( double sampleRate )
    {
        sr  = sampleRate > 0 ? sampleRate : 48000.0;
        osr = sr * 2.0;
        reset();
    }

    void reset()
    {
        ladder.reset();
        dec.reset();
        fenv = aenv = detail::Env{};
        held.n = 0;
        gate   = false;
        dcX = dcY = 0;
        firstSmooth = true;
    }

    void  setParam( int p, float v ) { if( p >= 0 && p < NumParams ) values[(size_t)p] = v; }
    float getParam( int p ) const { return values[(size_t)p]; }
    void  setValues( const Values& v ) { values = v; }

    // ---- playing ----
    void noteOn( int note, int velocity )
    {
        if( velocity <= 0 ) { noteOff( note ); return; }
        held.remove( note );
        held.add( note, velocity );
        update( true );
    }
    void noteOff( int note )
    {
        if( sustainPedal ) { held.markUp( note ); return; }
        held.remove( note );
        update( false );
    }
    void setSustain( bool down )
    {
        sustainPedal = down;
        if( !down )
        {
            held.removeUp();
            update( false );
        }
    }
    void allNotesOff()
    {
        held.n = 0;
        sustainPedal = false;
        update( false );
    }
    void setPitchBend( int value14 ) { bend = juce_clamp( ( value14 - 8192 ) / 8192.0, -1.0, 1.0 ); }
    void setModWheel( int v ) { wheel = juce_clamp( v / 127.0, 0.0, 1.0 ); }
    void setAftertouch( int v ) { touch = juce_clamp( v / 127.0, 0.0, 1.0 ); }
    // Host tempo for the synced LFO. ppq = song position in beats at the start of the block.
    void setTempo( double newBpm, double ppq, bool playing )
    {
        if( newBpm > 20 && newBpm < 999 ) bpm = newBpm;
        hostPlaying = playing;
        hostPpq     = ppq;
    }

    bool isSounding() const { return aenv.stage != detail::Env::Idle; }

    void render( float* L, float* R, int n )
    {
        prepareBlock( n );
        for( int i = 0; i < n; ++i )
        {
            dec.push( tickVoice() );
            dec.push( tickVoice() );
            double y = dec.out();
            // DC blocker, then a soft ceiling so nothing ever clips hard.
            const double hp = y - dcX + 0.9995 * dcY;
            dcX = y;
            dcY = hp;
            y   = hp * outGain;
            const double a = std::fabs( y );
            if( a > 0.7 ) y = ( y > 0 ? 1 : -1 ) * ( 0.7 + 0.3 * detail::sat( ( a - 0.7 ) / 0.3 ) );
            L[i] = (float)y;
            if( R ) R[i] = (float)y;
        }
    }

private:
    template <typename T> static T juce_clamp( T v, T lo, T hi ) { return v < lo ? lo : ( v > hi ? hi : v ); }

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

    int v_i( int p ) const { return (int)std::lround( values[(size_t)p] ); }
    float v_f( int p ) const { return values[(size_t)p]; }

    // Picks the sounding note after any key change, and starts, glides or releases.
    void update( bool newKey )
    {
        if( held.n == 0 )
        {
            if( gate ) { fenv.release(); aenv.release(); }
            gate = false;
            return;
        }
        int idx = held.n - 1;
        const int prio = v_i( Priority );
        for( int i = 0; i < held.n; ++i )
        {
            if( prio == LowNote && held.note[i] < held.note[idx] ) idx = i;
            if( prio == HighNote && held.note[i] > held.note[idx] ) idx = i;
        }
        const int  note    = held.note[idx];
        const bool wasGate = gate;
        if( wasGate && note == currentNote ) return; // e.g. a lower key let go under low priority

        const int gm = v_i( GlideMode );
        const bool glideNow = glideSec( v_f( Glide ) ) > 0 && ( gm == GlideAlways || ( gm == GlideLegato && wasGate ) );
        targetPitch = note;
        if( !glideNow || !hasPlayed ) pitch = note;
        hasPlayed   = true;
        currentNote = note;

        if( !wasGate || ( v_i( Trigger ) == TrigRetrigger && newKey ) )
        {
            if( aenv.stage == detail::Env::Idle )
            {   // from silence: line the oscillators up so every hit starts the same (808 style)
                osc[0].phase = 0;
                osc[1].phase = 0.5 + 0.1 * rng.next();
                osc[2].phase = 0.25 + 0.1 * rng.next();
                ladder.reset();
            }
            velocity = held.vel[idx] / 127.0;
            fenv.trigger();
            aenv.trigger();
            punchEnv = 1.0;
        }
        gate = true;
    }

    // Per block: read the knobs into the numbers the voice loop uses.
    void prepareBlock( int )
    {
        fenv.set( attackSec( v_f( FAttack ) ), decaySec( v_f( FDecay ) ), v_f( FSustain ), decaySec( v_f( FRelease ) ), osr );
        aenv.set( attackSec( v_f( AAttack ) ), decaySec( v_f( ADecay ) ), v_f( ASustain ), decaySec( v_f( ARelease ) ), osr );
        const double gs = glideSec( v_f( Glide ) );
        glideCoef = gs > 0 ? 1.0 - std::exp( -2.3 / ( gs * osr ) ) : 1.0;
        punchCoef = 1.0 - std::exp( -1.0 / ( 0.045 * osr ) );

        static const double octs[5] = { -2, -1, 0, 1, 2 };
        wave[0] = v_i( Osc1Wave ); wave[1] = v_i( Osc2Wave ); wave[2] = v_i( Osc3Wave );
        oscOffset[0] = 12.0 * octs[juce_clamp( v_i( Osc1Oct ), 0, 4 )];
        oscOffset[1] = 12.0 * octs[juce_clamp( v_i( Osc2Oct ), 0, 4 )] + tuneSemis( v_f( Osc2Tune ) );
        oscOffset[2] = 12.0 * octs[juce_clamp( v_i( Osc3Oct ), 0, 4 )] + tuneSemis( v_f( Osc3Tune ) );

        target.lvl[0]  = v_f( Osc1Level );
        target.lvl[1]  = v_f( Osc2Level );
        target.lvl[2]  = v_f( Osc3Level );
        target.noise   = v_f( NoiseLevel ) * v_f( NoiseLevel );
        const double d = v_f( Drive );
        target.drive   = 0.55 * ( 1.0 + 7.0 * d * d );
        target.cutOct  = v_f( Cutoff ) * 10.0;
        target.k       = 4.6 * std::pow( v_f( Resonance ), 0.85 );
        const double vol = v_f( Volume );
        outGain        = 1.25 * vol * vol;

        static const double kt[4] = { 0.0, 1.0 / 3.0, 2.0 / 3.0, 1.0 };
        keyTrack  = kt[juce_clamp( v_i( KeyTrack ), 0, 3 )];
        envOct    = v_f( EnvAmount ) * 8.0;
        velAmt    = v_f( Velocity );
        punchSemi = 24.0 * std::pow( v_f( Punch ), 1.3 );
        driftAmt  = v_f( Drift );
        bendSemi  = kBendRanges[juce_clamp( v_i( BendRange ), 0, kNumBendRanges - 1 )];
        wheelMode = v_i( WheelMode );
        lfoShape  = v_i( LfoShape );

        const int    sync  = juce_clamp( v_i( LfoSync ), 0, 6 );
        const double beats = kSyncBeats[sync];
        if( sync > 0 )
        {
            lfoInc = bpm / 60.0 / beats / osr;
            if( hostPlaying ) // lock the wobble to the beat
            {
                const double want = std::fmod( hostPpq / beats, 1.0 );
                if( std::fabs( want - lfoPhase ) > 0.02 && std::fabs( want - lfoPhase ) < 0.98 ) lfoPhase = want;
            }
        }
        else
            lfoInc = lfoHz( v_f( LfoRate ) ) / osr;
        modAmt = juce_clamp( wheel + touch, 0.0, 1.0 ) * v_f( ModDepth );

        if( firstSmooth ) { cur = target; firstSmooth = false; }
        smoothCoef = 1.0 - std::exp( -1.0 / ( 0.004 * osr ) );
    }

    double tickVoice()
    {
        // smooth knob moves (no zipper noise)
        for( int o = 0; o < 3; ++o ) cur.lvl[o] += ( target.lvl[o] - cur.lvl[o] ) * smoothCoef;
        cur.noise += ( target.noise - cur.noise ) * smoothCoef;
        cur.drive += ( target.drive - cur.drive ) * smoothCoef;
        cur.cutOct += ( target.cutOct - cur.cutOct ) * smoothCoef;
        cur.k += ( target.k - cur.k ) * smoothCoef;

        // LFO
        lfoPhase += lfoInc;
        if( lfoPhase >= 1.0 ) { lfoPhase -= 1.0; shValue = rng.next(); }
        double lfo;
        switch( lfoShape )
        {
            case LfoSquare: lfo = lfoPhase < 0.5 ? 1.0 : -1.0; break;
            case LfoSawDown: lfo = 1.0 - 2.0 * lfoPhase; break;
            case LfoSampleHold: lfo = shValue; break;
            default: lfo = 1.0 - 4.0 * std::fabs( lfoPhase - 0.5 ); break;
        }
        lfoSmooth += ( lfo - lfoSmooth ) * 0.02; // takes the click off square and S&H steps

        // analog drift: each oscillator wanders a few cents on its own
        if( ++driftCount >= 512 )
        {
            driftCount = 0;
            for( auto& t : driftTarget ) t = rng.next();
        }
        for( int o = 0; o < 3; ++o ) driftVal[o] += ( driftTarget[o] - driftVal[o] ) * 0.00002;

        pitch += ( targetPitch - pitch ) * glideCoef;
        punchEnv -= punchEnv * punchCoef;
        double p = pitch + bend * bendSemi + punchEnv * punchSemi;
        if( wheelMode == WheelVibrato ) p += lfoSmooth * modAmt;

        double mix = 0, osc3raw = 0;
        for( int o = 0; o < 3; ++o )
        {
            const double po = p + oscOffset[o] + driftAmt * 0.12 * driftVal[o];
            const double hz = std::min( 440.0 * std::exp2( ( po - 69.0 ) / 12.0 ), osr * 0.45 );
            const double s  = osc[o].tick( wave[o], hz / osr );
            if( o == 2 ) osc3raw = s;
            mix += s * cur.lvl[o];
        }
        mix += rng.next() * cur.noise;

        // mixer drive: pushing the levels into the filter is where the fatness comes from
        const double x = mix * cur.drive;

        const double fe = fenv.tick();
        const double ae = aenv.tick();
        const double velF = 1.0 - velAmt * ( 1.0 - velocity );
        double oct = cur.cutOct + envOct * fe * velF + keyTrack * ( pitch - 60.0 ) / 12.0 + driftAmt * 0.08 * driftVal[0];
        switch( wheelMode )
        {
            case WheelWobble: oct += ( 0.5 + 0.5 * lfoSmooth ) * modAmt * 4.0; break;
            case WheelGrowl: oct += osc3raw * modAmt * 2.5; break;
            case WheelOpen: oct += modAmt * 5.0; break;
            default: break;
        }
        const double fc = juce_clamp( 20.0 * std::exp2( oct ), 15.0, osr * 0.42 );
        const double g  = std::tan( 3.141592653589793 * fc / osr );
        // keep some low end as the emphasis goes up (a ladder thins out the bass)
        const double y = ladder.tick( x * ( 1.0 + 0.55 * cur.k ), g, cur.k );

        const double velA = 1.0 - velAmt * 0.75 * ( 1.0 - velocity );
        return y * ae * velA;
    }

    struct Smoothed
    {
        double lvl[3]{}, noise = 0, drive = 1, cutOct = 5, k = 0;
    };

    Values values;
    double sr = 48000, osr = 96000;

    detail::Osc       osc[3];
    detail::Env       fenv, aenv;
    detail::Ladder    ladder;
    detail::Decimator dec;
    detail::Rng       rng;

    Held   held;
    bool   gate = false, sustainPedal = false, hasPlayed = false;
    int    currentNote = -1;
    double pitch = 60, targetPitch = 60, velocity = 1;
    double bend = 0, wheel = 0, touch = 0;
    double bpm = 120, hostPpq = 0;
    bool   hostPlaying = false;

    Smoothed cur, target;
    bool     firstSmooth = true;
    double   smoothCoef = 0.01;
    int      wave[3]{ Saw, Saw, Square };
    double   oscOffset[3]{};
    double   glideCoef = 1, punchCoef = 0.001, punchEnv = 0, punchSemi = 0;
    double   keyTrack = 0, envOct = 0, velAmt = 0, driftAmt = 0, bendSemi = 2, modAmt = 0;
    int      wheelMode = 0, lfoShape = 0;
    double   lfoPhase = 0, lfoInc = 0, lfoSmooth = 0, shValue = 0;
    double   driftVal[3]{}, driftTarget[3]{};
    int      driftCount = 0;
    double   outGain = 0.6, dcX = 0, dcY = 0;
};

} // namespace openbeat::mono
