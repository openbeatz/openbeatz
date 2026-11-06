// OpenBeatz Penta: every setting on the panel, with its name, range and how it reads on screen.
// Plain C++17, no JUCE. The order here is the plugin's parameter order.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <array>
#include <cmath>
#include <cstdio>
#include <string>

namespace openbeat::penta
{

// Version shown on screen. Bump for every test build (1.0, 1.1, ...).
inline constexpr const char* kVersion = "1.0";

enum Param
{
    // Oscillator A (can be synced to B)
    AOct = 0, AShape, APw, ASync,
    // Oscillator B (can also run slow, as a modulator)
    BOct, BTune, BFine, BShape, BPw, BLow, BKey,
    // Mixer
    ALevel, BLevel, Noise,
    // Poly-Mod: filter envelope and oscillator B bend oscillator A and/or the filter, per voice
    PmEnv, PmOscB, PmDest,
    // Filter
    FilterType, Cutoff, Resonance, Drive, FEnvAmount, KeyTrack,
    // LFO
    LfoRate, LfoShape, LfoDelay, LfoSync, LfoPitch, LfoPw, LfoFilter,
    // Filter envelope, amp envelope
    FAttack, FDecay, FSustain, FRelease,
    AAttack, ADecay, ASustain, ARelease,
    // Voices
    Voices, VoiceMode, Detune, Glide,
    // Playing
    Velocity, Vintage, WheelMode, WheelDepth, BendRange,
    // Effects
    ChorusMode, ChorusDepth,
    Wow, Saturate, Tone, Hiss, Crush,
    SpaceMix, SpaceSize,
    // Output
    Spread, Volume,
    NumParams
};

enum AShapes { ASaw = 0, APulse, ASawPulse };
enum BShapes { BSaw = 0, BTri, BPulse, BSawTri, BSawPulse };
enum PmDests { PmFreqA = 0, PmPwA, PmFilter, PmFreqFilter, PmAll };
enum FilterTypes { FilterCreamy = 0, FilterBright };
enum LfoShapes { LfoTriangle = 0, LfoSaw, LfoSquare, LfoSampleHold };
enum ChorusModes { ChorusOff = 0, Chorus1, Chorus2, Chorus12 };
enum VoiceModes { ModePoly = 0, ModeUnison, ModeMono };
enum WheelModes { WheelVibrato = 0, WheelWah, WheelOpen, WheelTremolo, WheelSync };

inline constexpr int    kVoiceCounts[] = { 5, 8, 10, 16 };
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
        { "aoct", "Octave", "16'|8'|4'|2'", 1 },
        { "ashape", "Wave", "Saw|Pulse|Saw+Pls", ASaw },
        { "apw", "Width", nullptr, 0.5f },
        { "async", "Sync", "Off|On", 0 },
        { "boct", "Octave", "16'|8'|4'|2'", 1 },
        { "btune", "Tune", nullptr, 0.5f },
        { "bfine", "Fine", nullptr, 0.56f },
        { "bshape", "Wave", "Saw|Tri|Pulse|Saw+Tri|Saw+Pls", BSaw },
        { "bpw", "Width", nullptr, 0.5f },
        { "blow", "Lo Freq", "Off|On", 0 },
        { "bkey", "Keys", "On|Off", 0 },
        { "alevel", "Osc A", nullptr, 0.8f },
        { "blevel", "Osc B", nullptr, 0.7f },
        { "noise", "Noise", nullptr, 0.0f },
        { "pmenv", "F Env", nullptr, 0.0f },
        { "pmoscb", "Osc B", nullptr, 0.0f },
        { "pmdest", "To", "Freq A|PW A|Filter|Freq+Filt|All", PmFreqA },
        { "filtertype", "Type", "Creamy|Bright", FilterCreamy },
        { "cutoff", "Cutoff", nullptr, 0.55f },
        { "resonance", "Res", nullptr, 0.15f },
        { "drive", "Drive", nullptr, 0.25f },
        { "fenv", "Env Amt", nullptr, 0.35f },
        { "keytrack", "Key", nullptr, 0.5f },
        { "lforate", "Rate", nullptr, 0.45f },
        { "lfoshape", "Shape", "Tri|Saw|Square|S&H", LfoTriangle },
        { "lfodelay", "Delay", nullptr, 0.0f },
        { "lfosync", "Sync", "Free|1 bar|1/2|1/4|1/8|1/8T|1/16", 0 },
        { "lfopitch", "Vibrato", nullptr, 0.0f },
        { "lfopw", "PWM", nullptr, 0.0f },
        { "lfofilter", "Filter", nullptr, 0.0f },
        { "fattack", "A", nullptr, 0.0f },
        { "fdecay", "D", nullptr, 0.5f },
        { "fsustain", "S", nullptr, 0.3f },
        { "frelease", "R", nullptr, 0.45f },
        { "aattack", "A", nullptr, 0.0f },
        { "adecay", "D", nullptr, 0.55f },
        { "asustain", "S", nullptr, 0.8f },
        { "arelease", "R", nullptr, 0.45f },
        { "voices", "Voices", "5|8|10|16", 1 },
        { "voicemode", "Mode", "Poly|Unison|Mono", ModePoly },
        { "detune", "Detune", nullptr, 0.3f },
        { "glide", "Glide", nullptr, 0.0f },
        { "velocity", "Velocity", nullptr, 0.45f },
        { "vintage", "Vintage", nullptr, 0.4f },
        { "wheel", "Mod Wheel", "Vibrato|Wah|Open|Tremolo|Sync Sweep", WheelVibrato },
        { "wheeldepth", "Wheel Amt", nullptr, 0.5f },
        { "bendrange", "Bend", "+/-1|+/-2|+/-3|+/-5|+/-7|+/-12|+/-24", 1 },
        { "chorus", "Chorus", "Off|Soft|Deep|Fast", ChorusOff },
        { "chorusdepth", "Depth", nullptr, 0.8f },
        { "wow", "Wow", nullptr, 0.0f },
        { "saturate", "Warmth", nullptr, 0.2f },
        { "tone", "Tone", nullptr, 1.0f },
        { "hiss", "Hiss", nullptr, 0.0f },
        { "crush", "Crush", nullptr, 0.0f },
        { "spacemix", "Mix", nullptr, 0.15f },
        { "spacesize", "Size", nullptr, 0.45f },
        { "spread", "Spread", nullptr, 0.35f },
        { "volume", "Volume", nullptr, 0.7f },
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
inline double attackSec( float n ) { return 0.001 * std::pow( 5000.0, n ); }     // 1 ms .. 5 s
inline double decaySec( float n ) { return 0.003 * std::pow( 4000.0, n ); }      // 3 ms .. 12 s
inline double lfoHz( float n ) { return 0.05 * std::pow( 600.0, n ); }           // 0.05 .. 30 Hz
inline double lfoDelaySec( float n ) { return 4.0 * n * n; }                     // 0 .. 4 s
inline double glideSec( float n ) { return n < 0.005f ? 0.0 : 2.0 * std::pow( n, 2.2 ); }
inline double detuneCents( float n ) { return 40.0 * std::pow( n, 1.5 ); }       // unison spread, 0 .. 40 ct
inline double spaceSec( float n ) { return 0.4 * std::pow( 20.0, n ); }          // reverb time 0.4 .. 8 s
inline int    bTuneSemis( float n ) { return (int)std::lround( ( n - 0.5f ) * 24.0f ); } // -12 .. +12, in semitones
inline double bFineCents( float n ) { return ( n - 0.5 ) * 100.0; }              // -50 .. +50 cents
inline double bLowHz( float n ) { return 0.1 * std::pow( 200.0, n ); }            // Lo Freq: Tune sets 0.1 .. 20 Hz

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
        case FAttack: case AAttack: time( attackSec( v ) ); break;
        case FDecay: case FRelease: case ADecay: case ARelease: time( decaySec( v ) ); break;
        case LfoRate: std::snprintf( buf, sizeof buf, "%.2f Hz", lfoHz( v ) ); break;
        case LfoDelay:
            if( v < 0.01f ) std::snprintf( buf, sizeof buf, "off" );
            else time( lfoDelaySec( v ) );
            break;
        case Glide:
            if( v < 0.005f ) std::snprintf( buf, sizeof buf, "off" );
            else time( glideSec( v ) );
            break;
        case Detune: std::snprintf( buf, sizeof buf, "%d ct", (int)std::lround( detuneCents( v ) ) ); break;
        case BTune: std::snprintf( buf, sizeof buf, "%+d st", bTuneSemis( v ) ); break;
        case BFine: std::snprintf( buf, sizeof buf, "%+d ct", (int)std::lround( bFineCents( v ) ) ); break;
        case APw: case BPw: std::snprintf( buf, sizeof buf, "%d%%", (int)std::lround( 50.0 - 45.0 * ( 1.0 - v ) ) ); break;
        case SpaceSize: time( spaceSec( v ) ); break;
        case Tone:
            if( v > 0.99f ) std::snprintf( buf, sizeof buf, "open" );
            else std::snprintf( buf, sizeof buf, "%.1f kHz", 1.2 * std::exp2( v * 4.1 ) );
            break;
        default: std::snprintf( buf, sizeof buf, "%d", (int)std::lround( v * 100.0f ) ); break;
    }
    return buf;
}

} // namespace openbeat::penta
