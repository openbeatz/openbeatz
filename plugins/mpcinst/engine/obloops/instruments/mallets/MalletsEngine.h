// OpenBeatz Mallets: struck bars and tines, modelled. Vibes (aluminium bars with a motor tremolo
// and a damper pedal), Marimba (wooden bars over tubes), Kalimba (thumb-piano tines) and Bells
// (small steel bars, glockenspiel-like).
//
// Each note is a handful of modes (the bar's own partials, at their real, non-harmonic ratios),
// each ringing and dying at its own rate. The mallet decides how hard the bar is hit and how much
// of the upper modes speaks; a soft mallet is round, a hard one rings and chimes. Hitting a bar
// that is still ringing adds to it (no restart). Lift the key and Vibes are damped like the real
// pedal-bar (hold the sustain pedal to let them ring); the others ring on.
// A small room and a gentle left-to-right spread are built in, so it sounds finished on its own.
//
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

namespace openbeat::mallets
{

inline constexpr const char* kVersion = "1.0";

enum Param
{
    Model = 0, Mallet, Decay, Ringing, Resonator,
    MotorSpeed, MotorDepth, WheelMode,
    Spread, Room, Velocity, Volume, Transpose, BendRange,
    NumParams
};

enum Models { ModelVibes = 0, ModelMarimba, ModelKalimba, ModelBells, NumModels };
enum Ringings { RingDamp = 0, RingRing };
enum WheelModes { WheelMotor = 0, WheelVibrato, WheelBright };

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
        { "model", "Instrument", "Vibes|Marimba|Kalimba|Bells", ModelVibes },
        { "mallet", "Mallet", nullptr, 0.45f },     // soft .. hard
        { "decay", "Decay", nullptr, 0.5f },        // shorter .. longer than the real thing
        { "ringing", "Key Up", "Damp|Ring", RingDamp },
        { "resonator", "Resonator", nullptr, 0.6f },
        { "motorspeed", "Motor Speed", nullptr, 0.45f },
        { "motordepth", "Motor", nullptr, 0.0f },   // tremolo depth (the mod wheel adds to it)
        { "wheel", "Mod Wheel", "Motor|Vibrato|Brightness", WheelMotor },
        { "spread", "Spread", nullptr, 0.5f },
        { "room", "Room", nullptr, 0.25f },
        { "velocity", "Velocity", nullptr, 0.6f },
        { "volume", "Volume", nullptr, 0.7f },
        { "transpose", "Transpose", "-2 oct|-1 oct|0|+1 oct|+2 oct", 2 },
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

inline double motorHz( float n ) { return 1.0 + 9.0 * n; } // 1 .. 10 Hz

inline std::string valueText( int p, float v )
{
    const auto& info = paramInfo( p );
    if( info.choices ) return info.choice( (int)std::lround( v ) );
    char buf[32];
    if( p == MotorSpeed ) std::snprintf( buf, sizeof buf, "%.1f Hz", motorHz( v ) );
    else std::snprintf( buf, sizeof buf, "%d", (int)std::lround( v * 100.0f ) );
    return buf;
}

// ---- the bars: mode ratios, loudness, ring time at middle C (seconds to -60 dB) ----
struct ModeSet
{
    int    n;
    double ratio[6];
    double amp[6];
    double t60[6];
    double hardBoost[6]; // how much more a hard mallet brings out this mode
    double noise;        // the mallet's own knock
    double contactSoft, contactHard; // seconds the mallet stays on the bar
    double damp;         // ring time with the damper on
    double highShort;    // how much faster high notes die (per octave)
};

inline const ModeSet& modeSet( int model )
{
    static const ModeSet sets[NumModels] = {
        // Vibes: tuned aluminium bar, 1 : 4 : ~10; long, pure fundamental
        { 4, { 1.0, 4.0, 9.95, 2.76 }, { 1.0, 0.26, 0.07, 0.02 }, { 7.5, 2.2, 0.7, 1.2 },
          { 0.0, 1.0, 2.5, 1.5 }, 0.02, 0.004, 0.0009, 0.18, 0.75 },
        // Marimba: wood, 1 : 4 : ~9.2, upper modes die fast, the tube carries the note
        { 3, { 1.0, 3.93, 9.2 }, { 1.0, 0.22, 0.05 }, { 1.4, 0.32, 0.09 },
          { 0.0, 1.4, 3.0 }, 0.07, 0.005, 0.0012, 0.25, 0.9 },
        // Kalimba: clamped tine, 1 : ~6.3 : ~17.5 plus a faint octave from the box
        { 4, { 1.0, 6.27, 17.55, 2.0 }, { 1.0, 0.12, 0.03, 0.05 }, { 2.8, 0.35, 0.08, 1.2 },
          { 0.0, 1.8, 3.0, 0.0 }, 0.05, 0.003, 0.0008, 0.3, 0.6 },
        // Bells: small free steel bar, 1 : 2.76 : 5.4 : 8.93, bright and long
        { 4, { 1.0, 2.76, 5.40, 8.93 }, { 1.0, 0.45, 0.22, 0.12 }, { 4.5, 2.4, 1.2, 0.7 },
          { 0.0, 0.8, 1.6, 2.4 }, 0.03, 0.0025, 0.0006, 0.35, 0.5 },
    };
    return sets[std::clamp( model, 0, NumModels - 1 )];
}

// Sounds. Each starts from the default panel and changes only what it needs.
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
        add( "Soul Vibes", "Vibes", { { MotorDepth, 0.35f }, { MotorSpeed, 0.33f } } );
        add( "Dry Vibes", "Vibes", { { Room, 0.1f } } );
        add( "Fast Motor", "Vibes", { { MotorDepth, 0.55f }, { MotorSpeed, 0.65f } } );
        add( "Soft Mallets", "Vibes", { { Mallet, 0.15f }, { MotorDepth, 0.25f }, { MotorSpeed, 0.3f }, { Room, 0.35f } } );
        add( "Hard Vibes", "Vibes", { { Mallet, 0.85f }, { Room, 0.2f } } );
        add( "Ringing Vibes", "Vibes", { { Ringing, RingRing }, { Decay, 0.6f }, { MotorDepth, 0.3f }, { MotorSpeed, 0.3f }, { Room, 0.35f } } );

        add( "Marimba", "Marimba", { { Model, ModelMarimba }, { Ringing, RingRing }, { Mallet, 0.4f } } );
        add( "Soft Marimba", "Marimba", { { Model, ModelMarimba }, { Ringing, RingRing }, { Mallet, 0.12f }, { Room, 0.35f } } );
        add( "Woody Hits", "Marimba", { { Model, ModelMarimba }, { Ringing, RingRing }, { Mallet, 0.8f }, { Decay, 0.3f }, { Resonator, 0.3f } } );

        add( "Kalimba", "Kalimba", { { Model, ModelKalimba }, { Ringing, RingRing }, { Mallet, 0.55f } } );
        add( "Lofi Kalimba", "Kalimba", { { Model, ModelKalimba }, { Ringing, RingRing }, { Mallet, 0.3f }, { WheelMode, WheelVibrato }, { Room, 0.4f } } );

        add( "Bells", "Bells", { { Model, ModelBells }, { Ringing, RingRing }, { Transpose, 3 } } );
        add( "Music Box", "Bells", { { Model, ModelBells }, { Ringing, RingRing }, { Transpose, 3 }, { Mallet, 0.75f }, { Decay, 0.35f }, { Room, 0.4f } } );
        add( "Glass Bells", "Bells", { { Model, ModelBells }, { Ringing, RingRing }, { Transpose, 3 }, { Mallet, 0.3f }, { Decay, 0.75f }, { Room, 0.5f } } );
        return v;
    }();
    return list;
}

class Engine
{
public:
    static constexpr int kVoices = 24, kModes = 6;

    void prepare( double sampleRate )
    {
        sr = sampleRate > 1000.0 ? sampleRate : 48000.0;
        room.prepare( sr );
        reset();
    }

    void reset()
    {
        for( auto& v : voices ) v = Voice{};
        sustain = false;
        room.clear();
        motorPhase = 0;
    }

    void  setParam( int p, float v ) { if( p >= 0 && p < NumParams ) values[(size_t)p] = v; }
    float getParam( int p ) const { return values[(size_t)p]; }
    void  setValues( const Values& v ) { values = v; }

    void noteOn( int note, int velocity )
    {
        if( velocity <= 0 ) { noteOff( note ); return; }
        const int model = (int)std::lround( values[Model] );
        Voice* v = nullptr;
        for( auto& x : voices ) // the same bar still ringing: hit it again
            if( x.active && x.note == note && x.model == model && !x.stealing ) { v = &x; break; }
        if( !v )
        {
            for( auto& x : voices )
                if( !x.active ) { v = &x; break; }
            if( !v )
            {   // all busy: fade out the quietest and use another free-to-be voice next time
                Voice* q = &voices[0];
                for( auto& x : voices ) if( x.loudness() < q->loudness() ) q = &x;
                v = q;
                for( int k = 0; k < kModes; ++k ) v->level[k] = 0, v->inject[k] = 0; // hard reset (quietest)
            }
            *v = Voice{};
            v->active = true;
            v->note   = note;
            v->model  = model;
            for( int k = 0; k < kModes; ++k ) { v->s[k] = 0.0; v->c[k] = 1.0; }
        }
        strike( *v, velocity / 127.0 );
        v->held = true;
    }

    void noteOff( int note )
    {
        for( auto& v : voices )
            if( v.active && v.note == note ) v.held = false;
    }

    void setSustain( bool down ) { sustain = down; }
    void allNotesOff()
    {
        sustain = false;
        for( auto& v : voices ) v.held = false;
    }

    void setPitchBend( int value14 ) { bend = std::clamp( ( value14 - 8192 ) / 8192.0, -1.0, 1.0 ); }
    void setModWheel( int v ) { wheel = std::clamp( v / 127.0, 0.0, 1.0 ); }
    void setAftertouch( int v ) { touch = std::clamp( v / 127.0, 0.0, 1.0 ); }
    void setTempo( double, double, bool ) {}

    void render( float* L, float* R, int n )
    {
        prepareBlock();
        for( int i = 0; i < n; ++i ) { L[i] = 0.f; if( R ) R[i] = 0.f; }
        for( auto& v : voices )
            if( v.active ) renderVoice( v, L, R, n );
        advanceClocks( n );

        // room, then output
        for( int i = 0; i < n; ++i )
        {
            double l = L[i], r = R ? R[i] : L[i];
            double rl, rr;
            room.process( ( l + r ) * 0.5, rl, rr );
            l += roomMix * rl;
            r += roomMix * rr;
            l *= outGain; r *= outGain;
            l = l > 0.97 ? 0.97 + 0.03 * std::tanh( ( l - 0.97 ) * 30 ) : ( l < -0.97 ? -0.97 - 0.03 * std::tanh( ( -l - 0.97 ) * 30 ) : l );
            r = r > 0.97 ? 0.97 + 0.03 * std::tanh( ( r - 0.97 ) * 30 ) : ( r < -0.97 ? -0.97 - 0.03 * std::tanh( ( -r - 0.97 ) * 30 ) : r );
            L[i] = (float)l;
            if( R ) R[i] = (float)r;
        }
    }

private:
    struct Voice
    {
        bool   active = false, held = false, stealing = false;
        int    note = 60, model = 0;
        double s[kModes]{}, c[kModes]{};   // each mode's oscillator (rotating pair)
        double level[kModes]{}, inject[kModes]{};
        int    injectLeft = 0;
        double noiseEnv = 0, noiseLp = 0, noiseAmt = 0, noiseCoef = 0, noiseLpK = 0.3;
        double loudness() const { double a = 0; for( double x : level ) a += x; return a + noiseEnv; }
    };

    void strike( Voice& v, double vel )
    {
        const auto& ms = modeSet( v.model );
        const double velAmt = 1.0 - values[Velocity] + values[Velocity] * vel;
        // how hard: the mallet knob and how hard you play both make it brighter
        double hard = std::clamp( values[Mallet] * 0.75 + vel * 0.35 - 0.1, 0.0, 1.0 );
        if( wheelMode == WheelBright ) hard = std::clamp( hard + modAmt * 0.6, 0.0, 1.0 );
        const double contact = ms.contactSoft + ( ms.contactHard - ms.contactSoft ) * hard;
        const int    len     = std::max( 1, (int)( contact * sr ) );
        const double res     = ( v.model == ModelVibes || v.model == ModelMarimba ) ? values[Resonator] : 0.0;
        for( int k = 0; k < ms.n; ++k )
        {
            double a = ms.amp[k] * std::pow( 0.25 + 0.75 * hard, ms.hardBoost[k] ) * ( k == 0 ? 1.0 + 0.6 * res : 1.0 );
            a *= velAmt * ( 0.35 + 0.65 * vel );
            v.inject[k] = a / len;
        }
        v.injectLeft = len;
        v.noiseAmt   = ms.noise * ( 0.4 + hard ) * velAmt;
        v.noiseEnv   = 1.0;
        v.noiseCoef  = std::exp( -1.0 / ( contact * 1.5 * sr ) );
        v.noiseLpK   = 0.08 + 0.6 * hard;
    }

    void prepareBlock()
    {
        model   = (int)std::lround( values[Model] );
        static const double modelGain[NumModels] = { 0.7, 1.15, 1.25, 0.8 };
        outGain = std::pow( values[Volume], 1.6 ) * 0.42 * modelGain[std::clamp( model, 0, NumModels - 1 )];
        roomMix = values[Room] * values[Room] * 0.9;
        room.setSize( 0.5 + 0.4 * values[Room] );
        wheelMode = (int)std::lround( values[WheelMode] );
        modAmt  = std::clamp( wheel + touch, 0.0, 1.0 );
        const double motor = std::clamp( (double)values[MotorDepth] + ( wheelMode == WheelMotor ? modAmt : 0.0 ), 0.0, 1.0 );
        motorDepth = motor;
        motorInc   = motorHz( values[MotorSpeed] ) / sr;
        vibSemis   = wheelMode == WheelVibrato ? modAmt * 0.35 : 0.0;
        bendSemis  = bend * kBendRanges[std::clamp( (int)std::lround( values[BendRange] ), 0, kNumBendRanges - 1 )];
        transpose  = 12.0 * ( std::lround( values[Transpose] ) - 2 );
        decayScale = std::pow( 4.0, values[Decay] * 2.0 - 1.0 ); // 1/4x .. 4x
        ringing    = (int)std::lround( values[Ringing] ) == RingRing;
        spread     = values[Spread];
        motorStart = motorPhase; // every voice starts the block from the same motor position
    }

    void renderVoice( Voice& v, float* L, float* R, int n )
    {
        const auto& ms   = modeSet( v.model );
        const double nn  = v.note + transpose;
        const double oct = ( nn - 60.0 ) / 12.0;
        const bool damped = !v.held && !sustain && !ringing && v.model == ModelVibes;
        const bool dampAll = !v.held && !sustain && !ringing; // the others: a softer hand damp
        // vibrato from the wheel, per block (slow LFO is fine at block rate)
        const double vib = vibSemis * std::sin( 2.0 * M_PI * vibPhase );
        const double ratio = std::exp2( ( nn - 69.0 + bendSemis + vib ) / 12.0 ) * 440.0 / sr;

        double cw[kModes], sw[kModes], coef[kModes];
        const double res = ( v.model == ModelVibes || v.model == ModelMarimba ) ? values[Resonator] : 0.0;
        for( int k = 0; k < ms.n; ++k )
        {
            const double f = ratio * ms.ratio[k];
            if( f >= 0.45 ) { cw[k] = 1; sw[k] = 0; coef[k] = 0; v.level[k] = 0; v.inject[k] = 0; continue; }
            cw[k] = std::cos( 2.0 * M_PI * f );
            sw[k] = std::sin( 2.0 * M_PI * f );
            double t60 = ms.t60[k] * decayScale * std::pow( 2.0, -oct * ms.highShort ) * ( k == 0 ? 1.0 + 0.4 * res : 1.0 );
            if( damped ) t60 = std::min( t60, ms.damp * ( k == 0 ? 1.0 : 0.6 ) );
            else if( dampAll ) t60 = std::min( t60, std::max( ms.damp * 3.0, t60 * 0.5 ) );
            coef[k] = std::exp( std::log( 0.001 ) / ( std::max( 0.01, t60 ) * sr ) );
        }

        const double pan = std::clamp( 0.5 + spread * 0.45 * ( v.note - 66.0 ) / 24.0, 0.05, 0.95 );
        const double gl = std::cos( pan * M_PI * 0.5 ) * 1.41, gr = std::sin( pan * M_PI * 0.5 ) * 1.41;
        double mph = motorStart;
        const bool motorOn = v.model == ModelVibes && motorDepth > 0.001;

        for( int i = 0; i < n; ++i )
        {
            double y = 0;
            const bool inj = v.injectLeft > 0;
            for( int k = 0; k < ms.n; ++k )
            {
                // rotate the oscillator one step
                const double s = v.s[k] * cw[k] + v.c[k] * sw[k];
                const double c = v.c[k] * cw[k] - v.s[k] * sw[k];
                v.s[k] = s;
                v.c[k] = c;
                if( inj ) v.level[k] += v.inject[k];
                v.level[k] *= coef[k];
                y += s * v.level[k];
            }
            if( inj ) --v.injectLeft;
            if( v.noiseEnv > 1e-4 )
            {
                rng = rng * 1664525u + 1013904223u;
                const double nz = ( (double)( rng >> 8 ) / 8388608.0 ) - 1.0;
                v.noiseLp += v.noiseLpK * ( nz - v.noiseLp );
                y += v.noiseLp * v.noiseEnv * v.noiseAmt;
                v.noiseEnv *= v.noiseCoef;
            }
            double yl = y * gl, yr = y * gr;
            if( motorOn )
            {   // the motor opens and closes the tubes: mostly loudness, a touch of stereo movement
                const double m = 0.5 + 0.5 * std::sin( 2.0 * M_PI * mph );
                const double m2 = 0.5 + 0.5 * std::sin( 2.0 * M_PI * mph + 0.6 );
                yl *= 1.0 - motorDepth * 0.75 * m;
                yr *= 1.0 - motorDepth * 0.75 * m2;
                mph += motorInc;
            }
            L[i] += (float)yl;
            if( R ) R[i] += (float)yr;
        }
        // keep the oscillators exactly on the unit circle
        for( int k = 0; k < ms.n; ++k )
        {
            const double m = std::sqrt( v.s[k] * v.s[k] + v.c[k] * v.c[k] );
            if( m > 0 ) { v.s[k] /= m; v.c[k] /= m; }
        }
        if( v.injectLeft <= 0 && v.loudness() < 1e-5 ) v.active = false;
    }

    // once per render() after the voices: advance the shared slow oscillators
    void advanceClocks( int n )
    {
        motorPhase = motorStart + motorInc * n;
        motorPhase -= std::floor( motorPhase );
        vibPhase += 5.0 * n / sr;
        vibPhase -= std::floor( vibPhase );
    }

    // a small, smooth stereo room (comb + all-pass network)
    struct RoomVerb
    {
        static constexpr int kCombs = 4, kAll = 2;
        std::vector<float> comb[2][kCombs], all[2][kAll];
        int    ci[2][kCombs]{}, ai[2][kAll]{}, clen[2][kCombs]{}, alen[2][kAll]{};
        double lp[2][kCombs]{}, fb = 0.8;
        void prepare( double sr )
        {
            static const int cb[kCombs] = { 1116, 1188, 1277, 1356 }, ab[kAll] = { 556, 441 };
            const double s = sr / 44100.0;
            for( int ch = 0; ch < 2; ++ch )
            {
                for( int k = 0; k < kCombs; ++k ) { clen[ch][k] = (int)( ( cb[k] + ch * 23 ) * s ); comb[ch][k].assign( (size_t)clen[ch][k], 0.f ); }
                for( int k = 0; k < kAll; ++k ) { alen[ch][k] = (int)( ( ab[k] + ch * 23 ) * s ); all[ch][k].assign( (size_t)alen[ch][k], 0.f ); }
            }
        }
        void clear()
        {
            for( int ch = 0; ch < 2; ++ch )
            {
                for( auto& c : comb[ch] ) std::fill( c.begin(), c.end(), 0.f );
                for( auto& a : all[ch] ) std::fill( a.begin(), a.end(), 0.f );
                for( auto& x : lp[ch] ) x = 0;
            }
        }
        void setSize( double s ) { fb = 0.7 + 0.25 * std::clamp( s, 0.0, 1.0 ); }
        void process( double in, double& outL, double& outR )
        {
            double o[2];
            for( int ch = 0; ch < 2; ++ch )
            {
                double acc = 0;
                for( int k = 0; k < kCombs; ++k )
                {
                    float& z = comb[ch][k][(size_t)ci[ch][k]];
                    lp[ch][k] = z + 0.35 * ( lp[ch][k] - z ); // damping: highs die first
                    acc += z;
                    z = (float)( in * 0.15 + lp[ch][k] * fb );
                    if( ++ci[ch][k] >= clen[ch][k] ) ci[ch][k] = 0;
                }
                for( int k = 0; k < kAll; ++k )
                {
                    float&       z = all[ch][k][(size_t)ai[ch][k]];
                    const double y = z - acc * 0.5;
                    z = (float)( acc + y * 0.5 );
                    acc = y;
                    if( ++ai[ch][k] >= alen[ch][k] ) ai[ch][k] = 0;
                }
                o[ch] = acc;
            }
            outL = o[0];
            outR = o[1];
        }
    } room;

    Values values = defaultValues();
    double sr = 48000.0;
    std::array<Voice, kVoices> voices{};
    bool   sustain = false, ringing = false;
    int    model = 0, wheelMode = 0;
    double bend = 0, wheel = 0, touch = 0, modAmt = 0;
    double outGain = 0.5, roomMix = 0.1, spread = 0.5;
    double motorDepth = 0, motorInc = 0, motorPhase = 0, motorStart = 0, vibPhase = 0, vibSemis = 0;
    double bendSemis = 0, transpose = 0, decayScale = 1;
    uint32_t rng = 777u;
};

} // namespace openbeat::mallets
