// OpenBeatz effects for MPC hardware (inMusic MPC Plugin SDK): the shared "rows" layout.
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// The MPC Sample gives an effect six knobs and no screen of its own. Every OB effect uses them the same way:
//
//     K1  K2  K3            the three dials of the current row
//     SHIFT+K1  Row         which row the dials are on (Main, Tone, ...): every setting is reachable
//     SHIFT+K2  Preset      a ready-made setting for the whole effect
//     SHIFT+K3  Output      the effect's output level
//
// Parameters 0..5 are fixed (Output, Row, Dial 1-3, Preset); the effect's own settings follow from 6 on.
// The dials are mirrors: turning one writes the stored setting the row points at; changing the row loads
// the stored settings back into the dials and tells the host, so the knobs follow. MPCs with screens (and
// the desktop software) show every stored setting as its own parameter.
//
// NEVER reorder parameters once a version has gone out: the MPC saves them by index and the knob mapping in
// plugin.json points at indexes. Add new ones at the end (rows and presets can change freely).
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
    struct Row
    {
        std::string name;
        int         st[3]; // stored setting (0-based, counted from the first stored one) for K1..K3, -1 = none
    };

    // A preset: stored setting -> plain value. Settings it leaves out go to their defaults.
    struct Preset
    {
        std::string                       name;
        std::vector<std::pair<int, float>> values;
    };

    // "Feedback 40%" -> short enough for a knob: drop spaces before units, kHz -> k.
    inline std::string compact( std::string s )
    {
        auto repl = [&]( const std::string& a, const std::string& b ) {
            for( size_t p = s.find( a ); p != std::string::npos; p = s.find( a, p + b.size() ) ) s.replace( p, a.size(), b );
        };
        repl( " kHz", "k" ), repl( " Hz", "Hz" ), repl( " dB", "dB" ), repl( " ms", "ms" ), repl( " st", "st" ), repl( " ct", "ct" );
        repl( " bit", "bit" ), repl( " s", "s" );
        while( !s.empty() && s[0] == ' ' ) s.erase( 0, 1 );
        return s;
    }

    class RowPlugin : public mpc::Plugin
    {
    public:
        enum Fixed { kOutput = 0, kRow, kD1, kD2, kD3, kPreset, kFirst };

        explicit RowPlugin( const mpc::PluginInfo& info ) : mpc::Plugin( info ) {}

        // which stored setting a dial stands for in the current row (parameter index, or -1)
        int target( int dial ) const
        {
            if( rows.empty() ) return -1;
            const int r = std::clamp( getInt( kRow ), 0, (int)rows.size() - 1 );
            const int s = rows[(size_t)r].st[dial];
            return s < 0 ? -1 : kFirst + s;
        }

        void parameterChanged( int index, float plain ) override
        {
            if( busy || !ready ) return;
            busy = true;
            if( index == kRow ) syncDials( true );
            else if( index >= kD1 && index <= kD3 )
            {
                const int t = target( index - kD1 );
                if( t >= 0 ) { setNormalised( t, getNormalised( index ) ); storedChanged( t - kFirst ); }
                else setNormalised( index, 0.f ); // an empty dial stays at zero
            }
            else if( index == kPreset )
            {
                const int p = (int)std::lround( plain );
                if( p != lastPreset ) { loadPreset( p ); syncDials( true ); }
            }
            else if( index >= kFirst )
            {
                storedChanged( index - kFirst );
                syncDials( false ); // a stored setting moved (project load, automation, a screen): keep the dials in step
            }
            busy = false;
        }

        bool formatValue( int index, float plain, std::string& out ) override
        {
            if( index >= kD1 && index <= kD3 )
            {
                const int t = target( index - kD1 );
                if( t < 0 ) { out = "-"; return true; }
                const float sp = param( t ).toPlain( getNormalised( index ) );
                out = compact( dialName( t - kFirst ) + " " + storedText( t - kFirst, sp ) );
                return true;
            }
            if( index >= kFirst ) { out = storedText( index - kFirst, plain ); return true; }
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
        // --- for the effect's constructor, in this order ---
        // 1. addFixed(row names, preset names)   2. addStored(...) for each setting   3. finish()
        void addFixed( const std::vector<Row>& r, const std::vector<Preset>& p )
        {
            rows = r, presets = p;
            std::vector<std::string> rn, pn;
            for( auto& x : rows ) rn.push_back( x.name );
            for( auto& x : presets ) pn.push_back( x.name );
            if( pn.empty() ) pn.push_back( "Default" );
            addParam( mpc::floatParam( "out", "Output", -24.f, 12.f, 0.f, "dB", 1 ) ); // the MPC nudges param 0 on prepare: harmless
            addParam( mpc::choiceParam( "row", "Row", rn, 0 ) );
            addParam( mpc::floatParam( "d1", "Dial 1", 0.f, 1.f, 0.f, "", 3 ) );
            addParam( mpc::floatParam( "d2", "Dial 2", 0.f, 1.f, 0.f, "", 3 ) );
            addParam( mpc::floatParam( "d3", "Dial 3", 0.f, 1.f, 0.f, "", 3 ) );
            addParam( mpc::choiceParam( "preset", "Preset", pn, 0 ) );
        }
        void addStored( const mpc::Param& p, const char* shortName )
        {
            addParam( p );
            shortNames.push_back( shortName );
        }
        void finish()
        {
            ready = true;
            busy  = true;
            loadPreset( 0 );
            syncDials( false );
            busy = false;
        }

        // the effect's hooks
        virtual std::string storedText( int s, float plain ) { return param( kFirst + s ).display( plain ); }
        virtual void        storedChanged( int s ) { (void)s; }
        virtual std::string dialName( int s ) { return s < (int)shortNames.size() ? shortNames[(size_t)s] : std::string(); }

        int   numStored() const { return numParams() - kFirst; }
        float st( int s ) const { return get( kFirst + s ); }      // plain value
        int   stInt( int s ) const { return getInt( kFirst + s ); }
        float stNorm( int s ) const { return getNormalised( kFirst + s ); }
        float outputGain() const { return std::pow( 10.f, get( kOutput ) / 20.f ); }

        void putStored( int s, float plain )
        {
            set( kFirst + s, plain );
            storedChanged( s );
        }

        std::vector<Row>         rows;
        std::vector<Preset>      presets;
        std::vector<std::string> shortNames;

    private:
        void syncDials( bool notify )
        {
            for( int d = 0; d < 3; ++d )
            {
                const int t = target( d );
                setNormalised( kD1 + d, t >= 0 ? getNormalised( t ) : 0.f );
                if( notify ) notifyHostParameterChanged( kD1 + d );
            }
        }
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
