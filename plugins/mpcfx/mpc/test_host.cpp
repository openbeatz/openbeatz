// Test host for the OpenBeatz MPC effects (VST2 ABI, loads the .so like an MPC does).
// SPDX-License-Identifier: AGPL-3.0-or-later
//
//   g++ -std=c++17 -O2 -I$MPC_SDK/framework test_host.cpp -ldl -o test_host
//   ./test_host plugin.so                      checks: rows, dials, presets, save/load, random knob storm, CPU
//   ./test_host plugin.so render in.wav out.wav [preset=N] [p<index>=<0..1>] ...
//                                              renders a 16/24-bit or float WAV through the plugin (offline demos)
#include "mpc_vst2_abi.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <string>
#include <vector>

static int    automates = 0;
static double gBpm = 92, gPpq = 0;
static bool   gPlaying = false;
static intptr_t hostCb( AEffect*, int32_t opcode, int32_t, intptr_t, void*, float )
{
    if( opcode == audioMasterVersion ) return 2400;
    if( opcode == audioMasterAutomate ) ++automates;
    if( opcode == audioMasterGetTime )
    {
        static VstTimeInfo ti{};
        ti.sampleRate = 48000, ti.tempo = gBpm, ti.ppqPos = gPpq;
        ti.flags = kVstTempoValid | kVstPpqPosValid | ( gPlaying ? kVstTransportPlaying : 0 );
        return (intptr_t)&ti;
    }
    return 0;
}

struct Wav
{
    int                rate = 48000, ch = 2;
    std::vector<float> l, r;
};
static bool readWav( const char* path, Wav& w )
{
    FILE* f = std::fopen( path, "rb" );
    if( !f ) return false;
    std::vector<uint8_t> d;
    uint8_t              b[65536];
    size_t               n;
    while( ( n = std::fread( b, 1, sizeof b, f ) ) > 0 ) d.insert( d.end(), b, b + n );
    std::fclose( f );
    if( d.size() < 44 || std::memcmp( d.data(), "RIFF", 4 ) || std::memcmp( d.data() + 8, "WAVE", 4 ) ) return false;
    int    fmt = 1, bits = 16;
    size_t p = 12;
    while( p + 8 <= d.size() )
    {
        uint32_t sz;
        std::memcpy( &sz, d.data() + p + 4, 4 );
        if( !std::memcmp( d.data() + p, "fmt ", 4 ) )
        {
            uint16_t v;
            std::memcpy( &v, d.data() + p + 8, 2 ), fmt = v;
            std::memcpy( &v, d.data() + p + 10, 2 ), w.ch = v;
            uint32_t sr;
            std::memcpy( &sr, d.data() + p + 12, 4 ), w.rate = (int)sr;
            std::memcpy( &v, d.data() + p + 22, 2 ), bits = v;
            if( fmt == 0xFFFE ) std::memcpy( &v, d.data() + p + 32, 2 ), fmt = v;
        }
        else if( !std::memcmp( d.data() + p, "data", 4 ) )
        {
            const size_t bps = (size_t)bits / 8, frames = std::min<size_t>( sz, d.size() - p - 8 ) / ( bps * (size_t)w.ch );
            const uint8_t* s = d.data() + p + 8;
            for( size_t i = 0; i < frames; ++i )
                for( int c = 0; c < std::min( w.ch, 2 ); ++c )
                {
                    const uint8_t* q = s + ( i * (size_t)w.ch + (size_t)c ) * bps;
                    float          x = 0;
                    if( fmt == 3 ) std::memcpy( &x, q, 4 );
                    else if( bits == 16 ) x = (int16_t)( q[0] | q[1] << 8 ) / 32768.f;
                    else if( bits == 24 ) x = (int32_t)( ( q[0] << 8 | q[1] << 16 | q[2] << 24 ) ) / 2147483648.f;
                    ( c == 0 ? w.l : w.r ).push_back( x );
                }
            if( w.ch == 1 ) w.r = w.l;
            return true;
        }
        p += 8 + sz + ( sz & 1 );
    }
    return false;
}
static void writeWav( const char* path, const Wav& w )
{
    FILE*          f  = std::fopen( path, "wb" );
    const uint32_t n  = (uint32_t)w.l.size(), data = n * 4, sr = (uint32_t)w.rate, br = sr * 4;
    auto           u32 = [&]( uint32_t v ) { std::fwrite( &v, 4, 1, f ); };
    auto           u16 = [&]( uint16_t v ) { std::fwrite( &v, 2, 1, f ); };
    std::fwrite( "RIFF", 1, 4, f ), u32( 36 + data ), std::fwrite( "WAVEfmt ", 1, 8, f ), u32( 16 ), u16( 1 ), u16( 2 ), u32( sr ), u32( br ), u16( 4 ), u16( 16 );
    std::fwrite( "data", 1, 4, f ), u32( data );
    for( uint32_t i = 0; i < n; ++i )
        for( float x : { w.l[i], w.r[i] } )
        {
            const int16_t s = (int16_t)std::lround( std::fmax( -1.f, std::fmin( 1.f, x ) ) * 32767.f );
            std::fwrite( &s, 2, 1, f );
        }
    std::fclose( f );
}

int main( int argc, char** argv )
{
    if( argc < 2 ) return 1;
    void* h = dlopen( argv[1], RTLD_NOW | RTLD_LOCAL );
    if( !h ) { std::printf( "dlopen: %s\n", dlerror() ); return 1; }
    auto main_ = (AEffect * ( * )( audioMasterCallback )) dlsym( h, "VSTPluginMain" );
    if( !main_ ) { std::printf( "no VSTPluginMain\n" ); return 1; }
    AEffect* e = main_( hostCb );
    if( !e || e->magic != kEffectMagic ) { std::printf( "bad effect\n" ); return 1; }
    auto d = [&]( int32_t op, int32_t idx = 0, intptr_t v = 0, void* p = nullptr, float o = 0 ) { return e->dispatcher( e, op, idx, v, p, o ); };
    auto disp = [&]( int i ) { char pd[256] = {}; d( effGetParamDisplay, i, 0, pd ); return std::string( pd ); };
    auto pname = [&]( int i ) { char pd[256] = {}; d( effGetParamName, i, 0, pd ); return std::string( pd ); };
    auto choices = [&]( int i ) { // how many steps a choice parameter has: count distinct display texts
        std::vector<std::string> seen;
        const float               keep = e->getParameter( e, i );
        for( int k = 0; k <= 400; ++k )
        {
            e->setParameter( e, i, k / 400.f );
            const std::string s = disp( i );
            if( seen.empty() || seen.back() != s ) seen.push_back( s );
        }
        e->setParameter( e, i, keep );
        return seen;
    };
    d( effOpen );
    d( effSetSampleRate, 0, 0, nullptr, 48000.f );
    d( effSetBlockSize, 0, 128 );
    d( effMainsChanged, 0, 1 );
    const float p0 = e->getParameter( e, 0 ); // the MPC's parameter-0 nudge
    e->setParameter( e, 0, 1.f ), e->setParameter( e, 0, p0 );
    char name[256] = {};
    d( effGetEffectName, 0, 0, name );

    if( argc >= 5 && std::string( argv[2] ) == "render" )
    {
        Wav in;
        if( !readWav( argv[3], in ) ) { std::printf( "can't read %s\n", argv[3] ); return 1; }
        d( effMainsChanged, 0, 0 ), d( effSetSampleRate, 0, 0, nullptr, (float)in.rate ), d( effMainsChanged, 0, 1 );
        for( int a = 5; a < argc; ++a )
        {
            std::string s = argv[a];
            const auto  eq = s.find( '=' );
            if( eq == std::string::npos ) continue;
            const std::string k = s.substr( 0, eq );
            const float       v = std::strtof( s.c_str() + eq + 1, nullptr );
            if( k == "preset" ) { const auto c = choices( 5 ); e->setParameter( e, 5, c.size() > 1 ? v / ( c.size() - 1 ) : 0.f ); }
            else if( k == "bpm" ) gBpm = v;
            else if( k[0] == 'p' ) e->setParameter( e, std::atoi( k.c_str() + 1 ), v );
        }
        gPlaying = true;
        Wav         out;
        out.rate    = in.rate;
        const int N = 128;
        const size_t tail = (size_t)in.rate * 3;
        in.l.resize( in.l.size() + tail ), in.r.resize( in.r.size() + tail );
        out.l.resize( in.l.size() ), out.r.resize( in.l.size() );
        for( size_t i = 0; i < in.l.size(); i += N )
        {
            const int n    = (int)std::min<size_t>( N, in.l.size() - i );
            float*    ins[2]  = { in.l.data() + i, in.r.data() + i };
            float*    outs[2] = { out.l.data() + i, out.r.data() + i };
            gPpq           = (double)i / in.rate * gBpm / 60.0;
            e->processReplacing( e, ins, outs, n );
        }
        // trim silence off the tail
        size_t last = out.l.size();
        while( last > 0 && std::fabs( out.l[last - 1] ) < 1e-4f && std::fabs( out.r[last - 1] ) < 1e-4f ) --last;
        out.l.resize( last ), out.r.resize( last );
        writeWav( argv[4], out );
        std::printf( "%s: rendered %s (preset %s)\n", name, argv[4], disp( 5 ).c_str() );
        return 0;
    }

    std::printf( "%s: %d params, latency %d\n", name, e->numParams, e->initialDelay );
    int        fail = 0;
    const auto rows = choices( 1 ), presets = choices( 5 );
    std::printf( "  Output (S+K3) %s | Presets (S+K2): ", disp( 0 ).c_str() );
    for( auto& p : presets ) std::printf( "%s, ", p.c_str() );
    std::printf( "\n" );
    for( size_t r = 0; r < rows.size(); ++r )
    {
        automates = 0;
        e->setParameter( e, 1, rows.size() > 1 ? r / float( rows.size() - 1 ) : 0.f );
        std::printf( "  row %-14s K1 %-16s K2 %-16s K3 %-16s\n", disp( 1 ).c_str(), disp( 2 ).c_str(), disp( 3 ).c_str(), disp( 4 ).c_str() );
        if( disp( 1 ) != rows[r] ) ++fail, std::printf( "  FAIL: row %zu shows %s\n", r, disp( 1 ).c_str() );
        if( automates < 3 ) ++fail, std::printf( "  FAIL: host not told about the dials\n" );
        for( int k = 2; k <= 4; ++k )
            if( disp( k ).size() > 16 ) std::printf( "  note: long dial text '%s'\n", disp( k ).c_str() );
    }
    // a dial keeps its value across a row change; it writes the stored setting
    if( rows.size() > 1 )
    {
        e->setParameter( e, 1, 0.f ), e->setParameter( e, 2, 0.83f );
        const std::string t = disp( 2 );
        e->setParameter( e, 1, 1.f ), e->setParameter( e, 1, 0.f );
        if( std::fabs( e->getParameter( e, 2 ) - 0.83f ) > 2e-2f && disp( 2 ) != t ) ++fail, std::printf( "  FAIL: dial lost its value (%s -> %s)\n", t.c_str(), disp( 2 ).c_str() );
    }
    // presets load and show on the dials
    for( size_t p = 0; p < presets.size(); ++p )
    {
        e->setParameter( e, 5, presets.size() > 1 ? p / float( presets.size() - 1 ) : 0.f );
        e->setParameter( e, 1, 0.f );
        if( p < 4 ) std::printf( "  preset %-18s -> %s | %s | %s\n", disp( 5 ).c_str(), disp( 2 ).c_str(), disp( 3 ).c_str(), disp( 4 ).c_str() );
    }
    // save, change, load
    {
        e->setParameter( e, 5, 0.f ), e->setParameter( e, 2, 0.37f ), e->setParameter( e, 1, 1.f ), e->setParameter( e, 3, 0.61f );
        void*                chunk = nullptr;
        const intptr_t       len   = d( effGetChunk, 0, 0, &chunk );
        std::vector<uint8_t> saved( (uint8_t*)chunk, (uint8_t*)chunk + len );
        std::vector<float>   before( (size_t)e->numParams );
        for( int i = 0; i < e->numParams; ++i ) before[(size_t)i] = e->getParameter( e, i );
        e->setParameter( e, 5, 1.f ), e->setParameter( e, 1, 0.f ), e->setParameter( e, 2, 0.05f );
        d( effSetChunk, 0, (intptr_t)saved.size(), saved.data() );
        for( int i = 0; i < e->numParams; ++i )
            if( std::fabs( e->getParameter( e, i ) - before[(size_t)i] ) > 2e-3f )
                ++fail, std::printf( "  FAIL: %s after load %.3f, was %.3f\n", pname( i ).c_str(), e->getParameter( e, i ), before[(size_t)i] );
    }
    // the sound comes through (default preset, noise + tone in)
    const int          N = 128;
    std::vector<float> inL( N ), inR( N ), outL( N ), outR( N );
    float*             ins[2]  = { inL.data(), inR.data() };
    float*             outs[2] = { outL.data(), outR.data() };
    uint32_t           rng     = 12345;
    auto               rnd     = [&] { rng ^= rng << 13, rng ^= rng >> 17, rng ^= rng << 5; return (float)( rng >> 8 ) / 16777216.f; };
    e->setParameter( e, 5, 0.f );
    double ein = 0, eout = 0;
    for( int b = 0; b < 750; ++b )
    {
        for( int i = 0; i < N; ++i ) inL[i] = inR[i] = 0.2f * std::sin( 2 * 3.14159 * 220 * ( b * N + i ) / 48000.0 ) + 0.05f * ( rnd() * 2 - 1 );
        e->processReplacing( e, ins, outs, N );
        for( int i = 0; i < N; ++i ) ein += inL[i] * inL[i], eout += outL[i] * outL[i];
    }
    const double gainDb = 10 * std::log10( ( eout + 1e-12 ) / ein );
    std::printf( "  first preset level change %+.1f dB\n", gainDb );
    if( gainDb < -30 || gainDb > 20 ) ++fail, std::printf( "  FAIL: level\n" );
    // knob storm: every parameter through 0 / 0.5 / 1 with random moves on noise bursts
    double     peak = 0;
    long       bad = 0, blocks = 0;
    gPlaying       = true;
    const auto t0  = std::chrono::steady_clock::now();
    for( int p = 0; p < e->numParams; ++p )
        for( float v : { 0.f, 0.5f, 1.f } )
        {
            e->setParameter( e, p, v );
            for( int b = 0; b < 90; ++b )
            {
                if( ( b % 30 ) == 0 ) e->setParameter( e, (int)( rnd() * e->numParams ), rnd() );
                for( int i = 0; i < N; ++i )
                {
                    const float env = ( ( b / 20 ) & 1 ) ? 0.f : 0.3f;
                    inL[i] = env * ( rnd() * 2 - 1 ), inR[i] = env * ( rnd() * 2 - 1 );
                }
                gPpq += N / 48000.0 * gBpm / 60.0;
                e->processReplacing( e, ins, outs, N );
                for( int i = 0; i < N; ++i )
                {
                    if( !std::isfinite( outL[i] ) || !std::isfinite( outR[i] ) ) ++bad;
                    peak = std::max( peak, (double)std::fabs( outL[i] ) );
                }
                ++blocks;
            }
        }
    const double secs  = std::chrono::duration<double>( std::chrono::steady_clock::now() - t0 ).count();
    const double audio = blocks * (double)N / 48000.0;
    std::printf( "  storm %.0f s audio: bad %ld, peak %.2f, cpu %.2f%% (this machine)\n", audio, bad, peak, secs / audio * 100.0 );
    if( bad ) ++fail;
    d( effMainsChanged, 0, 0 );
    d( effClose );
    std::printf( "  %s\n", fail ? "FAILED" : "ok" );
    return fail ? 2 : 0;
}
