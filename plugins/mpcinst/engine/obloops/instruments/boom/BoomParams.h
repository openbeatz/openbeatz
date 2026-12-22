// OpenBeatz Boom: every setting on the panel, with its name, range and how it reads on screen.
// A long, deep sub-bass voice in the style of the classic hip hop drum-machine bass: a sine with a
// pitch "punch" at the start, a click on top, a long tail, slides between overlapping notes, and
// grit (drive + tone) to make it speak on small speakers. Always one note at a time.
// Plain C++17, no JUCE. The order here is the plugin's parameter order: append only.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>

namespace openbeat::boom
{

inline constexpr const char* kVersion = "1.0";

enum Param
{
    // The hit
    Tune = 0, Punch, PunchTime, Click,
    // Length
    Decay, Release, Length,
    // Grit
    Drive, Shape, Tone,
    // Slide
    Glide, GlideMode,
    // Mod wheel
    LfoRate, ModDepth, WheelMode,
    // Output
    Velocity, Volume, BendRange,
    NumParams
};

enum Lengths { LengthGate = 0, LengthRing };
enum GlideModes { GlideOff = 0, GlideOverlap, GlideAlways };
enum Shapes { ShapeWarm = 0, ShapeHard, ShapeFuzz };
enum WheelModes { WheelVibrato = 0, WheelWobble, WheelGrit, WheelTremolo };

inline constexpr int kBendRanges[] = { 1, 2, 3, 5, 7, 12, 24 };
inline constexpr int kNumBendRanges = 7;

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
    static const ParamInfo info[NumParams] = {
        { "tune", "Tune", nullptr, 0.5f },          // -12..+12 semitones
        { "punch", "Punch", nullptr, 0.35f },       // how far above the note the hit starts (0..24 st)
        { "punchtime", "Punch Time", nullptr, 0.35f },
        { "click", "Click", nullptr, 0.25f },
        { "decay", "Decay", nullptr, 0.62f },       // how long the tail rings
        { "release", "Release", nullptr, 0.3f },    // fade after you let go (Gate)
        { "length", "Length", "Gate|Ring", LengthGate },
        { "drive", "Drive", nullptr, 0.25f },
        { "shape", "Grit", "Warm|Hard|Fuzz", ShapeWarm },
        { "tone", "Tone", nullptr, 0.7f },
        { "glide", "Slide", nullptr, 0.3f },
        { "glidemode", "Slide Mode", "Off|Overlap|Always", GlideOverlap },
        { "lforate", "Mod Speed", nullptr, 0.72f }, // ~5 Hz, same as the other OpenBeatz synths
        { "moddepth", "Mod Depth", nullptr, 0.5f },
        { "wheel", "Mod Wheel", "Vibrato|Wobble|Grit|Tremolo", WheelVibrato },
        { "velocity", "Velocity", nullptr, 0.35f },
        { "volume", "Volume", nullptr, 0.7f },
        { "bendrange", "Bend", "+/-1|+/-2|+/-3|+/-5|+/-7|+/-12|+/-24", 5 },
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
inline double tuneSemis( float n ) { return std::round( 24.0 * n - 12.0 ); } // whole semitones
inline double punchSemis( float n ) { return 24.0 * n * n; }
inline double punchSec( float n ) { return 0.004 * std::pow( 40.0, n ); }   // 4 ms .. 160 ms
inline double decaySec( float n ) { return 0.08 * std::pow( 125.0, n ); }   // 80 ms .. 10 s (to -60 dB)
inline double releaseSec( float n ) { return 0.005 * std::pow( 200.0, n ); } // 5 ms .. 1 s
inline double glideSec( float n ) { return 0.01 + 0.6 * n * n; }             // 10 ms .. 610 ms
inline double toneHz( float n ) { return 80.0 * std::pow( 250.0, n ); }      // 80 Hz .. 20 kHz
inline double lfoHz( float n ) { return 0.05 * std::pow( 600.0, n ); }       // 0.05 .. 30 Hz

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
        case Tune: std::snprintf( buf, sizeof buf, "%+d st", (int)tuneSemis( v ) ); break;
        case Punch: std::snprintf( buf, sizeof buf, "%.1f st", punchSemis( v ) ); break;
        case PunchTime: time( punchSec( v ) ); break;
        case Decay: time( decaySec( v ) ); break;
        case Release: time( releaseSec( v ) ); break;
        case Glide: time( glideSec( v ) ); break;
        case Tone:
        {
            const double hz = toneHz( v );
            if( v > 0.985f ) std::snprintf( buf, sizeof buf, "open" );
            else if( hz < 1000.0 ) std::snprintf( buf, sizeof buf, "%d Hz", (int)std::lround( hz ) );
            else std::snprintf( buf, sizeof buf, "%.1f kHz", hz / 1000.0 );
            break;
        }
        case LfoRate: std::snprintf( buf, sizeof buf, "%.2f Hz", lfoHz( v ) ); break;
        default: std::snprintf( buf, sizeof buf, "%d", (int)std::lround( v * 100.0f ) ); break;
    }
    return buf;
}

} // namespace openbeat::boom
