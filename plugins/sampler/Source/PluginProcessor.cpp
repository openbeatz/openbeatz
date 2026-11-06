// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "MediaImport.h"
#include "Kits.h"

#if JucePlugin_Build_Standalone
 #include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#endif

using namespace obzspl;

namespace
{
    const char* const paramIds[5] = { "tempo", "swing", "master", "character", "quantize" };
    enum { PTempo, PSwing, PMaster, PCharacter, PQuantize };

    const char* const targetNames[SplProcessor::NumTargets] = {
        "Tune", "Fine", "Level", "Pan", "Attack", "Decay", "Filter", "Reso", "Start", "End",
        "Swing", "Tempo", "Master", "Muffle (wheel)",
        "Fader 1", "Fader 2", "Fader 3", "Fader 4", "Fader 5", "Fader 6", "Fader 7", "Fader 8",
        "Play", "Stop", "Rec", "Tap tempo", "Note repeat", "Prev sequence", "Next sequence", "Click", "Full level", "Erase", "Undo", "Redo",
        "Bank down", "Bank up", "16 levels", "Prev pad", "Next pad",
    };

    constexpr juce::uint32 Magic = 0x5053424f; // "OBSP"
}

const char* SplProcessor::targetName( int t ) { return juce::isPositiveAndBelow( t, (int)NumTargets ) ? targetNames[t] : ""; }

// Out of the box: the KeyLab Essential mk3 in DAW mode. Knobs 1-8 = the picked pad (Tune, Decay,
// Filter, Reso, Attack, Start, End) + Swing, knob 9 = Tempo, faders 1-8 = pad levels, fader 9 =
// master; the transport buttons drive the sequencer.
int SplProcessor::defaultCC( int t )
{
    switch( t )
    {
        case TTune: return 96;
        case TDecay: return 97;
        case TCutoff: return 98;
        case TReso: return 99;
        case TAttack: return 100;
        case TStart: return 101;
        case TEnd: return 102;
        case TSwing: return 103;
        case TTempo: return 104;
        case TMaster: return 113;
        case TStop: return keylab::StopButton;
        case TPlay: return keylab::PlayButton;
        case TRecord: return keylab::RecordButton;
        case TTap: return keylab::TapButton;
        case TRepeat: return keylab::LoopButton;
        case TPrevSeq: return keylab::RewindButton;
        case TNextSeq: return keylab::ForwardButton;
        case TClick: return keylab::MetronomeButton;
        case TFullLevel: return keylab::SaveButton;
        case TErase: return keylab::PunchButton;
        case TUndo: return keylab::UndoButton;
        case TRedo: return keylab::RedoButton;
        default:
            if( t >= TFader1 && t <= TFader8 ) return 105 + ( t - TFader1 );
            return -1;
    }
}

juce::AudioProcessorValueTreeState::ParameterLayout SplProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    l.add( std::make_unique<juce::AudioParameterFloat>( juce::ParameterID{ "tempo", 1 }, "Tempo", juce::NormalisableRange<float>( 30.f, 300.f, 0.1f ), 90.f,
                                                         juce::AudioParameterFloatAttributes().withLabel( "BPM" ) ) );
    l.add( std::make_unique<juce::AudioParameterFloat>( juce::ParameterID{ "swing", 1 }, "Swing", juce::NormalisableRange<float>( 50.f, 75.f, 0.5f ), 54.f,
                                                         juce::AudioParameterFloatAttributes().withLabel( "%" ) ) );
    l.add( std::make_unique<juce::AudioParameterFloat>( juce::ParameterID{ "master", 1 }, "Master", juce::NormalisableRange<float>( 0.f, 1.5f ), 0.9f ) );
    juce::StringArray chars, grids;
    for( int i = 0; i < 4; ++i ) chars.add( characterName( i ) );
    for( int i = 0; i < 6; ++i ) grids.add( gridName( i ) );
    l.add( std::make_unique<juce::AudioParameterChoice>( juce::ParameterID{ "character", 1 }, "Character", chars, 1 ) );
    l.add( std::make_unique<juce::AudioParameterChoice>( juce::ParameterID{ "quantize", 1 }, "Quantize", grids, 3 ) );
    return l;
}

juce::AudioProcessor::BusesProperties SplProcessor::splBuses()
{
    auto b = BusesProperties().withOutput( "Output", juce::AudioChannelSet::stereo(), true );
    // the app records from the microphone / audio interface; inside a host it's an instrument
    if( juce::PluginHostType::getPluginLoadedAs() == juce::AudioProcessor::wrapperType_Standalone )
        b = b.withInput( "Input", juce::AudioChannelSet::stereo(), true );
    return b;
}

SplProcessor::SplProcessor()
    : AudioProcessor( splBuses() ),
      params( *this, nullptr, "OBSPL3000", createLayout() )
{
    for( int i = 0; i < 5; ++i )
    {
        raw[(size_t)i] = params.getRawParameterValue( paramIds[i] );
        params.addParameterListener( paramIds[i], this );
        parameterChanged( paramIds[i], raw[(size_t)i]->load() );
    }
    resetCCs();
    noteToPad.fill( -1 );
    liveEvents.reserve( 512 );
    loadStarterKit( 0 );
    std::vector<SequenceView> seqs( NumSequences );
    seqs[0] = kit::starterBeat();
    engine.setSequences( seqs );
    if( wrapperType == wrapperType_Standalone ) startKeyLab();
    startTimerHz( 30 );
}

SplProcessor::~SplProcessor()
{
    stopTimer();
    *alive = false;
    link.stop();
    for( int i = 0; i < 5; ++i ) params.removeParameterListener( paramIds[i], this );
}

void SplProcessor::parameterChanged( const juce::String& id, float v )
{
    if( id == "tempo" ) { if( std::abs( engine.tempo() - v ) > 0.01 ) engine.setTempo( v ); }
    else if( id == "swing" ) engine.setSwing( v );
    else if( id == "master" ) engine.setMasterLevel( v );
    else if( id == "character" ) engine.setCharacter( (Character)juce::jlimit( 0, 3, (int)std::lround( v ) ) );
    else if( id == "quantize" ) engine.setQuantize( (Grid)juce::jlimit( 0, 5, (int)std::lround( v ) ) );
    ++uiChanged;
}

bool SplProcessor::isBusesLayoutSupported( const BusesLayout& layouts ) const
{
    const auto out = layouts.getMainOutputChannelSet(), in = layouts.getMainInputChannelSet();
    const bool inOk = in.isDisabled() || in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono();
    return inOk && ( out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono() );
}

void SplProcessor::prepareToPlay( double sampleRate, int samplesPerBlock )
{
    lastRate = sampleRate;
    engine.prepare( sampleRate, samplesPerBlock );
    inputCopy.setSize( 2, juce::jmax( 16, samplesPerBlock ) );
}

// ---- picking pads -------------------------------------------------------------------------------

void SplProcessor::selectPad( int pad )
{
    pad = juce::jlimit( 0, NumPads - 1, pad );
    if( selectedPad.exchange( pad ) != pad ) ++uiChanged;
    if( engine.sixteenLevels() != SixteenLevels::Off ) engine.setSixteenLevels( engine.sixteenLevels(), pad );
}

void SplProcessor::setBank( int b )
{
    b = juce::jlimit( 0, NumBanks - 1, b );
    if( bank.exchange( b ) != b )
    {
        const int sel = selectedPad.load();
        selectPad( b * PadsPerBank + sel % PadsPerBank );
        ++uiChanged;
    }
}

void SplProcessor::setSixteenLevels( SixteenLevels m )
{
    engine.setSixteenLevels( m, selectedPad.load() );
    ++uiChanged;
}

juce::String SplProcessor::padName( int pad ) const
{
    auto s = engine.sampleOn( pad );
    return s != nullptr ? s->name : juce::String();
}

int SplProcessor::firstEmptyPad() const
{
    for( int i = 0; i < PadsPerBank; ++i )
        if( engine.sampleOn( padForSlot( i ) ) == nullptr ) return padForSlot( i );
    for( int p = 0; p < NumPads; ++p )
        if( engine.sampleOn( p ) == nullptr ) return p;
    return -1;
}

// ---- MIDI ---------------------------------------------------------------------------------------

void SplProcessor::assignCC( int t, int cc )
{
    for( auto& c : ccForTarget )
        if( c.load() == cc ) c.store( -1 );
    ccForTarget[(size_t)t].store( cc );
    ++mapVersion;
}

void SplProcessor::clearCC( int t )
{
    if( juce::isPositiveAndBelow( t, (int)NumTargets ) ) ccForTarget[(size_t)t].store( -1 );
    ++mapVersion;
}

void SplProcessor::resetCCs()
{
    for( int t = 0; t < NumTargets; ++t ) ccForTarget[(size_t)t].store( defaultCC( t ) );
    ++mapVersion;
}

void SplProcessor::handleMidi( const juce::MidiMessage& m, int offset )
{
    if( m.isNoteOnOrOff() )
    {
        const int note = m.getNoteNumber(), ch = m.getChannel();
        const bool on = m.isNoteOn();
        int pad = -1, semis = 0;
        if( on )
        {
            // the same note twice within 15 ms = one press arriving through two MIDI ports
            const auto now = juce::Time::getMillisecondCounter();
            if( now - lastNoteOnMs[(size_t)note] < 15 ) return;
            lastNoteOnMs[(size_t)note] = now;
            const bool padNote = note >= 36 && note <= 51;
            const bool padChannel = ch == 10 || ch == keylab::PadChannel;
            // MPC style: Shift + a pad runs a job instead of playing it
            if( padNote && padChannel && profile() == Profile::MpkMiniPlus && mpkShiftActive() )
            {
                pushAction( ShiftPad1 + ( note - 36 ) % 16 );
                mpkShiftConsume();
                return;
            }
            if( padNote && ( padChannel || keysMode.load() == (int)KeysMode::Pads ) )
            {
                pad = padForSlot( note - 36 );
                if( ch == keylab::PadChannel ) faderPage = note >= 44 ? 1 : 0; // KeyLab pad bank A / B
                if( engine.sixteenLevels() == SixteenLevels::Off ) { selectedPad = pad; ++uiChanged; }
            }
            else if( padChannel )
                return; // other notes on the drum channels: nothing
            else
            {
                pad = selectedPad.load(); // keys play the picked pad up and down (C3 = as it is)
                semis = note - 60;
            }
            noteToPad[(size_t)note] = pad | ( ( semis + 64 ) << 8 );
            if( (int)liveEvents.size() < 500 ) liveEvents.push_back( { offset, pad, m.getVelocity(), semis, true } );
        }
        else
        {
            const int v = noteToPad[(size_t)note];
            if( v < 0 ) return;
            noteToPad[(size_t)note] = -1;
            if( (int)liveEvents.size() < 500 ) liveEvents.push_back( { offset, v & 0xff, 0, ( v >> 8 ) - 64, false } );
        }
    }
    else if( m.isPitchWheel() )
    {
        const float b = ( m.getPitchWheelValue() - 8192 ) / 8192.f * 2.f;
        engine.setBend( b );
        shownBend = b;
    }
    else if( m.isController() )
    {
        lastCC = m.getControllerNumber() | ( m.getControllerValue() << 8 ) | ( m.getChannel() << 16 );
        handleController( m.getControllerNumber(), m.getControllerValue() );
    }
    else if( m.isSysEx() && m.getSysExDataSize() >= 4 && m.getSysExData()[0] == 0x7f && m.getSysExData()[2] == 0x06 )
    {
        // MIDI Machine Control (what many controllers' transport buttons send outside DAW mode)
        const int cmd = m.getSysExData()[3];
        const int t = cmd == 0x01 ? TStop : ( cmd == 0x02 || cmd == 0x03 ) ? TPlay : cmd == 0x06 ? TRecord : -1;
        if( t >= 0 ) { runTarget( t, 127 ); runTarget( t, 0 ); }
        lastCC = 0x7f0000 | cmd; // shown as "MMC"
    }
    else if( m.isProgramChange() )
        engine.selectSequence( m.getProgramChangeNumber() % NumSequences );
    else if( m.isAllNotesOff() || m.isAllSoundOff() )
        engine.allSoundOff();
}

void SplProcessor::handleController( int cc, int value )
{
    const int target = learnTarget.load();
    if( target >= 0 && cc < 120 )
    {
        if( targetIsButton( target ) && value == 0 ) return; // a button's release isn't the learning move
        assignCC( target, cc );
        learnTarget.store( -1 );
        return;
    }
    if( profile() == Profile::MpkMiniPlus && handleMpk( cc, value ) ) return;
    // the KeyLab's browse knob / screen buttons belong to its link (the app), not to MIDI Learn
    if( profile() == Profile::KeyLab && cc == 118 && value > 0 ) { faderPage = 1 - faderPage.load(); ++uiChanged; return; } // its pad bank button
    if( link.isConnected() && ( ( cc >= 116 && cc <= 119 ) || ( cc >= 44 && cc <= 47 ) ) ) return;

    bool mapped = false;
    for( int t = 0; t < NumTargets; ++t )
        if( ccForTarget[(size_t)t].load( std::memory_order_relaxed ) == cc ) { runTarget( t, value ); mapped = true; }
    if( mapped ) return;
    if( cc == 1 ) { modWheel = value / 127.f; applyMuffle(); }
}

// One pad setting moved by d knob clicks: fine steps when turned slowly, bigger ones when fast.
void SplProcessor::nudgePad( int p, int pp, int d, juce::uint32& lastMs, bool fine, bool absoluteKnob )
{
    const auto now = juce::Time::getMillisecondCounter();
    const auto dt = now - lastMs;
    lastMs = now;
    const int speed = dt > 60 ? 0 : dt > 30 ? 1 : dt > 15 ? 2 : 3;
    const auto& info = padParamInfo( pp );
    static constexpr int fineSteps[] = { 1, 2, 5, 10 }, trimSteps[] = { 2, 8, 24, 80 }, trimFine[] = { 1, 2, 3, 6 }, trimAbs[] = { 4, 40, 70, 130 }, knobSteps[] = { 1, 3, 8, 20 };
    float step;
    if( pp == Tune ) step = 1.f;
    else if( pp == Fine ) step = (float)fineSteps[speed];
    // an ordinary knob (0-127, like the MPK's) has few clicks per sweep: bigger steps, so a medium
    // sweep covers the whole clip; endless knobs keep finer ones
    else if( pp == Start || pp == End ) step = fine ? (float)trimFine[speed] / 16000.f : (float)( absoluteKnob ? trimAbs : trimSteps )[speed] / 8000.f;
    else step = ( info.max - info.min ) * (float)knobSteps[speed] / 200.f;
    float nv = juce::jlimit( info.min, info.max, engine.padParam( p, pp ) + step * (float)d );
    if( pp == Start ) nv = juce::jmin( nv, engine.padParam( p, End ) - 0.0005f );
    if( pp == End ) nv = juce::jmax( nv, engine.padParam( p, Start ) + 0.0005f );
    engine.setPadParam( p, pp, nv );
    editPad = p; editParam = pp; editStamp = (int)now;
    ++uiChanged;
}

// the mod wheel and the MPK joystick (which springs back) both muffle the beat: the stronger one wins
void SplProcessor::applyMuffle()
{
    const float w = juce::jmax( modWheel.load(), joyMuffle.load() );
    engine.setWheel( w );
    shownWheel = w;
}

int SplProcessor::knobDelta( int t, int v )
{
    const int last = knobLast[(size_t)t];
    knobLast[(size_t)t] = v;
    if( last == v && v != 0 && v != 127 ) knobRelative[(size_t)t] = true; // only endless knobs send the same value twice
    if( knobRelative[(size_t)t] ) return v - 64;
    if( last < 0 ) return 0;
    return v - last;
}

void SplProcessor::runTarget( int t, int v )
{
    const float x = juce::jlimit( 0, 127, v ) / 127.f;
    const int sel = selectedPad.load();
    // Pad knobs move the value from where it is (no jump when you pick another pad), in fine steps
    // when turned slowly and bigger ones when turned fast. Works for endless knobs that send
    // 63 / 65 (found out from them repeating a value) and for ordinary ones.
    auto setPad = [&]( int p, int pp ) {
        const int d = knobDelta( t, v );
        if( d != 0 ) nudgePad( p, pp, d, knobMs[(size_t)t] );
    };
    auto setParam = [&]( const char* id, float plain ) {
        if( auto* p = params.getParameter( id ) ) p->setValueNotifyingHost( p->convertTo0to1( plain ) );
    };
    switch( t )
    {
        case TTune: setPad( sel, Tune ); return;
        case TFine: setPad( sel, Fine ); return;
        case TLevel: setPad( sel, Level ); return;
        case TPan: setPad( sel, Pan ); return;
        case TAttack: setPad( sel, Attack ); return;
        case TDecay: setPad( sel, Decay ); return;
        case TCutoff: setPad( sel, Cutoff ); return;
        case TReso: setPad( sel, Resonance ); return;
        case TStart: setPad( sel, Start ); return;
        case TEnd: setPad( sel, End ); return;
        case TSwing: setParam( "swing", 50.f + x * 25.f ); return;
        case TTempo: setParam( "tempo", 60.f + (float)v ); return;
        case TMaster: setParam( "master", x * 1.2f ); return;
        case TWheel: modWheel = x; applyMuffle(); return;
        default: break;
    }
    if( t >= TFader1 && t <= TFader8 )
    {
        engine.setPadParam( padForSlot( faderPage.load() * 8 + ( t - TFader1 ) ), Level, x );
        ++uiChanged;
        return;
    }

    // buttons: act on press (repeat and erase while held)
    const bool down = v > 0;
    const bool was = buttonDown[(size_t)t];
    if( down && !was && !targetIsHeld( t ) )
    {
        // a second press within 150 ms is the same press coming in through another MIDI port
        const auto now = juce::Time::getMillisecondCounter();
        if( now - lastPressMs[(size_t)t] < 150 ) return;
        lastPressMs[(size_t)t] = now;
    }
    buttonDown[(size_t)t] = down;
    if( targetIsHeld( t ) )
    {
        if( down == was ) return;
        if( t == TRepeat ) engine.setNoteRepeat( down );
        else engine.setErase( down );
        ++uiChanged;
        return;
    }
    if( !down || was ) return;
    const int seqNext = engine.pendingSequence() >= 0 ? engine.pendingSequence() : engine.currentSequence();
    switch( t )
    {
        case TPlay: engine.togglePlay(); break;
        case TStop: engine.stop(); break;
        case TRecord: engine.toggleRecord(); break;
        case TTap: engine.tapTempo(); break;
        case TPrevSeq: engine.selectSequence( ( seqNext + NumSequences - 1 ) % NumSequences ); break;
        case TNextSeq: engine.selectSequence( ( seqNext + 1 ) % NumSequences ); break;
        case TClick: engine.setClick( !engine.clickOn() ); break;
        case TFullLevel: engine.setFullLevel( !engine.fullLevelOn() ); break;
        case TUndo: engine.undo(); break;
        case TRedo: engine.redo(); break;
        case TBankDown: setBank( ( bank.load() + NumBanks - 1 ) % NumBanks ); break;
        case TBankUp: setBank( ( bank.load() + 1 ) % NumBanks ); break;
        case TSixteen: setSixteenLevels( engine.sixteenLevels() == SixteenLevels::Off ? SixteenLevels::Tune : SixteenLevels::Off ); break;
        case TPrevPad: selectPad( ( sel + NumPads - 1 ) % NumPads ); break;
        case TNextPad: selectPad( ( sel + 1 ) % NumPads ); break;
        default: break;
    }
    ++uiChanged;
}

void SplProcessor::processBlock( juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi )
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();

    // the input (for recording) before the output overwrites it
    const juce::AudioBuffer<float>* input = nullptr;
    const int ins = getTotalNumInputChannels();
    if( ins > 0 )
    {
        if( inputCopy.getNumSamples() < n ) inputCopy.setSize( 2, n, false, false, true );
        for( int c = 0; c < 2; ++c ) inputCopy.copyFrom( c, 0, buffer, juce::jmin( c, ins - 1 ), 0, n );
        input = &inputCopy;
    }

    liveEvents.clear();
    for( const auto meta : midi ) handleMidi( meta.getMessage(), juce::jlimit( 0, n - 1, meta.samplePosition ) );

    SamplerEngine::HostTime host;
    bool haveHost = false;
    if( wrapperType != wrapperType_Standalone )
        if( auto* ph = getPlayHead() )
            if( auto pos = ph->getPosition() )
            {
                host.playing = pos->getIsPlaying();
                host.bpm = pos->getBpm().orFallback( 0.0 );
                host.ppq = pos->getPpqPosition().orFallback( 0.0 );
                haveHost = host.playing;
            }

    if( buffer.getNumChannels() < 1 ) return;
    engine.render( buffer, n, input, liveEvents.data(), (int)liveEvents.size(), haveHost ? &host : nullptr );
    renderPreview( buffer, n );
    for( int c = 2; c < buffer.getNumChannels(); ++c ) buffer.clear( c, 0, n );
}

// ---- timer: hand-overs, the KeyLab ------------------------------------------------------------

void SplProcessor::timerCallback()
{
    engine.collectGarbage();
    runActions();
    if( ++profileTick >= 60 ) { profileTick = 0; detectController(); }
    // a pad knob turned: show its value on the KeyLab; after a trim, play the pad from its new start
    {
        const int stamp = editStamp.load();
        if( stamp != shownEditStamp )
        {
            shownEditStamp = stamp;
            auditioned = false;
            const int pad = editPad.load(), pp = editParam.load();
            juce::String title, text;
            if( pp == EditSwing ) { title = "Swing"; text = juce::String( engine.swingPercent(), 1 ) + "%"; }
            else if( pp == EditTempo ) { title = "Tempo"; text = juce::String( engine.tempo(), 1 ) + " BPM"; }
            else if( pp == EditMaster ) { title = "Master"; text = juce::String( juce::roundToInt( engine.masterLevel() * 100.f ) ) + "%"; }
            else
            {
                title = juce::String( padParamInfo( pp ).label ) + " " + padName( pad ).substring( 0, 6 );
                text = padValueText( pp, engine.padParam( pad, pp ) );
                if( pp == Start || pp == End )
                    if( auto smp = engine.sampleOn( pad ) )
                        text = juce::String( engine.padParam( pad, pp ) * smp->frames() / smp->rate, 3 ) + " s";
            }
            popup( title, text );
            setStatus( title + ": " + text ); // the MPK has no screen: show it on the app
        }
        else if( !auditioned && stamp != 0 && (int)juce::Time::getMillisecondCounter() - stamp > 250 )
        {
            auditioned = true;
            const int pp = editParam.load();
            if( ( pp == Start || pp == End ) && !engine.isRunning() ) engine.audition( editPad.load() );
        }
    }
    // the browser: hear the file once the knob has stopped for a moment; free old previews
    if( previewCountdown > 0 && --previewCountdown == 0 )
    {
        previewCountdown = -1;
        if( browseOpen && juce::isPositiveAndBelow( browseIndex, (int)browseEntries.size() ) && !browseEntries[(size_t)browseIndex].isDir )
            previewFile( browseEntries[(size_t)browseIndex].file );
    }
    {
        const auto now = juce::Time::getMillisecondCounter();
        const auto* seen = previewSeen.load();
        previewRetired.erase( std::remove_if( previewRetired.begin(), previewRetired.end(),
                                              [&]( const auto& r ) { return r.first.get() != seen && now - r.second > 250; } ),
                              previewRetired.end() );
    }
    const int got = engine.collectRecording();
    if( got >= 0 )
    {
        selectPad( got );
        popup( "Recorded", "onto pad " + juce::String( char( 'A' + got / PadsPerBank ) ) + juce::String( got % PadsPerBank + 1 ).paddedLeft( '0', 2 ) );
        setStatus( "Recorded onto pad " + juce::String( char( 'A' + got / PadsPerBank ) ) + juce::String( got % PadsPerBank + 1 ).paddedLeft( '0', 2 ) );
    }
    // tap tempo and the host tempo show on the tempo control
    if( auto* p = params.getParameter( "tempo" ) )
        if( std::abs( engine.tempo() - raw[PTempo]->load() ) > 0.05 ) p->setValueNotifyingHost( p->convertTo0to1( (float)engine.tempo() ) );

   #if JucePlugin_Build_Standalone
    if( wrapperType == wrapperType_Standalone && ++midiScanTick >= 60 )
    {
        midiScanTick = 0;
        openAllMidiInputs();
        if( auto* holder = juce::StandalonePluginHolder::getInstance() )
        {
            if( getTotalNumInputChannels() > 0 && (bool)holder->getMuteInputValue().getValue() ) holder->getMuteInputValue().setValue( false );
            // pads should feel instant: ask the audio device for a small buffer (128 samples,
            // ~2.7 ms at 48 kHz) once per device; a size picked later in the audio settings stays
            if( auto* dev = holder->deviceManager.getCurrentAudioDevice() )
                if( dev->getName() != lowLatencyDevice )
                {
                    lowLatencyDevice = dev->getName();
                    int best = dev->getCurrentBufferSizeSamples();
                    for( int sz : dev->getAvailableBufferSizes() )
                        if( sz >= 64 && sz <= 128 && ( best > 128 || sz > best ) ) best = sz;
                    if( best < dev->getCurrentBufferSizeSamples() )
                    {
                        auto setup = holder->deviceManager.getAudioDeviceSetup();
                        setup.bufferSize = best;
                        holder->deviceManager.setAudioDeviceSetup( setup, true );
                    }
                }
        }
    }
   #endif

    if( link.isConnected() && ++lightsTick % 2 == 0 )
    {
        showPadsOnKeyLab();
        showOnKeyLab();
    }
}

void SplProcessor::openAllMidiInputs()
{
   #if JucePlugin_Build_Standalone && !JUCE_IOS
    if( auto* holder = juce::StandalonePluginHolder::getInstance() )
        for( const auto& d : juce::MidiInput::getAvailableDevices() )
            if( !holder->deviceManager.isMidiInputDeviceEnabled( d.identifier ) ) holder->deviceManager.setMidiInputDeviceEnabled( d.identifier, true );
   #endif
}

void SplProcessor::startKeyLab()
{
    link.onEvent = [this]( keylab::Event e ) { handleKeyLab( e ); };
    link.onConnected = [this] {
        footerShown = -1;
        showFooter();
        padLit.fill( 1 );
        buttonLit.fill( 1 );
        shownSel = shownSeq = shownBankK = -1;
        sentLine1 = sentLine2 = {};
        showOnKeyLab();
    };
    link.onStatusChanged = [this] { ++uiChanged; };
    link.start();
}

// KeyLab pads: dim = has a sound, bright = just hit, white = the picked pad, off = empty.
// Transport buttons: Play green while playing, Rec red while recording, Loop (note repeat) amber.
void SplProcessor::showPadsOnKeyLab()
{
    const auto accent = juce::Colour( 0xff8fb3d9 );
    const int sel = selectedPad.load();
    for( int k = 0; k < 16; ++k )
    {
        const int pad = padForSlot( keylab::padNote( k ) - 36 );
        juce::Colour c = juce::Colours::black;
        if( engine.sampleOn( pad ) != nullptr )
        {
            const float g = engine.padGlow( pad );
            c = accent.withMultipliedBrightness( 0.18f + 0.82f * g );
            if( pad == sel && g < 0.3f ) c = juce::Colours::white.withMultipliedBrightness( 0.45f );
        }
        const auto key = c.getARGB();
        if( padLit[(size_t)k] != key ) { padLit[(size_t)k] = key; link.send( keylab::padColour( k, c ) ); }
    }
    const auto red = juce::Colour( 0xffff2a1a ), green = juce::Colour( 0xff20ff40 ), amber = juce::Colour( 0xffffa000 ), white = juce::Colours::white;
    const bool blink = ( lightsTick / 4 ) % 2 == 0;
    const std::pair<int, juce::Colour> buttons[] = {
        { keylab::PlayButton, engine.isRunning() ? ( engine.isCountingIn() && blink ? green.withMultipliedBrightness( 0.2f ) : green ) : white.withMultipliedBrightness( 0.1f ) },
        { keylab::StopButton, white.withMultipliedBrightness( 0.25f ) },
        { keylab::RecordButton, engine.isRecording() ? red : red.withMultipliedBrightness( 0.12f ) },
        { keylab::LoopButton, engine.noteRepeatOn() ? amber : white.withMultipliedBrightness( 0.1f ) },
        { keylab::MetronomeButton, engine.clickOn() ? amber : white.withMultipliedBrightness( 0.1f ) },
        { keylab::TapButton, engine.isRunning() && engine.beat() == 1 ? amber : white.withMultipliedBrightness( 0.1f ) },
        { keylab::SaveButton, engine.fullLevelOn() ? amber : white.withMultipliedBrightness( 0.1f ) },
        { keylab::PunchButton, engine.eraseOn() ? red : white.withMultipliedBrightness( 0.1f ) },
    };
    for( size_t i = 0; i < std::size( buttons ); ++i )
    {
        const auto key = buttons[i].second.getARGB();
        if( buttonLit[i] != key ) { buttonLit[i] = key; link.send( keylab::buttonLight( buttons[i].first, buttons[i].second ) ); }
    }
}

// ---- sounds in / out --------------------------------------------------------------------------

juce::String SplProcessor::status() const
{
    const juce::ScopedLock sl( statusLock );
    return statusText;
}

void SplProcessor::setStatus( const juce::String& s )
{
    {
        const juce::ScopedLock sl( statusLock );
        statusText = s;
    }
    ++uiChanged;
}

void SplProcessor::importFile( const juce::File& f, int pad )
{
    if( !juce::isPositiveAndBelow( pad, NumPads ) ) return;
    setStatus( "Getting the sound from " + f.getFileName() + " ..." );
    ++importsRunning;
    auto aliveFlag = alive;
    juce::Thread::launch( [this, f, pad, aliveFlag] {
        juce::String error;
        auto s = media::load( f, error );
        juce::MessageManager::callAsync( [this, s, error, pad, aliveFlag, name = f.getFileName()] {
            if( !*aliveFlag ) return;
            --importsRunning;
            if( s == nullptr ) { setStatus( error ); return; }
            engine.assignSample( pad, s );
            engine.resetPad( pad );
            selectPad( pad );
            const double secs = s->frames() / s->rate;
            setStatus( "Loaded " + name + " (" + juce::String( secs, 1 ) + " s). Drag the start / end, then Crop to keep just that part." );
        } );
    } );
}

void SplProcessor::cropToTrim( int pad )
{
    auto s = engine.sampleOn( pad );
    if( s == nullptr ) return;
    const int frames = s->frames();
    int a = (int)( engine.padParam( pad, Start ) * ( frames - 1 ) ), b = (int)( engine.padParam( pad, End ) * ( frames - 1 ) );
    if( b < a ) std::swap( a, b );
    if( b - a < 16 ) return;
    auto c = std::make_shared<Sample>();
    c->audio.setSize( s->audio.getNumChannels(), b - a );
    for( int ch = 0; ch < s->audio.getNumChannels(); ++ch ) c->audio.copyFrom( ch, 0, s->audio, ch, a, b - a );
    c->rate = s->rate;
    c->name = s->name;
    engine.assignSample( pad, c ); // start / end back to the whole (cropped) sound
    setStatus( "Cropped to " + juce::String( ( b - a ) / s->rate, 2 ) + " s" );
}

void SplProcessor::normalise( int pad )
{
    auto s = engine.sampleOn( pad );
    if( s == nullptr ) return;
    const float peak = s->audio.getMagnitude( 0, s->frames() );
    if( peak < 1.0e-5f ) return;
    auto c = std::make_shared<Sample>( *s );
    c->builtin = {};
    c->audio.applyGain( 0.95f / peak );
    engine.assignSample( pad, c, false );
    setStatus( "Normalised" );
}

bool SplProcessor::loadKit( int k, int b )
{
    k = juce::jlimit( 0, kits::count() - 1, k );
    const int first = juce::jlimit( 0, NumBanks - 1, b ) * PadsPerBank;
    kits::load( engine, k, 44100.0, first );
    lastKit = k;
    ++uiChanged;
    const int cur = engine.currentSequence();
    if( engine.eventCount( cur ) > 0 ) return false;
    auto seqs = engine.getSequences();
    if( !juce::isPositiveAndBelow( cur, (int)seqs.size() ) ) return false;
    seqs[(size_t)cur] = kits::beat( k, first );
    engine.setSequences( seqs );
    auto setParam = [this]( const char* id, float plain ) {
        if( auto* p = params.getParameter( id ) ) p->setValueNotifyingHost( p->convertTo0to1( plain ) );
    };
    setParam( "tempo", (float)kits::tempoOf( k ) ); // inside a host the host's tempo still wins
    setParam( "swing", kits::swingOf( k ) );
    return true;
}

bool SplProcessor::exportBeat( const juce::File& f, int loops )
{
    const double rate = lastRate > 0 ? lastRate : 48000.0;
    SamplerEngine off;
    off.prepare( rate, 512 );
    off.copyFrom( engine );
    off.setClick( false );
    const int bars = engine.barsOf( engine.currentSequence() );
    const double passSamples = bars * TicksPerBar * ( rate * 60.0 / ( engine.tempo() * PPQ ) );
    const int total = (int)std::llround( passSamples * ( loops + 1 ) ), keepFrom = (int)std::llround( passSamples );
    if( total <= 0 || total > (int)( rate * 60 * 20 ) ) return false;
    juce::AudioBuffer<float> all( 2, total - keepFrom ), block( 2, 512 );
    off.play();
    int done = 0;
    while( done < total )
    {
        const int n = juce::jmin( 512, total - done );
        off.render( block, n );
        // the first pass only warms up (so the tails of the end ring into the start: a seamless loop)
        for( int i = 0; i < n; ++i )
            if( done + i >= keepFrom )
                for( int c = 0; c < 2; ++c ) all.setSample( c, done + i - keepFrom, block.getSample( c, i ) );
        done += n;
    }
    return media::writeWav( f, all, rate );
}

// ---- saving -----------------------------------------------------------------------------------
// Binary: "OBSP", a version, the settings as XML, then the user's sounds as FLAC (24-bit). Starter
// kit sounds are rebuilt from their names.

void SplProcessor::getStateInformation( juce::MemoryBlock& dest )
{
    juce::XmlElement root( "SPL3000" );
    root.setAttribute( "version", 1 );
    root.setAttribute( "sel", selectedPad.load() );
    root.setAttribute( "bank", bank.load() );
    root.setAttribute( "keys", keysMode.load() );
    root.setAttribute( "controller", controllerChoice.load() );
    root.setAttribute( "click", engine.clickOn() ? 1 : 0 );
    root.setAttribute( "countIn", engine.countInOn() ? 1 : 0 );
    root.setAttribute( "full", engine.fullLevelOn() ? 1 : 0 );
    root.setAttribute( "seq", engine.currentSequence() );
    if( auto p = params.copyState().createXml() ) root.addChildElement( p.release() );

    std::vector<const Sample*> blobs;
    for( int pad = 0; pad < NumPads; ++pad )
    {
        auto s = engine.sampleOn( pad );
        bool custom = false;
        for( int k = 0; k < NumPadParams; ++k ) custom |= engine.padParam( pad, k ) != padParamInfo( k ).def;
        if( s == nullptr && !custom ) continue;
        auto* e = root.createNewChildElement( "PAD" );
        e->setAttribute( "i", pad );
        for( int k = 0; k < NumPadParams; ++k ) e->setAttribute( padParamInfo( k ).key, engine.padParam( pad, k ) );
        if( s == nullptr ) continue;
        e->setAttribute( "name", s->name );
        if( s->builtin.isNotEmpty() ) { e->setAttribute( "builtin", s->builtin ); continue; }
        auto it = std::find( blobs.begin(), blobs.end(), s.get() );
        if( it == blobs.end() ) { blobs.push_back( s.get() ); it = blobs.end() - 1; }
        e->setAttribute( "blob", (int)( it - blobs.begin() ) );
    }

    const auto seqs = engine.getSequences();
    for( int i = 0; i < (int)seqs.size(); ++i )
    {
        const auto& v = seqs[(size_t)i];
        if( v.events.empty() && v.bars == 2 ) continue;
        auto* e = root.createNewChildElement( "SEQ" );
        e->setAttribute( "i", i );
        e->setAttribute( "bars", v.bars );
        juce::MemoryOutputStream txt;
        for( const auto& ev : v.events ) txt << ev.tick << "," << ev.length << "," << ev.pad << "," << (int)ev.semis << "," << (int)ev.vel << ";";
        e->setAttribute( "events", txt.toString() );
    }

    auto* midiMap = root.createNewChildElement( "MIDI" );
    for( int t = 0; t < NumTargets; ++t ) midiMap->setAttribute( "t" + juce::String( t ), ccForTarget[(size_t)t].load() );

    juce::MemoryOutputStream out( dest, false );
    out.writeInt( (int)Magic );
    out.writeInt( 1 );
    out.writeString( root.toString() );
    out.writeInt( (int)blobs.size() );
    for( const auto* s : blobs )
    {
        juce::MemoryBlock flac;
        {
            std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::MemoryOutputStream>( flac, false );
            juce::FlacAudioFormat fmt;
            auto opts = juce::AudioFormatWriterOptions{}.withSampleRate( s->rate ).withNumChannels( s->audio.getNumChannels() ).withBitsPerSample( 24 );
            if( auto w = fmt.createWriterFor( os, opts ) ) w->writeFromAudioSampleBuffer( s->audio, 0, s->frames() );
        }
        out.writeInt64( (juce::int64)flac.getSize() );
        out.write( flac.getData(), flac.getSize() );
    }
}

void SplProcessor::setStateInformation( const void* data, int size )
{
    juce::MemoryInputStream in( data, (size_t)size, false );
    if( size < 12 || (juce::uint32)in.readInt() != Magic ) return;
    in.readInt(); // version
    auto root = juce::parseXML( in.readString() );
    if( root == nullptr || !root->hasTagName( "SPL3000" ) ) return;

    std::vector<SamplePtr> blobs;
    const int numBlobs = juce::jlimit( 0, NumPads, in.readInt() );
    for( int b = 0; b < numBlobs; ++b )
    {
        const auto len = in.readInt64();
        if( len <= 0 || len > in.getNumBytesRemaining() ) break;
        juce::MemoryBlock mb;
        in.readIntoMemoryBlock( mb, (ssize_t)len );
        SamplePtr made;
        juce::FlacAudioFormat fmt;
        if( std::unique_ptr<juce::AudioFormatReader> r{ fmt.createReaderFor( new juce::MemoryInputStream( mb, false ), true ) } )
        {
            auto s = std::make_shared<Sample>();
            s->audio.setSize( juce::jlimit( 1, 2, (int)r->numChannels ), (int)r->lengthInSamples );
            r->read( &s->audio, 0, (int)r->lengthInSamples, 0, true, r->numChannels > 1 );
            s->rate = r->sampleRate;
            made = s;
        }
        blobs.push_back( made );
    }

    if( auto* p = root->getChildByName( params.state.getType() ) ) params.replaceState( juce::ValueTree::fromXml( *p ) );

    std::array<bool, NumPads> seen{};
    for( auto* e : root->getChildWithTagNameIterator( "PAD" ) )
    {
        const int pad = e->getIntAttribute( "i", -1 );
        if( !juce::isPositiveAndBelow( pad, NumPads ) ) continue;
        seen[(size_t)pad] = true;
        SamplePtr s;
        if( e->hasAttribute( "builtin" ) ) s = kits::make( e->getStringAttribute( "builtin" ), 44100.0 );
        else if( e->hasAttribute( "blob" ) )
        {
            const int b = e->getIntAttribute( "blob" );
            if( juce::isPositiveAndBelow( b, (int)blobs.size() ) && blobs[(size_t)b] != nullptr )
            {
                // pads share a sound after a chop; one with another name gets its own copy
                auto& shared = blobs[(size_t)b];
                const auto name = e->getStringAttribute( "name" );
                if( shared->name.isEmpty() ) { auto c = std::make_shared<Sample>( *shared ); c->name = name; shared = c; }
                if( shared->name == name ) s = shared;
                else { auto c = std::make_shared<Sample>( *shared ); c->name = name; s = c; }
            }
        }
        engine.assignSample( pad, s, false );
        for( int k = 0; k < NumPadParams; ++k )
            engine.setPadParam( pad, k, (float)e->getDoubleAttribute( padParamInfo( k ).key, padParamInfo( k ).def ) );
    }
    for( int pad = 0; pad < NumPads; ++pad )
        if( !seen[(size_t)pad] ) { engine.assignSample( pad, nullptr ); engine.resetPad( pad ); }

    std::vector<SequenceView> seqs( NumSequences );
    for( auto* e : root->getChildWithTagNameIterator( "SEQ" ) )
    {
        const int i = e->getIntAttribute( "i", -1 );
        if( !juce::isPositiveAndBelow( i, NumSequences ) ) continue;
        auto& v = seqs[(size_t)i];
        v.bars = e->getIntAttribute( "bars", 2 );
        juce::StringArray items;
        items.addTokens( e->getStringAttribute( "events" ), ";", "" );
        unsigned int id = 1;
        for( const auto& it : items )
        {
            juce::StringArray f;
            f.addTokens( it, ",", "" );
            if( f.size() < 5 ) continue;
            Event ev;
            ev.tick = f[0].getIntValue(); ev.length = f[1].getIntValue(); ev.pad = (short)f[2].getIntValue();
            ev.semis = (signed char)f[3].getIntValue(); ev.vel = (unsigned char)f[4].getIntValue(); ev.id = id++;
            v.events.push_back( ev );
        }
    }
    engine.setSequences( seqs );
    engine.selectSequence( root->getIntAttribute( "seq", 0 ) );

    if( auto* m = root->getChildByName( "MIDI" ) )
        for( int t = 0; t < NumTargets; ++t ) ccForTarget[(size_t)t].store( m->getIntAttribute( "t" + juce::String( t ), defaultCC( t ) ) );
    ++mapVersion;

    keysMode = root->getIntAttribute( "keys", 0 );
    setControllerChoice( root->getIntAttribute( "controller", controllerChoice.load() ) );
    engine.setClick( root->getIntAttribute( "click", 1 ) != 0 );
    engine.setCountIn( root->getIntAttribute( "countIn", 0 ) != 0 );
    engine.setFullLevel( root->getIntAttribute( "full", 0 ) != 0 );
    bank = juce::jlimit( 0, NumBanks - 1, root->getIntAttribute( "bank", 0 ) );
    selectPad( root->getIntAttribute( "sel", 0 ) );
    ++uiChanged;
}

juce::AudioProcessorEditor* SplProcessor::createEditor() { return new SplEditor( *this ); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SplProcessor(); }
