// OpenBeatz Drums: a drum machine made from scratch, no samples. Every sound is built from
// oscillators and noise, so the kick can be tuned to the song's key, snares can be snappier,
// hats shorter, and a whole kit can go clean, warm or crunchy (a 12-bit old-sampler grit).
//
// Pads (MIDI notes, pads 1-16 on a small keyboard send 36-51):
//   36 Kick   37 Rim     38 Snare   39 Clap    40 Snare 2 (tight)  41 Low Tom
//   42 Closed Hat  43 Low Tom  44 Pedal Hat  45 Mid Tom  46 Open Hat  47 Mid Tom
//   48 High Tom  49 Cymbal  50 High Tom  51 Cowbell   + 54 Shaker, 56 Cowbell, 75 Clave
// A closed or pedal hat chokes the open hat, like a real hi-hat.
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

namespace openbeat::drums
{

inline constexpr const char* kVersion = "1.0";

enum Param
{
    KickTune = 0, KickDecay, KickPunch, KickClick,
    SnareTune, SnareSnap, SnareDecay,
    ClapDecay,
    HatTone, HatDecay, OpenDecay,
    TomTune, TomDecay,
    PercTune,
    Character, Drive, Width,
    WheelMode, Velocity, Volume, BendRange,
    NumParams
};

enum Characters { CharClean = 0, CharWarm, CharCrunch };
enum WheelModes { WheelDecay = 0, WheelCrunch, WheelPitch };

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
    // Kick Tune is a note: G0 .. G2 (the kick's body), default A1 (55 Hz)
    static const ParamInfo info[NumParams] = {
        { "kicktune", "Kick Note", nullptr, 0.5833f },
        { "kickdecay", "Kick Decay", nullptr, 0.4f },
        { "kickpunch", "Punch", nullptr, 0.5f },
        { "kickclick", "Click", nullptr, 0.3f },
        { "snaretune", "Snare Tune", nullptr, 0.5f },
        { "snaresnap", "Snappy", nullptr, 0.55f },
        { "snaredecay", "Snare Decay", nullptr, 0.4f },
        { "clapdecay", "Clap Decay", nullptr, 0.4f },
        { "hattone", "Hat Tone", nullptr, 0.55f },
        { "hatdecay", "Hat Decay", nullptr, 0.35f },
        { "opendecay", "Open Decay", nullptr, 0.45f },
        { "tomtune", "Tom Tune", nullptr, 0.5f },
        { "tomdecay", "Tom Decay", nullptr, 0.45f },
        { "perctune", "Perc Tune", nullptr, 0.5f },
        { "character", "Character", "Clean|Warm|Crunch", CharWarm },
        { "drive", "Drive", nullptr, 0.2f },
        { "width", "Width", nullptr, 0.4f },
        { "wheel", "Mod Wheel", "Decay|Crunch|Pitch", WheelDecay },
        { "velocity", "Velocity", nullptr, 0.7f },
        { "volume", "Volume", nullptr, 0.7f },
        { "bendrange", "Bend", "+/-1|+/-2|+/-3|+/-5|+/-7|+/-12|+/-24", 5 },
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

inline double kickSemis( float n ) { return std::round( n * 24.0 ) - 14.0; } // relative to A1
inline double tuneSemis( float n ) { return ( n - 0.5 ) * 24.0; }             // +/- 12

inline std::string valueText( int p, float v )
{
    const auto& info = paramInfo( p );
    if( info.choices ) return info.choice( (int)std::lround( v ) );
    char buf[32];
    if( p == KickTune )
    {
        static const char* names[] = { "A", "A#", "B", "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#" };
        const int s = (int)kickSemis( v ), idx = ( ( s % 12 ) + 12 ) % 12;
        const int oct = 1 + (int)std::floor( ( s + 9 ) / 12.0 ); // A1 = 0
        std::snprintf( buf, sizeof buf, "%s%d", names[idx], oct );
    }
    else if( p == SnareTune || p == TomTune || p == PercTune )
        std::snprintf( buf, sizeof buf, "%+.0f st", tuneSemis( v ) );
    else std::snprintf( buf, sizeof buf, "%d", (int)std::lround( v * 100.0f ) );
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
        auto add = [&]( const char* name, std::initializer_list<std::pair<Param, float>> changes ) {
            Preset p{ name, "Kits", defaultValues() };
            for( const auto& c : changes ) p.values[(size_t)c.first] = c.second;
            v.push_back( std::move( p ) );
        };
        add( "Classic Machine", {} );
        add( "Boom Bap", { { Character, CharCrunch }, { KickDecay, 0.32f }, { KickPunch, 0.65f }, { SnareSnap, 0.65f }, { Drive, 0.35f }, { HatDecay, 0.28f } } );
        add( "Trap", { { KickDecay, 0.85f }, { KickPunch, 0.4f }, { KickClick, 0.2f }, { HatDecay, 0.18f }, { HatTone, 0.7f }, { ClapDecay, 0.5f }, { Character, CharClean } } );
        add( "Punchy", { { KickTune, 0.625f }, { KickDecay, 0.35f }, { KickPunch, 0.8f }, { KickClick, 0.6f }, { SnareTune, 0.6f }, { SnareSnap, 0.75f }, { Drive, 0.4f } } );
        add( "Lofi Dust", { { Character, CharCrunch }, { HatTone, 0.35f }, { SnareSnap, 0.4f }, { KickClick, 0.1f }, { Drive, 0.25f }, { Width, 0.2f } } );
        add( "Neo Soul", { { KickDecay, 0.3f }, { KickPunch, 0.35f }, { KickClick, 0.15f }, { SnareTune, 0.42f }, { SnareSnap, 0.4f }, { SnareDecay, 0.5f }, { HatTone, 0.45f }, { HatDecay, 0.3f } } );
        add( "Tight Funk", { { KickDecay, 0.25f }, { KickPunch, 0.7f }, { SnareSnap, 0.7f }, { SnareDecay, 0.3f }, { HatDecay, 0.22f }, { OpenDecay, 0.3f }, { TomDecay, 0.3f } } );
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
        reset();
    }

    void reset()
    {
        for( auto& v : voices ) v = Voice{};
        crushHold[0] = crushHold[1] = 0;
        crushPhase = 0;
        dcX[0] = dcX[1] = dcY[0] = dcY[1] = 0;
    }

    void  setParam( int p, float v ) { if( p >= 0 && p < NumParams ) values[(size_t)p] = v; }
    float getParam( int p ) const { return values[(size_t)p]; }
    void  setValues( const Values& v ) { values = v; }

    // the sound each note plays (-1 = none)
    enum Kind { Kick = 0, Rim, Snare, Clap, Snare2, TomLow, HatClosed, HatPedal, TomMid, HatOpen, TomHigh, Cymbal, Cowbell, Shaker, Clave, NumKinds };
    static int kindForNote( int note, double& tomPitch )
    {
        tomPitch = 0;
        switch( note )
        {
            case 35: case 36: return Kick;
            case 37: return Rim;
            case 38: return Snare;
            case 39: return Clap;
            case 40: return Snare2;
            case 41: tomPitch = -2; return TomLow;
            case 43: return TomLow;
            case 42: return HatClosed;
            case 44: return HatPedal;
            case 45: tomPitch = -2; return TomMid;
            case 47: return TomMid;
            case 46: return HatOpen;
            case 48: tomPitch = -2; return TomHigh;
            case 50: return TomHigh;
            case 49: case 51 + 1: case 57: return Cymbal;
            case 51: case 56: return Cowbell;
            case 54: case 70: return Shaker;
            case 75: case 76: return Clave;
            default: return -1;
        }
    }

    void noteOn( int note, int velocity )
    {
        if( velocity <= 0 ) return; // one-shots: note-off does nothing
        double tp;
        const int kind = kindForNote( note, tp );
        if( kind < 0 ) return;
        // the same sound again, or a hi-hat choking the open hat: fade those out fast
        for( auto& v : voices )
            if( v.active && ( v.kind == kind || ( ( kind == HatClosed || kind == HatPedal ) && v.kind == HatOpen ) ) )
                v.fading = true;
        Voice* slot = nullptr;
        for( auto& v : voices ) if( !v.active ) { slot = &v; break; }
        if( !slot )
        {   // steal the oldest
            slot = &voices[0];
            for( auto& v : voices ) if( v.age > slot->age ) slot = &v;
        }
        start( *slot, kind, velocity / 127.0, tp );
    }
    void noteOff( int ) {}
    void setSustain( bool ) {}
    void allNotesOff()
    {
        for( auto& v : voices ) if( v.active ) v.fading = true;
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
            double l = 0, r = 0;
            for( auto& v : voices )
                if( v.active )
                {
                    const double y = tick( v );
                    l += y * v.gl;
                    r += y * v.gr;
                }
            double o[2] = { l, r };
            for( int c = 0; c < 2; ++c )
            {
                double y = o[c];
                // character
                if( drive > 0.001 || character != CharClean )
                {
                    const double g = 1.0 + drive * 6.0 + ( character == CharWarm ? 0.6 : 0.0 );
                    y = std::tanh( g * y ) / std::tanh( g ) * ( 1.0 + 0.3 * drive );
                }
                o[c] = y;
            }
            if( crunch > 0.001 )
            {   // old sampler: lower sample rate (held samples) and 12-bit steps
                crushPhase += crushRatio;
                if( crushPhase >= 1.0 )
                {
                    crushPhase -= 1.0;
                    for( int c = 0; c < 2; ++c ) crushHold[c] = std::round( o[c] * 2048.0 ) / 2048.0;
                }
                for( int c = 0; c < 2; ++c ) o[c] += ( crushHold[c] - o[c] ) * crunch;
            }
            for( int c = 0; c < 2; ++c )
            {
                const double hp = o[c] - dcX[c] + 0.9995 * dcY[c];
                dcX[c] = o[c];
                dcY[c] = hp;
                double y = hp * outGain;
                y = y > 0.97 ? 0.97 + 0.03 * std::tanh( ( y - 0.97 ) * 30 ) : ( y < -0.97 ? -0.97 - 0.03 * std::tanh( ( -y - 0.97 ) * 30 ) : y );
                o[c] = y;
            }
            L[i] = (float)o[0];
            if( R ) R[i] = (float)o[1];
        }
    }

private:
    struct Voice
    {
        bool   active = false, fading = false;
        int    kind = 0;
        long   age = 0;
        double vel = 1, gl = 1, gr = 1, fade = 1;
        double ph[6]{}, inc[6]{};     // oscillators
        double env = 1, envCoef = 0.999, env2 = 1, env2Coef = 0.99, penv = 1, penvCoef = 0.99;
        double base = 55, punch = 0;   // kick/tom pitch
        double f1 = 0, f2 = 0, f3 = 0, f4 = 0; // filter states
        double bpG = 0, bpK = 1, hpG = 0;      // filter coefficients
        double click = 0, clickCoef = 0;
        double noiseAmt = 0, toneAmt = 0;
        int    burst = 0;
    };

    double noise()
    {
        rng = rng * 1664525u + 1013904223u;
        return ( (double)( rng >> 8 ) / 8388608.0 ) - 1.0;
    }
    double coefFor( double sec ) const { return std::exp( std::log( 0.001 ) / ( std::max( 0.002, sec ) * sr ) ); }
    double gFor( double hz ) const { return std::tan( M_PI * std::min( hz, sr * 0.45 ) / sr ); }

    // state-variable filter step; returns band-pass, sets low-pass and high-pass
    static double svf( double x, double g, double k, double& s1, double& s2, double* lp = nullptr, double* hp = nullptr )
    {
        const double a1 = 1.0 / ( 1.0 + g * ( g + k ) );
        const double v3 = x - s2, v1 = a1 * s1 + g * a1 * v3, v2 = s2 + g * v1;
        s1 = 2 * v1 - s1;
        s2 = 2 * v2 - s2;
        if( lp ) *lp = v2;
        if( hp ) *hp = x - k * v1 - v2;
        return v1;
    }

    void start( Voice& v, int kind, double vel, double tomOffset )
    {
        v = Voice{};
        v.active = true;
        v.kind = kind;
        v.vel = 1.0 - values[Velocity] + values[Velocity] * vel;
        const double decayMul = std::pow( 3.0, ( wheelMode == WheelDecay ? mod : 0.0 ) * 1.0 );
        bendSemis = bend * kBendRanges[std::clamp( (int)std::lround( values[BendRange] ), 0, kNumBendRanges - 1 )];
        const double pitchMul = std::exp2( ( bendSemis + ( wheelMode == WheelPitch ? mod * 12.0 : 0.0 ) ) / 12.0 );
        // place in the stereo field: hats right, toms spread low-left to high-right
        double pan = 0.5;
        switch( kind )
        {
            case HatClosed: case HatPedal: case HatOpen: pan = 0.65; break;
            case TomLow: pan = 0.3; break;
            case TomMid: pan = 0.5; break;
            case TomHigh: pan = 0.7; break;
            case Cymbal: pan = 0.35; break;
            case Shaker: pan = 0.72; break;
            case Cowbell: case Clave: pan = 0.4; break;
            default: break;
        }
        pan = 0.5 + ( pan - 0.5 ) * values[Width] * 2.0;
        v.gl = std::cos( pan * M_PI * 0.5 ) * 1.41;
        v.gr = std::sin( pan * M_PI * 0.5 ) * 1.41;

        const double tSn = std::exp2( tuneSemis( values[SnareTune] ) / 12.0 ) * pitchMul;
        const double tTom = std::exp2( tuneSemis( values[TomTune] ) / 12.0 ) * pitchMul;
        const double tPerc = std::exp2( tuneSemis( values[PercTune] ) / 12.0 ) * pitchMul;
        const double hatTone = values[HatTone];
        static const double metal[6] = { 205.3, 304.4, 369.6, 522.7, 540.0, 800.0 };

        switch( kind )
        {
            case Kick:
            {
                v.base = 55.0 * std::exp2( kickSemis( values[KickTune] ) / 12.0 ) * pitchMul;
                v.punch = 1.0 + values[KickPunch] * 5.0;
                v.penvCoef = coefFor( 0.03 + 0.05 * ( 1.0 - values[KickPunch] ) );
                v.envCoef = coefFor( ( 0.15 + 2.2 * std::pow( values[KickDecay], 1.6 ) ) * decayMul );
                v.click = values[KickClick] * 0.8;
                v.clickCoef = coefFor( 0.006 );
                v.hpG = gFor( 2500.0 );
                break;
            }
            case Snare: case Snare2:
            {
                const bool tight = kind == Snare2;
                v.inc[0] = 185.0 * tSn * ( tight ? 1.25 : 1.0 ) / sr;
                v.inc[1] = 330.0 * tSn * ( tight ? 1.25 : 1.0 ) / sr;
                v.envCoef = coefFor( ( tight ? 0.08 : 0.12 ) * ( 0.6 + values[SnareDecay] ) * decayMul );      // the drum
                v.env2Coef = coefFor( ( tight ? 0.12 : 0.18 ) * ( 0.5 + 1.5 * values[SnareDecay] ) * decayMul ); // the wires
                v.noiseAmt = 0.25 + values[SnareSnap] * 0.75;
                v.toneAmt = 1.1 - values[SnareSnap] * 0.5;
                v.bpG = gFor( 4500.0 * tSn );
                v.bpK = 1.2;
                v.hpG = gFor( 900.0 );
                v.penvCoef = coefFor( 0.012 );
                break;
            }
            case Clap:
            {
                v.envCoef = coefFor( ( 0.12 + 0.5 * values[ClapDecay] ) * decayMul );
                v.bpG = gFor( 1150.0 * tPerc );
                v.bpK = 0.9;
                v.burst = 0;
                break;
            }
            case HatClosed: case HatPedal: case HatOpen: case Cymbal:
            {
                const double tune = ( kind == Cymbal ? 0.75 : 1.0 ) * ( 0.85 + 0.3 * hatTone ) * pitchMul;
                for( int k = 0; k < 6; ++k ) { v.inc[k] = metal[k] * tune / sr; v.ph[k] = k * 0.17; }
                double dec;
                if( kind == HatClosed ) dec = 0.03 + 0.18 * values[HatDecay];
                else if( kind == HatPedal ) dec = 0.025 + 0.08 * values[HatDecay];
                else if( kind == HatOpen ) dec = 0.15 + 0.9 * values[OpenDecay];
                else dec = 0.8 + 2.5 * values[OpenDecay];
                v.envCoef = coefFor( dec * decayMul );
                v.bpG = gFor( ( kind == Cymbal ? 5500.0 : 7000.0 + 4000.0 * hatTone ) );
                v.bpK = 1.4;
                v.hpG = gFor( kind == Cymbal ? 3500.0 : 5500.0 + 2500.0 * hatTone );
                v.noiseAmt = 0.35;
                break;
            }
            case TomLow: case TomMid: case TomHigh:
            {
                const double base = kind == TomLow ? 90.0 : ( kind == TomMid ? 130.0 : 185.0 );
                v.base = base * std::exp2( tomOffset / 12.0 ) * tTom;
                v.punch = 1.6;
                v.penvCoef = coefFor( 0.12 );
                v.envCoef = coefFor( ( 0.25 + 0.9 * values[TomDecay] ) * ( 200.0 / ( base + 80.0 ) ) * decayMul );
                v.click = 0.25;
                v.clickCoef = coefFor( 0.005 );
                v.hpG = gFor( 1500.0 );
                break;
            }
            case Rim:
                v.inc[0] = 1700.0 * tPerc / sr;
                v.inc[1] = 480.0 * tPerc / sr;
                v.envCoef = coefFor( 0.035 * decayMul );
                v.click = 0.6;
                v.clickCoef = coefFor( 0.002 );
                v.hpG = gFor( 3000.0 );
                break;
            case Cowbell:
                v.inc[0] = 540.0 * tPerc / sr;
                v.inc[1] = 800.0 * tPerc / sr;
                v.envCoef = coefFor( 0.35 * decayMul );
                v.env2Coef = coefFor( 0.05 );
                v.bpG = gFor( 2600.0 * tPerc );
                v.bpK = 1.0;
                break;
            case Shaker:
                v.envCoef = coefFor( 0.09 * decayMul );
                v.env = 0.0; // swells in
                v.hpG = gFor( 6000.0 * tPerc );
                break;
            case Clave:
                v.inc[0] = 2500.0 * tPerc / sr;
                v.envCoef = coefFor( 0.05 * decayMul );
                break;
            default: break;
        }
    }

    double tick( Voice& v )
    {
        double y = 0;
        const double vel = v.vel;
        ++v.age;
        switch( v.kind )
        {
            case Kick: case TomLow: case TomMid: case TomHigh:
            {
                v.penv *= v.penvCoef;
                const double f = v.base * ( 1.0 + ( v.punch - 1.0 ) * v.penv );
                v.ph[0] += f / sr;
                if( v.ph[0] >= 1.0 ) v.ph[0] -= 1.0;
                v.env *= v.envCoef;
                const double atk = std::min( 1.0, v.age / ( 0.0007 * sr ) );
                y = std::sin( 2.0 * M_PI * v.ph[0] ) * v.env * atk;
                if( v.kind == Kick ) y = std::tanh( y * 1.4 ) / std::tanh( 1.4 ); // round, a touch of weight
                if( v.click > 1e-4 )
                {
                    double hp;
                    svf( noise(), v.hpG, 1.4, v.f1, v.f2, nullptr, &hp );
                    y += hp * v.click * ( v.kind == Kick ? 0.7 : 0.3 );
                    v.click *= v.clickCoef;
                }
                y *= v.kind == Kick ? 0.95 : 0.45;
                break;
            }
            case Snare: case Snare2:
            {
                v.env *= v.envCoef;
                v.env2 *= v.env2Coef;
                v.penv *= v.penvCoef;
                for( int k = 0; k < 2; ++k )
                {
                    v.ph[k] += v.inc[k] * ( 1.0 + 0.25 * v.penv );
                    if( v.ph[k] >= 1.0 ) v.ph[k] -= 1.0;
                }
                const double tone = ( std::sin( 2 * M_PI * v.ph[0] ) + 0.55 * std::sin( 2 * M_PI * v.ph[1] ) ) * v.env * v.toneAmt;
                double hp;
                const double bp = svf( noise(), v.bpG, v.bpK, v.f1, v.f2 );
                svf( bp + 0.3 * noise(), v.hpG, 1.4, v.f3, v.f4, nullptr, &hp );
                const double atk = std::min( 1.0, v.age / ( 0.0005 * sr ) );
                y = ( tone * 0.5 + hp * v.env2 * v.noiseAmt * 0.9 ) * atk;
                break;
            }
            case Clap:
            {
                // three quick bursts, then the tail
                const double t = v.age / sr;
                double e;
                if( t < 0.033 )
                {
                    const double local = std::fmod( t, 0.011 );
                    e = std::exp( -local * 300.0 );
                }
                else
                {
                    v.env *= v.envCoef;
                    e = v.env;
                }
                y = svf( noise(), v.bpG, v.bpK, v.f1, v.f2 ) * e * 1.4;
                if( t >= 0.033 && v.env < 1e-4 ) v.env = 0;
                break;
            }
            case HatClosed: case HatPedal: case HatOpen: case Cymbal:
            {
                double sq = 0;
                for( int k = 0; k < 6; ++k )
                {
                    v.ph[k] += v.inc[k];
                    if( v.ph[k] >= 1.0 ) v.ph[k] -= 1.0;
                    sq += v.ph[k] < 0.5 ? 1.0 : -1.0;
                }
                sq = sq / 6.0 + v.noiseAmt * noise();
                double hp;
                const double bp = svf( sq, v.bpG, v.bpK, v.f1, v.f2 );
                svf( bp, v.hpG, 1.2, v.f3, v.f4, nullptr, &hp );
                v.env *= v.envCoef;
                const double atk = std::min( 1.0, v.age / ( 0.0004 * sr ) );
                y = hp * v.env * atk * ( v.kind == Cymbal ? 0.7 : 0.9 );
                break;
            }
            case Rim:
            {
                v.env *= v.envCoef;
                for( int k = 0; k < 2; ++k ) { v.ph[k] += v.inc[k]; if( v.ph[k] >= 1.0 ) v.ph[k] -= 1.0; }
                double hp;
                svf( noise(), v.hpG, 1.4, v.f1, v.f2, nullptr, &hp );
                y = ( std::sin( 2 * M_PI * v.ph[0] ) * 0.6 + std::sin( 2 * M_PI * v.ph[1] ) * 0.5 ) * v.env + hp * v.click;
                v.click *= v.clickCoef;
                y *= 0.6;
                break;
            }
            case Cowbell:
            {
                v.env *= v.envCoef;
                v.env2 *= v.env2Coef;
                double sq = 0;
                for( int k = 0; k < 2; ++k ) { v.ph[k] += v.inc[k]; if( v.ph[k] >= 1.0 ) v.ph[k] -= 1.0; sq += v.ph[k] < 0.5 ? 1.0 : -1.0; }
                y = svf( sq * 0.5, v.bpG, v.bpK, v.f1, v.f2 ) * ( 0.35 * v.env + 0.65 * v.env2 ) * 0.9;
                break;
            }
            case Shaker:
            {
                const double t = v.age / sr;
                if( t < 0.012 ) v.env = t / 0.012;
                else v.env *= v.envCoef;
                double hp;
                svf( noise(), v.hpG, 1.2, v.f1, v.f2, nullptr, &hp );
                y = hp * v.env * 0.45;
                break;
            }
            case Clave:
            {
                v.env *= v.envCoef;
                v.ph[0] += v.inc[0];
                if( v.ph[0] >= 1.0 ) v.ph[0] -= 1.0;
                y = std::sin( 2 * M_PI * v.ph[0] ) * v.env * 0.5;
                break;
            }
            default: break;
        }
        if( v.fading )
        {
            v.fade -= fadeStep;
            if( v.fade <= 0 ) { v.active = false; return 0; }
        }
        y *= vel * v.fade;
        if( v.age > (long)( 0.02 * sr ) && v.env < 1e-5 && v.kind != Shaker ) v.active = false;
        if( v.kind == Shaker && v.age > (long)( 0.05 * sr ) && v.env < 1e-5 ) v.active = false;
        return y;
    }

    void prepareBlock()
    {
        character = (int)std::lround( values[Character] );
        wheelMode = (int)std::lround( values[WheelMode] );
        mod = std::clamp( wheel + touch, 0.0, 1.0 );
        drive = values[Drive];
        crunch = character == CharCrunch ? 1.0 : 0.0;
        if( wheelMode == WheelCrunch ) crunch = std::max( crunch, mod );
        crushRatio = 26040.0 / sr; // an old sampler's rate
        outGain = std::pow( values[Volume], 1.6 ) * 1.05 / ( 1.0 + 0.4 * drive );
        bendSemis = bend * kBendRanges[std::clamp( (int)std::lround( values[BendRange] ), 0, kNumBendRanges - 1 )];
        fadeStep = 1.0 / ( 0.003 * sr );
    }

    Values values = defaultValues();
    double sr = 48000.0;
    std::array<Voice, kVoices> voices{};
    int    character = 0, wheelMode = 0;
    double bend = 0, wheel = 0, touch = 0, mod = 0, bendSemis = 0;
    double drive = 0, crunch = 0, crushRatio = 0.5, crushPhase = 0, crushHold[2]{};
    double outGain = 1, fadeStep = 0.01;
    double dcX[2]{}, dcY[2]{};
    uint32_t rng = 1234567u;
};

} // namespace openbeat::drums
