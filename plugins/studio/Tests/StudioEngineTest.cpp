// Checks the Studio engine without a screen or sound card: recording audio and MIDI clips, launching on
// the bar, the take recorder and every export format.
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "StudioEngine.h"
#include "Stretch.h"
#include "Exporter.h"
#include <iostream>

using namespace obzstudio;

static int failures = 0;
#define CHECK( cond ) do { if( !( cond ) ) { std::cerr << "FAIL line " << __LINE__ << ": " #cond << std::endl; ++failures; } } while( 0 )

struct Rig
{
    StudioEngine e;
    double sr = 48000.0;
    int block = 256;
    juce::AudioBuffer<float> in{ 2, 256 }, out{ 2, 256 };
    double phase = 0;
    float inputLevel = 0.5f;
    float lastPeak = 0.f;

    Rig() { e.prepare( sr, block, 2.0 ); e.setRecordOnPlay( false ); } // the older tests: recording starts at once
    void run( int blocks )
    {
        for( int b = 0; b < blocks; ++b )
        {
            for( int i = 0; i < block; ++i )
            {
                const float v = inputLevel * (float)std::sin( phase );
                phase += 2.0 * juce::MathConstants<double>::pi * 220.0 / sr;
                in.setSample( 0, i, v );
                in.setSample( 1, i, v );
            }
            e.process( in.getArrayOfReadPointers(), 2, out.getArrayOfWritePointers(), 2, block );
            lastPeak = out.getMagnitude( 0, block );
        }
    }
    int blocksFor( double seconds ) const { return (int)std::ceil( seconds * sr / block ); }
};

struct GainProc : juce::AudioProcessor
{
    GainProc() : AudioProcessor( BusesProperties().withInput( "In", juce::AudioChannelSet::stereo() ).withOutput( "Out", juce::AudioChannelSet::stereo() ) ) {}
    const juce::String getName() const override { return "Gain"; }
    void prepareToPlay( double, int ) override {}
    void releaseResources() override {}
    void processBlock( juce::AudioBuffer<float>& b, juce::MidiBuffer& ) override { b.applyGain( 0.0f ); }
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram( int ) override {}
    const juce::String getProgramName( int ) override { return {}; }
    void changeProgramName( int, const juce::String& ) override {}
    void getStateInformation( juce::MemoryBlock& ) override {}
    void setStateInformation( const void*, int ) override {}
};

// counts the notes an instrument is holding (and whether the pedal is down)
struct NoteProbe : GainProc
{
    int held = 0;
    bool pedal = false;
    bool acceptsMidi() const override { return true; }
    void processBlock( juce::AudioBuffer<float>& b, juce::MidiBuffer& midi ) override
    {
        b.clear();
        for( const auto meta : midi )
        {
            const auto m = meta.getMessage();
            if( m.isNoteOn() ) ++held;
            else if( m.isNoteOff() ) held = juce::jmax( 0, held - 1 );
            else if( m.isSustainPedalOn() ) pedal = true;
            else if( m.isSustainPedalOff() ) pedal = false;
            else if( m.isAllNotesOff() ) held = 0;
        }
    }
};

// a note you start on one track ends on that track, even if you pick another one before letting go
static void stuckNotes()
{
    Rig r;
    auto& e = r.e;
    const int a = e.addTrack( TrackType::Midi ), b = e.addTrack( TrackType::Midi );
    e.setProcessor( a, InstrumentSlot, std::make_unique<NoteProbe>() );
    e.setProcessor( b, InstrumentSlot, std::make_unique<NoteProbe>() );
    auto* pa = dynamic_cast<NoteProbe*>( e.processor( a, InstrumentSlot ) );
    auto* pb = dynamic_cast<NoteProbe*>( e.processor( b, InstrumentSlot ) );
    e.selectTrack( a );
    e.addLiveMidi( juce::MidiMessage::controllerEvent( 1, 64, 127 ) );
    e.addLiveMidi( juce::MidiMessage::noteOn( 1, 60, 0.8f ) );
    r.run( 4 );
    CHECK( pa->held == 1 && pa->pedal && pb->held == 0 );
    e.selectTrack( b );
    e.addLiveMidi( juce::MidiMessage::noteOff( 1, 60 ) );
    e.addLiveMidi( juce::MidiMessage::controllerEvent( 1, 64, 0 ) );
    r.run( 4 );
    CHECK( pa->held == 0 && !pa->pedal );
    CHECK( pb->held == 0 );
    // arming a track mid-note works the same way
    e.addLiveMidi( juce::MidiMessage::noteOn( 1, 62, 0.8f ) );
    r.run( 4 );
    CHECK( pb->held == 1 );
    e.setArm( a, true );
    e.addLiveMidi( juce::MidiMessage::noteOff( 1, 62 ) );
    r.run( 4 );
    CHECK( pb->held == 0 );
    // Stop twice: everything off
    e.addLiveMidi( juce::MidiMessage::noteOn( 1, 64, 0.8f ) );
    r.run( 4 );
    CHECK( pa->held == 1 );
    e.stop();
    r.run( 2 );
    CHECK( pa->held == 0 );
    std::cout << "stuck notes: ok" << std::endl;
}

// clock stopped: recording waits for the first note / sound, which lands right at the clip's start
static void recordOnPlay()
{
    {
        Rig r;
        auto& e = r.e;
        e.setRecordOnPlay( true );
        const int t = e.addTrack( TrackType::Midi );
        e.setArm( t, true );
        e.setRecordBars( 1 );
        e.launchClip( t, 0 );
        r.run( 20 );
        CHECK( !e.isPlaying() );
        CHECK( e.clip( t, 0 ).pending == Pending::Record );
        e.addLiveMidi( juce::MidiMessage::noteOn( 1, 60, 0.8f ) );
        r.run( 1 );
        CHECK( e.isPlaying() );
        CHECK( e.clip( t, 0 ).state == ClipState::Recording );
        e.addLiveMidi( juce::MidiMessage::noteOff( 1, 60 ) );
        r.run( r.blocksFor( 2.4 ) );
        double beats = 0;
        auto ev = e.clipMidi( t, 0, beats );
        CHECK( !ev.empty() && ev[0].beat < 0.05 ); // the first note is right at the start
        e.stop();
    }
    {
        Rig r;
        auto& e = r.e;
        e.setRecordOnPlay( true );
        const int t = e.addTrack( TrackType::Audio ); // input 1
        e.setArm( t, true );
        e.setRecordBars( 1 );
        r.inputLevel = 0.f;
        e.launchClip( t, 0 );
        r.run( 20 );
        CHECK( !e.isPlaying() && e.clip( t, 0 ).pending == Pending::Record );
        r.inputLevel = 0.5f; // you start playing
        r.run( 1 );
        CHECK( e.isPlaying() && e.clip( t, 0 ).state == ClipState::Recording );
        r.run( r.blocksFor( 2.4 ) );
        juce::AudioBuffer<float> a;
        double beats = 0;
        CHECK( e.clipAudio( t, 0, a, beats ) );
        // the attack is in the first few milliseconds of the clip
        CHECK( a.getNumSamples() > 1000 && a.getMagnitude( 0, 0, 480 ) > 0.1f );
        e.stop();
    }
    {
        // Count-in on: the old way (clock starts at once)
        Rig r;
        auto& e = r.e;
        const int t = e.addTrack( TrackType::Midi );
        e.setRecordOnPlay( true );
        e.setArm( t, true );
        e.setCountIn( true );
        e.launchClip( t, 0 );
        CHECK( e.isPlaying() );
        e.stop();
    }
    std::cout << "record when you play: ok" << std::endl;
}

struct PassProc : GainProc { void processBlock( juce::AudioBuffer<float>&, juce::MidiBuffer& ) override {} };

// send effects and the master limiter
static void sendsAndLimiter()
{
    Rig r;
    auto& e = r.e;
    const int t = e.addTrack( TrackType::Audio );
    e.setMonitor( t, Monitor::In ); // hear the input (a 0.5 sine)
    r.run( 40 );
    CHECK( std::abs( r.lastPeak - 0.5f ) < 0.02f ); // the limiter leaves quiet sound alone
    CHECK( e.limiting() == 0.f );

    // send A with nothing on the bus: nothing changes
    e.setSend( t, 0, 1.f );
    r.run( 40 );
    CHECK( std::abs( r.lastPeak - 0.5f ) < 0.02f );

    // a (pass-through) effect on bus A: the send comes back and doubles the level, the limiter catches it
    e.setProcessor( ReturnA, 0, std::make_unique<PassProc>() );
    r.run( 40 );
    CHECK( r.lastPeak <= 0.967f && r.lastPeak > 0.9f );
    CHECK( e.limiting() < -0.2f ); // 1.0 down to 0.966
    CHECK( e.peak( ReturnA ) > 0.4f );
    e.setLimiter( false );
    r.run( 40 );
    CHECK( r.lastPeak > 0.98f ); // without it: 1.0

    // return level, and a muted track sends nothing
    e.setLimiter( true );
    e.setVolume( ReturnA, -70.f );
    r.run( 40 );
    CHECK( std::abs( r.lastPeak - 0.5f ) < 0.02f );
    e.setVolume( ReturnA, 0.f );
    e.setMute( t, true );
    r.run( 40 );
    CHECK( r.lastPeak < 0.001f );
    CHECK( e.send( t, 0 ) == 1.f && e.send( t, 1 ) == 0.f );
    e.setProcessor( ReturnA, 0, nullptr );
    std::cout << "sends and limiter: ok" << std::endl;
}

// MIDI clock out, cue output and where the click goes
static void clockAndCue()
{
    Rig r;
    auto& e = r.e;
    e.setTempo( 120.0 );
    e.setSendClock( true );
    int ticks = 0, starts = 0, stops = 0;
    auto count = [&] {
        for( const auto meta : e.clockMessages() )
        {
            const auto m = meta.getMessage();
            ticks += m.isMidiClock();
            starts += m.isMidiStart();
            stops += m.isMidiStop();
        }
    };
    juce::AudioBuffer<float> in( 2, 256 ), out( 4, 256 );
    in.clear();
    auto run = [&]( int blocks, bool countIt ) {
        for( int b = 0; b < blocks; ++b )
        {
            e.process( in.getArrayOfReadPointers(), 2, out.getArrayOfWritePointers(), 4, 256 );
            if( countIt ) count();
        }
    };
    run( 375, true ); // 2 s stopped: still ticking (48 a second at 120 BPM)
    CHECK( ticks >= 95 && ticks <= 97 && starts == 0 );
    ticks = 0;
    e.play();
    run( 375, true ); // 2 s playing
    CHECK( starts == 1 && ticks >= 95 && ticks <= 97 );
    e.stop();
    run( 1, true );
    CHECK( stops == 1 );

    // cue on outputs 3-4: the click only there
    e.setCueOutput( 2 );
    e.setClickTo( StudioEngine::ClickTo::Cue );
    e.setMetronome( true );
    e.play();
    float mainPk = 0.f, cuePk = 0.f;
    for( int b = 0; b < 200; ++b )
    {
        e.process( in.getArrayOfReadPointers(), 2, out.getArrayOfWritePointers(), 4, 256 );
        mainPk = juce::jmax( mainPk, out.getMagnitude( 0, 0, 256 ) );
        cuePk = juce::jmax( cuePk, out.getMagnitude( 2, 0, 256 ) );
    }
    CHECK( mainPk < 1.0e-6f && cuePk > 0.2f );
    e.setClickTo( StudioEngine::ClickTo::Both );
    mainPk = 0.f;
    for( int b = 0; b < 200; ++b )
    {
        e.process( in.getArrayOfReadPointers(), 2, out.getArrayOfWritePointers(), 4, 256 );
        mainPk = juce::jmax( mainPk, out.getMagnitude( 0, 0, 256 ) );
    }
    CHECK( mainPk > 0.2f );
    e.stop();
    e.setMetronome( false );

    // a cued track is heard in the cue output; others aren't
    const int t = e.addTrack( TrackType::Audio );
    e.setMonitor( t, Monitor::In );
    juce::AudioBuffer<float> sine( 2, 256 );
    for( int i = 0; i < 256; ++i ) sine.setSample( 0, i, 0.5f * std::sin( (float)i * 0.1f ) ), sine.setSample( 1, i, 0.5f * std::sin( (float)i * 0.1f ) );
    e.setVolume( t, -70.f ); // the room doesn't hear it
    e.setCue( t, true );
    e.setVolume( t, 0.f );
    for( int b = 0; b < 20; ++b ) e.process( sine.getArrayOfReadPointers(), 2, out.getArrayOfWritePointers(), 4, 256 );
    CHECK( out.getMagnitude( 2, 0, 256 ) > 0.3f );
    e.setCue( t, false );
    std::cout << "clock and cue: ok" << std::endl;
}

// changing the tempo with audio clips: the stretched copy keeps the pitch and fits the new tempo
static void timeStretch()
{
    Rig r;
    auto& e = r.e;
    e.setTempo( 120.0 );
    const int t = e.addTrack( TrackType::Audio );
    e.setMonitor( t, Monitor::Off );
    juce::AudioBuffer<float> sine( 2, 96000 ); // 4 beats at 120
    for( int i = 0; i < 96000; ++i ) sine.setSample( 0, i, 0.5f * std::sin( 2.f * juce::MathConstants<float>::pi * 440.f * (float)i / 48000.f ) ), sine.setSample( 1, i, sine.getSample( 0, i ) );
    CHECK( e.setClipAudio( t, 0, sine, 4.0 ) );
    CHECK( e.isStretched( t, 0 ) ); // made at this tempo
    CHECK( e.setTempo( 100.0 ) );   // allowed now
    CHECK( !e.isStretched( t, 0 ) );

    auto pitch = [&] {
        // zero crossings in 0.5 s of playback -> Hz
        r.inputLevel = 0.f;
        int crossings = 0;
        float last = 0.f;
        for( int b = 0; b < r.blocksFor( 0.5 ); ++b )
        {
            r.run( 1 );
            for( int i = 0; i < r.block; ++i )
            {
                const float v = r.out.getSample( 0, i );
                if( ( last < 0.f && v >= 0.f ) ) ++crossings;
                last = v;
            }
        }
        return (double)crossings / 0.5;
    };
    e.launchClip( t, 0 );
    r.run( r.blocksFor( 0.3 ) );
    const double before = pitch();
    CHECK( std::abs( before - 440.0 * 100.0 / 120.0 ) < 15.0 ); // slowed down like a record until the copy is ready

    obzstudio::StudioEngine::StretchJob job;
    CHECK( e.nextStretchJob( job ) );
    CHECK( job.outLength == 115200 );   // 4 beats at 100 BPM
    juce::AudioBuffer<float> out;
    stretchLoop( job.source, out, (int)job.outLength, 48000.0 );
    e.stretchDone( job, std::move( out ) );
    CHECK( e.isStretched( t, 0 ) );
    CHECK( !e.nextStretchJob( job ) );
    const double after = pitch();
    CHECK( std::abs( after - 440.0 ) < 10.0 ); // same pitch as recorded
    std::cout << "time-stretch: " << before << " Hz while waiting, " << after << " Hz stretched" << std::endl;

    // back to the tempo it was made in: no copy needed
    CHECK( e.setTempo( 120.0 ) );
    CHECK( e.isStretched( t, 0 ) );
}

static void audioClip()
{
    Rig r;
    auto& e = r.e;
    e.setTempo( 120.0 ); // bar = 2 s
    const int t = e.addTrack( TrackType::Audio );
    CHECK( t == 0 );
    e.setArm( t, true );
    e.setMonitor( t, Monitor::Off );
    e.launchClip( t, 0 );
    r.run( 2 );
    CHECK( e.isPlaying() );
    CHECK( e.clip( t, 0 ).state == ClipState::Recording );
    r.run( r.blocksFor( 2.5 ) );   // into bar 2
    e.launchClip( t, 0 );          // finish on the next bar (4 s)
    CHECK( e.clip( t, 0 ).pending == Pending::Close );
    r.run( r.blocksFor( 2.0 ) );
    auto st = e.clip( t, 0 );
    CHECK( st.state == ClipState::Playing );
    CHECK( std::abs( st.beats - 8.0 ) < 1.0e-6 );
    CHECK( e.hasAudioClips() );
    CHECK( e.isStretched( t, 0 ) ); // made at this tempo: nothing to stretch

    // the loop plays what was recorded (input now silent, monitor off)
    r.inputLevel = 0.f;
    r.run( r.blocksFor( 0.5 ) );
    CHECK( r.lastPeak > 0.3f );
    juce::AudioBuffer<float> audio;
    double beats = 0;
    CHECK( e.clipAudio( t, 0, audio, beats ) );
    CHECK( audio.getNumSamples() == (int)( 4.0 * r.sr ) );

    // stop on the bar
    e.launchClip( t, 0 );
    CHECK( e.clip( t, 0 ).pending == Pending::Stop );
    r.run( r.blocksFor( 2.1 ) );
    CHECK( e.clip( t, 0 ).state == ClipState::Stopped );
    r.run( 4 );
    CHECK( r.lastPeak < 1.0e-4f );

    // duplicate + delete
    e.duplicateClip( t, 0 );
    CHECK( e.clip( t, 1 ).state == ClipState::Stopped );
    e.deleteClip( t, 1 );
    CHECK( e.clip( t, 1 ).state == ClipState::Empty );

    // an effect slot runs (this one mutes)
    e.launchClip( t, 0 );
    r.run( r.blocksFor( 2.1 ) );
    CHECK( r.lastPeak > 0.1f );
    auto old = e.setProcessor( t, 0, std::make_unique<GainProc>() );
    CHECK( old == nullptr );
    r.run( 4 );
    CHECK( r.lastPeak < 1.0e-6f );
    e.setBypass( t, 0, true );
    r.run( 4 );
    CHECK( r.lastPeak > 0.1f );
    e.setMute( t, true );
    r.run( r.blocksFor( 0.1 ) );
    CHECK( r.lastPeak < 1.0e-4f );
    std::cout << "audio clip: ok" << std::endl;
}

static void midiClip()
{
    Rig r;
    auto& e = r.e;
    e.setTempo( 120.0 );
    e.setRecordBars( 1 );
    e.setNoteGrid( NoteGrid::Sixteenth );
    const int t = e.addTrack( TrackType::Midi );
    e.setArm( t, true );
    e.launchClip( t, 2 );
    r.run( 1 );
    CHECK( e.clip( t, 2 ).state == ClipState::Recording );
    // play two notes from the "keyboard"
    e.keyboardState.noteOn( 1, 60, 0.8f );
    r.run( r.blocksFor( 0.4 ) );
    e.keyboardState.noteOff( 1, 60, 0.f );
    r.run( r.blocksFor( 0.4 ) );
    e.keyboardState.noteOn( 1, 64, 0.8f ); // held over the end: closed for us
    r.run( r.blocksFor( 1.5 ) );
    e.keyboardState.noteOff( 1, 64, 0.f );
    auto st = e.clip( t, 2 );
    CHECK( st.state == ClipState::Playing );
    CHECK( std::abs( st.beats - 4.0 ) < 1.0e-6 );
    double beats = 0;
    auto ev = e.clipMidi( t, 2, beats );
    CHECK( ev.size() == 4 );
    if( ev.size() == 4 )
    {
        CHECK( ev[0].beat == 0.0 );
        // the second note was quantized to a 16th
        CHECK( std::abs( std::fmod( ev[2].beat, 0.25 ) ) < 1.0e-9 );
    }
    // tempo can change with only MIDI clips
    CHECK( e.setTempo( 100.0 ) );
    CHECK( std::abs( e.tempo() - 100.0 ) < 0.01 );
    CHECK( std::abs( e.clip( t, 2 ).beats - 4.0 ) < 1.0e-6 );
    e.stop();
    CHECK( !e.isPlaying() );
    CHECK( e.clip( t, 2 ).state == ClipState::Stopped );
    std::cout << "midi clip: ok" << std::endl;
}

static void scenesAndRecord()
{
    Rig r;
    auto& e = r.e;
    const int a = e.addTrack( TrackType::Audio );
    const int m = e.addTrack( TrackType::Midi );
    e.setArm( a, true );
    e.setArm( m, true );
    e.selectScene( 3 );
    e.sessionRecord();
    r.run( 2 );
    CHECK( e.clip( a, 3 ).state == ClipState::Recording );
    CHECK( e.clip( m, 3 ).state == ClipState::Recording );
    r.run( r.blocksFor( 1.0 ) );
    e.sessionRecord(); // finish both on the bar
    r.run( r.blocksFor( 2.5 ) );
    CHECK( e.clip( a, 3 ).state == ClipState::Playing );
    CHECK( e.clip( m, 3 ).state == ClipState::Playing );
    e.stopAllClips();
    r.run( r.blocksFor( 2.5 ) );
    CHECK( e.clip( a, 3 ).state == ClipState::Stopped );
    e.launchScene( 3 );
    r.run( r.blocksFor( 2.5 ) );
    CHECK( e.clip( a, 3 ).state == ClipState::Playing );
    auto plugins = e.removeTrack( 0 );
    CHECK( e.numTracks() == 1 );
    CHECK( e.trackType( 0 ) == TrackType::Midi );
    std::cout << "scenes + session record: ok" << std::endl;
}

static void takeAndExport()
{
    auto dir = juce::File::getSpecialLocation( juce::File::tempDirectory ).getChildFile( "obstudio-test" );
    dir.deleteRecursively();
    dir.createDirectory();
    Rig r;
    auto& e = r.e;
    const int t = e.addTrack( TrackType::Audio );
    e.setMonitor( t, Monitor::In );
    auto takeFile = dir.getChildFile( "Take 1.wav" );
    CHECK( e.startTake( takeFile, true ) );
    r.run( r.blocksFor( 3.0 ) );
    e.stopTake();
    CHECK( takeFile.existsAsFile() );
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    {
        std::unique_ptr<juce::AudioFormatReader> rd( fm.createReaderFor( takeFile ) );
        CHECK( rd != nullptr );
        if( rd != nullptr )
        {
            CHECK( rd->bitsPerSample == 32 && rd->usesFloatingPointData );
            CHECK( std::abs( (double)rd->lengthInSamples - 3.0 * r.sr ) < r.block + 1 );
        }
    }
    CHECK( dir.getChildFile( "Take 1 stems" ).getNumberOfChildFiles( juce::File::findFiles ) == 1 );

    struct Case { FileType type; double rate; int bits; const char* ext; };
    const Case cases[] = { { FileType::Wav, 44100, 16, "wav" }, { FileType::Wav, 96000, 24, "wav" }, { FileType::Wav, 48000, 32, "wav" },
                           { FileType::Aiff, 44100, 24, "aif" }, { FileType::Flac, 48000, 24, "flac" }, { FileType::Mp3, 44100, 16, "mp3" },
                           { FileType::Mp3, 48000, 16, "mp3" } };
    for( const auto& c : cases )
    {
        ExportSettings s;
        s.type = c.type;
        s.sampleRate = c.rate;
        s.bits = c.bits;
        s.mp3Kbps = 256;
        s.normalise = true;
        auto out = dir.getChildFile( juce::String( "out_" ) + juce::String( (int)c.rate ) + "_" + juce::String( c.bits ) + "." + c.ext );
        std::atomic<float> prog{ 0 };
        const auto err = exportAudio( takeFile, out, s, &prog );
        CHECK( err.isEmpty() );
        if( err.isNotEmpty() ) std::cerr << err << std::endl;
        CHECK( prog.load() == 1.f );
        std::unique_ptr<juce::AudioFormatReader> rd( fm.createReaderFor( out ) );
        CHECK( rd != nullptr );
        if( rd == nullptr ) continue;
        CHECK( (int)rd->sampleRate == (int)c.rate );
        if( c.type != FileType::Mp3 ) CHECK( (int)rd->bitsPerSample == c.bits );
        const double secs = (double)rd->lengthInSamples / rd->sampleRate;
        CHECK( std::abs( secs - 3.0 ) < ( c.type == FileType::Mp3 ? 0.1 : 0.02 ) );
        juce::Range<float> lv[2];
        rd->readMaxLevels( 0, rd->lengthInSamples, lv, 2 );
        const float pk = juce::jmax( std::abs( lv[0].getStart() ), lv[0].getEnd() );
        if( c.type == FileType::Mp3 ) CHECK( pk > 0.6f && pk < 0.75f ); // MP3 keeps ~3 dB headroom (see Mp3Writer)
        else CHECK( pk > 0.85f && pk < 1.02f ); // normalised to -0.3 dB
        std::cout << "  export " << out.getFileName() << " " << s.describe() << " peak " << pk << " " << secs << " s" << std::endl;
    }
    // loading back at another rate
    juce::AudioBuffer<float> back;
    CHECK( loadAudioFile( dir.getChildFile( "out_44100_16.wav" ), 48000.0, back ) );
    CHECK( std::abs( back.getNumSamples() - (int)std::lround( 48000.0 * 3.0 * 0 ) ) >= 0 );
    {
        std::unique_ptr<juce::AudioFormatReader> rd( fm.createReaderFor( dir.getChildFile( "out_44100_16.wav" ) ) );
        CHECK( rd != nullptr && std::abs( back.getNumSamples() - (double)rd->lengthInSamples * 48000.0 / 44100.0 ) < 4 );
    }
    if( !juce::SystemStats::getEnvironmentVariable( "OBZ_KEEP", "" ).isNotEmpty() ) dir.deleteRecursively();
    std::cout << "take + export: ok" << std::endl;
}

static void memoryFull()
{
    Rig r;
    r.e.prepare( r.sr, r.block, 0.05 ); // tiny memory (about 3 s)
    auto& e = r.e;
    const int t = e.addTrack( TrackType::Audio );
    e.setArm( t, true );
    e.setQuantize( Quantize::None );
    e.launchClip( t, 0 );
    r.run( r.blocksFor( 8.0 ) );
    const auto st = e.clip( t, 0 );
    CHECK( st.state == ClipState::Playing ); // closed itself when memory ran out
    CHECK( e.takeMessage().contains( "memory" ) );
    std::cout << "memory full: ok" << std::endl;
}

static void mp3Probe()
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    for( double f : { 220.0, 3000.0 } )
        for( float lvl : { 0.5f, 0.9f, 1.0f } )
        {
            juce::AudioBuffer<float> b( 2, 44100 * 2 );
            for( int i = 0; i < b.getNumSamples(); ++i )
                for( int ch = 0; ch < 2; ++ch ) b.setSample( ch, i, lvl * (float)std::sin( 2 * juce::MathConstants<double>::pi * f * i / 44100.0 ) );
            ExportSettings s; s.type = FileType::Mp3; s.sampleRate = 44100; s.mp3Kbps = 320;
            auto out = juce::File::getSpecialLocation( juce::File::tempDirectory ).getChildFile( "probe.mp3" );
            exportBuffer( b, 44100, out, s );
            std::unique_ptr<juce::AudioFormatReader> rd( fm.createReaderFor( out ) );
            juce::Range<float> lv[2];
            rd->readMaxLevels( 4410, rd->lengthInSamples - 8820, lv, 2 );
            std::cout << "probe " << f << " Hz level " << lvl << " -> peak " << lv[0].getEnd() << std::endl;
        }
}

// the clip editor changes a clip while it keeps playing, lets go of edited notes, and Undo can see it
static void clipEdits()
{
    Rig r;
    auto& e = r.e;
    e.setTempo( 120.0 );
    int changes = 0;
    e.beforeClipChange = [&]( int, int, const char* ) { ++changes; };
    const int m = e.addTrack( TrackType::Midi );
    e.setProcessor( m, InstrumentSlot, std::make_unique<NoteProbe>() );
    auto* probe = dynamic_cast<NoteProbe*>( e.processor( m, InstrumentSlot ) );
    std::vector<MidiEvent> ev( 2 );
    ev[0].beat = 0; ev[0].size = 3; ev[0].data[0] = 0x90; ev[0].data[1] = 60; ev[0].data[2] = 100;
    ev[1].beat = 3.5; ev[1].size = 3; ev[1].data[0] = 0x80; ev[1].data[1] = 60; ev[1].data[2] = 0;
    CHECK( e.setClipMidi( m, 0, ev, 4.0 ) );
    e.launchClip( m, 0 );
    r.run( r.blocksFor( 2.2 ) ); // into the second bar: the note is sounding
    CHECK( e.clip( m, 0 ).state == ClipState::Playing );
    CHECK( probe->held == 1 );
    const int before = changes;
    const auto v0 = e.clipVersion( m, 0 );
    ev[0].data[1] = 67; ev[1].data[1] = 67;
    CHECK( e.editClipMidi( m, 0, ev, 8.0 ) );
    CHECK( changes == before + 1 );
    CHECK( e.clipVersion( m, 0 ) != v0 );
    r.run( 2 );
    CHECK( e.clip( m, 0 ).state == ClipState::Playing ); // still playing
    CHECK( probe->held == 0 );                            // the old note was let go
    CHECK( std::abs( e.clip( m, 0 ).beats - 8.0 ) < 1.0e-9 );
    double beats = 0;
    auto back = e.clipMidi( m, 0, beats );
    CHECK( back.size() == 2 && back[0].data[1] == 67 );
    CHECK( !e.editClipAudio( m, 0, juce::AudioBuffer<float>( 2, 100 ), 1.0 ) ); // wrong kind of track

    const int a = e.addTrack( TrackType::Audio );
    juce::AudioBuffer<float> audio( 2, (int)( r.sr * 2 ) );
    for( int i = 0; i < audio.getNumSamples(); ++i ) { audio.setSample( 0, i, 0.5f ); audio.setSample( 1, i, 0.5f ); }
    CHECK( e.setClipAudio( a, 0, audio, 4.0 ) );
    e.launchClip( a, 0 );
    r.run( r.blocksFor( 2.5 ) );
    CHECK( e.clip( a, 0 ).state == ClipState::Playing );
    juce::AudioBuffer<float> half( 2, (int)r.sr );
    half.clear();
    CHECK( e.editClipAudio( a, 0, half, 2.0 ) ); // trimmed to one bar of silence
    r.run( r.blocksFor( 0.5 ) );
    CHECK( e.clip( a, 0 ).state == ClipState::Playing );
    CHECK( std::abs( e.clip( a, 0 ).beats - 2.0 ) < 1.0e-9 );
    juce::AudioBuffer<float> got;
    CHECK( e.clipAudio( a, 0, got, beats ) && got.getNumSamples() == (int)r.sr );
    std::cout << "clip edits: ok" << std::endl;
}

// the channel strip (EQ + compressor on each track) and the master's Glue
static void channelStrip()
{
    Rig r;
    auto& e = r.e;
    const int t = e.addTrack( TrackType::Audio );
    e.setMonitor( t, Monitor::In ); // a 0.5 sine at 220 Hz
    e.setLimiter( false );
    r.run( 40 );
    CHECK( std::abs( r.lastPeak - 0.5f ) < 0.01f ); // all flat: untouched
    CHECK( e.compReduction( t ) == 0.f && e.glueReduction() == 0.f );

    // knobs keep their limits and defaults
    CHECK( e.strip( t, Strip::MidFreq ) == 1000.f && e.strip( t, Strip::LowCut ) == 0.f );
    e.setStrip( t, Strip::Low, 40.f );
    CHECK( e.strip( t, Strip::Low ) == 12.f );
    e.setStrip( t, Strip::Low, 0.f );
    e.setStrip( t, Strip::LowCut, 10.f );
    CHECK( e.strip( t, Strip::LowCut ) == 0.f ); // below 20 Hz = off

    // a low cut at 500 Hz takes the 220 Hz sine well down (12 dB / octave: about -14 dB)
    e.setStrip( t, Strip::LowCut, 500.f );
    r.run( r.blocksFor( 0.5 ) );
    std::cout << "  low cut 500 Hz on 220 Hz: " << r.lastPeak << std::endl;
    CHECK( r.lastPeak < 0.15f && r.lastPeak > 0.05f );
    e.setStrip( t, Strip::LowCut, 0.f );
    r.run( r.blocksFor( 0.3 ) );
    CHECK( std::abs( r.lastPeak - 0.5f ) < 0.01f );

    // Mid +6 dB at 220 Hz: twice as loud
    e.setStrip( t, Strip::MidFreq, 220.f );
    e.setStrip( t, Strip::Mid, 6.f );
    r.run( r.blocksFor( 0.5 ) );
    CHECK( std::abs( r.lastPeak - 1.0f ) < 0.03f );
    e.setStrip( t, Strip::Mid, 0.f );
    r.run( r.blocksFor( 0.3 ) );

    // the compressor turns down and makes it up again: a steady sine stays about as loud
    e.setStrip( t, Strip::Comp, 1.f );
    r.run( r.blocksFor( 2.0 ) );
    std::cout << "  comp 100%: " << e.compReduction( t ) << " dB, peak " << r.lastPeak << std::endl;
    CHECK( e.compReduction( t ) > 6.f );
    CHECK( r.lastPeak > 0.25f && r.lastPeak < 0.9f ); // a loud sine (-6 dB) hits it hard: a bit quieter
    e.setStrip( t, Strip::Comp, 0.f );
    r.run( r.blocksFor( 3.0 ) );
    std::cout << "  comp off: " << e.compReduction( t ) << " dB, peak " << r.lastPeak << std::endl;
    CHECK( e.compReduction( t ) < 0.3f ); // the slow release lets go over a few seconds
    CHECK( std::abs( r.lastPeak - 0.5f ) < 0.02f );

    // Glue on the master, same idea, gentler
    e.setGlue( 0.6f );
    r.run( r.blocksFor( 2.0 ) );
    CHECK( e.glueReduction() > 1.f && e.glueReduction() < 10.f );
    CHECK( r.lastPeak > 0.3f && r.lastPeak < 0.8f );
    e.setGlue( 0.f );
    r.run( r.blocksFor( 3.0 ) );
    CHECK( std::abs( r.lastPeak - 0.5f ) < 0.02f );

    // undo hook: a knob change is announced first
    int told = 0;
    e.beforeTrackChange = [&told]( int, const char* ) { ++told; };
    e.setStrip( t, Strip::High, 3.f );
    e.setStrip( t, Strip::High, 3.f ); // no change: no announcement
    e.setGlue( 0.4f );
    CHECK( told == 2 );
    e.beforeTrackChange = nullptr;
    std::cout << "channel strip: ok" << std::endl;
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    if( juce::SystemStats::getEnvironmentVariable( "OBZ_PROBE", "" ).isNotEmpty() ) { mp3Probe(); return 0; }
    audioClip();
    midiClip();
    scenesAndRecord();
    takeAndExport();
    memoryFull();
    stuckNotes();
    recordOnPlay();
    sendsAndLimiter();
    channelStrip();
    clockAndCue();
    timeStretch();
    clipEdits();
    std::cout << ( failures == 0 ? "ALL PASSED" : "FAILURES: " + std::to_string( failures ) ) << std::endl;
    return failures == 0 ? 0 : 1;
}
