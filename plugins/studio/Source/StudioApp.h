// OpenBeatz Studio: everything the app owns besides its screen. The audio device (your interface),
// the engine, the plugin host, the session on disk, the take recorder and your MIDI controllers
// (Akai APC40 MK2, Arturia KeyLab Essential mk3 and Akai MPK Mini Plus transport buttons,
// any keyboard for notes).
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "StudioEngine.h"
#include "PluginHost.h"
#include "KeyLab.h"
#include "Apc40.h"
#include "History.h"

class StudioApp : private juce::AudioIODeviceCallback, private juce::MidiInputCallback, private juce::Timer,
                  private juce::ChangeListener
{
public:
    StudioApp();
    ~StudioApp() override;

    juce::PropertiesFile& settings() const { return *props.getUserSettings(); }
    juce::AudioDeviceManager devices;
    obzstudio::StudioEngine engine;
    std::unique_ptr<PluginHost> host;

    // ---- the session ----
    juce::File sessionFolder;           // empty until the first save
    juce::String sessionName() const { return sessionFolder == juce::File() ? juce::String( "New session" ) : sessionFolder.getFileName(); }
    bool isDirty() const { return engine.changed.load() != savedAt; }
    void newSession();                  // two tracks to start: an audio track and a MIDI track with OB EPiano
    juce::String save();                // to sessionFolder (call saveAs first if it's empty)
    juce::String saveAs( const juce::String& name );
    void open( const juce::File& folder );
    juce::Array<juce::File> savedSessions() const; // newest first

    // ---- plugins on tracks ----
    void putPlugin( int track, int slot, std::unique_ptr<juce::AudioProcessor> p, bool undoable = true ); // replaces / removes (nullptr)
    void showEditor( int track, int slot );
    void closeEditorFor( juce::AudioProcessor* p );
    void removeTrack( int track, bool undoable = true );
    void defaultSends();                // OB FX reverb on send A, OB FX delay on send B (if those buses are empty)
    std::unique_ptr<History> history;   // Undo / Redo
    void undo();
    void redo();

    // ---- autosave: every minute while there are changes, to Documents/OB Studio/_Autosave ----
    void autosave();
    juce::File autosaveFolder() const;
    void markRunning( bool running ); // a "running" note: still there at the next start = Studio didn't quit properly

    // ---- live: MIDI clock and cue ----
    void setClockOut( const juce::String& portName );  // empty = off
    void setClockIn( const juce::String& portName );   // follow tempo + start / stop from this port; empty = off
    juce::String clockOutName() const { return settings().getValue( "clockOut" ); }
    juce::String clockInName() const { return settings().getValue( "clockIn" ); }
    void setCueOutput( int firstChannel );             // -1 = none
    void setClickTo( int where );                       // 0 main, 1 cue, 2 both

    // ---- take recorder ----
    void toggleTake();
    bool recordStems() const { return settings().getBoolValue( "stems", false ); }
    juce::File takesFolder() const;
    juce::File exportsFolder() const;
    juce::Array<juce::File> takes() const;       // newest first
    juce::File lastTake;

    // ---- settings ----
    int clipBits() const { return settings().getIntValue( "clipBits", 24 ); }
    double memoryMinutes() const { return settings().getDoubleValue( "memoryMinutes", defaultMinutes() ); }
    static double defaultMinutes();

    // ---- status line ----
    void say( const juce::String& s ) { status = s; statusTime = juce::Time::getMillisecondCounter(); ++statusSeq; }
    juce::String status;
    juce::uint32 statusTime = 0;
    int statusSeq = 0;
    std::function<void()> onSessionChanged; // the screen rebuilds
    std::function<void()> onSceneOrTrackPicked;

    float cpu() const { return (float)devices.getCpuUsage(); }
    int numInputs() const;
    juce::StringArray inputNames() const;

    KeyLabLink keyLab;
    Apc40 apc{ engine };

private:
    void audioDeviceIOCallbackWithContext( const float* const* in, int numIn, float* const* out, int numOut, int n,
                                           const juce::AudioIODeviceCallbackContext& ) override;
    void audioDeviceAboutToStart( juce::AudioIODevice* d ) override;
    void audioDeviceStopped() override {}
    void handleIncomingMidiMessage( juce::MidiInput* source, const juce::MidiMessage& m ) override;
    void timerCallback() override;
    void changeListenerCallback( juce::ChangeBroadcaster* ) override; // an interface was plugged in / out
    static juce::StringArray interfaceNames( juce::AudioDeviceManager& d );
    juce::StringArray knownInterfaces;  // audio devices with inputs we have seen
    void openAllMidiInputs();
    void connectApc();
    static void midiLog( const juce::String& line );
    void controller( int action );   // message thread
    void showOnKeyLab();
    void markSaved() { savedAt = engine.changed.load(); }
    void startUp();             // open the last session, or offer the autosave after a crash
    void recover();
    std::map<juce::String, juce::uint32> saveCache, autoCache; // audio files already written (skip if unchanged)
    juce::File saveCacheFolder;
    // MIDI clock
    std::unique_ptr<juce::MidiOutput> clockPort;
    juce::SpinLock clockLock;
    juce::String clockInPort;                  // read on the MIDI thread
    juce::CriticalSection clockInLock;
    double tickTimes[25] = {};
    int tickCount = 0;
    double followedBpm = 0;
    void clockTick( double seconds );         // MIDI thread
    // time-stretching audio clips in the background
    juce::ThreadPool stretchPool{ 1 };
    std::atomic<bool> stretching{ false };
    std::shared_ptr<bool> alive = std::make_shared<bool>( true );
    void stretchNext();
    int autosavedAt = 0;

    mutable juce::ApplicationProperties props;
    int savedAt = 0;
    std::map<juce::AudioProcessor*, std::unique_ptr<juce::DocumentWindow>> editors;
    juce::String lastKeyLabText;
    int tick = 0;
    std::unique_ptr<juce::MidiOutput> apcOut;
    juce::String apcOutId;
    juce::CriticalSection midiLogLock;
    juce::StringArray portsSeen;
};
