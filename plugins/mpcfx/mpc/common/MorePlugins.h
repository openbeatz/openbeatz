// OB Beat FX (stop / repeat / reverse / gate played from the knobs) and OB Rack (four effects in a chain).
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "FxSlotPlugin.h"

#include "obloops/instruments/beatfx/BeatFxEngine.h"

namespace obfx
{
    // ---------------------------------------------------------------- OB Beat FX
    // The effects get no MIDI on the MPC Sample, so the hold buttons are knobs: turn Stop past half way and
    // the beat stops, turn it back and it spins up; Repeat picks its size as you turn it up (Off at the bottom).
    class BeatFxPlugin : public RowPlugin
    {
    public:
        enum S { Stop = 0, Repeat, Reverse, Gate, Sweep, Reso, StopLen, LetGo, RepPitch, RevSize, Mix };

        BeatFxPlugin() : RowPlugin( ampInfo2() )
        {
            using namespace mpc;
            namespace bf = openbeat::beatfx;
            std::vector<Preset> pr;
            for( auto& p : bf::factoryPresets() )
                pr.push_back( { p.name,
                                { { StopLen, p.values[bf::StopLength] }, { LetGo, p.values[bf::StopRelease] },
                                  { RepPitch, p.values[bf::RepeatPitch] }, { RevSize, p.values[bf::ReverseSize] },
                                  { Reso, p.values[bf::Resonance] * 100.f } } } );
            addFixed( { { "Play", { Stop, Repeat, Reverse } },
                        { "Gate + sweep", { Gate, Sweep, Reso } },
                        { "Setup", { StopLen, LetGo, RepPitch } },
                        { "Reverse + mix", { RevSize, Mix, -1 } } },
                      pr );
            addStored( choiceParam( "stop", "Stop", { "Off", "STOP" }, 0 ), "Stop" );
            addStored( choiceParam( "repeat", "Repeat", { "Off", "1/4", "1/8", "1/16", "1/32", "1/8T", "1/16T" }, 0 ), "Rep" );
            addStored( choiceParam( "reverse", "Reverse", { "Off", "REV" }, 0 ), "Rev" );
            addStored( choiceParam( "gate", "Gate", { "Off", "1/8", "1/16", "1/32", "1/16T" }, 0 ), "Gate" );
            addStored( floatParam( "sweep", "Sweep", 0, 100, 50, "", 0 ), "Swp" );
            addStored( floatParam( "reso", "Resonance", 0, 100, 30, "", 0 ), "Reso" );
            addStored( choiceParam( "stoplen", "Stop Length", { "1/4", "1/2", "1 beat", "2 beats", "1 bar" }, 2 ), "Len" );
            addStored( choiceParam( "letgo", "Let Go", { "Spin up", "Instant" }, 0 ), "LetGo" );
            addStored( choiceParam( "reppitch", "Repeat Pitch", { "Flat", "Fall", "Rise" }, 0 ), "Pitch" );
            addStored( choiceParam( "revsize", "Reverse Size", { "1/2 beat", "1 beat", "2 beats", "1 bar" }, 1 ), "RevSz" );
            addStored( floatParam( "mix", "Mix", 0, 100, 100, "%", 0 ), "Mix" );
            finish();
        }
        static mpc::PluginInfo ampInfo2()
        {
            mpc::PluginInfo i;
            i.name = "OB Beat FX", i.vendor = "OpenBeatz", i.uniqueId = MPC_FOURCC( 'O', 'b', 'B', 'x' ), i.version = 1000;
            i.isInstrument = false, i.numInputs = 2, i.numOutputs = 2, i.tailSamples = 48000;
            return i;
        }

        std::string storedText( int s, float plain ) override
        {
            if( s == Sweep )
            {
                const float d = plain - 50.f;
                if( std::fabs( d ) < 2.f ) return "Off";
                char b[16];
                std::snprintf( b, sizeof b, d < 0 ? "Low %d" : "High %d", (int)std::lround( std::fabs( d ) * 2.f ) );
                return b;
            }
            return RowPlugin::storedText( s, plain );
        }

        void prepare( double sampleRate, int ) override
        {
            fx.prepare( sampleRate );
            // the buttons never come back held from a saved project
            for( int s : { Stop, Repeat, Reverse, Gate } )
                if( stInt( s ) != 0 ) { set( kFirst + s, 0.f ); notifyHostParameterChanged( kFirst + s ); }
        }
        void reset() override { fx.reset(); }

        void process( mpc::ProcessContext& ctx ) override
        {
            namespace bf = openbeat::beatfx;
            const int rep = stInt( Repeat ), gate = stInt( Gate );
            fx.setParam( bf::StopOn, stInt( Stop ) > 0 ? 1.f : 0.f );
            fx.setParam( bf::RepeatOn, rep > 0 ? 1.f : 0.f );
            if( rep > 0 ) fx.setParam( bf::RepeatSize, (float)( rep - 1 ) );
            fx.setParam( bf::ReverseOn, stInt( Reverse ) > 0 ? 1.f : 0.f );
            fx.setParam( bf::GateOn, gate > 0 ? 1.f : 0.f );
            if( gate > 0 ) fx.setParam( bf::GateRate, (float)( gate - 1 ) );
            fx.setParam( bf::Sweep, st( Sweep ) * 0.01f ), fx.setParam( bf::Resonance, st( Reso ) * 0.01f );
            fx.setParam( bf::StopLength, (float)stInt( StopLen ) ), fx.setParam( bf::StopRelease, (float)stInt( LetGo ) );
            fx.setParam( bf::RepeatPitch, (float)stInt( RepPitch ) ), fx.setParam( bf::ReverseSize, (float)stInt( RevSize ) );
            fx.setParam( bf::Mix, st( Mix ) * 0.01f );
            const auto& t = ctx.transport;
            fx.setTempo( t.tempoValid ? t.bpm : 90.0, t.ppqValid ? t.ppqPos : 0.0, t.playing && t.ppqValid );
            float *L = ctx.outputs[0], *R = ctx.numOutputs > 1 ? ctx.outputs[1] : nullptr;
            const float* inL = ctx.numInputs > 0 ? ctx.inputs[0] : nullptr;
            const float* inR = ctx.numInputs > 1 ? ctx.inputs[1] : inL;
            for( int i = 0; i < ctx.numFrames; ++i )
            {
                const float l = inL ? inL[i] : 0.f, r = inR ? inR[i] : 0.f;
                L[i] = l;
                if( R ) R[i] = r;
            }
            fx.process( L, R, ctx.numFrames );
            const float outG = outputGain();
            for( int i = 0; i < ctx.numFrames; ++i )
            {
                gain += ( outG - gain ) * 0.002f;
                L[i] *= gain;
                if( R ) R[i] *= gain;
            }
        }

    private:
        openbeat::beatfx::Engine fx;
        float                    gain{ 1.f };
    };

    // ---------------------------------------------------------------- OB Rack
    // Four effect slots in a chain. The first rows pick the effect in each slot; then three rows per slot
    // reach all of its settings (the same rows as the single plugins). Presets are whole chains.
    class RackPlugin : public RowPlugin
    {
    public:
        static constexpr int Slots = 4, Knobs = obloops::FxKnobs;
        enum S { Type1 = 0, Type2, Type3, Type4, Mix, FirstKnob };
        static int knobIdx( int slot, int k ) { return FirstKnob + slot * Knobs + k; }

        static const std::vector<FxType>& list()
        {
            static const std::vector<FxType> l = [] {
                std::vector<FxType> v{ FxType::None };
                for( auto t : obloops::fx_all() ) v.push_back( t );
                return v;
            }();
            return l;
        }
        static int indexOf( FxType t )
        {
            const auto& l = list();
            for( size_t i = 0; i < l.size(); ++i )
                if( l[i] == t ) return (int)i;
            return 0;
        }

        RackPlugin() : RowPlugin( info() )
        {
            using namespace mpc;
            std::vector<Row> rows = { { "Chain 1-3", { Type1, Type2, Type3 } }, { "Slot 4 + mix", { Type4, Mix, -1 } } };
            static const char* rn[] = { "Main", "Row 2", "Row 3" };
            for( int s = 0; s < Slots; ++s )
                for( int r = 0; r < 3; ++r )
                    rows.push_back( { "Slot " + std::to_string( s + 1 ) + " " + rn[r], { knobIdx( s, r * 3 ), knobIdx( s, r * 3 + 1 ), knobIdx( s, r * 3 + 2 ) } } );
            addFixed( rows, presetList() );
            std::vector<std::string> names;
            for( auto t : list() ) names.push_back( obloops::fx_names[(size_t)t] );
            for( int s = 0; s < Slots; ++s )
            {
                const std::string id = "type" + std::to_string( s + 1 ), nm = "Slot " + std::to_string( s + 1 );
                addStored( choiceParam( id.c_str(), nm.c_str(), names, 0 ), "" );
            }
            addStored( floatParam( "mix", "Mix", 0, 100, 100, "%", 0 ), "Mix" );
            for( int s = 0; s < Slots; ++s )
                for( int k = 0; k < Knobs; ++k )
                {
                    const std::string id = "s" + std::to_string( s + 1 ) + "k" + std::to_string( k + 1 );
                    const std::string nm = std::to_string( s + 1 ) + " Knob " + std::to_string( k + 1 );
                    addStored( floatParam( id.c_str(), nm.c_str(), 0.f, 1.f, 0.f, "", 3 ), "" );
                }
            finish();
        }

        static mpc::PluginInfo info()
        {
            mpc::PluginInfo i;
            i.name = "OB Rack", i.vendor = "OpenBeatz", i.uniqueId = MPC_FOURCC( 'O', 'b', 'R', 'k' ), i.version = 1000;
            i.isInstrument = false, i.numInputs = 2, i.numOutputs = 2, i.tailSamples = 48000 * 12;
            return i;
        }

        struct Chain
        {
            const char*                                          name;
            std::array<FxType, Slots>                            types;
            std::vector<std::tuple<int, int, float>>             knobs; // slot, knob, value in its units
        };
        static std::vector<Preset> presetList()
        {
            using T = FxType;
            const std::vector<Chain> chains = {
                { "Empty", { T::None, T::None, T::None, T::None }, {} },
                { "Lofi Keys", { T::Tape, T::Lofi, T::Chorus, T::Reverb }, { { 1, 0, 14 }, { 1, 3, 8000 }, { 1, 5, 25 }, { 2, 2, 35 }, { 3, 2, 25 } } },
                { "Vocal Chain", { T::EQ, T::Glue, T::Delay, T::Reverb }, { { 0, 7, 100 }, { 0, 2, 2 }, { 1, 0, 60 }, { 1, 3, 4 }, { 2, 2, 18 }, { 3, 0, 55 }, { 3, 2, 22 } } },
                { "Drum Bus", { T::Punch, T::Glue, T::Tape, T::Limit }, { { 0, 0, 60 }, { 1, 0, 45 }, { 1, 3, 3 }, { 2, 0, 30 }, { 3, 0, 4 } } },
                { "Guitar Ambience", { T::Chorus, T::Delay, T::Reverb, T::None }, { { 0, 2, 35 }, { 1, 2, 22 }, { 2, 0, 70 }, { 2, 2, 28 } } },
                { "Dub Siren", { T::Filter, T::Delay, T::Reverb, T::None }, { { 0, 0, 0.3f }, { 0, 1, 55 }, { 1, 1, 72 }, { 1, 2, 38 }, { 1, 6, 30 }, { 2, 0, 80 }, { 2, 2, 25 } } },
                { "Boom Bap Grit", { T::Drive, T::Lofi, T::Glue, T::None }, { { 0, 0, 25 }, { 0, 2, 45 }, { 0, 3, 1 }, { 1, 0, 12 }, { 1, 1, 30 }, { 2, 0, 55 } } },
                { "Neo Soul Keys", { T::Tremolo, T::Chorus, T::Tape, T::Reverb }, { { 0, 0, 5 }, { 0, 1, 35 }, { 1, 2, 30 }, { 2, 0, 25 }, { 3, 0, 50 }, { 3, 2, 22 } } },
                { "Bass Funk", { T::EnvFilter, T::Drive, T::Glue, T::None }, { { 0, 0, 60 }, { 0, 5, 1 }, { 1, 0, 30 }, { 1, 5, 60 }, { 2, 0, 55 } } },
                { "Space Pad", { T::Phaser, T::Delay, T::Reverb, T::Width }, { { 0, 0, 0.15f }, { 1, 0, 9 }, { 1, 1, 55 }, { 1, 2, 25 }, { 2, 0, 95 }, { 2, 2, 45 }, { 3, 0, 160 } } },
                { "Master Polish", { T::EQ, T::Glue, T::Width, T::Limit }, { { 0, 0, 1.5f }, { 0, 2, 1.5f }, { 1, 0, 30 }, { 1, 3, 2 }, { 2, 0, 120 }, { 2, 1, 100 }, { 3, 0, 3 } } },
                { "Old Radio", { T::EQ, T::Drive, T::Lofi, T::None }, { { 0, 7, 400 }, { 0, 8, 3500 }, { 1, 0, 45 }, { 2, 3, 4000 }, { 2, 8, 100 }, { 2, 4, 10 } } },
            };
            std::vector<Preset> out;
            for( auto& c : chains )
            {
                Preset p{ c.name, {} };
                for( int s = 0; s < Slots; ++s )
                {
                    p.values.push_back( { Type1 + s, (float)indexOf( c.types[(size_t)s] ) } );
                    for( int k = 0; k < Knobs; ++k ) p.values.push_back( { knobIdx( s, k ), obloops::fx_default( c.types[(size_t)s], k ) } );
                }
                for( auto& [s, k, v] : c.knobs ) p.values.push_back( { knobIdx( s, k ), knobFor( c.types[(size_t)s], k, v ) } );
                out.push_back( std::move( p ) );
            }
            return out;
        }

        FxType typeOf( int slot ) const
        {
            const int i = std::clamp( stInt( Type1 + slot ), 0, (int)list().size() - 1 );
            return list()[(size_t)i];
        }

        void storedChanged( int s ) override
        {
            // a new effect in a slot starts from its own defaults
            if( s >= Type1 && s <= Type4 )
            {
                const int slot = s - Type1;
                const int t    = stInt( s );
                if( t != lastType[(size_t)slot] )
                {
                    lastType[(size_t)slot] = t;
                    for( int k = 0; k < Knobs; ++k ) set( kFirst + knobIdx( slot, k ), obloops::fx_default( typeOf( slot ), k ) );
                }
            }
        }

        std::string dialName( int s ) override
        {
            if( s >= Type1 && s <= Type4 ) return std::to_string( s - Type1 + 1 ) + ":";
            if( s >= FirstKnob )
            {
                const int slot = ( s - FirstKnob ) / Knobs, k = ( s - FirstKnob ) % Knobs;
                const FxType t = typeOf( slot );
                if( t == FxType::None || !obloops::fx_param( t, k ).name[0] ) return "";
                return shortName( obloops::fx_param( t, k ).name );
            }
            return RowPlugin::dialName( s );
        }
        std::string storedText( int s, float plain ) override
        {
            if( s >= FirstKnob )
            {
                const int slot = ( s - FirstKnob ) / Knobs, k = ( s - FirstKnob ) % Knobs;
                const FxType t = typeOf( slot );
                if( t == FxType::None ) return "(empty)";
                if( !obloops::fx_param( t, k ).name[0] ) return "-";
                return obloops::fx_value_text( t, k, plain );
            }
            return RowPlugin::storedText( s, plain );
        }

        void prepare( double sampleRate, int ) override
        {
            sr = sampleRate;
            for( auto& f : fx ) f.prepare( sampleRate ), f.set_clock( &clock );
            kick.prepare( sampleRate );
            cur.fill( FxType::Count );
            update();
            for( auto& f : fx ) f.settle();
        }
        void reset() override
        {
            for( auto& f : fx ) f.prepare( sr );
            cur.fill( FxType::Count );
            update();
        }

        void process( mpc::ProcessContext& ctx ) override
        {
            const double bpm = ctx.transport.tempoValid && ctx.transport.bpm > 20 ? ctx.transport.bpm : 90.0;
            for( auto& f : fx ) f.set_beat( 60.0 / bpm * sr );
            update();
            if( ctx.transport.playing && ctx.transport.ppqValid ) clock.pos = (int64_t)( ctx.transport.ppqPos * 60.0 / bpm * sr );
            const float* inL = ctx.numInputs > 0 ? ctx.inputs[0] : nullptr;
            const float* inR = ctx.numInputs > 1 ? ctx.inputs[1] : inL;
            float*       L   = ctx.outputs[0];
            float*       R   = ctx.numOutputs > 1 ? ctx.outputs[1] : nullptr;
            const float  outG = outputGain(), wet = st( Mix ) * 0.01f;
            bool         any = false;
            for( int s = 0; s < Slots; ++s ) any = any || cur[(size_t)s] != FxType::None;
            for( int i = 0; i < ctx.numFrames; ++i )
            {
                const float dl = inL ? inL[i] : 0.f, dr = inR ? inR[i] : dl;
                float       l = dl, r = dr;
                if( any )
                {
                    clock.kick = kick.process( l, r );
                    for( int s = 0; s < Slots; ++s )
                        if( cur[(size_t)s] != FxType::None ) fx[(size_t)s].process( l, r );
                }
                ++clock.pos;
                gain += ( outG - gain ) * 0.002f;
                L[i] = ( dl + ( l - dl ) * wet ) * gain;
                if( R ) R[i] = ( dr + ( r - dr ) * wet ) * gain;
            }
        }

    private:
        void update()
        {
            for( int s = 0; s < Slots; ++s )
            {
                const FxType t = typeOf( s );
                if( t != cur[(size_t)s] ) { fx[(size_t)s].set_type( t ); cur[(size_t)s] = t; }
                for( int k = 0; k < Knobs; ++k ) fx[(size_t)s].set_knob( k, st( knobIdx( s, k ) ) );
            }
        }

        std::array<obloops::FxSlot, Slots> fx;
        std::array<FxType, Slots>          cur{};
        std::array<int, Slots>             lastType{ { -1, -1, -1, -1 } };
        obloops::FxClock                   clock;
        KickFinder                         kick;
        double                             sr{ 48000 };
        float                              gain{ 1.f };
    };
} // namespace obfx
