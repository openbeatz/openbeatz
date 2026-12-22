// OpenBeatz Piano engine. SPDX-License-Identifier: AGPL-3.0-or-later
//
// An acoustic grand built from the Salamander Grand Piano recordings (Alexander Holm, CC-BY 3.0)
// plus a model of each string, so it sounds like the real recording but fits on an iPad:
//
//   every key strike is the real recording for its first second or two (the hammer, the attack, the
//   bloom: where the character is), then crossfades, phase-locked, into a model of that same note
//   (every partial with its own pitch, stereo position, level and beating, all measured from the
//   recording). See tools/make_piano_bank.py for how the bank is made.
//
//   8 loudness layers per key, recorded every 3 keys, levels matched in between; the soft pedal, damper
//   noises on key-up, dampers that stop at the top of the keyboard like a real piano, re-strikes,
//   and a sustain pedal that lets the whole instrument ring (a soft bloom of the open strings).
//
// The few knobs, all 0..1:
//   Tone    dark .. bright: picks softer or harder hammer strikes for the same loudness, plus a tilt
//   Felt    a felt strip between hammers and strings: the soft, intimate felt-piano sound
//   Touch   how hard you have to play: light .. heavy
//   Room    the room around the piano
//   Lofi    tape and old-sampler character: wow, warmth, rolled-off ends, a little hiss
//   Volume
// Mod wheel adds tape wobble on top of Lofi. Pitch bend: +-2 semitones.
//
// Plain C++17, no JUCE (OB Stage, OB Studio and the KICK can all build it).
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "obloops/instruments/common/OBZTube.h"

namespace obz::piano
{
    enum Param { Tone, Felt, Touch, Room, Lofi, Volume, NumParams };

    inline const char* paramName( int P )
    {
        static const char* n[] = { "Tone", "Felt", "Touch", "Room", "Lofi", "Volume" };
        return P >= 0 && P < NumParams ? n[P] : "";
    }
    inline const char* paramKey( int P )
    {
        static const char* n[] = { "tone", "felt", "touch", "room", "lofi", "volume" };
        return P >= 0 && P < NumParams ? n[P] : "";
    }

    struct Preset
    {
        const char*                   name;
        std::array<float, NumParams> v; // Tone, Felt, Touch, Room, Lofi, Volume
    };
    inline const std::vector<Preset>& presets()
    {
        static const std::vector<Preset> p = {
            { "Grand",         { 0.50f, 0.00f, 0.50f, 0.22f, 0.00f, 0.70f } },
            { "Neo Soul Felt", { 0.38f, 0.55f, 0.45f, 0.26f, 0.12f, 0.72f } },
            { "Lofi Keys",     { 0.32f, 0.42f, 0.42f, 0.18f, 0.68f, 0.72f } },
            { "Late Night",    { 0.25f, 0.82f, 0.40f, 0.34f, 0.22f, 0.74f } },
            { "Bright Pop",    { 0.80f, 0.00f, 0.55f, 0.14f, 0.00f, 0.68f } },
            { "Gospel",        { 0.66f, 0.00f, 0.60f, 0.30f, 0.00f, 0.70f } },
            { "Dusty Sample",  { 0.40f, 0.20f, 0.50f, 0.10f, 1.00f, 0.72f } },
            { "Ballad Hall",   { 0.45f, 0.10f, 0.45f, 0.60f, 0.00f, 0.70f } },
        };
        return p;
    }

    // ------------------------------------------------------------------------------------------
    // The bank (.obzpiano): read-only after loading, shared by every piano in the app.
    // ------------------------------------------------------------------------------------------
    class Bank
    {
    public:
        struct Partial
        {
            float          f = 0, peak = 0, phaseL = 0, phaseR = 0;
            uint32_t       frames = 0;
            const uint8_t* levL = nullptr; // 0.5 dB steps under peak
            const uint8_t* levR = nullptr;
            const int8_t*  stepL = nullptr; // phase wander per frame, 2 pi / 256 steps
            const int8_t*  stepR = nullptr;
        };
        struct Take
        {
            const int16_t*       pcm = nullptr; // stereo, interleaved
            uint32_t             frames = 0, join = 0, joinLen = 0;
            float                gain = 1, loudness = 0;
            std::vector<Partial> partials;
        };
        struct Release
        {
            const int16_t* pcm = nullptr;
            uint32_t       frames = 0;
            float          gain = 0;
        };

        bool load( const void* Data, size_t Size )
        {
            bytes.assign( (const uint8_t*)Data, (const uint8_t*)Data + Size );
            const uint8_t* p   = bytes.data();
            const uint8_t* end = p + bytes.size();
            auto u32 = [&]( uint32_t& v ) { if( p + 4 > end ) return false; std::memcpy( &v, p, 4 ); p += 4; return true; };
            auto f32 = [&]( float& v ) { if( p + 4 > end ) return false; std::memcpy( &v, p, 4 ); p += 4; return true; };
            if( Size < 8 || std::memcmp( p, "OBZP", 4 ) != 0 ) return false;
            p += 4;
            uint32_t version, nRoots, nLayers;
            if( !u32( version ) || version != 1 || !u32( rate ) || !u32( hop ) || !u32( nRoots ) || !u32( nLayers ) ) return false;
            if( nRoots == 0 || nRoots > 128 || nLayers == 0 || nLayers > 32 ) return false;
            roots.resize( nRoots );
            for( auto& r : roots ) if( !u32( r ) ) return false;
            layers = (int)nLayers;
            takes.assign( nRoots * nLayers, Take{} );
            for( auto& t : takes )
            {
                uint32_t nParts;
                if( !u32( t.frames ) || !u32( t.join ) || !u32( t.joinLen ) || !f32( t.gain ) || !u32( nParts ) ) return false;
                if( p + (size_t)t.frames * 4 > end ) return false;
                t.pcm = (const int16_t*)p;
                p += (size_t)t.frames * 4;
                t.partials.resize( nParts );
                for( auto& q : t.partials )
                {
                    if( !f32( q.f ) || !f32( q.peak ) || !f32( q.phaseL ) || !f32( q.phaseR ) || !u32( q.frames ) ) return false;
                    if( p + (size_t)q.frames * 4 > end ) return false;
                    q.levL  = p;
                    q.levR  = p + q.frames;
                    q.stepL = (const int8_t*)( p + 2 * q.frames );
                    q.stepR = (const int8_t*)( p + 3 * q.frames );
                    p += (size_t)q.frames * 4;
                }
                // loudness of the strike (first 0.2 s), for matching levels when Tone picks other layers
                double   e = 0;
                uint32_t n = std::min<uint32_t>( t.frames, rate / 5 );
                for( uint32_t i = 0; i < n * 2; ++i ) e += (double)t.pcm[i] * t.pcm[i];
                t.loudness = (float)std::sqrt( e / std::max<uint32_t>( 1, n * 2 ) ) * t.gain / 32768.f;
            }
            uint32_t nRel;
            if( !u32( nRel ) ) return false;
            for( uint32_t i = 0; i < nRel; ++i )
            {
                uint32_t note;
                Release  r;
                if( !u32( note ) || !u32( r.frames ) || !f32( r.gain ) ) return false;
                if( p + (size_t)r.frames * 4 > end ) return false;
                r.pcm = (const int16_t*)p;
                p += (size_t)r.frames * 4;
                if( note < 128 ) releases[note] = r;
            }
            return true;
        }

        const Take& take( int Root, int Layer ) const { return takes[(size_t)( Root * layers + Layer )]; }
        int  rootFor( int Note ) const
        {
            int best = 0;
            for( int i = 1; i < (int)roots.size(); ++i )
                if( std::abs( (int)roots[(size_t)i] - Note ) < std::abs( (int)roots[(size_t)best] - Note ) ) best = i;
            return best;
        }

        uint32_t                rate = 48000, hop = 1024;
        int                     layers = 0;
        std::vector<uint32_t>   roots;
        std::vector<Take>       takes;
        std::array<Release, 128> releases{};

    private:
        std::vector<uint8_t> bytes;
    };

    // One bank for every piano in the process (OB Studio can open several pianos).
    inline std::shared_ptr<const Bank> sharedBank( const void* Data = nullptr, size_t Size = 0 )
    {
        static std::mutex              m;
        static std::weak_ptr<const Bank> cache;
        std::lock_guard<std::mutex> lock( m );
        if( auto b = cache.lock() ) return b;
        if( !Data ) return {};
        auto b = std::make_shared<Bank>();
        if( !b->load( Data, Size ) ) return {};
        cache = b;
        return b;
    }

    // ------------------------------------------------------------------------------------------
    // Small effects
    // ------------------------------------------------------------------------------------------
    namespace fx
    {
        constexpr float kPi = 3.14159265358979f;

        struct SVF // Chamberlin-style TPT state-variable low-pass
        {
            float g = 0, k = 1.4f, a1 = 0, a2 = 0, a3 = 0, ic1 = 0, ic2 = 0;
            void  set( float Hz, float Rate, float Q = 0.6f )
            {
                g  = std::tan( kPi * std::min( Hz, 0.45f * Rate ) / Rate );
                k  = 1.f / Q;
                a1 = 1.f / ( 1.f + g * ( g + k ) );
                a2 = g * a1;
                a3 = g * a2;
            }
            float lp( float v0 )
            {
                const float v3 = v0 - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
                ic1 = 2 * v1 - ic1, ic2 = 2 * v2 - ic2;
                return v2;
            }
            void reset() { ic1 = ic2 = 0; }
        };

        struct OnePole
        {
            float a = 0, z = 0;
            void  set( float Hz, float Rate ) { a = 1.f - std::exp( -2 * kPi * Hz / Rate ); }
            float lp( float x ) { return z += a * ( x - z ); }
            float hp( float x ) { return x - lp( x ); }
        };

        // A smooth room: 8-line feedback delay network, Householder mixing, damped highs.
        struct Room
        {
            static constexpr int N = 8;
            std::vector<float>   line[N];
            int                  len[N]{}, pos[N]{};
            float                damp[N]{}, fb = 0.8f, dampA = 0.3f;
            std::vector<float>   pre;
            int                  preLen = 1, prePos = 0;
            OnePole              inHp[2];
            void prepare( float Rate )
            {
                static const float ms[N] = { 29.7f, 37.1f, 41.1f, 43.7f, 47.9f, 53.3f, 59.9f, 67.1f };
                for( int i = 0; i < N; ++i )
                {
                    len[i] = std::max( 8, (int)( ms[i] * 0.001f * Rate ) );
                    line[i].assign( (size_t)len[i], 0.f );
                    pos[i] = 0, damp[i] = 0;
                }
                preLen = std::max( 1, (int)( 0.012f * Rate ) );
                pre.assign( (size_t)preLen * 2, 0.f );
                prePos = 0;
                for( auto& h : inHp ) h.set( 120.f, Rate );
                setDecay( 1.6f, Rate );
            }
            void setDecay( float Seconds, float Rate )
            {
                const float meanLen = 47.5f * 0.001f * Rate;
                fb    = std::pow( 10.f, -3.f * meanLen / ( Seconds * Rate ) );
                dampA = 0.38f;
            }
            void reset()
            {
                for( int i = 0; i < N; ++i ) std::fill( line[i].begin(), line[i].end(), 0.f ), damp[i] = 0;
                std::fill( pre.begin(), pre.end(), 0.f );
            }
            // Adds the wet room to L/R (In* are the sends).
            void process( const float* InL, const float* InR, float* L, float* R, int Num, float Wet )
            {
                for( int n = 0; n < Num; ++n )
                {
                    // pre-delay
                    const int pp = prePos * 2;
                    const float il = pre[(size_t)pp], ir = pre[(size_t)pp + 1];
                    pre[(size_t)pp] = inHp[0].hp( InL[n] ), pre[(size_t)pp + 1] = inHp[1].hp( InR[n] );
                    if( ++prePos >= preLen ) prePos = 0;

                    float o[N], s = 0;
                    for( int i = 0; i < N; ++i )
                    {
                        o[i] = line[i][(size_t)pos[i]];
                        s += o[i];
                    }
                    s *= 2.f / N;
                    float outL = 0, outR = 0;
                    for( int i = 0; i < N; ++i )
                    {
                        float v = ( o[i] - s ) * fb + ( i & 1 ? ir : il ) * 0.35f;
                        damp[i] += dampA * ( v - damp[i] );
                        line[i][(size_t)pos[i]] = damp[i];
                        if( ++pos[i] >= len[i] ) pos[i] = 0;
                        ( i & 1 ? outR : outL ) += o[i];
                    }
                    L[n] += Wet * outL * 0.5f;
                    R[n] += Wet * outR * 0.5f;
                }
            }
        };

        // The open strings: with the sustain pedal down every string is free to ring along with what
        // you play (sympathetic resonance). Twelve tuned string loops, one per pitch class, whose
        // overtones cover the keyboard; they decay over several seconds, and the dampers stop them
        // when the pedal comes up.
        struct Strings
        {
            static constexpr int N = 12;
            std::vector<float> line[N];
            float              delay[N]{}, fb[N]{}, lp[N]{}, wr[N]{};
            int                pos[N]{};
            float              rate = 48000, damp = 0, dampTarget = 0, lpA = 0.55f;
            OnePole            inHp;
            void prepare( float Rate )
            {
                rate = Rate;
                for( int i = 0; i < N; ++i )
                {
                    const float f = 65.406f * std::pow( 2.f, i / 12.f ); // C2 .. B2
                    // the loop's lowpass delays the signal by about (1 - a) / a samples: take it off
                    delay[i] = Rate / f - ( 1.f - lpA ) / lpA;
                    line[i].assign( (size_t)std::ceil( delay[i] ) + 4, 0.f );
                    pos[i] = 0, lp[i] = 0;
                    fb[i]  = std::pow( 10.f, -3.f * ( delay[i] / Rate ) / 7.f ); // about 7 s to die away
                    wr[i]  = ( i * 5 % 12 ) / 11.f;                            // spread across the stereo field
                }
                inHp.set( 90.f, Rate );
            }
            void reset()
            {
                for( int i = 0; i < N; ++i ) std::fill( line[i].begin(), line[i].end(), 0.f ), lp[i] = 0;
            }
            // Adds the ringing strings to L / R. Open = pedal down; Amount = how much they ring.
            void process( const float* InL, const float* InR, float* L, float* R, int Num, bool Open, float Amount )
            {
                dampTarget = Open ? 0.f : 1.f;
                for( int n = 0; n < Num; ++n )
                {
                    damp += 0.002f * ( dampTarget - damp );
                    const float in = Open ? inHp.hp( 0.5f * ( InL[n] + InR[n] ) ) * Amount : 0.f;
                    if( !Open ) inHp.hp( 0.f );
                    float ol = 0, orr = 0;
                    for( int i = 0; i < N; ++i )
                    {
                        const int   sz = (int)line[i].size();
                        float       rp = (float)pos[i] - delay[i];
                        while( rp < 0 ) rp += (float)sz;
                        const int   a = (int)rp;
                        const float fr = rp - (float)a;
                        const float o = line[i][(size_t)a] + fr * ( line[i][(size_t)( a + 1 < sz ? a + 1 : 0 )] - line[i][(size_t)a] );
                        lp[i] += lpA * ( o - lp[i] );
                        const float g = fb[i] * ( 1.f - 0.6f * damp );  // the dampers fall back on the strings
                        line[i][(size_t)pos[i]] = in + lp[i] * g;
                        if( ++pos[i] >= sz ) pos[i] = 0;
                        ol += o * ( 1.f - wr[i] ), orr += o * wr[i];
                    }
                    L[n] += ol * 0.25f, R[n] += orr * 0.25f;
                }
            }
        };

        // Tape / old sampler: wow and flutter, the shared tube for warmth, rolled-off ends, hiss.
        struct Lofi
        {
            float              rate = 48000;
            std::vector<float> buf[2];
            int                w = 0, size = 1;
            double             wowPh = 0, flPh = 0;
            float              drift = 0, driftT = 0;
            uint32_t           seed = 1234567;
            OnePole            hp[2], lp1[2], lp2[2];
            obz::TubeAmp       tube;
            float              last = -1;
            void prepare( float Rate )
            {
                rate = Rate;
                size = (int)( 0.05f * Rate ) + 4;
                for( auto& b : buf ) b.assign( (size_t)size, 0.f );
                w = 0;
                tube.prepare( Rate );
                last = -1;
            }
            void reset()
            {
                for( auto& b : buf ) std::fill( b.begin(), b.end(), 0.f );
                tube.reset();
            }
            float noise()
            {
                seed = seed * 1664525u + 1013904223u;
                return (float)(int32_t)seed * ( 1.f / 2147483648.f );
            }
            void process( float* L, float* R, int Num, float Amount, float Wobble )
            {
                if( Amount <= 0.001f && Wobble <= 0.001f ) return;
                if( std::abs( Amount - last ) > 0.002f )
                {
                    last = Amount;
                    for( int c = 0; c < 2; ++c )
                    {
                        hp[c].set( 20.f + 140.f * Amount, rate );
                        lp1[c].set( 16000.f * std::pow( 0.3f, Amount ), rate );
                        lp2[c].set( 19000.f * std::pow( 0.35f, Amount ), rate );
                    }
                    tube.setDrive( 0.15f + 0.4f * Amount );
                    tube.setWarmth( 0.6f + 0.35f * Amount );
                    tube.setFeel( 0.5f );
                }
                const float depth  = ( 0.0006f * Amount + 0.0025f * Wobble ) * rate; // samples
                const float flDep  = 0.00008f * Amount * rate;
                const float hiss   = 0.0012f * Amount * Amount;
                const double wowInc = 0.55 / rate, flInc = 6.3 / rate;
                float* io[2] = { L, R };
                for( int n = 0; n < Num; ++n )
                {
                    wowPh += wowInc, flPh += flInc;
                    if( wowPh >= 1 ) wowPh -= 1;
                    if( flPh >= 1 ) flPh -= 1;
                    driftT += 0.00002f * ( noise() * 0.5f - driftT );
                    drift += 0.0005f * ( driftT - drift );
                    const float d = 2.f + depth * ( 1.f + (float)std::sin( 2 * M_PI * wowPh ) + drift * 4.f )
                                    + flDep * ( 1.f + (float)std::sin( 2 * M_PI * flPh ) );
                    for( int c = 0; c < 2; ++c )
                    {
                        buf[c][(size_t)w] = io[c][n];
                        float rp = (float)w - d;
                        while( rp < 0 ) rp += (float)size;
                        const int   i0 = (int)rp;
                        const float fr = rp - (float)i0;
                        const int   i1 = i0 + 1 >= size ? 0 : i0 + 1;
                        float       v  = buf[c][(size_t)i0] + fr * ( buf[c][(size_t)i1] - buf[c][(size_t)i0] );
                        v              = hp[c].hp( v );
                        v              = lp2[c].lp( lp1[c].lp( v ) );
                        io[c][n]       = v + hiss * noise();
                    }
                    if( ++w >= size ) w = 0;
                }
                tube.process( L, R, Num );
            }
        };
    }

    // ------------------------------------------------------------------------------------------
    // The engine
    // ------------------------------------------------------------------------------------------
    class Engine
    {
    public:
        static constexpr int kVoices     = 24; // OB Loops: 24 on the MPC Sample (48 in the apps)
        static constexpr int kMaxPartial = 64;
        static constexpr int kBlock      = 256;
        // damper noise level: the recorded release noises sit about 20 dB under the notes here
        static inline float    kReleaseLevel = 0.25f; // key-up recording level against the string's peak
        static inline float    kStrings = 0.025f; // how much the open strings ring along (sustain pedal)
        static inline float    kBloom = 0.22f; // open-strings ring while the sustain pedal is down
        static inline float    kTouchExtra = 0.75f; // extra loudness range on top of the recordings'
        static inline float    kDampSlow = 0.13f, kDampFast = 0.06f; // damper time constants, bass .. top damped key
        static inline float    kLayerByVelocity = 0.5f; // 0 = strike chosen by loudness alone, 1 = by velocity alone

        void setBank( std::shared_ptr<const Bank> B ) { pendingBank = std::move( B ); }
        bool hasBank() const { return bank != nullptr || pendingBank != nullptr; }

        void prepare( double SampleRate )
        {
            rate = (float)SampleRate;
            followCoef = std::exp( -1.f / ( 0.1f * rate ) );
            if( pendingBank ) bank = pendingBank;
            for( auto& v : voices ) v.active = false;
            for( auto& r : rels ) r.active = false;
            room.prepare( rate );
            strings.prepare( rate );
            lofi.prepare( rate );
            for( auto& t : tilt ) t.set( 700.f, rate );
            bloomSend = 0;
            ageCounter = 0;
            // fixed 1.8 s room; the sustain-pedal bloom goes into the same room, quieter
            room.setDecay( 1.8f, rate );
        }

        void setParam( int P, float V ) { if( P >= 0 && P < NumParams ) params[(size_t)P] = std::clamp( V, 0.f, 1.f ); }
        float getParam( int P ) const { return P >= 0 && P < NumParams ? params[(size_t)P] : 0.f; }
        void setPitchBend( float Semitones ) { bend = Semitones; }
        void setModWheel( float V ) { modWheel = std::clamp( V, 0.f, 1.f ); }
        void setSoftPedal( bool On ) { softPedal = On; }

        void setSustain( bool On )
        {
            sustain = On;
            if( !On )
                for( auto& v : voices )
                    if( v.active && v.keyUp && !v.released ) release( v );
        }

        void allNotesOff()
        {
            for( auto& v : voices ) v.active = false;
            for( auto& r : rels ) r.active = false;
        }

        void noteOn( int Note, int Velocity )
        {
            if( Velocity <= 0 ) { noteOff( Note ); return; }
            if( !bank ) { if( pendingBank ) bank = pendingBank; else return; }

            // a re-strike damps what is still ringing on that string, quickly
            for( auto& v : voices )
                if( v.active && v.note == Note && !v.restruck )
                {
                    v.restruck = true;
                    v.dampCoef = std::exp( -1.f / ( 0.07f * rate ) );
                    v.released = true;
                }

            Voice& v = freeVoice();
            startVoice( v, Note, Velocity );
        }

        void noteOff( int Note )
        {
            for( auto& v : voices )
                if( v.active && v.note == Note && !v.keyUp )
                {
                    v.keyUp = true;
                    if( !sustain ) release( v );
                }
        }

        // Adds the piano into L / R.
        void render( float* L, float* R, int Num )
        {
            if( pendingBank && !bank ) bank = pendingBank;
            int done = 0;
            while( done < Num )
            {
                const int n = std::min( kBlock, Num - done );
                renderBlock( L + done, R + done, n );
                done += n;
            }
        }

        int activeVoices() const
        {
            int c = 0;
            for( auto& v : voices ) c += v.active ? 1 : 0;
            return c;
        }

    private:
        struct LayerPlay
        {
            const Bank::Take* take = nullptr;
            float             w    = 0; // level of this layer in the voice
            // the model, in structure-of-arrays form so the inner loop runs in SIMD
            int   count = 0;
            int   src[kMaxPartial]{};
            alignas( 16 ) float reL[kMaxPartial]{}, imL[kMaxPartial]{}, reR[kMaxPartial]{}, imR[kMaxPartial]{};
            alignas( 16 ) float cL[kMaxPartial]{}, sL[kMaxPartial]{}, cR[kMaxPartial]{}, sR[kMaxPartial]{};
            alignas( 16 ) float aL[kMaxPartial]{}, aR[kMaxPartial]{}, dL[kMaxPartial]{}, dR[kMaxPartial]{};
            float tL[kMaxPartial]{}, tR[kMaxPartial]{};
        };

        struct Voice
        {
            bool     active = false, keyUp = false, released = false, restruck = false, modelOn = false;
            int      note = 0, root = 0, velocity = 0;
            uint64_t age = 0;
            double   pos = 0;   // in bank samples since the strike
            double   ratio = 1; // pitch shift from the recorded key
            int      frame = 0; // model frame (0 = the join)
            LayerPlay lay[2];
            int      nLayers = 0;
            float    env = 1, dampCoef = 1, follow = 0; // follow: how loud the string is right now (peak)
            bool     dampers = true;
            fx::SVF  felt[2];
            bool     useFelt = false;
            // between two recorded strikes: a gentle high shelf moves the tone toward the next one,
            // so every velocity sounds a little different, not 8 steps
            fx::OnePole shelfLp[2];
            float    shelfGain = 1.f;
            float    level = 1;
        };

        struct ReleasePlay
        {
            bool                  active = false;
            const Bank::Release* r = nullptr;
            double                pos = 0, inc = 1;
            float                 gain = 0;
        };

        Voice& freeVoice()
        {
            for( auto& v : voices ) if( !v.active ) return v;
            // steal: the quietest released voice, otherwise the oldest
            Voice* best = nullptr;
            for( auto& v : voices )
                if( v.released && ( !best || v.env * v.level < best->env * best->level ) ) best = &v;
            if( !best )
                for( auto& v : voices ) if( !best || v.age < best->age ) best = &v;
            return *best;
        }

        float touchCurve( int Velocity ) const
        {
            const float v = Velocity / 127.f;
            // Touch 0 = light (loud with little effort) .. 1 = heavy
            const float gamma = std::pow( 2.f, ( params[Touch] - 0.5f ) * 2.2f );
            return std::pow( v, gamma );
        }

        void startVoice( Voice& v, int Note, int Velocity )
        {
            const Bank& b = *bank;
            v       = Voice{};
            v.active = true;
            v.note = Note, v.velocity = Velocity, v.age = ++ageCounter;
            v.root  = b.rootFor( Note );
            v.ratio = std::pow( 2.0, ( Note - (int)b.roots[(size_t)v.root] ) / 12.0 );
            v.dampers = Note <= 88; // a real grand has no dampers on its top keys

            const float vel  = touchCurve( Velocity );
            const int   L    = b.layers;
            auto loudAt = [&]( float X )
            {
                const int   i = std::min( (int)X, L - 2 < 0 ? 0 : L - 2 );
                const float f = L > 1 ? X - i : 0.f;
                const float a = b.take( v.root, i ).loudness, c = L > 1 ? b.take( v.root, i + 1 ).loudness : a;
                return a + f * ( c - a );
            };
            // how loud this touch should be: the recordings' range plus a little extra on top, since a
            // real piano under your hands spans more than the recordings do
            const float target = loudAt( vel * ( L - 1 ) ) * std::pow( 0.03f + 0.97f * vel, kTouchExtra );
            // the strike a real piano makes at that loudness: soft playing uses the soft strikes (darker,
            // less hammer knock), not a hard strike turned down
            float xNat = 0.f, below = 1.f;
            if( target <= b.take( v.root, 0 ).loudness ) below = target / std::max( b.take( v.root, 0 ).loudness, 1e-9f );
            else
            {
                xNat = (float)( L - 1 );
                for( int i = 0; i + 1 < L; ++i )
                {
                    const float a = b.take( v.root, i ).loudness, c = b.take( v.root, i + 1 ).loudness;
                    if( target <= c && c > a ) { xNat = i + ( target - a ) / ( c - a ); break; }
                }
            }
            xNat = xNat + kLayerByVelocity * ( vel * ( L - 1 ) - xNat ) * ( below < 1.f ? 0.f : 1.f );
            // Tone / Felt / soft pedal pick softer or harder strikes, then the level is matched back
            const float bias = ( params[Tone] - 0.5f ) * 3.0f - params[Felt] * 1.2f - ( softPedal ? 1.5f : 0.f );
            const float x    = std::clamp( xNat + bias, 0.f, (float)( L - 1 ) );

            // the nearest recorded strike (blending two strikes of the same key smears the attack: they
            // never line up exactly), with its level matched to the target
            const int li = std::clamp( (int)std::lround( x ), 0, L - 1 );
            v.nLayers     = 1;
            v.lay[0].take = &b.take( v.root, li );
            v.lay[0].w    = 1.f;
            const float own = std::max( b.take( v.root, li ).loudness, 1e-9f );
            v.level = std::clamp( target / own, 0.f, 4.f ) * ( softPedal ? 0.8f : 1.f );
            {
                // between two recorded strikes a gentle high shelf moves the tone toward the next one
                // (about 5 dB of top end per layer); below the softest strike the tone keeps darkening
                const float between = std::clamp( x - (float)li, -0.5f, 0.5f );
                const float darker  = std::min( 0.f, 20.f * std::log10( std::max( below, 1e-4f ) ) ) * 0.35f;
                // the soft pedal also moves the hammers onto fresher felt: a softer, rounder tone
                v.shelfGain = std::pow( 10.f, ( between * 5.f + std::max( darker, -14.f ) - ( softPedal ? 4.f : 0.f ) ) / 20.f );
                for( auto& sh : v.shelfLp ) sh.set( 1800.f, rate ), sh.z = 0;
            }

            // Felt: a felt strip, darker the softer you play
            const float felt = params[Felt];
            v.useFelt = felt > 0.01f;
            if( v.useFelt )
            {
                const float f0 = 440.f * std::pow( 2.f, ( Note - 69 ) / 12.f );
                const float k  = 2.f + 70.f * std::pow( 1.f - felt, 2.2f );
                const float hz = std::clamp( f0 * k * ( 0.45f + 0.75f * vel ), 180.f, 18000.f );
                for( auto& s : v.felt ) s.set( hz, rate, 0.55f ), s.reset();
            }
        }

        void release( Voice& v )
        {
            if( v.released ) return;
            v.released = true;
            if( !v.dampers ) return;
            // the damper landing back on the string: a soft felt touch, under the note
            if( bank && !v.restruck ) startReleaseNoise( v.note, v.follow );
            // dampers: big bass strings take longer to stop
            const float t = kDampSlow - ( kDampSlow - kDampFast ) * std::clamp( ( v.note - 21 ) / 67.f, 0.f, 1.f );
            v.dampCoef    = std::exp( -1.f / ( t * rate ) );
        }

        // The key-up recording (damper felt plus what is left of the string), scaled to how loud the
        // string still is: a long-held note that has faded gets a faint key-up, not a loud one.
        void startReleaseNoise( int Note, float StringPeak )
        {
            const auto& r = bank->releases[(size_t)std::clamp( Note, 0, 127 )];
            if( !r.pcm || r.frames == 0 ) return;
            for( auto& p : rels )
                if( !p.active )
                {
                    p.active = true, p.r = &r, p.pos = 0;
                    p.inc    = bank->rate / rate;
                    p.gain   = kReleaseLevel * StringPeak * ( 1.f - 0.8f * params[Felt] ) * r.gain / 32768.f;
                    return;
                }
        }

        static inline float hermite( float xm1, float x0, float x1, float x2, float t )
        {
            const float c1 = 0.5f * ( x1 - xm1 ), c2 = xm1 - 2.5f * x0 + 2.f * x1 - 0.5f * x2,
                        c3 = 0.5f * ( x2 - xm1 ) + 1.5f * ( x0 - x1 );
            return ( ( c3 * t + c2 ) * t + c1 ) * t + x0;
        }

        // Turns the model on at frame 0 with each partial's phase where the recording has it.
        void startModel( Voice& v )
        {
            v.modelOn = true;
            v.frame   = 0;
            const float sr = (float)bank->rate;
            for( int li = 0; li < v.nLayers; ++li )
            {
                auto& lp = v.lay[li];
                const auto& t = *lp.take;
                const double t0 = (double)( t.join / bank->hop ) * bank->hop;
                const float  since = (float)( v.pos - t0 );
                lp.count = 0;
                for( int i = 0; i < (int)t.partials.size() && lp.count < kMaxPartial; ++i )
                {
                    const auto& q = t.partials[(size_t)i];
                    if( q.frames < 2 ) continue;
                    const int   k  = lp.count++;
                    const float w0 = 2 * fx::kPi * q.f / sr;
                    const float pl = q.phaseL + w0 * since, pr = q.phaseR + w0 * since;
                    lp.src[k] = i;
                    lp.reL[k] = std::cos( pl ), lp.imL[k] = std::sin( pl );
                    lp.reR[k] = std::cos( pr ), lp.imR[k] = std::sin( pr );
                    const float g = lp.w * v.level;
                    lp.aL[k] = g * q.peak * lev( q.levL[0] );
                    lp.aR[k] = g * q.peak * lev( q.levR[0] );
                }
                setFrameTargets( v, lp );
            }
        }

        static inline float lev( uint8_t Q ) { return Q >= 200 ? 0.f : std::pow( 10.f, -(float)Q / 40.f ); }

        void setFrameTargets( Voice& v, LayerPlay& lp )
        {
            const int m = v.frame;
            for( int k = 0; k < lp.count; ++k )
            {
                const auto& q = lp.take->partials[(size_t)lp.src[k]];
                const float g = lp.w * v.level * q.peak;
                lp.tL[k] = m + 1 < (int)q.frames ? g * lev( q.levL[m + 1] ) : 0.f;
                lp.tR[k] = m + 1 < (int)q.frames ? g * lev( q.levR[m + 1] ) : 0.f;
            }
        }

        // Drops partials that have died away (keeps the arrays packed).
        void compact( LayerPlay& lp, int Frame )
        {
            int w = 0;
            for( int k = 0; k < lp.count; ++k )
            {
                const auto& q    = lp.take->partials[(size_t)lp.src[k]];
                const bool  dead = Frame + 1 >= (int)q.frames
                                  || ( lp.aL[k] < 2e-6f && lp.aR[k] < 2e-6f && lp.tL[k] < 2e-6f && lp.tR[k] < 2e-6f );
                if( dead ) continue;
                if( w != k )
                {
                    lp.src[w] = lp.src[k];
                    lp.reL[w] = lp.reL[k], lp.imL[w] = lp.imL[k], lp.reR[w] = lp.reR[k], lp.imR[w] = lp.imR[k];
                    lp.aL[w] = lp.aL[k], lp.aR[w] = lp.aR[k], lp.tL[w] = lp.tL[k], lp.tR[w] = lp.tR[k];
                }
                ++w;
            }
            lp.count = w;
        }

        void renderVoice( Voice& v, float* outL, float* outR, int Num )
        {
            const Bank& b    = *bank;
            const double inc = v.ratio * std::pow( 2.0, bend / 12.0 ) * b.rate / rate; // bank samples per host sample
            const auto&  t0  = *v.lay[0].take;
            const double join = t0.join, joinEnd = (double)t0.join + t0.joinLen;
            const double modelStart = (double)( t0.join / b.hop ) * b.hop;
            const float  sr = (float)b.rate, step = 2 * fx::kPi / 256.f;

            float vl[kBlock], vr[kBlock];
            int   i = 0;
            while( i < Num )
            {
                // run until the block ends or the model reaches its next frame (or has to start)
                int k = Num - i;
                double boundary = v.modelOn ? modelStart + (double)( v.frame + 1 ) * b.hop : modelStart;
                if( v.pos < boundary || v.modelOn )
                {
                    const int until = (int)std::ceil( ( boundary - v.pos ) / inc );
                    k = std::clamp( until, 1, k );
                }

                // the recording
                for( int n = 0; n < k; ++n ) vl[n] = vr[n] = 0.f;
                if( v.pos < joinEnd )
                {
                    for( int li = 0; li < v.nLayers; ++li )
                    {
                        const auto& t = *v.lay[li].take;
                        const float g = v.lay[li].w * v.level * t.gain / 32768.f;
                        double      p = v.pos;
                        for( int n = 0; n < k; ++n, p += inc )
                        {
                            if( p >= joinEnd ) break;
                            const int   ix = (int)p;
                            const float fr = (float)( p - ix );
                            const int   a = std::max( ix - 1, 0 ), c = std::min( ix + 1, (int)t.frames - 1 ), d = std::min( ix + 2, (int)t.frames - 1 );
                            const int16_t* s = t.pcm;
                            float xf = 1.f;
                            if( p > join ) xf = 0.5f + 0.5f * std::cos( fx::kPi * (float)( ( p - join ) / t.joinLen ) );
                            vl[n] += g * xf * hermite( s[a * 2], s[ix * 2], s[c * 2], s[d * 2], fr );
                            vr[n] += g * xf * hermite( s[a * 2 + 1], s[ix * 2 + 1], s[c * 2 + 1], s[d * 2 + 1], fr );
                        }
                    }
                }

                // the model
                if( v.modelOn )
                {
                    for( int li = 0; li < v.nLayers; ++li )
                    {
                        auto& lp = v.lay[li];
                        const int cnt = lp.count;
                        if( cnt == 0 ) continue;
                        const int m = v.frame;
                        // per-host-sample rotation for this stretch (pitch bend folded in) and level ramps
                        const float hostLeft = (float)std::max( 1.0, std::ceil( ( modelStart + (double)( m + 1 ) * b.hop - v.pos ) / inc ) );
                        for( int q = 0; q < cnt; ++q )
                        {
                            const auto& pp = lp.take->partials[(size_t)lp.src[q]];
                            const float base = 2 * fx::kPi * pp.f / sr;
                            const float wl = (float)( ( base + pp.stepL[m] * step / (float)b.hop ) * inc );
                            const float wr = (float)( ( base + pp.stepR[m] * step / (float)b.hop ) * inc );
                            lp.cL[q] = std::cos( wl ), lp.sL[q] = std::sin( wl );
                            lp.cR[q] = std::cos( wr ), lp.sR[q] = std::sin( wr );
                            lp.dL[q] = ( lp.tL[q] - lp.aL[q] ) / hostLeft;
                            lp.dR[q] = ( lp.tR[q] - lp.aR[q] ) / hostLeft;
                        }
                        // crossfade in, matching the recording's fade out
                        double p = v.pos;
                        for( int n = 0; n < k; ++n, p += inc )
                        {
                            float xf = 1.f;
                            if( p < join ) xf = 0.f;
                            else if( p < joinEnd ) xf = 0.5f - 0.5f * std::cos( fx::kPi * (float)( ( p - join ) / t0.joinLen ) );
                            float sl[8] = {}, sr8[8] = {};
                            int q = 0;
                            for( ; q + 8 <= cnt; q += 8 )
                                for( int j = 0; j < 8; ++j )
                                {
                                    const int z = q + j;
                                    const float rl = lp.reL[z] * lp.cL[z] - lp.imL[z] * lp.sL[z];
                                    lp.imL[z]      = lp.reL[z] * lp.sL[z] + lp.imL[z] * lp.cL[z];
                                    lp.reL[z]      = rl;
                                    const float rr = lp.reR[z] * lp.cR[z] - lp.imR[z] * lp.sR[z];
                                    lp.imR[z]      = lp.reR[z] * lp.sR[z] + lp.imR[z] * lp.cR[z];
                                    lp.reR[z]      = rr;
                                    sl[j] += lp.aL[z] * rl;
                                    sr8[j] += lp.aR[z] * rr;
                                    lp.aL[z] += lp.dL[z];
                                    lp.aR[z] += lp.dR[z];
                                }
                            float accL = 0, accR = 0;
                            for( ; q < cnt; ++q )
                            {
                                const float rl = lp.reL[q] * lp.cL[q] - lp.imL[q] * lp.sL[q];
                                lp.imL[q]      = lp.reL[q] * lp.sL[q] + lp.imL[q] * lp.cL[q];
                                lp.reL[q]      = rl;
                                const float rr = lp.reR[q] * lp.cR[q] - lp.imR[q] * lp.sR[q];
                                lp.imR[q]      = lp.reR[q] * lp.sR[q] + lp.imR[q] * lp.cR[q];
                                lp.reR[q]      = rr;
                                accL += lp.aL[q] * rl;
                                accR += lp.aR[q] * rr;
                                lp.aL[q] += lp.dL[q];
                                lp.aR[q] += lp.dR[q];
                            }
                            for( int j = 0; j < 8; ++j ) accL += sl[j], accR += sr8[j];
                            vl[n] += xf * accL;
                            vr[n] += xf * accR;
                        }
                        // keep the oscillators exactly on the unit circle
                        for( int q2 = 0; q2 < cnt; ++q2 )
                        {
                            const float nl = 1.f / std::sqrt( lp.reL[q2] * lp.reL[q2] + lp.imL[q2] * lp.imL[q2] );
                            const float nr = 1.f / std::sqrt( lp.reR[q2] * lp.reR[q2] + lp.imR[q2] * lp.imR[q2] );
                            lp.reL[q2] *= nl, lp.imL[q2] *= nl, lp.reR[q2] *= nr, lp.imR[q2] *= nr;
                        }
                    }
                }

                v.pos += inc * k;

                if( !v.modelOn && v.pos >= modelStart ) startModel( v );
                else if( v.modelOn && v.pos >= modelStart + (double)( v.frame + 1 ) * b.hop )
                {
                    ++v.frame;
                    bool any = false;
                    for( int li = 0; li < v.nLayers; ++li )
                    {
                        auto& lp = v.lay[li];
                        for( int q = 0; q < lp.count; ++q ) lp.aL[q] = lp.tL[q], lp.aR[q] = lp.tR[q];
                        compact( lp, v.frame );
                        setFrameTargets( v, lp );
                        any = any || lp.count > 0;
                    }
                    if( !any && v.pos >= joinEnd ) v.active = false;
                }

                // felt, dampers, into the mix
                for( int n = 0; n < k; ++n )
                {
                    float l = vl[n], r = vr[n];
                    if( v.shelfGain != 1.f )
                    {
                        const float lo = v.shelfLp[0].lp( l ), ro = v.shelfLp[1].lp( r );
                        l = lo + ( l - lo ) * v.shelfGain, r = ro + ( r - ro ) * v.shelfGain;
                    }
                    if( v.useFelt ) l = v.felt[0].lp( l ), r = v.felt[1].lp( r );
                    if( v.released ) v.env *= v.dampCoef;
                    outL[i + n] += l * v.env;
                    outR[i + n] += r * v.env;
                    v.follow = std::max( std::max( std::abs( l ), std::abs( r ) ) * v.env, v.follow * followCoef );
                }
                if( v.env < 1e-4f ) { v.active = false; return; }
                if( !v.active ) return;
                i += k;
            }
        }

        void renderBlock( float* L, float* R, int Num )
        {
            float dl[kBlock] = {}, dr[kBlock] = {};
            if( bank )
            {
                for( auto& v : voices )
                    if( v.active ) renderVoice( v, dl, dr, Num );
                for( auto& p : rels )
                {
                    if( !p.active ) continue;
                    const auto& r = *p.r;
                    for( int n = 0; n < Num; ++n )
                    {
                        const int ix = (int)p.pos;
                        if( ix + 1 >= (int)r.frames ) { p.active = false; break; }
                        const float fr = (float)( p.pos - ix );
                        dl[n] += p.gain * ( r.pcm[ix * 2] + fr * ( r.pcm[ix * 2 + 2] - r.pcm[ix * 2] ) );
                        dr[n] += p.gain * ( r.pcm[ix * 2 + 1] + fr * ( r.pcm[ix * 2 + 3] - r.pcm[ix * 2 + 1] ) );
                        p.pos += p.inc;
                    }
                }
            }

            // Tone: a gentle tilt around 700 Hz (+-4 dB at the ends), on top of the strike choice
            const float tiltDb = ( params[Tone] - 0.5f ) * 8.f;
            const float hiG = std::pow( 10.f, tiltDb / 40.f ), loG = 1.f / hiG;
            for( int n = 0; n < Num; ++n )
            {
                const float lo = tilt[0].lp( dl[n] ), lo2 = tilt[1].lp( dr[n] );
                dl[n] = lo * loG + ( dl[n] - lo ) * hiG;
                dr[n] = lo2 * loG + ( dr[n] - lo2 ) * hiG;
            }

            // the open strings ring along while the sustain pedal is down
            {
                float sl[kBlock] = {}, sr[kBlock] = {};
                std::copy( dl, dl + Num, sl ), std::copy( dr, dr + Num, sr );
                strings.process( sl, sr, dl, dr, Num, sustain, kStrings );
            }

            lofi.process( dl, dr, Num, params[Lofi], modWheel );

            // Room, plus the open-strings bloom while the sustain pedal is down
            const float bloomTarget = sustain ? kBloom : 0.f;
            float sendL[kBlock], sendR[kBlock];
            const float roomAmt = params[Room];
            for( int n = 0; n < Num; ++n )
            {
                bloomSend += 0.0005f * ( bloomTarget - bloomSend );
                const float s = roomAmt + bloomSend;
                sendL[n] = dl[n] * s, sendR[n] = dr[n] * s;
            }
            const float dry = 1.f - 0.35f * roomAmt * roomAmt;
            for( int n = 0; n < Num; ++n ) dl[n] *= dry, dr[n] *= dry;
            room.process( sendL, sendR, dl, dr, Num, 0.9f );

            const float vol = std::pow( 10.f, ( -30.f + 36.f * params[Volume] ) / 20.f ) * 1.0f;
            for( int n = 0; n < Num; ++n )
            {
                L[n] += dl[n] * vol;
                R[n] += dr[n] * vol;
            }
        }

        std::shared_ptr<const Bank> bank, pendingBank;
        std::array<Voice, kVoices>  voices{};
        std::array<ReleasePlay, 16> rels{};
        std::array<float, NumParams> params{ 0.5f, 0.f, 0.5f, 0.22f, 0.f, 0.7f };
        float    rate = 48000, bend = 0, modWheel = 0, bloomSend = 0, followCoef = 0.9998f;
        bool     sustain = false, softPedal = false;
        uint64_t ageCounter = 0;
        fx::Room room;
        fx::Strings strings;
        fx::Lofi lofi;
        fx::OnePole tilt[2];
    };
}
