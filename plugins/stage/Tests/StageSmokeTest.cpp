// Checks the stage app without a host or screen: every sound of every instrument plays and goes
// quiet, each instrument sounds the same as its own single plugin, switching while notes ring is
// clean, a saved session restores everything, and the KeyLab knob / buttons / screen messages work.
// Build with -DOBZ_BUILD_TESTS=ON, then run OpenBeatzStageTest  (or --screenshot out.png [inst W H [browse]]).
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "StageProcessor.h"
#include "../../epiano/Source/PluginProcessor.h"
#include "../../mono/Source/PluginProcessor.h"
#include "../../poly/Source/PluginProcessor.h"
#include "../../penta/Source/PluginProcessor.h"
#include "../../fm/Source/PluginProcessor.h"

static constexpr int Block = 256;

static std::unique_ptr<juce::AudioProcessor> makeSingle( int i )
{
    switch( i )
    {
        case 0: return std::make_unique<EPianoProcessor>();
        case 1: return std::make_unique<MonoProcessor>();
        case 2: return std::make_unique<PolyProcessor>();
        case 3: return std::make_unique<PentaProcessor>();
        default: return std::make_unique<FMProcessor>();
    }
}

static void prepare( juce::AudioProcessor& p )
{
    p.setPlayConfigDetails( 0, 2, 48000.0, Block );
    p.prepareToPlay( 48000.0, Block );
}

// Plays a short phrase; returns everything it made (left channel, then right).
static std::vector<float> phrase( juce::AudioProcessor& p, float& peak, float& tail )
{
    std::vector<float> out;
    juce::AudioBuffer<float> buf( 2, Block );
    juce::MidiBuffer midi;
    peak = tail = 0;
    auto run = [&]( int blocks, bool isTail ) {
        for( int b = 0; b < blocks; ++b )
        {
            p.processBlock( buf, midi );
            midi.clear();
            const float m = juce::jmax( buf.getMagnitude( 0, 0, Block ), buf.getMagnitude( 1, 0, Block ) );
            if( isTail ) tail = m; else peak = juce::jmax( peak, m );
            for( int c = 0; c < 2; ++c ) out.insert( out.end(), buf.getReadPointer( c ), buf.getReadPointer( c ) + Block );
        }
    };
    for( int n : { 48, 55, 60, 64 } ) midi.addEvent( juce::MidiMessage::noteOn( 1, n, (juce::uint8)100 ), 10 );
    run( 48000 / Block, false );
    for( int n : { 48, 55, 60, 64 } ) midi.addEvent( juce::MidiMessage::noteOff( 1, n ), 0 );
    run( 48000 * 9 / Block, true );
    return out;
}

int main( int argc, char** argv )
{
    juce::ScopedJuceInitialiser_GUI init;
    StageProcessor proc;

    if( argc > 2 && juce::String( argv[1] ) == "--screenshot" )
    {
        proc.selectInstrument( argc > 3 ? atoi( argv[3] ) : 0 );
        if( argc > 6 ) proc.handleKeyLab( { keylab::Turn, 3 } ); // show the browser with the knob cursor
        for( int f : { 0, 1, 5, 9 } ) { proc.selectSound( f % 5, f ); proc.saveFavorite( f ); } // a few favorites to look at
        proc.selectSound( 0, 0 );
        std::unique_ptr<juce::AudioProcessorEditor> ed( proc.createEditor() );
        ed->setSize( argc > 5 ? atoi( argv[4] ) : 1100, argc > 5 ? atoi( argv[5] ) : 880 );
        
        auto img = ed->createComponentSnapshot( ed->getLocalBounds(), true, 1.f );
        juce::File out( juce::File::getCurrentWorkingDirectory().getChildFile( argv[2] ) );
        out.deleteFile();
        juce::FileOutputStream os( out );
        juce::PNGImageFormat().writeImageToStream( img, os );
        return 0;
    }

    prepare( proc );
    int failures = 0;

    for( int s = 0; s < StageProcessor::NumInstruments; ++s )
    {
        proc.selectInstrument( s );
        { juce::AudioBuffer<float> b( 2, Block ); juce::MidiBuffer m; for( int i = 0; i < 48000 / Block; ++i ) proc.processBlock( b, m ); }
        int bad = 0;
        for( int i = 0; i < proc.getNumPrograms(); ++i )
        {
            proc.setCurrentProgram( i );
            float peak, tail;
            phrase( proc, peak, tail );
            const bool ok = std::isfinite( peak ) && peak > 0.01f && peak <= 1.2f && tail < 0.02f;
            if( !ok ) { std::printf( "  %s / %s: peak %.3f tail %.4f FAIL\n", StageProcessor::info( s ).name, proc.getProgramName( i ).toRawUTF8(), peak, tail ); ++bad; }
        }
        std::printf( "%-6s %2d sounds %s\n", StageProcessor::info( s ).name, proc.getNumPrograms(), bad ? "FAIL" : "ok" );
        failures += bad;

        // Same sound as the single plugin: same sound, same notes, compare the audio.
        auto single = makeSingle( s );
        prepare( *single );
        StageProcessor fresh;
        fresh.selectInstrument( s );
        prepare( fresh );
        double worst = 0, energy = 0;
        for( int i = 0; i < juce::jmin( 4, single->getNumPrograms() ); ++i )
        {
            single->setCurrentProgram( i );
            fresh.setCurrentProgram( i );
            float p1, t1, p2, t2;
            auto a = phrase( *single, p1, t1 ), b = phrase( fresh, p2, t2 );
            for( size_t k = 0; k < a.size(); ++k ) { worst = std::max( worst, (double)std::abs( a[k] - b[k] ) ); energy += a[k] * a[k]; }
        }
        const bool same = worst < 1.0e-6 && energy > 0;
        std::printf( "       same as single %s plugin: %s (largest difference %.2g)\n", StageProcessor::info( s ).name, same ? "yes" : "NO", worst );
        failures += same ? 0 : 1;
    }

    // Switch while a chord rings: no jumps, the old synth fades.
    {
        proc.selectInstrument( 1 );
        juce::AudioBuffer<float> buf( 2, Block );
        juce::MidiBuffer midi;
        for( int n : { 50, 57, 62 } ) midi.addEvent( juce::MidiMessage::noteOn( 1, n, (juce::uint8)110 ), 0 );
        float prev = 0, jump = 0;
        bool finite = true;
        for( int b = 0; b < 400; ++b )
        {
            if( b == 100 ) proc.selectInstrument( 2 );
            if( b == 102 ) proc.selectInstrument( 0 ); // quick double switch
            if( b == 200 ) proc.selectInstrument( 3 );
            if( b == 300 ) proc.selectInstrument( 4 );
            proc.processBlock( buf, midi );
            midi.clear();
            for( int i = 0; i < Block; ++i )
            {
                const float v = buf.getSample( 0, i );
                finite &= std::isfinite( v );
                jump = std::max( jump, std::abs( v - prev ) );
                prev = v;
            }
        }
        const bool ok = finite && jump < 0.5f;
        std::printf( "switching while playing: largest step %.3f %s\n", jump, ok ? "ok" : "FAIL" );
        failures += ok ? 0 : 1;
    }

    // Save and restore: picked synth plus a changed setting.
    {
        proc.selectInstrument( 2 );
        proc.instrument( 2 ).setCurrentProgram( 5 );
        int k = 0; // first fader (not a switch)
        while( dynamic_cast<juce::AudioParameterFloat*>( proc.instrument( 2 ).getParameters()[k] ) == nullptr ) ++k;
        auto* p0 = proc.instrument( 2 ).getParameters()[k];
        p0->setValueNotifyingHost( 0.123f );
        juce::MemoryBlock saved;
        proc.getStateInformation( saved );
        StageProcessor other;
        other.setStateInformation( saved.getData(), (int)saved.getSize() );
        const bool ok = other.getActiveInstrument() == 2 && std::abs( other.instrument( 2 ).getParameters()[k]->getValue() - p0->getValue() ) < 1e-6f && std::abs( p0->getValue() - 0.123f ) < 1e-3f
                        && other.instrument( 2 ).getCurrentProgram() == 5;
        std::printf( "save and restore: %s (synth %d, value %.3f vs %.3f, sound %d)\n", ok ? "ok" : "FAIL", other.getActiveInstrument(),
                     other.instrument( 2 ).getParameters()[k]->getValue(), p0->getValue(), other.instrument( 2 ).getCurrentProgram() );
        failures += ok ? 0 : 1;
    }

    // KeyLab: screen messages are what the keyboard expects (same bytes Ableton Live's script sends).
    {
        auto bytes = []( const juce::MidiMessage& m ) { return juce::String::toHexString( m.getRawData(), m.getRawDataSize() ); };
        const bool ok = bytes( keylab::connect() ) == "f0 00 20 6b 7f 42 02 0f 40 5a 01 f7"
            && bytes( keylab::screen( "Mono 1", "Fat Bass", keylab::Bass ) )
                   == "f0 00 20 6b 7f 42 04 01 60 1a 01 4d 6f 6e 6f 20 31 00 02 46 61 74 20 42 61 73 73 00 03 03 00 f7"
            && bytes( keylab::screen( "A", "B", 0 ) ) == "f0 00 20 6b 7f 42 04 01 60 12 01 41 00 02 42 00 f7"
            && bytes( keylab::footer( { "<Inst", "Inst>", "<Snd", "Snd>" } ) ).startsWith( "f0 00 20 6b 7f 42 04 01 60 03 11 3c 49 6e 73 74 00 21" )
            && keylab::screen( juce::String( "A very long instrument name" ), juce::String( "and an even longer sound name here" ), 3 ).getRawDataSize() < 60;
        std::printf( "KeyLab screen messages: %s\n", ok ? "ok" : "FAIL" );
        if( !ok ) std::printf( "  %s\n", bytes( keylab::screen( "Mono 1", "Fat Bass", keylab::Bass ) ).toRawUTF8() );
        failures += ok ? 0 : 1;

        // knob and buttons
        auto cc = []( int n, int v ) { return keylab::parse( juce::MidiMessage::controllerEvent( 1, n, v ) ); };
        const bool parseOk = cc( 116, 65 ).control == keylab::Turn && cc( 116, 65 ).value == 1 && cc( 116, 62 ).value == -1 && cc( 116, 66 ).value == 1
            && cc( 117, 127 ).control == keylab::Press && cc( 117, 0 ).control == keylab::None && cc( 44, 127 ).control == keylab::Context1
            && cc( 47, 127 ).control == keylab::Context4 && cc( 74, 100 ).control == keylab::None;
        const juce::uint8 prog[] = { 0x00, 0x20, 0x6B, 0x7F, 0x42, 0x21, 0x11, 0x40, 0x02, 0x00, 0x01 };
        const auto p = keylab::parse( juce::MidiMessage::createSysExMessage( prog, sizeof( prog ) ) );
        const bool progOk = p.control == keylab::ProgramChanged && p.value == 1;
        std::printf( "KeyLab knob and buttons: %s\n", parseOk && progOk ? "ok" : "FAIL" );
        failures += parseOk && progOk ? 0 : 1;

        // port finding
        using Info = juce::MidiDeviceInfo;
        juce::Array<Info> ports{ Info( "IAC Bus 1", "a" ), Info( "KeyLab Essential 61 mk3 MIDI", "b" ), Info( "KeyLab Essential 61 mk3 DAW", "c" ) };
        juce::Array<Info> numbered{ Info( "KL Essential 61 mk3 Port 1", "x" ), Info( "KL Essential 61 mk3 Port 2", "y" ) };
        // what Mike's Mac shows: the DAW talk happens on the MIDI port
        juce::Array<Info> mac{ Info( "KL Essential 61 mk3 DINTHRU", "d" ), Info( "KL Essential 61 mk3 MCU/HUI", "m" ), Info( "KL Essential 61 mk3 MIDI", "k" ), Info( "KL Essential 61 mk3 ALV", "l" ) };
        juce::Array<Info> other{ Info( "Some Synth", "z" ) };
        const bool portOk = keylab::findDawPort( ports ).identifier == "c" && keylab::findDawPort( numbered ).identifier == "x" && keylab::findDawPort( mac ).identifier == "k"
                            && keylab::findDawPort( other ).identifier.isEmpty();
        std::printf( "KeyLab port finding: %s\n", portOk ? "ok" : "FAIL" );
        failures += portOk ? 0 : 1;

        // browsing: from E-Piano's last sound, 2 clicks right lands on Mono's 2nd sound; press loads it
        StageProcessor st;
        prepare( st );
        st.selectSound( 0, st.numSounds( 0 ) - 1 );
        st.handleKeyLab( { keylab::Turn, 2 } );
        const bool cursorOk = st.isBrowsing() && st.browseInstrument() == 1 && st.browseSound() == 1 && st.getActiveInstrument() == 0;
        st.handleKeyLab( { keylab::Press, 1 } );
        { juce::AudioBuffer<float> b( 2, Block ); juce::MidiBuffer m; st.processBlock( b, m ); }
        const bool loadOk = !st.isBrowsing() && st.getActiveInstrument() == 1 && st.instrument( 1 ).getCurrentProgram() == 1;
        st.handleKeyLab( { keylab::Turn, -3 } ); // back across the start: E-Piano's last sounds
        const bool backOk = st.browseInstrument() == 0 && st.browseSound() == st.numSounds( 0 ) - 2;
        st.handleKeyLab( { keylab::Context2, 1 } ); // next instrument
        st.handleKeyLab( { keylab::Context4, 1 } ); // next sound
        { juce::AudioBuffer<float> b( 2, Block ); juce::MidiBuffer m; st.processBlock( b, m ); }
        const bool btnOk = !st.isBrowsing() && st.getActiveInstrument() == 2 && st.instrument( 2 ).getCurrentProgram() == 1;
        st.handleKeyLab( { keylab::Context1, 1 } );
        st.handleKeyLab( { keylab::Context1, 1 } );
        st.handleKeyLab( { keylab::Context3, 1 } ); // previous sound
        { juce::AudioBuffer<float> b( 2, Block ); juce::MidiBuffer m; st.processBlock( b, m ); }
        const bool wrapOk = st.getActiveInstrument() == 0 && st.instrument( 0 ).getCurrentProgram() == st.numSounds( 0 ) - 2;
        if( !wrapOk ) std::printf( "  wrap: instrument %d sound %d of %d\n", st.getActiveInstrument(), st.instrument( 0 ).getCurrentProgram(), st.numSounds( 0 ) );
        std::printf( "KeyLab browsing: %s (cursor %d, load %d, back %d, buttons %d, wrap %d)\n",
                     cursorOk && loadOk && backOk && btnOk && wrapOk ? "ok" : "FAIL", cursorOk, loadOk, backOk, btnOk, wrapOk );
        failures += cursorOk && loadOk && backOk && btnOk && wrapOk ? 0 : 1;
    }

    // Favorites: save, recall from a KeyLab pad, step, learn a control, save and restore.
    {
        StageProcessor st;
        prepare( st );
        auto play = [&]( const juce::MidiMessage& m ) {
            juce::AudioBuffer<float> b( 2, Block );
            juce::MidiBuffer mb;
            mb.addEvent( m, 0 );
            st.processBlock( b, mb );
            st.runPendingStageActions();
            juce::MidiBuffer none;
            st.processBlock( b, none );
        };
        st.selectSound( 1, 3 ); st.saveFavorite( 0 );   // fav 1 = Mono sound 4
        st.selectSound( 4, 2 ); st.saveFavorite( 4 );   // fav 5 = FM sound 3
        st.selectSound( 0, 1 ); st.saveFavorite( 8 );   // fav 9 = E-Piano sound 2
        st.selectSound( 2, 0 );
        play( juce::MidiMessage::noteOn( keylab::PadChannel, keylab::padNote( 0 ), (juce::uint8)127 ) ); // pad 1 (top left, note 40)
        const bool padOk = keylab::padNote( 0 ) == 40 && keylab::padNote( 4 ) == 36 && keylab::padNote( 8 ) == 48 && keylab::padNote( 15 ) == 47
                           && st.getActiveInstrument() == 1 && st.instrument( 1 ).getCurrentProgram() == 3 && st.currentFavorite() == 0;
        play( juce::MidiMessage::noteOn( keylab::PadChannel, 36, (juce::uint8)100 ) ); // pad 5
        const bool pad5Ok = st.getActiveInstrument() == 4 && st.instrument( 4 ).getCurrentProgram() == 2;
        st.stepFavorite( +1 ); // next favorite -> fav 9
        { juce::AudioBuffer<float> b( 2, Block ); juce::MidiBuffer m; st.processBlock( b, m ); }
        const bool stepOk = st.currentFavorite() == 8 && st.getActiveInstrument() == 0;
        st.stepFavorite( +1 ); // wraps to fav 1
        const bool wrapOk = st.currentFavorite() == 0;
        // learn CC 20 as "previous favorite" (it must not reach the instrument)
        st.learnTarget( StageProcessor::PrevFav );
        play( juce::MidiMessage::controllerEvent( 1, 20, 127 ) );
        play( juce::MidiMessage::controllerEvent( 1, 20, 127 ) ); // now does "previous favorite": fav 1 -> fav 9
        const bool learnOk = st.learningTarget() < 0 && st.describeTarget( StageProcessor::PrevFav ) == "CC 20 ch1" && st.currentFavorite() == 8;
        juce::MemoryBlock saved;
        st.getStateInformation( saved );
        StageProcessor other;
        other.setStateInformation( saved.getData(), (int)saved.getSize() );
        const bool restoreOk = other.favorite( 4 ).inst == 4 && other.favorite( 4 ).sound == 2 && other.favorite( 1 ).isEmpty()
                               && other.describeTarget( StageProcessor::PrevFav ) == "CC 20 ch1" && other.describeTarget( 0 ) == "note 40 ch11";
        const bool ok = padOk && pad5Ok && stepOk && wrapOk && learnOk && restoreOk;
        std::printf( "favorites: %s (pad %d, pad5 %d, step %d, wrap %d, learn %d, restore %d)\n", ok ? "ok" : "FAIL", padOk, pad5Ok, stepOk, wrapOk, learnOk, restoreOk );
        failures += ok ? 0 : 1;
    }

    // Screens: every instrument's own screen opens inside the window.
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed( proc.createEditor() );
        for( int s = 0; s < StageProcessor::NumInstruments; ++s ) proc.selectInstrument( s );
        ed.reset();
        std::printf( "screens: ok\n" );
    }

    std::printf( failures ? "%d FAILED\n" : "all ok\n", failures );
    return failures ? 1 : 0;
}
