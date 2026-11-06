// Renders a short demo of every OpenBeatz Tonewheel sound to stereo WAV files, and prints levels.
//   c++ -std=c++17 -O2 -I plugins/organ/engine plugins/organ/tools/organ_render.cpp -o organ_render
//   ./organ_render out_dir
// Each demo: pedal bass, chords on the upper manual, a short lick (percussion), the rotary going
// fast half way through and slowing down again at the end.
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "OrganEngine.h"
#include "OrganPresets.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace openbeat::organ;

static void writeWav( const std::string& path, const std::vector<float>& L, const std::vector<float>& R, int rate )
{
    FILE* f = std::fopen( path.c_str(), "wb" );
    if( !f ) return;
    auto u32 = [&]( uint32_t v ) { std::fwrite( &v, 4, 1, f ); };
    auto u16 = [&]( uint16_t v ) { std::fwrite( &v, 2, 1, f ); };
    const uint32_t bytes = (uint32_t)L.size() * 2 * 2;
    std::fwrite( "RIFF", 1, 4, f ); u32( 36 + bytes ); std::fwrite( "WAVEfmt ", 1, 8, f );
    u32( 16 ); u16( 1 ); u16( 2 ); u32( rate ); u32( rate * 4 ); u16( 4 ); u16( 16 );
    std::fwrite( "data", 1, 4, f ); u32( bytes );
    for( size_t i = 0; i < L.size(); ++i )
        for( float x : { L[i], R[i] } )
        {
            const int16_t v = (int16_t)std::lround( std::max( -1.f, std::min( 1.f, x ) ) * 32767.f );
            std::fwrite( &v, 2, 1, f );
        }
    std::fclose( f );
}

struct Ev { double beat; int type; int a, b; }; // 0 on (a note, b channel), 1 off, 2 speed (a), 3 bend

static std::string fileName( const std::string& name )
{
    std::string file;
    for( char c : name )
        if( std::isalnum( (unsigned char)c ) ) file += c;
        else if( ( c == ' ' || c == '_' ) && !file.empty() && file.back() != '_' ) file += '_';
    while( !file.empty() && file.back() == '_' ) file.pop_back();
    return file;
}

static int render( const std::string& out, const std::string& name, const Values& values, std::vector<Ev> ev, double bpm,
                   double beats, double* cpuShare )
{
    const int    rate = 48000;
    const double spb  = 60.0 / bpm;
    std::sort( ev.begin(), ev.end(), []( const Ev& a, const Ev& b ) { return a.beat < b.beat; } );

    Engine e;
    e.prepare( rate );
    e.setValues( values );
    const int total = (int)( beats * spb * rate );
    std::vector<float> L( (size_t)total ), R( (size_t)total );
    size_t next = 0;
    int    pos  = 0;
    const auto t0 = std::chrono::steady_clock::now();
    while( pos < total )
    {
        const int end = std::min( total, pos + 64 );
        while( next < ev.size() && (int)( ev[next].beat * spb * rate ) <= pos )
        {
            const auto& x = ev[next++];
            if( x.type == 0 ) e.noteOn( x.a, 100, x.b );
            else if( x.type == 1 ) e.noteOff( x.a, x.b );
            else if( x.type == 2 ) e.setParam( Speed, (float)x.a );
            else e.setPitchBend( x.a );
        }
        e.render( L.data() + pos, R.data() + pos, end - pos );
        pos = end;
    }
    const double secs = std::chrono::duration<double>( std::chrono::steady_clock::now() - t0 ).count();
    if( cpuShare ) *cpuShare = secs / ( (double)total / rate );

    float  peak = 0;
    double rms  = 0;
    bool   finite = true;
    for( size_t i = 0; i < L.size(); ++i )
    {
        finite &= std::isfinite( L[i] ) && std::isfinite( R[i] );
        peak = std::max( { peak, std::fabs( L[i] ), std::fabs( R[i] ) } );
        rms += L[i] * L[i];
    }
    rms = std::sqrt( rms / (double)L.size() );
    const bool ok = finite && peak > 0.05f && peak <= 1.0f;
    std::printf( "%-24s peak %.3f  rms %.3f  cpu %.1f%%  %s\n", name.c_str(), peak, rms, cpuShare ? *cpuShare * 100.0 : 0.0,
                 ok ? "ok" : "FAIL" );
    writeWav( out + "/" + fileName( name ) + ".wav", L, R, rate );
    return ok ? 0 : 1;
}

int main( int argc, char** argv )
{
    const std::string out = argc > 1 ? argv[1] : ".";
    int failures = 0;

    for( const auto& pr : factoryPresets() )
    {
        std::vector<Ev> ev;
        auto note = [&]( double at, double len, int n, int ch ) { ev.push_back( { at, 0, n, ch } ); ev.push_back( { at + len, 1, n, ch } ); };
        auto chord = [&]( double at, double len, std::initializer_list<int> ns ) { for( int n : ns ) note( at, len, n, 1 ); };

        // ii - V - I - VI in C, pedals on channel 3
        const int pedals[] = { 38, 43, 36, 45 };
        for( int bar = 0; bar < 4; ++bar ) note( bar * 2.0, 1.8, pedals[bar], 3 );
        chord( 0.0, 1.9, { 53, 57, 60, 64 } );   // Dm9
        chord( 2.0, 1.9, { 53, 57, 59, 64 } );   // G13
        chord( 4.0, 1.9, { 52, 55, 59, 62 } );   // Cmaj9
        chord( 6.0, 1.4, { 55, 58, 61, 66 } );   // A7#9-ish
        // a lick with detached notes (each one fires the percussion)
        const int lick[] = { 72, 74, 75, 76, 79, 76, 74, 72 };
        for( int i = 0; i < 8; ++i ) note( 8.0 + i * 0.5, 0.32, lick[i], 1 );
        // a held chord to hear the rotary change speed
        chord( 12.0, 5.5, { 53, 57, 60, 64, 69 } );
        note( 12.0, 5.5, 38, 3 );
        const bool startsFast = (int)std::lround( pr.values[Speed] ) == SpeedFast;
        ev.push_back( { 13.5, 2, startsFast ? SpeedSlow : SpeedFast, 0 } );
        ev.push_back( { 16.0, 2, startsFast ? SpeedFast : SpeedSlow, 0 } );
        double cpu = 0;
        failures += render( out, pr.name, pr.values, ev, 100, 19.0, &cpu );
    }

    // Extra: the rotary on its own, slow -> fast -> slow -> stop on one held chord.
    {
        std::vector<Ev> ev;
        for( int n : { 55, 59, 62, 65, 69 } ) { ev.push_back( { 0, 0, n, 1 } ); ev.push_back( { 15.5, 1, n, 1 } ); }
        ev.push_back( { 0, 0, 43, 3 } ); ev.push_back( { 15.5, 1, 43, 3 } );
        ev.push_back( { 3.0, 2, SpeedFast, 0 } );
        ev.push_back( { 8.0, 2, SpeedSlow, 0 } );
        ev.push_back( { 12.5, 2, SpeedBrake, 0 } );
        failures += render( out, "Rotary slow fast slow stop", factoryPresets()[0].values, ev, 60, 17.0, nullptr );
    }
    std::printf( failures ? "%d FAILED\n" : "all ok\n", failures );
    return failures ? 1 : 0;
}
