// OB SPL3000 starter kit: 16 dusty drum sounds made from scratch in code (no samples, nothing to
// license), so the sampler makes beats the moment it opens. Each is rebuilt from its id when a
// session loads, so they are never saved into sessions.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "SamplerEngine.h"
#include <cmath>

namespace obzspl::kit
{
struct KitSound
{
    const char* id;
    const char* name;
    int choke = 0;    // pad choke group
    float level = 0.8f;
};

inline const std::array<KitSound, 16>& sounds()
{
    // pad 1 is bottom-left on the screen (as on the classic machines)
    static const std::array<KitSound, 16> list{ {
        { "kick-boom", "Kick Boom", 0, 0.9f },
        { "kick-tight", "Kick Tight", 0, 0.85f },
        { "snare-crack", "Snare Crack", 0, 0.8f },
        { "snare-dusty", "Snare Dusty", 0, 0.8f },
        { "hat-closed", "Hat Closed", 1, 0.6f },
        { "hat-open", "Hat Open", 1, 0.55f },
        { "clap", "Clap", 0, 0.75f },
        { "rim", "Rim", 0, 0.7f },
        { "shaker", "Shaker", 0, 0.5f },
        { "tom-low", "Tom Low", 0, 0.75f },
        { "tom-high", "Tom High", 0, 0.75f },
        { "conga", "Conga", 0, 0.7f },
        { "sub-808", "Sub Boom", 0, 0.85f },
        { "snap", "Snap", 0, 0.7f },
        { "ride", "Ride", 0, 0.45f },
        { "block", "Block", 0, 0.6f },
    } };
    return list;
}

namespace detail
{
    constexpr float twoPi = 6.283185307f;

    struct Biquad
    {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        static Biquad make( int type, float fc, float q, float sr ) // 0 LP, 1 HP, 2 BP
        {
            Biquad f;
            const float w = twoPi * std::fmin( fc, sr * 0.45f ) / sr, c = std::cos( w ), al = std::sin( w ) / ( 2 * q );
            float b0, b1, b2;
            if( type == 0 ) { b0 = ( 1 - c ) / 2; b1 = 1 - c; b2 = b0; }
            else if( type == 1 ) { b0 = ( 1 + c ) / 2; b1 = -( 1 + c ); b2 = b0; }
            else { b0 = al; b1 = 0; b2 = -al; }
            const float a0 = 1 + al;
            f.b0 = b0 / a0; f.b1 = b1 / a0; f.b2 = b2 / a0; f.a1 = -2 * c / a0; f.a2 = ( 1 - al ) / a0;
            return f;
        }
        float operator()( float x )
        {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };

    struct Noise
    {
        unsigned int s = 22222;
        float operator()() { s = s * 1664525u + 1013904223u; return (float)( (int)( s >> 8 ) - ( 1 << 23 ) ) / (float)( 1 << 23 ); }
    };

    // a bank of square waves at odd ratios: the metal of a hat or a ride
    struct Metal
    {
        float ph[6]{};
        float operator()( float base, float sr )
        {
            static const float ratio[6] = { 1.f, 1.4826f, 1.8004f, 2.5461f, 2.6304f, 3.8968f };
            float sum = 0;
            for( int i = 0; i < 6; ++i )
            {
                ph[i] += base * ratio[i] / sr;
                ph[i] -= std::floor( ph[i] );
                sum += ph[i] < 0.5f ? 1.f : -1.f;
            }
            return sum / 6.f;
        }
    };

    inline float drum( float t, float fHi, float fLo, float pitchTau, float& phase, float sr )
    {
        const float f = fLo + ( fHi - fLo ) * std::exp( -t / pitchTau );
        phase += twoPi * f / sr;
        return std::sin( phase );
    }
}

// Builds one starter sound at the given rate. Unknown id: nullptr.
inline SamplePtr make( const juce::String& id, double rate = 44100.0 )
{
    using namespace detail;
    const float sr = (float)rate;
    float seconds = 0.6f;
    if( id == "sub-808" ) seconds = 2.2f;
    else if( id == "ride" ) seconds = 1.8f;
    else if( id == "hat-open" ) seconds = 0.9f;
    else if( id == "kick-boom" ) seconds = 0.9f;
    else if( id.startsWith( "tom" ) ) seconds = 0.7f;
    const int n = (int)( seconds * sr );

    auto s = std::make_shared<Sample>();
    s->audio.setSize( 1, n );
    s->rate = rate;
    s->builtin = id;
    for( auto& k : sounds() ) if( id == k.id ) s->name = k.name;
    if( s->name.isEmpty() ) return nullptr;
    float* d = s->audio.getWritePointer( 0 );

    Noise noise;
    Metal metal;
    float ph = 0, ph2 = 0;
    auto lp = Biquad::make( 0, 9000, 0.7f, sr ), hp = Biquad::make( 1, 30, 0.7f, sr ), bp = Biquad::make( 2, 1000, 1, sr ), bp2 = bp;

    if( id == "snare-crack" ) { bp = Biquad::make( 2, 3200, 0.6f, sr ); hp = Biquad::make( 1, 1200, 0.7f, sr ); }
    else if( id == "snare-dusty" ) { bp = Biquad::make( 2, 2200, 0.5f, sr ); lp = Biquad::make( 0, 5200, 0.7f, sr ); }
    else if( id.startsWith( "hat" ) ) { hp = Biquad::make( 1, 6500, 0.7f, sr ); bp = Biquad::make( 2, 9500, 0.9f, sr ); }
    else if( id == "clap" ) { bp = Biquad::make( 2, 1150, 1.4f, sr ); bp2 = Biquad::make( 2, 2400, 1.0f, sr ); }
    else if( id == "shaker" ) { hp = Biquad::make( 1, 5200, 0.7f, sr ); lp = Biquad::make( 0, 11000, 0.7f, sr ); }
    else if( id == "snap" ) { bp = Biquad::make( 2, 2600, 1.2f, sr ); }
    else if( id == "ride" ) { bp = Biquad::make( 2, 5600, 0.8f, sr ); hp = Biquad::make( 1, 3000, 0.7f, sr ); }
    else if( id == "rim" ) { bp = Biquad::make( 2, 1700, 3.f, sr ); }

    for( int i = 0; i < n; ++i )
    {
        const float t = (float)i / sr;
        float x = 0;
        if( id == "kick-boom" )
        {
            x = drum( t, 160, 47, 0.035f, ph, sr ) * std::exp( -t / 0.32f );
            x += lp( noise() ) * std::exp( -t / 0.004f ) * 0.5f;
            x = std::tanh( x * 1.6f );
        }
        else if( id == "kick-tight" )
        {
            x = drum( t, 210, 58, 0.022f, ph, sr ) * std::exp( -t / 0.15f );
            x += bp( noise() ) * std::exp( -t / 0.006f ) * 1.4f;
            x = std::tanh( x * 2.0f );
        }
        else if( id == "snare-crack" || id == "snare-dusty" )
        {
            const bool dusty = id == "snare-dusty";
            const float tone = ( drum( t, dusty ? 230.f : 260.f, dusty ? 170.f : 190.f, 0.02f, ph, sr ) * 0.6f
                                 + std::sin( ph2 += twoPi * ( dusty ? 300.f : 340.f ) / sr ) * 0.3f )
                               * std::exp( -t / ( dusty ? 0.07f : 0.05f ) );
            const float nz = ( dusty ? lp( bp( noise() ) ) * 1.6f : hp( bp( noise() ) ) * 1.8f ) * std::exp( -t / ( dusty ? 0.17f : 0.13f ) );
            x = std::tanh( ( tone + nz ) * 1.4f );
        }
        else if( id == "hat-closed" || id == "hat-open" )
        {
            const float env = std::exp( -t / ( id == "hat-open" ? 0.28f : 0.035f ) );
            x = hp( bp( metal( 400, sr ) * 0.7f + noise() * 0.5f ) ) * env * 1.6f;
        }
        else if( id == "clap" )
        {
            float env = 0;
            for( float b : { 0.f, 0.011f, 0.022f } ) if( t >= b ) env = std::fmax( env, std::exp( -( t - b ) / 0.006f ) );
            if( t >= 0.03f ) env = std::fmax( env, 0.7f * std::exp( -( t - 0.03f ) / 0.14f ) );
            const float nz = noise();
            x = ( bp( nz ) * 1.2f + bp2( nz ) * 0.6f ) * env * 1.8f;
        }
        else if( id == "rim" )
        {
            x = ( std::sin( ph += twoPi * 1700 / sr ) * 0.6f + std::sin( ph2 += twoPi * 480 / sr ) * 0.5f ) * std::exp( -t / 0.018f );
            x += bp( noise() ) * std::exp( -t / 0.01f ) * 0.8f;
        }
        else if( id == "shaker" )
        {
            const float env = ( 1 - std::exp( -t / 0.012f ) ) * std::exp( -t / 0.07f );
            x = lp( hp( noise() ) ) * env * 2.2f;
        }
        else if( id == "tom-low" || id == "tom-high" )
        {
            const bool hi = id == "tom-high";
            x = drum( t, hi ? 240.f : 150.f, hi ? 165.f : 98.f, 0.06f, ph, sr ) * std::exp( -t / ( hi ? 0.22f : 0.3f ) );
            x += lp( noise() ) * std::exp( -t / 0.01f ) * 0.3f;
            x = std::tanh( x * 1.3f );
        }
        else if( id == "conga" )
        {
            x = drum( t, 380, 290, 0.012f, ph, sr ) * std::exp( -t / 0.16f );
            x += std::sin( ph2 += twoPi * 620 / sr ) * std::exp( -t / 0.02f ) * 0.3f;
        }
        else if( id == "sub-808" )
        {
            x = drum( t, 78, 52, 0.06f, ph, sr ) * std::exp( -t / 0.75f );
            x = std::tanh( x * 1.5f ) * 0.95f;
            if( t < 0.002f ) x *= t / 0.002f;
        }
        else if( id == "snap" )
        {
            x = bp( noise() ) * std::exp( -t / 0.035f ) * 2.f + std::sin( ph += twoPi * 2900 / sr ) * std::exp( -t / 0.006f ) * 0.4f;
        }
        else if( id == "ride" )
        {
            const float env = std::exp( -t / 0.6f );
            x = hp( bp( metal( 520, sr ) ) ) * env * 1.4f + hp( noise() ) * std::exp( -t / 0.15f ) * 0.15f;
            x += std::sin( ph += twoPi * 3200 / sr ) * std::exp( -t / 0.4f ) * 0.06f;
        }
        else if( id == "block" )
        {
            x = ( std::sin( ph += twoPi * 880 / sr ) * 0.7f + std::sin( ph2 += twoPi * 2310 / sr ) * 0.3f ) * std::exp( -t / 0.05f );
        }
        d[i] = x;
    }

    // a touch of the old sampler: gentle tape-like rounding and a softened top, then -1 dB peak
    auto top = Biquad::make( 0, 13500, 0.6f, sr );
    float peak = 0;
    for( int i = 0; i < n; ++i ) { d[i] = top( std::tanh( d[i] * 1.1f ) ); peak = std::fmax( peak, std::abs( d[i] ) ); }
    if( peak > 0 ) s->audio.applyGain( 0.89f / peak );
    // the last few ms fade out
    const int fade = juce::jmin( n, (int)( 0.01f * sr ) );
    s->audio.applyGainRamp( 0, n - fade, fade, 1.f, 0.f );
    return s;
}

// A two-bar boom-bap groove on the starter kit, so Play does something straight away.
inline SequenceView starterBeat()
{
    SequenceView v;
    v.bars = 2;
    const int step = TicksPerBar / 16;
    auto add = [&]( int bar, int s, int pad, int vel ) {
        Event e;
        e.tick = bar * TicksPerBar + s * step;
        e.pad = (short)pad;
        e.vel = (unsigned char)vel;
        e.length = step;
        e.id = (unsigned int)v.events.size() + 1;
        v.events.push_back( e );
    };
    for( int bar = 0; bar < 2; ++bar )
    {
        for( int s = 0; s < 16; s += 2 ) if( !( bar == 1 && s == 14 ) ) add( bar, s, 4, s % 4 == 0 ? 92 : 64 ); // closed hats
        add( bar, 4, 2, 112 );  // snare on 2
        add( bar, 12, 2, 116 ); // and 4
    }
    add( 0, 0, 0, 120 ); add( 0, 7, 0, 84 ); add( 0, 10, 0, 104 );            // kicks, bar 1
    add( 1, 0, 0, 120 ); add( 1, 3, 1, 70 ); add( 1, 9, 0, 98 ); add( 1, 11, 0, 90 ); // bar 2
    add( 1, 14, 5, 80 );   // open hat
    add( 1, 15, 3, 44 );   // ghost snare
    add( 0, 4, 6, 60 );    // a soft clap under the first snare
    std::stable_sort( v.events.begin(), v.events.end(), []( const Event& a, const Event& b ) { return a.tick < b.tick; } );
    return v;
}

// Puts the starter kit on bank A (pads 0-15) with its levels and choke groups.
inline void load( SamplerEngine& e, double rate = 44100.0, int firstPad = 0 )
{
    for( int i = 0; i < 16; ++i )
    {
        const auto& k = sounds()[(size_t)i];
        const int pad = firstPad + i;
        e.assignSample( pad, make( k.id, rate ) );
        e.resetPad( pad );
        e.setPadParam( pad, Level, k.level );
        e.setPadParam( pad, Choke, (float)k.choke );
    }
}
} // namespace obzspl::kit
