// OB SPL3000 built-in kits: every drum here is synthesized from scratch in code (no samples, nothing
// to license, nothing to download). Plain C++ with no JUCE, so the sounds can be rendered and checked
// anywhere. Kits.h turns them into pads, kits and starter beats.
//
// The recipes are physical-ish: pitched sweeps and saturation for the electronic drums, drum-head
// modes + snare wires + stick clicks for the live kit, banks of metal modes for hats and cymbals, and
// a "machine" stage per kit (old 12-bit sampler for boom bap, tape and a soft top for lofi, a small
// room for the live kit).
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace obzspl::kitsynth
{
struct Audio
{
    std::vector<float> l, r; // r empty = mono
    bool stereo() const { return !r.empty(); }
    int frames() const { return (int)l.size(); }
};

namespace dsp
{
    constexpr float twoPi = 6.283185307f;

    inline float env( float t, float tau ) { return std::exp( -t / tau ); }
    // a quick rise then an exponential fall
    inline float ad( float t, float att, float tau ) { return ( 1.f - std::exp( -t / att ) ) * std::exp( -t / tau ); }

    struct Rng
    {
        uint32_t s;
        explicit Rng( uint32_t seed ) : s( seed ? seed : 0x9E3779B9u ) {}
        float operator()() // -1..1
        {
            s ^= s << 13; s ^= s >> 17; s ^= s << 5;
            return (float)( s >> 8 ) * ( 2.f / 16777216.f ) - 1.f;
        }
        float uni() { return 0.5f * ( ( *this )() + 1.f ); } // 0..1
        float range( float a, float b ) { return a + ( b - a ) * uni(); }
    };

    inline uint32_t hash( const std::string& s )
    {
        uint32_t h = 2166136261u;
        for( char c : s ) { h ^= (uint8_t)c; h *= 16777619u; }
        return h;
    }

    enum class F { LP, HP, BP, Peak, HighShelf };
    struct Biquad
    {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        Biquad() = default;
        Biquad( F type, float fc, float q, float sr, float gainDb = 0 )
        {
            const float w = twoPi * std::fmin( fc, sr * 0.47f ) / sr, c = std::cos( w ), sn = std::sin( w ), al = sn / ( 2 * q );
            const float A = std::pow( 10.f, gainDb / 40.f );
            float B0, B1, B2, A0, A1, A2;
            switch( type )
            {
                case F::LP: B0 = ( 1 - c ) / 2; B1 = 1 - c; B2 = B0; A0 = 1 + al; A1 = -2 * c; A2 = 1 - al; break;
                case F::HP: B0 = ( 1 + c ) / 2; B1 = -( 1 + c ); B2 = B0; A0 = 1 + al; A1 = -2 * c; A2 = 1 - al; break;
                case F::BP: B0 = al; B1 = 0; B2 = -al; A0 = 1 + al; A1 = -2 * c; A2 = 1 - al; break;
                case F::Peak: B0 = 1 + al * A; B1 = -2 * c; B2 = 1 - al * A; A0 = 1 + al / A; A1 = -2 * c; A2 = 1 - al / A; break;
                default: // high shelf
                {
                    const float sq = 2 * std::sqrt( A ) * al;
                    B0 = A * ( ( A + 1 ) + ( A - 1 ) * c + sq ); B1 = -2 * A * ( ( A - 1 ) + ( A + 1 ) * c ); B2 = A * ( ( A + 1 ) + ( A - 1 ) * c - sq );
                    A0 = ( A + 1 ) - ( A - 1 ) * c + sq; A1 = 2 * ( ( A - 1 ) - ( A + 1 ) * c ); A2 = ( A + 1 ) - ( A - 1 ) * c - sq;
                }
            }
            b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = A1 / A0; a2 = A2 / A0;
        }
        float operator()( float x )
        {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
        void run( std::vector<float>& v ) { for( auto& x : v ) x = ( *this )( x ); }
    };

    // a sine whose pitch falls from f0 to f1 (time constant tau): kicks, toms, 808s
    struct Sweep
    {
        double ph = 0;
        float operator()( float t, float f0, float f1, float tau, float sr )
        {
            const float f = f1 + ( f0 - f1 ) * std::exp( -t / tau );
            ph += (double)( twoPi * f / sr );
            return (float)std::sin( ph );
        }
    };

    // square waves at fixed odd ratios: the classic drum-machine metal
    struct SquareMetal
    {
        float ph[6]{};
        float operator()( const float* freqs, float sr )
        {
            float sum = 0;
            for( int i = 0; i < 6; ++i )
            {
                ph[i] += freqs[i] / sr;
                ph[i] -= std::floor( ph[i] );
                sum += ph[i] < 0.5f ? 1.f : -1.f;
            }
            return sum / 6.f;
        }
    };

    struct Mode { float f, a, decay; };

    // adds decaying sines (rotating phasors: cheap, no sin per sample)
    inline void addModes( std::vector<float>& out, const std::vector<Mode>& modes, float sr, int start = 0 )
    {
        const int n = (int)out.size();
        for( const auto& m : modes )
        {
            if( m.f >= sr * 0.48f || m.a == 0 ) continue;
            const double w = twoPi * m.f / sr, r = std::exp( -1.0 / ( m.decay * sr ) );
            const double cr = std::cos( w ) * r, sr_ = std::sin( w ) * r;
            double re = 1, im = 0; // starts at sin 0: no click
            for( int i = start; i < n; ++i )
            {
                const double nre = re * cr - im * sr_;
                im = re * sr_ + im * cr;
                re = nre;
                out[(size_t)i] += (float)( im * m.a );
                if( ( i & 1023 ) == 0 && std::abs( re ) + std::abs( im ) < 1e-6 ) break;
            }
        }
    }

    // a circular drum head: Bessel-zero mode ratios, brighter hits keep more of the upper modes;
    // glide = how far the pitch starts above (the head tightens when struck hard)
    inline void membrane( std::vector<float>& out, float sr, float f0, float decay, float bright, float glide, float glideTau, Rng& rng,
                          int numModes = 10, float gain = 1.f )
    {
        static const float ratio[12] = { 1.f, 1.594f, 2.136f, 2.296f, 2.653f, 2.918f, 3.156f, 3.501f, 3.6f, 3.652f, 4.06f, 4.154f };
        const int n = (int)out.size();
        std::vector<double> ph( (size_t)numModes, 0.0 );
        std::vector<float> amp( (size_t)numModes ), dec( (size_t)numModes );
        for( int k = 0; k < numModes; ++k )
        {
            amp[(size_t)k] = gain * std::pow( bright, (float)k ) * rng.range( 0.6f, 1.f ) * ( k == 0 ? 1.f : 0.7f );
            dec[(size_t)k] = decay / ( 1.f + 0.55f * (float)k );
        }
        for( int i = 0; i < n; ++i )
        {
            const float t = (float)i / sr, bend = 1.f + glide * std::exp( -t / glideTau );
            float x = 0;
            for( int k = 0; k < numModes; ++k )
            {
                ph[(size_t)k] += (double)( twoPi * f0 * ratio[k] * bend / sr );
                x += (float)std::sin( ph[(size_t)k] ) * amp[(size_t)k] * std::exp( -t / dec[(size_t)k] );
            }
            out[(size_t)i] += x;
        }
    }

    // a bank of random inharmonic metal modes between fLo and fHi (log spread): cymbals, hats, bells
    inline void metalModes( std::vector<float>& out, float sr, int count, float fLo, float fHi, float decayLo, float decayHi, Rng& rng, float gain = 1.f )
    {
        std::vector<Mode> m;
        for( int i = 0; i < count; ++i )
        {
            const float u = rng.uni(), f = fLo * std::pow( fHi / fLo, u );
            const float d = decayLo * std::pow( decayHi / decayLo, u ) * rng.range( 0.6f, 1.4f );
            m.push_back( { f, gain * rng.range( 0.3f, 1.f ) / std::sqrt( (float)count ) * std::sqrt( 1000.f / f ) * 2.f, d } );
        }
        addModes( out, m, sr );
    }

    // a short noise burst through a band: stick tips, beater clicks
    inline void click( std::vector<float>& out, float sr, float fc, float q, float tau, float gain, Rng& rng )
    {
        Biquad bp( F::BP, fc, q, sr );
        const int n = std::min( (int)out.size(), (int)( tau * 8 * sr ) );
        for( int i = 0; i < n; ++i ) out[(size_t)i] += bp( rng() ) * gain * env( (float)i / sr, tau );
    }

    inline float peak( const std::vector<float>& v )
    {
        float p = 0;
        for( float x : v ) p = std::fmax( p, std::abs( x ) );
        return p;
    }

    inline void saturate( std::vector<float>& v, float drive )
    {
        const float k = 1.f / std::tanh( drive );
        for( auto& x : v ) x = std::tanh( x * drive ) * k;
    }

    // normalise first, then drive the tanh by a fixed amount (so drive is the same at any level)
    inline void drive( std::vector<float>& v, float amount )
    {
        const float p = peak( v );
        if( p <= 0 ) return;
        for( auto& x : v ) x = std::tanh( x / p * amount ) / std::tanh( amount );
    }

    // the old-sampler stage: band-limit, hold at a low rate, quantise to a few bits
    inline void crush( std::vector<float>& v, float sr, float rate, int bits )
    {
        Biquad a( F::LP, rate * 0.45f, 0.7f, sr ), b( F::LP, rate * 0.45f, 0.7f, sr );
        const float p = std::fmax( peak( v ), 1e-6f ), steps = (float)( 1 << ( bits - 1 ) );
        float acc = 1, held = 0;
        for( auto& x : v )
        {
            const float y = b( a( x ) ) / p;
            acc += rate / sr;
            if( acc >= 1 ) { acc -= 1; held = std::round( y * steps ) / steps; }
            x = held * p;
        }
    }

    // a small room: two diffusers into a 4-line feedback delay network. Makes the sound stereo.
    inline void room( Audio& a, float sr, float rt60, float size, float wet, float dampHz )
    {
        const int n = a.frames();
        if( !a.stereo() ) a.r = a.l;
        const float base[4] = { 0.0131f, 0.0177f, 0.0233f, 0.0299f };
        int len[4];
        std::vector<float> line[4];
        int pos[4] = {};
        float g[4], lp[4] = {};
        const float damp = std::exp( -twoPi * dampHz / sr );
        for( int k = 0; k < 4; ++k )
        {
            len[k] = std::max( 8, (int)( base[k] * size * sr ) );
            line[k].assign( (size_t)len[k], 0.f );
            g[k] = std::pow( 10.f, -3.f * (float)len[k] / ( rt60 * sr ) );
        }
        const int pre = (int)( 0.004f * size * sr );
        std::vector<float> ap1( (size_t)std::max( 4, (int)( 0.0053f * size * sr ) ) ), ap2( (size_t)std::max( 4, (int)( 0.0017f * size * sr ) ) );
        int p1 = 0, p2 = 0;
        for( int i = 0; i < n; ++i )
        {
            float x = i >= pre ? 0.5f * ( a.l[(size_t)( i - pre )] + a.r[(size_t)( i - pre )] ) : 0.f;
            // diffusion
            float d = ap1[(size_t)p1], y = -0.6f * x + d; ap1[(size_t)p1] = x + 0.6f * y; p1 = ( p1 + 1 ) % (int)ap1.size(); x = y;
            d = ap2[(size_t)p2]; y = -0.6f * x + d; ap2[(size_t)p2] = x + 0.6f * y; p2 = ( p2 + 1 ) % (int)ap2.size(); x = y;
            float o[4];
            for( int k = 0; k < 4; ++k )
            {
                o[k] = line[k][(size_t)pos[k]];
                lp[k] = o[k] * ( 1 - damp ) + lp[k] * damp;
                o[k] = lp[k];
            }
            // Hadamard mix
            const float h0 = o[0] + o[1] + o[2] + o[3], h1 = o[0] - o[1] + o[2] - o[3], h2 = o[0] + o[1] - o[2] - o[3], h3 = o[0] - o[1] - o[2] + o[3];
            const float h[4] = { h0 * 0.5f, h1 * 0.5f, h2 * 0.5f, h3 * 0.5f };
            for( int k = 0; k < 4; ++k )
            {
                line[k][(size_t)pos[k]] = x + h[k] * g[k];
                pos[k] = ( pos[k] + 1 ) % len[k];
            }
            a.l[(size_t)i] = a.l[(size_t)i] * ( 1 - wet * 0.3f ) + wet * ( o[0] + o[2] ) * 0.7f;
            a.r[(size_t)i] = a.r[(size_t)i] * ( 1 - wet * 0.3f ) + wet * ( o[1] + o[3] ) * 0.7f;
        }
    }

    // the last bit of the sound fades, the peak goes to -1 dB
    inline void finish( Audio& a, float sr )
    {
        for( auto* v : { &a.l, &a.r } ) // no DC or subsonic rumble
        {
            Biquad dc( F::HP, 22, 0.7f, sr );
            dc.run( *v );
        }
        float p = peak( a.l );
        if( a.stereo() ) p = std::fmax( p, peak( a.r ) );
        const int n = a.frames(), fade = std::min( n, (int)( 0.012f * sr ) );
        for( int c = 0; c < ( a.stereo() ? 2 : 1 ); ++c )
        {
            auto& v = c == 0 ? a.l : a.r;
            if( p > 0 ) for( auto& x : v ) x *= 0.89f / p;
            for( int i = 0; i < fade; ++i ) v[(size_t)( n - fade + i )] *= 1.f - (float)i / (float)fade;
        }
    }
} // namespace dsp

// Which machine stage a sound goes through (set by its kit).
enum class Machine { None, BoomBap, Lofi, Clean808, Live };

inline Machine machineOf( const std::string& id )
{
    if( id.rfind( "bb-", 0 ) == 0 ) return Machine::BoomBap;
    if( id.rfind( "lf-", 0 ) == 0 ) return Machine::Lofi;
    if( id.rfind( "808-", 0 ) == 0 ) return Machine::Clean808;
    if( id.rfind( "ns-", 0 ) == 0 ) return Machine::Live;
    return Machine::None;
}

// Seconds each sound lasts (unknown id: 0).
inline float lengthOf( const std::string& id )
{
    static const struct { const char* id; float s; } table[] = {
        // boom bap
        { "bb-kick-thump", 0.7f }, { "bb-kick-knock", 0.5f }, { "bb-snare-crack", 0.55f }, { "bb-snare-fat", 0.7f },
        { "bb-hat-closed", 0.18f }, { "bb-hat-open", 0.7f }, { "bb-clap", 0.6f }, { "bb-rim", 0.25f },
        { "bb-tamb", 0.45f }, { "bb-tom-low", 0.7f }, { "bb-tom-high", 0.55f }, { "bb-bongo", 0.35f },
        { "bb-bass", 1.4f }, { "bb-snap", 0.3f }, { "bb-crash", 2.4f }, { "bb-scratch", 0.45f },
        // lofi
        { "lf-kick-soft", 0.6f }, { "lf-kick-pillow", 0.8f }, { "lf-snare-dusty", 0.6f }, { "lf-snare-brush", 0.6f },
        { "lf-hat-closed", 0.15f }, { "lf-hat-open", 0.6f }, { "lf-snap", 0.3f }, { "lf-rim", 0.25f },
        { "lf-shaker", 0.25f }, { "lf-tom-low", 0.7f }, { "lf-tom-high", 0.55f }, { "lf-conga", 0.4f },
        { "lf-sub", 1.6f }, { "lf-crackle", 6.5f }, { "lf-ride", 2.0f }, { "lf-kalimba", 1.6f },
        // 808
        { "808-kick", 1.2f }, { "808-kick-punch", 0.6f }, { "808-snare", 0.4f }, { "808-snare-snappy", 0.5f },
        { "808-hat-closed", 0.15f }, { "808-hat-open", 0.8f }, { "808-clap", 0.6f }, { "808-rim", 0.12f },
        { "808-maracas", 0.12f }, { "808-tom-low", 0.8f }, { "808-tom-high", 0.6f }, { "808-cowbell", 0.6f },
        { "808-bass", 2.6f }, { "808-bass-dirty", 2.2f }, { "808-cymbal", 2.4f }, { "808-clave", 0.15f },
        // neo-soul live
        { "ns-kick", 0.7f }, { "ns-kick-open", 0.9f }, { "ns-snare", 0.8f }, { "ns-snare-ghost", 0.5f },
        { "ns-hat-closed", 0.3f }, { "ns-hat-open", 1.3f }, { "ns-hat-pedal", 0.3f }, { "ns-cross-stick", 0.35f },
        { "ns-shaker", 0.3f }, { "ns-tom-floor", 1.2f }, { "ns-tom-rack", 0.9f }, { "ns-tamb", 0.6f },
        { "ns-rimshot", 0.9f }, { "ns-ride-bell", 2.5f }, { "ns-ride", 3.0f }, { "ns-crash", 3.2f },
    };
    for( auto& e : table ) if( id == e.id ) return e.s;
    return 0.f;
}

// Renders one built-in sound. Unknown id: empty audio.
inline Audio render( const std::string& id, float sr )
{
    using namespace dsp;
    Audio a;
    const float seconds = lengthOf( id );
    if( seconds <= 0 ) return a;
    const int n = (int)( seconds * sr );
    a.l.assign( (size_t)n, 0.f );
    auto& d = a.l;
    Rng rng( hash( id ) );
    Sweep sw, sw2;
    auto T = [sr]( int i ) { return (float)i / sr; };
    auto each = [&]( auto&& fn ) { for( int i = 0; i < n; ++i ) d[(size_t)i] += fn( T( i ) ); };

    // hat / cymbal metal for the drum machines (classic six-square frequencies)
    static const float metal808[6] = { 205.3f, 304.4f, 369.6f, 522.7f, 540.0f, 800.0f };
    static const float metalBB[6] = { 263.f, 400.f, 421.f, 531.f, 588.f, 845.f };

    // ================================================================ boom bap
    if( id == "bb-kick-thump" || id == "bb-kick-knock" )
    {
        const bool knock = id == "bb-kick-knock";
        Biquad hp( F::HP, 2500, 0.7f, sr );
        each( [&]( float t ) {
            float x = sw( t, knock ? 200.f : 150.f, knock ? 58.f : 49.f, knock ? 0.026f : 0.045f, sr ) * env( t, knock ? 0.2f : 0.32f );
            x += hp( rng() ) * env( t, 0.0025f ) * ( knock ? 0.7f : 0.45f );
            x += std::sin( twoPi * 1150 * t ) * env( t, 0.005f ) * 0.25f;
            return x;
        } );
        saturate( d, knock ? 3.f : 2.2f );
        Biquad( F::LP, knock ? 7000.f : 5000.f, 0.7f, sr ).run( d );
        Biquad( F::Peak, 95, 1.2f, sr, 3 ).run( d );
    }
    else if( id == "bb-snare-crack" || id == "bb-snare-fat" )
    {
        const bool fat = id == "bb-snare-fat";
        membrane( d, sr, fat ? 168.f : 192.f, fat ? 0.12f : 0.09f, 0.75f, 0.12f, 0.01f, rng, 8, 0.9f );
        Biquad bp( F::BP, fat ? 2400.f : 3400.f, 0.55f, sr ), hp( F::HP, fat ? 900.f : 1500.f, 0.7f, sr );
        each( [&]( float t ) { return hp( bp( rng() ) ) * ad( t, 0.0008f, fat ? 0.2f : 0.14f ) * 2.4f; } );
        click( d, sr, 4000, 0.8f, 0.0015f, 1.2f, rng );
        drive( d, fat ? 1.8f : 2.2f );
        if( fat ) Biquad( F::LP, 8000, 0.7f, sr ).run( d );
    }
    else if( id == "bb-hat-closed" || id == "bb-hat-open" )
    {
        const bool open = id == "bb-hat-open";
        SquareMetal m;
        Biquad bp( F::BP, 9500, 1.f, sr ), hp( F::HP, 6500, 0.7f, sr ), hp2( F::HP, 7000, 0.7f, sr );
        each( [&]( float t ) {
            const float e = open ? ad( t, 0.0006f, 0.32f ) : ad( t, 0.0004f, 0.03f );
            return hp( bp( m( metalBB, sr ) * 0.8f ) ) * e + hp2( rng() ) * e * 0.35f;
        } );
    }
    else if( id == "bb-clap" || id == "808-clap" )
    {
        const bool b8 = id == "808-clap";
        Biquad bp( F::BP, b8 ? 1050.f : 1250.f, b8 ? 1.6f : 1.2f, sr ), bp2( F::BP, 2400, 1.f, sr );
        const float bursts[4] = { 0.f, 0.0095f, 0.019f, 0.029f };
        each( [&]( float t ) {
            float e = 0;
            for( int k = 0; k < ( b8 ? 3 : 4 ); ++k ) if( t >= bursts[k] ) e = std::fmax( e, std::exp( -( t - bursts[k] ) / 0.005f ) * ( 1.f - 0.1f * (float)k ) );
            const float tail0 = bursts[b8 ? 2 : 3];
            if( t >= tail0 ) e = std::fmax( e, 0.75f * std::exp( -( t - tail0 ) / ( b8 ? 0.16f : 0.13f ) ) );
            const float x = rng();
            return ( bp( x ) * 1.3f + bp2( x ) * ( b8 ? 0.2f : 0.5f ) ) * e;
        } );
    }
    else if( id == "bb-rim" || id == "lf-rim" )
    {
        const bool soft = id == "lf-rim";
        addModes( d, { { soft ? 1500.f : 1750.f, 0.7f, 0.02f }, { 490, 0.5f, 0.03f }, { 3100, 0.25f, 0.008f } }, sr );
        click( d, sr, 2500, 1.f, 0.001f, soft ? 0.5f : 1.f, rng );
        drive( d, 1.5f );
    }
    else if( id == "bb-tamb" || id == "ns-tamb" )
    {
        // jingles: metal modes struck a few times as the hand shakes it
        std::vector<float> jingle( d.size(), 0.f );
        metalModes( jingle, sr, 40, 5000, 14000, 0.09f, 0.05f, rng );
        Biquad hp( F::HP, 5000, 0.7f, sr );
        const float hits[3] = { 0.f, 0.012f, 0.03f };
        for( int k = 0; k < 3; ++k )
        {
            const int off = (int)( hits[k] * sr );
            const float g = k == 0 ? 1.f : 0.5f;
            for( int i = off; i < n; ++i ) d[(size_t)i] += jingle[(size_t)( i - off )] * g;
        }
        each( [&]( float t ) { return hp( rng() ) * ad( t, 0.002f, 0.07f ) * 0.4f; } );
    }
    else if( id == "bb-tom-low" || id == "bb-tom-high" || id == "lf-tom-low" || id == "lf-tom-high" )
    {
        const bool hi = id.find( "high" ) != std::string::npos, soft = id[0] == 'l';
        const float f = hi ? 165.f : 104.f;
        membrane( d, sr, f, hi ? 0.24f : 0.32f, soft ? 0.35f : 0.5f, 0.18f, 0.03f, rng, 6 );
        click( d, sr, soft ? 1200.f : 2500.f, 0.8f, 0.002f, soft ? 0.25f : 0.5f, rng );
        drive( d, soft ? 1.2f : 1.8f );
    }
    else if( id == "bb-bongo" || id == "lf-conga" )
    {
        const bool conga = id == "lf-conga";
        const float f = conga ? 310.f : 430.f;
        membrane( d, sr, f, conga ? 0.16f : 0.09f, 0.45f, 0.06f, 0.008f, rng, 6 );
        addModes( d, { { f * 2.2f, 0.3f, 0.015f } }, sr );
        click( d, sr, 2000, 1.f, 0.001f, 0.4f, rng );
    }
    else if( id == "bb-bass" )
    {
        // a sub stab tuned to C2, with a bit of grit on top
        each( [&]( float t ) {
            const float x = sw( t, 90, 65.41f, 0.02f, sr );
            return ( x + 0.25f * std::sin( 2 * (float)sw2.ph ) ) * ad( t, 0.002f, 0.6f );
        } );
        sw2.ph = 0;
        drive( d, 2.f );
        Biquad( F::LP, 1800, 0.7f, sr ).run( d );
    }
    else if( id == "bb-snap" || id == "lf-snap" )
    {
        Biquad bp( F::BP, id[0] == 'l' ? 2300.f : 2700.f, 1.3f, sr );
        each( [&]( float t ) { return bp( rng() ) * ad( t, 0.0005f, 0.03f ) * 2.f + std::sin( twoPi * 2900 * t ) * env( t, 0.004f ) * 0.3f; } );
    }
    else if( id == "bb-crash" )
    {
        metalModes( d, sr, 90, 900, 13000, 2.2f, 0.9f, rng );
        Biquad hp( F::HP, 3500, 0.7f, sr );
        each( [&]( float t ) { return hp( rng() ) * ad( t, 0.001f, 0.7f ) * 0.5f; } );
        Biquad( F::LP, 9000, 0.7f, sr ).run( d );
        Biquad( F::HP, 600, 0.7f, sr ).run( d );
    }
    else if( id == "bb-scratch" )
    {
        // a short "ahh" (sawtooth through two formants), then scratched forward-back-forward
        const int srcN = (int)( 0.6f * sr );
        std::vector<float> src( (size_t)srcN );
        Biquad f1( F::BP, 750, 4, sr ), f2( F::BP, 1250, 5, sr ), f3( F::BP, 2600, 6, sr );
        float ph = 0;
        for( int i = 0; i < srcN; ++i )
        {
            ph += 180.f / sr; ph -= std::floor( ph );
            const float saw = 2 * ph - 1 + rng() * 0.05f;
            src[(size_t)i] = f1( saw ) * 1.f + f2( saw ) * 0.7f + f3( saw ) * 0.3f;
        }
        // hand movement: position in the "record" over time
        auto posAt = [&]( float t ) {
            const float seg[] = { 0.f, 0.11f, 0.2f, 0.32f, 0.45f };
            const float pos[] = { 0.f, 0.22f, 0.05f, 0.35f, 0.36f };
            for( int k = 0; k < 4; ++k )
                if( t < seg[k + 1] )
                {
                    const float u = ( t - seg[k] ) / ( seg[k + 1] - seg[k] ), s = 0.5f - 0.5f * std::cos( u * 3.14159f );
                    return pos[k] + ( pos[k + 1] - pos[k] ) * s;
                }
            return pos[4];
        };
        for( int i = 0; i < n; ++i )
        {
            const float p = posAt( T( i ) ) * sr;
            const int i0 = std::clamp( (int)p, 0, srcN - 2 );
            const float fr = p - (float)i0;
            const float v = std::fabs( posAt( T( i ) + 0.001f ) - posAt( T( i ) ) ) * 1000.f; // speed: silent when still
            d[(size_t)i] = ( src[(size_t)i0] * ( 1 - fr ) + src[(size_t)i0 + 1] * fr ) * std::fmin( 1.f, v * 0.8f );
        }
        Biquad( F::HP, 200, 0.7f, sr ).run( d );
        drive( d, 1.6f );
    }

    // ================================================================ lofi
    else if( id == "lf-kick-soft" || id == "lf-kick-pillow" )
    {
        const bool pillow = id == "lf-kick-pillow";
        Biquad lp( F::LP, 1500, 0.7f, sr );
        each( [&]( float t ) {
            float x = sw( t, pillow ? 105.f : 125.f, pillow ? 44.f : 50.f, pillow ? 0.06f : 0.04f, sr ) * ad( t, 0.0015f, pillow ? 0.4f : 0.26f );
            x += lp( rng() ) * env( t, 0.004f ) * 0.35f;
            return x;
        } );
        saturate( d, pillow ? 2.f : 1.5f );
        Biquad( F::LP, pillow ? 1800.f : 2600.f, 0.6f, sr ).run( d );
    }
    else if( id == "lf-snare-dusty" )
    {
        membrane( d, sr, 205, 0.1f, 0.6f, 0.08f, 0.01f, rng, 6, 0.8f );
        Biquad bp( F::BP, 2200, 0.5f, sr );
        each( [&]( float t ) { return bp( rng() ) * ad( t, 0.001f, 0.17f ) * 2.f; } );
        drive( d, 1.5f );
    }
    else if( id == "lf-snare-brush" )
    {
        // a brush swish: slow rise of filtered noise, a soft head tap underneath
        Biquad bp( F::BP, 3200, 0.6f, sr ), lp( F::LP, 6000, 0.7f, sr );
        each( [&]( float t ) { return lp( bp( rng() ) ) * ad( t, 0.018f, 0.16f ) * 2.2f; } );
        membrane( d, sr, 200, 0.07f, 0.4f, 0.03f, 0.01f, rng, 5, 0.35f );
    }
    else if( id == "lf-hat-closed" || id == "lf-hat-open" )
    {
        const bool open = id == "lf-hat-open";
        metalModes( d, sr, 50, 3500, 13000, open ? 0.45f : 0.05f, open ? 0.25f : 0.025f, rng );
        Biquad hp( F::HP, 5000, 0.7f, sr );
        each( [&]( float t ) { return hp( rng() ) * ( open ? ad( t, 0.001f, 0.25f ) : ad( t, 0.0006f, 0.025f ) ) * 0.5f; } );
        Biquad( F::HP, 3000, 0.7f, sr ).run( d );
    }
    else if( id == "lf-shaker" || id == "ns-shaker" || id == "808-maracas" )
    {
        // grains of sand: sparse noise flecks inside a short swell
        const bool m8 = id == "808-maracas";
        Biquad hp( F::HP, m8 ? 7000.f : 4500.f, 0.7f, sr ), bp( F::BP, m8 ? 9000.f : 6500.f, 0.8f, sr );
        each( [&]( float t ) {
            const float e = m8 ? ad( t, 0.002f, 0.022f ) : ad( t, 0.014f, 0.06f );
            const float grain = m8 ? rng() : ( rng.uni() < 0.25f ? rng() * 2.f : rng() * 0.25f );
            return bp( hp( grain ) ) * e * 2.f;
        } );
    }
    else if( id == "lf-sub" )
    {
        // warm sine bass at C2, soft attack
        each( [&]( float t ) { return sw( t, 70, 65.41f, 0.03f, sr ) * ad( t, 0.006f, 0.9f ); } );
        saturate( d, 1.4f );
    }
    else if( id == "lf-crackle" )
    {
        // dusty record: hiss, low rumble and random crackles (a bed to play under the beat)
        Biquad hiss( F::BP, 5000, 0.4f, sr ), rumble( F::LP, 90, 0.7f, sr ), pop( F::BP, 2500, 1.5f, sr );
        float popEnv = 0;
        each( [&]( float t ) {
            if( rng.uni() < 7.f / sr ) popEnv = rng.range( 0.3f, 1.f );
            if( rng.uni() < 40.f / sr ) popEnv = std::fmax( popEnv, rng.range( 0.05f, 0.25f ) );
            popEnv *= 0.93f;
            const float fadeIn = std::fmin( 1.f, t / 0.05f );
            return ( hiss( rng() ) * 0.04f + rumble( rng() ) * 0.1f + pop( rng() ) * popEnv * 1.5f ) * fadeIn;
        } );
    }
    else if( id == "lf-ride" )
    {
        metalModes( d, sr, 70, 1800, 11000, 1.6f, 0.8f, rng );
        addModes( d, { { 3300, 0.12f, 0.5f }, { 4700, 0.08f, 0.4f } }, sr );
        Biquad( F::LP, 8000, 0.7f, sr ).run( d );
        Biquad( F::HP, 1200, 0.7f, sr ).run( d );
    }
    else if( id == "lf-kalimba" )
    {
        // a thumb piano at C5: strong fundamental, the tine's inharmonic overtones, a soft tick
        const float f = 523.25f;
        addModes( d, { { f, 1.f, 0.9f }, { f * 5.4f, 0.18f, 0.08f }, { f * 2.001f, 0.06f, 0.4f }, { f * 9.3f, 0.06f, 0.03f } }, sr );
        click( d, sr, 1800, 0.8f, 0.001f, 0.15f, rng );
    }

    // ================================================================ 808
    else if( id == "808-kick" || id == "808-kick-punch" )
    {
        const bool punch = id == "808-kick-punch";
        each( [&]( float t ) {
            float x = sw( t, punch ? 150.f : 95.f, punch ? 56.f : 50.f, punch ? 0.018f : 0.012f, sr ) * env( t, punch ? 0.22f : 0.55f );
            x += std::sin( twoPi * 1600 * t ) * env( t, 0.0012f ) * 0.4f; // the trigger click
            return x;
        } );
        if( punch ) saturate( d, 1.8f );
    }
    else if( id == "808-snare" || id == "808-snare-snappy" )
    {
        const bool snappy = id == "808-snare-snappy";
        addModes( d, { { 180, 0.8f, 0.05f }, { 332, 0.5f, 0.035f } }, sr );
        Biquad hp( F::HP, 1800, 0.7f, sr ), lp( F::LP, 11000, 0.7f, sr );
        each( [&]( float t ) { return lp( hp( rng() ) ) * env( t, snappy ? 0.16f : 0.1f ) * ( snappy ? 1.f : 0.6f ); } );
    }
    else if( id == "808-hat-closed" || id == "808-hat-open" || id == "808-cymbal" )
    {
        const bool open = id == "808-hat-open", cym = id == "808-cymbal";
        SquareMetal m;
        Biquad bp( F::BP, cym ? 7000.f : 10000.f, 1.f, sr ), hp( F::HP, cym ? 4000.f : 7000.f, 0.7f, sr );
        Biquad hpHi( F::HP, 9500, 0.7f, sr );
        each( [&]( float t ) {
            const float x = m( metal808, sr );
            if( cym ) return hp( bp( x ) ) * ad( t, 0.0008f, 0.15f ) * 0.6f + hpHi( x ) * ad( t, 0.001f, 0.9f ) * 0.7f;
            return hp( bp( x ) ) * ad( t, 0.0005f, open ? 0.35f : 0.04f );
        } );
    }
    else if( id == "808-rim" )
    {
        addModes( d, { { 1670, 0.8f, 0.008f }, { 500, 0.6f, 0.01f } }, sr );
        Biquad( F::HP, 300, 0.7f, sr ).run( d );
        saturate( d, 2.f );
    }
    else if( id == "808-tom-low" || id == "808-tom-high" )
    {
        const bool hi = id == "808-tom-high";
        each( [&]( float t ) { return sw( t, hi ? 230.f : 120.f, hi ? 190.f : 98.f, 0.04f, sr ) * env( t, hi ? 0.2f : 0.28f ) + rng() * env( t, 0.006f ) * 0.08f; } );
    }
    else if( id == "808-cowbell" )
    {
        float p1 = 0, p2 = 0;
        Biquad bp( F::BP, 2600, 0.8f, sr ), lp( F::LP, 5000, 0.7f, sr );
        each( [&]( float t ) {
            p1 += 540.f / sr; p1 -= std::floor( p1 );
            p2 += 800.f / sr; p2 -= std::floor( p2 );
            const float x = ( p1 < 0.5f ? 1.f : -1.f ) + ( p2 < 0.5f ? 1.f : -1.f );
            const float e = t < 0.01f ? 1.f : 0.4f * std::exp( -( t - 0.01f ) / 0.15f ) + 0.6f * std::exp( -( t - 0.01f ) / 0.012f );
            return lp( bp( x ) ) * e;
        } );
    }
    else if( id == "808-bass" || id == "808-bass-dirty" )
    {
        // the long 808 at C2: plays tuned from the keys
        const bool dirty = id == "808-bass-dirty";
        each( [&]( float t ) {
            return sw( t, dirty ? 120.f : 100.f, 65.41f, 0.025f, sr ) * ad( t, 0.001f, dirty ? 0.9f : 1.2f ) + std::sin( twoPi * 1400 * t ) * env( t, 0.001f ) * 0.3f;
        } );
        drive( d, dirty ? 4.f : 1.3f );
        if( dirty ) Biquad( F::LP, 3500, 0.7f, sr ).run( d );
    }
    else if( id == "808-clave" )
    {
        addModes( d, { { 2500, 1.f, 0.02f } }, sr );
    }

    // ================================================================ neo-soul live kit
    else if( id == "ns-kick" || id == "ns-kick-open" )
    {
        // felt beater on a muffled 22" kick: head modes, the beater's thud, the port's air
        const bool open = id == "ns-kick-open";
        membrane( d, sr, open ? 56.f : 60.f, open ? 0.38f : 0.2f, 0.42f, 0.1f, 0.015f, rng, 8 );
        Biquad air( F::LP, 120, 0.7f, sr );
        each( [&]( float t ) { return std::sin( twoPi * 42 * t ) * ad( t, 0.003f, 0.05f ) * 0.5f + air( rng() ) * env( t, 0.03f ) * 1.5f; } );
        click( d, sr, 2800, 0.7f, 0.0018f, 0.5f, rng ); // felt on the head
        click( d, sr, 900, 1.2f, 0.004f, 0.4f, rng );
        drive( d, 1.3f );
        Biquad( F::Peak, 3500, 1.f, sr, 2 ).run( d );
    }
    else if( id == "ns-snare" || id == "ns-snare-ghost" || id == "ns-rimshot" )
    {
        // a 14" snare: head modes, wires that buzz a moment after the hit, the stick tip
        const bool ghost = id == "ns-snare-ghost", rim = id == "ns-rimshot";
        membrane( d, sr, 196, ghost ? 0.09f : 0.14f, ghost ? 0.4f : 0.6f, ghost ? 0.03f : 0.1f, 0.008f, rng, 10, ghost ? 0.5f : 1.f );
        Biquad bp( F::BP, ghost ? 3000.f : 4300.f, 0.6f, sr ), hp( F::HP, 1500, 0.7f, sr ), lp( F::LP, ghost ? 6000.f : 11000.f, 0.7f, sr );
        const float wireDelay = 0.0015f;
        each( [&]( float t ) {
            if( t < wireDelay ) return 0.f;
            const float tt = t - wireDelay;
            return lp( hp( bp( rng() ) ) ) * ad( tt, 0.002f, ghost ? 0.11f : 0.2f ) * ( ghost ? 1.4f : 2.4f );
        } );
        click( d, sr, ghost ? 2500.f : 5000.f, 0.7f, 0.0012f, ghost ? 0.4f : 1.f, rng );
        if( rim ) addModes( d, { { 920, 0.5f, 0.06f }, { 1830, 0.3f, 0.04f }, { 3650, 0.2f, 0.02f } }, sr );
        drive( d, rim ? 1.6f : 1.25f );
    }
    else if( id == "ns-hat-closed" || id == "ns-hat-open" || id == "ns-hat-pedal" )
    {
        const bool open = id == "ns-hat-open", pedal = id == "ns-hat-pedal";
        metalModes( d, sr, 80, pedal ? 2000.f : 3000.f, 15000, open ? 0.9f : ( pedal ? 0.04f : 0.07f ), open ? 0.45f : 0.03f, rng, 0.9f );
        Biquad hp( F::HP, pedal ? 2500.f : 6000.f, 0.7f, sr ), bp( F::BP, 8000, 0.5f, sr );
        // the "chick" of the two plates, and for an open hat the sizzle that wobbles as they rattle
        float wob = 0;
        each( [&]( float t ) {
            wob += twoPi * 9.f / sr;
            const float sizzle = open ? ( 0.75f + 0.25f * std::sin( wob ) ) * ad( t, 0.002f, 0.45f ) : ad( t, pedal ? 0.004f : 0.0006f, pedal ? 0.02f : 0.03f );
            return hp( bp( rng() ) ) * sizzle * 0.9f;
        } );
        if( !pedal ) click( d, sr, 7000, 0.8f, 0.0008f, 0.4f, rng ); // stick tip
        Biquad( F::HP, pedal ? 900.f : 2000.f, 0.7f, sr ).run( d );
    }
    else if( id == "ns-cross-stick" )
    {
        // stick laid across the rim: a woody knock with a little snare body under it
        addModes( d, { { 540, 0.6f, 0.04f }, { 1320, 0.7f, 0.03f }, { 2150, 0.4f, 0.02f }, { 3900, 0.2f, 0.01f } }, sr );
        membrane( d, sr, 196, 0.06f, 0.5f, 0.02f, 0.01f, rng, 6, 0.25f );
        click( d, sr, 3000, 1.f, 0.0008f, 0.8f, rng );
        drive( d, 1.4f );
    }
    else if( id == "ns-tom-floor" || id == "ns-tom-rack" )
    {
        const bool floor = id == "ns-tom-floor";
        membrane( d, sr, floor ? 88.f : 142.f, floor ? 0.55f : 0.4f, 0.5f, 0.06f, 0.04f, rng, 10 );
        click( d, sr, 4000, 0.7f, 0.0012f, 0.5f, rng );
        drive( d, 1.3f );
    }
    else if( id == "ns-ride" || id == "ns-ride-bell" )
    {
        const bool bell = id == "ns-ride-bell";
        metalModes( d, sr, 100, 1500, 14000, 3.f, 1.2f, rng, bell ? 0.5f : 1.f );
        if( bell ) addModes( d, { { 731, 0.5f, 1.6f }, { 1462 * 1.03f, 0.6f, 1.4f }, { 2210, 0.45f, 1.1f }, { 2950, 0.35f, 0.9f }, { 4180, 0.25f, 0.6f } }, sr );
        else addModes( d, { { 3400, 0.15f, 0.6f }, { 5200, 0.12f, 0.5f } }, sr ); // the stick's ping
        Biquad hp( F::HP, 5000, 0.7f, sr );
        each( [&]( float t ) { return hp( rng() ) * ad( t, 0.001f, 0.25f ) * 0.15f; } );
        click( d, sr, 6000, 0.8f, 0.001f, bell ? 0.3f : 0.5f, rng );
        Biquad( F::HP, 400, 0.7f, sr ).run( d );
    }
    else if( id == "ns-crash" )
    {
        metalModes( d, sr, 140, 700, 15000, 2.6f, 1.f, rng );
        Biquad hp( F::HP, 2500, 0.7f, sr );
        each( [&]( float t ) { return hp( rng() ) * ad( t, 0.002f, 0.9f ) * 0.7f; } );
        Biquad( F::HP, 300, 0.7f, sr ).run( d );
        Biquad( F::LP, 12000, 0.7f, sr ).run( d );
    }

    // ================================================================ the machine stage
    switch( machineOf( id ) )
    {
        case Machine::BoomBap:
            // early-90s sampler: 12-bit at 26 kHz, a little tape, the top softened
            crush( d, sr, 26040.f, 12 );
            drive( d, 1.25f );
            Biquad( F::LP, 12000, 0.6f, sr ).run( d );
            if( id == "bb-snare-crack" || id == "bb-snare-fat" || id == "bb-clap" ) room( a, sr, 0.5f, 0.8f, 0.18f, 5000 );
            break;
        case Machine::Lofi:
            // tape: rounded, the top rolled off, 12-bit grain
            if( id != "lf-crackle" ) drive( d, 1.5f );
            Biquad( F::LP, 7500, 0.6f, sr ).run( d );
            Biquad( F::HighShelf, 3000, 0.7f, sr, -3 ).run( d );
            crush( d, sr, 32000.f, 12 );
            if( id == "lf-snare-dusty" || id == "lf-snap" || id == "lf-snare-brush" || id == "lf-kalimba" ) room( a, sr, 0.7f, 1.f, 0.22f, 3500 );
            break;
        case Machine::Clean808:
            break;
        case Machine::Live:
        {
            // a small wooden studio room, then gentle tape warmth
            const bool cym = id.find( "ride" ) != std::string::npos || id == "ns-crash" || id == "ns-hat-open";
            const bool kick = id.rfind( "ns-kick", 0 ) == 0;
            room( a, sr, cym ? 0.8f : 0.55f, 1.f, kick ? 0.1f : ( cym ? 0.15f : 0.25f ), 6000 );
            for( auto* v : { &a.l, &a.r } )
            {
                Biquad lp( F::LP, 15000, 0.6f, sr );
                for( auto& x : *v ) x = lp( std::tanh( x * 1.2f ) );
            }
            break;
        }
        default: break;
    }
    finish( a, sr );
    return a;
}
} // namespace obzspl::kitsynth
