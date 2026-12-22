// OpenBeatz Penta factory sounds: keys, brass, pads, bass, leads, bells/plucks and lofi. All original.
// Each sound starts from the default panel and changes only what it needs.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "obloops/instruments/penta/PentaParams.h"

#include <algorithm>
#include <initializer_list>
#include <utility>
#include <vector>

namespace openbeat::penta
{

struct Preset
{
    std::string name;
    std::string category;
    Values      values;
};

// Tune fader value for Osc B, in semitones (-12 .. +12).
constexpr float semis( int s ) { return 0.5f + (float)s / 24.0f; }

inline const std::vector<Preset>& factoryPresets()
{
    static const std::vector<Preset> list = [] {
        std::vector<Preset> v;
        auto add = [&]( const char* name, const char* cat, std::initializer_list<std::pair<Param, float>> changes ) {
            Preset p{ name, cat, defaultValues() };
            for( const auto& c : changes ) p.values[(size_t)c.first] = c.second;
            v.push_back( std::move( p ) );
        };

        // ------------------------------------------------------------------ Keys
        add( "Midnight Keys", "Keys",
             { { BShape, BPulse }, { BPw, 0.35f }, { BLevel, 0.6f }, { Cutoff, 0.45f }, { FEnvAmount, 0.42f }, { KeyTrack, 0.65f },
               { FDecay, 0.62f }, { FSustain, 0.2f }, { ADecay, 0.72f }, { ASustain, 0.4f }, { ARelease, 0.5f },
               { Velocity, 0.6f }, { ChorusMode, Chorus1 }, { ChorusDepth, 0.6f }, { SpaceMix, 0.2f } } );
        add( "Neo Soul Chords", "Keys",
             { { BFine, 0.58f }, { Cutoff, 0.5f }, { Resonance, 0.1f }, { FEnvAmount, 0.3f }, { FAttack, 0.1f }, { FDecay, 0.65f },
               { FSustain, 0.4f }, { AAttack, 0.05f }, { ASustain, 0.85f }, { ARelease, 0.55f },
               { ChorusMode, Chorus1 }, { ChorusDepth, 0.6f }, { Saturate, 0.3f }, { SpaceMix, 0.25f }, { Vintage, 0.5f } } );
        add( "Silk Pulse Keys", "Keys",
             { { AShape, APulse }, { APw, 0.7f }, { BShape, BPulse }, { BPw, 0.45f }, { Cutoff, 0.48f }, { KeyTrack, 0.7f },
               { FEnvAmount, 0.45f }, { FDecay, 0.55f }, { FSustain, 0.15f }, { ADecay, 0.68f }, { ASustain, 0.3f },
               { ARelease, 0.5f }, { Velocity, 0.65f }, { ChorusMode, Chorus1 }, { SpaceMix, 0.2f } } );
        add( "Glass Keys", "Keys",
             { { AShape, APulse }, { APw, 1.0f }, { BTune, semis( 7 ) }, { BLevel, 0.0f }, { PmOscB, 0.32f }, { PmEnv, 0.12f },
               { PmDest, PmFreqA }, { Cutoff, 0.68f }, { KeyTrack, 0.8f }, { FEnvAmount, 0.2f }, { FDecay, 0.6f },
               { FSustain, 0.0f }, { ADecay, 0.78f }, { ASustain, 0.0f }, { ARelease, 0.6f }, { Velocity, 0.6f },
               { ChorusMode, Chorus1 }, { ChorusDepth, 0.5f }, { SpaceMix, 0.3f } } );
        add( "Dusty Comp", "Keys",
             { { BShape, BPulse }, { BPw, 0.6f }, { Cutoff, 0.42f }, { FEnvAmount, 0.5f }, { FDecay, 0.45f }, { FSustain, 0.1f },
               { ADecay, 0.55f }, { ASustain, 0.2f }, { ARelease, 0.35f }, { Velocity, 0.6f },
               { Wow, 0.3f }, { Saturate, 0.45f }, { Tone, 0.6f }, { Hiss, 0.25f }, { SpaceMix, 0.15f } } );
        add( "Sync Keys", "Keys",
             { { AOct, 2 }, { ASync, 1 }, { BLevel, 0.25f }, { PmEnv, 0.35f }, { PmDest, PmFreqA }, { Cutoff, 0.6f },
               { FEnvAmount, 0.25f }, { FDecay, 0.5f }, { FSustain, 0.2f }, { ADecay, 0.6f }, { ASustain, 0.5f },
               { ARelease, 0.45f }, { Velocity, 0.55f }, { SpaceMix, 0.2f } } );
        add( "Tremolo Keys (move the wheel)", "Keys",
             { { BShape, BTri }, { BLevel, 0.6f }, { Cutoff, 0.47f }, { FEnvAmount, 0.35f }, { FDecay, 0.6f }, { FSustain, 0.2f },
               { ADecay, 0.75f }, { ASustain, 0.35f }, { ARelease, 0.5f }, { WheelMode, WheelTremolo }, { WheelDepth, 0.8f },
               { LfoRate, 0.6f }, { Velocity, 0.6f }, { ChorusMode, Chorus1 }, { SpaceMix, 0.2f } } );
        add( "Wah Keys (move the wheel)", "Keys",
             { { BShape, BPulse }, { BPw, 0.4f }, { Cutoff, 0.38f }, { Resonance, 0.35f }, { FEnvAmount, 0.3f }, { FDecay, 0.5f },
               { FSustain, 0.2f }, { ADecay, 0.6f }, { ASustain, 0.5f }, { WheelMode, WheelWah }, { WheelDepth, 0.8f },
               { LfoRate, 0.52f }, { Velocity, 0.55f }, { SpaceMix, 0.15f } } );

        // ------------------------------------------------------------------ Brass
        add( "Soul Brass", "Brass",
             { { BFine, 0.58f }, { Cutoff, 0.38f }, { Resonance, 0.1f }, { Drive, 0.35f }, { FEnvAmount, 0.5f },
               { FAttack, 0.25f }, { FDecay, 0.55f }, { FSustain, 0.5f }, { FRelease, 0.35f },
               { AAttack, 0.15f }, { ASustain, 0.9f }, { ARelease, 0.35f }, { Velocity, 0.5f }, { Vintage, 0.55f },
               { Spread, 0.5f }, { SpaceMix, 0.2f } } );
        add( "Funk Stab", "Brass",
             { { BFine, 0.6f }, { Cutoff, 0.35f }, { Drive, 0.4f }, { FEnvAmount, 0.65f }, { FDecay, 0.4f }, { FSustain, 0.0f },
               { ADecay, 0.45f }, { ASustain, 0.0f }, { ARelease, 0.3f }, { Velocity, 0.7f }, { SpaceMix, 0.18f } } );
        add( "Big Horn Section", "Brass",
             { { BOct, 0 }, { BFine, 0.57f }, { BLevel, 0.55f }, { Cutoff, 0.36f }, { Drive, 0.45f }, { FEnvAmount, 0.55f },
               { FAttack, 0.35f }, { FDecay, 0.6f }, { FSustain, 0.55f }, { AAttack, 0.2f }, { ASustain, 0.9f },
               { ARelease, 0.4f }, { LfoPitch, 0.25f }, { LfoDelay, 0.45f }, { LfoRate, 0.55f }, { Vintage, 0.6f },
               { Spread, 0.6f }, { SpaceMix, 0.22f } } );

        // ------------------------------------------------------------------ Pad
        add( "Analog Strings", "Pad",
             { { AShape, APulse }, { APw, 0.55f }, { LfoPw, 0.5f }, { BFine, 0.6f }, { LfoRate, 0.35f }, { Cutoff, 0.55f },
               { FEnvAmount, 0.15f }, { FAttack, 0.55f }, { FSustain, 0.7f }, { AAttack, 0.55f }, { ADecay, 0.7f },
               { ASustain, 0.9f }, { ARelease, 0.65f }, { ChorusMode, Chorus2 }, { SpaceMix, 0.35f }, { Spread, 0.7f } } );
        add( "Haze Pad", "Pad",
             { { BOct, 2 }, { BFine, 0.58f }, { BLevel, 0.5f }, { Cutoff, 0.42f }, { Resonance, 0.25f }, { LfoFilter, 0.15f },
               { LfoRate, 0.2f }, { FEnvAmount, 0.3f }, { FAttack, 0.7f }, { FDecay, 0.75f }, { FSustain, 0.5f },
               { FRelease, 0.75f }, { AAttack, 0.65f }, { ASustain, 1.0f }, { ARelease, 0.72f }, { ChorusMode, Chorus1 },
               { Wow, 0.25f }, { Tone, 0.55f }, { SpaceMix, 0.45f }, { SpaceSize, 0.7f }, { Spread, 0.6f } } );
        add( "Slow Bloom", "Pad",
             { { BShape, BSawTri }, { BFine, 0.59f }, { Cutoff, 0.3f }, { Resonance, 0.2f }, { FEnvAmount, 0.5f },
               { FAttack, 0.82f }, { FDecay, 0.8f }, { FSustain, 0.6f }, { FRelease, 0.75f }, { AAttack, 0.6f },
               { ASustain, 1.0f }, { ARelease, 0.75f }, { ChorusMode, Chorus1 }, { SpaceMix, 0.4f }, { SpaceSize, 0.65f },
               { Spread, 0.7f } } );
        add( "Night Drive Pad", "Pad",
             { { FilterType, FilterBright }, { BFine, 0.62f }, { Cutoff, 0.4f }, { Resonance, 0.45f }, { LfoFilter, 0.25f },
               { LfoRate, 0.15f }, { FEnvAmount, 0.25f }, { FAttack, 0.6f }, { FSustain, 0.6f }, { AAttack, 0.5f },
               { ASustain, 1.0f }, { ARelease, 0.7f }, { ChorusMode, Chorus2 }, { SpaceMix, 0.4f }, { SpaceSize, 0.6f },
               { Spread, 0.8f } } );

        // ------------------------------------------------------------------ Bass
        add( "Round Bass", "Bass",
             { { AOct, 0 }, { BOct, 0 }, { BShape, BTri }, { BLevel, 0.6f }, { Cutoff, 0.32f }, { Resonance, 0.2f },
               { Drive, 0.4f }, { KeyTrack, 0.3f }, { FEnvAmount, 0.4f }, { FDecay, 0.45f }, { FSustain, 0.1f },
               { ADecay, 0.6f }, { ASustain, 0.7f }, { ARelease, 0.25f }, { Velocity, 0.55f }, { Spread, 0.0f },
               { SpaceMix, 0.0f } , { Volume, 0.92f } } );
        add( "Unison Funk Bass", "Bass",
             { { VoiceMode, ModeUnison }, { Detune, 0.25f }, { AOct, 0 }, { BOct, 0 }, { Cutoff, 0.3f }, { Resonance, 0.35f },
               { FEnvAmount, 0.55f }, { FDecay, 0.38f }, { FSustain, 0.0f }, { ADecay, 0.5f }, { ASustain, 0.5f },
               { ARelease, 0.2f }, { Velocity, 0.6f }, { Spread, 0.4f }, { SpaceMix, 0.0f } , { Volume, 0.80f } } );
        add( "Lofi Sub Bass", "Bass",
             { { VoiceMode, ModeMono }, { Glide, 0.25f }, { AOct, 0 }, { AShape, APulse }, { APw, 1.0f }, { ALevel, 0.45f },
               { BOct, 0 }, { BShape, BTri }, { BLevel, 0.85f }, { Cutoff, 0.25f }, { FEnvAmount, 0.15f }, { KeyTrack, 0.4f },
               { ASustain, 0.9f }, { ARelease, 0.3f }, { Wow, 0.2f }, { Saturate, 0.5f }, { Tone, 0.5f }, { Spread, 0.0f },
               { SpaceMix, 0.0f } , { Volume, 0.90f } } );
        add( "Sync Bass", "Bass",
             { { VoiceMode, ModeMono }, { AOct, 1 }, { ASync, 1 }, { BOct, 0 }, { BLevel, 0.4f }, { PmEnv, 0.3f },
               { PmDest, PmFreqA }, { Cutoff, 0.4f }, { Resonance, 0.15f }, { Drive, 0.45f }, { FEnvAmount, 0.4f },
               { FDecay, 0.4f }, { FSustain, 0.1f }, { ADecay, 0.5f }, { ASustain, 0.6f }, { ARelease, 0.2f },
               { Spread, 0.0f }, { SpaceMix, 0.0f } , { Volume, 0.98f } } );

        // ------------------------------------------------------------------ Lead
        add( "Sync Lead (move the wheel)", "Lead",
             { { VoiceMode, ModeMono }, { Glide, 0.15f }, { ASync, 1 }, { BLevel, 0.3f }, { WheelMode, WheelSync },
               { WheelDepth, 0.7f }, { Cutoff, 0.7f }, { FEnvAmount, 0.2f }, { Drive, 0.4f }, { LfoPitch, 0.2f },
               { LfoDelay, 0.4f }, { LfoRate, 0.55f }, { ASustain, 0.9f }, { Spread, 0.0f }, { SpaceMix, 0.25f } , { Volume, 0.98f } } );
        add( "Soul Whistle Lead", "Lead",
             { { VoiceMode, ModeMono }, { Glide, 0.25f }, { ALevel, 0.0f }, { BShape, BTri }, { BLevel, 0.9f },
               { Cutoff, 0.6f }, { FEnvAmount, 0.1f }, { LfoPitch, 0.22f }, { LfoDelay, 0.45f }, { LfoRate, 0.55f },
               { AAttack, 0.1f }, { ASustain, 1.0f }, { ARelease, 0.4f }, { Spread, 0.0f }, { SpaceMix, 0.3f } , { Volume, 0.98f } } );
        add( "Fat Unison Lead", "Lead",
             { { VoiceMode, ModeUnison }, { Detune, 0.35f }, { Glide, 0.1f }, { Cutoff, 0.6f }, { Resonance, 0.2f },
               { Drive, 0.5f }, { FEnvAmount, 0.3f }, { FDecay, 0.55f }, { FSustain, 0.5f }, { ASustain, 1.0f },
               { ARelease, 0.35f }, { Spread, 0.5f }, { SpaceMix, 0.2f } } );
        add( "Funky Square Lead", "Lead",
             { { VoiceMode, ModeMono }, { Glide, 0.08f }, { AShape, APulse }, { APw, 0.75f }, { BShape, BPulse }, { BPw, 0.4f },
               { BOct, 2 }, { BLevel, 0.4f }, { Cutoff, 0.5f }, { Resonance, 0.25f }, { FEnvAmount, 0.4f }, { FDecay, 0.45f },
               { FSustain, 0.3f }, { ASustain, 0.9f }, { ARelease, 0.3f }, { LfoPitch, 0.18f }, { LfoDelay, 0.5f },
               { Spread, 0.0f }, { SpaceMix, 0.2f } , { Volume, 0.95f } } );

        // ------------------------------------------------------------------ Bell / pluck
        add( "Poly-Mod Bell", "Bell",
             { { AShape, APulse }, { APw, 1.0f }, { BOct, 2 }, { BTune, semis( 7 ) }, { BLevel, 0.0f }, { PmOscB, 0.45f },
               { PmDest, PmFreqA }, { Cutoff, 0.75f }, { KeyTrack, 0.8f }, { FEnvAmount, 0.1f }, { ADecay, 0.76f },
               { ASustain, 0.0f }, { ARelease, 0.65f }, { Velocity, 0.6f }, { ChorusMode, Chorus1 }, { ChorusDepth, 0.5f },
               { SpaceMix, 0.35f }, { SpaceSize, 0.6f } } );
        add( "Clang Bell", "Bell",
             { { BTune, semis( 6 ) }, { BOct, 2 }, { BLevel, 0.2f }, { PmEnv, 0.45f }, { PmOscB, 0.3f }, { PmDest, PmAll },
               { Cutoff, 0.6f }, { KeyTrack, 0.8f }, { FEnvAmount, 0.3f }, { FDecay, 0.5f }, { FSustain, 0.0f },
               { ADecay, 0.7f }, { ASustain, 0.0f }, { ARelease, 0.6f }, { SpaceMix, 0.35f } } );
        add( "Kalimba Pluck", "Bell",
             { { AShape, APulse }, { APw, 0.9f }, { BShape, BTri }, { BOct, 2 }, { BLevel, 0.5f }, { PmEnv, 0.2f },
               { PmDest, PmFreqA }, { Cutoff, 0.45f }, { KeyTrack, 0.8f }, { FEnvAmount, 0.5f }, { FDecay, 0.3f },
               { FSustain, 0.0f }, { ADecay, 0.5f }, { ASustain, 0.0f }, { ARelease, 0.45f }, { Velocity, 0.6f },
               { Saturate, 0.35f }, { SpaceMix, 0.3f } } );
        add( "Harp Pluck", "Bell",
             { { BFine, 0.57f }, { Cutoff, 0.35f }, { Resonance, 0.3f }, { KeyTrack, 0.7f }, { FEnvAmount, 0.6f },
               { FDecay, 0.45f }, { FSustain, 0.0f }, { ADecay, 0.7f }, { ASustain, 0.0f }, { ARelease, 0.55f },
               { Velocity, 0.65f }, { ChorusMode, Chorus1 }, { ChorusDepth, 0.5f }, { SpaceMix, 0.35f } } );

        // ------------------------------------------------------------------ Lofi
        add( "Tape Chords", "Lofi",
             { { BFine, 0.58f }, { Cutoff, 0.47f }, { FEnvAmount, 0.3f }, { FDecay, 0.6f }, { FSustain, 0.35f },
               { ADecay, 0.7f }, { ASustain, 0.6f }, { ARelease, 0.5f }, { ChorusMode, Chorus1 }, { ChorusDepth, 0.5f },
               { Wow, 0.45f }, { Saturate, 0.5f }, { Tone, 0.5f }, { Hiss, 0.35f }, { Crush, 0.05f }, { SpaceMix, 0.2f } } );
        add( "Crushed Keys", "Lofi",
             { { BShape, BPulse }, { BPw, 0.5f }, { Cutoff, 0.5f }, { FEnvAmount, 0.4f }, { FDecay, 0.55f }, { FSustain, 0.2f },
               { ADecay, 0.62f }, { ASustain, 0.3f }, { ARelease, 0.4f }, { Velocity, 0.55f }, { Crush, 0.35f },
               { Saturate, 0.4f }, { Tone, 0.6f }, { Hiss, 0.2f }, { SpaceMix, 0.15f } } );
        add( "Vinyl Pad", "Lofi",
             { { AShape, APulse }, { APw, 0.6f }, { LfoPw, 0.4f }, { LfoRate, 0.3f }, { BFine, 0.6f }, { Cutoff, 0.45f },
               { FEnvAmount, 0.15f }, { FAttack, 0.6f }, { FSustain, 0.7f }, { AAttack, 0.6f }, { ASustain, 1.0f },
               { ARelease, 0.7f }, { ChorusMode, Chorus1 }, { Wow, 0.35f }, { Saturate, 0.45f }, { Tone, 0.45f },
               { Hiss, 0.5f }, { SpaceMix, 0.35f }, { Spread, 0.6f } } );

        return v;
    }();
    return list;
}

} // namespace openbeat::penta
