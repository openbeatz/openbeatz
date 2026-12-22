// OpenBeatz Duo: every setting on the panel, with its name, range and how it reads on screen.
// A compact two-oscillator analog-style synth: two oscillators with a wave knob that sweeps
// smoothly through the shapes, a sub, a wavefolder, a 4-pole ladder filter with modes, and a
// mod wheel with its own speed knob. Mono, or Duo (two notes at once, one per oscillator).
// Plain C++17, no JUCE. The order here is the plugin's parameter order: append only.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <array>
#include <cmath>
#include <cstdio>
#include <string>

namespace openbeat::duo
{

inline constexpr const char* kVersion = "1.0";

enum Param
{
    // Oscillators
    Osc1Wave = 0, Osc1Oct,
    Osc2Wave, Osc2Oct, Osc2Tune, Sync,
    Mix, SubLevel, NoiseLevel, Fold, Drive,
    // Filter
    Cutoff, Resonance, FilterMode, EnvAmount, KeyTrack,
    FAttack, FDecay, FSustain, FRelease,
    // Amp
    AAttack, ADecay, ASustain, ARelease,
    // Playing
    Glide, GlideMode, Voices, Trigger,
    // Modulation (the mod wheel)
    LfoRate, LfoShape, LfoSync, ModDepth, WheelMode,
    // Character and output
    Velocity, Drift, Volume, BendRange,
    NumParams
};

enum FilterModes { Low24 = 0, Low12, Band, High };
enum GlideModes { GlideOff = 0, GlideAlways, GlideLegato };
enum VoiceModes { VoiceMono = 0, VoiceDuo };
enum Triggers { TrigLegato = 0, TrigRetrigger };
enum LfoShapes { LfoTriangle = 0, LfoSine, LfoSquare, LfoSaw, LfoSampleHold };
enum WheelModes { WheelVibrato = 0, WheelFilter, WheelWave, WheelFold, WheelTremolo };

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
    static const char* octs = "32'|16'|8'|4'|2'";
    static const ParamInfo info[NumParams] = {
        { "osc1wave", "Wave 1", nullptr, 0.5f },   // 0 sine, .25 triangle, .5 saw, .75 square, 1 thin pulse
        { "osc1oct", "Range 1", octs, 1 },
        { "osc2wave", "Wave 2", nullptr, 0.5f },
        { "osc2oct", "Range 2", octs, 1 },
        { "osc2tune", "Tune 2", nullptr, 0.535f },
        { "sync", "Sync", "Off|On", 0 },
        { "mix", "Mix", nullptr, 0.5f },           // 0 = Osc 1 only, 1 = Osc 2 only
        { "sub", "Sub", nullptr, 0.0f },
        { "noise", "Noise", nullptr, 0.0f },
        { "fold", "Fold", nullptr, 0.0f },
        { "drive", "Drive", nullptr, 0.3f },
        { "cutoff", "Cutoff", nullptr, 0.42f },
        { "resonance", "Resonance", nullptr, 0.2f },
        { "filtermode", "Filter", "Low 24|Low 12|Band|High", Low24 },
        { "envamount", "Contour", nullptr, 0.4f },
        { "keytrack", "Key Track", "Off|1/3|2/3|Full", 2 },
        { "fattack", "Attack", nullptr, 0.0f },
        { "fdecay", "Decay", nullptr, 0.45f },
        { "fsustain", "Sustain", nullptr, 0.3f },
        { "frelease", "Release", nullptr, 0.3f },
        { "aattack", "Attack", nullptr, 0.0f },
        { "adecay", "Decay", nullptr, 0.5f },
        { "asustain", "Sustain", nullptr, 1.0f },
        { "arelease", "Release", nullptr, 0.25f },
        { "glide", "Glide", nullptr, 0.0f },
        { "glidemode", "Glide Mode", "Off|Always|Legato", GlideLegato },
        { "voices", "Voices", "Mono|Duo", VoiceMono },
        { "trigger", "Trigger", "Legato|Retrigger", TrigRetrigger },
        { "lforate", "Mod Speed", nullptr, 0.72f },  // ~5 Hz: a natural vibrato
        { "lfoshape", "Mod Shape", "Triangle|Sine|Square|Saw|S&H", LfoTriangle },
        { "lfosync", "Mod Sync", "Free|1 bar|1/2|1/4|1/8|1/8T|1/16", 0 },
        { "moddepth", "Mod Depth", nullptr, 0.5f },
        { "wheel", "Mod Wheel", "Vibrato|Filter|Wave|Fold|Tremolo", WheelVibrato },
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
inline double tuneSemis( float n ) // -12..+12 semitones, fine near the middle
{
    const double x = 2.0 * n - 1.0;
    return 12.0 * x * std::fabs( x );
}
inline double cutoffHz( float n ) { return 20.0 * std::exp2( n * 10.0 ); } // 20 Hz .. 20 kHz
inline double attackSec( float n ) { return 0.0005 * std::pow( 20000.0, n ); } // 0.5 ms .. 10 s
inline double decaySec( float n ) { return 0.003 * std::pow( 5000.0, n ); }    // 3 ms .. 15 s
inline double glideSec( float n ) { return n < 0.005f ? 0.0 : 2.5 * std::pow( n, 2.2 ); }
inline double lfoHz( float n ) { return 0.05 * std::pow( 600.0, n ); } // 0.05 .. 30 Hz

// The wave knob's named spots.
inline const char* waveName( float n )
{
    static const char* names[] = { "Sine", "Triangle", "Saw", "Square", "Thin" };
    return names[std::lround( std::fmin( 1.f, std::fmax( 0.f, n ) ) * 4.f )];
}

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
        case Osc1Wave:
        case Osc2Wave:
        {
            const float spot = std::round( v * 4.f ) / 4.f;
            if( std::fabs( v - spot ) < 0.02f ) std::snprintf( buf, sizeof buf, "%s", waveName( v ) );
            else
            {
                static const char* names[] = { "Sine", "Tri", "Saw", "Square", "Thin" };
                const int lo = (int)std::floor( v * 4.f );
                std::snprintf( buf, sizeof buf, "%s>%s", names[lo], names[std::min( 4, lo + 1 )] );
            }
            break;
        }
        case Osc2Tune:
        {
            const double st = tuneSemis( v );
            if( std::fabs( st ) < 1.0 ) std::snprintf( buf, sizeof buf, "%+d ct", (int)std::lround( st * 100.0 ) );
            else std::snprintf( buf, sizeof buf, "%+.1f st", st );
            break;
        }
        case Mix:
            std::snprintf( buf, sizeof buf, "%d:%d", (int)std::lround( ( 1.f - v ) * 100.f ), (int)std::lround( v * 100.f ) );
            break;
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

} // namespace openbeat::duo
