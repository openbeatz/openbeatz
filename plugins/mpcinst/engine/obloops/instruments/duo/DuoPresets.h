// OpenBeatz Duo factory sounds. All original. Each sound starts from the default panel and
// changes only what it needs. First sound = what the synth opens with.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "obloops/instruments/duo/DuoParams.h"

#include <initializer_list>
#include <utility>
#include <vector>

namespace openbeat::duo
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

        // ------------------------------------------------------------------ Bass
        add( "Two Saw Bass", "Bass",
             { { Osc1Oct, 1 }, { Osc2Oct, 1 }, { Osc2Tune, 0.54f }, { Mix, 0.45f }, { SubLevel, 0.35f },
               { Drive, 0.4f }, { Cutoff, 0.33f }, { Resonance, 0.25f }, { EnvAmount, 0.45f }, { FDecay, 0.4f },
               { FSustain, 0.15f }, { ADecay, 0.55f }, { ASustain, 0.85f }, { ARelease, 0.18f }, { Velocity, 0.5f } } );
        add( "Round Sub", "Bass",
             { { Osc1Wave, 0.25f }, { Osc1Oct, 1 }, { Osc2Wave, 0.0f }, { Osc2Oct, 0 }, { Osc2Tune, 0.5f },
               { Mix, 0.4f }, { Drive, 0.2f }, { Cutoff, 0.38f }, { Resonance, 0.05f }, { EnvAmount, 0.15f },
               { AAttack, 0.1f }, { ARelease, 0.3f }, { Glide, 0.18f }, { Trigger, TrigLegato }, { Drift, 0.35f } } );
        add( "Fold Funk", "Bass",
             { { Osc1Wave, 0.25f }, { Osc1Oct, 1 }, { Osc2Wave, 0.75f }, { Osc2Oct, 1 }, { Osc2Tune, 0.5f },
               { Mix, 0.3f }, { Fold, 0.45f }, { Drive, 0.35f }, { Cutoff, 0.36f }, { Resonance, 0.3f },
               { EnvAmount, 0.45f }, { FDecay, 0.33f }, { FSustain, 0.1f }, { ADecay, 0.45f }, { ASustain, 0.7f },
               { ARelease, 0.15f }, { Velocity, 0.65f } } );
        add( "Rubber Square", "Bass",
             { { Osc1Wave, 0.75f }, { Osc1Oct, 1 }, { Osc2Wave, 0.5f }, { Osc2Oct, 1 }, { Osc2Tune, 0.555f },
               { Mix, 0.35f }, { SubLevel, 0.3f }, { Drive, 0.35f }, { Cutoff, 0.27f }, { Resonance, 0.55f },
               { EnvAmount, 0.55f }, { FDecay, 0.32f }, { FSustain, 0.05f }, { ADecay, 0.45f }, { ASustain, 0.6f },
               { ARelease, 0.15f }, { Velocity, 0.65f } } );
        add( "Acid Bounce", "Bass",
             { { Osc1Oct, 1 }, { Mix, 0.0f }, { Drive, 0.5f }, { Cutoff, 0.3f }, { Resonance, 0.72f },
               { EnvAmount, 0.6f }, { FDecay, 0.3f }, { FSustain, 0.0f }, { ADecay, 0.4f }, { ASustain, 0.5f },
               { ARelease, 0.12f }, { Glide, 0.12f }, { GlideMode, GlideLegato }, { Trigger, TrigLegato },
               { Velocity, 0.7f }, { KeyTrack, 1 } } );
        add( "Deep Sync Bass", "Bass",
             { { Osc1Wave, 0.5f }, { Osc1Oct, 1 }, { Osc2Wave, 0.5f }, { Osc2Oct, 1 }, { Osc2Tune, 0.72f },
               { Sync, 1 }, { Mix, 0.55f }, { SubLevel, 0.45f }, { Drive, 0.45f }, { Cutoff, 0.35f },
               { Resonance, 0.2f }, { EnvAmount, 0.5f }, { FDecay, 0.38f }, { FSustain, 0.2f }, { ASustain, 0.85f },
               { ARelease, 0.18f } } );
        add( "Wobble Wheel", "Bass",
             { { Osc1Oct, 1 }, { Osc2Wave, 0.75f }, { Osc2Oct, 1 }, { Osc2Tune, 0.53f }, { SubLevel, 0.4f },
               { Drive, 0.5f }, { Cutoff, 0.25f }, { Resonance, 0.45f }, { EnvAmount, 0.15f }, { LfoSync, 4 },
               { ModDepth, 0.8f }, { WheelMode, WheelFilter }, { ARelease, 0.2f } } );

        // ------------------------------------------------------------------ Lead
        add( "Soul Lead", "Lead",
             { { Osc1Wave, 0.6f }, { Osc1Oct, 2 }, { Osc2Wave, 0.5f }, { Osc2Oct, 2 }, { Osc2Tune, 0.545f },
               { Drive, 0.35f }, { Cutoff, 0.5f }, { Resonance, 0.25f }, { EnvAmount, 0.35f }, { FDecay, 0.5f },
               { FSustain, 0.45f }, { AAttack, 0.12f }, { ARelease, 0.35f }, { Glide, 0.2f }, { Trigger, TrigLegato },
               { ModDepth, 0.55f } } );
        add( "Whistle Sine", "Lead",
             { { Osc1Wave, 0.0f }, { Osc1Oct, 3 }, { Osc2Wave, 0.25f }, { Osc2Oct, 3 }, { Osc2Tune, 0.5f },
               { Mix, 0.25f }, { Drive, 0.15f }, { Cutoff, 0.62f }, { Resonance, 0.0f }, { EnvAmount, 0.1f },
               { AAttack, 0.2f }, { ARelease, 0.35f }, { Glide, 0.3f }, { GlideMode, GlideAlways },
               { Trigger, TrigLegato }, { ModDepth, 0.6f }, { BendRange, 2 } } );
        add( "Sync Scream", "Lead",
             { { Osc1Wave, 0.5f }, { Osc1Oct, 2 }, { Osc2Wave, 0.5f }, { Osc2Oct, 2 }, { Osc2Tune, 0.8f },
               { Sync, 1 }, { Mix, 0.7f }, { Drive, 0.55f }, { Cutoff, 0.58f }, { Resonance, 0.3f },
               { EnvAmount, 0.35f }, { FDecay, 0.5f }, { FSustain, 0.5f }, { ARelease, 0.3f }, { Glide, 0.12f },
               { Trigger, TrigLegato }, { WheelMode, WheelWave }, { ModDepth, 0.7f } } );
        add( "Thin Pulse Lead", "Lead",
             { { Osc1Wave, 0.95f }, { Osc1Oct, 2 }, { Osc2Wave, 0.85f }, { Osc2Oct, 2 }, { Osc2Tune, 0.535f },
               { Drive, 0.3f }, { Cutoff, 0.55f }, { Resonance, 0.15f }, { FilterMode, Low12 }, { EnvAmount, 0.25f },
               { FDecay, 0.45f }, { FSustain, 0.4f }, { ARelease, 0.3f }, { Glide, 0.1f }, { Trigger, TrigLegato },
               { WheelMode, WheelWave }, { ModDepth, 0.6f } } );
        add( "Glass Fold", "Lead",
             { { Osc1Wave, 0.0f }, { Osc1Oct, 2 }, { Osc2Wave, 0.25f }, { Osc2Oct, 3 }, { Osc2Tune, 0.5f },
               { Mix, 0.35f }, { Fold, 0.55f }, { Drive, 0.2f }, { Cutoff, 0.7f }, { Resonance, 0.1f },
               { EnvAmount, 0.2f }, { ADecay, 0.6f }, { ASustain, 0.6f }, { ARelease, 0.4f },
               { WheelMode, WheelFold }, { ModDepth, 0.8f }, { LfoRate, 0.55f } } );
        add( "Talker", "Lead",
             { { Osc1Wave, 0.5f }, { Osc1Oct, 2 }, { Osc2Wave, 0.75f }, { Osc2Oct, 2 }, { Osc2Tune, 0.52f },
               { Drive, 0.4f }, { FilterMode, Band }, { Cutoff, 0.5f }, { Resonance, 0.55f }, { EnvAmount, 0.3f },
               { FAttack, 0.25f }, { FDecay, 0.5f }, { FSustain, 0.3f }, { ARelease, 0.25f }, { Glide, 0.15f },
               { Trigger, TrigLegato }, { WheelMode, WheelFilter }, { ModDepth, 0.5f }, { LfoRate, 0.6f }, { Volume, 0.6f } } );

        // ------------------------------------------------------------------ Duo (two notes at once)
        add( "Duo Fifths", "Duo",
             { { Voices, VoiceDuo }, { Osc1Wave, 0.5f }, { Osc1Oct, 2 }, { Osc2Wave, 0.6f }, { Osc2Oct, 2 },
               { Osc2Tune, 0.505f }, { Drive, 0.3f }, { Cutoff, 0.45f }, { Resonance, 0.2f }, { EnvAmount, 0.35f },
               { FDecay, 0.55f }, { FSustain, 0.35f }, { AAttack, 0.08f }, { ARelease, 0.4f }, { Trigger, TrigLegato } } );
        add( "Duo Brass", "Duo",
             { { Voices, VoiceDuo }, { Osc1Wave, 0.5f }, { Osc1Oct, 2 }, { Osc2Wave, 0.5f }, { Osc2Oct, 2 },
               { Osc2Tune, 0.51f }, { Drive, 0.45f }, { Cutoff, 0.35f }, { Resonance, 0.1f }, { EnvAmount, 0.5f },
               { FAttack, 0.3f }, { FDecay, 0.5f }, { FSustain, 0.4f }, { AAttack, 0.15f }, { ARelease, 0.3f } } );
        add( "Duo Keys", "Duo",
             { { Voices, VoiceDuo }, { Osc1Wave, 0.3f }, { Osc1Oct, 2 }, { Osc2Wave, 0.75f }, { Osc2Oct, 2 },
               { Osc2Tune, 0.505f }, { Cutoff, 0.4f }, { Resonance, 0.15f }, { EnvAmount, 0.45f }, { FDecay, 0.45f },
               { FSustain, 0.1f }, { ADecay, 0.6f }, { ASustain, 0.3f }, { ARelease, 0.35f }, { Velocity, 0.6f },
               { Volume, 0.82f } } );

        // ------------------------------------------------------------------ Pluck & FX
        add( "Boom Bap Pluck", "Pluck",
             { { Osc1Wave, 0.75f }, { Osc1Oct, 2 }, { Osc2Wave, 0.25f }, { Osc2Oct, 3 }, { Osc2Tune, 0.5f },
               { Mix, 0.35f }, { Cutoff, 0.36f }, { Resonance, 0.3f }, { EnvAmount, 0.6f }, { FDecay, 0.3f },
               { FSustain, 0.0f }, { ADecay, 0.45f }, { ASustain, 0.0f }, { ARelease, 0.3f }, { Velocity, 0.6f },
               { Drive, 0.4f }, { Volume, 0.85f } } );
        add( "Fold Bell", "Pluck",
             { { Osc1Wave, 0.0f }, { Osc1Oct, 2 }, { Osc2Wave, 0.0f }, { Osc2Oct, 4 }, { Osc2Tune, 0.5f },
               { Mix, 0.3f }, { Fold, 0.7f }, { Drive, 0.15f }, { Cutoff, 0.75f }, { Resonance, 0.0f },
               { EnvAmount, 0.15f }, { ADecay, 0.62f }, { ASustain, 0.0f }, { ARelease, 0.5f }, { Volume, 0.8f } } );
        add( "Siren Sync", "FX",
             { { Osc1Oct, 2 }, { Osc2Oct, 2 }, { Sync, 1 }, { Osc2Tune, 0.85f }, { Mix, 0.8f }, { Drive, 0.5f },
               { Cutoff, 0.6f }, { Resonance, 0.4f }, { EnvAmount, 0.2f }, { LfoShape, LfoTriangle },
               { LfoRate, 0.35f }, { WheelMode, WheelVibrato }, { ModDepth, 1.0f }, { BendRange, 5 }, { ARelease, 0.4f } } );
        add( "Noise Sweep", "FX",
             { { Mix, 0.5f }, { NoiseLevel, 0.8f }, { Cutoff, 0.2f }, { Resonance, 0.6f }, { FilterMode, Band },
               { EnvAmount, 0.6f }, { FAttack, 0.7f }, { FDecay, 0.7f }, { FSustain, 0.2f }, { AAttack, 0.4f },
               { ARelease, 0.6f }, { WheelMode, WheelFilter }, { ModDepth, 0.8f }, { LfoShape, LfoSampleHold }, { Volume, 0.55f } } );
        return v;
    }();
    return list;
}

} // namespace openbeat::duo
