// OpenBeatz Loop: a small session looper (8 tracks x 2 clips), made to be played from a controller.
// Each clip records audio (what you play, or an audio input) or MIDI (the notes, played back on the
// instrument they were played on). Clips start, close and stop on the bar (or beat), so loops stay
// in time; the first loop starts the clock straight away.
//
// Threads: the pad / button calls (pressPad, transport ...) may come from any thread; they are queued
// and run at the start of the next audio block. beginBlock / endBlock run on the audio thread. The
// status getters are atomics, safe from the screen.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <vector>

namespace obzloop
{
constexpr int NumTracks = 8, NumSlots = 2, NumClips = NumTracks * NumSlots, MaxInstruments = 8;
inline int clipIndex( int track, int slot ) { return slot * NumTracks + track; }
inline int trackOf( int clip ) { return clip % NumTracks; }
inline int slotOf( int clip ) { return clip / NumTracks; }

enum class ClipState { Empty, Recording, Playing, Stopped };
enum class Pending { None, Record, Close, Play, Stop };
enum class Quantize { Bar, Beat, Off };
enum class Source { Keys, Input, Both }; // what an audio track records

// What the screen and the KeyLab lights need to know about one clip.
struct ClipStatus
{
    ClipState state = ClipState::Empty;
    Pending pending = Pending::None;
    bool overdub = false, midi = false;
    int instrument = -1, bars = 0;
    float progress = 0.f; // where playback / recording is in the loop, 0-1
};

class LoopEngine
{
public:
    LoopEngine();

    // poolSeconds: room for every audio loop together (stereo). Allocates; call before playing.
    void prepare( double sampleRate, int maxBlockSize, double poolSeconds = 240.0 );

    // ---- playing it (any thread) ----
    void pressPad( int clip );     // empty: record; recording: close; playing: stop; stopped: play; queued: cancel
    void releasePad( int clip );   // a long press (0.6 s) clears the clip
    void clearClip( int clip );
    void clearAll();
    void togglePlay();             // start / pause everything (paused clips start again from the top)
    void stopAll();                // stop every clip on the next bar; press again to stop at once
    void toggleOverdub();          // layer onto the selected track's playing clip (or record its next empty one)
    void undo();                   // takes back the selected track's last pass (or its new recording)
    void redo();
    void tapTempo();
    void selectTrack( int track );
    void stepTrack( int delta );

    // ---- settings (any thread) ----
    void setTempo( double bpm );   // only while there are no loops (audio loops can't change speed)
    void setClick( bool on ) { click = on; }
    void setCountIn( bool on ) { countIn = on; }
    void setQuantize( Quantize q ) { quantize = (int)q; }
    void setRecordBars( int bars ) { recordBars = juce::jlimit( 0, 64, bars ); } // 0 = press again to close
    void setTrackMidi( int track, bool midi ) { if( valid( track ) ) trackMidi[(size_t)track] = midi; }
    void setTrackSource( int track, Source s ) { if( valid( track ) ) trackSource[(size_t)track] = (int)s; }
    void setTrackVolume( int track, float v ) { if( valid( track ) ) trackVolume[(size_t)track] = juce::jlimit( 0.f, 1.f, v ); }
    void setTrackMute( int track, bool m ) { if( valid( track ) ) trackMute[(size_t)track] = m; }
    void setMasterVolume( float v ) { master = juce::jlimit( 0.f, 1.f, v ); }
    void setMonitorInput( bool on ) { monitor = on; }
    void setInputLatency( int samples ) { inputLatency = juce::jmax( 0, samples ); }

    // ---- one-press versions for the KeyLab (they also pop up on its screen) ----
    void cycleRecordLength();      // Open -> 1 -> 2 -> 4 -> 8 bars
    void cycleQuantize();          // Bar -> Beat -> Free
    void toggleClick();
    void toggleCountIn();
    void toggleMute( int track );
    void toggleTrackType( int track ); // audio <-> MIDI
    void cycleSource( int track );     // keys -> input -> both
    void nudgeTempo( double bpm );     // like setTempo, from a knob

    // ---- status (any thread) ----
    ClipStatus clip( int c ) const;
    bool isRunning() const { return running.load(); }
    bool isCountingIn() const { return countingIn.load(); }
    bool isRecordingAnything() const;
    bool hasAnyClips() const;
    double tempo() const { return bpm.load(); }
    bool clickOn() const { return click.load(); }
    bool countInOn() const { return countIn.load(); }
    Quantize quantizeMode() const { return (Quantize)quantize.load(); }
    int recordLength() const { return recordBars.load(); }
    int selectedTrack() const { return selected.load(); }
    bool trackIsMidi( int t ) const { return valid( t ) && trackMidi[(size_t)t].load(); }
    Source trackSourceOf( int t ) const { return valid( t ) ? (Source)trackSource[(size_t)t].load() : Source::Keys; }
    float trackVolumeOf( int t ) const { return valid( t ) ? trackVolume[(size_t)t].load() : 0.f; }
    bool trackMuted( int t ) const { return valid( t ) && trackMute[(size_t)t].load(); }
    float masterVolume() const { return master.load(); }
    bool monitorOn() const { return monitor.load(); }
    int bar() const { return barNow.load(); }   // 1, 2, ... (0 while stopped; negative while counting in)
    int beat() const { return beatNow.load(); } // 1-4
    float memoryUsed() const { return memUsed.load(); } // 0-1
    std::atomic<int> changed{ 0 }; // bumped whenever something the screen shows changes

    // The latest message for the KeyLab pop-up / the screen ("Track 3: recording"). Returns it when
    // it's newer than seen (and updates seen), otherwise an empty string. Message thread.
    juce::String newMessage( int& seen ) const;

    // ---- audio thread ----
    // 1. liveMidi: what the playing instrument gets this block (recorded into MIDI clips).
    //    loopMidi[i]: MIDI clips add their notes here for instrument i (cleared first).
    void beginBlock( int numSamples, const juce::MidiBuffer& liveMidi, int liveInstrument,
                     std::array<juce::MidiBuffer, MaxInstruments>& loopMidi );
    // 2. keys: the playing instrument's sound (with its effects), input: the audio input (or null).
    //    The loops, the input monitor and the click are added to out.
    void endBlock( const juce::AudioBuffer<float>& keys, const juce::AudioBuffer<float>* input, juce::AudioBuffer<float>& out );
    // Instruments that MIDI loops are playing on now, or were until a few seconds ago (their tails ring).
    bool instrumentInUse( int instrument ) const;

private:
    struct Event { juce::int64 at = 0; juce::uint8 data[3]{}; int size = 0; };
    struct Clip
    {
        ClipState state = ClipState::Empty;
        Pending pending = Pending::None;
        juce::int64 pendingAt = 0;
        bool midi = false, overdub = false, stopAfterClose = false, clearAfterFade = false;
        int instrument = -1, track = 0;
        juce::int64 length = 0;   // samples, a whole number of bars (or beats)
        juce::int64 recStart = 0; // transport sample where recording began
        juce::int64 anchor = 0;   // transport sample where the loop was at its start
        juce::int64 tail = 0;     // samples still to catch after closing (input delay + seam crossfade)
        juce::int64 fade = 0;     // >0: fading out, <0: fading in (samples left)
        std::vector<int> blocks, undoBlocks; // audio: pool blocks; undo copy of blocks changed this pass
        bool hasUndo = false, undoIsRedo = false;
        std::vector<Event> events;  // MIDI, sorted by .at (offset within the loop)
        std::vector<Event> backupEvents; // MIDI before the last overdub pass (swapped by undo / redo)
        std::array<std::array<bool, 128>, 16> held{}; // notes down while recording
        std::array<std::array<bool, 128>, 16> sounding{}; // notes the loop has started playing
        bool anySounding = false;
        std::vector<float> seam;    // what followed the loop end, for the crossfade into its start
    };
    enum class Cmd { Press, Release, Clear, ClearAll, Play, Stop, Overdub, Undo, Redo, Tap, Tempo, Select, Step };
    struct Command { Cmd cmd; int a = 0; double v = 0; };

    static bool valid( int t ) { return juce::isPositiveAndBelow( t, NumTracks ); }
    void post( Cmd c, int a = 0, double v = 0 );
    void run( const Command& c );
    void press( int c );
    void startRecording( int c, juce::int64 at );
    void closeRecording( Clip& k, juce::int64 at );
    void startPlaying( int c, juce::int64 at );
    void stopClip( Clip& k, bool now );
    void clear( int c );
    void startTransport();
    void stopTransport();
    juce::int64 nextBoundary( juce::int64 from, bool forRecording ) const;
    double unitLength() const;
    void setBarLength( double bpmWanted );
    void say( int code, int arg = 0 );
    void releaseUndo( Clip& k );
    void endOverdub( Clip& k );
    void applyPending( int c, int sample, std::array<juce::MidiBuffer, MaxInstruments>& loopMidi );
    void midiSegment( int c, int from, int to, const juce::MidiBuffer& live, std::array<juce::MidiBuffer, MaxInstruments>& loopMidi );
    void publish();

    // audio pool (stereo blocks)
    float* blockData( int b, int ch ) { return pool.data() + ( (size_t)b * 2 + (size_t)ch ) * (size_t)BlockLen; }
    int allocBlock();
    void freeBlock( int b );
    bool ensureBlocks( Clip& k, juce::int64 samples );
    float* sampleAt( Clip& k, juce::int64 offset, int ch );
    void writeSample( Clip& k, juce::int64 offset, float l, float r, bool keepUndo );

    void recordMidi( Clip& k, const juce::MidiMessage& m, juce::int64 offset, bool intoLoop );
    void midiNotesOff( Clip& k, juce::MidiBuffer& out, int samplePos );
    void playMidi( Clip& k, juce::MidiBuffer& out, juce::int64 from, int n, int startSample );

    static constexpr int BlockLen = 16384;
    double sr = 48000.0;
    int maxBlock = 512;
    std::vector<float> pool;
    std::vector<int> freeBlocks;
    int numPoolBlocks = 0;

    std::array<Clip, NumClips> clips;
    std::array<std::atomic<int>, NumClips> statusState, statusPending, statusBars, statusInst;
    std::array<std::atomic<float>, NumClips> statusProgress;
    std::array<std::atomic<bool>, NumClips> statusOverdub, statusMidi;
    std::array<juce::int64, NumClips> pressedAt{};
    std::array<bool, NumClips> pressedDown{};
    std::array<std::atomic<bool>, NumTracks> trackMidi, trackMute;
    std::array<std::atomic<int>, NumTracks> trackSource;
    std::array<std::atomic<float>, NumTracks> trackVolume;
    std::array<int, NumTracks> lastClip{};      // for undo: the track's last recorded clip
    std::array<int, MaxInstruments> instrumentTail{}; // samples left of a MIDI loop's sound

    std::atomic<double> bpm{ 90.0 };
    std::atomic<bool> running{ false }, countingIn{ false }, click{ false }, countIn{ false }, monitor{ false };
    std::atomic<int> quantize{ (int)Quantize::Bar }, recordBars{ 0 }, selected{ 0 }, barNow{ 0 }, beatNow{ 0 };
    std::atomic<float> master{ 0.8f }, memUsed{ 0.f };
    // volumes glide to where the fader is (a KeyLab fader moves in 128 steps; jumps would crackle)
    std::array<float, NumTracks> trackGain{};
    std::array<std::vector<float>, NumTracks> gainRamp;
    float masterGain = 0.8f;
    std::atomic<int> inputLatency{ 0 };
    juce::int64 barLen = 128000, beatLen = 32000; // whole samples, so loops never drift
    int liveInst = 0;
    bool pausing = false;
    float loopGain = 1.f;
    juce::int64 pos = 0;          // transport sample (bar 1 starts at 0; count-in is negative)
    juce::int64 clock = 0;        // samples since prepare (for long presses and tap tempo)
    bool stopPressed = false;
    std::vector<juce::int64> taps;
    float clickPhase = 0.f, clickEnv = 0.f, clickFreq = 1000.f;

    // work buffers for the block in flight
    juce::int64 blockStart = 0;
    int blockLen = 0;
    bool blockRunning = false;
    struct Segment { int from, to; ClipState state; bool overdub; juce::int64 anchor; };
    std::array<std::array<Segment, 4>, NumClips> segments{};
    std::array<int, NumClips> numSegments{};

    juce::AbstractFifo fifo{ 256 };
    std::array<Command, 256> commands{};
    juce::SpinLock writeLock; // several threads may post
    std::atomic<int> msgSeq{ 0 }, msgCode{ 0 }, msgArg{ 0 };
};
} // namespace obzloop
