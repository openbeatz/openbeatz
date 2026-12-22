// OpenBeatz Poly factory sounds: keys, pads, bass, leads, brass, plucks and lofi. All original.
// Each sound starts from the default panel and changes only what it needs.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "obloops/instruments/poly/PolyParams.h"

#include <algorithm>
#include <initializer_list>
#include <utility>
#include <vector>

namespace openbeat::poly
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

        // ------------------------------------------------------------------ Keys
        add( "Velvet Keys", "Keys",
             { { SawLevel, 0.35f }, { PulseLevel, 0.6f }, { PwmMode, PwmManual }, { Pwm, 0.25f }, { SubLevel, 0.25f },
               { Cutoff, 0.45f }, { Resonance, 0.1f }, { EnvAmount, 0.42f }, { KeyTrack, 0.7f },
               { Attack, 0.02f }, { Decay, 0.72f }, { Sustain, 0.3f }, { Release, 0.5f },
               { Velocity, 0.6f }, { ChorusMode, Chorus1 }, { Saturate, 0.3f }, { SpaceMix, 0.2f } } );
        add( "Sunday Chords", "Keys",
             { { SawLevel, 0.7f }, { SubLevel, 0.4f }, { Cutoff, 0.5f }, { EnvAmount, 0.25f }, { KeyTrack, 0.6f },
               { Attack, 0.1f }, { Decay, 0.6f }, { Sustain, 0.7f }, { Release, 0.55f },
               { ChorusMode, Chorus2 }, { SpaceMix, 0.25f }, { Analog, 0.4f } } );
        add( "Lofi Study Keys", "Keys",
             { { SawLevel, 0.3f }, { PulseLevel, 0.6f }, { PwmMode, PwmLfo }, { Pwm, 0.3f }, { LfoRate, 0.35f },
               { Cutoff, 0.48f }, { EnvAmount, 0.35f }, { KeyTrack, 0.6f }, { Decay, 0.65f }, { Sustain, 0.35f },
               { Release, 0.5f }, { Velocity, 0.55f }, { ChorusMode, Chorus1 },
               { Wow, 0.35f }, { Saturate, 0.45f }, { Tone, 0.55f }, { Hiss, 0.35f }, { Crush, 0.1f }, { SpaceMix, 0.2f } } );
        add( "Mellow Square Keys", "Keys",
             { { SawLevel, 0.0f }, { PulseLevel, 0.7f }, { PwmMode, PwmManual }, { Pwm, 0.0f }, { SubLevel, 0.3f },
               { Cutoff, 0.42f }, { EnvAmount, 0.4f }, { KeyTrack, 0.7f }, { Decay, 0.6f }, { Sustain, 0.2f },
               { Release, 0.45f }, { Velocity, 0.55f }, { ChorusMode, Chorus1 }, { SpaceMix, 0.18f } } );
        add( "Dusty Tines", "Keys",
             { { SawLevel, 0.0f }, { PulseLevel, 0.6f }, { PwmMode, PwmManual }, { Pwm, 0.65f }, { SubLevel, 0.2f },
               { Cutoff, 0.5f }, { EnvAmount, 0.5f }, { KeyTrack, 0.8f }, { Attack, 0.0f }, { Decay, 0.62f },
               { Sustain, 0.1f }, { Release, 0.48f }, { Velocity, 0.7f }, { ChorusMode, Chorus1 },
               { Wow, 0.25f }, { Saturate, 0.4f }, { Tone, 0.6f }, { Hiss, 0.2f }, { SpaceMix, 0.2f } } );
        add( "Jazz Organ", "Keys",
             { { SawLevel, 0.0f }, { PulseLevel, 0.6f }, { PwmMode, PwmManual }, { Pwm, 0.0f }, { SubLevel, 0.6f },
               { Cutoff, 0.7f }, { Resonance, 0.0f }, { EnvAmount, 0.0f }, { KeyTrack, 1.0f }, { VcaMode, VcaGate },
               { Attack, 0.0f }, { Sustain, 1.0f }, { Release, 0.2f }, { Velocity, 0.0f }, { ChorusMode, Chorus12 },
               { Saturate, 0.45f }, { SpaceMix, 0.2f }, { WheelMode, WheelVibrato } } );
        add( "Smoky Clav", "Keys",
             { { SawLevel, 0.0f }, { PulseLevel, 0.8f }, { PwmMode, PwmManual }, { Pwm, 0.8f }, { SubLevel, 0.0f },
               { Hpf, 2 }, { Cutoff, 0.45f }, { Resonance, 0.35f }, { EnvAmount, 0.55f }, { KeyTrack, 0.8f },
               { Attack, 0.0f }, { Decay, 0.45f }, { Sustain, 0.0f }, { Release, 0.3f }, { Velocity, 0.7f },
               { ChorusMode, ChorusOff }, { Saturate, 0.35f }, { SpaceMix, 0.12f }, { WheelMode, WheelWah } } );

        // ------------------------------------------------------------------ Pads
        add( "Warm Blanket", "Pad",
             { { SawLevel, 0.7f }, { PulseLevel, 0.4f }, { PwmMode, PwmLfo }, { Pwm, 0.5f }, { LfoRate, 0.3f },
               { SubLevel, 0.3f }, { Cutoff, 0.5f }, { EnvAmount, 0.15f }, { Attack, 0.75f }, { Decay, 0.7f },
               { Sustain, 0.85f }, { Release, 0.75f }, { Velocity, 0.2f }, { ChorusMode, Chorus2 },
               { SpaceMix, 0.35f }, { SpaceSize, 0.6f }, { Analog, 0.5f } } );
        add( "Late Night Strings", "Pad",
             { { SawLevel, 0.9f }, { SubLevel, 0.0f }, { Hpf, 2 }, { Cutoff, 0.62f }, { Resonance, 0.05f },
               { EnvAmount, 0.1f }, { Attack, 0.7f }, { Decay, 0.7f }, { Sustain, 0.9f }, { Release, 0.72f },
               { DcoLfo, 0.2f }, { LfoDelay, 0.6f }, { LfoRate, 0.55f }, { Velocity, 0.25f },
               { ChorusMode, Chorus12 }, { SpaceMix, 0.3f }, { SpaceSize, 0.6f } } );
        add( "Cassette Pad", "Pad",
             { { SawLevel, 0.6f }, { PulseLevel, 0.5f }, { Pwm, 0.5f }, { Cutoff, 0.48f }, { Attack, 0.72f },
               { Sustain, 0.9f }, { Release, 0.75f }, { Velocity, 0.2f }, { ChorusMode, Chorus2 },
               { Wow, 0.55f }, { Saturate, 0.5f }, { Tone, 0.45f }, { Hiss, 0.4f }, { SpaceMix, 0.3f } } );
        add( "Hazy Choir", "Pad",
             { { SawLevel, 0.4f }, { PulseLevel, 0.4f }, { Pwm, 0.6f }, { NoiseLevel, 0.35f }, { SubLevel, 0.15f },
               { Cutoff, 0.52f }, { Resonance, 0.3f }, { EnvAmount, 0.1f }, { Attack, 0.78f }, { Sustain, 0.9f },
               { Release, 0.78f }, { Velocity, 0.15f }, { ChorusMode, Chorus12 }, { Tone, 0.6f },
               { SpaceMix, 0.45f }, { SpaceSize, 0.7f } } );
        add( "Sunset Swell", "Pad",
             { { SawLevel, 0.8f }, { SubLevel, 0.25f }, { Cutoff, 0.35f }, { Resonance, 0.18f }, { EnvAmount, 0.45f },
               { Attack, 0.82f }, { Decay, 0.85f }, { Sustain, 0.8f }, { Release, 0.7f }, { Velocity, 0.2f },
               { ChorusMode, Chorus2 }, { SpaceMix, 0.35f }, { SpaceSize, 0.6f } } );

        // ------------------------------------------------------------------ Bass
        add( "Round Poly Bass", "Bass",
             { { VoiceMode, ModeMono }, { Range, 0 }, { SawLevel, 0.3f }, { SubLevel, 0.8f }, { Cutoff, 0.38f },
               { Resonance, 0.15f }, { EnvAmount, 0.35f }, { KeyTrack, 0.3f }, { Attack, 0.0f }, { Decay, 0.5f },
               { Sustain, 0.5f }, { Release, 0.3f }, { ChorusMode, ChorusOff }, { Saturate, 0.45f },
               { Glide, 0.15f }, { SpaceMix, 0.0f }, { Velocity, 0.5f } , { Volume, 0.88f } } );
        add( "Neo Soul Bass", "Bass",
             { { VoiceMode, ModeMono }, { Range, 0 }, { SawLevel, 0.0f }, { PulseLevel, 0.5f }, { PwmMode, PwmManual },
               { Pwm, 0.3f }, { SubLevel, 0.6f }, { Cutoff, 0.33f }, { Resonance, 0.25f }, { EnvAmount, 0.4f },
               { KeyTrack, 0.3f }, { Attack, 0.0f }, { Decay, 0.52f }, { Sustain, 0.25f }, { Release, 0.3f },
               { ChorusMode, ChorusOff }, { Saturate, 0.5f }, { Glide, 0.12f }, { SpaceMix, 0.0f } , { Volume, 0.88f } } );
        add( "Plucky Sub", "Bass",
             { { VoiceMode, ModeMono }, { Range, 0 }, { SawLevel, 0.6f }, { SubLevel, 0.5f }, { Cutoff, 0.3f },
               { Resonance, 0.45f }, { EnvAmount, 0.6f }, { KeyTrack, 0.4f }, { Attack, 0.0f }, { Decay, 0.42f },
               { Sustain, 0.0f }, { Release, 0.3f }, { Velocity, 0.6f }, { ChorusMode, ChorusOff },
               { Saturate, 0.4f }, { SpaceMix, 0.0f } , { Volume, 0.88f } } );

        // ------------------------------------------------------------------ Lead
        add( "Soul Sine Lead", "Lead",
             { { VoiceMode, ModeMono }, { SawLevel, 0.7f }, { SubLevel, 0.0f }, { Cutoff, 0.45f }, { KeyTrack, 1.0f },
               { Resonance, 0.1f }, { EnvAmount, 0.1f }, { Attack, 0.12f }, { Sustain, 0.9f }, { Release, 0.45f },
               { Glide, 0.2f }, { DcoLfo, 0.25f }, { LfoDelay, 0.5f }, { LfoRate, 0.55f }, { ChorusMode, Chorus1 },
               { SpaceMix, 0.3f }, { Volume, 0.9f } } );
        add( "Fat Unison Lead", "Lead",
             { { VoiceMode, ModeUnison }, { Detune, 0.35f }, { SawLevel, 0.8f }, { SubLevel, 0.3f }, { Cutoff, 0.58f },
               { Resonance, 0.2f }, { EnvAmount, 0.35f }, { Decay, 0.6f }, { Sustain, 0.7f }, { Release, 0.4f },
               { Glide, 0.1f }, { ChorusMode, ChorusOff }, { SpaceMix, 0.2f }, { Volume, 0.62f } } );

        // ------------------------------------------------------------------ Brass
        add( "Soul Brass", "Brass",
             { { SawLevel, 0.9f }, { SubLevel, 0.2f }, { Cutoff, 0.4f }, { Resonance, 0.1f }, { EnvAmount, 0.55f },
               { Attack, 0.35f }, { Decay, 0.6f }, { Sustain, 0.65f }, { Release, 0.45f }, { Velocity, 0.6f },
               { ChorusMode, Chorus1 }, { Analog, 0.45f }, { DcoLfo, 0.12f }, { LfoDelay, 0.6f }, { SpaceMix, 0.2f } } );
        add( "Soul Stab", "Brass",
             { { SawLevel, 0.8f }, { PulseLevel, 0.3f }, { Cutoff, 0.42f }, { EnvAmount, 0.6f }, { Attack, 0.1f },
               { Decay, 0.5f }, { Sustain, 0.3f }, { Release, 0.4f }, { Velocity, 0.6f }, { ChorusMode, Chorus2 },
               { SpaceMix, 0.2f } } );
        add( "Deep Chord", "Brass",
             { { SawLevel, 0.9f }, { SubLevel, 0.2f }, { Hpf, 2 }, { Cutoff, 0.45f }, { Resonance, 0.2f },
               { EnvAmount, 0.4f }, { Attack, 0.0f }, { Decay, 0.45f }, { Sustain, 0.2f }, { Release, 0.45f },
               { ChorusMode, Chorus2 }, { SpaceMix, 0.3f }, { SpaceSize, 0.55f } } );

        // ------------------------------------------------------------------ Pluck and bell
        add( "Glass Pluck", "Pluck",
             { { Range, 2 }, { SawLevel, 0.3f }, { PulseLevel, 0.6f }, { PwmMode, PwmManual }, { Pwm, 0.5f },
               { SubLevel, 0.0f }, { Cutoff, 0.45f }, { Resonance, 0.35f }, { EnvAmount, 0.6f }, { KeyTrack, 0.8f },
               { Attack, 0.0f }, { Decay, 0.5f }, { Sustain, 0.0f }, { Release, 0.55f }, { Velocity, 0.6f },
               { ChorusMode, Chorus2 }, { SpaceMix, 0.35f }, { SpaceSize, 0.6f } } );
        add( "Kalimba Dream", "Pluck",
             { { Range, 2 }, { SawLevel, 0.0f }, { PulseLevel, 0.7f }, { PwmMode, PwmManual }, { Pwm, 0.7f },
               { SubLevel, 0.0f }, { Hpf, 2 }, { Cutoff, 0.4f }, { Resonance, 0.55f }, { EnvAmount, 0.55f },
               { KeyTrack, 0.9f }, { Attack, 0.0f }, { Decay, 0.45f }, { Sustain, 0.0f }, { Release, 0.5f },
               { Velocity, 0.6f }, { ChorusMode, Chorus1 }, { Wow, 0.2f }, { SpaceMix, 0.4f } } );
        add( "Lofi Bell", "Pluck",
             { { Range, 2 }, { SawLevel, 0.4f }, { PulseLevel, 0.5f }, { SubLevel, 0.0f }, { Cutoff, 0.45f },
               { Resonance, 0.6f }, { EnvAmount, 0.5f }, { KeyTrack, 0.9f }, { Attack, 0.0f }, { Decay, 0.6f },
               { Sustain, 0.0f }, { Release, 0.62f }, { ChorusMode, Chorus12 }, { Crush, 0.25f }, { Tone, 0.55f },
               { Wow, 0.3f }, { Hiss, 0.3f }, { SpaceMix, 0.35f } } );

        // ------------------------------------------------------------------ Lofi
        add( "Worn Tape Keys", "Lofi",
             { { SawLevel, 0.35f }, { PulseLevel, 0.6f }, { PwmMode, PwmManual }, { Pwm, 0.25f }, { SubLevel, 0.25f },
               { Cutoff, 0.45f }, { EnvAmount, 0.42f }, { KeyTrack, 0.7f }, { Attack, 0.02f }, { Decay, 0.72f },
               { Sustain, 0.3f }, { Release, 0.5f }, { Velocity, 0.6f }, { ChorusMode, Chorus1 },
               { Wow, 0.6f }, { Saturate, 0.55f }, { Tone, 0.4f }, { Hiss, 0.5f }, { Crush, 0.15f }, { SpaceMix, 0.2f } } );
        add( "Bitcrushed Chords", "Lofi",
             { { SawLevel, 0.7f }, { SubLevel, 0.3f }, { Cutoff, 0.55f }, { EnvAmount, 0.3f }, { Decay, 0.6f },
               { Sustain, 0.5f }, { ChorusMode, Chorus1 }, { Crush, 0.55f }, { Tone, 0.6f }, { SpaceMix, 0.2f } } );
        add( "Vinyl Dreams", "Lofi",
             { { SawLevel, 0.6f }, { PulseLevel, 0.4f }, { Pwm, 0.45f }, { Cutoff, 0.46f }, { EnvAmount, 0.15f },
               { Attack, 0.65f }, { Sustain, 0.85f }, { Release, 0.7f }, { Velocity, 0.2f }, { ChorusMode, Chorus2 },
               { Wow, 0.45f }, { Saturate, 0.45f }, { Tone, 0.45f }, { Hiss, 0.6f }, { SpaceMix, 0.35f } } );
        // ------------------------------------------------------------------ More (sorted into their groups below)
        add( "Funk Pluck", "Pluck",
             { { SawLevel, 0.8f }, { SubLevel, 0.15f }, { Hpf, 2 }, { Cutoff, 0.38f }, { Resonance, 0.45f },
               { EnvAmount, 0.55f }, { Attack, 0.0f }, { Decay, 0.42f }, { Sustain, 0.0f }, { Release, 0.3f },
               { ChorusMode, ChorusOff }, { Velocity, 0.8f }, { SpaceMix, 0.1f } } );
        add( "Dream Sweep", "Pad",
             { { SawLevel, 0.7f }, { PulseLevel, 0.5f }, { PwmMode, PwmEnv }, { Pwm, 0.6f }, { Cutoff, 0.28f },
               { Resonance, 0.5f }, { EnvAmount, 0.5f }, { Attack, 0.7f }, { Decay, 0.85f }, { Sustain, 0.5f },
               { Release, 0.78f }, { ChorusMode, Chorus2 }, { Velocity, 0.3f }, { SpaceMix, 0.3f } } );
        add( "Tremolo Keys (move wheel)", "Keys",
             { { SawLevel, 0.0f }, { PulseLevel, 0.7f }, { PwmMode, PwmManual }, { Pwm, 0.2f }, { SubLevel, 0.35f },
               { Cutoff, 0.46f }, { EnvAmount, 0.35f }, { Attack, 0.0f }, { Decay, 0.7f }, { Sustain, 0.3f },
               { Release, 0.55f }, { LfoRate, 0.5f }, { LfoDelay, 0.0f }, { WheelMode, WheelTremolo },
               { WheelDepth, 0.8f }, { ChorusMode, Chorus1 }, { Saturate, 0.5f }, { Velocity, 0.6f } } );
        add( "Wah Keys (move wheel)", "Keys",
             { { SawLevel, 0.0f }, { PulseLevel, 0.7f }, { PwmMode, PwmManual }, { Pwm, 0.35f }, { SubLevel, 0.25f },
               { Cutoff, 0.42f }, { Resonance, 0.55f }, { EnvAmount, 0.2f }, { Decay, 0.65f }, { Sustain, 0.5f },
               { Release, 0.5f }, { LfoSync, 4 }, { LfoDelay, 0.0f }, { WheelMode, WheelWah }, { WheelDepth, 0.9f },
               { ChorusMode, Chorus1 }, { Velocity, 0.5f } } );
        add( "Funk Unison Bass", "Bass",
             { { VoiceMode, ModeUnison }, { SawLevel, 0.8f }, { SubLevel, 0.4f }, { Cutoff, 0.31f },
               { Resonance, 0.3f }, { EnvAmount, 0.5f }, { KeyTrack, 0.4f }, { Attack, 0.0f }, { Decay, 0.45f },
               { Sustain, 0.3f }, { Release, 0.25f }, { Detune, 0.25f }, { ChorusMode, ChorusOff },
               { Velocity, 0.6f }, { SpaceMix, 0.0f } } );
        add( "Soft Flute Lead", "Lead",
             { { VoiceMode, ModeMono }, { SawLevel, 0.0f }, { PulseLevel, 0.7f }, { PwmMode, PwmManual }, { Pwm, 0.0f },
               { SubLevel, 0.0f }, { NoiseLevel, 0.2f }, { Cutoff, 0.43f }, { Resonance, 0.3f }, { EnvAmount, 0.1f },
               { KeyTrack, 1.0f }, { Attack, 0.35f }, { Sustain, 1.0f }, { Release, 0.45f }, { Glide, 0.1f },
               { LfoRate, 0.55f }, { DcoLfo, 0.15f }, { LfoDelay, 0.4f }, { ChorusMode, Chorus1 }, { Velocity, 0.4f } } );
        // keep each category together on the sound list (the later sounds join their group)
        std::vector<std::string> order;
        for( const auto& p : v )
            if( std::find( order.begin(), order.end(), p.category ) == order.end() ) order.push_back( p.category );
        std::stable_sort( v.begin(), v.end(), [&]( const Preset& a, const Preset& b ) {
            return std::find( order.begin(), order.end(), a.category ) < std::find( order.begin(), order.end(), b.category );
        } );
        return v;
    }();
    return list;
}

} // namespace openbeat::poly
