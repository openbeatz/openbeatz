// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace fm = openbeat::fm;

FMProcessor::FMProcessor()
    : AudioProcessor( BusesProperties().withOutput( "Output", juce::AudioChannelSet::stereo(), true ) ),
      params( *this, nullptr, "OpenBeatzFM", createLayout() )
{
    for( int i = 0; i < fm::NumMacros; ++i ) raw[(size_t)i] = params.getRawParameterValue( paramId( i ) );
    rawVoiceMode = params.getRawParameterValue( voiceModeId );
    rawBendRange = params.getRawParameterValue( bendRangeId );
    rawWheelMode = params.getRawParameterValue( wheelModeId );
    resetCCs();

    const auto& first = fm::factoryPresets()[0];
    pendingPatch = shownPatch = first.patch;
    hasPending   = true;
}

void FMProcessor::assignCC( int i, int cc )
{
    // One control drives one setting: take this CC away from any other setting first.
    for( auto& c : ccForParam )
        if( c.load() == cc ) c.store( -1 );
    ccForParam[(size_t)i].store( cc );
    ++mapVersion;
}

void FMProcessor::clearCC( int i )
{
    if( juce::isPositiveAndBelow( i, (int)NumParams ) ) ccForParam[(size_t)i].store( -1 );
    ++mapVersion;
}

void FMProcessor::resetCCs()
{
    for( int i = 0; i < NumParams; ++i ) ccForParam[(size_t)i].store( defaultCC( i ) );
    ++mapVersion;
}

juce::AudioProcessorValueTreeState::ParameterLayout FMProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    const auto& first = fm::factoryPresets()[0];
    for( int i = 0; i < fm::NumMacros; ++i )
        layout.add( std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ paramId( i ), 1 }, fm::macroLabel( i ), juce::NormalisableRange<float>( 0.f, 1.f ),
            first.macros[(size_t)i],
            juce::AudioParameterFloatAttributes().withStringFromValueFunction(
                []( float v, int ) { return juce::String( juce::roundToInt( v * 100.f ) ); } ) ) );

    juce::StringArray modes;
    for( int m = 0; m < fm::NumVoiceModes; ++m ) modes.add( fm::voiceModeName( m ) );
    layout.add( std::make_unique<juce::AudioParameterChoice>( juce::ParameterID{ voiceModeId, 1 }, "Voice Mode", modes, first.voiceMode ) );

    juce::StringArray bends;
    for( int b : fm::kBendRanges ) bends.add( "+/-" + juce::String( b ) );
    layout.add( std::make_unique<juce::AudioParameterChoice>( juce::ParameterID{ bendRangeId, 1 }, "Bend Range", bends, 1 ) );

    juce::StringArray wheels;
    for( int w = 0; w < fm::NumWheelModes; ++w ) wheels.add( fm::wheelModeName( w ) );
    layout.add( std::make_unique<juce::AudioParameterChoice>( juce::ParameterID{ wheelModeId, 1 }, "Mod Wheel", wheels, 0 ) );
    return layout;
}

bool FMProcessor::isBusesLayoutSupported( const BusesLayout& layouts ) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void FMProcessor::prepareToPlay( double sampleRate, int )
{
    engine.prepare( sampleRate );
    {
        const juce::SpinLock::ScopedLockType sl( lock );
        engine.setPatch( shownPatch );
        hasPending = false;
    }
    pushParamsToEngine();
    keyboardState.reset();
}

void FMProcessor::pushParamsToEngine()
{
    for( int i = 0; i < fm::NumMacros; ++i ) engine.setMacro( i, raw[(size_t)i]->load( std::memory_order_relaxed ) );
    engine.setVoiceMode( juce::roundToInt( rawVoiceMode->load( std::memory_order_relaxed ) ) );
    const int bendIndex = juce::jlimit( 0, fm::kNumBendRanges - 1, juce::roundToInt( rawBendRange->load( std::memory_order_relaxed ) ) );
    engine.setPitchBendRange( (float)fm::kBendRanges[bendIndex] );
    engine.setWheelMode( juce::roundToInt( rawWheelMode->load( std::memory_order_relaxed ) ) );
}

void FMProcessor::selectPatch( const fm::Patch& p )
{
    const juce::SpinLock::ScopedLockType sl( lock );
    pendingPatch = p;
    shownPatch   = p;
    hasPending   = true;
}

fm::Patch FMProcessor::currentPatch() const
{
    const juce::SpinLock::ScopedLockType sl( lock );
    return shownPatch;
}

// MIDI: notes, sustain (CC64), mod wheel (CC1: vibrato, brightness or tremolo), aftertouch (vibrato),
// pitch bend (range on screen), program change = sound. Default map CC 70..81 = the 12 knobs
// (same as the e-piano and KICK); MIDI learn can move any setting to any other CC.
void FMProcessor::handleMidi( const juce::MidiMessage& m )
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
        engine.setPitchBend( m.getPitchWheelValue() );
    else if( m.isChannelPressure() )
        engine.setAftertouch( m.getChannelPressureValue() );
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
            engine.setModWheel( value );
    }
    else if( m.isProgramChange() )
        setCurrentProgram( m.getProgramChangeNumber() );
}

void FMProcessor::processBlock( juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi )
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();

    keyboardState.processNextMidiBuffer( midi, 0, numSamples, true );

    {   // pick up a newly chosen sound (if the screen is busy handing one over, try next block)
        const juce::SpinLock::ScopedTryLockType sl( lock );
        if( sl.isLocked() && hasPending )
        {
            engine.setPatch( pendingPatch );
            hasPending = false;
        }
    }
    pushParamsToEngine();
    buffer.clear();

    float* L = buffer.getWritePointer( 0 );
    float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer( 1 ) : nullptr;
    float  monoR[512];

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
        if( meta.getMessage().isProgramChange() ) // apply the new sound straight away
        {
            const juce::SpinLock::ScopedTryLockType sl( lock );
            if( sl.isLocked() && hasPending ) { engine.setPatch( pendingPatch ); hasPending = false; }
            pushParamsToEngine();
        }
    }
    renderTo( numSamples );
}

int FMProcessor::getNumPrograms()
{
    const juce::SpinLock::ScopedLockType sl( lock );
    return numFactoryPrograms() + (int)userBank.size();
}

const juce::String FMProcessor::getProgramName( int index )
{
    const auto& list = fm::factoryPresets();
    if( juce::isPositiveAndBelow( index, (int)list.size() ) ) return list[(size_t)index].name;
    const juce::SpinLock::ScopedLockType sl( lock );
    index -= (int)list.size();
    if( juce::isPositiveAndBelow( index, (int)userBank.size() ) )
    {
        const auto n = juce::String( userBank[(size_t)index].displayName() );
        return n.isEmpty() ? juce::String( "Patch " ) + juce::String( index + 1 ) : n;
    }
    return {};
}

void FMProcessor::setCurrentProgram( int index )
{
    const auto& list = fm::factoryPresets();
    if( juce::isPositiveAndBelow( index, (int)list.size() ) )
    {
        const auto& pr = list[(size_t)index];
        selectPatch( pr.patch );
        for( int i = 0; i < fm::NumMacros; ++i )
            if( auto* p = params.getParameter( paramId( i ) ) ) p->setValueNotifyingHost( pr.macros[(size_t)i] );
        if( auto* p = params.getParameter( voiceModeId ) ) p->setValueNotifyingHost( p->convertTo0to1( (float)pr.voiceMode ) );
    }
    else
    {
        fm::Patch p;
        {
            const juce::SpinLock::ScopedLockType sl( lock );
            const int u = index - (int)list.size();
            if( !juce::isPositiveAndBelow( u, (int)userBank.size() ) ) return;
            p = userBank[(size_t)u];
        }
        // Loaded patches play as stored; the knobs stay where you set them (so a "Dusty" knob
        // setting can be kept while browsing a bank).
        selectPatch( p );
    }
    currentProgram.store( index );
    ++programChanged;
}

int FMProcessor::loadBank( const void* data, size_t size, const juce::String& bankName )
{
    auto patches = fm::readSysex( (const uint8_t*)data, size );
    if( patches.empty() ) return 0;
    const int n = (int)patches.size();
    {
        const juce::SpinLock::ScopedLockType sl( lock );
        userBank.swap( patches );
        userBankName = bankName;
    }
    programListChanged = true;
    updateHostDisplay( ChangeDetails().withProgramChanged( true ) );
    setCurrentProgram( numFactoryPrograms() );
    return n;
}

juce::String FMProcessor::getBankName() const
{
    const juce::SpinLock::ScopedLockType sl( lock );
    return userBankName;
}

std::vector<uint8_t> FMProcessor::bankAsSysex()
{
    std::vector<fm::Patch> patches;
    {
        const juce::SpinLock::ScopedLockType sl( lock );
        patches = userBank;
    }
    if( patches.empty() )
        for( const auto& pr : fm::factoryPresets() ) patches.push_back( pr.patch );
    if( patches.size() > (size_t)fm::kBankVoices ) patches.resize( (size_t)fm::kBankVoices );
    return fm::writeBankSysex( patches );
}

// Saved with the host session: knobs, which sound, the sound itself, and the loaded bank.
void FMProcessor::getStateInformation( juce::MemoryBlock& destData )
{
    auto state = params.copyState();
    state.setProperty( "program", currentProgram.load(), nullptr );
    for( int i = 0; i < NumParams; ++i ) state.setProperty( "cc_" + paramId( i ), ccForParam[(size_t)i].load(), nullptr );
    {
        const juce::SpinLock::ScopedLockType sl( lock );
        const auto v = fm::writeVoiceSysex( shownPatch );
        state.setProperty( "patch", juce::Base64::toBase64( v.data(), v.size() ), nullptr );
        if( !userBank.empty() )
        {
            std::vector<uint8_t> all;
            for( const auto& p : userBank )
            {
                const auto s = fm::writeVoiceSysex( p );
                all.insert( all.end(), s.begin(), s.end() );
            }
            state.setProperty( "bank", juce::Base64::toBase64( all.data(), all.size() ), nullptr );
            state.setProperty( "bankName", userBankName, nullptr );
        }
    }
    if( auto xml = state.createXml() ) copyXmlToBinary( *xml, destData );
}

void FMProcessor::setStateInformation( const void* data, int sizeInBytes )
{
    auto xml = getXmlFromBinary( data, sizeInBytes );
    if( !xml || !xml->hasTagName( params.state.getType() ) ) return;
    auto state = juce::ValueTree::fromXml( *xml );

    auto decode = []( const juce::String& b64 ) {
        juce::MemoryOutputStream out;
        juce::Base64::convertFromBase64( out, b64 );
        return fm::readSysex( (const uint8_t*)out.getData(), out.getDataSize() );
    };

    auto bank  = decode( state.getProperty( "bank" ).toString() );
    auto patch = decode( state.getProperty( "patch" ).toString() );
    {
        const juce::SpinLock::ScopedLockType sl( lock );
        userBank.swap( bank );
        userBankName = state.getProperty( "bankName" ).toString();
    }
    for( int i = 0; i < NumParams; ++i )
        ccForParam[(size_t)i].store( (int)state.getProperty( "cc_" + paramId( i ), defaultCC( i ) ) );
    ++mapVersion;
    params.replaceState( state );
    currentProgram.store( state.getProperty( "program", 0 ) );
    if( !patch.empty() ) selectPatch( patch[0] );
    programListChanged = true;
    ++programChanged;
}

juce::AudioProcessorEditor* FMProcessor::createEditor() { return new FMEditor( *this ); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new FMProcessor(); }
