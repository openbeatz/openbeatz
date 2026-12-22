// A spring reverb tank, the way the classic amp reverbs are built: a tube driver pushes a coil that
// shakes springs, and a pickup coil at the far end hears them. Plain C++17, no JUCE.
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// What makes a spring sound like a spring is dispersion: on a coiled spring the low notes travel
// faster than the high ones, so every echo arrives as a rising chirp (the "drip"), and the echoes
// bounce back and forth along the spring, each one more smeared than the last. Model after the
// published spring reverb research (Välimäki, Parker and Abel, "Parametric spring reverberation
// effect", JAES 2010; Parker, "Efficient dispersion generation structures for spring reverb
// emulation", EURASIP 2011): per spring, a feedback loop of a long chain of stretched all-pass
// filters (the dispersion: group delay rising to a peak at the spring's transition frequency),
// a delay line for the travel time with a slow random wobble, and the losses (band limit,
// damping). A second, quieter loop with plain all-passes makes the high, splashy chirps above it.
// Three springs of slightly different lengths, as in a long three-spring tank, summed at the
// pickup. The driver saturates softly when you turn the reverb up, as the real driver tube and
// its transformer do (the "surf" splash).
//
// Built to sit inside an amp: the wet signal of a block depends only on input from before that
// block (the springs are at least 15 ms long), so an amp can read it first, mix it into its circuit,
// then feed the block's input in. read() then write(), at most maxChunk() samples at a time.
#pragma once

#include "obloops/amp/AmpDsp.h"
#include <array>
#include <cstdint>
#include <vector>

namespace obzamp
{
    class SpringTank
    {
    public:
        void prepare( double sampleRate );
        void reset();
        static int maxChunk() { return 256; }
        // Reverb knob 0..1: how hard the driver pushes the springs, and how much comes back.
        void setDwell( float dwell ) { dwellTarget = std::clamp( dwell, 0.f, 1.f ); }
        void read( float* wet, int n );                    // the springs' output for the next n samples
        void write( const float* in, const float* wet, int n ); // the dry signal for those samples (wet: what read gave)
        // For effects use: in -> wet, n any length.
        void process( const float* in, float* wet, int n );

    private:
        struct Spring
        {
            int   k = 6, M = 100;          // stretch, chain length
            float a = 0.6f;                // all-pass coefficient
            std::vector<float> axy;        // chain state: M stages x k samples, x and y side by side
            int   ap = 0;
            std::vector<float> line, back; // travel time: to the pickup end, and back again
            int   w = 0, mask = 0, bw = 0;
            float len = 2000, wob = 0, wobT = 0, wobV = 0;
            float g = 0.9f;
            Biquad lp, hp;                 // band limit and damping inside the loop
            OnePole damp;
            // splash: plain all-pass chain, quieter, its own loop
            std::array<float, 48> hx{}, hy{};
            std::vector<float> hline;
            int   hw = 0, hmask = 0;
            float hlen = 1500, hg = 0.8f;
            Biquad hbp;
            std::array<float, 256> yb{}, hb{}; // this chunk's loop outputs, for the feedback
            uint32_t rnd = 1;
        };

        float tap( const std::vector<float>& b, int wpos, int mask, float ago ) const;
        float sr = 48000;
        std::array<Spring, 3> springs;
        Biquad inHp, inLp, outHp, outPk;
        float dwell = 0.5f, dwellTarget = 0.5f, norm = 1;
        std::vector<float> tmpWet;
    };
}
