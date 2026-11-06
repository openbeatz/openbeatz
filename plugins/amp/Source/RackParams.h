// The settings of OB Amp and OB Preamp as plugin parameters, plus the shared effects after them
// (Mod, Delay, Reverb from the OB Stage effects, one knob each).
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "StageFX.h"
#include <array>
#include <atomic>

namespace obzrack
{
    // A parameter: id, name, kind ('k' knob 0..1, 's' switch, 'c' choice), default, choices
    struct Param
    {
        const char*       id;
        const char*       name;
        char              kind;
        float             def;
        juce::StringArray choices{};
    };

    inline void addAll( juce::AudioProcessorValueTreeState::ParameterLayout& l, const std::vector<Param>& ps )
    {
        for( const auto& p : ps )
        {
            const juce::ParameterID id{ p.id, 1 };
            if( p.kind == 's' ) l.add( std::make_unique<juce::AudioParameterBool>( id, p.name, p.def > 0.5f ) );
            else if( p.kind == 'c' ) l.add( std::make_unique<juce::AudioParameterChoice>( id, p.name, p.choices, (int)p.def ) );
            else
                l.add( std::make_unique<juce::AudioParameterFloat>(
                    id, p.name, juce::NormalisableRange<float>( 0.f, 1.f ), p.def,
                    juce::AudioParameterFloatAttributes().withStringFromValueFunction( []( float v, int ) { return juce::String( v * 10.f, 1 ); } ) ) );
        }
    }

    inline juce::StringArray stageChoices( int p )
    {
        juce::StringArray a;
        for( int i = 0; i < stagefx::numChoices( p ); ++i ) a.add( stagefx::choiceName( p, i ) );
        return a;
    }

    // Mod / Delay / Reverb: on, type, one amount knob
    inline std::vector<Param> fxParams( int modDef, int delayDef, int reverbDef )
    {
        return {
            { "modOn", "Mod on", 's', 0 },       { "modType", "Mod type", 'c', (float)modDef, stageChoices( stagefx::ModType ) },
            { "mod", "Mod", 'k', 0.4f },         { "delayOn", "Delay on", 's', 0 },
            { "delayType", "Delay type", 'c', (float)delayDef, stageChoices( stagefx::DelayType ) },
            { "delay", "Delay", 'k', 0.3f },     { "reverbOn", "Reverb on", 's', 0 },
            { "reverbType", "Reverb type", 'c', (float)reverbDef, stageChoices( stagefx::ReverbType ) },
            { "reverb", "Reverb", 'k', 0.3f },
        };
    }

    // Reads parameters on the audio thread.
    struct Reader
    {
        juce::AudioProcessorValueTreeState& s;
        float get( const char* id ) const { return s.getRawParameterValue( id )->load(); }
        bool  on( const char* id ) const { return get( id ) > 0.5f; }
        int   choice( const char* id ) const { return (int)std::lround( get( id ) ); }
    };

    // The effects after the amp or preamp: one knob each becomes the Stage effect's settings.
    class FxRack
    {
    public:
        void prepare( double sr, int block ) { fx.prepare( sr, block ); fx.reset(); }
        void reset() { fx.reset(); }
        void process( juce::AudioBuffer<float>& b, const Reader& r )
        {
            using namespace stagefx;
            auto s = defaults();
            s[DriveOn] = 0;
            const float m = r.get( "mod" ), d = r.get( "delay" ), v = r.get( "reverb" );
            s[ModOn]         = r.on( "modOn" ) ? 1.f : 0.f;
            s[ModType]       = choiceValue( ModType, r.choice( "modType" ) );
            s[ModDepth]      = 0.25f + 0.7f * m;
            s[ModMix]        = 0.3f + 0.5f * m;
            s[DelayOn]       = r.on( "delayOn" ) ? 1.f : 0.f;
            s[DelayType]     = choiceValue( DelayType, r.choice( "delayType" ) );
            s[DelayMix]      = 0.08f + 0.4f * d;
            s[DelayFeedback] = 0.12f + 0.5f * d;
            s[ReverbOn]      = r.on( "reverbOn" ) ? 1.f : 0.f;
            s[ReverbType]    = choiceValue( ReverbType, r.choice( "reverbType" ) );
            s[ReverbMix]     = 0.06f + 0.45f * v;
            s[ReverbDecay]   = 0.25f + 0.55f * v;
            s[LofiOn]        = 0;
            fx.process( b, s );
        }

    private:
        stagefx::Effects fx;
    };

    // A starting sound: a name and the settings it changes (everything else goes back to default).
    struct Preset
    {
        const char*                                name;
        std::vector<std::pair<const char*, float>> values; // plain values: knobs 0..1, switches 0/1, choices by index
    };

    inline void applyPreset( juce::AudioProcessorValueTreeState& s, const Preset& p )
    {
        // everything back to its default first, except the input level: that belongs to your guitar
        // and interface, not to the sound
        for( auto* prm : s.processor.getParameters() )
            if( auto* r = dynamic_cast<juce::RangedAudioParameter*>( prm ); r != nullptr && r->getParameterID() != "trim" )
                r->setValueNotifyingHost( r->getDefaultValue() );
        for( const auto& [id, v] : p.values )
            if( auto* r = s.getParameter( id ) ) r->setValueNotifyingHost( r->convertTo0to1( v ) );
    }

    // The last few thousand input samples, for the tuner (written on the audio thread, read by the screen).
    struct Scope
    {
        static constexpr int  N = 4096;
        std::array<float, N>  buf{};
        std::atomic<int>      write{ 0 };
        void push( const float* x, int n, int step )
        {
            int w = write.load( std::memory_order_relaxed );
            for( int i = 0; i < n; i += step ) buf[(size_t)( w++ & ( N - 1 ) )] = x[i];
            write.store( w, std::memory_order_release );
        }
        void copyLast( float* out, int n ) const
        {
            const int w = write.load( std::memory_order_acquire );
            for( int i = 0; i < n; ++i ) out[i] = buf[(size_t)( ( w - n + i ) & ( N - 1 ) )];
        }
    };
}
