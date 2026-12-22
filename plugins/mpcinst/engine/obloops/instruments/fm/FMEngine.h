// OpenBeatz FM: a 6-operator FM synth engine that plays classic 6-op FM patches (32 algorithms,
// 4-stage envelopes, keyboard scaling, pitch envelope, LFO) plus OpenBeatz macro knobs and
// lofi/neosoul extras (warmth filter, chorus, vintage DAC grit, tape wobble, glide).
//
// Written from scratch for OpenBeatz. Envelope timing, level and velocity curves follow the
// published measurements of the original hardware (as documented by the Apache-2.0 "Music
// Synthesizer for Android" project); no code is copied from any GPL project.
//
// Plain C++17, no JUCE, real-time safe (no allocation or locks in render()).
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "obloops/instruments/fm/FMPatch.h"

#include <cmath>
#include <cstdint>

namespace openbeat::fm
{

// ---------------------------------------------------------------------------------------------
// Macro knobs (all 0..1). The ids double as the plugin parameter order.
enum Macro
{
    Tone = 0,  // brightness: lowers/raises every modulator (0.5 = patch as stored)
    Attack,    // 0.5 = as stored, higher = slower
    Decay,     // 0.5 = as stored, higher = longer
    Release,   // 0.5 = as stored, higher = longer
    VelSens,   // 0.5 = as stored, 0 = no velocity, 1 = very touchy
    Warmth,    // low-pass filter, 0 = open
    Chorus,
    Vintage,   // 80s converter grit, 0 = clean
    Wobble,    // tape wow and flutter
    Spread,    // stereo width + voice detune
    Glide,     // portamento time, 0 = off
    Level,
    NumMacros
};

inline const char* macroLabel( int i )
{
    static const char* n[NumMacros] = { "Tone", "Attack", "Decay", "Release", "Vel Sens", "Warmth",
                                        "Chorus", "Vintage", "Wobble", "Spread", "Glide", "Level" };
    return ( i >= 0 && i < NumMacros ) ? n[i] : "";
}

inline const char* macroKey( int i )
{
    static const char* n[NumMacros] = { "tone", "attack", "decay", "release", "velsens", "warmth",
                                        "chorus", "vintage", "wobble", "spread", "glide", "level" };
    return ( i >= 0 && i < NumMacros ) ? n[i] : "";
}

using Macros = std::array<float, NumMacros>;
inline Macros neutralMacros() { return { 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.f, 0.f, 0.f, 0.f, 0.2f, 0.f, 0.5f }; }

enum VoiceMode { Poly = 0, Mono, Legato, NumVoiceModes };

// What the mod wheel does (aftertouch always adds vibrato).
enum WheelMode { WheelVibrato = 0, WheelBrightness, WheelTremolo, NumWheelModes };
inline const char* wheelModeName( int m )
{
    static const char* n[] = { "Vibrato", "Brightness", "Tremolo" };
    return ( m >= 0 && m < NumWheelModes ) ? n[m] : "";
}

// Pitch bend ranges offered, in semitones.
constexpr int kBendRanges[] = { 1, 2, 3, 5, 7, 12, 24 };
constexpr int kNumBendRanges = 7;
inline const char* voiceModeName( int m )
{
    static const char* n[] = { "Poly", "Mono", "Legato" };
    return ( m >= 0 && m < NumVoiceModes ) ? n[m] : "";
}

// ---------------------------------------------------------------------------------------------
// The 32 algorithms: which operator feeds which, which ones you hear, and the feedback loop.
struct Algorithm
{
    uint8_t modulators[kNumOps] = {}; // bit m set in modulators[i]: operator m+1 modulates operator i+1
    uint8_t carriers = 0;             // bit i set: operator i+1 is heard
    int8_t  fbFrom = 5, fbTo = 5;     // feedback: output of fbFrom goes into fbTo (0-based)
};

inline const Algorithm& algorithm( int index )
{
    struct Def { const char* links; const char* carriers; char fbFrom, fbTo; };
    // "65 54" = op6 modulates op5, op5 modulates op4 ...
    static const Def defs[32] = {
        { "65 54 43 21", "13", '6', '6' },    { "65 54 43 21", "13", '2', '2' },
        { "65 54 32 21", "14", '6', '6' },    { "65 54 32 21", "14", '4', '6' },
        { "65 43 21", "135", '6', '6' },      { "65 43 21", "135", '5', '6' },
        { "65 53 43 21", "13", '6', '6' },    { "65 53 43 21", "13", '4', '4' },
        { "65 53 43 21", "13", '2', '2' },    { "32 21 64 54", "14", '3', '3' },
        { "32 21 64 54", "14", '6', '6' },    { "21 63 53 43", "13", '2', '2' },
        { "21 63 53 43", "13", '6', '6' },    { "21 43 64 54", "13", '6', '6' },
        { "21 43 64 54", "13", '2', '2' },    { "21 43 31 65 51", "1", '6', '6' },
        { "21 43 31 65 51", "1", '2', '2' },  { "21 31 65 54 41", "1", '3', '3' },
        { "32 21 64 65", "145", '6', '6' },   { "31 32 54 64", "124", '3', '3' },
        { "31 32 64 65", "1245", '3', '3' },  { "21 63 64 65", "1345", '6', '6' },
        { "32 64 65", "1245", '6', '6' },     { "63 64 65", "12345", '6', '6' },
        { "64 65", "12345", '6', '6' },       { "32 54 64", "124", '6', '6' },
        { "32 54 64", "124", '3', '3' },      { "21 54 43", "136", '5', '5' },
        { "43 65", "1235", '6', '6' },        { "54 43", "1236", '5', '5' },
        { "65", "12345", '6', '6' },          { "", "123456", '6', '6' },
    };
    static const auto table = [] {
        std::array<Algorithm, 32> t{};
        for( int a = 0; a < 32; ++a )
        {
            for( const char* s = defs[a].links; s[0] && s[1]; s += ( s[2] ? 3 : 2 ) )
                t[(size_t)a].modulators[s[1] - '1'] |= (uint8_t)( 1 << ( s[0] - '1' ) );
            for( const char* s = defs[a].carriers; *s; ++s ) t[(size_t)a].carriers |= (uint8_t)( 1 << ( *s - '1' ) );
            t[(size_t)a].fbFrom = (int8_t)( defs[a].fbFrom - '1' );
            t[(size_t)a].fbTo   = (int8_t)( defs[a].fbTo - '1' );
        }
        return t;
    }();
    return table[(size_t)std::clamp( index, 0, 31 )];
}

// ---------------------------------------------------------------------------------------------
namespace curves
{
    // Output level 0..99 to internal level units (1 unit = 0.75 dB).
    inline int outputLevel( int l )
    {
        static const uint8_t low[20] = { 0, 5, 9, 13, 17, 20, 23, 25, 27, 29, 31, 33, 35, 37, 39, 41, 42, 43, 45, 46 };
        l = std::clamp( l, 0, 99 );
        return l >= 20 ? 28 + l : low[l];
    }

    // Velocity response, in 1/32 level units, for sensitivity 0..7.
    inline int velocity( int vel, int sens )
    {
        static const uint8_t v[64] = { 0,   70,  86,  97,  106, 114, 121, 126, 132, 138, 142, 148, 152, 156, 160, 163,
                                       166, 170, 173, 174, 178, 181, 184, 186, 189, 190, 194, 196, 198, 200, 202, 205,
                                       206, 209, 211, 214, 216, 218, 220, 222, 224, 225, 227, 229, 230, 232, 233, 235,
                                       237, 238, 240, 241, 242, 243, 244, 246, 246, 248, 249, 250, 251, 252, 253, 254 };
        const int value = v[std::clamp( vel, 0, 127 ) >> 1] - 239;
        return ( ( sens * value + 7 ) >> 3 ) << 4;
    }

    // Keyboard level scaling, in level units.
    inline int scaleCurve( int group, int depth, int curve )
    {
        static const uint8_t exp[33] = { 0,  1,  2,  3,  4,  5,  6,  7,  8,   9,   11,  14,  16,  19,  23,  27, 33,
                                         39, 47, 56, 66, 80, 94, 110, 126, 142, 158, 174, 190, 206, 222, 238, 250 };
        int scale;
        if( curve == 0 || curve == 3 )
            scale = ( group * depth * 329 ) >> 12;
        else
            scale = ( exp[std::min( group, 32 )] * depth * 329 ) >> 15;
        return curve < 2 ? -scale : scale;
    }

    inline int keyboardLevel( int note, const Operator& o )
    {
        const int offset = note - o.breakPoint - 17;
        if( offset >= 0 ) return scaleCurve( ( offset + 1 ) / 3, o.rightDepth, o.rightCurve );
        return scaleCurve( -( offset - 1 ) / 3, o.leftDepth, o.leftCurve );
    }

    inline int keyboardRate( int note, int sens )
    {
        const int x = std::clamp( note / 3 - 7, 0, 31 );
        return ( sens * x ) >> 3;
    }

    // Envelope speed (level units per second) for a 0..63 rate.
    inline float rateSpeed( float qrate )
    {
        qrate          = std::clamp( qrate, 0.f, 63.f );
        const int   q  = (int)qrate;
        const float fr = qrate - (float)q;
        auto at = []( int r ) { return (float)( 4 + ( r & 3 ) ) * std::ldexp( 1.f, ( r >> 2 ) - 19 ) * 49096.f; };
        return at( q ) + ( q < 63 ? fr * ( at( q + 1 ) - at( q ) ) : 0.f );
    }

    // LFO speed 0..99 to Hz.
    inline float lfoHz( int speed )
    {
        static const float hz[11] = { 0.062f, 0.55f, 1.8f, 3.9f, 6.3f, 8.7f, 11.6f, 16.f, 23.f, 33.f, 49.f };
        const float x = std::clamp( speed, 0, 99 ) / 9.9f;
        const int   i = std::min( 9, (int)x );
        return hz[i] + ( x - (float)i ) * ( hz[i + 1] - hz[i] );
    }

    // Pitch envelope level 0..99 to semitones (50 = 0, extremes = +/- 4 octaves).
    inline float pitchLevel( int l )
    {
        const float x = ( std::clamp( l, 0, 99 ) - 50 ) / ( l >= 50 ? 49.f : 50.f );
        return 48.f * x * std::fabs( x ) * ( 0.25f + 0.75f * std::fabs( x ) );
    }

    inline float pitchRate( int r ) { return 0.18f * std::exp2( std::clamp( r, 0, 99 ) / 6.5f ); } // semitones per second

    inline float pitchModSemis( int sens )
    {
        static const float t[8] = { 0.f, 0.16f, 0.27f, 0.45f, 0.75f, 1.35f, 2.6f, 7.f };
        return t[std::clamp( sens, 0, 7 )];
    }
    inline float ampModUnits( int sens )
    {
        static const float t[4] = { 0.f, 10.f, 20.f, 42.f };
        return t[std::clamp( sens, 0, 3 )];
    }
}

// ---------------------------------------------------------------------------------------------
// Sine table shared by every operator.
struct SineTable
{
    static constexpr int kBits = 12, kSize = 1 << kBits;
    float t[kSize + 1];
    SineTable()
    {
        for( int i = 0; i <= kSize; ++i ) t[i] = (float)std::sin( 2.0 * 3.14159265358979323846 * i / kSize );
    }
    inline float operator()( uint32_t phase ) const
    {
        const uint32_t i = phase >> ( 32 - kBits );
        const float    f = (float)( phase & ( ( 1u << ( 32 - kBits ) ) - 1 ) ) * ( 1.f / (float)( 1u << ( 32 - kBits ) ) );
        return t[i] + f * ( t[i + 1] - t[i] );
    }
    static const SineTable& get()
    {
        static const SineTable s;
        return s;
    }
};

// ---------------------------------------------------------------------------------------------
// Operator envelope. Works in "level units" (0.75 dB each) that already include output level,
// keyboard scaling and velocity, like the original: decays fall at a steady dB rate, attacks
// jump past the silent region and then curve up.
struct OpEnvelope
{
    float level   = 0.f; // current, in level units
    float targets[4]{};
    float speeds[4]{};
    int   stage   = 4;   // 0..2 = key down, 3 = release, 4 = finished

    void start( const float* t, const float* s, bool fromSilence )
    {
        for( int i = 0; i < 4; ++i ) { targets[i] = t[i]; speeds[i] = s[i]; }
        if( fromSilence ) level = targets[3];
        stage = 0;
    }
    void release() { if( stage < 3 ) stage = 3; }

    // Advance by dt seconds.
    inline void tick( float dt )
    {
        if( stage >= 4 ) return;
        const float target = targets[stage];
        if( target > level ) // rising
        {
            if( level < 53.6f ) level = std::min( 53.6f, target );
            const float mult = std::max( 1.f, std::floor( 17.f - level / 8.f ) );
            level = std::min( target, level + speeds[stage] * mult * dt );
        }
        else
            level = std::max( target, level - speeds[stage] * dt );

        if( level == target )
        {
            if( stage < 2 ) ++stage;          // on to the next stage
            else if( stage == 3 ) stage = 4;  // release finished; stage 2 holds (sustain)
        }
    }
};

struct PitchEnvelope
{
    float value = 0.f, targets[4]{}, speeds[4]{};
    int   stage = 4;
    void start( const Patch& p, bool fromSilence )
    {
        for( int i = 0; i < 4; ++i )
        {
            targets[i] = curves::pitchLevel( p.pitchLevel[i] );
            speeds[i]  = curves::pitchRate( p.pitchRate[i] );
        }
        if( fromSilence ) value = targets[3];
        stage = 0;
    }
    void release() { if( stage < 3 ) stage = 3; }
    inline void tick( float dt )
    {
        if( stage >= 4 ) return;
        const float t = targets[stage], step = speeds[stage] * dt;
        value = value < t ? std::min( t, value + step ) : std::max( t, value - step );
        if( value == t )
        {
            if( stage < 2 ) ++stage;
            else if( stage == 3 ) stage = 4;
        }
    }
};

// ---------------------------------------------------------------------------------------------
class Engine
{
public:
    static constexpr int kVoices    = 16;
    static constexpr int kCtrlBlock = 16; // envelopes/LFO update every 16 samples

    Engine() { macros = neutralMacros(); }

    void prepare( double sampleRate )
    {
        sr = (float)sampleRate;
        for( auto& v : voices ) v = Voice{};
        for( auto& d : chorusBuf ) d.fill( 0.f );
        chorusPos = 0;
        lpL = lpR = Svf{};
        noteStackSize = 0;
        held.fill( false );
        updateFilters();
    }

    // Safe to call between render() calls. Sounding notes keep playing with the new sound.
    void setPatch( const Patch& p ) { patch = p; }
    const Patch& getPatch() const { return patch; }

    void setMacro( int id, float v )
    {
        if( id < 0 || id >= NumMacros ) return;
        v = std::clamp( v, 0.f, 1.f );
        if( macros[(size_t)id] == v ) return;
        macros[(size_t)id] = v;
        if( id == Warmth || id == Vintage ) updateFilters();
    }
    float getMacro( int id ) const { return macros[(size_t)id]; }

    void setVoiceMode( int m )
    {
        m = std::clamp( m, 0, NumVoiceModes - 1 );
        if( m != voiceMode ) { allNotesOff(); voiceMode = m; }
    }

    void setPitchBendRange( float semis ) { bendRange = semis; }
    void setPitchBend( int value14 ) { bend = ( value14 - 8192 ) / 8192.f; }   // 0..16383
    void setModWheel( int v ) { modWheel = std::clamp( v, 0, 127 ) / 127.f; }
    void setWheelMode( int m ) { wheelMode = std::clamp( m, 0, NumWheelModes - 1 ); }
    void setAftertouch( int v ) { aftertouch = std::clamp( v, 0, 127 ) / 127.f; }

    void setSustain( bool on )
    {
        sustain = on;
        if( !on )
            for( auto& v : voices )
                if( v.active && v.sustained && !v.keyDown ) releaseVoice( v );
    }

    void noteOn( int note, int vel )
    {
        if( vel <= 0 ) { noteOff( note ); return; }
        note = std::clamp( note, 0, 127 );
        held[(size_t)note] = true;
        if( voiceMode == Poly )
        {
            Voice* v = findVoiceForNote( note );
            startVoice( *v, note, vel, false );
        }
        else
        {
            pushNote( note );
            Voice& v      = voices[0];
            const bool legato = voiceMode == Legato && v.active && v.keyDown;
            startVoice( v, note, vel, legato );
            monoVel = vel;
        }
        lastNote = (float)note;
    }

    void noteOff( int note )
    {
        note = std::clamp( note, 0, 127 );
        held[(size_t)note] = false;
        if( voiceMode == Poly )
        {
            for( auto& v : voices )
                if( v.active && v.keyDown && v.note == note )
                {
                    v.keyDown = false;
                    if( sustain ) v.sustained = true;
                    else releaseVoice( v );
                }
            return;
        }
        removeNote( note );
        Voice& v = voices[0];
        if( !v.active || v.note != note ) return;
        if( noteStackSize > 0 ) // fall back to the previous held note, legato
        {
            startVoice( v, noteStack[noteStackSize - 1], monoVel, true );
            lastNote = (float)v.note;
        }
        else
        {
            v.keyDown = false;
            if( sustain ) v.sustained = true;
            else releaseVoice( v );
        }
    }

    void allNotesOff()
    {
        for( auto& v : voices )
            if( v.active ) { v.keyDown = false; v.sustained = false; releaseVoice( v ); }
        noteStackSize = 0;
        held.fill( false );
    }

    int activeVoices() const
    {
        int n = 0;
        for( auto& v : voices ) n += v.active ? 1 : 0;
        return n;
    }

    // Adds into nothing: overwrites L and R with numSamples of output.
    void render( float* L, float* R, int numSamples )
    {
        const auto& alg = algorithm( patch.algorithm );
        const auto& sine = SineTable::get();
        const float spread = macros[Spread];

        int pos = 0;
        while( pos < numSamples )
        {
            if( ctrlLeft == 0 ) { controlTick(); ctrlLeft = kCtrlBlock; }
            const int n = std::min( ctrlLeft, numSamples - pos );

            for( int i = 0; i < n; ++i ) { L[pos + i] = 0.f; R[pos + i] = 0.f; }

            for( int vi = 0; vi < kVoices; ++vi )
            {
                Voice& v = voices[(size_t)vi];
                if( !v.active ) continue;
                const float pan = 0.5f + 0.35f * spread * v.panSign;
                const float gl = std::sqrt( 1.f - pan ) * 1.4142f, gr = std::sqrt( pan ) * 1.4142f;
                for( int i = 0; i < n; ++i )
                {
                    const float s = renderVoiceSample( v, alg, sine, 1.f / (float)kCtrlBlock );
                    L[pos + i] += s * gl;
                    R[pos + i] += s * gr;
                }
            }
            postFx( L + pos, R + pos, n );
            pos      += n;
            ctrlLeft -= n;
        }
    }

private:
    struct Voice
    {
        bool     active = false, keyDown = false, sustained = false;
        int      note = 60, velocity = 100;
        uint64_t age = 0;
        float    pitch = 60.f;         // current (glides toward note)
        float    detuneCents = 0.f;
        float    panSign = 1.f;
        OpEnvelope    env[kNumOps];
        PitchEnvelope pitchEnv;
        uint32_t phase[kNumOps]{};
        uint32_t inc[kNumOps]{};
        float    gain[kNumOps]{}, gainStep[kNumOps]{};
        float    fbHist[2]{};
        float    lastOut[kNumOps]{};
        int      opKeyLevel[kNumOps]{};    // keyboard scaling + velocity, level units
    };

    struct Svf // 2-pole low-pass (Simper/Cytomic)
    {
        float ic1 = 0, ic2 = 0, a1 = 1, a2 = 0, a3 = 0;
        bool  on = false;
        void set( float fc, float fs, float q = 0.62f )
        {
            const float g = std::tan( 3.14159265f * std::min( fc, fs * 0.45f ) / fs ), k = 1.f / q;
            a1 = 1.f / ( 1.f + g * ( g + k ) ); a2 = g * a1; a3 = g * a2;
        }
        inline float process( float x )
        {
            const float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2 * v1 - ic1; ic2 = 2 * v2 - ic2;
            return v2;
        }
    };

    // --- voices -------------------------------------------------------------------------------

    Voice* findVoiceForNote( int note )
    {
        for( auto& v : voices ) // same key again: reuse its voice, like the original
            if( v.active && v.note == note ) return &v;
        for( auto& v : voices )
            if( !v.active ) return &v;
        Voice* best = nullptr; // steal the oldest released voice, else the oldest one
        for( auto& v : voices )
            if( !v.keyDown && !v.sustained && ( !best || v.age < best->age ) ) best = &v;
        if( !best )
            for( auto& v : voices )
                if( !best || v.age < best->age ) best = &v;
        return best;
    }

    void pushNote( int note )
    {
        removeNote( note );
        if( noteStackSize < (int)noteStack.size() ) noteStack[(size_t)noteStackSize++] = note;
    }
    void removeNote( int note )
    {
        int w = 0;
        for( int r = 0; r < noteStackSize; ++r )
            if( noteStack[(size_t)r] != note ) noteStack[(size_t)w++] = noteStack[(size_t)r];
        noteStackSize = w;
    }

    // Velocity sensitivity after the Vel Sens knob.
    int effectiveVelSens( int sens ) const
    {
        const float k = macros[VelSens];
        float s       = k <= 0.5f ? sens * ( k * 2.f ) : sens + ( k - 0.5f ) * 2.f * ( 7.f - sens * 0.5f );
        return std::clamp( (int)std::lround( s ), 0, 7 );
    }

    void startVoice( Voice& v, int note, int vel, bool legato )
    {
        const bool fromSilence = !v.active;
        const float glideFrom  = v.active ? v.pitch : lastNote;
        v.note      = note;
        v.velocity  = vel;
        v.age       = ++ageCounter;
        v.keyDown   = true;
        v.sustained = false;

        const bool glideOn = macros[Glide] > 0.001f && ( voiceMode == Poly || v.active );
        v.pitch = glideOn ? glideFrom : (float)note;
        if( lastNote < 0 ) v.pitch = (float)note;

        if( legato ) { v.active = true; return; } // keep envelopes running, just move the pitch

        const int playNote = std::clamp( note + patch.transpose - 24, 0, 127 );
        for( int i = 0; i < kNumOps; ++i )
        {
            const auto& o = patch.op[i];
            int key = curves::keyboardLevel( playNote, o );
            int outLevel = std::min( 127, curves::outputLevel( o.outputLevel ) + key );
            v.opKeyLevel[i] = outLevel * 32 + curves::velocity( vel, effectiveVelSens( o.velSens ) ); // 1/32 units
        }
        configureEnvelopes( v, playNote, fromSilence );
        v.pitchEnv.start( patch, fromSilence );

        if( patch.oscSync || fromSilence )
            for( int i = 0; i < kNumOps; ++i ) v.phase[i] = 0;
        if( fromSilence ) { v.fbHist[0] = v.fbHist[1] = 0.f; for( auto& g : v.gain ) g = 0.f; }

        v.detuneCents = ( (float)( ( ageCounter * 7919u ) % 200u ) / 100.f - 1.f ) * 7.f; // per-note scatter for Spread
        v.panSign     = ( ageCounter & 1 ) ? 1.f : -1.f;
        v.active      = true;

        if( patch.lfoSync ) { lfoPhase = 0.f; lfoDelayTime = 0.f; }
        else if( activeVoices() <= 1 ) lfoDelayTime = 0.f;
    }

    void configureEnvelopes( Voice& v, int playNote, bool fromSilence )
    {
        const float rateOff[4] = { ( 0.5f - macros[Attack] ) * 40.f, ( 0.5f - macros[Decay] ) * 36.f,
                                   ( 0.5f - macros[Decay] ) * 36.f, ( 0.5f - macros[Release] ) * 36.f };
        for( int i = 0; i < kNumOps; ++i )
        {
            const auto& o = patch.op[i];
            float t[4], s[4];
            const int ks = curves::keyboardRate( playNote, o.rateScaling );
            for( int k = 0; k < 4; ++k )
            {
                // Envelope target = envelope level + output level, as one combined level.
                const int lv = ( curves::outputLevel( o.level[k] ) >> 1 ) << 6;
                t[k]         = std::max( 16, lv + v.opKeyLevel[i] - 4256 ) / 32.f;
                const float q = std::min( 63.f, (float)( ( o.rate[k] * 41 ) >> 6 ) + (float)ks ) + rateOff[k];
                s[k]          = curves::rateSpeed( q );
            }
            v.env[i].start( t, s, fromSilence );
        }
    }

    void releaseVoice( Voice& v )
    {
        v.sustained = false;
        for( auto& e : v.env ) e.release();
        v.pitchEnv.release();
    }

    // Once every 16 samples: envelopes, LFO, pitch, gains.
    void controlTick()
    {
        const float dt = (float)kCtrlBlock / sr;

        // Shared LFO.
        const float hz = curves::lfoHz( patch.lfoSpeed );
        lfoPhase += hz * dt;
        if( lfoPhase >= 1.f )
        {
            lfoPhase -= std::floor( lfoPhase );
            shValue = (float)( ( rng = rng * 1664525u + 1013904223u ) >> 8 ) / 8388608.f - 1.f;
        }
        float lfo;
        switch( patch.lfoWave )
        {
            case 0:  lfo = lfoPhase < 0.5f ? 4.f * lfoPhase - 1.f : 3.f - 4.f * lfoPhase; break; // triangle
            case 1:  lfo = 1.f - 2.f * lfoPhase; break;                                           // saw down
            case 2:  lfo = 2.f * lfoPhase - 1.f; break;                                           // saw up
            case 3:  lfo = lfoPhase < 0.5f ? 1.f : -1.f; break;                                   // square
            case 4:  lfo = std::sin( 6.2831853f * lfoPhase ); break;                              // sine
            default: lfo = shValue; break;                                                        // sample & hold
        }
        // LFO delay: silent, then fade in.
        lfoDelayTime += dt;
        const float delaySec = patch.lfoDelay * 0.055f;
        const float delayGain = patch.lfoDelay == 0 ? 1.f : std::clamp( ( lfoDelayTime - delaySec * 0.5f ) / ( delaySec * 0.5f + 1e-3f ), 0.f, 1.f );

        const float pmDepth  = patch.lfoPitchDepth / 99.f * delayGain;
        float       pitchLfo = lfo * pmDepth * curves::pitchModSemis( patch.pitchModSens );
        float       ampLfo   = ( 1.f - lfo ) * 0.5f * patch.lfoAmpDepth / 99.f * delayGain; // 0..1

        // Player expression: a steady 5.5 Hz wobble for the wheel and aftertouch, whatever the patch's LFO.
        expPhase += 5.5f * dt; expPhase -= std::floor( expPhase );
        const float expSine = std::sin( 6.2831853f * expPhase );
        const float wheel   = modWheel * modWheel; // gentle at the bottom of the wheel's travel
        float vibDepth = aftertouch * aftertouch * 0.45f;
        if( wheelMode == WheelVibrato ) vibDepth += wheel * 0.6f;    // up to +/- 60 cents
        pitchLfo += expSine * std::min( 1.f, vibDepth );
        float wheelTrem  = wheelMode == WheelTremolo ? wheel * ( 1.f - expSine ) * 0.5f : 0.f; // 0..1
        float wheelBright = wheelMode == WheelBrightness ? modWheel * 20.f : 0.f;           // level units on modulators

        // Tape wobble: slow wow plus a little flutter, applied to every voice.
        const float wob = macros[Wobble];
        wowPhase  += 0.55f * dt; wowPhase -= std::floor( wowPhase );
        flutPhase += 5.3f * dt;  flutPhase -= std::floor( flutPhase );
        driftTarget += ( (float)( ( rng = rng * 1664525u + 1013904223u ) >> 8 ) / 8388608.f - 1.f ) * dt * 2.f;
        driftTarget *= 1.f - dt * 0.7f;
        const float wobble = wob * wob * ( 0.30f * std::sin( 6.2831853f * wowPhase ) + 0.05f * std::sin( 6.2831853f * flutPhase ) + 0.25f * driftTarget );

        const float glideTime = macros[Glide] * macros[Glide] * 1.2f; // seconds to cover the gap
        const float toneUnits = ( macros[Tone] - 0.5f ) * ( macros[Tone] < 0.5f ? 48.f : 24.f );
        const float spreadCents = macros[Spread] * macros[Spread];
        const auto& alg = algorithm( patch.algorithm );

        for( auto& v : voices )
        {
            if( !v.active ) continue;

            // Glide.
            if( glideTime > 0.f && v.pitch != (float)v.note )
            {
                const float step = std::max( 0.05f, std::fabs( (float)v.note - v.pitch ) ) * dt / ( glideTime + 1e-4f ) * 3.f;
                v.pitch = v.pitch < v.note ? std::min( (float)v.note, v.pitch + step ) : std::max( (float)v.note, v.pitch - step );
            }
            else
                v.pitch = (float)v.note;

            v.pitchEnv.tick( dt );
            const float semis = v.pitch + (float)( patch.transpose - 24 ) + bend * bendRange + pitchLfo + wobble + v.pitchEnv.value
                                + v.detuneCents * spreadCents * 0.01f;
            const float noteHz = 440.f * std::exp2( ( semis - 69.f ) / 12.f );

            bool audible = false;
            for( int i = 0; i < kNumOps; ++i )
            {
                const auto& o = patch.op[i];
                auto&       e = v.env[i];
                e.tick( dt );

                float hzOp;
                if( o.fixedFreq )
                    hzOp = std::pow( 10.f, (float)( o.coarse & 3 ) + o.fine / 100.f );
                else
                    hzOp = noteHz * ( o.coarse == 0 ? 0.5f : (float)o.coarse ) * ( 1.f + o.fine / 100.f );
                hzOp *= std::exp2( ( o.detune - 7 ) * 1.5f / 1200.f );
                v.inc[i] = (uint32_t)std::min( 2147483647.0, (double)hzOp / sr * 4294967296.0 );

                const bool carrier = ( alg.carriers >> i ) & 1;
                float units = e.level - curves::ampModUnits( o.ampModSens ) * ampLfo
                              + ( carrier ? -wheelTrem * 24.f : toneUnits + wheelBright );
                const float target = units <= 0.f ? 0.f : std::exp2( units / 8.f - 14.f ); // modulation in cycles
                v.gainStep[i] = ( target - v.gain[i] ) / (float)kCtrlBlock;
                if( carrier && ( e.stage < 4 || e.level > 24.f ) ) audible = true;
            }
            if( !audible && !v.keyDown && !v.sustained )
            {
                v.active = false;
                for( auto& g : v.gain ) g = 0.f;
            }
        }
    }

    inline float renderVoiceSample( Voice& v, const Algorithm& alg, const SineTable& sine, float )
    {
        float out[kNumOps];
        float sum = 0.f;
        const float fbScale = patch.feedback ? std::ldexp( 1.f, patch.feedback - 8 ) : 0.f;
        for( int i = kNumOps - 1; i >= 0; --i )
        {
            float mod = 0.f;
            const uint8_t m = alg.modulators[i];
            if( m )
                for( int k = i + 1; k < kNumOps; ++k )
                    if( ( m >> k ) & 1 ) mod += out[k];
            if( i == alg.fbTo ) mod += ( v.fbHist[0] + v.fbHist[1] ) * 0.5f * fbScale;

            v.gain[i] += v.gainStep[i];
            const float g = v.gain[i];
            const uint32_t pm = (uint32_t)(int64_t)( mod * 4294967296.f );
            const float y = g > 1e-6f ? sine( v.phase[i] + pm ) * g : 0.f;
            v.phase[i] += v.inc[i];
            out[i] = y;
            if( ( alg.carriers >> i ) & 1 ) sum += y;
        }
        v.fbHist[1] = v.fbHist[0];
        v.fbHist[0] = out[alg.fbFrom];
        return sum * 0.06f;
    }

    // --- master effects ----------------------------------------------------------------------

    void updateFilters()
    {
        const float w = macros[Warmth];
        lpOn = w > 0.001f;
        const float fc = 18000.f * std::exp2( -w * 4.8f );
        lpL.set( fc, sr ); lpR.set( fc, sr );
        const float vint = macros[Vintage];
        vintOn = vint > 0.001f;
        const float vfc = 20000.f - vint * 9500.f;
        vintL.set( vfc, sr, 0.7f ); vintR.set( vfc, sr, 0.7f );
        holdStep = 1.f - vint * 0.55f; // fraction of host rate the "converter" runs at
    }

    static inline float softClip( float x )
    {
        const float a = std::fabs( x );
        if( a <= 0.8f ) return x;
        const float y = 0.8f + 0.2f * std::tanh( ( a - 0.8f ) / 0.2f );
        return x < 0 ? -y : y;
    }

    void postFx( float* L, float* R, int n )
    {
        const float vint   = macros[Vintage];
        const float bits   = 16.f - vint * 6.5f;
        const float qStep  = std::exp2( -bits );
        const float chorus = macros[Chorus];
        const float level  = 4.f * macros[Level] * macros[Level]; // 0.5 = unity, 1 = +12 dB

        for( int i = 0; i < n; ++i )
        {
            float l = L[i], r = R[i];

            if( vintOn ) // 80s converter: lower rate sample & hold, fewer bits, gentle saturation
            {
                holdAcc += holdStep;
                if( holdAcc >= 1.f )
                {
                    holdAcc -= 1.f;
                    const float sq = std::max( qStep, std::fabs( holdL ) * 0.004f * vint ); // floating-point style DAC
                    holdL = std::round( l / sq ) * sq;
                    holdR = std::round( r / sq ) * sq;
                }
                l = vintL.process( l + ( holdL - l ) * vint );
                r = vintR.process( r + ( holdR - r ) * vint );
                l = l + vint * 0.15f * ( std::tanh( l * 1.5f ) - l );
                r = r + vint * 0.15f * ( std::tanh( r * 1.5f ) - r );
            }
            if( lpOn ) { l = lpL.process( l ); r = lpR.process( r ); }

            if( chorus > 0.001f ) // two slowly moving delays, one per side
            {
                chorusBuf[0][(size_t)chorusPos] = l;
                chorusBuf[1][(size_t)chorusPos] = r;
                chPhaseA += 0.43f / sr; chPhaseA -= std::floor( chPhaseA );
                chPhaseB += 0.61f / sr; chPhaseB -= std::floor( chPhaseB );
                const float dA = ( 0.0065f + 0.0028f * chorus * std::sin( 6.2831853f * chPhaseA ) ) * sr;
                const float dB = ( 0.0072f + 0.0028f * chorus * std::sin( 6.2831853f * ( chPhaseB + 0.25f ) ) ) * sr;
                const float wl = readDelay( 0, dA ), wr = readDelay( 1, dB );
                const float mix = chorus * 0.55f;
                const float nl = l * ( 1.f - mix * 0.5f ) + ( wl - wr * 0.3f ) * mix;
                const float nr = r * ( 1.f - mix * 0.5f ) + ( wr - wl * 0.3f ) * mix;
                l = nl; r = nr;
                if( ++chorusPos >= kChorusLen ) chorusPos = 0;
            }

            L[i] = softClip( l * level );
            R[i] = softClip( r * level );
        }
    }

    inline float readDelay( int ch, float d ) const
    {
        float p = (float)chorusPos - d;
        while( p < 0 ) p += (float)kChorusLen;
        const int   i0 = (int)p;
        const float f  = p - (float)i0;
        const int   i1 = ( i0 + 1 ) % kChorusLen;
        return chorusBuf[(size_t)ch][(size_t)i0] + f * ( chorusBuf[(size_t)ch][(size_t)i1] - chorusBuf[(size_t)ch][(size_t)i0] );
    }

    // --- state --------------------------------------------------------------------------------
    float  sr = 48000.f;
    Patch  patch;
    Macros macros{};
    int    voiceMode = Poly;
    std::array<Voice, kVoices> voices{};
    uint64_t ageCounter = 0;
    int    ctrlLeft = 0;

    bool  sustain = false;
    float bend = 0.f, bendRange = 2.f, modWheel = 0.f, aftertouch = 0.f, expPhase = 0.f;
    int   wheelMode = WheelVibrato;
    float lastNote = -1.f;
    std::array<int, 16> noteStack{};
    int   noteStackSize = 0, monoVel = 100;
    std::array<bool, 128> held{};

    float    lfoPhase = 0.f, lfoDelayTime = 0.f, shValue = 0.f;
    uint32_t rng = 22222u;
    float    wowPhase = 0.f, flutPhase = 0.f, driftTarget = 0.f;

    bool  lpOn = false, vintOn = false;
    Svf   lpL, lpR, vintL, vintR;
    float holdAcc = 0.f, holdStep = 1.f, holdL = 0.f, holdR = 0.f;

    static constexpr int kChorusLen = 2048;
    std::array<std::array<float, kChorusLen>, 2> chorusBuf{};
    int   chorusPos = 0;
    float chPhaseA = 0.f, chPhaseB = 0.f;
};

} // namespace openbeat::fm
