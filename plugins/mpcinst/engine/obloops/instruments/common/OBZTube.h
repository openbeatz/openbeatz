// OpenBeatz tube amp. SPDX-License-Identifier: AGPL-3.0-or-later
// OB Loops copy of plugins/common/OBZTube.h (owned by the OpenBeatz tube thread): only the
// oversampler's filters changed, to vectorised dot products for the MPC's processor.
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
// Plain C++17, no JUCE. The pieces are public so other amps can stack them their own way:
//   obz::tube::triode(v)     the 12AX7 curve (unit small-signal gain)
//   obz::tube::Stage         one gain stage: grid conduction / bias shift, triode, Miller LP, coupling cap
//   obz::tube::PushPull      the power stage with supply sag
//   obz::tube::Oversampler4x one channel of 4x up / down sampling around any per-sample function
//   obz::TubeAmp             the keys amp built from them (e-piano Drive, Stage/Studio overdrive)
// TubeAmp: Drive 0 is clean with the amp "on" (a trace of warmth on the hardest hits), the bottom half
// of the knob goes up to the edge of break-up (mostly feel: compression, thickness), and real crunch
// only comes in past about 70%. The output level stays about the same across the knob.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace obz
{
    namespace tube
    {
        // ---- the triode ----
        // Koren's 12AX7 model, in a common-cathode stage: B+ 250 V, 100k plate load, cathode bias
        // -1.3 V. For each grid voltage the plate voltage is solved (bisection), then the curve is
        // centred at the resting point and scaled to unit gain, so triode(x) ~ x for small x
        // (non-inverting; flip the sign yourself where a real stage inverts). Positive grid voltages
        // are limited the way grid current limits them through the grid stopper. Input in volts at
        // the grid: about -3 V reaches cut-off (soft), about +1.3 V grid conduction (firmer).
        static constexpr int   kTab = 4096;
        static constexpr float kLo = -12.f, kHi = 6.f;
        inline const std::array<float, kTab + 1>& table()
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
        inline float triode( float x )
        {
            const auto& t = table();
            float       f = ( x - kLo ) * ( (float)kTab / ( kHi - kLo ) );
            if( f <= 0.f ) return t[0];
            if( f >= (float)kTab ) return t[kTab];
            const int i = (int)f;
            f -= (float)i;
            return t[(size_t)i] + f * ( t[(size_t)i + 1] - t[(size_t)i] );
        }

        struct OnePole
        {
            float a{ 0 }, z{ 0 };
            void  set( float Hz, float Rate ) { a = 1.f - std::exp( -6.2831853f * Hz / Rate ); }
            float lp( float x ) { return z += a * ( x - z ); }
            float hp( float x ) { return x - lp( x ); }
        };

        // One triode gain stage, run at the oversampled rate. In: volts at the grid.
        // Grid conduction: above ~0.25 V the coupling cap charges quickly (1.5 ms) and shifts the bias
        // down; it bleeds back through the grid leak over ~80 ms. Hard hits squeeze, then the tone opens
        // back up. Feel 0..1 sets how strongly. Then the triode, the Miller-capacitance roll-off and
        // the coupling cap to the next stage. Out: about the same scale as in (unit small-signal gain),
        // not inverted.
        struct Stage
        {
            OnePole miller, cap;
            float   bias{ 0 }, kCharge{ 0 }, kLeak{ 1 };
            void prepare( float OverRate, float CapHz, float MillerHz )
            {
                setFilters( OverRate, CapHz, MillerHz );
                kCharge = 1.f - std::exp( -1.f / ( 0.0015f * OverRate ) );
                kLeak   = std::exp( -1.f / ( 0.08f * OverRate ) );
            }
            // Change the filters without clearing the stage (no click).
            void setFilters( float OverRate, float CapHz, float MillerHz ) { cap.set( CapHz, OverRate ), miller.set( MillerHz, OverRate ); }
            void reset() { miller.z = cap.z = 0.f, bias = 0.f; }
            float process( float v, float Feel )
            {
                const float vg = v - bias;
                if( vg > 0.25f ) bias += kCharge * ( 0.3f + 0.7f * Feel ) * ( vg - 0.25f );
                bias *= kLeak;
                return cap.hp( miller.lp( triode( vg ) ) );
            }
        };

        // Push-pull power stage: two tubes, each handling one half of the wave with a little overlap in
        // the middle (class AB). Sag: loud playing drains the supply, so headroom drops and the level
        // dips, then recovers (20 ms down, 220 ms back). In: drive into the power tubes (unit
        // small-signal gain; about 1 starts to compress). SagAmount 0..~1.
        struct PushPull
        {
            static constexpr float kAB = 0.9f; // power tubes' resting bias
            float sag{ 0 }, kSagA{ 0 }, kSagR{ 0 }, norm{ 1 };
            void prepare( float OverRate )
            {
                kSagA = 1.f - std::exp( -1.f / ( 0.02f * OverRate ) );
                kSagR = 1.f - std::exp( -1.f / ( 0.22f * OverRate ) );
                const float e = 1e-3f;
                norm = e / ( triode( e - kAB ) - triode( -e - kAB ) );
            }
            void reset() { sag = 0.f; }
            float process( float u, float SagAmount )
            {
                const float head = 1.f / ( 1.f + SagAmount * sag );
                const float v    = u / head;
                const float pp   = ( triode( v - kAB ) - triode( -v - kAB ) ) * norm;
                const float m    = std::fabs( pp );
                sag += ( m - sag ) * ( m > sag ? kSagA : kSagR );
                return pp * head;
            }
        };

        // 4x oversampling for one channel: windowed-sinc low-pass (64 taps), polyphase on the way up.
        // process() calls PerOversample(float) -> float for each of the 4 oversampled values of each
        // input sample, in place.
        // OB Loops: any factor (Oversampler4x as before; the amp runs Oversampler2x on the MPC)
        template <int Over, int TapsPer>
        struct OversamplerN
        {
            static constexpr int kOver = Over, kTapsPer = TapsPer, kTaps = kTapsPer * kOver;
            static int latency() { return kTaps / kOver; } // in host samples

            void prepare()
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
                    for( int t = 0; t < kTapsPer; ++t ) poly[ph][t] = fir[t * kOver + ph] * (float)kOver;
                // OB Loops: the same taps reversed, so each filter is one straight dot product
                for( int ph = 0; ph < kOver; ++ph )
                    for( int t = 0; t < kTapsPer; ++t ) polyR[ph][t] = poly[ph][kTapsPer - 1 - t];
                for( int t = 0; t < kTaps; ++t ) firR[t] = fir[kTaps - 1 - t];
                reset();
            }
            void reset()
            {
                std::memset( up, 0, sizeof( up ) ), std::memset( dn, 0, sizeof( dn ) );
                upPos = dnPos = 0;
            }
            template <class F>
            float processSample( float In, F&& PerOversample )
            {
                // Histories are stored twice in a row, so each filter reads one straight run.
                up[upPos] = up[upPos + kTapsPer] = In;
                const float* h = up + upPos + 1; // h[kTapsPer-1] is the newest
                upPos = ( upPos + 1 ) % kTapsPer;
                for( int ph = 0; ph < kOver; ++ph )
                {
                    const float x = vdot( polyR[ph], h, kTapsPer );
                    const float y = PerOversample( x );
                    dn[dnPos] = dn[dnPos + kTaps] = y;
                    dnPos = ( dnPos + 1 ) % kTaps;
                }
                const float* d = dn + dnPos; // d[kTaps-1] is the newest
                return vdot( firR, d, kTaps );
            }
            template <class F>
            void process( float* X, int N, F&& PerOversample )
            {
                for( int i = 0; i < N; ++i ) X[i] = processSample( X[i], PerOversample );
            }

            float fir[kTaps]{}, poly[kOver][kTapsPer]{}, firR[kTaps]{}, polyR[kOver][kTapsPer]{};
            static float vdot( const float* a, const float* b, int n )
            {
                typedef float V4 __attribute__( ( vector_size( 16 ) ) );
                V4 s0 = { 0, 0, 0, 0 }, s1 = { 0, 0, 0, 0 };
                for( int k = 0; k + 8 <= n; k += 8 ) // n is 16 or 64
                {
                    V4 a0, b0, a1, b1;
                    __builtin_memcpy( &a0, a + k, 16 ), __builtin_memcpy( &b0, b + k, 16 );
                    __builtin_memcpy( &a1, a + k + 4, 16 ), __builtin_memcpy( &b1, b + k + 4, 16 );
                    s0 += a0 * b0, s1 += a1 * b1;
                }
                s0 += s1;
                return s0[0] + s0[1] + s0[2] + s0[3];
            }
            float up[2 * kTapsPer]{}, dn[2 * kTaps]{};
            int   upPos{ 0 }, dnPos{ 0 };
        };
        using Oversampler4x = OversamplerN<4, 16>;
        using Oversampler2x = OversamplerN<2, 24>;
    } // namespace tube

    class TubeAmp
    {
    public:
        static constexpr int kOver = tube::Oversampler4x::kOver;

        void prepare( double SampleRate )
        {
            fs = SampleRate > 0 ? (float)SampleRate : 48000.f;
            fo = fs * kOver;
            tube::table(); // build the triode curve once
            for( auto& c : ch )
            {
                c.os.prepare();
                c.st1.prepare( fo, 30.f, 10000.f ), c.st2.prepare( fo, 30.f, 10000.f );
                c.pp.prepare( fo );
            }
            reset();
        }
        void reset()
        {
            for( auto& c : ch )
            {
                c.os.reset(), c.st1.reset(), c.st2.reset(), c.pp.reset();
                c.kShelf.z = c.restore.z = c.otHp.z = c.otLp.z = 0.f;
            }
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
            if( N <= 0 ) return;
            if( std::fabs( smWarm - warmth ) > 0.002f ) { smWarm += 0.25f * ( warmth - smWarm ); setFilters(); }
            // Drive glides across the block (gains worked out at both ends, then interpolated).
            const Gains g0 = gains( smDrive ), g1 = gains( drive );
            smDrive = drive;
            const int nch = R && R != L ? 2 : 1;
            float* io[2] = { L, R };
            for( int c = 0; c < nch; ++c )
            {
                Channel& s = ch[(size_t)c];
                for( int i = 0; i < N; ++i )
                {
                    const float t = (float)( i + 1 ) / (float)N;
                    Gains g;
                    g.in = g0.in + t * ( g1.in - g0.in ), g.k2 = g0.k2 + t * ( g1.k2 - g0.k2 );
                    g.pwr = g0.pwr + t * ( g1.pwr - g0.pwr ), g.out = g0.out + t * ( g1.out - g0.out );
                    io[c][i] = s.os.processSample( io[c][i], [&]( float x ) { return amp( s, x, g ); } );
                }
            }
        }

        // Latency in host samples (the oversampling filters), for hosts that compensate.
        static int latency() { return tube::Oversampler4x::latency(); }

    private:
        struct Channel
        {
            tube::Oversampler4x os;
            tube::Stage         st1, st2;
            tube::PushPull      pp;
            tube::OnePole       kShelf, restore, otHp, otLp;
        };
        std::array<Channel, 2> ch;

        struct Gains
        {
            float in, k2, pwr, out;
        };
        // The Drive taper: input level into the first tube (in volts at its grid for a full-scale
        // signal) and how hard the second and power stages are pushed, plus make-up so the output
        // stays about as loud.
        static Gains gains( float d )
        {
            Gains g;
            const float t = d * d;
            g.in  = 0.35f * std::pow( 60.f, d * ( 0.55f + 0.45f * d ) ); // 0.35 V .. ~21 V
            g.k2  = 0.6f + 2.4f * t;                                     // second stage
            g.pwr = 0.35f + 0.9f * t;                                    // power stage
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

            float y = s.st1.process( v, fl );           // stage 1
            y = -s.st2.process( -y * g.k2, fl ) / g.k2; // stage 2, inverted

            const float sagAmt = ( 0.15f + 0.6f * fl ) * ( 0.6f + 0.6f * w );
            float       o      = s.pp.process( y * g.pwr, sagAmt );

            // Tone stack: put back the lows the cathode shelf held out of the tubes, so Warmth changes
            // how the amp breaks up, not the clean balance.
            o += lowCut / ( 1.f - lowCut ) * s.restore.lp( o );
            // Output transformer: no deep lows, a soft top.
            o = s.otLp.lp( s.otHp.hp( o ) );
            return o * g.out;
        }

        void setFilters()
        {
            const float w = smWarm;
            for( auto& c : ch )
            {
                c.kShelf.set( 320.f, fo ), c.restore.set( 320.f, fo );
                c.st1.setFilters( fo, 18.f + 40.f * ( 1.f - w ), 14000.f - 7000.f * w );
                c.st2.setFilters( fo, 25.f + 50.f * ( 1.f - w ), 11000.f - 5500.f * w );
                c.otHp.set( 38.f, fo );
                c.otLp.set( 15000.f - 5000.f * w, fo );
            }
        }

        float fs{ 48000 }, fo{ 192000 };
        float drive{ 0.3f }, warmth{ 0.5f }, feel{ 0.5f };
        float smDrive{ 0.3f }, smWarm{ 0.5f };
    };
} // namespace obz
