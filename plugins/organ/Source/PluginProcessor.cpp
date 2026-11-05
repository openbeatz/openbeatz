// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace organ = openbeat::organ;

OrganProcessor::OrganProcessor()
    : AudioProcessor( BusesProperties().withOutput( "Output", juce::AudioChannelSet::stereo(), true ) ),
      params( *this, nullptr, "OpenBeatzTonewheel", createLayout() )
{
    for( int i = 0; i < NumParams; ++i ) raw[(size_t)i] = params.getRawParameterValue( paramId( i ) );
    resetCCs();
    setCurrentProgram( 0 );
}

// Default map: CC 70..78 = the nine upper drawbars (lined up for a keyboard with nine faders),
// 79 Drive, 80 Click, 81 Volume. Everything else can be learned.
int OrganProcessor::defaultCC( int i )
{
    if( i >= organ::U16 && i <= organ::U1 ) return 70 + ( i - organ::U16 );
    if( i == organ::Drive ) return 79;
    if( i == organ::Click ) return 80;
    if( i == organ::Volume ) return 81;
    return -1;
}

void OrganProcessor::assignCC( int i, int cc )
{
    // One control drives one setting: take this CC away from any other setting first.
    for( auto& c : ccForParam )
        if( c.load() == cc ) c.store( -1 );
    ccForParam[(size_t)i].store( cc );
    ++mapVersion;
}

void OrganProcessor::clearCC( int i )
{
    if( juce::isPositiveAndBelow( i, NumParams ) ) ccForParam[(size_t)i].store( -1 );
    ++mapVersion;
}

void OrganProcessor::resetCCs()
{
    for( int i = 0; i < NumParams; ++i ) ccForParam[(size_t)i].store( defaultCC( i ) );
    ++mapVersion;
}

juce::AudioProcessorValueTreeState::ParameterLayout OrganProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    const auto& first = organ::factoryPresets()[0].values;
    for( int i = 0; i < NumParams; ++i )
    {
        const auto&        info  = organ::paramInfo( i );
        juce::String       label = info.label;
        if( i >= organ::U16 && i <= organ::U1 ) label = "Upper " + label;
        else if( i >= organ::L16 && i <= organ::L1 ) label = "Lower " + label;
        else if( i == organ::P16 || i == organ::P8 ) label = "Pedal " + label;
        if( info.choices )
        {
            juce::StringArray names;
            for( int c = 0; c < info.numChoices(); ++c ) names.add( info.choice( c ) );
            layout.add( std::make_unique<juce::AudioParameterChoice>( juce::ParameterID{ info.key, 1 }, label, names,
                                                                      (int)first[(size_t)i] ) );
        }
        else
            layout.add( std::make_unique<juce::AudioParameterFloat>(
                juce::ParameterID{ info.key, 1 }, label, juce::NormalisableRange<float>( 0.f, 1.f ), first[(size_t)i],
                juce::AudioParameterFloatAttributes().withStringFromValueFunction(
                    [i]( float v, int ) { return juce::String( organ::valueText( i, v ) ); } ) ) );
    }
    return layout;
}

bool OrganProcessor::isBusesLayoutSupported( const BusesLayout& layouts ) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void OrganProcessor::prepareToPlay( double sampleRate, int )
{
    pushParamsToEngine();
    engine.prepare( sampleRate );
    keyboardState.reset();
}

void OrganProcessor::pushParamsToEngine()
{
    for( int i = 0; i < NumParams; ++i ) engine.setParam( i, raw[(size_t)i]->load( std::memory_order_relaxed ) );
}

void OrganProcessor::setParamValue( int i, float plainValue )
{
    if( auto* p = params.getParameter( paramId( i ) ) ) p->setValueNotifyingHost( p->convertTo0to1( plainValue ) );
}

void OrganProcessor::toggleSpeed()
{
    const int s = (int)std::lround( getParamValue( organ::Speed ) );
    setParamValue( organ::Speed, s == organ::SpeedFast ? (float)organ::SpeedSlow : (float)organ::SpeedFast );
}

// Mod wheel: by default it is the rotary switch (up = fast, down = slow), like on most organ setups.
void OrganProcessor::handleWheel( int value )
{
    shownWheel.store( value );
    const int mode = (int)std::lround( getParamValue( organ::WheelMode ) );
    if( mode == organ::WheelRotary )
    {
        // only act when the wheel crosses the middle, so the on-screen switch still works
        const bool fast = value >= 64, wasFast = lastWheel >= 64;
        if( lastWheel < 0 || fast != wasFast )
            if( lastWheel >= 0 || fast ) setParamValue( organ::Speed, fast ? (float)organ::SpeedFast : (float)organ::SpeedSlow );
    }
    else if( mode == organ::WheelSwell )
        engine.setModSwell( (float)value / 127.f );
    else
        engine.setModDrive( (float)value / 127.f );
    if( mode != organ::WheelSwell ) engine.setModSwell( 1.f );
    if( mode != organ::WheelDrive ) engine.setModDrive( 0.f );
    lastWheel = value;
}

// MIDI: channel 1 = upper manual, 2 = lower, 3 = pedals (an organ like an SK1 or a two-keyboard
// rig sends this way); a split can put lower/pedals on one keyboard. Mod wheel = rotary speed,
// sustain pedal = rotary switch, CC11 = expression pedal, pitch bend bends the whole generator,
// program change = sound. MIDI learn can move any setting to any CC.
void OrganProcessor::handleMidi( const juce::MidiMessage& m )
{
    const int ch = m.getChannel();
    if( m.isNoteOn() )
        engine.noteOn( m.getNoteNumber(), m.getVelocity(), ch );
    else if( m.isNoteOff() )
        engine.noteOff( m.getNoteNumber(), ch );
    else if( m.isAllNotesOff() || m.isAllSoundOff() )
        engine.allNotesOff();
    else if( m.isPitchWheel() )
    {
        engine.setPitchBend( m.getPitchWheelValue() );
        shownBend.store( m.getPitchWheelValue() );
    }
    else if( m.isController() )
    {
        const int cc = m.getControllerNumber(), value = m.getControllerValue();

        // Learning: the first control moved (except channel-mode messages) gets the setting.
        const int target = learnTarget.load();
        if( target >= 0 && cc < 120 )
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
        if( cc == 1 )
            handleWheel( value );
        else if( cc == 11 )
            engine.setExpression( value );
        else if( cc == 64 )
        {
            const bool down = value >= 64;
            const int  mode = (int)std::lround( getParamValue( organ::PedalMode ) );
            if( mode == organ::PedalToggle && down && !pedalDown ) toggleSpeed();
            if( mode == organ::PedalHold && down != pedalDown )
                setParamValue( organ::Speed, down ? (float)organ::SpeedFast : (float)organ::SpeedSlow );
            pedalDown = down;
        }
    }
    else if( m.isProgramChange() )
        setCurrentProgram( m.getProgramChangeNumber() );
}

void OrganProcessor::processBlock( juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi )
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();

    keyboardState.processNextMidiBuffer( midi, 0, numSamples, true );

    // on-screen wheels
    const int sb = screenBend.exchange( -1 );
    if( sb >= 0 ) { engine.setPitchBend( sb ); shownBend.store( sb ); }
    const int sw = screenWheel.exchange( -1 );
    if( sw >= 0 ) handleWheel( sw );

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
    hornHz.store( (float)engine.hornSpeed() );
    drumHz.store( (float)engine.drumSpeed() );
}

const juce::String OrganProcessor::getProgramName( int index )
{
    const auto& list = organ::factoryPresets();
    return juce::isPositiveAndBelow( index, (int)list.size() ) ? juce::String( list[(size_t)index].name ) : juce::String();
}

void OrganProcessor::setCurrentProgram( int index )
{
    const auto& list = organ::factoryPresets();
    if( !juce::isPositiveAndBelow( index, (int)list.size() ) ) return;
    const auto& v = list[(size_t)index].values;
    for( int i = 0; i < NumParams; ++i )
    {
        if( organ::isPlayerSetting( i ) ) continue; // your split, wheel, pedal and bend stay as you set them
        setParamValue( i, v[(size_t)i] );
    }
    currentProgram.store( index );
    ++programChanged;
}

// Saved with the host session: every setting, which sound, and the MIDI map.
void OrganProcessor::getStateInformation( juce::MemoryBlock& destData )
{
    auto state = params.copyState();
    state.setProperty( "program", currentProgram.load(), nullptr );
    for( int i = 0; i < NumParams; ++i ) state.setProperty( "cc_" + paramId( i ), ccForParam[(size_t)i].load(), nullptr );
    if( auto xml = state.createXml() ) copyXmlToBinary( *xml, destData );
}

void OrganProcessor::setStateInformation( const void* data, int sizeInBytes )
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

juce::AudioProcessorEditor* OrganProcessor::createEditor() { return new OrganEditor( *this ); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new OrganProcessor(); }
