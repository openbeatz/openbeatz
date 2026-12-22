// OpenBeatz Reel: every setting on the panel, with its name, range and how it reads on screen.
// A tape-replay keyboard in the spirit of the 1960s machines: every key plays its own strip of
// tape with a real-sounding instrument note on it (strings, flutes, choir ...), about eight
// seconds long, with the tape's wow, flutter, hiss and warmth. The sounds on the "tapes" are our
// own, made by the engine (no samples from anyone else).
// Plain C++17, no JUCE. The order here is the plugin's parameter order: append only.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <array>
#include <cmath>
#include <cstdio>
#include <string>

namespace openbeat::reel
{

inline constexpr const char* kVersion = "1.0";

enum Param
{
    TapeA = 0, TapeB, Blend,
    Tone, Wow, Flutter, Age,
    Length, Attack, Release,
    Velocity, Room, Mechanics, Speed, Volume,
    WheelMode, BendRange,
    NumParams
};

// The tape sets (what is recorded on the strips). Tape B also has "None".
enum Tapes { TStrings = 0, TCello, TFlute, TClarinet, TBrass, TChoirAh, TChoirOo, TVibes, NumTapes };
enum WheelModes { WheelVibrato = 0, WheelWow, WheelTone, WheelBlend };

inline constexpr int kBendRanges[] = { 1, 2, 3, 5, 7, 12 };
inline constexpr int kNumBendRanges = 6;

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

#define OBZ_REEL_TAPES "Strings|Cello|Flute|Clarinet|Brass|Choir Ah|Choir Oo|Vibes"

inline const ParamInfo& paramInfo( int p )
{
    static const ParamInfo info[NumParams] = {
        { "tapea", "Tape A", OBZ_REEL_TAPES, TStrings },
        { "tapeb", "Tape B", OBZ_REEL_TAPES "|None", NumTapes },
        { "blend", "Blend", nullptr, 0.0f },      // 0 = Tape A only, 1 = Tape B only
        { "tone", "Tone", nullptr, 0.5f },        // dark .. bright
        { "wow", "Wow", nullptr, 0.3f },          // slow pitch wobble of the tape
        { "flutter", "Flutter", nullptr, 0.3f },  // fast shimmer of the tape
        { "age", "Age", nullptr, 0.3f },          // hiss, worn highs, little dropouts
        { "length", "Length", nullptr, 0.97f },    // how long the tape lasts: 1 .. 8 s (default), all the way up = endless
        { "attack", "Attack", nullptr, 0.0f },    // 0 = as recorded, up = slower fade in
        { "release", "Release", nullptr, 0.25f }, // how fast the pad lets go of the tape
        { "velocity", "Velocity", nullptr, 0.2f },// the old machines had none: a little by default
        { "room", "Room", nullptr, 0.25f },
        { "mechanics", "Mechanics", nullptr, 0.25f }, // the clunk of the keys and the tape
        { "speed", "Speed", nullptr, 0.5f },      // tape speed: pitch and length together, +/- 2 semitones
        { "volume", "Volume", nullptr, 0.7f },
        { "wheel", "Mod Wheel", "Vibrato|Wow|Tone|Blend", WheelVibrato },
        { "bendrange", "Bend", "+/-1|+/-2|+/-3|+/-5|+/-7|+/-12", 1 },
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
inline bool   endless( float n ) { return n > 0.985f; }
inline double lengthSec( float n ) { return 1.0 + 7.0 * std::fmin( 1.f, n / 0.97f ); } // 1 .. 8 s (0.97 = the classic 8 s)
inline double attackSec( float n ) { return n < 0.005f ? 0.0 : 0.01 * std::pow( 300.0, n ); } // 0 / 10 ms .. 3 s
inline double releaseSec( float n ) { return 0.02 * std::pow( 150.0, n ); }                    // 20 ms .. 3 s
inline double speedSemis( float n ) { return ( n - 0.5 ) * 4.0; }                              // -2 .. +2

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
        case Blend:
            std::snprintf( buf, sizeof buf, "%d:%d", (int)std::lround( ( 1.f - v ) * 100.f ), (int)std::lround( v * 100.f ) );
            break;
        case Length:
            if( endless( v ) ) std::snprintf( buf, sizeof buf, "Endless" );
            else time( lengthSec( v ) );
            break;
        case Attack:
            if( v < 0.005f ) std::snprintf( buf, sizeof buf, "as played" );
            else time( attackSec( v ) );
            break;
        case Release: time( releaseSec( v ) ); break;
        case Speed:
        {
            const double st = speedSemis( v );
            if( std::fabs( st ) < 0.005 ) std::snprintf( buf, sizeof buf, "normal" );
            else std::snprintf( buf, sizeof buf, "%+d ct", (int)std::lround( st * 100.0 ) );
            break;
        }
        default: std::snprintf( buf, sizeof buf, "%d", (int)std::lround( v * 100.0f ) ); break;
    }
    return buf;
}

} // namespace openbeat::reel
