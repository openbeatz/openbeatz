// OB Preamp: the mic preamps vocals and acoustic instruments are recorded through, with a smooth
// vocal compressor and a de-esser. Plain C++17, no JUCE.
// SPDX-License-Identifier: AGPL-3.0-or-later
//
//   input -> Low cut -> [4x oversampled] input transformer -> gain stage -> output transformer
//         -> Body / Tone EQ (each type's own curves) -> Comp (opto style) -> De-ess -> Level
//
// Types (our own names, after the classic circuits they are modelled on):
//   Valve     a valve channel: two 12AX7 stages (the shared OpenBeatz tube model), warm and smooth
//   British   a class-A transistor console channel with big transformers: thick lows, silky top
//   American  a discrete op-amp console channel: punchy, forward upper mids, tight lows
//   Clean     a modern transformerless preamp: honest and open, almost no colour
#pragma once

#include "obloops/amp/AmpDsp.h"
#include "obloops/instruments/common/OBZTube.h"

namespace obzamp
{
    enum PreampType { Valve, British, American, CleanPre, NumPreampTypes };
    const char* preampName( int type );
    const char* preampBlurb( int type );

    struct PreampSettings
    {
        int   type = Valve;
        float drive = 0.3f, tone = 0.5f, body = 0.5f, level = 0.5f; // knobs 0..1
        bool  lowCut = true, compOn = true, deessOn = false;
        float comp = 0.35f, deess = 0.4f;
    };

    class PreampEngine
    {
    public:
        void prepare( double sampleRate, int maxBlock );
        void reset();
        void process( float* x, int n, const PreampSettings& s ); // one channel, in place
        static int latency() { return obz::tube::Oversampler4x::latency(); }
        float reduction() const { return gr; } // compressor gain reduction, dB (negative)
        float deessing() const { return dsGr; }

    private:
        void  setup( const PreampSettings& s, bool typeChanged );
        float colour( float x ); // one oversampled sample: transformers and the gain stage

        float sr = 48000.f, fo = 192000.f;
        int   type = -1;
        float drive = -1, tone = -1, body = -1;
        bool  lowCutOn = false;
        obz::tube::Oversampler4x os;
        obz::tube::Stage v1, v2;
        OnePole inLow, outLow, dc;
        float pre = 1, post = 1, ironIn = 0, ironOut = 0, stageK = 1;
        Biquad lowCut, eq[5];
        // comp
        float env = 0, grFast = 0, grSlow = 0, gr = 0, kAtt = 0, kFast = 0, kSlow = 0, kDet = 0;
        // de-ess
        Biquad sibBand, sibHp;
        float sibEnv = 0, fullEnv = 0, dsGain = 1, dsGr = 0, kSib = 0;
        float level = 1;
    };
}
