// Renders a short demo phrase of every OpenBeatz Penta sound to WAV files, and prints levels.
//   c++ -std=c++17 -O2 -I plugins/penta/engine plugins/penta/tools/penta_render.cpp -o penta_render
//   ./penta_render out_dir
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PentaEngine.h"
#include "PentaPresets.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace openbeat::penta;

static void writeWav( const std::string& path, const std::vector<float>& s, const std::vector<float>& r, int rate )
{
    FILE* f = std::fopen( path.c_str(), "wb" );
    if( !f ) return;
    auto u32 = [&]( uint32_t v ) { std::fwrite( &v, 4, 1, f ); };
    auto u16 = [&]( uint16_t v ) { std::fwrite( &v, 2, 1, f ); };
    const uint32_t bytes = (uint32_t)s.size() * 2 * 2;
    std::fwrite( "RIFF", 1, 4, f ); u32( 36 + bytes ); std::fwrite( "WAVEfmt ", 1, 8, f );
    u32( 16 ); u16( 1 ); u16( 2 ); u32( rate ); u32( rate * 4 ); u16( 4 ); u16( 16 );
    std::fwrite( "data", 1, 4, f ); u32( bytes );
    for( size_t i = 0; i < s.size(); ++i )
        for( float x : { s[i], r[i] } )
        {
            const int16_t v = (int16_t)std::lround( std::max( -1.f, std::min( 1.f, x ) ) * 32767.f );
            std::fwrite( &v, 2, 1, f );
        }
    std::fclose( f );
}

struct Ev { double beat; int type; int a, b; }; // type 0 = on, 1 = off, 2 = wheel, 3 = bend

int main( int argc, char** argv )
{
    const std::string out = argc > 1 ? argv[1] : ".";
    const int rate = 48000;
    const double bpm = 82, spb = 60.0 / bpm;
    int failures = 0;

    for( const auto& pr : factoryPresets() )
    {
        std::vector<Ev> ev;
        auto note = [&]( double at, double len, int n, int vel ) { ev.push_back( { at, 0, n, vel } ); ev.push_back( { at + len, 1, n, 0 } ); };
        auto chord = [&]( double at, double len, std::initializer_list<int> ns, int vel ) { for( int n : ns ) note( at, len, n, vel ); };
        const std::string& c = pr.category;
        if( c == "Bass" )
        {   // a laid-back neo soul line
            const int line[][3] = { { 0, 38, 110 }, { 3, 38, 70 }, { 4, 45, 100 }, { 6, 48, 95 }, { 8, 43, 115 },
                                    { 11, 43, 70 }, { 12, 47, 100 }, { 14, 50, 90 }, { 16, 36, 115 }, { 19, 36, 70 },
                                    { 20, 43, 100 }, { 22, 47, 95 }, { 24, 45, 110 }, { 26, 44, 100 }, { 28, 43, 105 } };
            for( auto& l : line ) note( l[0] * 0.25, 0.4, l[1], l[2] );
        }
        else if( c == "Lead" )
        {
            note( 0, 1.1, 74, 100 ); note( 1, 0.6, 72, 90 ); note( 1.5, 0.6, 69, 100 ); note( 2, 1.5, 67, 110 );
            note( 3.5, 0.5, 69, 80 ); note( 4, 2.6, 72, 100 );
            ev.push_back( { 4.6, 3, 8192 + 2048, 0 } ); ev.push_back( { 5.0, 3, 8192, 0 } );
            for( int i = 0; i <= 10; ++i ) ev.push_back( { 5.0 + i * 0.1, 2, i * 12, 0 } );
            ev.push_back( { 6.8, 2, 0, 0 } );
        }
        else if( c == "Pad" )
        {   // ii - V - I, long
            chord( 0, 2.8, { 50, 53, 60, 64, 69 }, 90 );
            chord( 3, 2.8, { 43, 53, 59, 64, 69 }, 90 );
            chord( 6, 2.5, { 48, 52, 55, 59, 62 }, 90 );
        }
        else
        {   // ii - V - I with a few rhythmic hits, like comping
            const double hits[] = { 0, 0.75, 1.5, 2.5 };
            for( double h : hits ) chord( h, 0.55, { 50, 53, 60, 64, 69 }, h == 0 ? 105 : 80 );
            for( double h : hits ) chord( 3 + h, 0.55, { 43, 53, 59, 64, 69 }, h == 0 ? 105 : 80 );
            chord( 6, 2.2, { 48, 52, 55, 59, 62, 64 }, 100 );
            if( pr.name.find( "wheel" ) != std::string::npos ) // sounds made for the mod wheel: push it up
                for( int i = 0; i <= 10; ++i ) ev.push_back( { 3.0 + i * 0.2, 2, i * 12, 0 } );
        }
        std::sort( ev.begin(), ev.end(), []( const Ev& a, const Ev& b ) { return a.beat < b.beat; } );

        Engine e;
        e.prepare( rate );
        e.setValues( pr.values );
        e.setTempo( bpm, 0, true );
        const int total = (int)( 11.0 * spb * rate );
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
        double rms = 0, side = 0;
        bool finite = true;
        for( size_t i = 0; i < L.size(); ++i )
        {
            finite &= std::isfinite( L[i] ) && std::isfinite( R[i] );
            peak = std::max( peak, std::max( std::fabs( L[i] ), std::fabs( R[i] ) ) );
            rms += L[i] * L[i];
            side += ( L[i] - R[i] ) * ( L[i] - R[i] );
        }
        rms = std::sqrt( rms / L.size() );
        side = std::sqrt( side / L.size() );
        const bool ok = finite && peak > 0.05f && peak <= 1.0f;
        failures += ok ? 0 : 1;
        std::printf( "%-22s peak %.3f  rms %.3f  stereo %.3f  %s\n", pr.name.c_str(), peak, rms, side, ok ? "ok" : "FAIL" );

        std::string file;
        for( char c : pr.name )
            if( std::isalnum( (unsigned char)c ) ) file += c;
            else if( c == ' ' && !file.empty() && file.back() != '_' ) file += '_';
        while( !file.empty() && file.back() == '_' ) file.pop_back();
        writeWav( out + "/" + file + ".wav", L, R, rate );
    }
    std::printf( failures ? "%d FAILED\n" : "all ok\n", failures );
    return failures ? 1 : 0;
}
