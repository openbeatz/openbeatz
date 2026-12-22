// SPDX-License-Identifier: AGPL-3.0-or-later
#include "obloops/amp/SpringTank.h"

namespace obzamp
{
    namespace
    {
        // three springs: transition frequency (where the chirps top out), round-trip time, decay
        struct SpringDef { float fC, ms, t60, splashMs; }; // ms: one way along the spring
        constexpr SpringDef kSprings[3] = { { 4300.f, 33.f, 2.9f, 29.f }, { 3900.f, 37.f, 3.1f, 33.f }, { 4700.f, 41.f, 2.7f, 41.f } };
        inline int pow2Above( int n ) { int p = 1; while( p < n ) p <<= 1; return p; }
    }

    void SpringTank::prepare( double rate )
    {
        sr = rate > 0 ? (float)rate : 48000.f;
        for( int j = 0; j < 3; ++j )
        {
            auto& s = springs[(size_t)j];
            const auto& d = kSprings[j];
            s.k = std::max( 1, (int)std::lround( sr / ( 2.f * d.fC ) ) );
            s.M = 100;
            s.a = 0.6f;
            s.axy.assign( (size_t)( s.M * s.k ) * 2, 0.f );
            // half the chain each way; it already delays the lows by k*(M/2)*(1-a)/(1+a), the line
            // makes up the rest of the trip. The pickup hears the first pass after one trip, then the
            // echoes every round trip, each one more dispersed.
            const float chainLow = (float)( s.k * s.M / 2 ) * ( 1.f - s.a ) / ( 1.f + s.a );
            s.len = std::max( (float)maxChunk() + 8.f, d.ms * 0.001f * sr - chainLow );
            s.mask = pow2Above( (int)s.len + 64 ) - 1;
            s.line.assign( (size_t)s.mask + 1, 0.f );
            s.back.assign( (size_t)s.mask + 1, 0.f );
            s.g = std::pow( 10.f, -3.f * ( 2.f * d.ms * 0.001f ) / d.t60 );
            s.lp.lowpass( d.fC * 1.08f, 0.75, sr );
            s.hp.highpass( 90.0, 0.6, sr );
            s.damp.set( 7000.f, sr );
            s.hlen = std::max( (float)maxChunk() + 8.f, d.splashMs * 0.001f * sr );
            s.hmask = pow2Above( (int)s.hlen + 8 ) - 1;
            s.hline.assign( (size_t)s.hmask + 1, 0.f );
            s.hg = std::pow( 10.f, -3.f * ( d.splashMs * 0.001f ) / ( d.t60 * 0.5f ) );
            s.hbp.bandpass( 3200.0, 0.8, sr );
            s.rnd = 0x9e3779b9u * (uint32_t)( j + 1 );
        }
        inHp.highpass( 150.0, 0.7, sr ); // the driver transformer and the coil: no deep lows reach the springs
        inLp.lowpass( 5500.0, 0.7, sr );
        outHp.highpass( 180.0, 0.7, sr ); // the recovery stage: thin, midrangey return
        outPk.peak( 1800.0, 0.8, 3.0, sr );
        norm = 0.6f;
        tmpWet.assign( (size_t)maxChunk(), 0.f );
        reset();
    }

    void SpringTank::reset()
    {
        for( auto& s : springs )
        {
            std::fill( s.axy.begin(), s.axy.end(), 0.f );
            std::fill( s.line.begin(), s.line.end(), 0.f ), std::fill( s.back.begin(), s.back.end(), 0.f ), std::fill( s.hline.begin(), s.hline.end(), 0.f );
            s.hx.fill( 0 ), s.hy.fill( 0 );
            s.ap = s.w = s.bw = s.hw = 0, s.yb.fill( 0 ), s.hb.fill( 0 ), s.wob = s.wobT = s.wobV = 0;
            s.lp.clear(), s.hp.clear(), s.hbp.clear(), s.damp.z = 0;
        }
        inHp.clear(), inLp.clear(), outHp.clear(), outPk.clear();
        dwell = dwellTarget;
    }

    float SpringTank::tap( const std::vector<float>& b, int wpos, int mask, float ago ) const
    {
        const int   i = (int)ago;
        const float f = ago - (float)i;
        const float x0 = b[(size_t)( ( wpos - i ) & mask )], x1 = b[(size_t)( ( wpos - i - 1 ) & mask )];
        return x0 + f * ( x1 - x0 );
    }

    void SpringTank::read( float* wet, int n )
    {
        n = std::min( n, maxChunk() );
        dwell += ( dwellTarget - dwell ) * 0.1f;
        const float back = norm * ( 0.25f + 0.75f * dwell );
        for( int i = 0; i < n; ++i ) wet[i] = 0;
        int sign = 1;
        for( auto& s : springs )
        {
            for( int i = 0; i < n; ++i )
            {
                // the travel time wanders a little (the springs swing): a slow random walk
                if( ( ( s.w + i ) & 2047 ) == 0 )
                {
                    s.rnd = s.rnd * 1664525u + 1013904223u;
                    s.wobT = ( (float)( s.rnd >> 9 ) / 8388608.f - 1.f ) * 0.00008f * sr;
                }
                s.wobV += ( s.wobT - s.wob ) * 0.00002f - s.wobV * 0.002f;
                s.wob += s.wobV;
                float y = tap( s.line, s.w, s.mask, s.len + s.wob - (float)i );
                y = s.damp.lp( s.lp.run( s.hp.run( y ) ) );
                float h = tap( s.hline, s.hw, s.hmask, s.hlen - (float)i );
                h = s.hbp.run( h );
                s.yb[(size_t)i] = y, s.hb[(size_t)i] = h;
                wet[i] += (float)sign * ( y + 0.18f * h );
            }
            sign = -sign;
        }
        for( int i = 0; i < n; ++i ) wet[i] = outPk.run( outHp.run( wet[i] ) ) * back;
    }

    void SpringTank::write( const float* in, const float* /*wet*/, int n )
    {
        n = std::min( n, maxChunk() );
        const float drive = 0.6f + 2.4f * dwell;
        for( int i = 0; i < n; ++i )
        {
            // the driver: a tube and a transformer into a low-impedance coil, saturating when pushed
            float x = inLp.run( inHp.run( in[i] ) );
            x = std::tanh( x * drive ) / std::sqrt( drive );
            // OB Loops: the three springs' all-pass chains run side by side, stage by stage, so an
            // in-order core (the MPC's) works on three independent sums at once. Same filters as before.
            float v[3], bk[3], hv[3];
            for( size_t j = 0; j < 3; ++j )
            {
                auto& sp = springs[j];
                v[j] = x + sp.g * tap( sp.back, sp.bw, sp.mask, sp.len ); // reflected at the driver end
                bk[j] = sp.yb[(size_t)i];                                  // reflected at the pickup end
                hv[j] = x * 0.5f + sp.hg * sp.hb[(size_t)i];
            }
            const int half = springs[0].M / 2; // all springs have the same chain length
            // stretched all-passes (a + z^-k) / (1 + a z^-k), sharing one ring index per spring;
            // stages 0..M/2-1 on the way out, the rest on the way back
            auto stage = [&]( Spring& sp, int m, float in ) {
                float* st = sp.axy.data() + 2 * ( (size_t)m * (size_t)sp.k + (size_t)sp.ap );
                const float y = sp.a * ( in - st[1] ) + st[0];
                st[0] = in, st[1] = y;
                return y;
            };
            for( int m = 0; m < half; ++m )
            {
                v[0] = stage( springs[0], m, v[0] ), v[1] = stage( springs[1], m, v[1] ), v[2] = stage( springs[2], m, v[2] );
                bk[0] = stage( springs[0], half + m, bk[0] ), bk[1] = stage( springs[1], half + m, bk[1] ), bk[2] = stage( springs[2], half + m, bk[2] );
            }
            // splash loops: plain all-passes
            for( size_t m = 0; m < springs[0].hx.size(); ++m )
                for( size_t j = 0; j < 3; ++j )
                {
                    auto& sp = springs[j];
                    const float y = -0.65f * ( hv[j] - sp.hy[m] ) + sp.hx[m];
                    sp.hx[m] = hv[j], sp.hy[m] = y;
                    hv[j] = y;
                }
            for( size_t j = 0; j < 3; ++j )
            {
                auto& sp = springs[j];
                sp.line[(size_t)sp.w] = v[j];
                sp.w = ( sp.w + 1 ) & sp.mask;
                sp.back[(size_t)sp.bw] = bk[j];
                sp.bw = ( sp.bw + 1 ) & sp.mask;
                sp.ap = sp.ap + 1 == sp.k ? 0 : sp.ap + 1;
                sp.hline[(size_t)sp.hw] = hv[j];
                sp.hw = ( sp.hw + 1 ) & sp.hmask;
            }
        }
    }

    void SpringTank::process( const float* in, float* wet, int n )
    {
        for( int done = 0; done < n; )
        {
            const int c = std::min( maxChunk(), n - done );
            read( wet + done, c );
            write( in + done, wet + done, c );
            done += c;
        }
    }
}
