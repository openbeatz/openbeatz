// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace ep = openbeat::epiano;

EPianoProcessor::EPianoProcessor()
    : AudioProcessor( BusesProperties().withOutput( "Output", juce::AudioChannelSet::stereo(), true ) ),
      params( *this, nullptr, "OpenBeatzEPiano", createLayout() )
{
    for( int i = 0; i < ep::NumParams; ++i )
        raw[(size_t)i] = params.getRawParameterValue( paramId( i ) );
}

juce::AudioProcessorValueTreeState::ParameterLayout EPianoProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    const auto& def = ep::factoryPresets()[0].values; // new instances start on "Neo Soul"

    for( int i = 0; i < ep::NumParams; ++i )
    {
        const juce::ParameterID id{ paramId( i ), 1 };
        if( i == ep::Model )
        {
            juce::StringArray models;
            for( int m = 0; m < ep::NumModels; ++m ) models.add( ep::modelName( m ) );
            layout.add( std::make_unique<juce::AudioParameterChoice>( id, ep::paramLabel( i ), models, ep::paramToModel( def[(size_t)i] ) ) );
        }
        else
            layout.add( std::make_unique<juce::AudioParameterFloat>(
                id, ep::paramLabel( i ), juce::NormalisableRange<float>( 0.f, 1.f ), def[(size_t)i],
                juce::AudioParameterFloatAttributes().withStringFromValueFunction(
                    []( float v, int ) { return juce::String( juce::roundToInt( v * 100.f ) ); } ) ) );
    }
    return layout;
}

bool EPianoProcessor::isBusesLayoutSupported( const BusesLayout& layouts ) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void EPianoProcessor::prepareToPlay( double sampleRate, int )
{
    pushParamsToEngine();
    engine.prepare( sampleRate );
    keyboardState.reset();
}

void EPianoProcessor::pushParamsToEngine()
{
    for( int i = 0; i < ep::NumParams; ++i )
    {
        const float v = raw[(size_t)i]->load( std::memory_order_relaxed );
        // The Model choice holds a list index (Tine, Reed, Grand); the engine wants its 0..1 code.
        engine.setParam( i, i == ep::Model ? ep::modelToParam( juce::roundToInt( v ) ) : v );
    }
}

// Same MIDI map as KICK: CC 70..81 = Filter..Chorus, CC 64 sustain, CC 1 mod wheel (adds tremolo),
// program change = factory preset.
void EPianoProcessor::handleMidi( const juce::MidiMessage& m )
{
    if( m.isNoteOn() )
        engine.noteOn( m.getNoteNumber(), m.getVelocity() );
    else if( m.isNoteOff() )
        engine.noteOff( m.getNoteNumber() );
    else if( m.isSustainPedalOn() )
        engine.setSustain( true );
    else if( m.isSustainPedalOff() )
        engine.setSustain( false );
    else if( m.isAllNotesOff() || m.isAllSoundOff() )
        engine.allNotesOff();
    else if( m.isController() )
    {
        const int cc = m.getControllerNumber();
        if( cc == 1 )
            engine.setModWheel( m.getControllerValue() );
        else if( cc >= 70 && cc <= 69 + ep::Chorus )
            if( auto* p = params.getParameter( paramId( cc - 69 ) ) )
                p->setValueNotifyingHost( m.getControllerValue() / 127.f );
    }
    else if( m.isProgramChange() )
        setCurrentProgram( m.getProgramChangeNumber() );
}

void EPianoProcessor::processBlock( juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi )
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();

    // Notes played on the plugin's own on-screen keys join the host's MIDI here.
    keyboardState.processNextMidiBuffer( midi, 0, numSamples, true );

    pushParamsToEngine();
    buffer.clear();

    float* L = buffer.getWritePointer( 0 );
    float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer( 1 ) : nullptr;

    // Mono hosts: render stereo into scratch space, then fold down.
    float monoR[512];

    // Split the block at each MIDI event so notes start exactly on time.
    int pos = 0;
    auto renderTo = [&]( int end )
    {
        while( pos < end )
        {
            const int n = std::min( end - pos, 512 );
            if( R )
                engine.render( L + pos, R + pos, n );
            else
            {
                std::fill( monoR, monoR + n, 0.f );
                engine.render( L + pos, monoR, n );
                for( int i = 0; i < n; ++i ) L[pos + i] = 0.5f * ( L[pos + i] + monoR[i] );
            }
            pos += n;
        }
    };

    for( const auto meta : midi )
    {
        renderTo( juce::jlimit( 0, numSamples, meta.samplePosition ) );
        handleMidi( meta.getMessage() );
    }
    renderTo( numSamples );
}

int EPianoProcessor::getNumPrograms() { return (int)ep::factoryPresets().size(); }

const juce::String EPianoProcessor::getProgramName( int index )
{
    const auto& list = ep::factoryPresets();
    return juce::isPositiveAndBelow( index, (int)list.size() ) ? juce::String( list[(size_t)index].name ) : juce::String();
}

void EPianoProcessor::setCurrentProgram( int index )
{
    const auto& list = ep::factoryPresets();
    if( !juce::isPositiveAndBelow( index, (int)list.size() ) ) return;
    currentPreset = index;
    for( int i = 0; i < ep::NumParams; ++i )
        if( auto* p = params.getParameter( paramId( i ) ) )
        {
            const float v = list[(size_t)index].values[(size_t)i];
            p->setValueNotifyingHost( p->convertTo0to1( i == ep::Model ? (float)ep::paramToModel( v ) : v ) );
        }
    presetChangedTo.store( index );
}

void EPianoProcessor::getStateInformation( juce::MemoryBlock& destData )
{
    auto state = params.copyState();
    state.setProperty( "preset", currentPreset, nullptr );
    if( auto xml = state.createXml() ) copyXmlToBinary( *xml, destData );
}

void EPianoProcessor::setStateInformation( const void* data, int sizeInBytes )
{
    if( auto xml = getXmlFromBinary( data, sizeInBytes ) )
        if( xml->hasTagName( params.state.getType() ) )
        {
            auto state    = juce::ValueTree::fromXml( *xml );
            currentPreset = state.getProperty( "preset", 0 );
            params.replaceState( state );
            presetChangedTo.store( currentPreset );
        }
}

juce::AudioProcessorEditor* EPianoProcessor::createEditor() { return new EPianoEditor( *this ); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new EPianoProcessor(); }
