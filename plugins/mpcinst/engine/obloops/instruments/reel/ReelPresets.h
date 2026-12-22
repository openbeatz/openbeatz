// OpenBeatz Reel factory sounds. All original. Each sound starts from the default panel and
// changes only what it needs. First sound = what Reel opens with.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "obloops/instruments/reel/ReelParams.h"

#include <initializer_list>
#include <utility>
#include <vector>

namespace openbeat::reel
{

struct Preset
{
    std::string name;
    std::string category;
    Values      values;
};

inline const std::vector<Preset>& factoryPresets()
{
    static const std::vector<Preset> list = [] {
        std::vector<Preset> v;
        auto add = [&]( const char* name, const char* cat, std::initializer_list<std::pair<Param, float>> changes ) {
            Preset p{ name, cat, defaultValues() };
            for( const auto& c : changes ) p.values[(size_t)c.first] = c.second;
            v.push_back( std::move( p ) );
        };

        // ------------------------------------------------------------------ Strings
        add( "Tape Strings", "Strings", {} );
        add( "Cello Section", "Strings", { { TapeA, TCello }, { Tone, 0.45f }, { Room, 0.3f } } );
        add( "Endless Strings", "Strings", { { Length, 1.0f }, { Attack, 0.45f }, { Release, 0.55f }, { Room, 0.4f } } );
        add( "Worn Strings", "Strings", { { Age, 0.7f }, { Wow, 0.5f }, { Flutter, 0.45f }, { Tone, 0.4f } } );
        add( "Short Strip Strings", "Strings", { { Length, 0.35f }, { Release, 0.15f }, { Mechanics, 0.45f } } );

        // ------------------------------------------------------------------ Winds
        add( "Tape Flute", "Winds", { { TapeA, TFlute }, { Room, 0.3f } } );
        add( "Seasick Flute", "Winds", { { TapeA, TFlute }, { Wow, 0.65f }, { Flutter, 0.5f }, { Age, 0.5f }, { WheelMode, WheelWow } } );
        add( "Clarinet", "Winds", { { TapeA, TClarinet }, { Room, 0.3f } } );
        add( "Low Flute", "Winds", { { TapeA, TFlute }, { Speed, 0.35f }, { Tone, 0.4f }, { Room, 0.35f } } );

        // ------------------------------------------------------------------ Choir
        add( "Choir Ah", "Choir", { { TapeA, TChoirAh }, { Room, 0.4f } } );
        add( "Choir Oo", "Choir", { { TapeA, TChoirOo }, { Room, 0.4f } } );
        add( "Haunted Choir", "Choir", { { TapeA, TChoirOo }, { Age, 0.8f }, { Wow, 0.55f }, { Tone, 0.35f }, { Room, 0.55f } } );

        // ------------------------------------------------------------------ Brass
        add( "Brass Section", "Brass", { { TapeA, TBrass }, { Velocity, 0.45f }, { Room, 0.3f } } );
        add( "Dusty Brass", "Brass", { { TapeA, TBrass }, { Age, 0.6f }, { Tone, 0.35f }, { Wow, 0.4f } } );

        // ------------------------------------------------------------------ Blends
        add( "Flute & Strings", "Blends", { { TapeA, TFlute }, { TapeB, TStrings }, { Blend, 0.45f }, { Room, 0.35f }, { WheelMode, WheelBlend } } );
        add( "Choir & Strings", "Blends", { { TapeA, TStrings }, { TapeB, TChoirAh }, { Blend, 0.5f }, { Room, 0.45f } } );
        add( "Cello & Flute", "Blends", { { TapeA, TCello }, { TapeB, TFlute }, { Blend, 0.45f }, { Room, 0.3f } } );
        add( "Brass & Strings", "Blends", { { TapeA, TStrings }, { TapeB, TBrass }, { Blend, 0.4f }, { Velocity, 0.35f } } );

        // ------------------------------------------------------------------ Other
        add( "Tape Vibes", "Other", { { TapeA, TVibes }, { Room, 0.35f }, { Velocity, 0.5f }, { Release, 0.62f } } );
        add( "Lofi Strings", "Other", { { Age, 0.9f }, { Tone, 0.28f }, { Wow, 0.45f }, { Flutter, 0.5f }, { Room, 0.2f } } );
        return v;
    }();
    return list;
}

} // namespace openbeat::reel
