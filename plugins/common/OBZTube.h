// OpenBeatz tube amp. SPDX-License-Identifier: AGPL-3.0-or-later
//
// A small model of a real valve amp, built stage by stage so the feel comes from the same places it
// does in the hardware:
//
//   input -> [4x oversampled]
//     cathode-bypass shelf (lows push the tube less: tight bass)
//     -> coupling cap + grid conduction (hard hits charge the cap and shift the bias: the "bloom")
//     -> triode 1 (12AX7 curve solved from the tube's own equations: soft, uneven, mostly 2nd harmonic)
//     -> Miller roll-off + interstage coupling cap
//     -> triode 2 (fed inverted, as in a real amp, so the two stages' asymmetries interleave)
//     -> push-pull power stage with power-supply sag (big chords squeeze, then breathe back)
//     -> output transformer (no deep lows, soft top)
//   -> [back to the host rate]
//
// Plain C++17, no JUCE: the e-piano engine and the Stage/Studio effects both use it.
// Drive 0 is clean with the amp "on" (a trace of warmth on the hardest hits), the bottom half of the
// knob goes up to the edge of break-up (mostly feel: compression, thickness), and real crunch only
// comes in past about 70%. The output level stays about the same across the knob.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace obz
{
    class TubeAmp
    {
    public:
        static constexpr int kOver = 4; // oversampling: keeps the overtones the tube makes from folding back (the "fizzy, digital" edge)

        void prepare( double SampleRate )
        {
            fs = SampleRate > 0 ? (float)SampleRate : 48000.f;
            fo = fs * kOver;
            table(); // build the triode curve once
            designFir();
            reset();
            setFilters();
        }
        void reset()
        {
            for( auto& c : ch ) c = Channel{};
            smDrive = drive, smWarm = warmth;
            setFilters();
        }

        // 0..1. See the header comment for the taper.
        void setDrive( float D ) { drive = std::clamp( D, 0.f, 1.f ); }
        // 0 = bright and articulate (tight lows, open top) .. 0.5 natural .. 1 = warm and fuzzy
        // (lows push the tube first, more 2nd harmonic, more sag, earlier top roll-off).
        void setWarmth( float W ) { warmth = std::clamp( W, 0.f, 1.f ); }
        // How much the amp "gives" on loud playing (supply sag + bias shift), 0..1, 0.5 = a typical
        // keys amp. 0 is stiff, 1 is spongy.
        void setFeel( float F ) { feel = std::clamp( F, 0.f, 1.f ); }

        // In place, stereo (R may equal L for mono, or be null).
        void process( float* L, float* R, int N )
        {
            if( std::fabs( smWarm - warmth ) > 0.002f ) { smWarm += 0.25f * ( warmth - smWarm ); setFilters(); }
            const float d0 = smDrive, d1 = drive;
            smDrive = drive;
            const int nch = R && R != L ? 2 : 1;
            float* io[2] = { L, R };
            for( int i = 0; i < N; ++i )
            {
                const float d = d0 + ( d1 - d0 ) * (float)( i + 1 ) / (float)N;
                const Gains g = gains( d );
                for( int c = 0; c < nch; ++c )
                {
                    Channel& s = ch[(size_t)c];
                    // up: push the new sample into the history, make kOver phases
                    s.up[s.upPos] = io[c][i];
                    s.upPos       = ( s.upPos + 1 ) % kTapsPer;
                    float acc     = 0.f;
                    for( int ph = 0; ph < kOver; ++ph )
                    {
                        float x = 0.f;
                        for( int t = 0; t < kTapsPer; ++t )
                            x += poly[ph][t] * s.up[( s.upPos + kTapsPer - 1 - t ) % kTapsPer];
                        x *= (float)kOver;
                        const float y = amp( s, x, g );
                        // down: low-pass and keep one in kOver
                        s.dn[s.dnPos] = y;
                        s.dnPos       = ( s.dnPos + 1 ) % kTaps;
                        if( ph == kOver - 1 )
                        {
                            for( int t = 0; t < kTaps; ++t ) acc += fir[t] * s.dn[( s.dnPos + kTaps - 1 - t ) % kTaps];
                        }
                    }
                    io[c][i] = acc;
                }
            }
        }

        // Latency in host samples (the oversampling filters), for hosts that compensate.
        static constexpr int latency() { return kTaps / kOver; }

    private:
        // ---- the triode ----
        // Koren's 12AX7 model, in a common-cathode stage: B+ 250 V, 100k plate load, cathode bias
        // -1.3 V. For each grid voltage the plate voltage is solved (bisection), then the curve is
        // centred at the resting point and scaled to unit gain, so T(x) ~ x for small x. Positive
        // grid voltages are limited the way grid current limits them through the grid stopper.
        static constexpr int   kTab = 4096;
        static constexpr float kLo = -12.f, kHi = 6.f;
        static const std::array<float, kTab + 1>& table()
        {
            static const std::array<float, kTab + 1> t = []
            {
                std::array<float, kTab + 1> a{};
                const double mu = 100, ex = 1.4, kg1 = 1060, kp = 600, kvb = 300, B = 250, Ra = 100e3, bias = -1.3;
                auto ip = [&]( double eg, double ep )
                {
                    const double e1 = ep / kp * std::log1p( std::exp( kp * ( 1 / mu + eg / std::sqrt( kvb + ep * ep ) ) ) );
                    return e1 > 0 ? 2 * std::pow( e1, ex ) / kg1 * 1e-3 : 0.0;
                };
                auto plate = [&]( double vg )
                {
                    double eg = bias + vg;
                    if( eg > 0 ) eg = 0.45 * std::tanh( eg / 0.45 ); // grid current through the stopper
                    double lo = 0, hi = B;
                    for( int k = 0; k < 60; ++k )
                    {
                        const double m = 0.5 * ( lo + hi );
                        ( m + Ra * ip( eg, m ) > B ? hi : lo ) = m;
                    }
                    return 0.5 * ( lo + hi );
                };
                const double p0 = plate( 0 ), g0 = ( plate( -0.01 ) - plate( 0.01 ) ) / 0.02;
                for( int i = 0; i <= kTab; ++i )
                {
                    const double vg = kLo + ( kHi - kLo ) * i / kTab;
                    a[(size_t)i] = (float)( ( p0 - plate( vg ) ) / g0 );
                }
                return a;
            }();
            return t;
        }
        static float triode( float x )
        {
            const auto& t = table();
            float       f = ( x - kLo ) * ( (float)kTab / ( kHi - kLo ) );
            if( f <= 0.f ) return t[0];
            if( f >= (float)kTab ) return t[kTab];
            const int i = (int)f;
            f -= (float)i;
            return t[(size_t)i] + f * ( t[(size_t)i + 1] - t[(size_t)i] );
        }

        // ---- oversampling filters: one windowed-sinc low-pass, used polyphase on the way up ----
        static constexpr int kTapsPer = 16, kTaps = kTapsPer * kOver;
        float                fir[kTaps]{};
        float                poly[kOver][kTapsPer]{};
        void designFir()
        {
            const float fc = 0.5f / kOver * 0.9f; // a little under the host's Nyquist
            float       sum = 0;
            for( int i = 0; i < kTaps; ++i )
            {
                const float n = (float)i - 0.5f * ( kTaps - 1 );
                const float s = n == 0.f ? 2 * fc : std::sin( 6.2831853f * fc * n ) / ( 3.14159265f * n );
                const float w = 0.42f - 0.5f * std::cos( 6.2831853f * i / ( kTaps - 1 ) ) + 0.08f * std::cos( 12.566371f * i / ( kTaps - 1 ) );
                fir[i] = s * w, sum += fir[i];
            }
            for( auto& f : fir ) f /= sum;
            for( int ph = 0; ph < kOver; ++ph )
                for( int t = 0; t < kTapsPer; ++t ) poly[ph][t] = fir[t * kOver + ph];
        }

        // ---- the amp, one oversampled sample at a time ----
        struct OnePole
        {
            float a{ 0 }, z{ 0 };
            float lp( float x ) { return z += a * ( x - z ); }
            float hp( float x ) { return x - lp( x ); }
        };
        struct Channel
        {
            float   up[kTapsPer]{}, dn[kTaps]{};
            int     upPos{ 0 }, dnPos{ 0 };
            OnePole kShelf, restore, cap1, miller1, cap2, miller2, otHp, otLp;
            float   bias1{ 0 }, bias2{ 0 }, sag{ 0 };
        };
        std::array<Channel, 2> ch;

        struct Gains
        {
            float in, k2, pwr, out;
        };
        // The Drive taper: input level into the first tube (in volts at its grid for a full-scale
        // signal) and how hard the second and power stages are pushed, plus make-up so the output
        // stays about as loud.
        Gains gains( float d ) const
        {
            Gains g;
            const float t = d * d;
            g.in  = 0.35f * std::pow( 60.f, d * ( 0.55f + 0.45f * d ) ); // 0.35 V .. ~21 V
            g.k2  = 0.6f + 2.4f * t;                                     // second stage
            g.pwr = 0.35f + 0.9f * t;                                    // power stage
            // make-up: undo the gain while the amp is clean, and partly the squeeze once it breaks up
            // Make-up, measured: the chain's clean gain undone, then the squeeze at a typical playing
            // level (about -10 dBFS peaks) put back, so turning Drive up changes the tone, not the volume.
            g.out = 1.f / ( g.in * g.pwr ) * makeup( d );
            return g;
        }

        static float makeup( float d )
        {
            static const float db[11] = { -0.81f, -0.80f, -0.80f, -0.78f, -0.75f, 0.17f, 2.27f, 6.22f, 11.71f, 18.18f, 25.00f };
            const float f = std::clamp( d, 0.f, 1.f ) * 10.f;
            const int   i = std::min( 9, (int)f );
            return std::pow( 10.f, ( db[i] + ( f - (float)i ) * ( db[i + 1] - db[i] ) ) / 20.f );
        }

        float amp( Channel& s, float x, const Gains& g )
        {
            const float w = smWarm, fl = feel;
            // Cathode bypass: the stage has less gain in the lows, so the bass doesn't mush the tube.
            // Warm lets more low end in (a thicker, furrier break-up), bright cuts it.
            const float lowCut = 0.75f - 0.6f * w; // 0.75 bright .. 0.15 warm (amount of the lows taken off)
            float       v = x * g.in;
            v -= lowCut * s.kShelf.lp( v );

            // Stage 1: coupling cap + grid conduction. Above the grid's conduction point the cap
            // charges quickly and shifts the bias down; it bleeds back through the grid leak over
            // ~80 ms. Hard hits squeeze, then the tone opens back up.
            float vg = v - s.bias1;
            if( vg > 0.25f ) s.bias1 += kCharge * ( 0.3f + 0.7f * fl ) * ( vg - 0.25f );
            s.bias1 *= kLeak;
            float y = triode( vg );
            y = s.cap1.hp( s.miller1.lp( y ) );

            // Stage 2, inverted.
            float v2 = -y * g.k2 - s.bias2;
            if( v2 > 0.25f ) s.bias2 += kCharge * ( 0.3f + 0.7f * fl ) * ( v2 - 0.25f );
            s.bias2 *= kLeak;
            y = -triode( v2 ) / g.k2;
            y = s.cap2.hp( s.miller2.lp( y ) );

            // Power stage: push-pull (two tubes, each handling one half of the wave, a little
            // overlap in the middle). Sag: loud playing drains the supply, so headroom drops and
            // the level dips, then recovers.
            const float sagAmt = ( 0.15f + 0.6f * fl ) * ( 0.6f + 0.6f * w );
            const float head   = 1.f / ( 1.f + sagAmt * s.sag );
            const float u      = y * g.pwr / head;
            const float pp     = ( triode( u - kAB ) - triode( -u - kAB ) ) * ppNorm;
            const float m      = std::fabs( pp );
            s.sag += ( m - s.sag ) * ( m > s.sag ? kSagA : kSagR );
            float o = pp * head;

            // Tone stack: put back the lows the cathode shelf held out of the tubes, so Warmth changes
            // how the amp breaks up, not the clean balance.
            o += lowCut / ( 1.f - lowCut ) * s.restore.lp( o );
            // Output transformer: no deep lows, a soft top.
            o = s.otLp.lp( s.otHp.hp( o ) );
            return o * g.out;
        }

        static constexpr float kAB = 0.9f; // power tubes' resting bias (class AB, a little overlap)
        float ppNorm{ 1 };
        float kCharge{ 0 }, kLeak{ 1 }, kSagA{ 0 }, kSagR{ 0 };

        void setFilters()
        {
            auto a = [&]( float hz ) { return 1.f - std::exp( -6.2831853f * hz / fo ); };
            const float w = smWarm;
            for( auto& c : ch )
            {
                c.kShelf.a  = a( 320.f );
                c.restore.a = a( 320.f );
                c.cap1.a    = a( 18.f + 40.f * ( 1.f - w ) );
                c.miller1.a = a( 14000.f - 7000.f * w );
                c.cap2.a    = a( 25.f + 50.f * ( 1.f - w ) );
                c.miller2.a = a( 11000.f - 5500.f * w );
                c.otHp.a    = a( 38.f );
                c.otLp.a    = a( 15000.f - 5000.f * w );
            }
            kCharge = 1.f - std::exp( -1.f / ( 0.0015f * fo ) );
            kLeak   = std::exp( -1.f / ( 0.08f * fo ) );
            kSagA   = 1.f - std::exp( -1.f / ( 0.02f * fo ) );
            kSagR   = 1.f - std::exp( -1.f / ( 0.22f * fo ) );
            const float e = 1e-3f;
            ppNorm      = 2.f * e / ( ( triode( e - kAB ) - triode( -e - kAB ) ) - ( triode( -e - kAB ) - triode( e - kAB ) ) );
        }

        float fs{ 48000 }, fo{ 192000 };
        float drive{ 0.3f }, warmth{ 0.5f }, feel{ 0.5f };
        float smDrive{ 0.3f }, smWarm{ 0.5f };
    };
} // namespace obz
