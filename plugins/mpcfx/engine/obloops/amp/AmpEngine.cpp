// SPDX-License-Identifier: AGPL-3.0-or-later
#include "obloops/amp/AmpEngine.h"
#include <complex>
// OB Loops copy (from OpenBeatz plugins/amp, OB Amp 1.2): bass / mid / treble, the trem and
// cabinets built ahead (no allocation while playing) added. The voice tables leave unused fields out.
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#include <cstring>

#ifdef OBZ_AMP_TAP
void obzAmpTap( int, float );
#endif
namespace obzamp
{
    namespace
    {
        // ---- one amp: its circuit, in signal order ----------------------------------------------
        struct StageDef { float mu, kShelf, kHz, capHz, millerHz, bias, deg; }; // deg 0 = fully bypassed cathode
        // power supply: plate sag (fraction at full power) and its time, screen sag and its time, the
        // preamp's RC, how much the preamp feels it, where screen current takes off (plate knee)
        struct Supply { float plateDrop, plateMs, screenDrop, screenMs, preMs, preFeel, screenKnee; };
        // the speaker as the power tubes see it: resonance bump (dB, Hz, Q) and voice-coil rise (dB)
        struct Load { float resDb, resHz, resQ, coilDb; };
        struct Voice
        {
            const char* name;
            const char* blurb;
            const char* ops;
            StageDef    st[4];
            double      R1, R2, R3, R4, C1, C2, C3; // tone stack parts
            float       mid, tLo, tHi, lLo, lHi;    // mid pot; Tone -> treble pot range; Body -> bass pot range
            float       potLoDb, bright, brightHz;  // volume pot at Gain 0 (Gain 1 = 0 dB); bright cap
            float       piHead, piAsym, pwrDrive;   // phase inverter headroom (V), its unevenness; drive into the power tubes
            float       cfHead;                     // cathode follower before the stack: where its grid conducts (V), 0 = none
            float       pwBias, pwKnee, pwAsym, nfb, presence, cath; // power tubes
            Supply      sup;
            Load        load;
            float       otHpHz, otLpHz, otSat, di;  // output transformer (and how its core saturates on lows); clean lows blended (bass)
            int         cab;
            float       makeup[11];                 // measured (AmpTest calibrate): level across Gain, dB to take off
        };

        // ops: 'V' next preamp tube stage, 'P' volume pot (with bright cap), 'S' bass/mid/treble stack,
        //      'T' tweed tone control (one treble-cut knob), 'B' Body as a low shelf in front of the tubes,
        //      'C' cathode follower, 'R' where the spring reverb is sent from and returns to
        const Voice kVoices[NumAmpModels] = {
            // Clean: blackface reverb combo (Deluxe Reverb). V1 -> passive stack (250k treble, 250k bass,
            // fixed 6.8k mid, 100k slope, 250p/100n/47n) -> volume -> reverb send and return -> V2 ->
            // long-tail inverter -> two 6V6 in class AB with negative feedback, GZ34 rectifier.
            // Glassy and scooped; sings past half way, compresses smoothly when cranked.
            { "Clean", "Blackface: glassy, scooped, sings when pushed", "VSPRV",
              { { 55, 0, 0, 20, 14000, 0 }, { 14, 0, 0, 20, 11000, 0 }, {}, {} },
              250e3, 250e3, 6.8e3, 100e3, 250e-12, 100e-9, 47e-9, 1.f, 0.15f, 1.f, 0.1f, 0.9f,
              -40.f, 0.f, 1500.f,
              38.f, 0.f, 1.f / 22.f, 0.f,
              0.3f, 1.7f, 0.03f, 0.55f, 0.f, 0.f,
              { 0.10f, 15.f, 0.12f, 70.f, 140.f, 0.5f, 0.6f },
              { 7.f, 95.f, 2.5f, 5.f },
              70.f, 9500.f, 0.1f, 0.f, CabOpen12, { -23.8f, -19.8f, -15.8f, -11.8f, -7.8f, -3.8f, 0.1f, 3.8f, 7.3f, 10.3f, 12.7f } },
            // Warm: 5E3-style tweed Deluxe. 12AY7 -> volume -> 12AX7 -> one treble-cut tone control ->
            // cathodyne inverter (clips unevenly) -> two cathode-biased 6V6, no feedback, 5Y3 rectifier
            // (soft supply). The tone and volume interact, the speaker's load shapes it, it sags.
            // Breaks up early and stays touch sensitive: dig in and it squashes, blooms and gets hairy.
            { "Warm", "Tweed: early, hairy breakup that blooms as you dig in", "BVPRVT",
              { { 30, 0, 0, 15, 16000, 0 }, { 55, 0, 0, 22, 10000, 0 }, {}, {} },
              250e3, 1e6, 25e3, 56e3, 250e-12, 20e-9, 20e-9, 0.5f, 0.f, 1.f, 0.f, 1.f,
              -40.f, 0.1f, 2000.f,
              24.f, 0.35f, 1.f / 13.f, 0.f,
              0.45f, 1.5f, 0.07f, 0.f, 0.f, 0.5f,
              { 0.22f, 25.f, 0.20f, 100.f, 160.f, 1.f, 0.55f },
              { 10.f, 85.f, 2.f, 7.f },
              80.f, 7500.f, 0.35f, 0.f, CabTweed12, { -1.4f, 1.8f, 4.9f, 7.8f, 10.2f, 11.9f, 12.9f, 13.6f, 14.4f, 15.0f, 15.4f } },
            // Drive: plexi-style 100 W head, channels jumpered. V1 with partial cathode bypass (lows
            // tighter) -> volume with its big bright cap -> V2 -> cathode follower (its grid conducts on
            // big swings: the chewy compression) -> 220k/1M/25k/33k stack (470p/22n/22n) -> long-tail
            // inverter -> EL34 pair, feedback with presence, solid-state rectifier (stiff supply).
            // Crunchy rhythm at half way, the full roar at the top.
            { "Drive", "Plexi: crunchy mids, the classic rock roar when cranked", "VPRVCS",
              { { 60, 0.4f, 300, 40, 14000, 0 }, { 55, 0, 0, 25, 10000, 0 }, {}, {} },
              220e3, 1e6, 25e3, 33e3, 470e-12, 22e-9, 22e-9, 0.5f, 0.2f, 0.95f, 0.15f, 0.85f,
              -40.f, 0.6f, 1200.f,
              34.f, 0.f, 1.f / 18.f, 45.f,
              0.25f, 1.8f, 0.03f, 0.35f, 0.4f, 0.f,
              { 0.05f, 8.f, 0.08f, 45.f, 120.f, 0.4f, 0.6f },
              { 8.f, 90.f, 2.f, 6.f },
              45.f, 10000.f, 0.2f, 0.f, CabGreen412, { 7.4f, 9.2f, 11.1f, 12.8f, 14.4f, 15.8f, 17.1f, 18.1f, 18.8f, 19.1f, 19.3f } },
            // Bass: valve bass amp. V1 -> stack -> volume -> V2 -> inverter -> 6L6 pair with feedback,
            // valve rectifier. Round and warm, growls when pushed; clean lows blended so the bottom holds.
            { "Bass", "Valve bass amp: round, warm, growls when pushed", "VSPRV",
              { { 55, 0, 0, 10, 12000, 0 }, { 22, 0, 0, 12, 9000, 0 }, {}, {} },
              250e3, 1e6, 10e3, 100e3, 470e-12, 100e-9, 47e-9, 0.6f, 0.15f, 0.85f, 0.2f, 0.95f,
              -40.f, 0.f, 1500.f,
              34.f, 0.f, 1.f / 22.f, 0.f,
              0.3f, 1.7f, 0.03f, 0.5f, 0.f, 0.f,
              { 0.08f, 15.f, 0.10f, 60.f, 140.f, 0.4f, 0.6f },
              { 5.f, 70.f, 2.f, 4.f },
              30.f, 7000.f, 0.15f, 0.35f, CabBass410, { -18.5f, -14.7f, -10.8f, -6.9f, -3.0f, 0.8f, 4.4f, 7.6f, 10.0f, 11.5f, 12.0f } },
        };

        // ---- speaker cabinets with a close mic: response points (Hz, dB), built into a short
        // minimum-phase impulse. Shapes follow the published responses of the classic guitar speakers:
        // the cone's resonance in its box, the presence peaks, the very steep fall above ~5 kHz that
        // keeps tube fizz out of a real amp's sound. A little uneven ripple, as real cones have.
        struct CabVoice { const char* name; std::vector<std::pair<float, float>> pts; float ripple; unsigned seed; };
        const CabVoice& cabVoice( int c )
        {
            static const CabVoice cabs[NumCabinets] = {
                { "Open 1x12", { { 40, -24 }, { 60, -14 }, { 80, -6 }, { 105, 0 }, { 150, 0 }, { 250, -1 }, { 400, -2 }, { 700, -1 }, { 1000, 0 },
                                 { 1500, 1 }, { 2200, 3 }, { 3000, 4 }, { 4000, 3 }, { 5000, 0.5f }, { 6000, -5 }, { 7000, -14 }, { 8000, -22 },
                                 { 10000, -34 }, { 12000, -42 }, { 16000, -55 }, { 22000, -65 } }, 1.2f, 11 },
                { "Tweed 1x12", { { 40, -26 }, { 70, -14 }, { 90, -7 }, { 120, -1 }, { 200, 0 }, { 400, -1 }, { 800, 0.5f }, { 1100, 1.5f },
                                  { 1500, 2 }, { 2500, 4 }, { 3500, 3 }, { 4500, 0 }, { 5500, -8 }, { 7000, -20 }, { 9000, -32 }, { 12000, -45 },
                                  { 16000, -56 }, { 22000, -66 } }, 1.5f, 23 },
                { "Blue 2x12", { { 40, -22 }, { 70, -12 }, { 90, -4 }, { 110, 0 }, { 200, 0 }, { 400, -2 }, { 800, -2 }, { 1200, 0 }, { 2000, 2 },
                                 { 3000, 5 }, { 4000, 5 }, { 5000, 3 }, { 6000, -2 }, { 7500, -12 }, { 9000, -24 }, { 12000, -40 }, { 16000, -52 },
                                 { 22000, -64 } }, 1.3f, 37 },
                { "Green 4x12", { { 40, -18 }, { 60, -8 }, { 80, 0 }, { 100, 2 }, { 120, 1.5f }, { 200, 0 }, { 350, -2 }, { 500, -3 }, { 800, -1 },
                                  { 1200, 1 }, { 1800, 3 }, { 2500, 2 }, { 3200, 0 }, { 4000, -2 }, { 4800, -8 }, { 6000, -18 }, { 8000, -32 },
                                  { 10000, -42 }, { 12000, -50 }, { 16000, -60 }, { 22000, -70 } }, 1.4f, 41 },
                { "V 4x12", { { 40, -18 }, { 60, -8 }, { 80, 0 }, { 100, 2.5f }, { 130, 1 }, { 200, 0 }, { 400, -2 }, { 700, -3 }, { 1000, -1 },
                              { 1500, 2 }, { 2200, 4 }, { 2800, 6 }, { 3500, 4 }, { 4200, 5 }, { 5000, 2 }, { 5800, -6 }, { 7000, -18 },
                              { 9000, -32 }, { 12000, -48 }, { 16000, -60 }, { 22000, -70 } }, 1.6f, 53 },
                { "Jazz 1x15", { { 30, -20 }, { 50, -8 }, { 70, 0 }, { 90, 1.5f }, { 150, 1 }, { 300, 0 }, { 600, -1 }, { 1000, -1 }, { 1500, -2 },
                                 { 2500, -1 }, { 3000, -3 }, { 3800, -9 }, { 5000, -20 }, { 7000, -35 }, { 10000, -50 }, { 16000, -62 }, { 22000, -70 } }, 1.0f, 67 },
                { "Bass 4x10", { { 25, -24 }, { 35, -12 }, { 50, -3 }, { 70, 2 }, { 100, 1 }, { 200, 0 }, { 400, -2 }, { 700, -2 }, { 1200, 0 },
                                 { 2000, 2 }, { 3000, 2 }, { 4000, -2 }, { 5000, -10 }, { 7000, -25 }, { 10000, -40 }, { 16000, -55 }, { 22000, -65 } }, 1.0f, 71 },
                { "Bass 1x15", { { 20, -24 }, { 30, -12 }, { 40, -4 }, { 60, 2 }, { 90, 2 }, { 200, 0 }, { 400, -1 }, { 800, -3 }, { 1200, -2 },
                                 { 2000, -3 }, { 2800, -8 }, { 4000, -20 }, { 6000, -35 }, { 10000, -52 }, { 22000, -66 } }, 0.8f, 83 },
                { "No cabinet", { { 20, 0 }, { 22000, 0 } }, 0.f, 0 },
            };
            return cabs[std::clamp( c, 0, NumCabinets - 1 )];
        }

        void fft( std::vector<std::complex<double>>& a, bool inverse )
        {
            const size_t n = a.size();
            for( size_t i = 1, j = 0; i < n; ++i )
            {
                size_t bit = n >> 1;
                for( ; j & bit; bit >>= 1 ) j ^= bit;
                j ^= bit;
                if( i < j ) std::swap( a[i], a[j] );
            }
            for( size_t len = 2; len <= n; len <<= 1 )
            {
                const double ang = 2 * kPi / (double)len * ( inverse ? 1 : -1 );
                const std::complex<double> wl( std::cos( ang ), std::sin( ang ) );
                for( size_t i = 0; i < n; i += len )
                {
                    std::complex<double> w( 1 );
                    for( size_t k = 0; k < len / 2; ++k, w *= wl )
                    {
                        const auto u = a[i + k], v = a[i + k + len / 2] * w;
                        a[i + k] = u + v, a[i + k + len / 2] = u - v;
                    }
                }
            }
            if( inverse ) for( auto& x : a ) x /= (double)n;
        }

        // the response at f (dB): log-frequency interpolation between the points, plus the cone's ripple
        double cabDb( const CabVoice& cv, double f )
        {
            const auto& p = cv.pts;
            double db;
            if( f <= p.front().first ) db = p.front().second + 12.0 * std::log2( std::max( f, 1.0 ) / p.front().first ); // keeps falling below
            else if( f >= p.back().first ) db = p.back().second;
            else
            {
                size_t i = 1;
                while( p[i].first < f ) ++i;
                const double a = std::log( p[i - 1].first ), b = std::log( p[i].first ), t = ( std::log( f ) - a ) / ( b - a );
                db = p[i - 1].second + t * ( p[i].second - p[i - 1].second );
            }
            if( cv.ripple > 0 && f > 500 && f < 7000 )
            {
                // a few slow wiggles on a log scale, fixed per cabinet
                const double o = std::log2( f / 500.0 ), w = std::sin( kPi * o / std::log2( 14.0 ) );
                double r = 0;
                unsigned s = cv.seed * 2654435761u;
                for( int k = 0; k < 4; ++k )
                {
                    s = s * 1664525u + 1013904223u;
                    const double rate = 2.5 + 3.5 * ( ( s >> 8 ) & 1023 ) / 1023.0, ph = 6.283 * ( ( s >> 4 ) & 1023 ) / 1023.0;
                    r += std::sin( 6.283 * rate * o + ph ) / 2.0;
                }
                db += cv.ripple * w * w * r;
            }
            return db;
        }
    }

    const char* ampName( int m ) { return kVoices[std::clamp( m, 0, NumAmpModels - 1 )].name; }
    const char* ampBlurb( int m ) { return kVoices[std::clamp( m, 0, NumAmpModels - 1 )].blurb; }
    const char* cabName( int c ) { return cabVoice( c ).name; }
    int defaultCab( int m ) { return kVoices[std::clamp( m, 0, NumAmpModels - 1 )].cab; }

    // ---- power stage ------------------------------------------------------------------------------

    void GridStage::prepare( float overRate, float capHz, float millerHz )
    {
        cap.set( capHz, overRate ), miller.set( millerHz, overRate );
        kCharge = 1.f - std::exp( -1.f / ( 0.004f * overRate ) ); // grid current charges the cap quickly
        kLeak   = std::exp( -1.f / ( 0.05f * overRate ) );        // and it drains back through the grid resistor
        reset();
    }

    float GridStage::process( float v, float deg, float bias, float b )
    {
        const float vg = v / ( deg * b ) + bias - shift;
        if( vg > 1.1f ) shift += kCharge * ( vg - 1.1f );
        shift *= kLeak;
        return cap.hp( miller.lp( b * deg * ( obz::tube::triode( vg ) - obz::tube::triode( bias ) ) ) );
    }

    void PowerStage::prepare( float fo, float plateMs, float screenMs, float preMs, float resDb, float resHz, float resQ, float coilDb )
    {
        auto k = [fo]( float ms ) { return 1.f - std::exp( -1.f / ( ms * 0.001f * fo ) ); };
        kP = k( plateMs ), kS = k( screenMs ), kPre = k( preMs );
        kCath = k( 120.f );                                  // cathode cap: ~120 ms
        kCharge = k( 2.f );                                  // power grid coupling caps charge in ~2 ms ...
        kLeak = std::exp( -1.f / ( 0.1f * fo ) );            // ... and leak back in ~100 ms
        presHp.set( 2500.f, fo );
        fbLp.set( 12000.f, fo );
        res.peak( resHz, resQ, resDb, fo );
        coil.highShelf( 2500.0, coilDb, fo );
        const float e = 1e-3f;
        norm = e / ( tube( e ) - tube( -e ) ); // unit small-signal gain
        // the grids start to draw current about where the plates run out of swing (grid at the
        // cathode): only then do the coupling caps charge
        gridTh = std::max( 0.2f, std::pow( knee, 2.f / 3.f ) - bias );
        reset();
    }

    void PowerStage::reset() { vP = vS = vPre = 1, cath = gridA = gridB = fb = 0, presHp.z = fbLp.z = 0, res.clear(), coil.clear(); }

    // one power tube's plate current for a grid drive v (bias included): 3/2 power from cutoff,
    // rounding off into the knee
    float PowerStage::tube( float v ) const
    {
        const float on = std::max( 0.f, v + bias );
        const float i = on * std::sqrt( on );
        const float k = i / knee; // a gentle knee: the plate runs out of swing gradually
        return i / std::sqrt( 1.f + k * k );
    }

    float PowerStage::process( float u )
    {
        // negative feedback, with the small-signal gain kept: it only shows once the tubes run out
        float x = u * ( 1.f + nfb ) - nfb * fb;
        // a sagging screen supply: the tubes give less for the same drive, so they run out sooner
        x /= vS;
        // each side's grid: when it's pushed positive its coupling cap charges (blocking), bleeding back
        float a = x - gridA, b = -x - gridB;
        if( a > gridTh ) gridA += kCharge * ( a - gridTh );
        if( b > gridTh ) gridB += kCharge * ( b - gridTh );
        gridA *= kLeak, gridB *= kLeak;
        a = x - gridA, b = -x - gridB;
        const float c = cathAmt * cath; // cathode bias: harder playing biases both tubes colder
        const float pp = ( ( 1.f + asym ) * tube( a - c ) - ( 1.f - asym ) * tube( b - c ) ) * norm;
        // the supply under load: plate current follows the signal; screen current takes off once
        // the plates bottom out
        const float m = std::fabs( pp ), scr = std::max( 0.f, m - screenKnee );
        vP += ( 1.f - plateDrop * m - vP ) * kP;
        vS += ( vP - screenDrop * ( 0.3f * m + 2.f * scr ) - vS ) * kS;
        vPre += ( vS - vPre ) * kPre;
        cath += ( m - cath ) * kCath;
        // the plates can only swing as far as their supply; into the speaker's load
        const float out = coil.run( res.run( pp * vP ) );
        fb = fbLp.lp( out - presence * presHp.hp( out ) ); // presence takes highs out of the feedback
        return out;
    }

    // ---- the amp ----------------------------------------------------------------------------------

    void AmpEngine::prepare( double rate, int maxBlock )
    {
        sr = rate > 0 ? (float)rate : 48000.f;
        fo = sr * Over::kOver;
        maxN = maxBlock;
        os.prepare();
        drivePedal.prepare( sr );
        gateEnv.set( 0.5f, 30.f, sr );
        compEnv.set( 8.f, 160.f, sr );
        wahEnv.set( 3.f, 120.f, sr );
        driveHp.highpass( 600, 0.5, sr );
        driveLp.lowpass( 5200, 0.6, sr );
        tank.prepare( sr );
        size_t most = 2;
        for( int c = 0; c < NumCabinets; ++c ) { buildCab( c, cabs[(size_t)c] ); most = std::max( most, cabs[(size_t)c].size() ); }
        hist.assign( most * 2, 0.f );
        ir = nullptr;
        tremAtt = 1.f - std::exp( -1.f / ( 0.004f * sr ) ); // the lamp lights the cell quickly ...
        tremRel = 1.f - std::exp( -1.f / ( 0.025f * sr ) ); // ... and it lets go more slowly
        reset();
    }

    void AmpEngine::reset()
    {
        os.reset();
        for( auto& s : v ) s.reset();
        for( auto& k : kHp ) k.z = 0;
        power.reset();
        stack.clear();
        for( auto* o : { &toneLp, &bodyShelf, &inHp, &brightHp, &tightHp, &otHp, &otLp, &diLp, &dc1, &dc2 } ) o->z = 0;
        std::fill( hist.begin(), hist.end(), 0.f );
        dryDelay.fill( 0 );
        gateGain = 1, gateHold = 0, compGr = 0, svfLow = svfBand = 0;
        gateEnv.env = compEnv.env = wahEnv.env = 0;
        drivePedal.reset();
        driveHp.clear(), driveLp.clear();
        tank.reset();
        tankOn = false, revMix = revMixTarget = wetPrev = 0, revLp1.z = revLp2.z = 0;
        tremPhase = 0, tremCell = 0, midEq.clear(), midDb = 1e9f;
        model = curCab = -1;
    }

    void AmpEngine::voice( const AmpSettings& s, bool force )
    {
        const auto& vc = kVoices[std::clamp( s.model, 0, NumAmpModels - 1 )];
        if( force )
        {
            stages = 0;
            for( const char* o = vc.ops; *o; ++o ) stages += *o == 'V';
            for( int i = 0; i < 4; ++i )
            {
                const auto& d = vc.st[i];
                v[i].prepare( fo, std::max( 5.f, d.capHz ), std::max( 1000.f, d.millerHz ) );
                mu[i] = d.mu, kShelf[i] = d.kShelf, bias[i] = d.bias, deg[i] = std::max( 1.f, d.deg );
                kHp[i].set( std::max( 20.f, d.kHz ), fo );
                kHp[i].z = 0;
            }
            stack.parts( vc.R1, vc.R2, vc.R3, vc.R4, vc.C1, vc.C2, vc.C3 );
            stack.clear();
            inHp.set( 12.f, fo );
            brightHp.set( vc.brightHz, fo );
            otHp.set( vc.otHpHz, fo );
            otLp.set( vc.otLpHz, fo );
            diLp.set( 150.f, fo );
            dc1.set( 8.f, fo ), dc2.set( 8.f, fo );
            bodyShelf.set( 250.f, fo );
            brightAmt = vc.bright, piHead = vc.piHead, piAsym = vc.piAsym, pwrDrive = vc.pwrDrive, diBlend = vc.di;
            power.bias = vc.pwBias, power.knee = vc.pwKnee, power.asym = vc.pwAsym, power.nfb = vc.nfb, power.presence = vc.presence;
            power.cathAmt = vc.cath;
            power.plateDrop = vc.sup.plateDrop, power.screenDrop = vc.sup.screenDrop, power.screenKnee = vc.sup.screenKnee;
            power.prepare( fo, vc.sup.plateMs, vc.sup.screenMs, vc.sup.preMs, vc.load.resDb, vc.load.resHz, vc.load.resQ, vc.load.coilDb );
            cfHead = vc.cfHead, otSat = vc.otSat, preFeel = vc.sup.preFeel;
            otLow.set( 90.f, fo );
            revLp1.set( 6000.f, fo ), revLp2.set( 6000.f, fo );
        }
        volPot = dbToGain( vc.potLoDb * ( 1.f - gain ) ); // audio-taper pot: half way is about -20 dB
        brightPot = std::sqrt( volPot );
        float t = lerp( vc.tLo, vc.tHi, tone ), bk = lerp( vc.lLo, vc.lHi, body ), md = vc.mid;
        if( eqOn )
        {
            // the amp's own pots: half way is the amp as voiced, the ends are the pots' ends
            auto pot = []( float knob, float mid ) { return knob < 0.5f ? 2.f * knob * mid : mid + ( 2.f * knob - 1.f ) * ( 1.f - mid ); };
            t = pot( treble, lerp( vc.tLo, vc.tHi, 0.5f ) ), bk = pot( bass, lerp( vc.lLo, vc.lHi, 0.5f ) ), md = pot( mid, vc.mid );
        }
        stack.set( t, md, ( std::pow( 10.f, 2.f * bk ) - 1.f ) / 99.f, fo ); // audio-taper bass pot
        toneLp.set( 1100.f * std::pow( 9.f, tone ), fo );                      // tweed: 1.1 .. 10 kHz
        bodyAmt = ( body - 0.5f ) * 1.6f;                                      // tweed: lows into the tubes, -0.8 .. +0.8
        const float f = std::clamp( gain, 0.f, 1.f ) * 10.f;
        const int   i = std::min( 9, (int)f );
        outGain = dbToGain( -( vc.makeup[i] + ( f - (float)i ) * ( vc.makeup[i + 1] - vc.makeup[i] ) ) );
    }

    float AmpEngine::tubes( float x )
    {
        const auto& vc = kVoices[model];
        float y = inHp.hp( x );
        const float low = diBlend > 0 ? diLp.lp( y ) : 0.f;
        const float b = 1.f - preFeel * ( 1.f - power.preSupply() ); // the preamp's supply sags last and least
        int st = 0;
        for( const char* o = vc.ops; *o; ++o )
            switch( *o )
            {
                case 'V':
                {
                    // grid swing in volts -> the tube -> its gain, less of it in the lows when the
                    // cathode is only partly bypassed; each stage inverts
                    float g = v[st].process( y, deg[st], bias[st], b );
                    if( kShelf[st] > 0 ) g -= kShelf[st] * ( g - kHp[st].hp( g ) );
                    y = -g * mu[st];
                   #ifdef OBZ_AMP_DEBUG
                    dbgStage[st] = std::max( dbgStage[st], std::fabs( g ) );
                   #endif
                   #ifdef OBZ_AMP_TAP
                    obzAmpTap( 1 + st, y );
                   #endif
                    ++st;
                    break;
                }
                case 'P': y = y * volPot + brightAmt * ( brightPot - volPot ) * brightHp.hp( y ); break;
                case 'S': y = stack.run( y ); break;
                case 'T': y = toneLp.lp( y ); break;
                case 'B': y += bodyAmt * bodyShelf.lp( y ); break;
                case 'M': y *= 0.16f; break; // master volume (about -16 dB): the power section isn't slammed
                case 'C':
                {
                    // cathode follower: follows until its grid catches up with the cathode on big
                    // positive swings (soft limit), and cuts off far down on the other side
                    const float hp = cfHead, hn = 3.f * cfHead, kp = 0.6f * hp, kn = 0.6f * hn;
                    if( y > kp ) y = kp + ( hp - kp ) * fastTanh( ( y - kp ) / ( hp - kp ) );
                    else if( y < -kn ) y = -kn - ( hn - kn ) * fastTanh( ( -y - kn ) / ( hn - kn ) );
                    break;
                }
                case 'R':
                    if( tankOn )
                    {
                        // send: band-limited, taken every kOver-th oversampled sample for the tank (host rate)
                        const float sent = revLp2.lp( revLp1.lp( y ) );
                        const int   i = osCount / Over::kOver, ph = osCount % Over::kOver;
                        if( ph == Over::kOver - 1 && i < (int)revIn.size() ) revIn[(size_t)i] = sent * ( 1.f / 8.f );
                        // return: the tank's output, eased between host samples
                        const float w1 = i < (int)revWet.size() ? revWet[(size_t)i] : 0.f, w0 = i == 0 ? wetPrev : revWet[(size_t)( i - 1 )];
                        y += revMix * 8.f * ( w0 + ( w1 - w0 ) * (float)( ph + 1 ) * ( 1.f / (float)Over::kOver ) );
                        ++osCount;
                    }
                    break;
            }
       #ifdef OBZ_AMP_TAP
        obzAmpTap( 0, y );
       #endif
       #ifdef OBZ_AMP_DEBUG
        dbgPeak[0] = std::max( dbgPeak[0], std::fabs( y ) );
       #endif
        // phase inverter: clips at its headroom (a cathodyne gives way sooner on one side)
        const float h = y >= 0 ? piHead : piHead * ( 1.f - piAsym );
        y = dc1.hp( h * fastTanh( y / h ) );
       #ifdef OBZ_AMP_DEBUG
        dbgPeak[1] = std::max( dbgPeak[1], std::fabs( y ) );
       #endif
        float out = power.process( y * pwrDrive );
       #ifdef OBZ_AMP_TAP
        obzAmpTap( 5, y ); obzAmpTap( 6, out );
       #endif
       #ifdef OBZ_AMP_DEBUG
        dbgPeak[2] = std::max( dbgPeak[2], std::fabs( out ) );
       #endif
        out = dc2.hp( out );
        if( otSat > 0 )
        {
            // the output transformer's core runs out on big low notes: the lows round off
            const float lo = otLow.lp( out ), k = 1.f + 4.f * otSat;
            out += fastTanh( lo * k ) / k - lo;
        }
        out = otLp.lp( otHp.hp( out ) );
        return out + diBlend * low * 0.5f;
    }

    void AmpEngine::pedals( float* x, int n, const AmpSettings& s )
    {
        if( s.gateOn )
        {
            const float open = dbToGain( -78.f + 42.f * s.gate ), close = open * 0.5f;
            const float kOpen = 1.f - std::exp( -1.f / ( 0.001f * sr ) ), kClose = 1.f - std::exp( -1.f / ( 0.07f * sr ) );
            const float hold = 0.04f * sr;
            for( int i = 0; i < n; ++i )
            {
                const float e = gateEnv.run( x[i] );
                bool on;
                if( e > open ) on = true, gateHold = hold;
                else if( e < close ) on = ( gateHold -= 1.f ) > 0.f;
                else on = gateGain > 0.5f;
                gateGain += ( ( on ? 1.f : 0.f ) - gateGain ) * ( on ? kOpen : kClose );
                x[i] *= gateGain;
            }
        }
        else gateGain = 1.f;

        if( s.compOn )
        {
            // squash and sustain, like a guitar compressor pedal: soft knee, auto make-up
            const float thr = -14.f - 26.f * s.comp, ratio = 2.f + 6.f * s.comp, knee = 8.f;
            const float makeup = ( -thr - 14.f ) * ( 1.f - 1.f / ratio ) * 0.7f + 2.f * s.comp;
            for( int i = 0; i < n; ++i )
            {
                const float e = gainToDb( compEnv.run( x[i] ) * 1.4f ), over = e - thr;
                float gr = 0;
                if( over > knee * 0.5f ) gr = -over * ( 1.f - 1.f / ratio );
                else if( over > -knee * 0.5f ) { const float k = over + knee * 0.5f; gr = -( 1.f - 1.f / ratio ) * k * k / ( 2.f * knee ); }
                compGr = gr;
                x[i] *= dbToGain( gr + makeup );
            }
        }
        else compGr = 0;

        if( s.wahOn )
        {
            // envelope filter: the harder you pick, the higher it sweeps (funk "quack")
            const float range = 2.f + 9.f * s.wah;
            for( int i = 0; i < n; ++i )
            {
                const float e  = wahEnv.run( x[i] );
                const float oc = std::min( 3.6f, e * range * 6.f );
                const float fc = 280.f * std::pow( 2.f, oc );
                const float f  = 2.f * std::sin( (float)kPi * std::min( fc, sr * 0.16f ) / sr );
                const float q  = 0.22f; // damping (resonance about 4.5)
                const float hi = x[i] - svfLow - q * svfBand;
                svfBand += f * hi;
                svfLow += f * svfBand;
                x[i] = 2.f * q * svfBand + 0.35f * svfLow; // q * band: unity at the peak
            }
        }

        if( s.driveOn )
        {
            // overdrive pedal: the mids go through the shared tube model, some clean signal mixed back
            drivePedal.setDrive( 0.35f + 0.6f * s.drive );
            drivePedal.setWarmth( 0.35f );
            drivePedal.setFeel( 0.4f );
            const int lat = obz::TubeAmp::latency();
            for( int done = 0; done < n; )
            {
                const int m = std::min( n - done, (int)tmp.size() );
                for( int i = 0; i < m; ++i ) tmp[(size_t)i] = driveHp.run( x[done + i] ) * ( 1.f + 3.f * s.drive );
                drivePedal.process( tmp.data(), nullptr, m );
                for( int i = 0; i < m; ++i )
                {
                    // the clean part waits for the oversampled path so the two line up
                    dryDelay[(size_t)dryPos] = x[done + i];
                    const float dry = dryDelay[(size_t)( ( dryPos + 128 - lat ) & 127 )];
                    dryPos = ( dryPos + 1 ) & 127;
                    x[done + i] = driveLp.run( 0.35f * dry + tmp[(size_t)i] );
                }
                done += m;
            }
        }
    }


    void AmpEngine::buildCab( int c, std::vector<float>& ir )
    {
        const auto& cv = cabVoice( c );
        const int taps = std::max( 64, (int)std::lround( 0.012 * sr ) ); // 12 ms
        if( c == CabOff ) { ir.assign( 1, 1.f ); return; }
        constexpr int N = 8192;
        std::vector<std::complex<double>> a( N );
        // log magnitude -> real cepstrum -> fold (minimum phase) -> spectrum -> impulse
        for( int k = 0; k <= N / 2; ++k )
        {
            const double f = (double)k * sr / N, db = cabDb( cv, std::max( f, 1.0 ) );
            a[(size_t)k] = std::log( std::max( 1e-6, std::pow( 10.0, db / 20.0 ) ) );
            if( k > 0 && k < N / 2 ) a[(size_t)( N - k )] = a[(size_t)k];
        }
        fft( a, true );
        for( int k = 1; k < N / 2; ++k ) a[(size_t)k] *= 2.0, a[(size_t)( N - k )] = 0;
        fft( a, false );
        for( auto& z : a ) z = std::exp( z );
        fft( a, true );
        ir.assign( (size_t)taps, 0.f );
        for( int i = 0; i < taps; ++i )
        {
            const double fade = i < taps * 3 / 4 ? 1.0 : 0.5 + 0.5 * std::cos( kPi * ( i - taps * 3 / 4 ) / ( taps / 4.0 ) );
            ir[(size_t)i] = (float)( a[(size_t)i].real() * fade );
        }
        // level: 0 dB through the middle of the guitar range (200 Hz .. 3 kHz)
        double acc = 0;
        int cnt = 0;
        for( double f = 200; f < 3000; f *= 1.1, ++cnt ) acc += cabDb( cv, f );
        const float g = (float)std::pow( 10.0, -( acc / cnt ) / 20.0 );
        for( auto& h : ir ) h *= g;
    }

    void AmpEngine::trem( float* x, int n, const AmpSettings& s )
    {
        if( s.trem <= 0.001f && tremCell < 1e-4f ) { tremCell = 0; return; }
        // a lamp driven by the trem's oscillator lights a light cell: on quickly, off more slowly,
        // so the level breathes in a rounded, slightly uneven throb rather than a plain wobble
        const double inc = ( 1.5 + 7.5 * (double)std::clamp( s.tremRate, 0.f, 1.f ) ) / (double)sr;
        const float depth = 0.9f * std::clamp( s.trem, 0.f, 1.f );
        for( int i = 0; i < n; ++i )
        {
            tremPhase += inc;
            if( tremPhase >= 1.0 ) tremPhase -= 1.0;
            const float l = 0.5f + 0.5f * (float)std::sin( 2.0 * kPi * tremPhase ), lamp = l * l;
            tremCell += ( lamp - tremCell ) * ( lamp > tremCell ? tremAtt : tremRel );
            x[i] *= 1.f - depth * tremCell;
        }
    }

    void AmpEngine::process( float* x, int n, const AmpSettings& s )
    {
        const bool newModel = s.model != model;
        if( newModel )
        {
            model = std::clamp( s.model, 0, NumAmpModels - 1 ), gain = s.gain, tone = s.tone, body = s.body;
            for( auto* o : { &toneLp, &bodyShelf, &inHp, &brightHp, &otHp, &otLp, &diLp, &dc1, &dc2 } ) o->z = 0;
        }
        const float g0 = gain, t0 = tone, b0 = body, ba0 = bass, m0 = mid, tr0 = treble;
        const bool  eqChanged = s.eq != eqOn;
        eqOn = s.eq;
        // with the bass / mid / treble pots, a tweed (one tone control and no mids) takes its treble
        // from the tone control and its bass from Body; its mids come after the speaker
        const bool tweed = model == Warm;
        const float wantTone = eqOn && tweed ? s.treble : s.tone, wantBody = eqOn && tweed ? s.bass : s.body;
        gain = newModel ? s.gain : glide( gain, s.gain );
        tone = newModel ? wantTone : glide( tone, wantTone );
        body = newModel ? wantBody : glide( body, wantBody );
        bass = newModel || bass < 0 ? s.bass : glide( bass, s.bass );
        mid = newModel || mid < 0 ? s.mid : glide( mid, s.mid );
        treble = newModel || treble < 0 ? s.treble : glide( treble, s.treble );
        if( newModel || eqChanged || g0 != gain || t0 != tone || b0 != body || ba0 != bass || m0 != mid || tr0 != treble ) voice( s, newModel );
        if( s.cab != curCab )
        {
            curCab = std::clamp( s.cab, 0, NumCabinets - 1 );
            ir = &cabs[(size_t)curCab];
            std::fill( hist.begin(), hist.end(), 0.f );
            histPos = 0;
        }

        // your interface's level -> pickup level (volts at the amp's input: a full-scale signal is 1 V)
        const float trim = dbToGain( s.trimDb );
        if( trim != 1.f ) for( int i = 0; i < n; ++i ) x[i] *= trim;
        pedals( x, n, s );

        // the spring reverb: the knob sets the dwell (how hard the springs are driven) and the mix
        revMixTarget = s.springOn ? 0.2f + 1.1f * s.spring : 0.f;
        if( s.springOn && !tankOn ) { tank.reset(); tankOn = true, wetPrev = 0; }
        tank.setDwell( s.spring );
        for( int done = 0; done < n; )
        {
            const int c = std::min( n - done, SpringTank::maxChunk() );
            if( tankOn )
            {
                revMix += ( revMixTarget - revMix ) * 0.2f;
                tank.read( revWet.data(), c );
                std::fill( revIn.begin(), revIn.begin() + c, 0.f );
            }
            osCount = 0;
            os.process( x + done, c, [this]( float u ) { return tubes( u ); } );
            if( tankOn )
            {
                tank.write( revIn.data(), revWet.data(), c );
                wetPrev = revWet[(size_t)( c - 1 )];
                if( !s.springOn && revMix < 1e-3f ) tankOn = false, revMix = 0; // faded out
            }
            done += c;
        }

        trem( x, n, s );

        // the cabinet: direct convolution with its short impulse (history stored twice for one straight read)
        const int taps = (int)ir->size();
        const float* coef = ir->data();
        for( int i = 0; i < n; ++i )
        {
            hist[(size_t)histPos] = hist[(size_t)( histPos + taps )] = x[i];
            const float* h = hist.data() + histPos; // h[0] newest after the step below
            const float acc = dot( coef, h, taps );
            histPos = histPos == 0 ? taps - 1 : histPos - 1;
            x[i] = acc;
        }
        if( eqOn && model == Warm )
        {
            const float db = ( mid - 0.5f ) * 14.f;
            if( std::fabs( db - midDb ) > 0.01f ) { midDb = db; midEq.peak( 750.0, 0.8, db, sr ); }
            for( int i = 0; i < n; ++i ) x[i] = midEq.run( x[i] );
        }

        // a new amp fades in from silence (the old one's level could be far louder or quieter)
        const float l0 = newModel ? 0.f : outLevel;
        outLevel = dbToGain( ( s.level - 0.5f ) * 24.f ) * outGain;
        for( int i = 0; i < n; ++i ) x[i] *= l0 + ( outLevel - l0 ) * (float)( i + 1 ) / (float)n;
    }
}
