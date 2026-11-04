// OpenBeatz Poly: every setting on the panel, with its name, range and how it reads on screen.
// Plain C++17, no JUCE. The order here is the plugin's parameter order.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <array>
#include <cmath>
#include <cstdio>
#include <string>

namespace openbeat::poly
{

enum Param
{
    // LFO
    LfoRate = 0, LfoDelay, LfoShape, LfoSync,
    // Oscillator (one per voice, with sub and noise)
    Range, DcoLfo, Pwm, PwmMode, SawLevel, PulseLevel, SubLevel, NoiseLevel,
    // Filters
    Hpf, Cutoff, Resonance, EnvAmount, EnvPolarity, VcfLfo, KeyTrack,
    // Contour (one envelope for filter and loudness, like the classic 80s polys)
    Attack, Decay, Sustain, Release, VcaMode,
    // Effects
    ChorusMode, ChorusDepth,
    Wow, Saturate, Tone, Hiss, Crush,
    SpaceMix, SpaceSize,
    // Playing
    Voices, VoiceMode, Detune, Glide, Velocity, Analog, WheelMode, WheelDepth, BendRange, Volume,
    WheelRate, // added later: kept at the end so saved automation keeps its place
    NumParams
};

enum LfoShapes { LfoTriangle = 0, LfoSine, LfoSquare, LfoSampleHold };
enum PwmModes { PwmLfo = 0, PwmManual, PwmEnv };
enum Polarities { PolPositive = 0, PolNegative };
enum VcaModes { VcaEnv = 0, VcaGate };
enum ChorusModes { ChorusOff = 0, Chorus1, Chorus2, Chorus12 };
enum VoiceModes { ModePoly = 0, ModeUnison, ModeMono };
enum WheelModes { WheelVibrato = 0, WheelWah, WheelOpen, WheelTremolo };

inline constexpr int    kVoiceCounts[] = { 6, 8, 12, 16 };
inline constexpr int    kMaxVoices     = 16;
inline constexpr int    kBendRanges[]  = { 1, 2, 3, 5, 7, 12, 24 };
inline constexpr int    kNumBendRanges = 7;
// LFO sync: Free, then lengths in beats.
inline constexpr double kSyncBeats[] = { 0.0, 4.0, 2.0, 1.0, 0.5, 1.0 / 3.0, 0.25 };

struct ParamInfo
{
    const char* key;      // saved id, never change
    const char* label;    // name on screen
    const char* choices;  // "A|B|C" for a switch, nullptr for a fader
    float       def;      // fader: 0..1, switch: index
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
        { "lforate", "Rate", nullptr, 0.42f },
        { "lfodelay", "Delay", nullptr, 0.3f },
        { "lfoshape", "Shape", "Triangle|Sine|Square|S&H", LfoTriangle },
        { "lfosync", "Sync", "Free|1 bar|1/2|1/4|1/8|1/8T|1/16", 0 },
        { "range", "Range", "16'|8'|4'", 1 },
        { "dcolfo", "LFO", nullptr, 0.0f },
        { "pwm", "PWM", nullptr, 0.35f },
        { "pwmmode", "PWM Mode", "LFO|Manual|Env", PwmLfo },
        { "saw", "Saw", nullptr, 0.8f },
        { "pulse", "Pulse", nullptr, 0.0f },
        { "sub", "Sub", nullptr, 0.35f },
        { "noise", "Noise", nullptr, 0.0f },
        { "hpf", "HPF", "Boost|Flat|Thin|Thinner", 1 },
        { "cutoff", "Freq", nullptr, 0.55f },
        { "resonance", "Res", nullptr, 0.12f },
        { "envamount", "Env", nullptr, 0.3f },
        { "envpolarity", "Env +/-", "+|-", PolPositive },
        { "vcflfo", "LFO", nullptr, 0.0f },
        { "keytrack", "Key", nullptr, 0.5f },
        { "attack", "A", nullptr, 0.05f },
        { "decay", "D", nullptr, 0.5f },
        { "sustain", "S", nullptr, 0.6f },
        { "release", "R", nullptr, 0.42f },
        { "vcamode", "VCA", "Env|Gate", VcaEnv },
        { "chorus", "Chorus", "Off|I|II|I+II", Chorus1 },
        { "chorusdepth", "Depth", nullptr, 1.0f },
        { "wow", "Wow", nullptr, 0.0f },
        { "saturate", "Warmth", nullptr, 0.25f },
        { "tone", "Tone", nullptr, 0.9f },
        { "hiss", "Hiss", nullptr, 0.0f },
        { "crush", "Crush", nullptr, 0.0f },
        { "spacemix", "Mix", nullptr, 0.15f },
        { "spacesize", "Size", nullptr, 0.45f },
        { "voices", "Voices", "6|8|12|16", 1 },
        { "voicemode", "Mode", "Poly|Unison|Mono", ModePoly },
        { "detune", "Detune", nullptr, 0.3f },
        { "glide", "Glide", nullptr, 0.0f },
        { "velocity", "Velocity", nullptr, 0.45f },
        { "analog", "Analog", nullptr, 0.35f },
        { "wheel", "Mod Wheel", "Vibrato|Wah|Open|Tremolo", WheelVibrato },
        { "wheeldepth", "Wheel Amt", nullptr, 0.5f },
        { "bendrange", "Bend", "+/-1|+/-2|+/-3|+/-5|+/-7|+/-12|+/-24", 1 },
        { "volume", "Volume", nullptr, 0.7f },
        { "wheelrate", "Wheel Rate", nullptr, 0.0f },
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

// ---- fader curves: 0..1 on the fader -> real units ----
inline double cutoffHz( float n ) { return 20.0 * std::exp2( n * 10.0 ); }       // 20 Hz .. 20 kHz
inline double attackSec( float n ) { return 0.0015 * std::pow( 2000.0, n ); }    // 1.5 ms .. 3 s
inline double decaySec( float n ) { return 0.002 * std::pow( 6000.0, n ); }      // 2 ms .. 12 s
inline double lfoHz( float n ) { return 0.1 * std::pow( 300.0, n ); }            // 0.1 .. 30 Hz
inline double lfoDelaySec( float n ) { return 4.0 * n * n; }                     // 0 .. 4 s
inline double glideSec( float n ) { return n < 0.005f ? 0.0 : 2.0 * std::pow( n, 2.2 ); }
inline double detuneCents( float n ) { return 40.0 * std::pow( n, 1.5 ); }       // unison spread, 0 .. 40 ct
inline double spaceSec( float n ) { return 0.4 * std::pow( 20.0, n ); }          // reverb time 0.4 .. 8 s

// Mod wheel speed: at the bottom the wheel follows the main LFO; above that its own 0.3 .. 15 Hz.
inline bool   wheelFollowsLfo( float n ) { return n < 0.02f; }
inline double wheelHz( float n ) { return 0.3 * std::pow( 50.0, ( n - 0.02 ) / 0.98 ); }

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
        case Cutoff:
        {
            const double hz = cutoffHz( v );
            if( hz < 1000.0 ) std::snprintf( buf, sizeof buf, "%d Hz", (int)std::lround( hz ) );
            else std::snprintf( buf, sizeof buf, "%.1f kHz", hz / 1000.0 );
            break;
        }
        case Attack: time( attackSec( v ) ); break;
        case Decay: case Release: time( decaySec( v ) ); break;
        case LfoRate: std::snprintf( buf, sizeof buf, "%.2f Hz", lfoHz( v ) ); break;
        case LfoDelay:
            if( v < 0.01f ) std::snprintf( buf, sizeof buf, "off" );
            else time( lfoDelaySec( v ) );
            break;
        case Glide:
            if( v < 0.005f ) std::snprintf( buf, sizeof buf, "off" );
            else time( glideSec( v ) );
            break;
        case WheelRate:
            if( wheelFollowsLfo( v ) ) std::snprintf( buf, sizeof buf, "LFO" );
            else std::snprintf( buf, sizeof buf, "%.2f Hz", wheelHz( v ) );
            break;
        case Detune: std::snprintf( buf, sizeof buf, "%d ct", (int)std::lround( detuneCents( v ) ) ); break;
        case SpaceSize: time( spaceSec( v ) ); break;
        case Tone:
            if( v > 0.99f ) std::snprintf( buf, sizeof buf, "open" );
            else std::snprintf( buf, sizeof buf, "%.1f kHz", 1.2 * std::exp2( v * 4.1 ) );
            break;
        default: std::snprintf( buf, sizeof buf, "%d", (int)std::lround( v * 100.0f ) ); break;
    }
    return buf;
}

} // namespace openbeat::poly
