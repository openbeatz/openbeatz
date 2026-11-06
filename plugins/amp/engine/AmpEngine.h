// OB Amp: guitar and bass amps, each modelled from its own circuit, plus the speaker cabinet and the
// pedals that sit in front of an amp. Plain C++17, no JUCE (so it can move to KICK or a Pi unchanged).
// SPDX-License-Identifier: AGPL-3.0-or-later
//
//   input -> Level match -> Gate -> Comp -> Auto-wah -> Drive pedal
//         -> [4x oversampled] the amp's preamp tubes, tone stack and volume where its circuit has
//            them, its phase inverter, its power tubes (with or without negative feedback, fixed or
//            cathode bias, rectifier sag), output transformer
//         -> speaker cabinet + mic (a measured-style speaker response, as a short impulse) -> Level
//
// The preamp tubes are the shared OpenBeatz 12AX7 model (plugins/common/OBZTube.h: Koren curve,
// grid-conduction bloom). The power section here is a guitar power stage (pentodes, feedback, bias
// shift, sag); names are our own, the circuits are the classics they are modelled on:
//   Clean  blackface reverb combo     Warm  5E3-style tweed      Chime  class-A top-boost combo
//   Drive  plexi-style 100 W head     Lead  800-style with a cold-clipper stage
//   Jazz   warm, deep-headroom clean  Bass  valve bass amp (with clean lows blended)
#pragma once

#include "AmpDsp.h"
#include "OBZTube.h"
#include <array>
#include <vector>

namespace obzamp
{
    enum AmpModel { Clean, Warm, Chime, Drive, Lead, Jazz, BassAmp, NumAmpModels };
    enum Cabinet { CabOpen12, CabTweed12, CabBlue212, CabGreen412, CabV412, CabJazz15, CabBass410, CabBass115, CabOff, NumCabinets };

    const char* ampName( int model );
    const char* ampBlurb( int model );
    const char* cabName( int cab );
    int defaultCab( int model );

    struct AmpSettings
    {
        int   model = Clean, cab = CabOpen12;
        float gain = 0.35f, tone = 0.5f, body = 0.5f, level = 0.5f; // knobs 0..1 (level 0.5 = 0 dB)
        float trimDb = 0.f;  // input level match: how much your interface's signal is raised to pickup level
        bool  gateOn = false, compOn = false, wahOn = false, driveOn = false;
        float gate = 0.4f, comp = 0.5f, wah = 0.5f, drive = 0.5f;
    };

    // One preamp triode as a guitar amp drives it: the shared 12AX7 curve (obz::tube::triode), Miller
    // roll-off and the coupling cap to the next stage. Grid conduction starts where the grid really
    // reaches the cathode (about 1.1 V above rest), so a stage driven hard clips on both sides (cut-off
    // one way, the grid the other) instead of rectifying; past that the coupling cap charges and the
    // stage briefly biases colder (blocking: the bloom and the slight choke after a hard hit).
    struct GridStage
    {
        void  prepare( float overRate, float capHz, float millerHz );
        void  reset() { cap.z = miller.z = 0.f, shift = 0.f; }
        // v: grid swing (V); deg: 1 + gm * Rk for an unbypassed cathode (it takes a bigger swing before it
        // clips, at less gain); bias: extra grid bias in V (a cold stage cuts off early on one side)
        float process( float v, float deg, float bias );

    private:
        OnePole cap, miller;
        float   shift = 0, kCharge = 0, kLeak = 1;
    };

    // A guitar power stage: two power pentodes in push-pull. Each conducts from cutoff with a
    // 3/2-power law and flattens out at the top (plate knee). The bias sets how much they overlap
    // (class AB) or both run all the time (class A). Cathode bias: the bias moves colder as you play
    // harder, so it squeezes and blooms. Grid conduction charges the coupling caps (blocking). Supply
    // sag drops the headroom on big chords. Negative feedback from the speaker output stiffens and
    // cleans it until it runs out, with presence letting more highs through.
    struct PowerStage
    {
        float bias = 0.3f, knee = 1.6f, asym = 0.f; // asym: mismatch between the two sides (2nd harmonic)
        float nfb = 0.f, presence = 0.f, sagAmt = 0.3f, cathAmt = 0.f;
        void  prepare( float overRate, float sagAttackMs, float sagReleaseMs );
        void  reset();
        float process( float u );

    private:
        float tube( float v ) const;
        float kSagA = 0, kSagR = 0, kCath = 0, kCharge = 0, kLeak = 1, norm = 1, gridTh = 1;
        float sag = 0, cath = 0, gridA = 0, gridB = 0, fb = 0;
        OnePole presHp, fbLp;
    };

    class AmpEngine
    {
    public:
        void prepare( double sampleRate, int maxBlock );
        void reset();
        // Mono, in place (a guitar is one signal). Settings may change every block; knobs glide.
        void process( float* x, int n, const AmpSettings& s );
        static int latency() { return obz::tube::Oversampler4x::latency(); }
        float gateOpen() const { return gateGain; }
        float reduction() const { return compGr; }

       #ifdef OBZ_AMP_DEBUG
        float dbgPeak[3]{}, dbgStage[4]{}; // stack out, inverter out, power out; each tube's output (before its gain)
       #endif
    private:
        void  voice( const AmpSettings& s, bool force );
        float tubes( float x ); // one oversampled sample through the amp's circuit
        void  pedals( float* x, int n, const AmpSettings& s );
        void  buildCab( int cab );

        float sr = 48000.f, fo = 192000.f;
        int   maxN = 512;
        obz::tube::Oversampler4x os;

        // circuit
        int   model = -1, curCab = -1;
        float gain = -1, tone = -1, body = -1;
        GridStage v[4];
        float mu[4]{}, kShelf[4]{}; // stage gain, and how much of it the lows lose (partial cathode bypass)
        OnePole kHp[4];
        float bias[4]{}, deg[4]{};  // extra grid bias (a cold stage clips early on one side); cathode degeneration
        int   stages = 2;
        ToneStack stack;
        OnePole toneLp, bodyShelf, inHp, brightHp, tightHp, otHp, otLp, diLp, dc1, dc2;
        float volPot = 1, brightAmt = 0, brightPot = 1, piHead = 1, piAsym = 0, pwrDrive = 1, outGain = 1, diBlend = 0, bodyAmt = 0;
        float masterPot = 1, inGain = 1, outLevel = 1;
        PowerStage power;

        // pedals
        Follower gateEnv, compEnv, wahEnv;
        float gateGain = 1, gateHold = 0, compGr = 0;
        float svfLow = 0, svfBand = 0;
        obz::TubeAmp drivePedal;
        Biquad driveHp, driveLp;
        std::array<float, 4096> tmp{};
        std::array<float, 128> dryDelay{};
        int dryPos = 0;

        // cabinet: a minimum-phase impulse built from the speaker's response
        std::vector<float> ir, hist;
        int histPos = 0;
    };
}
