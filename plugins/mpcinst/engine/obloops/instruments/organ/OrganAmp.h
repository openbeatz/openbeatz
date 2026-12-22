// OpenBeatz Tonewheel: the valve amplifier inside the rotary cabinet (122 / 145 style), and the
// small imperfections of a real cabinet. Plain C++17, no JUCE. Own code.
//
// The amp, stage by stage (run at twice the sample rate so the tubes don't alias):
//  1. input transformer: a gentle low cut
//  2. preamp triode: asymmetric (grid current softens the top, cut-off squares the bottom), and its
//     bias moves when it is hit hard (grid current charges the coupling capacitor) so loud chords
//     squash and bloom back over ~80 ms, like the real thing
//  3. push-pull power stage: two output tubes, a little mismatched, soft symmetric limiting
//  4. power supply sag: the supply voltage drops while the amp works hard, which lowers headroom
//     and gain (the "breathing" when you lean on the swell pedal)
//  5. output transformer: bass tightens below ~50 Hz and the core saturates a bit on low notes;
//     top rolls off around 8-9 kHz
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "obloops/instruments/organ/OrganDSP.h"

namespace openbeat::organ
{

class TubeAmp
{
public:
    enum Model { Amp122 = 0, Amp145 };

    void prepare( double sampleRate )
    {
        sr  = sampleRate;
        sr2 = sampleRate * 2.0;
        // 8th order Butterworth around the 2x stage (up and down)
        static const double q[4] = { 0.5098, 0.6013, 0.9000, 2.5629 };
        const double fc = std::min( 20000.0, 0.42 * sr );
        for( int i = 0; i < 4; ++i )
        {
            up[i].lowpass( fc, q[i], sr2 );
            down[i].lowpass( fc, q[i], sr2 );
        }
        inHp.highpass( 28.0, 0.7, sr2 );
        couplingHp.setHz( 18.0, sr2 );
        otHp.highpass( 48.0, 0.62, sr2 );
        otLp.lowpass( 8800.0, 0.6, sr2 );
        coreLp.setHz( 140.0, sr2 );
        biasAtk = (float)( 1.0 - std::exp( -1.0 / ( 0.002 * sr2 ) ) );
        biasRel = (float)( 1.0 - std::exp( -1.0 / ( 0.080 * sr2 ) ) );
        sagAtk  = (float)( 1.0 - std::exp( -1.0 / ( 0.006 * sr2 ) ) );
        sagRel  = (float)( 1.0 - std::exp( -1.0 / ( 0.140 * sr2 ) ) );
        reset();
    }

    void reset()
    {
        for( auto& b : up ) b.reset();
        for( auto& b : down ) b.reset();
        inHp.reset();
        otHp.reset();
        otLp.reset();
        couplingHp.reset();
        coreLp.reset();
        bias = 0.f;
        sag  = 0.f;
    }

    // drive 0..1 (the organ's Drive knob), model 122 or 145
    void set( float drive, int model )
    {
        d = std::clamp( drive, 0.f, 1.f );
        m = model;
    }

    float process( float x )
    {
        // up: zero-stuffed, so the sample is doubled to keep the level
        float y0 = stage( up[3].process( up[2].process( up[1].process( up[0].process( 2.f * x ) ) ) ) );
        float y1 = stage( up[3].process( up[2].process( up[1].process( up[0].process( 0.f ) ) ) ) );
        down[3].process( down[2].process( down[1].process( down[0].process( y0 ) ) ) );
        return down[3].process( down[2].process( down[1].process( down[0].process( y1 ) ) ) );
    }

    float sagNow() const { return sag; }

private:
    // the triode: grid current rounds the positive side, cut-off clamps the negative side harder
    static float triode( float v )
    {
        if( v >= 0.f ) return v / ( 1.f + 0.55f * v ) - 0.07f * v * v / ( 1.f + v * v );
        const float c = 1.35f;
        return -c * std::tanh( -v / c );
    }

    float stage( float x )
    {
        const bool small = m == Amp145;
        x = inHp.process( x );

        // preamp: the Drive knob is the gain into the triode. Even at 0 it is warm, not clean.
        const float g1 = ( small ? 1.9f : 1.45f ) * ( 1.f + 9.f * d * d );
        const float v  = x * g1 - bias;
        float       p  = triode( v );
        // grid current: positive peaks pull the bias down, it recovers slowly
        const float push = std::max( 0.f, v - 0.25f );
        bias += ( push * 0.55f - bias ) * ( push * 0.55f > bias ? biasAtk : biasRel );
        p = couplingHp.hp( p );

        // power stage with supply sag
        const float vNom = small ? 0.78f : 1.0f;
        const float vcc  = vNom * ( 1.f - ( small ? 0.38f : 0.24f ) * sag );
        const float g2   = 0.9f / g1 * ( 1.f + 2.2f * d );
        const float in2  = p * g2 * ( 1.f + 1.2f * d );
        const float mis  = 0.035f; // the two output tubes are never quite matched
        float       out  = vcc * std::tanh( ( in2 + mis ) / vcc ) - vcc * std::tanh( mis / vcc );
        const float load = std::fabs( out ) / vNom;
        sag += ( load - sag ) * ( load > sag ? sagAtk : sagRel );

        // output transformer: low notes push the core a little; top end rolls off
        const float lowBand = coreLp.lp( out );
        const float core    = 0.6f * std::tanh( lowBand / 0.6f ) - lowBand;
        out = otLp.process( otHp.process( out + core ) );
        // gain back to about where it came in, so Drive changes the colour more than the volume
        return out * ( 0.85f / ( 1.f + 1.3f * d ) );
    }

    double       sr = 48000.0, sr2 = 96000.0;
    float        d = 0.25f;
    int          m = Amp122;
    dsp::Biquad  up[4], down[4], inHp, otHp, otLp;
    dsp::OnePole couplingHp, coreLp;
    float        bias = 0.f, sag = 0.f;
    float        biasAtk = 0.1f, biasRel = 0.001f, sagAtk = 0.01f, sagRel = 0.001f;
};

// A slowly wandering value around 0 (-1..1): belts slip, motors are not perfectly steady.
struct Wander
{
    dsp::Rng rng;
    float    a = 0.f, b = 0.f, coef = 0.0001f;
    explicit Wander( uint32_t seed = 5 ) : rng( seed ) {}
    void  prepare( double sr, double hz ) { coef = (float)( 1.0 - std::exp( -dsp::kTwoPi * hz / sr ) ); }
    float next()
    {
        a += ( rng.bi() * 1.7f - a ) * coef;
        b += ( a - b ) * coef;
        return std::clamp( b * 9.f, -1.f, 1.f );
    }
};

// Short allpass, used to smear the sound a little inside the cabinet.
struct Allpass
{
    std::vector<float> buf;
    int                pos = 0;
    float              g   = 0.5f;
    void prepare( int len, float gain )
    {
        buf.assign( (size_t)std::max( 1, len ), 0.f );
        pos = 0;
        g   = gain;
    }
    void  reset() { std::fill( buf.begin(), buf.end(), 0.f ); }
    float process( float x )
    {
        const float z = buf[(size_t)pos];
        const float w = x + g * z;
        buf[(size_t)pos] = w;
        pos = ( pos + 1 ) % (int)buf.size();
        return z - g * w;
    }
};

} // namespace openbeat::organ
