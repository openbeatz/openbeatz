// Tiny VST2-ABI test host for the OB Palette MPC plugins (native build only).
// SPDX-License-Identifier: AGPL-3.0-or-later
//
//   g++ -std=c++17 -O2 -I$MPC_SDK/framework test_host.cpp -ldl -o test_host
//   ./test_host build/native/ob-palette.so
// Loads the plugin the way an MPC does (open, rate, block, resume, parameter-0 nudge), lists the
// parameters with their value text, then runs every parameter through 0 / 0.5 / 1 on noise bursts
// with random knob moves, checking for NaN / inf / runaway levels, and times it.
#include "mpc_vst2_abi.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <string>
#include <vector>

static int automates = 0;
static intptr_t hostCb( AEffect*, int32_t opcode, int32_t, intptr_t, void* ptr, float )
{
    if( opcode == audioMasterVersion ) return 2400;
    if( opcode == audioMasterAutomate ) ++automates;
    if( opcode == audioMasterGetTime )
    {
        static VstTimeInfo ti{};
        ti.sampleRate = 48000, ti.tempo = 92, ti.flags = kVstTempoValid;
        return (intptr_t)&ti;
    }
    (void)ptr;
    return 0;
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
    d( effOpen );
    d( effSetSampleRate, 0, 0, nullptr, 48000.f );
    d( effSetBlockSize, 0, 128 );
    d( effMainsChanged, 0, 1 );
    char name[256] = {}, vendor[256] = {};
    d( effGetEffectName, 0, 0, name ), d( effGetVendorString, 0, 0, vendor );
    std::printf( "%s by %s: %d params, %d in, %d out, uid %08x, latency %d\n", name, vendor, e->numParams, e->numInputs, e->numOutputs, (unsigned)e->uniqueID, e->initialDelay );
    // parameter-0 nudge, as the MPC does on every prepare
    const float p0 = e->getParameter( e, 0 );
    e->setParameter( e, 0, 1.f ), e->setParameter( e, 0, p0 );
    for( int i = 0; i < e->numParams; ++i )
    {
        char pn[256] = {}, pd[256] = {}, pl[256] = {};
        d( effGetParamName, i, 0, pn ), d( effGetParamDisplay, i, 0, pd ), d( effGetParamLabel, i, 0, pl );
        std::printf( "  [%2d] %-16s = %s %s\n", i, pn, pd, pl );
    }
    auto disp = [&]( int i ) { char pd[256] = {}; d( effGetParamDisplay, i, 0, pd ); return std::string( pd ); };
    int  rowFail = 0;
    if( std::strcmp( name, "OB Palette" ) == 0 && e->numParams >= 32 )
    {
        // rows: SHIFT+K1 picks a row, K1-K3 + SHIFT+K2/K3 then show that row's settings
        const char* rows[] = { "Scene", "Tone", "Motion", "Space", "Texture" };
        for( int r = 0; r < 5; ++r )
        {
            automates = 0;
            e->setParameter( e, 1, r / 4.f );
            std::printf( "  row %-7s (%s): K1 %-12s K2 %-12s K3 %-12s | S+K2 %-12s S+K3 %-10s (host told %d)\n", rows[r], disp( 1 ).c_str(), disp( 2 ).c_str(), disp( 3 ).c_str(), disp( 4 ).c_str(), disp( 5 ).c_str(), disp( 6 ).c_str(), automates );
            if( automates < 5 ) ++rowFail;
        }
        // turn Motion K1 (rate), go to Space and back: the value must stay
        e->setParameter( e, 1, 2 / 4.f ), e->setParameter( e, 2, 0.8f );
        const float rate = e->getParameter( e, 15 );
        e->setParameter( e, 1, 3 / 4.f ), e->setParameter( e, 2, 0.1f );
        e->setParameter( e, 1, 2 / 4.f );
        if( std::fabs( e->getParameter( e, 2 ) - 0.8f ) > 1e-3f || std::fabs( rate - 0.8f ) > 1e-3f ) ++rowFail, std::printf( "  FAIL: row switch lost the dial value\n" );
        if( std::fabs( e->getParameter( e, 16 ) - 0.1f ) > 1e-3f ) ++rowFail, std::printf( "  FAIL: Space time not stored\n" );
        // save, change, load: the stored settings and the dials come back
        void* chunk = nullptr;
        const intptr_t len = d( effGetChunk, 0, 0, &chunk );
        std::vector<uint8_t> saved( (uint8_t*)chunk, (uint8_t*)chunk + len );
        std::vector<float> before( e->numParams );
        for( int i = 0; i < e->numParams; ++i ) before[(size_t)i] = e->getParameter( e, i );
        e->setParameter( e, 1, 0.f ), e->setParameter( e, 2, 0.5f ); // another scene
        d( effSetChunk, 0, (intptr_t)saved.size(), saved.data() );
        for( int i = 0; i < e->numParams; ++i )
            if( std::fabs( e->getParameter( e, i ) - before[(size_t)i] ) > 1e-3f ) ++rowFail, std::printf( "  FAIL: param %d after load %.3f, was %.3f\n", i, e->getParameter( e, i ), before[(size_t)i] );
        // picking a scene on the Scene row loads it into every row
        e->setParameter( e, 1, 0.f );
        for( int sc = 0; sc < 28; sc += 9 ) { e->setParameter( e, 2, sc / 27.f ); std::printf( "  scene %-14s -> types %s / %s / %s / %s\n", disp( 2 ).c_str(), disp( 10 ).c_str(), disp( 11 ).c_str(), disp( 12 ).c_str(), disp( 13 ).c_str() ); }
        std::printf( "  row checks: %s\n", rowFail ? "FAILED" : "ok" );
    }
    const int          N = 128;
    std::vector<float> inL( N ), inR( N ), outL( N ), outR( N );
    float*             ins[2]  = { inL.data(), inR.data() };
    float*             outs[2] = { outL.data(), outR.data() };
    uint32_t           rng = 12345;
    auto               rnd = [&] { rng ^= rng << 13, rng ^= rng >> 17, rng ^= rng << 5; return (float)( rng >> 8 ) / 16777216.f; };
    double             peak = 0, secs = 0;
    long               bad = 0, blocks = 0;
    const auto         t0 = std::chrono::steady_clock::now();
    for( int pass = 0; pass < 3; ++pass )
        for( int p = 0; p < e->numParams; ++p )
            for( float v : { 0.f, 0.5f, 1.f } )
            {
                e->setParameter( e, p, v );
                for( int b = 0; b < 375; ++b ) // ~1 s each
                {
                    if( ( b % 40 ) == 0 ) e->setParameter( e, (int)( rnd() * e->numParams ), rnd() ); // knob moves
                    for( int i = 0; i < N; ++i )
                    {
                        const float env = ( ( b / 20 ) & 1 ) ? 0.f : 0.3f;
                        inL[i] = env * ( rnd() * 2 - 1 ), inR[i] = env * ( rnd() * 2 - 1 );
                    }
                    e->processReplacing( e, ins, outs, N );
                    for( int i = 0; i < N; ++i )
                    {
                        if( !std::isfinite( outL[i] ) || !std::isfinite( outR[i] ) ) ++bad;
                        peak = std::max( peak, (double)std::fabs( outL[i] ) );
                    }
                    ++blocks;
                }
            }
    secs = std::chrono::duration<double>( std::chrono::steady_clock::now() - t0 ).count();
    const double audio = blocks * (double)N / 48000.0;
    std::printf( "ran %.0f s of audio with random knob moves: bad samples %ld, peak %.2f, cpu %.2f%% (x86, incl. type switches)\n", audio, bad, peak, secs / audio * 100.0 );
    d( effMainsChanged, 0, 0 );
    d( effClose );
    return bad || rowFail ? 2 : 0;
}
