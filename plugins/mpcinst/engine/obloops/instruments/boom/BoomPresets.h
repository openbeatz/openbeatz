// OpenBeatz Boom factory sounds. All original. Each sound starts from the default panel and
// changes only what it needs. First sound = what the instrument opens with.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "obloops/instruments/boom/BoomParams.h"

#include <initializer_list>
#include <utility>
#include <vector>

namespace openbeat::boom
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

        // ------------------------------------------------------------------ Classic
        add( "Boom", "Classic", {} );
        add( "Long Ring", "Classic", { { Decay, 0.78f }, { Length, LengthRing }, { Punch, 0.3f }, { Drive, 0.15f } } );
        add( "Short Knock", "Classic",
             { { Decay, 0.36f }, { Punch, 0.45f }, { PunchTime, 0.25f }, { Click, 0.45f }, { Drive, 0.3f },
               { Release, 0.15f } } );
        add( "Deep Sub", "Classic",
             { { Punch, 0.1f }, { Click, 0.0f }, { Drive, 0.0f }, { Tone, 0.45f }, { Decay, 0.7f }, { Velocity, 0.2f } } );

        // ------------------------------------------------------------------ Slide
        add( "Slide Line", "Slide",
             { { Glide, 0.38f }, { GlideMode, GlideOverlap }, { Decay, 0.75f }, { Drive, 0.3f }, { Punch, 0.3f } } );
        add( "Long Slide", "Slide",
             { { Glide, 0.62f }, { GlideMode, GlideOverlap }, { Decay, 0.8f }, { Drive, 0.35f }, { Click, 0.15f } } );
        add( "Always Slide", "Slide", { { Glide, 0.25f }, { GlideMode, GlideAlways }, { Decay, 0.6f } } );

        // ------------------------------------------------------------------ Dirty
        add( "Dirty Boom", "Dirty",
             { { Drive, 0.55f }, { Shape, ShapeWarm }, { Tone, 0.62f }, { Click, 0.35f }, { Decay, 0.66f } } );
        add( "Hard Clip", "Dirty",
             { { Drive, 0.6f }, { Shape, ShapeHard }, { Tone, 0.68f }, { Punch, 0.4f }, { Click, 0.3f } } );
        add( "Fuzz Growl", "Dirty",
             { { Drive, 0.5f }, { Shape, ShapeFuzz }, { Tone, 0.55f }, { Punch, 0.25f }, { Decay, 0.7f },
               { Glide, 0.35f } } );
        add( "Lofi Boom", "Dirty",
             { { Drive, 0.4f }, { Tone, 0.42f }, { Click, 0.1f }, { Punch, 0.2f }, { Decay, 0.6f } } );

        // ------------------------------------------------------------------ Soul
        add( "Round Sine Bass", "Soul",
             { { Punch, 0.08f }, { Click, 0.05f }, { Decay, 0.55f }, { Release, 0.25f }, { Drive, 0.15f },
               { Velocity, 0.55f }, { Glide, 0.15f }, { GlideMode, GlideOverlap } } );
        add( "Sine Lead Bass", "Soul",
             { { Tune, 0.75f }, { Punch, 0.05f }, { Click, 0.0f }, { Decay, 0.85f }, { Drive, 0.2f },
               { Glide, 0.3f }, { WheelMode, WheelVibrato }, { ModDepth, 0.35f } } );
        add( "Wobble Sub", "Soul",
             { { WheelMode, WheelWobble }, { ModDepth, 0.8f }, { LfoRate, 0.6f }, { Drive, 0.45f }, { Tone, 0.6f },
               { Decay, 0.8f } } );

        return v;
    }();
    return list;
}

} // namespace openbeat::boom
