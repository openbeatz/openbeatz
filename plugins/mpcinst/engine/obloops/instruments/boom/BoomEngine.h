// OpenBeatz Boom engine: a deep sub-bass voice for hip hop, trap, R&B and neo soul.
//
// One note at a time (like the classic drum-machine bass). Each hit is a sine that starts a little
// sharp and drops onto the note (Punch), with a short click on top so it cuts through, then rings
// out with a long exponential tail (Decay). Play a new key while still holding the last one and it
// slides there (Slide, Overlap mode), the way trap and R&B 808 lines move. After the voice:
// Drive (Warm = round tube-ish, Hard = clipped, Fuzz = folded and buzzy) and a Tone filter.
// The oscillator and the drive run at twice the sample rate so the grit stays clean.
//
// Plain C++17, no JUCE, no allocation after prepare(). Safe to use on the audio thread.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "obloops/instruments/boom/BoomParams.h"

#include <cstdint>

namespace openbeat::boom
{

namespace detail
{
    inline double clampv( double x, double lo, double hi ) { return x < lo ? lo : ( x > hi ? hi : x ); }
    inline double noteHz( double n ) { return 440.0 * std::exp2( ( n - 69.0 ) / 12.0 ); }

    // 2x -> 1x: two cascaded biquads at 0.42 x the output rate (Butterworth 4th order).
    struct Decimator
    {
        struct Bq
        {
            double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
            double tick( double x )
            {
                const double y = b0 * x + z1;
                z1 = b1 * x - a1 * y + z2;
                z2 = b2 * x - a2 * y;
                return y;
            }
        } s[2];
        double last = 0;
        void   prepare()
        {
            // at the 2x rate: cutoff 0.21 of fs2
            const double qs[2] = { 0.5411961, 1.3065630 };
            const double w = 2.0 * M_PI * 0.21, cw = std::cos( w ), sw = std::sin( w );
            for( int i = 0; i < 2; ++i )
            {
                const double alpha = sw / ( 2.0 * qs[i] ), a0 = 1.0 + alpha;
                s[i].b0 = ( 1.0 - cw ) / 2.0 / a0;
                s[i].b1 = ( 1.0 - cw ) / a0;
                s[i].b2 = s[i].b0;
                s[i].a1 = -2.0 * cw / a0;
                s[i].a2 = ( 1.0 - alpha ) / a0;
                s[i].z1 = s[i].z2 = 0;
            }
        }
        void   push( double x ) { last = s[1].tick( s[0].tick( x ) ); }
        double out() const { return last; }
    };

    // Simple 2-pole low-pass (state variable, trapezoidal) for the Tone knob.
    struct ToneFilter
    {
        double ic1 = 0, ic2 = 0;
        double tick( double x, double g )
        {
            const double k  = 1.2; // gentle, no peak
            const double a1 = 1.0 / ( 1.0 + g * ( g + k ) );
            const double v3 = x - ic2;
            const double v1 = a1 * ic1 + g * a1 * v3;
            const double v2 = ic2 + g * v1;
            ic1             = 2.0 * v1 - ic1;
            ic2             = 2.0 * v2 - ic2;
            return v2;
        }
    };
} // namespace detail

class Engine
{
public:
    void prepare( double sampleRate )
    {
        sr  = sampleRate > 1000.0 ? sampleRate : 48000.0;
        sr2 = sr * 2.0;
        dec.prepare();
        reset();
    }

    void reset()
    {
        held = 0;
        sustain = false;
        level = 0; target = 0; gate = false; phase = 0; age = 1e9;
        fade = 0; fadePhase = 0; fadeInc = 0;
        clickEnv = 0; clickLp = 0;
        tone = {};
        dcX = dcY = 0;
        lfoPhase = 0;
        for( auto& s : smooth ) s = -1;
    }

    void  setParam( int p, float v ) { if( p >= 0 && p < NumParams ) values[(size_t)p] = v; }
    float getParam( int p ) const { return values[(size_t)p]; }
    void  setValues( const Values& v ) { values = v; }

    void noteOn( int note, int velocity )
    {
        if( velocity <= 0 ) { noteOff( note ); return; }
        const bool legato = held > 0;
        removeHeld( note );
        if( held < kMaxHeld ) heldNotes[held++] = note;
        start( note, velocity / 127.0, legato );
    }

    void noteOff( int note )
    {
        const bool wasTop = held > 0 && heldNotes[held - 1] == note;
        removeHeld( note );
        if( !wasTop ) return;
        if( held > 0 )
        {
            // back to the key you are still holding: slide there without a new hit
            slideTo( heldNotes[held - 1] );
            return;
        }
        if( !sustain ) gate = false;
    }

    void setSustain( bool down )
    {
        sustain = down;
        if( !down && held == 0 ) gate = false;
    }

    void allNotesOff()
    {
        held = 0;
        sustain = false;
        gate = false;
    }

    void setPitchBend( int value14 ) { bend = detail::clampv( ( value14 - 8192 ) / 8192.0, -1.0, 1.0 ); }
    void setModWheel( int v ) { wheel = detail::clampv( v / 127.0, 0.0, 1.0 ); }
    void setAftertouch( int v ) { touch = detail::clampv( v / 127.0, 0.0, 1.0 ); }
    void setTempo( double, double, bool ) {}

    bool isSounding() const { return level > 1e-5 || fade > 1e-5; }

    void render( float* L, float* R, int n )
    {
        prepareBlock();
        for( int i = 0; i < n; ++i )
        {
            dec.push( tick2x() );
            dec.push( tick2x() );
            double y = dec.out();
            // the Tone filter at the output rate, then a DC blocker (the drive is lopsided on purpose)
            y = toneOpen ? y : tone.tick( y, toneG );
            const double hp = y - dcX + 0.9997 * dcY;
            dcX = y;
            dcY = hp;
            outGain += 0.002 * ( outTarget - outGain );
            y   = hp * outGain * tremGain();
            // soft ceiling so a big hit never clips the host
            y = y > 0.95 ? 0.95 + 0.05 * std::tanh( ( y - 0.95 ) * 20.0 ) : ( y < -0.95 ? -0.95 - 0.05 * std::tanh( ( -y - 0.95 ) * 20.0 ) : y );
            L[i] = (float)y;
            if( R ) R[i] = (float)y;
        }
    }

private:
    static constexpr int kMaxHeld = 16;

    void removeHeld( int note )
    {
        int k = 0;
        for( int i = 0; i < held; ++i )
            if( heldNotes[i] != note ) heldNotes[k++] = heldNotes[i];
        held = k;
    }

    void start( int note, double vel, bool legato )
    {
        const int mode = (int)std::lround( values[GlideMode] );
        const bool sounding = level > 1e-3;
        const bool slide = sounding && ( mode == GlideAlways || ( mode == GlideOverlap && legato ) );

        if( slide && mode == GlideOverlap )
        {
            // trap-style slide: same hit keeps ringing, the pitch moves
            slideTo( note );
            gate = true;
            return;
        }

        if( sounding )
        {
            // the old hit fades out over 4 ms while the new one starts at zero phase (no click)
            fade = level;
            fadePhase = phase;
            fadeInc = curInc;
            fadeStep = std::exp( -1.0 / ( 0.004 * sr2 ) );
        }
        velocity = vel;
        if( slide ) slideTo( note );
        else { pitchNow = note; pitchTarget = note; }
        phase = 0;
        age = 0;
        level = 1.0 - values[Velocity] + values[Velocity] * vel; // loudness follows how hard you play
        gate = true;
        clickEnv = 1.0;
    }

    void slideTo( int note )
    {
        pitchTarget = note;
        const double t = glideSec( values[Glide] );
        slideCoef = std::exp( -1.0 / ( t * 0.33 * sr2 ) ); // reaches the note in about t
    }

    // per block: turn knobs into coefficients (smoothed where a jump would click)
    void prepareBlock()
    {
        const double vel = 1.0 - values[Velocity] + values[Velocity] * velocity;
        outTarget = std::pow( values[Volume], 1.6 ) * 1.25 / ( 1.0 + 0.6 * values[Drive] );
        if( outGain < 0 ) outGain = outTarget;

        decayCoef = std::exp( std::log( 0.001 ) / ( decaySec( values[Decay] ) * sr2 ) );
        releaseCoef = std::exp( std::log( 0.001 ) / ( releaseSec( values[Release] ) * sr2 ) );
        punchCoef = std::exp( -1.0 / ( punchSec( values[PunchTime] ) * sr2 ) );
        punchAmt = punchSemis( values[Punch] ) * ( 0.6 + 0.4 * vel );
        clickAmt = values[Click] * values[Click] * 0.9 * ( 0.5 + 0.5 * vel );
        clickCoef = std::exp( -1.0 / ( 0.0025 * sr2 ) );

        mod = detail::clampv( wheel + touch, 0.0, 1.0 ) * values[ModDepth] * 2.0;
        lfoInc = lfoHz( values[LfoRate] ) / sr;
        const int wm = (int)std::lround( values[WheelMode] );
        wheelMode = wm;

        drive = values[Drive] + ( wm == WheelGrit ? 0.6 * mod : 0.0 );
        shape = (int)std::lround( values[Shape] );

        double tn = values[Tone];
        if( wm == WheelWobble && mod > 0.0 )
            tn -= mod * 0.35 * ( 0.5 + 0.5 * std::sin( 2.0 * M_PI * lfoPhase ) );
        toneOpen = tn > 0.985;
        const double fc = std::min( toneHz( (float)std::max( 0.0, tn ) ), sr * 0.45 );
        toneG = std::tan( M_PI * fc / sr );

        bendSemis = bend * kBendRanges[std::clamp( (int)std::lround( values[BendRange] ), 0, kNumBendRanges - 1 )];
        tuneOff = tuneSemis( values[Tune] );
        ringMode = (int)std::lround( values[Length] ) == LengthRing;
    }

    double tremGain()
    {
        lfoPhase += lfoInc;
        if( lfoPhase >= 1.0 ) lfoPhase -= 1.0;
        if( wheelMode == WheelTremolo && mod > 0.0 )
            return 1.0 - 0.5 * std::min( 1.0, mod ) * ( 0.5 + 0.5 * std::sin( 2.0 * M_PI * lfoPhase ) );
        return 1.0;
    }

    double shapeIt( double x ) const
    {
        const double g = 1.0 + drive * drive * 14.0;
        switch( shape )
        {
            case ShapeHard:
            {
                const double y = x * g;
                return ( y > 1.0 ? 1.0 : ( y < -1.0 ? -1.0 : y - y * y * y / 9.0 ) ) / ( g > 1.5 ? 0.9 : 1.0 );
            }
            case ShapeFuzz:
            {
                // fold back over the top, buzzy and bright
                double y = x * g * 1.3;
                y = std::sin( y ) * 0.7 + std::tanh( y ) * 0.3;
                return y;
            }
            default:
            {
                // warm: lopsided tanh adds even harmonics (the "tube" side), level-matched
                const double y = std::tanh( g * ( x + 0.12 * drive ) ) - std::tanh( g * 0.12 * drive );
                return y / std::tanh( g ) * ( 1.0 + 0.15 * drive );
            }
        }
    }

    double tick2x()
    {
        // pitch: slide, punch, bend, vibrato
        pitchNow = pitchTarget + ( pitchNow - pitchTarget ) * slideCoef;
        punchEnv = age == 0 ? 1.0 : punchEnv * punchCoef;
        double semis = pitchNow + tuneOff + bendSemis + punchAmt * punchEnv;
        if( wheelMode == WheelVibrato && mod > 0.0 )
            semis += 0.6 * std::min( 1.0, mod ) * std::sin( 2.0 * M_PI * lfoPhase );
        curInc = detail::noteHz( semis ) / sr2;
        ++age;

        // loudness: 1 ms rise, long exponential tail; Gate mode lets go with Release
        if( !gate && !ringMode ) level *= releaseCoef;
        else level *= decayCoef;
        if( age < (int)( 0.001 * sr2 ) ) target = age / ( 0.001 * sr2 );
        else target = 1.0;
        if( level < 1e-7 ) level = 0;

        phase += curInc;
        if( phase >= 1.0 ) phase -= 1.0;
        double x = std::sin( 2.0 * M_PI * phase ) * level * target;

        // the old hit, fading out under the new one
        if( fade > 1e-6 )
        {
            fadePhase += fadeInc;
            if( fadePhase >= 1.0 ) fadePhase -= 1.0;
            x += std::sin( 2.0 * M_PI * fadePhase ) * fade;
            fade *= fadeStep;
        }
        else fade = 0;

        // click: a tiny burst of filtered noise plus a 1.6 kHz blip, a few ms long
        if( clickEnv > 1e-4 && clickAmt > 0.0 )
        {
            rng = rng * 1664525u + 1013904223u;
            const double noise = ( (double)( rng >> 8 ) / 8388608.0 ) - 1.0;
            clickLp += 0.35 * ( noise - clickLp );
            const double blip = std::sin( 2.0 * M_PI * 1600.0 * age / sr2 );
            x += ( 0.6 * clickLp + 0.5 * blip ) * clickEnv * clickAmt;
            clickEnv *= clickCoef;
        }

        return shapeIt( x * 0.9 );
    }

    Values values = defaultValues();
    double sr = 48000.0, sr2 = 96000.0;
    detail::Decimator  dec;
    detail::ToneFilter tone;

    int    heldNotes[kMaxHeld]{};
    int    held = 0;
    bool   sustain = false, gate = false, ringMode = false, toneOpen = true;

    double pitchNow = 36, pitchTarget = 36, slideCoef = 0;
    double phase = 0, curInc = 0, level = 0, target = 0, velocity = 1.0;
    double punchEnv = 0, punchCoef = 0, punchAmt = 0;
    long   age = 1000000000L;
    double fade = 0, fadePhase = 0, fadeInc = 0, fadeStep = 0;
    double clickEnv = 0, clickLp = 0, clickAmt = 0, clickCoef = 0;
    uint32_t rng = 22222u;
    double decayCoef = 0.9999, releaseCoef = 0.99;
    double drive = 0, toneG = 1;
    int    shape = 0, wheelMode = 0;
    double bend = 0, wheel = 0, touch = 0, mod = 0, bendSemis = 0, tuneOff = 0;
    double lfoPhase = 0, lfoInc = 0;
    double dcX = 0, dcY = 0, outGain = -1, outTarget = 1;
    double smooth[4]{ -1, -1, -1, -1 };
};

} // namespace openbeat::boom
