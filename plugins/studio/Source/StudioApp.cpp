// SPDX-License-Identifier: AGPL-3.0-or-later

#include "StudioApp.h"
#include "ObFx.h"
#include "SessionFile.h"
#include "Stretch.h"
#include "Panels.h"

using namespace obzstudio;

namespace
{
    enum Action { APlay, AStop, ARec, ATap, AMetronome, APrevTrack, ANextTrack, APrevScene, ANextScene,
                  ALaunchClip, ALaunchScene, AStopTrack, AArm, ASave, ATake, AUndo, ARedo };

    juce::PropertiesFile::Options propsOptions()
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "OB Studio";
        o.filenameSuffix = ".settings";
        o.folderName = "OpenBeatz";
        o.osxLibrarySubFolder = "Application Support";
        return o;
    }
}

double StudioApp::defaultMinutes()
{
   #if JUCE_IOS
    return 10.0; // ~230 MB at 48 kHz
   #else
    return 20.0; // ~460 MB at 48 kHz
   #endif
}

StudioApp::StudioApp()
{
    props.setStorageParameters( propsOptions() );
    host = std::make_unique<PluginHost>( settings() );
    engine.prepare( 48000.0, 512, memoryMinutes() ); // ready before the audio device starts (or if there is none)
    engine.setRecordOnPlay( settings().getBoolValue( "recordOnPlay", true ) );
    engine.setCueOutput( settings().getIntValue( "cueOut", -1 ) );
    engine.setClickTo( (obzstudio::StudioEngine::ClickTo)settings().getIntValue( "clickTo", 0 ) );

    auto start = [this]( bool micAllowed ) {
        auto saved = settings().getXmlValue( "audioDevice" );
        const auto err = devices.initialise( micAllowed ? 16 : 0, 2, saved.get(), true );
        if( err.isNotEmpty() ) say( "Audio: " + err );
        knownInterfaces = interfaceNames( devices );
        devices.addChangeListener( this ); // plugging an interface in switches to it
        devices.addAudioCallback( this );
        openAllMidiInputs();
        devices.addMidiInputDeviceCallback( {}, this );
        setClockOut( clockOutName() );
        setClockIn( clockInName() );
    };
    if( juce::RuntimePermissions::isGranted( juce::RuntimePermissions::recordAudio ) ) start( true );
    else juce::RuntimePermissions::request( juce::RuntimePermissions::recordAudio, start );

    keyLab.onEvent = [this]( keylab::Event e ) {
        switch( e.control )
        {
            case keylab::Turn: controller( e.value > 0 ? ANextScene : APrevScene ); break;
            case keylab::Press: controller( ALaunchClip ); break;
            case keylab::Context1: controller( APrevTrack ); break;
            case keylab::Context2: controller( ANextTrack ); break;
            case keylab::Context3: controller( ALaunchScene ); break;
            case keylab::Context4: controller( AStopTrack ); break;
            default: break;
        }
    };
    keyLab.onConnected = [this] { lastKeyLabText.clear(); keyLab.send( keylab::footer( { "<Trk", "Trk>", "Scene", "Stop" } ) ); showOnKeyLab(); };
    keyLab.start();

    apc.send = [this]( const juce::MidiMessage& m ) { if( apcOut != nullptr ) apcOut->sendMessageNow( m ); };
    apc.onTake = [this] { toggleTake(); };
    apc.onSave = [this] { controller( ASave ); };
    apc.onSay = [this]( const juce::String& s ) { say( s ); };
    apc.onShowDevice = [this]( int t, int slot ) { showEditor( t, slot ); };
    midiLog( "OB Studio " OBZ_STUDIO_VERSION " started" );
    connectApc();

    history = std::make_unique<History>( engine, *host );
    history->putPlugin = [this]( int t, int slot, std::unique_ptr<juce::AudioProcessor> p ) { putPlugin( t, slot, std::move( p ), false ); };
    history->removeTrack = [this]( int t ) { removeTrack( t, false ); };
    history->say = [this]( const juce::String& s ) { say( s ); };
    history->rebuilt = [this] { if( onSessionChanged ) onSessionChanged(); };
    juce::MessageManager::callAsync( [this] { startUp(); } );
    startTimerHz( 25 );
}

StudioApp::~StudioApp()
{
    stopTimer();
    *alive = false;
    stretchPool.removeAllJobs( true, 10000 );
    apc.lightsOff();
    apcOut.reset();
    {
        const juce::SpinLock::ScopedLockType sl( clockLock );
        clockPort.reset();
    }
    keyLab.stop();
    devices.removeMidiInputDeviceCallback( {}, this );
    devices.removeChangeListener( this );
    devices.removeAudioCallback( this );
    if( auto xml = devices.createStateXml() ) settings().setValue( "audioDevice", xml.get() );
    settings().saveIfNeeded();
    editors.clear();
    engine.stopTake();
    history.reset();
    sessionfile::clear( engine, *host );
    devices.closeAudioDevice();
    markRunning( false ); // quit properly
}

// ---- audio ----------------------------------------------------------------------------------------

void StudioApp::audioDeviceIOCallbackWithContext( const float* const* in, int numIn, float* const* out, int numOut, int n,
                                                  const juce::AudioIODeviceCallbackContext& )
{
    engine.process( in, numIn, out, numOut, n );
    const auto& clockMsgs = engine.clockMessages();
    if( !clockMsgs.isEmpty() )
    {
        const juce::SpinLock::ScopedTryLockType sl( clockLock );
        if( sl.isLocked() && clockPort != nullptr )
        {
            // timed to leave when this block is heard
            auto* dev = devices.getCurrentAudioDevice();
            const double sr = dev != nullptr ? dev->getCurrentSampleRate() : 48000.0;
            const double ahead = dev != nullptr ? 1000.0 * dev->getOutputLatencyInSamples() / sr : 0.0;
            clockPort->sendBlockOfMessages( clockMsgs, juce::Time::getMillisecondCounterHiRes() + ahead, sr );
        }
    }
}

void StudioApp::audioDeviceAboutToStart( juce::AudioIODevice* d )
{
    engine.prepare( d->getCurrentSampleRate(), d->getCurrentBufferSizeSamples(), memoryMinutes() );
    engine.setLatency( d->getInputLatencyInSamples() + d->getOutputLatencyInSamples() );
    if( auto xml = devices.createStateXml() ) settings().setValue( "audioDevice", xml.get() );
}

// Audio devices that can record (an interface, the built-in mic ...), by name.
juce::StringArray StudioApp::interfaceNames( juce::AudioDeviceManager& d )
{
    juce::StringArray out;
    if( auto* type = d.getCurrentDeviceTypeObject() )
    {
        type->scanForDevices();
        out = type->getDeviceNames( true );
    }
    return out;
}

// Plug in an interface (a Volt, an XTONE ...) and Studio uses it at once: its inputs for recording,
// its outputs for sound. Unplug it and Studio goes back to the Mac's own sound; plug it back in and
// it comes back. The choice is remembered (the audioDevice setting) for the next start.
void StudioApp::changeListenerCallback( juce::ChangeBroadcaster* )
{
   #if ! JUCE_IOS // on iPad / iPhone the system switches to a plugged-in interface by itself
    const auto now = interfaceNames( devices );
    juce::StringArray added;
    for( const auto& n : now )
        if( !knownInterfaces.contains( n ) ) added.add( n );
    for( const auto& n : knownInterfaces )
        if( !now.contains( n ) && added.isEmpty() )
        {
            auto* d = devices.getCurrentAudioDevice();
            say( n + " unplugged" + ( d != nullptr ? ", using " + d->getName() : juce::String() ) );
            if( onSessionChanged ) onSessionChanged();
        }
    knownInterfaces = now;
    for( const auto& n : added )
    {
        // wireless headsets and phones have a mic too, but nobody wants to record through them by surprise
        bool skip = false;
        for( auto w : { "AirPods", "Bluetooth", "Beats", "Hands-Free", "iPhone", "iPad", "Teams", "Zoom" } )
            if( n.containsIgnoreCase( w ) ) skip = true;
        auto setup = devices.getAudioDeviceSetup();
        if( skip || setup.inputDeviceName == n ) continue;
        setup.inputDeviceName = n;
        if( auto* type = devices.getCurrentDeviceTypeObject(); type != nullptr && type->getDeviceNames( false ).contains( n ) )
            setup.outputDeviceName = n; // hear it through the interface too
        setup.useDefaultInputChannels = true;
        setup.useDefaultOutputChannels = true;
        const auto err = devices.setAudioDeviceSetup( setup, true );
        if( err.isNotEmpty() ) { say( "Couldn't use " + n + ": " + err ); continue; }
        if( auto xml = devices.createStateXml() ) settings().setValue( "audioDevice", xml.get() );
        say( "Using " + n );
        if( onSessionChanged ) onSessionChanged(); // track inputs may have changed
        break;
    }
   #endif
}

int StudioApp::numInputs() const
{
    auto* d = devices.getCurrentAudioDevice();
    return d != nullptr ? d->getActiveInputChannels().countNumberOfSetBits() : 0;
}

juce::StringArray StudioApp::inputNames() const
{
    juce::StringArray out;
    if( auto* d = devices.getCurrentAudioDevice() )
    {
        const auto names = d->getInputChannelNames();
        const auto active = d->getActiveInputChannels();
        for( int i = 0; i < names.size(); ++i )
            if( active[i] ) out.add( names[i] );
    }
    return out;
}

// ---- MIDI -----------------------------------------------------------------------------------------

void StudioApp::openAllMidiInputs()
{
    for( const auto& d : juce::MidiInput::getAvailableDevices() )
        if( !devices.isMidiInputDeviceEnabled( d.identifier ) ) devices.setMidiInputDeviceEnabled( d.identifier, true );
}

void StudioApp::midiLog( const juce::String& line )
{
    // ~/Library/Logs/OB Studio/MIDI.log on the Mac (~/.config/OB Studio on Linux), kept small
    auto f = juce::FileLogger::getSystemLogFileFolder().getChildFile( "OB Studio" ).getChildFile( "MIDI.log" );
    f.getParentDirectory().createDirectory();
    if( f.getSize() > 200000 ) f.deleteFile();
    f.appendText( juce::Time::getCurrentTime().toString( true, true, true, true ) + "  " + line + "\n" );
}

void StudioApp::connectApc()
{
    const auto outs = juce::MidiOutput::getAvailableDevices();
    if( apcOut != nullptr )
    {
        bool still = false;
        for( const auto& d : outs ) still = still || d.identifier == apcOutId;
        if( still ) return;
        apcOut.reset();
        apc.disconnected();
        midiLog( "APC40 output gone" );
        say( "APC40 unplugged" );
    }
    for( const auto& d : outs )
        if( Apc40::isApcName( d.name ) )
            if( ( apcOut = juce::MidiOutput::openDevice( d.identifier ) ) != nullptr )
            {
                apcOutId = d.identifier;
                midiLog( "APC40 output opened: \"" + d.name + "\", sent the clip-launch-mode hello" );
                apc.connected();
                return;
            }
}

void StudioApp::handleIncomingMidiMessage( juce::MidiInput* source, const juce::MidiMessage& m )
{
    const auto name = source != nullptr ? source->getName() : juce::String();
    {
        // a line in the MIDI log the first time each port sends something (for checking controllers)
        const juce::ScopedLock sl( midiLogLock );
        if( !portsSeen.contains( name ) )
        {
            portsSeen.add( name );
            const auto line = "MIDI in from \"" + name + "\"" + ( Apc40::isApcName( name ) ? " (APC40: drives Studio)" : " (notes go to the tracks)" )
                            + ": " + m.getDescription();
            juce::MessageManager::callAsync( [line] { midiLog( line ); } );
        }
    }
    if( m.isMidiClock() || m.isMidiStart() || m.isMidiStop() || m.isMidiContinue() )
    {
        bool follow;
        {
            const juce::ScopedLock sl( clockInLock );
            follow = clockInPort.isNotEmpty() && name == clockInPort;
        }
        if( !follow ) return; // other ports' clocks stay out of the tracks
        if( m.isMidiClock() ) clockTick( juce::Time::getMillisecondCounterHiRes() * 0.001 );
        else if( m.isMidiStop() ) juce::MessageManager::callAsync( [this] { if( engine.isPlaying() ) engine.stop(); } );
        else juce::MessageManager::callAsync( [this] { if( !engine.isPlaying() ) engine.play(); } );
        return;
    }
    if( Apc40::isApcName( name ) )
    {
        // the APC40 drives Studio; its pads and knobs never play the instruments
        if( !m.isSysEx() && !m.isActiveSense() && !m.isMidiClock() )
            juce::MessageManager::callAsync( [this, m] { apc.handle( m ); } );
        return;
    }
    const bool isKeyLab = name.containsIgnoreCase( "KeyLab" ) || name.contains( "KL Essential" );
    const bool isMpk = name.containsIgnoreCase( "MPK" );
    auto post = [this]( int a ) { juce::MessageManager::callAsync( [this, a] { controller( a ); } ); };

    if( m.isController() && m.getChannel() == 1 )
    {
        const int cc = m.getControllerNumber(), v = m.getControllerValue();
        if( isKeyLab )
        {
            // big knob, its press and the screen buttons: the KeyLab link handles them
            if( keylab::isNavigationCC( m ) ) return;
            if( keylab::isTransportCC( m ) )
            {
                if( v > 0 )
                    switch( cc )
                    {
                        case keylab::StopButton: post( AStop ); break;
                        case keylab::PlayButton: post( APlay ); break;
                        case keylab::RecordButton: post( ARec ); break;
                        case keylab::TapButton: post( ATap ); break;
                        case keylab::LoopButton: post( ALaunchScene ); break;
                        case keylab::RewindButton: post( APrevTrack ); break;
                        case keylab::ForwardButton: post( ANextTrack ); break;
                        case keylab::MetronomeButton: post( AMetronome ); break;
                        case keylab::SaveButton: post( ASave ); break;
                        case keylab::PunchButton: post( AArm ); break;
                        case keylab::UndoButton: post( AUndo ); break;
                        case keylab::RedoButton: post( ARedo ); break;
                        default: break;
                    }
                return;
            }
        }
        if( isMpk && cc >= 115 && cc <= 119 )
        {
            if( v > 0 )
            {
                static const int map[] = { APrevTrack, ANextTrack, AStop, APlay, ARec };
                post( map[cc - 115] );
            }
            return;
        }
    }
    if( !m.isSysEx() ) engine.addLiveMidi( m ); // keyboards' own messages (e.g. KeyLab program changes) stay out of the tracks
}

void StudioApp::controller( int a )
{
    const int t = engine.selectedTrack(), s = engine.selectedSceneIndex();
    switch( a )
    {
        case APlay: engine.isPlaying() ? engine.stop() : engine.play(); break;
        case AStop: engine.stop(); break;
        case ARec: engine.sessionRecord(); break;
        case ATap: engine.tapTempo(); break;
        case AMetronome: engine.setMetronome( !engine.metronome() ); say( engine.metronome() ? "Click on" : "Click off" ); break;
        case APrevTrack: engine.selectTrack( t - 1 ); break;
        case ANextTrack: engine.selectTrack( t + 1 ); break;
        case APrevScene: engine.selectScene( s - 1 ); break;
        case ANextScene: engine.selectScene( s + 1 ); break;
        case ALaunchClip: engine.launchClip( t, s ); break;
        case ALaunchScene: engine.launchScene( s ); break;
        case AStopTrack: engine.stopTrack( t ); break;
        case AArm: engine.setArm( t, !engine.arm( t ) ); break;
        case ASave: { const auto err = sessionFolder == juce::File() ? saveAs( "Session" ) : save(); say( err.isEmpty() ? "Saved " + sessionName() : err ); break; }
        case ATake: toggleTake(); break;
        case AUndo: undo(); break;
        case ARedo: redo(); break;
        default: break;
    }
    if( onSceneOrTrackPicked ) onSceneOrTrackPicked();
    showOnKeyLab();
}

void StudioApp::showOnKeyLab()
{
    if( !keyLab.isConnected() ) return;
    const int t = engine.selectedTrack(), s = engine.selectedSceneIndex();
    auto line1 = engine.numTracks() > 0 ? engine.trackName( t ) : juce::String( "OB Studio" );
    const auto st = engine.clip( t, s );
    juce::String state = st.state == ClipState::Empty ? "empty" : st.state == ClipState::Recording ? "recording"
                       : st.state == ClipState::Playing ? "playing" : "stopped";
    auto line2 = "Scene " + juce::String( s + 1 ) + ": " + state;
    const auto text = line1 + "|" + line2;
    if( text == lastKeyLabText ) return;
    lastKeyLabText = text;
    keyLab.send( keylab::screen( line1, line2, engine.trackType( t ) == TrackType::Midi ? keylab::Keys : keylab::NoIcon ) );
}

void StudioApp::timerCallback()
{
    if( ++tick % 50 == 0 ) { openAllMidiInputs(); connectApc(); } // controllers plugged in later
    if( tick % 1500 == 0 ) autosave(); // every minute
    if( tick % 5 == 0 ) stretchNext();
    apc.refresh();
    showOnKeyLab();
    const auto msg = engine.takeMessage();
    if( msg.isNotEmpty() ) say( msg );
}

// ---- plugins --------------------------------------------------------------------------------------

void StudioApp::putPlugin( int track, int slot, std::unique_ptr<juce::AudioProcessor> p, bool undoable )
{
    if( undoable && history != nullptr ) history->beforePlugin( track, slot );
    if( auto* current = engine.processor( track, slot ) ) closeEditorFor( current );
    auto old = engine.setProcessor( track, slot, std::move( p ) );
    if( old != nullptr ) { host->forget( old.get() ); old.reset(); }
}

void StudioApp::closeEditorFor( juce::AudioProcessor* p )
{
    if( auto it = editors.find( p ); it != editors.end() ) editors.erase( it );
}

void StudioApp::showEditor( int track, int slot )
{
    auto* p = engine.processor( track, slot );
    if( p == nullptr ) return;
    if( auto it = editors.find( p ); it != editors.end() ) { it->second->setVisible( true ); it->second->toFront( true ); return; }
    const auto title = host->displayName( p ) + "  -  " + ( track == MasterTrack ? juce::String( "Master" ) : engine.trackName( track ) );
    auto w = std::make_unique<PluginWindow>( *p, title, [this, p] { juce::MessageManager::callAsync( [this, p] { closeEditorFor( p ); } ); } );
    editors[p] = std::move( w );
}

void StudioApp::removeTrack( int track, bool undoable )
{
    if( undoable && history != nullptr ) history->beforeTrackRemoved( track );
    if( auto* p = engine.processor( track, InstrumentSlot ) ) closeEditorFor( p );
    for( int s = 0; s < MaxInserts; ++s )
        if( auto* p = engine.processor( track, s ) ) closeEditorFor( p );
    for( auto& p : engine.removeTrack( track ) ) { host->forget( p.get() ); p.reset(); }
}

void StudioApp::defaultSends()
{
    for( int b = 0; b < NumReturns; ++b )
    {
        if( engine.processor( returnTrack( b ), 0 ) != nullptr ) continue;
        host->createInternal( "obfx", [this, b]( std::unique_ptr<juce::AudioProcessor> p, const juce::String& ) {
            if( auto* fx = dynamic_cast<ObFxProcessor*>( p.get() ) ) fx->makeSend( b == 0 );
            putPlugin( returnTrack( b ), 0, std::move( p ), false );
        } );
    }
}

// ---- live: MIDI clock and cue ---------------------------------------------------------------------

void StudioApp::setClockOut( const juce::String& portName )
{
    settings().setValue( "clockOut", portName );
    std::unique_ptr<juce::MidiOutput> port;
    for( const auto& d : juce::MidiOutput::getAvailableDevices() )
        if( portName.isNotEmpty() && d.name == portName ) port = juce::MidiOutput::openDevice( d.identifier );
    if( port != nullptr ) port->startBackgroundThread(); // timed sending
    {
        const juce::SpinLock::ScopedLockType sl( clockLock );
        std::swap( clockPort, port );
    }
    engine.setSendClock( clockPort != nullptr );
    if( portName.isNotEmpty() && clockPort == nullptr ) say( "MIDI clock: can't open " + portName );
}

void StudioApp::setClockIn( const juce::String& portName )
{
    settings().setValue( "clockIn", portName );
    const juce::ScopedLock sl( clockInLock );
    clockInPort = portName;
    tickCount = 0;
    followedBpm = 0;
}

void StudioApp::clockTick( double seconds )
{
    // tempo from the last 24 ticks (one beat)
    double bpm = 0;
    {
        const juce::ScopedLock sl( clockInLock );
        tickTimes[tickCount % 25] = seconds;
        ++tickCount;
        if( tickCount < 25 ) return;
        const double beat = seconds - tickTimes[tickCount % 25];
        if( beat <= 0.05 || beat > 3.0 ) return;
        bpm = std::round( 600.0 / beat ) / 10.0;
        if( std::abs( bpm - followedBpm ) < 0.25 ) return;
        followedBpm = bpm;
    }
    juce::MessageManager::callAsync( [this, bpm] {
        if( std::abs( engine.tempo() - bpm ) < 0.05 ) return;
        engine.setTempo( bpm );
    } );
}

void StudioApp::setCueOutput( int firstChannel )
{
    settings().setValue( "cueOut", firstChannel );
    engine.setCueOutput( firstChannel );
}

void StudioApp::setClickTo( int where )
{
    settings().setValue( "clickTo", where );
    engine.setClickTo( (obzstudio::StudioEngine::ClickTo)where );
}

// ---- time-stretching --------------------------------------------------------------------------------

void StudioApp::stretchNext()
{
    if( stretching.load() ) return;
    auto job = std::make_shared<obzstudio::StudioEngine::StretchJob>();
    if( !engine.nextStretchJob( *job ) ) return;
    stretching = true;
    const double sr = engine.sampleRate();
    stretchPool.addJob( [this, job, sr, alive = alive] {
        auto out = std::make_shared<juce::AudioBuffer<float>>();
        obzstudio::stretchLoop( job->source, *out, (int)job->outLength, sr );
        juce::MessageManager::callAsync( [this, job, out, alive] {
            if( !*alive ) return;
            engine.stretchDone( *job, std::move( *out ) );
            stretching = false;
            stretchNext(); // the next clip straight away
        } );
    } );
}

// ---- undo -----------------------------------------------------------------------------------------

void StudioApp::undo()
{
    if( !history->undo() ) say( "Nothing to undo" );
}

void StudioApp::redo()
{
    if( !history->redo() ) say( "Nothing to redo" );
}

// ---- autosave and getting work back after a crash -------------------------------------------------

juce::File StudioApp::autosaveFolder() const { return sessionfile::sessionsFolder().getChildFile( "_Autosave" ); }

void StudioApp::markRunning( bool running )
{
    const auto flag = autosaveFolder().getChildFile( "Running.txt" );
    if( running ) { autosaveFolder().createDirectory(); flag.replaceWithText( juce::Time::getCurrentTime().toISO8601( true ) ); }
    else flag.deleteFile();
}

void StudioApp::autosave()
{
    if( engine.numTracks() == 0 || engine.changed.load() == autosavedAt || engine.changed.load() == savedAt ) return;
    for( int t = 0; t < engine.numTracks(); ++t )
        for( int s = 0; s < NumScenes; ++s )
            if( engine.clip( t, s ).state == ClipState::Recording ) return; // next minute
    const int at = engine.changed.load();
    const auto folder = autosaveFolder();
    if( sessionfile::save( engine, *host, folder, clipBits(), &autoCache ).isEmpty() )
    {
        folder.getChildFile( "From.txt" ).replaceWithText( sessionFolder.getFullPathName() );
        autosavedAt = at;
    }
}

void StudioApp::startUp()
{
    const auto folder = autosaveFolder();
    const auto saved = folder.getChildFile( sessionfile::FileName );
    const bool crashed = folder.getChildFile( "Running.txt" ).existsAsFile();
    markRunning( true );

    const auto last = juce::File( settings().getValue( "lastSession" ) );
    auto openUsual = [this, last] {
        if( last.getChildFile( sessionfile::FileName ).existsAsFile() ) open( last );
        else newSession();
    };
    if( !crashed || !saved.existsAsFile() ) { openUsual(); return; }

    // the autosave is only worth offering if it is newer than what was saved by hand
    const auto from = juce::File( folder.getChildFile( "From.txt" ).loadFileAsString().trim() );
    const auto fromFile = from.getChildFile( sessionfile::FileName );
    if( fromFile.existsAsFile() && fromFile.getLastModificationTime() >= saved.getLastModificationTime() ) { openUsual(); return; }

    const auto when = saved.getLastModificationTime().toString( false, true, false );
    juce::AlertWindow::showAsync( juce::MessageBoxOptions()
                                      .withTitle( "Get your work back?" )
                                      .withMessage( "OB Studio didn't close properly last time. There is an autosave of \""
                                                    + ( from == juce::File() ? juce::String( "New session" ) : from.getFileName() )
                                                    + "\" from " + when + "." )
                                      .withButton( "Get it back" )
                                      .withButton( "No thanks" ),
                                  [this, openUsual]( int b ) {
                                      if( b == 1 ) recover();
                                      else openUsual();
                                  } );
}

void StudioApp::recover()
{
    const auto folder = autosaveFolder();
    const auto from = juce::File( folder.getChildFile( "From.txt" ).loadFileAsString().trim() );
    editors.clear();
    say( "Getting your work back..." );
    sessionfile::load( engine, *host, folder, [this, from]( const juce::String& problems ) {
        sessionFolder = from.isDirectory() ? from : juce::File();
        saveCache.clear();
        saveCacheFolder = juce::File();
        history->clear();
        savedAt = -1; // not saved yet: Save puts it back in its own folder
        say( problems.isEmpty() ? "Got it back. Press Save to keep it." : problems.upToFirstOccurrenceOf( "\n", false, false ) );
        if( onSessionChanged ) onSessionChanged();
    } );
    sessionFolder = juce::File();
    if( onSessionChanged ) onSessionChanged();
}

// ---- sessions -------------------------------------------------------------------------------------

void StudioApp::newSession()
{
    editors.clear();
    engine.stopTake();
    sessionfile::clear( engine, *host );
    sessionFolder = juce::File();
    engine.setTempo( 90.0 );
    const int a = engine.addTrack( TrackType::Audio, "Audio 1" );
    const int m = engine.addTrack( TrackType::Midi, "Keys" );
    juce::ignoreUnused( a );
    host->createInternal( "epiano", [this, m]( std::unique_ptr<juce::AudioProcessor> p, const juce::String& ) { putPlugin( m, InstrumentSlot, std::move( p ), false ); } );
    engine.selectTrack( m );
    defaultSends();
    history->clear();
    markSaved();
    if( onSessionChanged ) onSessionChanged();
}

juce::String StudioApp::save()
{
    if( sessionFolder == juce::File() ) return "Name the session first (Save as)";
    if( saveCacheFolder != sessionFolder ) { saveCache.clear(); saveCacheFolder = sessionFolder; }
    const auto err = sessionfile::save( engine, *host, sessionFolder, clipBits(), &saveCache );
    if( err.isEmpty() )
    {
        markSaved();
        settings().setValue( "lastSession", sessionFolder.getFullPathName() );
        settings().saveIfNeeded();
    }
    return err;
}

juce::String StudioApp::saveAs( const juce::String& name )
{
    const auto old = sessionFolder;
    sessionFolder = sessionfile::newSessionFolder( name );
    // takes recorded before the first save come along
    if( old == juce::File() )
    {
        const auto loose = sessionfile::sessionsFolder().getChildFile( "Takes" );
        if( loose.isDirectory() ) loose.copyDirectoryTo( sessionFolder.getChildFile( "Takes" ) );
    }
    else if( old.getChildFile( "Takes" ).isDirectory() ) old.getChildFile( "Takes" ).copyDirectoryTo( sessionFolder.getChildFile( "Takes" ) );
    const auto err = save();
    if( onSessionChanged ) onSessionChanged();
    return err;
}

void StudioApp::open( const juce::File& folder )
{
    editors.clear();
    engine.stopTake();
    say( "Opening " + folder.getFileName() + "..." );
    sessionfile::load( engine, *host, folder, [this, folder]( const juce::String& problems ) {
        sessionFolder = folder;
        settings().setValue( "lastSession", folder.getFullPathName() );
        if( !sessionfile::hasSends( folder ) ) defaultSends();
        history->clear();
        markSaved();
        say( problems.isEmpty() ? "Opened " + folder.getFileName() : problems.upToFirstOccurrenceOf( "\n", false, false ) );
        if( onSessionChanged ) onSessionChanged();
    } );
    sessionFolder = folder;
    if( onSessionChanged ) onSessionChanged();
}

juce::Array<juce::File> StudioApp::savedSessions() const
{
    juce::Array<juce::File> out;
    for( const auto& d : sessionfile::sessionsFolder().findChildFiles( juce::File::findDirectories, false ) )
        if( d.getChildFile( sessionfile::FileName ).existsAsFile() && !d.getFileName().startsWithChar( '_' ) ) out.add( d );
    std::sort( out.begin(), out.end(), []( const juce::File& a, const juce::File& b ) {
        return a.getChildFile( sessionfile::FileName ).getLastModificationTime() > b.getChildFile( sessionfile::FileName ).getLastModificationTime();
    } );
    return out;
}

// ---- takes ----------------------------------------------------------------------------------------

juce::File StudioApp::takesFolder() const
{
    return ( sessionFolder == juce::File() ? sessionfile::sessionsFolder() : sessionFolder ).getChildFile( "Takes" );
}

juce::File StudioApp::exportsFolder() const
{
    return ( sessionFolder == juce::File() ? sessionfile::sessionsFolder() : sessionFolder ).getChildFile( "Exports" );
}

juce::Array<juce::File> StudioApp::takes() const
{
    auto list = takesFolder().findChildFiles( juce::File::findFiles, false, "*.wav" );
    std::sort( list.begin(), list.end(), []( const juce::File& a, const juce::File& b ) { return a.getLastModificationTime() > b.getLastModificationTime(); } );
    return list;
}

void StudioApp::toggleTake()
{
    if( engine.isTakeRecording() )
    {
        engine.stopTake();
        lastTake = engine.currentTakeFile();
        say( "Take saved: " + lastTake.getFileNameWithoutExtension() + " (Export to make a WAV / MP3)" );
        return;
    }
    const auto f = takesFolder().getChildFile( "Take " + juce::Time::getCurrentTime().formatted( "%Y-%m-%d %H-%M-%S" ) + ".wav" );
    if( engine.startTake( f, recordStems() ) ) say( "Recording a take" + juce::String( recordStems() ? " (with stems)" : "" ) );
}
