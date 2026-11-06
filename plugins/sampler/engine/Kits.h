// OB SPL3000 built-in kits: the original starter kit plus Boom Bap, Lofi, 808 and Neo-Soul Live,
// each 16 pads with levels and choke groups and a two-bar beat to start from. Every sound is
// synthesized in code (StarterKit.h, KitSynth.h): nothing to license, and a session only saves the
// sound's id, so the sounds are rebuilt when it loads.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "KitSynth.h"
#include "StarterKit.h"

namespace obzspl::kits
{
struct Pad
{
    const char* id;
    const char* name;
    int choke = 0;
    float level = 0.8f;
    bool mono = false; // a new hit cuts the last one (basses, the crackle bed)
};

struct Kit
{
    const char* name;
    double bpm;
    float swing;
    std::array<Pad, 16> pads;
};

// Same layout in every kit, so a beat moves between them: 1-2 kicks, 3-4 snares, 5-6 hats,
// 7 clap / snap, 8 rim, 9 shaker, 10-11 toms, 12 percussion, 13 bass, 14 extra, 15 cymbal, 16 extra.
inline const std::vector<Kit>& all()
{
    static const std::vector<Kit> list{
        { "Starter", 90.0, 50.f, {} }, // filled from StarterKit.h below
        { "Boom Bap", 92.0, 56.f, { {
            { "bb-kick-thump", "Kick Thump", 0, 0.9f }, { "bb-kick-knock", "Kick Knock", 0, 0.85f },
            { "bb-snare-crack", "Snare Crack", 0, 0.82f }, { "bb-snare-fat", "Snare Fat", 0, 0.82f },
            { "bb-hat-closed", "Hat Closed", 1, 0.55f }, { "bb-hat-open", "Hat Open", 1, 0.5f },
            { "bb-clap", "Clap", 0, 0.7f }, { "bb-rim", "Rim", 0, 0.65f },
            { "bb-tamb", "Tambourine", 0, 0.5f }, { "bb-tom-low", "Tom Low", 0, 0.75f },
            { "bb-tom-high", "Tom High", 0, 0.75f }, { "bb-bongo", "Bongo", 0, 0.65f },
            { "bb-bass", "Sub Stab", 0, 0.8f, true }, { "bb-snap", "Snap", 0, 0.65f },
            { "bb-crash", "Crash", 0, 0.45f }, { "bb-scratch", "Scratch", 0, 0.6f },
        } } },
        { "Lofi", 80.0, 60.f, { {
            { "lf-kick-soft", "Kick Soft", 0, 0.9f }, { "lf-kick-pillow", "Kick Pillow", 0, 0.9f },
            { "lf-snare-dusty", "Snare Dusty", 0, 0.75f }, { "lf-snare-brush", "Snare Brush", 0, 0.7f },
            { "lf-hat-closed", "Hat Closed", 1, 0.5f }, { "lf-hat-open", "Hat Open", 1, 0.45f },
            { "lf-snap", "Snap", 0, 0.65f }, { "lf-rim", "Rim", 0, 0.6f },
            { "lf-shaker", "Shaker", 0, 0.45f }, { "lf-tom-low", "Tom Low", 0, 0.7f },
            { "lf-tom-high", "Tom High", 0, 0.7f }, { "lf-conga", "Conga", 0, 0.65f },
            { "lf-sub", "Sub Warm", 0, 0.75f, true }, { "lf-crackle", "Vinyl Crackle", 0, 0.5f, true },
            { "lf-ride", "Ride Soft", 0, 0.4f }, { "lf-kalimba", "Kalimba", 0, 0.55f },
        } } },
        { "808", 140.0, 50.f, { {
            { "808-kick", "808 Kick", 0, 0.9f }, { "808-kick-punch", "808 Kick Punch", 0, 0.85f },
            { "808-snare", "808 Snare", 0, 0.75f }, { "808-snare-snappy", "808 Snare Snappy", 0, 0.75f },
            { "808-hat-closed", "808 Hat Closed", 1, 0.5f }, { "808-hat-open", "808 Hat Open", 1, 0.45f },
            { "808-clap", "808 Clap", 0, 0.7f }, { "808-rim", "808 Rim", 0, 0.55f },
            { "808-maracas", "808 Maracas", 0, 0.45f }, { "808-tom-low", "808 Tom Low", 0, 0.7f },
            { "808-tom-high", "808 Tom High", 0, 0.7f }, { "808-cowbell", "808 Cowbell", 0, 0.5f },
            { "808-bass", "808 Bass", 2, 0.85f, true }, { "808-bass-dirty", "808 Bass Dirty", 2, 0.8f, true },
            { "808-cymbal", "808 Cymbal", 0, 0.4f }, { "808-clave", "808 Clave", 0, 0.55f },
        } } },
        { "Neo-Soul Live", 84.0, 58.f, { {
            { "ns-kick", "Kick", 0, 0.9f }, { "ns-kick-open", "Kick Open", 0, 0.85f },
            { "ns-snare", "Snare", 0, 0.8f }, { "ns-snare-ghost", "Snare Ghost", 0, 0.6f },
            { "ns-hat-closed", "Hat Closed", 1, 0.5f }, { "ns-hat-open", "Hat Open", 1, 0.45f },
            { "ns-hat-pedal", "Hat Pedal", 1, 0.45f }, { "ns-cross-stick", "Cross Stick", 0, 0.65f },
            { "ns-shaker", "Shaker", 0, 0.4f }, { "ns-tom-floor", "Tom Floor", 0, 0.75f },
            { "ns-tom-rack", "Tom Rack", 0, 0.7f }, { "ns-tamb", "Tambourine", 0, 0.45f },
            { "ns-rimshot", "Rimshot", 0, 0.75f }, { "ns-ride-bell", "Ride Bell", 0, 0.4f },
            { "ns-ride", "Ride", 0, 0.4f }, { "ns-crash", "Crash", 0, 0.4f },
        } } },
    };
    return list;
}

inline int count() { return (int)all().size(); }
inline const char* name( int kit ) { return all()[(size_t)juce::jlimit( 0, count() - 1, kit )].name; }

// The pad list of a kit (the starter kit comes from StarterKit.h).
inline std::array<Pad, 16> padsOf( int kit )
{
    kit = juce::jlimit( 0, count() - 1, kit );
    if( kit > 0 ) return all()[(size_t)kit].pads;
    std::array<Pad, 16> p{};
    for( size_t i = 0; i < 16; ++i )
    {
        const auto& s = kit::sounds()[i];
        p[i] = { s.id, s.name, s.choke, s.level, false };
    }
    return p;
}

// Builds a built-in sound from its id (any kit's, including the old starter ids). Unknown: nullptr.
inline SamplePtr make( const juce::String& id, double rate = 44100.0 )
{
    if( auto s = kit::make( id, rate ) ) return s;
    const auto a = kitsynth::render( id.toStdString(), (float)rate );
    if( a.frames() == 0 ) return nullptr;
    auto s = std::make_shared<Sample>();
    s->rate = rate;
    s->builtin = id;
    s->audio.setSize( a.stereo() ? 2 : 1, a.frames() );
    s->audio.copyFrom( 0, 0, a.l.data(), a.frames() );
    if( a.stereo() ) s->audio.copyFrom( 1, 0, a.r.data(), a.frames() );
    for( int k = 1; k < count() && s->name.isEmpty(); ++k )
        for( auto& p : all()[(size_t)k].pads ) if( id == p.id ) s->name = p.name;
    if( s->name.isEmpty() ) s->name = id;
    return s;
}

// Puts a kit on 16 pads (from firstPad) with its levels and choke groups.
inline void load( SamplerEngine& e, int kit, double rate = 44100.0, int firstPad = 0 )
{
    const auto pads = padsOf( kit );
    for( int i = 0; i < 16; ++i )
    {
        const int pad = firstPad + i;
        e.assignSample( pad, make( pads[(size_t)i].id, rate ) );
        e.resetPad( pad );
        e.setPadParam( pad, Level, pads[(size_t)i].level );
        e.setPadParam( pad, Choke, (float)pads[(size_t)i].choke );
        if( pads[(size_t)i].mono ) e.setPadParam( pad, Voicing, 1.f );
    }
}

namespace detail
{
    struct Beat
    {
        SequenceView v;
        int firstPad = 0;
        // bar, 16th step, pad (0-15 of the kit), velocity, ticks late (feel), semitones
        void add( int bar, int step, int pad, int vel, int late = 0, int semis = 0, int lengthSteps = 1 )
        {
            Event e;
            e.tick = juce::jlimit( 0, v.bars * TicksPerBar - 1, bar * TicksPerBar + step * ( TicksPerBar / 16 ) + late );
            e.pad = (short)( firstPad + pad );
            e.vel = (unsigned char)juce::jlimit( 1, 127, vel );
            e.semis = (signed char)semis;
            e.length = lengthSteps * ( TicksPerBar / 16 );
            e.id = (unsigned int)v.events.size() + 1;
            v.events.push_back( e );
        }
        SequenceView done()
        {
            std::stable_sort( v.events.begin(), v.events.end(), []( const Event& a, const Event& b ) { return a.tick < b.tick; } );
            for( size_t i = 0; i < v.events.size(); ++i ) v.events[i].id = (unsigned int)i + 1;
            return v;
        }
    };
} // namespace detail

// A two-bar beat for the kit, on the pads from firstPad.
inline SequenceView beat( int kit, int firstPad = 0 )
{
    kit = juce::jlimit( 0, count() - 1, kit );
    if( kit == 0 )
    {
        auto v = kit::starterBeat();
        for( auto& e : v.events ) e.pad = (short)( e.pad + firstPad );
        return v;
    }
    detail::Beat b;
    b.firstPad = firstPad;
    b.v.bars = 2;
    enum { K1, K2, S1, S2, HC, HO, CL, RIM, SHK, TL, TH, PERC, BASS, X1, CYM, X2 };
    const juce::String nm = all()[(size_t)kit].name;

    if( nm == "Boom Bap" )
    {
        for( int bar = 0; bar < 2; ++bar )
        {
            for( int s = 0; s < 16; s += 2 ) if( !( bar == 1 && s == 14 ) ) b.add( bar, s, HC, s % 4 == 0 ? 96 : 70 );
            b.add( bar, 4, S1, 118 );
            b.add( bar, 12, S1, 120 );
            b.add( bar, 4, SHK, 50 ); // tambourine on the backbeat, quiet
            b.add( bar, 12, SHK, 54 );
        }
        b.add( 0, 0, K1, 124 ); b.add( 0, 7, K1, 92 ); b.add( 0, 10, K1, 110 );
        b.add( 1, 0, K1, 124 ); b.add( 1, 3, K2, 76 ); b.add( 1, 9, K1, 104 ); b.add( 1, 11, K1, 92 );
        b.add( 1, 14, HO, 84 );
        b.add( 1, 15, S2, 46 );   // ghost
        b.add( 1, 13, X2, 90 );   // scratch into the turnaround
        b.add( 0, 0, BASS, 80, 0, -5 ); b.add( 1, 9, BASS, 72, 0, -2 );
    }
    else if( nm == "Lofi" )
    {
        b.add( 0, 0, X1, 70, 0, 0, 32 ); // the crackle runs under both bars
        for( int bar = 0; bar < 2; ++bar )
        {
            for( int s = 0; s < 16; ++s )
            {
                if( s % 2 == 0 ) b.add( bar, s, HC, s % 4 == 0 ? 78 : 58, 1 );
                else if( s == 7 || s == 15 ) b.add( bar, s, HC, 34, 2 );
            }
            b.add( bar, 4, S1, 104, 2 );
            b.add( bar, 12, S1, 108, 2 );
            b.add( bar, 12, RIM, 40, 1 );
            for( int s : { 2, 6, 10, 14 } ) b.add( bar, s, SHK, 46 );
        }
        b.add( 0, 0, K1, 118 ); b.add( 0, 10, K1, 96 ); b.add( 0, 11, K2, 60 );
        b.add( 1, 0, K1, 116 ); b.add( 1, 6, K2, 72 ); b.add( 1, 10, K1, 100 );
        b.add( 1, 14, HO, 60 );
        // a little Cm7 on the kalimba
        b.add( 0, 0, X2, 70, 0, -12 + 3 ); b.add( 0, 6, X2, 58, 0, -12 + 7 ); b.add( 0, 12, X2, 62, 0, -12 + 10 );
        b.add( 1, 2, X2, 56, 0, 0 ); b.add( 1, 8, X2, 60, 0, -12 + 10 );
        b.add( 0, 0, BASS, 84, 0, 0, 6 ); b.add( 0, 10, BASS, 70, 0, -2, 4 ); b.add( 1, 0, BASS, 84, 0, -4, 6 ); b.add( 1, 10, BASS, 70, 0, -5, 4 );
    }
    else if( nm == "808" )
    {
        // half-time at 140: snare on 3, hats with rolls, the 808 bass walking under it
        for( int bar = 0; bar < 2; ++bar )
        {
            for( int s = 0; s < 16; s += 2 )
                if( !( bar == 0 && s == 14 ) && !( bar == 1 && s >= 12 ) ) b.add( bar, s, HC, s % 4 == 0 ? 96 : 72 );
            b.add( bar, 8, S1, 120 );
            b.add( bar, 8, CL, 90 );
        }
        // rolls: 1/32 notes at the end of bar 1, triplets in bar 2
        for( int k = 0; k < 4; ++k ) b.add( 0, 13, HC, 60 + 10 * k, k * ( TicksPerBar / 32 ) ); // 32nds over steps 14-15
        for( int k = 0; k < 3; ++k ) b.add( 1, 12, HC, 70 + 8 * k, k * ( TicksPerBar / 24 ) );
        b.add( 1, 14, HO, 80 );
        b.add( 0, 0, BASS, 120, 0, -5, 6 ); b.add( 0, 7, BASS, 100, 0, -5, 3 ); b.add( 0, 10, BASS, 108, 0, -2, 5 );
        b.add( 1, 0, BASS, 120, 0, -7, 6 ); b.add( 1, 6, BASS, 100, 0, -7, 2 ); b.add( 1, 11, BASS, 110, 0, -9, 4 );
        b.add( 0, 0, K2, 100 ); b.add( 1, 0, K2, 100 );
        b.add( 1, 15, RIM, 70 );
    }
    else // Neo-Soul Live: laid-back snare, ghost notes, a lazy hat
    {
        for( int bar = 0; bar < 2; ++bar )
        {
            for( int s = 0; s < 16; ++s )
            {
                const int vel = s % 4 == 0 ? 84 : s % 2 == 0 ? 64 : 40;
                if( !( bar == 1 && s >= 14 ) ) b.add( bar, s, HC, vel, s % 2 ? 2 : 0 ); // 16ths, the off ones a touch late
            }
            b.add( bar, 4, S1, 116, 3 );
            b.add( bar, 12, S1, 120, 3 );
            for( int s : { 7, 9, 15 } ) b.add( bar, s, S2, 34 + ( s % 3 ) * 6, 2 );
        }
        b.add( 1, 14, HO, 70 ); b.add( 1, 15, CL, 40 ); // open hat, then the foot closes it (pad 7: hat pedal)
        b.add( 0, 0, K1, 118 ); b.add( 0, 3, K1, 70, 1 ); b.add( 0, 10, K1, 104, 1 ); b.add( 0, 11, K1, 80, 2 );
        b.add( 1, 0, K1, 116 ); b.add( 1, 7, K1, 86, 2 ); b.add( 1, 10, K1, 102, 1 );
        b.add( 0, 0, X2, 70 ); // the crash on the one
    }
    return b.done();
}

// Tempo and swing a kit's beat was made for.
inline double tempoOf( int kit ) { return all()[(size_t)juce::jlimit( 0, count() - 1, kit )].bpm; }
inline float swingOf( int kit ) { return all()[(size_t)juce::jlimit( 0, count() - 1, kit )].swing; }
} // namespace obzspl::kits
