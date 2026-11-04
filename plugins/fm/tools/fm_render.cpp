// Renders demo WAVs of the OpenBeatz FM factory sounds (or a .syx file) without any host,
// and prints a few numbers to sanity-check each sound.
//   c++ -std=c++17 -O2 -I plugins/fm/engine plugins/fm/tools/fm_render.cpp -o fm_render
//   ./fm_render out_dir            (all factory presets)
//   ./fm_render out_dir bank.syx   (every patch in a .syx bank, plain knobs)
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "FMPresets.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

using namespace openbeat::fm;

static void writeWav( const std::string& path, const std::vector<float>& L, const std::vector<float>& R, int sr )
{
    std::ofstream f( path, std::ios::binary );
    auto u32 = [&]( uint32_t v ) { f.write( (const char*)&v, 4 ); };
    auto u16 = [&]( uint16_t v ) { f.write( (const char*)&v, 2 ); };
    const uint32_t n = (uint32_t)L.size();
    f.write( "RIFF", 4 ); u32( 36 + n * 4 ); f.write( "WAVEfmt ", 8 ); u32( 16 ); u16( 1 ); u16( 2 );
    u32( (uint32_t)sr ); u32( (uint32_t)sr * 4 ); u16( 4 ); u16( 16 ); f.write( "data", 4 ); u32( n * 4 );
    for( uint32_t i = 0; i < n; ++i )
        for( float s : { L[i], R[i] } )
        {
            const int v = (int)std::lround( std::clamp( s, -1.f, 1.f ) * 32767.f );
            u16( (uint16_t)(int16_t)v );
        }
}

static double lastRms = 0;
struct Event { double t; int note, vel; bool on; };

// A little neosoul phrase: Dm9 - G13 voicings, then a melody line, then single notes low and high.
static std::vector<Event> phrase( int mode )
{
    std::vector<Event> e;
    auto chord = [&]( double t, double len, std::initializer_list<int> notes, int vel ) {
        double s = 0;
        for( int n : notes ) { e.push_back( { t + s, n, vel, true } ); e.push_back( { t + len, n, 0, false } ); s += 0.012; }
    };
    if( mode == Poly )
    {
        chord( 0.0, 1.6, { 50, 57, 60, 64, 65 }, 92 );   // Dm9
        chord( 1.8, 1.6, { 43, 53, 57, 59, 64 }, 70 );   // G13
        chord( 3.6, 1.0, { 48, 55, 59, 62, 64 }, 110 );  // Cmaj9
        int t = 0;
        for( int n : { 72, 74, 77, 76, 74, 72 } ) { e.push_back( { 4.8 + t * 0.22, n, 60 + t * 10, true } ); e.push_back( { 4.8 + t * 0.22 + 0.2, n, 0, false } ); ++t; }
        e.push_back( { 6.3, 36, 100, true } ); e.push_back( { 7.3, 36, 0, false } );
        e.push_back( { 7.4, 84, 30, true } );  e.push_back( { 8.0, 84, 0, false } );
        e.push_back( { 8.1, 84, 127, true } ); e.push_back( { 8.7, 84, 0, false } );
    }
    else // bass / lead line with slides
    {
        const int line[] = { 38, 38, 41, 43, 45, 43, 41, 36 };
        const int add = mode == Legato ? 24 : 0;
        for( int i = 0; i < 8; ++i )
        {
            const double t = i * 0.45;
            e.push_back( { t, line[i] + add, 80 + ( i % 3 ) * 15, true } );
            e.push_back( { t + ( i % 2 ? 0.5 : 0.3 ), line[i] + add, 0, false } ); // some overlap = legato slide
        }
    }
    std::sort( e.begin(), e.end(), []( auto& a, auto& b ) { return a.t < b.t || ( a.t == b.t && !a.on && b.on ); } );
    return e;
}

static void render( const std::string& path, const Patch& p, const Macros& m, int mode, double seconds, bool quiet = false )
{
    const int sr = 48000;
    Engine    eng;
    eng.prepare( sr );
    eng.setPatch( p );
    for( int i = 0; i < NumMacros; ++i ) eng.setMacro( i, m[(size_t)i] );
    eng.setVoiceMode( mode );

    const auto ev = phrase( mode );
    std::vector<float> L( (size_t)( seconds * sr ) ), R( L.size() );
    size_t ei = 0, pos = 0;
    float peak = 0, rms = 0, zc = 0;
    while( pos < L.size() )
    {
        while( ei < ev.size() && (size_t)( ev[ei].t * sr ) <= pos )
        {
            if( ev[ei].on ) eng.noteOn( ev[ei].note, ev[ei].vel ); else eng.noteOff( ev[ei].note );
            ++ei;
        }
        size_t end = std::min( L.size(), pos + 256 );
        if( ei < ev.size() ) end = std::min( end, std::max( pos + 1, (size_t)( ev[ei].t * sr ) ) );
        eng.render( L.data() + pos, R.data() + pos, (int)( end - pos ) );
        pos = end;
    }
    float prev = 0;
    for( size_t i = 0; i < L.size(); ++i )
    {
        peak = std::max( peak, std::fabs( L[i] ) );
        rms += L[i] * L[i];
        if( ( L[i] > 0 ) != ( prev > 0 ) ) zc += 1;
        prev = L[i];
        if( !std::isfinite( L[i] ) ) { peak = 99; break; }
    }
    rms = std::sqrt( rms / L.size() );
    float tail = 0;
    for( size_t i = L.size() - sr / 4; i < L.size(); ++i ) tail = std::max( tail, std::fabs( L[i] ) );
    if( quiet ) // calibration: rms of the first 2 seconds
    {
        double e = 0; size_t n = (size_t)( 2.0 * sr );
        for( size_t i = 0; i < n; ++i ) e += 0.5 * ( L[i] * L[i] + R[i] * R[i] );
        lastRms = std::sqrt( e / n );
        return;
    }
    if( !quiet )
        std::printf( "%-20s peak %.2f  rms %.3f  brightness(zc/s) %5.0f  tail %.4f  voices left %d\n",
                     path.substr( path.find_last_of( '/' ) + 1 ).c_str(), peak, rms, zc / seconds, tail, eng.activeVoices() );
    writeWav( path, L, R, sr );
}

int main( int argc, char** argv )
{
    const std::string out = argc > 1 ? argv[1] : ".";
    if( argc > 2 )
    {
        std::ifstream f( argv[2], std::ios::binary );
        std::vector<uint8_t> data( ( std::istreambuf_iterator<char>( f ) ), {} );
        const auto patches = readSysex( data.data(), data.size() );
        std::printf( "%zu patches in %s\n", patches.size(), argv[2] );
        int i = 0;
        for( const auto& p : patches )
        {
            char name[256];
            std::snprintf( name, sizeof name, "%s/%02d_%s.wav", out.c_str(), ++i, p.displayName().c_str() );
            for( char* c = name + out.size() + 1; *c; ++c ) if( *c == ' ' || *c == '/' ) *c = '_';
            render( name, p, neutralMacros(), Poly, 10.0 );
        }
        return 0;
    }

    if( out == "--calibrate" ) // suggest Level knob values so presets come out about equally loud
    {
        for( const auto& pr : factoryPresets() )
        {
            Macros m = pr.macros; m[Level] = 0.5f;
            render( "/dev/null", pr.patch, m, pr.voiceMode, 2.5, true );
            const double want = pr.voiceMode == Poly ? 0.11 : 0.10;
            const double lvl = 0.5 * std::sqrt( want / std::max( 1e-6, lastRms ) );
            std::printf( "%-20s rms %.3f  -> Level %.2f (now %.2f)\n", pr.name.c_str(), lastRms, lvl, pr.macros[Level] );
        }
        return 0;
    }

    // Round trip: every factory patch survives .syx export and import unchanged.
    int bad = 0;
    std::vector<Patch> all;
    for( const auto& pr : factoryPresets() ) all.push_back( pr.patch );
    const auto bank = writeBankSysex( all );
    const auto back = readSysex( bank.data(), bank.size() );
    for( size_t i = 0; i < all.size(); ++i )
        if( packVoice( all[i] ) != packVoice( back[i] ) ) { std::printf( "round trip FAILED for %s\n", all[i].name ); ++bad; }
    const auto single = writeVoiceSysex( all[0] );
    if( readSysex( single.data(), single.size() ).size() != 1 ) { std::printf( "single voice read FAILED\n" ); ++bad; }
    std::printf( "sysex round trip: %s (%zu patches)\n", bad ? "FAIL" : "ok", all.size() );
    std::ofstream( out + "/OpenBeatz_FM_factory.syx", std::ios::binary ).write( (const char*)bank.data(), (std::streamsize)bank.size() );

    for( const auto& pr : factoryPresets() )
    {
        std::string n = pr.name;
        for( auto& c : n ) if( c == ' ' ) c = '_';
        render( out + "/" + n + ".wav", pr.patch, pr.macros, pr.voiceMode, pr.voiceMode == Poly ? 10.0 : 5.0 );
    }
    return bad ? 1 : 0;
}
