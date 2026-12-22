// OpenBeatz Mono factory sounds: basses, 808 subs, leads and a few effects. All original.
// Each sound starts from the default panel and changes only what it needs.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "obloops/instruments/mono/MonoParams.h"

#include <initializer_list>
#include <utility>
#include <vector>

namespace openbeat::mono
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
        add( "Fat Funk Bass", "Bass",
             { { Osc1Wave, Saw }, { Osc1Oct, 1 }, { Osc2Wave, Saw }, { Osc2Oct, 1 }, { Osc2Tune, 0.545f },
               { Osc3Wave, Square }, { Osc3Oct, 0 }, { Osc3Level, 0.55f }, { Drive, 0.45f },
               { Cutoff, 0.30f }, { Resonance, 0.25f }, { EnvAmount, 0.50f }, { FDecay, 0.40f }, { FSustain, 0.15f },
               { ADecay, 0.55f }, { ASustain, 0.85f }, { ARelease, 0.18f }, { Velocity, 0.5f } } );
        add( "Neo Soul Sub", "Bass",
             { { Osc1Wave, Triangle }, { Osc1Oct, 1 }, { Osc2Wave, Sine }, { Osc2Oct, 0 }, { Osc2Tune, 0.5f },
               { Osc2Level, 0.6f }, { Drive, 0.2f }, { Cutoff, 0.36f }, { Resonance, 0.05f }, { EnvAmount, 0.18f },
               { FDecay, 0.55f }, { FSustain, 0.4f }, { AAttack, 0.12f }, { ARelease, 0.32f }, { Glide, 0.18f },
               { GlideMode, GlideLegato }, { Trigger, TrigLegato }, { Velocity, 0.35f }, { Drift, 0.35f } } );
        add( "Rubber Funk", "Bass",
             { { Osc1Wave, Square }, { Osc1Oct, 1 }, { Osc2Wave, Saw }, { Osc2Oct, 1 }, { Osc2Tune, 0.56f },
               { Osc2Level, 0.5f }, { Drive, 0.35f }, { Cutoff, 0.26f }, { Resonance, 0.55f }, { EnvAmount, 0.55f },
               { FDecay, 0.33f }, { FSustain, 0.05f }, { ADecay, 0.45f }, { ASustain, 0.6f }, { ARelease, 0.15f },
               { Velocity, 0.65f } } );
        add( "808 Glide", "808",
             { { Osc1Wave, Sine }, { Osc1Oct, 2 }, { Osc2Level, 0.0f }, { Drive, 0.42f }, { Cutoff, 0.62f },
               { Resonance, 0.0f }, { EnvAmount, 0.0f }, { ADecay, 0.78f }, { ASustain, 0.0f }, { ARelease, 0.45f },
               { Glide, 0.32f }, { GlideMode, GlideLegato }, { Trigger, TrigLegato }, { Punch, 0.32f },
               { Velocity, 0.3f }, { Drift, 0.0f }, { BendRange, 5 } } );
        add( "808 Boom", "808",
             { { Osc1Wave, Sine }, { Osc1Oct, 2 }, { Osc2Wave, Triangle }, { Osc2Oct, 1 }, { Osc2Tune, 0.5f },
               { Osc2Level, 0.25f }, { Drive, 0.55f }, { Cutoff, 0.55f }, { Resonance, 0.0f }, { EnvAmount, 0.15f },
               { FDecay, 0.4f }, { FSustain, 0.0f }, { ADecay, 0.74f }, { ASustain, 0.0f }, { ARelease, 0.55f },
               { Punch, 0.55f }, { Velocity, 0.45f }, { Drift, 0.0f }, { BendRange, 5 } } );
        add( "Dirty 808", "808",
             { { Osc1Wave, Sine }, { Osc1Oct, 2 }, { Osc2Wave, Triangle }, { Osc2Oct, 2 }, { Osc2Tune, 0.5f },
               { Osc2Level, 0.35f }, { Drive, 0.88f }, { Cutoff, 0.58f }, { Resonance, 0.1f }, { EnvAmount, 0.2f },
               { FDecay, 0.45f }, { FSustain, 0.2f }, { ADecay, 0.8f }, { ASustain, 0.0f }, { ARelease, 0.5f },
               { Glide, 0.28f }, { GlideMode, GlideLegato }, { Trigger, TrigLegato }, { Punch, 0.42f },
               { Velocity, 0.3f }, { Drift, 0.05f }, { BendRange, 5 } } );
        add( "Long 808 Sustain", "808",
             { { Osc1Wave, Sine }, { Osc1Oct, 2 }, { Osc2Level, 0.0f }, { Drive, 0.35f }, { Cutoff, 0.6f },
               { Resonance, 0.0f }, { EnvAmount, 0.0f }, { ASustain, 1.0f }, { ARelease, 0.5f }, { Glide, 0.36f },
               { GlideMode, GlideLegato }, { Trigger, TrigLegato }, { Punch, 0.25f }, { Velocity, 0.2f },
               { Drift, 0.0f }, { BendRange, 5 } } );
        add( "Dusty Lofi Bass", "Bass",
             { { Osc1Wave, Triangle }, { Osc1Oct, 1 }, { Osc2Wave, Shark }, { Osc2Oct, 1 }, { Osc2Tune, 0.56f },
               { Osc2Level, 0.45f }, { NoiseLevel, 0.08f }, { Drive, 0.4f }, { Cutoff, 0.29f }, { Resonance, 0.12f },
               { EnvAmount, 0.3f }, { FDecay, 0.5f }, { FSustain, 0.2f }, { ADecay, 0.6f }, { ASustain, 0.7f },
               { ARelease, 0.3f }, { Velocity, 0.35f }, { Drift, 0.7f } } );
        add( "Wobble Bass (move wheel)", "Bass",
             { { Osc1Wave, Saw }, { Osc1Oct, 0 }, { Osc2Wave, Square }, { Osc2Oct, 1 }, { Osc2Tune, 0.55f },
               { Osc2Level, 0.8f }, { Drive, 0.6f }, { Cutoff, 0.25f }, { Resonance, 0.5f }, { EnvAmount, 0.2f },
               { FDecay, 0.6f }, { FSustain, 0.5f }, { ARelease, 0.2f }, { LfoSync, 4 }, { ModDepth, 0.9f },
               { WheelMode, WheelWobble }, { Velocity, 0.2f } } );
        add( "Squelch", "Bass",
             { { Osc1Wave, Saw }, { Osc1Oct, 1 }, { Osc2Level, 0.0f }, { Drive, 0.5f }, { Cutoff, 0.24f },
               { Resonance, 0.78f }, { EnvAmount, 0.6f }, { KeyTrack, 1 }, { FDecay, 0.36f }, { FSustain, 0.0f },
               { ADecay, 0.5f }, { ASustain, 0.8f }, { ARelease, 0.12f }, { Glide, 0.17f },
               { GlideMode, GlideLegato }, { Trigger, TrigLegato }, { Velocity, 0.7f }, { Drift, 0.1f } } );
        add( "Boom Bap Pluck", "Bass",
             { { Osc1Wave, Shark }, { Osc1Oct, 1 }, { Osc2Wave, Square }, { Osc2Oct, 0 }, { Osc2Tune, 0.5f },
               { Osc2Level, 0.35f }, { Drive, 0.5f }, { Cutoff, 0.28f }, { Resonance, 0.3f }, { EnvAmount, 0.45f },
               { FDecay, 0.3f }, { FSustain, 0.0f }, { ADecay, 0.52f }, { ASustain, 0.0f }, { ARelease, 0.35f },
               { Velocity, 0.6f } } );
        add( "Thunder Pedal", "Bass",
             { { Osc1Wave, Saw }, { Osc1Oct, 0 }, { Osc2Wave, Saw }, { Osc2Oct, 0 }, { Osc2Tune, 0.565f },
               { Osc3Wave, Saw }, { Osc3Oct, 1 }, { Osc3Tune, 0.44f }, { Osc3Level, 0.7f }, { Drive, 0.5f },
               { Cutoff, 0.30f }, { Resonance, 0.15f }, { EnvAmount, 0.35f }, { FAttack, 0.35f }, { FDecay, 0.65f },
               { FSustain, 0.35f }, { AAttack, 0.2f }, { ARelease, 0.5f }, { Velocity, 0.2f }, { Drift, 0.4f } } );

        // ------------------------------------------------------------------ Lead
        add( "West Coast Whistle", "Lead",
             { { Osc1Wave, Sine }, { Osc1Oct, 3 }, { Osc2Wave, Triangle }, { Osc2Oct, 3 }, { Osc2Tune, 0.535f },
               { Osc2Level, 0.25f }, { Drive, 0.15f }, { Cutoff, 0.7f }, { Resonance, 0.0f }, { EnvAmount, 0.1f },
               { AAttack, 0.3f }, { ASustain, 1.0f }, { ARelease, 0.45f }, { Glide, 0.34f }, { GlideMode, GlideAlways },
               { Trigger, TrigLegato }, { LfoRate, 0.73f }, { ModDepth, 0.4f }, { WheelMode, WheelVibrato },
               { Velocity, 0.15f }, { Drift, 0.2f }, { Volume, 0.8f } } );
        add( "Soul Lead", "Lead",
             { { Osc1Wave, Saw }, { Osc1Oct, 2 }, { Osc2Wave, Square }, { Osc2Oct, 2 }, { Osc2Tune, 0.555f },
               { Osc2Level, 0.6f }, { Drive, 0.4f }, { Cutoff, 0.47f }, { Resonance, 0.35f }, { EnvAmount, 0.35f },
               { KeyTrack, 3 }, { FAttack, 0.25f }, { FDecay, 0.55f }, { FSustain, 0.45f }, { AAttack, 0.12f },
               { ARelease, 0.35f }, { Glide, 0.2f }, { GlideMode, GlideLegato }, { Trigger, TrigLegato },
               { LfoRate, 0.72f }, { ModDepth, 0.35f }, { Velocity, 0.5f }, { Volume, 0.72f } } );
        add( "Brass Stab", "Lead",
             { { Osc1Wave, Saw }, { Osc1Oct, 2 }, { Osc2Wave, Saw }, { Osc2Oct, 2 }, { Osc2Tune, 0.56f },
               { Osc3Wave, Saw }, { Osc3Oct, 1 }, { Osc3Tune, 0.45f }, { Osc3Level, 0.5f }, { Drive, 0.45f },
               { Cutoff, 0.40f }, { Resonance, 0.1f }, { EnvAmount, 0.45f }, { KeyTrack, 3 }, { FAttack, 0.3f },
               { FDecay, 0.45f }, { FSustain, 0.3f }, { AAttack, 0.15f }, { ADecay, 0.5f }, { ASustain, 0.6f },
               { ARelease, 0.3f }, { Velocity, 0.7f }, { Volume, 0.74f } } );
        add( "Screamer", "Lead",
             { { Osc1Wave, Saw }, { Osc1Oct, 2 }, { Osc2Wave, Square }, { Osc2Oct, 3 }, { Osc2Tune, 0.54f },
               { Osc2Level, 0.55f }, { Drive, 0.85f }, { Cutoff, 0.5f }, { Resonance, 0.6f }, { EnvAmount, 0.3f },
               { KeyTrack, 3 }, { FDecay, 0.6f }, { FSustain, 0.5f }, { ARelease, 0.3f }, { Glide, 0.15f },
               { GlideMode, GlideLegato }, { Trigger, TrigLegato }, { LfoRate, 0.74f }, { ModDepth, 0.5f },
               { Velocity, 0.3f }, { Volume, 0.68f }, { BendRange, 5 } } );
        add( "Vowel Growl (move wheel)", "Lead",
             { { Osc1Wave, Saw }, { Osc1Oct, 1 }, { Osc2Wave, Saw }, { Osc2Oct, 2 }, { Osc2Tune, 0.54f },
               { Osc2Level, 0.6f }, { Osc3Wave, Triangle }, { Osc3Oct, 1 }, { Osc3Tune, 0.5f }, { Osc3Level, 0.0f },
               { Drive, 0.55f }, { Cutoff, 0.42f }, { Resonance, 0.55f }, { EnvAmount, 0.2f }, { KeyTrack, 3 },
               { FSustain, 0.5f }, { ARelease, 0.3f }, { ModDepth, 0.8f }, { WheelMode, WheelGrowl },
               { Velocity, 0.3f }, { Volume, 0.7f } } );
        add( "Shark Fin Lead", "Lead",
             { { Osc1Wave, Shark }, { Osc1Oct, 2 }, { Osc2Wave, Shark }, { Osc2Oct, 2 }, { Osc2Tune, 0.565f },
               { Osc2Level, 0.8f }, { Drive, 0.35f }, { Cutoff, 0.52f }, { Resonance, 0.25f }, { EnvAmount, 0.25f },
               { KeyTrack, 3 }, { FDecay, 0.55f }, { FSustain, 0.6f }, { AAttack, 0.08f }, { ARelease, 0.35f },
               { Glide, 0.22f }, { GlideMode, GlideLegato }, { Trigger, TrigLegato }, { LfoRate, 0.7f },
               { ModDepth, 0.45f }, { Velocity, 0.35f }, { Volume, 0.72f } } );
        add( "Airy Flute", "Lead",
             { { Osc1Wave, Triangle }, { Osc1Oct, 3 }, { Osc2Wave, Sine }, { Osc2Oct, 2 }, { Osc2Tune, 0.5f },
               { Osc2Level, 0.3f }, { NoiseLevel, 0.22f }, { Drive, 0.1f }, { Cutoff, 0.6f }, { Resonance, 0.15f },
               { EnvAmount, 0.15f }, { KeyTrack, 3 }, { FAttack, 0.35f }, { FSustain, 0.6f }, { AAttack, 0.4f },
               { ARelease, 0.42f }, { Glide, 0.12f }, { Trigger, TrigLegato }, { LfoRate, 0.71f },
               { ModDepth, 0.4f }, { Velocity, 0.4f }, { Volume, 0.82f } } );
        add( "Hollow Square", "Lead",
             { { Osc1Wave, Square }, { Osc1Oct, 2 }, { Osc2Wave, NarrowPulse }, { Osc2Oct, 2 }, { Osc2Tune, 0.55f },
               { Osc2Level, 0.5f }, { Drive, 0.3f }, { Cutoff, 0.55f }, { Resonance, 0.2f }, { EnvAmount, 0.2f },
               { KeyTrack, 3 }, { FSustain, 0.5f }, { ARelease, 0.3f }, { Glide, 0.12f }, { Trigger, TrigLegato },
               { Velocity, 0.4f }, { Volume, 0.7f } } );

        // ------------------------------------------------------------------ FX and textures
        add( "Laser Zap", "FX",
             { { Osc1Wave, Square }, { Osc1Oct, 2 }, { Osc2Level, 0.0f }, { Drive, 0.4f }, { Cutoff, 0.6f },
               { Resonance, 0.5f }, { EnvAmount, 0.3f }, { FDecay, 0.35f }, { FSustain, 0.0f }, { ADecay, 0.5f },
               { ASustain, 0.0f }, { ARelease, 0.4f }, { Punch, 1.0f }, { Velocity, 0.3f } } );
        add( "Riser", "FX",
             { { Osc1Wave, Saw }, { Osc1Oct, 1 }, { Osc2Wave, Saw }, { Osc2Oct, 2 }, { Osc2Tune, 0.57f },
               { NoiseLevel, 0.5f }, { Drive, 0.4f }, { Cutoff, 0.25f }, { Resonance, 0.7f }, { EnvAmount, 0.75f },
               { FAttack, 0.85f }, { FSustain, 1.0f }, { AAttack, 0.6f }, { ARelease, 0.6f }, { Velocity, 0.0f },
               { Volume, 0.55f } } );
        add( "Dark Drone", "FX",
             { { Osc1Wave, Saw }, { Osc1Oct, 0 }, { Osc2Wave, Saw }, { Osc2Oct, 1 }, { Osc2Tune, 0.57f },
               { Osc3Wave, Shark }, { Osc3Oct, 1 }, { Osc3Tune, 0.43f }, { Osc3Level, 0.8f }, { Drive, 0.5f },
               { Cutoff, 0.33f }, { Resonance, 0.35f }, { EnvAmount, 0.1f }, { AAttack, 0.65f }, { ARelease, 0.7f },
               { LfoRate, 0.22f }, { ModDepth, 0.5f }, { WheelMode, WheelWobble }, { Velocity, 0.0f },
               { Drift, 0.8f }, { Volume, 0.55f } } );
        return v;
    }();
    return list;
}

} // namespace openbeat::mono
