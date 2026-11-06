// Renders a short demo phrase of every OpenBeatz Mono sound to WAV files, and prints levels.
//   c++ -std=c++17 -O2 -I plugins/mono/engine plugins/mono/tools/mono_render.cpp -o mono_render
//   ./mono_render out_dir
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "MonoEngine.h"
#include "MonoPresets.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace openbeat::mono;

static void writeWav( const std::string& path, const std::vector<float>& s, int rate )
{
    FILE* f = std::fopen( path.c_str(), "wb" );
    if( !f ) return;
    auto u32 = [&]( uint32_t v ) { std::fwrite( &v, 4, 1, f ); };
    auto u16 = [&]( uint16_t v ) { std::fwrite( &v, 2, 1, f ); };
    const uint32_t bytes = (uint32_t)s.size() * 2 * 2;
    std::fwrite( "RIFF", 1, 4, f ); u32( 36 + bytes ); std::fwrite( "WAVEfmt ", 1, 8, f );
    u32( 16 ); u16( 1 ); u16( 2 ); u32( rate ); u32( rate * 4 ); u16( 4 ); u16( 16 );
    std::fwrite( "data", 1, 4, f ); u32( bytes );
    for( float x : s )
    {
        const int16_t v = (int16_t)std::lround( std::max( -1.f, std::min( 1.f, x ) ) * 32767.f );
        std::fwrite( &v, 2, 1, f ); std::fwrite( &v, 2, 1, f );
    }
    std::fclose( f );
}

struct Ev { double beat; int type; int a, b; }; // type 0 = on, 1 = off, 2 = wheel, 3 = bend

int main( int argc, char** argv )
{
    const std::string out = argc > 1 ? argv[1] : ".";
    const int rate = 48000;
    const double bpm = 88, spb = 60.0 / bpm;
    int failures = 0;

    for( const auto& pr : factoryPresets() )
    {
        std::vector<Ev> ev;
        auto note = [&]( double at, double len, int n, int vel ) { ev.push_back( { at, 0, n, vel } ); ev.push_back( { at + len, 1, n, 0 } ); };
        const bool lead = pr.category == "Lead", is808 = pr.category == "808", fx = pr.category == "FX";
        if( is808 )
        {   // boom, boom, then a slide up and back (overlapping keys = glide)
            note( 0, 1.5, 36, 110 ); note( 2, 0.9, 36, 100 ); note( 2.75, 0.75, 43, 100 ); note( 3.5, 0.5, 41, 100 );
            note( 4, 1.6, 33, 120 ); note( 5.5, 1.0, 36, 100 ); note( 6.0, 1.5, 31, 110 );
        }
        else if( lead )
        {
            note( 0, 1.1, 67, 100 ); note( 1, 0.6, 70, 90 ); note( 1.5, 0.6, 72, 100 ); note( 2, 1.5, 75, 110 );
            note( 3.5, 0.5, 72, 80 ); note( 4, 2.6, 70, 100 );
            ev.push_back( { 4.6, 3, 8192 + 4096, 0 } ); ev.push_back( { 5.0, 3, 8192, 0 } );
            for( int i = 0; i <= 10; ++i ) ev.push_back( { 5.0 + i * 0.1, 2, i * 12, 0 } );
            ev.push_back( { 6.8, 2, 0, 0 } );
        }
        else if( fx )
        {
            note( 0, 3.5, 48, 100 ); note( 4, 2.5, 43, 100 );
            for( int i = 0; i <= 10; ++i ) ev.push_back( { 4 + i * 0.2, 2, i * 12, 0 } );
            ev.push_back( { 7.5, 2, 0, 0 } );
        }
        else
        {   // a funk bass line with a couple of legato slides and ghost notes
            const int line[][3] = { { 0, 36, 120 }, { 3, 36, 60 }, { 4, 48, 110 }, { 6, 46, 100 }, { 7, 43, 90 },
                                    { 8, 36, 120 }, { 10, 39, 100 }, { 11, 40, 100 }, { 12, 43, 110 }, { 14, 46, 90 },
                                    { 16, 36, 120 }, { 19, 36, 60 }, { 20, 48, 110 }, { 22, 51, 100 }, { 23, 48, 90 },
                                    { 24, 41, 120 }, { 26, 43, 100 }, { 28, 36, 110 } };
            for( auto& l : line ) note( l[0] * 0.25, l[1] == 39 ? 0.35 : 0.22, l[1] + 12, l[2] );
            if( pr.name.find( "wheel" ) != std::string::npos )
                for( int i = 0; i <= 10; ++i ) ev.push_back( { 2 + i * 0.2, 2, i * 12, 0 } );
        }
        std::sort( ev.begin(), ev.end(), []( const Ev& a, const Ev& b ) { return a.beat < b.beat; } );

        Engine e;
        e.prepare( rate );
        e.setValues( pr.values );
        e.setTempo( bpm, 0, true );
        const int total = (int)( 9.0 * spb * rate );
        std::vector<float> L( (size_t)total ), R( (size_t)total );
        size_t next = 0;
        int    pos  = 0;
        while( pos < total )
        {
            int end = std::min( total, pos + 64 );
            while( next < ev.size() && (int)( ev[next].beat * spb * rate ) <= pos )
            {
                const auto& x = ev[next++];
                if( x.type == 0 ) e.noteOn( x.a, x.b );
                else if( x.type == 1 ) e.noteOff( x.a );
                else if( x.type == 2 ) e.setModWheel( x.a );
                else e.setPitchBend( x.a );
            }
            e.render( L.data() + pos, R.data() + pos, end - pos );
            pos = end;
        }
        float peak = 0;
        double rms = 0;
        bool finite = true;
        for( float x : L ) { finite &= std::isfinite( x ); peak = std::max( peak, std::fabs( x ) ); rms += x * x; }
        rms = std::sqrt( rms / L.size() );
        const bool ok = finite && peak > 0.05f && peak <= 1.0f;
        failures += ok ? 0 : 1;
        std::printf( "%-26s peak %.3f  rms %.3f  %s\n", pr.name.c_str(), peak, rms, ok ? "ok" : "FAIL" );

        std::string file;
        for( char c : pr.name )
            if( std::isalnum( (unsigned char)c ) ) file += c;
            else if( c == ' ' && !file.empty() && file.back() != '_' ) file += '_';
        while( !file.empty() && file.back() == '_' ) file.pop_back();
        writeWav( out + "/" + file + ".wav", L, rate );
    }
    std::printf( failures ? "%d FAILED\n" : "all ok\n", failures );
    return failures ? 1 : 0;
}
