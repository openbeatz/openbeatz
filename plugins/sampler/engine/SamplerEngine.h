// OB SPL3000: a pad sampler and drum sequencer in the spirit of the early-90s boom-bap machines.
// 4 banks x 16 pads, each pad plays a sample (trimmed with start / end, tuned, filtered, enveloped);
// 16 sequences of 1-16 bars recorded live from the pads (quantize, swing, note repeat, overdub with
// undo) or drawn on a step grid; a "character" stage that adds the grit of 12-bit samplers; and a
// recorder that resamples the beat (or the audio input) onto a pad.
//
// Threads: everything you call from the screen / MIDI thread (hit, transport, step edits, samples)
// is queued and runs at the start of the next audio block, so the audio thread never waits. Pad
// settings and status getters are atomics, safe from anywhere. Samples are handed over as shared
// pointers; the audio thread only ever sees raw pointers, and old samples are freed on the message
// thread (collectGarbage) once the audio thread has let go of them.
//
// Plain C++ with juce_audio_basics only (no screen), so OB Stage / OB Studio can host it later and
// the looper can hand it audio (assignSample).
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace obzspl
{
constexpr int PadsPerBank = 16, NumBanks = 4, NumPads = PadsPerBank * NumBanks;
constexpr int NumSequences = 16, MaxBars = 16;
constexpr int PPQ = 96, TicksPerBeat = PPQ, TicksPerBar = PPQ * 4; // 4/4, 96 ticks a beat (as the classics)
constexpr int MaxVoices = 32, MaxEvents = 4096, UndoDepth = 8;
constexpr double MaxRecordSeconds = 64.0;

// ---- samples ----------------------------------------------------------------------------------
struct Sample
{
    juce::AudioBuffer<float> audio; // 1 or 2 channels
    double rate = 44100.0;
    juce::String name;
    juce::String builtin; // set for starter-kit sounds (rebuilt from code, never saved)
    int frames() const { return audio.getNumSamples(); }
};
using SamplePtr = std::shared_ptr<const Sample>;

// ---- pad settings -----------------------------------------------------------------------------
enum PadParam
{
    Start, End,        // 0-1 of the sample
    Tune, Fine,        // semitones -24..24, cents -50..50
    Level, Pan,        // 0-1, -1..1
    Attack, Decay,     // 0-1 (Decay 1 = play to the end)
    Cutoff, Resonance, // low-pass, 1 = open
    VelSens,           // 0 = every hit full, 1 = fully by how hard
    Mode,              // 0 one-shot (plays to the end), 1 note-on (plays while held)
    Loop, Reverse,     // 0 / 1
    Choke,             // 0 none, 1-4: pads in the same group cut each other (open / closed hats)
    Voicing,           // 0 poly, 1 mono (a new hit cuts the last one)
    NumPadParams
};

struct ParamInfo
{
    const char* key;
    const char* label;
    float min, max, def;
    const char* const* choices; // null for knobs
    int numChoices;
    bool stepped;
};
const ParamInfo& padParamInfo( int p );
juce::String padValueText( int p, float v );

// The "character" of the playback, from clean to an old 12-bit machine.
enum class Character { Clean, Warm, Gritty, Dusty };
const char* characterName( int c );

enum class SixteenLevels { Off, Tune, Velocity };
// Quantize / note-repeat grid.
enum class Grid { Off, Eighth, EighthTriplet, Sixteenth, SixteenthTriplet, ThirtySecond };
const char* gridName( int g );
int gridTicks( Grid g ); // ticks per step (0 = off)

// ---- sequences --------------------------------------------------------------------------------
struct Event
{
    int tick = 0;      // 0 .. bars * TicksPerBar - 1, unswung
    int length = 24;   // ticks the pad is held (note-on pads)
    short pad = 0;     // 0..63
    signed char semis = 0; // pitch offset (16 levels / keyboard)
    unsigned char vel = 100;
    unsigned int id = 0;
    int skipPass = -1; // just recorded slightly early: don't play it again in this pass
};

// What the screen shows of a sequence.
struct SequenceView
{
    int bars = 2;
    std::vector<Event> events;
    int version = -1;
};

// What a recording / resample is doing.
enum class RecState { Idle, Armed, Recording, Done };
enum class RecSource { Output, Input };

// ---- the engine -------------------------------------------------------------------------------
class SamplerEngine
{
public:
    SamplerEngine();

    // Allocates (voices, recorder). Call before playing, not on the audio thread.
    void prepare( double sampleRate, int maxBlockSize );
    double sampleRate() const { return sr; }

    // ---- samples (message thread) ----
    void assignSample( int pad, SamplePtr s, bool resetTrim = true ); // also how the looper will hand over audio
    void clearSample( int pad ) { assignSample( pad, nullptr ); }
    SamplePtr sampleOn( int pad ) const { return juce::isPositiveAndBelow( pad, NumPads ) ? owner[(size_t)pad] : nullptr; }
    // Cut the pad's start-end into n equal slices onto pads pad, pad+1 ... (wraps within the 64).
    void chop( int pad, int slices );
    void collectGarbage(); // frees samples the audio thread has let go of (call from a timer)

    // ---- pad settings (any thread) ----
    void setPadParam( int pad, int p, float v );
    float padParam( int pad, int p ) const { return params[(size_t)pad][(size_t)p].load( std::memory_order_relaxed ); }
    void resetPad( int pad );

    // ---- playing (any thread) ----
    // A pad pressed / let go. pad = 0..63 (bank * 16 + i). Sixteen levels and full level apply here.
    void hit( int pad, int velocity, int semis = 0 );
    void release( int pad );
    void audition( int pad ) { hit( pad, 100 ); release( pad ); }
    void allSoundOff();

    // ---- transport & sequencer (any thread) ----
    void play();              // from the top (counts in first when recording with count-in on)
    void stop();              // stop (pressed while stopped: silence every pad)
    void togglePlay() { if( isRunning() ) stop(); else play(); }
    void toggleRecord();      // overdub on / off (starts playing if stopped)
    void selectSequence( int s ); // while playing: switches at the end of the loop
    void setBars( int bars );     // current sequence
    void doubleSequence();        // twice as long, the content copied
    void clearSequence();
    void undo();
    void redo();
    void toggleStep( int pad, int tick, int velocity = 100 ); // step grid: adds a hit or removes the ones there
    void clearPadEvents( int pad );                             // removes the pad from the current sequence
    void setNoteRepeat( bool on );
    void setErase( bool on );     // while on, held pads erase their hits as the sequence passes
    void tapTempo();

    // ---- settings (any thread) ----
    void setTempo( double bpm );
    void setSwing( float percent ) { swing = juce::jlimit( 50.f, 75.f, percent ); }
    void setQuantize( Grid g ) { quantize = (int)g; }
    void setCharacter( Character c ) { character = (int)c; }
    void setMasterLevel( float v ) { master = juce::jlimit( 0.f, 1.5f, v ); }
    void setClick( bool on ) { click = on; }
    void setCountIn( bool on ) { countIn = on; }
    void setFullLevel( bool on ) { fullLevel = on; }
    // Pitch bend (semitones, every sound) and the mod wheel (0-1: closes a low-pass over the whole
    // beat, the classic "muffled loop" move).
    void setBend( float semis ) { bend = semis; }
    void setWheel( float amount ) { wheel = juce::jlimit( 0.f, 1.f, amount ); }
    float wheelAmount() const { return wheel.load(); }
    void setSixteenLevels( SixteenLevels m, int sourcePad ) { sixteen = (int)m; sixteenSource = juce::jlimit( 0, NumPads - 1, sourcePad ); }

    // ---- recorder (any thread) ----
    // Resample: records the sampler's own sound for the whole sequence, from its top (so it loops),
    // onto pad. Input: records the audio input onto pad, starting when it gets loud (arm) or at once.
    void resample( int pad );
    void recordInput( int pad, bool waitForSound );
    void stopRecording();          // input recording: keep what's there
    void cancelRecording();
    RecState recState() const { return (RecState)recStateA.load(); }
    RecSource recSource() const { return (RecSource)recSourceA.load(); }
    int recordingPad() const { return recPadA.load(); }
    float recordedSeconds() const { return recSecondsA.load(); }
    float inputLevel() const { return inputLevelA.load(); }
    // Message thread: when a recording is done, makes it into a sample on its pad. Returns the pad or -1.
    int collectRecording();

    // ---- status (any thread) ----
    bool isRunning() const { return running.load(); }
    bool isRecording() const { return recording.load(); }
    bool isCountingIn() const { return countingIn.load(); }
    bool noteRepeatOn() const { return noteRepeat.load(); }
    bool eraseOn() const { return erase.load(); }
    double tempo() const { return bpm.load(); }
    float swingPercent() const { return swing.load(); }
    Grid quantizeGrid() const { return (Grid)quantize.load(); }
    Character characterMode() const { return (Character)character.load(); }
    float masterLevel() const { return master.load(); }
    bool clickOn() const { return click.load(); }
    bool countInOn() const { return countIn.load(); }
    bool fullLevelOn() const { return fullLevel.load(); }
    SixteenLevels sixteenLevels() const { return (SixteenLevels)sixteen.load(); }
    int sixteenLevelsSource() const { return sixteenSource.load(); }
    int currentSequence() const { return seqNow.load(); }
    int pendingSequence() const { return seqPending.load(); }
    int barsOf( int seq ) const { return juce::isPositiveAndBelow( seq, NumSequences ) ? seqBars[(size_t)seq].load() : 0; }
    int eventCount( int seq ) const { return juce::isPositiveAndBelow( seq, NumSequences ) ? seqCount[(size_t)seq].load() : 0; }
    double position() const { return tickNow.load(); } // ticks into the sequence (negative while counting in)
    int bar() const;  // 1.. (0 when stopped)
    int beat() const; // 1-4
    float padGlow( int pad ) const { return glow[(size_t)pad].load( std::memory_order_relaxed ); } // 0-1, flashes on a hit
    float padProgress( int pad ) const { return progress[(size_t)pad].load( std::memory_order_relaxed ); } // playhead in the sample, <0 = silent
    bool canUndo() const { return undoCount.load() > 0; }
    bool canRedo() const { return redoCount.load() > 0; }
    std::atomic<int> changed{ 0 }; // bumps when something the screen shows changes
    // The sequence the screen shows (current one), copied out. Returns false if not newer than have.
    bool getView( SequenceView& view ) const;

    // ---- saving (message thread) ----
    // The sequence data, to save and restore. setSequences replaces everything (queued to the audio thread).
    std::vector<SequenceView> getSequences() const;
    void setSequences( const std::vector<SequenceView>& all );

    // ---- offline (no audio thread) ----
    // Copies pads, samples, settings and sequences from another engine (message thread).
    void copyFrom( const SamplerEngine& other );

    // ---- audio thread ----
    struct LiveEvent { int offset = 0; int pad = 0; int vel = 0; int semis = 0; bool on = true; };
    struct HostTime { bool playing = false; double bpm = 0; double ppq = 0; };
    // Renders n samples into out (cleared first). input: the audio input (for recording), may be null.
    // live: pad hits from MIDI at sample offsets. host: the host's transport (null in the app).
    void render( juce::AudioBuffer<float>& out, int n, const juce::AudioBuffer<float>* input = nullptr,
                 const LiveEvent* live = nullptr, int numLive = 0, const HostTime* host = nullptr );

private:
    // ---- commands from other threads ----
    enum class Cmd { Hit, Release, AllOff, Play, Stop, Record, SelectSeq, SetBars, Double, ClearSeq, Undo, Redo, Step, ClearPad,
                     Repeat, Erase, Tap, Resample, RecordInput, RecStop, RecCancel };
    struct Command { Cmd cmd; int a = 0, b = 0, c = 0; };
    void post( Cmd c, int a = 0, int b = 0, int cc = 0 );
    void runCommands();
    void run( const Command& c );

    // ---- voices ----
    struct Voice
    {
        bool active = false;
        int pad = 0, age = 0, semis = 0;
        const Sample* s = nullptr;
        double pos = 0, inc = 1, from = 0, to = 0; // frames
        bool reverse = false, loop = false, gate = false, held = false, released = false;
        juce::int64 gateLeft = -1; // samples until a sequenced note-on pad lets go (-1 = held by a finger)
        int stage = 0; // 0 attack, 1 hold, 2 decay, 3 release, 4 choke
        float env = 0, attackStep = 1, decayMul = 1, releaseMul = 1, chokeStep = 0;
        float gainL = 1, gainR = 1;
        float ic1L = 0, ic2L = 0, ic1R = 0, ic2R = 0, g = 0, k = 2; bool filter = false;
        float holdPhase = 1, heldL = 0, heldR = 0;
        double endFade = 0;
    };
    void startVoice( int pad, int vel, int semis, juce::int64 gateSamples, bool byFinger );
    void releasePad( int pad, int semis );
    void chokeVoice( Voice& v );
    void renderVoices( float* L, float* R, int from, int to );

    // ---- sequencer ----
    struct Sequence { int bars = 2; std::vector<Event> events; };
    Sequence& seq() { return sequences[(size_t)seqIndex]; }
    int seqLength() const { return sequences[(size_t)seqIndex].bars * TicksPerBar; }
    double samplesPerTick() const { return sr * 60.0 / ( bpmLocal * PPQ ); }
    void addEvent( const Event& e );
    void recordHit( int pad, int vel, int semis, double atTick );
    void pushUndo();
    void publish();
    void finishPass();
    void startTransport( bool withCountIn );
    void stopTransport();
    double swungTick( const Event& e ) const;
    void handleLive( int pad, int vel, int semis, bool on, double atTick );
    void mapPad( int& pad, int& vel, int& semis ) const;
    void repeatHit( int physPad, double atTick );

    // ---- recorder ----
    void recordBlock( const float* L, const float* R, const juce::AudioBuffer<float>* input, int from, int n );

    double sr = 48000.0;
    int maxBlock = 512;

    std::array<std::array<std::atomic<float>, NumPadParams>, NumPads> params;
    std::array<SamplePtr, NumPads> owner;           // message thread
    std::array<const Sample*, NumPads> live{};       // audio thread
    // handing samples over: the message thread sets pendingSample then bumps postSeq; the audio thread
    // picks it up and reports appliedSeq; a replaced sample is freed once its pad's appliedSeq passes it
    std::array<std::atomic<const Sample*>, NumPads> pendingSample;
    std::array<std::atomic<int>, NumPads> postSeq, appliedSeq;
    std::array<int, NumPads> appliedLocal{};
    struct Retired { SamplePtr s; int pad; int seq; };
    std::vector<Retired> retired;
    void applySwaps();

    std::array<Voice, MaxVoices> voices;
    int voiceAge = 0;
    std::array<std::atomic<float>, NumPads> glow, progress;
    std::array<bool, NumPads> padHeld{};
    std::array<int, NumPads> heldPad{}, heldVel{}, heldSemis{}; // what each held (physical) pad plays
    std::array<unsigned int, NumPads> openRecId{};
    std::array<double, NumPads> openRecTick{};

    std::array<Sequence, NumSequences> sequences;
    std::array<std::atomic<int>, NumSequences> seqBars, seqCount;
    std::array<std::vector<Event>, UndoDepth> undoStack, redoStack;
    std::array<int, UndoDepth> undoBars{}, redoBars{};
    int undoTop = 0, redoTop = 0;
    std::atomic<int> undoCount{ 0 }, redoCount{ 0 };
    bool passHadRecording = false, eraseUndone = false;
    unsigned int nextId = 1;
    int seqIndex = 0, pass = 0;
    std::atomic<int> seqNow{ 0 }, seqPending{ -1 };

    // screen / save copy of every sequence
    mutable juce::SpinLock viewLock;
    std::array<SequenceView, NumSequences> views;
    int viewVersion = 0;
    bool viewDirty = true;
    double scanStart = 0.0; // tick the next segment looks for hits from (0 right after the loop wraps)
    void processSegment( float* L, float* R, int from, int to, const LiveEvent* live, int numLive );
    void crossBoundary( int atSample );
    struct ClickAt { int offset; bool down; };
    std::array<ClickAt, 64> clicks{};
    int numClicks = 0;
    int recStartOffset = 0;
    std::vector<float> scratchR;
    std::atomic<bool> loadPending{ false };

    std::atomic<double> bpm{ 90.0 }, tickNow{ 0.0 };
    double bpmLocal = 90.0, tick = 0.0, repeatClock = 0.0;
    std::atomic<float> swing{ 50.f }, master{ 0.9f };
    std::atomic<int> quantize{ (int)Grid::Sixteenth }, character{ (int)Character::Warm }, sixteen{ 0 }, sixteenSource{ 0 };
    std::atomic<bool> running{ false }, recording{ false }, countingIn{ false }, noteRepeat{ false }, erase{ false };
    std::atomic<bool> click{ true }, countIn{ false }, fullLevel{ false };
    bool followingHost = false;
    juce::int64 clock = 0;
    std::vector<juce::int64> taps;

    // master "character" filter + click
    float charLP[2]{}, charLP2[2]{}, wheelLP[2]{}, wheelLP2[2]{}, wheelSmooth = 0;
    std::atomic<float> bend{ 0.f }, wheel{ 0.f };
    float clickPhase = 0, clickEnv = 0, clickFreq = 1000;

    // recorder
    juce::AudioBuffer<float> recBuf;
    std::atomic<int> recStateA{ 0 }, recSourceA{ 0 }, recPadA{ -1 };
    std::atomic<float> recSecondsA{ 0 }, inputLevelA{ 0 };
    juce::int64 recPos = 0, recWant = 0;
    bool recWaitSound = false, recStartAtTop = false;
    double recRate = 48000.0;
    int recBars = 0;

    juce::AbstractFifo fifo{ 2048 };
    std::array<Command, 2048> commands{};
    juce::SpinLock writeLock;
    std::vector<SequenceView> pendingLoad;
    juce::SpinLock loadLock;
};
} // namespace obzspl
