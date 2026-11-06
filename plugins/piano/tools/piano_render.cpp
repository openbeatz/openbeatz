// Renders demo phrases through the piano engine to WAV files, no JUCE needed, and times the engine.
//   c++ -std=c++17 -O2 -I plugins/piano/engine plugins/piano/tools/piano_render.cpp -o piano_render
//   ./piano_render piano.obzpiano out_dir [preset ...]
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PianoEngine.h"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <functional>
#include <map>

using namespace obz::piano;

static void writeWav( const std::string& path, const std::vector<float>& L, const std::vector<float>& R, int rate )
{
    std::ofstream f( path, std::ios::binary );
    const uint32_t n = (uint32_t)L.size(), data = n * 4;
    auto u32 = [&]( uint32_t v ) { f.write( (const char*)&v, 4 ); };
    auto u16 = [&]( uint16_t v ) { f.write( (const char*)&v, 2 ); };
    f.write( "RIFF", 4 ), u32( 36 + data ), f.write( "WAVEfmt ", 8 ), u32( 16 ), u16( 1 ), u16( 2 ), u32( (uint32_t)rate ),
        u32( (uint32_t)rate * 4 ), u16( 4 ), u16( 16 ), f.write( "data", 4 ), u32( data );
    for( uint32_t i = 0; i < n; ++i )
        for( float v : { L[i], R[i] } )
        {
            const int16_t s = (int16_t)std::lround( std::clamp( v, -1.f, 1.f ) * 32767.f );
            f.write( (const char*)&s, 2 );
        }
}

struct Ev { double t; int type; int a, b; }; // 0 on, 1 off, 2 sustain, 3 wheel

// Chords and a little melody, neo-soul style, with the sustain pedal.
static std::vector<Ev> phrase()
{
    std::vector<Ev> e;
    auto chord = [&]( double t, double len, std::vector<int> notes, int vel ) {
        int k = 0;
        for( int n : notes ) e.push_back( { t + 0.012 * k++, 0, n, vel } ), e.push_back( { t + len, 1, n, 0 } );
    };
    const double b = 60.0 / 78; // 78 bpm
    e.push_back( { 0.0, 2, 1, 0 } );
    chord( 0, 4 * b, { 41, 52, 55, 60, 64 }, 84 );      // Fmaj9-ish
    e.push_back( { 3.95 * b, 2, 0, 0 } ), e.push_back( { 4.0 * b, 2, 1, 0 } );
    chord( 4 * b, 4 * b, { 40, 50, 55, 59, 62 }, 78 );  // Em7
    e.push_back( { 7.95 * b, 2, 0, 0 } ), e.push_back( { 8.0 * b, 2, 1, 0 } );
    chord( 8 * b, 4 * b, { 38, 48, 53, 57, 60 }, 72 );  // Dm9
    int mel[] = { 72, 74, 76, 79, 77, 76, 74, 72 };
    for( int i = 0; i < 8; ++i ) e.push_back( { 8 * b + i * 0.5 * b, 0, mel[i], 60 + ( i % 3 ) * 14 } ), e.push_back( { 8 * b + ( i + 0.9 ) * 0.5 * b, 1, mel[i], 0 } );
    e.push_back( { 11.95 * b, 2, 0, 0 } ), e.push_back( { 12.0 * b, 2, 1, 0 } );
    chord( 12 * b, 5 * b, { 43, 53, 57, 60, 65 }, 66 ); // G7sus
    e.push_back( { 17.0 * b, 2, 0, 0 } );
    std::sort( e.begin(), e.end(), []( auto& x, auto& y ) { return x.t < y.t; } );
    return e;
}

// Every key from soft to hard (the "touch" demo).
static std::vector<Ev> touch()
{
    std::vector<Ev> e;
    double t = 0;
    for( int vel : { 20, 40, 60, 80, 100, 127 } )
    {
        e.push_back( { t, 0, 60, vel } ), e.push_back( { t + 0.9, 1, 60, 0 } );
        t += 1.0;
    }
    for( int n = 21; n <= 108; n += 5 ) e.push_back( { t, 0, n, 90 } ), e.push_back( { t + 0.35, 1, n, 0 } ), t += 0.25;
    e.push_back( { t + 0.5, 0, 33, 110 } ), e.push_back( { t + 6.5, 1, 33, 0 } ); // a long low note
    return e;
}

static double render( Engine& eng, const std::vector<Ev>& ev, double seconds, int rate, std::vector<float>& L, std::vector<float>& R )
{
    const int total = (int)( seconds * rate );
    L.assign( (size_t)total, 0.f ), R.assign( (size_t)total, 0.f );
    size_t k = 0;
    double busy = 0;
    for( int pos = 0; pos < total; )
    {
        int end = std::min( total, pos + 256 );
        while( k < ev.size() && (int)( ev[k].t * rate ) <= pos )
        {
            const auto& x = ev[k++];
            if( x.type == 0 ) eng.noteOn( x.a, x.b );
            else if( x.type == 1 ) eng.noteOff( x.a );
            else if( x.type == 2 ) eng.setSustain( x.a != 0 );
        }
        if( k < ev.size() ) end = std::min( end, std::max( pos + 1, (int)( ev[k].t * rate ) ) );
        const auto t0 = std::chrono::steady_clock::now();
        eng.render( L.data() + pos, R.data() + pos, end - pos );
        busy += std::chrono::duration<double>( std::chrono::steady_clock::now() - t0 ).count();
        pos = end;
    }
    return busy;
}

int main( int argc, char** argv )
{
    if( argc < 3 ) { std::fprintf( stderr, "usage: piano_render bank.obzpiano out_dir [preset numbers]\n" ); return 1; }
    std::ifstream in( argv[1], std::ios::binary );
    std::vector<char> data( ( std::istreambuf_iterator<char>( in ) ), {} );
    auto bank = sharedBank( data.data(), data.size() );
    if( !bank ) { std::fprintf( stderr, "could not read the bank\n" ); return 1; }
    const std::string out = argv[2];
    const int rate = 48000;

    // single note N V seconds: one dry note (for checking the join against the recording)
    if( argc >= 6 && std::string( argv[3] ) == "note" )
    {
        Engine eng;
        eng.setBank( bank );
        eng.prepare( rate );
        for( int i = 0; i < NumParams; ++i ) eng.setParam( i, presets()[0].v[(size_t)i] );
        eng.setParam( Room, 0.f );
        std::vector<float> L, R;
        const double secs = std::atof( argv[6 < argc ? 6 : 5] );
        render( eng, { { 0.0, 0, std::atoi( argv[4] ), std::atoi( argv[5] ) } }, secs, rate, L, R );
        writeWav( out, L, R, rate );
        return 0;
    }

    std::vector<int> which;
    for( int i = 3; i < argc; ++i ) which.push_back( std::atoi( argv[i] ) );
    if( which.empty() ) for( int i = 0; i < (int)presets().size(); ++i ) which.push_back( i );

    int failures = 0;
    for( int p : which )
    {
        Engine eng;
        eng.setBank( bank );
        eng.prepare( rate );
        for( int i = 0; i < NumParams; ++i ) eng.setParam( i, presets()[(size_t)p].v[(size_t)i] );
        std::vector<float> L, R;
        const double secs = 17.5 * 60.0 / 78 + 3;
        const double busy = render( eng, phrase(), secs, rate, L, R );
        float peak = 0;
        bool  finite = true;
        for( size_t i = 0; i < L.size(); ++i ) peak = std::max( { peak, std::abs( L[i] ), std::abs( R[i] ) } ), finite &= std::isfinite( L[i] ) && std::isfinite( R[i] );
        std::string name = presets()[(size_t)p].name;
        for( auto& c : name ) if( c == ' ' ) c = '_';
        writeWav( out + "/" + std::to_string( p + 1 ) + "_" + name + ".wav", L, R, rate );
        const bool ok = finite && peak > 0.05f && peak < 1.0f;
        failures += ok ? 0 : 1;
        std::printf( "%-16s peak %.3f  cpu %.1f%% of one core  %s\n", presets()[(size_t)p].name, peak, 100.0 * busy / secs, ok ? "ok" : "FAIL" );
    }
    {
        Engine eng;
        eng.setBank( bank );
        eng.prepare( rate );
        for( int i = 0; i < NumParams; ++i ) eng.setParam( i, presets()[0].v[(size_t)i] );
        eng.setParam( Room, 0.f );
        std::vector<float> L, R;
        render( eng, touch(), 33, rate, L, R );
        writeWav( out + "/touch_and_range.wav", L, R, rate );
    }
    return failures;
}
