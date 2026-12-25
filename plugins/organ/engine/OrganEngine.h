// OpenBeatz Tonewheel: a fully modelled tonewheel organ with a rotary speaker cabinet.
// Plain C++17, no JUCE, own code (no samples). What is modelled:
//  - 91 tonewheels on one motor, with the real gear ratios (so the tuning is the organ's, not equal
//    temperament), the complex low wheels, per-wheel level differences and wheel-to-wheel leakage
//  - two 61-key manuals with 9 drawbars each (3 dB per step), foldback at both ends, and a
//    25-note pedal board with 16' and 8' drawbars
//  - key click: every key has 9 contacts that close a little apart and bounce, which is what
//    makes the organ's attack spit
//  - shared tonewheel loading: two keys on one wheel are not twice as loud
//  - percussion: 2nd or 3rd harmonic, soft/normal, fast/slow, single trigger (legato does not
//    retrigger), 1' drawbar used up by the percussion, upper level drop on Normal
//  - scanner vibrato and chorus V1-V3 / C1-C3: a scanned delay line with its little steps
//  - expression pedal before the tube drive, as on the real instrument
//  - rotary cabinet: 800 Hz crossover, horn and drum spinning opposite ways with their own
//    speed-up and slow-down times, Doppler, horn beam, cabinet reflections, two mics, a bit of room
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "OrganAmp.h"
#include "OrganDSP.h"
#include "OrganParams.h"

#include <array>
#include <cstring>
#include <vector>

namespace openbeat::organ
{

class Engine
{
public:
    static constexpr int kWheels    = 91;
    static constexpr int kKeys      = 61; // C2 (MIDI 36) .. C7 (MIDI 96)
    static constexpr int kPedals    = 25; // C1 (MIDI 24) .. C3 (MIDI 48)
    static constexpr int kFirstKey  = 36;
    static constexpr int kFirstPed  = 24;
    static constexpr int kSubBlock  = 4; // wheel mix gains are recomputed every 4 samples and slid between

    Engine()
    {
        values = defaultValues();
        buildWheels();
        buildContacts();
    }

    void prepare( double sampleRate )
    {
        sr = sampleRate > 0 ? sampleRate : 48000.0;
        for( int w = 1; w <= kWheels; ++w ) wheelInc[(size_t)w] = (float)( wheelHz[(size_t)w] / sr );
        dsp::Rng r( 1234 );
        for( int w = 1; w <= kWheels; ++w ) wheelPhase[(size_t)w] = r.uni();

        // vibrato scanner
        scanLine.prepare( (int)( sr * 0.006 ) );
        scanLp.setHz( 5800.0, sr );
        // click noise
        clickBp.bandpass( 1200.0 * std::exp2( values[ClickTone] * 2.3 ), 0.9, sr );
        // drive and tone
        preHp.highpass( 40.0, 0.7, sr );
        amp.prepare( sr );
        hornWander.prepare( sr, 0.7 );
        drumWander.prepare( sr, 0.45 );
        apL1.prepare( (int)( 0.0023 * sr ), 0.42f ); apL2.prepare( (int)( 0.0039 * sr ), 0.36f );
        apR1.prepare( (int)( 0.0029 * sr ), 0.42f ); apR2.prepare( (int)( 0.0046 * sr ), 0.36f );
        hornThroat.peak( 1300.0, 2.0, 2.0, sr );
        updateCabinet();
        swellShelf.lowShelf( 220.0, 0.0, sr );
        // rotary
        xoLp1.lowpass( 800.0, 0.7071, sr ); xoLp2.lowpass( 800.0, 0.7071, sr );
        xoHp1.highpass( 800.0, 0.7071, sr ); xoHp2.highpass( 800.0, 0.7071, sr );
        hornPeak.peak( 2600.0, 1.3, 4.0, sr );
        hornLp.lowpass( 5600.0, 0.8, sr );
        drumBump.peak( 95.0, 1.0, 1.0, sr );
        drumHp.highpass( 42.0, 0.7, sr );
        directHp.highpass( 70.0, 0.7, sr );
        directLp.lowpass( 6500.0, 0.7, sr );
        const int maxDelay = (int)( sr * 0.012 );
        hornLine.prepare( maxDelay );
        drumLine.prepare( maxDelay );
        for( auto& t : hornTapLp ) t.setHz( 1500.0, sr );
        for( auto& t : drumTapLp ) t.setHz( 380.0, sr );
        roomLine.prepare( (int)( sr * 0.05 ) );
        roomLp.setHz( 4500.0, sr );
        roomLp2.setHz( 4500.0, sr );
        smoothCoef = (float)( 1.0 - std::exp( -1.0 / ( 0.015 * sr / kSubBlock ) ) );
        knobCoef   = (float)( 1.0 - std::exp( -1.0 / ( 0.02 * sr ) ) );
        bendCoef   = (float)( 1.0 - std::exp( -1.0 / ( 0.004 * sr ) ) );
        updateTone();
        reset();
    }

    void reset()
    {
        for( auto& m : man ) m.clearState();
        busy.clear();
        percEnv = 0.f;
        upperHeld = 0;
        scanLine.reset();
        hornLine.reset();
        drumLine.reset();
        roomLine.reset();
        amp.reset();
        for( auto* a : { &apL1, &apL2, &apR1, &apR2 } ) a->reset();
        for( auto* b : { &preHp, &xoLp1, &xoLp2, &xoHp1, &xoHp2, &hornPeak, &hornLp, &drumBump, &drumHp, &directHp, &directLp, &swellShelf, &clickBp, &toneShelf, &hornThroat, &drumBox, &drumPanel, &drumDip } )
            b->reset();
        hornAngle = 0.4;
        drumAngle = 2.1;
        hornHz = hornTargetHz();
        drumHz = drumTargetHz();
        rotaryMix = values[Rotary] >= 0.5f ? 1.f : 0.f;
        subPos = 0;
        for( int i = 0; i < kNumDrawbars; ++i )
        {
            dbSmooth[0][(size_t)i] = drawbarLevel( U16 + i );
            dbSmooth[1][(size_t)i] = drawbarLevel( L16 + i );
        }
        dbSmooth[2][0] = drawbarLevel( P16 );
        dbSmooth[2][1] = drawbarLevel( P8 );
        for( auto& m : man ) m.dirty = true;
    }

    // ---- settings ----
    void setParam( int p, float v )
    {
        if( p < 0 || p >= NumParams || values[(size_t)p] == v ) return;
        values[(size_t)p] = v;
        if( isDrawbar( p ) || p == PercOn || p == PercVolume || p == PercHarmonic || p == Leakage || p == Age )
            for( auto& m : man ) m.dirty = true;
        if( p == Age || p == Leakage ) buildWheelLevels();
        if( p == Tone ) updateTone();
        if( p == AmpModel ) updateCabinet();
        if( p == MicDistance ) micD = (float)micDistanceM( v );
        if( p == ClickTone ) clickBp.bandpass( 1200.0 * std::exp2( values[ClickTone] * 2.3 ), 0.9, sr );
    }
    void  setValues( const Values& v )
    {
        for( int i = 0; i < NumParams; ++i ) setParam( i, v[(size_t)i] );
    }
    float getParam( int p ) const { return values[(size_t)( p >= 0 && p < NumParams ? p : 0 )]; }

    void setPitchBend( int value14 ) { bendTarget = (float)( value14 - 8192 ) / 8192.f; }
    void setExpression( int value7 ) { expression = (float)value7 / 127.f; }
    void setModSwell( float v ) { wheelSwell = v; }  // 0..1, 1 = full (mod wheel in Swell mode)
    void setModDrive( float v ) { wheelDrive = v; }  // 0..1 added drive (mod wheel in Drive mode)

    // channel: 1 = upper manual, 2 = lower, 3 = pedals (others play the upper manual).
    // With a split, notes below the split point on the upper channel go to the lower manual or pedals.
    void noteOn( int note, int /*velocity*/, int channel = 1 )
    {
        const int target = route( note, channel );
        if( target == 2 ) keyDown( 2, pedalIndex( note ) );
        else keyDown( target, keyIndex( note ) );
        heldNotes[(size_t)( note & 127 )][(size_t)target]++;
    }
    void noteOff( int note, int channel = 1 )
    {
        // release on the manual the note went to (a split change while holding still releases cleanly)
        auto& held = heldNotes[(size_t)( note & 127 )];
        int   t    = route( note, channel );
        if( held[(size_t)t] == 0 )
            for( int o = 0; o < 3; ++o )
                if( held[(size_t)o] > 0 ) t = o;
        if( held[(size_t)t] == 0 ) return;
        --held[(size_t)t];
        if( t == 2 ) keyUp( 2, pedalIndex( note ) );
        else keyUp( t, keyIndex( note ) );
    }
    void allNotesOff()
    {
        for( int n = 0; n < 128; ++n )
            for( int t = 0; t < 3; ++t )
                while( heldNotes[(size_t)n][(size_t)t] > 0 ) noteOff( n, t == 0 ? 1 : t == 1 ? 2 : 3 );
        for( int m = 0; m < 3; ++m )
            for( int k = 0; k < kKeys; ++k )
                if( man[(size_t)m].keys[(size_t)k].down ) keyUp( m, k );
    }

    // rotor speeds as they are now (for the screen), turns per second
    double hornSpeed() const { return hornHz; }
    double drumSpeed() const { return drumHz; }
    int    keysHeld() const { return upperHeld + man[1].held + man[2].held; }

    // ---- sound ----
    void render( float* outL, float* outR, int n )
    {
        for( int i = 0; i < n; ++i )
        {
            float l, r;
            tick( l, r );
            outL[i] = l;
            if( outR ) outR[i] = r;
            else outL[i] = 0.5f * ( l + r );
        }
    }

private:
    // ================================================================ tonewheel generator
    double                              sr = 48000.0;
    Values                              values{};
    std::array<double, kWheels + 1>     wheelHz{};
    std::array<float, kWheels + 1>      wheelInc{}, wheelPhase{}, wheelLevel{}, wheelOut{};
    static constexpr int                kTable = 1024;
    // Every wheel has its own wave: two tables per wheel, interleaved (new wheel, and how age
    // changes it), so one lookup reads both. Age mixes them.
    std::vector<float>                  waves = std::vector<float>( (size_t)( kWheels + 1 ) * ( kTable + 1 ) * 2, 0.f );
    float                               ageMix = 0.3f;
    float                               bend = 0.f, bendTarget = 0.f, bendCoef = 0.01f;

    void buildWheels()
    {
        // Driving and driven gear teeth for the 12 notes (C .. B): the motor turns at 20 turns/s and
        // each wheel has 2, 4, 8 ... teeth per octave. This gives the organ its own slightly
        // stretched tuning.
        static const double ratio[12] = { 85.0 / 104, 71.0 / 82, 67.0 / 73, 105.0 / 108, 103.0 / 100, 84.0 / 77,
                                          74.0 / 64,  98.0 / 80, 96.0 / 74, 88.0 / 64,   67.0 / 46,   108.0 / 70 };
        for( int w = 1; w <= kWheels; ++w )
        {
            const int oct = ( w - 1 ) / 12, note = ( w - 1 ) % 12;
            wheelHz[(size_t)w] = 20.0 * ratio[note] * (double)( 2 << oct );
        }
        // Wave shapes, one per wheel (no two wheels on a real generator are the same):
        //  - wheels 1-12 (pedal / 16' bottom) have complex teeth: a rounded square, odd harmonics
        //  - wheels 13-43 reach the manuals unfiltered: a near sine with a little 2nd and 3rd
        //    harmonic from the tooth shape and the pickup, different on every wheel
        //  - wheels 44-91 go through the generator's filter capacitors / transformers: cleaner,
        //    and the top ones are almost pure
        // Age: worn teeth, weaker magnets and dirtier pickups add 2nd/3rd harmonic and a lean.
        dsp::Rng r( 2027 );
        for( int w = 1; w <= kWheels; ++w )
        {
            double h[6] = { 0, 1, 0, 0, 0, 0 }, ph[6] = { 0, 0, 0, 0, 0, 0 }, ag[6] = { 0, 0, 0, 0, 0, 0 };
            for( auto& x : ph ) x = dsp::kTwoPi * r.uni();
            const double v = 0.7 + 0.6 * r.uni(); // this wheel's own amount
            if( w <= 12 )
            {
                h[3] = 0.20 * v; h[5] = 0.06 * v; h[2] = 0.012 * r.uni();
                ph[3] = ph[5] = 0.0;
                ag[2] = 0.03; ag[3] = 0.04 * r.uni();
            }
            else if( w <= 43 )
            {
                h[2] = 0.028 * v; h[3] = 0.018 * ( 0.6 + 0.8 * r.uni() );
                ag[2] = 0.035 * ( 0.6 + 0.8 * r.uni() ); ag[3] = 0.02 * r.uni(); ag[4] = 0.006 * r.uni();
            }
            else
            {
                const double clean = w > 78 ? 0.25 : 1.0;
                h[2] = 0.009 * v * clean; h[3] = 0.006 * ( 0.5 + r.uni() ) * clean;
                ag[2] = 0.018 * ( 0.5 + r.uni() ) * clean; ag[3] = 0.01 * r.uni() * clean;
            }
            float* tb = waves.data() + (size_t)w * ( kTable + 1 ) * 2;
            for( int i = 0; i <= kTable; ++i )
            {
                const double a = dsp::kTwoPi * i / kTable;
                double       nw = 0.0, aged = 0.0;
                for( int k = 1; k <= 5; ++k )
                {
                    const double off = k == 1 ? 0.0 : ph[k];
                    nw += h[k] * std::sin( k * a + off );
                    aged += ag[k] * std::sin( k * a + off * 0.7 );
                }
                tb[2 * i]     = (float)nw;
                tb[2 * i + 1] = (float)aged;
            }
        }
        buildWheelLevels();
    }

    void buildWheelLevels()
    {
        // Each wheel's output differs a little (magnet strength, pickup gap); the top falls off a bit.
        // Age widens the spread.
        dsp::Rng r( 777 );
        const float spread = 0.6f + 2.4f * values[Age]; // dB
        for( int w = 1; w <= kWheels; ++w )
        {
            const double hz   = wheelHz[(size_t)w];
            double       db   = hz > 1000.0 ? -3.5 * std::log2( hz / 1000.0 ) / 2.5 : 0.0;
            if( hz < 90.0 ) db -= 1.0;
            db += spread * r.bi();
            wheelLevel[(size_t)w] = (float)std::pow( 10.0, db / 20.0 );
        }
        // wheel-to-wheel leakage partners (wheels sharing a compartment, four octaves apart) and
        // background level of the whole generator
        leakPartner = 0.0045f * ( 0.3f + values[Leakage] * 1.7f ) * ( 0.7f + 0.6f * values[Age] );
        busLeak     = 0.0035f * ( 0.2f + values[Leakage] * 1.8f );
        hum         = 0.00018f * values[Leakage] * values[Leakage] * ( 0.5f + values[Age] );
        ageMix      = 1.5f * values[Age];
    }

    float leakPartner = 0.f, busLeak = 0.f, hum = 0.f;

    // ================================================================ manuals and contacts
    struct Tap { int wheel; float weight; };
    struct ContactMap { Tap taps[3]; int n = 0; };

    // per key and per bus, which wheels the contact connects
    std::array<std::array<ContactMap, kNumDrawbars>, kKeys>  manualMap{};
    std::array<std::array<ContactMap, 2>, kPedals>           pedalMap{};

    void buildContacts()
    {
        // semitones of each drawbar above the key: 16' 5 1/3' 8' 4' 2 2/3' 2' 1 3/5' 1 1/3' 1'
        static const int offs[kNumDrawbars] = { -12, 7, 0, 12, 19, 24, 28, 31, 36 };
        // Each contact reaches its busbar through its own length of resistance wire, so no two
        // contacts give exactly the same level (about +/-0.5 dB): chords are never perfectly even.
        dsp::Rng wire( 515 );
        for( int k = 0; k < kKeys; ++k )
            for( int b = 0; b < kNumDrawbars; ++b )
            {
                int w = 13 + k + offs[b];
                while( w > kWheels ) w -= 12; // top foldback
                while( w < 13 ) w += 12;      // the 16' folds back in the lowest octave
                auto& c   = manualMap[(size_t)k][(size_t)b];
                c.taps[0] = { w, std::pow( 10.f, 0.5f * wire.bi() / 20.f ) };
                c.n       = 1;
            }
        // Pedal drawbars are mixtures: 16' has some 8' and quint in it, 8' some 4' and more.
        for( int k = 0; k < kPedals; ++k )
        {
            auto  fold = []( int w ) { while( w > kWheels ) w -= 12; return w; };
            auto& c16  = pedalMap[(size_t)k][0];
            c16.taps[0] = { fold( 1 + k ), 1.f };
            c16.taps[1] = { fold( 13 + k ), 0.30f };
            c16.taps[2] = { fold( 20 + k ), 0.12f };
            c16.n       = 3;
            auto& c8    = pedalMap[(size_t)k][1];
            c8.taps[0]  = { fold( 13 + k ), 1.f };
            c8.taps[1]  = { fold( 25 + k ), 0.25f };
            c8.taps[2]  = { fold( 32 + k ), 0.10f };
            c8.n        = 3;
        }
    }

    // One key contact: closes (and bounces) on a little schedule after the key goes down.
    struct Contact
    {
        float level = 0.f, target = 0.f, step = 1.f;
        int   events[6]{};
        int   nEvents = 0, next = 0;
    };

    struct Key
    {
        bool                                 down = false, busy = false;
        int                                  t    = 0;
        std::array<Contact, kNumDrawbars>    c{};
    };

    struct Manual
    {
        std::array<Key, kKeys>                                       keys{};
        std::array<std::array<float, kWheels + 1>, kNumDrawbars>     bus{};      // contact sum per bus and wheel
        std::array<float, kWheels + 1>                               mix{}, mixStep{}, perc{}, percStep{};
        std::array<std::array<float, kWheels + 1>, 2>                percBus{};  // percussion: 4' and 2 2/3' contacts (upper only)
        bool                                                         dirty = true;
        int                                                          held  = 0;
        void clearState()
        {
            for( auto& k : keys ) k = Key{};
            for( auto& b : bus ) b.fill( 0.f );
            mix.fill( 0.f ); mixStep.fill( 0.f ); perc.fill( 0.f ); percStep.fill( 0.f ); percBus[0].fill( 0.f ); percBus[1].fill( 0.f );
            held = 0;
            dirty = true;
        }
    };

    std::array<Manual, 3> man{}; // upper, lower, pedals
    std::vector<std::pair<int, int>> busy; // (manual, key) with contacts still moving
    std::array<std::array<int, 3>, 128> heldNotes{};
    int   upperHeld = 0;
    dsp::Rng rng{ 4242 };
    std::array<std::array<float, kNumDrawbars>, 3> dbSmooth{};
    float smoothCoef = 0.05f;

    int route( int note, int channel ) const
    {
        if( channel == 2 ) return 1;
        if( channel == 3 ) return 2;
        const int split = (int)std::lround( values[Split] );
        if( split != SplitOff && note < kSplitNotes[std::clamp( (int)std::lround( values[SplitPoint] ), 0, 3 )] )
        {
            if( split == SplitLower ) return 1;
            if( split == SplitPedal ) return 2;
            // Both: pedals for the lowest octave below the split, lower manual above that
            return note < kSplitNotes[std::clamp( (int)std::lround( values[SplitPoint] ), 0, 3 )] - 12 ? 2 : 1;
        }
        return 0;
    }
    static int keyIndex( int note )
    {
        while( note < kFirstKey ) note += 12;
        while( note > kFirstKey + kKeys - 1 ) note -= 12;
        return note - kFirstKey;
    }
    static int pedalIndex( int note )
    {
        while( note < kFirstPed ) note += 12;
        while( note > kFirstPed + kPedals - 1 ) note -= 12;
        return note - kFirstPed;
    }
    int numBuses( int m ) const { return m == 2 ? 2 : kNumDrawbars; }
    const ContactMap& contactMap( int m, int k, int b ) const
    {
        return m == 2 ? pedalMap[(size_t)k][(size_t)b] : manualMap[(size_t)k][(size_t)b];
    }

    float rampSteps( float ms ) const { return (float)std::max( 1.0, ms * 0.001 * sr ); }

    void keyDown( int m, int k )
    {
        auto& key = man[(size_t)m].keys[(size_t)k];
        if( key.down ) return; // same key twice (two channels): one key, one contact set
        if( m == 0 )
        {
            if( upperHeld == 0 ) percTrigger = true; // single trigger: only from all keys up
            ++upperHeld;
        }
        else
            ++man[(size_t)m].held;
        key.down = true;
        key.t    = 0;

        const float click  = values[Click];
        // Click 0: contacts fade in over 4 ms (silent). Click 1: hard contact with bounce.
        const float rampMs = 4.0f * std::pow( 1.f - click, 1.6f ) + 0.02f;
        const float step   = 1.f / rampSteps( rampMs );
        const int   nb     = numBuses( m );
        for( int b = 0; b < nb; ++b )
        {
            auto& c   = key.c[(size_t)b];
            c.step    = step;
            c.nEvents = 0;
            c.next    = 0;
            // the 9 busbars sit at slightly different heights: contacts close up to ~1.5 ms apart
            int t = (int)( sr * 0.001 * ( 0.05 + 1.5 * rng.uni() ) );
            c.events[c.nEvents++] = t;
            const int bounces = click > 0.15f ? (int)( rng.uni() * ( 1.0f + 2.4f * click ) ) : 0;
            for( int i = 0; i < bounces && c.nEvents < 5; ++i )
            {
                t += (int)( sr * 0.001 * ( 0.08 + 0.45 * rng.uni() ) ); // contact opens again
                c.events[c.nEvents++] = t;
                t += (int)( sr * 0.001 * ( 0.03 + 0.15 * rng.uni() ) ); // and closes
                c.events[c.nEvents++] = t;
            }
        }
        // the spit of the contacts themselves
        clickNoise += 0.60f * click * std::sqrt( click ) * ( 0.6f + 0.8f * rng.uni() ) * busLoad( m );
        markBusy( m, k );
    }

    void keyUp( int m, int k )
    {
        auto& key = man[(size_t)m].keys[(size_t)k];
        if( !key.down ) return;
        key.down = false;
        key.t    = 0;
        if( m == 0 ) upperHeld = std::max( 0, upperHeld - 1 );
        else man[(size_t)m].held = std::max( 0, man[(size_t)m].held - 1 );

        const float click   = values[Click];
        float       rampMs  = 4.0f * std::pow( 1.f - click, 1.6f ) + 0.05f;
        if( m == 2 && values[PedalSustain] > 0.01f ) rampMs = (float)( pedalSustainSec( values[PedalSustain] ) * 1000.0 );
        const float step = 1.f / rampSteps( rampMs );
        const int   nb   = numBuses( m );
        for( int b = 0; b < nb; ++b )
        {
            auto& c   = key.c[(size_t)b];
            c.step    = step;
            c.nEvents = 0;
            c.next    = 0;
            int t     = (int)( sr * 0.001 * ( 0.05 + 0.9 * rng.uni() ) );
            c.events[c.nEvents++] = t; // opens
            if( click > 0.3f && rng.uni() < click * 0.45f )
            {
                t += (int)( sr * 0.001 * ( 0.05 + 0.3 * rng.uni() ) );
                c.events[c.nEvents++] = t; // touches once more
                t += (int)( sr * 0.001 * ( 0.03 + 0.1 * rng.uni() ) );
                c.events[c.nEvents++] = t;
            }
        }
        clickNoise += 0.20f * click * std::sqrt( click ) * ( 0.5f + rng.uni() ) * busLoad( m );
        markBusy( m, k );
    }

    // How much signal the manual's busbars carry (the click comes from them: no drawbars out, no click).
    float busLoad( int m ) const
    {
        float sum = 0.f;
        for( int b = 0; b < numBuses( m ); ++b ) sum += dbSmooth[(size_t)m][(size_t)b];
        return ( m == 2 ? 0.4f : 1.f ) * std::min( 1.f, sum / 2.5f );
    }

    void markBusy( int m, int k )
    {
        auto& key = man[(size_t)m].keys[(size_t)k];
        if( !key.busy )
        {
            key.busy = true;
            busy.emplace_back( m, k );
        }
    }

    // Moves every busy contact one sample on. Contact changes go straight into the bus sums.
    void advanceContacts()
    {
        for( size_t i = 0; i < busy.size(); )
        {
            const int m = busy[i].first, k = busy[i].second;
            auto&     M = man[(size_t)m];
            auto&     key = M.keys[(size_t)k];
            const int nb = numBuses( m );
            bool      moving = false;
            for( int b = 0; b < nb; ++b )
            {
                auto& c = key.c[(size_t)b];
                while( c.next < c.nEvents && key.t >= c.events[c.next] )
                {
                    // events alternate: close, open, close ... on the way down; open, close, open on the way up
                    const bool closes = key.down ? ( c.next % 2 == 0 ) : ( c.next % 2 == 1 );
                    c.target          = closes ? 1.f : 0.f;
                    ++c.next;
                }
                if( c.next < c.nEvents ) moving = true;
                if( c.level != c.target )
                {
                    const float before = c.level;
                    c.level = c.target > c.level ? std::min( c.target, c.level + c.step ) : std::max( c.target, c.level - c.step );
                    const float d = c.level - before;
                    const auto& map = contactMap( m, k, b );
                    for( int t = 0; t < map.n; ++t ) M.bus[(size_t)b][(size_t)map.taps[t].wheel] += d * map.taps[t].weight;
                    if( m == 0 && ( b == 3 || b == 4 ) ) // percussion takes the 4' (2nd) or 2 2/3' (3rd) contact
                        M.percBus[(size_t)( b - 3 )][(size_t)map.taps[0].wheel] += d;
                    M.dirty = true;
                    if( c.level != c.target ) moving = true;
                }
            }
            ++key.t;
            if( !moving )
            {
                key.busy = false;
                busy[i]  = busy.back();
                busy.pop_back();
            }
            else
                ++i;
        }
    }

    static float drawbarDb( float steps ) { return steps < 0.5f ? 0.f : std::pow( 10.f, -3.f * ( 8.f - steps ) / 20.f ); }
    float drawbarLevel( int p ) const { return drawbarDb( values[(size_t)p] ); }

    // Recomputes each manual's wheel gains (drawbars x contacts, loading, leakage) for the next sub-block.
    void updateMixes()
    {
        const bool percOn   = values[PercOn] >= 0.5f;
        const bool percSoft = values[PercVolume] >= 0.5f;
        for( int m = 0; m < 3; ++m )
        {
            auto&     M  = man[(size_t)m];
            const int nb = numBuses( m );
            // drawbar levels glide (a drawbar pulled live is smooth, not zipper)
            bool moving = false;
            for( int b = 0; b < nb; ++b )
            {
                float target = drawbarLevel( ( m == 0 ? U16 : m == 1 ? L16 : P16 ) + b );
                if( m == 0 && percOn )
                {
                    if( b == 8 ) target = 0.f;             // the 1' contact is used by the percussion
                    if( !percSoft ) target *= 0.708f;      // and Normal percussion pulls the upper down 3 dB
                }
                auto& s = dbSmooth[(size_t)m][(size_t)b];
                if( std::fabs( target - s ) > 1e-5f )
                {
                    s += ( target - s ) * smoothCoef;
                    moving = true;
                }
                else
                    s = target;
            }
            if( !M.dirty && !moving )
            {
                M.mixStep.fill( 0.f );
                M.percStep.fill( 0.f );
                continue;
            }
            M.dirty = moving;

            // a little of the neighbouring drawbars' bus is always there (that is the "air" of a real one)
            std::array<float, kNumDrawbars> eff{};
            for( int b = 0; b < nb; ++b )
            {
                float e = dbSmooth[(size_t)m][(size_t)b];
                if( m != 2 )
                {
                    const float nbSum = ( b > 0 ? dbSmooth[(size_t)m][(size_t)b - 1] : 0.f ) + ( b < nb - 1 ? dbSmooth[(size_t)m][(size_t)b + 1] : 0.f );
                    e += busLeak * nbSum;
                }
                eff[(size_t)b] = e;
            }
            std::array<float, kWheels + 1> g{};
            for( int b = 0; b < nb; ++b )
            {
                const float e = eff[(size_t)b];
                if( e <= 0.f ) continue;
                const auto& row = M.bus[(size_t)b];
                for( int w = 1; w <= kWheels; ++w ) g[(size_t)w] += e * row[(size_t)w];
            }
            const float inv = 1.f / (float)kSubBlock;
            for( int w = 1; w <= kWheels; ++w )
            {
                float x = g[(size_t)w];
                // tonewheel loading: a wheel shared by several keys gives less than the sum
                x = x / std::sqrt( 1.f + 0.22f * x * x );
                // a compartment partner leaks in
                const int pw = w <= 43 ? w + 48 : w - 48;
                if( pw >= 1 && pw <= kWheels ) x += leakPartner * g[(size_t)pw];
                x *= wheelLevel[(size_t)w];
                M.mixStep[(size_t)w] = ( x - M.mix[(size_t)w] ) * inv;
            }
            if( m == 0 )
                for( int w = 1; w <= kWheels; ++w )
                {
                    const auto& pb = M.percBus[values[PercHarmonic] >= 0.5f ? 1 : 0];
                    const float x  = pb[(size_t)w] * wheelLevel[(size_t)w];
                    M.percStep[(size_t)w] = ( x - M.perc[(size_t)w] ) * inv;
                }
        }
    }

    // ================================================================ percussion, click, vibrato
    float percEnv = 0.f;
    bool  percTrigger = false;
    float clickNoise = 0.f, clickEnv = 0.f;
    dsp::Biquad clickBp;
    dsp::Rng    noiseRng{ 99 };
    float humEnv = 0.f;

    dsp::DelayLine scanLine;
    dsp::OnePole   scanLp;
    double         scanPhase = 0.0;

    // The real unit: the signal runs down a delay line of 18 coil/capacitor sections, and a
    // spinning capacitor (the scanner, ~6.9 turns a second) picks it up from 16 plates wired to
    // taps along that line: up the line and back down once per turn. Between two plates it hears
    // both (the rotor overlaps them), so the pitch does not glide smoothly: it moves in little
    // steps that blend into each other. That blend of two taps a fraction of a millisecond apart
    // is where the vibrato's shimmer and the chorus's grain come from.
    // V1 / C1 scan about a third of the line, V2 / C2 half of it, V3 / C3 all 18 sections (~1 ms).
    float scanner( float x )
    {
        const int   mode   = std::clamp( (int)std::lround( values[VibMode] ), 0, 5 );
        const int   depthI = mode / 2;
        const bool  chorus = ( mode % 2 ) == 1;
        static const float spanMs[3] = { 0.36f, 0.55f, 1.0f };
        scanPhase += 6.87 / sr;
        if( scanPhase >= 1.0 ) scanPhase -= 1.0;
        // 16 plates per turn: 8 steps up the line, 8 back
        const float tri  = (float)( scanPhase < 0.5 ? scanPhase * 2.0 : 2.0 - scanPhase * 2.0 );
        const float posF = tri * 8.f;
        const int   i0   = std::min( 7, (int)posF );
        const float f    = posF - (float)i0;
        const float sm   = f * f * ( 3.f - 2.f * f );
        const float blend = 0.45f * f + 0.55f * sm; // the rotor plate overlaps its neighbours
        const float tapMs = spanMs[depthI] / 8.f;
        scanLine.push( x );
        const float sPerMs = 0.001f * (float)sr;
        const float a  = scanLine.read( ( 0.06f + tapMs * (float)i0 ) * sPerMs );
        const float b  = scanLine.read( ( 0.06f + tapMs * (float)( i0 + 1 ) ) * sPerMs );
        float wet = scanLp.lp( a + blend * ( b - a ) );
        wet *= 1.f - 0.05f * tri; // the far end of the line is a touch quieter
        return chorus ? 0.5f * ( x + wet ) * 1.25f : wet;
    }

    // ================================================================ drive, swell, tone
    dsp::Biquad   preHp, swellShelf, toneShelf;
    TubeAmp       amp;
    float swellNow = 1.f, driveNow = 0.25f, volNow = 0.7f, expression = 1.f, wheelSwell = 1.f, wheelDrive = 0.f;
    float knobCoef = 0.001f;
    float lastShelfDb = 0.f;

    void updateTone()
    {
        toneShelf.highShelf( 2800.0, ( values[Tone] - 0.5f ) * 14.0, sr );
    }

    // ================================================================ rotary cabinet
    // The cabinet's own colour: the drum's wooden box boom, a panel resonance and a hollow above it.
    // The 145 is a smaller box: its boom sits higher and its horn is a touch darker.
    void updateCabinet()
    {
        const bool small = (int)std::lround( values[AmpModel] ) == Cab145;
        drumBox.peak( small ? 150.0 : 112.0, 1.6, 3.5, sr );
        drumPanel.peak( small ? 310.0 : 255.0, 4.0, 2.0, sr );
        drumDip.peak( small ? 560.0 : 470.0, 1.4, -2.5, sr );
        hornLp.lowpass( small ? 4800.0 : 5600.0, 0.8, sr );
    }

    dsp::Biquad    hornThroat, drumBox, drumPanel, drumDip;
    Wander         hornWander{ 11 }, drumWander{ 23 };
    Allpass        apL1, apL2, apR1, apR2;
    dsp::Rng       hissRng{ 321 };
    double         humPhase = 0.0;

    dsp::Biquad    xoLp1, xoLp2, xoHp1, xoHp2, hornPeak, hornLp, drumBump, drumHp, directHp, directLp;
    dsp::DelayLine hornLine, drumLine, roomLine;
    std::array<dsp::OnePole, 10> hornTapLp{};
    std::array<dsp::OnePole, 6>  drumTapLp{};
    dsp::OnePole   roomLp, roomLp2;
    double         hornAngle = 0.0, drumAngle = 0.0, hornHz = 0.8, drumHz = 0.7;
    float          rotaryMix = 1.f;

    double hornTargetHz() const
    {
        const int s = (int)std::lround( values[Speed] );
        return s == SpeedBrake ? 0.0 : s == SpeedFast ? hornFastHz( values[HornFast] ) : hornSlowHz( values[HornSlow] );
    }
    double drumTargetHz() const
    {
        const int s = (int)std::lround( values[Speed] );
        return s == SpeedBrake ? 0.0 : s == SpeedFast ? drumFastHz( values[DrumFast] ) : drumSlowHz( values[DrumSlow] );
    }

    void spinRotors()
    {
        // The horn is light and gets up to speed in about a second; the drum is heavy and takes
        // several. Both coast down a little slower than they speed up.
        const double scale = rampScale( values[Ramp] );
        const double ht = hornTargetHz(), dt = drumTargetHz();
        const double hTau = ( ht > hornHz ? 0.36 : 0.62 ) * scale;
        const double dTau = ( dt > drumHz ? 1.9 : 1.35 ) * scale;
        hornHz += ( ht - hornHz ) * ( 1.0 / ( hTau * sr ) );
        drumHz += ( dt - drumHz ) * ( 1.0 / ( dTau * sr ) );
        // a real rotor is never perfectly steady: the belt slips a little, the motor wanders, and the
        // horn's pulley is slightly off-centre (a small lurch once per turn)
        const double hJit = 1.0 + 0.011 * hornWander.next() + 0.007 * std::sin( hornAngle );
        const double dJit = 1.0 + 0.008 * drumWander.next();
        hornAngle += dsp::kTwoPi * hornHz * hJit / sr;
        drumAngle -= dsp::kTwoPi * drumHz * dJit / sr; // turns the other way
        if( hornAngle > dsp::kTwoPi ) hornAngle -= dsp::kTwoPi;
        if( drumAngle < 0.0 ) drumAngle += dsp::kTwoPi;
    }

    struct Reflection { float angle, delayMs, gain; };
    static constexpr int kHornTaps = 5, kDrumTaps = 3;
    // direct sound, the blocked second horn mouth, cabinet walls, floor
    static constexpr Reflection kHornRefl[kHornTaps] = { { 0.f, 0.f, 1.f }, { 3.1416f, 0.f, 0.12f }, { 2.2f, 1.35f, 0.34f },
                                                         { -2.0f, 2.6f, 0.24f }, { 3.1416f, 3.9f, 0.16f } };
    static constexpr Reflection kDrumRefl[kDrumTaps] = { { 0.f, 0.f, 1.f }, { 3.1416f, 2.2f, 0.2f }, { 1.6f, 1.1f, 0.15f } };

    // cos and sin of each tap's angle offset seen from each mic (rebuilt when the mic spread changes)
    std::array<std::array<float, kHornTaps>, 2> hornC{}, hornS{};
    std::array<std::array<float, kDrumTaps>, 2> drumC{}, drumS{};
    float shownSpread = -1.f;
    float micD = 0.9f;

    void updateMics()
    {
        if( values[MicSpread] == shownSpread ) return;
        shownSpread = values[MicSpread];
        const double spread = ( 30.0 + values[MicSpread] * 150.0 ) * dsp::kPi / 180.0;
        for( int ch = 0; ch < 2; ++ch )
        {
            const double mic = ( ch == 0 ? -0.5 : 0.5 ) * spread;
            for( int i = 0; i < kHornTaps; ++i )
            {
                hornC[(size_t)ch][(size_t)i] = (float)std::cos( kHornRefl[i].angle - mic );
                hornS[(size_t)ch][(size_t)i] = (float)std::sin( kHornRefl[i].angle - mic );
            }
            for( int i = 0; i < kDrumTaps; ++i )
            {
                drumC[(size_t)ch][(size_t)i] = (float)std::cos( kDrumRefl[i].angle - mic );
                drumS[(size_t)ch][(size_t)i] = (float)std::sin( kDrumRefl[i].angle - mic );
            }
        }
    }

    // One rotor heard by one mic: a direct path and a few reflections off the cabinet, each with
    // its own distance (Doppler) and its own angle to the rotor's mouth (level and brightness).
    template <int N, bool Horn>
    float hearRotor( const dsp::DelayLine& line, dsp::OnePole* lps, float cosA, float sinA, const std::array<float, N>& tc,
                     const std::array<float, N>& ts, const Reflection* refl, float radius, float floorGain )
    {
        const float D    = micD; // mic distance from the rotor axis, metres
        const float k    = (float)( sr / 343.0 );
        const float room = std::sqrt( D / 0.9f ); // further away, the cabinet's reflections count for more
        float       sum  = 0.f;
        for( int i = 0; i < N; ++i )
        {
            const float ca     = cosA * tc[(size_t)i] - sinA * ts[(size_t)i]; // cos(rotor + offset - mic)
            const float dist   = std::sqrt( D * D + radius * radius - 2.f * D * radius * ca );
            const float y      = line.read( dist * k + refl[i].delayMs * 0.001f * (float)sr );
            const float facing = std::clamp( 0.5f + 0.5f * ca, 0.f, 1.f ); // 1 = mouth points at the mic
            // the drum's scoop throws its sound out of one slot: less sharp than the horn, still a clear throb
            const float beam   = Horn ? facing * facing : facing * std::sqrt( facing );
            // close to the cabinet the mouth's swing past the mic is louder (1/distance)
            const float gain   = ( floorGain + ( 1.f - floorGain ) * beam ) * ( D / dist ) * ( i > 0 ? room : 1.f );
            const float bright = Horn ? facing * facing : facing;
            const float dark   = lps[i].lp( y );
            sum += refl[i].gain * gain * ( bright * y + ( 1.f - bright ) * dark );
        }
        return sum;
    }

    void rotary( float x, float& outL, float& outR )
    {
        // 800 Hz crossover (4th order)
        const float lo = xoLp2.process( xoLp1.process( x ) );
        const float hi = xoHp2.process( xoHp1.process( x ) );
        // horn: compression driver (it squashes and grits up when pushed) into the horn's throat
        float h = hornLp.process( hornThroat.process( hornPeak.process( hi ) ) ) * 1.45f;
        h = std::tanh( h * 1.9f ) / 1.9f;
        hornLine.push( h );
        // drum: the 15" woofer runs out of travel on loud low notes, then the wooden box
        float b = drumHp.process( drumBump.process( lo ) );
        b = std::tanh( b * 1.5f ) / 1.5f;
        drumLine.push( drumDip.process( drumPanel.process( drumBox.process( b ) ) ) );
        spinRotors();
        updateMics();

        const float hc = (float)std::cos( hornAngle ), hs = (float)std::sin( hornAngle );
        const float dc = (float)std::cos( drumAngle ), ds = (float)std::sin( drumAngle );
        float       hornOut[2], drumOut[2];
        for( int ch = 0; ch < 2; ++ch )
        {
            hornOut[ch] = hearRotor<kHornTaps, true>( hornLine, hornTapLp.data() + ch * kHornTaps, hc, hs, hornC[(size_t)ch],
                                                      hornS[(size_t)ch], kHornRefl, 0.17f, 0.16f );
            drumOut[ch] = hearRotor<kDrumTaps, false>( drumLine, drumTapLp.data() + ch * kDrumTaps, dc, ds, drumC[(size_t)ch],
                                                       drumS[(size_t)ch], kDrumRefl, 0.10f, 0.2f );
        }
        const float hd = values[HornDrum];
        const float hg = std::sqrt( std::clamp( hd, 0.f, 1.f ) ) * 1.41f;
        const float dg = std::sqrt( std::clamp( 1.f - hd, 0.f, 1.f ) ) * 1.41f;
        // the sound bounces around inside the cabinet before it gets out through the louvres
        outL = apL2.process( apL1.process( 0.62f * ( hg * hornOut[0] + dg * drumOut[0] ) ) );
        outR = apR2.process( apR1.process( 0.62f * ( hg * hornOut[1] + dg * drumOut[1] ) ) );
    }

    // ================================================================ the whole chain, one sample
    int subPos = 0;

    void tick( float& outL, float& outR )
    {
        if( subPos == 0 ) updateMixes();
        subPos = ( subPos + 1 ) % kSubBlock;
        if( !busy.empty() ) advanceContacts();

        // one motor drives every wheel: pitch bend bends the whole generator
        bend += ( bendTarget - bend ) * bendCoef;
        const int   br     = kBendRanges[std::clamp( (int)std::lround( values[BendRange] ), 0, 5 )];
        const float factor = br == 0 ? 1.f : std::exp2( bend * (float)br / 12.f );

        float upper = 0.f, lower = 0.f, pedal = 0.f, percSum = 0.f, bg = 0.f;
        auto& U = man[0];
        auto& Lm = man[1];
        auto& P = man[2];
        for( int w = 1; w <= kWheels; ++w )
        {
            float ph = wheelPhase[(size_t)w] + wheelInc[(size_t)w] * factor;
            ph -= (float)(int)ph;
            wheelPhase[(size_t)w] = ph;
            const float  fi  = ph * (float)kTable;
            const int    ii  = (int)fi;
            const float* tb  = waves.data() + ( (size_t)w * ( kTable + 1 ) + (size_t)ii ) * 2;
            const float  a0  = tb[0] + ageMix * tb[1], a1 = tb[2] + ageMix * tb[3];
            const float  s   = a0 + ( fi - (float)ii ) * ( a1 - a0 );

            U.mix[(size_t)w] += U.mixStep[(size_t)w];
            Lm.mix[(size_t)w] += Lm.mixStep[(size_t)w];
            P.mix[(size_t)w] += P.mixStep[(size_t)w];
            U.perc[(size_t)w] += U.percStep[(size_t)w];
            upper += s * U.mix[(size_t)w];
            lower += s * Lm.mix[(size_t)w];
            pedal += s * P.mix[(size_t)w];
            percSum += s * U.perc[(size_t)w];
            bg += s * wheelLevel[(size_t)w];
        }

        // percussion: charged only when every upper key was up; decays while held
        const bool percOn = values[PercOn] >= 0.5f;
        if( percTrigger )
        {
            percTrigger = false;
            if( percOn ) percEnv = 1.f;
        }
        const float percTau = values[PercDecay] >= 0.5f ? 0.65f : 0.15f; // fades out in ~1 s / ~4.5 s
        percEnv *= 1.f - (float)( 1.0 / ( percTau * sr ) );
        const float percGain = percOn ? ( values[PercVolume] >= 0.5f ? 0.55f : 1.15f ) : 0.f;
        const float perc = percSum * percEnv * percGain;

        // key click noise (busbar spit), filtered
        clickEnv = clickEnv * ( 1.f - (float)( 1.0 / ( 0.0012 * sr ) ) ) + clickNoise;
        clickNoise = 0.f;
        const float spit = clickBp.process( noiseRng.bi() * clickEnv );

        // generator hum, only while playing (fades out a couple of seconds after the last key)
        const bool anyHeld = keysHeld() > 0;
        humEnv += ( ( anyHeld ? 1.f : 0.f ) - humEnv ) * (float)( 1.0 / ( ( anyHeld ? 0.05 : 1.5 ) * sr ) );
        const float humSig = bg * hum * humEnv;

        // vibrato scanner on the manuals switched to it; percussion bypasses it
        const bool  vu = values[VibUpper] >= 0.5f, vl = values[VibLower] >= 0.5f;
        const float toScan = ( vu ? upper : 0.f ) + ( vl ? lower : 0.f );
        const float dry    = ( vu ? 0.f : upper ) + ( vl ? 0.f : lower );
        const float scanned = scanner( toScan ); // keeps turning even when nothing goes through it
        float organ = ( dry + ( vu || vl ? scanned : 0.f ) + perc + pedal * 0.9f + humSig + spit ) * 0.085f;

        // expression pedal (with the organ's bass-heavy taper at low settings) then tube drive
        float swellTarget = values[Swell] * expression * wheelSwell;
        swellNow += ( swellTarget - swellNow ) * knobCoef;
        driveNow += ( std::min( 1.f, values[Drive] + wheelDrive * 0.6f ) - driveNow ) * knobCoef;
        volNow   += ( values[Volume] - volNow ) * knobCoef;
        const float e      = std::clamp( swellNow, 0.f, 1.f );
        const float swellDb = -38.f * std::pow( 1.f - e, 1.5f );
        const float shelfDb = 7.f * ( 1.f - e );
        if( std::fabs( shelfDb - lastShelfDb ) > 0.25f )
        {
            swellShelf.lowShelf( 220.0, shelfDb, sr );
            lastShelfDb = shelfDb;
        }
        organ = swellShelf.process( preHp.process( organ ) ) * std::pow( 10.f, swellDb / 20.f );

        // the cabinet's valve amp (122 or 145), with a breath of its own hiss and hum while playing
        amp.set( driveNow, (int)std::lround( values[AmpModel] ) );
        humPhase += 60.0 / sr;
        if( humPhase >= 1.0 ) humPhase -= 1.0;
        const float noise = humEnv * ( 0.3f + values[Age] ) *
                            ( 0.00006f * hissRng.bi() + 0.00004f * (float)std::sin( dsp::kTwoPi * humPhase ) );
        float y = amp.process( organ * 1.25f ) + noise;
        y = toneShelf.process( y );

        // rotary cabinet (crossfades to a plain speaker when switched off)
        const float rotTarget = values[Rotary] >= 0.5f ? 1.f : 0.f;
        rotaryMix += ( rotTarget - rotaryMix ) * knobCoef;
        float l = 0.f, r = 0.f;
        rotary( y, l, r );
        const float direct = directLp.process( directHp.process( y ) ) * 0.9f;
        l = rotaryMix * l + ( 1.f - rotaryMix ) * direct;
        r = rotaryMix * r + ( 1.f - rotaryMix ) * direct;

        // a little room around the cabinet
        roomLine.push( 0.5f * ( l + r ) );
        static const float tapsL[4] = { 7.3f, 13.9f, 21.1f, 29.7f }, tapsR[4] = { 8.9f, 16.3f, 23.6f, 33.1f };
        static const float tapG[4]  = { 0.55f, 0.42f, 0.3f, 0.22f };
        float rl = 0.f, rr = 0.f;
        for( int i = 0; i < 4; ++i )
        {
            rl += tapG[i] * roomLine.tap( (int)( tapsL[i] * 0.001 * sr ) );
            rr += tapG[i] * roomLine.tap( (int)( tapsR[i] * 0.001 * sr ) );
        }
        const float room = values[Room] * 0.55f;
        l += room * roomLp.lp( rl );
        r += room * roomLp2.lp( rr );

        const float vol = 2.0f * volNow * volNow;
        outL = l * vol;
        outR = r * vol;
    }
};

} // namespace openbeat::organ
