// SPDX-License-Identifier: AGPL-3.0-or-later

#include "StageProcessor.h"
#include "StageEditor.h"

#include "../../epiano/Source/PluginProcessor.h"
#include "../../mono/Source/PluginProcessor.h"
#include "../../poly/Source/PluginProcessor.h"
#include "../../penta/Source/PluginProcessor.h"
#include "../../fm/Source/PluginProcessor.h"
#include "../../organ/Source/PluginProcessor.h"

#if JucePlugin_Build_Standalone && ! JUCE_IOS
 #include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#endif

const StageProcessor::Info& StageProcessor::info( int i )
{
    // colours = each instrument's skin accent (plugins/common/OBZSkin.h)
    static const Info table[NumInstruments] = {
        { "E-Piano", "tine, reed & electric grand keys", 0xffc9573f, keylab::EPiano },
        { "Mono", "fat 3-osc mono bass & lead", 0xffa87452, keylab::Bass },
        { "Poly", "warm 80s poly, chorus", 0xffe3913d, keylab::Pads },
        { "Penta", "2-osc analog poly, sync & poly-mod", 0xffff4b3e, keylab::Lead },
        { "FM", "6-op FM, loads .syx banks", 0xff4f9a8f, keylab::Keys },
        { "Organ", "tonewheel organ with rotary cabinet", 0xffd9b44a, keylab::Organ },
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
    instruments[5] = std::make_unique<OrganProcessor>();
    for( int i = 0; i < NumInstruments; ++i ) resetFx( i );

    link.onEvent = [this]( keylab::Event e ) { handleKeyLab( e ); };
    link.onConnected = [this] {
        shownInst = shownSound = -1;
        link.send( keylab::footer( { "<Inst", "Inst>", "<Snd", "Snd>" } ) );
        showOnKeyLab();
        padsShownFor = -2;
        showPads();
    };
    link.onStatusChanged = [this] { keyLabActive = link.isConnected(); ++changed; };
    // (The app itself listens to every MIDI port, see openAllMidiInputs, so the KeyLab's keys, knobs
    // and faders arrive with the normal MIDI; the link only handles browsing and the screen.)

    for( int i = 0; i < NumInstruments; ++i ) colours[(size_t)i].store( info( i ).colour );
    resetStageMidi();
    if( wrapperType == wrapperType_Standalone ) startKeyLab();
    watcher.startTimerHz( 15 ); // favorites / steps from MIDI, and following sound changes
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
}

void StageProcessor::setInstrumentColour( int i, juce::Colour c )
{
    if( !juce::isPositiveAndBelow( i, NumInstruments ) ) return;
    colours[(size_t)i].store( c.getARGB() );
    padsShownFor = -2; // relight the pads
    ++changed;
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
                ++keyLabLoads;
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
    int fav = -1;
    for( int i = 0; i < NumFavorites && fav < 0; ++i )
        if( favs[(size_t)i].inst == inst && favs[(size_t)i].sound == sound ) fav = i;
    const auto line1 = fav >= 0 ? "Fav" + juce::String( fav + 1 ) + " " + info( inst ).name
                                : juce::String( info( inst ).name ) + " " + juce::String( sound + 1 );
    link.send( keylab::screen( line1, ( browsing ? "> " : "" ) + name, info( inst ).keylabIcon ) );
    if( !browsing ) { shownInst = inst; shownSound = sound; }
}

// Like the iPad app does by itself: the Mac app listens to every MIDI input (checked every 2 s, so
// a keyboard plugged in later works too), so there's nothing to switch on in the settings.
void StageProcessor::openAllMidiInputs()
{
   #if JucePlugin_Build_Standalone && ! JUCE_IOS
    if( wrapperType != wrapperType_Standalone ) return;
    if( auto* holder = juce::StandalonePluginHolder::getInstance() )
        for( const auto& d : juce::MidiInput::getAvailableDevices() )
            if( !holder->deviceManager.isMidiInputDeviceEnabled( d.identifier ) )
                holder->deviceManager.setMidiInputDeviceEnabled( d.identifier, true );
   #endif
}

void StageProcessor::watch()
{
    if( ++midiScanTick >= 30 ) { midiScanTick = 0; openAllMidiInputs(); }
    runStageActions();
    showPads();
    // A sound picked on an instrument's own screen, or by the host: show it on the keyboard too.
    if( browsing ) return;
    const int inst = wanted.load(), sound = instrument( inst ).getCurrentProgram();
    if( inst != shownInst || sound != shownSound )
    {
        ++changed;
        showOnKeyLab();
    }
}

// ---- favorites ---------------------------------------------------------------------------------

juce::String StageProcessor::favoriteName( int slot )
{
    const auto& f = favorite( slot );
    return f.isEmpty() ? juce::String() : instrument( f.inst ).getProgramName( f.sound );
}

void StageProcessor::saveFavorite( int slot )
{
    if( !juce::isPositiveAndBelow( slot, NumFavorites ) ) return;
    const int inst = wanted.load();
    favs[(size_t)slot] = { inst, instrument( inst ).getCurrentProgram() };
    ++changed;
    shownInst = -1; // redraw the KeyLab screen (it shows the favorite number)
}

void StageProcessor::clearFavorite( int slot )
{
    if( !juce::isPositiveAndBelow( slot, NumFavorites ) ) return;
    favs[(size_t)slot] = {};
    ++changed;
    shownInst = -1;
}

void StageProcessor::recallFavorite( int slot )
{
    if( !juce::isPositiveAndBelow( slot, NumFavorites ) || favs[(size_t)slot].isEmpty() ) return;
    browsing = false;
    browseTimeout.stopTimer();
    selectSound( favs[(size_t)slot].inst, favs[(size_t)slot].sound );
    ++keyLabLoads; // the screen goes back to the instrument, like a knob press
}

void StageProcessor::stepFavorite( int delta )
{
    const int now = currentFavorite();
    for( int k = 1; k <= NumFavorites; ++k )
    {
        // from the playing favorite (or from the start / end when none is playing)
        const int base = now >= 0 ? now : ( delta > 0 ? -1 : NumFavorites );
        const int slot = ( ( base + delta * k ) % NumFavorites + NumFavorites ) % NumFavorites;
        if( !favs[(size_t)slot].isEmpty() ) { recallFavorite( slot ); return; }
    }
}

int StageProcessor::currentFavorite()
{
    const int inst = wanted.load(), sound = instrument( inst ).getCurrentProgram();
    for( int i = 0; i < NumFavorites; ++i )
        if( favs[(size_t)i].inst == inst && favs[(size_t)i].sound == sound ) return i;
    return -1;
}

// KeyLab pads show the favorites: soft white = empty, dim = filled, bright = playing (instrument's colour).
void StageProcessor::showPads()
{
    if( !link.isConnected() ) return;
    const int cur = currentFavorite();
    int sig = cur + 1;
    for( int i = 0; i < NumFavorites; ++i ) sig = sig * 31 + favs[(size_t)i].inst;
    if( sig == padsShownFor ) return;
    padsShownFor = sig;
    for( int i = 0; i < NumFavorites; ++i )
    {
        juce::Colour c = juce::Colours::white.withMultipliedBrightness( 0.12f ); // empty: soft white
        if( !favs[(size_t)i].isEmpty() )
            c = instrumentColour( favs[(size_t)i].inst ).withMultipliedBrightness( i == cur ? 1.0f : 0.3f );
        link.send( keylab::padColour( i, c ) );
    }
}

// ---- stage MIDI Learn ----------------------------------------------------------------------------

juce::String StageProcessor::targetName( int t )
{
    if( juce::isPositiveAndBelow( t, NumFavorites ) ) return "Favorite " + juce::String( t + 1 );
    switch( t )
    {
        case NextFav: return "Next favorite";
        case PrevFav: return "Previous favorite";
        case NextSound: return "Next sound";
        case PrevSound: return "Previous sound";
        case NextInst: return "Next instrument";
        case PrevInst: return "Previous instrument";
        default: return {};
    }
}

int StageProcessor::keyFor( const juce::MidiMessage& m )
{
    if( m.isNoteOnOrOff() ) return ( 1 << 16 ) | ( m.getChannel() << 8 ) | m.getNoteNumber();
    if( m.isController() ) return ( 2 << 16 ) | ( m.getChannel() << 8 ) | m.getControllerNumber();
    if( m.isProgramChange() ) return ( 3 << 16 ) | ( m.getChannel() << 8 ) | m.getProgramChangeNumber();
    return 0;
}

juce::String StageProcessor::describeTarget( int t ) const
{
    if( !juce::isPositiveAndBelow( t, (int)NumTargets ) ) return {};
    const int k = stageMap[(size_t)t].load();
    if( k == 0 ) return "-";
    const int type = k >> 16, ch = ( k >> 8 ) & 0xff, num = k & 0xff;
    const char* names[] = { "", "note ", "CC ", "program " };
    return juce::String( names[juce::jlimit( 0, 3, type )] ) + juce::String( num ) + " ch" + juce::String( ch );
}

void StageProcessor::learnTarget( int t ) { learning.store( juce::isPositiveAndBelow( t, (int)NumTargets ) ? t : -1 ); ++changed; }

void StageProcessor::forgetTarget( int t )
{
    if( juce::isPositiveAndBelow( t, (int)NumTargets ) ) stageMap[(size_t)t].store( 0 );
    ++changed;
}

void StageProcessor::resetStageMidi()
{
    for( auto& k : stageMap ) k.store( 0 );
    // KeyLab Essential mk3 pads in DAW mode: notes 36-51 on channel 11 (bank A, then bank B)
    for( int i = 0; i < NumFavorites; ++i ) stageMap[(size_t)i].store( ( 1 << 16 ) | ( keylab::PadChannel << 8 ) | keylab::padNote( i ) );
    ++changed;
}

void StageProcessor::runTarget( int t )
{
    if( juce::isPositiveAndBelow( t, NumFavorites ) ) { recallFavorite( t ); return; }
    switch( t )
    {
        case NextFav: stepFavorite( +1 ); break;
        case PrevFav: stepFavorite( -1 ); break;
        case NextSound: stepSound( +1 ); break;
        case PrevSound: stepSound( -1 ); break;
        case NextInst: stepInstrument( +1 ); break;
        case PrevInst: stepInstrument( -1 ); break;
        default: break;
    }
}

void StageProcessor::runStageActions()
{
    int s1, n1, s2, n2;
    actionFifo.prepareToRead( actionFifo.getNumReady(), s1, n1, s2, n2 );
    std::vector<int> todo;
    for( int i = 0; i < n1; ++i ) todo.push_back( actions[(size_t)( s1 + i )] );
    for( int i = 0; i < n2; ++i ) todo.push_back( actions[(size_t)( s2 + i )] );
    actionFifo.finishedRead( n1 + n2 );
    for( int a : todo )
    {
        if( a >= 1000000 ) // a learn finished: this control now does the armed job (and only that one)
        {
            const int key = a - 1000000, t = learning.exchange( -1 );
            if( t < 0 ) continue;
            for( auto& k : stageMap )
                if( k.load() == key ) k.store( 0 );
            stageMap[(size_t)t].store( key );
            ++changed;
        }
        else
            runTarget( a );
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
    for( auto& e : fx ) e.prepare( sampleRate, samplesPerBlock );
    fadeBuffer.setSize( juce::jmax( 2, getTotalNumOutputChannels() ), juce::jmax( 1, samplesPerBlock ) );
    offMidi.ensureSize( 4096 ); // room for the note-offs, so switching never allocates while playing
    stageMidi.ensureSize( 4096 );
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

    // Stage MIDI: controls mapped to favorites / steps (and the one being learned) are taken out here.
    {
        const bool isLearning = learning.load() >= 0;
        bool any = false;
        for( const auto meta : midi )
        {
            const auto m = meta.getMessage();
            const int key = keyFor( m );
            if( key == 0 ) continue;
            const bool on = m.isNoteOn() || ( m.isController() && m.getControllerValue() > 0 ) || m.isProgramChange();
            if( isLearning && on && !m.isNoteOff() ) { any = true; break; }
            for( const auto& k : stageMap )
                if( k.load() == key ) { any = true; break; }
            if( any ) break;
        }
        if( any )
        {
            stageMidi.clear();
            bool learned = false;
            for( const auto meta : midi )
            {
                const auto m = meta.getMessage();
                const int key = keyFor( m );
                const bool on = m.isNoteOn() || ( m.isController() && m.getControllerValue() > 0 ) || m.isProgramChange();
                int target = -1;
                if( key != 0 )
                    for( int t = 0; t < (int)NumTargets && target < 0; ++t )
                        if( stageMap[(size_t)t].load() == key ) target = t;
                auto push = [this]( int v ) {
                    int s1, n1, s2, n2;
                    actionFifo.prepareToWrite( 1, s1, n1, s2, n2 );
                    if( n1 > 0 ) actions[(size_t)s1] = v;
                    actionFifo.finishedWrite( n1 );
                };
                if( isLearning && on && key != 0 && !learned ) { push( 1000000 + key ); learned = true; continue; }
                if( isLearning && key != 0 && m.isNoteOff() ) continue;
                if( target >= 0 ) { if( on ) push( target ); continue; }
                stageMidi.addEvent( m, meta.samplePosition );
            }
            midi.swapWith( stageMidi );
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
    fx[(size_t)want].process( buffer, fxSettings( want ) );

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

    float level = 0.f;
    for( int c = 0; c < tmp.getNumChannels(); ++c ) level = juce::jmax( level, tmp.getMagnitude( c, 0, n ) );

    // Fade its dry sound out; its own delay and reverb keep ringing (spill-over), like on a stage keyboard.
    const int len = juce::jmin( n, fadeLeft );
    for( int c = 0; c < tmp.getNumChannels(); ++c )
    {
        auto* d = tmp.getWritePointer( c );
        for( int i = 0; i < len; ++i ) d[i] *= (float)( fadeLeft - i ) / (float)fadeTotal;
        juce::FloatVectorOperations::clear( d + len, n - len );
    }
    fadeLeft -= len;
    fx[(size_t)fadingOut].process( tmp, fxSettings( fadingOut ) );
    for( int c = 0; c < buffer.getNumChannels(); ++c )
    {
        buffer.addFrom( c, 0, tmp, c, 0, n );
        level = juce::jmax( level, tmp.getMagnitude( c, 0, n ) );
    }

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
    juce::StringArray f, map;
    for( const auto& fav : favs ) f.add( fav.isEmpty() ? juce::String() : juce::String( info( fav.inst ).name ) + ":" + juce::String( fav.sound ) );
    for( const auto& k : stageMap ) map.add( juce::String( k.load() ) );
    state.setProperty( "favorites", f.joinIntoString( "|" ), nullptr );
    state.setProperty( "stageMidi", map.joinIntoString( "," ), nullptr );
    juce::StringArray cols;
    for( const auto& col : colours ) cols.add( juce::String::toHexString( (int)col.load() ) );
    state.setProperty( "colours", cols.joinIntoString( "," ), nullptr );
    state.setProperty( "showKeys", showKeys.load(), nullptr );
    state.setProperty( "showFavs", showFavorites.load(), nullptr );
    for( int i = 0; i < NumInstruments; ++i )
    {
        juce::StringArray fxs;
        for( int p = 0; p < stagefx::NumParams; ++p )
            fxs.add( juce::String( stagefx::paramKey( p ) ) + "=" + juce::String( fxValue( i, p ), 4 ) );
        state.setProperty( juce::String( "fx_" ) + juce::String( info( i ).name ).removeCharacters( "-" ), fxs.joinIntoString( "," ), nullptr );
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

    if( state.hasProperty( "favorites" ) )
    {
        const auto f = juce::StringArray::fromTokens( state.getProperty( "favorites" ).toString(), "|", "" );
        for( int s = 0; s < NumFavorites; ++s )
        {
            favs[(size_t)s] = {};
            const auto inst = f[s].upToFirstOccurrenceOf( ":", false, false );
            for( int i = 0; i < NumInstruments; ++i )
                if( inst == info( i ).name ) favs[(size_t)s] = { i, f[s].fromFirstOccurrenceOf( ":", false, false ).getIntValue() };
        }
    }
    if( state.hasProperty( "stageMidi" ) )
    {
        const auto map = juce::StringArray::fromTokens( state.getProperty( "stageMidi" ).toString(), ",", "" );
        if( map.size() == (int)NumTargets )
            for( int t = 0; t < (int)NumTargets; ++t ) stageMap[(size_t)t].store( map[t].getIntValue() );
    }
    if( state.hasProperty( "colours" ) )
    {
        const auto cols = juce::StringArray::fromTokens( state.getProperty( "colours" ).toString(), ",", "" );
        for( int i = 0; i < NumInstruments && i < cols.size(); ++i ) colours[(size_t)i].store( (juce::uint32)cols[i].getHexValue32() );
    }
    for( int i = 0; i < NumInstruments; ++i )
    {
        resetFx( i );
        const auto key = juce::String( "fx_" ) + juce::String( info( i ).name ).removeCharacters( "-" );
        for( const auto& kv : juce::StringArray::fromTokens( state.getProperty( key ).toString(), ",", "" ) )
            for( int p = 0; p < stagefx::NumParams; ++p )
                if( kv.upToFirstOccurrenceOf( "=", false, false ) == stagefx::paramKey( p ) )
                    setFxValue( i, p, kv.fromFirstOccurrenceOf( "=", false, false ).getFloatValue() );
    }
    if( state.hasProperty( "showKeys" ) ) showKeys.store( (bool)state.getProperty( "showKeys" ) );
    if( state.hasProperty( "showFavs" ) ) showFavorites.store( (bool)state.getProperty( "showFavs" ) );
    padsShownFor = -2;
    ++changed;
}

// ---- effects ---------------------------------------------------------------------------------
float StageProcessor::fxValue( int inst, int param ) const
{
    if( !juce::isPositiveAndBelow( inst, NumInstruments ) || !juce::isPositiveAndBelow( param, (int)stagefx::NumParams ) ) return 0.f;
    return fxParams[(size_t)inst][(size_t)param].load();
}

void StageProcessor::setFxValue( int inst, int param, float v )
{
    if( !juce::isPositiveAndBelow( inst, NumInstruments ) || !juce::isPositiveAndBelow( param, (int)stagefx::NumParams ) ) return;
    fxParams[(size_t)inst][(size_t)param].store( juce::jlimit( 0.f, 1.f, v ) );
}

void StageProcessor::resetFx( int inst )
{
    for( int p = 0; p < stagefx::NumParams; ++p ) setFxValue( inst, p, stagefx::defaultValue( p ) );
}

stagefx::Settings StageProcessor::fxSettings( int inst ) const
{
    stagefx::Settings s{};
    for( int p = 0; p < stagefx::NumParams; ++p ) s[(size_t)p] = fxParams[(size_t)inst][(size_t)p].load( std::memory_order_relaxed );
    return s;
}

juce::AudioProcessorEditor* StageProcessor::createEditor() { return new StageEditor( *this ); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new StageProcessor(); }
