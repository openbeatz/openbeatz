// OB Amp (guitar / bass tube amps) and OB Mic Pre (mic preamps) as MPC plugins.
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// Made for the MPC's input: put one on Input FX (Monitor On, Rec Input Effects On) and play through it;
// what you hear is what goes into the pad. Also fine as Knob FX on a sample (a dry DI take re-amped).
#pragma once

#include "RowPlugin.h"

#include "obloops/amp/AmpEngine.h"
#include "obloops/amp/PreampEngine.h"
#include "obloops/effects.h"

#include <array>

namespace obfx
{
    // One signal from the MPC's two inputs: a guitar in one jack comes through at its level, the same
    // signal on both is not doubled, and one side wired upside down is flipped rather than cancelling.
    struct MonoFromStereo
    {
        void prepare( double sr ) { k = 1.f - std::exp( -1.f / float( 0.2 * sr ) ); }
        float process( float l, float r )
        {
            el += ( std::fabs( l ) - el ) * k, er += ( std::fabs( r ) - er ) * k;
            cross += ( l * r - cross ) * k;
            if( flip > 0.f ? cross < -0.5f * el * er : cross > 0.5f * el * er ) flip = -flip;
            const float hi = std::max( el, er ), lo = std::min( el, er );
            const float g  = hi > 1e-7f ? 1.f / ( 1.f + lo / hi ) : 0.5f;
            return ( l + flip * r ) * g;
        }
        float el = 0, er = 0, cross = 0, flip = 1.f, k = 0.0001f;
    };

    // Live input safety: untouched below -1 dBFS, rounds off above so a hard pick or a shout never
    // crackles into the sample.
    inline float safety( float x )
    {
        const float a = std::fabs( x );
        if( a <= 0.89f ) return x;
        return std::copysign( 0.89f + 0.11f * std::tanh( ( a - 0.89f ) / 0.11f ), x );
    }

    inline mpc::PluginInfo ampInfo( const char* name, int32_t uid, int version, int latency )
    {
        mpc::PluginInfo i;
        i.name = name, i.vendor = "OpenBeatz", i.uniqueId = uid, i.version = version;
        i.isInstrument = false, i.numInputs = 2, i.numOutputs = 2;
        i.tailSamples    = 48000 * 4;
        i.latencySamples = latency;
        return i;
    }

    // ---------------------------------------------------------------- OB Amp
    class AmpPlugin : public RowPlugin
    {
    public:
        enum S { Type = 0, Gain, Bass, Mid, Treble, Level, Reverb, Trem, Speed, Input, Cab, Gate, Comp, Drive, Wah, Mix };
        static constexpr int Chunk = 256;

        AmpPlugin() : RowPlugin( ampInfo( "OB Amp", MPC_FOURCC( 'O', 'b', 'A', 'm' ), 1000, 0 ) )
        {
            using namespace mpc;
            addFixed( { { "Amp", { Gain, Reverb, Level } },
                        { "Tone", { Bass, Mid, Treble } },
                        { "Trem + gate", { Trem, Speed, Gate } },
                        { "Pedals", { Comp, Drive, Wah } },
                        { "Setup", { Type, Cab, Input } },
                        { "Mix", { Mix, -1, -1 } } },
                      presetList() );
            std::vector<std::string> types, cabs;
            for( int m = 0; m < obzamp::NumAmpModels; ++m ) types.push_back( obzamp::ampName( m ) );
            for( int c = 0; c < obzamp::NumCabinets; ++c ) cabs.push_back( obzamp::cabName( c ) );
            addStored( choiceParam( "type", "Amp", types, 0 ), "Amp" );
            addStored( floatParam( "gain", "Gain", 0, 100, 35, "", 0 ), "Gain" );
            addStored( floatParam( "bass", "Bass", 0, 100, 50, "", 0 ), "Bass" );
            addStored( floatParam( "mid", "Mid", 0, 100, 50, "", 0 ), "Mid" );
            addStored( floatParam( "treble", "Treble", 0, 100, 50, "", 0 ), "Treb" );
            addStored( floatParam( "level", "Level", 0, 100, 50, "", 0 ), "Lvl" );
            addStored( floatParam( "reverb", "Spring", 0, 100, 25, "", 0 ), "Verb" );
            addStored( floatParam( "trem", "Trem", 0, 100, 0, "", 0 ), "Trem" );
            addStored( floatParam( "speed", "Trem Speed", 0, 100, 40, "", 0 ), "Speed" );
            addStored( floatParam( "input", "Input", -12, 24, 6, "dB", 0 ), "In" );
            addStored( choiceParam( "cab", "Cabinet", cabs, obzamp::defaultCab( 0 ) ), "Cab" );
            addStored( floatParam( "gate", "Gate", 0, 100, 0, "", 0 ), "Gate" );
            addStored( floatParam( "comp", "Comp", 0, 100, 0, "", 0 ), "Comp" );
            addStored( floatParam( "drive", "Drive Pedal", 0, 100, 0, "", 0 ), "Pedal" );
            addStored( floatParam( "wah", "Auto-wah", 0, 100, 0, "", 0 ), "Wah" );
            addStored( floatParam( "mix", "Mix", 0, 100, 100, "%", 0 ), "Mix" );
            finish();
        }

        static std::vector<Preset> presetList()
        {
            using obzamp::BassAmp;
            using obzamp::Clean;
            using obzamp::Drive;
            using obzamp::Warm;
            auto P = []( const char* n, int type, std::vector<std::pair<int, float>> v ) {
                v.insert( v.begin(), { Type, (float)type } );
                v.push_back( { Cab, (float)obzamp::defaultCab( type ) } );
                return Preset{ n, v };
            };
            return { P( "Clean", Clean, {} ),
                     P( "Clean Neo Soul", Clean, { { Gain, 28 }, { Treble, 42 }, { Reverb, 30 }, { Comp, 35 } } ),
                     P( "Clean Pushed", Clean, { { Gain, 62 }, { Reverb, 20 } } ),
                     P( "Surf Spring", Clean, { { Gain, 40 }, { Reverb, 75 }, { Treble, 60 } } ),
                     P( "Vintage Trem", Clean, { { Gain, 38 }, { Reverb, 35 }, { Trem, 55 }, { Speed, 45 } } ),
                     P( "Funk Wah", Clean, { { Gain, 30 }, { Wah, 65 }, { Comp, 50 }, { Reverb, 10 } } ),
                     P( "Warm", Warm, { { Gain, 40 } } ),
                     P( "Warm Cranked", Warm, { { Gain, 78 }, { Reverb, 15 } } ),
                     P( "Blues Lead", Warm, { { Gain, 65 }, { Drive, 40 }, { Mid, 60 }, { Reverb, 20 } } ),
                     P( "Drive", Drive, { { Gain, 55 }, { Reverb, 10 } } ),
                     P( "Drive Lead", Drive, { { Gain, 75 }, { Drive, 45 }, { Gate, 25 }, { Mid, 62 } } ),
                     P( "Rock Rhythm", Drive, { { Gain, 65 }, { Gate, 30 }, { Bass, 55 }, { Reverb, 0 } } ),
                     P( "Bass", BassAmp, { { Gain, 30 }, { Reverb, 0 } } ),
                     P( "Bass Growl", BassAmp, { { Gain, 68 }, { Mid, 62 }, { Reverb, 0 } } ),
                     P( "Bass Round", BassAmp, { { Gain, 25 }, { Treble, 30 }, { Comp, 45 }, { Reverb, 0 } } ) };
        }

        void storedChanged( int s ) override
        {
            // a new amp brings its own speaker (pick another on the Setup row afterwards)
            if( s == Type && stInt( Type ) != lastType )
            {
                lastType = stInt( Type );
                set( kFirst + Cab, (float)obzamp::defaultCab( lastType ) );
            }
        }

        std::string storedText( int s, float plain ) override
        {
            char b[24];
            switch( s )
            {
                case Type: return obzamp::ampName( (int)std::lround( plain ) );
                case Cab: return obzamp::cabName( (int)std::lround( plain ) );
                case Input: std::snprintf( b, sizeof b, "%+.0f dB", (double)plain ); return b;
                case Level: std::snprintf( b, sizeof b, "%+.1f dB", ( plain - 50.f ) * 0.24 ); return b;
                case Bass:
                case Mid:
                case Treble:
                    if( std::fabs( plain - 50.f ) < 1.f ) return "Flat";
                    std::snprintf( b, sizeof b, "%+d", (int)std::lround( plain - 50.f ) );
                    return b;
                case Gate:
                case Comp:
                case Drive:
                case Wah:
                case Reverb:
                case Trem:
                    if( plain < 0.5f ) return "Off";
                    [[fallthrough]];
                default: std::snprintf( b, sizeof b, "%d", (int)std::lround( plain ) ); return b;
                case Mix: std::snprintf( b, sizeof b, "%d%%", (int)std::lround( plain ) ); return b;
            }
        }

        void prepare( double sampleRate, int ) override
        {
            amp.prepare( sampleRate, Chunk );
            mono.prepare( sampleRate );
        }
        void reset() override { amp.reset(); }

        void process( mpc::ProcessContext& ctx ) override
        {
            obzamp::AmpSettings s;
            s.model  = std::clamp( stInt( Type ), 0, obzamp::NumAmpModels - 1 );
            s.cab    = std::clamp( stInt( Cab ), 0, obzamp::NumCabinets - 1 );
            s.gain   = st( Gain ) * 0.01f, s.level = st( Level ) * 0.01f;
            s.trimDb = st( Input );
            s.springOn = st( Reverb ) > 0.5f, s.spring = st( Reverb ) * 0.008f; // full = the amp's own 8 (a 10 is surf only)
            s.eq = true, s.bass = st( Bass ) * 0.01f, s.mid = st( Mid ) * 0.01f, s.treble = st( Treble ) * 0.01f;
            s.trem = st( Trem ) * 0.01f, s.tremRate = st( Speed ) * 0.01f;
            s.gateOn = st( Gate ) > 0.5f, s.gate = st( Gate ) * 0.01f;
            s.compOn = st( Comp ) > 0.5f, s.comp = st( Comp ) * 0.01f;
            s.driveOn = st( Drive ) > 0.5f, s.drive = st( Drive ) * 0.01f;
            s.wahOn = st( Wah ) > 0.5f, s.wah = st( Wah ) * 0.01f;
            const float* inL  = ctx.numInputs > 0 ? ctx.inputs[0] : nullptr;
            const float* inR  = ctx.numInputs > 1 ? ctx.inputs[1] : inL;
            float*       L    = ctx.outputs[0];
            float*       R    = ctx.numOutputs > 1 ? ctx.outputs[1] : nullptr;
            // the blackface is louder than the others at the same Gain: level them (about -21 dB RMS for a DI)
            static constexpr float modelTrim[] = { 0.66f, 1.f, 1.f, 1.f };
            const float  outG = outputGain() * modelTrim[s.model], wet = st( Mix ) * 0.01f;
            for( int done = 0; done < ctx.numFrames; done += Chunk )
            {
                const int n = std::min( Chunk, ctx.numFrames - done );
                for( int i = 0; i < n; ++i )
                {
                    dryL[(size_t)i] = inL ? inL[done + i] : 0.f, dryR[(size_t)i] = inR ? inR[done + i] : 0.f;
                    buf[(size_t)i]  = mono.process( dryL[(size_t)i], dryR[(size_t)i] );
                }
                amp.process( buf.data(), n, s );
                for( int i = 0; i < n; ++i )
                {
                    gain += ( outG - gain ) * 0.002f;
                    float x = buf[(size_t)i];
                    if( !std::isfinite( x ) ) { amp.reset(); x = 0.f; }
                    L[done + i] = safety( ( dryL[(size_t)i] * ( 1.f - wet ) + x * wet ) * gain );
                    if( R ) R[done + i] = safety( ( dryR[(size_t)i] * ( 1.f - wet ) + x * wet ) * gain );
                }
            }
        }

    private:
        obzamp::AmpEngine            amp;
        MonoFromStereo               mono;
        std::array<float, Chunk>     buf{}, dryL{}, dryR{};
        float                        gain{ 1.f };
        int                          lastType{ -1 };
    };

    // ---------------------------------------------------------------- OB Mic Pre
    class MicPrePlugin : public RowPlugin
    {
    public:
        enum S { Type = 0, Drive, Comp, Level, Body, Tone, Deess, Reverb, Size, Echo, EchoTime, LowCut, Input };
        static constexpr int Chunk = 256;

        MicPrePlugin() : RowPlugin( ampInfo( "OB Mic Pre", MPC_FOURCC( 'O', 'b', 'M', 'p' ), 1000, 0 ) )
        {
            using namespace mpc;
            addFixed( { { "Main", { Drive, Comp, Level } },
                        { "Tone", { Body, Tone, Deess } },
                        { "Space", { Reverb, Size, Echo } },
                        { "Setup", { Type, LowCut, EchoTime } },
                        { "Input", { Input, -1, -1 } } },
                      presetList() );
            std::vector<std::string> types = { "Valve", "British", "American", "Clean" };
            std::vector<std::string> times;
            for( auto* t : obloops::delay_list ) times.push_back( t );
            addStored( choiceParam( "type", "Preamp", types, 0 ), "Pre" );
            addStored( floatParam( "drive", "Drive", 0, 100, 30, "", 0 ), "Drive" );
            addStored( floatParam( "comp", "Comp", 0, 100, 35, "", 0 ), "Comp" );
            addStored( floatParam( "level", "Level", 0, 100, 50, "", 0 ), "Lvl" );
            addStored( floatParam( "body", "Body", 0, 100, 50, "", 0 ), "Body" );
            addStored( floatParam( "tone", "Tone", 0, 100, 50, "", 0 ), "Tone" );
            addStored( floatParam( "deess", "De-ess", 0, 100, 0, "", 0 ), "DeEss" );
            addStored( floatParam( "reverb", "Reverb", 0, 100, 0, "", 0 ), "Verb" );
            addStored( floatParam( "size", "Size", 0, 100, 50, "", 0 ), "Size" );
            addStored( floatParam( "echo", "Echo", 0, 100, 0, "", 0 ), "Echo" );
            addStored( choiceParam( "echotime", "Echo Time", times, 5 ), "Time" );
            addStored( boolParam( "lowcut", "Low Cut", true ), "LoCut" );
            addStored( floatParam( "input", "Input", -12, 24, 0, "dB", 0 ), "In" );
            finish();
        }

        static std::vector<Preset> presetList()
        {
            auto P = []( const char* n, int type, std::vector<std::pair<int, float>> v ) {
                v.insert( v.begin(), { Type, (float)type } );
                return Preset{ n, v };
            };
            return { P( "Valve Vocal", 0, {} ),
                     P( "Silky Console", 1, { { Drive, 35 }, { Comp, 40 }, { Tone, 55 } } ),
                     P( "Punchy Rap", 2, { { Drive, 40 }, { Comp, 60 }, { Deess, 35 }, { Body, 45 } } ),
                     P( "Clean and Open", 3, { { Drive, 10 }, { Comp, 20 } } ),
                     P( "Soul Vocal + Plate", 0, { { Drive, 35 }, { Comp, 45 }, { Deess, 30 }, { Reverb, 35 }, { Size, 55 } } ),
                     P( "Slap Echo", 1, { { Echo, 35 }, { EchoTime, 2 }, { Reverb, 10 } } ),
                     P( "Dub Vocal", 0, { { Echo, 45 }, { EchoTime, 5 }, { Reverb, 25 }, { Size, 70 } } ),
                     P( "Acoustic Guitar", 3, { { Drive, 15 }, { Comp, 30 }, { Body, 55 }, { Tone, 55 }, { Reverb, 20 }, { Size, 40 } } ),
                     P( "Gritty Mic", 2, { { Drive, 80 }, { Comp, 55 }, { Tone, 60 } } ) };
        }

        std::string storedText( int s, float plain ) override
        {
            char b[24];
            switch( s )
            {
                case Type: return std::array<const char*, 4>{ "Valve", "British", "American", "Clean" }[(size_t)std::clamp( (int)std::lround( plain ), 0, 3 )];
                case EchoTime: return obloops::delay_list[std::clamp( (int)std::lround( plain ), 0, 9 )];
                case LowCut: return plain > 0.5f ? "On" : "Off";
                case Input: std::snprintf( b, sizeof b, "%+.0f dB", (double)plain ); return b;
                case Level: std::snprintf( b, sizeof b, "%+.1f dB", ( plain - 50.f ) * 0.24 ); return b;
                case Comp:
                case Deess:
                case Reverb:
                case Echo:
                    if( plain < 0.5f ) return "Off";
                    [[fallthrough]];
                default: std::snprintf( b, sizeof b, "%d", (int)std::lround( plain ) ); return b;
            }
        }

        void prepare( double sampleRate, int ) override
        {
            sr = sampleRate;
            pre.prepare( sampleRate, Chunk );
            mono.prepare( sampleRate );
            verb.prepare( sampleRate ), verb.set_type( obloops::FxType::Reverb ), verb.set_send( true );
            echo.prepare( sampleRate ), echo.set_type( obloops::FxType::Delay ), echo.set_send( true );
            verb.set_knob( 1, 0.55f ), echo.set_knob( 1, 0.35f );
            verb.set_knob( 2, 0.f ), echo.set_knob( 2, 0.f );
            verb.settle(), echo.settle();
        }
        void reset() override { pre.reset(); }

        void process( mpc::ProcessContext& ctx ) override
        {
            obzamp::PreampSettings s;
            s.type  = std::clamp( stInt( Type ), 0, 3 );
            s.drive = st( Drive ) * 0.01f, s.level = st( Level ) * 0.01f, s.tone = st( Tone ) * 0.01f, s.body = st( Body ) * 0.01f;
            s.compOn = st( Comp ) > 0.5f, s.comp = st( Comp ) * 0.01f;
            s.deessOn = st( Deess ) > 0.5f, s.deess = st( Deess ) * 0.01f;
            s.lowCut  = st( LowCut ) > 0.5f;
            const double bpm = ctx.transport.tempoValid && ctx.transport.bpm > 20 ? ctx.transport.bpm : 90.0;
            echo.set_beat( 60.0 / bpm * sr );
            echo.set_knob( 0, obloops::fx_choice_at( obloops::fx_param( obloops::FxType::Delay, 0 ), stInt( EchoTime ) ) );
            verb.set_knob( 0, 0.3f + 0.6f * st( Size ) * 0.01f ), verb.set_knob( 2, 0.7f * st( Reverb ) * 0.01f );
            echo.set_knob( 2, 0.6f * st( Echo ) * 0.01f );
            const float  trim = std::pow( 10.f, st( Input ) / 20.f );
            const float* inL  = ctx.numInputs > 0 ? ctx.inputs[0] : nullptr;
            const float* inR  = ctx.numInputs > 1 ? ctx.inputs[1] : inL;
            float*       L    = ctx.outputs[0];
            float*       R    = ctx.numOutputs > 1 ? ctx.outputs[1] : nullptr;
            const float  outG = outputGain();
            for( int done = 0; done < ctx.numFrames; done += Chunk )
            {
                const int n = std::min( Chunk, ctx.numFrames - done );
                for( int i = 0; i < n; ++i ) buf[(size_t)i] = trim * mono.process( inL ? inL[done + i] : 0.f, inR ? inR[done + i] : 0.f );
                pre.process( buf.data(), n, s );
                for( int i = 0; i < n; ++i )
                {
                    float l = buf[(size_t)i];
                    if( !std::isfinite( l ) ) { pre.reset(); l = 0.f; }
                    float r = l;
                    echo.process( l, r ), verb.process( l, r );
                    gain += ( outG - gain ) * 0.002f;
                    L[done + i] = safety( l * gain );
                    if( R ) R[done + i] = safety( r * gain );
                }
            }
        }

    private:
        obzamp::PreampEngine     pre;
        MonoFromStereo           mono;
        obloops::FxSlot          verb, echo;
        std::array<float, Chunk> buf{};
        double                   sr{ 48000 };
        float                    gain{ 1.f };
    };
} // namespace obfx
