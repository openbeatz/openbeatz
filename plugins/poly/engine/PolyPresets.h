// OpenBeatz Poly factory sounds: keys, pads, basses, leads and textures for lofi, neo soul and
// jazz. All original. Each sound starts from the default panel and changes only what it needs.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "PolyParams.h"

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
             { { SawOn, 0 }, { PulseOn, 1 }, { PwmSource, PwmManual }, { PulseWidth, 0.25f }, { SubLevel, 0.25f },
               { Cutoff, 0.50f }, { Resonance, 0.12f }, { EnvAmount, 0.32f }, { KeyTrack, 0.6f },
               { Attack, 0.0f }, { Decay, 0.68f }, { Sustain, 0.25f }, { Release, 0.55f },
               { Chorus, ChorusI }, { Age, 0.4f }, { Warmth, 0.4f }, { Velocity, 0.6f }, { Volume, 0.72f } } );
        add( "Lofi Poly Keys", "Keys",
             { { SawOn, 1 }, { PulseOn, 1 }, { PwmSource, PwmLfo }, { PulseWidth, 0.35f }, { LfoRate, 0.3f },
               { SubLevel, 0.2f }, { Cutoff, 0.50f }, { Resonance, 0.1f }, { EnvAmount, 0.28f },
               { Decay, 0.62f }, { Sustain, 0.35f }, { Release, 0.55f }, { Chorus, ChorusII }, { Age, 0.6f },
               { Warmth, 0.6f }, { Wow, 0.35f }, { Velocity, 0.55f }, { Volume, 0.84f } } );
        add( "Neo Soul Stab", "Keys",
             { { SawOn, 1 }, { SubLevel, 0.5f }, { Cutoff, 0.46f }, { Resonance, 0.25f }, { EnvAmount, 0.45f },
               { Decay, 0.5f }, { Sustain, 0.1f }, { Release, 0.45f }, { Chorus, ChorusI }, { Warmth, 0.45f },
               { Velocity, 0.7f }, { Volume, 1.00f } } );
        add( "Glass Ballad Keys", "Keys",
             { { SawOn, 0 }, { PulseOn, 1 }, { PwmSource, PwmManual }, { PulseWidth, 0.55f }, { SubLevel, 0.1f },
               { Cutoff, 0.56f }, { Resonance, 0.3f }, { EnvAmount, 0.3f }, { KeyTrack, 0.8f },
               { Decay, 0.72f }, { Sustain, 0.2f }, { Release, 0.65f }, { Chorus, ChorusII }, { Velocity, 0.6f }, { Volume, 0.79f } } );
        add( "Funk Pluck", "Keys",
             { { SawOn, 1 }, { SubLevel, 0.15f }, { Hpf, 2 }, { Cutoff, 0.40f }, { Resonance, 0.45f },
               { EnvAmount, 0.55f }, { Decay, 0.42f }, { Sustain, 0.0f }, { Release, 0.3f }, { Chorus, ChorusOff },
               { Velocity, 0.8f }, { Volume, 1.00f } } );
        add( "Soft Clav Pulse", "Keys",
             { { SawOn, 0 }, { PulseOn, 1 }, { PwmSource, PwmManual }, { PulseWidth, 0.7f }, { SubLevel, 0.0f },
               { Hpf, 3 }, { Cutoff, 0.55f }, { Resonance, 0.2f }, { EnvAmount, 0.45f }, { KeyTrack, 0.8f },
               { Decay, 0.45f }, { Sustain, 0.0f }, { Release, 0.25f }, { Chorus, ChorusOff }, { Velocity, 0.8f }, { Volume, 1.00f } } );
        add( "Organ Haze", "Keys",
             { { SawOn, 0 }, { PulseOn, 1 }, { PwmSource, PwmManual }, { PulseWidth, 0.0f }, { SubLevel, 0.7f },
               { Cutoff, 0.62f }, { Resonance, 0.0f }, { EnvAmount, 0.0f }, { VcaMode, VcaGate }, { Sustain, 1.0f },
               { Release, 0.3f }, { Chorus, ChorusBoth }, { Age, 0.4f }, { Warmth, 0.5f }, { Velocity, 0.2f }, { Volume, 0.54f } } );
        add( "Jazz Bell Keys", "Keys",
             { { SawOn, 0 }, { PulseOn, 1 }, { PwmSource, PwmManual }, { PulseWidth, 0.8f }, { SubLevel, 0.0f },
               { Cutoff, 0.5f }, { Resonance, 0.55f }, { EnvAmount, 0.35f }, { KeyTrack, 0.9f },
               { Decay, 0.7f }, { Sustain, 0.0f }, { Release, 0.6f }, { Chorus, ChorusI }, { Velocity, 0.6f }, { Volume, 0.96f } } );
        add( "Tremolo Keys (move wheel)", "Keys",
             { { SawOn, 0 }, { PulseOn, 1 }, { PwmSource, PwmManual }, { PulseWidth, 0.2f }, { SubLevel, 0.35f },
               { Cutoff, 0.48f }, { EnvAmount, 0.35f }, { Decay, 0.7f }, { Sustain, 0.3f }, { Release, 0.55f },
               { LfoRate, 0.5f }, { WheelMode, WheelTremolo }, { ModDepth, 0.8f }, { Chorus, ChorusI },
               { Warmth, 0.5f }, { Velocity, 0.6f } } );

        // ------------------------------------------------------------------ Pads
        add( "Warm Blanket", "Pads",
             { { SawOn, 1 }, { PulseOn, 1 }, { PwmSource, PwmLfo }, { PulseWidth, 0.5f }, { LfoRate, 0.25f },
               { SubLevel, 0.3f }, { Cutoff, 0.52f }, { Resonance, 0.1f }, { EnvAmount, 0.15f },
               { Attack, 0.62f }, { Decay, 0.8f }, { Sustain, 0.85f }, { Release, 0.74f }, { Chorus, ChorusII },
               { Age, 0.5f }, { Warmth, 0.45f }, { Velocity, 0.3f }, { Volume, 0.67f } } );
        add( "Haze Strings", "Pads",
             { { SawOn, 1 }, { SubLevel, 0.0f }, { Hpf, 2 }, { Cutoff, 0.64f }, { Resonance, 0.0f },
               { EnvAmount, 0.1f }, { Attack, 0.6f }, { Sustain, 1.0f }, { Release, 0.72f }, { LfoRate, 0.5f },
               { LfoDelay, 0.5f }, { LfoPitch, 0.15f }, { Chorus, ChorusBoth }, { Velocity, 0.3f }, { Volume, 0.63f } } );
        add( "Sunset PWM Pad", "Pads",
             { { SawOn, 0 }, { PulseOn, 1 }, { PwmSource, PwmLfo }, { PulseWidth, 0.8f }, { LfoRate, 0.28f },
               { SubLevel, 0.2f }, { Cutoff, 0.56f }, { EnvAmount, 0.1f }, { Attack, 0.55f }, { Sustain, 0.9f },
               { Release, 0.75f }, { Chorus, ChorusII }, { Wow, 0.3f }, { Velocity, 0.3f }, { Volume, 0.60f } } );
        add( "Midnight Brass", "Pads",
             { { SawOn, 1 }, { SubLevel, 0.3f }, { Cutoff, 0.42f }, { Resonance, 0.1f }, { EnvAmount, 0.5f },
               { Attack, 0.35f }, { Decay, 0.6f }, { Sustain, 0.55f }, { Release, 0.45f }, { Chorus, ChorusI },
               { Velocity, 0.6f }, { Volume, 0.83f } } );
        add( "Tape Choir", "Pads",
             { { SawOn, 1 }, { PulseOn, 1 }, { PwmSource, PwmLfo }, { PulseWidth, 0.6f }, { LfoRate, 0.35f },
               { NoiseLevel, 0.25f }, { Hpf, 2 }, { Cutoff, 0.52f }, { Resonance, 0.35f }, { EnvAmount, 0.05f },
               { Attack, 0.62f }, { Sustain, 0.9f }, { Release, 0.78f }, { Chorus, ChorusII }, { Wow, 0.55f },
               { Warmth, 0.6f }, { Age, 0.7f }, { Velocity, 0.25f } } );
        add( "Dream Sweep", "Pads",
             { { SawOn, 1 }, { PulseOn, 1 }, { PwmSource, PwmEnv }, { PulseWidth, 0.6f }, { Cutoff, 0.3f },
               { Resonance, 0.5f }, { EnvAmount, 0.5f }, { Attack, 0.7f }, { Decay, 0.85f }, { Sustain, 0.5f },
               { Release, 0.78f }, { Chorus, ChorusII }, { Velocity, 0.3f }, { Volume, 0.77f } } );
        add( "Vinyl Night Pad", "Pads",
             { { SawOn, 1 }, { NoiseLevel, 0.35f }, { Hpf, 2 }, { Cutoff, 0.48f }, { Resonance, 0.2f },
               { EnvAmount, 0.05f }, { Attack, 0.7f }, { Sustain, 1.0f }, { Release, 0.8f }, { Chorus, ChorusBoth },
               { Wow, 0.7f }, { Warmth, 0.8f }, { Age, 0.9f }, { Velocity, 0.2f }, { Volume, 0.63f } } );

        // ------------------------------------------------------------------ Bass
        add( "Round Sub Bass", "Bass",
             { { VoiceMode, ModeMono }, { Range, Range16 }, { SawOn, 0 }, { PulseOn, 1 }, { PwmSource, PwmManual },
               { PulseWidth, 0.0f }, { SubLevel, 0.9f }, { Hpf, 0 }, { Cutoff, 0.4f }, { Resonance, 0.05f },
               { EnvAmount, 0.2f }, { KeyTrack, 0.3f }, { Decay, 0.55f }, { Sustain, 0.7f }, { Release, 0.3f },
               { Glide, 0.15f }, { Chorus, ChorusOff }, { Velocity, 0.4f }, { Volume, 0.67f } } );
        add( "Funk Unison Bass", "Bass",
             { { VoiceMode, ModeUnison }, { Range, Range16 }, { SawOn, 1 }, { SubLevel, 0.4f }, { Cutoff, 0.33f },
               { Resonance, 0.3f }, { EnvAmount, 0.5f }, { KeyTrack, 0.4f }, { Decay, 0.45f }, { Sustain, 0.3f },
               { Release, 0.25f }, { Detune, 0.25f }, { Chorus, ChorusOff }, { Velocity, 0.6f }, { Volume, 1.00f } } );
        add( "Lofi Pluck Bass", "Bass",
             { { VoiceMode, ModeMono }, { Range, Range16 }, { SawOn, 1 }, { SubLevel, 0.6f }, { Hpf, 0 },
               { Cutoff, 0.3f }, { Resonance, 0.15f }, { EnvAmount, 0.45f }, { KeyTrack, 0.4f }, { Decay, 0.48f },
               { Sustain, 0.0f }, { Release, 0.4f }, { Chorus, ChorusOff }, { Warmth, 0.6f }, { Age, 0.6f },
               { Velocity, 0.6f }, { Volume, 1.00f } } );

        // ------------------------------------------------------------------ Leads
        add( "Soul Unison Lead", "Leads",
             { { VoiceMode, ModeUnison }, { SawOn, 1 }, { PulseOn, 1 }, { PwmSource, PwmManual }, { PulseWidth, 0.2f },
               { SubLevel, 0.1f }, { Detune, 0.35f }, { Cutoff, 0.55f }, { Resonance, 0.2f }, { EnvAmount, 0.2f },
               { KeyTrack, 0.8f }, { Attack, 0.2f }, { Sustain, 0.9f }, { Release, 0.5f }, { Glide, 0.2f },
               { LfoRate, 0.55f }, { LfoPitch, 0.12f }, { LfoDelay, 0.45f }, { Chorus, ChorusI }, { Velocity, 0.4f }, { Volume, 0.76f } } );
        add( "Smooth Square Lead", "Leads",
             { { VoiceMode, ModeMono }, { SawOn, 0 }, { PulseOn, 1 }, { PwmSource, PwmManual }, { PulseWidth, 0.0f },
               { SubLevel, 0.2f }, { Cutoff, 0.56f }, { Resonance, 0.15f }, { EnvAmount, 0.15f }, { KeyTrack, 0.9f },
               { Attack, 0.15f }, { Sustain, 0.95f }, { Release, 0.45f }, { Glide, 0.18f }, { LfoRate, 0.56f },
               { LfoPitch, 0.14f }, { LfoDelay, 0.5f }, { Chorus, ChorusI }, { Velocity, 0.35f }, { Volume, 0.63f } } );
        add( "Soft Flute Lead", "Leads",
             { { VoiceMode, ModeMono }, { SawOn, 0 }, { PulseOn, 1 }, { PwmSource, PwmManual }, { PulseWidth, 0.0f },
               { SubLevel, 0.0f }, { NoiseLevel, 0.2f }, { Cutoff, 0.45f }, { Resonance, 0.3f }, { EnvAmount, 0.1f },
               { KeyTrack, 1.0f }, { Attack, 0.35f }, { Sustain, 1.0f }, { Release, 0.45f }, { Glide, 0.1f },
               { LfoRate, 0.55f }, { LfoPitch, 0.1f }, { LfoDelay, 0.4f }, { Chorus, ChorusI }, { Velocity, 0.4f }, { Volume, 0.64f } } );

        // ------------------------------------------------------------------ Textures
        add( "Dusty Arp", "Textures",
             { { SawOn, 1 }, { SubLevel, 0.2f }, { Hpf, 2 }, { Cutoff, 0.46f }, { Resonance, 0.55f },
               { EnvAmount, 0.5f }, { Decay, 0.48f }, { Sustain, 0.0f }, { Release, 0.5f }, { Chorus, ChorusII },
               { Wow, 0.45f }, { Warmth, 0.65f }, { Age, 0.8f }, { Velocity, 0.6f }, { Volume, 1.00f } } );
        add( "Wah Keys (move wheel)", "Textures",
             { { SawOn, 0 }, { PulseOn, 1 }, { PwmSource, PwmManual }, { PulseWidth, 0.35f }, { SubLevel, 0.25f },
               { Cutoff, 0.44f }, { Resonance, 0.55f }, { EnvAmount, 0.2f }, { Decay, 0.65f }, { Sustain, 0.5f },
               { Release, 0.5f }, { LfoSync, 4 }, { WheelMode, WheelWah }, { ModDepth, 0.9f }, { Chorus, ChorusI },
               { Velocity, 0.5f }, { Volume, 0.76f } } );
        return v;
    }();
    return list;
}

} // namespace openbeat::poly
