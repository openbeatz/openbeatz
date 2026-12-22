// OB Amp: guitar and bass amps, each modelled from its own circuit, plus the speaker cabinet and the
// pedals that sit in front of an amp. Plain C++17, no JUCE (so it can move to KICK or a Pi unchanged).
// SPDX-License-Identifier: AGPL-3.0-or-later
//
//   input -> Level match -> Gate -> Comp -> Auto-wah -> Drive pedal
//         -> [4x oversampled] the amp's preamp tubes, tone stack and volume where its circuit has
//            them, its spring reverb (sent and returned inside the amp, so the drip goes through
//            the tubes and the speaker like on the real amp), its phase inverter, its power tubes
//            (with or without negative feedback, fixed or cathode bias) working into the speaker's
//            real load, the power supply that sags under them and drags the whole amp with it,
//            output transformer
//         -> speaker cabinet + mic (a measured-style speaker response, as a short impulse) -> Level
//
// The preamp tubes are the shared OpenBeatz 12AX7 model (plugins/common/OBZTube.h: Koren curve,
// grid-conduction bloom). The power section here is a guitar power stage (pentodes, feedback, bias
// shift, sag); names are our own, the circuits are the classics they are modelled on:
//   Clean  blackface reverb combo     Warm  5E3-style tweed      Drive  plexi-style 100 W head
//   Bass   valve bass amp (with clean lows blended)
#pragma once

#include "obloops/amp/AmpDsp.h"
#include "obloops/instruments/common/OBZTube.h"
#include "obloops/amp/SpringTank.h"
#include <array>
#include <vector>

namespace obzamp
{
    enum AmpModel { Clean, Warm, Drive, BassAmp, NumAmpModels };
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
        bool  springOn = false; float spring = 0.3f; // the amp's own spring reverb (0..1 = the reverb knob)
        // OB Loops: bass / mid / treble pots in place of Tone / Body (0.5 = the amp as voiced), and the trem
        bool  eq = false; float bass = 0.5f, mid = 0.5f, treble = 0.5f;
        float trem = 0.f, tremRate = 0.4f; // intensity 0..1, speed 0..1 (about 1.5 .. 9 Hz)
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
        // b: this stage's supply, 1 = at rest (a sagging supply gives less headroom)
        float process( float v, float deg, float bias, float b = 1.f );

    private:
        OnePole cap, miller;
        float   shift = 0, kCharge = 0, kLeak = 1;
    };

    // A guitar power stage: two power pentodes in push-pull. Each conducts from cutoff with a
    // 3/2-power law and flattens out at the top (plate knee). The bias sets how much they overlap
    // (class AB) or both run all the time (class A). Cathode bias: the bias moves colder as you play
    // harder, so it squeezes and blooms. Grid conduction charges the coupling caps (blocking).
    // The power supply: the rectifier and first filter cap feed the plates, a dropping resistor and
    // second cap feed the screens, a third RC the preamp. Playing draws current: the plates sag
    // quickly, the screens more slowly (and hard once the plates bottom out, which is where a tube
    // amp's squeeze and bloom come from), the preamp last and least. The tubes work into a real
    // speaker's load: its impedance peaks at the cone's resonance and rises with the voice coil, and
    // the output follows it unless negative feedback holds it flat (blackface, plexi) or there is
    // none (tweed). Negative feedback with presence letting more highs through.
    struct PowerStage
    {
        float bias = 0.3f, knee = 1.6f, asym = 0.f; // asym: mismatch between the two sides (2nd harmonic)
        float nfb = 0.f, presence = 0.f, cathAmt = 0.f;
        float plateDrop = 0.1f, screenDrop = 0.1f, screenKnee = 0.6f; // supply: how far it sags under load
        void  prepare( float overRate, float plateMs, float screenMs, float preMs, float resDb, float resHz, float resQ, float coilDb );
        void  reset();
        float process( float u );
        float preSupply() const { return vPre; } // the preamp's supply, 1 = at rest

    private:
        float tube( float v ) const;
        float kP = 0, kS = 0, kPre = 0, kCath = 0, kCharge = 0, kLeak = 1, norm = 1, gridTh = 1;
        float vP = 1, vS = 1, vPre = 1, cath = 0, gridA = 0, gridB = 0, fb = 0;
        OnePole presHp, fbLp;
        BiquadD res, coil; // the speaker's load
    };

    class AmpEngine
    {
    public:
        void prepare( double sampleRate, int maxBlock );
        void reset();
        // Mono, in place (a guitar is one signal). Settings may change every block; knobs glide.
        void process( float* x, int n, const AmpSettings& s );
        using Over = obz::tube::Oversampler2x; // OB Loops: 2x on the MPC's processor (OB Amp: 4x)
        static int latency() { return Over::latency(); }
        float gateOpen() const { return gateGain; }
        float reduction() const { return compGr; }

       #ifdef OBZ_AMP_DEBUG
        float dbgPeak[3]{}, dbgStage[4]{}; // stack out, inverter out, power out; each tube's output (before its gain)
       #endif
    private:
        void  voice( const AmpSettings& s, bool force );
        float tubes( float x ); // one oversampled sample through the amp's circuit
        void  pedals( float* x, int n, const AmpSettings& s );
        void  buildCab( int cab, std::vector<float>& out );
        void  trem( float* x, int n, const AmpSettings& s );

        float sr = 48000.f, fo = 192000.f;
        int   maxN = 512;
        Over  os;

        // circuit
        int   model = -1, curCab = -1;
        float gain = -1, tone = -1, body = -1, bass = -1, mid = -1, treble = -1;
        bool  eqOn = false;
        GridStage v[4];
        float mu[4]{}, kShelf[4]{}; // stage gain, and how much of it the lows lose (partial cathode bypass)
        OnePole kHp[4];
        float bias[4]{}, deg[4]{};  // extra grid bias (a cold stage clips early on one side); cathode degeneration
        int   stages = 2;
        ToneStack stack;
        OnePole toneLp, bodyShelf, inHp, brightHp, tightHp, otHp, otLp, diLp, dc1, dc2;
        float volPot = 1, brightAmt = 0, brightPot = 1, piHead = 1, piAsym = 0, pwrDrive = 1, outGain = 1, diBlend = 0, bodyAmt = 0;
        float masterPot = 1, inGain = 1, outLevel = 1, cfHead = 0, otSat = 0, preFeel = 0;
        PowerStage power;
        OnePole otLow;

        // the amp's spring reverb: sent from inside the circuit, returned a little later
        SpringTank tank;
        bool  tankOn = false;
        float revMix = 0, revMixTarget = 0, wetPrev = 0;
        int   osCount = 0;
        OnePole revLp1, revLp2;
        std::array<float, 256> revIn{}, revWet{};

        // pedals
        Follower gateEnv, compEnv, wahEnv;
        float gateGain = 1, gateHold = 0, compGr = 0;
        float svfLow = 0, svfBand = 0;
        obz::TubeAmp drivePedal;
        Biquad driveHp, driveLp;
        std::array<float, 4096> tmp{};
        std::array<float, 128> dryDelay{};
        int dryPos = 0;

        // cabinet: a minimum-phase impulse built from the speaker's response (all of them built in
        // prepare(), so changing amps never allocates)
        std::array<std::vector<float>, NumCabinets> cabs;
        const std::vector<float>* ir = nullptr;
        std::vector<float> hist;
        int histPos = 0;
        // trem: a lamp and a light cell, the way an optical trem breathes; a mid control for amps without one
        double tremPhase = 0;
        float  tremCell = 0, tremAtt = 0, tremRel = 0;
        Biquad midEq;
        float  midDb = 1e9f;
    };
}
