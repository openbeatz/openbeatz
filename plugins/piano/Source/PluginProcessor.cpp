// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace pn = obz::piano;

PianoProcessor::PianoProcessor()
    : AudioProcessor( BusesProperties().withOutput( "Output", juce::AudioChannelSet::stereo(), true ) ),
      params( *this, nullptr, "OpenBeatzPiano", createLayout() )
{
    for( int i = 0; i < NumParams; ++i ) raw[(size_t)i] = params.getRawParameterValue( paramId( i ) );
    resetCCs();
    loadBank();
}

// The bank sits next to the plugin's code: in the bundle's Resources folder (Mac AU and app, and OB
// Stage / OB Studio, which ship it too), at the bundle's top level (iPad plugin), or inside the
// embedded iPad plugin (iPad app). Every piano in the app shares one copy in memory.
void PianoProcessor::loadBank()
{
    auto bank = pn::sharedBank();
    if( !bank )
    {
        const auto exe = juce::File::getSpecialLocation( juce::File::currentExecutableFile ).getParentDirectory();
        juce::Array<juce::File> dirs{ exe, exe.getSiblingFile( "Resources" ), exe.getChildFile( "Resources" ) };
        for( const auto& appex : exe.getChildFile( "PlugIns" ).findChildFiles( juce::File::findDirectories, false, "*.appex" ) )
            dirs.add( appex );
        juce::Array<juce::File> files;
        // for development: OBZ_PIANO_BANK=/path/to/any.obzpiano
        if( auto env = juce::SystemStats::getEnvironmentVariable( "OBZ_PIANO_BANK", {} ); env.isNotEmpty() )
            files.add( juce::File( env ) );
        for( const auto& dir : dirs ) files.add( dir.getChildFile( "piano.obzpiano" ) );
        for( const auto& f : files )
        {
            juce::MemoryBlock data;
            if( f.existsAsFile() && f.loadFileAsData( data ) )
                if( ( bank = pn::sharedBank( data.getData(), data.getSize() ) ) ) break;
        }
    }
    bankLoaded = bank != nullptr;
    engine.setBank( bank );
}

void PianoProcessor::assignCC( int i, int cc )
{
    // One control drives one setting: take this CC away from any other setting first.
    for( auto& c : ccForParam )
        if( c.load() == cc ) c.store( -1 );
    ccForParam[(size_t)i].store( cc );
    ++mapVersion;
}

void PianoProcessor::clearCC( int i )
{
    if( juce::isPositiveAndBelow( i, NumParams ) ) ccForParam[(size_t)i].store( -1 );
    ++mapVersion;
}

void PianoProcessor::resetCCs()
{
    for( int i = 0; i < NumParams; ++i ) ccForParam[(size_t)i].store( defaultCC( i ) );
    ++mapVersion;
}

juce::AudioProcessorValueTreeState::ParameterLayout PianoProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    const auto& first = pn::presets()[0].v;
    for( int i = 0; i < NumParams; ++i )
        layout.add( std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ paramId( i ), 1 }, pn::paramName( i ), juce::NormalisableRange<float>( 0.f, 1.f ), first[(size_t)i],
            juce::AudioParameterFloatAttributes().withStringFromValueFunction(
                []( float v, int ) { return juce::String( juce::roundToInt( v * 100.f ) ); } ) ) );
    return layout;
}

bool PianoProcessor::isBusesLayoutSupported( const BusesLayout& layouts ) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void PianoProcessor::prepareToPlay( double sampleRate, int )
{
    pushParamsToEngine();
    engine.prepare( sampleRate );
    keyboardState.reset();
}

void PianoProcessor::pushParamsToEngine()
{
    for( int i = 0; i < NumParams; ++i ) engine.setParam( i, raw[(size_t)i]->load( std::memory_order_relaxed ) );
}

// MIDI: CC 64 sustain, CC 67 soft pedal, CC 1 mod wheel (tape wobble), pitch bend +-2 semitones,
// CC 70..75 the six knobs, program change = sound. MIDI learn can move any knob to any CC.
void PianoProcessor::handleMidi( const juce::MidiMessage& m )
{
    if( m.isNoteOn() )
        engine.noteOn( m.getNoteNumber(), m.getVelocity() );
    else if( m.isNoteOff() )
        engine.noteOff( m.getNoteNumber() );
    else if( m.isAllNotesOff() || m.isAllSoundOff() )
        engine.allNotesOff();
    else if( m.isPitchWheel() )
    {
        engine.setPitchBend( ( m.getPitchWheelValue() - 8192 ) / 8192.f * 2.f );
        shownBend.store( m.getPitchWheelValue() );
    }
    else if( m.isController() )
    {
        const int cc = m.getControllerNumber(), value = m.getControllerValue();

        // Learning: the first control moved (except the pedals and channel-mode messages) gets the knob.
        const int target = learnTarget.load();
        if( target >= 0 && cc != 64 && cc != 67 && cc < 120 )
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
        if( mapped ) return;
        if( cc == 64 ) { engine.setSustain( value >= 64 ); sustainDown.store( value >= 64 ); }
        else if( cc == 67 ) engine.setSoftPedal( value >= 64 );
        else if( cc == 1 ) { engine.setModWheel( value / 127.f ); shownWheel.store( value ); }
    }
    else if( m.isProgramChange() )
        setCurrentProgram( m.getProgramChangeNumber() );
}

void PianoProcessor::processBlock( juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi )
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();

    keyboardState.processNextMidiBuffer( midi, 0, numSamples, true );

    // on-screen wheels
    const int sb = screenBend.exchange( -1 );
    if( sb >= 0 ) { engine.setPitchBend( ( sb - 8192 ) / 8192.f * 2.f ); shownBend.store( sb ); }
    const int sw = screenWheel.exchange( -1 );
    if( sw >= 0 ) { engine.setModWheel( sw / 127.f ); shownWheel.store( sw ); }

    pushParamsToEngine();
    buffer.clear();

    float* L = buffer.getWritePointer( 0 );
    float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer( 1 ) : nullptr;
    float  monoR[512];

    // Split the block at each MIDI event so notes start exactly on time.
    int  pos = 0;
    auto renderTo = [&]( int end ) {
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
        pushParamsToEngine(); // a learned CC or program change takes effect straight away
    }
    renderTo( numSamples );
}

const juce::String PianoProcessor::getProgramName( int index )
{
    const auto& list = pn::presets();
    return juce::isPositiveAndBelow( index, (int)list.size() ) ? juce::String( list[(size_t)index].name ) : juce::String();
}

void PianoProcessor::setCurrentProgram( int index )
{
    const auto& list = pn::presets();
    if( !juce::isPositiveAndBelow( index, (int)list.size() ) ) return;
    for( int i = 0; i < NumParams; ++i )
        if( auto* p = params.getParameter( paramId( i ) ) ) p->setValueNotifyingHost( list[(size_t)index].v[(size_t)i] );
    currentProgram.store( index );
    ++programChanged;
}

// Saved with the host session: every knob, which sound, and the MIDI map.
void PianoProcessor::getStateInformation( juce::MemoryBlock& destData )
{
    auto state = params.copyState();
    state.setProperty( "program", currentProgram.load(), nullptr );
    for( int i = 0; i < NumParams; ++i ) state.setProperty( "cc_" + paramId( i ), ccForParam[(size_t)i].load(), nullptr );
    if( auto xml = state.createXml() ) copyXmlToBinary( *xml, destData );
}

void PianoProcessor::setStateInformation( const void* data, int sizeInBytes )
{
    auto xml = getXmlFromBinary( data, sizeInBytes );
    if( !xml || !xml->hasTagName( params.state.getType() ) ) return;
    auto state = juce::ValueTree::fromXml( *xml );
    for( int i = 0; i < NumParams; ++i ) ccForParam[(size_t)i].store( (int)state.getProperty( "cc_" + paramId( i ), defaultCC( i ) ) );
    ++mapVersion;
    params.replaceState( state );
    currentProgram.store( state.getProperty( "program", 0 ) );
    ++programChanged;
}

juce::AudioProcessorEditor* PianoProcessor::createEditor() { return new PianoEditor( *this ); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PianoProcessor(); }
