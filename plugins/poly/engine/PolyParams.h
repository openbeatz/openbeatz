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
    // LFO (one for the whole synth, like the classic 80s polys)
    LfoRate = 0, LfoDelay, LfoShape, LfoSync,
    // Oscillator (one stable digital-controlled oscillator per voice, plus sub and noise)
    Range, SawOn, PulseOn, PulseWidth, PwmSource, SubLevel, NoiseLevel, LfoPitch,
    // High-pass
    Hpf,
    // Filter
    Cutoff, Resonance, EnvAmount, EnvPolarity, LfoFilter, KeyTrack,
    // Amp
    VcaMode, Volume,
    // Envelope (shared by filter and amp)
    Attack, Decay, Sustain, Release,
    // Chorus and character
    Chorus, Age, Warmth, Wow,
    // Playing
    VoiceMode, Detune, Glide, Velocity, BendRange,
    // Wheel
    WheelMode, ModDepth,
    NumParams
};

enum LfoShapes { LfoTriangle = 0, LfoSine, LfoSquare, LfoSampleHold };
enum Ranges { Range16 = 0, Range8, Range4 };
enum PwmSources { PwmLfo = 0, PwmManual, PwmEnv };
enum Polarity { PolNormal = 0, PolInverted };
enum VcaModes { VcaEnv = 0, VcaGate };
enum ChorusModes { ChorusOff = 0, ChorusI, ChorusII, ChorusBoth };
enum VoiceModes { ModePoly = 0, ModeUnison, ModeMono };
enum WheelModes { WheelVibrato = 0, WheelWah, WheelTremolo, WheelOpen };

inline constexpr int kNumVoices = 10;
inline constexpr int kBendRanges[] = { 1, 2, 3, 5, 7, 12, 24 };
inline constexpr int kNumBendRanges = 7;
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
        { "lforate", "Rate", nullptr, 0.45f },
        { "lfodelay", "Delay", nullptr, 0.0f },
        { "lfoshape", "Shape", "Triangle|Sine|Square|S&H", LfoTriangle },
        { "lfosync", "Sync", "Free|1 bar|1/2|1/4|1/8|1/8T|1/16", 0 },
        { "range", "Range", "16'|8'|4'", Range8 },
        { "saw", "Saw", "Off|On", 1 },
        { "pulse", "Pulse", "Off|On", 0 },
        { "pw", "PW", nullptr, 0.4f },
        { "pwmsrc", "PWM", "LFO|Manual|Env", PwmLfo },
        { "sub", "Sub", nullptr, 0.35f },
        { "noise", "Noise", nullptr, 0.0f },
        { "lfopitch", "LFO", nullptr, 0.0f },
        { "hpf", "HPF", "0|1|2|3", 1 },
        { "cutoff", "Freq", nullptr, 0.55f },
        { "resonance", "Res", nullptr, 0.1f },
        { "envamount", "Env", nullptr, 0.3f },
        { "envpolarity", "Env Pol", "Normal|Inverted", PolNormal },
        { "lfofilter", "LFO", nullptr, 0.0f },
        { "keytrack", "Kybd", nullptr, 0.5f },
        { "vcamode", "Mode", "Env|Gate", VcaEnv },
        { "volume", "Level", nullptr, 0.7f },
        { "attack", "A", nullptr, 0.0f },
        { "decay", "D", nullptr, 0.5f },
        { "sustain", "S", nullptr, 0.7f },
        { "release", "R", nullptr, 0.4f },
        { "chorus", "Chorus", "Off|I|II|I+II", ChorusI },
        { "age", "Age", nullptr, 0.35f },
        { "warmth", "Warmth", nullptr, 0.3f },
        { "wow", "Wow", nullptr, 0.0f },
        { "voicemode", "Voices", "Poly|Unison|Mono", ModePoly },
        { "detune", "Detune", nullptr, 0.3f },
        { "glide", "Glide", nullptr, 0.0f },
        { "velocity", "Velocity", nullptr, 0.4f },
        { "bendrange", "Bend", "+/-1|+/-2|+/-3|+/-5|+/-7|+/-12|+/-24", 1 },
        { "wheel", "Wheel", "Vibrato|Wah|Tremolo|Open", WheelVibrato },
        { "moddepth", "Depth", nullptr, 0.5f },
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
inline double cutoffHz( float n ) { return 16.0 * std::exp2( n * 10.3 ); }       // 16 Hz .. ~20 kHz
inline double attackSec( float n ) { return 0.001 * std::pow( 3000.0, n ); }     // 1 ms .. 3 s
inline double decaySec( float n ) { return 0.002 * std::pow( 6000.0, n ); }      // 2 ms .. 12 s
inline double lfoHz( float n ) { return 0.1 * std::pow( 300.0, n ); }            // 0.1 .. 30 Hz
inline double lfoDelaySec( float n ) { return 3.0 * n * n; }                     // 0 .. 3 s fade-in
inline double glideSec( float n ) { return n < 0.005f ? 0.0 : 1.5 * std::pow( n, 2.2 ); }
inline double lfoPitchSemis( float n ) { return 4.0 * n * n * n; }               // up to +/- 4 semitones
inline double detuneCents( float n ) { return 40.0 * n * n; }                    // unison spread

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
        case LfoDelay:
            if( v < 0.005f ) std::snprintf( buf, sizeof buf, "off" );
            else time( lfoDelaySec( v ) );
            break;
        case Glide:
            if( v < 0.005f ) std::snprintf( buf, sizeof buf, "off" );
            else time( glideSec( v ) );
            break;
        case LfoRate: std::snprintf( buf, sizeof buf, "%.2f Hz", lfoHz( v ) ); break;
        case Detune: std::snprintf( buf, sizeof buf, "%d ct", (int)std::lround( detuneCents( v ) ) ); break;
        case PulseWidth: std::snprintf( buf, sizeof buf, "%d%%", (int)std::lround( 50.0 - 45.0 * v ) ); break;
        default: std::snprintf( buf, sizeof buf, "%d", (int)std::lround( v * 100.0f ) ); break;
    }
    return buf;
}

} // namespace openbeat::poly
