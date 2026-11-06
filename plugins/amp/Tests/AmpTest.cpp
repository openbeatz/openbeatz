// OB Amp / OB Preamp engine checks and demo renders (no JUCE needed).
//   AmpTest                 checks (finite output, levels across Gain, harmonics, CPU)
//   AmpTest calibrate       prints the make-up tables for AmpEngine.cpp / PreampEngine.cpp
//   AmpTest demos <folder>  writes demo WAVs
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "AmpEngine.h"
#include "PreampEngine.h"
#include "GuitarSynth.h"
#include <chrono>
#include <complex>
#include <cstdio>
#include <cstring>
#include <string>

using namespace obzamp;

static const double kSr = 48000;

static void writeWav( const std::string& path, const std::vector<float>& L, const std::vector<float>& R )
{
    FILE* f = std::fopen( path.c_str(), "wb" );
    if( !f ) { std::printf( "cannot write %s\n", path.c_str() ); return; }
    const uint32_t n = (uint32_t)L.size(), bytes = n * 4, sr = (uint32_t)kSr, br = sr * 4;
    auto u32 = [&]( uint32_t v ) { std::fwrite( &v, 4, 1, f ); };
    auto u16 = [&]( uint16_t v ) { std::fwrite( &v, 2, 1, f ); };
    std::fwrite( "RIFF", 1, 4, f ); u32( 36 + bytes ); std::fwrite( "WAVEfmt ", 1, 8, f );
    u32( 16 ); u16( 1 ); u16( 2 ); u32( sr ); u32( br ); u16( 4 ); u16( 16 );
    std::fwrite( "data", 1, 4, f ); u32( bytes );
    for( uint32_t i = 0; i < n; ++i )
        for( float v : { L[i], R[i] } )
        {
            const int16_t s = (int16_t)std::lround( std::max( -1.f, std::min( 1.f, v ) ) * 32767.f );
            std::fwrite( &s, 2, 1, f );
        }
    std::fclose( f );
}

static float rmsDb( const std::vector<float>& x, size_t from = 0 )
{
    double s = 0;
    for( size_t i = from; i < x.size(); ++i ) s += (double)x[i] * x[i];
    return 10.f * (float)std::log10( s / std::max<size_t>( 1, x.size() - from ) + 1e-20 );
}

static std::vector<float> runPre( const std::vector<float>& in, const PreampSettings& s )
{
    PreampEngine a;
    a.prepare( kSr, 512 );
    std::vector<float> x( in );
    for( size_t i = 0; i < x.size(); i += 512 ) a.process( x.data() + i, (int)std::min<size_t>( 512, x.size() - i ), s );
    return x;
}

static std::vector<float> runAmp( const std::vector<float>& in, const AmpSettings& s )
{
    AmpEngine a;
    a.prepare( kSr, 512 );
    std::vector<float> x( in );
    for( size_t i = 0; i < x.size(); i += 512 ) a.process( x.data() + i, (int)std::min<size_t>( 512, x.size() - i ), s );
    return x;
}

// harmonics of a sine at f through the amp: level of h2..h5 relative to h1, in dB, and THD %
static void harmonics( const AmpSettings& s, float f, float inDb, float* out4, float* thd )
{
    std::vector<float> in( (size_t)kSr );
    for( size_t i = 0; i < in.size(); ++i ) in[i] = std::pow( 10.f, inDb / 20.f ) * (float)std::sin( 2 * kPi * f * i / kSr );
    AmpSettings c = s;
    c.cab = CabOff;
    const auto y = runAmp( in, c );
    auto bin = [&]( double hz )
    {
        std::complex<double> acc = 0;
        const size_t a = y.size() / 2, n = y.size() - a;
        for( size_t i = 0; i < n; ++i )
        {
            const double w = 0.5 - 0.5 * std::cos( 2 * kPi * i / n );
            acc += w * (double)y[a + i] * std::polar( 1.0, -2 * kPi * hz * (double)i / kSr );
        }
        return std::abs( acc );
    };
    const double h1 = bin( f ) + 1e-20;
    double sum = 0;
    for( int h = 2; h <= 10; ++h ) { const double m = bin( f * h ); sum += m * m; if( h <= 5 ) out4[h - 2] = (float)( 20 * std::log10( m / h1 + 1e-12 ) ); }
    *thd = (float)( 100 * std::sqrt( sum ) / h1 );
}

int main( int argc, char** argv )
{
    const std::string mode = argc > 1 ? argv[1] : "check";
    const auto chords = test::renderGuitar( test::chords(), 12.0, kSr );
    const auto bass   = test::renderGuitar( test::bassline(), 11.0, kSr, -10.f, true );
    int fails = 0;

    if( mode == "calibrate" )
    {
        for( int m = 0; m < NumAmpModels; ++m )
        {
            const auto& in = m == BassAmp ? bass : chords;
            const float inDb = rmsDb( in );
            std::printf( "%-7s {", ampName( m ) );
            for( int k = 0; k <= 10; ++k )
            {
                AmpSettings s; s.model = m; s.cab = defaultCab( m ); s.gain = k / 10.f;
                std::printf( " %.2ff%s", rmsDb( runAmp( in, s ) ) - inDb, k < 10 ? "," : "" );
            }
            std::printf( " }\n" );
        }
        const auto voice = test::renderVoice( 10.0, kSr );
        for( int t = 0; t < NumPreampTypes; ++t )
        {
            std::printf( "%-8s {", preampName( t ) );
            for( int k = 0; k <= 10; ++k )
            {
                PreampSettings s; s.type = t; s.drive = k / 10.f; s.compOn = false; s.lowCut = false;
                std::printf( " %.2ff%s", rmsDb( runPre( voice, s ) ) - rmsDb( voice ), k < 10 ? "," : "" );
            }
            std::printf( " }\n" );
        }
        return 0;
    }

    if( mode == "preharm" )
    {
        for( int t = 0; t < NumPreampTypes; ++t )
        {
            std::printf( "%-8s", preampName( t ) );
            for( float d : { 0.f, 0.25f, 0.5f, 0.75f, 1.f } )
            {
                PreampSettings s; s.type = t; s.drive = d; s.compOn = false;
                std::vector<float> in( (size_t)kSr );
                for( size_t i = 0; i < in.size(); ++i ) in[i] = 0.25f * (float)std::sin( 2 * kPi * 220 * i / kSr );
                const auto y = runPre( in, s );
                auto bin = [&]( double hz ) { std::complex<double> acc = 0; const size_t a = y.size() / 2, n = y.size() - a;
                    for( size_t i = 0; i < n; ++i ) acc += ( 0.5 - 0.5 * std::cos( 2 * kPi * i / n ) ) * (double)y[a + i] * std::polar( 1.0, -2 * kPi * hz * (double)i / kSr );
                    return std::abs( acc ); };
                const double h1 = bin( 220 ), h2 = bin( 440 ), h3 = bin( 660 );
                std::printf( "  %5.2f%% (h2 %3.0f h3 %3.0f)", 100 * std::sqrt( h2 * h2 + h3 * h3 ) / h1, 20 * std::log10( h2 / h1 + 1e-9 ), 20 * std::log10( h3 / h1 + 1e-9 ) );
            }
            std::printf( "\n" );
        }
        return 0;
    }

    if( mode == "curve" )
    {
        // how the amp answers playing harder: output level (dB) for a note at -42 .. -6 dBFS, Gain 0.5
        for( int m = 0; m < NumAmpModels; ++m )
        {
            std::printf( "%-7s", ampName( m ) );
            float prev = 0;
            for( float lv = -42.f; lv <= -6.f; lv += 6.f )
            {
                std::vector<float> in( (size_t)( kSr / 2 ) );
                for( size_t i = 0; i < in.size(); ++i ) in[i] = std::pow( 10.f, lv / 20.f ) * (float)std::sin( 2 * kPi * 196 * i / kSr );
                AmpSettings s; s.model = m; s.cab = defaultCab( m ); s.gain = argc > 2 ? (float)std::atof( argv[2] ) : 0.5f;
                const float o = rmsDb( runAmp( in, s ), in.size() / 2 );
                std::printf( " %6.1f%s", o, lv > -42.f ? ( o - prev > 5.f ? " " : "*" ) : " " );
                prev = o;
            }
            std::printf( "\n" );
        }
        std::printf( "(* = less than 6 dB louder for 6 dB harder: compressing)\n" );
        return 0;
    }

    if( mode == "touch" )
    {
        // how the breakup follows your picking: THD % of a note from soft (-36 dBFS) to hard (-6 dBFS)
        const float g = argc > 2 ? (float)std::atof( argv[2] ) : 0.5f;
        for( int m = 0; m < NumAmpModels; ++m )
        {
            std::printf( "%-7s", ampName( m ) );
            for( float lv = -36.f; lv <= -6.f; lv += 6.f )
            {
                AmpSettings s; s.model = m; s.gain = g;
                float h[4], thd;
                harmonics( s, m == BassAmp ? 82.4f : 196.f, lv, h, &thd );
                std::printf( " %6.1f%%", thd );
            }
            std::printf( "\n" );
        }
        return 0;
    }

    if( mode == "harm" )
    {
        // THD % of a note at a typical DI level (-18 dBFS) across the Gain knob, and h2/h3 at Gain 0.5
        for( int m = 0; m < NumAmpModels; ++m )
        {
            std::printf( "%-7s", ampName( m ) );
            float h5[4]{};
            for( float g : { 0.f, 0.25f, 0.5f, 0.75f, 1.f } )
            {
                AmpSettings s; s.model = m; s.gain = g;
                float h[4], thd;
                harmonics( s, m == BassAmp ? 82.4f : 196.f, -18.f, h, &thd );
                if( g == 0.5f ) std::memcpy( h5, h, sizeof( h ) );
                std::printf( " %6.1f%%", thd );
            }
            std::printf( "   (h2 %.0f h3 %.0f dB at 0.5)\n", h5[0], h5[1] );
        }
        return 0;
    }

    if( mode == "demos" )
    {
        const std::string dir = argc > 2 ? argv[2] : ".";
        const auto leadIn = test::renderGuitar( test::lead(), 9.0, kSr );
        struct Demo { const char* file; const std::vector<float>* in; AmpSettings s; };
        auto mk = []( int m, float g, float t, float b, bool comp = false, bool wah = false, bool drv = false, float drive = 0.5f )
        { AmpSettings s; s.model = m; s.cab = defaultCab( m ); s.gain = g; s.tone = t; s.body = b; s.compOn = comp; s.wahOn = wah; s.driveOn = drv; s.drive = drive; return s; };
        const Demo demos[] = {
            { "0_DI_no_amp_chords.wav", &chords, mk( Clean, 0, 0.5f, 0.5f ) },
            { "1_Clean_neo_soul.wav", &chords, mk( Clean, 0.3f, 0.55f, 0.5f, true ) },
            { "2_Clean_pushed.wav", &chords, mk( Clean, 0.8f, 0.5f, 0.5f ) },
            { "3_Chime.wav", &chords, mk( Chime, 0.55f, 0.55f, 0.45f ) },
            { "4_Drive_plexi.wav", &chords, mk( Drive, 0.65f, 0.5f, 0.5f ) },
            { "4b_Warm_tweed.wav", &chords, mk( Warm, 0.55f, 0.5f, 0.5f ) },
            { "5_Lead_solo.wav", &leadIn, mk( Lead, 0.7f, 0.5f, 0.5f ) },
            { "6_Jazz.wav", &leadIn, mk( Jazz, 0.3f, 0.4f, 0.55f ) },
            { "7_Funk_autowah.wav", &leadIn, mk( Clean, 0.35f, 0.6f, 0.45f, true, true ) },
            { "8_Drive_plus_drive_pedal.wav", &leadIn, mk( Drive, 0.45f, 0.5f, 0.5f, false, false, true, 0.6f ) },
            { "5b_Lead_chords.wav", &chords, mk( Lead, 0.6f, 0.5f, 0.5f ) },
            { "4c_Warm_lead_cranked.wav", &leadIn, mk( Warm, 0.85f, 0.55f, 0.5f ) },
            { "9_Bass_amp.wav", &bass, mk( BassAmp, 0.4f, 0.5f, 0.6f ) },
        };
        for( const auto& d : demos )
        {
            std::vector<float> y = std::string( d.file ).rfind( "0_", 0 ) == 0 ? *d.in : runAmp( *d.in, d.s );
            writeWav( dir + "/" + d.file, y, y );
            std::printf( "%s  %.1f dB rms\n", d.file, rmsDb( y ) );
        }
        return 0;
    }

    // ---- checks ----
    for( int m = 0; m < NumAmpModels; ++m )
        for( float g : { 0.f, 0.5f, 1.f } )
            for( int c = 0; c < NumCabinets; c += 3 )
            {
                AmpSettings s; s.model = m; s.gain = g; s.cab = c; s.gateOn = s.compOn = s.wahOn = s.driveOn = true;
                const auto y = runAmp( chords, s );
                float pk = 0;
                bool  ok = true;
                for( float v : y ) { ok &= std::isfinite( v ); pk = std::max( pk, std::fabs( v ) ); }
                if( !ok || pk > 8.f ) { std::printf( "FAIL %s gain %.1f cab %s: finite %d peak %.2f\n", ampName( m ), g, cabName( c ), ok, pk ); ++fails; }
            }
    // CPU: seconds of audio per second of work, all pedals on
    {
        AmpSettings s; s.model = Lead; s.gain = 0.7f; s.compOn = s.wahOn = s.driveOn = s.gateOn = true;
        const auto t0 = std::chrono::steady_clock::now();
        runAmp( chords, s );
        const double sec = std::chrono::duration<double>( std::chrono::steady_clock::now() - t0 ).count();
        std::printf( "CPU: %.1fx real time (12 s in %.3f s)\n", 12.0 / sec, sec );
    }
    std::printf( fails ? "%d FAILED\n" : "all good\n", fails );
    return fails ? 1 : 0;
}
