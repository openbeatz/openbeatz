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

// Electric piano. The Tine, Reed and Grand models are fully synthesized: every note is computed.
// The Studio model plays recordings of a real instrument (a sample bank the host loads with
// loadBank) through the same touch, tone, tremolo, drive, chorus, cabinet and room as the others.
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
#include <memory>
#include <vector>

#include "obloops/instruments/epiano/TineModel.h"
#include "obloops/instruments/epiano/TineModel2.h"
#include "obloops/instruments/epiano/ClavModel.h"
#include "obloops/instruments/epiano/ReedModel.h"
#include "obloops/instruments/epiano/GrandModel.h"
#include "obloops/instruments/epiano/ModelFeel.h"
#include "obloops/instruments/common/OBZTube.h"

namespace openbeat::epiano
{
    enum ParamId : int
    {
        Model = 0, // 0 = Tine, 1 = Reed, 0.5 = Grand, 0.25 = Studio (see modelToParam)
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
        Chorus,  // stereo chorus, the classic neo-soul keys shimmer
        Bass,    // 3-band EQ, 0.5 = flat, 0 / 1 = -15 / +15 dB: low shelf at 150 Hz
        Mid,     //   peak at 800 Hz (+-12 dB)
        Treble,  //   high shelf at 2.5 kHz (+-15 dB)
        // The four below shape the Tine 2.0 and Reed 2.0 models only (the others ignore them):
        Voicing, // the tine/reed against its pickup: 0 sweet and round, 0.5 natural, 1 barky and edgy
        Ping,    // "Tine" (or "Reed") on screen: how loud the bright, metallic strike is, 0.5 = natural
        Damper,  // damper felt, key and pedal noises, 0 = silent, 0.5 = natural
        Warmth,  // how the amp overdrives: 0 bright and articulate, 1 warm and fuzzy
        Room,    // the room around the speaker: 0 = dry (straight from the amp), 0.5 = small room, 1 = bigger
        NumParams
    };

    // Names used as property keys in the KICK project file and on screen.
    inline const char* paramKey( int Id )
    {
        static const char* keys[NumParams] = { "model", "tone", "bark", "decay", "bell", "tremDepth", "tremRate", "velSens", "release", "spread", "level", "drive", "chorus", "eqBass", "eqMid", "eqTreble", "voicing", "ping", "damper", "warmth", "room" };
        return ( Id >= 0 && Id < NumParams ) ? keys[Id] : "";
    }

    inline const char* paramLabel( int Id )
    {
        static const char* labels[NumParams] = { "Model", "Filter", "Bark", "Decay", "Bell", "Trem Depth", "Trem Rate", "Vel Sens", "Release", "Spread", "Level", "Drive", "Chorus", "Bass", "Mid", "Treble", "Voicing", "Tine", "Damper", "Warmth", "Room" };
        return ( Id >= 0 && Id < NumParams ) ? labels[Id] : "";
    }

    // Instrument models. The Model setting stays one 0..1 value so older projects and presets
    // keep working: 0 = Tine and 1 = Reed as before, 0.5 = Grand (added later).
    enum ModelType : int
    {
        ModelTine = 0,
        ModelReed = 1,
        ModelGrand = 2,
        ModelStudio = 3,     // recorded tine piano (needs sample bank 0, else plays the Tine model)
        ModelStudioReed = 4, // recorded reed piano (needs sample bank 1, else plays the Reed model)
        // Hybrids: the recording (bank 0 / bank 1, else the modelled tine/reed) through modelled
        // pickup voicing, strike, dampers, keys and pedal, and a voiced tube amp (see Voicing..Warmth).
        ModelTine2 = 5,
        ModelReed2 = 6,
        // Fully modelled tine piano (no samples), fitted key by key and touch by touch to
        // measurements of a real Mark-style tine piano (see TineModel.h).
        ModelTineModel = 7,
        // Fully modelled reed piano (no samples), fitted the same way to measurements of a real
        // reed piano (see ReedModel.h).
        ModelReedModel = 8,
        // Fully modelled electric grand (strings and piezo pickups, no samples), fitted the same way
        // (see GrandModel.h).
        ModelGrandModel = 9,
        // Generation 3 hybrids: a full multi-touch recording of every key (bank 2 / bank 3) with
        // smooth tone between touches, the instrument's own release and key noises, the modelled
        // character controls, and the OpenBeatz tube amp (obz::TubeAmp) for Drive and Warmth.
        // Without their bank they play the Tine Model / Reed Model.
        ModelTine3 = 10,
        ModelReed3 = 11,
        // A physical tine piano simulated as it plays: felt hammer, tine and tone bar trading energy,
        // the magnet's field and the damper felt (see TineModel2.h). Next to Tine Model for A/B.
        ModelTineModel2 = 12,
        // Tine Model 2 voiced as a polished studio Mark I ("Tine MK1") and a bright, punchy Mark II
        // ("Tine MK2"): even touch, a rounder strike, a two-stage key-up with the felt's brush, a
        // softer top and a little stereo (TineModel2.h voicings 1 and 2).
        ModelTineMK1 = 13,
        // A modelled clavinet: string, rubber tip, yarn damper and the two pickups (see ClavModel.h).
        ModelClavModel = 14,
        ModelTineMK2 = 15,
        // Tine Model 2's physics as a reed piano: the reed and its electrostatic pickup, fitted to a
        // 200-series reed piano. Next to Reed Model for A/B.
        ModelReedModel2 = 16,
        // The recordings themselves, played as they are: the Tine 3.0 / Reed 3.0 banks (every key,
        // four touches, the instrument's own key-up), with no modelled pickup, compressor, amp or
        // speaker in the way. Drive switches the OpenBeatz tube amp in.
        ModelTinePure = 17,
        ModelReedPure = 18,
        NumModels = 19
    };

    // Models offered in the menus. The older ones that newer models replaced stay in the engine,
    // hidden, so songs and presets saved with them still load and sound the same.
    inline bool modelListed( int M )
    {
        switch( M )
        {
            case ModelTine: case ModelReed: case ModelGrand: case ModelTine2: case ModelReed2:
            case ModelTineModel: case ModelTineModel2: case ModelReedModel: case ModelTine3: case ModelReed3: return false;
            default: return M >= 0 && M < NumModels;
        }
    }

    inline const char* modelName( int M )
    {
        static const char* names[NumModels] = { "Tine", "Reed", "Grand", "Studio", "Studio Reed", "Tine 2.0", "Reed 2.0", "Tine Model", "Reed Model", "Grand Model", "Tine 3.0", "Reed 3.0", "Tine Model 2", "Tine MK1", "Clav Model", "Tine MK2", "Reed Model 2", "Tine Pure", "Reed Pure" };
        return ( M >= 0 && M < NumModels ) ? names[M] : "";
    }
    inline float modelToParam( int M )
    {
        return M == ModelReed ? 1.f : M == ModelGrand ? 0.5f : M == ModelStudio ? 0.25f : M == ModelStudioReed ? 0.75f
             : M == ModelTine2 ? 0.125f : M == ModelReed2 ? 0.875f : M == ModelTineModel ? 0.375f : M == ModelReedModel ? 0.625f : M == ModelGrandModel ? 0.5625f
             : M == ModelTine3 ? 0.46875f : M == ModelReed3 ? 0.6875f : M == ModelTineModel2 ? 0.40625f
             : M == ModelTineMK1 ? 0.4296875f : M == ModelTineMK2 ? 0.4453125f : M == ModelClavModel ? 0.515625f : M == ModelReedModel2 ? 0.640625f
             : M == ModelTinePure ? 0.28125f : M == ModelReedPure ? 0.78125f : 0.f;
    }
    inline int paramToModel( float V )
    {
        return V < 0.0625f ? ModelTine : V < 0.1875f ? ModelTine2 : V < 0.265625f ? ModelStudio : V < 0.3125f ? ModelTinePure : V < 0.390625f ? ModelTineModel : V < 0.421875f ? ModelTineModel2 : V < 0.4375f ? ModelTineMK1 : V < 0.453125f ? ModelTineMK2 : V < 0.484375f ? ModelTine3
             : V < 0.5078125f ? ModelGrand : V < 0.53125f ? ModelClavModel : V < 0.59375f ? ModelGrandModel : V < 0.6328125f ? ModelReedModel : V < 0.65625f ? ModelReedModel2 : V < 0.71875f ? ModelReed3 : V < 0.765625f ? ModelStudioReed : V < 0.8125f ? ModelReedPure
             : V < 0.9375f ? ModelReed2 : ModelReed;
    }
    // Reed-type models share the reed's amp, cabinet and volume tremolo.
    inline bool isReedModel( int M ) { return M == ModelReed || M == ModelStudioReed || M == ModelReed2 || M == ModelReedModel || M == ModelReed3 || M == ModelReedModel2 || M == ModelReedPure; }
    inline bool isGen3Model( int M ) { return M == ModelTine3 || M == ModelReed3; }
    inline bool isPureModel( int M ) { return M == ModelTinePure || M == ModelReedPure; }
    inline bool isHybridModel( int M ) { return M == ModelTine2 || M == ModelReed2 || isGen3Model( M ); }
    // The fully modelled pianos: Tine Model, Tine Model 2, Reed Model and Grand Model.
    inline bool isTineModel2( int M ) { return M == ModelTineModel2 || M == ModelTineMK1 || M == ModelTineMK2 || M == ModelReedModel2; }
    inline bool isFullModel( int M ) { return M == ModelTineModel || isTineModel2( M ) || M == ModelReedModel || M == ModelGrandModel || M == ModelClavModel; }
    // Models with the Character knobs (Voicing, Tine/Reed, Damper, Warmth): the hybrids and the full models.
    inline bool hasCharacter( int M ) { return isHybridModel( M ) || isFullModel( M ); }

    // A sample bank: recordings of one instrument, several touches per recorded key.
    // File format ("OBZB", little-endian), written by tools/make_bank.py (version 1) and
    // tools/make_bank3.py (version 2):
    //   char[4] "OBZB", u32 version (1 or 2), u32 sample rate, u32 zone count,
    //   per zone: i32 root key, f32 level in dB (version 1: 0 = that key's hardest hit; version 2:
    //             how many dB the take was raised when stored, so its true level is the stored audio
    //             lowered by that much), f32 tuning in cents, u32 length in samples,
    //             version 2 only: u32 kind (0 note, 1 key-release noise, 2 key-down noise),
    //                             f32 brightness in dB (energy above the 3rd harmonic, first 0.3 s),
    //                             f32 x3 how fast harmonics 1, 2 and 3 fade at the end of the take, in dB/s
    //                             (the engine carries the note on past the recording with them)
    //   then every zone's audio, in order, as 16-bit mono.
    // Release and key noises are stored at their true level next to the same key's notes.
    struct SampleBank
    {
        struct Zone
        {
            int             root{ 60 };
            float           db{ 0 }, cents{ 0 }, rel{ 0 };
            int             kind{ 0 };    // 0 note, 1 release noise, 2 key-down noise
            float           bright{ 0 };  // brightness in dB (version 2 banks)
            float           scale{ 1 };   // stored audio x scale = the take at its true level
            float           fade[3]{};    // dB/s of harmonics 1..3 at the end of the take (version 2)
            float           h2Sign{ 1 };  // which way this take's own pickup folds the swing (+1 / -1), measured on load
            const int16_t*  data{ nullptr };
            uint32_t        length{ 0 };
        };
        float                 sampleRate{ 48000 };
        std::vector<Zone>     zones;    // the notes, sorted by key, then soft to hard
        std::vector<Zone>     noises;   // release and key-down noises (version 2), sorted by key
        std::vector<int>      roots;    // recorded keys, low to high
        std::vector<int16_t>  audio;
        float                 typicalRange{ 20 }; // median soft-to-hard span of a key, in dB

        bool parse( const void* Data, size_t Bytes )
        {
            const auto* b = static_cast<const uint8_t*>( Data );
            auto rd32 = [&]( size_t at ) { uint32_t v; std::memcpy( &v, b + at, 4 ); return v; };
            if( !Data || Bytes < 16 || std::memcmp( b, "OBZB", 4 ) != 0 ) return false;
            const uint32_t version = rd32( 4 );
            if( version != 1 && version != 2 ) return false;
            const size_t rec = version == 2 ? 36 : 16;
            sampleRate     = (float)rd32( 8 );
            const uint32_t n = rd32( 12 );
            size_t at = 16, total = 0;
            if( n == 0 || n > 8192 || Bytes < at + (size_t)n * rec ) return false;
            zones.assign( n, Zone{} );
            std::vector<uint32_t> lens( n );
            for( uint32_t i = 0; i < n; ++i, at += rec )
            {
                int32_t root; float db, cents;
                std::memcpy( &root, b + at, 4 ), std::memcpy( &db, b + at + 4, 4 ), std::memcpy( &cents, b + at + 8, 4 );
                lens[i] = rd32( at + 12 );
                zones[i].root = root, zones[i].db = db, zones[i].cents = cents, zones[i].length = lens[i];
                if( version == 2 )
                {
                    zones[i].scale = std::pow( 10.f, -db / 20.f );
                    zones[i].kind  = (int)rd32( at + 16 );
                    std::memcpy( &zones[i].bright, b + at + 20, 4 );
                    std::memcpy( zones[i].fade, b + at + 24, 12 );
                }
                total += lens[i];
            }
            if( Bytes < at + total * 2 ) return false;
            audio.resize( total );
            std::memcpy( audio.data(), b + at, total * 2 );
            size_t off = 0;
            for( uint32_t i = 0; i < n; ++i ) zones[i].data = audio.data() + off, off += lens[i];
            noises.clear();
            for( const auto& z : zones )
                if( z.kind != 0 ) noises.push_back( z );
            zones.erase( std::remove_if( zones.begin(), zones.end(), []( const Zone& z ) { return z.kind != 0; } ), zones.end() );
            std::stable_sort( noises.begin(), noises.end(), []( const Zone& a, const Zone& c ) { return a.root < c.root; } );
            if( zones.empty() ) return false;
            // Each take's loudness, measured the way it is heard (RMS over its first 100 ms), relative
            // to the loudest take of the same key. This, not the peak, sets how loud each take plays,
            // so the same touch always comes out at the same level whichever take is used.
            const size_t win = (size_t)( 0.1f * sampleRate );
            for( auto& z : zones )
            {
                double ss = 0;
                const size_t m = std::min<size_t>( win, z.length );
                for( size_t i = 0; i < m; ++i ) ss += (double)z.data[i] * z.data[i];
                z.db = 10.f * (float)std::log10( ss / (double)std::max<size_t>( 1, m ) / ( 32768.0 * 32768.0 ) + 1e-12 ) + 20.f * std::log10( z.scale );
            }
            for( auto& z : zones )
            {
                float top = -1e9f;
                for( const auto& o : zones )
                    if( o.root == z.root ) top = std::max( top, o.db );
                z.rel = z.db - top;
            }
            for( auto& z : zones ) z.db = z.rel;
            // Which way each take's pickup folds the tine's swing: the 2nd harmonic it already has lines
            // up with the square of its fundamental (+1) or against it (-1). Voicing then adds to it
            // instead of cancelling it.
            if( version == 2 )
                for( auto& z : zones )
                {
                    const float  f0 = 440.f * std::exp2( ( (float)z.root - 69.f + z.cents * 0.01f ) / 12.f );
                    const float  a  = 1.f - std::exp( -6.2831853f * std::min( 1.5f * f0, 0.2f * sampleRate ) / sampleRate );
                    const size_t s0 = (size_t)( 0.01f * sampleRate ), s1 = std::min<size_t>( z.length, (size_t)( 0.16f * sampleRate ) );
                    double lp1 = 0, lp2 = 0, sq = 0, c = 0, sx = 0;
                    std::vector<float> q;
                    q.reserve( s1 );
                    for( size_t i = 0; i < s1; ++i )
                    {
                        const double x = z.data[i] * ( 1.0 / 32768.0 );
                        lp1 += a * ( x - lp1 ), lp2 += a * ( lp1 - lp2 );
                        if( i >= s0 ) q.push_back( (float)( lp2 * lp2 ) ), sq += lp2 * lp2, sx += x;
                    }
                    if( q.empty() ) continue;
                    const double mq = sq / (double)q.size(), mx = sx / (double)q.size();
                    for( size_t i = s0; i < s1; ++i ) c += ( q[i - s0] - mq ) * ( z.data[i] * ( 1.0 / 32768.0 ) - mx );
                    z.h2Sign = c >= 0 ? 1.f : -1.f;
                }
            std::stable_sort( zones.begin(), zones.end(), []( const Zone& a, const Zone& c ) { return a.root != c.root ? a.root < c.root : a.db < c.db; } );
            roots.clear();
            std::vector<float> spans;
            for( const auto& z : zones )
                if( roots.empty() || roots.back() != z.root ) roots.push_back( z.root ), spans.push_back( -z.db );
            std::sort( spans.begin(), spans.end() );
            typicalRange = std::max( 1.f, spans[spans.size() / 2] );
            return true;
        }
    };

    using ParamSet = std::array<float, NumParams>; // every value 0..1

    struct Preset
    {
        const char* name;
        ParamSet    values;
    };

    // Factory presets. Names avoid other companies' trademarks on purpose.
    // They always use the newest sounds: the tine presets play the recorded tine piano (Studio)
    // and the reed presets the recorded reed piano (Studio Reed). Without a sample bank those
    // fall back to the modelled Tine and Reed, which are also there to pick in Model.
    // The first three are the neo-soul / R&B set; the first one is the default.
    //                                             model filt  bark  decay bell  trDep trRat vel   rel   sprd  level drive chorus bass  mid   treble voic  tine  damp  warm  room
    inline const std::array<Preset, 18>& factoryPresets()
    {
        static const std::array<Preset, 18> p = { {
            { "Neo Soul", { 0.28125f, 0.50f, 0.35f, 0.60f, 0.00f, 0.00f, 0.28f, 0.70f, 0.40f, 0.35f, 0.78f, 0.00f, 0.00f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.00f } },
            { "Velvet R&B", { 0.28125f, 0.33f, 0.15f, 0.72f, 0.10f, 0.35f, 0.25f, 0.60f, 0.45f, 0.65f, 0.80f, 0.08f, 0.60f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f } },
            { "Dirty Neo", { 0.28125f, 0.58f, 0.55f, 0.55f, 0.20f, 0.10f, 0.40f, 0.85f, 0.30f, 0.40f, 0.68f, 0.50f, 0.25f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f } },
            { "Classic Tines", { 0.28125f, 0.58f, 0.35f, 0.55f, 0.35f, 0.00f, 0.35f, 0.70f, 0.30f, 0.40f, 0.75f, 0.00f, 0.00f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f } },
            { "Suitcase Trem", { 0.28125f, 0.58f, 0.40f, 0.60f, 0.35f, 0.55f, 0.40f, 0.70f, 0.30f, 0.50f, 0.75f, 0.00f, 0.00f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f } },
            { "Lofi Dusty", { 0.28125f, 0.26f, 0.20f, 0.45f, 0.15f, 0.30f, 0.22f, 0.50f, 0.45f, 0.30f, 0.72f, 0.15f, 0.30f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f } },
            { "Bell Ballad", { 0.28125f, 0.70f, 0.15f, 0.75f, 0.70f, 0.15f, 0.30f, 0.60f, 0.25f, 0.55f, 0.78f, 0.00f, 0.35f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f } },
            { "Funky Bark", { 0.28125f, 0.70f, 0.90f, 0.40f, 0.30f, 0.00f, 0.35f, 0.90f, 0.20f, 0.30f, 0.86f, 0.10f, 0.00f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f } },
            { "Reed Classic", { 0.75f, 0.50f, 0.45f, 0.45f, 0.25f, 0.00f, 0.45f, 0.70f, 0.25f, 0.30f, 0.75f, 0.00f, 0.00f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f } },
            { "Reed Vibrato", { 0.75f, 0.45f, 0.40f, 0.45f, 0.25f, 0.50f, 0.50f, 0.70f, 0.25f, 0.30f, 0.75f, 0.00f, 0.00f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f } },
            { "Reed Grit", { 0.75f, 0.65f, 0.95f, 0.35f, 0.30f, 0.00f, 0.45f, 0.90f, 0.20f, 0.25f, 0.75f, 0.30f, 0.00f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f } },
            { "Grand Model", { 0.5625f, 0.55f, 0.45f, 0.55f, 0.50f, 0.00f, 0.35f, 0.70f, 0.35f, 0.50f, 0.75f, 0.05f, 0.30f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f } }, // fully modelled, same settings as Electric Grand for A/B
            { "Tine MK1", { 0.4296875f, 0.50f, 0.35f, 0.55f, 0.35f, 0.00f, 0.35f, 0.70f, 0.25f, 0.40f, 0.75f, 0.00f, 0.00f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.00f } }, // polished studio Mark I: even touch, round strike, felt key-up, a little stereo
            { "Tine MK2", { 0.4453125f, 0.50f, 0.35f, 0.55f, 0.35f, 0.35f, 0.39f, 0.70f, 0.25f, 0.40f, 0.75f, 0.00f, 0.00f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.00f } }, // bright, punchy Mark II with the suitcase's stereo pan at about 2 Hz
            { "Reed Model 2", { 0.640625f, 0.50f, 0.35f, 0.55f, 0.35f, 0.00f, 0.35f, 0.70f, 0.25f, 0.40f, 0.75f, 0.00f, 0.00f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.00f } }, // physical reed piano, dry
            { "Clav Model", { 0.515625f, 0.50f, 0.35f, 0.55f, 0.35f, 0.00f, 0.35f, 0.70f, 0.25f, 0.40f, 0.75f, 0.00f, 0.00f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.00f, 0.50f, 0.00f } }, // modelled clavinet, both pickups
            { "Clav Funk Mute", { 0.515625f, 0.50f, 0.35f, 0.55f, 0.35f, 0.00f, 0.35f, 0.70f, 0.25f, 0.40f, 0.75f, 0.00f, 0.00f, 0.50f, 0.50f, 0.50f, 0.75f, 0.60f, 0.60f, 0.50f, 0.00f } },
            { "Clav Quack", { 0.515625f, 0.50f, 0.35f, 0.55f, 0.35f, 0.00f, 0.35f, 0.70f, 0.25f, 0.40f, 0.75f, 0.00f, 0.00f, 0.50f, 0.50f, 0.50f, 1.00f, 0.60f, 0.20f, 0.40f, 0.00f } },
        } };
        return p;
    }

    // Standard RBJ biquad (transposed direct form II), used for the speaker cabinet.
    struct Biquad
    {
        float b0{ 1 }, b1{ 0 }, b2{ 0 }, a1{ 0 }, a2{ 0 }, z1{ 0 }, z2{ 0 };

        float process( float x )
        {
            const float y = b0 * x + z1;
            z1            = b1 * x - a1 * y + z2;
            z2            = b2 * x - a2 * y;
            return y;
        }
        void set( float B0, float B1, float B2, float A0, float A1, float A2 )
        {
            b0 = B0 / A0, b1 = B1 / A0, b2 = B2 / A0, a1 = A1 / A0, a2 = A2 / A0;
        }
        void highPass( float fs, float f, float q )
        {
            const float w = 6.2831853f * f / fs, c = std::cos( w ), al = std::sin( w ) / ( 2 * q );
            set( ( 1 + c ) / 2, -( 1 + c ), ( 1 + c ) / 2, 1 + al, -2 * c, 1 - al );
        }
        void lowPass( float fs, float f, float q )
        {
            const float w = 6.2831853f * f / fs, c = std::cos( w ), al = std::sin( w ) / ( 2 * q );
            set( ( 1 - c ) / 2, 1 - c, ( 1 - c ) / 2, 1 + al, -2 * c, 1 - al );
        }
        void highShelf( float fs, float f, float dB )
        {
            const float A = std::pow( 10.f, dB / 40.f ), w = 6.2831853f * f / fs, c = std::cos( w ), al = std::sin( w ) / 2 * std::sqrt( 2.f );
            const float sA = 2 * std::sqrt( A ) * al;
            set( A * ( ( A + 1 ) + ( A - 1 ) * c + sA ), -2 * A * ( ( A - 1 ) + ( A + 1 ) * c ), A * ( ( A + 1 ) + ( A - 1 ) * c - sA ),
                 ( A + 1 ) - ( A - 1 ) * c + sA, 2 * ( ( A - 1 ) - ( A + 1 ) * c ), ( A + 1 ) - ( A - 1 ) * c - sA );
        }
        void lowShelf( float fs, float f, float dB )
        {
            const float A = std::pow( 10.f, dB / 40.f ), w = 6.2831853f * f / fs, c = std::cos( w ), al = std::sin( w ) / 2 * std::sqrt( 2.f );
            const float sA = 2 * std::sqrt( A ) * al;
            set( A * ( ( A + 1 ) - ( A - 1 ) * c + sA ), 2 * A * ( ( A - 1 ) - ( A + 1 ) * c ), A * ( ( A + 1 ) - ( A - 1 ) * c - sA ),
                 ( A + 1 ) + ( A - 1 ) * c + sA, -2 * ( ( A - 1 ) + ( A + 1 ) * c ), ( A + 1 ) + ( A - 1 ) * c - sA );
        }
        void peak( float fs, float f, float q, float dB )
        {
            const float A = std::pow( 10.f, dB / 40.f ), w = 6.2831853f * f / fs, c = std::cos( w ), al = std::sin( w ) / ( 2 * q );
            set( 1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A );
        }
    };

    // Tube amp: a preamp triode and a power stage, the way a guitar/keys amp distorts.
    // - Both stages are smooth saturators with anti-aliasing (the waveshaper's integral is
    //   differenced, so loud hits don't fold harsh, "digital" overtones back down).
    // - The preamp tube is biased off-centre, so it adds mostly 2nd harmonic (warm, thick). Playing
    //   harder pushes the bias further (grid current), so the tone thickens as you dig in, not just
    //   gets louder.
    // - Sag: on loud passages the power supply droops, so the amp gives a little and "blooms"
    //   instead of hitting a hard ceiling; it recovers over a fraction of a second.
    struct Tube
    {
        float xp1{ 0 }, Fp1{ 0 }, xp2{ 0 }, Fp2{ 0 }, env{ 0 }, sag{ 0 };

        static float logCosh( float x )
        {
            const float a = std::fabs( x );
            return a + std::log1p( std::exp( -2.f * a ) ) - 0.69314718f;
        }
        static float adaa( float x, float& xp, float& Fp )
        {
            const float F = logCosh( x ), d = x - xp;
            const float y = std::fabs( d ) < 1e-4f ? std::tanh( 0.5f * ( x + xp ) ) : ( F - Fp ) / d;
            xp = x, Fp = F;
            return y;
        }
        // In: the signal. Gain/Bias: the preamp's drive and resting bias. Dyn: how much playing
        // harder shifts the bias. SagAmt: how much the supply droops. EnvA/EnvR, SagA/SagR: per-sample
        // smoothing factors. Comp: brings the level back to unity for quiet signals.
        float process( float In, float Gain, float Bias, float Dyn, float SagAmt, float EnvA, float EnvR, float SagA, float SagR, float Comp )
        {
            const float a = std::fabs( In );
            env += ( a - env ) * ( a > env ? EnvA : EnvR );
            const float b  = Bias + Dyn * std::min( env * Gain, 1.5f );
            const float u  = In * Gain / ( 1.f + SagAmt * sag ) + b;
            const float y1 = adaa( u, xp1, Fp1 ) - std::tanh( b );
            const float m  = std::fabs( y1 );
            sag += ( m - sag ) * ( m > sag ? SagA : SagR );
            // power stage: symmetric, gentler (odd harmonics only when pushed hard)
            const float y2 = adaa( y1 * 1.3f, xp2, Fp2 ) / 1.3f;
            return y2 * Comp;
        }
    };

    // Speaker cabinet: no deep lows, a warm low-mid body, softer upper mids, and the
    // gentle top roll-off of a real speaker. This is most of the "not digital" warmth.
    struct Cabinet
    {
        Biquad hp, body, presence, top;
        Biquad thump, clang; // used by the Studio voicing only (left flat otherwise)
        void   prepare( float fs, bool Reed = false, bool Studio = false, int Mk = 0 )
        {
            thump = Biquad{}, clang = Biquad{};
            if( Mk > 0 )
            { // Tine MK1 / MK2: an open, present speaker. Tight lows (no extra sub thump), the
              // 1-2.5 kHz "speak" of the tine left in (no clang cut), and a top that lets the
              // strike's ping through instead of a blanket over it.
                hp.highPass( fs, 48.f, 0.7f );
                thump.peak( fs, 110.f, 1.0f, Mk == 1 ? 0.5f : 0.f );
                body.peak( fs, 260.f, 0.8f, 1.f );
                float ch = Mk == 1 ? 1150.f : 1600.f, cq = Mk == 1 ? 0.9f : 0.8f, cg = Mk == 1 ? 2.f : 3.f;
#ifdef OBZ_BENCH
                if( const char* e = std::getenv( Mk == 1 ? "OBZ_MKCAB1" : "OBZ_MKCAB2" ) ) std::sscanf( e, "%f,%f,%f", &ch, &cq, &cg );
#endif
                clang.peak( fs, ch, cq, cg );
                presence.peak( fs, 3500.f, 0.9f, Mk == 1 ? 0.f : 1.f );
                top.lowPass( fs, 13000.f, 0.6f );
                return;
            }
            if( Studio )
            { // Studio: a recording straight from the piano's output (DI) is not how anyone hears
              // one. On records it comes through a tube amp and 12" speakers: a round low-end
              // bump from the speaker's resonance, a fuller low-mid, a softer "clang" where a bare
              // tine is hard and metallic, and the speaker's early top roll-off.
                hp.highPass( fs, 55.f, 0.8f );
                thump.peak( fs, 105.f, 1.1f, 3.f );
                body.peak( fs, 260.f, 0.8f, 2.5f );
                // Kept open on top (measured 2026-11-09 against the piano's own DI recording: the
                // old 7.5 kHz roll-off and deeper clang cut took 11-15 dB off the 6-16 kHz shimmer,
                // the "blanket" players heard).
                // The shelf on top gives back what the amp's tube takes off the shimmer.
                clang.peak( fs, 1300.f, 1.0f, -1.5f );
                presence.peak( fs, 3000.f, 0.9f, 0.f );
                top.highShelf( fs, 7000.f, 3.f );
                return;
            }
            if( Reed )
            { // Reed pianos: small oval speakers in a wooden case. Thin lows, a forward, slightly
              // nasal midrange ("honk") and an early top roll-off.
                hp.highPass( fs, 110.f, 0.8f );
                body.peak( fs, 1100.f, 1.1f, 3.5f );
                presence.peak( fs, 3200.f, 1.f, -3.f );
                top.lowPass( fs, 5500.f, 0.7f );
                return;
            }
            // Tine pianos: a bigger, warmer cabinet.
            hp.highPass( fs, 55.f, 0.707f );
            body.peak( fs, 230.f, 0.8f, 2.5f );
            presence.peak( fs, 2800.f, 0.9f, -2.5f );
            top.lowPass( fs, 7000.f, 0.6f );
        }
        // Change the voicing without resetting the filter state (so switching never clicks).
        void retune( float fs, bool Reed, bool Studio = false, int Mk = 0 )
        {
            Cabinet n;
            n.prepare( fs, Reed, Studio, Mk );
            copyCoefs( hp, n.hp ), copyCoefs( body, n.body ), copyCoefs( presence, n.presence ), copyCoefs( top, n.top );
            copyCoefs( thump, n.thump ), copyCoefs( clang, n.clang );
        }
        static void copyCoefs( Biquad& d, const Biquad& s ) { d.b0 = s.b0, d.b1 = s.b1, d.b2 = s.b2, d.a1 = s.a1, d.a2 = s.a2; }
        float process( float x ) { return top.process( presence.process( clang.process( body.process( thump.process( hp.process( x ) ) ) ) ) ); }
    };

    class Engine
    {
    public:
        static constexpr int kMaxVoices = 16; // OB Loops: 16 on the MPC Sample (32 in the apps)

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

        // Load a sample bank (the bytes of a .obzbank file; copied, so the caller can free them).
        // Slot 0 is played by Studio and Tine 2.0, slot 1 by Studio Reed and Reed 2.0, slot 2 by
        // Tine 3.0 and slot 3 by Reed 3.0. Not real-time safe: call it
        // before audio starts or while audio is stopped. Returns false (and keeps the old bank) if
        // the data isn't a valid bank.
        bool loadBank( const void* Data, size_t Bytes, int Slot = 0 )
        {
            if( Slot < 0 || Slot >= kBankSlots ) return false;
            auto b = std::make_unique<SampleBank>();
            if( !b->parse( Data, Bytes ) ) return false;
            for( auto& v : voices ) v.active = false;
            banks[(size_t)Slot] = std::move( b );
            return true;
        }
        bool hasBank( int Slot = 0 ) const { return Slot >= 0 && Slot < kBankSlots && banks[(size_t)Slot] != nullptr; }
        static constexpr int kBankSlots = 4;

        // ---- Audio thread ----

        void prepare( double SampleRate )
        {
            TineModel2Voice::warm();
            fs = SampleRate > 0 ? (float)SampleRate : 48000.f;
            for( auto& v : voices ) v = Voice{};
            tremPhase = 0;
            drvL = drvR = 0;
            compEnv = 0, trGl = trGr = 1;
            std::memset( roomBufL, 0, sizeof( roomBufL ) ), std::memset( roomBufR, 0, sizeof( roomBufR ) );
            roomPos = 0, roomLpL = roomLpR = 0;
            {
                const float msL[kRoomTaps] = { 7.1f, 11.3f, 17.9f, 23.7f, 31.3f, 43.1f };
                const float msR[kRoomTaps] = { 8.3f, 13.1f, 16.7f, 26.9f, 34.1f, 41.3f };
                const float g[kRoomTaps]   = { 0.42f, 0.34f, 0.28f, 0.22f, 0.17f, 0.12f };
                for( int t = 0; t < kRoomTaps; ++t )
                {
                    roomTapL[t] = std::min( kRoomLen - 1, (int)( msL[t] * 0.001f * fs ) );
                    roomTapR[t] = std::min( kRoomLen - 1, (int)( msR[t] * 0.001f * fs ) );
                    roomGain[t] = g[t];
                }
                roomLp = 1.f - std::exp( -6.2831853f * 3500.f / fs ); // walls soak up the treble
            }
            cabL = Cabinet{}, cabR = Cabinet{};
            cabReed   = isReedModel( paramToModel( getParam( Model ) ) );
            cabStudio = usesStudioCab( paramToModel( getParam( Model ) ) );
#ifdef OBZ_BENCH
            if( const char* e = std::getenv( "OBZ_MKTUBE" ) ) std::sscanf( e, "%f,%f,%f,%f", &kMkTube[1], &kMkBias[1], &kMkTube[2], &kMkBias[2] );
#endif
            cabMk     = mkCab( paramToModel( getParam( Model ) ) );
            cabL.prepare( fs, cabReed, cabStudio, cabMk ), cabR.prepare( fs, cabReed, cabStudio, cabMk );
            trebleL = Biquad{}, trebleR = Biquad{};
            trebleTone = -1;
            tubeL = Tube{}, tubeR = Tube{};
            tube3.prepare( fs );
            eqLowL = eqLowR = eqMidL = eqMidR = eqHighL = eqHighR = Biquad{};
            eqSet[0] = eqSet[1] = eqSet[2] = -1;
            std::memset( chBufL, 0, sizeof( chBufL ) ), std::memset( chBufR, 0, sizeof( chBufR ) );
            chPos = 0, chPhase = 0;
            chLp = 1.f - std::exp( -6.2831853f * 5000.f / fs ), chLpL = chLpR = 0;
            preL = preR = postL = postR = postHiL = postHiR = Biquad{};
            warmSet = -1;
            pedal = Pedal{};
        }

        // Adds the instrument's output into L and R.
        // The most notes that sound at once (the MPC lowers it while it runs short of time).
        void setVoiceLimit( int n ) { voiceLimit.store( std::clamp( n, 4, kMaxVoices ), std::memory_order_relaxed ); }
        int  voiceLimitNow() const { return voiceLimit.load( std::memory_order_relaxed ); }
        int  activeVoices() const
        {
            int n = 0;
            for( const auto& v : voices ) n += v.active && !( v.stealing && v.pendingVel == 0 );
            return n;
        }

        void render( float* L, float* R, int NumSamples )
        {
            handleEvents();
            shedVoices();

            ParamSet p;
            for( int i = 0; i < NumParams; ++i ) p[i] = params[i].load( std::memory_order_relaxed );
            const int  model  = paramToModel( p[Model] );
            const bool reed   = isReedModel( model );
            const bool studio = usesStudioCab( model );
            const bool hybrid = hasCharacter( model );
            const bool gen3   = isGen3Model( model );
            const bool pure   = isPureModel( model ); // the recording as it is: no compressor, amp (unless Drive) or speaker
            if( model == ModelClavModel )
            { // the clav's switches act on held notes too
                const ClavControls cc = clavControls( p );
                for( auto& v : voices )
                    if( v.active && v.cmodel ) v.cm.update( cc );
            }
            const int  mk     = mkCab( model );
            if( reed != cabReed || studio != cabStudio || mk != cabMk )
            {
                cabReed = reed, cabStudio = studio, cabMk = mk;
                cabL.retune( fs, reed, studio, mk ), cabR.retune( fs, reed, studio, mk );
            }

            // Tremolo depth: knob plus mod wheel. Smoothed per block.
            const float trDepthTarget = std::min( 1.f, p[TremDepth] + modWheel.load( std::memory_order_relaxed ) );
            const float trRate        = 0.6f + p[TremRate] * p[TremRate] * 9.f; // 0.6 .. 9.6 Hz
            // Filter adds or removes overtones; this keeps the overall loudness about the same.
            const float levelTarget   = p[Level] * p[Level] * 0.38f * ( pure ? 1.26f : 1.2f - 0.5f * p[Tone] );

            // Amp: an uneven soft clipper (2nd + 3rd harmonics, like a tube preamp), with the output
            // level kept about the same. It is always slightly on, as in a real instrument's
            // preamp: quiet notes pass almost clean, loud ones pick up a little even-harmonic
            // warmth. Drive turns it up from there. A gentle low-pass after it removes fizz.
            const float drv      = p[Drive];
            // The reed piano's own transistor preamp is a bigger part of its sound (its grit on loud
            // chords), so it starts hotter there.
            // Studio: a little more tube in the path, so hard hits round off and thicken the way a
            // recording through a real amp does.
            // Tine MK1 / MK2: cleaner at rest (the grit comes from Drive), and a top that stays open.
            const bool  mkAmp    = model == ModelTineMK1 || model == ModelTineMK2;
            const float drvGain  = ( reed ? 2.0f : mkAmp ? kMkTube[mkCab( model )] : studio ? 1.8f : 1.6f ) + 18.f * drv * drv * drv; // gentle for most of the knob, real crunch near the top
            float       drvBias  = ( reed ? 0.22f : mkAmp ? kMkBias[mkCab( model )] : studio ? 0.16f : 0.1f ) + 0.1f * drv;
            const float drvTb    = std::tanh( drvBias );
            float       drvComp  = 0.3f / ( std::tanh( 0.3f * drvGain + drvBias ) - drvTb );
            // Tube feel: how much digging in thickens the tone and how much the amp gives on loud
            // passages. A little is always there (like the amp being on), Drive turns it up.
            float       drvDyn   = 0.08f + 0.5f * drv;
            float       drvSag   = 0.15f + 0.4f * drv * drv;
            const float tubeEnvA = 1.f - std::exp( -1.f / ( 0.004f * fs ) ), tubeEnvR = 1.f - std::exp( -1.f / ( 0.12f * fs ) );
            const float tubeSagA = 1.f - std::exp( -1.f / ( 0.025f * fs ) ), tubeSagR = 1.f - std::exp( -1.f / ( 0.25f * fs ) );
            float       drvLp    = 1.f - std::exp( -6.2831853f * ( ( mkAmp || studio ? 15000.f : 9000.f ) - 4000.f * drv ) / fs );
            float       warmGain = 1.f;
            if( gen3 || pure )
            { // Tine 3.0 / Reed 3.0: the OpenBeatz tube amp. Drive and Warmth go straight to it.
                tube3.setDrive( p[Drive] );
                tube3.setWarmth( p[Warmth] );
            }
            else if( hybrid )
            { // Tine 2.0 / Reed 2.0 / Tine Model: Warmth voices the amp, from bright and articulate to warm and fuzzy.
              // - Before the tube, the lows are cut (bright: tight, clear lows that don't muddy the
              //   overdrive) or lifted (warm: the low end pushes the tube first, a thick, furry
              //   bloom). After it, the opposite shelf puts the clean balance back, so Warmth changes
              //   how it distorts, not just the EQ.
              // - Warm also biases the tube further (more 2nd harmonic), lets the supply sag more
              //   (softer, "spongy" peaks) and rolls the fizz off earlier; bright keeps a clear top
              //   and a touch of presence. Neither end turns harsh: the tube itself never hard-clips.
                const float w = p[Warmth];
                warmGain = std::pow( 10.f, ( w - 0.5f ) * 4.f / 20.f ); // warm squeezes harder: keep the level even
                drvBias += 0.16f * ( w - 0.5f );
                drvComp = 0.3f / ( std::tanh( 0.3f * drvGain + drvBias ) - std::tanh( drvBias ) );
                drvDyn += 0.25f * w;
                drvSag += 0.35f * w * w;
                drvLp = 1.f - std::exp( -6.2831853f * ( 13000.f - 4000.f * drv ) * ( 1.f - 0.5f * w ) / fs );
                if( std::fabs( w - warmSet ) > 0.004f )
                {
                    warmSet = w;
                    const float g = ( w - 0.5f ) * 12.f;
                    Biquad n;
                    n.lowShelf( fs, 220.f, g ), Cabinet::copyCoefs( preL, n ), Cabinet::copyCoefs( preR, n );
                    n.lowShelf( fs, 220.f, -g ), Cabinet::copyCoefs( postL, n ), Cabinet::copyCoefs( postR, n );
                    n.highShelf( fs, 3200.f, ( 0.5f - w ) * 6.f ), Cabinet::copyCoefs( postHiL, n ), Cabinet::copyCoefs( postHiR, n );
                }
            }

            // Glue: a slow, gentle (about 1.5:1) opto-style compressor before the amp, the way a
            // tube preamp and speaker squeeze loud chords together. Soft playing is untouched.
            const float compAtt = 1.f - std::exp( -1.f / ( 0.012f * fs ) );
            const float compRel = 1.f - std::exp( -1.f / ( 0.30f * fs ) );

            // Opto tremolo: a lamp and light cell, so the volume swells in quickly and fades out
            // more slowly, a rounder pulse than a pure sine.
            const float optoUp   = 1.f - std::exp( -1.f / ( 0.004f * fs ) );
            const float optoDown = 1.f - std::exp( -1.f / ( 0.018f * fs ) );

            // Chorus: two short delays swept slowly in opposite directions, blended with the dry
            // sound. Mix and sweep width both follow the knob.
            // Filter's treble shelf at 1.8 kHz: -9 dB fully down (dark, round) to +12 dB fully up
            // (bright, glassy). Recomputed only when the knob moves.
            if( std::fabs( p[Bass] - eqSet[0] ) > 0.004f || std::fabs( p[Mid] - eqSet[1] ) > 0.004f || std::fabs( p[Treble] - eqSet[2] ) > 0.004f )
            {
                eqSet[0] = p[Bass], eqSet[1] = p[Mid], eqSet[2] = p[Treble];
                Biquad n;
                // Placed where an electric piano actually has its sound (most of it is below 3 kHz), so
                // every knob is clearly audible: +-15 dB shelves at 150 Hz and 2.5 kHz, +-12 dB at 800 Hz.
                n.lowShelf( fs, 150.f, ( p[Bass] - 0.5f ) * 30.f ), Cabinet::copyCoefs( eqLowL, n ), Cabinet::copyCoefs( eqLowR, n );
                n.peak( fs, 800.f, 0.7f, ( p[Mid] - 0.5f ) * 24.f ), Cabinet::copyCoefs( eqMidL, n ), Cabinet::copyCoefs( eqMidR, n );
                n.highShelf( fs, 2500.f, ( p[Treble] - 0.5f ) * 30.f ), Cabinet::copyCoefs( eqHighL, n ), Cabinet::copyCoefs( eqHighR, n );
            }
            if( std::fabs( p[Tone] - trebleTone ) > 0.004f || pure != tonePure )
            {
                trebleTone = p[Tone], tonePure = pure;
                // Pure: flat at the middle, +-9 dB at the ends (the recording is already the real tone).
                const float db = pure ? ( trebleTone - 0.5f ) * 18.f : -9.f + 21.f * trebleTone;
                Biquad nl, nr;
                nl.highShelf( fs, 1800.f, db ), nr.highShelf( fs, 1800.f, db );
                trebleL.b0 = nl.b0, trebleL.b1 = nl.b1, trebleL.b2 = nl.b2, trebleL.a1 = nl.a1, trebleL.a2 = nl.a2;
                trebleR.b0 = nr.b0, trebleR.b1 = nr.b1, trebleR.b2 = nr.b2, trebleR.a1 = nr.a1, trebleR.a2 = nr.a2;
            }

            const float chorusTarget = p[Chorus];
            const float chStart = chorusSmoothed, chStep = ( chorusTarget - chStart ) / (float)std::max( 1, NumSamples );
            const float chRate  = 0.5f + 0.4f * chorusTarget; // Hz

            const float trStart = trDepthSmoothed, trStep = ( trDepthTarget - trStart ) / (float)std::max( 1, NumSamples );
            const float lvStart = levelSmoothed, lvStep = ( levelTarget - lvStart ) / (float)std::max( 1, NumSamples );
            const float roomTarget = p[Room];
            const float rmStart = roomSmoothed, rmStep = ( roomTarget - rmStart ) / (float)std::max( 1, NumSamples );

            // Voices into a scratch mix, chunked so any block size works.
            int done = 0;
            while( done < NumSamples )
            {
                const int n = std::min( kChunk, NumSamples - done );
                std::memset( mixL, 0, sizeof( float ) * n );
                std::memset( mixR, 0, sizeof( float ) * n );
                for( auto& v : voices )
                    if( v.active ) renderVoice( v, p, reed, mixL, mixR, n );
                if( pedal.active ) renderPedal( mixL, mixR, n );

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
                    trGl += ( gl - trGl ) * ( gl > trGl ? optoUp : optoDown );
                    trGr += ( gr - trGr ) * ( gr > trGr ? optoUp : optoDown );
                    gl = trGl, gr = trGr;

                    const float lv = lvStart + lvStep * (float)k;
                    float       l  = mixL[i] * lv, r = mixR[i] * lv;

                    const float peakNow = std::max( std::fabs( l ), std::fabs( r ) );
                    compEnv += ( peakNow - compEnv ) * ( peakNow > compEnv ? compAtt : compRel );
                    const float squeeze = ( compEnv > 0.22f && !pure ) ? std::pow( 0.22f / compEnv, 0.33f ) : 1.f;
                    l *= squeeze, r *= squeeze;

                    if( !gen3 && !pure )
                    {
                        if( hybrid ) l = preL.process( l ), r = preR.process( r );
                        l = tubeL.process( l, drvGain, drvBias, drvDyn, drvSag, tubeEnvA, tubeEnvR, tubeSagA, tubeSagR, drvComp );
                        r = tubeR.process( r, drvGain, drvBias, drvDyn, drvSag, tubeEnvA, tubeEnvR, tubeSagA, tubeSagR, drvComp );
                        drvL += drvLp * ( l - drvL );
                        drvR += drvLp * ( r - drvR );
                        l = drvL, r = drvR;
                        if( hybrid ) l = postHiL.process( postL.process( l ) ) * warmGain, r = postHiR.process( postR.process( r ) ) * warmGain;
                    }
                    ampL[i] = l, ampR[i] = r, trL[i] = gl, trR[i] = gr;
                }
                // Tine 3.0 / Reed 3.0: the tube amp works on the whole chunk (it runs oversampled).
                if( gen3 || ( pure && p[Drive] > 0.01f ) ) tube3.process( ampL, ampR, n ); // Pure: the amp only when Drive is up
                for( int i = 0; i < n; ++i )
                {
                    const int   k  = done + i;
                    float       l  = ampL[i], r = ampR[i];
                    const float gl = trL[i], gr = trR[i];

                    // Chorus (always running, so turning it up never clicks).
                    {
                        const float mix = chStart + chStep * (float)k;
                        chBufL[chPos] = l;
                        chBufR[chPos] = r;
                        const float lfo   = fastSin( chPhase );
                        chPhase += 6.2831853f * chRate / fs;
                        if( chPhase >= 6.2831853f ) chPhase -= 6.2831853f;
                        // The wet copy sweeps up to ~2.2 ms (about +-20 cents at full Chorus), which is
                        // what makes a chorus audible. The dry sound is untouched, so the pitch you hear
                        // stays centred.
                        const float base  = 0.008f * fs, width = ( 0.0004f + 0.0018f * mix ) * fs;
                        // Bucket-brigade style: the wet copy is a little darker, like the analog chorus
                        // chips of the era, so it shimmers without sounding glassy.
                        chLpL += chLp * ( readDelay( chBufL, chPos, base + width * lfo ) - chLpL );
                        chLpR += chLp * ( readDelay( chBufR, chPos, base - width * lfo ) - chLpR );
                        const float wl = chLpL, wr = chLpR;
                        chPos             = ( chPos + 1 ) & ( kChorusLen - 1 );
                        const float wet   = 0.75f * mix, dry = 1.f - 0.35f * mix;
                        l                 = l * dry + wl * wet;
                        r                 = r * dry + wr * wet;
                    }
                    l = trebleL.process( l * gl ), r = trebleR.process( r * gr );
                    if( !pure ) l = cabL.process( l ), r = cabR.process( r ); // Pure: no speaker voicing
                    l = eqHighL.process( eqMidL.process( eqLowL.process( l ) ) );
                    r = eqHighR.process( eqMidR.process( eqLowR.process( r ) ) );

                    // Room: a real electric piano is heard through a speaker in a room. A handful of
                    // soft early reflections, different on each side, give it depth and a natural
                    // stereo image. The Room knob sets how much: 0 = dry (straight from the amp, as on
                    // a DI recording), 0.5 = a small room (the sound before there was a knob), 1 = bigger.
                    // The reflections keep running at 0, so turning it back up never clicks.
                    const float rm = rmStart + rmStep * (float)k;
                    roomBufL[roomPos] = l, roomBufR[roomPos] = r;
                    float el = 0, er = 0;
                    for( int t = 0; t < kRoomTaps; ++t )
                    {
                        el += roomGain[t] * roomBufL[( roomPos - roomTapL[t] ) & ( kRoomLen - 1 )];
                        er += roomGain[t] * roomBufR[( roomPos - roomTapR[t] ) & ( kRoomLen - 1 )];
                    }
                    roomPos = ( roomPos + 1 ) & ( kRoomLen - 1 );
                    roomLpL += roomLp * ( er - roomLpL ); // cross-fed: each side hears the other's walls
                    roomLpR += roomLp * ( el - roomLpR );
                    const float rmDry = 1.f - 0.12f * rm, rmWet = 0.32f * rm;
                    l = l * rmDry + roomLpL * rmWet;
                    r = r * rmDry + roomLpR * rmWet;

                    L[k] += softLimit( l );
                    R[k] += softLimit( r );
                }
                done += n;
            }
            trDepthSmoothed = trDepthTarget;
            chorusSmoothed  = chorusTarget;
            levelSmoothed   = levelTarget;
            roomSmoothed    = roomTarget;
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

            float  phase{ 0 }, bellPhase{ 0 }, barPhase{ 0 };
            float  modePhase{ 0 }, modeInc{ 0 }, modeAmp{ 0 }, kMode{ 1 }; // tine's 2nd bending mode: a short "tink" on hard hits
            float  inc{ 0 }, bellInc{ 0 }, bellAmp{ 0 };
            float  barInc{ 0 }, barAmp{ 0 }, envBar{ 0 }, kBar{ 1 }; // tone bar: a second, near-unison vibration
            float  pitchBend{ 0 }, pitchBendK{ 0 }; // small sharp start on hard hits
            float  att{ 0 }, kAtt{ 0 };              // smooth onset
            float  amp{ 0 }, vel{ 0 };
            float  envFast{ 0 }, envSlow{ 0 }, envBell{ 0 }, kFast{ 1 }, kSlow{ 1 }, kBell{ 1 };
            float  rel{ 1 }, kRel{ 1 };
            float  noise{ 0 }, kNoise{ 1 };
            uint32_t rng{ 22222 };
            float  bpLow{ 0 }, bpBand{ 0 }, bpF{ 0 }, bpQ{ 0 }; // hammer noise band-pass
            float  svf1{ 0 }, svf2{ 0 }, svfG{ 0 }, svfK{ 1.4f }; // tone: 2-pole low-pass
            float  cutNow{ 0 }, cutBoost{ 0 }, kCut16{ 1 };       // bright at the strike, mellows as it rings
            float  cutVel{ 1 }, cutKey{ 0 }, cutHuman{ 1 };       // per-strike parts of the cutoff (Filter is read live)
            int    svfCount{ 0 };
            float  hpX{ 0 }, hpY{ 0 }, hpCoef{ 0 };             // pickup DC block
            float  pickPrev{ 0 }, pickNorm{ 1 };                // pickup rate-of-change
            float  panL{ 1 }, panR{ 1 };
            float  keyBias{ 0 }, keyDrive{ 1 };                 // this key's own pickup voicing

            // Grand model: struck piano strings, each overtone a damped resonator.
            static constexpr int kGrandOsc = 60; // up to 3 strings x 20 overtones
            bool  grand{ false };
            int   gN{ 0 };
            float gC[kGrandOsc]{}, gD[kGrandOsc]{}, gY1[kGrandOsc]{}, gY2[kGrandOsc]{};

            // Studio model: playing back a recording.
            bool           studio{ false };
            const int16_t* sData{ nullptr };
            uint32_t       sLen{ 0 };
            double         sPos{ 0 };
            float          sInc{ 1 }, sGain{ 0 };
            // Tine 3.0 / Reed 3.0: tone between two recorded touches, and the key's own release noise.
            bool           gen3{ false };
            bool           pure{ false };       // Tine Pure / Reed Pure: the take as recorded (no touch shading, no bell)
            Biquad         tilt, tilt2;           // brightness shelves: the touch between two recorded ones
            const int16_t* rData{ nullptr };      // release noise, started at key-up
            uint32_t       rLen{ 0 };
            double         rPos{ 0 };
            float          rInc{ 1 }, rGain{ 0 };
            // ... and its tail: past the end of the recording the note rings on as three decaying
            // harmonics, fitted to the recording's last moments so the hand-over is seamless.
            const SampleBank::Zone* zone{ nullptr };
            float          sRate{ 48000 }, f0Stored{ 0 }; // the take's own rate and pitch
            int            tailState{ 0 };                // 0 recording, 1 cross-fading, 2 tail only
            float          tailX{ 0 }, tailXStep{ 0 };     // cross-fade position
            float          tC[3]{}, tS[3]{}, tCos[3]{}, tSin[3]{}, tDec[3]{};
            float          tailRate{ 1.f }; // Decay above its middle: the modelled tail fades slower
            float          recGain{ 1.f }, recLift{ 1.f }; // ... and the recording is eased up to match

            // Tine / Reed / Grand Model: the fully modelled voice does the whole note.
            bool            tmodel{ false }; // any full model
            float           mGain{ 1.f };    // full models: Vel Sens loudness on top of the fitted touch
            bool            rmodel{ false }; // ... the reed one
            bool            gmodel{ false }; // ... the grand one
            bool            t2model{ false }; // ... Tine Model 2 (the physical one, any voicing)
            bool            cmodel{ false };  // ... the clav
            TineModelVoice  tm;
            ClavModelVoice  cm;
            TineModel2Voice tm2;
            ReedModelVoice  rm;
            GrandModelVoice gm;

            // Tine 2.0 / Reed 2.0 (hybrid) extras.
            bool  hybrid{ false };
            float pkHold{ 1e-6f };                     // this note's peak so far: the pickup's reference
            float vcDrive{ 0 }, vcLp{ 0 }, vcA{ 0 };   // Voicing: how much touch pushes the pickup, rounding filter
            float vbLp1{ 0 }, vbLp2{ 0 };              // the tine's own swing (fundamental) for the pickup's voicing
            float vcBase{ 0 };                         // the pickup's own voicing for this key (Tine 3.0 / Tine Model), touch included
            float vcRamp{ 0 }, kVcRamp{ 0 };           // eases the pickup in over the first few ms
            float pgLp{ 0 }, pgLp2{ 0 }, pgA{ 0 }, pgEnv{ 0 }, pgK{ 1 }; // Tine/Reed: the strike's bright part and how fast it fades
            float dmpEnv{ 0 }, dmpTarget{ 0 }, kDmpUp{ 0 }, kDmpDown{ 1 }; // damper felt landing on the ringing tine/reed
            float thkPhase{ 0 }, thkInc{ 0 }, thkAmp{ 0 }, kThk{ 1 };     // key mechanism "thock" (key down and key return)
            float curEnv{ 0 }, kCurEnv{ 0 };           // how loud the note is right now (for the damper)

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

        static float rand01( uint32_t& r )
        {
            r = r * 1664525u + 1013904223u;
            return (float)( r >> 8 ) * ( 1.f / 16777216.f );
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
                        if( ( e.a != 0 ) != sustainDown ) pedalSound( e.a != 0 );
                        sustainDown = e.a != 0;
                        if( !sustainDown )
                            for( auto& v : voices )
                                if( v.active && v.sustained ) releaseVoice( v, true );
                        break;
                }
            }
        }

        void startNote( int Note, int Velocity )
        {
            if( Note < 0 || Note > 127 ) return;
            if( Velocity <= 0 ) return stopNote( Note );

            // Same note again: the ringing note fades out quickly while a fresh strike starts,
            // so there is no sudden jump (which would click).
            for( auto& v : voices )
                if( v.active && !v.stealing && v.note == Note )
                {
                    releaseVoice( v );
                    v.kRel = perSample( 0.02f );
                    v.note = -1; // no longer this key's voice
                }

            int busy = 0;
            for( const auto& v : voices ) busy += v.active && !( v.stealing && v.pendingVel == 0 );
            if( busy < voiceLimit.load( std::memory_order_relaxed ) )
                for( auto& v : voices )
                    if( !v.active )
                    {
                        strike( v, Note, Velocity, false );
                        return;
                    }

            // No free voice: steal the quietest released voice, otherwise the oldest. Tine Model 2
            // voices know how loud they really are, so a chord's held notes are never given up while
            // a note that has nearly rung out is still around: the quietest one goes.
            // A voice already being stolen is never picked again (that dropped the first of two
            // quick notes). Order: the quietest released voice, then the quietest one only held by
            // the pedal, then the quietest (Tine Model 2) or the oldest held key.
            auto loudness = [&]( const Voice& v ) { return v.t2model ? v.tm2.level() : v.amp * ( v.envFast + v.envSlow ) * v.rel; };
            Voice* victim = nullptr;
            float  best   = 1e9f;
            for( auto& v : voices )
                if( !v.stealing && v.releasing && loudness( v ) < best ) best = loudness( v ), victim = &v;
            if( !victim )
                for( auto& v : voices )
                    if( !v.stealing && !v.held && loudness( v ) < best ) best = loudness( v ), victim = &v;
            if( !victim )
            {
                bool allTm2 = true;
                for( auto& v : voices ) allTm2 = allTm2 && ( v.stealing || v.t2model );
                if( allTm2 )
                    for( auto& v : voices )
                        if( !v.stealing && v.tm2.level() < best ) best = v.tm2.level(), victim = &v;
            }
            if( !victim )
                for( auto& v : voices )
                    if( !v.stealing && ( !victim || v.age < victim->age ) ) victim = &v;
            if( !victim ) // every voice is already making room: the newest one plays this note instead
            {
                victim = &voices[0];
                for( auto& v : voices )
                    if( v.age > victim->age ) victim = &v;
            }
            victim->stealing    = true;
            victim->kSteal      = perSample( 0.006f );
            victim->pendingNote = Note;
            victim->pendingVel  = Velocity;
        }

        // Over the limit: the quietest notes (released first, then pedal-held, then any) fade out fast.
        void shedVoices()
        {
            int over = activeVoices() - voiceLimit.load( std::memory_order_relaxed );
            auto loudness = [&]( const Voice& v ) { return v.t2model ? v.tm2.level() : v.amp * ( v.envFast + v.envSlow ) * v.rel; };
            while( over-- > 0 )
            {
                Voice* victim = nullptr;
                float  best   = 1e9f;
                for( int pass = 0; pass < 3 && !victim; ++pass )
                    for( auto& v : voices )
                        if( v.active && !v.stealing && ( pass == 2 || ( pass == 0 ? v.releasing : !v.held ) ) && loudness( v ) < best )
                            best = loudness( v ), victim = &v;
                if( !victim ) return;
                victim->stealing    = true;
                victim->kSteal      = perSample( 0.01f );
                victim->pendingNote = -1;
                victim->pendingVel  = 0;
            }
        }

        void stopNote( int Note )
        {
            for( auto& v : voices )
                if( v.active && v.note == Note && v.held )
                {
                    v.held = false;
                    if( sustainDown ) v.sustained = true;
                    else releaseVoice( v, true );
                }
            for( auto& v : voices ) // A stolen voice waiting to play this note.
                if( v.stealing && v.pendingNote == Note ) v.pendingVel = -v.pendingVel;
        }

        // Damper: lifting a key presses felt back onto the tine/reed, a soft low "thup".
        void damperSound( Voice& v, bool reed )
        {
            v.noise  = ( reed ? 0.012f : 0.008f ) * ( 0.3f + 0.7f * v.vel ) * ( 0.4f + std::min( 1.f, v.amp ) );
            v.kNoise = perSample( 0.008f );
            const float hz = std::clamp( mtof( (float)v.note ) * 1.5f, 120.f, 700.f );
            v.bpF = 2.f * std::sin( 3.14159265f * hz / fs );
            v.bpQ = 1.2f;
        }

        void releaseVoice( Voice& v, bool KeyUp = false )
        {
            if( !v.active || v.releasing ) return;
            if( v.tmodel )
            { // the model's own damper stops the tine/reed
                if( v.rmodel ) v.rm.release();
                else if( v.gmodel ) v.gm.release();
                else if( v.t2model ) v.tm2.release();
                else if( v.cmodel ) v.cm.release();
                else v.tm.release();
                v.releasing = true, v.sustained = false, v.held = false;
                v.kRel      = 1.f;
                if( KeyUp ) keyUpCharacter( v );
                return;
            }
            if( KeyUp && v.gen3 && startReleaseNoise( v ) )
            { // Tine 3.0 / Reed 3.0: the instrument's own recorded key-up, plus the modelled damper choke.
                const float d = getParam( ParamId::Damper );
                v.dmpTarget = std::min( 1.f, 1.4f * d ) * ( 0.5f + 0.5f * v.vel );
                v.kDmpUp    = 1.f - std::exp( -1.f / ( 0.002f * fs ) );
                v.kDmpDown  = perSample( 0.03f );
            }
            else if( KeyUp ) damperSound( v, isReedModel( paramToModel( getParam( Model ) ) ) );
            if( KeyUp && v.hybrid && !v.rData )
            {
                v.noise *= 2.f * std::pow( getParam( ParamId::Damper ), 1.5f );
                keyUpCharacter( v );
            }
            v.releasing = true;
            v.sustained = false;
            v.held      = false;
            const float r = getParam( Release );
            // Higher notes are damped a bit faster, like real dampers.
            const float hi = std::clamp( ( (float)v.note - 60.f ) / 48.f, -1.f, 1.f );
            v.kRel = perSample( ( 0.03f + r * r * 0.9f ) * ( 1.f - 0.4f * hi ) );
        }

        // Tine 3.0 / Reed 3.0: carry the note on past the end of its recording. Harmonics 1 to 3 are
        // measured on the recording's last ~40 ms (level and phase), then continue as three decaying
        // sines at the fade rates measured offline, cross-fading in over kTailXfade seconds. A
        // recording can then be a few seconds long and still ring as long as the real instrument.
        static constexpr float kTailXfade = 0.12f;
        void startTail( Voice& v )
        {
            v.tailState = 1, v.tailX = 0.f;
            v.tailXStep = 1.f / std::max( 1.f, kTailXfade * v.sRate / std::max( 1e-3f, v.sInc ) );
            const int   N  = std::min<int>( 2048, (int)v.sPos );
            const int   e  = (int)v.sPos;        // fit window ends where we are now
            const float w0 = 6.2831853f * v.f0Stored / v.sRate;
            for( int h = 0; h < 3; ++h )
            {
                v.tC[h] = v.tS[h] = 0.f, v.tCos[h] = 1.f, v.tSin[h] = 0.f, v.tDec[h] = 0.f;
                const float wh = w0 * (float)( h + 1 );
                if( N < 256 || wh > 3.f ) continue;
                // project the windowed recording onto cos/sin at this harmonic, phase referred to the
                // sample just played, so one step on lands where the recording is now
                double re = 0, im = 0, wsum = 0;
                for( int n = 0; n < N; ++n )
                {
                    const int   idx = e - N + n;
                    const float win = 0.5f - 0.5f * std::cos( 6.2831853f * ( (float)n + 0.5f ) / (float)N );
                    const float ph  = (float)( (double)wh * ( (double)idx - ( v.sPos - (double)v.sInc ) ) );
                    const float x   = (float)v.sData[idx] * ( 1.f / 32768.f ) * win;
                    re += x * std::cos( ph ), im += x * std::sin( ph ), wsum += win;
                }
                re *= 2.0 / wsum, im *= 2.0 / wsum;
                // x(n) ~ re cos(ph) + im sin(ph) = Re{ (re - i im) e^{i ph} }: start the phasor there
                v.tC[h] = (float)re * v.recGain, v.tS[h] = (float)-im * v.recGain;
                const float step = wh * v.sInc; // radians per output sample
                v.tCos[h] = std::cos( step ), v.tSin[h] = std::sin( step );
                const float dbps = ( v.zone ? std::clamp( v.zone->fade[h], 0.3f, 80.f ) : 6.f ) * v.tailRate;
                v.tDec[h] = std::pow( 10.f, -dbps / 20.f / fs );
            }
        }

        // Tine 3.0 / Reed 3.0 key-up: the recorded release noise of the nearest key that has one,
        // retuned to this key. Damper sets its level (0.5 = as recorded). Louder when the note is
        // still ringing hard (the felt lands on a swinging tine/reed).
        bool startReleaseNoise( Voice& v )
        {
            const int   model = paramToModel( getParam( Model ) );
            const auto& bk    = banks[( model == ModelReed3 || model == ModelReedPure ) ? 3 : 2];
            if( !bk || bk->noises.empty() ) return false;
            const SampleBank::Zone* best = nullptr;
            for( const auto& z : bk->noises )
                if( z.kind == 1 && ( !best || std::abs( z.root - v.note ) < std::abs( best->root - v.note ) ) ) best = &z;
            if( !best ) return false;
            const float d     = getParam( ParamId::Damper );
            const float still = std::clamp( v.curEnv / std::max( v.pkHold, 1e-6f ), 0.f, 1.f ); // how much of the note is left
            v.rData = best->data, v.rLen = best->length, v.rPos = 0.0;
            v.rInc  = std::exp2( (float)( v.note - best->root ) / 12.f ) * bk->sampleRate / fs;
            v.rGain = 3.2f * best->scale * std::pow( d / 0.5f, 1.5f ) * ( 0.45f + 0.55f * still ) * ( 0.6f + 0.4f * v.vel );
            // MPC: Pure plays the recording dry, so its key-up stood out above soft notes' tails. Softer, and
            // more so after a soft note (a light touch lets the key up gently).
            if( v.pure ) v.rGain *= 0.55f * ( 0.35f + 0.65f * v.vel ) / ( 0.6f + 0.4f * v.vel );
            return v.rGain > 1e-4f;
        }

        // Key up on a model with Character: the damper felt and the key coming back up.
        void keyUpCharacter( Voice& v )
        {
            if( !v.hybrid ) return;
            {
                const float d = getParam( ParamId::Damper ), g = 2.f * std::pow( d, 1.5f );
                // the felt lands on the still-swinging tine/reed: a short buzz as it chokes it
                v.dmpTarget = std::min( 1.f, 1.4f * d ) * ( 0.5f + 0.5f * v.vel );
                v.kDmpUp    = 1.f - std::exp( -1.f / ( 0.002f * fs ) );
                v.kDmpDown  = perSample( 0.03f );
                // and the key coming back up: a softer, lower "thock"
                v.thkPhase = 0.f;
                v.thkInc   = 6.2831853f * 125.f / fs;
                v.thkAmp   = g * 0.008f * ( ( v.studio || v.tmodel ) ? 3.2f : 1.f );
                v.kThk     = perSample( 0.012f );
            }
        }

        void strike( Voice& v, int Note, int Velocity, bool Restrike )
        {
            ParamSet p;
            for( int i = 0; i < NumParams; ++i ) p[i] = getParam( i );
            const int   model = paramToModel( p[Model] );
            const bool  reed  = isReedModel( model );
            const float vel   = std::clamp( Velocity / 127.f, 0.f, 1.f );
            const float f0   = mtof( (float)Note );

            if( !Restrike )
            {
                v           = Voice{};
                v.phase     = 0;
                v.bellPhase = 0;
                v.barPhase  = 0.f;
                v.rng       = 0x9E3779B9u ^ (uint32_t)( Note * 7919 + (int)ageCounter );
            }
            // Small strike-to-strike differences, like a player's hand (loudness and brightness only;
            // the pitch is never randomized).
            const float humanA = 1.f + 0.08f * ( rand01( v.rng ) - 0.5f );
            const float humanB = 1.f + 0.08f * ( rand01( v.rng ) - 0.5f );
            // Hammer contact: a soft press pushes the tine/reed into motion over ~2.5 ms (a rounder
            // start), a hard hit in ~0.7 ms (a sharper, more percussive start).
            v.att       = 0.f;
            v.kAtt      = perSample( 0.0025f - 0.0018f * vel );
            v.active    = true;
            v.held      = true;
            v.releasing = false;
            v.sustained = false;
            v.stealing  = false;
            v.rel       = 1.f;
            v.note      = Note;
            v.age       = ++ageCounter;
            v.vel       = vel;

            // Every key of a real instrument is a little different: its tine or reed, pickup
            // distance and hammer felt. These small, fixed per-key quirks (the same every time
            // you play that key) are much of what makes it feel like one physical instrument
            // instead of one perfect sound copied across the keyboard.
            uint32_t    kh       = 0x2545F491u * (uint32_t)( Note + 1 ) ^ ( reed ? 0x9E3779B9u : 0x85EBCA6Bu );
            const float kLevel   = 1.f + 0.12f * ( rand01( kh ) - 0.5f );  // about +-0.5 dB
            const float kDecay   = 1.f + 0.20f * ( rand01( kh ) - 0.5f );  // +-10% ring time
            const float kBell    = 1.f + 0.50f * ( rand01( kh ) - 0.5f );  // chime
            const float kBar     = 0.6f + 0.8f * rand01( kh );             // tone-bar shimmer speed
            v.keyBias            = 0.12f * ( rand01( kh ) - 0.5f );        // pickup alignment
            v.keyDrive           = 1.f + 0.16f * ( rand01( kh ) - 0.5f );  // pickup distance
            const float kBright  = 1.f + 0.10f * ( rand01( kh ) - 0.5f );  // hammer felt

            // Loudness: a real electric piano spans about 35 dB from a whisper to a full hit, so
            // Vel Sens sets the curve from nearly flat (0) to that full range (1). Because the
            // pickup and amp react to how hard the tine/reed swings, soft notes are also purer and
            // hard notes bark more: touch changes the tone, not just the volume.
            const float curve    = std::pow( vel, 0.2f + 1.8f * p[VelSens] );
            const float keyScale = 1.f - 0.3f * std::clamp( ( (float)Note - 60.f ) / 48.f, -0.5f, 1.f );
            v.amp = curve * keyScale * humanA * kLevel;

            // Tine and tone bar ring a hair apart (about 0.8 cents), which gives a slow, natural
            // shimmer. They are placed either side of the true pitch, weighted by loudness, so
            // the note's perceived pitch stays exactly on A=440 tuning.
            const float barDetune = 0.00046f * kBar; // about 0.5 to 1.1 cents
            v.barAmp              = reed ? 0.f : 0.3f;
            const float w         = v.barAmp / ( 1.f + v.barAmp );
            v.inc                 = 6.2831853f * f0 * ( 1.f - w * barDetune ) / fs;
            v.barInc              = 6.2831853f * f0 * ( 1.f + ( 1.f - w ) * barDetune ) / fs;
            v.pickNorm            = 1.f / ( 2.f * std::sin( 0.5f * 6.2831853f * f0 / fs ) );

            // Bell: a short chime two octaves up (tine) or an octave and a fifth up (reed).
            // Whole-number ratios keep it sounding like a key, not a metal bar or a drum.
            const float bellRatio = reed ? 3.f : 4.f;
            v.bellInc             = 6.2831853f * f0 * bellRatio / fs;
            const float bellFade  = std::clamp( ( 0.45f * fs - f0 * bellRatio ) / ( 0.1f * fs ), 0.f, 1.f ); // keep below Nyquist
            v.bellAmp             = p[Bell] * ( reed ? 0.25f : 0.1f ) * ( 0.3f + 0.7f * vel ) * bellFade * kBell; // tines: the pickup lifts it 4x

            // Hard hits also excite the tine's second bending mode (about 6.3x the note, not a
            // harmonic). Through the pickup it mixes with the harmonics into the gritty, slightly
            // "clangy" edge at the front of a hard-played tine. It dies within a few hundredths of a
            // second, so it never becomes a lasting metallic ring.
            {
                // Tine: about 6.2 to 6.3x, as measured on a real tine. Reed: a cantilever with a solder
                // tip mass, 6.3x in the bass, up to 6.8x in the middle, back to 6.3x in the treble.
                const float mid   = 1.f - std::clamp( std::fabs( (float)Note - 56.f ) / 20.f, 0.f, 1.f );
                const float ratio = reed ? 6.3f + 0.5f * mid + 0.1f * ( kBar - 1.f ) : 6.27f + 0.15f * ( kBar - 1.f );
                v.modePhase       = 0.f;
                v.modeInc         = 6.2831853f * f0 * ratio / fs;
                const float fade  = std::clamp( ( 0.42f * fs - f0 * ratio ) / ( 0.1f * fs ), 0.f, 1.f );
                v.modeAmp         = reed ? 0.012f * vel * vel * fade : 0.13f * vel * vel * vel * fade * ( 1.f - 0.5f * std::clamp( ( (float)Note - 60.f ) / 24.f, 0.f, 1.f ) );
                v.kMode           = perSample( reed ? 0.02f : 0.025f + 0.035f * std::clamp( ( 72.f - (float)Note ) / 36.f, 0.f, 1.f ) );
            }

            // Hard hits start slightly sharp and settle within ~0.1 s (real tines do this).
            v.pitchBend  = reed ? 0.f : vel * vel * 0.0015f; // at most ~2.6 cents, gone after the attack
            v.pitchBendK = perSample( 0.035f );

            // Decay, measured against a real Mark I: the ring time falls gently through the low and
            // middle of the keyboard, then much faster in the top two octaves. There is only a small
            // early drop; most of the note is one long, slow ring.
            const float keyDecay = std::pow( 2.f, -( (float)Note - 40.f ) / 44.f )
                                   * std::pow( 2.f, -std::max( 0.f, (float)Note - 76.f ) / 14.f );
            float       slow     = ( 0.8f + p[Decay] * p[Decay] * 10.f ) * keyDecay * kDecay;
            if( reed )
            { // Reeds, measured on a 200A: about 0.26 * e^(0.049 * note) dB per second
              // (C3 ~2.7, C4 ~4.9, C5 ~8.8 dB/s) at the default Decay setting.
                const float dBps = 0.26f * std::exp( 0.049f * (float)Note );
                slow             = 8.686f / dBps * ( 0.8f + p[Decay] * p[Decay] * 10.f ) / 2.825f * kDecay;
            }
            slow      = std::clamp( slow, 0.25f, 16.f );
            v.kSlow   = perSample( slow );
            const float early = reed ? 0.12f : 0.12f + 0.25f * std::clamp( ( (float)Note - 60.f ) / 36.f, 0.f, 1.f );
            v.kFast   = perSample( slow * ( reed ? 0.12f : 0.15f ) );
            v.envSlow = 1.f - early;
            v.envFast = early;
            v.kBar    = perSample( slow * 1.3f );
            v.envBar  = 1.f;

            v.envBell = 1.f;
            v.kBell   = perSample( ( 0.025f + 0.25f * p[Bell] ) * std::pow( 2.f, -( (float)Note - 60.f ) / 30.f ) );

            // Hammer: a soft felt "thock" a little above the note, not a bright click.
            // (Reed: felt on steel, centred near 4x the note, about 3 ms long.)
            v.noise  = reed ? 0.03f * ( 0.1f + vel * vel ) * ( 0.5f + 0.5f * p[Bell] ) : 0.035f * ( 0.15f + vel * vel ) * ( 0.5f + 0.5f * p[Bell] );
            v.kNoise = perSample( reed ? 0.003f : 0.004f );
            const float bpHz = reed ? std::clamp( f0 * 4.f, 200.f, 2000.f ) : std::clamp( f0 * 3.f, 300.f, 2500.f );
            v.bpF   = 2.f * std::sin( 3.14159265f * std::min( bpHz, 0.2f * fs ) / fs );
            v.bpQ   = 0.7f;

            // Tone: 2-pole low-pass. Harder hits are brighter, and every note starts brighter and
            // mellows over its first half second, the way real tines and reeds do.
            // The Filter knob itself is read while the note plays (renderVoice), so turning it
            // changes notes that are already ringing.
            v.cutVel   = 0.5f + 0.5f * vel;
            v.cutKey   = f0 * 2.5f;
            v.cutHuman = humanB * kBright;
            v.cutBoost = 0.4f + 1.4f * vel;
            v.kCut16   = std::pow( perSample( 0.25f ), 16.f );
            v.svfCount = 0;

            // Pickup DC block (~30 Hz).
            v.hpCoef = std::exp( -6.2831853f * 30.f / fs );

            // Stereo position by key.
            const float pan = std::clamp( p[Spread] * 0.7f * ( (float)Note - 60.f ) / 36.f, -1.f, 1.f );
            v.panL = std::cos( ( pan + 1.f ) * 0.78539816f );
            v.panR = std::sin( ( pan + 1.f ) * 0.78539816f );

            v.grand = model == ModelGrand;
            if( v.grand ) setupGrand( v, p, Note, vel, f0, kh );
            const int slot = ( model == ModelStudio || model == ModelTine2 ) ? 0 : ( model == ModelStudioReed || model == ModelReed2 ) ? 1
                           : ( model == ModelTine3 || model == ModelTinePure ) ? 2 : ( model == ModelReed3 || model == ModelReedPure ) ? 3 : -1;
            v.studio = slot >= 0 && banks[(size_t)slot];
            v.pure   = v.studio && isPureModel( model );
            v.gen3   = v.studio && ( isGen3Model( model ) || v.pure ); // Pure shares 3.0's long tail and recorded key-up
            if( v.studio ) setupStudio( v, p, *banks[(size_t)slot], Note, vel );
            // Tine 3.0 / Reed 3.0 without their recordings: the fully modelled tine / reed.
            const bool pureFallback = isPureModel( model ) && !v.studio; // without its recordings: Tine MK1 / Reed Model 2
            v.tmodel = isFullModel( model ) || ( isGen3Model( model ) && !v.studio ) || pureFallback;
            v.rmodel = model == ModelReedModel || ( model == ModelReed3 && !v.studio );
            v.gmodel = model == ModelGrandModel;
            v.t2model = isTineModel2( model ) || pureFallback;
            v.cmodel  = model == ModelClavModel;
            if( hasCharacter( model ) || pureFallback ) setupHybrid( v, p, Note, vel, f0, reed );
            if( v.cmodel ) v.hybrid = false; // the clav has its own controls, no tine pickup or key-up thock
            if( v.tmodel )
            {
                const ModelFeel feel = modelFeel( p, v.rmodel );
                if( v.rmodel ) v.rm.start( Note, vel, fs, feel );
                else if( v.gmodel ) v.gm.start( Note, vel, fs );
                else if( v.t2model ) v.tm2.start( Note, vel, fs, feel, ( model == ModelTineMK1 || model == ModelTinePure ) ? 1 : model == ModelTineMK2 ? 2 : ( model == ModelReedModel2 || model == ModelReedPure ) ? 3 : 0 );
                else if( v.cmodel ) { auto cf = feel; cf.noise = 1.f; cf.bell = cf.bell * cf.bell * cf.bell; v.cm.start( Note, vel, fs, cf, clavControls( p ) ); } // clav: Damper is mute (not noise); Bell gets a wider click range, default unchanged
                else v.tm.start( Note, vel, fs, feel );
                if( !v.gmodel ) v.mGain = modelVelGain( p, v.rmodel, vel );
                v.amp = vel, v.envFast = 0.f, v.envSlow = 1.f; // only for picking which voice to steal
                v.barAmp = 0.f, v.bellAmp = 0.f, v.noise = 0.f;
            }
        }

        // Tine 2.0 / Reed 2.0: the recording (or, without one, the modelled tine/reed) is the core;
        // around it sit modelled parts that a recording can't change on its own:
        // - Voicing: the tine/reed's position against its pickup. Off-centre (up) the pickup folds the
        //   swing into 2nd harmonics, more the harder you play and less as the note dies away: bark
        //   and edge. Centred (down) rounds the upper harmonics off: sweet and pure.
        // - Tine/Reed (Ping): the bright, metallic part of the strike, louder or softer, while the
        //   body of the note stays as it is.
        // - Damper: the key's own "thock", the felt landing on the ringing tine/reed when you let go
        //   (a short buzz as it chokes, then a soft thup) and the sustain pedal's mechanics.
        void setupHybrid( Voice& v, const ParamSet& p, int Note, float vel, float f0, bool reed )
        {
            v.hybrid  = true;
            v.pkHold  = 1e-6f;
            v.vcDrive = 0.3f + 0.9f * vel * vel;
            v.vcBase  = reed ? 0.f : v.gen3 ? pickupBase( kTine3Pickup, Note ) : ( v.tmodel && !v.rmodel && !v.gmodel && !v.t2model ) ? -pickupBase( kTineModelPickup, Note ) : 0.f; // (the fitted model's tines sit on the other side of their pickups; Tine Model 2's pickup is physical: nothing added)
            // A harder hit swings the tine further across the pickup: its 2nd harmonic grows with the
            // swing (soft = sweet, digging in = bark). Measured at a firm touch (velocity ~95), where
            // this factor is the plain drive below. (vcBase is multiplied by vcDrive in character().)
            if( v.vcBase != 0.f ) v.vcBase *= std::pow( std::max( vel, 0.02f ) / 0.748f, 1.4f ) * 0.8f / v.vcDrive;
            if( v.gen3 && v.zone ) v.vcBase *= v.zone->h2Sign;
            v.vcLp    = 0.f;
            v.vcA     = 1.f - std::exp( -6.2831853f * std::clamp( f0 * ( reed ? 1.8f : 1.5f ), 200.f, 4000.f ) / fs );
            v.vcRamp  = 0.f;
            v.kVcRamp = perSample( 0.003f );
            const float pingHz = reed ? std::clamp( f0 * 2.5f, 700.f, 4500.f ) : std::clamp( f0 * 3.5f, 900.f, 6500.f );
            v.pgA   = 1.f - std::exp( -6.2831853f * std::min( pingHz, 0.4f * fs ) / fs );
            v.pgLp  = 0.f, v.pgLp2 = 0.f;
            v.pgEnv = 1.f;
            const float reg = std::clamp( ( (float)Note - 60.f ) / 36.f, -0.6f, 1.f ); // higher keys: a shorter ping
            v.pgK     = perSample( ( reed ? 0.10f : 0.16f ) * ( 1.f - 0.5f * reg ) );
            v.dmpEnv  = 0.f, v.dmpTarget = 0.f;
            v.curEnv  = 0.f;
            v.kCurEnv = perSample( std::max( 0.005f, 2.f / f0 ) );
            // Key going down: a small wooden "thock", a little louder when you hit harder.
            const float g = 2.f * std::pow( p[Damper], 1.5f );
            v.thkPhase = 0.f;
            v.thkInc   = 6.2831853f * ( reed ? 190.f : 165.f ) / fs;
            v.thkAmp   = g * 0.07f * ( ( v.studio || v.tmodel ) ? 3.2f : 1.f ) * ( 0.25f + 0.75f * vel );
            v.kThk     = perSample( 0.007f );
        }

        // Studio: pick the recording for this key and touch.
        // - The nearest recorded key, shifted to this one's pitch.
        // - The recorded touch that matches how hard you played, so soft notes are the real soft
        //   sound and hard notes the real bark. Bark leans the choice toward harder or softer takes.
        // - Vel Sens sets how much loudness follows touch, as in the other models.
        void setupStudio( Voice& v, const ParamSet& p, const SampleBank& b, int Note, float vel )
        {
            // Which take on a recorded key: touch moves from its softest take (lightest touch) to
            // its hardest (full hit), switching halfway between two takes. There is no random
            // choice, so the same touch always gives the same sound. (Two recordings of a note are
            // never in phase with each other, so blending them would hollow the sound out.)
            const float bark = ( p[Bark] - 0.35f ) * 10.f;
            auto pickOn = [&]( int root, int& best, float& softest )
            {
                int lo = -1, hi = -1;
                for( int i = 0; i < (int)b.zones.size(); ++i )
                    if( b.zones[i].root == root ) { if( lo < 0 ) lo = i; hi = i; }
                softest = b.zones[(size_t)lo].db;
                const float range  = std::max( 0.1f, -softest );
                const float pickDb = std::clamp( -range * ( 1.f - vel ) + bark, -range, 0.f );
                best = lo;
                for( int i = lo; i <= hi; ++i )
                    if( std::fabs( b.zones[i].db - pickDb ) < std::fabs( b.zones[best].db - pickDb ) ) best = i;
            };
            // Which key: the nearest recorded one. But if that key has no soft take (a pack can be
            // missing one) and you played softly, a neighbour within a few keys that does have the
            // soft sound is used instead, so a light touch never jumps to a hard, bright take.
            int root = b.roots.front();
            for( int r : b.roots )
                if( std::abs( r - Note ) < std::abs( root - Note ) || ( std::abs( r - Note ) == std::abs( root - Note ) && r > root ) ) root = r;
            int best; float softest;
            pickOn( root, best, softest );
            const float wanted   = std::clamp( -b.typicalRange * ( 1.f - vel ) + bark, -b.typicalRange, 0.f );
            float       shortBy  = softest - wanted; // dB this key can't go as soft as asked
            if( -softest < 0.4f * b.typicalRange && shortBy > 4.f )
            {
                const int near = std::abs( root - Note );
                for( int r : b.roots )
                {
                    const int dist = std::abs( r - Note );
                    if( r == root || dist > 5 ) continue;
                    int bi; float so;
                    pickOn( r, bi, so );
                    const float cost = std::max( 0.f, so - wanted ) + 2.f * (float)( dist - near );
                    if( cost < shortBy ) shortBy = cost, root = r, best = bi;
                }
            }
            // Tine Pure / Reed Pure: the key's takes in recorded order (softest first), switched at
            // fixed touches the way the SK1 organ voice does: up to 60, 92, 115, then the hardest.
            // Bark moves the switch points (up = harder takes sooner).
            if( v.pure )
            {
                int lo = -1, hi = -1;
                for( int i = 0; i < (int)b.zones.size(); ++i )
                    if( b.zones[(size_t)i].root == root ) { if( lo < 0 ) lo = i; hi = i; }
                const float touch = std::clamp( vel * 127.f + ( p[Bark] - 0.35f ) * 60.f, 1.f, 127.f );
                const int   layer = touch <= 60.f ? 0 : touch <= 92.f ? 1 : touch <= 115.f ? 2 : 3;
                best = lo + std::min( layer * ( hi - lo + 1 ) / 4, hi - lo );
            }
            // Tine 3.0 / Reed 3.0: a recording only exists for a few touches per key, so between them
            // the tone is filled in. Your touch is placed between the two recorded touches either side
            // of it, and the harder of the two plays (from a quarter of the way up), darkened by a
            // shelf around its 3rd harmonic to the brightness your touch sits at (measured per take):
            // taking brightness away from a hit sounds like a softer hit, adding it never quite does.
            // Softer than the softest take keeps getting rounder. So every small change in how hard
            // you play is a small change in tone, with no steps.
            float tiltDb = 0.f;
            v.tilt = Biquad{}, v.tilt2 = Biquad{};
            if( v.gen3 && !v.pure )
            {
                int lo = -1, hi = -1;
                for( int i = 0; i < (int)b.zones.size(); ++i )
                    if( b.zones[(size_t)i].root == root ) { if( lo < 0 ) lo = i; hi = i; }
                const float range  = std::max( 0.1f, -b.zones[(size_t)lo].db );
                const float pickDb = std::clamp( -range * ( 1.f - vel ) + bark, -range - 12.f, 0.f );
                float target = b.zones[(size_t)best].bright;
                if( pickDb <= b.zones[(size_t)lo].db )
                    best = lo, target = b.zones[(size_t)lo].bright + 0.5f * ( pickDb - b.zones[(size_t)lo].db );
                else
                    for( int i = lo; i < hi; ++i )
                    {
                        const auto& a = b.zones[(size_t)i];
                        const auto& c = b.zones[(size_t)i + 1];
                        if( pickDb >= a.db && pickDb <= c.db && c.db - a.db > 0.1f )
                        {
                            const float t = ( pickDb - a.db ) / ( c.db - a.db );
                            target = a.bright + t * ( c.bright - a.bright );
                            best   = t > 0.25f ? i + 1 : i;
                            break;
                        }
                    }
                // A shelf moves the measured brightness by only about 60% of its own gain (the 3rd
                // harmonic sits on its slope), hence the 1.6.
                tiltDb = std::clamp( 1.6f * ( target - b.zones[(size_t)best].bright ), -32.f, 8.f );
            }
            const auto& z = b.zones[(size_t)best];
            if( v.gen3 )
            { // two matched shelves: up to 32 dB off the overtones while the fundamental stays
                const float f0 = 440.f * std::exp2( ( (float)Note - 69.f ) / 12.f );
                v.tilt.highShelf( fs, std::clamp( 2.2f * f0, 300.f, 6000.f ), 0.5f * tiltDb );
                v.tilt2.highShelf( fs, std::clamp( 2.2f * f0, 300.f, 6000.f ), 0.5f * tiltDb );
            }
            // How loud: the same curve as the modelled pianos (Vel Sens sets it, about 35 dB from a
            // whisper to a full hit at the default), applied exactly to whichever take plays, so
            // loudness follows touch smoothly even where the take changes.
            const float outAmp = std::pow( std::max( vel, 0.004f ), 0.2f + 1.8f * p[VelSens] ) * 3.2f;

            v.sData = z.data, v.sLen = z.length, v.sPos = 0.0;
            v.zone = &z, v.sRate = b.sampleRate, v.tailState = 0;
            v.f0Stored = 440.f * std::exp2( ( (float)root - 69.f + z.cents * 0.01f ) / 12.f );
            v.sInc  = std::exp2( ( (float)( Note - root ) - z.cents * 0.01f ) / 12.f ) * b.sampleRate / fs;
            v.sGain = std::min( 8.f, outAmp * std::pow( 10.f, -z.db / 20.f ) ) * z.scale;
            if( v.gen3 && tiltDb < 0.f )
            { // darkening takes away some loudness with the overtones: give it back
                const float hf = std::pow( 10.f, z.bright / 10.f );
                v.sGain /= std::sqrt( ( 1.f - hf ) + hf * std::pow( 10.f, 0.06f * tiltDb ) );
            }

            // The recording already holds the hammer, tine, tone bar and pickup: switch the
            // modelled parts off and play it straight away (no added attack ramp).
            v.att = 1.f, v.kAtt = 0.f;
            v.amp       = outAmp;
            // Tine 3.0 / Reed 3.0 keep a modelled Bell on top: a chime two octaves up (tine) or an
            // octave and a fifth up (reed), none at Bell 0. (The recording has no such knob of its
            // own; the older recorded models stay as they were.)
            const bool reed = &b == banks[1].get() || &b == banks[3].get();
            v.bellAmp   = ( v.gen3 && !v.pure ) ? v.bellAmp * ( reed ? 1.f : 3.f ) : 0.f;
            v.barAmp    = 0.f, v.modeAmp = 0.f, v.pitchBend = 0.f;
            v.noise     = 0.f;
            v.envFast   = 0.f, v.envSlow = 1.f;
            // Decay: at 0.6 the recording rings out as played; turning it down damps the note
            // sooner. Tine 3.0 / Reed 3.0: turning it up lets the modelled tail ring longer (the
            // same curve as the other models, up to about 2.5x at the top).
            const float d = std::clamp( p[Decay] / 0.6f, 0.f, 1.f );
            v.kSlow     = d >= 1.f ? 1.f : perSample( 0.3f + 25.f * d * d * d );
            v.tailRate  = p[Decay] > 0.6f ? ( 0.8f + 10.f * 0.36f ) / ( 0.8f + 10.f * p[Decay] * p[Decay] ) : 1.f;
            // While the recording plays, lift it slowly by the part of its own fade that Decay takes
            // away, so the ring is longer from the start and meets the slower tail without a step.
            v.recGain   = 1.f;
            v.recLift   = v.tailRate < 1.f ? std::pow( 10.f, ( 1.f - v.tailRate ) * std::clamp( z.fade[0], 0.3f, 80.f ) / 20.f / fs ) : 1.f;
            // Tone: open by default (a DI recording is already the real tone), darker as Filter goes down.
            v.cutVel    = 4.f, v.cutKey = 2000.f, v.cutBoost = 0.f;
        }

        // Electric grand: a short-scale piano (hammers on real strings) read by pickups under the
        // strings instead of through a soundboard. Built from string physics:
        // - Overtones are stretched (string stiffness): f_k = k f0 sqrt(1 + B k^2). The short bass
        //   strings are stiff, which gives the twangy, slightly metallic low end.
        // - 1, 2 or 3 strings per note, a hair out of tune with each other: the slow beating and
        //   "two-stage" decay of a real piano.
        // - The hammer: harder strikes reach higher overtones (felt gets stiffer when hit hard);
        //   striking 1/8 of the way along leaves the 8th overtone almost silent.
        // - Higher overtones die faster; the whole note rings shorter as you go up.
        // - Pickups at the bridge see the string's force, so the sound is bright and direct.
        void setupGrand( Voice& v, const ParamSet& p, int Note, float vel, float f0, uint32_t kh )
        {
            const float nf      = (float)Note;
            const float B       = 0.00035f * std::exp2( ( nf - 60.f ) / 14.f ) + 0.0006f * std::clamp( ( 48.f - nf ) / 24.f, 0.f, 1.f );
            const float stretch = 1.f / std::sqrt( 1.f + B ); // keeps the fundamental exactly in tune
            const int   strings = Note < 41 ? 1 : Note < 53 ? 2 : 3;
            const float spread  = ( 0.4f + 0.8f * rand01( kh ) ) * 0.000578f; // 0.4 to 1.2 cents, this key's own
            const float fc      = ( 180.f + 2600.f * vel * vel ) * ( 0.6f + 0.8f * p[Bark] ) + 1.2f * f0; // hammer felt
            const float dBps    = 0.3f * std::exp( 0.045f * nf ) * 2.825f / ( 0.8f + p[Decay] * p[Decay] * 10.f );
            const float sigma1  = dBps / 8.686f;
            const float b3      = 1.2e-6f * ( 1.6f - p[Bell] ); // Bell: lets high overtones ring longer
            const float x0      = 0.122f;                          // hammer strike point
            const float norm1   = std::sin( 3.14159265f * x0 );

            v.gN = 0;
            for( int st = 0; st < strings; ++st )
            {
                const float detune = strings == 1 ? 0.f : spread * ( strings == 2 ? ( st == 0 ? -1.f : 1.f ) : (float)( st - 1 ) );
                // Uneven coupling gives the double decay. The longest-ringing string is the centre one, so
                // the pitch you hear settles exactly in tune.
                const float decayMul = strings == 3 ? ( st == 1 ? 0.8f : 1.25f ) : 1.f;
                for( int k = 1; k <= 20 && v.gN < Voice::kGrandOsc; ++k )
                {
                    const float fk = f0 * (float)k * std::sqrt( 1.f + B * (float)( k * k ) ) * stretch * ( 1.f + detune );
                    if( fk > std::min( 0.42f * fs, 12000.f ) ) break;
                    const float rel = fk / fc;
                    const float amp = std::fabs( std::sin( 3.14159265f * (float)k * x0 ) ) / norm1 / std::pow( (float)k, 0.7f ) / ( 1.f + rel * rel * rel ) * ( 1.f + 1.f / ( fc * fc * fc ) * f0 * f0 * f0 ) / (float)strings;
                    if( amp < 1e-4f ) continue;
                    const float sigma = ( sigma1 + b3 * fk * fk ) * decayMul;
                    const float r     = std::exp( -sigma / fs );
                    const float w     = 6.2831853f * fk / fs;
                    const int   i     = v.gN++;
                    v.gC[i]           = 2.f * r * std::cos( w );
                    v.gD[i]           = r * r;
                    v.gY2[i]          = 0.f;
                    v.gY1[i]          = amp * r * std::sin( w );
                }
            }

            // Keep the shared envelopes for level tracking and note-off: one slow stage at the
            // fundamental's decay rate.
            v.envFast = 0.f, v.envSlow = 1.f;
            v.kSlow   = std::exp( -sigma1 / fs );
            v.barAmp = 0.f, v.bellAmp = 0.f, v.modeAmp = 0.f, v.pitchBend = 0.f;

            // Felt hammer thump, a little below the hammer's overtones.
            v.noise  = 0.02f * ( 0.1f + vel * vel );
            v.kNoise = perSample( 0.005f );
            v.bpF    = 2.f * std::sin( 3.14159265f * std::clamp( f0 * 2.f, 150.f, 1500.f ) / fs );
            v.bpQ    = 0.8f;

            // The tone filter sits well above the strings so the grand stays bright and open.
            v.cutKey = f0 * 6.f;
        }

        // Character on one sample of a voice (Tine 2.0 / Reed 2.0 / Tine Model): pickup voicing,
        // the strike's bright part, the damper felt and the key "thock" (returned in Thk).
        float character( Voice& v, float y, float vcAmt, float pingAmt, float& Thk )
        {
            const float a = std::fabs( y );
            if( a > v.pkHold ) v.pkHold = a;
            v.curEnv = std::max( a, v.curEnv * v.kCurEnv );
            v.vcRamp = 1.f - ( 1.f - v.vcRamp ) * v.kVcRamp;
            // (Voicing adds the key's own pickup voicing above centre: none at the centre (clean Mark I), the Mark 8 at 1)
            if( vcAmt > 0.f && v.vcBase == 0.f )
            { // off-centre pickup: adds 2nd harmonic in proportion to how far the tine swings
                const float u = y / v.pkHold;
                y += v.pkHold * vcAmt * v.vcDrive * v.vcRamp * u * u;
            }
            if( v.vcBase != 0.f )
            { // the key's own pickup voicing, folding the tine's swing itself (its fundamental, not the
              // overtones already in the sound, so the low keys don't turn buzzy)
                v.vbLp1 += v.vcA * ( y - v.vbLp1 );
                v.vbLp2 += v.vcA * ( v.vbLp1 - v.vbLp2 );
                // u^2: the 2nd harmonic (bark); a little u^3 as the swing crosses the pole piece's
                // peak: the 3rd harmonic, the edge (about 12 dB under the 2nd, as measured)
                const float u = v.vbLp2 / v.pkHold;
                // Voicing: centre = the clean Mark I (the recording / model as it is), 1 = the Mark 8's bark
                const float g = v.vcBase * std::max( 0.f, vcAmt ) * v.vcDrive * v.vcRamp;
                y += v.pkHold * ( g * u * u - std::fabs( g ) * kPickupH3 * u * u * u ); // (the field falls off: it squeezes)
                // (no level trim: measured on Tine 3.0 Warm, Voicing 0.5 -> 1 stays within 0.1 dB)
            }
            v.vcLp += v.vcA * ( y - v.vcLp );
            if( vcAmt < 0.f ) y += -vcAmt * 0.9f * ( v.vcLp - y ); // centred: rounder, purer
            // the strike's bright part, louder or softer
            v.pgLp += v.pgA * ( y - v.pgLp );
            v.pgLp2 += v.pgA * ( v.pgLp - v.pgLp2 );
            y += pingAmt * v.pgEnv * ( y - v.pgLp2 );
            v.pgEnv *= v.pgK;
            // damper felt on the swinging tine/reed: the swing gets cut short on one side
            if( v.dmpTarget > 1e-4f || v.dmpEnv > 1e-4f )
            {
                v.dmpEnv += ( v.dmpTarget - v.dmpEnv ) * v.kDmpUp;
                v.dmpTarget *= v.kDmpDown;
                const float lim = v.curEnv * ( 1.f - 0.7f * v.dmpEnv );
                if( y > lim ) y = lim + ( y - lim ) * 0.25f;
            }
            if( v.thkAmp > 1e-6f )
            {
                Thk = v.thkAmp * fastSin( v.thkPhase );
                v.thkPhase += v.thkInc;
                if( v.thkPhase >= 6.2831853f ) v.thkPhase -= 6.2831853f;
                v.thkAmp *= v.kThk;
            }
            return y;
        }

        void renderVoice( Voice& v, const ParamSet& p, bool reed, float* outL, float* outR, int n )
        {
            if( v.tmodel ) return renderTineModel( v, p, outL, outR, n );
            // Filter cutoff: ~480 Hz fully down to the top of the range fully up. A little resonance
            // when bright gives the filter an audible "voice".
            const float toneHz = 480.f * std::exp2( p[Tone] * 5.5f );
            const float cutEnd = std::min( 0.4f * fs, ( toneHz * v.cutVel + v.cutKey ) * v.cutHuman );
            v.svfK             = 1.4f - 0.55f * p[Tone];
            const float vcAmt = voicingAmount( p ), pingAmt = pingAmount( p );
            const float ref = 0.8f; // a strong hit's amplitude, used to level the pickups
            // Reed pickup: the reed swings between the fingers of a charged plate, so the
            // capacitance goes as 1 / (1 - y), with y how far the reed swings toward the plate.
            // That is one-sided: it adds mostly 2nd harmonic (H3 about H2 squared), the warm Wurly
            // "bark". How far the reed swings at a medium touch (rSwing) follows the measured
            // H2 level of a 200A across the keyboard: H2 close to the fundamental in the bass,
            // about -11 dB at middle C, -23 dB two octaves up. Harder playing swings further, so
            // bark grows about dB for dB with loudness, with a knee near the top as the reed
            // gets close to the plate. Touch adds to that on purpose: a light touch stays sweet
            // and round, and only digging in brings out the growl.
            const float rMf    = 2.f * std::pow( 10.f, ( -0.48f * (float)v.note + 17.5f ) / 20.f );
            const float rSwing = std::min( 2.5f, rMf * ( 0.7f + 1.2f * p[Bark] ) * ( 0.8f + 0.4f * p[Tone] ) * v.keyDrive / 0.42f
                                         * 0.4f * ( 0.6f + 1.2f * v.vel * v.vel ) ); // soft: nearly clean; dig in: bark

            // Tine pickup, after the physics of the real one: the magnetic field seen by the coil
            // peaks where the tine tip lines up with the pole piece and falls off either side,
            // roughly 1 / (1 + u^2) with u the tip's position. The tip rests a little off-centre
            // (tBias). A soft note swings on one smooth flank: round and pure. A hard note swings
            // across the peak, so the fundamental folds into the 2nd and 3rd harmonics: the real
            // "bark", strongest at the strike and relaxing back to a round tone as the note
            // decays. Calibrated against recordings of a Mark I.
            const float tReg  = std::clamp( ( (float)v.note - 55.f ) / 40.f, 0.f, 1.f ); // upper keys: tines sit further from the pickup
            const float tD    = ( 1.8f + 2.2f * p[Bark] ) * ( 1.f - 0.65f * tReg ) * ( 0.8f + 0.4f * p[Tone] ) * v.keyDrive;
            const float tBias = 0.85f - 0.15f * p[Bark] + v.keyBias;
            const float tPhi0 = 1.f / ( 1.f + tBias * tBias );
            float       tNorm = 1.f;
            if( !reed )
            {
                const float lo = tBias - ref * tD, hi = tBias + ref * tD;
                const float pMax = lo < 0.f ? 1.f : 1.f / ( 1.f + lo * lo );
                const float pMin = 1.f / ( 1.f + std::max( lo * lo, hi * hi ) );
                tNorm = 0.55f * 2.f * ref / std::max( 1e-3f, pMax - pMin );
            }

            for( int i = 0; i < n; ++i )
            {
                const float bend = 1.f + v.pitchBend;
                v.pitchBend *= v.pitchBendK;

                const float fund = ( v.envFast + v.envSlow ) * fastSin( v.phase );
                const float bell = v.bellAmp * v.envBell * fastSin( v.bellPhase ) + v.modeAmp * fastSin( v.modePhase );
                v.modePhase += v.modeInc;
                if( v.modePhase >= 6.2831853f ) v.modePhase -= 6.2831853f;
                v.modeAmp *= v.kMode;
                const float bar  = v.barAmp * v.envBar * 0.45f * fastSin( v.barPhase );
                v.phase += v.inc * bend;
                v.bellPhase += v.bellInc * bend;
                v.barPhase += v.barInc * bend;
                if( v.phase >= 6.2831853f ) v.phase -= 6.2831853f;
                if( v.bellPhase >= 6.2831853f ) v.bellPhase -= 6.2831853f;
                if( v.barPhase >= 6.2831853f ) v.barPhase -= 6.2831853f;

                v.envFast *= v.kFast;
                v.envSlow *= v.kSlow;
                v.envBell *= v.kBell;
                v.envBar *= v.kBar;

                v.att         = 1.f - ( 1.f - v.att ) * v.kAtt;
                const float x = v.att * v.amp * ( fund + bar + bell ) / ( 1.f + 0.45f * v.barAmp );

                float y, relNoise = 0.f;
                if( v.studio )
                {
                    auto play = []( const int16_t* d, uint32_t len, double& pos, float inc ) -> float
                    {
                        const uint32_t i0 = (uint32_t)pos;
                        if( !d || i0 + 2 >= len ) return 0.f;
                        // 4-point cubic (Hermite) between the recorded samples
                        const float fr = (float)( pos - (double)i0 );
                        const float xm = i0 ? d[i0 - 1] : d[0], x0 = d[i0], x1 = d[i0 + 1], x2 = d[i0 + 2];
                        const float c1 = 0.5f * ( x1 - xm ), c2 = xm - 2.5f * x0 + 2.f * x1 - 0.5f * x2, c3 = 0.5f * ( x2 - xm ) + 1.5f * ( x0 - x1 );
                        pos += (double)inc;
                        return ( ( ( c3 * fr + c2 ) * fr + c1 ) * fr + x0 ) * ( 1.f / 32768.f );
                    };
                    if( v.gen3 )
                    {
                        if( v.tailState == 0 && v.sPos >= (double)v.sLen - kTailXfade * v.sRate ) startTail( v );
                        float rec = 0.f, tail = 0.f;
                        if( v.tailState < 2 ) rec = play( v.sData, v.sLen, v.sPos, v.sInc * bend ) * v.recGain;
                        if( v.tailState == 0 ) v.recGain *= v.recLift;
                        if( v.tailState > 0 )
                        {
                            for( int h = 0; h < 3; ++h )
                            { // rotate each harmonic's phasor one sample on, and let it fade
                                const float c = v.tC[h] * v.tCos[h] - v.tS[h] * v.tSin[h];
                                v.tS[h]       = ( v.tC[h] * v.tSin[h] + v.tS[h] * v.tCos[h] ) * v.tDec[h];
                                v.tC[h]       = c * v.tDec[h];
                                tail += v.tC[h];
                            }
                            if( v.tailState == 1 )
                            {
                                v.tailX += v.tailXStep;
                                if( v.tailX >= 1.f ) v.tailX = 1.f, v.tailState = 2;
                            }
                            rec = rec + v.tailX * ( tail - rec ); // the two are in phase: a straight cross-fade
                            if( v.tailState == 2 && std::fabs( v.tC[0] ) + std::fabs( v.tS[0] ) + std::fabs( v.tC[1] ) + std::fabs( v.tS[1] ) < 2e-5f )
                                v.envSlow = 0.f, v.amp = 0.f; // rung out
                        }
                        y = v.tilt2.process( v.tilt.process( rec * v.sGain * v.envSlow ) );
                        if( v.bellAmp > 0.f ) y += v.amp * v.bellAmp * v.envBell * fastSin( v.bellPhase );
                    }
                    else
                    {
                        y = play( v.sData, v.sLen, v.sPos, v.sInc * bend ) * v.sGain * v.envSlow;
                        if( (uint32_t)v.sPos + 2 >= v.sLen ) v.envSlow = 0.f, v.amp = 0.f; // the recording has ended
                    }
                    if( v.rData ) relNoise = play( v.rData, v.rLen, v.rPos, v.rInc ) * v.rGain;
                }
                else if( v.grand )
                {
                    float g = 0.f;
                    for( int k = 0; k < v.gN; ++k )
                    {
                        const float y0 = v.gC[k] * v.gY1[k] - v.gD[k] * v.gY2[k];
                        v.gY2[k]       = v.gY1[k];
                        v.gY1[k]       = y0;
                        g += y0;
                    }
                    y = g * v.att * v.amp * 0.65f;
                }
                else if( reed )
                {
                    float u = x * rSwing;
                    if( u > 0.f ) u = 0.88f * fastTanh( u / 0.88f ); // the reed can't reach the plate
                    else u = 0.6f * fastTanh( u / 0.6f );             // swinging out of the plate's finger band: the pickup stops seeing it
                    y = u / ( 1.f - u ) / rSwing;
                }
                else
                {
                    const float u = tBias + x * tD;
                    y             = ( tPhi0 - 1.f / ( 1.f + u * u ) ) * tNorm;
                }

                // A magnetic pickup outputs the *rate of change* of the field, which lifts each
                // harmonic by its number (2nd x2, 3rd x3). Scaled so the fundamental keeps its level.
                // This is a big part of the classic tine "speak". Reed pickups are capacitive: no lift.
                if( !reed && !v.grand && !v.studio )
                {
                    const float d = ( y - v.pickPrev ) * v.pickNorm;
                    v.pickPrev    = y;
                    y             = d;
                }

                float thk = 0.f;
                if( v.hybrid ) y = character( v, y, vcAmt, pingAmt, thk );

                // DC block, then tone (cutoff glides down every 16 samples).
                const float hp = y - v.hpX + v.hpCoef * v.hpY;
                v.hpX          = y;
                v.hpY          = hp;
                if( v.svfCount-- <= 0 )
                {
                    v.svfCount = 15;
                    v.cutBoost *= v.kCut16;
                    v.cutNow   = std::min( 0.4f * fs, cutEnd * ( 1.f + v.cutBoost ) );
                    v.svfG     = std::tan( 3.14159265f * v.cutNow / fs );
                }
                // Topology-preserving state variable filter, low-pass output.
                const float a1 = 1.f / ( 1.f + v.svfG * ( v.svfG + v.svfK ) );
                const float v3 = hp - v.svf2;
                const float v1 = a1 * v.svf1 + v.svfG * a1 * v3;
                const float v2 = v.svf2 + v.svfG * v1;
                v.svf1         = 2.f * v1 - v.svf1;
                v.svf2         = 2.f * v2 - v.svf2;
                const float lp = v2;

                // Hammer noise.
                v.rng          = v.rng * 1664525u + 1013904223u;
                const float wn = ( (float)( v.rng >> 9 ) * ( 1.f / 4194304.f ) - 1.f ) * v.noise;
                v.noise *= v.kNoise;
                v.bpLow += v.bpF * v.bpBand;
                const float high = wn - v.bpLow - v.bpQ * v.bpBand;
                v.bpBand += v.bpF * high;

                float s = ( lp + v.bpBand ) * v.rel + thk + relNoise;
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
            const float level = v.amp * ( v.envFast + v.envSlow + v.barAmp * v.envBar + v.bellAmp * v.envBell ) * v.rel;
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
            else if( level < 0.00003f && v.noise < 0.00001f && v.thkAmp < 0.00001f && !( v.rData && (uint32_t)v.rPos + 2 < v.rLen ) )
                v.active = false;
        }

        // The recorded-tine voicing of the speaker: Studio, and Tine 2.0 when it plays the recording.
        bool usesStudioCab( int M ) const { return ( ( M == ModelStudio || M == ModelTine2 ) && banks[0] ) || M == ModelTineModel || ( isTineModel2( M ) && M != ModelReedModel2 ) || M == ModelTine3; }

        // Sustain pedal mechanics (Tine 2.0 / Reed 2.0, set by Damper): pressing lifts the whole
        // damper rail off the tines/reeds, a soft wooden knock and a faint, airy rush of felt;
        // letting go drops it back, a slightly firmer knock.
        struct Pedal
        {
            bool     active{ false };
            float    phase{ 0 }, inc{ 0 }, amp{ 0 }, k{ 1 };       // the knock: a low, damped thud
            float    noise{ 0 }, kNoise{ 1 }, bpLow{ 0 }, bpBand{ 0 }, bpF{ 0 };
            uint32_t rng{ 12345 };
        } pedal;

        void pedalSound( bool Down )
        {
            const int model = paramToModel( getParam( Model ) );
            if( !hasCharacter( model ) ) return;
            const float d = getParam( Damper );
            const float g = 2.f * std::pow( d, 1.5f );
            if( g < 1e-4f ) return;
            const bool rec = isFullModel( model ) || isGen3Model( model ) || banks[isReedModel( model ) ? 1 : 0] != nullptr;
            pedal.active = true;
            pedal.phase  = 0.f;
            pedal.inc    = 6.2831853f * ( Down ? 70.f : 85.f ) / fs;
            pedal.amp    = g * ( rec ? 0.09f : 0.05f ) * ( Down ? 0.8f : 1.f );
            pedal.k      = perSample( Down ? 0.045f : 0.035f );
            pedal.noise  = g * ( rec ? 0.02f : 0.012f ) * ( Down ? 1.f : 0.6f );
            pedal.kNoise = perSample( Down ? 0.09f : 0.04f );
            pedal.bpF    = 2.f * std::sin( 3.14159265f * 650.f / fs );
        }

        void renderPedal( float* L, float* R, int n )
        {
            for( int i = 0; i < n; ++i )
            {
                const float thud = pedal.amp * fastSin( pedal.phase );
                pedal.phase += pedal.inc;
                if( pedal.phase >= 6.2831853f ) pedal.phase -= 6.2831853f;
                pedal.amp *= pedal.k;
                pedal.rng      = pedal.rng * 1664525u + 1013904223u;
                const float wn = ( (float)( pedal.rng >> 9 ) * ( 1.f / 4194304.f ) - 1.f ) * pedal.noise;
                pedal.noise *= pedal.kNoise;
                pedal.bpLow += pedal.bpF * pedal.bpBand;
                const float high = wn - pedal.bpLow - 1.6f * pedal.bpBand;
                pedal.bpBand += pedal.bpF * high;
                const float s = thud + pedal.bpBand;
                L[i] += s, R[i] += s;
            }
            if( pedal.amp < 1e-6f && pedal.noise < 1e-6f ) pedal.active = false;
        }

        // Tine / Reed / Grand Model voice: the model renders the note; the engine adds pan, quick fades
        // (same-key restrike, voice stealing) and the usual amp, cabinet and effects afterwards.
        // Tine Model / Reed Model: the knobs that shape the note itself. Each one is measured from
        // where the model's own factory preset sets it ("Tine Model", "Reed Model"): there the model
        // plays exactly as fitted to the real instrument, and turning a knob moves away from that.
        struct ModelNeutral { float bark, decay, bell, velSens, release; };
        static constexpr ModelNeutral kTineNeutral{ 0.35f, 0.55f, 0.35f, 0.70f, 0.30f };
        static constexpr ModelNeutral kReedNeutral{ 0.45f, 0.45f, 0.25f, 0.70f, 0.25f };
        // The clav's switches from the panel: Voicing = pickup, Tine (Ping) = tip, Damper = mute,
        // Warmth = tone (turned round: up is softer).
        static ClavControls clavControls( const ParamSet& p )
        {
            ClavControls c;
            c.pickup = p[Voicing], c.tip = p[Ping], c.mute = p[Damper], c.tone = 1.f - p[Warmth];
            return c;
        }
        static ModelFeel modelFeel( const ParamSet& p, bool Reed )
        {
            const ModelNeutral& n = Reed ? kReedNeutral : kTineNeutral;
            ModelFeel f;
            // Bark: about 0.55x (sweet) to 3x (snarl) the swing into the pickup
            f.drive = std::exp2( 2.f * ( p[Bark] - n.bark ) );
            // Decay: the same curve as the other models (ring time ~ 0.8 + 10 Decay^2)
            auto ring = []( float d ) { return 0.8f + 10.f * d * d; };
            f.decay = ring( n.decay ) / ring( p[Decay] );
            // Release: the same curve as the other models (damper time ~ 0.03 + 0.9 Release^2)
            auto damp = []( float r ) { return 0.03f + 0.9f * r * r; };
            f.release = damp( p[Release] ) / damp( n.release );
            // Bell: below the preset's setting it fades the fitted strike "clang" out (none at 0);
            // above it the clang grows (up to 3x) and a chime rings in on top, as on the other models.
            f.bell = std::min( 3.f, std::pow( p[Bell] / n.bell, 1.5f ) );
            f.chime = std::max( 0.f, p[Bell] - n.bell ) / ( 1.f - n.bell );
            f.chimeTime = 0.025f + 0.25f * p[Bell];
            // Damper: silent at 0, natural at 0.5, about 2.8x at 1 (as on the hybrids)
            f.noise = std::pow( p[Damper] / 0.5f, 1.5f );
            return f;
        }
        // Vel Sens on a full model: the model's own touch (fitted swing and tone per velocity) stays;
        // loudness is bent toward the same curve the other models use (vel ^ (0.2 + 1.8 Vel Sens)).
        static float modelVelGain( const ParamSet& p, bool Reed, float vel )
        {
            const ModelNeutral& n = Reed ? kReedNeutral : kTineNeutral;
            if( p[VelSens] == n.velSens ) return 1.f;
            return std::min( 8.f, std::pow( std::max( vel, 0.02f ), 1.8f * ( p[VelSens] - n.velSens ) ) );
        }
    public:
        // The tine pickup's own voicing, key by key (C2, C3, C4, C5, C6, C7; in between: straight
        // lines). Real tine pianos (a Mark 8 and two Mark IIs, measured note by note) have far more
        // 2nd harmonic through the middle and top of the keyboard than the recordings and fits the
        // Tine 3.0 / Tine Model start from: this puts it back, under the Voicing knob (0.5 = this).
        static inline float kTine3Pickup[6]     = { 0.f, 4.0f, 5.4f, 4.25f, 1.5f, 1.45f };
        static inline float kTineModelPickup[6] = { 0.f, 0.5f, 1.55f, 2.34f, 1.19f, 0.70f };
        static inline float kPickupH3           = 1.0f;
        static float pickupBase( const float* T, int Note )
        {
            const float x = std::clamp( ( (float)Note - 36.f ) / 12.f, 0.f, 5.f );
            const int   i = std::min( 4, (int)x );
            return T[i] + ( x - (float)i ) * ( T[i + 1] - T[i] );
        }
    private:
        static float voicingAmount( const ParamSet& p ) { return ( p[Voicing] - 0.5f ) * 2.f; } // -1 round .. +1 barky
        static float pingAmount( const ParamSet& p )
        { // -1 (none) .. +2.2 (about +10 dB)
            return p[Ping] < 0.5f ? ( p[Ping] - 0.5f ) * 2.f : ( p[Ping] - 0.5f ) * 4.4f;
        }

        void renderTineModel( Voice& v, const ParamSet& p, float* outL, float* outR, int n )
        {
            float tl[kChunk], tr[kChunk];
            std::memset( tl, 0, sizeof( float ) * n ), std::memset( tr, 0, sizeof( float ) * n );
            if( v.rmodel ) v.rm.render( tl, tr, n );
            else if( v.gmodel ) v.gm.render( tl, tr, n );
            else if( v.t2model ) v.tm2.render( tl, tr, n );
            else if( v.cmodel ) v.cm.render( tl, tr, n );
            else v.tm.render( tl, tr, n );
            const float gain = ( v.rmodel ? kReedModelGain : v.gmodel ? kGrandModelGain : v.cmodel ? kClavModelGain : kTineModelGain ) * v.mGain;
            const float vcAmt = voicingAmount( p ), pingAmt = pingAmount( p );
            for( int i = 0; i < n; ++i )
            {
                float thk = 0.f;
                float y   = tl[i] * gain;
                if( v.hybrid ) y = character( v, y, vcAmt, pingAmt, thk );
                float s = y * v.rel + thk;
                float d = v.t2model ? ( tr[i] - tl[i] ) * gain * v.rel : 0.f; // Tine Model 2's own stereo (its voicings' upper band)
                if( v.kRel < 1.f ) v.rel *= v.kRel;
                if( v.stealing ) s *= v.stealGain, d *= v.stealGain, v.stealGain *= v.kSteal;
                outL[i] += s * v.panL;
                outR[i] += ( s + d ) * v.panR;
            }
            if( v.stealing && v.stealGain < 0.001f )
            {
                const int note = v.pendingNote, vel = v.pendingVel;
                v.active       = false;
                if( vel > 0 ) strike( v, note, vel, false );
                else if( vel < 0 )
                {
                    strike( v, note, -vel, false );
                    releaseVoice( v );
                }
            }
            else if( ( !( v.rmodel ? v.rm.isActive() : v.gmodel ? v.gm.isActive() : v.t2model ? v.tm2.isActive() : v.cmodel ? v.cm.isActive() : v.tm.isActive() ) || v.rel < 1e-4f ) && v.thkAmp < 0.00001f )
                v.active = false;
        }
        // The model's output is at the recording's own (DI) level; this matches Studio's loudness.
        static constexpr float kTineModelGain = 3.2f;
        static constexpr float kReedModelGain = 3.4f; // about Studio Reed's loudness
        static constexpr float kClavModelGain = 44.f; // about Tine Model's loudness at the same settings (measured, vel 90, 0.1-0.5 s)
        static constexpr float kGrandModelGain = 10.f; // about Electric Grand's loudness (the model is at the quiet piezo DI level)

        static constexpr int kChunk = 256;

        std::array<std::atomic<float>, NumParams> params{};
        std::atomic<float>                        modWheel{ 0.f };
        std::atomic<int>                          voiceLimit{ kMaxVoices };

        std::array<Voice, kMaxVoices> voices{};
        std::array<std::unique_ptr<SampleBank>, kBankSlots> banks;
        uint64_t                      ageCounter{ 0 };
        bool                          sustainDown{ false };

        float fs{ 48000.f };
        float tremPhase{ 0 };
        float trDepthSmoothed{ 0 }, levelSmoothed{ 0 }, roomSmoothed{ 0.5f };
        float drvL{ 0 }, drvR{ 0 }; // drive low-pass state
        float compEnv{ 0 };         // glue compressor level

        static constexpr int kRoomLen = 4096, kRoomTaps = 6; // ~85 ms at 48 kHz
        float                roomBufL[kRoomLen]{}, roomBufR[kRoomLen]{};
        int                  roomPos{ 0 };
        int                  roomTapL[kRoomTaps]{}, roomTapR[kRoomTaps]{};
        float                roomGain[kRoomTaps]{};
        float                roomLp{ 0 }, roomLpL{ 0 }, roomLpR{ 0 };
        float trGl{ 1 }, trGr{ 1 }; // opto tremolo cell state
        Biquad trebleL, trebleR;    // Filter's treble shelf
        float  trebleTone{ -1 };
        Tube   tubeL, tubeR;
        obz::TubeAmp tube3; // Tine 3.0 / Reed 3.0: the OpenBeatz tube amp
        float  ampL[kChunk]{}, ampR[kChunk]{}, trL[kChunk]{}, trR[kChunk]{};
        Biquad eqLowL, eqLowR, eqMidL, eqMidR, eqHighL, eqHighR; // 3-band EQ
        float  eqSet[3]{ -1, -1, -1 };
        Cabinet cabL, cabR;
        bool    cabReed{ false }, cabStudio{ false };
        bool    tonePure{ false }; // Filter's shelf is set for a Pure model
        int     cabMk{ 0 }; // Tine MK1 / MK2 speaker voicing (0 = none)
        static int mkCab( int M ) { return M == ModelTineMK1 ? 1 : M == ModelTineMK2 ? 2 : 0; }
    public:
        static inline float kMkTube[3] = { 0.f, 1.2f, 1.2f }, kMkBias[3] = { 0.f, 0.1f, 0.1f }; // Tine MK1 / MK2: the amp's resting drive and bias
    private:
        Biquad  preL, preR, postL, postR, postHiL, postHiR; // Warmth: around the tube (hybrids only)
        float   warmSet{ -1 };

        static constexpr int kChorusLen = 4096; // power of two, ~85 ms at 48 kHz
        float                chBufL[kChorusLen]{}, chBufR[kChorusLen]{};
        int                  chPos{ 0 };
        float                chPhase{ 0 }, chorusSmoothed{ 0 };
        float                chLp{ 1 }, chLpL{ 0 }, chLpR{ 0 };

        float readDelay( const float* Buf, int Pos, float Delay ) const
        {
            float rp = (float)Pos - Delay;
            while( rp < 0 ) rp += (float)kChorusLen;
            const int   i0 = (int)rp;
            const float fr = rp - (float)i0;
            const float a = Buf[i0 & ( kChorusLen - 1 )], b = Buf[( i0 + 1 ) & ( kChorusLen - 1 )];
            return a + ( b - a ) * fr;
        }
        float mixL[kChunk]{}, mixR[kChunk]{};

        std::atomic_flag        queueLock = ATOMIC_FLAG_INIT;
        std::array<Event, 256> queue{};
        int                     queueStart{ 0 }, queueCount{ 0 };
    };

} // namespace openbeat::epiano
