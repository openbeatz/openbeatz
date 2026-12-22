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
            case obp::MotionModule::Double: std::snprintf( b, sizeof b, "%.0fms", obp::expMap( r, 9.f, 70.f ) ); break;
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
                std::snprintf( b, sizeof b, hz < 1.f ? "%.2fHz" : "%.1fHz", hz );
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
                std::snprintf( b, sizeof b, "%.0fms", s * 1000.f );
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
                std::snprintf( b, sizeof b, "%.0fms", obp::expMap( t, 0.02f, 1.6f ) * 1000.f );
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
        std::snprintf( b, sizeof b, v < 0 ? "Dark %d" : "Brite %d", std::abs( v ) );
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

