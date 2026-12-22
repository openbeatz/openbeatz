// OpenBeatz Duo: a compact two-oscillator analog-style synth.
//
//   Osc 1 + Osc 2 (wave knob sweeps Sine > Triangle > Saw > Square > Thin pulse, Osc 2 can sync
//   to Osc 1) + Sub (square, an octave under Osc 1) + Noise
//   -> Fold (wavefolder) -> Drive -> 4-pole ladder filter (Low 24 / Low 12 / Band / High)
//   -> amp contour. Mod wheel: LFO with its own speed knob, onto pitch, filter, wave, fold or level.
//   Voices: Mono (glide, last-note) or Duo (two notes at once, one per oscillator, sharing the
//   filter and contours, like the paraphonic analog synths).
//
// Shares the building blocks (polyBLEP, contours, saturation, decimator) with OpenBeatz Mono
// (plugins/mono/engine/MonoEngine.h). Written from scratch, no GPL code.
// Plain C++17, no JUCE, real-time safe (no allocation or locks in render()). Runs at 2x.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "obloops/instruments/duo/DuoParams.h"
#include "obloops/instruments/mono/MonoEngine.h" // openbeat::mono::detail building blocks

#include <algorithm>
#include <cstdint>

namespace openbeat::duo
{

namespace detail
{
    using openbeat::mono::detail::polyBlep;
    using openbeat::mono::detail::sat;
    using openbeat::mono::detail::Rng;
    using openbeat::mono::detail::Env;
    using openbeat::mono::detail::Decimator;

    // One oscillator whose wave knob (0..1) sweeps smoothly: 0 Sine, .25 Triangle, .5 Saw,
    // .75 Square, then the pulse narrows to a thin, nasal pulse at 1.
    struct MorphOsc
    {
        double phase = 0;
        bool   wrapped = false; // true on the sample the phase went past 1 (for sync)
        double wrapFrac = 0;    // how far past 1 it went, in samples

        static double shape( int s, double p, double dt )
        {
            switch( s )
            {
                case 0: return std::sin( 6.283185307179586 * p );
                case 1: return 1.0 - 4.0 * std::fabs( p - 0.5 );
                case 2: return 2.0 * p - 1.0 - polyBlep( p, dt );
                default: return pulse( p, dt, 0.5 );
            }
        }
        // High for the last pw of the cycle, so its rising edge lines up with the saw's top.
        static double pulse( double p, double dt, double pw )
        {
            double y = p < 1.0 - pw ? -1.0 : 1.0;
            y -= polyBlep( p, dt );
            double q = p - ( 1.0 - pw );
            if( q < 0 ) q += 1.0;
            y += polyBlep( q, dt );
            return y - ( 2.0 * pw - 1.0 ); // no DC as it narrows
        }

        double tick( double morph, double dt )
        {
            const double p = phase;
            phase += dt;
            wrapped = phase >= 1.0;
            if( wrapped ) { phase -= 1.0; wrapFrac = phase / dt; }
            return value( morph, p, dt );
        }
        static double value( double morph, double p, double dt )
        {
            const double m = std::clamp( morph, 0.0, 1.0 ) * 4.0;
            if( m >= 3.0 ) return pulse( p, dt, 0.5 - 0.40 * ( m - 3.0 ) ); // square narrows to ~10%
            const int    i = (int)m;
            const double f = m - i;
            if( f < 1e-4 ) return shape( i, p, dt );
            return shape( i, p, dt ) * ( 1.0 - f ) + shape( i + 1, p, dt ) * f;
        }
        // Hard sync: restart in step with the master, keeping the sub-sample offset.
        void syncTo( double masterFrac, double dt ) { phase = masterFrac * dt; }
    };

    // 4-pole ladder, zero-delay feedback, saturating input, with the stage outputs mixed for the
    // other modes (the classic multimode ladder recipe). k = 0..~4.2 (4 = self-oscillation).
    struct Ladder
    {
        double s[4] = { 0, 0, 0, 0 };
        void   reset() { s[0] = s[1] = s[2] = s[3] = 0; }
        double tick( double x, double g, double k, int mode )
        {
            const double G  = g / ( 1.0 + g );
            const double ig = 1.0 / ( 1.0 + g );
            const double S  = G * G * G * s[0] * ig + G * G * s[1] * ig + G * s[2] * ig + s[3] * ig;
            const double G4 = G * G * G * G;
            const double y4 = ( G4 * x + S ) / ( 1.0 + k * G4 );
            const double u0 = sat( x - k * y4 );
            double y[4], u = u0;
            for( int i = 0; i < 4; ++i )
            {
                const double v = ( u - s[i] ) * G;
                y[i] = v + s[i];
                s[i] = y[i] + v;
                u    = y[i];
            }
            switch( mode )
            {
                case Low12: return y[1];
                case Band: return 2.4 * ( y[1] - y[2] );
                case High: return u0 - 2.0 * y[0] + y[1];
                default: return y[3];
            }
        }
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
    void setPitchBend( int value14 ) { bend = clampv( ( value14 - 8192 ) / 8192.0, -1.0, 1.0 ); }
    void setModWheel( int v ) { wheel = clampv( v / 127.0, 0.0, 1.0 ); }
    void setAftertouch( int v ) { touch = clampv( v / 127.0, 0.0, 1.0 ); }
    void setTempo( double newBpm, double ppq, bool playing )
    {
        if( newBpm > 20 && newBpm < 999 ) bpm = newBpm;
        hostPlaying = playing;
        hostPpq     = ppq;
    }

    bool isSounding() const { return aenv.stage != detail::Env::Idle; }

    void render( float* L, float* R, int n )
    {
        prepareBlock();
        for( int i = 0; i < n; ++i )
        {
            dec.push( tickVoice() );
            dec.push( tickVoice() );
            double y = dec.out();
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
    template <typename T> static T clampv( T v, T lo, T hi ) { return v < lo ? lo : ( v > hi ? hi : v ); }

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

    // Picks the sounding note(s) after any key change, and starts, glides or releases.
    // Mono: last note played. Duo: the two newest keys, the lower on Osc 1, the higher on Osc 2;
    // with one key down both oscillators play it.
    void update( bool newKey )
    {
        if( held.n == 0 )
        {
            if( gate ) { fenv.release(); aenv.release(); }
            gate = false;
            return;
        }
        const int last = held.n - 1;
        int n1 = held.note[last], n2 = n1;
        if( v_i( Voices ) == VoiceDuo && held.n >= 2 )
        {
            const int a = held.note[last - 1], b = held.note[last];
            n1 = std::min( a, b );
            n2 = std::max( a, b );
        }
        const bool wasGate = gate;
        if( wasGate && n1 == note1 && n2 == note2 ) return;

        const int  gm       = v_i( GlideMode );
        const bool glideNow = glideSec( v_f( Glide ) ) > 0 && ( gm == GlideAlways || ( gm == GlideLegato && wasGate ) );
        target1 = n1;
        target2 = n2;
        if( !glideNow || !hasPlayed ) { pitch1 = n1; pitch2 = n2; }
        hasPlayed = true;
        note1 = n1;
        note2 = n2;

        // In Duo, adding the second key doesn't restart the contours unless Retrigger is on.
        if( !wasGate || ( v_i( Trigger ) == TrigRetrigger && newKey ) )
        {
            if( aenv.stage == detail::Env::Idle )
            {   // from silence: line the oscillators up so every hit starts the same
                osc[0].phase = 0;
                osc[1].phase = 0.5 + 0.1 * rng.next();
                subPhase     = 0;
                ladder.reset();
            }
            velocity = held.vel[last] / 127.0;
            fenv.trigger();
            aenv.trigger();
        }
        gate = true;
    }

    void prepareBlock()
    {
        fenv.set( attackSec( v_f( FAttack ) ), decaySec( v_f( FDecay ) ), v_f( FSustain ), decaySec( v_f( FRelease ) ), osr );
        aenv.set( attackSec( v_f( AAttack ) ), decaySec( v_f( ADecay ) ), v_f( ASustain ), decaySec( v_f( ARelease ) ), osr );
        const double gs = glideSec( v_f( Glide ) );
        glideCoef = gs > 0 ? 1.0 - std::exp( -2.3 / ( gs * osr ) ) : 1.0;

        static const double octs[5] = { -2, -1, 0, 1, 2 };
        oscOffset[0] = 12.0 * octs[clampv( v_i( Osc1Oct ), 0, 4 )];
        oscOffset[1] = 12.0 * octs[clampv( v_i( Osc2Oct ), 0, 4 )] + tuneSemis( v_f( Osc2Tune ) );
        syncOn       = v_i( Sync ) == 1;
        filterMode   = clampv( v_i( FilterMode ), 0, 3 );

        const double mx = v_f( Mix );
        // equal-power-ish balance so the middle isn't a dip
        target.lvl[0] = std::cos( mx * 1.5707963 ) * 1.15;
        target.lvl[1] = std::sin( mx * 1.5707963 ) * 1.15;
        target.sub    = v_f( SubLevel ) * 0.9;
        target.noise  = v_f( NoiseLevel ) * v_f( NoiseLevel );
        target.wave[0] = v_f( Osc1Wave );
        target.wave[1] = v_f( Osc2Wave );
        target.fold   = v_f( Fold );
        const double d = v_f( Drive );
        target.drive  = 0.55 * ( 1.0 + 7.0 * d * d );
        target.cutOct = v_f( Cutoff ) * 10.0;
        target.k      = 4.6 * std::pow( v_f( Resonance ), 0.85 );
        const double vol = v_f( Volume );
        outGain       = 1.25 * vol * vol;

        static const double kt[4] = { 0.0, 1.0 / 3.0, 2.0 / 3.0, 1.0 };
        keyTrack  = kt[clampv( v_i( KeyTrack ), 0, 3 )];
        envOct    = v_f( EnvAmount ) * 8.0;
        velAmt    = v_f( Velocity );
        driftAmt  = v_f( Drift );
        bendSemi  = kBendRanges[clampv( v_i( BendRange ), 0, kNumBendRanges - 1 )];
        wheelMode = v_i( WheelMode );
        lfoShape  = v_i( LfoShape );

        const int    syncSel = clampv( v_i( LfoSync ), 0, 6 );
        const double beats   = kSyncBeats[syncSel];
        if( syncSel > 0 )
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
        modAmt = clampv( wheel + touch, 0.0, 1.0 ) * v_f( ModDepth );

        if( firstSmooth ) { cur = target; firstSmooth = false; }
        smoothCoef = 1.0 - std::exp( -1.0 / ( 0.004 * osr ) );
    }

    static double fold( double x, double amount )
    {
        if( amount <= 0.001 ) return x;
        // a sine folder: as the gain goes up the peaks fold back over and new harmonics appear
        const double g = 1.0 + 6.0 * amount * amount;
        const double f = std::sin( 1.5707963 * x * g );
        const double w = std::min( 1.0, amount * 4.0 ); // fade in gently near zero
        return x + ( f - x ) * w;
    }

    double tickVoice()
    {
        const double sc = smoothCoef;
        for( int o = 0; o < 2; ++o )
        {
            cur.lvl[o] += ( target.lvl[o] - cur.lvl[o] ) * sc;
            cur.wave[o] += ( target.wave[o] - cur.wave[o] ) * sc;
        }
        cur.sub += ( target.sub - cur.sub ) * sc;
        cur.noise += ( target.noise - cur.noise ) * sc;
        cur.fold += ( target.fold - cur.fold ) * sc;
        cur.drive += ( target.drive - cur.drive ) * sc;
        cur.cutOct += ( target.cutOct - cur.cutOct ) * sc;
        cur.k += ( target.k - cur.k ) * sc;

        // LFO (what the mod wheel brings in)
        lfoPhase += lfoInc;
        if( lfoPhase >= 1.0 ) { lfoPhase -= 1.0; shValue = rng.next(); }
        double lfo;
        switch( lfoShape )
        {
            case LfoSine: lfo = std::sin( 6.283185307179586 * lfoPhase ); break;
            case LfoSquare: lfo = lfoPhase < 0.5 ? 1.0 : -1.0; break;
            case LfoSaw: lfo = 1.0 - 2.0 * lfoPhase; break;
            case LfoSampleHold: lfo = shValue; break;
            default: lfo = 1.0 - 4.0 * std::fabs( lfoPhase - 0.5 ); break;
        }
        lfoSmooth += ( lfo - lfoSmooth ) * 0.02;
        const double lfoM = lfoSmooth * modAmt;

        // analog drift
        if( ++driftCount >= 512 )
        {
            driftCount = 0;
            for( auto& t : driftTarget ) t = rng.next();
        }
        for( int o = 0; o < 3; ++o ) driftVal[o] += ( driftTarget[o] - driftVal[o] ) * 0.00002;

        pitch1 += ( target1 - pitch1 ) * glideCoef;
        pitch2 += ( target2 - pitch2 ) * glideCoef;
        double common = bend * bendSemi;
        if( wheelMode == WheelVibrato ) common += lfoM;

        auto hzOf = [&]( double semis ) { return std::min( 440.0 * std::exp2( ( semis - 69.0 ) / 12.0 ), osr * 0.45 ); };
        const double hz1 = hzOf( pitch1 + common + oscOffset[0] + driftAmt * 0.12 * driftVal[0] );
        const double hz2 = hzOf( pitch2 + common + oscOffset[1] + driftAmt * 0.12 * driftVal[1] );
        const double dt1 = hz1 / osr, dt2 = hz2 / osr;

        double w1 = cur.wave[0], w2 = cur.wave[1], fl = cur.fold;
        if( wheelMode == WheelWave ) // sweeps both waves (pulse width on Square)
        {
            w1 = clampv( w1 + 0.25 * lfoM, 0.0, 1.0 );
            w2 = clampv( w2 + 0.25 * lfoM, 0.0, 1.0 );
        }
        if( wheelMode == WheelFold ) fl = clampv( fl + ( 0.5 + 0.5 * lfoSmooth ) * modAmt * 0.8, 0.0, 1.0 );

        const double s1 = osc[0].tick( w1, dt1 );
        double s2;
        if( syncOn && osc[0].wrapped )
        {   // Osc 2 restarts with Osc 1: tear-y sync leads (play with Tune 2 for the sweep)
            osc[1].syncTo( osc[0].wrapFrac, dt2 );
            s2 = detail::MorphOsc::value( w2, osc[1].phase, dt2 );
            osc[1].phase += dt2;
        }
        else
            s2 = osc[1].tick( w2, dt2 );

        // sub: a square one octave under Osc 1 (rounded a little so it's weight, not buzz)
        subPhase += dt1 * 0.5;
        if( subPhase >= 1.0 ) subPhase -= 1.0;
        const double sub = detail::MorphOsc::pulse( subPhase, dt1 * 0.5, 0.5 );
        subLp += ( sub - subLp ) * 0.25;

        double mix = s1 * cur.lvl[0] + s2 * cur.lvl[1] + subLp * cur.sub + rng.next() * cur.noise;
        mix = fold( mix * 0.8, fl ) / 0.8;

        const double x = mix * cur.drive;

        const double fe   = fenv.tick();
        const double ae   = aenv.tick();
        const double velF = 1.0 - velAmt * ( 1.0 - velocity );
        const double kp   = 0.5 * ( pitch1 + pitch2 );
        double oct = cur.cutOct + envOct * fe * velF + keyTrack * ( kp - 60.0 ) / 12.0 + driftAmt * 0.08 * driftVal[2];
        if( wheelMode == WheelFilter ) oct += ( 0.5 + 0.5 * lfoSmooth ) * modAmt * 4.0;
        const double fc = clampv( 20.0 * std::exp2( oct ), 15.0, osr * 0.42 );
        const double g  = std::tan( 3.141592653589793 * fc / osr );
        const double comp = filterMode == High ? 1.0 : 1.0 + 0.55 * cur.k; // keep the low end as resonance rises
        const double y  = ladder.tick( x * comp, g, cur.k, filterMode );

        double amp = ae * ( 1.0 - velAmt * 0.75 * ( 1.0 - velocity ) );
        if( wheelMode == WheelTremolo ) amp *= 1.0 - modAmt * ( 0.5 + 0.5 * lfoSmooth ) * 0.9;
        return y * amp;
    }

    struct Smoothed
    {
        double lvl[2]{}, wave[2]{ 0.5, 0.5 }, sub = 0, noise = 0, fold = 0, drive = 1, cutOct = 5, k = 0;
    };

    Values values;
    double sr = 48000, osr = 96000;

    detail::MorphOsc  osc[2];
    detail::Env       fenv, aenv;
    detail::Ladder    ladder;
    detail::Decimator dec;
    detail::Rng       rng;

    Held   held;
    bool   gate = false, sustainPedal = false, hasPlayed = false;
    int    note1 = -1, note2 = -1;
    double pitch1 = 60, pitch2 = 60, target1 = 60, target2 = 60, velocity = 1;
    double bend = 0, wheel = 0, touch = 0;
    double bpm = 120, hostPpq = 0;
    bool   hostPlaying = false;

    Smoothed cur, target;
    bool     firstSmooth = true;
    double   smoothCoef = 0.01;
    double   oscOffset[2]{};
    bool     syncOn = false;
    int      filterMode = Low24;
    double   subPhase = 0, subLp = 0;
    double   glideCoef = 1;
    double   keyTrack = 0, envOct = 0, velAmt = 0, driftAmt = 0, bendSemi = 2, modAmt = 0;
    int      wheelMode = 0, lfoShape = 0;
    double   lfoPhase = 0, lfoInc = 0, lfoSmooth = 0, shValue = 0;
    double   driftVal[3]{}, driftTarget[3]{};
    int      driftCount = 0;
    double   outGain = 0.6, dcX = 0, dcY = 0;
};

} // namespace openbeat::duo
