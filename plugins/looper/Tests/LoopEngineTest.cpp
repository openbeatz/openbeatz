// Checks the looper engine without any screen or sound card: recording, closing on the bar, playback,
// quantized launch / stop, MIDI loops, overdub + undo, long-press clear, pause and resume.
// Build: cmake -S plugins/looper -B build/looper -DOBZ_BUILD_TESTS=ON && cmake --build build/looper
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "LoopEngine.h"
#include <iostream>

using namespace obzloop;

static int failures = 0;
#define CHECK( cond, what )                                                                          \
    do {                                                                                             \
        if( !( cond ) ) { ++failures; std::cout << "FAIL: " << what << "  (line " << __LINE__ << ")\n"; } \
        else std::cout << "ok:   " << what << "\n";                                                  \
    } while( 0 )

constexpr double Rate = 48000.0;
constexpr int Block = 256;

struct Rig
{
    LoopEngine e;
    std::array<juce::MidiBuffer, MaxInstruments> loopMidi;
    juce::AudioBuffer<float> keys{ 2, Block }, out{ 2, Block };
    juce::MidiBuffer live;
    juce::int64 t = 0;
    std::vector<float> outL;                 // everything the loops played (left)
    std::vector<std::pair<juce::int64, juce::MidiMessage>> loopNotes; // what MIDI loops sent to instrument 0
    std::function<float( juce::int64 )> signal = []( juce::int64 ) { return 0.f; };

    Rig() { e.prepare( Rate, Block, 60.0 ); e.setTempo( 120.0 ); run( 1 ); } // 120 BPM: a bar = 2 s = 96000 samples

    void run( int blocks )
    {
        for( int b = 0; b < blocks; ++b )
        {
            for( int i = 0; i < Block; ++i ) keys.setSample( 0, i, signal( t + i ) ), keys.setSample( 1, i, signal( t + i ) );
            e.beginBlock( Block, live, 0, loopMidi );
            live.clear();
            for( const auto m : loopMidi[0] ) loopNotes.push_back( { t + m.samplePosition, m.getMessage() } );
            out.clear();
            e.endBlock( keys, nullptr, out );
            outL.insert( outL.end(), out.getReadPointer( 0 ), out.getReadPointer( 0 ) + Block );
            t += Block;
        }
    }
    void runSamples( juce::int64 n ) { run( (int)( ( n + Block - 1 ) / Block ) ); }
};

int main()
{
    constexpr juce::int64 Bar = 96000;
    {
        std::cout << "-- audio loop: first press starts recording at once, second press closes on the bar\n";
        Rig r;
        r.signal = []( juce::int64 s ) { return std::sin( (float)s * 0.01f ) * 0.5f; };
        r.e.pressPad( 0 );
        const auto start = r.t;
        r.run( 1 );
        r.e.releasePad( 0 );
        CHECK( r.e.isRunning(), "transport started" );
        CHECK( r.e.clip( 0 ).state == ClipState::Recording, "clip 1 records" );
        r.runSamples( Bar + Bar / 3 );          // 1.33 bars in
        r.e.pressPad( 0 );
        r.run( 1 );
        r.e.releasePad( 0 );
        CHECK( r.e.clip( 0 ).pending == Pending::Close, "close waits for the bar" );
        r.runSamples( Bar );
        CHECK( r.e.clip( 0 ).state == ClipState::Playing, "now looping" );
        CHECK( r.e.clip( 0 ).bars == 2, "rounded up to 2 bars (got " + std::to_string( r.e.clip( 0 ).bars ) + ")" );
        r.signal = []( juce::int64 ) { return 0.f; };
        r.runSamples( 2 * Bar + Block );
        // the loop played the recorded sine back, exactly 2 bars after it was recorded (seam aside)
        double err = 0, ref = 0;
        for( juce::int64 i = 1000; i < 2 * Bar - 1000; i += 7 )
        {
            const auto played = r.outL[(size_t)( start + 2 * Bar + i )];
            const auto want = std::sin( (float)( start + i ) * 0.01f ) * 0.5f * 0.8f * 0.8f; // track 0.8 x master 0.8
            err += std::abs( played - want );
            ref += std::abs( want );
        }
        CHECK( err / ref < 0.01, "playback matches the recording (error " + std::to_string( err / ref ) + ")" );
        CHECK( r.e.memoryUsed() > 0.f, "uses loop memory" );

        std::cout << "-- stop on the bar, play on the bar\n";
        r.runSamples( Bar / 2 );
        r.e.pressPad( 0 );
        r.run( 1 );
        r.e.releasePad( 0 );
        CHECK( r.e.clip( 0 ).pending == Pending::Stop, "stop queued" );
        r.runSamples( Bar );
        CHECK( r.e.clip( 0 ).state == ClipState::Stopped, "stopped" );
        r.e.pressPad( 0 );
        r.run( 1 );
        r.e.releasePad( 0 );
        CHECK( r.e.clip( 0 ).pending == Pending::Play, "play queued" );
        r.runSamples( Bar );
        CHECK( r.e.clip( 0 ).state == ClipState::Playing, "playing again" );

        std::cout << "-- a second press on a queued clip cancels\n";
        r.e.pressPad( 1 );
        r.run( 1 );
        r.e.releasePad( 1 );
        CHECK( r.e.clip( 1 ).pending == Pending::Record, "record queued on track 2" );
        r.e.pressPad( 1 );
        r.run( 1 );
        r.e.releasePad( 1 );
        CHECK( r.e.clip( 1 ).pending == Pending::None && r.e.clip( 1 ).state == ClipState::Empty, "cancelled" );

        std::cout << "-- tempo is locked while there are loops\n";
        r.e.setTempo( 90 );
        r.run( 1 );
        CHECK( std::abs( r.e.tempo() - 120.0 ) < 0.01, "still 120 BPM" );

        std::cout << "-- overdub and undo\n";
        r.e.selectTrack( 0 );
        r.e.toggleOverdub();
        r.signal = []( juce::int64 ) { return 0.25f; };
        r.run( 1 );
        CHECK( r.e.clip( 0 ).overdub, "overdubbing" );
        r.runSamples( Bar );
        r.e.toggleOverdub();
        r.signal = []( juce::int64 ) { return 0.f; };
        r.run( 1 );
        CHECK( !r.e.clip( 0 ).overdub, "overdub off" );
        auto level = [&]( juce::int64 len ) { // average of the last len samples
            double s = 0;
            for( auto i = r.outL.size() - (size_t)len; i < r.outL.size(); ++i ) s += r.outL[i];
            return s / (double)len;
        };
        r.runSamples( 2 * Bar );
        const double withDub = level( 2 * Bar );
        r.e.undo();
        r.run( 1 );
        r.runSamples( 2 * Bar );
        const double undone = level( 2 * Bar );
        CHECK( withDub > 0.05 && std::abs( undone ) < 0.01, "undo takes the overdub away (" + std::to_string( withDub ) + " -> " + std::to_string( undone ) + ")" );
        r.e.redo();
        r.run( 1 );
        r.runSamples( 2 * Bar );
        CHECK( std::abs( level( 2 * Bar ) - withDub ) < 0.01, "redo puts it back" );

        std::cout << "-- a fader jump glides instead of clicking\n";
        r.e.setTrackVolume( 0, 0.f );
        const auto before = r.outL.size();
        r.run( 40 );
        float worst = 0;
        for( auto i = before + 1; i < r.outL.size(); ++i ) worst = std::max( worst, std::abs( r.outL[i] - r.outL[i - 1] ) );
        CHECK( worst < 0.01f && std::abs( r.outL.back() ) < 0.001f, "volume glides down (largest step " + std::to_string( worst ) + ")" );
        r.e.setTrackVolume( 0, 0.8f );
        r.run( 40 );

        std::cout << "-- long press clears\n";
        r.e.pressPad( 0 );
        r.runSamples( (juce::int64)( Rate * 0.8 ) );
        r.e.releasePad( 0 );
        r.run( 4 );
        CHECK( r.e.clip( 0 ).state == ClipState::Empty, "cleared" );
        CHECK( r.e.memoryUsed() == 0.f, "memory back" );
    }
    {
        std::cout << "-- MIDI loop: notes come back on the same instrument, in time\n";
        Rig r;
        r.e.setTrackMidi( 2, true );
        r.e.setRecordBars( 1 ); // fixed length: closes by itself
        r.e.pressPad( 2 );
        r.run( 1 );
        r.e.releasePad( 2 );
        const auto start = r.t - Block;
        CHECK( r.e.clip( 2 ).state == ClipState::Recording && r.e.clip( 2 ).midi, "MIDI clip records" );
        r.runSamples( 24000 - Block );
        const auto noteAt = r.t + 10;
        r.live.addEvent( juce::MidiMessage::noteOn( 1, 60, (juce::uint8)100 ), 10 );
        r.run( 1 );
        r.runSamples( 12000 );
        r.live.addEvent( juce::MidiMessage::noteOff( 1, 60 ), 0 );
        r.run( 1 );
        r.runSamples( Bar );
        CHECK( r.e.clip( 2 ).state == ClipState::Playing, "closed after 1 bar and plays" );
        r.runSamples( Bar );
        bool found = false;
        for( auto& [at, m] : r.loopNotes )
            if( m.isNoteOn() && m.getNoteNumber() == 60 && std::llabs( at - ( noteAt + Bar ) ) <= 1 ) found = true;
        CHECK( found, "note 60 played back exactly one bar later" );
        CHECK( r.e.instrumentInUse( 0 ), "instrument 1 is kept running" );
        juce::ignoreUnused( start );

        std::cout << "-- stop all on the bar, then pause / resume\n";
        r.e.stopAll();
        r.run( 1 );
        r.runSamples( Bar );
        CHECK( r.e.clip( 2 ).state == ClipState::Stopped, "stopped by Stop" );
        bool offSent = false;
        for( auto& [at, m] : r.loopNotes ) offSent |= m.isNoteOff();
        CHECK( offSent, "note offs sent" );
        r.e.pressPad( 2 );
        r.run( 1 );
        r.e.releasePad( 2 );
        r.runSamples( Bar + Block );
        CHECK( r.e.clip( 2 ).state == ClipState::Playing, "playing again" );
        r.e.togglePlay();
        r.run( 8 );
        CHECK( !r.e.isRunning(), "paused" );
        r.e.togglePlay();
        r.run( 1 );
        CHECK( r.e.isRunning() && r.e.clip( 2 ).state == ClipState::Playing, "resumed" );
    }
    {
        std::cout << "-- count-in: recording starts after one bar of clicks\n";
        Rig r;
        r.e.setCountIn( true );
        r.e.pressPad( 5 );
        r.run( 1 );
        r.e.releasePad( 5 );
        CHECK( r.e.isCountingIn() && r.e.clip( 5 ).pending == Pending::Record, "counting in" );
        r.runSamples( Bar );
        CHECK( r.e.clip( 5 ).state == ClipState::Recording && !r.e.isCountingIn(), "recording after the count-in" );
        float peak = 0;
        for( size_t i = 0; i < (size_t)Bar; ++i ) peak = std::max( peak, std::abs( r.outL[i + Block] ) );
        CHECK( peak > 0.1f, "click heard" );
    }
    std::cout << ( failures == 0 ? "ALL PASSED\n" : "FAILURES: " + std::to_string( failures ) + "\n" );
    return failures == 0 ? 0 : 1;
}
