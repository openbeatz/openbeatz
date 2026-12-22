// OpenBeatz Mono: every setting on the panel, with its name, range and how it reads on screen.
// Plain C++17, no JUCE. The order here is the plugin's parameter order.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <array>
#include <cmath>
#include <cstdio>
#include <string>

namespace openbeat::mono
{

enum Param
{
    // Oscillators
    Osc1Wave = 0, Osc1Oct, Osc1Level,
    Osc2Wave, Osc2Oct, Osc2Tune, Osc2Level,
    Osc3Wave, Osc3Oct, Osc3Tune, Osc3Level,
    NoiseLevel,
    Drive,
    // Filter
    Cutoff, Resonance, EnvAmount, KeyTrack,
    FAttack, FDecay, FSustain, FRelease,
    // Amp
    AAttack, ADecay, ASustain, ARelease,
    // Playing
    Glide, GlideMode, Priority, Trigger,
    // Modulation
    LfoRate, LfoShape, LfoSync, ModDepth, WheelMode,
    // Character and output
    Punch, Velocity, Drift, Volume, BendRange,
    NumParams
};

enum Wave { Sine = 0, Triangle, Shark, Saw, Square, WidePulse, NarrowPulse, NumWaves };
enum GlideModes { GlideOff = 0, GlideAlways, GlideLegato };
enum Priorities { LastNote = 0, LowNote, HighNote };
enum Triggers { TrigLegato = 0, TrigRetrigger };
enum LfoShapes { LfoTriangle = 0, LfoSquare, LfoSawDown, LfoSampleHold };
enum WheelModes { WheelVibrato = 0, WheelWobble, WheelGrowl, WheelOpen };

inline constexpr int kBendRanges[] = { 1, 2, 3, 5, 7, 12, 24 };
inline constexpr int kNumBendRanges = 7;
// LFO sync: Free, then lengths in beats.
inline constexpr double kSyncBeats[] = { 0.0, 4.0, 2.0, 1.0, 0.5, 1.0 / 3.0, 0.25 };

struct ParamInfo
{
    const char* key;      // saved id, never change
    const char* label;    // name on screen
    const char* choices;  // "A|B|C" for a switch, nullptr for a knob
    float       def;      // knob: 0..1, switch: index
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
    static const char* waves = "Sine|Triangle|Shark|Saw|Square|Wide|Narrow";
    static const char* octs  = "32'|16'|8'|4'|2'";
    static const ParamInfo info[NumParams] = {
        { "osc1wave", "Wave", waves, Saw },
        { "osc1oct", "Range", octs, 1 },
        { "osc1level", "Osc 1", nullptr, 1.0f },
        { "osc2wave", "Wave", waves, Saw },
        { "osc2oct", "Range", octs, 1 },
        { "osc2tune", "Tune", nullptr, 0.53f },
        { "osc2level", "Osc 2", nullptr, 0.75f },
        { "osc3wave", "Wave", waves, Square },
        { "osc3oct", "Range", octs, 0 },
        { "osc3tune", "Tune", nullptr, 0.5f },
        { "osc3level", "Osc 3", nullptr, 0.0f },
        { "noise", "Noise", nullptr, 0.0f },
        { "drive", "Drive", nullptr, 0.3f },
        { "cutoff", "Cutoff", nullptr, 0.38f },
        { "resonance", "Emphasis", nullptr, 0.2f },
        { "envamount", "Contour", nullptr, 0.45f },
        { "keytrack", "Key Track", "Off|1/3|2/3|Full", 2 },
        { "fattack", "Attack", nullptr, 0.0f },
        { "fdecay", "Decay", nullptr, 0.45f },
        { "fsustain", "Sustain", nullptr, 0.25f },
        { "frelease", "Release", nullptr, 0.3f },
        { "aattack", "Attack", nullptr, 0.0f },
        { "adecay", "Decay", nullptr, 0.5f },
        { "asustain", "Sustain", nullptr, 1.0f },
        { "arelease", "Release", nullptr, 0.25f },
        { "glide", "Glide", nullptr, 0.0f },
        { "glidemode", "Glide Mode", "Off|Always|Legato", GlideLegato },
        { "priority", "Note Priority", "Last|Low|High", LastNote },
        { "trigger", "Trigger", "Legato|Retrigger", TrigRetrigger },
        { "lforate", "LFO Rate", nullptr, 0.72f }, // about 5 Hz: a sung vibrato
        { "lfoshape", "LFO Shape", "Triangle|Square|Saw|S&H", LfoTriangle },
        { "lfosync", "LFO Sync", "Free|1 bar|1/2|1/4|1/8|1/8T|1/16", 0 },
        { "moddepth", "Mod Depth", nullptr, 0.5f },
        { "wheel", "Mod Wheel", "Vibrato|Wobble|Growl|Open", WheelVibrato },
        { "punch", "Punch", nullptr, 0.0f },
        { "velocity", "Velocity", nullptr, 0.4f },
        { "drift", "Drift", nullptr, 0.25f },
        { "volume", "Volume", nullptr, 0.7f },
        { "bendrange", "Bend", "+/-1|+/-2|+/-3|+/-5|+/-7|+/-12|+/-24", 1 },
    };
    return info[( p >= 0 && p < NumParams ) ? p : 0];
}

inline bool isSwitch( int p ) { return paramInfo( p ).choices != nullptr; }

using Values = std::array<float, NumParams>;
inline Values defaultValues()
{
    Values v{};
    for( int i = 0; i < NumParams; ++i ) v[(size_t)i] = paramInfo( i ).def;
    return v;
}

// ---- knob curves: 0..1 on the knob -> real units ----
inline double tuneSemis( float n ) // -7..+7 semitones, fine near the middle
{
    const double x = 2.0 * n - 1.0;
    return 7.0 * x * std::fabs( x );
}
inline double cutoffHz( float n ) { return 20.0 * std::exp2( n * 10.0 ); } // 20 Hz .. 20 kHz
inline double attackSec( float n ) { return 0.0005 * std::pow( 20000.0, n ); } // 0.5 ms .. 10 s
inline double decaySec( float n ) { return 0.003 * std::pow( 5000.0, n ); }    // 3 ms .. 15 s
inline double glideSec( float n ) { return n < 0.005f ? 0.0 : 2.5 * std::pow( n, 2.2 ); }
inline double lfoHz( float n ) { return 0.05 * std::pow( 600.0, n ); } // 0.05 .. 30 Hz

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
        case Osc2Tune:
        case Osc3Tune:
        {
            const double st = tuneSemis( v );
            if( std::fabs( st ) < 1.0 ) std::snprintf( buf, sizeof buf, "%+d ct", (int)std::lround( st * 100.0 ) );
            else std::snprintf( buf, sizeof buf, "%+.1f st", st );
            break;
        }
        case Cutoff:
        {
            const double hz = cutoffHz( v );
            if( hz < 1000.0 ) std::snprintf( buf, sizeof buf, "%d Hz", (int)std::lround( hz ) );
            else std::snprintf( buf, sizeof buf, "%.1f kHz", hz / 1000.0 );
            break;
        }
        case FAttack: case AAttack: time( attackSec( v ) ); break;
        case FDecay: case FRelease: case ADecay: case ARelease: time( decaySec( v ) ); break;
        case Glide:
            if( v < 0.005f ) std::snprintf( buf, sizeof buf, "off" );
            else time( glideSec( v ) );
            break;
        case LfoRate: std::snprintf( buf, sizeof buf, "%.2f Hz", lfoHz( v ) ); break;
        default: std::snprintf( buf, sizeof buf, "%d", (int)std::lround( v * 100.0f ) ); break;
    }
    return buf;
}

} // namespace openbeat::mono
