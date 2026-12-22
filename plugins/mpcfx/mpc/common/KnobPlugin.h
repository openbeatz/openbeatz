// OpenBeatz effects for MPC hardware (inMusic MPC Plugin SDK): the shared knob layout.
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// The MPC Sample gives an effect six knobs (K1-K3, and K1-K3 with SHIFT) whose names come from plugin.json and
// never change, and no screen of its own. So every OB effect puts its six most useful settings on those knobs,
// each with its real name, and one of them is the Preset (or Sound): a ready-made setting of everything,
// including the settings that are not on a knob (they keep the preset's values, chosen to sound right).
//
// Parameters: 0 = Output (the MPC nudges parameter 0 on every prepare, so nothing reacts to it), 1 = Preset, then
// the effect's settings. The preset comes before the settings so that loading a saved project (parameters are
// restored in index order) picks the preset first and then puts back every setting as it was saved.
// MPCs with screens and the desktop software show every setting as its own parameter.
//
// NEVER reorder parameters once a version has gone out: the MPC saves them by index and the knob mapping in
// plugin.json points at indexes. Add new ones at the end.
#pragma once

#include "mpc_plugin.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace obfx
{
    // A preset: setting (0-based, counted from the first setting) -> plain value. Settings it leaves out go to
    // their defaults.
    struct Preset
    {
        std::string                        name;
        std::vector<std::pair<int, float>> values;
    };

    // value text short enough for a knob: no space before units, kHz -> k
    inline std::string compact( std::string s )
    {
        auto repl = [&]( const std::string& a, const std::string& b ) {
            for( size_t p = s.find( a ); p != std::string::npos; p = s.find( a, p + b.size() ) ) s.replace( p, a.size(), b );
        };
        repl( " kHz", "k" ), repl( " Hz", "Hz" ), repl( " dB", "dB" ), repl( " ms", "ms" ), repl( " st", "st" ), repl( " ct", "ct" );
        repl( " bit", "bit" );
        while( !s.empty() && s[0] == ' ' ) s.erase( 0, 1 );
        return s;
    }

    class KnobPlugin : public mpc::Plugin
    {
    public:
        enum Fixed { kOutput = 0, kPreset, kFirst };

        explicit KnobPlugin( const mpc::PluginInfo& info ) : mpc::Plugin( info ) {}

        void parameterChanged( int index, float plain ) override
        {
            if( busy || !ready ) return;
            busy = true;
            if( index == kPreset )
            {
                const int p = (int)std::lround( plain );
                if( p != lastPreset )
                {
                    loadPreset( p );
                    for( int i = kFirst; i < numParams(); ++i ) notifyHostParameterChanged( i ); // the knobs follow
                }
            }
            else if( index >= kFirst ) storedChanged( index - kFirst );
            busy = false;
        }

        bool formatValue( int index, float plain, std::string& out ) override
        {
            if( index >= kFirst ) { out = compact( storedText( index - kFirst, plain ) ); return true; }
            if( index == kOutput )
            {
                char b[16];
                std::snprintf( b, sizeof b, std::fabs( plain ) < 0.05f ? "0dB" : "%+.1fdB", (double)plain );
                out = b;
                return true;
            }
            return false;
        }

    protected:
        // for the effect's constructor, in this order: addFixed(presets), addStored(...) per setting, finish()
        void addFixed( const std::vector<Preset>& p, const char* presetName = "Preset" )
        {
            presets = p;
            std::vector<std::string> pn;
            for( auto& x : presets ) pn.push_back( x.name );
            if( pn.empty() ) pn.push_back( "Default" );
            addParam( mpc::floatParam( "out", "Output", -24.f, 12.f, 0.f, "dB", 1 ) );
            addParam( mpc::choiceParam( "preset", presetName, pn, 0 ) );
        }
        void addStored( const mpc::Param& p ) { addParam( p ); }
        void finish()
        {
            ready = true;
            busy  = true;
            loadPreset( 0 );
            busy = false;
        }

        // the effect's hooks
        virtual std::string storedText( int s, float plain ) { return param( kFirst + s ).display( plain ); }
        virtual void        storedChanged( int s ) { (void)s; }

        int   numStored() const { return numParams() - kFirst; }
        float st( int s ) const { return get( kFirst + s ); }
        int   stInt( int s ) const { return getInt( kFirst + s ); }
        float outputGain() const { return std::pow( 10.f, get( kOutput ) / 20.f ); }

        void putStored( int s, float plain )
        {
            set( kFirst + s, plain );
            storedChanged( s );
        }

        std::vector<Preset> presets;

    private:
        void loadPreset( int p )
        {
            lastPreset = p;
            for( int s = 0; s < numStored(); ++s ) putStored( s, param( kFirst + s ).def );
            if( p < 0 || p >= (int)presets.size() ) return;
            for( auto& v : presets[(size_t)p].values ) putStored( v.first, v.second );
        }

        int  lastPreset{ -1 };
        bool busy{ false }, ready{ false };
    };
} // namespace obfx
