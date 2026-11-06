// OpenBeatz Stage effects: the chain after the instrument, like a stage keyboard's effects section.
//   Drive (tube overdrive) -> Mod (phaser, flanger, chorus, tremolo, auto-pan)
//   -> Delay (tape, digital, ping-pong) -> Reverb (spring, room, hall, studio plate)
//   -> Lofi (tape deck, vinyl record, old 12-bit sampler): prints the whole sound, tails too, "to tape"
// Every effect is our own small DSP (no outside code). All settings are 0..1 numbers so they can be
// saved, shown on knobs and later mapped to controllers. Each instrument in Stage keeps its own set.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <cstdint>
#include <vector>

#include "../../common/OBZTube.h"

namespace stagefx
{
    enum Param
    {
        DriveOn, DriveAmount, DriveTone, DriveLevel,
        ModOn, ModType, ModRate, ModDepth, ModMix,
        DelayOn, DelayType, DelayTime, DelayFeedback, DelayTone, DelayMix,
        ReverbOn, ReverbType, ReverbDecay, ReverbTone, ReverbMix,
        LofiOn, LofiType, LofiAge, LofiWobble, LofiNoise, LofiTone,
        NumParams
    };

    enum ModKind { Phaser, Flanger, Chorus, Tremolo, AutoPan, NumModKinds };
    enum DelayKind { Tape, Digital, PingPong, NumDelayKinds };
    enum ReverbKind { Spring, Room, Hall, Plate, NumReverbKinds };
    enum LofiKind { TapeDeck, Vinyl, Sampler, NumLofiKinds };

    const char* paramName( int p );     // "Drive", "Tone", ...
    const char* paramKey( int p );      // for saving: "driveOn", ...
    float defaultValue( int p );
    bool isSwitch( int p );             // on/off
    int numChoices( int p );            // > 0 for the type pickers
    const char* choiceName( int p, int index );
    int choiceIndex( int p, float v );       // stored 0..1 value -> picker index
    float choiceValue( int p, int index );   // picker index -> stored 0..1 value
    juce::String valueText( int p, float v ); // what the knob shows: "320 ms", "45%" ...

    using Settings = std::array<float, NumParams>;
    Settings defaults(); // everything off, sensible knob positions

    // Small building blocks -------------------------------------------------------------------
    struct Delay
    {
        std::vector<float> buf;
        int w = 0, mask = 0;
        void setMax( int samples );
        void clear();
        void push( float x ) { buf[(size_t)w] = x; w = ( w + 1 ) & mask; }
        float tap( float samplesAgo ) const; // linear interpolation, samplesAgo >= 1
        float tapInt( int samplesAgo ) const { return buf[(size_t)( ( w - samplesAgo ) & mask )]; }
    };

    struct OnePole // low-pass
    {
        float z = 0, a = 0;
        void set( float hz, float sr ) { a = std::exp( -juce::MathConstants<float>::twoPi * hz / sr ); }
        float lp( float x ) { z = x + a * ( z - x ); return z; }
    };

    // Two-pole filter (RBJ cookbook), transposed direct form II
    struct Biquad
    {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        void lowpass( float hz, float q, float sr );
        void highpass( float hz, float q, float sr );
        void bandpass( float hz, float q, float sr );
        void peak( float hz, float q, float db, float sr );
        void highShelf( float hz, float db, float sr );
        float run( float x ) { const float y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
        void clear() { z1 = z2 = 0; }
    };

    // The Lofi box: everything a tape deck, a worn record or an old sampler does to a sound.
    class Lofi
    {
    public:
        void prepare( float sampleRate );
        void reset();
        // on: 0..1 fade (the chain's switch), knobs ramp from "from" to "to" over the chunk
        void process( float* l, float* r, int n, float onFrom, float onTo, const Settings& from, const Settings& to );

    private:
        float noise(); // white, -1..1
        float uni();   // 0..1
        float sr = 48000.f;
        uint32_t seed = 0x1234567u;
        int kindBuilt = -1;
        // transport (wow and flutter): a short delay line read with a moving tap
        Delay line[2];
        double wowPh = 0, flutPh = 0, flut2Ph = 0;
        float wowDrift = 0, wowDrift2 = 0, flutDrift = 0, flutDrift2 = 0;
        // tape
        Biquad preEmph[2], deEmph[2], headBump[2], gapLoss[2];
        float satPrev[2]{};
        OnePole satDc[2];
        float dropGain = 1.f, dropTarget = 1.f; int dropLeft = 0;
        OnePole dropLp[2];
        // vinyl
        OnePole sideLp, wearLp[2];
        Biquad rumbleHp[2], wearLoss[2];
        Biquad clickRes[2]; float clickEnv = 0, clickDecay = 0, clickPanL = 1, clickPanR = 1, clickAmp = 0;
        Biquad popRes[2]; float popEnv = 0, popDecay = 0, popAmp = 0;
        OnePole rumbleLp;
        float rumbleState = 0;
        // sampler
        float compEnv = 0;
        Biquad aaf[2], recon[2];
        double holdPh = 0;
        float held[2]{};
        // shared
        Biquad toneLp[2];
        OnePole hissLp[2], hissHp[2], surfLp[2];
        float follow = 0, silence = 0, noiseGate = 1.f;
    };

    class Effects
    {
    public:
        void prepare( double sampleRate, int maxBlock );
        void reset();
        // in-place, stereo (mono buffers work too). Settings can change every block; knobs are smoothed.
        void process( juce::AudioBuffer<float>& buffer, const Settings& s );
        bool isIdle() const; // all off (and faded out): the sound passes through untouched

    private:
        void drive( float* l, float* r, int n, const Settings& from );
        void mod( float* l, float* r, int n, const Settings& from );
        void delay( float* l, float* r, int n, const Settings& from );
        void reverb( float* l, float* r, int n, const Settings& from );
        Lofi lofi;
        void processChunk( float* l, float* r, int n, const Settings& target );

        float sr = 48000.f;
        Settings cur{}; // smoothed copy (switches fade in and out, so turning an effect off never clicks)
        bool first = true;
        std::vector<float> monoScratch;

        // drive: the OpenBeatz tube amp (shared with the e-piano's Tine 3.0 / Reed 3.0)
        obz::TubeAmp driveAmp;
        std::vector<float> wetL, wetR;
        OnePole driveTone[2], driveDc[2];
        // mod
        double lfo = 0;
        float apState[2][8]{};
        float phaserFb[2]{};
        Delay modLine[2];
        // delay
        Delay dl[2];
        OnePole dlTone[2];
        float dlTime = 0.3f; // smoothed seconds
        double wow = 0;
        // reverb
        struct Comb { Delay d; float store = 0; int len = 1; };
        struct AllPass { Delay d; int len = 1; };
        std::array<Comb, 8> comb[2];
        std::array<AllPass, 4> ap[2];
        Delay preDelay[2];
        // spring: a loop of dispersive all-passes ("chirp") + delay
        float springAp[2][12]{};
        Delay springLoop[2];
        OnePole springLp[2], springHp[2];
        float springFb[2]{};
        int reverbKindBuilt = -1;
        void buildReverb( int kind );
    };
}
