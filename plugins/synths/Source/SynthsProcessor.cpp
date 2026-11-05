// SPDX-License-Identifier: AGPL-3.0-or-later

#include "SynthsProcessor.h"
#include "SynthsEditor.h"

#include "../../mono/Source/PluginProcessor.h"
#include "../../poly/Source/PluginProcessor.h"
#include "../../penta/Source/PluginProcessor.h"
#include "../../fm/Source/PluginProcessor.h"

const char* SynthsProcessor::synthName( int i )
{
    static const char* names[] = { "Mono", "Poly", "Penta", "FM" };
    return juce::isPositiveAndBelow( i, NumSynths ) ? names[i] : "";
}

const char* SynthsProcessor::synthBlurb( int i )
{
    static const char* text[] = { "fat 3-osc mono bass & lead", "warm 80s poly, chorus", "2-osc analog poly, sync & poly-mod",
                                  "6-op FM, loads .syx banks" };
    return juce::isPositiveAndBelow( i, NumSynths ) ? text[i] : "";
}

SynthsProcessor::SynthsProcessor()
    : AudioProcessor( BusesProperties().withOutput( "Output", juce::AudioChannelSet::stereo(), true ) )
{
    synths[0] = std::make_unique<MonoProcessor>();
    synths[1] = std::make_unique<PolyProcessor>();
    synths[2] = std::make_unique<PentaProcessor>();
    synths[3] = std::make_unique<FMProcessor>();
}

SynthsProcessor::~SynthsProcessor() = default;

void SynthsProcessor::selectSynth( int index )
{
    if( !juce::isPositiveAndBelow( index, NumSynths ) ) return;
    wanted.store( index );
    if( !prepared || isSuspended() ) active.store( index ); // nothing playing: switch now
    ++synthChanged;
    updateHostDisplay( ChangeDetails().withProgramChanged( true ) ); // host's sound list follows
}

bool SynthsProcessor::isBusesLayoutSupported( const BusesLayout& layouts ) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void SynthsProcessor::prepareChild( juce::AudioProcessor& p )
{
    p.setPlayConfigDetails( 0, getTotalNumOutputChannels(), rate, blockSize );
    p.setNonRealtime( isNonRealtime() );
    p.prepareToPlay( rate, blockSize );
}

void SynthsProcessor::prepareToPlay( double sampleRate, int samplesPerBlock )
{
    rate = sampleRate;
    blockSize = samplesPerBlock;
    for( auto& s : synths ) prepareChild( *s );
    fadeBuffer.setSize( juce::jmax( 2, getTotalNumOutputChannels() ), juce::jmax( 1, samplesPerBlock ) );
    offMidi.ensureSize( 4096 ); // room for the note-offs, so switching never allocates while playing
    fadingOut = -1;
    active.store( wanted.load() );
    prepared = true;
}

void SynthsProcessor::releaseResources()
{
    for( auto& s : synths ) s->releaseResources();
    prepared = false;
}

void SynthsProcessor::processBlock( juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi )
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();

    // Swap synths: the old one gets "all notes off" and fades out over 40 ms, so nothing hangs or clicks.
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

    auto& cur = synth( want );
    cur.setPlayHead( getPlayHead() );
    cur.processBlock( buffer, midi );

    if( fadingOut < 0 ) return;

    // The synth you left keeps running unheard until it has gone quiet, so its reverb or release
    // tails don't pop back in when you pick it again.
    auto& old = synth( fadingOut );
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

// Saved with the host session: which synth is picked, plus every synth's own settings and MIDI map.
void SynthsProcessor::getStateInformation( juce::MemoryBlock& destData )
{
    juce::ValueTree state( "OpenBeatzSynths" );
    state.setProperty( "synth", juce::String( synthName( wanted.load() ) ), nullptr );
    for( int i = 0; i < NumSynths; ++i )
    {
        juce::MemoryBlock child;
        synth( i ).getStateInformation( child );
        state.setProperty( juce::String( "state_" ) + synthName( i ), child.toBase64Encoding(), nullptr );
    }
    if( auto xml = state.createXml() ) copyXmlToBinary( *xml, destData );
}

void SynthsProcessor::setStateInformation( const void* data, int sizeInBytes )
{
    auto xml = getXmlFromBinary( data, sizeInBytes );
    if( !xml || !xml->hasTagName( "OpenBeatzSynths" ) ) return;
    auto state = juce::ValueTree::fromXml( *xml );
    for( int i = 0; i < NumSynths; ++i )
    {
        juce::MemoryBlock child;
        if( child.fromBase64Encoding( state.getProperty( juce::String( "state_" ) + synthName( i ) ).toString() ) && child.getSize() > 0 )
            synth( i ).setStateInformation( child.getData(), (int)child.getSize() );
    }
    const auto name = state.getProperty( "synth" ).toString();
    for( int i = 0; i < NumSynths; ++i )
        if( name == synthName( i ) ) selectSynth( i );
}

juce::AudioProcessorEditor* SynthsProcessor::createEditor() { return new SynthsEditor( *this ); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SynthsProcessor(); }
