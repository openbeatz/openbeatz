// Renders a short demo phrase of every OpenBeatz Poly sound to stereo WAV files, and prints levels.
//   c++ -std=c++17 -O2 -I plugins/poly/engine plugins/poly/tools/poly_render.cpp -o poly_render
//   ./poly_render out_dir
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PolyEngine.h"
#include "PolyPresets.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace openbeat::poly;

static void writeWav( const std::string& path, const std::vector<float>& l, const std::vector<float>& r, int rate )
{
    FILE* f = std::fopen( path.c_str(), "wb" );
    if( !f ) return;
    auto u32 = [&]( uint32_t v ) { std::fwrite( &v, 4, 1, f ); };
    auto u16 = [&]( uint16_t v ) { std::fwrite( &v, 2, 1, f ); };
    const uint32_t bytes = (uint32_t)l.size() * 2 * 2;
    std::fwrite( "RIFF", 1, 4, f ); u32( 36 + bytes ); std::fwrite( "WAVEfmt ", 1, 8, f );
    u32( 16 ); u16( 1 ); u16( 2 ); u32( rate ); u32( rate * 4 ); u16( 4 ); u16( 16 );
    std::fwrite( "data", 1, 4, f ); u32( bytes );
    for( size_t i = 0; i < l.size(); ++i )
        for( float x : { l[i], r[i] } )
        {
            const int16_t v = (int16_t)std::lround( std::max( -1.f, std::min( 1.f, x ) ) * 32767.f );
            std::fwrite( &v, 2, 1, f );
        }
    std::fclose( f );
}

struct Ev { double beat; int type; int a, b; }; // type 0 = on, 1 = off, 2 = wheel, 3 = bend, 4 = sustain

int main( int argc, char** argv )
{
    const std::string out = argc > 1 ? argv[1] : ".";
    const int    rate = 48000;
    const double bpm = 84, spb = 60.0 / bpm;
    int failures = 0;

    // A neo soul turnaround: Dm9, G13, Cmaj9, A7(#9 #5). Bass note plus a four-note voicing.
    const int chords[4][5] = { { 38, 53, 57, 60, 64 }, { 43, 53, 59, 64, 69 }, { 36, 52, 55, 59, 62 }, { 45, 55, 61, 65, 72 } };

    for( const auto& pr : factoryPresets() )
    {
        std::vector<Ev> ev;
        auto note = [&]( double at, double len, int n, int vel ) { ev.push_back( { at, 0, n, vel } ); ev.push_back( { at + len, 1, n, 0 } ); };
        auto chord = [&]( double at, double len, int c, int vel, bool withBass ) {
            for( int k = withBass ? 0 : 1; k < 5; ++k ) note( at + 0.012 * k, len, chords[c][k] + ( k == 0 ? 12 : 0 ), vel - 6 * ( k % 2 ) );
        };
        const bool wheelDemo = pr.name.find( "wheel" ) != std::string::npos;
        double length = 17.0;

        if( pr.category == "Keys" )
        {   // laid-back comping: a long hit, a ghost push, then an answer
            for( int bar = 0; bar < 4; ++bar )
            {
                const double b = bar * 4.0;
                chord( b, 1.4, bar, 100, true );
                chord( b + 1.75, 0.4, bar, 62, false );
                chord( b + 2.5, 1.3, bar, 88, false );
            }
            if( wheelDemo )
                for( int i = 0; i <= 10; ++i ) ev.push_back( { 6.0 + i * 0.3, 2, i * 12, 0 } );
        }
        else if( pr.category == "Pads" )
        {
            ev.push_back( { 0, 4, 127, 0 } ); // sustain pedal down, lifted between chords
            for( int bar = 0; bar < 4; ++bar )
            {
                chord( bar * 4.0, 3.9, bar, 90, true );
                ev.push_back( { bar * 4.0 + 3.95, 4, 0, 0 } );
                ev.push_back( { bar * 4.0 + 4.0, 4, 127, 0 } );
            }
            ev.push_back( { 16.0, 4, 0, 0 } );
            length = 20.0;
        }
        else if( pr.category == "Bass" )
        {   // a funk line with ghost notes and a couple of slides
            const int line[][3] = { { 0, 38, 120 }, { 3, 38, 60 }, { 4, 50, 110 }, { 6, 48, 100 }, { 7, 45, 90 },
                                    { 8, 43, 120 }, { 10, 46, 100 }, { 11, 47, 100 }, { 12, 50, 110 }, { 14, 53, 90 },
                                    { 16, 36, 120 }, { 19, 36, 60 }, { 20, 48, 110 }, { 22, 47, 100 }, { 23, 43, 90 },
                                    { 24, 45, 120 }, { 26, 52, 100 }, { 28, 45, 110 }, { 30, 49, 100 } };
            for( int rep = 0; rep < 2; ++rep )
                for( auto& l : line ) note( rep * 8.0 + l[0] * 0.25, l[1] == 46 ? 0.4 : 0.24, l[1] + 12, l[2] );
        }
        else if( pr.category == "Leads" )
        {
            const double m[][4] = { { 0, 1.4, 69, 100 }, { 1.5, 0.45, 72, 90 }, { 2, 0.45, 74, 95 }, { 2.5, 1.4, 76, 110 },
                                    { 4, 0.5, 74, 85 }, { 4.5, 0.5, 72, 90 }, { 5, 2.8, 69, 100 }, { 8, 0.9, 67, 95 },
                                    { 8.9, 0.6, 69, 90 }, { 9.5, 0.5, 72, 100 }, { 10, 2.0, 74, 110 }, { 12, 3.6, 72, 100 } };
            for( auto& x : m ) note( x[0], x[1], (int)x[2], (int)x[3] );
            ev.push_back( { 10.4, 3, 8192 + 4096, 0 } ); ev.push_back( { 10.9, 3, 8192, 0 } ); // bend up a whole step and back
            for( int i = 0; i <= 10; ++i ) ev.push_back( { 12.5 + i * 0.15, 2, i * 10, 0 } );
            ev.push_back( { 15.8, 2, 0, 0 } );
        }
        else
        {   // textures: an 8th-note arpeggio over the changes, or held chords while the wheel moves
            for( int bar = 0; bar < 4; ++bar )
            {
                if( wheelDemo ) { chord( bar * 4.0, 3.8, bar, 95, true ); continue; }
                for( int s = 0; s < 8; ++s )
                {
                    static const int order[8] = { 1, 2, 3, 4, 3, 2, 4, 1 };
                    note( bar * 4.0 + s * 0.5, 0.45, chords[bar][order[s]] + ( s >= 6 ? 12 : 0 ), 70 + ( s % 3 == 0 ? 30 : 0 ) );
                }
                note( bar * 4.0, 1.8, chords[bar][0] + 12, 100 );
            }
            if( wheelDemo )
            {
                for( int i = 0; i <= 10; ++i ) ev.push_back( { 4.0 + i * 0.2, 2, i * 12, 0 } );
                ev.push_back( { 12.0, 2, 0, 0 } );
            }
        }
        std::stable_sort( ev.begin(), ev.end(), []( const Ev& a, const Ev& b ) { return a.beat < b.beat; } );

        Engine e;
        e.prepare( rate );
        e.setValues( pr.values );
        e.setTempo( bpm, 0, true );
        const int total = (int)( length * spb * rate );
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
                else if( x.type == 3 ) e.setPitchBend( x.a );
                else e.setSustain( x.a >= 64 );
            }
            e.render( L.data() + pos, R.data() + pos, end - pos );
            pos = end;
        }
        float  peak = 0;
        double rms = 0, side = 0;
        bool   finite = true;
        for( size_t i = 0; i < L.size(); ++i )
        {
            finite &= std::isfinite( L[i] ) && std::isfinite( R[i] );
            peak = std::max( { peak, std::fabs( L[i] ), std::fabs( R[i] ) } );
            rms += L[i] * L[i];
            side += ( L[i] - R[i] ) * ( L[i] - R[i] );
        }
        rms  = std::sqrt( rms / L.size() );
        side = std::sqrt( side / L.size() );
        const bool ok = finite && peak > 0.05f && peak <= 1.0f;
        failures += ok ? 0 : 1;
        std::printf( "%-28s peak %.3f  rms %.3f  width %.3f  %s\n", pr.name.c_str(), peak, rms, side, ok ? "ok" : "FAIL" );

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
