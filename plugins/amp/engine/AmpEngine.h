// OB Amp: guitar and bass amps, modelled stage by stage, plus the speaker cabinet and the pedals
// that sit in front of an amp. Plain C++17, no JUCE (so it can move to KICK or a Pi unchanged).
// SPDX-License-Identifier: AGPL-3.0-or-later
//
//   input -> Gate -> Comp -> Auto-wah -> Drive pedal
//         -> [4x oversampled] preamp tubes, the amp's own tone stack, power tubes with sag,
//            output transformer
//         -> cabinet (speaker + mic) -> Level
//
// The tubes are the shared OpenBeatz tube model (plugins/common/OBZTube.h): the same 12AX7 curve,
// grid-conduction bloom and push-pull sag as the e-piano and the Stage drive. Each amp type is a
// different circuit around them: how many stages, where the tone stack and volume sit, its
// coupling caps, bright cap, tone stack parts and power section. Names are our own.
#pragma once

#include "AmpDsp.h"
#include "OBZTube.h"
#include <array>

namespace obzamp
{
    enum AmpModel { Clean, Chime, Crunch, Lead, Jazz, BassAmp, NumAmpModels };
    enum Cabinet { CabOpen12, CabOpen212, CabVintage412, CabModern412, CabJazz, CabBass410, CabBass115, CabOff, NumCabinets };

    const char* ampName( int model );
    const char* ampBlurb( int model );
    const char* cabName( int cab );
    int defaultCab( int model );

    struct AmpSettings
    {
        int   model = Clean, cab = CabOpen12;
        float gain = 0.35f, tone = 0.5f, body = 0.5f, level = 0.5f; // knobs 0..1 (level 0.5 = 0 dB)
        bool  gateOn = false, compOn = false, wahOn = false, driveOn = false;
        float gate = 0.4f, comp = 0.5f, wah = 0.5f, drive = 0.5f;
    };

    class AmpEngine
    {
    public:
        void prepare( double sampleRate, int maxBlock );
        void reset();
        // Mono, in place (a guitar is one signal). Settings may change every block; knobs glide.
        void process( float* x, int n, const AmpSettings& s );
        static int latency() { return obz::tube::Oversampler4x::latency(); }
        float gateOpen() const { return gateGain; } // 0..1, for the panel
        float reduction() const { return compGr; }  // comp gain reduction in dB (negative)

    private:
        void voice( const AmpSettings& s, bool force );
        float tubes( float x );   // one oversampled sample through the amp
        void pedals( float* x, int n, const AmpSettings& s );
        void cabinet( float* x, int n );
        void buildCab( int cab );

        float sr = 48000.f, fo = 192000.f;
        int   maxN = 512;
        obz::tube::Oversampler4x os;
        obz::tube::Stage st[4];
        obz::tube::PushPull pp;
        ToneStack stack;
        OnePole inHp, brightHp, presence, otHp, otLp, dcOut, bassDi;
        Biquad tight;   // Lead: cuts the lows between stages, so high gain stays tight

        // smoothed state of the knobs and what the current voicing needs per sample
        int   curModel = -1, curCab = -1;
        float gain = -1, tone = -1, body = -1;
        float inGain = 1, volPot = 1, brightPot = 1, stageGain[4]{}, pwrDrive = 1, sagAmt = 0.4f, feel = 0.5f, asym = 0;
        float brightAmt = 0, presenceAmt = 0, outGain = 1, diBlend = 0, outLevel = 1;
        int   stages = 2, stackAfter = 0, volAfter = 0;

        // pedals
        Follower gateEnv, compEnv, wahEnv;
        float gateGain = 1, gateHold = 0, compGr = 0, compGain = 1;
        float svfLow = 0, svfBand = 0;
        obz::TubeAmp drivePedal;
        Biquad driveHp, driveLp;
        std::array<float, 4096> tmp{};

        // cabinet
        static constexpr int kCabBq = 7;
        Biquad cab[kCabBq];
        float  reflGain = 0;
        int    reflDelay = 0, reflPos = 0, reflPos2 = 0; // refl: [0,128) drive pedal dry delay, [128,256) cabinet bounce
        std::array<float, 256> refl{};
    };
}
