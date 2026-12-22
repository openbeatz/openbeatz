// OpenBeatz Beat FX: hold-to-play performance effects for beats.
//
//   STOP     tape stop: the music slows down to a halt (and spins back up when you let go)
//   REPEAT   beat repeat: grabs the next slice (1/4 .. 1/32) and repeats it, optionally falling or
//            rising in pitch with each repeat
//   REVERSE  plays what just happened backwards
//   GATE     chops the sound on and off in time
//   SWEEP    one knob filter: left of centre = low-pass (darker), right = high-pass (thinner)
//
// Everything follows the song tempo. Each effect fades in and out over a few milliseconds so it
// never clicks. When nothing is held and Sweep is centred, the sound passes through untouched.
// Plain C++17, no JUCE, no allocation after prepare(). Safe on the audio thread.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace openbeat::beatfx
{

inline constexpr const char* kVersion = "1.0";

enum Param
{
    // the four hold buttons (switches, so they can be learned and automated)
    StopOn = 0, RepeatOn, ReverseOn, GateOn,
    // how each one behaves
    StopLength, StopRelease, RepeatSize, RepeatPitch, ReverseSize, GateRate,
    // filter and output
    Sweep, Resonance, Mix,
    NumParams
};

enum StopReleases { ReleaseSpinUp = 0, ReleaseInstant };
enum RepeatPitches { PitchFlat = 0, PitchFall, PitchRise };

// beats for each switch position
inline constexpr double kStopBeats[] = { 0.25, 0.5, 1.0, 2.0, 4.0 };
inline constexpr double kRepeatBeats[] = { 1.0, 0.5, 0.25, 0.125, 1.0 / 3.0, 1.0 / 6.0 };
inline constexpr double kReverseBeats[] = { 0.5, 1.0, 2.0, 4.0 };
inline constexpr double kGateBeats[] = { 0.5, 0.25, 0.125, 1.0 / 6.0 };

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
        { "stop", "Stop", "Off|On", 0 },
        { "repeat", "Repeat", "Off|On", 0 },
        { "reverse", "Reverse", "Off|On", 0 },
        { "gate", "Gate", "Off|On", 0 },
        { "stoplength", "Stop Length", "1/4|1/2|1 beat|2 beats|1 bar", 2 },
        { "stoprelease", "Let Go", "Spin up|Instant", ReleaseSpinUp },
        { "repeatsize", "Repeat Size", "1/4|1/8|1/16|1/32|1/8T|1/16T", 1 },
        { "repeatpitch", "Repeat Pitch", "Flat|Fall|Rise", PitchFlat },
        { "reversesize", "Reverse Size", "1/2 beat|1 beat|2 beats|1 bar", 1 },
        { "gaterate", "Gate Rate", "1/8|1/16|1/32|1/16T", 1 },
        { "sweep", "Sweep", nullptr, 0.5f },
        { "resonance", "Resonance", nullptr, 0.3f },
        { "mix", "Mix", nullptr, 1.0f },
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

// Setups: how the buttons behave. The buttons themselves always start off.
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
        auto add = [&]( const char* name, std::initializer_list<std::pair<Param, float>> changes ) {
            Preset p{ name, "Setups", defaultValues() };
            for( const auto& c : changes ) p.values[(size_t)c.first] = c.second;
            v.push_back( std::move( p ) );
        };
        add( "Beat Tricks", {} );
        add( "Trap Rolls", { { RepeatSize, 3 }, { RepeatPitch, PitchRise }, { GateRate, 2 } } );
        add( "Falling Stutter", { { RepeatSize, 2 }, { RepeatPitch, PitchFall } } );
        add( "Triplet Chops", { { RepeatSize, 4 }, { GateRate, 3 } } );
        add( "Long Stop", { { StopLength, 4 }, { ReverseSize, 3 } } );
        add( "Quick Stop", { { StopLength, 0 }, { StopRelease, ReleaseInstant }, { ReverseSize, 0 } } );
        add( "Squelch Sweep", { { Resonance, 0.75f } } );
        return v;
    }();
    return list;
}

inline std::string valueText( int p, float v )
{
    const auto& info = paramInfo( p );
    if( info.choices ) return info.choice( (int)std::lround( v ) );
    char buf[32];
    if( p == Sweep )
    {
        const double d = v - 0.5;
        if( std::fabs( d ) < 0.02 ) std::snprintf( buf, sizeof buf, "off" );
        else std::snprintf( buf, sizeof buf, d < 0 ? "Low %d" : "High %d", (int)std::lround( std::fabs( d ) * 200.0 ) );
        return buf;
    }
    std::snprintf( buf, sizeof buf, "%d", (int)std::lround( v * 100.0f ) );
    return buf;
}

class Engine
{
public:
    // The MIDI notes that hold each button (any channel): pads 1-4 on a small keyboard (36-39),
    // and C3..D#3 (60-63) on a keyboard.
    static int buttonForNote( int note )
    {
        if( note >= 36 && note <= 39 ) return note - 36;
        if( note >= 60 && note <= 63 ) return note - 60;
        return -1;
    }

    void prepare( double sampleRate )
    {
        sr = sampleRate > 1000.0 ? sampleRate : 48000.0;
        gateCoef = 1.0 - std::exp( -1.0 / ( 0.0015 * sr ) );
        size = (int)( sr * 12.0 ); // 1 bar at 20 bpm
        for( auto& h : hist ) h.assign( (size_t)size, 0.f );
        reset();
    }

    void reset()
    {
        for( auto& h : hist ) std::fill( h.begin(), h.end(), 0.f );
        w = 0;
        src = prevSrc = SrcLive;
        xf = 1.0;
        stopActive = repActive = revActive = false;
        gateEnv = 1.0;
        for( auto& f : filt ) f = {};
        sweepNow = 0.5;
        freeBeats = 0;
    }

    void  setParam( int p, float v ) { if( p >= 0 && p < NumParams ) values[(size_t)p] = v; }
    float getParam( int p ) const { return values[(size_t)p]; }
    void  setValues( const Values& v ) { values = v; }

    void setTempo( double newBpm, double ppq, bool playing )
    {
        bpm = newBpm > 20.0 ? std::min( newBpm, 300.0 ) : 120.0;
        hostPpq = ppq;
        hostPlaying = playing;
    }

    // Process in place. L and R may be the same buffer (mono).
    void process( float* L, float* R, int n )
    {
        const double spb = 60.0 / bpm * sr; // samples per beat
        if( hostPlaying ) freeBeats = hostPpq;

        // which source is on: Stop beats Repeat beats Reverse
        const bool wantStop = values[StopOn] > 0.5f, wantRep = values[RepeatOn] > 0.5f, wantRev = values[ReverseOn] > 0.5f;
        if( wantStop && !stopActive ) startStop( spb );
        if( !wantStop && stopActive ) releaseStop();
        if( wantRep && !repActive ) startRepeat( spb );
        if( !wantRep ) repActive = false;
        if( wantRev && !revActive ) startReverse( spb );
        if( !wantRev ) revActive = false;

        int want = SrcLive;
        if( stopActive || spinning ) want = SrcStop;
        else if( repActive ) want = SrcRepeat;
        else if( revActive ) want = SrcReverse;
        if( want != src )
        {
            prevSrc = src;
            src     = want;
            xf      = 0.0;
        }
        const double xfStep = 1.0 / ( 0.006 * sr );

        const bool   gateOn  = values[GateOn] > 0.5f;
        const double gateLen = kGateBeats[std::clamp( (int)std::lround( values[GateRate] ), 0, 3 )];
        const double sweepTarget = values[Sweep];
        const double res = values[Resonance];
        const double mix = values[Mix];

        for( int i = 0; i < n; ++i )
        {
            const float inL = L[i], inR = R ? R[i] : inL;
            hist[0][(size_t)w] = inL;
            hist[1][(size_t)w] = inR;

            double o[2];
            sourceOut( src, o, spb );
            if( xf < 1.0 )
            {
                double p[2];
                sourceOut( prevSrc, p, spb );
                const double a = 0.5 - 0.5 * std::cos( M_PI * xf );
                o[0] = p[0] + ( o[0] - p[0] ) * a;
                o[1] = p[1] + ( o[1] - p[1] ) * a;
                xf += xfStep;
            }
            advance( spb );

            // gate: on/off in time, 2 ms edges
            const double beat = freeBeats;
            freeBeats += 1.0 / spb;
            double gTarget = 1.0;
            if( gateOn ) gTarget = std::fmod( beat, gateLen ) < gateLen * 0.5 ? 1.0 : 0.0;
            gateEnv += ( gTarget - gateEnv ) * gateCoef;
            o[0] *= gateEnv;
            o[1] *= gateEnv;

            // sweep filter, faded in away from the centre
            sweepNow += ( sweepTarget - sweepNow ) * 0.0015;
            const double d = sweepNow - 0.5;
            if( std::fabs( d ) > 0.004 )
            {
                const double amt = std::min( 1.0, ( std::fabs( d ) - 0.004 ) * 25.0 );
                double fc;
                if( d < 0 ) fc = 20000.0 * std::pow( 120.0 / 20000.0, std::min( 1.0, -d * 2.0 ) ); // 20 kHz -> 120 Hz
                else fc = 20.0 * std::pow( 8000.0 / 20.0, std::min( 1.0, d * 2.0 ) );               // 20 Hz -> 8 kHz
                fc = std::min( fc, sr * 0.45 );
                const double g = std::tan( M_PI * fc / sr ), k = 2.0 - 1.85 * res;
                for( int c = 0; c < 2; ++c )
                {
                    const double y = filt[c].tick( o[c], g, k, d > 0 );
                    o[c] += ( y - o[c] ) * amt;
                }
            }

            w = ( w + 1 ) % size;
            const double outL = inL + ( o[0] - inL ) * mix, outR = inR + ( o[1] - inR ) * mix;
            L[i] = (float)outL;
            if( R ) R[i] = (float)outR;
        }
    }

    bool anyHeld() const { return stopActive || repActive || revActive || values[GateOn] > 0.5f; }

private:
    enum Sources { SrcLive = 0, SrcStop, SrcRepeat, SrcReverse };

    struct Svf
    {
        double ic1 = 0, ic2 = 0;
        double tick( double x, double g, double k, bool high )
        {
            const double a1 = 1.0 / ( 1.0 + g * ( g + k ) );
            const double v3 = x - ic2;
            const double v1 = a1 * ic1 + g * a1 * v3;
            const double v2 = ic2 + g * v1;
            ic1             = 2.0 * v1 - ic1;
            ic2             = 2.0 * v2 - ic2;
            return high ? x - k * v1 - v2 : v2;
        }
    };

    double read( int c, double pos ) const
    {
        // cubic read from the history at a fractional position
        while( pos < 0 ) pos += size;
        const int    i0 = (int)pos;
        const double f  = pos - i0;
        auto at = [&]( int k ) { return (double)hist[c][(size_t)( ( i0 + k + size ) % size )]; };
        const double xm = at( -1 ), x0 = at( 0 ), x1 = at( 1 ), x2 = at( 2 );
        const double a = ( 3.0 * ( x0 - x1 ) - xm + x2 ) * 0.5, b = 2.0 * x1 + xm - ( 5.0 * x0 + x2 ) * 0.5,
                     cc = ( x1 - xm ) * 0.5;
        return ( ( a * f + b ) * f + cc ) * f + x0;
    }

    // ---- STOP ----
    void startStop( double spb )
    {
        stopActive = true;
        spinning   = false;
        stopRate   = 1.0;
        stopPos    = w;
        stopT      = 0.0;
        stopLen    = kStopBeats[std::clamp( (int)std::lround( values[StopLength] ), 0, 4 )] * spb;
    }
    void releaseStop()
    {
        stopActive = false;
        // spin back up: the tape speeds up again, then we fade back to live
        spinning = (int)std::lround( values[StopRelease] ) == ReleaseSpinUp && stopRate < 0.98;
        spinT    = 0.0;
        spinFrom = stopRate;
    }

    // ---- REPEAT ----
    void startRepeat( double spb )
    {
        repActive = true;
        repLen    = std::max( 64.0, kRepeatBeats[std::clamp( (int)std::lround( values[RepeatSize] ), 0, 5 )] * spb );
        repStart  = w;
        repPos    = 0.0;
        repCount  = 0;
        repRate   = 1.0;
    }

    // ---- REVERSE ----
    void startReverse( double spb )
    {
        revActive = true;
        revLen    = kReverseBeats[std::clamp( (int)std::lround( values[ReverseSize] ), 0, 3 )] * spb;
        revStart  = w;
        revPos    = 0.0;
    }

    // a short fade at both ends of a loop slice, so the joins don't click
    double edge( double pos, double len ) const
    {
        const double e = std::min( 0.003 * sr, len * 0.25 );
        if( pos < e ) return pos / e;
        if( pos > len - e ) return std::max( 0.0, ( len - pos ) / e );
        return 1.0;
    }

    void sourceOut( int s, double* o, double ) const
    {
        switch( s )
        {
            case SrcStop:
            {
                const double vol = std::min( 1.0, stopRate * 6.0 ); // fades out as it grinds to a halt
                o[0] = read( 0, stopPos ) * vol;
                o[1] = read( 1, stopPos ) * vol;
                return;
            }
            case SrcRepeat:
            {
                if( repCount == 0 ) // the first pass is live while it records (faded at its end)
                {
                    const double g = std::min( 1.0, ( repLen - repPos ) / std::min( 0.003 * sr, repLen * 0.25 ) );
                    o[0] = hist[0][(size_t)w] * g;
                    o[1] = hist[1][(size_t)w] * g;
                    return;
                }
                const double g = edge( repPos, repLen );
                o[0] = read( 0, repStart + repPos ) * g;
                o[1] = read( 1, repStart + repPos ) * g;
                return;
            }
            case SrcReverse:
            {
                const double g = edge( revPos, revLen );
                o[0] = read( 0, revStart - 1.0 - revPos ) * g;
                o[1] = read( 1, revStart - 1.0 - revPos ) * g;
                return;
            }
            default:
                o[0] = hist[0][(size_t)w];
                o[1] = hist[1][(size_t)w];
                return;
        }
    }

    void advance( double )
    {
        if( stopActive )
        {
            stopT += 1.0;
            const double t = std::min( 1.0, stopT / stopLen );
            stopRate = std::pow( 1.0 - t, 1.6 ); // slows like a platter losing power
            stopPos += stopRate;
        }
        else if( spinning )
        {
            spinT += 1.0;
            const double t = std::min( 1.0, spinT / ( 0.18 * sr ) );
            stopRate = spinFrom + ( 1.0 - spinFrom ) * t * t;
            stopPos += stopRate;
            if( t >= 1.0 ) spinning = false; // then the crossfade takes us back to live
        }
        else stopPos += stopRate; // keeps moving while it fades out (no frozen sample)
        // the slices keep moving while they fade out too
        {
            repPos += repCount == 0 ? 1.0 : repRate;
            if( repPos >= repLen )
            {
                repPos -= repLen;
                if( repCount > 0 ) repPos = 0.0;
                ++repCount;
                const int pm = (int)std::lround( values[RepeatPitch] );
                if( pm == PitchFall ) repRate = std::max( 0.25, repRate * 0.9439 );     // down a semitone each time
                else if( pm == PitchRise ) repRate = std::min( 4.0, repRate * 1.0595 ); // up a semitone
                else repRate = 1.0;
            }
        }
        {
            revPos += 1.0;
            if( revPos >= revLen ) revPos = 0.0;
        }
    }

    Values values = defaultValues();
    double sr = 48000.0, bpm = 120.0, hostPpq = 0.0, freeBeats = 0.0;
    bool   hostPlaying = false;
    std::array<std::vector<float>, 2> hist;
    int    size = 1, w = 0;

    int    src = SrcLive, prevSrc = SrcLive;
    double xf = 1.0;

    bool   stopActive = false, spinning = false;
    double stopRate = 1.0, stopPos = 0, stopT = 0, stopLen = 1, spinT = 0, spinFrom = 0;

    bool   repActive = false;
    double repLen = 1, repPos = 0, repRate = 1.0;
    int    repStart = 0, repCount = 0;

    bool   revActive = false;
    double revLen = 1, revPos = 0;
    int    revStart = 0;

    double gateEnv = 1.0, gateCoef = 0.02;
    Svf    filt[2];
    double sweepNow = 0.5;
};

} // namespace openbeat::beatfx
