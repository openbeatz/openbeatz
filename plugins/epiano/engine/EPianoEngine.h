/*
 * Copyright (c) 2026 OpenBeatz contributors
 *
 * This file is part of Kick.
 *
 * Kick is free software: you can redistribute it and/or modify it under the
 * terms of the GNU Affero General Public License as published by the Free
 * Software Foundation, either version 3 of the License, or (at your option)
 * any later version.
 *
 * Kick is distributed in the hope that it will be useful, but WITHOUT ANY
 * WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
 * FOR A PARTICULAR PURPOSE. See the GNU Affero General Public License for
 * more details.
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

// Synthesized electric piano. No samples: every note is computed.
//
// Signal path per voice:
//   hammer strike -> vibrating tine or reed (decaying sine + "bell" overtone)
//   -> pickup (nonlinear: harder hits give more "bark")
//   -> tone filter -> hammer noise added -> pan
// Then for the whole instrument: tremolo (stereo pan for Tine, volume for Reed) and a soft limiter.
//
// Plain C++17 with no JUCE, so it can be tested and rendered on its own
// (see tools/epiano_render.cpp). The KICK side is EPianoProgram.

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace openbeat::epiano
{
    enum ParamId : int
    {
        Model = 0, // 0 = Tine, 1 = Reed
        Tone,      // dark .. bright
        Bark,      // pickup drive: growl on hard hits
        Decay,     // how long notes ring
        Bell,      // metallic attack overtone
        TremDepth,
        TremRate,
        VelSens, // how much velocity changes volume and bark
        Release, // how quickly dampers stop a released note
        Spread,  // stereo spread of low vs high notes
        Level,
        Drive,   // amp overdrive: warm crunch on the whole instrument
        NumParams
    };

    // Names used as property keys in the KICK project file and on screen.
    inline const char* paramKey( int Id )
    {
        static const char* keys[NumParams] = { "model", "tone", "bark", "decay", "bell", "tremDepth", "tremRate", "velSens", "release", "spread", "level", "drive" };
        return ( Id >= 0 && Id < NumParams ) ? keys[Id] : "";
    }

    inline const char* paramLabel( int Id )
    {
        static const char* labels[NumParams] = { "Model", "Filter", "Bark", "Decay", "Bell", "Trem Depth", "Trem Rate", "Vel Sens", "Release", "Spread", "Level", "Drive" };
        return ( Id >= 0 && Id < NumParams ) ? labels[Id] : "";
    }

    using ParamSet = std::array<float, NumParams>; // every value 0..1

    struct Preset
    {
        const char* name;
        ParamSet    values;
    };

    // Factory presets. Names avoid other companies' trademarks on purpose.
    // The first three are the modern neo-soul / R&B set; the first one is the default.
    //                                             model filt  bark  decay bell  trDep trRat vel   rel   sprd  level drive
    inline const std::array<Preset, 11>& factoryPresets()
    {
        static const std::array<Preset, 11> p = { {
            { "Neo Soul", { 0.f, 0.40f, 0.30f, 0.60f, 0.30f, 0.25f, 0.30f, 0.75f, 0.35f, 0.55f, 0.78f, 0.20f } },
            { "Velvet R&B", { 0.f, 0.30f, 0.15f, 0.70f, 0.25f, 0.40f, 0.25f, 0.60f, 0.45f, 0.65f, 0.80f, 0.10f } },
            { "Dirty Neo", { 0.f, 0.55f, 0.60f, 0.50f, 0.35f, 0.15f, 0.40f, 0.85f, 0.25f, 0.40f, 0.65f, 0.60f } },
            { "Classic Tines", { 0.f, 0.50f, 0.35f, 0.55f, 0.40f, 0.00f, 0.35f, 0.70f, 0.30f, 0.40f, 0.75f, 0.00f } },
            { "Suitcase Trem", { 0.f, 0.55f, 0.40f, 0.60f, 0.45f, 0.55f, 0.40f, 0.70f, 0.30f, 0.50f, 0.75f, 0.00f } },
            { "Lofi Dusty", { 0.f, 0.22f, 0.20f, 0.45f, 0.20f, 0.30f, 0.22f, 0.50f, 0.45f, 0.30f, 0.80f, 0.15f } },
            { "Bell Ballad", { 0.f, 0.70f, 0.15f, 0.75f, 0.85f, 0.15f, 0.30f, 0.60f, 0.25f, 0.55f, 0.78f, 0.00f } },
            { "Funky Bark", { 0.f, 0.65f, 0.90f, 0.40f, 0.35f, 0.00f, 0.35f, 0.90f, 0.20f, 0.30f, 0.60f, 0.10f } },
            { "Reed Classic", { 1.f, 0.50f, 0.45f, 0.45f, 0.25f, 0.00f, 0.45f, 0.70f, 0.25f, 0.30f, 0.75f, 0.00f } },
            { "Reed Vibrato", { 1.f, 0.45f, 0.40f, 0.45f, 0.25f, 0.50f, 0.50f, 0.70f, 0.25f, 0.30f, 0.75f, 0.00f } },
            { "Reed Grit", { 1.f, 0.70f, 0.95f, 0.35f, 0.30f, 0.00f, 0.45f, 0.90f, 0.20f, 0.25f, 0.75f, 0.30f } },
        } };
        return p;
    }

    class Engine
    {
    public:
        static constexpr int kMaxVoices = 16;

        Engine() { loadPreset( 0 ); }

        // ---- Thread-safe control (call from any thread) ----

        void setParam( int Id, float Value )
        {
            if( Id >= 0 && Id < NumParams )
                params[Id].store( std::clamp( Value, 0.f, 1.f ), std::memory_order_relaxed );
        }
        float getParam( int Id ) const { return ( Id >= 0 && Id < NumParams ) ? params[Id].load( std::memory_order_relaxed ) : 0.f; }

        void loadPreset( int Index )
        {
            const auto& list = factoryPresets();
            if( Index < 0 || Index >= (int)list.size() ) return;
            for( int i = 0; i < NumParams; ++i )
                setParam( i, list[Index].values[i] );
        }

        void noteOn( int Note, int Velocity ) { push( { Event::On, Note, Velocity } ); }
        void noteOff( int Note ) { push( { Event::Off, Note, 0 } ); }
        void allNotesOff() { push( { Event::AllOff, 0, 0 } ); }
        void setSustain( bool Down ) { push( { Event::Sustain, Down ? 1 : 0, 0 } ); }
        void setModWheel( int Value ) { modWheel.store( std::clamp( Value, 0, 127 ) / 127.f, std::memory_order_relaxed ); }

        // ---- Audio thread ----

        void prepare( double SampleRate )
        {
            fs = SampleRate > 0 ? (float)SampleRate : 48000.f;
            for( auto& v : voices ) v = Voice{};
            tremPhase = 0;
            drvL = drvR = 0;
        }

        // Adds the instrument's output into L and R.
        void render( float* L, float* R, int NumSamples )
        {
            handleEvents();

            ParamSet p;
            for( int i = 0; i < NumParams; ++i ) p[i] = params[i].load( std::memory_order_relaxed );
            const bool reed = p[Model] >= 0.5f;

            // Tremolo depth: knob plus mod wheel. Smoothed per block.
            const float trDepthTarget = std::min( 1.f, p[TremDepth] + modWheel.load( std::memory_order_relaxed ) );
            const float trRate        = 0.6f + p[TremRate] * p[TremRate] * 9.f; // 0.6 .. 9.6 Hz
            const float levelTarget   = p[Level] * p[Level] * 0.45f;

            // Amp drive: gain into an uneven soft clipper (2nd + 3rd harmonics, like a tube amp),
            // with the output level kept about the same. A gentle low-pass after it removes fizz.
            const float drv      = p[Drive];
            const float drvGain  = 1.f + drv * drv * 14.f;
            const float drvBias  = 0.15f * drv;
            const float drvTb    = fastTanh( drvBias );
            const float drvComp  = 0.3f / ( fastTanh( 0.3f * drvGain + drvBias ) - drvTb );
            const float drvLp    = 1.f - std::exp( -6.2831853f * ( 9000.f - 4000.f * drv ) / fs );
            const bool  driveOn  = drv > 0.002f;

            const float trStart = trDepthSmoothed, trStep = ( trDepthTarget - trStart ) / (float)std::max( 1, NumSamples );
            const float lvStart = levelSmoothed, lvStep = ( levelTarget - lvStart ) / (float)std::max( 1, NumSamples );

            // Voices into a scratch mix, chunked so any block size works.
            int done = 0;
            while( done < NumSamples )
            {
                const int n = std::min( kChunk, NumSamples - done );
                std::memset( mixL, 0, sizeof( float ) * n );
                std::memset( mixR, 0, sizeof( float ) * n );
                for( auto& v : voices )
                    if( v.active ) renderVoice( v, p, reed, mixL, mixR, n );

                for( int i = 0; i < n; ++i )
                {
                    const int   k     = done + i;
                    const float depth = trStart + trStep * (float)k;
                    const float lfo   = fastSin( tremPhase );
                    tremPhase += 6.2831853f * trRate / fs;
                    if( tremPhase >= 6.2831853f ) tremPhase -= 6.2831853f;

                    float gl, gr;
                    if( reed )
                    { // Reed pianos: volume tremolo.
                        gl = gr = 1.f - depth * 0.5f * ( 1.f + lfo );
                    }
                    else
                    { // Tine "suitcase": stereo pan tremolo.
                        gl = 1.f - depth * 0.5f * ( 1.f + lfo );
                        gr = 1.f - depth * 0.5f * ( 1.f - lfo );
                    }
                    const float lv = lvStart + lvStep * (float)k;
                    float       l  = mixL[i] * lv, r = mixR[i] * lv;
                    if( driveOn )
                    {
                        l = ( fastTanh( l * drvGain + drvBias ) - drvTb ) * drvComp;
                        r = ( fastTanh( r * drvGain + drvBias ) - drvTb ) * drvComp;
                        drvL += drvLp * ( l - drvL );
                        drvR += drvLp * ( r - drvR );
                        l = drvL, r = drvR;
                    }
                    else
                        drvL = l, drvR = r; // so turning drive on does not click
                    L[k] += softLimit( l * gl );
                    R[k] += softLimit( r * gr );
                }
                done += n;
            }
            trDepthSmoothed = trDepthTarget;
            levelSmoothed   = levelTarget;
        }

        int numActiveVoices() const
        {
            int n = 0;
            for( auto& v : voices ) n += v.active ? 1 : 0;
            return n;
        }

    private:
        struct Event
        {
            enum Type
            {
                On,
                Off,
                AllOff,
                Sustain
            } type;
            int a, b;
        };

        struct Voice
        {
            bool     active{ false }, held{ false }, sustained{ false }, releasing{ false };
            int      note{ -1 };
            uint64_t age{ 0 };

            float  phase{ 0 }, bellPhase{ 0 };
            float  inc{ 0 }, bellInc{ 0 }, bellAmp{ 0 };
            float  pitchBend{ 0 }, pitchBendK{ 0 }; // small sharp start on hard hits
            float  amp{ 0 }, vel{ 0 };
            float  envFast{ 0 }, envSlow{ 0 }, envBell{ 0 }, kFast{ 1 }, kSlow{ 1 }, kBell{ 1 };
            float  rel{ 1 }, kRel{ 1 };
            float  noise{ 0 }, kNoise{ 1 };
            uint32_t rng{ 22222 };
            float  bpLow{ 0 }, bpBand{ 0 }, bpF{ 0 }, bpQ{ 0 }; // hammer noise band-pass
            float  lp{ 0 }, lpCoef{ 0 };                        // tone
            float  hpX{ 0 }, hpY{ 0 }, hpCoef{ 0 };             // pickup DC block
            float  panL{ 1 }, panR{ 1 };

            // Stealing: fade out quickly, then start the pending note.
            bool  stealing{ false };
            float stealGain{ 1 }, kSteal{ 1 };
            int   pendingNote{ -1 }, pendingVel{ 0 };
        };

        // Sine for a phase in [0, 2pi): fold to [-pi/2, pi/2], then a 7th-order polynomial (error ~1e-6).
        static float fastSin( float x )
        {
            x -= 3.14159265f; // [-pi, pi), sign flipped
            if( x > 1.57079633f ) x = 3.14159265f - x;
            else if( x < -1.57079633f ) x = -3.14159265f - x;
            const float x2 = x * x;
            return -x * ( 1.f + x2 * ( -0.16666587f + x2 * ( 0.00833216f + x2 * -0.00019502f ) ) );
        }

        // tanh, rational approximation, exact enough for a pickup curve and much cheaper.
        static float fastTanh( float x )
        {
            if( x > 3.f ) return 1.f;
            if( x < -3.f ) return -1.f;
            const float x2 = x * x;
            return x * ( 27.f + x2 ) / ( 27.f + 9.f * x2 );
        }

        static float softLimit( float x )
        {
            const float a = std::fabs( x );
            if( a < 0.9f ) return x;
            const float y = 0.9f + 0.1f * std::tanh( ( a - 0.9f ) * 10.f );
            return x < 0 ? -y : y;
        }

        float mtof( float Note ) const { return 440.f * std::pow( 2.f, ( Note - 69.f ) / 12.f ); }
        float perSample( float Seconds ) const { return std::exp( -1.f / ( std::max( Seconds, 0.0005f ) * fs ) ); }

        void push( const Event& E )
        {
            while( queueLock.test_and_set( std::memory_order_acquire ) ) {}
            if( queueCount < (int)queue.size() ) queue[( queueStart + queueCount++ ) % queue.size()] = E;
            queueLock.clear( std::memory_order_release );
        }

        void handleEvents()
        {
            std::array<Event, 128> local;
            int                    n = 0;
            while( queueLock.test_and_set( std::memory_order_acquire ) ) {}
            n = std::min( queueCount, (int)local.size() );
            for( int i = 0; i < n; ++i ) local[i] = queue[( queueStart + i ) % queue.size()];
            queueStart = ( queueStart + n ) % (int)queue.size();
            queueCount -= n;
            queueLock.clear( std::memory_order_release );

            for( int i = 0; i < n; ++i )
            {
                const auto& e = local[i];
                switch( e.type )
                {
                    case Event::On: startNote( e.a, e.b ); break;
                    case Event::Off: stopNote( e.a ); break;
                    case Event::AllOff:
                        for( auto& v : voices ) releaseVoice( v );
                        sustainDown = false;
                        break;
                    case Event::Sustain:
                        sustainDown = e.a != 0;
                        if( !sustainDown )
                            for( auto& v : voices )
                                if( v.active && v.sustained ) releaseVoice( v );
                        break;
                }
            }
        }

        void startNote( int Note, int Velocity )
        {
            if( Note < 0 || Note > 127 ) return;
            if( Velocity <= 0 ) return stopNote( Note );

            // Same note again: re-strike the same tine, keeping its phase (no click).
            for( auto& v : voices )
                if( v.active && !v.stealing && v.note == Note )
                {
                    strike( v, Note, Velocity, true );
                    return;
                }

            for( auto& v : voices )
                if( !v.active )
                {
                    strike( v, Note, Velocity, false );
                    return;
                }

            // No free voice: steal the quietest released voice, otherwise the oldest.
            Voice* victim = nullptr;
            float  best   = 1e9f;
            for( auto& v : voices )
            {
                const float loud = v.amp * ( v.envFast + v.envSlow ) * v.rel;
                if( v.releasing && loud < best ) best = loud, victim = &v;
            }
            if( !victim )
            {
                victim = &voices[0];
                for( auto& v : voices )
                    if( v.age < victim->age ) victim = &v;
            }
            victim->stealing    = true;
            victim->kSteal      = perSample( 0.004f );
            victim->pendingNote = Note;
            victim->pendingVel  = Velocity;
        }

        void stopNote( int Note )
        {
            for( auto& v : voices )
                if( v.active && v.note == Note && v.held )
                {
                    v.held = false;
                    if( sustainDown ) v.sustained = true;
                    else releaseVoice( v );
                }
            for( auto& v : voices ) // A stolen voice waiting to play this note.
                if( v.stealing && v.pendingNote == Note ) v.pendingVel = -v.pendingVel;
        }

        void releaseVoice( Voice& v )
        {
            if( !v.active || v.releasing ) return;
            v.releasing = true;
            v.sustained = false;
            v.held      = false;
            const float r = getParam( Release );
            // Higher notes are damped a bit faster, like real dampers.
            const float hi = std::clamp( ( (float)v.note - 60.f ) / 48.f, -1.f, 1.f );
            v.kRel = perSample( ( 0.03f + r * r * 0.9f ) * ( 1.f - 0.4f * hi ) );
        }

        void strike( Voice& v, int Note, int Velocity, bool Restrike )
        {
            ParamSet p;
            for( int i = 0; i < NumParams; ++i ) p[i] = getParam( i );
            const bool  reed = p[Model] >= 0.5f;
            const float vel  = std::clamp( Velocity / 127.f, 0.f, 1.f );
            const float f0   = mtof( (float)Note );

            if( !Restrike )
            {
                v           = Voice{};
                v.phase     = 0;
                v.bellPhase = 0;
                v.rng       = 0x9E3779B9u ^ (uint32_t)( Note * 7919 + (int)ageCounter );
            }
            v.active    = true;
            v.held      = true;
            v.releasing = false;
            v.sustained = false;
            v.stealing  = false;
            v.rel       = 1.f;
            v.note      = Note;
            v.age       = ++ageCounter;
            v.vel       = vel;

            // Loudness: velocity curve, and low notes are bigger than high ones.
            const float curve = std::pow( vel, 1.4f );
            const float keyScale = 1.f - 0.3f * std::clamp( ( (float)Note - 60.f ) / 48.f, -0.5f, 1.f );
            v.amp = ( ( 1.f - p[VelSens] ) * 0.6f + p[VelSens] * curve ) * keyScale;

            v.inc = 6.2831853f * f0 / fs;

            // Bell overtone: a tine or reed's second bending mode sits near 6.27x the pitch.
            // It is not a whole-number harmonic, which is what makes it sound metallic.
            const float bellRatio = reed ? 5.4f : 6.27f;
            v.bellInc             = 6.2831853f * f0 * bellRatio / fs;
            const float bellFade  = std::clamp( ( 0.45f * fs - f0 * bellRatio ) / ( 0.1f * fs ), 0.f, 1.f ); // keep below Nyquist
            v.bellAmp             = p[Bell] * ( reed ? 0.35f : 0.6f ) * ( 0.4f + 0.6f * vel ) * bellFade;

            // Hard hits start a few cents sharp and settle (tines do this).
            v.pitchBend  = reed ? 0.f : vel * vel * 0.004f; // fraction of pitch, ~7 cents max
            v.pitchBendK = perSample( 0.06f );

            // Decay: two stages (quick drop, then a long ring). Low notes ring longer.
            const float keyDecay = std::pow( 2.f, -( (float)Note - 40.f ) / 20.f );
            float       slow     = ( 0.8f + p[Decay] * p[Decay] * 10.f ) * keyDecay;
            if( reed ) slow *= 0.55f;
            slow      = std::clamp( slow, 0.25f, 16.f );
            v.kSlow   = perSample( slow );
            v.kFast   = perSample( slow * 0.12f );
            v.envSlow = 0.45f;
            v.envFast = 0.55f;

            v.envBell = 1.f;
            v.kBell   = perSample( ( 0.03f + 0.35f * p[Bell] ) * std::pow( 2.f, -( (float)Note - 60.f ) / 30.f ) );

            // Hammer noise: a short thump/click band-passed above the note.
            v.noise  = ( reed ? 0.10f : 0.07f ) * ( 0.2f + vel ) * ( 0.4f + 0.6f * p[Bell] );
            v.kNoise = perSample( reed ? 0.006f : 0.003f );
            const float bpHz = std::clamp( f0 * 8.f, 1200.f, 6000.f );
            v.bpF   = 2.f * std::sin( 3.14159265f * std::min( bpHz, 0.2f * fs ) / fs );
            v.bpQ   = 1.2f;

            // Tone: one-pole low-pass. Harder hits are brighter.
            const float cutoff = std::min( 0.45f * fs, 700.f * std::pow( 2.f, p[Tone] * 4.8f ) * ( 0.55f + 0.45f * vel ) + f0 * 2.f );
            v.lpCoef = 1.f - std::exp( -6.2831853f * cutoff / fs );

            // Pickup DC block (~30 Hz).
            v.hpCoef = std::exp( -6.2831853f * 30.f / fs );

            // Stereo position by key.
            const float pan = std::clamp( p[Spread] * 0.7f * ( (float)Note - 60.f ) / 36.f, -1.f, 1.f );
            v.panL = std::cos( ( pan + 1.f ) * 0.78539816f );
            v.panR = std::sin( ( pan + 1.f ) * 0.78539816f );
        }

        void renderVoice( Voice& v, const ParamSet& p, bool reed, float* outL, float* outR, int n )
        {
            // Pickup drive. Tine pickups add mostly 2nd harmonic (asymmetry, "bark");
            // reed pickups add odd harmonics and a buzzier edge.
            const float drive = 0.6f + p[Bark] * ( reed ? 5.f : 4.f ) * ( 0.5f + 0.5f * p[VelSens] );
            const float bias  = reed ? 0.12f + 0.1f * p[Bark] : 0.25f + 0.35f * p[Bark];
            // Output gain so a strong hit (amplitude 0.8) comes out at about the same level whatever
            // the drive: more bark adds growl and squash, not volume.
            const float tb    = fastTanh( bias );
            const float ref   = 0.8f;
            const float norm  = reed ? 1.f : ref / ( fastTanh( ref * drive + bias ) - tb );
            const float rnorm = ref / ( ( ref * drive + bias ) / ( 1.f + ref * drive + bias ) - bias / ( 1.f + bias ) );

            for( int i = 0; i < n; ++i )
            {
                const float bend = 1.f + v.pitchBend;
                v.pitchBend *= v.pitchBendK;

                const float fund = ( v.envFast + v.envSlow ) * fastSin( v.phase );
                const float bell = v.bellAmp * v.envBell * fastSin( v.bellPhase );
                v.phase += v.inc * bend;
                v.bellPhase += v.bellInc * bend;
                if( v.phase >= 6.2831853f ) v.phase -= 6.2831853f;
                if( v.bellPhase >= 6.2831853f ) v.bellPhase -= 6.2831853f;

                v.envFast *= v.kFast;
                v.envSlow *= v.kSlow;
                v.envBell *= v.kBell;

                const float x = v.amp * ( fund + bell );

                float y;
                if( reed )
                {
                    const float q = x * drive + bias;
                    y             = ( q / ( 1.f + std::fabs( q ) ) - bias / ( 1.f + bias ) ) * rnorm;
                }
                else
                    y = ( fastTanh( x * drive + bias ) - tb ) * norm;

                // DC block, then tone.
                const float hp = y - v.hpX + v.hpCoef * v.hpY;
                v.hpX          = y;
                v.hpY          = hp;
                v.lp += v.lpCoef * ( hp - v.lp );

                // Hammer noise.
                v.rng          = v.rng * 1664525u + 1013904223u;
                const float wn = ( (float)( v.rng >> 9 ) * ( 1.f / 4194304.f ) - 1.f ) * v.noise;
                v.noise *= v.kNoise;
                v.bpLow += v.bpF * v.bpBand;
                const float high = wn - v.bpLow - v.bpQ * v.bpBand;
                v.bpBand += v.bpF * high;

                float s = ( v.lp + v.bpBand ) * v.rel;
                if( v.releasing ) v.rel *= v.kRel;
                if( v.stealing )
                {
                    s *= v.stealGain;
                    v.stealGain *= v.kSteal;
                }

                outL[i] += s * v.panL;
                outR[i] += s * v.panR;
            }

            // Finished?
            const float level = v.amp * ( v.envFast + v.envSlow + v.bellAmp * v.envBell ) * v.rel;
            if( v.stealing && v.stealGain < 0.001f )
            {
                const int note = v.pendingNote, vel = v.pendingVel;
                v.active       = false;
                if( vel > 0 ) strike( v, note, vel, false );
                else if( vel < 0 )
                { // Released while waiting: play it and release at once.
                    strike( v, note, -vel, false );
                    releaseVoice( v );
                }
            }
            else if( level < 0.00003f && v.noise < 0.00001f )
                v.active = false;
        }

        static constexpr int kChunk = 256;

        std::array<std::atomic<float>, NumParams> params{};
        std::atomic<float>                        modWheel{ 0.f };

        std::array<Voice, kMaxVoices> voices{};
        uint64_t                      ageCounter{ 0 };
        bool                          sustainDown{ false };

        float fs{ 48000.f };
        float tremPhase{ 0 };
        float trDepthSmoothed{ 0 }, levelSmoothed{ 0 };
        float drvL{ 0 }, drvR{ 0 }; // drive low-pass state
        float mixL[kChunk]{}, mixR[kChunk]{};

        std::atomic_flag        queueLock = ATOMIC_FLAG_INIT;
        std::array<Event, 256> queue{};
        int                     queueStart{ 0 }, queueCount{ 0 };
    };

} // namespace openbeat::epiano
