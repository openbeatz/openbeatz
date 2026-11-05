// Renders notes from TineModel.h (or, with "old", the engine's original Tine model) for scoring.
// Reads lines from stdin: <note> <velocity 0..1> <seconds> <out.raw float32 mono 48 kHz>
// Optional args: tunables as name=value (kTouchExp=1.2 ...).
//   c++ -std=c++17 -O2 -I .. tine_model_render.cpp -o tine_model_render
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "TineModel.h"
#include "EPianoEngine.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
using namespace openbeat::epiano;

int main( int argc, char** argv )
{
    bool old = false;
    for( int i = 1; i < argc; ++i )
    {
        std::string a = argv[i];
        if( a == "old" ) { old = true; continue; }
        auto eq = a.find( '=' );
        if( eq == std::string::npos ) continue;
        std::string k = a.substr( 0, eq ); float v = std::stof( a.substr( eq + 1 ) );
        if( k == "kTouchExp" ) TineModelVoice::kTouchExp = v;
        else if( k == "kEarlyTime" ) TineModelVoice::kEarlyTime = v;
        else if( k == "kBarLevel" ) TineModelVoice::kBarLevel = v;
        else if( k == "kBarDetune" ) TineModelVoice::kBarDetune = v;
        else if( k == "kModeRatio" ) TineModelVoice::kModeRatio = v;
        else if( k == "kModeLevel" ) TineModelVoice::kModeLevel = v;
        else if( k == "kModeTime" ) TineModelVoice::kModeTime = v;
        else if( k == "kThockLevel" ) TineModelVoice::kThockLevel = v;
    }
    const int fs = 48000;
    int note; float vel, secs; char path[4096];
    while( std::scanf( "%d %f %f %4095s", &note, &vel, &secs, path ) == 4 )
    {
        const int n = (int)( secs * fs );
        std::vector<float> L( n, 0.f ), R( n, 0.f );
        if( old )
        {
            static Engine* e = nullptr;
            if( !e ) e = new Engine();
            e->loadPreset( 3 ); // Classic Tines settings, on the original modelled Tine
            e->setParam( Model, 0.f );
            e->setParam( Chorus, 0.f ); e->setParam( TremDepth, 0.f ); e->setParam( Drive, 0.f );
            e->prepare( fs );
            e->noteOn( note, std::max( 1, (int)std::lround( vel * 127.f ) ) );
            for( int p = 0; p < n; p += 480 ) e->render( &L[p], &R[p], std::min( 480, n - p ) );
            e->allNotesOff();
            for( int i = 0; i < n; ++i ) L[i] = 0.5f * ( L[i] + R[i] );
        }
        else
        {
            TineModelVoice v;
            v.start( note, vel, (float)fs );
            for( int p = 0; p < n; p += 256 ) v.render( &L[p], &R[p], std::min( 256, n - p ) );
        }
        FILE* f = std::fopen( path, "wb" );
        if( f ) { std::fwrite( L.data(), 4, n, f ); std::fclose( f ); }
        std::printf( "ok %s\n", path );
        std::fflush( stdout );
    }
    return 0;
}
