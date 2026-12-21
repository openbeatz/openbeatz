// OB Palette for MPC hardware (inMusic MPC Plugin SDK): shared names and value text.
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// The parameter lists of the five plugins live in their own .cpp files. NEVER reorder parameters
// once a version has gone out: the MPC saves them by index, and the MPC Sample's knob mapping in
// plugin.json points at indexes. Add new ones at the end.
#pragma once

#include "mpc_plugin.h"

#include "../../engine/PaletteEngine.h"

#include <cstdio>
#include <string>
#include <vector>

namespace obp_mpc
{
    // type lists as shown on the MPC (Off is last so the knob's low end is always an effect)
    inline std::vector<std::string> toneTypes() { return { "Drive", "Polish", "Fuzz", "Growl", "Swell", "Off" }; }
    inline std::vector<std::string> motionTypes() { return { "Double", "Vibrato", "Phaser", "Tremolo", "Pitch", "Off" }; }
    inline std::vector<std::string> spaceTypes() { return { "Bucket", "Tape", "Verb", "Splice", "Reverse", "Off" }; }
    inline std::vector<std::string> textureTypes() { return { "Filter", "Squash", "Cassette", "Warp", "Static", "Off" }; }
    inline std::vector<std::string> filterStyles() { return { "Low-pass", "Tilt", "High-pass" }; }
    inline std::vector<std::string> orders() { return { "T>M>S>X", "T>M>X>S", "T>X>M>S", "X>T>M>S" }; }

    // choice index (Off = 5) -> engine type (-1 = off)
    inline int typeOf( int choice ) { return choice >= 5 || choice < 0 ? obp::kOff : choice; }

    inline std::string pct( float v01 )
    {
        char b[16];
        std::snprintf( b, sizeof b, "%d%%", (int)std::lround( v01 * 100.f ) );
        return b;
    }

    // Rate knob text for the current Motion type
    inline std::string rateText( int motionType, float r, double bpm, bool sync )
    {
        char b[24];
        switch( motionType )
        {
            case obp::MotionModule::Double: std::snprintf( b, sizeof b, "%.0f ms", obp::expMap( r, 9.f, 70.f ) ); break;
            case obp::MotionModule::Pitch:
            {
                const int s = (int)std::lround( ( r - 0.5f ) * 24.f );
                if( s == 0 ) return "Unison";
                if( s == 12 ) return "+1 Oct";
                if( s == -12 ) return "-1 Oct";
                std::snprintf( b, sizeof b, "%+d st", s );
                break;
            }
            default:
            {
                if( sync && bpm > 0 )
                {
                    static const char* names[] = { "1 bar", "1/2", "1/4.", "1/4", "1/8.", "1/4T", "1/8", "1/8T", "1/16.", "1/16", "1/16T", "1/32" };
                    return names[std::min( 11, (int)( r * 12.f ) )];
                }
                const float hz = motionType == obp::MotionModule::Vibrato ? obp::expMap( r, 0.25f, 11.f )
                                 : motionType == obp::MotionModule::Phaser ? obp::expMap( r, 0.04f, 7.f )
                                                                           : obp::expMap( r, 0.6f, 16.f );
                std::snprintf( b, sizeof b, hz < 1.f ? "%.2f Hz" : "%.1f Hz", hz );
            }
        }
        return b;
    }

    // Time knob text for the current Space type
    inline std::string timeText( int spaceType, float t, double bpm, bool sync )
    {
        char b[24];
        switch( spaceType )
        {
            case obp::SpaceModule::Bucket:
            case obp::SpaceModule::Tape:
            {
                if( sync && bpm > 0 )
                {
                    static const char* names[] = { "1/32", "1/16T", "1/16", "1/8T", "1/16.", "1/8", "1/4T", "1/8.", "1/4", "1/4.", "1/2" };
                    return names[std::min( 10, (int)( t * 11.f ) )];
                }
                const float s = spaceType == obp::SpaceModule::Bucket ? obp::expMap( t, 0.028f, 0.65f ) : obp::expMap( t, 0.06f, 1.1f );
                std::snprintf( b, sizeof b, "%.0f ms", s * 1000.f );
                break;
            }
            case obp::SpaceModule::Verb:
            {
                static const char* names[] = { "Chamber", "Room", "Plate", "Hall", "Cloud" };
                return names[std::min( 4, (int)std::lround( t * 4.f ) )];
            }
            case obp::SpaceModule::Splice:
            {
                if( bpm > 0 )
                {
                    static const char* names[] = { "1/128", "1/64T", "1/64", "1/32T", "1/32", "1/16T", "1/16", "1/8T", "1/8", "1/4T", "1/8.", "1/4", "1/4.", "1/2" };
                    return names[std::min( 13, (int)( t * 14.f ) )];
                }
                std::snprintf( b, sizeof b, "%.0f ms", obp::expMap( t, 0.02f, 1.6f ) * 1000.f );
                break;
            }
            case obp::SpaceModule::Reverse:
            {
                float tt = t;
                if( std::fabs( tt - 0.5f ) < 0.04f ) return "Normal";
                std::snprintf( b, sizeof b, "x%.2f", std::pow( 2.f, ( tt - 0.5f ) * 2.f ) );
                break;
            }
            default: return pct( t );
        }
        return b;
    }

    inline std::string tiltText( float t )
    {
        const int v = (int)std::lround( ( t - 0.5f ) * 100.f );
        if( v == 0 ) return "Flat";
        char b[16];
        std::snprintf( b, sizeof b, v < 0 ? "Dark %d" : "Bright %d", std::abs( v ) );
        return b;
    }

    inline void stereoIO( mpc::ProcessContext& ctx, float*& L, float*& R )
    {
        // in place: copy the input to the output buffers first if they differ
        const float* inL = ctx.numInputs > 0 ? ctx.inputs[0] : nullptr;
        const float* inR = ctx.numInputs > 1 ? ctx.inputs[1] : inL;
        L = ctx.outputs[0];
        R = ctx.numOutputs > 1 ? ctx.outputs[1] : ctx.outputs[0];
        for( int i = 0; i < ctx.numFrames; ++i )
        {
            const float l = inL ? inL[i] : 0.f, r = inR ? inR[i] : 0.f;
            L[i] = l, R[i] = r;
        }
    }
} // namespace obp_mpc

namespace obp_mpc
{
    // One module of the console as its own small effect (6 parameters, all on the MPC Sample's knobs).
    //   0 Level  1 Type  2 knob A  3 knob B  4 knob C  5 Mix  (6 Sync on Motion / Space, not on a knob)
    // Tone:    A Amount, B Tone (tilt), C Sense
    // Motion:  A Rate,   B Amount,      C Drift
    // Space:   A Time,   B Amount,      C Drift        (Level only scales the echoes)
    // Texture: A Amount, B Style,       C Tone (a tilt EQ after the texture)
    class ModulePlugin : public mpc::Plugin
    {
    public:
        enum Module { ToneM = 0, MotionM, SpaceM, TextureM };
        enum P { kLevel = 0, kType, kA, kB, kC, kMix, kSync };

        ModulePlugin( const mpc::PluginInfo& info, Module m ) : mpc::Plugin( info ), mod( m )
        {
            using namespace mpc;
            addParam( floatParam( "level", mod == SpaceM ? "Echo Level" : "Level", -24.f, 6.f, 0.f, "dB", 1 ) );
            switch( mod )
            {
                case ToneM:
                    addParam( choiceParam( "type", "Type", toneTypes(), 0 ) );
                    addParam( floatParam( "amount", "Amount", 0.f, 100.f, 35.f, "%", 0 ) );
                    addParam( floatParam( "tilt", "Tone", 0.f, 100.f, 50.f, "", 0 ) );
                    addParam( floatParam( "sense", "Sense", -12.f, 12.f, 0.f, "dB", 1 ) );
                    break;
                case MotionM:
                    addParam( choiceParam( "type", "Type", motionTypes(), 1 ) );
                    addParam( floatParam( "rate", "Rate", 0.f, 100.f, 40.f, "", 0 ) );
                    addParam( floatParam( "amount", "Amount", 0.f, 100.f, 45.f, "%", 0 ) );
                    addParam( floatParam( "drift", "Drift", 0.f, 100.f, 10.f, "%", 0 ) );
                    break;
                case SpaceM:
                    addParam( choiceParam( "type", "Type", spaceTypes(), 1 ) );
                    addParam( floatParam( "time", "Time", 0.f, 100.f, 45.f, "", 0 ) );
                    addParam( floatParam( "amount", "Amount", 0.f, 100.f, 40.f, "%", 0 ) );
                    addParam( floatParam( "drift", "Drift", 0.f, 100.f, 20.f, "%", 0 ) );
                    break;
                case TextureM:
                    addParam( choiceParam( "type", "Type", textureTypes(), 2 ) );
                    addParam( floatParam( "amount", "Amount", 0.f, 100.f, 45.f, "%", 0 ) );
                    addParam( choiceParam( "style", "Style", filterStyles(), 0 ) );
                    addParam( floatParam( "tilt", "Tone", 0.f, 100.f, 50.f, "", 0 ) );
                    break;
            }
            addParam( floatParam( "mix", "Mix", 0.f, 100.f, 100.f, "%", 0 ) );
            if( mod == MotionM || mod == SpaceM ) addParam( boolParam( "sync", "Tempo Sync", false ) );
        }

        void prepare( double sampleRate, int maxBlockSize ) override
        {
            engine.prepare( (float)sampleRate, std::max( 32, maxBlockSize ) );
            for( auto& t : post ) t.prepare( (float)sampleRate );
        }
        void reset() override
        {
            engine.reset();
            for( auto& t : post ) t.reset();
        }

        obp::ModuleSettings settings() const
        {
            obp::ModuleSettings s;
            s.toneType = s.motionType = s.spaceType = s.textureType = obp::kOff;
            const int   type  = typeOf( getInt( kType ) );
            const float level = obp::dbToGain( get( kLevel ) );
            switch( mod )
            {
                case ToneM:
                    s.toneType = type, s.toneAmt = get( kA ) * 0.01f, s.tilt = get( kB ) * 0.01f, s.sense = 0.5f + get( kC ) / 24.f;
                    s.toneLevel = level;
                    break;
                case MotionM:
                    s.motionType = type, s.rate = get( kA ) * 0.01f, s.motionAmt = get( kB ) * 0.01f, s.motionDrift = get( kC ) * 0.01f;
                    s.motionLevel = level;
                    break;
                case SpaceM:
                    s.spaceType = type, s.time = get( kA ) * 0.01f, s.spaceAmt = get( kB ) * 0.01f, s.spaceDrift = get( kC ) * 0.01f;
                    s.spaceLevel = level;
                    break;
                case TextureM:
                    s.textureType = type, s.textureAmt = get( kA ) * 0.01f, s.filterStyle = getInt( kB );
                    s.textureLevel = level;
                    break;
            }
            return s;
        }

        void process( mpc::ProcessContext& ctx ) override
        {
            float *L, *R;
            stereoIO( ctx, L, R );
            lastBpm               = ctx.transport.tempoValid ? ctx.transport.bpm : 0.0;
            const bool sync       = ( mod == MotionM || mod == SpaceM ) && getBool( kSync );
            engine.processResolved( L, R, ctx.numFrames, settings(), get( kMix ) * 0.01f, 1.f, lastBpm, sync );
            if( mod == TextureM )
            {
                const float t = get( kC ) * 0.01f * 2.f - 1.f;
                if( std::fabs( t ) > 0.005f )
                {
                    post[0].setTilt( t, 8.f ), post[1].setTilt( t, 8.f );
                    for( int i = 0; i < ctx.numFrames; ++i ) L[i] = obp::PaletteEngine::limit( post[0].process( L[i] ) ), R[i] = obp::PaletteEngine::limit( post[1].process( R[i] ) );
                }
            }
        }

        bool formatValue( int index, float v, std::string& out ) override
        {
            const int type = typeOf( getInt( kType ) );
            const bool sync = ( mod == MotionM || mod == SpaceM ) && getBool( kSync );
            if( mod == ToneM && index == kB ) { out = tiltText( v * 0.01f ); return true; }
            if( mod == TextureM && index == kC ) { out = tiltText( v * 0.01f ); return true; }
            if( mod == MotionM && index == kA ) { out = rateText( type, v * 0.01f, lastBpm, sync ); return true; }
            if( mod == SpaceM && index == kA ) { out = timeText( type, v * 0.01f, lastBpm, sync ); return true; }
            return false;
        }

    private:
        Module             mod;
        obp::PaletteEngine engine;
        obp::Tilt          post[2];
        double             lastBpm{ 0 };
    };

    inline mpc::PluginInfo moduleInfo( const char* name, uint32_t uid, bool tail )
    {
        mpc::PluginInfo i;
        i.name = name, i.vendor = "OpenBeatz", i.uniqueId = uid, i.version = 1000, i.isInstrument = false;
        i.numInputs = 2, i.numOutputs = 2;
        i.tailSamples = tail ? 48000 * 14 : 48000;
        return i;
    }
} // namespace obp_mpc
