// OB FX: the OB Stage effects chain (Drive > Mod > Delay > Reverb > Lofi) as an effect for any Studio
// track. Same DSP as Stage (plugins/stage/Source/StageFX.*), with a simple knob page.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "StageFX.h"

class ObFxProcessor : public juce::AudioProcessor
{
public:
    ObFxProcessor()
        : AudioProcessor( BusesProperties().withInput( "In", juce::AudioChannelSet::stereo() ).withOutput( "Out", juce::AudioChannelSet::stereo() ) )
    {
        for( int p = 0; p < stagefx::NumParams; ++p )
        {
            const juce::String key = stagefx::paramKey( p ), group = groupOf( p );
            const juce::String name = group + " " + stagefx::paramName( p );
            const float def = stagefx::defaultValue( p );
            if( stagefx::isSwitch( p ) )
                addParameter( params[(size_t)p] = new juce::AudioParameterBool( juce::ParameterID{ key, 1 }, group + " on", def > 0.5f ) );
            else if( stagefx::numChoices( p ) > 0 )
            {
                juce::StringArray names;
                for( int i = 0; i < stagefx::numChoices( p ); ++i ) names.add( stagefx::choiceName( p, i ) );
                addParameter( params[(size_t)p] = new juce::AudioParameterChoice( juce::ParameterID{ key, 1 }, name, names, stagefx::choiceIndex( p, def ) ) );
            }
            else
            {
                juce::AudioParameterFloatAttributes attrs;
                const int pi = p;
                attrs = attrs.withStringFromValueFunction( [pi]( float v, int ) { return stagefx::valueText( pi, v ); } );
                addParameter( params[(size_t)p] = new juce::AudioParameterFloat( juce::ParameterID{ key, 1 }, name, juce::NormalisableRange<float>( 0.f, 1.f ), def, attrs ) );
            }
        }
    }

    static juce::String groupOf( int p )
    {
        using namespace stagefx;
        if( p <= DriveLevel ) return "Drive";
        if( p <= ModMix ) return "Mod";
        if( p <= DelayMix ) return "Delay";
        if( p <= ReverbMix ) return "Reverb";
        return "Lofi";
    }

    // as a send effect: everything off but the reverb (or the delay), fully wet
    void makeSend( bool reverb )
    {
        using namespace stagefx;
        auto set = [this]( int p, float v ) { if( auto* prm = params[(size_t)p] ) prm->setValueNotifyingHost( v ); };
        for( int p = 0; p < NumParams; ++p )
            if( isSwitch( p ) ) set( p, 0.f );
        if( reverb ) { set( ReverbOn, 1.f ); set( ReverbType, choiceValue( ReverbType, Plate ) ); set( ReverbMix, 1.f ); }
        else { set( DelayOn, 1.f ); set( DelayType, choiceValue( DelayType, PingPong ) ); set( DelayMix, 1.f ); }
    }

    const juce::String getName() const override { return "OB FX"; }
    void prepareToPlay( double rate, int block ) override { fx.prepare( rate, block ); fx.reset(); }
    void releaseResources() override {}
    bool isBusesLayoutSupported( const BusesLayout& l ) const override
    {
        return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo() && l.getMainInputChannelSet() == juce::AudioChannelSet::stereo();
    }
    void processBlock( juce::AudioBuffer<float>& b, juce::MidiBuffer& ) override
    {
        stagefx::Settings s;
        for( int p = 0; p < stagefx::NumParams; ++p )
        {
            auto* prm = params[(size_t)p];
            if( stagefx::numChoices( p ) > 0 )
                s[(size_t)p] = stagefx::choiceValue( p, static_cast<juce::AudioParameterChoice*>( prm )->getIndex() );
            else
                s[(size_t)p] = prm->getValue();
        }
        fx.process( b, s );
    }
    double getTailLengthSeconds() const override { return 8.0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return new juce::GenericAudioProcessorEditor( *this ); }
    bool hasEditor() const override { return true; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram( int ) override {}
    const juce::String getProgramName( int ) override { return "Default"; }
    void changeProgramName( int, const juce::String& ) override {}
    void getStateInformation( juce::MemoryBlock& d ) override
    {
        juce::XmlElement x( "OBFX" );
        for( int p = 0; p < stagefx::NumParams; ++p ) x.setAttribute( stagefx::paramKey( p ), params[(size_t)p]->getValue() );
        copyXmlToBinary( x, d );
    }
    void setStateInformation( const void* data, int size ) override
    {
        if( auto x = getXmlFromBinary( data, size ) )
            for( int p = 0; p < stagefx::NumParams; ++p )
                if( x->hasAttribute( stagefx::paramKey( p ) ) )
                    params[(size_t)p]->setValueNotifyingHost( (float)x->getDoubleAttribute( stagefx::paramKey( p ) ) );
    }

private:
    stagefx::Effects fx;
    std::array<juce::RangedAudioParameter*, stagefx::NumParams> params{};
};
