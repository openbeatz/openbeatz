// OpenBeatz Tonewheel: every setting on the panel, with its name, range and how it reads on screen.
// Plain C++17, no JUCE. The order here is the plugin's parameter order: never reorder, only append.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <array>
#include <cmath>
#include <cstdio>
#include <string>

namespace openbeat::organ
{

enum Param
{
    // Upper manual drawbars (0..8), in panel order: 16' 5 1/3' 8' 4' 2 2/3' 2' 1 3/5' 1 1/3' 1'
    U16 = 0, U513, U8, U4, U223, U2, U135, U113, U1,
    // Lower manual drawbars
    L16, L513, L8, L4, L223, L2, L135, L113, L1,
    // Bass pedal drawbars
    P16, P8,
    // Vibrato / chorus scanner
    VibMode, VibUpper, VibLower,
    // Percussion (upper manual)
    PercOn, PercVolume, PercDecay, PercHarmonic,
    // Rotary speaker
    Rotary, Speed,
    // Main knobs
    Click, Drive, Swell, Volume,
    // Voicing page
    Leakage, Age, ClickTone, PedalSustain,
    HornSlow, HornFast, DrumSlow, DrumFast, Ramp,
    HornDrum, MicSpread, Room, Tone,
    // Playing (not part of a sound)
    Split, SplitPoint, WheelMode, PedalMode, BendRange,
    // Added in 1.1 (sound settings)
    AmpModel,
    // Added in 2.0
    MicDistance,
    NumParams
};

inline constexpr int kNumDrawbars = 9;
inline constexpr int kFirstUpper = U16, kFirstLower = L16;

enum VibModes { V1 = 0, C1, V2, C2, V3, C3 };
enum Speeds { SpeedSlow = 0, SpeedFast, SpeedBrake };
enum Splits { SplitOff = 0, SplitLower, SplitPedal, SplitBoth };
enum WheelModes { WheelRotary = 0, WheelSwell, WheelDrive };
enum PedalModes { PedalToggle = 0, PedalHold, PedalOff };
enum AmpModels { Cab122 = 0, Cab145 };

inline constexpr int kSplitNotes[] = { 48, 53, 55, 60 }; // C3 F3 G3 C4: first key of the upper part
inline constexpr int kBendRanges[] = { 0, 1, 2, 3, 5, 12 };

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

inline const char* drawbarFeet( int k )
{
    static const char* f[kNumDrawbars] = { "16'", "5 1/3'", "8'", "4'", "2 2/3'", "2'", "1 3/5'", "1 1/3'", "1'" };
    return f[( k >= 0 && k < kNumDrawbars ) ? k : 0];
}

inline const ParamInfo& paramInfo( int p )
{
    static const char* bar = "0|1|2|3|4|5|6|7|8";
    static const ParamInfo info[NumParams] = {
        { "u16", "16'", bar, 8 }, { "u513", "5 1/3'", bar, 8 }, { "u8", "8'", bar, 8 },
        { "u4", "4'", bar, 0 }, { "u223", "2 2/3'", bar, 0 }, { "u2", "2'", bar, 0 },
        { "u135", "1 3/5'", bar, 0 }, { "u113", "1 1/3'", bar, 0 }, { "u1", "1'", bar, 0 },
        { "l16", "16'", bar, 0 }, { "l513", "5 1/3'", bar, 0 }, { "l8", "8'", bar, 8 },
        { "l4", "4'", bar, 8 }, { "l223", "2 2/3'", bar, 4 }, { "l2", "2'", bar, 0 },
        { "l135", "1 3/5'", bar, 0 }, { "l113", "1 1/3'", bar, 0 }, { "l1", "1'", bar, 0 },
        { "p16", "16'", bar, 6 }, { "p8", "8'", bar, 3 },
        { "vibmode", "Vibrato", "V1|C1|V2|C2|V3|C3", C3 },
        { "vibupper", "Vib Upper", "Off|On", 1 },
        { "viblower", "Vib Lower", "Off|On", 0 },
        { "perc", "Perc", "Off|On", 0 },
        { "percvol", "Perc Vol", "Normal|Soft", 0 },
        { "percdecay", "Decay", "Fast|Slow", 0 },
        { "percharm", "Harmonic", "2nd|3rd", 1 },
        { "rotary", "Rotary", "Off|On", 1 },
        { "speed", "Speed", "Slow|Fast|Stop", SpeedSlow },
        { "click", "Click", nullptr, 0.5f },
        { "drive", "Drive", nullptr, 0.25f },
        { "swell", "Swell", nullptr, 1.0f },
        { "volume", "Volume", nullptr, 0.7f },
        { "leakage", "Leakage", nullptr, 0.35f },
        { "age", "Age", nullptr, 0.3f },
        { "clicktone", "Click Tone", nullptr, 0.5f },
        { "pedalsus", "Pedal Sustain", nullptr, 0.0f },
        { "hornslow", "Horn Slow", nullptr, 0.5f },
        { "hornfast", "Horn Fast", nullptr, 0.5f },
        { "drumslow", "Drum Slow", nullptr, 0.5f },
        { "drumfast", "Drum Fast", nullptr, 0.5f },
        { "ramp", "Ramp", nullptr, 0.5f },
        { "horndrum", "Horn/Drum", nullptr, 0.5f },
        { "micspread", "Mic Spread", nullptr, 1.0f }, // 2.1: mics on opposite sides, the classic stereo pair
        { "room", "Room", nullptr, 0.2f },
        { "tone", "Tone", nullptr, 0.5f },
        { "split", "Split", "Off|Lower|Pedal|Both", SplitOff },
        { "splitpoint", "Split At", "C3|F3|G3|C4", 0 },
        { "wheel", "Mod Wheel", "Rotary|Swell|Drive", WheelRotary },
        { "pedalmode", "Pedal", "Rotary Toggle|Rotary Hold|Off", PedalToggle },
        { "bendrange", "Bend", "Off|+/-1|+/-2|+/-3|+/-5|+/-12", 2 },
        { "amp", "Cabinet", "122|145", Cab122 },
        { "micdist", "Mic Distance", nullptr, 0.5f },
    };
    return info[( p >= 0 && p < NumParams ) ? p : 0];
}

inline bool isSwitch( int p ) { return paramInfo( p ).choices != nullptr; }
inline bool isDrawbar( int p ) { return p >= U16 && p <= P8; }
// Settings that belong to the player, not to a sound: a sound change leaves them alone.
inline bool isPlayerSetting( int p ) { return p >= Split && p <= BendRange; }

using Values = std::array<float, NumParams>;
inline Values defaultValues()
{
    Values v{};
    for( int i = 0; i < NumParams; ++i ) v[(size_t)i] = paramInfo( i ).def;
    return v;
}

// ---- knob curves: 0..1 on the knob -> real units ----
// Rotor speeds in turns per second. The middle of each knob is the classic cabinet.
inline double hornSlowHz( float n ) { return 0.83 * std::exp2( ( n - 0.5 ) * 1.4 ); } // ~50 rpm
inline double hornFastHz( float n ) { return 6.7 * std::exp2( ( n - 0.5 ) * 0.8 ); }  // ~400 rpm
inline double drumSlowHz( float n ) { return 0.70 * std::exp2( ( n - 0.5 ) * 1.4 ); } // ~42 rpm
inline double drumFastHz( float n ) { return 5.7 * std::exp2( ( n - 0.5 ) * 0.8 ); }  // ~342 rpm
inline double rampScale( float n ) { return std::exp2( ( n - 0.5 ) * 2.6 ); }        // x0.4 .. x2.5 the classic times
inline double micDistanceM( float n ) { return 0.9 * std::exp2( ( n - 0.5 ) * 2.4 ); } // 0.4 .. 2 m, 0.9 m in the middle
inline double pedalSustainSec( float n ) { return n < 0.01f ? 0.0 : 0.05 + 2.5 * n * n; }

inline std::string valueText( int p, float v )
{
    const auto& info = paramInfo( p );
    if( info.choices ) return info.choice( (int)std::lround( v ) );
    char buf[32];
    switch( p )
    {
        case HornSlow: case HornFast: case DrumSlow: case DrumFast:
        {
            const double hz = p == HornSlow ? hornSlowHz( v ) : p == HornFast ? hornFastHz( v ) : p == DrumSlow ? drumSlowHz( v ) : drumFastHz( v );
            std::snprintf( buf, sizeof buf, "%d rpm", (int)std::lround( hz * 60.0 ) );
            break;
        }
        case Ramp: std::snprintf( buf, sizeof buf, "x%.1f", rampScale( v ) ); break;
        case PedalSustain:
        {
            const double s = pedalSustainSec( v );
            if( s <= 0.0 ) std::snprintf( buf, sizeof buf, "off" );
            else if( s < 1.0 ) std::snprintf( buf, sizeof buf, "%d ms", (int)std::lround( s * 1000.0 ) );
            else std::snprintf( buf, sizeof buf, "%.1f s", s );
            break;
        }
        case HornDrum:
        {
            const int h = (int)std::lround( v * 100.0f );
            if( h == 50 ) std::snprintf( buf, sizeof buf, "even" );
            else if( h > 50 ) std::snprintf( buf, sizeof buf, "horn +%d", h - 50 );
            else std::snprintf( buf, sizeof buf, "drum +%d", 50 - h );
            break;
        }
        case MicDistance: std::snprintf( buf, sizeof buf, "%d cm", (int)std::lround( micDistanceM( v ) * 100.0 ) ); break;
        case MicSpread: std::snprintf( buf, sizeof buf, "%d deg", (int)std::lround( 30.0 + v * 150.0 ) ); break;
        default: std::snprintf( buf, sizeof buf, "%d", (int)std::lround( v * 100.0f ) ); break;
    }
    return buf;
}

} // namespace openbeat::organ
