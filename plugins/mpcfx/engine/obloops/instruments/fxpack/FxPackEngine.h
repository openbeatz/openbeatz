// OpenBeatz FX Pack: three small effects, a few knobs each.
//
//   Envelope Filter  the funk auto-wah: the harder you play, the more the filter opens ("quack").
//                    For clav, bass, keys and guitar.
//   Drum Punch       one knob that adds smack and weight to drums: more attack, a fuller body,
//                    a little saturation, all level-matched.
//   Tape             warm tape: soft saturation, a low "head bump", softened highs, a touch of
//                    wow and (optional) hiss. For a track or the whole mix.
//
// Each is a separate class with setParam() and process(L, R, n) in place. Plain C++17, no JUCE,
// no allocation after prepare(). Safe on the audio thread.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace openbeat::fxpack
{

namespace detail
{
    struct Svf
    {
        double s1 = 0, s2 = 0;
        // returns band-pass; lp/hp out
        double tick( double x, double g, double k, double& lp, double& hp )
        {
            const double a1 = 1.0 / ( 1.0 + g * ( g + k ) );
            const double v3 = x - s2, v1 = a1 * s1 + g * a1 * v3, v2 = s2 + g * v1;
            s1 = 2 * v1 - s1;
            s2 = 2 * v2 - s2;
            lp = v2;
            hp = x - k * v1 - v2;
            return v1;
        }
    };
    inline double gFor( double hz, double sr ) { return std::tan( M_PI * std::min( hz, sr * 0.45 ) / sr ); }
    inline double coef( double sec, double sr ) { return 1.0 - std::exp( -1.0 / ( std::max( 1e-4, sec ) * sr ) ); }
} // namespace detail

// ------------------------------------------------------------------------------------------
class EnvelopeFilter
{
public:
    enum Param { Sensitivity = 0, Range, Resonance, Speed, Mode, Mix, NumParams };
    enum Modes { ModeBand = 0, ModeLow };
    static const char* name( int p )
    {
        static const char* n[NumParams] = { "Sensitivity", "Range", "Resonance", "Speed", "Mode (Wah|Low)", "Mix" };
        return n[std::clamp( p, 0, NumParams - 1 )];
    }

    void prepare( double sampleRate ) { sr = sampleRate > 1000 ? sampleRate : 48000; reset(); }
    void reset() { env = 0; pIn = pWet = 0; makeup = 1; for( auto& f : f_ ) f = {}; }
    void setParam( int p, float v ) { if( p >= 0 && p < NumParams ) values[(size_t)p] = v; }
    float getParam( int p ) const { return values[(size_t)p]; }

    void process( float* L, float* R, int n )
    {
        const double sens = 2.0 + 30.0 * values[Sensitivity] * values[Sensitivity];
        const double lo = 180.0, hi = 180.0 * std::pow( 2.0, 1.5 + 3.5 * values[Range] ); // 1.5 to 5 octaves of sweep
        const double k = 1.0 / ( 1.0 + 9.0 * values[Resonance] );
        const double atk = detail::coef( 0.003, sr ), rel = detail::coef( 0.04 + 0.35 * ( 1.0 - values[Speed] ), sr );
        const bool   low = values[Mode] > 0.5f;
        const double mix = values[Mix];
        const double lvl = detail::coef( 0.4, sr );
        for( int i = 0; i < n; ++i )
        {
            const double inL = L[i], inR = R ? R[i] : inL;
            const double a = std::fabs( 0.5 * ( inL + inR ) );
            env += ( a > env ? atk : rel ) * ( a - env );
            const double c = std::min( 1.0, env * sens );
            const double fc = lo * std::pow( hi / lo, c );
            const double g = detail::gFor( fc, sr );
            double in[2] = { inL, inR }, out[2], wet[2];
            for( int ch = 0; ch < 2; ++ch )
            {
                double lp, hp;
                const double bp = f_[ch].tick( in[ch], g, k, lp, hp );
                // band-pass normalised to unity at its peak, plus a little low end so bass keeps its weight
                wet[ch] = low ? lp : bp * k * 1.7 + lp * 0.3;
            }
            // auto level: a slow follower keeps the wah as loud as what went in (a wah removes lows)
            const double pin = 0.5 * ( inL * inL + inR * inR ), pw = 0.5 * ( wet[0] * wet[0] + wet[1] * wet[1] );
            pIn += lvl * ( pin - pIn );
            pWet += lvl * ( pw - pWet );
            const double target = pWet > 1e-9 ? std::clamp( std::sqrt( pIn / pWet ), 0.7, 4.0 ) : 1.0;
            makeup += 0.0005 * ( target - makeup );
            for( int ch = 0; ch < 2; ++ch )
                out[ch] = in[ch] + ( std::tanh( wet[ch] * makeup * 0.8 ) / 0.8 - in[ch] ) * mix;
            L[i] = (float)out[0];
            if( R ) R[i] = (float)out[1];
        }
    }

private:
    std::array<float, NumParams> values{ 0.5f, 0.6f, 0.6f, 0.5f, 0.0f, 1.0f };
    double sr = 48000, env = 0, pIn = 0, pWet = 0, makeup = 1;
    detail::Svf f_[2];
};

// ------------------------------------------------------------------------------------------
class DrumPunch
{
public:
    enum Param { Punch = 0, Body, Grit, Mix, NumParams };
    static const char* name( int p )
    {
        static const char* n[NumParams] = { "Punch", "Body", "Grit", "Mix" };
        return n[std::clamp( p, 0, NumParams - 1 )];
    }

    void prepare( double sampleRate ) { sr = sampleRate > 1000 ? sampleRate : 48000; reset(); }
    void reset() { fast = slow = 0; for( auto& f : low ) f = {}; gainSm = 1; }
    void setParam( int p, float v ) { if( p >= 0 && p < NumParams ) values[(size_t)p] = v; }
    float getParam( int p ) const { return values[(size_t)p]; }

    void process( float* L, float* R, int n )
    {
        const double punch = values[Punch], body = values[Body], grit = values[Grit], mix = values[Mix];
        const double cf = detail::coef( 0.0015, sr ), cs = detail::coef( 0.03, sr );
        const double gLow = detail::gFor( 110.0, sr );
        const double drive = 1.0 + grit * 2.5;
        const double makeup = 1.0 / ( 1.0 + 0.3 * punch + 0.35 * body );
        for( int i = 0; i < n; ++i )
        {
            const double inL = L[i], inR = R ? R[i] : inL;
            const double a = std::fabs( inL ) + std::fabs( inR );
            fast += cf * ( a - fast );
            slow += cs * ( a - slow );
            // transient: how far the fast follower is above the slow one = the hit's attack
            const double tr = slow > 1e-6 ? std::clamp( fast / slow - 1.0, 0.0, 1.5 ) : 0.0;
            const double g = 1.0 + punch * 0.9 * tr;       // up to about +7 dB on the hit
            gainSm += ( g - gainSm ) * 0.25;
            double in[2] = { inL, inR }, out[2];
            for( int ch = 0; ch < 2; ++ch )
            {
                double lp, hp;
                low[ch].tick( in[ch], gLow, 1.0, lp, hp );
                double y = in[ch] * gainSm + lp * body * 1.4;                 // smack + weight
                y += ( std::tanh( y * drive ) / drive - y ) * std::min( 1.0, grit * 1.5 ); // grit: blend in saturation
                y *= makeup;
                if( std::fabs( y ) > 0.9 ) y = std::copysign( 0.9 + 0.1 * std::tanh( ( std::fabs( y ) - 0.9 ) * 10.0 ), y ); // safety knee
                out[ch] = in[ch] + ( y - in[ch] ) * mix;
            }
            L[i] = (float)out[0];
            if( R ) R[i] = (float)out[1];
        }
    }

private:
    std::array<float, NumParams> values{ 0.5f, 0.3f, 0.25f, 1.0f };
    double sr = 48000, fast = 0, slow = 0, gainSm = 1;
    detail::Svf low[2];
};

// ------------------------------------------------------------------------------------------
class Tape
{
public:
    enum Param { Drive = 0, Warmth, Wow, Hiss, Mix, NumParams };
    static const char* name( int p )
    {
        static const char* n[NumParams] = { "Drive", "Warmth", "Wow", "Hiss", "Mix" };
        return n[std::clamp( p, 0, NumParams - 1 )];
    }

    void prepare( double sampleRate )
    {
        sr = sampleRate > 1000 ? sampleRate : 48000;
        dlen = (int)( sr * 0.02 ) + 4;
        for( auto& d : dl ) d.assign( (size_t)dlen, 0.f );
        reset();
    }
    void reset()
    {
        for( auto& d : dl ) std::fill( d.begin(), d.end(), 0.f );
        w = 0;
        for( auto& f : bump ) f = {};
        for( auto& f : hf ) f = {};
        wowPh = 0;
        flutPh = 0.3;
    }
    void setParam( int p, float v ) { if( p >= 0 && p < NumParams ) values[(size_t)p] = v; }
    float getParam( int p ) const { return values[(size_t)p]; }

    void process( float* L, float* R, int n )
    {
        const double drive = 1.0 + values[Drive] * 4.0;
        const double warmth = values[Warmth];
        const double gB = detail::gFor( 90.0, sr ), gH = detail::gFor( 18000.0 * std::pow( 0.3, warmth ), sr );
        const double wow = values[Wow], hiss = values[Hiss] * values[Hiss] * 0.004, mix = values[Mix];
        const double wowInc = 0.55 / sr, flutInc = 7.5 / sr;
        for( int i = 0; i < n; ++i )
        {
            const double inL = L[i], inR = R ? R[i] : inL;
            wowPh += wowInc; if( wowPh >= 1 ) wowPh -= 1;
            flutPh += flutInc; if( flutPh >= 1 ) flutPh -= 1;
            const double d = ( 0.004 + wow * ( 0.0018 * std::sin( 2 * M_PI * wowPh ) + 0.00025 * std::sin( 2 * M_PI * flutPh ) ) ) * sr;
            double in[2] = { inL, inR }, out[2];
            for( int ch = 0; ch < 2; ++ch )
            {
                // saturation: soft, slightly lopsided like tape
                double y = in[ch] * drive;
                y = ( std::tanh( y + 0.05 ) - std::tanh( 0.05 ) ) / drive * ( 1.0 + 0.25 * values[Drive] );
                // head bump (a gentle lift around 90 Hz) and softer highs
                double lp, hp;
                const double bp = bump[ch].tick( y, gB, 1.2, lp, hp );
                y += bp * 0.5 * warmth;
                hf[ch].tick( y, gH, 1.3, lp, hp );
                y = lp;
                // wow: a slowly moving short delay
                dl[ch][(size_t)w] = (float)y;
                double pos = w - d;
                while( pos < 0 ) pos += dlen;
                const int i0 = (int)pos;
                const double fr = pos - i0;
                const double a = dl[ch][(size_t)i0], b = dl[ch][(size_t)( ( i0 + 1 ) % dlen )];
                y = wow > 0.001 ? a + ( b - a ) * fr : y;
                rng = rng * 1664525u + 1013904223u;
                y += ( ( (double)( rng >> 8 ) / 8388608.0 ) - 1.0 ) * hiss;
                out[ch] = in[ch] + ( y - in[ch] ) * mix;
            }
            w = ( w + 1 ) % dlen;
            L[i] = (float)out[0];
            if( R ) R[i] = (float)out[1];
        }
    }

private:
    std::array<float, NumParams> values{ 0.35f, 0.5f, 0.2f, 0.0f, 1.0f };
    double sr = 48000, wowPh = 0, flutPh = 0;
    std::array<std::vector<float>, 2> dl;
    int    dlen = 1, w = 0;
    detail::Svf bump[2], hf[2];
    uint32_t rng = 31337u;
};

} // namespace openbeat::fxpack
