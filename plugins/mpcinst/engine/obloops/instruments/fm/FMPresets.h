// OpenBeatz FM factory sounds: original patches made for neosoul, R&B, hip hop and lofi.
// Each preset is a 6-operator patch (exportable as .syx) plus the OpenBeatz knob settings.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "obloops/instruments/fm/FMEngine.h"

#include <initializer_list>
#include <vector>

namespace openbeat::fm
{

struct Preset
{
    std::string name;
    Patch       patch;
    Macros      macros;
    int         voiceMode = Poly;
};

namespace build
{
    struct Env { int r1, r2, r3, r4, l1, l2, l3, l4; };

    // An operator: frequency (ratio coarse/fine or fixed), detune, output level, envelope,
    // velocity sensitivity, rate scaling.
    inline Operator op( int coarse, int fine, int detune, int level, Env e, int vel = 0, int rateScale = 0 )
    {
        Operator o;
        o.coarse = (uint8_t)coarse; o.fine = (uint8_t)fine; o.detune = (uint8_t)( 7 + detune );
        o.outputLevel = (uint8_t)level;
        o.rate[0] = (uint8_t)e.r1; o.rate[1] = (uint8_t)e.r2; o.rate[2] = (uint8_t)e.r3; o.rate[3] = (uint8_t)e.r4;
        o.level[0] = (uint8_t)e.l1; o.level[1] = (uint8_t)e.l2; o.level[2] = (uint8_t)e.l3; o.level[3] = (uint8_t)e.l4;
        o.velSens = (uint8_t)vel; o.rateScaling = (uint8_t)rateScale;
        return o;
    }
    inline Operator off() { return op( 1, 0, 0, 0, { 99, 99, 99, 99, 99, 99, 99, 0 } ); }

    // Quieter toward the top of the keyboard (keeps bright modulators from turning harsh up high).
    inline Operator tameHigh( Operator o, int depth, int breakPoint = 48 )
    {
        o.breakPoint = (uint8_t)breakPoint; o.rightDepth = (uint8_t)depth; o.rightCurve = 1; // -EXP
        return o;
    }
    inline Operator tameLow( Operator o, int depth, int breakPoint = 27 )
    {
        o.breakPoint = (uint8_t)breakPoint; o.leftDepth = (uint8_t)depth; o.leftCurve = 1;
        return o;
    }
    inline Operator ampMod( Operator o, int sens ) { o.ampModSens = (uint8_t)sens; return o; }

    inline Patch patch( const char* shortName, int alg, int fb, std::initializer_list<Operator> ops )
    {
        Patch p;
        p.setName( shortName );
        p.algorithm = (uint8_t)( alg - 1 );
        p.feedback  = (uint8_t)fb;
        int i = 0;
        for( const auto& o : ops ) p.op[i++] = o; // listed as operator 1, 2, ... 6
        return p;
    }

    inline Patch lfo( Patch p, int speed, int delay, int pitchDepth, int ampDepth, int wave = 4, int pms = 3, bool sync = false )
    {
        p.lfoSpeed = (uint8_t)speed; p.lfoDelay = (uint8_t)delay; p.lfoPitchDepth = (uint8_t)pitchDepth;
        p.lfoAmpDepth = (uint8_t)ampDepth; p.lfoWave = (uint8_t)wave; p.pitchModSens = (uint8_t)pms; p.lfoSync = sync ? 1 : 0;
        return p;
    }

    inline Patch pitchEnv( Patch p, Env e )
    {
        p.pitchRate[0] = (uint8_t)e.r1; p.pitchRate[1] = (uint8_t)e.r2; p.pitchRate[2] = (uint8_t)e.r3; p.pitchRate[3] = (uint8_t)e.r4;
        p.pitchLevel[0] = (uint8_t)e.l1; p.pitchLevel[1] = (uint8_t)e.l2; p.pitchLevel[2] = (uint8_t)e.l3; p.pitchLevel[3] = (uint8_t)e.l4;
        return p;
    }

    // Knob settings: tone, attack, decay, release, vel sens, warmth, chorus, vintage, wobble, spread, glide, level.
    inline Macros knobs( std::initializer_list<std::pair<int, float>> changes )
    {
        Macros m = neutralMacros();
        for( auto& c : changes ) m[(size_t)c.first] = c.second;
        return m;
    }
}

inline const std::vector<Preset>& factoryPresets()
{
    using namespace build;
    static const std::vector<Preset> list = [] {
        std::vector<Preset> v;

        // ---- Keys ---------------------------------------------------------------------------
        // Three tine/body pairs (algorithm 5): op2 is the bright "tine" (ratio 14) that comes in
        // with harder playing, ops 4 and 6 give the warm bark, three carriers slightly detuned.
        const Patch glass = patch( "GLASS KEYS", 5, 3, {
            op( 1, 0, 0, 98, { 96, 24, 21, 66, 99, 85, 0, 0 }, 2, 3 ),
            tameHigh( op( 14, 0, 0, 64, { 95, 50, 34, 75, 99, 55, 0, 0 }, 7, 4 ), 40, 50 ),
            op( 1, 0, 2, 94, { 95, 22, 20, 66, 99, 87, 0, 0 }, 3, 3 ),
            tameHigh( op( 1, 0, 0, 73, { 95, 36, 28, 70, 99, 72, 0, 0 }, 6, 3 ), 30, 55 ),
            op( 1, 0, -2, 88, { 95, 23, 20, 66, 99, 86, 0, 0 }, 2, 3 ),
            op( 1, 0, 0, 60, { 95, 40, 30, 70, 99, 60, 0, 0 }, 5, 3 ) } );
        v.push_back( { "Glass Keys", glass, knobs( { { Level, 0.47f }, { Chorus, 0.3f }, { Spread, 0.4f } } ) } );

        Patch velvet = patch( "VELVET KEY", 5, 2, {
            op( 1, 0, 0, 98, { 90, 22, 20, 62, 99, 87, 0, 0 }, 3, 3 ),
            tameHigh( op( 14, 0, 0, 50, { 95, 52, 36, 75, 99, 50, 0, 0 }, 7, 4 ), 50, 50 ),
            op( 1, 0, 3, 92, { 90, 21, 19, 62, 99, 88, 0, 0 }, 3, 3 ),
            tameHigh( op( 1, 0, 0, 66, { 92, 34, 28, 66, 99, 74, 0, 0 }, 7, 3 ), 35, 55 ),
            op( 1, 0, -3, 86, { 90, 22, 19, 62, 99, 87, 0, 0 }, 3, 3 ),
            op( 1, 0, 0, 54, { 92, 40, 30, 66, 99, 62, 0, 0 }, 6, 3 ) } );
        v.push_back( { "Velvet Keys", velvet, knobs( { { Level, 0.50f }, { Chorus, 0.45f }, { Warmth, 0.25f }, { VelSens, 0.6f }, { Spread, 0.5f } } ) } );

        Patch dusty = glass;
        dusty.setName( "DUSTY KEYS" );
        v.push_back( { "Dusty Keys", dusty, knobs( { { Level, 0.46f }, { Tone, 0.42f }, { Warmth, 0.45f }, { Chorus, 0.25f }, { Vintage, 0.6f },
                                                      { Wobble, 0.45f }, { Spread, 0.3f } } ) } );

        // 90s ballad keys: the glass keys plus a quiet chime two octaves up.
        Patch ballad = patch( "BALLAD KEY", 5, 4, {
            op( 1, 0, 0, 98, { 96, 24, 21, 66, 99, 85, 0, 0 }, 2, 3 ),
            tameHigh( op( 14, 0, 0, 70, { 95, 46, 32, 75, 99, 55, 0, 0 }, 7, 4 ), 40, 50 ),
            op( 1, 0, 2, 94, { 95, 22, 20, 66, 99, 87, 0, 0 }, 3, 3 ),
            tameHigh( op( 1, 0, 0, 72, { 95, 36, 28, 70, 99, 72, 0, 0 }, 6, 3 ), 30, 55 ),
            tameHigh( op( 4, 0, 1, 72, { 95, 38, 30, 66, 99, 50, 0, 0 }, 5, 4 ), 30, 60 ),
            op( 1, 0, 0, 52, { 95, 50, 34, 70, 99, 40, 0, 0 }, 4, 3 ) } );
        v.push_back( { "Ballad Shimmer", ballad, knobs( { { Level, 0.50f }, { Chorus, 0.45f }, { Spread, 0.6f } } ) } );

        // Funky clav-style pluck: bright, fast, chops off when you let go.
        Patch clav = patch( "FUNK CLAV", 5, 0, {
            op( 1, 0, 0, 97, { 99, 45, 35, 80, 99, 80, 0, 0 }, 3, 3 ),
            op( 1, 0, 0, 82, { 99, 52, 40, 80, 99, 70, 0, 0 }, 5, 3 ),
            op( 3, 0, 1, 82, { 99, 50, 38, 80, 99, 70, 0, 0 }, 3, 3 ),
            op( 1, 0, 0, 70, { 99, 55, 40, 80, 99, 60, 0, 0 }, 5, 3 ),
            off(), off() } );
        v.push_back( { "Funk Clav", clav, knobs( { { Level, 0.76f }, { Chorus, 0.1f }, { Spread, 0.2f } } ) } );

        // Drawbar-style organ: six sine partials, organ on/off envelope, slow chorus for a rotating feel.
        Patch organ = patch( "DRAWBARS", 32, 0, {
            op( 0, 0, 0, 86, { 99, 80, 99, 80, 99, 99, 99, 0 } ),
            op( 1, 0, 1, 95, { 99, 80, 99, 80, 99, 99, 99, 0 } ),
            op( 1, 50, 0, 80, { 99, 80, 99, 80, 99, 99, 99, 0 } ),
            op( 2, 0, -1, 86, { 99, 80, 99, 80, 99, 99, 99, 0 } ),
            op( 3, 0, 0, 70, { 99, 80, 99, 80, 99, 99, 99, 0 } ),
            op( 4, 0, 1, 76, { 99, 80, 99, 80, 99, 99, 99, 0 } ) } );
        organ = lfo( organ, 40, 0, 4, 0, 4, 2 );
        v.push_back( { "Drawbar Organ", organ, knobs( { { Level, 0.43f }, { Chorus, 0.55f }, { Spread, 0.3f }, { VelSens, 0.f } } ) } );

        // ---- Bass ---------------------------------------------------------------------------
        Patch sub = patch( "SOLID SUB", 1, 0, {
            op( 1, 0, 0, 90, { 99, 40, 30, 62, 99, 86, 80, 0 }, 2 ),
            op( 1, 0, 0, 72, { 99, 55, 40, 62, 99, 50, 32, 0 }, 5 ),
            op( 0, 0, 0, 88, { 99, 30, 20, 62, 99, 92, 88, 0 }, 1 ),
            op( 0, 0, 0, 40, { 99, 50, 40, 62, 99, 50, 30, 0 }, 3 ),
            off(), off() } );
        v.push_back( { "Solid Sub", sub, knobs( { { Level, 0.85f }, { Spread, 0.f }, { Glide, 0.15f } } ), Mono } );

        Patch rubber = patch( "RUBBERFUNK", 1, 0, {
            op( 1, 0, 0, 95, { 99, 38, 30, 66, 99, 85, 70, 0 }, 3 ),
            op( 1, 0, 0, 80, { 99, 62, 40, 66, 99, 40, 30, 0 }, 6 ),
            op( 0, 0, 0, 80, { 99, 35, 25, 66, 99, 88, 80, 0 }, 2 ),
            op( 1, 0, 0, 55, { 99, 60, 40, 66, 99, 40, 20, 0 }, 5 ),
            off(), off() } );
        v.push_back( { "Rubber Funk Bass", rubber, knobs( { { Level, 0.88f }, { Spread, 0.f }, { Glide, 0.12f } } ), Legato } );

        // 808-style knock: a pitch drop on the attack and a long sine tail; glide for slides.
        Patch knock = patch( "KNOCK BASS", 1, 0, {
            op( 1, 0, 0, 99, { 99, 30, 22, 55, 99, 92, 0, 0 }, 2 ),
            op( 1, 0, 0, 64, { 99, 72, 50, 60, 99, 0, 0, 0 }, 5 ),
            off(), off(), off(), off() } );
        knock = pitchEnv( knock, { 99, 70, 99, 99, 80, 50, 50, 50 } );
        v.push_back( { "Knock 808 Bass", knock, knobs( { { Level, 0.62f }, { Spread, 0.f }, { Glide, 0.25f }, { Release, 0.55f } } ), Mono } );

        Patch wood = patch( "WOOD BASS", 1, 0, {
            op( 1, 0, 0, 96, { 99, 45, 30, 66, 99, 70, 0, 0 }, 3, 2 ),
            op( 2, 0, 0, 70, { 99, 60, 40, 70, 99, 40, 0, 0 }, 5, 2 ),
            op( 0, 0, 0, 75, { 99, 40, 30, 66, 99, 70, 0, 0 }, 2, 2 ),
            op( 3, 0, 0, 50, { 99, 75, 50, 70, 99, 0, 0, 0 }, 6 ),
            off(), off() } );
        v.push_back( { "Wood Pluck Bass", wood, knobs( { { Level, 0.72f }, { Spread, 0.f }, { Warmth, 0.2f } } ) } );

        // ---- Mallets & bells ----------------------------------------------------------------
        Patch marimba = patch( "MARIMBA GL", 5, 0, {
            op( 1, 0, 0, 98, { 99, 40, 32, 60, 99, 30, 0, 0 }, 3, 4 ),
            op( 3, 17, 0, 68, { 99, 72, 50, 70, 99, 20, 0, 0 }, 6, 4 ),
            op( 4, 0, 1, 70, { 99, 60, 45, 70, 99, 10, 0, 0 }, 4, 5 ),
            op( 1, 0, 0, 40, { 99, 60, 45, 70, 99, 30, 0, 0 }, 4, 4 ),
            off(), off() } );
        v.push_back( { "Marimba Glow", marimba, knobs( { { Level, 0.70f }, { Chorus, 0.15f }, { Warmth, 0.15f }, { Spread, 0.4f } } ) } );

        Patch kalimba = patch( "KALIMBA", 5, 0, {
            op( 1, 0, 0, 98, { 99, 48, 34, 60, 99, 35, 0, 0 }, 3, 3 ),
            op( 3, 0, 0, 62, { 99, 70, 50, 70, 99, 25, 0, 0 }, 6, 3 ),
            op( 5, 8, 0, 64, { 99, 80, 60, 75, 99, 0, 0, 0 }, 5, 4 ),
            op( 1, 0, 0, 30, { 99, 70, 50, 75, 99, 20, 0, 0 }, 4, 4 ),
            off(), off() } );
        v.push_back( { "Kalimba Dust", kalimba, knobs( { { Level, 0.72f }, { Warmth, 0.3f }, { Vintage, 0.5f }, { Wobble, 0.35f }, { Spread, 0.35f } } ) } );

        Patch vibes = patch( "VIBE BARS", 5, 0, {
            ampMod( op( 1, 0, 0, 98, { 99, 30, 25, 52, 99, 72, 0, 0 }, 3, 3 ), 2 ),
            op( 4, 0, 0, 58, { 99, 50, 40, 60, 99, 40, 0, 0 }, 6, 3 ),
            ampMod( op( 4, 0, 0, 62, { 99, 50, 40, 60, 99, 30, 0, 0 }, 4, 4 ), 2 ),
            op( 1, 0, 0, 36, { 99, 50, 40, 60, 99, 40, 0, 0 }, 4, 3 ),
            off(), off() } );
        vibes = lfo( vibes, 30, 0, 0, 45, 4, 0 );
        v.push_back( { "Vibe Bars", vibes, knobs( { { Level, 0.74f }, { Chorus, 0.2f }, { Spread, 0.5f } } ) } );

        Patch musicbox = patch( "MUSIC BOX", 5, 0, {
            tameHigh( op( 2, 0, 0, 95, { 99, 36, 30, 50, 99, 0, 0, 0 }, 3, 5 ), 20, 60 ),
            tameHigh( op( 7, 0, 0, 55, { 99, 55, 40, 60, 99, 0, 0, 0 }, 5, 5 ), 40, 55 ),
            op( 1, 0, 1, 70, { 99, 38, 30, 50, 99, 0, 0, 0 }, 3, 5 ),
            op( 3, 0, 0, 45, { 99, 50, 40, 60, 99, 0, 0, 0 }, 4, 5 ),
            off(), off() } );
        v.push_back( { "Music Box Haze", musicbox, knobs( { { Level, 0.76f }, { Chorus, 0.2f }, { Wobble, 0.25f }, { Vintage, 0.3f }, { Spread, 0.4f } } ) } );

        Patch bell = patch( "GLOW BELL", 5, 0, {
            op( 1, 0, 0, 96, { 99, 24, 20, 40, 99, 70, 0, 0 }, 3, 3 ),
            op( 3, 50, 0, 70, { 99, 30, 24, 45, 99, 60, 0, 0 }, 5, 3 ),
            op( 1, 0, 3, 90, { 99, 22, 20, 40, 99, 70, 0, 0 }, 3, 3 ),
            op( 1, 41, 0, 66, { 99, 30, 24, 45, 99, 60, 0, 0 }, 5, 3 ),
            op( 3, 50, -2, 70, { 99, 40, 30, 45, 99, 40, 0, 0 }, 3, 4 ),
            op( 1, 0, 0, 44, { 99, 40, 30, 45, 99, 40, 0, 0 }, 4, 4 ) } );
        v.push_back( { "Glow Bell", bell, knobs( { { Level, 0.55f }, { Chorus, 0.3f }, { Spread, 0.6f }, { Warmth, 0.1f } } ) } );

        Patch pluck = patch( "GLASSPLUCK", 5, 0, {
            op( 1, 0, 0, 98, { 99, 48, 36, 62, 99, 40, 0, 0 }, 3, 3 ),
            op( 4, 0, 0, 70, { 99, 68, 50, 70, 99, 20, 0, 0 }, 6, 3 ),
            op( 2, 0, 2, 80, { 99, 52, 40, 62, 99, 30, 0, 0 }, 3, 3 ),
            op( 1, 0, 0, 50, { 99, 60, 45, 70, 99, 30, 0, 0 }, 5, 3 ),
            off(), off() } );
        v.push_back( { "Glass Pluck", pluck, knobs( { { Level, 0.76f }, { Chorus, 0.35f }, { Spread, 0.5f } } ) } );

        // ---- Pads & strings -----------------------------------------------------------------
        Patch crystal = patch( "CRYSTALPAD", 5, 0, {
            op( 1, 0, 0, 96, { 42, 30, 25, 40, 99, 90, 85, 0 }, 1 ),
            op( 3, 0, 0, 55, { 38, 28, 25, 40, 99, 80, 70, 0 }, 3 ),
            op( 1, 0, 3, 90, { 40, 30, 25, 40, 99, 90, 85, 0 }, 1 ),
            op( 2, 0, 0, 58, { 36, 28, 25, 40, 99, 80, 75, 0 }, 3 ),
            op( 1, 0, -3, 90, { 44, 30, 25, 40, 99, 90, 85, 0 }, 1 ),
            op( 1, 0, 0, 56, { 40, 28, 25, 40, 99, 80, 75, 0 }, 3 ) } );
        crystal = lfo( crystal, 30, 30, 5, 0, 4, 3 );
        v.push_back( { "Crystal Pad", crystal, knobs( { { Level, 0.56f }, { Chorus, 0.6f }, { Spread, 0.7f }, { Warmth, 0.15f } } ) } );

        Patch choir = patch( "WARM CHOIR", 5, 2, {
            op( 1, 0, 0, 96, { 45, 25, 20, 35, 99, 90, 85, 0 }, 1 ),
            op( 1, 0, 0, 62, { 45, 25, 20, 35, 99, 85, 80, 0 }, 2 ),
            op( 3, 0, 1, 70, { 42, 25, 20, 35, 99, 90, 85, 0 }, 1 ),
            op( 1, 0, 0, 50, { 42, 25, 20, 35, 99, 85, 80, 0 }, 2 ),
            op( 1, 0, 4, 86, { 40, 25, 20, 35, 99, 90, 85, 0 }, 1 ),
            op( 1, 0, 0, 55, { 40, 25, 20, 35, 99, 85, 80, 0 }, 2 ) } );
        choir = lfo( choir, 33, 40, 8, 0, 4, 3 );
        v.push_back( { "Warm Choir Pad", choir, knobs( { { Level, 0.56f }, { Chorus, 0.6f }, { Warmth, 0.35f }, { Spread, 0.7f } } ) } );

        Patch strings = patch( "HAZE STRNG", 5, 5, {
            op( 1, 0, 0, 94, { 50, 30, 25, 40, 99, 92, 88, 0 }, 1 ),
            op( 1, 0, 0, 75, { 50, 30, 25, 40, 99, 90, 85, 0 }, 2 ),
            op( 1, 0, 4, 92, { 48, 30, 25, 40, 99, 92, 88, 0 }, 1 ),
            op( 1, 0, 0, 72, { 48, 30, 25, 40, 99, 90, 85, 0 }, 2 ),
            op( 1, 0, -4, 92, { 52, 30, 25, 40, 99, 92, 88, 0 }, 1 ),
            op( 1, 0, 0, 70, { 52, 30, 25, 40, 99, 90, 85, 0 }, 2 ) } );
        strings = lfo( strings, 34, 45, 6, 0, 4, 3 );
        v.push_back( { "Haze Strings", strings, knobs( { { Level, 0.56f }, { Chorus, 0.6f }, { Warmth, 0.4f }, { Spread, 0.8f } } ) } );

        // ---- Leads & stabs ------------------------------------------------------------------
        // West coast style sine lead: nearly pure sine, delayed vibrato, legato glide.
        Patch whistle = patch( "SINE LEAD", 32, 0, {
            op( 1, 0, 0, 99, { 80, 30, 99, 52, 99, 95, 95, 0 }, 1 ),
            op( 2, 0, 0, 52, { 80, 30, 99, 52, 99, 95, 95, 0 }, 1 ),
            op( 3, 0, 0, 42, { 80, 30, 99, 52, 99, 95, 95, 0 }, 1 ),
            off(), off(), off() } );
        whistle = lfo( whistle, 34, 45, 14, 0, 4, 3 );
        v.push_back( { "Sine Whistle Lead", whistle, knobs( { { Level, 0.64f }, { Glide, 0.35f }, { Spread, 0.f }, { Chorus, 0.15f } } ), Legato } );

        Patch brass = patch( "BRASS STAB", 22, 6, {
            op( 1, 0, 0, 94, { 72, 40, 30, 62, 99, 92, 88, 0 }, 3 ),
            op( 1, 0, 0, 76, { 70, 40, 30, 62, 99, 85, 80, 0 }, 5 ),
            op( 1, 0, 3, 88, { 72, 40, 30, 62, 99, 92, 88, 0 }, 3 ),
            op( 1, 0, -3, 88, { 72, 40, 30, 62, 99, 92, 88, 0 }, 3 ),
            op( 1, 0, 1, 86, { 72, 40, 30, 62, 99, 92, 88, 0 }, 3 ),
            op( 1, 0, 0, 74, { 66, 40, 30, 62, 99, 85, 80, 0 }, 5 ) } );
        v.push_back( { "Soul Brass Stab", brass, knobs( { { Level, 0.57f }, { Chorus, 0.3f }, { Spread, 0.6f } } ) } );

        return v;
    }();
    return list;
}

} // namespace openbeat::fm
