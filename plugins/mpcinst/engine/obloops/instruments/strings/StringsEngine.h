// OpenBeatz Strings: a 70s-style string machine, the warm string section on countless soul,
// funk and R&B records. Every key has bright sawtooth "strings" at three footages (Low = an octave
// down, Body, Bright = an octave up); they swell in and fade out, then go through the thing that
// makes the sound: an ensemble (three slowly wobbling short delays that turn one string into a
// whole section). A slow phaser on top is the classic soul move.
//
// Plain C++17, no JUCE, no allocation after prepare(). Safe to use on the audio thread.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace openbeat::strings
{

inline constexpr const char* kVersion = "1.0";

enum Param
{
    Low = 0, Body, Bright,
    Attack, Release, Tone,
    Ensemble, Phaser, PhaserSpeed,
    LfoRate, WheelMode,
    Velocity, Volume, BendRange,
    NumParams
};

enum WheelModes { WheelVibrato = 0, WheelTone, WheelPhaser };

inline constexpr int kBendRanges[] = { 1, 2, 3, 5, 7, 12, 24 };
inline constexpr int kNumBendRanges = 7;

struct ParamInfo
{
    const char* key;
    const char* label;
    const char* choices;
    float       def;
    int         numChoices() const
    {
        if( !choices ) return 0;
        int n = 1;
        for( const char* c = choices; *c; ++c ) n += *c == '|';
        return n;
    }
    std::string choice( int i ) const
    {
        std::string s = choices ? choices : "";
        size_t      start = 0;
        for( int k = 0; k < i; ++k )
        {
            start = s.find( '|', start );
            if( start == std::string::npos ) return {};
            ++start;
        }
        return s.substr( start, s.find( '|', start ) - start );
    }
};

inline const ParamInfo& paramInfo( int p )
{
    static const ParamInfo info[NumParams] = {
        { "low", "Low", nullptr, 0.25f },
        { "body", "Body", nullptr, 0.8f },
        { "bright", "Bright", nullptr, 0.45f },
        { "attack", "Attack", nullptr, 0.35f },
        { "release", "Release", nullptr, 0.45f },
        { "tone", "Tone", nullptr, 0.55f },
        { "ensemble", "Ensemble", nullptr, 0.7f },
        { "phaser", "Phaser", nullptr, 0.0f },
        { "phaserspeed", "Phase Speed", nullptr, 0.3f },
        { "lforate", "Mod Speed", nullptr, 0.72f },
        { "wheel", "Mod Wheel", "Vibrato|Tone|Phaser", WheelVibrato },
        { "velocity", "Velocity", nullptr, 0.2f },
        { "volume", "Volume", nullptr, 0.7f },
        { "bendrange", "Bend", "+/-1|+/-2|+/-3|+/-5|+/-7|+/-12|+/-24", 1 },
    };
    return info[( p >= 0 && p < NumParams ) ? p : 0];
}

using Values = std::array<float, NumParams>;
inline Values defaultValues()
{
    Values v{};
    for( int i = 0; i < NumParams; ++i ) v[(size_t)i] = paramInfo( i ).def;
    return v;
}

inline double attackSec( float n ) { return 0.005 * std::pow( 800.0, n ); }   // 5 ms .. 4 s
inline double releaseSec( float n ) { return 0.03 * std::pow( 200.0, n ); }   // 30 ms .. 6 s
inline double toneHz( float n ) { return 400.0 * std::pow( 40.0, n ); }       // 400 Hz .. 16 kHz
inline double lfoHz( float n ) { return 0.05 * std::pow( 600.0, n ); }
inline double phaserHz( float n ) { return 0.05 * std::pow( 80.0, n ); }      // 0.05 .. 4 Hz

inline std::string valueText( int p, float v )
{
    const auto& info = paramInfo( p );
    if( info.choices ) return info.choice( (int)std::lround( v ) );
    char buf[32];
    auto time = [&]( double s ) {
        if( s < 1.0 ) std::snprintf( buf, sizeof buf, "%d ms", (int)std::lround( s * 1000.0 ) );
        else std::snprintf( buf, sizeof buf, "%.1f s", s );
    };
    switch( p )
    {
        case Attack: time( attackSec( v ) ); break;
        case Release: time( releaseSec( v ) ); break;
        case Tone:
        {
            const double hz = toneHz( v );
            if( hz < 1000 ) std::snprintf( buf, sizeof buf, "%d Hz", (int)std::lround( hz ) );
            else std::snprintf( buf, sizeof buf, "%.1f kHz", hz / 1000 );
            break;
        }
        case LfoRate: std::snprintf( buf, sizeof buf, "%.2f Hz", lfoHz( v ) ); break;
        case PhaserSpeed: std::snprintf( buf, sizeof buf, "%.2f Hz", phaserHz( v ) ); break;
        default: std::snprintf( buf, sizeof buf, "%d", (int)std::lround( v * 100.0f ) ); break;
    }
    return buf;
}

struct Preset
{
    std::string name;
    std::string category;
    Values      values;
};

inline const std::vector<Preset>& factoryPresets()
{
    static const std::vector<Preset> list = [] {
        std::vector<Preset> v;
        auto add = [&]( const char* name, const char* cat, std::initializer_list<std::pair<Param, float>> changes ) {
            Preset p{ name, cat, defaultValues() };
            for( const auto& c : changes ) p.values[(size_t)c.first] = c.second;
            v.push_back( std::move( p ) );
        };
        add( "Soul Strings", "Strings", {} );
        add( "Phased Strings", "Strings", { { Phaser, 0.65f }, { PhaserSpeed, 0.25f } } );
        add( "Bright Violins", "Strings", { { Low, 0.0f }, { Body, 0.6f }, { Bright, 0.85f }, { Tone, 0.72f }, { Attack, 0.3f } } );
        add( "Cello Section", "Strings", { { Low, 0.8f }, { Body, 0.7f }, { Bright, 0.0f }, { Tone, 0.4f } } );
        add( "Full Orchestra", "Strings", { { Low, 0.6f }, { Body, 0.8f }, { Bright, 0.7f }, { Ensemble, 0.85f }, { Release, 0.55f } } );
        add( "Silk Pad", "Pads", { { Attack, 0.6f }, { Release, 0.65f }, { Tone, 0.45f }, { Bright, 0.25f }, { Ensemble, 0.9f } } );
        add( "Slow Swell", "Pads", { { Attack, 0.8f }, { Release, 0.75f }, { Tone, 0.5f }, { Phaser, 0.35f }, { PhaserSpeed, 0.15f } } );
        add( "Dusty Strings", "Pads", { { Tone, 0.35f }, { Ensemble, 1.0f }, { Bright, 0.2f }, { Low, 0.35f } } );
        add( "Short Stabs", "Pads", { { Attack, 0.05f }, { Release, 0.2f }, { Tone, 0.65f }, { Velocity, 0.6f } } );
        return v;
    }();
    return list;
}

class Engine
{
public:
    static constexpr int kVoices = 16;

    void prepare( double sampleRate )
    {
        sr = sampleRate > 1000.0 ? sampleRate : 48000.0;
        dlen = (int)( sr * 0.03 ) + 4;
        dline.assign( (size_t)dlen, 0.f );
        reset();
    }

    void reset()
    {
        for( auto& v : voices ) v = Voice{};
        std::fill( dline.begin(), dline.end(), 0.f );
        dw = 0;
        t1 = t2 = 0;
        for( auto& a : ap ) a = 0;
        phFb = 0;
        sustain = false;
    }

    void  setParam( int p, float v ) { if( p >= 0 && p < NumParams ) values[(size_t)p] = v; }
    float getParam( int p ) const { return values[(size_t)p]; }
    void  setValues( const Values& v ) { values = v; }

    void noteOn( int note, int velocity )
    {
        if( velocity <= 0 ) { noteOff( note ); return; }
        Voice* slot = nullptr;
        for( auto& v : voices ) if( v.active && v.note == note ) { slot = &v; break; } // same key: re-swell
        if( !slot ) for( auto& v : voices ) if( !v.active ) { slot = &v; break; }
        if( !slot )
        {   // all busy: take the quietest released one, else the quietest
            slot = &voices[0];
            for( auto& v : voices ) if( ( !v.gate && slot->gate ) || ( v.gate == slot->gate && v.env < slot->env ) ) slot = &v;
        }
        if( !slot->active ) { slot->env = 0; for( int k = 0; k < 3; ++k ) slot->ph[k] = rand01(); }
        slot->active = true;
        slot->note = note;
        slot->gate = true;
        slot->held = true;
        slot->vel = 1.0 - values[Velocity] + values[Velocity] * velocity / 127.0;
    }

    void noteOff( int note )
    {
        for( auto& v : voices )
            if( v.active && v.note == note )
            {
                v.held = false;
                if( !sustain ) v.gate = false;
            }
    }
    void setSustain( bool down )
    {
        sustain = down;
        if( !down ) for( auto& v : voices ) if( !v.held ) v.gate = false;
    }
    void allNotesOff()
    {
        sustain = false;
        for( auto& v : voices ) { v.held = false; v.gate = false; }
    }

    void setPitchBend( int value14 ) { bend = std::clamp( ( value14 - 8192 ) / 8192.0, -1.0, 1.0 ); }
    void setModWheel( int v ) { wheel = std::clamp( v / 127.0, 0.0, 1.0 ); }
    void setAftertouch( int v ) { touch = std::clamp( v / 127.0, 0.0, 1.0 ); }
    void setTempo( double, double, bool ) {}

    void render( float* L, float* R, int n )
    {
        prepareBlock();
        for( int i = 0; i < n; ++i )
        {
            vibPhase += vibInc;
            if( vibPhase >= 1.0 ) vibPhase -= 1.0;
            const double vib = std::exp2( vibDepth * std::sin( 2.0 * M_PI * vibPhase ) / 12.0 );

            double x = 0;
            for( auto& v : voices )
                if( v.active ) x += tickVoice( v, vib );

            // tone: 2-pole low-pass
            {
                const double k = 1.0;
                const double a1 = 1.0 / ( 1.0 + toneG * ( toneG + k ) );
                const double v3 = x - t2, v1 = a1 * t1 + toneG * a1 * v3, v2 = t2 + toneG * v1;
                t1 = 2 * v1 - t1;
                t2 = 2 * v2 - t2;
                x  = v2;
            }

            // ensemble: three wobbling delays, 120 degrees apart, slow + fast wobble
            dline[(size_t)dw] = (float)x;
            slowPh += slowInc; if( slowPh >= 1.0 ) slowPh -= 1.0;
            fastPh += fastInc; if( fastPh >= 1.0 ) fastPh -= 1.0;
            double tap[3];
            for( int k = 0; k < 3; ++k )
            {
                const double off = k / 3.0;
                const double m = 0.5 + 0.5 * std::sin( 2.0 * M_PI * ( slowPh + off ) ) * 0.85
                               + 0.15 * std::sin( 2.0 * M_PI * ( fastPh + off ) );
                const double d = ( 0.0045 + 0.004 * ens * m ) * sr;
                tap[k] = readDelay( d );
            }
            dw = ( dw + 1 ) % dlen;
            const double wet = ens;
            double l = x * ( 1.0 - 0.6 * wet ) + wet * ( tap[0] * 0.7 + tap[1] * 0.45 );
            double r = x * ( 1.0 - 0.6 * wet ) + wet * ( tap[2] * 0.7 + tap[1] * 0.45 );

            // phaser: four all-pass stages swept slowly, a little feedback, mixed in
            if( phMix > 0.001 )
            {
                phPhase += phInc;
                if( phPhase >= 1.0 ) phPhase -= 1.0;
                const double sweep = 0.5 + 0.5 * std::sin( 2.0 * M_PI * phPhase );
                const double fc = 300.0 * std::pow( 10.0, sweep * 1.0 );
                const double t = std::tan( M_PI * std::min( fc, sr * 0.45 ) / sr ), a = ( t - 1.0 ) / ( t + 1.0 );
                for( int c = 0; c < 2; ++c )
                {
                    double y = ( c == 0 ? l : r ) + phFb * 0.45;
                    for( int s = 0; s < 4; ++s )
                    {
                        double& z = ap[c * 4 + s];
                        const double out = a * y + z;
                        z = y - a * out;
                        y = out;
                    }
                    if( c == 0 ) phFb = y;
                    ( c == 0 ? l : r ) += ( y - ( c == 0 ? l : r ) ) * 0.5 * phMix;
                }
            }

            l *= outGain;
            r *= outGain;
            l = l > 0.95 ? 0.95 + 0.05 * std::tanh( ( l - 0.95 ) * 20 ) : ( l < -0.95 ? -0.95 - 0.05 * std::tanh( ( -l - 0.95 ) * 20 ) : l );
            r = r > 0.95 ? 0.95 + 0.05 * std::tanh( ( r - 0.95 ) * 20 ) : ( r < -0.95 ? -0.95 - 0.05 * std::tanh( ( -r - 0.95 ) * 20 ) : r );
            L[i] = (float)l;
            if( R ) R[i] = (float)r;
        }
    }

private:
    struct Voice
    {
        bool   active = false, gate = false, held = false;
        int    note = 60;
        double ph[3]{};
        double env = 0, vel = 1;
    };

    double rand01()
    {
        rng = rng * 1664525u + 1013904223u;
        return ( rng >> 8 ) / 16777216.0;
    }

    static double blep( double t, double dt )
    {
        if( t < dt ) { t /= dt; return t + t - t * t - 1.0; }
        if( t > 1.0 - dt ) { t = ( t - 1.0 ) / dt; return t * t + t + t + 1.0; }
        return 0.0;
    }

    double tickVoice( Voice& v, double vib )
    {
        // swell in (attack) and fade out (release), smooth like the originals
        if( v.gate ) v.env += ( 1.0 - v.env ) * atkCoef;
        else
        {
            v.env *= relCoef;
            if( v.env < 1e-5 ) { v.active = false; return 0.0; }
        }
        const double f = 440.0 * std::exp2( ( v.note - 69.0 + bendSemis ) / 12.0 ) * vib;
        static const double mult[3] = { 0.5, 1.0, 2.0 };
        double y = 0;
        for( int k = 0; k < 3; ++k )
        {
            if( mixLvl[k] < 0.001 ) continue;
            const double dt = std::min( 0.45, f * mult[k] / sr );
            v.ph[k] += dt;
            if( v.ph[k] >= 1.0 ) v.ph[k] -= 1.0;
            const double saw = 2.0 * v.ph[k] - 1.0 - blep( v.ph[k], dt );
            y += saw * mixLvl[k];
        }
        // keys at the top of the keyboard sound a little softer, like the real thing
        const double keyScale = 1.0 - 0.2 * std::clamp( ( v.note - 72 ) / 24.0, 0.0, 1.0 );
        return y * v.env * v.vel * keyScale;
    }

    double readDelay( double d ) const
    {
        double pos = dw - d;
        while( pos < 0 ) pos += dlen;
        const int    i0 = (int)pos;
        const double f  = pos - i0;
        const double a = dline[(size_t)i0], b = dline[(size_t)( ( i0 + 1 ) % dlen )];
        return a + ( b - a ) * f;
    }

    void prepareBlock()
    {
        mixLvl[0] = values[Low] * 0.9;
        mixLvl[1] = values[Body];
        mixLvl[2] = values[Bright] * 0.7;
        atkCoef = 1.0 - std::exp( -1.0 / ( attackSec( values[Attack] ) * 0.4 * sr ) );
        relCoef = std::exp( std::log( 0.001 ) / ( releaseSec( values[Release] ) * sr ) );
        const int wm = (int)std::lround( values[WheelMode] );
        const double mod = std::clamp( wheel + touch, 0.0, 1.0 );
        double tn = values[Tone];
        if( wm == WheelTone ) tn = std::clamp( tn + ( mod - 0.0 ) * 0.4, 0.0, 1.0 );
        toneG = std::tan( M_PI * std::min( toneHz( (float)tn ), sr * 0.45 ) / sr );
        ens = values[Ensemble];
        phMix = std::clamp( (double)values[Phaser] + ( wm == WheelPhaser ? mod : 0.0 ), 0.0, 1.0 );
        phInc = phaserHz( values[PhaserSpeed] ) / sr;
        vibDepth = wm == WheelVibrato ? mod * 0.35 : 0.0;
        vibInc = lfoHz( values[LfoRate] ) / sr;
        slowInc = 0.63 / sr;
        fastInc = 6.1 / sr;
        bendSemis = bend * kBendRanges[std::clamp( (int)std::lround( values[BendRange] ), 0, kNumBendRanges - 1 )];
        const double sum = mixLvl[0] + mixLvl[1] + mixLvl[2];
        outGain = std::pow( values[Volume], 1.6 ) * 0.26 / std::max( 0.5, sum * 0.7 );
    }

    Values values = defaultValues();
    double sr = 48000.0;
    std::array<Voice, kVoices> voices{};
    bool   sustain = false;
    double bend = 0, wheel = 0, touch = 0, bendSemis = 0;
    double mixLvl[3]{}, atkCoef = 0.01, relCoef = 0.999, toneG = 0.5, outGain = 0.2;
    double ens = 0.7, phMix = 0, phInc = 0, phPhase = 0, phFb = 0, ap[8]{};
    double vibPhase = 0, vibInc = 0, vibDepth = 0, slowPh = 0, fastPh = 0.3, slowInc = 0, fastInc = 0;
    double t1 = 0, t2 = 0;
    std::vector<float> dline;
    int    dlen = 1, dw = 0;
    uint32_t rng = 99u;
};

} // namespace openbeat::strings
