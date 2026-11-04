// Renders demo WAV files from the electric piano engine and runs basic checks,
// without building KICK. Build and run:
//
//   cd Kick/modules/engine/audio_program/synth/epiano
//   c++ -std=c++17 -O2 -I . tools/epiano_render.cpp -o epiano_render
//   ./epiano_render out_dir
//
// Writes one WAV per factory preset (a short lofi chord progression) and exits non-zero if a check fails.
//
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "EPianoEngine.h"

#if defined( __SSE__ ) || defined( __x86_64__ )
    #include <pmmintrin.h>
#endif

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

int main( int argc, char** argv )
{
#if defined( __SSE__ ) || defined( __x86_64__ )
    // Flush tiny numbers to zero, as KICK does on its audio thread (keeps this tool fast).
    _MM_SET_FLUSH_ZERO_MODE( _MM_FLUSH_ZERO_ON );
    _MM_SET_DENORMALS_ZERO_MODE( _MM_DENORMALS_ZERO_ON );
#endif
    const std::string out  = argc > 1 ? argv[1] : ".";
    const int         rate = 48000, block = 480; // KICK runs 480-sample blocks at 48 kHz
    int               failures = 0;

    // 80 BPM, one chord per bar: Fmaj9, Em7, Dm9, Cmaj7, then a small melody on top.
    const double beat = 60.0 / 80.0, bar = beat * 4;
    std::vector<Note> song;
    const int chords[4][5] = { { 41, 53, 57, 60, 64 }, { 40, 52, 55, 59, 62 }, { 38, 50, 53, 57, 64 }, { 36, 52, 55, 59, 62 } };
    for( int b = 0; b < 4; ++b )
        for( int i = 0; i < 5; ++i )
            song.push_back( { b * bar + i * 0.012, bar * 0.92, chords[b][i], i == 0 ? 90 : 70 + 6 * i } );
    const int melody[8] = { 72, 69, 67, 69, 71, 67, 64, 67 };
    for( int i = 0; i < 8; ++i )
        song.push_back( { i * beat * 2 + beat, beat * 0.8, melody[i], 100 + ( i % 3 ) * 9 } );

    const double total = 4 * bar + 3.0; // let the last chord ring out
    const int    len   = (int)( total * rate );

    for( int pi = 0; pi < (int)factoryPresets().size(); ++pi )
    {
        Engine e;
        e.prepare( rate );
        e.loadPreset( pi );

        std::vector<float> L( len, 0.f ), R( len, 0.f );
        struct Ev { int at; bool on; int note, vel; };
        std::vector<Ev> evs;
        for( auto& n : song )
        {
            evs.push_back( { (int)( n.start * rate ), true, n.note, n.vel } );
            evs.push_back( { (int)( ( n.start + n.length ) * rate ), false, n.note, 0 } );
        }

        for( int pos = 0; pos < len; pos += block )
        {
            for( auto& ev : evs )
                if( ev.at >= pos && ev.at < pos + block )
                    ev.on ? e.noteOn( ev.note, ev.vel ) : e.noteOff( ev.note );
            e.render( &L[pos], &R[pos], std::min( block, len - pos ) );
        }

        float peak = 0;
        bool  bad  = false;
        for( int i = 0; i < len; ++i )
        {
            if( !std::isfinite( L[i] ) || !std::isfinite( R[i] ) ) bad = true;
            peak = std::max( { peak, std::fabs( L[i] ), std::fabs( R[i] ) } );
        }
        const char* name = factoryPresets()[pi].name;
        std::printf( "%-14s peak %.2f  voices left %d%s\n", name, peak, e.numActiveVoices(), bad ? "  NaN!" : "" );
        if( bad || peak < 0.05f || peak > 1.0f || e.numActiveVoices() != 0 ) ++failures;

        std::string file = name;
        for( auto& c : file ) if( c == ' ' || c == '&' ) c = '_';
        writeWav( out + "/" + file + ".wav", L, R, rate );
    }

    // Polyphony stress: 40 notes at once must not crash or blow up, and must fall silent after release.
    {
        Engine e;
        e.prepare( rate );
        std::vector<float> L( block ), R( block );
        for( int n = 30; n < 70; ++n ) e.noteOn( n, 127 );
        float peak = 0;
        for( int b = 0; b < 100; ++b )
        {
            std::fill( L.begin(), L.end(), 0.f ), std::fill( R.begin(), R.end(), 0.f );
            e.render( L.data(), R.data(), block );
            for( float s : L ) peak = std::max( peak, std::fabs( s ) );
        }
        e.allNotesOff();
        for( int b = 0; b < 1000; ++b ) e.render( L.data(), R.data(), block );
        std::printf( "stress         peak %.2f  voices left %d\n", peak, e.numActiveVoices() );
        if( !std::isfinite( peak ) || peak > 1.0f || e.numActiveVoices() != 0 ) ++failures;
    }

    std::printf( failures ? "FAILED (%d)\n" : "all checks passed\n", failures );
    return failures ? 1 : 0;
}
