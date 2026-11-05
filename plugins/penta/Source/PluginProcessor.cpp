// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace penta = openbeat::penta;

PentaProcessor::PentaProcessor()
    : AudioProcessor( BusesProperties().withOutput( "Output", juce::AudioChannelSet::stereo(), true ) ),
      params( *this, nullptr, "OpenBeatzPenta", createLayout() )
{
    for( int i = 0; i < NumParams; ++i ) raw[(size_t)i] = params.getRawParameterValue( paramId( i ) );
    resetCCs();
}

// Default map: CC 70..81 = the 12 knobs you reach for most (same CC block as the other OpenBeatz synths).
int PentaProcessor::defaultCC( int i )
{
    static const int order[] = { penta::Cutoff, penta::Resonance, penta::FEnvAmount, penta::Drive, penta::AAttack, penta::ADecay,
                                 penta::ASustain, penta::ARelease, penta::PmEnv, penta::Vintage, penta::SpaceMix, penta::Volume };
    for( int k = 0; k < 12; ++k )
        if( order[k] == i ) return 70 + k;
    return -1;
}

void PentaProcessor::assignCC( int i, int cc )
{
    // One control drives one setting: take this CC away from any other setting first.
    for( auto& c : ccForParam )
        if( c.load() == cc ) c.store( -1 );
    ccForParam[(size_t)i].store( cc );
    ++mapVersion;
}

void PentaProcessor::clearCC( int i )
{
    if( juce::isPositiveAndBelow( i, NumParams ) ) ccForParam[(size_t)i].store( -1 );
    ++mapVersion;
}

void PentaProcessor::resetCCs()
{
    for( int i = 0; i < NumParams; ++i ) ccForParam[(size_t)i].store( defaultCC( i ) );
    ++mapVersion;
}

juce::AudioProcessorValueTreeState::ParameterLayout PentaProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    const auto& first = penta::factoryPresets()[0].values;
    for( int i = 0; i < NumParams; ++i )
    {
        const auto& info = penta::paramInfo( i );
        if( info.choices )
        {
            juce::StringArray names;
            for( int c = 0; c < info.numChoices(); ++c ) names.add( info.choice( c ) );
            layout.add( std::make_unique<juce::AudioParameterChoice>( juce::ParameterID{ info.key, 1 }, info.label, names,
                                                                      (int)first[(size_t)i] ) );
        }
        else
            layout.add( std::make_unique<juce::AudioParameterFloat>(
                juce::ParameterID{ info.key, 1 }, info.label, juce::NormalisableRange<float>( 0.f, 1.f ), first[(size_t)i],
                juce::AudioParameterFloatAttributes().withStringFromValueFunction(
                    [i]( float v, int ) { return juce::String( penta::valueText( i, v ) ); } ) ) );
    }
    return layout;
}

bool PentaProcessor::isBusesLayoutSupported( const BusesLayout& layouts ) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void PentaProcessor::prepareToPlay( double sampleRate, int )
{
    engine.prepare( sampleRate );
    pushParamsToEngine();
    keyboardState.reset();
}

void PentaProcessor::pushParamsToEngine()
{
    for( int i = 0; i < NumParams; ++i ) engine.setParam( i, raw[(size_t)i]->load( std::memory_order_relaxed ) );
}

// MIDI: notes, sustain (CC64), mod wheel (CC1), aftertouch (adds to the wheel), pitch bend
// (range on screen), program change = sound. MIDI learn can move any setting to any CC.
void PentaProcessor::handleMidi( const juce::MidiMessage& m )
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
    else if( m.isPitchWheel() )
    {
        engine.setPitchBend( m.getPitchWheelValue() );
        shownBend.store( m.getPitchWheelValue() );
    }
    else if( m.isChannelPressure() )
        engine.setAftertouch( m.getChannelPressureValue() );
    else if( m.isAftertouch() ) // poly pressure from some keyboards: use it the same way
        engine.setAftertouch( m.getAfterTouchValue() );
    else if( m.isController() )
    {
        const int cc = m.getControllerNumber(), value = m.getControllerValue();

        // Learning: the first control moved (except sustain and channel-mode messages) gets the setting.
        const int target = learnTarget.load();
        if( target >= 0 && cc != 64 && cc < 120 )
        {
            assignCC( target, cc );
            learnTarget.store( -1 );
            return;
        }

        bool mapped = false;
        for( int i = 0; i < NumParams; ++i )
            if( ccForParam[(size_t)i].load( std::memory_order_relaxed ) == cc )
                if( auto* p = params.getParameter( paramId( i ) ) )
                {
                    p->setValueNotifyingHost( value / 127.f );
                    mapped = true;
                }
        if( !mapped && cc == 1 )
        {
            engine.setModWheel( value );
            shownWheel.store( value );
        }
    }
    else if( m.isProgramChange() )
        setCurrentProgram( m.getProgramChangeNumber() );
}

void PentaProcessor::processBlock( juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi )
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();

    keyboardState.processNextMidiBuffer( midi, 0, numSamples, true );

    if( auto* ph = getPlayHead() )
        if( auto pos = ph->getPosition() )
            engine.setTempo( pos->getBpm().orFallback( 120.0 ), pos->getPpqPosition().orFallback( 0.0 ), pos->getIsPlaying() );

    // on-screen wheels
    const int sb = screenBend.exchange( -1 );
    if( sb >= 0 ) { engine.setPitchBend( sb ); shownBend.store( sb ); }
    const int sw = screenWheel.exchange( -1 );
    if( sw >= 0 ) { engine.setModWheel( sw ); shownWheel.store( sw ); }

    pushParamsToEngine();
    buffer.clear();

    float* L = buffer.getWritePointer( 0 );
    float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer( 1 ) : nullptr;

    int pos = 0;
    auto renderTo = [&]( int end ) {
        if( end > pos ) engine.render( L + pos, R ? R + pos : nullptr, end - pos );
        pos = std::max( pos, end );
    };

    for( const auto meta : midi )
    {
        renderTo( juce::jlimit( 0, numSamples, meta.samplePosition ) );
        handleMidi( meta.getMessage() );
        pushParamsToEngine(); // a learned CC or program change takes effect straight away
    }
    renderTo( numSamples );
}

const juce::String PentaProcessor::getProgramName( int index )
{
    const auto& list = penta::factoryPresets();
    return juce::isPositiveAndBelow( index, (int)list.size() ) ? juce::String( list[(size_t)index].name ) : juce::String();
}

void PentaProcessor::setCurrentProgram( int index )
{
    const auto& list = penta::factoryPresets();
    if( !juce::isPositiveAndBelow( index, (int)list.size() ) ) return;
    const auto& v = list[(size_t)index].values;
    for( int i = 0; i < NumParams; ++i )
    {
        if( i == penta::BendRange || i == penta::Voices ) continue; // your bend range and voice count stay as you set them
        if( auto* p = params.getParameter( paramId( i ) ) ) p->setValueNotifyingHost( p->convertTo0to1( v[(size_t)i] ) );
    }
    currentProgram.store( index );
    ++programChanged;
}

// Saved with the host session: every knob, which sound, and the MIDI map.
void PentaProcessor::getStateInformation( juce::MemoryBlock& destData )
{
    auto state = params.copyState();
    state.setProperty( "program", currentProgram.load(), nullptr );
    for( int i = 0; i < NumParams; ++i ) state.setProperty( "cc_" + paramId( i ), ccForParam[(size_t)i].load(), nullptr );
    if( auto xml = state.createXml() ) copyXmlToBinary( *xml, destData );
}

void PentaProcessor::setStateInformation( const void* data, int sizeInBytes )
{
    auto xml = getXmlFromBinary( data, sizeInBytes );
    if( !xml || !xml->hasTagName( params.state.getType() ) ) return;
    auto state = juce::ValueTree::fromXml( *xml );
    for( int i = 0; i < NumParams; ++i )
        ccForParam[(size_t)i].store( (int)state.getProperty( "cc_" + paramId( i ), defaultCC( i ) ) );
    ++mapVersion;
    params.replaceState( state );
    currentProgram.store( state.getProperty( "program", 0 ) );
    ++programChanged;
}

juce::AudioProcessorEditor* PentaProcessor::createEditor() { return new PentaEditor( *this ); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PentaProcessor(); }
