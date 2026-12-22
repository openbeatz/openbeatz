// OB Palette offline renderer / checker.
// SPDX-License-Identifier: AGPL-3.0-or-later
//
//   palette_render in.wav out.wav scene=<n> | tone=<t> ta=.. motion=<t> rate=.. ma=.. md=.. space=<t> time=.. sa=.. sd=..
//                  tex=<t> xa=.. style=.. tilt=.. sense=.. amount=.. tonem=.. speed=.. drift=.. mix=.. bpm=.. tail=<sec>
//   palette_render --check          run every effect at several settings on noise + clicks, report peak / RMS / NaN / CPU
//   palette_render --scenes         list scene names
// Types are numbers 0..4 or -1 for off.
#include "../engine/PaletteEngine.h"

#include <chrono>
#if defined(__SSE__)
#include <xmmintrin.h>
#endif
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

static bool readWav( const char* path, std::vector<float>& L, std::vector<float>& R, int& sr )
{
    FILE* f = std::fopen( path, "rb" );
    if( !f ) return false;
    std::vector<uint8_t> d;
    uint8_t              buf[65536];
    size_t               k;
    while( ( k = std::fread( buf, 1, sizeof buf, f ) ) > 0 ) d.insert( d.end(), buf, buf + k );
    std::fclose( f );
    if( d.size() < 44 || std::memcmp( d.data(), "RIFF", 4 ) ) return false;
    int    ch = 2, bits = 16, fmt = 1;
    size_t p  = 12;
    while( p + 8 <= d.size() )
    {
        const uint32_t sz = d[p + 4] | d[p + 5] << 8 | d[p + 6] << 16 | (uint32_t)d[p + 7] << 24;
        if( !std::memcmp( &d[p], "fmt ", 4 ) )
        {
            fmt = d[p + 8] | d[p + 9] << 8, ch = d[p + 10] | d[p + 11] << 8;
            sr = (int)( d[p + 12] | d[p + 13] << 8 | d[p + 14] << 16 | (uint32_t)d[p + 15] << 24 ), bits = d[p + 22] | d[p + 23] << 8;
            if( fmt == 0xFFFE ) fmt = d[p + 32] | d[p + 33] << 8;
        }
        else if( !std::memcmp( &d[p], "data", 4 ) )
        {
            const size_t bps = (size_t)bits / 8, frames = std::min<size_t>( sz, d.size() - p - 8 ) / ( bps * (size_t)ch );
            L.resize( frames ), R.resize( frames );
            const uint8_t* s = &d[p + 8];
            for( size_t i = 0; i < frames; ++i )
                for( int c = 0; c < std::min( ch, 2 ); ++c )
                {
                    const uint8_t* q = s + ( i * (size_t)ch + (size_t)c ) * bps;
                    float          v = 0;
                    if( fmt == 3 && bits == 32 ) std::memcpy( &v, q, 4 );
                    else if( bits == 16 ) v = (float)(int16_t)( q[0] | q[1] << 8 ) / 32768.f;
                    else if( bits == 24 ) v = (float)( (int32_t)( (uint32_t)q[0] << 8 | (uint32_t)q[1] << 16 | (uint32_t)q[2] << 24 ) >> 8 ) / 8388608.f;
                    else if( bits == 32 ) v = (float)(int32_t)( q[0] | q[1] << 8 | q[2] << 16 | (uint32_t)q[3] << 24 ) / 2147483648.f;
                    ( c ? R : L )[i] = v;
                }
            if( ch == 1 ) R = L;
            return true;
        }
        p += 8 + sz + ( sz & 1 );
    }
    return false;
}

static void writeWav( const char* path, const std::vector<float>& L, const std::vector<float>& R, int sr )
{
    FILE* f = std::fopen( path, "wb" );
    if( !f ) return;
    const uint32_t n = (uint32_t)L.size(), data = n * 4;
    auto           u32 = [&]( uint32_t v ) { std::fwrite( &v, 4, 1, f ); };
    auto           u16 = [&]( uint16_t v ) { std::fwrite( &v, 2, 1, f ); };
    std::fwrite( "RIFF", 1, 4, f ), u32( 36 + data ), std::fwrite( "WAVEfmt ", 1, 8, f );
    u32( 16 ), u16( 1 ), u16( 2 ), u32( (uint32_t)sr ), u32( (uint32_t)sr * 4 ), u16( 4 ), u16( 16 );
    std::fwrite( "data", 1, 4, f ), u32( data );
    for( uint32_t i = 0; i < n; ++i )
    {
        int16_t a = (int16_t)std::lrint( obp::clampf( L[i], -1.f, 1.f ) * 32767.f ), b = (int16_t)std::lrint( obp::clampf( R[i], -1.f, 1.f ) * 32767.f );
        std::fwrite( &a, 2, 1, f ), std::fwrite( &b, 2, 1, f );
    }
    std::fclose( f );
}

static void check()
{
    const int   sr = 48000, n = sr * 4, blk = 128;
    const char* modNames[4] = { "Tone", "Motion", "Space", "Texture" };
    // test signal: plucked-ish noise bursts + a sine chord, -12 dBFS peaks
    std::vector<float> L( (size_t)n ), R( (size_t)n );
    obp::Rng           rng( 5 );
    for( int i = 0; i < n; ++i )
    {
        const float t = (float)i / sr, ph = std::fmod( t, 0.5f );
        const float env = std::exp( -ph * 6.f ) * ( t < 3.f ? 1.f : 0.f );
        const float s   = 0.12f * ( std::sin( obp::kTwoPi * 196.f * t ) + std::sin( obp::kTwoPi * 247.f * t ) + std::sin( obp::kTwoPi * 294.f * t ) );
        L[(size_t)i] = R[(size_t)i] = env * ( s + 0.05f * rng.bi() );
    }
    double inRms = 0;
    for( float v : L ) inRms += v * v;
    inRms = std::sqrt( inRms / n );
    std::printf( "input rms %.1f dB\n", 20 * std::log10( inRms ) );
    double worstUs = 0;
    for( int mod = 0; mod < 4; ++mod )
        for( int type = 0; type < 5; ++type )
            for( float a : { 0.f, 0.5f, 1.f } )
                for( float k : { 0.f, 0.5f, 1.f } )
                {
                    obp::PaletteEngine e;
                    e.prepare( (float)sr, blk );
                    obp::ModuleSettings s;
                    s.toneType = s.motionType = s.spaceType = s.textureType = obp::kOff;
                    if( mod == 0 ) s.toneType = type, s.toneAmt = a, s.tilt = k;
                    if( mod == 1 ) s.motionType = type, s.motionAmt = a, s.rate = k, s.motionDrift = 0.5f;
                    if( mod == 2 ) s.spaceType = type, s.spaceAmt = a, s.time = k, s.spaceDrift = 0.5f;
                    if( mod == 3 ) s.textureType = type, s.textureAmt = a, s.filterStyle = (int)( k * 2.f );
                    std::vector<float> l = L, r = R;
                    const auto         t0 = std::chrono::steady_clock::now();
                    for( int i = 0; i < n; i += blk ) e.processResolved( l.data() + i, r.data() + i, std::min( blk, n - i ), s, 1.f, 1.f, 120.0, false );
                    const double us = std::chrono::duration<double, std::micro>( std::chrono::steady_clock::now() - t0 ).count();
                    double       rms = 0, peak = 0;
                    bool         bad = false;
                    for( int i = 0; i < n; ++i )
                    {
                        if( !std::isfinite( l[(size_t)i] ) || !std::isfinite( r[(size_t)i] ) ) bad = true;
                        rms += l[(size_t)i] * l[(size_t)i];
                        peak = std::max( peak, (double)std::fabs( l[(size_t)i] ) );
                    }
                    rms = std::sqrt( rms / n );
                    const double cpu = us / ( 1e6 * n / sr ) * 100.0;
                    worstUs          = std::max( worstUs, cpu );
                    std::printf( "%-7s type %d amt %.1f knob %.1f  rms %6.1f dB (%+5.1f)  peak %5.2f  cpu %.2f%%%s\n", modNames[mod], type, a, k, 20 * std::log10( rms + 1e-12 ),
                                 20 * std::log10( ( rms + 1e-12 ) / inRms ), peak, cpu, bad ? "  NaN!!" : "" );
                }
    std::printf( "worst single-module cpu %.2f%% of one x86 core\n", worstUs );
}

int main( int argc, char** argv )
{
#if defined(__SSE__)
    _mm_setcsr( _mm_getcsr() | 0x8040 ); // flush denormals, as the MPC plugin framework does
#endif
    if( argc > 1 && !std::strcmp( argv[1], "--check" ) ) { check(); return 0; }
    if( argc > 1 && !std::strcmp( argv[1], "--scenes" ) )
    {
        int i = 0;
        for( auto& s : obp::scenes() ) std::printf( "%2d %s\n", i++, s.name );
        return 0;
    }
    if( argc < 3 ) { std::fprintf( stderr, "usage: palette_render in.wav out.wav key=value...\n" ); return 1; }
    std::vector<float> L, R;
    int                sr = 48000;
    if( !readWav( argv[1], L, R, sr ) ) { std::fprintf( stderr, "can't read %s\n", argv[1] ); return 1; }
    obp::ModuleSettings s;
    obp::Macros         m;
    double              bpm = 90, tail = 2.0;
    std::string         sweep; // name of a setting to sweep 0 -> 1 over the file (tests knob moves)
    bool                sync = false;
    for( int i = 3; i < argc; ++i )
    {
        std::string a = argv[i];
        const auto  eq = a.find( '=' );
        if( eq == std::string::npos ) continue;
        const std::string k = a.substr( 0, eq );
        const float       v = std::strtof( a.c_str() + eq + 1, nullptr );
        if( k == "sweep" ) { sweep = a.substr( eq + 1 ); continue; }
        if( k == "scene" ) m.scene = (int)v;
        else if( k == "tone" ) s.toneType = (int)v;
        else if( k == "ta" ) s.toneAmt = v;
        else if( k == "motion" ) s.motionType = (int)v;
        else if( k == "rate" ) s.rate = v;
        else if( k == "ma" ) s.motionAmt = v;
        else if( k == "md" ) s.motionDrift = v;
        else if( k == "space" ) s.spaceType = (int)v;
        else if( k == "time" ) s.time = v;
        else if( k == "sa" ) s.spaceAmt = v;
        else if( k == "sd" ) s.spaceDrift = v;
        else if( k == "tex" ) s.textureType = (int)v;
        else if( k == "xa" ) s.textureAmt = v;
        else if( k == "style" ) s.filterStyle = (int)v;
        else if( k == "tilt" ) s.tilt = v;
        else if( k == "sense" ) s.sense = v;
        else if( k == "order" ) s.order = (int)v;
        else if( k == "amount" ) m.amount = v;
        else if( k == "tonem" ) m.tone = v;
        else if( k == "speed" ) m.speed = v;
        else if( k == "drift" ) m.drift = v;
        else if( k == "mix" ) m.mix = v;
        else if( k == "out" ) m.output = obp::dbToGain( v );
        else if( k == "bpm" ) bpm = v;
        else if( k == "sync" ) sync = v > 0.5f;
        else if( k == "tail" ) tail = v;
        else if( k == "gain" ) { for( auto& x : L ) x *= obp::dbToGain( v ); for( auto& x : R ) x *= obp::dbToGain( v ); }
    }
    const size_t extra = (size_t)( tail * sr );
    L.resize( L.size() + extra, 0.f ), R.resize( R.size() + extra, 0.f );
    obp::PaletteEngine e;
    e.prepare( (float)sr, 256 );
    const int n = (int)L.size();
    const int body = n - (int)extra;
    for( int i = 0; i < n; i += 128 )
    {
        if( !sweep.empty() )
        {
            const float t = obp::clamp01( (float)i / (float)std::max( 1, body ) );
            if( sweep == "ta" ) s.toneAmt = t;
            else if( sweep == "tilt" ) s.tilt = t;
            else if( sweep == "rate" ) s.rate = t;
            else if( sweep == "ma" ) s.motionAmt = t;
            else if( sweep == "md" ) s.motionDrift = t;
            else if( sweep == "time" ) s.time = t;
            else if( sweep == "sa" ) s.spaceAmt = t;
            else if( sweep == "sd" ) s.spaceDrift = t;
            else if( sweep == "xa" ) s.textureAmt = t;
            else if( sweep == "amount" ) m.amount = t;
            else if( sweep == "speed" ) m.speed = t;
            else if( sweep == "mix" ) m.mix = t;
        }
        e.process( L.data() + i, R.data() + i, std::min( 128, n - i ), s, m, bpm, sync );
    }
    writeWav( argv[2], L, R, sr );
    return 0;
}
