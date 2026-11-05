// SPDX-License-Identifier: AGPL-3.0-or-later

#include "StageProcessor.h"
#include "StageEditor.h"

#include "../../epiano/Source/PluginProcessor.h"
#include "../../mono/Source/PluginProcessor.h"
#include "../../poly/Source/PluginProcessor.h"
#include "../../penta/Source/PluginProcessor.h"
#include "../../fm/Source/PluginProcessor.h"

const StageProcessor::Info& StageProcessor::info( int i )
{
    // colours = each instrument's skin accent (plugins/common/OBZSkin.h)
    static const Info table[NumInstruments] = {
        { "E-Piano", "tine, reed & electric grand keys", 0xffc9573f, keylab::EPiano },
        { "Mono", "fat 3-osc mono bass & lead", 0xffa87452, keylab::Bass },
        { "Poly", "warm 80s poly, chorus", 0xffe3913d, keylab::Pads },
        { "Penta", "2-osc analog poly, sync & poly-mod", 0xffff4b3e, keylab::Lead },
        { "FM", "6-op FM, loads .syx banks", 0xff4f9a8f, keylab::Keys },
    };
    return table[juce::jlimit( 0, NumInstruments - 1, i )];
}

StageProcessor::StageProcessor()
    : AudioProcessor( BusesProperties().withOutput( "Output", juce::AudioChannelSet::stereo(), true ) )
{
    instruments[0] = std::make_unique<EPianoProcessor>();
    instruments[1] = std::make_unique<MonoProcessor>();
    instruments[2] = std::make_unique<PolyProcessor>();
    instruments[3] = std::make_unique<PentaProcessor>();
    instruments[4] = std::make_unique<FMProcessor>();

    link.onEvent = [this]( keylab::Event e ) { handleKeyLab( e ); };
    link.onConnected = [this] {
        shownInst = shownSound = -1;
        link.send( keylab::footer( { "<Inst", "Inst>", "<Snd", "Snd>" } ) );
        showOnKeyLab();
    };
    link.onStatusChanged = [this] { keyLabActive = link.isConnected(); ++changed; };
    link.onKnob = [this]( const juce::MidiMessage& m ) {
        const juce::SpinLock::ScopedLockType sl( knobLock );
        knobMidi.addEvent( m, 0 );
    };

    if( wrapperType == wrapperType_Standalone ) startKeyLab();
}

StageProcessor::~StageProcessor()
{
    watcher.stopTimer();
    browseTimeout.stopTimer();
    link.stop();
}

void StageProcessor::startKeyLab()
{
    knobMidi.ensureSize( 2048 );
    link.start();
    watcher.startTimerHz( 10 );
}

void StageProcessor::selectInstrument( int index )
{
    if( !juce::isPositiveAndBelow( index, NumInstruments ) ) return;
    wanted.store( index );
    if( !prepared || isSuspended() ) active.store( index ); // nothing playing: switch now
    ++changed;
    updateHostDisplay( ChangeDetails().withProgramChanged( true ) ); // host's sound list follows
    showOnKeyLab();
}

void StageProcessor::selectSound( int inst, int sound )
{
    if( !juce::isPositiveAndBelow( inst, NumInstruments ) ) return;
    sound = juce::jlimit( 0, numSounds( inst ) - 1, sound );
    if( instrument( inst ).getCurrentProgram() != sound ) instrument( inst ).setCurrentProgram( sound );
    if( wanted.load() != inst ) selectInstrument( inst );
    else
    {
        ++changed;
        updateHostDisplay( ChangeDetails().withProgramChanged( true ) );
        showOnKeyLab();
    }
}

void StageProcessor::stepSound( int delta )
{
    const int i = wanted.load(), n = numSounds( i );
    selectSound( i, ( ( instrument( i ).getCurrentProgram() + delta ) % n + n ) % n );
}

void StageProcessor::stepInstrument( int delta )
{
    selectInstrument( ( ( wanted.load() + delta ) % NumInstruments + NumInstruments ) % NumInstruments );
}

// ---- KeyLab ----------------------------------------------------------------------------------

void StageProcessor::moveCursor( int steps )
{
    if( !browsing ) // start from the sound that's playing
    {
        cursorInst = wanted.load();
        cursorSound = instrument( cursorInst ).getCurrentProgram();
        browsing = true;
    }
    // one list through every instrument's sounds, wrapping round at the end
    while( steps > 0 )
    {
        if( ++cursorSound >= numSounds( cursorInst ) ) { cursorSound = 0; cursorInst = ( cursorInst + 1 ) % NumInstruments; }
        --steps;
    }
    while( steps < 0 )
    {
        if( --cursorSound < 0 ) { cursorInst = ( cursorInst + NumInstruments - 1 ) % NumInstruments; cursorSound = numSounds( cursorInst ) - 1; }
        ++steps;
    }
    browseTimeout.startTimer( 6000 ); // no press for 6 s: go back to showing what's playing
    ++changed;
    showOnKeyLab();
}

void StageProcessor::handleKeyLab( keylab::Event e )
{
    switch( e.control )
    {
        case keylab::Turn: moveCursor( e.value ); break;
        case keylab::Press:
            if( browsing )
            {
                browsing = false;
                browseTimeout.stopTimer();
                selectSound( cursorInst, cursorSound );
            }
            break;
        case keylab::Context1: browsing = false; stepInstrument( -1 ); break;
        case keylab::Context2: browsing = false; stepInstrument( +1 ); break;
        case keylab::Context3: browsing = false; stepSound( -1 ); break;
        case keylab::Context4: browsing = false; stepSound( +1 ); break;
        default: break;
    }
}

void StageProcessor::showOnKeyLab()
{
    if( !link.isConnected() ) return;
    const int inst = browsing ? cursorInst : wanted.load();
    const int sound = browsing ? cursorSound : instrument( inst ).getCurrentProgram();
    const auto name = instrument( inst ).getProgramName( sound );
    const auto line1 = juce::String( info( inst ).name ) + " " + juce::String( sound + 1 );
    link.send( keylab::screen( line1, ( browsing ? "> " : "" ) + name, info( inst ).keylabIcon ) );
    if( !browsing ) { shownInst = inst; shownSound = sound; }
}

void StageProcessor::watch()
{
    // A sound picked on an instrument's own screen, or by the host: show it on the keyboard too.
    if( browsing ) return;
    const int inst = wanted.load(), sound = instrument( inst ).getCurrentProgram();
    if( inst != shownInst || sound != shownSound )
    {
        ++changed;
        showOnKeyLab();
    }
}

// ---- audio -----------------------------------------------------------------------------------

bool StageProcessor::isBusesLayoutSupported( const BusesLayout& layouts ) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void StageProcessor::prepareChild( juce::AudioProcessor& p )
{
    p.setPlayConfigDetails( 0, getTotalNumOutputChannels(), rate, blockSize );
    p.setNonRealtime( isNonRealtime() );
    p.prepareToPlay( rate, blockSize );
}

void StageProcessor::prepareToPlay( double sampleRate, int samplesPerBlock )
{
    rate = sampleRate;
    blockSize = samplesPerBlock;
    for( auto& s : instruments ) prepareChild( *s );
    fadeBuffer.setSize( juce::jmax( 2, getTotalNumOutputChannels() ), juce::jmax( 1, samplesPerBlock ) );
    offMidi.ensureSize( 4096 ); // room for the note-offs, so switching never allocates while playing
    fadingOut = -1;
    active.store( wanted.load() );
    prepared = true;
}

void StageProcessor::releaseResources()
{
    for( auto& s : instruments ) s->releaseResources();
    prepared = false;
}

void StageProcessor::processBlock( juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi )
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();

    // KeyLab: its browse knob and buttons are for the stage, not the instruments; its other knobs
    // and faders go to the instrument (MIDI Learn).
    if( keyLabActive.load() )
    {
        bool nav = false;
        for( const auto meta : midi ) nav |= keylab::isNavigationCC( meta.getMessage() );
        if( nav )
        {
            offMidi.clear();
            for( const auto meta : midi )
                if( !keylab::isNavigationCC( meta.getMessage() ) ) offMidi.addEvent( meta.getMessage(), meta.samplePosition );
            midi.swapWith( offMidi );
        }
        const juce::SpinLock::ScopedTryLockType sl( knobLock );
        if( sl.isLocked() && !knobMidi.isEmpty() )
        {
            midi.addEvents( knobMidi, 0, -1, 0 );
            knobMidi.clear();
        }
    }

    // Swap instruments: the old one gets "all notes off" and fades out over 40 ms, so nothing hangs or clicks.
    const int want = wanted.load(), now = active.load();
    bool sendOff = false;
    if( want != now )
    {
        fadingOut = now; // (a quick double switch just restarts the fade on the newest one)
        fadeTotal = fadeLeft = juce::jmax( 1, (int)( rate * 0.04 ) );
        quietBlocks = 0;
        sendOff = true;
        active.store( want );
    }

    auto& cur = instrument( want );
    cur.setPlayHead( getPlayHead() );
    cur.processBlock( buffer, midi );

    if( fadingOut < 0 ) return;

    // The instrument you left keeps running unheard until it has gone quiet, so its reverb or release
    // tails don't pop back in when you pick it again.
    auto& old = instrument( fadingOut );
    old.setPlayHead( getPlayHead() );
    if( fadeBuffer.getNumSamples() < n || fadeBuffer.getNumChannels() < buffer.getNumChannels() )
        fadeBuffer.setSize( buffer.getNumChannels(), n, false, false, true );
    juce::AudioBuffer<float> tmp( fadeBuffer.getArrayOfWritePointers(), buffer.getNumChannels(), n );
    tmp.clear();
    offMidi.clear();
    if( sendOff )
    {
        for( int ch = 1; ch <= 16; ++ch )
        {
            offMidi.addEvent( juce::MidiMessage::controllerEvent( ch, 64, 0 ), 0 ); // let go of the sustain pedal
            offMidi.addEvent( juce::MidiMessage::allNotesOff( ch ), 0 );
        }
    }
    old.processBlock( tmp, offMidi );

    if( fadeLeft > 0 )
    {
        const int len = juce::jmin( n, fadeLeft );
        for( int c = 0; c < buffer.getNumChannels(); ++c )
            for( int i = 0; i < len; ++i )
                buffer.addSample( c, i, tmp.getSample( c, i ) * (float)( fadeLeft - i ) / (float)fadeTotal );
        fadeLeft -= len;
    }

    float level = 0.f;
    for( int c = 0; c < tmp.getNumChannels(); ++c ) level = juce::jmax( level, tmp.getMagnitude( c, 0, n ) );
    quietBlocks = level < 1.0e-5f ? quietBlocks + n : 0;
    if( quietBlocks > (int)rate / 2 ) fadingOut = -1; // half a second of silence: stop running it
}

// Saved with the session: which instrument is picked, plus every instrument's own settings and MIDI map.
void StageProcessor::getStateInformation( juce::MemoryBlock& destData )
{
    juce::ValueTree state( "OpenBeatzStage" );
    state.setProperty( "instrument", juce::String( info( wanted.load() ).name ), nullptr );
    for( int i = 0; i < NumInstruments; ++i )
    {
        juce::MemoryBlock child;
        instrument( i ).getStateInformation( child );
        state.setProperty( juce::String( "state_" ) + juce::String( info( i ).name ).removeCharacters( "-" ), child.toBase64Encoding(), nullptr );
    }
    if( auto xml = state.createXml() ) copyXmlToBinary( *xml, destData );
}

void StageProcessor::setStateInformation( const void* data, int sizeInBytes )
{
    auto xml = getXmlFromBinary( data, sizeInBytes );
    if( !xml || !xml->hasTagName( "OpenBeatzStage" ) ) return;
    auto state = juce::ValueTree::fromXml( *xml );
    for( int i = 0; i < NumInstruments; ++i )
    {
        juce::MemoryBlock child;
        if( child.fromBase64Encoding( state.getProperty( juce::String( "state_" ) + juce::String( info( i ).name ).removeCharacters( "-" ) ).toString() )
            && child.getSize() > 0 )
            instrument( i ).setStateInformation( child.getData(), (int)child.getSize() );
    }
    const auto name = state.getProperty( "instrument" ).toString();
    for( int i = 0; i < NumInstruments; ++i )
        if( name == info( i ).name ) selectInstrument( i );
    ++changed;
}

juce::AudioProcessorEditor* StageProcessor::createEditor() { return new StageEditor( *this ); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new StageProcessor(); }
