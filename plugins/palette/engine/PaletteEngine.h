// OB Palette: four-module colour console (Tone, Motion, Space, Texture), 20 effects.
// SPDX-License-Identifier: AGPL-3.0-or-later
//
//   in -> [Tone] -> [Motion] -> [Space] -> [Texture] -> Mix with dry -> Output (soft limit)
//   (the order can be changed; Texture can also sit before Motion or before Space, or first)
//
// The engine is plain C++17 with no host code, so the same file runs in the MPC plugin, in OB
// Loops / OB Sampler, and in the JUCE apps.
//
// Scenes: a scene fills in every module (types, knob positions, levels). The five "macro" knobs then
// lean on the scene: Amount scales every module's amount, Tone tilts, Speed moves Rate + Time,
// Drift scales both drifts, and Mix blends with the dry signal. Each macro is neutral at 50%.
// Scene 0 ("Manual") uses the individual module settings instead.
#pragma once

#include "PaletteDSP.h"
#include "PaletteMotion.h"
#include "PaletteSpace.h"
#include "PaletteTexture.h"
#include "PaletteTone.h"

namespace obp
{
    constexpr int kOff = -1;

    struct ModuleSettings
    {
        int   toneType{ ToneModule::Drive }, motionType{ kOff }, spaceType{ SpaceModule::Verb }, textureType{ kOff };
        float tilt{ 0.5f }, rate{ 0.5f }, time{ 0.5f };
        float toneAmt{ 0.3f }, motionAmt{ 0.5f }, spaceAmt{ 0.3f }, textureAmt{ 0.5f };
        float sense{ 0.5f }, motionDrift{ 0.f }, spaceDrift{ 0.f };
        float toneLevel{ 1.f }, motionLevel{ 1.f }, spaceLevel{ 1.f }, textureLevel{ 1.f }; // linear gains
        int   filterStyle{ TextureModule::LowPass };
        float textureTone{ 0.5f }; // tilt EQ right after Texture, 0.5 = flat
        int   order{ 0 }; // see Order below
    };

    enum Order
    {
        OrderToneMotionSpaceTexture = 0, // T M S X (default)
        OrderToneMotionTextureSpace,     // texture before the echoes
        OrderToneTextureMotionSpace,     // texture right after tone
        OrderTextureToneMotionSpace,     // texture first
        kNumOrders
    };

    struct Scene
    {
        const char*    name;
        ModuleSettings s;
    };

    // ---- factory scenes (index 0 = Manual) ----
    inline const std::vector<Scene>& scenes()
    {
        static const std::vector<Scene> list = []
        {
            using T = ToneModule;
            using M = MotionModule;
            using S = SpaceModule;
            using X = TextureModule;
            std::vector<Scene> v;
            auto add = [&]( const char* name, int tt, float ta, int mt, float rate, float ma, float md, int st, float time, float sa, float sd, int xt,
                            float xa, float tilt = 0.5f, float spaceLevel = 1.f, int style = X::LowPass, int order = 0 )
            {
                ModuleSettings s;
                s.toneType = tt, s.toneAmt = ta, s.motionType = mt, s.rate = rate, s.motionAmt = ma, s.motionDrift = md;
                s.spaceType = st, s.time = time, s.spaceAmt = sa, s.spaceDrift = sd, s.textureType = xt, s.textureAmt = xa;
                s.tilt = tilt, s.spaceLevel = spaceLevel, s.filterStyle = style, s.order = order;
                v.push_back( { name, s } );
            };
            add( "Manual", T::Drive, 0.3f, kOff, 0.5f, 0.5f, 0.f, S::Verb, 0.5f, 0.3f, 0.f, kOff, 0.5f );
            add( "Warm Glow", T::Polish, 0.45f, kOff, 0.5f, 0.5f, 0.f, S::Verb, 0.3f, 0.25f, 0.1f, X::Cassette, 0.22f, 0.45f );
            add( "Lofi Keys", T::Polish, 0.3f, M::Vibrato, 0.33f, 0.28f, 0.35f, S::Verb, 0.35f, 0.3f, 0.2f, X::Cassette, 0.55f, 0.4f );
            add( "Dusty Tape", kOff, 0.f, M::Vibrato, 0.25f, 0.15f, 0.5f, S::Tape, 0.45f, 0.38f, 0.5f, X::Cassette, 0.7f, 0.42f, 0.8f );
            add( "Soul Trem", T::Drive, 0.22f, M::Tremolo, 0.45f, 0.42f, 0.05f, S::Verb, 0.45f, 0.26f, 0.1f, kOff, 0.f, 0.47f );
            add( "Chorus Dream", kOff, 0.f, M::Double, 0.45f, 0.65f, 0.25f, S::Verb, 0.7f, 0.35f, 0.25f, kOff, 0.f, 0.55f );
            add( "Phase Funk", T::Drive, 0.35f, M::Phaser, 0.32f, 0.35f, 0.f, S::Bucket, 0.22f, 0.2f, 0.1f, kOff, 0.f, 0.55f, 0.7f );
            add( "Dub Echo", kOff, 0.f, kOff, 0.5f, 0.f, 0.f, S::Tape, 0.62f, 0.66f, 0.35f, X::Filter, 0.55f, 0.45f, 0.9f );
            add( "Cloud Pad", T::Swell, 0.55f, M::Double, 0.5f, 0.4f, 0.2f, S::Verb, 0.95f, 0.62f, 0.4f, X::Cassette, 0.18f, 0.45f );
            add( "Reverse Dream", T::Polish, 0.3f, M::Vibrato, 0.3f, 0.18f, 0.2f, S::Reverse, 0.5f, 0.5f, 0.15f, X::Cassette, 0.3f, 0.45f );
            add( "Octave Up", kOff, 0.f, M::Pitch, 1.f, 0.38f, 0.f, S::Verb, 0.65f, 0.35f, 0.2f, kOff, 0.f, 0.5f );
            add( "Sub Octave", T::Polish, 0.3f, M::Pitch, 0.f, 0.45f, 0.f, kOff, 0.5f, 0.f, 0.f, X::Filter, 0.6f, 0.45f );
            add( "Fuzz Wall", T::Fuzz, 0.7f, kOff, 0.5f, 0.f, 0.f, S::Verb, 0.6f, 0.25f, 0.1f, kOff, 0.f, 0.42f );
            add( "Fuzz Phase", T::Fuzz, 0.55f, M::Phaser, 0.18f, 0.6f, 0.1f, S::Bucket, 0.3f, 0.25f, 0.2f, kOff, 0.f, 0.55f, 0.8f );
            add( "Growl Synth", T::Growl, 0.6f, kOff, 0.5f, 0.f, 0.f, S::Bucket, 0.2f, 0.25f, 0.1f, kOff, 0.f, 0.75f, 0.8f );
            add( "Howl Pad", T::Growl, 0.7f, M::Double, 0.5f, 0.4f, 0.2f, S::Verb, 0.8f, 0.4f, 0.3f, kOff, 0.f, 0.2f );
            add( "Old Radio", T::Drive, 0.3f, kOff, 0.5f, 0.f, 0.f, S::Verb, 0.2f, 0.15f, 0.f, X::Static, 0.5f, 0.5f );
            add( "Warped Record", T::Polish, 0.2f, kOff, 0.5f, 0.f, 0.f, S::Verb, 0.3f, 0.2f, 0.f, X::Warp, 0.45f, 0.45f );
            add( "Glitch Splice", kOff, 0.f, kOff, 0.5f, 0.f, 0.f, S::Splice, 0.4f, 0.5f, 0.4f, X::Squash, 0.35f, 0.5f );
            add( "Analog Slap", T::Drive, 0.3f, kOff, 0.5f, 0.f, 0.f, S::Bucket, 0.08f, 0.15f, 0.05f, kOff, 0.f, 0.52f );
            add( "Smashed Drums", T::Polish, 0.35f, kOff, 0.5f, 0.f, 0.f, kOff, 0.5f, 0.f, 0.f, X::Squash, 0.65f, 0.55f );
            add( "Vibe Machine", kOff, 0.f, M::Vibrato, 0.52f, 0.6f, 0.15f, S::Bucket, 0.35f, 0.3f, 0.2f, X::Cassette, 0.2f, 0.45f );
            add( "Ambient Swell", T::Swell, 0.7f, M::Vibrato, 0.2f, 0.15f, 0.3f, S::Verb, 0.88f, 0.55f, 0.3f, X::Filter, 0.75f, 0.45f );
            add( "Broken Tape", T::Polish, 0.25f, kOff, 0.5f, 0.f, 0.f, S::Tape, 0.4f, 0.45f, 0.75f, X::Warp, 0.35f, 0.45f, 0.8f );
            add( "Phone Line", kOff, 0.f, kOff, 0.5f, 0.f, 0.f, S::Bucket, 0.15f, 0.12f, 0.f, X::Static, 0.38f, 0.6f );
            add( "Space Chorus", T::Polish, 0.2f, M::Double, 0.3f, 0.5f, 0.1f, S::Tape, 0.5f, 0.35f, 0.25f, kOff, 0.f, 0.5f, 0.7f );
            add( "Backwards Haze", kOff, 0.f, M::Double, 0.5f, 0.4f, 0.2f, S::Reverse, 0.3f, 0.6f, 0.35f, X::Cassette, 0.4f, 0.42f );
            add( "Lofi Filter", T::Polish, 0.3f, kOff, 0.5f, 0.f, 0.f, S::Verb, 0.3f, 0.2f, 0.f, X::Filter, 0.42f, 0.5f );
            return v;
        }();
        return list;
    }

    struct Macros
    {
        int   scene{ 0 };
        float amount{ 0.5f }, tone{ 0.5f }, speed{ 0.5f }, drift{ 0.5f };
        float space{ -1.f };   // echo/reverb amount macro; below 0 = follow Amount
        float mix{ 1.f };      // 0 = dry, 1 = all through the console
        float output{ 1.f };   // linear gain
    };

    // 0.5 = as set; below scales toward 0, above toward 1
    inline float leanOn( float base, float macro )
    {
        macro = clamp01( macro );
        return macro < 0.5f ? base * macro * 2.f : base + ( 1.f - base ) * ( macro - 0.5f ) * 2.f;
    }

    class PaletteEngine
    {
    public:
        void prepare( float sampleRate, int maxBlock )
        {
            fs = sampleRate;
            maxN = std::max( 16, maxBlock );
            tone.prepare( fs, maxN ), motion.prepare( fs, maxN ), space.prepare( fs, maxN ), texture.prepare( fs, maxN );
            dry[0].prepare( 64 ), dry[1].prepare( 64 );
            texTilt[0].prepare( fs ), texTilt[1].prepare( fs );
            tmpL.assign( (size_t)maxN, 0.f ), tmpR.assign( (size_t)maxN, 0.f );
            reset();
        }
        void reset()
        {
            tone.reset(), motion.reset(), space.reset(), texture.reset();
            dry[0].reset(), dry[1].reset();
            texTilt[0].reset(), texTilt[1].reset();
            mixR.snap( 1.f ), outR.snap( 1.f );
            for( auto& l : lvl ) l.snap( 1.f );
            first = true;
        }

        // Effective settings after scene + macros (what the knobs mean right now).
        ModuleSettings resolve( const ModuleSettings& manual, const Macros& m ) const
        {
            const auto& sc = scenes();
            ModuleSettings s = ( m.scene > 0 && m.scene < (int)sc.size() ) ? sc[(size_t)m.scene].s : manual;
            if( m.scene > 0 ) s.filterStyle = sc[(size_t)m.scene].s.filterStyle;
            s.toneAmt     = leanOn( s.toneAmt, m.amount );
            s.motionAmt   = leanOn( s.motionAmt, m.amount );
            s.spaceAmt    = leanOn( s.spaceAmt, m.space < 0.f ? m.amount : m.space );
            s.textureAmt  = leanOn( s.textureAmt, m.amount );
            s.tilt        = clamp01( s.tilt + ( m.tone - 0.5f ) );
            // Pitch's Rate is an interval: leave it alone so Speed never retunes it
            if( s.motionType != MotionModule::Pitch ) s.rate = leanOn( s.rate, m.speed );
            s.time        = leanOn( s.time, m.speed );
            s.motionDrift = leanOn( s.motionDrift, m.drift );
            s.spaceDrift  = leanOn( s.spaceDrift, m.drift );
            return s;
        }

        // Latency (host samples) of the oversampled effects in the current setting; the dry path is
        // delayed by the same amount so Mix never comb-filters.
        static int latencyFor( const ModuleSettings& s )
        {
            int l = 0;
            if( s.toneType == ToneModule::Drive || s.toneType == ToneModule::Fuzz || s.toneType == ToneModule::Growl ) l += obz::tube::Oversampler4x::latency();
            if( s.textureType == TextureModule::Squash ) l += obz::tube::Oversampler4x::latency();
            return l;
        }

        // In place, stereo. bpm = host tempo (0 if unknown). sync = lock LFOs / delays to it.
        void process( float* L, float* R, int n, const ModuleSettings& manual, const Macros& m, double bpm = 0, bool sync = false )
        {
            const ModuleSettings s = resolve( manual, m );
            processResolved( L, R, n, s, m.mix, m.output, bpm, sync );
        }

        void processResolved( float* L, float* R, int n, const ModuleSettings& s, float mix, float output, double bpm = 0, bool sync = false )
        {
            int done = 0;
            while( done < n )
            {
                const int k = std::min( maxN, n - done );
                block( L + done, R + done, k, s, mix, output, bpm, sync );
                done += k;
            }
        }

        static float tailSeconds() { return SpaceModule::tailSeconds(); }

        ToneModule    tone;
        MotionModule  motion;
        SpaceModule   space;
        TextureModule texture;

        // soft-clip only near full scale (clean below about -3 dBFS)
        static float limit( float x )
        {
            const float ax = std::fabs( x );
            if( ax < 0.7f ) return x;
            const float over = ax - 0.7f;
            const float y    = 0.7f + 0.3f * std::tanh( over / 0.3f );
            return x < 0 ? -y : y;
        }

    private:
        void block( float* L, float* R, int n, const ModuleSettings& s, float mix, float output, double bpm, bool sync )
        {
            const int nn = first ? 0 : n;
            first        = false;
            // keep the dry copy (latency matched)
            const int lat = latencyFor( s );
            for( int i = 0; i < n; ++i )
            {
                dry[0].push( L[i] ), dry[1].push( R[i] );
                tmpL[(size_t)i] = dry[0].tap( lat ), tmpR[(size_t)i] = dry[1].tap( lat );
            }
            lvl[0].set( s.toneLevel, nn ), lvl[1].set( s.motionLevel, nn ), lvl[2].set( s.textureLevel, nn );

            auto runTone = [&]
            {
                if( s.toneType < 0 ) return;
                tone.process( L, R, n, s.toneType, s.toneAmt, s.tilt, s.sense );
                applyLevel( L, R, n, lvl[0] );
            };
            auto runMotion = [&]
            {
                if( s.motionType < 0 ) return;
                motion.process( L, R, n, s.motionType, s.rate, s.motionAmt, s.motionDrift, bpm, sync );
                applyLevel( L, R, n, lvl[1] );
            };
            auto runSpace = [&]
            {
                if( s.spaceType < 0 ) return;
                space.process( L, R, n, s.spaceType, s.time, s.spaceAmt, s.spaceDrift, s.spaceLevel, bpm, sync );
            };
            auto runTexture = [&]
            {
                if( s.textureType < 0 ) return;
                texture.process( L, R, n, s.textureType, s.textureAmt, s.filterStyle );
                const float tt = s.textureTone * 2.f - 1.f;
                if( std::fabs( tt ) > 0.005f )
                {
                    texTilt[0].setTilt( tt, 8.f ), texTilt[1].setTilt( tt, 8.f );
                    for( int i = 0; i < n; ++i ) L[i] = texTilt[0].process( L[i] ), R[i] = texTilt[1].process( R[i] );
                }
                applyLevel( L, R, n, lvl[2] );
            };
            switch( s.order )
            {
                case OrderToneMotionTextureSpace: runTone(), runMotion(), runTexture(), runSpace(); break;
                case OrderToneTextureMotionSpace: runTone(), runTexture(), runMotion(), runSpace(); break;
                case OrderTextureToneMotionSpace: runTexture(), runTone(), runMotion(), runSpace(); break;
                default: runTone(), runMotion(), runSpace(), runTexture(); break;
            }

            mixR.set( clamp01( mix ), nn ), outR.set( output, nn );
            for( int i = 0; i < n; ++i )
            {
                const float mx = mixR.next(), o = outR.next();
                float l = tmpL[(size_t)i] + ( L[i] - tmpL[(size_t)i] ) * mx;
                float r = tmpR[(size_t)i] + ( R[i] - tmpR[(size_t)i] ) * mx;
                // soft-clip only near full scale (clean below about -3 dBFS)
                L[i] = limit( l * o ), R[i] = limit( r * o );
            }
        }

        static void applyLevel( float* L, float* R, int n, Ramp& r )
        {
            for( int i = 0; i < n; ++i )
            {
                const float g = r.next();
                L[i] *= g, R[i] *= g;
            }
        }

        DelayLine          dry[2];
        Tilt               texTilt[2];
        std::vector<float> tmpL, tmpR;
        Ramp               mixR, outR, lvl[3];
        float              fs{ 48000 };
        int                maxN{ 512 };
        bool               first{ true };
    };
} // namespace obp
