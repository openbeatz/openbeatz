// Renders test and demo WAVs for Tine 3.0 / Reed 3.0 from a private sample bank, and checks the
// hand-over from the recording to the modelled tail. The bank and these WAVs hold audio from the
// sample pack: keep them on your own computer.
//
//   cd plugins/epiano/engine
//   c++ -std=c++17 -O2 -I . tools/render_gen3.cpp -o render_gen3
//   ./render_gen3 <bank.obzbank> <tine|reed> <out_dir>
//
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "EPianoEngine.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace openbeat::epiano;

static void writeWav( const std::string& Path, const std::vector<float>& L, const std::vector<float>& R, int Rate )
{
    FILE* f = std::fopen( Path.c_str(), "wb" );
    if( !f ) return;
    const uint32_t n = (uint32_t)L.size(), dataBytes = n * 4;
    auto u32 = [&]( uint32_t v ) { std::fwrite( &v, 4, 1, f ); };
    auto u16 = [&]( uint16_t v ) { std::fwrite( &v, 2, 1, f ); };
    std::fwrite( "RIFF", 1, 4, f ), u32( 36 + dataBytes ), std::fwrite( "WAVEfmt ", 1, 8, f );
    u32( 16 ), u16( 1 ), u16( 2 ), u32( (uint32_t)Rate ), u32( (uint32_t)Rate * 4 ), u16( 4 ), u16( 16 );
    std::fwrite( "data", 1, 4, f ), u32( dataBytes );
    for( uint32_t i = 0; i < n; ++i )
    {
        int16_t l = (int16_t)std::lround( std::clamp( L[i], -1.f, 1.f ) * 32767.f );
        int16_t r = (int16_t)std::lround( std::clamp( R[i], -1.f, 1.f ) * 32767.f );
        std::fwrite( &l, 2, 1, f ), std::fwrite( &r, 2, 1, f );
    }
    std::fclose( f );
}

struct Note
{
    double start, length;
    int    note, vel;
};

static void render( Engine& e, const std::vector<Note>& notes, double seconds, std::vector<float>& L, std::vector<float>& R, bool pedal = false )
{
    const int rate = 48000, block = 256;
    const int total = (int)( seconds * rate );
    L.assign( (size_t)total, 0.f ), R.assign( (size_t)total, 0.f );
    e.prepare( rate );
    struct Ev { int at; bool on; int note, vel; };
    std::vector<Ev> ev;
    for( const auto& n : notes )
        ev.push_back( { (int)( n.start * rate ), true, n.note, n.vel } ), ev.push_back( { (int)( ( n.start + n.length ) * rate ), false, n.note, 0 } );
    if( pedal ) e.setSustain( false );
    for( int pos = 0; pos < total; pos += block )
    {
        const int n = std::min( block, total - pos );
        for( const auto& x : ev )
            if( x.at >= pos && x.at < pos + n ) x.on ? e.noteOn( x.note, x.vel ) : e.noteOff( x.note );
        e.render( L.data() + pos, R.data() + pos, n );
    }
}

static std::vector<char> readFile( const char* p )
{
    std::vector<char> d;
    if( FILE* f = std::fopen( p, "rb" ) )
    {
        std::fseek( f, 0, SEEK_END );
        d.resize( (size_t)std::ftell( f ) );
        std::fseek( f, 0, SEEK_SET );
        if( std::fread( d.data(), 1, d.size(), f ) != d.size() ) d.clear();
        std::fclose( f );
    }
    return d;
}

int main( int argc, char** argv )
{
    if( argc < 4 ) { std::printf( "usage: render_gen3 bank.obzbank tine|reed out_dir\n" ); return 1; }
    const bool        reed = std::string( argv[2] ) == "reed";
    const std::string out  = argv[3];
    const auto        data = readFile( argv[1] );
    Engine            e;
    if( !e.loadBank( data.data(), data.size(), reed ? 3 : 2 ) ) { std::printf( "not a valid bank\n" ); return 1; }
    const std::string tag = reed ? "Reed3" : "Tine3";
    int failures = 0;

    auto setup = [&]( float drive, float warmth )
    {
        for( int i = 0; i < (int)factoryPresets().size(); ++i )
            if( std::string( factoryPresets()[(size_t)i].name ) == ( reed ? "Reed 3.0 Warm" : "Tine 3.0 Warm" ) ) e.loadPreset( i );
        e.setParam( Drive, drive );
        e.setParam( Warmth, warmth );
        e.setParam( TremDepth, 0.f );
        e.setParam( Chorus, 0.f );
    };
    std::vector<float> L, R;

    // 1. Touch: three keys, soft to hard in 12 steps, each held 1.1 s then released.
    for( int key : { 48, 60, 72 } )
    {
        setup( 0.2f, 0.5f );
        std::vector<Note> notes;
        for( int i = 0; i < 12; ++i ) notes.push_back( { 0.2 + i * 1.5, 1.1, key, 8 + i * 11 } );
        render( e, notes, 18.5, L, R );
        writeWav( out + "/" + tag + "_touch_" + std::to_string( key ) + ".wav", L, R, 48000 );
    }

    // 2. Long notes: the recording hands over to the modelled ring. Check there is no jump.
    for( int key : { 33, 45, 57, 69, 81 } )
    {
        setup( 0.f, 0.5f );
        render( e, { { 0.1, 9.0, key, 100 } }, 10.0, L, R );
        // largest step in the 50 ms level envelope from 1 s to the key-up
        const int hop = 2400;
        float prev = -200.f, worst = 0.f;
        for( size_t i = 48000; i + hop < (size_t)( 9.1 * 48000 ); i += hop )
        {
            float ss = 0;
            for( int k = 0; k < hop; ++k ) ss += L[i + k] * L[i + k];
            const float db = 10.f * std::log10( ss / hop + 1e-14f );
            if( prev > -90.f && db > -80.f ) worst = std::max( worst, std::fabs( db - prev ) );
            prev = db;
        }
        std::printf( "%s long %d: biggest 50 ms level step while held: %.2f dB\n", tag.c_str(), key, worst );
        if( worst > 3.f ) ++failures;
        writeWav( out + "/" + tag + "_long_" + std::to_string( key ) + ".wav", L, R, 48000 );
    }

    // 3. Drive: the same phrase at Drive 0, 0.35, 0.6, 0.8 (warmth natural), played with feel.
    const std::vector<Note> phrase = {
        { 0.0, 1.8, 41, 70 }, { 0.0, 1.8, 57, 55 }, { 0.02, 1.8, 60, 62 }, { 0.03, 1.8, 64, 58 }, { 0.05, 1.8, 67, 66 },
        { 2.0, 1.8, 40, 92 }, { 2.0, 1.8, 55, 85 }, { 2.01, 1.8, 59, 88 }, { 2.03, 1.8, 62, 90 }, { 2.04, 1.8, 67, 96 },
        { 4.0, 0.3, 72, 40 }, { 4.4, 0.3, 74, 60 }, { 4.8, 0.3, 76, 80 }, { 5.2, 0.9, 79, 110 },
        { 6.3, 2.5, 38, 115 }, { 6.3, 2.5, 53, 105 }, { 6.31, 2.5, 57, 110 }, { 6.32, 2.5, 60, 112 }, { 6.33, 2.5, 64, 120 },
    };
    for( float d : { 0.f, 0.35f, 0.6f, 0.8f } )
    {
        setup( d, 0.5f );
        render( e, phrase, 10.0, L, R );
        float pk = 0;
        for( float x : L ) pk = std::max( pk, std::fabs( x ) );
        std::printf( "%s drive %.2f: peak %.2f\n", tag.c_str(), d, pk );
        char name[64];
        std::snprintf( name, sizeof name, "_drive_%02d.wav", (int)std::lround( d * 100 ) );
        writeWav( out + "/" + tag + name, L, R, 48000 );
    }
    std::printf( failures ? "%d check(s) failed\n" : "all checks passed\n", failures );
    return failures ? 1 : 0;
}
