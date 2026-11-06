// SPDX-License-Identifier: AGPL-3.0-or-later
#include "RackProcessor.h"
#include "RackEditor.h"

using obzrack::Param;
using obzrack::Preset;

namespace
{
    juce::StringArray ampNames()
    {
        juce::StringArray a;
        for( int i = 0; i < obzamp::NumAmpModels; ++i ) a.add( obzamp::ampName( i ) );
        return a;
    }
    juce::StringArray cabNames()
    {
        juce::StringArray a;
        for( int i = 0; i < obzamp::NumCabinets; ++i ) a.add( obzamp::cabName( i ) );
        return a;
    }
    juce::StringArray preampNames()
    {
        juce::StringArray a;
        for( int i = 0; i < obzamp::NumPreampTypes; ++i ) a.add( obzamp::preampName( i ) );
        return a;
    }

    juce::AudioProcessorValueTreeState::ParameterLayout ampLayout()
    {
        juce::AudioProcessorValueTreeState::ParameterLayout l;
        obzrack::addAll( l, {
            { "model", "Amp", 'c', 0, ampNames() }, { "cab", "Cabinet", 'c', 0, cabNames() },
            { "gain", "Gain", 'k', 0.35f }, { "tone", "Tone", 'k', 0.5f }, { "body", "Body", 'k', 0.5f }, { "level", "Level", 'k', 0.5f },
            { "trim", "Input level", 'k', 1.f / 3.f }, // 0..1 = -12 .. +24 dB (0 dB at 1/3): set by "Set level"
            { "gateOn", "Gate on", 's', 0 }, { "gate", "Gate", 'k', 0.4f },
            { "compOn", "Comp on", 's', 0 }, { "comp", "Comp", 'k', 0.5f },
            { "wahOn", "Auto-wah on", 's', 0 }, { "wah", "Auto-wah", 'k', 0.5f },
            { "driveOn", "Drive on", 's', 0 }, { "drive", "Drive", 'k', 0.5f },
        } );
        obzrack::addAll( l, obzrack::fxParams( stagefx::Chorus, stagefx::Tape, stagefx::Spring ) );
        return l;
    }

    juce::AudioProcessorValueTreeState::ParameterLayout preampLayout()
    {
        juce::AudioProcessorValueTreeState::ParameterLayout l;
        obzrack::addAll( l, {
            { "type", "Preamp", 'c', 0, preampNames() },
            { "drive", "Drive", 'k', 0.3f }, { "tone", "Tone", 'k', 0.5f }, { "body", "Body", 'k', 0.5f }, { "level", "Level", 'k', 0.5f },
            { "lowCut", "Low cut", 's', 1 },
            { "compOn", "Comp on", 's', 1 }, { "comp", "Comp", 'k', 0.35f },
            { "deessOn", "De-ess on", 's', 0 }, { "deess", "De-ess", 'k', 0.4f },
        } );
        obzrack::addAll( l, obzrack::fxParams( stagefx::Chorus, stagefx::Tape, stagefx::Plate ) );
        return l;
    }
}

// ---- base -------------------------------------------------------------------------------------

RackProcessor::RackProcessor( Kind k, juce::AudioProcessorValueTreeState::ParameterLayout layout )
    : AudioProcessor( BusesProperties().withInput( "Input", juce::AudioChannelSet::stereo(), true ).withOutput( "Output", juce::AudioChannelSet::stereo(), true ) ),
      kind( k ),
      params( *this, nullptr, k == Kind::Amp ? "OBAmp" : "OBPreamp", std::move( layout ) )
{
}

bool RackProcessor::isBusesLayoutSupported( const BusesLayout& l ) const
{
    const auto out = l.getMainOutputChannelSet(), in = l.getMainInputChannelSet();
    if( out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono() ) return false;
    return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo() || in.isDisabled();
}

void RackProcessor::prepareToPlay( double sr, int block )
{
    prepareMain( sr, block );
    fx.prepare( sr, block );
    setLatencySamples( obzamp::AmpEngine::latency() );
}

void RackProcessor::processBlock( juce::AudioBuffer<float>& b, juce::MidiBuffer& )
{
    juce::ScopedNoDenormals noDenormals;
    const int numIn = getTotalNumInputChannels(), n = b.getNumSamples();
    for( int c = numIn; c < b.getNumChannels(); ++c ) b.clear( c, 0, n );

    float pk = 0;
    for( int c = 0; c < juce::jmin( numIn, b.getNumChannels() ); ++c ) pk = juce::jmax( pk, b.getMagnitude( c, 0, n ) );
    inPeak.store( juce::jmax( pk, inPeak.load() * 0.9f ) );
    if( numIn > 0 ) scope.push( b.getReadPointer( 0 ), n, 4 );

    processMain( b, numIn );
    if( b.getNumChannels() >= 2 ) fx.process( b, reader );

    float op = 0;
    for( int c = 0; c < b.getNumChannels(); ++c ) op = juce::jmax( op, b.getMagnitude( c, 0, n ) );
    outPeak.store( juce::jmax( op, outPeak.load() * 0.9f ) );
    reduction.store( mainReduction() );
}

juce::AudioProcessorEditor* RackProcessor::createEditor() { return new RackEditor( *this ); }

void RackProcessor::setCurrentProgram( int i )
{
    const auto& ps = presets();
    if( !juce::isPositiveAndBelow( i, (int)ps.size() ) ) return;
    current = i;
    obzrack::applyPreset( params, ps[(size_t)i] );
    ++presetChanged;
}

const juce::String RackProcessor::getProgramName( int i )
{
    const auto& ps = presets();
    return juce::isPositiveAndBelow( i, (int)ps.size() ) ? ps[(size_t)i].name : "";
}

void RackProcessor::getStateInformation( juce::MemoryBlock& d )
{
    auto st = params.copyState();
    st.setProperty( "preset", current, nullptr );
    if( auto xml = st.createXml() ) copyXmlToBinary( *xml, d );
}

void RackProcessor::setStateInformation( const void* data, int size )
{
    if( auto xml = getXmlFromBinary( data, size ) )
        if( xml->hasTagName( params.state.getType() ) )
        {
            auto st = juce::ValueTree::fromXml( *xml );
            current = st.getProperty( "preset", 0 );
            params.replaceState( st );
            ++presetChanged;
        }
}

// ---- OB Amp -----------------------------------------------------------------------------------

ObAmpProcessor::ObAmpProcessor() : RackProcessor( Kind::Amp, ampLayout() ) {}

void ObAmpProcessor::prepareMain( double sr, int block ) { engine.prepare( sr, block ); }

void ObAmpProcessor::processMain( juce::AudioBuffer<float>& b, int numIn )
{
    const int n = b.getNumSamples();
    float* l = b.getWritePointer( 0 );
    // A guitar is one signal. With two different inputs (a stereo pair in the app), play both into the amp.
    if( numIn > 1 && b.getNumChannels() > 1 )
    {
        const float* r = b.getReadPointer( 1 );
        bool same = true;
        for( int i = 0; i < n && same; i += 8 ) same = std::fabs( l[i] - r[i] ) < 1e-6f;
        if( !same ) for( int i = 0; i < n; ++i ) l[i] += r[i];
    }
    const auto& R = reader;
    obzamp::AmpSettings s;
    s.model = R.choice( "model" ), s.cab = R.choice( "cab" );
    s.gain = R.get( "gain" ), s.tone = R.get( "tone" ), s.body = R.get( "body" ), s.level = R.get( "level" );
    s.gateOn = R.on( "gateOn" ), s.gate = R.get( "gate" );
    s.compOn = R.on( "compOn" ), s.comp = R.get( "comp" );
    s.wahOn = R.on( "wahOn" ), s.wah = R.get( "wah" );
    s.driveOn = R.on( "driveOn" ), s.drive = R.get( "drive" );
    s.trimDb = trimDb( R.get( "trim" ) );
    // "Set level": listen for a few seconds, then raise the input so your hardest playing reaches
    // the level a guitar's pickups hit a real amp with
    if( const int left = levelLearn.load(); left > 0 )
    {
        float pk = 0;
        for( int i = 0; i < n; ++i ) pk = std::max( pk, std::fabs( l[i] ) );
        learnPeak = std::max( learnPeak, pk );
        if( left <= n )
        {
            if( learnPeak > 1e-4f )
            {
                const float db = std::clamp( juce::Decibels::gainToDecibels( kPickupPeak / learnPeak ), -12.f, 24.f );
                if( auto* t = params.getParameter( "trim" ) ) t->setValueNotifyingHost( ( db + 12.f ) / 36.f );
            }
            learnPeak = 0;
            levelLearn = 0;
        }
        else levelLearn = left - n;
    }
    engine.process( l, n, s );
    for( int c = 1; c < b.getNumChannels(); ++c ) b.copyFrom( c, 0, l, n );
}

const std::vector<Preset>& ObAmpProcessor::presets() const
{
    using namespace obzamp;
    // model, cab follow the amp unless given; mod/delay/reverb types by index (see stagefx)
    static const std::vector<Preset> list = [] {
        auto amp = []( const char* name, int m, float g, float t, float b, std::vector<std::pair<const char*, float>> more = {} ) {
            Preset p{ name, { { "model", (float)m }, { "cab", (float)defaultCab( m ) }, { "gain", g }, { "tone", t }, { "body", b } } };
            for( auto& v : more ) p.values.push_back( v );
            return p;
        };
        return std::vector<Preset>{
            amp( "Neo Soul Clean", Clean, 0.3f, 0.55f, 0.5f, { { "compOn", 1 }, { "comp", 0.4f }, { "reverbOn", 1 }, { "reverbType", stagefx::Spring }, { "reverb", 0.25f } } ),
            amp( "Funk Scratch", Clean, 0.25f, 0.7f, 0.35f, { { "compOn", 1 }, { "comp", 0.6f } } ),
            amp( "Funk Auto-Wah", Clean, 0.3f, 0.6f, 0.45f, { { "compOn", 1 }, { "comp", 0.5f }, { "wahOn", 1 }, { "wah", 0.55f } } ),
            amp( "Silky R&B Chorus", Clean, 0.3f, 0.5f, 0.5f, { { "modOn", 1 }, { "modType", stagefx::Chorus }, { "mod", 0.45f }, { "reverbOn", 1 }, { "reverbType", stagefx::Plate }, { "reverb", 0.3f } } ),
            amp( "Tremolo Soul", Clean, 0.35f, 0.5f, 0.5f, { { "modOn", 1 }, { "modType", stagefx::Tremolo }, { "mod", 0.5f }, { "reverbOn", 1 }, { "reverbType", stagefx::Spring }, { "reverb", 0.35f } } ),
            amp( "Dusty Jazz", Jazz, 0.3f, 0.35f, 0.55f, { { "reverbOn", 1 }, { "reverbType", stagefx::Room }, { "reverb", 0.25f } } ),
            amp( "Jazz Box", Jazz, 0.35f, 0.4f, 0.6f ),
            amp( "Chime Arpeggios", Chime, 0.45f, 0.55f, 0.45f, { { "delayOn", 1 }, { "delayType", stagefx::Tape }, { "delay", 0.3f }, { "reverbOn", 1 }, { "reverbType", stagefx::Room }, { "reverb", 0.2f } } ),
            amp( "Pushed Clean", Clean, 0.75f, 0.5f, 0.5f ),
            amp( "Clean + Drive Pedal", Clean, 0.5f, 0.5f, 0.5f, { { "driveOn", 1 }, { "drive", 0.5f } } ),
            amp( "Tweed Breakup", Warm, 0.45f, 0.55f, 0.5f, { { "reverbOn", 1 }, { "reverbType", stagefx::Spring }, { "reverb", 0.2f } } ),
            amp( "Cranked Tweed", Warm, 0.8f, 0.5f, 0.45f ),
            amp( "Dusty Blues", Drive, 0.45f, 0.45f, 0.55f, { { "reverbOn", 1 }, { "reverbType", stagefx::Room }, { "reverb", 0.2f } } ),
            amp( "Classic Crunch", Drive, 0.7f, 0.55f, 0.5f ),
            amp( "Singing Lead", Lead, 0.65f, 0.5f, 0.5f, { { "gateOn", 1 }, { "gate", 0.3f }, { "delayOn", 1 }, { "delayType", stagefx::Tape }, { "delay", 0.3f }, { "reverbOn", 1 }, { "reverbType", stagefx::Hall }, { "reverb", 0.25f } } ),
            amp( "Heavy Rhythm", Lead, 0.85f, 0.55f, 0.4f, { { "gateOn", 1 }, { "gate", 0.5f } } ),
            amp( "Ambient Swells", Clean, 0.3f, 0.5f, 0.45f, { { "compOn", 1 }, { "comp", 0.3f }, { "delayOn", 1 }, { "delayType", stagefx::PingPong }, { "delay", 0.5f }, { "reverbOn", 1 }, { "reverbType", stagefx::Hall }, { "reverb", 0.6f } } ),
            amp( "Round Bass", BassAmp, 0.3f, 0.45f, 0.6f ),
            amp( "Growl Bass", BassAmp, 0.7f, 0.55f, 0.55f, { { "compOn", 1 }, { "comp", 0.4f } } ),
            amp( "Funk Bass Wah", BassAmp, 0.35f, 0.6f, 0.55f, { { "compOn", 1 }, { "comp", 0.5f }, { "wahOn", 1 }, { "wah", 0.4f } } ),
        };
    }();
    return list;
}

// ---- OB Preamp --------------------------------------------------------------------------------

ObPreampProcessor::ObPreampProcessor() : RackProcessor( Kind::Preamp, preampLayout() ) {}

void ObPreampProcessor::prepareMain( double sr, int block )
{
    for( auto& e : engine ) e.prepare( sr, block );
}

void ObPreampProcessor::processMain( juce::AudioBuffer<float>& b, int numIn )
{
    const int n = b.getNumSamples();
    const auto& R = reader;
    obzamp::PreampSettings s;
    s.type = R.choice( "type" );
    s.drive = R.get( "drive" ), s.tone = R.get( "tone" ), s.body = R.get( "body" ), s.level = R.get( "level" );
    s.lowCut = R.on( "lowCut" );
    s.compOn = R.on( "compOn" ), s.comp = R.get( "comp" );
    s.deessOn = R.on( "deessOn" ), s.deess = R.get( "deess" );
    // a mic is one signal; a true stereo pair (two different inputs) keeps both sides
    bool stereo = numIn > 1 && b.getNumChannels() > 1;
    if( stereo )
    {
        const float *l = b.getReadPointer( 0 ), *r = b.getReadPointer( 1 );
        bool same = true;
        for( int i = 0; i < n && same; i += 8 ) same = std::fabs( l[i] - r[i] ) < 1e-6f;
        stereo = !same;
    }
    engine[0].process( b.getWritePointer( 0 ), n, s );
    if( stereo ) engine[1].process( b.getWritePointer( 1 ), n, s );
    else for( int c = 1; c < b.getNumChannels(); ++c ) b.copyFrom( c, 0, b.getReadPointer( 0 ), n );
}

const std::vector<Preset>& ObPreampProcessor::presets() const
{
    using namespace obzamp;
    static const std::vector<Preset> list = [] {
        auto pre = []( const char* name, int t, float d, float tone, float body, std::vector<std::pair<const char*, float>> more = {} ) {
            Preset p{ name, { { "type", (float)t }, { "drive", d }, { "tone", tone }, { "body", body } } };
            for( auto& v : more ) p.values.push_back( v );
            return p;
        };
        return std::vector<Preset>{
            pre( "Warm Vocal", Valve, 0.35f, 0.55f, 0.5f, { { "comp", 0.4f }, { "deessOn", 1 }, { "deess", 0.4f }, { "reverbOn", 1 }, { "reverbType", stagefx::Plate }, { "reverb", 0.2f } } ),
            pre( "Silky R&B Vocal", British, 0.3f, 0.6f, 0.45f, { { "comp", 0.5f }, { "deessOn", 1 }, { "deess", 0.5f }, { "delayOn", 1 }, { "delayType", stagefx::Tape }, { "delay", 0.12f }, { "reverbOn", 1 }, { "reverbType", stagefx::Plate }, { "reverb", 0.25f } } ),
            pre( "Rap Vocal Upfront", American, 0.4f, 0.6f, 0.55f, { { "comp", 0.65f }, { "deessOn", 1 }, { "deess", 0.5f } } ),
            pre( "Breathy Close Mic", CleanPre, 0.2f, 0.55f, 0.4f, { { "comp", 0.3f }, { "deessOn", 1 }, { "deess", 0.6f } } ),
            pre( "Gritty Lofi Vocal", Valve, 0.85f, 0.35f, 0.4f, { { "comp", 0.6f } } ),
            pre( "Background Vocals", British, 0.3f, 0.45f, 0.35f, { { "comp", 0.5f }, { "modOn", 1 }, { "modType", stagefx::Chorus }, { "mod", 0.3f }, { "reverbOn", 1 }, { "reverbType", stagefx::Hall }, { "reverb", 0.35f } } ),
            pre( "Spoken Word", American, 0.3f, 0.5f, 0.5f, { { "comp", 0.7f }, { "deessOn", 1 }, { "deess", 0.5f } } ),
            pre( "Acoustic Guitar", British, 0.25f, 0.55f, 0.4f, { { "comp", 0.3f }, { "reverbOn", 1 }, { "reverbType", stagefx::Room }, { "reverb", 0.2f } } ),
            pre( "Bright Acoustic", CleanPre, 0.2f, 0.65f, 0.35f, { { "comp", 0.25f } } ),
            pre( "Warm Keys / Line", Valve, 0.45f, 0.5f, 0.5f, { { "compOn", 0 }, { "lowCut", 0 } } ),
        };
    }();
    return list;
}
