// One OB effect (the OB Loops / OB Sampler effect set, engine/obloops/effects.h) as an MPC plugin.
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// Each effect has up to nine settings in three rows of three (the same rows OB Sampler shows), plus the
// fixed RowPlugin knobs: SHIFT+K1 Row, SHIFT+K2 Preset, SHIFT+K3 Output. A plugin is one line:
//
//     OBFX_SLOT_PLUGIN( OBDelay, Delay, "OB Delay", 'O', 'b', 'D', 'l' )
#pragma once

#include "RowPlugin.h"

#include "obloops/effects.h"

namespace obfx
{
    using obloops::FxParam;
    using obloops::FxType;
    using obloops::FxUnit;

    // the setting's knob value (0..1) for a value in its own units (Hz, ms, dB, %, a choice's index...)
    inline float knobFor( FxType t, int k, float v )
    {
        const FxParam& p = obloops::fx_param( t, k );
        switch( p.unit )
        {
            case FxUnit::Choice: return obloops::fx_choice_at( p, (int)v );
            case FxUnit::Sweep: return v;
            case FxUnit::Hz:
            case FxUnit::Ms:
            case FxUnit::Ratio:
                if( p.lo > 0 && !p.lin ) return std::clamp( std::log( v / p.lo ) / std::log( p.hi / p.lo ), 0.f, 1.f );
                [[fallthrough]];
            default: return std::clamp( ( v - p.lo ) / ( p.hi - p.lo ), 0.f, 1.f );
        }
    }

    // short names for the dials (about 5 letters, the value follows)
    inline const char* shortName( const char* n )
    {
        static const std::pair<const char*, const char*> map[] = {
            { "Feedback", "Fdbk" }, { "Env amount", "EnvAmt" }, { "Env speed", "EnvSpd" }, { "LFO depth", "LFOdep" }, { "Low cut", "LoCut" },
            { "High cut", "HiCut" }, { "Wobble", "Wobl" }, { "Pre-delay", "Pre" }, { "Diffusion", "Diff" }, { "Motion", "Motn" },
            { "Cutoff", "Cut" }, { "Crackle", "Crkl" }, { "Makeup", "Gain" }, { "SC low cut", "SCcut" }, { "Detect", "Det" },
            { "Release", "Rel" }, { "Attack", "Atk" }, { "Ceiling", "Ceil" }, { "Soft clip", "Clip" }, { "Warmth", "Warm" },
            { "Low freq", "LoF" }, { "Mid freq", "MidF" }, { "High freq", "HiF" }, { "Mid Q", "Q" }, { "Low split", "LoSpl" },
            { "High split", "HiSpl" }, { "Bass mono", "BasMono" }, { "Mono below", "Mono<" }, { "Spread", "Sprd" },
            { "Semitones", "Semi" }, { "Voice 2", "V2" }, { "Voice 2 lvl", "V2lvl" }, { "Voices", "Voices" }, { "Delay", "Dly" },
            { "Manual", "Man" }, { "Stages", "Stage" }, { "Centre", "Centre" }, { "Smooth", "Smth" }, { "Amount", "Amt" },
            { "Sense", "Sense" }, { "Range", "Range" }, { "Speed", "Speed" }, { "Depth", "Depth" },
        };
        for( auto& m : map )
            if( std::string( m.first ) == n ) return m.second;
        return n;
    }

    // presets: name + { setting, value in its own units }
    using KV = std::vector<std::pair<int, float>>;
    inline std::vector<std::pair<const char*, KV>> slotPresets( FxType t )
    {
        switch( t )
        {
            case FxType::Filter:
                return { { "Warm Low-pass", { { 0, 0.3f }, { 1, 30 } } },
                         { "Dark and Dirty", { { 0, 0.16f }, { 1, 20 }, { 2, 15 } } },
                         { "Thin High-pass", { { 0, 0.74f }, { 1, 25 } } },
                         { "Acid Squelch", { { 0, 0.22f }, { 1, 82 }, { 2, 18 }, { 3, 1 }, { 6, 70 }, { 7, 150 } } },
                         { "Wobble 1/4", { { 0, 0.3f }, { 1, 15 }, { 4, 4 }, { 5, 55 } } },
                         { "Wobble 1/8", { { 0, 0.3f }, { 1, 30 }, { 4, 6 }, { 5, 65 }, { 3, 1 } } },
                         { "Touch Wah", { { 0, 0.18f }, { 1, 62 }, { 6, 85 }, { 7, 110 } } },
                         { "Riser High-pass", { { 0, 0.6f }, { 1, 45 }, { 3, 1 } } } };
            case FxType::Delay:
                return { { "Dotted 1/8", {} },
                         { "Slapback", { { 0, 1 }, { 1, 12 }, { 2, 30 }, { 3, 2 }, { 5, 6000 } } },
                         { "Ping-pong 1/4", { { 0, 7 }, { 1, 45 }, { 2, 28 } } },
                         { "Dub Echo", { { 0, 5 }, { 1, 72 }, { 2, 35 }, { 4, 180 }, { 5, 2500 }, { 6, 30 }, { 7, 30 } } },
                         { "Tape Echo", { { 0, 7 }, { 1, 50 }, { 2, 30 }, { 3, 2 }, { 5, 3800 }, { 6, 45 }, { 7, 25 } } },
                         { "Wide 1/8", { { 0, 4 }, { 1, 35 }, { 2, 25 }, { 3, 1 } } },
                         { "Triplet Bounce", { { 0, 6 }, { 1, 40 }, { 2, 25 } } },
                         { "Long Wash 1/2", { { 0, 9 }, { 1, 65 }, { 2, 30 }, { 5, 3000 }, { 6, 20 } } } };
            case FxType::Reverb:
                return { { "Plate", { { 0, 55 }, { 1, 62 }, { 2, 30 }, { 3, 20 }, { 7, 80 } } },
                         { "Room", { { 0, 28 }, { 1, 50 }, { 2, 25 }, { 3, 8 } } },
                         { "Hall", { { 0, 75 }, { 1, 45 }, { 2, 30 }, { 3, 30 }, { 6, 40 } } },
                         { "Dark Chamber", { { 0, 45 }, { 1, 22 }, { 2, 30 }, { 3, 15 } } },
                         { "Big Cloud", { { 0, 96 }, { 1, 55 }, { 2, 45 }, { 6, 65 }, { 7, 90 } } },
                         { "Vocal (ducked)", { { 0, 60 }, { 1, 58 }, { 2, 32 }, { 3, 45 }, { 8, 60 } } },
                         { "Drum Space", { { 0, 35 }, { 1, 60 }, { 2, 20 }, { 4, 250 }, { 3, 5 } } } };
            case FxType::Lofi:
                return { { "SP Grit", { { 0, 12 }, { 1, 30 }, { 2, 100 }, { 3, 9000 } } },
                         { "Dusty Vinyl", { { 0, 14 }, { 1, 10 }, { 3, 6000 }, { 4, 18 }, { 5, 45 }, { 6, 15 } } },
                         { "Cassette", { { 0, 16 }, { 1, 0 }, { 3, 7000 }, { 4, 10 }, { 6, 40 }, { 7, 4 } } },
                         { "Crushed", { { 0, 6 }, { 1, 70 } } },
                         { "Old Radio", { { 0, 12 }, { 1, 20 }, { 3, 3000 }, { 4, 8 }, { 7, 8 }, { 8, 100 } } },
                         { "Worn Sampler", { { 0, 12 }, { 1, 45 }, { 3, 11000 }, { 6, 10 }, { 7, 4 } } } };
            case FxType::Drive:
                return { { "Tube Warm", { { 0, 30 } } },
                         { "Tape Saturation", { { 0, 40 }, { 3, 1 } } },
                         { "Fuzz", { { 0, 70 }, { 1, 60 }, { 2, 50 }, { 3, 2 } } },
                         { "Fold Synth", { { 0, 55 }, { 3, 3 } } },
                         { "Parallel Crunch", { { 0, 72 }, { 5, 45 } } },
                         { "Bass Grit", { { 0, 45 }, { 5, 60 }, { 7, 2 } } },
                         { "Warm Keys", { { 0, 25 }, { 1, 40 }, { 6, 30 } } } };
            case FxType::Glue:
                return { { "Glue Bus", { { 0, 40 }, { 1, 50 }, { 3, 2 } } },
                         { "Vocal", { { 0, 60 }, { 1, 60 }, { 3, 4 }, { 4, 6 }, { 7, 0.8f } } },
                         { "Drum Smash", { { 0, 88 }, { 1, 80 }, { 2, 6 }, { 3, 10 }, { 5, 50 } } },
                         { "Gentle", { { 0, 30 }, { 3, 1.5f }, { 4, 9 } } },
                         { "Bass Even", { { 0, 60 }, { 1, 40 }, { 3, 4 } } },
                         { "Keys Smooth", { { 0, 45 }, { 1, 35 }, { 3, 2.5f }, { 7, 1 } } } };
            case FxType::Duck:
                return { { "Pump 1/4", {} },
                         { "Pump 1/8", { { 0, 50 }, { 2, 2 } } },
                         { "Half-time Pump", { { 0, 70 }, { 2, 0 } } },
                         { "Kick Duck", { { 0, 70 }, { 2, 4 } } },
                         { "Lows Only 1/4", { { 0, 85 }, { 5, 1 } } },
                         { "Gate 1/16", { { 0, 90 }, { 1, 20 }, { 2, 3 }, { 3, 10 } } } };
            case FxType::Limit:
                return { { "Loud", { { 0, 6 }, { 2, -0.3f } } },
                         { "Gentle", { { 0, 2 }, { 2, -0.5f } } },
                         { "Brick Wall", { { 0, 9 }, { 2, -0.3f }, { 3, 50 } } },
                         { "Safety", { { 0, 0 }, { 2, -1 } } } };
            case FxType::EnvFilter:
                return { { "Funk Quack", { { 0, 60 }, { 1, 70 }, { 3, 70 }, { 4, 60 } } },
                         { "Slow Bloom", { { 0, 55 }, { 1, 55 }, { 4, 25 } } },
                         { "Bass Envelope", { { 0, 55 }, { 1, 50 }, { 3, 50 }, { 5, 1 } } },
                         { "Clav Wah", { { 0, 70 }, { 1, 80 }, { 3, 80 }, { 4, 75 } } },
                         { "Subtle Touch", { { 0, 40 }, { 1, 40 }, { 2, 60 } } } };
            case FxType::Punch:
                return { { "Smack", { { 0, 70 }, { 1, 30 } } },
                         { "Fat", { { 0, 40 }, { 1, 70 } } },
                         { "Crunch", { { 0, 55 }, { 1, 40 }, { 3, 70 } } },
                         { "Subtle", { { 0, 30 }, { 1, 20 }, { 3, 10 } } } };
            case FxType::Tape:
                return { { "Warm Tape", {} },
                         { "Hot Tape", { { 0, 70 }, { 3, 60 } } },
                         { "Wobbly", { { 1, 60 } } },
                         { "Old Reel", { { 0, 50 }, { 1, 40 }, { 3, 70 }, { 4, 30 } } },
                         { "Clean Glue", { { 0, 20 }, { 1, 5 } } } };
            case FxType::EQ:
                return { { "Flat", {} },
                         { "Warm", { { 0, 3 }, { 2, -2 } } },
                         { "Bright Vocal", { { 1, -2 }, { 4, 400 }, { 2, 3 }, { 7, 100 } } },
                         { "Scoop", { { 1, -4 }, { 4, 800 }, { 6, 0.8f } } },
                         { "Telephone", { { 1, 4 }, { 4, 1500 }, { 7, 400 }, { 8, 3000 } } },
                         { "Kick Weight", { { 0, 5 }, { 3, 60 } } },
                         { "Air", { { 2, 4 }, { 5, 12000 } } },
                         { "Mud Cut", { { 1, -4 }, { 4, 300 }, { 6, 1.5f } } } };
            case FxType::KillEQ:
                return { { "Flat", {} },
                         { "Kill Lows", { { 0, 0 } } },
                         { "Kill Mids", { { 1, 0 } } },
                         { "Kill Highs", { { 2, 0 } } },
                         { "Mids Only", { { 0, 0 }, { 2, 0 } } } };
            case FxType::Width:
                return { { "Wide", { { 0, 150 } } },
                         { "Extra Wide", { { 0, 200 }, { 1, 100 } } },
                         { "Mono", { { 0, 0 } } },
                         { "Mono Bass", { { 0, 100 }, { 1, 100 }, { 3, 150 } } },
                         { "Spread", { { 0, 100 }, { 4, 12 } } } };
            case FxType::Pitch:
                return { { "Octave Up", { { 0, 12 } } },
                         { "Octave Down", { { 0, -12 } } },
                         { "Fifth Harmony", { { 0, 0 }, { 4, 7 }, { 5, 60 } } },
                         { "Detune Double", { { 1, 12 }, { 2, 50 } } },
                         { "Sub Octave Blend", { { 0, -12 }, { 2, 50 } } },
                         { "Octaves Stack", { { 0, 12 }, { 4, -12 }, { 5, 70 }, { 2, 60 } } } };
            case FxType::Chorus:
                return { { "Classic", {} },
                         { "Lush 3 Voice", { { 3, 2 }, { 1, 60 } } },
                         { "Slow Wide", { { 0, 0.3f }, { 1, 50 } } },
                         { "Vibrato", { { 0, 5 }, { 1, 45 }, { 2, 100 } } },
                         { "Thick 80s", { { 3, 1 }, { 1, 70 }, { 7, 20 } } },
                         { "Dark Chorus", { { 6, 3500 }, { 1, 55 } } } };
            case FxType::Flanger:
                return { { "Jet", {} },
                         { "Slow Sweep", { { 0, 0.1f }, { 1, 80 } } },
                         { "Metallic", { { 2, 90 } } },
                         { "Negative", { { 2, -80 } } },
                         { "Subtle", { { 1, 40 }, { 2, 30 }, { 5, 35 } } } };
            case FxType::Phaser:
                return { { "Classic 4", {} },
                         { "Deep 8", { { 3, 2 }, { 1, 80 } } },
                         { "Slow Swirl", { { 0, 0.15f }, { 1, 75 } } },
                         { "Funk Phase", { { 0, 1.2f }, { 4, 50 } } },
                         { "12 Stage", { { 3, 3 }, { 4, 60 } } },
                         { "Wide Phase", { { 6, 100 } } } };
            case FxType::Tremolo:
                return { { "Soul Trem", { { 0, 5 }, { 1, 50 } } },
                         { "Chop 1/16", { { 0, 7 }, { 1, 90 }, { 2, 2 }, { 4, 10 } } },
                         { "Auto-pan", { { 0, 3 }, { 3, 100 } } },
                         { "Slow Swell", { { 0, 1 }, { 1, 40 }, { 2, 1 } } },
                         { "Helicopter", { { 0, 9 }, { 1, 100 }, { 2, 2 } } },
                         { "Vintage Amp", { { 0, 6 }, { 1, 45 }, { 2, 1 } } } };
            default: return {};
        }
    }

    // presets for a type, in knob values; "Default" (the effect's own defaults) is added at the end
    inline std::vector<Preset> presetsFor( FxType t )
    {
        std::vector<Preset> out;
        for( auto& [name, kv] : slotPresets( t ) )
        {
            Preset p{ name, {} };
            for( auto& [k, v] : kv ) p.values.push_back( { k, knobFor( t, k, v ) } );
            out.push_back( std::move( p ) );
        }
        out.push_back( { "Default", {} } );
        return out;
    }

    inline std::vector<Row> rowsFor( FxType t )
    {
        std::vector<Row> r;
        const int n = obloops::fx_param_count( t );
        for( int row = 0; row * 3 < n; ++row )
        {
            Row x{ obloops::fx_row_names[(size_t)t][(size_t)row], { -1, -1, -1 } };
            for( int d = 0; d < 3; ++d )
            {
                const int k = row * 3 + d;
                if( k < n && obloops::fx_param( t, k ).name[0] ) x.st[d] = k;
            }
            r.push_back( x );
        }
        return r;
    }

    // Finds a kick in the input (low band onset) for Duck's "Kick" rate: the MPC gives effects no pad hits.
    struct KickFinder
    {
        void prepare( double sr )
        {
            lp  = 1.f - std::exp( -2.f * 3.14159265f * 150.f / (float)sr );
            fa  = 1.f - std::exp( -1.f / (float)( 0.002 * sr ) );
            sa  = 1.f - std::exp( -1.f / (float)( 0.08 * sr ) );
            gap = (int)( 0.09 * sr );
        }
        bool process( float l, float r )
        {
            z += ( 0.5f * ( l + r ) - z ) * lp;
            const float a = std::fabs( z );
            fast += ( a - fast ) * fa, slow += ( a - slow ) * sa;
            if( wait > 0 ) { --wait; return false; }
            if( fast > 0.02f && fast > slow * 2.2f ) { wait = gap; return true; }
            return false;
        }
        float z = 0, fast = 0, slow = 0, lp = 0.02f, fa = 0.01f, sa = 0.001f;
        int   wait = 0, gap = 4000;
    };

    class SlotPlugin : public RowPlugin
    {
    public:
        SlotPlugin( FxType t, const char* name, int32_t uid, int version )
            : RowPlugin( makeInfo( name, uid, version, t ) ), type( t )
        {
            addFixed( rowsFor( t ), presetsFor( t ) );
            const int n = obloops::fx_param_count( t );
            for( int k = 0; k < n; ++k )
            {
                const FxParam& p = obloops::fx_param( t, k );
                const std::string id = "k" + std::to_string( k );
                addStored( mpc::floatParam( id.c_str(), p.name[0] ? p.name : "-", 0.f, 1.f, p.def, "", 3 ), shortName( p.name ) );
            }
            finish();
        }

        static mpc::PluginInfo makeInfo( const char* name, int32_t uid, int version, FxType t )
        {
            mpc::PluginInfo i;
            i.name = name, i.vendor = "OpenBeatz", i.uniqueId = uid, i.version = version;
            i.isInstrument = false, i.numInputs = 2, i.numOutputs = 2;
            i.tailSamples = ( t == FxType::Reverb || t == FxType::Delay ) ? 48000 * 12 : 48000 / 2;
            return i;
        }

        void prepare( double sampleRate, int ) override
        {
            sr = sampleRate;
            slot.prepare( sampleRate );
            slot.set_type( type );
            slot.set_clock( &clock );
            kick.prepare( sampleRate );
            pushKnobs();
            slot.settle();
        }
        void reset() override
        {
            slot.prepare( sr );
            slot.set_type( type );
            pushKnobs();
            slot.settle();
        }

        void process( mpc::ProcessContext& ctx ) override
        {
            const float* inL = ctx.numInputs > 0 ? ctx.inputs[0] : nullptr;
            const float* inR = ctx.numInputs > 1 ? ctx.inputs[1] : inL;
            float*       L   = ctx.outputs[0];
            float*       R   = ctx.numOutputs > 1 ? ctx.outputs[1] : nullptr;
            const double bpm = ctx.transport.tempoValid && ctx.transport.bpm > 20 ? ctx.transport.bpm : 90.0;
            slot.set_beat( 60.0 / bpm * sr );
            pushKnobs();
            // where the beat is, for Duck: the song position while playing, our own count when stopped
            if( ctx.transport.playing && ctx.transport.ppqValid ) clock.pos = (int64_t)( ctx.transport.ppqPos * 60.0 / bpm * sr );
            const float target = outputGain();
            for( int i = 0; i < ctx.numFrames; ++i )
            {
                float l = inL ? inL[i] : 0.f, r = inR ? inR[i] : l;
                clock.kick = kick.process( l, r );
                slot.process( l, r );
                ++clock.pos;
                gain += ( target - gain ) * 0.002f;
                L[i] = l * gain;
                if( R ) R[i] = r * gain;
            }
        }

        std::string storedText( int s, float plain ) override
        {
            if( type == FxType::Duck && s == 2 && obloops::fx_choice( obloops::fx_param( type, 2 ), plain ) == 4 ) return "Kick in";
            return obloops::fx_value_text( type, s, plain );
        }

    private:
        void pushKnobs()
        {
            for( int k = 0; k < numStored(); ++k ) slot.set_knob( k, st( k ) );
        }

        FxType            type;
        obloops::FxSlot   slot;
        obloops::FxClock  clock;
        KickFinder        kick;
        double            sr{ 48000 };
        float             gain{ 1.f };
    };
} // namespace obfx

#define OBFX_SLOT_PLUGIN( Class, Type, Name, a, b, c, d, Version )                                                      \
    class Class : public obfx::SlotPlugin                                                                                \
    {                                                                                                                    \
    public:                                                                                                              \
        Class() : obfx::SlotPlugin( obloops::FxType::Type, Name, MPC_FOURCC( a, b, c, d ), Version ) {}                  \
    };                                                                                                                   \
    MPC_PLUGIN_ENTRY( Class )
