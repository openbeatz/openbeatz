// OpenBeatz Bass: a modelled electric bass for funk, neo soul, R&B and hip hop.
//
// The string is a waveguide: a loop as long as one period of the note, losing a little energy and
// a little top end on every trip, the way a real string does. How the string is set going decides
// the playing style: Finger (round, soft attack), Pick (bright, clicky), Muted (palm-muted thump,
// short) and Slap (thumb hits the string against the frets: a bright snap that settles into a
// fat note; play hard for pops). The pickup reads the string at one point, so Neck is round and
// Bridge is nasal and punchy. After the string: a little amp Growl, a Tone knob and Squash (a
// bass player's compressor, so lines sit even).
//
// One string sounds at a time, like a bass line. Hold a note and play the next one to slide
// (Overlap) or let each note start fresh. Lifting the key mutes the string with your fretting hand.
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

namespace openbeat::bass
{

inline constexpr const char* kVersion = "1.0";

enum Param
{
    Style = 0, Pickup, Tone, Growl, Squash,
    Sustain, Mute, Slide, SlideMode,
    LfoRate, WheelMode,
    Velocity, Volume, BendRange,
    NumParams
};

enum Styles { StyleFinger = 0, StylePick, StyleMuted, StyleSlap };
enum Pickups { PickNeck = 0, PickBoth, PickBridge };
enum SlideModes { SlideOff = 0, SlideOverlap };
enum WheelModes { WheelVibrato = 0, WheelWah };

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
        { "style", "Style", "Finger|Pick|Muted|Slap", StyleFinger },
        { "pickup", "Pickup", "Neck|Both|Bridge", PickBoth },
        { "tone", "Tone", nullptr, 0.55f },
        { "growl", "Growl", nullptr, 0.2f },
        { "squash", "Squash", nullptr, 0.4f },
        { "sustain", "Sustain", nullptr, 0.5f },   // how long a held note rings
        { "mute", "Key Up", nullptr, 0.5f },       // how fast lifting the key mutes the string
        { "slide", "Slide", nullptr, 0.25f },
        { "slidemode", "Slide Mode", "Off|Overlap", SlideOverlap },
        { "lforate", "Mod Speed", nullptr, 0.72f },
        { "wheel", "Mod Wheel", "Vibrato|Wah", WheelVibrato },
        { "velocity", "Velocity", nullptr, 0.6f },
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

inline double lfoHz( float n ) { return 0.05 * std::pow( 600.0, n ); }
inline double slideSec( float n ) { return 0.01 + 0.4 * n * n; }
inline double toneHz( float n ) { return 300.0 * std::pow( 40.0, n ); } // 300 Hz .. 12 kHz

inline std::string valueText( int p, float v )
{
    const auto& info = paramInfo( p );
    if( info.choices ) return info.choice( (int)std::lround( v ) );
    char buf[32];
    switch( p )
    {
        case LfoRate: std::snprintf( buf, sizeof buf, "%.2f Hz", lfoHz( v ) ); break;
        case Slide: std::snprintf( buf, sizeof buf, "%d ms", (int)std::lround( slideSec( v ) * 1000 ) ); break;
        case Tone:
        {
            const double hz = toneHz( v );
            if( hz < 1000 ) std::snprintf( buf, sizeof buf, "%d Hz", (int)std::lround( hz ) );
            else std::snprintf( buf, sizeof buf, "%.1f kHz", hz / 1000 );
            break;
        }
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
        add( "Finger Bass", "Finger", {} );
        add( "Neck Soul", "Finger", { { Pickup, PickNeck }, { Tone, 0.42f }, { Squash, 0.5f }, { Growl, 0.15f } } );
        add( "Bridge Funk", "Finger", { { Pickup, PickBridge }, { Tone, 0.7f }, { Squash, 0.55f }, { Sustain, 0.4f } } );
        add( "Round Dub", "Finger", { { Pickup, PickNeck }, { Tone, 0.25f }, { Sustain, 0.65f }, { Growl, 0.25f } } );
        add( "Pick Bass", "Pick", { { Style, StylePick }, { Tone, 0.65f }, { Growl, 0.3f } } );
        add( "Gritty Pick", "Pick", { { Style, StylePick }, { Pickup, PickBridge }, { Tone, 0.7f }, { Growl, 0.6f }, { Squash, 0.6f } } );
        add( "Muted Thump", "Muted", { { Style, StyleMuted }, { Pickup, PickNeck }, { Tone, 0.4f }, { Squash, 0.5f } } );
        add( "Muted Pick", "Muted", { { Style, StyleMuted }, { Pickup, PickBridge }, { Tone, 0.6f } } );
        add( "Slap", "Slap", { { Style, StyleSlap }, { Pickup, PickBoth }, { Tone, 0.78f }, { Squash, 0.6f } } );
        add( "Slap Pop", "Slap", { { Style, StyleSlap }, { Pickup, PickBridge }, { Tone, 0.85f }, { Squash, 0.65f }, { Velocity, 0.8f } } );
        add( "Fretless Slide", "Fretless", { { Pickup, PickNeck }, { Tone, 0.5f }, { Slide, 0.45f }, { Sustain, 0.7f }, { WheelMode, WheelVibrato } } );
        add( "Wah Funk", "Fretless", { { Pickup, PickBridge }, { Style, StylePick }, { WheelMode, WheelWah }, { Tone, 0.6f } } );
        return v;
    }();
    return list;
}

class Engine
{
public:
    void prepare( double sampleRate )
    {
        sr = sampleRate > 1000.0 ? sampleRate : 48000.0;
        for( auto& s : strings ) s.buf.assign( kBuf, 0.0 );
        reset();
    }

    void reset()
    {
        for( auto& s : strings )
        {
            std::fill( s.buf.begin(), s.buf.end(), 0.0 );
            s.active = false;
            s.lp = 0;
        }
        held = 0;
        sustain = false;
        hpX = hpY = 0;
        tone1 = tone2 = 0;
        env = 0;
        wahC1 = wahC2 = 0;
        lfoPhase = 0;
    }

    void  setParam( int p, float v ) { if( p >= 0 && p < NumParams ) values[(size_t)p] = v; }
    float getParam( int p ) const { return values[(size_t)p]; }
    void  setValues( const Values& v ) { values = v; }

    void noteOn( int note, int velocity )
    {
        if( velocity <= 0 ) { noteOff( note ); return; }
        const bool legato = held > 0;
        removeHeld( note );
        if( held < 16 ) heldNotes[held++] = note;
        auto& cur = strings[curStr];
        if( legato && cur.active && (int)std::lround( values[SlideMode] ) == SlideOverlap )
        {   // slide on the same string: the note keeps ringing, the finger moves
            cur.target = note;
            cur.fretted = true;
            return;
        }
        // the string that was ringing gets muted quickly while the new one starts
        if( cur.active ) cur.dampFast = true;
        curStr = 1 - curStr;
        pluck( strings[curStr], note, velocity / 127.0 );
    }

    void noteOff( int note )
    {
        const bool wasTop = held > 0 && heldNotes[held - 1] == note;
        removeHeld( note );
        if( !wasTop ) return;
        auto& cur = strings[curStr];
        if( held > 0 ) { cur.target = heldNotes[held - 1]; return; } // slide back to the held note
        if( !sustain ) cur.fretted = false;
    }

    void setSustain( bool down )
    {
        sustain = down;
        if( !down && held == 0 ) strings[curStr].fretted = false;
    }
    void allNotesOff()
    {
        held = 0;
        sustain = false;
        for( auto& s : strings ) s.fretted = false;
    }

    void setPitchBend( int value14 ) { bend = std::clamp( ( value14 - 8192 ) / 8192.0, -1.0, 1.0 ); }
    void setModWheel( int v ) { wheel = std::clamp( v / 127.0, 0.0, 1.0 ); }
    void setAftertouch( int v ) { touch = std::clamp( v / 127.0, 0.0, 1.0 ); }
    void setTempo( double, double, bool ) {}

    void render( float* L, float* R, int n )
    {
        prepareBlock();
        for( int i = 0; i < n; ++i )
        {
            lfoPhase += lfoInc;
            if( lfoPhase >= 1.0 ) lfoPhase -= 1.0;
            const double vib = wheelMode == WheelVibrato ? mod * 0.4 * std::sin( 2.0 * M_PI * lfoPhase ) : 0.0;

            double y = 0;
            for( auto& s : strings )
                if( s.active ) y += tickString( s, vib );

            // DC out
            const double hp = y - hpX + 0.9985 * hpY;
            hpX = y;
            hpY = hp;
            y   = hp;

            // amp growl: a soft, slightly lopsided tube-like curve
            if( growl > 0.001 )
            {
                const double g = 1.0 + growl * 8.0;
                y = ( std::tanh( g * ( y + 0.08 * growl ) ) - std::tanh( g * 0.08 * growl ) ) / std::tanh( g ) * ( 1.0 + 0.4 * growl );
            }

            // tone (2-pole low-pass) or the mod-wheel wah (a swept band-pass mixed in)
            {
                const double k = 1.3;
                const double a1 = 1.0 / ( 1.0 + toneG * ( toneG + k ) );
                const double v3 = y - tone2, v1 = a1 * tone1 + toneG * a1 * v3, v2 = tone2 + toneG * v1;
                tone1 = 2 * v1 - tone1;
                tone2 = 2 * v2 - tone2;
                y = v2;
            }
            if( wheelMode == WheelWah && mod > 0.001 )
            {
                const double fc = 350.0 * std::pow( 6.0, mod );
                const double g = std::tan( M_PI * std::min( fc, sr * 0.45 ) / sr ), k = 0.35;
                const double a1 = 1.0 / ( 1.0 + g * ( g + k ) );
                const double v3 = y - wahC2, v1 = a1 * wahC1 + g * a1 * v3, v2 = wahC2 + g * v1;
                wahC1 = 2 * v1 - wahC1;
                wahC2 = 2 * v2 - wahC2;
                y = y * ( 1.0 - 0.7 * std::min( 1.0, mod * 3 ) ) + v1 * 1.6 * std::min( 1.0, mod * 3 );
            }

            // squash: a smooth bass compressor (peak follower, fast attack, gentle release)
            if( squash > 0.001 )
            {
                const double a = std::fabs( y );
                env += ( a > env ? 0.25 : 0.0004 ) * ( a - env );
                const double thr = 0.35 - 0.25 * squash;
                const double gr  = env > thr ? std::pow( thr / env, 0.5 + 0.35 * squash ) : 1.0;
                y *= gr * ( 1.0 + 1.2 * squash );
            }

            y *= outGain;
            y = y > 0.95 ? 0.95 + 0.05 * std::tanh( ( y - 0.95 ) * 20 ) : ( y < -0.95 ? -0.95 - 0.05 * std::tanh( ( -y - 0.95 ) * 20 ) : y );
            L[i] = (float)y;
            if( R ) R[i] = (float)y;
        }
    }

private:
    static constexpr int kBuf = 8192; // longest period: ~6 Hz at 48 kHz

    struct String
    {
        std::vector<double> buf;
        int    w = 0;
        bool   active = false, fretted = false, dampFast = false;
        double pitch = 40, target = 40;     // current and destination note (slides)
        double lp = 0;                      // loop filter memory
        double level = 0;                   // for "is it still sounding"
        double pickPos = 0.2;               // pickup position as a fraction of the string
        double slapClip = 0, slapLeft = 0;  // the string slapping the frets right after a slap
        double vel = 1;
        int    age = 0, attack = 48;
    };

    void removeHeld( int note )
    {
        int k = 0;
        for( int i = 0; i < held; ++i )
            if( heldNotes[i] != note ) heldNotes[k++] = heldNotes[i];
        held = k;
    }

    static double noteHz( double n ) { return 440.0 * std::exp2( ( n - 69.0 ) / 12.0 ); }

    void pluck( String& s, int note, double vel )
    {
        const int style = (int)std::lround( values[Style] );
        s.active = true;
        s.fretted = true;
        s.dampFast = false;
        s.pitch = s.target = note;
        s.vel = vel;
        s.age = 0;
        s.lp = 0;
        std::fill( s.buf.begin(), s.buf.end(), 0.0 );

        const double period = sr / noteHz( note );
        const int    N = std::clamp( (int)period, 8, kBuf - 4 );
        // where along the string it is plucked (fraction from the bridge) and how wide the finger is
        double beta = 0.22, soft = 0.0;
        double amp = 0.55 * ( 1.0 - values[Velocity] + values[Velocity] * vel );
        switch( style )
        {
            case StylePick: beta = 0.12; soft = 0.05; amp *= 0.9; break;
            case StyleMuted: beta = 0.18; soft = 0.35; amp *= 0.95; break;
            case StyleSlap: beta = 0.06; soft = 0.02; amp *= 0.9; break;
            default: beta = 0.25; soft = 0.18 + 0.2 * ( 1.0 - vel ); break; // finger: softer when you play softly
        }
        // initial shape: a triangle with its peak at the pluck point, then smoothed by the finger
        std::vector<double>& b = s.buf;
        for( int i = 0; i < N; ++i )
        {
            const double x = (double)i / N;
            const double tri = x < beta ? x / beta : ( 1.0 - x ) / ( 1.0 - beta );
            b[(size_t)i] = tri;
        }
        double mean = 0;
        for( int i = 0; i < N; ++i ) mean += b[(size_t)i];
        mean /= N;
        for( int i = 0; i < N; ++i ) b[(size_t)i] = ( b[(size_t)i] - mean ) * amp;
        // a soft finger rounds the shape off (a few passes of a short average)
        const int passes = (int)std::lround( soft * 12.0 );
        for( int p = 0; p < passes; ++p )
        {
            double prev = b[(size_t)( N - 1 )];
            for( int i = 0; i < N; ++i )
            {
                const double cur = b[(size_t)i];
                b[(size_t)i] = 0.25 * prev + 0.5 * cur + 0.25 * b[(size_t)( ( i + 1 ) % N )];
                prev = cur;
            }
        }
        // pick and slap: a bit of noise in the attack (the string scraping the pick / frets)
        if( style == StylePick || style == StyleSlap )
            for( int i = 0; i < N; ++i )
            {
                rng = rng * 1664525u + 1013904223u;
                b[(size_t)i] += ( ( (double)( rng >> 8 ) / 8388608.0 ) - 1.0 ) * amp * ( style == StyleSlap ? 0.25 : 0.12 ) * vel;
            }
        s.w = N % kBuf;
        s.attack   = (int)( ( style == StylePick || style == StyleSlap ? 0.0003 : 0.0012 + 0.0015 * ( 1.0 - vel ) ) * sr ) + 1;
        s.slapLeft = style == StyleSlap ? 0.06 * sr : 0.0;
        s.slapClip = 0.32 * amp;
        s.level = amp;
    }

    // read the loop at a fractional delay (4-point Lagrange)
    static double readFrac( const std::vector<double>& b, int w, double d )
    {
        const double pos = w - d;
        double       fl  = std::floor( pos );
        const double f   = pos - fl;
        int          i0  = (int)fl;
        auto at = [&]( int k ) { return b[(size_t)( ( ( i0 + k ) % kBuf + kBuf ) % kBuf )]; };
        const double xm = at( -1 ), x0 = at( 0 ), x1 = at( 1 ), x2 = at( 2 );
        const double c0 = x0, c1 = x1 - xm / 3.0 - x0 / 2.0 - x2 / 6.0, c2 = ( xm + x1 ) / 2.0 - x0,
                     c3 = ( x2 - xm ) / 6.0 + ( x0 - x1 ) / 2.0;
        return ( ( c3 * f + c2 ) * f + c1 ) * f + c0;
    }

    double tickString( String& s, double vib )
    {
        // pitch: slide toward the target note
        s.pitch = s.target + ( s.pitch - s.target ) * slideCoef;
        const double hz = noteHz( s.pitch + bendSemis + vib );
        const double period = std::clamp( sr / hz, 8.0, (double)kBuf - 4.0 );

        // per-trip loss: rings for "sustain" seconds when held; muted by the fretting hand when lifted
        const int style = (int)std::lround( values[Style] );
        double t60 = sustainSec * std::pow( 2.0, -( s.pitch - 40.0 ) / 24.0 );
        double bright = loopBright;
        if( style == StyleMuted ) { t60 = std::min( t60, 0.35 ); bright *= 0.55; }
        if( !s.fretted ) { t60 = std::min( t60, muteSec ); bright *= 0.7; }
        if( s.dampFast ) { t60 = 0.03; bright *= 0.5; }
        const double g = std::pow( 0.001, 1.0 / ( t60 * hz ) );

        // the loop: read one period back, low-pass, lose a little, write
        // (the loop filter's half-sample delay is taken off the read so the note stays in tune)
        const double y = readFrac( s.buf, s.w, period - ( 1.0 - bright ) );
        double nx = g * ( bright * y + ( 1.0 - bright ) * s.lp );
        s.lp = y;
        if( s.slapLeft > 0 )
        {   // the slapped string hits the frets: it can't swing past them for a moment
            const double c = s.slapClip;
            if( nx > c ) nx = c + ( nx - c ) * 0.2;
            else if( nx < -c * 1.6 ) nx = -c * 1.6 + ( nx + c * 1.6 ) * 0.2;
            s.slapLeft -= 1;
        }
        s.buf[(size_t)s.w] = nx;
        s.w = ( s.w + 1 ) % kBuf;
        ++s.age;

        // pickup: the string seen from one point (a comb), neck round, bridge nasal
        const double tap = readFrac( s.buf, s.w, std::max( 2.0, period * pickPos ) );
        double out = nx - pickBlend * tap;
        if( s.age < s.attack ) out *= (double)s.age / s.attack; // the finger leaving the string
        s.level = 0.999 * s.level + 0.001 * std::fabs( out );
        if( s.age > 4800 && s.level < 1e-6 ) s.active = false;
        return out * pickGain;
    }

    void prepareBlock()
    {
        outGain = std::pow( values[Volume], 1.6 ) * 2.0 / ( 1.0 + 0.6 * values[Growl] );
        growl   = values[Growl];
        squash  = values[Squash];
        sustainSec = 1.0 * std::pow( 12.0, values[Sustain] );         // 1 .. 12 s at E2
        muteSec    = 0.4 * std::pow( 0.05, values[Mute] );            // 0.4 s .. 20 ms
        loopBright = 0.5 + 0.48 * values[Tone];                      // more top end rings on
        const int style = (int)std::lround( values[Style] );
        if( style == StyleSlap || style == StylePick ) loopBright = std::min( 0.995, loopBright + 0.04 );
        const int pu = (int)std::lround( values[Pickup] );
        pickPos   = pu == PickNeck ? 0.25 : ( pu == PickBridge ? 0.08 : 0.16 );
        pickBlend = pu == PickBoth ? 0.6 : 0.85;
        pickGain  = pu == PickBridge ? 2.0 : ( pu == PickNeck ? 1.0 : 1.3 );
        const double fc = std::min( toneHz( values[Tone] ), sr * 0.45 );
        toneG = std::tan( M_PI * fc / sr );
        slideCoef = std::exp( -1.0 / ( slideSec( values[Slide] ) * 0.33 * sr ) );
        bendSemis = bend * kBendRanges[std::clamp( (int)std::lround( values[BendRange] ), 0, kNumBendRanges - 1 )];
        mod = std::clamp( wheel + touch, 0.0, 1.0 );
        wheelMode = (int)std::lround( values[WheelMode] );
        lfoInc = lfoHz( values[LfoRate] ) / sr;
    }

    Values values = defaultValues();
    double sr = 48000.0;
    std::array<String, 2> strings;
    int    curStr = 0;
    int    heldNotes[16]{};
    int    held = 0;
    bool   sustain = false;
    double bend = 0, wheel = 0, touch = 0, mod = 0, bendSemis = 0, lfoPhase = 0, lfoInc = 0;
    int    wheelMode = 0;
    double outGain = 1, growl = 0, squash = 0, sustainSec = 3, muteSec = 0.08, loopBright = 0.8;
    double pickPos = 0.2, pickBlend = 0.7, pickGain = 1, toneG = 0.5, slideCoef = 0;
    double hpX = 0, hpY = 0, tone1 = 0, tone2 = 0, env = 0, wahC1 = 0, wahC2 = 0;
    uint32_t rng = 4242u;
};

} // namespace openbeat::bass
