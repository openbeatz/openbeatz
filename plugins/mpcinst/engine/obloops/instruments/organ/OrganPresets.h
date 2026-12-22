// OpenBeatz Tonewheel factory sounds. Drawbar settings are written the way organists write them:
// "88 8000 000" = 16' 5 1/3' | 8' 4' 2 2/3' 2' | 1 3/5' 1 1/3' 1'. All sounds are original.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "obloops/instruments/organ/OrganParams.h"

#include <initializer_list>
#include <utility>
#include <vector>

namespace openbeat::organ
{

struct Preset
{
    std::string name;
    std::string category;
    Values      values;
};

// "888000000" (spaces ignored) -> the nine drawbars of one manual
inline void setDrawbars( Values& v, int first, const char* bars )
{
    int k = 0;
    for( const char* c = bars; *c && k < kNumDrawbars; ++c )
        if( *c >= '0' && *c <= '8' ) v[(size_t)( first + k++ )] = (float)( *c - '0' );
}

inline const std::vector<Preset>& factoryPresets()
{
    static const std::vector<Preset> list = [] {
        std::vector<Preset> v;
        auto add = [&]( const char* name, const char* cat, const char* upper, const char* lower, int p16, int p8,
                        std::initializer_list<std::pair<Param, float>> changes ) {
            Preset p{ name, cat, defaultValues() };
            setDrawbars( p.values, U16, upper );
            setDrawbars( p.values, L16, lower );
            p.values[P16] = (float)p16;
            p.values[P8]  = (float)p8;
            for( const auto& c : changes ) p.values[(size_t)c.first] = c.second;
            v.push_back( std::move( p ) );
        };

        // ------------------------------------------------------------------ Jazz
        add( "Jazz Trio", "Jazz", "88 8000 000", "00 8540 000", 6, 3,
             { { PercOn, 1 }, { PercHarmonic, 1 }, { PercVolume, 0 }, { PercDecay, 0 }, { VibMode, C3 }, { VibUpper, 1 },
               { Click, 0.55f }, { Drive, 0.22f } } );
        add( "Late Night Jazz", "Jazz", "80 8000 000", "00 7530 000", 5, 2,
             { { PercOn, 1 }, { PercHarmonic, 0 }, { PercVolume, 1 }, { PercDecay, 1 }, { VibMode, C3 }, { VibUpper, 1 },
               { Click, 0.45f }, { Drive, 0.12f }, { Tone, 0.42f }, { Room, 0.3f } } );
        add( "Walking Bass Comp", "Jazz", "88 8000 000", "00 8800 000", 8, 4,
             { { PercOn, 1 }, { PercHarmonic, 1 }, { PercVolume, 1 }, { VibMode, C3 }, { VibUpper, 1 }, { Click, 0.6f },
               { Drive, 0.18f } } );
        add( "Bop Lead", "Jazz", "88 8800 000", "00 6600 000", 6, 3,
             { { PercOn, 1 }, { PercHarmonic, 1 }, { VibMode, V3 }, { VibUpper, 1 }, { Click, 0.65f }, { Drive, 0.3f },
               { Speed, SpeedFast } } );

        // ------------------------------------------------------------------ Gospel & Soul
        add( "Gospel Shout", "Gospel & Soul", "88 8800 888", "00 8880 000", 8, 6,
             { { VibMode, C3 }, { VibUpper, 1 }, { VibLower, 1 }, { Click, 0.6f }, { Drive, 0.48f }, { Speed, SpeedFast },
               { Tone, 0.55f } , { AmpModel, Cab145 } } );
        add( "Sunday Morning", "Gospel & Soul", "88 6000 000", "00 8600 000", 7, 4,
             { { VibMode, C3 }, { VibUpper, 1 }, { VibLower, 1 }, { Click, 0.4f }, { Drive, 0.2f }, { Room, 0.3f } } );
        add( "Soul Groove", "Gospel & Soul", "83 8000 000", "00 8400 000", 6, 3,
             { { VibMode, C3 }, { VibUpper, 1 }, { Click, 0.55f }, { Drive, 0.3f } } );
        add( "Church Hymn", "Gospel & Soul", "68 8600 000", "00 7640 000", 6, 4,
             { { VibMode, C1 }, { VibUpper, 1 }, { VibLower, 1 }, { Click, 0.2f }, { Drive, 0.08f }, { Room, 0.45f },
               { Rotary, 0 } } );
        add( "Full Sanctified", "Gospel & Soul", "88 8888 888", "00 8888 000", 8, 8,
             { { VibMode, C3 }, { VibUpper, 1 }, { VibLower, 1 }, { Click, 0.7f }, { Drive, 0.55f }, { Speed, SpeedFast } } );

        // ------------------------------------------------------------------ Funk & Rock
        add( "Funk Comp", "Funk & Rock", "88 8000 000", "00 8400 000", 6, 3,
             { { PercOn, 1 }, { PercHarmonic, 1 }, { PercDecay, 0 }, { VibUpper, 0 }, { Click, 0.8f }, { Drive, 0.35f } } );
        add( "Blues Shuffle", "Funk & Rock", "88 8800 000", "00 8600 000", 7, 4,
             { { PercOn, 1 }, { PercHarmonic, 0 }, { VibMode, C3 }, { VibUpper, 1 }, { Click, 0.6f }, { Drive, 0.42f } , { AmpModel, Cab145 } } );
        add( "Rock Grit", "Funk & Rock", "88 8600 000", "00 8800 000", 8, 5,
             { { VibMode, C3 }, { VibUpper, 1 }, { Click, 0.7f }, { Drive, 0.78f }, { Speed, SpeedFast }, { Tone, 0.6f } , { AmpModel, Cab145 } } );
        add( "Screaming Lead", "Funk & Rock", "88 8888 888", "00 8800 000", 8, 6,
             { { VibMode, V3 }, { VibUpper, 0 }, { Click, 0.75f }, { Drive, 0.92f }, { Speed, SpeedFast }, { Tone, 0.62f } , { AmpModel, Cab145 } } );
        add( "Reggae Bubble", "Funk & Rock", "00 8800 000", "00 6600 000", 6, 3,
             { { PercOn, 1 }, { PercHarmonic, 0 }, { VibUpper, 0 }, { Click, 0.75f }, { Drive, 0.15f }, { Rotary, 0 } } );

        // ------------------------------------------------------------------ Neo Soul & Lofi
        add( "Neo Soul Chords", "Neo Soul & Lofi", "00 8530 000", "00 7400 000", 5, 2,
             { { VibMode, C3 }, { VibUpper, 1 }, { Click, 0.3f }, { Drive, 0.18f }, { Tone, 0.42f }, { Room, 0.3f } } );
        add( "Velvet Drawbars", "Neo Soul & Lofi", "60 8400 000", "00 6400 000", 5, 2,
             { { VibMode, C2 }, { VibUpper, 1 }, { Click, 0.25f }, { Drive, 0.1f }, { Tone, 0.38f }, { Room, 0.35f },
               { MicSpread, 0.9f } } );
        add( "Dusty Sample", "Neo Soul & Lofi", "88 8000 000", "00 8400 000", 6, 3,
             { { PercOn, 1 }, { PercHarmonic, 1 }, { VibMode, C3 }, { VibUpper, 1 }, { Click, 0.55f }, { Drive, 0.38f },
               { Age, 0.85f }, { Leakage, 0.75f }, { Tone, 0.3f }, { Room, 0.3f } , { AmpModel, Cab145 } } );
        add( "Lofi Mellow", "Neo Soul & Lofi", "00 6802 000", "00 5400 000", 4, 2,
             { { VibMode, C3 }, { VibUpper, 1 }, { Click, 0.2f }, { Drive, 0.12f }, { Age, 0.7f }, { Leakage, 0.6f },
               { Tone, 0.28f }, { Room, 0.4f }, { HornDrum, 0.4f } } );
        add( "Whistle Top", "Neo Soul & Lofi", "00 8000 008", "00 6000 000", 4, 2,
             { { VibMode, V2 }, { VibUpper, 1 }, { Click, 0.35f }, { Drive, 0.1f }, { Room, 0.3f } } );

        // ------------------------------------------------------------------ Ballad & Pads
        add( "Ballad Flutes", "Ballad & Pads", "00 8000 000", "00 6000 000", 4, 2,
             { { VibMode, V3 }, { VibUpper, 1 }, { Click, 0.15f }, { Drive, 0.05f }, { Room, 0.45f } } );
        add( "Soft Strings", "Ballad & Pads", "00 4567 654", "00 4560 000", 4, 2,
             { { VibMode, C3 }, { VibUpper, 1 }, { VibLower, 1 }, { Click, 0.0f }, { Drive, 0.08f }, { Room, 0.4f },
               { Tone, 0.45f } } );
        add( "Swell Pad", "Ballad & Pads", "76 8000 004", "00 7600 000", 5, 3,
             { { VibMode, C3 }, { VibUpper, 1 }, { VibLower, 1 }, { Click, 0.0f }, { Drive, 0.12f }, { Room, 0.5f },
               { Speed, SpeedFast }, { Ramp, 0.75f } } );
        add( "Cathedral Full", "Ballad & Pads", "86 8868 568", "00 8880 000", 8, 8,
             { { VibMode, C3 }, { VibUpper, 1 }, { VibLower, 1 }, { Click, 0.2f }, { Drive, 0.2f }, { Room, 0.65f },
               { Rotary, 0 } } );
        return v;
    }();
    return list;
}

} // namespace openbeat::organ
