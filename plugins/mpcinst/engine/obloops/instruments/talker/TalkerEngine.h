// OpenBeatz Talker: make a synth talk with your voice. Sing or talk into the mic and play keys.
//
//   Talk Box  one bright synth note at a time with glide and vibrato, shaped by your mouth through
//             many narrow bands, so vowels come through clearly: the G-funk / boogie talking lead.
//   Vocoder   play chords; fewer, wider bands for the classic robot choir.
//
// How it works: your voice and the synth are each split into bands; how loud your voice is in each
// band sets how loud the synth is in that band. "S" and "T" sounds (which a synth can't make) are
// passed through from the mic (Sibilance). Nothing sounds unless you play a key AND make a sound.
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

namespace openbeat::talker
{

inline constexpr const char* kVersion = "1.0";

enum Param
{
    Mode = 0, Buzz, Formant, Reaction, Sibilance, Gate,
    Glide, LfoRate, WheelMode,
    DryVoice, Tone, Velocity, Volume, BendRange,
    NumParams
};

enum Modes { ModeTalkBox = 0, ModeVocoder };
enum WheelModes { WheelVibrato = 0, WheelFormant };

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
    static const ParamInfo info[NumParams] = {
        { "mode", "Mode", "Talk Box|Vocoder", ModeTalkBox },
        { "buzz", "Buzz", nullptr, 0.6f },          // the synth: round (0) .. buzzy and bright (1)
        { "formant", "Formant", nullptr, 0.5f },    // mouth size: smaller .. bigger
        { "reaction", "Reaction", nullptr, 0.5f },  // how fast it follows your mouth
        { "sibilance", "Sibilance", nullptr, 0.4f },
        { "gate", "Mic Gate", nullptr, 0.3f },      // ignores room noise below this
        { "glide", "Glide", nullptr, 0.3f },
        { "lforate", "Mod Speed", nullptr, 0.72f },
        { "wheel", "Mod Wheel", "Vibrato|Formant", WheelVibrato },
        { "voice", "Dry Voice", nullptr, 0.0f },    // mix some of your plain voice back in
        { "tone", "Tone", nullptr, 0.7f },
        { "velocity", "Velocity", nullptr, 0.3f },
        { "volume", "Volume", nullptr, 0.7f },
        { "bendrange", "Bend", "+/-1|+/-2|+/-3|+/-5|+/-7|+/-12|+/-24", 1 },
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

inline double glideSec( float n ) { return n < 0.005f ? 0.0 : 0.4 * n * n; }
inline double lfoHz( float n ) { return 0.05 * std::pow( 600.0, n ); }

inline std::string valueText( int p, float v )
{
    const auto& info = paramInfo( p );
    if( info.choices ) return info.choice( (int)std::lround( v ) );
    char buf[32];
    switch( p )
    {
        case Formant: std::snprintf( buf, sizeof buf, "%+.1f st", ( v - 0.5 ) * 24.0 ); break;
        case Glide: if( v < 0.005f ) std::snprintf( buf, sizeof buf, "off" ); else std::snprintf( buf, sizeof buf, "%d ms", (int)std::lround( glideSec( v ) * 1000 ) ); break;
        case LfoRate: std::snprintf( buf, sizeof buf, "%.2f Hz", lfoHz( v ) ); break;
        default: std::snprintf( buf, sizeof buf, "%d", (int)std::lround( v * 100.0f ) ); break;
    }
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
        auto add = [&]( const char* name, const char* cat, std::initializer_list<std::pair<Param, float>> changes ) {
            Preset p{ name, cat, defaultValues() };
            for( const auto& c : changes ) p.values[(size_t)c.first] = c.second;
            v.push_back( std::move( p ) );
        };
        add( "Talk Box Lead", "Talk Box", {} );
        add( "Smooth Talker", "Talk Box", { { Buzz, 0.35f }, { Glide, 0.4f }, { Tone, 0.55f } } );
        add( "Funky Mouth", "Talk Box", { { Buzz, 0.8f }, { Reaction, 0.7f }, { Glide, 0.15f }, { Tone, 0.8f } } );
        add( "Deep Talker", "Talk Box", { { Formant, 0.42f }, { Buzz, 0.7f }, { Tone, 0.65f }, { Volume, 0.85f } } );
        add( "Robot Choir", "Vocoder", { { Mode, ModeVocoder }, { Buzz, 0.7f }, { Sibilance, 0.5f } } );
        add( "Soft Vocoder", "Vocoder", { { Mode, ModeVocoder }, { Buzz, 0.4f }, { Tone, 0.55f }, { Reaction, 0.35f } } );
        add( "Vocoder + Voice", "Vocoder", { { Mode, ModeVocoder }, { DryVoice, 0.35f }, { Sibilance, 0.3f } } );
        return v;
    }();
    return list;
}

class Engine
{
public:
    static constexpr int kMaxBands = 28, kVoices = 8;

    void prepare( double sampleRate )
    {
        sr = sampleRate > 1000.0 ? sampleRate : 48000.0;
        reset();
    }

    void reset()
    {
        for( auto& b : mod ) b = {};
        for( auto& b : car ) b = {};
        for( auto& e : env ) e = 0;
        for( auto& v : voices ) v = Voice{};
        held = 0;
        sustain = false;
        sibHp1 = sibHp2 = 0;
        micEnv = 0;
        gateGain = 0;
        tone1 = tone2 = 0;
        lastMode = -1;
    }

    void  setParam( int p, float v ) { if( p >= 0 && p < NumParams ) values[(size_t)p] = v; }
    float getParam( int p ) const { return values[(size_t)p]; }
    void  setValues( const Values& v ) { values = v; }

    void noteOn( int note, int velocity )
    {
        if( velocity <= 0 ) { noteOff( note ); return; }
        const double vel = 1.0 - values[Velocity] + values[Velocity] * velocity / 127.0;
        if( (int)std::lround( values[Mode] ) == ModeTalkBox )
        {   // one note, glides between held notes
            removeHeld( note );
            if( held < 16 ) heldNotes[held++] = note;
            auto& v = voices[0];
            if( !v.gate || glideSec( values[Glide] ) <= 0.0 ) v.pitch = note;
            v.target = note;
            v.gate = true;
            v.held = true;
            v.vel = vel;
            v.note = note;
            return;
        }
        Voice* slot = nullptr;
        for( auto& v : voices ) if( v.gate && v.note == note ) slot = &v;
        if( !slot ) for( auto& v : voices ) if( !v.gate && v.level < 1e-3 ) { slot = &v; break; }
        if( !slot ) for( auto& v : voices ) if( !v.gate ) { slot = &v; break; }
        if( !slot ) slot = &voices[(size_t)( steal++ % kVoices )];
        slot->note = note;
        slot->pitch = slot->target = note;
        slot->gate = true;
        slot->held = true;
        slot->vel = vel;
    }

    void noteOff( int note )
    {
        if( (int)std::lround( values[Mode] ) == ModeTalkBox )
        {
            const bool wasTop = held > 0 && heldNotes[held - 1] == note;
            removeHeld( note );
            if( !wasTop ) return;
            if( held > 0 ) { voices[0].target = heldNotes[held - 1]; voices[0].note = heldNotes[held - 1]; return; }
            voices[0].held = false;
            if( !sustain ) voices[0].gate = false;
            return;
        }
        for( auto& v : voices )
            if( v.gate && v.note == note ) { v.held = false; if( !sustain ) v.gate = false; }
    }
    void setSustain( bool down )
    {
        sustain = down;
        if( !down ) for( auto& v : voices ) if( !v.held ) v.gate = false;
    }
    void allNotesOff()
    {
        held = 0;
        sustain = false;
        for( auto& v : voices ) { v.held = false; v.gate = false; }
    }

    void setPitchBend( int value14 ) { bend = std::clamp( ( value14 - 8192 ) / 8192.0, -1.0, 1.0 ); }
    void setModWheel( int v ) { wheel = std::clamp( v / 127.0, 0.0, 1.0 ); }
    void setAftertouch( int v ) { touch = std::clamp( v / 127.0, 0.0, 1.0 ); }
    void setTempo( double, double, bool ) {}

    // mic: your voice (mono). Writes the talking synth to L/R.
    void process( const float* mic, float* L, float* R, int n )
    {
        prepareBlock();
        for( int i = 0; i < n; ++i )
        {
            const double x = mic ? mic[i] : 0.0;

            // the mic gate: follows overall loudness, opens above the threshold
            const double ax = std::fabs( x );
            micEnv += ( ax > micEnv ? 0.01 : 0.0005 ) * ( ax - micEnv );
            const double gTarget = micEnv > gateThr ? 1.0 : 0.0;
            gateGain += ( gTarget - gateGain ) * 0.002;

            // the synth
            lfoPhase += lfoInc;
            if( lfoPhase >= 1.0 ) lfoPhase -= 1.0;
            const double vib = wheelMode == WheelVibrato ? modAmt * 0.45 * std::sin( 2.0 * M_PI * lfoPhase ) : 0.0;
            double c = 0;
            for( int k = 0; k < voiceCount; ++k ) c += tickVoice( voices[(size_t)k], vib );

            // the bands
            double y = 0;
            for( int b = 0; b < nb; ++b )
            {
                const double mb = bp2( mod[b], x, mg[b], mk );
                const double a  = std::fabs( mb );
                env[b] += ( a > env[b] ? atk : rel ) * ( a - env[b] );
                const double cb = bp2( car[b], c, cg[b], ck );
                y += cb * env[b] * bandGain;
            }

            // s and t sounds straight from the mic
            const double hp = highpass( x );
            y = y * gateGain + hp * sib * gateGain + x * dry;

            // tone
            {
                const double a1 = 1.0 / ( 1.0 + toneG * ( toneG + 1.2 ) );
                const double v3 = y - tone2, v1 = a1 * tone1 + toneG * a1 * v3, v2 = tone2 + toneG * v1;
                tone1 = 2 * v1 - tone1;
                tone2 = 2 * v2 - tone2;
                y = v2;
            }
            y *= outGain;
            y = y > 0.95 ? 0.95 + 0.05 * std::tanh( ( y - 0.95 ) * 20 ) : ( y < -0.95 ? -0.95 - 0.05 * std::tanh( ( -y - 0.95 ) * 20 ) : y );
            L[i] = (float)y;
            if( R ) R[i] = (float)y;
        }
    }

private:
    struct Svf { double s1 = 0, s2 = 0, s3 = 0, s4 = 0; };
    struct Voice
    {
        bool   gate = false, held = false;
        int    note = 60;
        double pitch = 60, target = 60, vel = 1, level = 0;
        double ph = 0, ph2 = 0.37;
    };

    // two band-pass stages in a row: steeper bands, clearer words
    static double bp2( Svf& f, double x, double g, double k )
    {
        const double a1 = 1.0 / ( 1.0 + g * ( g + k ) );
        double v3 = x - f.s2, v1 = a1 * f.s1 + g * a1 * v3, v2 = f.s2 + g * v1;
        f.s1 = 2 * v1 - f.s1;
        f.s2 = 2 * v2 - f.s2;
        const double y1 = v1 * k;
        v3 = y1 - f.s4;
        v1 = a1 * f.s3 + g * a1 * v3;
        v2 = f.s4 + g * v1;
        f.s3 = 2 * v1 - f.s3;
        f.s4 = 2 * v2 - f.s4;
        return v1 * k;
    }

    double highpass( double x )
    {   // ~5 kHz, 2-pole
        const double g = sibG, k = 1.4;
        const double a1 = 1.0 / ( 1.0 + g * ( g + k ) );
        const double v3 = x - sibHp2, v1 = a1 * sibHp1 + g * a1 * v3, v2 = sibHp2 + g * v1;
        sibHp1 = 2 * v1 - sibHp1;
        sibHp2 = 2 * v2 - sibHp2;
        return x - k * v1 - v2;
    }

    void removeHeld( int note )
    {
        int k = 0;
        for( int i = 0; i < held; ++i ) if( heldNotes[i] != note ) heldNotes[k++] = heldNotes[i];
        held = k;
    }

    static double blep( double t, double dt )
    {
        if( t < dt ) { t /= dt; return t + t - t * t - 1.0; }
        if( t > 1.0 - dt ) { t = ( t - 1.0 ) / dt; return t * t + t + t + 1.0; }
        return 0.0;
    }

    double tickVoice( Voice& v, double vib )
    {
        v.level += ( ( v.gate ? v.vel : 0.0 ) - v.level ) * ( v.gate ? 0.01 : 0.0015 );
        if( v.level < 1e-5 && !v.gate ) return 0.0;
        v.pitch = v.target + ( v.pitch - v.target ) * glideCoef;
        const double f = 440.0 * std::exp2( ( v.pitch - 69.0 + bendSemis + vib ) / 12.0 );
        const double dt = std::min( 0.45, f / sr );
        v.ph += dt;
        if( v.ph >= 1.0 ) v.ph -= 1.0;
        const double saw = 2.0 * v.ph - 1.0 - blep( v.ph, dt );
        // a second saw a hair sharp for width, and a narrow pulse for buzz
        v.ph2 += dt * 1.003;
        if( v.ph2 >= 1.0 ) v.ph2 -= 1.0;
        const double saw2 = 2.0 * v.ph2 - 1.0 - blep( v.ph2, dt * 1.003 );
        double p = v.ph + 0.82;
        if( p >= 1.0 ) p -= 1.0;
        const double pulse = saw - ( 2.0 * p - 1.0 - blep( p, dt ) );
        const double body = saw * 0.6 + saw2 * 0.4;
        return ( body * ( 1.0 - 0.5 * buzz ) + pulse * 0.5 * buzz ) * v.level;
    }

    void prepareBlock()
    {
        const int mode = (int)std::lround( values[Mode] );
        voiceCount = mode == ModeTalkBox ? 1 : kVoices;
        nb = mode == ModeTalkBox ? 28 : 16;
        wheelMode = (int)std::lround( values[WheelMode] );
        modAmt = std::clamp( wheel + touch, 0.0, 1.0 );
        const double shift = ( values[Formant] - 0.5 ) * 24.0 + ( wheelMode == WheelFormant ? modAmt * 7.0 : 0.0 );
        const double lo = 110.0, hi = 7600.0;
        const double q = mode == ModeTalkBox ? 9.0 : 5.0;
        mk = 1.0 / q;
        ck = mk;
        for( int b = 0; b < nb; ++b )
        {
            const double f = lo * std::pow( hi / lo, b / ( nb - 1.0 ) );
            mg[b] = std::tan( M_PI * std::min( f, sr * 0.45 ) / sr );
            cg[b] = std::tan( M_PI * std::min( f * std::exp2( shift / 12.0 ), sr * 0.45 ) / sr );
        }
        if( mode != lastMode )
        {
            for( auto& e : env ) e = 0;
            for( auto& b : mod ) b = {};
            for( auto& b : car ) b = {};
            lastMode = mode;
        }
        bandGain = ( mode == ModeTalkBox ? 40.0 : 4.2 ) * std::sqrt( 16.0 / nb );
        atk = 1.0 - std::exp( -1.0 / ( 0.002 * sr ) );
        rel = 1.0 - std::exp( -1.0 / ( ( 0.08 - 0.07 * values[Reaction] ) * sr ) );
        sib = values[Sibilance] * 1.2;
        sibG = std::tan( M_PI * std::min( 5000.0, sr * 0.45 ) / sr );
        gateThr = 0.0005 + 0.03 * values[Gate] * values[Gate];
        buzz = values[Buzz];
        glideCoef = glideSec( values[Glide] ) > 0 ? std::exp( -1.0 / ( glideSec( values[Glide] ) * 0.33 * sr ) ) : 0.0;
        lfoInc = lfoHz( values[LfoRate] ) / sr;
        dry = values[DryVoice] * 0.8;
        toneG = std::tan( M_PI * std::min( 600.0 * std::pow( 25.0, values[Tone] ), sr * 0.45 ) / sr );
        bendSemis = bend * kBendRanges[std::clamp( (int)std::lround( values[BendRange] ), 0, kNumBendRanges - 1 )];
        outGain = std::pow( values[Volume], 1.6 ) * 1.6;
    }

    Values values = defaultValues();
    double sr = 48000.0;
    std::array<Svf, kMaxBands> mod{}, car{};
    std::array<double, kMaxBands> env{}, mg{}, cg{};
    std::array<Voice, kVoices> voices{};
    int    heldNotes[16]{};
    int    held = 0, nb = 28, voiceCount = 1, wheelMode = 0, lastMode = -1;
    unsigned steal = 0;
    bool   sustain = false;
    double mk = 0.1, ck = 0.1, bandGain = 1, atk = 0.01, rel = 0.001, sib = 0, sibG = 0.3, gateThr = 0.003;
    double buzz = 0.5, glideCoef = 0, lfoInc = 0, lfoPhase = 0, dry = 0, toneG = 0.5, bendSemis = 0, outGain = 1;
    double bend = 0, wheel = 0, touch = 0, modAmt = 0;
    double sibHp1 = 0, sibHp2 = 0, micEnv = 0, gateGain = 0, tone1 = 0, tone2 = 0;
};

} // namespace openbeat::talker
