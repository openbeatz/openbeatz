// OpenBeatz Studio engine: the heart of the recording app, with no screen (so it can be tested alone).
//
// A clip grid:
//   - Tracks (up to 16), each Audio or MIDI. Audio tracks record an input of your audio interface
//     (guitar, keys, vocals ...); MIDI tracks record notes and play them on the track's instrument.
//   - Each track has 8 clip slots (rows = scenes). A clip loops; one clip per track plays at a time.
//     Clips start, stop and finish recording on the next bar (or beat, 2 or 4 bars, or right away).
//   - Each track runs an instrument (MIDI tracks) and up to 4 effects: OpenBeatz instruments or any
//     AUv3 / AU / VST3 plugin. The master has 4 effect slots too.
//   - Volume, pan, mute, solo, arm, input monitoring, meters, metronome and count-in.
//   - A channel strip on every track (Low Cut, Low / Mid / High EQ, a one-knob compressor; after the
//     effects, before the fader) and a one-knob Glue compressor on the master (before the limiter).
//   - The take recorder writes everything you hear (and, if you like, each track on its own) to
//     32-bit float WAV files while you play; the exporter then makes WAV / AIFF / FLAC / MP3 files at
//     the sample rate and bit depth you choose.
//
// Threads: every public call is made from the message thread (or any thread) and takes the engine's
// lock for a moment; process() runs on the audio thread holding the same lock (like JUCE's own
// AudioProcessorPlayer). Plugins are created and prepared outside the lock and swapped in under it.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_devices/juce_audio_devices.h>
#include "../../common/OBZChannel.h"
#include <array>
#include <bitset>
#include <limits>
#include <atomic>
#include <memory>
#include <vector>

namespace obzstudio
{
constexpr int MaxTracks = 16, NumScenes = 8, MaxInserts = 4;
constexpr int InstrumentSlot = -1;   // slot index of a track's instrument (inserts are 0..MaxInserts-1)
constexpr int MasterTrack = -1;      // track index of the master bus (effects only)
// Send effects: two shared buses every track can send to (reverb and delay to start with). Their
// effects live in slots 0..MaxInserts-1 of these "tracks"; volume() / setVolume() set their return level.
constexpr int NumReturns = 2, ReturnA = -2, ReturnB = -3;
inline int returnTrack( int bus ) { return -2 - bus; }
inline int returnIndex( int track ) { return track <= ReturnA && track > ReturnA - NumReturns ? -2 - track : -1; }

enum class TrackType { Audio, Midi };
enum class ClipState { Empty, Recording, Playing, Stopped };
enum class Pending { None, Record, Close, Play, Stop };
enum class Monitor { Auto, In, Off };          // Auto: hear the input while the track is armed
enum class Quantize { None, Beat, Bar, TwoBars, FourBars };
enum class NoteGrid { Off, Eighth, Sixteenth, ThirtySecond }; // MIDI record quantize
// The channel strip's knobs (see obz::ChannelEQ / obz::Compressor in common/OBZChannel.h)
enum class Strip { LowCut, Low, Mid, MidFreq, High, Comp };
// LowCut: Hz, 0 = off (else 20..500). Low/Mid/High: dB -12..12. MidFreq: Hz 200..5000. Comp: 0..1.

// Audio input of a track: -1 = none; 0..63 = one input (mono, heard in the middle);
// StereoBase + n = inputs n and n + 1 as a stereo pair.
constexpr int NoInput = -1, StereoBase = 1000;

struct ClipStatus
{
    ClipState state = ClipState::Empty;
    Pending pending = Pending::None;
    bool midi = false, overdub = false;
    double beats = 0;      // length in beats (MIDI and audio recorded here); 0 while recording
    float progress = 0.f;  // where playback / recording is, 0-1
};

struct MidiEvent { double beat = 0; juce::uint8 data[3]{}; juce::uint8 size = 0; };

class StudioEngine : public juce::AudioPlayHead
{
public:
    StudioEngine();
    ~StudioEngine() override;

    // poolMinutes: recording memory for all audio clips together (stereo, at the device's rate).
    void prepare( double sampleRate, int maxBlockSize, double poolMinutes = 20.0 );
    void release();
    double sampleRate() const { return sr; }
    int blockSize() const { return maxBlock; }

    // ---- tracks ----
    int numTracks() const { return trackCount.load(); }
    int addTrack( TrackType type, const juce::String& name = {} );   // returns its index or -1 (full)
    std::vector<std::unique_ptr<juce::AudioProcessor>> removeTrack( int t ); // returns its plugins: delete on the message thread
    void moveTrack( int from, int to );
    TrackType trackType( int t ) const;
    juce::String trackName( int t ) const;
    void setTrackName( int t, const juce::String& n );
    juce::Colour trackColour( int t ) const;
    void setTrackColour( int t, juce::Colour c );
    void setVolume( int t, float dB );    // -70 (= off) .. +6; MasterTrack for the master
    float volume( int t ) const;
    void setSend( int t, int bus, float level ); // 0 .. 1, after the fader
    float send( int t, int bus ) const;
    void setLimiter( bool on ) { limiterOn = on; bump(); } // master limiter: nothing goes over -0.3 dB
    bool limiter() const { return limiterOn.load(); }
    float limiting() const { return limitDb.load(); }    // how much it is turning down now (dB, 0 = nothing)
    // ---- channel strip (EQ + compressor on each track) and the master's Glue ----
    void setStrip( int t, Strip knob, float value );
    float strip( int t, Strip knob ) const;
    obz::ChannelEQ::Settings eqSettings( int t ) const;
    float compReduction( int t ) const;   // dB the track's compressor is turning down now (0 = nothing)
    void setGlue( float amount );         // 0 (off) .. 1
    float glue() const { return glueAmt.load(); }
    float glueReduction() const { return glueDb.load(); }
    // ---- live ----
    // MIDI clock out: 24 ticks a beat (always, so drum machines show the tempo) plus Start / Stop.
    // After each process() the app sends clockMessages() to the picked MIDI output.
    void setSendClock( bool on ) { sendClock = on; }
    bool sendsClock() const { return sendClock.load(); }
    const juce::MidiBuffer& clockMessages() const { return clockOut; }
    // Cue (headphones): a second pair of outputs of your interface. Tracks you cue are heard there
    // (or the whole mix when none is cued); the click can go only there.
    enum class ClickTo { Main, Cue, Both };
    void setCueOutput( int firstChannel ) { cueBase = firstChannel; bump(); } // -1 = none, else 2 = outputs 3-4 ...
    int cueOutput() const { return cueBase.load(); }
    void setClickTo( ClickTo c ) { clickTo = (int)c; }
    ClickTo clickGoesTo() const { return (ClickTo)clickTo.load(); }
    void setCue( int t, bool on );
    bool cue( int t ) const;

    void setPan( int t, float pan );      // -1 .. 1
    float pan( int t ) const;
    void setMute( int t, bool m );
    bool mute( int t ) const;
    void setSolo( int t, bool s );
    bool solo( int t ) const;
    void setArm( int t, bool a );
    bool arm( int t ) const;
    void setInput( int t, int input );    // see NoInput / StereoBase
    int input( int t ) const;
    void setMonitor( int t, Monitor m );
    Monitor monitor( int t ) const;
    float peak( int t ) const;            // meter, 0..1+ (decays); MasterTrack for the master
    void selectTrack( int t );            // MIDI from your keyboard goes to armed MIDI tracks, or else to this one
    int selectedTrack() const { return selected.load(); }
    void selectScene( int s ) { selectedScene = juce::jlimit( 0, NumScenes - 1, s ); bump(); }
    int selectedSceneIndex() const { return selectedScene.load(); }

    // ---- instruments and effects (message thread) ----
    // Puts p into a slot (InstrumentSlot or 0..MaxInserts-1; track may be MasterTrack for effects).
    // p is prepared here. Returns what was there before (delete it on the message thread). nullptr empties.
    std::unique_ptr<juce::AudioProcessor> setProcessor( int track, int slot, std::unique_ptr<juce::AudioProcessor> p );
    juce::AudioProcessor* processor( int track, int slot ) const;
    void setBypass( int track, int slot, bool b );
    bool bypass( int track, int slot ) const;

    // ---- clips ----
    ClipStatus clip( int t, int s ) const;
    void launchClip( int t, int s );      // play / stop / record / finish recording, like tapping a slot on screen
    void launchScene( int s );
    void stopTrack( int t );
    void stopAllClips();
    void sessionRecord();                 // the big Rec: armed tracks record into the picked scene, or overdub MIDI
    void deleteClip( int t, int s );
    void duplicateClip( int t, int s );   // into the next empty slot below
    // Copies a clip's audio out (message thread, for saving / exporting). False if it's not an audio clip.
    bool clipAudio( int t, int s, juce::AudioBuffer<float>& out, double& beats ) const;
    // Puts audio into a slot (stopped clip). beats: its length in beats (0 = work it out from the tempo).
    bool setClipAudio( int t, int s, const juce::AudioBuffer<float>& audio, double beats = 0 );
    std::vector<MidiEvent> clipMidi( int t, int s, double& beats ) const;
    bool setClipMidi( int t, int s, const std::vector<MidiEvent>& events, double beats );
    // Editing a clip in place (the clip editor): it keeps playing / stopped as it was.
    bool editClipMidi( int t, int s, const std::vector<MidiEvent>& events, double beats );
    bool editClipAudio( int t, int s, const juce::AudioBuffer<float>& audio, double beats );
    juce::uint32 clipVersion( int t, int s ) const; // changes whenever the clip's notes / audio / name change

    // Undo: called on the message thread just BEFORE a clip, a track's settings (name, colour, volume,
    // pan; MasterTrack too) change, so the app can keep what was there. Not called from the audio thread.
    std::function<void( int t, int s, const char* what )> beforeClipChange;
    std::function<void( int t, const char* what )> beforeTrackChange;

    juce::String clipName( int t, int s ) const;
    void setClipName( int t, int s, const juce::String& n );

    // ---- transport ----
    void play();                          // start the clock (clips you launched start with it)
    void stop();                          // stop everything; recordings in progress are kept
    bool isPlaying() const { return running.load(); }
    bool isCountingIn() const { return countingIn.load(); }
    bool setTempo( double bpm );          // false while there are audio clips (no time-stretching yet)
    double tempo() const { return bpm.load(); }
    void tapTempo();
    void setMetronome( bool on ) { click = on; bump(); } // bump: the screen shows it at once
    bool metronome() const { return click.load(); }
    void setCountIn( bool on ) { countIn = on; bump(); }
    // Clock stopped, Count-in off: a clip you record waits for you to play (first note / sound starts it)
    void setRecordOnPlay( bool on ) { recordOnPlay = on; }
    bool recordOnPlayOn() const { return recordOnPlay.load(); }
    bool countInOn() const { return countIn.load(); }
    void setQuantize( Quantize q ) { quant = (int)q; bump(); }
    Quantize quantize() const { return (Quantize)quant.load(); }
    void setRecordBars( int bars ) { recordBars = juce::jlimit( 0, 64, bars ); bump(); } // 0 = press again to finish
    int recordLength() const { return recordBars.load(); }
    void setNoteGrid( NoteGrid g ) { noteGrid = (int)g; bump(); }
    NoteGrid noteGrid_() const { return (NoteGrid)noteGrid.load(); }
    void setLatency( int samples ) { latency = juce::jmax( 0, samples ); } // input + output delay, kept out of recordings
    int bar() const { return barNow.load(); }   // 1, 2 ... (0 while stopped, negative counting in)
    int beat() const { return beatNow.load(); } // 1-4
    double beatPosition() const { return beatPos.load(); }
    float memoryUsed() const { return memUsed.load(); }  // 0-1 of the recording memory
    bool hasAudioClips() const;

    // ---- time-stretching audio clips to the tempo ----
    // Audio clips keep the sound they were made with; at another tempo they play a stretched copy
    // (same pitch), made in the background: the app asks for a job, stretches it (Stretch.h) and hands
    // it back. Until it's back, the clip plays sped up / slowed down (like a record) so it stays in time.
    struct StretchJob { int t = 0, s = 0; juce::uint32 version = 0; juce::int64 beatLen = 0, outLength = 0; juce::AudioBuffer<float> source; };
    bool nextStretchJob( StretchJob& job );                                 // message thread
    void stretchDone( const StretchJob& job, juce::AudioBuffer<float>&& stretched ); // message thread
    bool isStretched( int t, int s ) const; // playing a finished stretched copy (or needing none)
    juce::String takeMessage(); // latest event worth telling the user ("Track 2: memory full") or empty

    // ---- take recorder: everything you hear, to a 32-bit float WAV (plus stems if asked) ----
    bool startTake( const juce::File& file, bool stems );   // starts the clock too
    void stopTake();
    bool isTakeRecording() const { return takeOn.load(); }
    double takeSeconds() const { return takeSamples.load() / sr; }
    juce::File currentTakeFile() const { return takeFile; }

    // ---- live MIDI (any thread) ----
    void addLiveMidi( const juce::MidiMessage& m );         // from your keyboards (timestamped now)
    juce::MidiKeyboardState keyboardState;                  // the on-screen keyboard

    std::atomic<int> changed{ 0 }; // bumped when anything the screen shows changes

    // ---- audio thread ----
    void process( const float* const* inputs, int numInputs, float* const* outputs, int numOutputs, int numSamples );

    // AudioPlayHead: plugins see the tempo and where the song is.
    juce::Optional<PositionInfo> getPosition() const override;

private:
    struct Clip
    {
        ClipState state = ClipState::Empty;
        Pending pending = Pending::None;
        juce::int64 pendingAt = 0;
        bool midi = false, overdub = false;
        juce::int64 length = 0;     // samples (audio), or samples at the current tempo (MIDI)
        double beats = 0;           // MIDI length in beats (audio: beats at the tempo it was made in)
        juce::int64 recStart = 0, anchor = 0, tail = 0;
        int fade = 0;               // >0 fading out (samples left)
        std::vector<int> blocks;
        std::vector<MidiEvent> events;
        std::array<std::array<bool, 128>, 16> held{}, sounding{};
        std::array<std::array<float, 128>, 16> shift{}; // MIDI record quantize: how far each held note moved
        bool anySounding = false;
        bool flush = false;         // notes were edited: let go of the ones sounding (audio thread)
        juce::String name;
        juce::uint32 version = 0;   // ++ on every change of content or name (saving skips unchanged audio)
        struct Stretched { juce::int64 beatLen = 0; juce::AudioBuffer<float> audio; };
        std::unique_ptr<Stretched> stretched; // audio at the current tempo, when that isn't the one it was made in
    };
    juce::int64 loopLength( const Clip& c ) const // on the timeline, at the current tempo
    {
        return c.midi || c.state == ClipState::Recording ? c.length : (juce::int64)std::llround( c.beats * (double)beatLen );
    }
    float sourceSample( const Clip& c, juce::int64 at, int ch ) const;
    struct Hosted
    {
        std::unique_ptr<juce::AudioProcessor> proc;
        juce::AudioBuffer<float> buffer;
        juce::MidiBuffer midi;
        bool bypass = false;
    };
    struct Track
    {
        TrackType type = TrackType::Audio;
        juce::String name;
        juce::Colour colour;
        float volumeDb = 0.f, panPos = 0.f;
        std::array<float, NumReturns> sends{};
        std::array<juce::LinearSmoothedValue<float>, NumReturns> sendGain;
        bool muted = false, soloed = false, armed = false, cued = false;
        int inputSel = NoInput;
        Monitor mon = Monitor::Auto;
        std::array<Clip, NumScenes> clips;
        std::unique_ptr<Hosted> instrument;
        std::array<std::unique_ptr<Hosted>, MaxInserts> inserts;
        juce::AudioBuffer<float> buffer;      // this block's sound
        juce::MidiBuffer midi;                // this block's notes
        // your keyboard's notes and sustain pedal held on this track: their note-offs (pedal up) come
        // here even if you pick or arm another track before letting go
        std::array<std::bitset<128>, 16> liveHeld;
        std::bitset<16> liveSustain;
        bool panic = false;                   // all notes off at the next block (Stop pressed twice)
        juce::LinearSmoothedValue<float> gainL, gainR;
        std::atomic<float> meter{ 0.f };
        std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> stem;
        obz::ChannelEQ::Settings eq;
        float comp = 0.f;
        obz::ChannelStrip strip;
        std::atomic<float> compDb{ 0.f };
    };

    Track* tr( int t ) const { return juce::isPositiveAndBelow( t, trackCount.load() ) ? tracks[(size_t)t].get() : nullptr; }
    std::unique_ptr<Hosted>* slotPtr( int track, int slot ) const;
    void prepareHosted( Hosted& h );
    void prepareTrack( Track& k );
    void bump() { ++changed; }
    void willChangeClip( int t, int s, const char* what ) { if( beforeClipChange ) beforeClipChange( t, s, what ); }
    void willChangeTrack( int t, const char* what ) { if( beforeTrackChange ) beforeTrackChange( t, what ); }
    void say( const juce::String& s );

    // timing
    void setBarLength( double bpmWanted );
    juce::int64 unitLength() const;
    juce::int64 nextBoundary( juce::int64 from ) const;
    void startClock( bool withCountIn );
    juce::int64 now() const { return pos; }

    // clips (lock held)
    void launch( int t, int s, bool fromScene );
    void startRecording( Track& k, Clip& c, juce::int64 at );
    void closeRecording( Track& k, Clip& c, juce::int64 at );
    void startPlaying( Track& k, int s, juce::int64 at );
    void stopClip( Clip& c, bool now );
    void clearClip( Clip& c );
    int playingSlot( const Track& k ) const;  // the slot playing or recording, -1 if none
    void applyPending( Track& k, int s, juce::int64 at );

    // audio
    int allocBlock();
    void freeBlocks( Clip& c );
    bool ensureBlocks( Clip& c, juce::int64 samples );
    float* blockData( int b, int ch ) { return pool.data() + ( (size_t)b * 2 + (size_t)ch ) * (size_t)BlockLen; }
    const float* blockData( int b, int ch ) const { return pool.data() + ( (size_t)b * 2 + (size_t)ch ) * (size_t)BlockLen; }
    void renderTrack( Track& k, int ti, int n, const float* const* inputs, int numInputs );
    void renderSegment( Track& k, int from, int to, const float* inL, const float* inR, const juce::MidiBuffer& live );
    void recordMidi( Clip& c, const juce::MidiMessage& m, juce::int64 at, juce::int64 offset );
    void playMidi( Clip& c, juce::MidiBuffer& out, juce::int64 from, int n, int startSample );
    void notesOff( Clip& c, juce::MidiBuffer& out, int samplePos );
    void runHosted( Hosted& h, juce::AudioBuffer<float>& io, juce::MidiBuffer& midi, int n );
    void addClick( float* l, float* r, int n );

    static constexpr int BlockLen = 16384, SeamLen = 256, FadeLen = 240, MaxEvents = 8192;

    juce::CriticalSection lock;
    double sr = 48000.0;
    int maxBlock = 512;
    bool prepared = false;

    std::vector<float> pool;
    std::vector<int> freeList;
    int numBlocks = 0;
    std::vector<float> seam; // scratch for loop seams

    std::array<std::unique_ptr<Track>, MaxTracks> tracks;
    std::atomic<int> trackCount{ 0 }, selected{ 0 }, selectedScene{ 0 };
    std::array<std::unique_ptr<Hosted>, MaxInserts> masterFx;
    struct Return
    {
        std::array<std::unique_ptr<Hosted>, MaxInserts> fx;
        juce::AudioBuffer<float> buffer;
        float db = 0.f;
        juce::LinearSmoothedValue<float> gain;
        std::atomic<float> meter{ 0.f };
    };
    std::array<Return, NumReturns> returns;
    // master limiter (1 ms look-ahead)
    std::atomic<bool> limiterOn{ true };
    std::atomic<float> limitDb{ 0.f };
    std::vector<float> limDelay, limTarget, limSmooth;
    int limLen = 48, limPos = 0, limTargetPos = 0;
    float limRelease = 1.f, limHeld = 1.f, limSum = 0.f;
    void limit( juce::AudioBuffer<float>& b, int n );
    obz::Glue glueComp;
    std::atomic<float> glueAmt{ 0.f }, glueDb{ 0.f };
    // live
    std::atomic<bool> sendClock{ false };
    juce::MidiBuffer clockOut;
    bool clockStarted = false;
    std::atomic<int> cueBase{ -1 }, clickTo{ (int)ClickTo::Main };
    juce::AudioBuffer<float> cueMix, clickBuf;
    void makeClock( int n );
    float masterDb = 0.f;
    std::atomic<juce::uint32> stamps{ 0 }; // clip versions, unique across clips (saving compares them)
    juce::LinearSmoothedValue<float> masterGain;
    std::atomic<float> masterMeter{ 0.f };
    juce::AudioBuffer<float> mix, inputScratch;

    // clock
    std::atomic<double> bpm{ 110.0 }, beatPos{ 0.0 };
    std::atomic<bool> running{ false }, countingIn{ false }, click{ false }, countIn{ false }, recordOnPlay{ true };
    static constexpr juce::int64 WaitForPlay = std::numeric_limits<juce::int64>::max() / 4; // pendingAt of a clip waiting for you
    static constexpr float SoundThreshold = 0.02f; // about -34 dB on the input: you started playing
    void startOnPlay( const float* const* inputs, int numInputs, int n );
    std::atomic<int> quant{ (int)Quantize::Bar }, recordBars{ 0 }, noteGrid{ (int)NoteGrid::Off }, latency{ 0 };
    std::atomic<int> barNow{ 0 }, beatNow{ 0 };
    std::atomic<float> memUsed{ 0.f };
    std::atomic<bool> memFull{ false }, memFullSeen{ false };
    juce::int64 barLen = 0, beatLen = 0, pos = 0, clock = 0, blockPos = 0;
    std::vector<juce::int64> taps;
    float clickPhase = 0.f, clickEnv = 0.f, clickFreq = 1000.f;

    // live MIDI
    juce::MidiMessageCollector collector;
    juce::MidiBuffer live, keyboardMidi;

    // take recorder
    juce::TimeSliceThread writerThread{ "OB Studio recorder" };
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> take;
    std::atomic<bool> takeOn{ false };
    std::atomic<juce::int64> takeSamples{ 0 };
    juce::File takeFile;

    juce::CriticalSection msgLock;
    juce::String message;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR( StudioEngine )
};

// Track colours (a soft palette that suits the OpenBeatz skins).
juce::Colour defaultTrackColour( int index );
} // namespace obzstudio
