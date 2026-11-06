// Runs the whole OB SPL3000 plugin without a host: the starter beat plays, KeyLab pads / transport /
// knobs do their thing, MIDI Learn, saving and loading a session (with an imported sound), importing a
// WAV, exporting the beat. Also draws the screen and renders demo beats.
//   OBSPL3000Test                                  checks
//   OBSPL3000Test --screenshot f.png [W H [tab]]   tab: sample, steps, setup, learn
//   OBSPL3000Test --demos <folder>                 demo WAVs
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "MediaImport.h"
#include "Kits.h"

using namespace obzspl;

static int failures = 0;
static void check( bool ok, const char* what )
{
    std::printf( "%-58s %s\n", what, ok ? "ok" : "FAIL" );
    if( !ok ) ++failures;
}

constexpr double SR = 48000.0;
constexpr int Block = 256;

static float run( SplProcessor& p, double seconds, juce::MidiBuffer* first = nullptr, juce::AudioBuffer<float>* record = nullptr )
{
    juce::AudioBuffer<float> buf( 2, Block );
    juce::MidiBuffer midi;
    float peak = 0;
    const int blocks = (int)( seconds * SR / Block ) + 1;
    for( int b = 0; b < blocks; ++b )
    {
        if( b == 0 && first != nullptr ) midi.swapWith( *first );
        buf.clear();
        p.processBlock( buf, midi );
        midi.clear();
        peak = std::max( peak, buf.getMagnitude( 0, Block ) );
        if( record != nullptr )
        {
            const int at = record->getNumSamples();
            record->setSize( 2, at + Block, true, false, true );
            for( int c = 0; c < 2; ++c ) record->copyFrom( c, at, buf, c, 0, Block );
        }
    }
    juce::MessageManager::getInstance()->runDispatchLoopUntil( 1 );
    return peak;
}

static juce::MidiBuffer one( const juce::MidiMessage& m )
{
    juce::MidiBuffer b;
    b.addEvent( m, 0 );
    return b;
}

static void screenshot( SplProcessor& proc, const juce::String& file, int w, int h, const juce::String& tab )
{
    std::unique_ptr<juce::AudioProcessorEditor> ed( proc.createEditor() );
    ed->setSize( w, h );
    for( auto* c : ed->getChildren() )
        if( auto* b = dynamic_cast<juce::TextButton*>( c ) )
            if( ( tab == "steps" && b->getButtonText() == "Steps" ) || ( tab == "setup" && b->getButtonText() == "Setup" )
                || ( tab == "learn" && b->getButtonText() == "MIDI Learn" ) )
                b->onClick();
    if( tab == "learn" ) proc.setLearnTarget( SplProcessor::TDecay );
    if( auto* t = dynamic_cast<juce::Timer*>( ed.get() ) ) for( int i = 0; i < 3; ++i ) t->getTimerInterval(), juce::ignoreUnused( t );
    juce::MessageManager::getInstance()->runDispatchLoopUntil( 200 );
    auto img = ed->createComponentSnapshot( ed->getLocalBounds(), true, 2.f );
    juce::File out( juce::File::getCurrentWorkingDirectory().getChildFile( file ) );
    out.deleteFile();
    juce::FileOutputStream os( out );
    juce::PNGImageFormat().writeImageToStream( img, os );
}

// ---- demo beats -----------------------------------------------------------------------------------

static void renderEngine( SamplerEngine& e, const juce::File& f, double seconds )
{
    juce::AudioBuffer<float> all( 2, (int)( seconds * SR ) ), block( 2, Block );
    int done = 0;
    while( done < all.getNumSamples() )
    {
        const int n = juce::jmin( Block, all.getNumSamples() - done );
        e.render( block, n );
        for( int c = 0; c < 2; ++c ) all.copyFrom( c, done, block, c, 0, n );
        done += n;
        e.collectGarbage();
        e.collectRecording();
    }
    // a short fade at the end
    const int fade = (int)( 0.05 * SR );
    for( int c = 0; c < 2; ++c ) all.applyGainRamp( c, all.getNumSamples() - fade, fade, 1.f, 0.f );
    media::writeWav( f, all, SR );
    std::printf( "wrote %s\n", f.getFullPathName().toRawUTF8() );
}

static void demos( const juce::File& dir )
{
    dir.createDirectory();
    const double barSecs = 4 * 60.0 / 90.0;
    auto fresh = [&]( SamplerEngine& e, Character c, float swing ) {
        e.prepare( SR, Block );
        kit::load( e, 44100.0 );
        std::vector<SequenceView> s( NumSequences );
        s[0] = kit::starterBeat();
        e.setSequences( s );
        e.setTempo( 90.0 );
        e.setSwing( swing );
        e.setCharacter( c );
        e.setClick( false );
    };
    const char* names[] = { "1_Starter_Beat_Clean", "2_Starter_Beat_Warm16", "3_Starter_Beat_Gritty12", "4_Starter_Beat_Dusty26k" };
    for( int c = 0; c < 4; ++c )
    {
        SamplerEngine e;
        fresh( e, (Character)c, 56.f );
        e.play();
        renderEngine( e, dir.getChildFile( juce::String( names[c] ) + ".wav" ), barSecs * 4 );
    }
    {
        // the same beat with heavy swing
        SamplerEngine e;
        fresh( e, Character::Warm, 66.f );
        e.play();
        renderEngine( e, dir.getChildFile( "5_Starter_Beat_Swing66.wav" ), barSecs * 4 );
    }
    {
        // resample the beat onto a pad, chop it into 8, then play the slices in a new order with a muffled
        // filter and a sub line from 16 levels
        SamplerEngine e;
        fresh( e, Character::Gritty, 56.f );
        juce::AudioBuffer<float> block( 2, Block );
        e.resample( 16 );
        for( int i = 0; i < (int)( barSecs * 2.2 * SR / Block ); ++i ) { e.render( block, Block ); e.collectRecording(); }
        e.stop();
        e.chop( 16, 8 );
        for( int k = 0; k < 8; ++k ) e.setPadParam( 16 + k, Cutoff, 0.78f );
        std::vector<SequenceView> s( NumSequences );
        auto& v = s[0];
        v.bars = 2;
        const int order[16] = { 0, 1, 2, 3, 0, 1, 6, 7, 0, 5, 2, 3, 4, 4, 6, 7 }; // eighth-note slices, flipped
        unsigned int id = 1;
        for( int i = 0; i < 16; ++i )
        {
            Event ev; ev.tick = i * TicksPerBar / 8; ev.pad = (short)( 16 + order[i] ); ev.vel = 110; ev.length = TicksPerBar / 8; ev.id = id++;
            v.events.push_back( ev );
        }
        const int bass[4] = { 0, -5, -2, -7 }; // sub notes, one per half bar
        for( int i = 0; i < 4; ++i )
        {
            Event ev; ev.tick = i * TicksPerBar / 2; ev.pad = 12; ev.semis = (signed char)bass[i]; ev.vel = 120; ev.length = TicksPerBar / 2; ev.id = id++;
            v.events.push_back( ev );
        }
        std::stable_sort( v.events.begin(), v.events.end(), []( const Event& a, const Event& b ) { return a.tick < b.tick; } );
        e.setSequences( s );
        e.play();
        renderEngine( e, dir.getChildFile( "6_Resampled_Chopped_Flip_with_Sub.wav" ), barSecs * 4 );
    }
    {
        // the starter kit, one pad after another
        SamplerEngine e;
        fresh( e, Character::Warm, 50.f );
        std::vector<SequenceView> s( NumSequences );
        s[0].bars = 4;
        for( int p = 0; p < 16; ++p )
        {
            Event ev; ev.tick = p * TicksPerBeat; ev.pad = (short)p; ev.vel = 115; ev.length = 24; ev.id = (unsigned)p + 1;
            s[0].events.push_back( ev );
        }
        e.setSequences( s );
        e.play();
        renderEngine( e, dir.getChildFile( "7_Starter_Kit_all_16_pads.wav" ), barSecs * 4 + 1.0 );
    }
    // the built-in kits: each one's beat (4 times round), then all 16 pads one after another
    for( int k = 1; k < kits::count(); ++k )
    {
        const auto name = juce::String( kits::name( k ) ).replaceCharacter( ' ', '_' ).replaceCharacter( '-', '_' );
        const double bar = 4 * 60.0 / kits::tempoOf( k );
        {
            SamplerEngine e;
            e.prepare( SR, Block );
            kits::load( e, k, 44100.0 );
            std::vector<SequenceView> s( NumSequences );
            s[0] = kits::beat( k );
            e.setSequences( s );
            e.setTempo( kits::tempoOf( k ) );
            e.setSwing( kits::swingOf( k ) );
            e.setClick( false );
            e.play();
            renderEngine( e, dir.getChildFile( "kit_" + juce::String( k ) + "_" + name + "_beat.wav" ), bar * 8 );
        }
        {
            SamplerEngine e;
            e.prepare( SR, Block );
            kits::load( e, k, 44100.0 );
            e.setTempo( 100.0 );
            e.setClick( false );
            std::vector<SequenceView> s( NumSequences );
            s[0].bars = 4;
            for( int p = 0; p < 16; ++p )
            {
                Event ev; ev.tick = p * TicksPerBeat; ev.pad = (short)p; ev.vel = 115; ev.length = 24; ev.id = (unsigned)p + 1;
                s[0].events.push_back( ev );
            }
            e.setSequences( s );
            e.play();
            renderEngine( e, dir.getChildFile( "kit_" + juce::String( k ) + "_" + name + "_all_16_pads.wav" ), 4 * 2.4 + 2.5 );
        }
    }
}

int main( int argc, char** argv )
{
    juce::ScopedJuceInitialiser_GUI init;

    if( argc > 2 && juce::String( argv[1] ) == "--demos" )
    {
        demos( juce::File::getCurrentWorkingDirectory().getChildFile( argv[2] ) );
        return 0;
    }

    SplProcessor proc;
    proc.setPlayConfigDetails( 0, 2, SR, Block );
    proc.prepareToPlay( SR, Block );

    if( argc > 2 && juce::String( argv[1] ) == "--screenshot" )
    {
        // something playing, so the pads and the LCD show life
        proc.engine.play();
        run( proc, 1.3 );
        screenshot( proc, argv[2], argc > 4 ? atoi( argv[3] ) : 1180, argc > 4 ? atoi( argv[4] ) : 800, argc > 5 ? argv[5] : "sample" );
        return 0;
    }

    // ---- the starter beat ----
    check( proc.engine.sampleOn( 0 ) != nullptr && proc.engine.eventCount( 0 ) > 10, "starter kit + starter beat are there" );
    {
        auto m = one( juce::MidiMessage::controllerEvent( 1, keylab::PlayButton, 127 ) );
        const float peak = run( proc, 2.0, &m );
        check( proc.engine.isRunning() && peak > 0.2f && peak < 1.5f, "KeyLab Play starts the beat" );
        auto up = one( juce::MidiMessage::controllerEvent( 1, keylab::PlayButton, 0 ) );
        run( proc, 0.05, &up );
        auto stop = one( juce::MidiMessage::controllerEvent( 1, keylab::StopButton, 127 ) );
        run( proc, 0.05, &stop );
        auto stopUp = one( juce::MidiMessage::controllerEvent( 1, keylab::StopButton, 0 ) );
        run( proc, 3.0, &stopUp );
        check( !proc.engine.isRunning(), "KeyLab Stop stops it" );
    }

    // ---- one Play press arriving through two MIDI ports still starts the beat; MMC works too ----
    {
        juce::Thread::sleep( 200 ); // the earlier Play press is long gone
        juce::MidiBuffer twice;
        twice.addEvent( juce::MidiMessage::controllerEvent( 1, keylab::PlayButton, 127 ), 0 );
        twice.addEvent( juce::MidiMessage::controllerEvent( 1, keylab::PlayButton, 127 ), 1 );
        twice.addEvent( juce::MidiMessage::controllerEvent( 1, keylab::PlayButton, 0 ), 2 );
        twice.addEvent( juce::MidiMessage::controllerEvent( 1, keylab::PlayButton, 0 ), 3 );
        run( proc, 0.1, &twice );
        check( proc.engine.isRunning(), "a doubled Play press (two ports) still plays" );
        const juce::uint8 mmcStop[] = { 0x7f, 0x7f, 0x06, 0x01 };
        auto stop = one( juce::MidiMessage::createSysExMessage( mmcStop, 4 ) );
        run( proc, 0.1, &stop );
        check( !proc.engine.isRunning(), "MMC Stop stops it" );
    }

    // ---- KeyLab pads (channel 11) ----
    {
        auto m = one( juce::MidiMessage::noteOn( keylab::PadChannel, 38, (juce::uint8)110 ) ); // bottom row, third pad
        const float peak = run( proc, 0.3, &m );
        check( peak > 0.1f && proc.selectedPad.load() == 2, "KeyLab pad plays pad 3 and picks it" );
        auto off = one( juce::MidiMessage::noteOff( keylab::PadChannel, 38 ) );
        run( proc, 1.0, &off );
        proc.setBank( 1 );
        auto m2 = one( juce::MidiMessage::noteOn( keylab::PadChannel, 36, (juce::uint8)110 ) );
        const float p2 = run( proc, 0.3, &m2 );
        check( p2 == 0.f && proc.selectedPad.load() == 16, "bank B pads are empty at first" );
        auto off2 = one( juce::MidiMessage::noteOff( keylab::PadChannel, 36 ) );
        run( proc, 0.1, &off2 );
        proc.setBank( 0 );
        proc.selectPad( 2 );
    }

    // ---- knob 1 = tune of the picked pad ----
    {
        auto m = one( juce::MidiMessage::controllerEvent( 1, 96, 70 ) );
        run( proc, 0.05, &m );
        check( std::abs( proc.engine.padParam( 2, Tune ) ) < 0.01f, "KeyLab knob 1: the first touch doesn't jump" );
        auto m2 = one( juce::MidiMessage::controllerEvent( 1, 96, 73 ) );
        run( proc, 0.05, &m2 );
        check( std::abs( proc.engine.padParam( 2, Tune ) - 3.f ) < 0.01f, "...turning it 3 clicks tunes up 3 semitones" );
        proc.engine.setPadParam( 2, Tune, 0.f );
        // an endless knob sending 65 65 65 (right) / 63 (left)
        for( int i = 0; i < 4; ++i ) { juce::Thread::sleep( 70 ); auto r = one( juce::MidiMessage::controllerEvent( 1, 101, 65 ) ); run( proc, 0.01, &r ); }
        const float st = proc.engine.padParam( 2, Start );
        check( st > 0.f && st < 0.002f, "Start moves in fine steps with an endless knob" );
        juce::Thread::sleep( 70 );
        auto l = one( juce::MidiMessage::controllerEvent( 1, 101, 63 ) );
        run( proc, 0.01, &l );
        check( proc.engine.padParam( 2, Start ) < st, "...and back the other way" );
        proc.engine.setPadParam( 2, Start, 0.f );
    }

    // ---- fader 3 = level of pad 3 ----
    {
        auto m = one( juce::MidiMessage::controllerEvent( 1, 107, 32 ) );
        run( proc, 0.05, &m );
        check( std::abs( proc.engine.padParam( 2, Level ) - 32.f / 127.f ) < 0.01f, "KeyLab fader 3 sets pad 3's level" );
    }

    // ---- KeyLab menu (big knob press) ----
    {
        auto ev = [&]( keylab::Control c, int v = 0 ) { proc.handleKeyLab( { c, v } ); };
        proc.selectPad( 2 );
        ev( keylab::Turn, 1 );
        check( proc.selectedPad.load() == 3 && !proc.keyLabMenuOpen(), "KeyLab big knob picks the next pad" );
        ev( keylab::Turn, -1 );
        ev( keylab::Press );
        check( proc.keyLabMenuOpen() && proc.keyLabLines().first.startsWith( "Menu 1/" ), "pressing it opens the menu" );
        // find "Reverse" and flip it
        auto findLine = [&]( const juce::String& name ) {
            for( int i = 0; i < 40; ++i ) { if( proc.keyLabLines().second.startsWith( name ) ) return true; ev( keylab::Turn, 1 ); }
            return false;
        };
        check( findLine( "Reverse" ), "menu has Reverse" );
        ev( keylab::Press );
        check( proc.engine.padParam( 2, Reverse ) > 0.5f, "Reverse flips the picked pad" );
        ev( keylab::Press );
        // Bars: press, turn, press
        ev( keylab::Turn, -40 );
        check( findLine( "Bars" ), "menu has Bars" );
        const int bars = proc.engine.barsOf( proc.engine.currentSequence() );
        ev( keylab::Press ); ev( keylab::Turn, 1 ); ev( keylab::Press );
        run( proc, 0.05 );
        check( proc.engine.barsOf( proc.engine.currentSequence() ) == bars * 2, "Bars: press, turn, press makes the sequence longer" );
        ev( keylab::Press ); ev( keylab::Turn, -1 ); ev( keylab::Press );
        run( proc, 0.05 );
        // Clear pad asks twice
        ev( keylab::Turn, -40 );
        check( findLine( "Clear pad" ), "menu has Clear pad" );
        proc.selectPad( 15 );
        const bool had = proc.engine.sampleOn( 15 ) != nullptr;
        ev( keylab::Press );
        check( proc.engine.sampleOn( 15 ) != nullptr == had && proc.keyLabLines().second.startsWith( "Sure" ), "Clear pad asks first" );
        ev( keylab::Press );
        check( proc.engine.sampleOn( 15 ) == nullptr, "...and clears on the second press" );
        // Copy pad 3 onto the now empty pad 16
        proc.selectPad( 2 );
        proc.engine.setPadParam( 2, Reverse, 1.f );
        ev( keylab::Turn, -40 );
        check( findLine( "Copy pad" ), "menu has Copy pad" );
        ev( keylab::Press );
        check( proc.engine.sampleOn( 15 ) == proc.engine.sampleOn( 2 ) && proc.engine.padParam( 15, Reverse ) > 0.5f, "Copy pad copies the sound and settings" );
        proc.engine.setPadParam( 2, Reverse, 0.f );
        proc.loadStarterKit( 0 );
        // Save beat writes a WAV into the user folder
        ev( keylab::Turn, 40 );
        check( proc.keyLabLines().second.startsWith( "Save beat" ), "Save beat is the last line" );
        const auto before = SplProcessor::userFolder().findChildFiles( juce::File::findFiles, false, "*.wav" ).size();
        ev( keylab::Press );
        const auto saved = SplProcessor::userFolder().findChildFiles( juce::File::findFiles, false, "*.wav" );
        check( saved.size() == before + 1, "Save beat writes a WAV to Documents/OB SPL3000" );
        for( auto& f : saved ) if( f.getFileName().startsWith( "Beat Seq" ) && f.getLastModificationTime() > juce::Time::getCurrentTime() - juce::RelativeTime::minutes( 1 ) ) f.deleteFile();
        ev( keylab::Context4 );
        check( !proc.keyLabMenuOpen() && proc.keyLabLines().first.startsWith( "SPL" ), "Exit closes the menu" );
    }

    // ---- MPK Mini Plus profile ----
    {
        proc.setControllerChoice( SplProcessor::ChooseMpk );
        check( proc.profile() == SplProcessor::Profile::MpkMiniPlus, "picking the MPK Mini Plus profile" );
        auto cc = [&]( int n, int v ) { auto m = one( juce::MidiMessage::controllerEvent( 1, n, v ) ); run( proc, 0.01, &m ); };
        auto pump = [&]( int ms ) { for( int i = 0; i < ms / 20; ++i ) { juce::MessageManager::getInstance()->runDispatchLoopUntil( 20 ); run( proc, 0.01 ); } };
        proc.selectPad( 2 );
        cc( 70, 60 ); cc( 70, 62 ); // K1: first value sets the reference, then 2 clicks right
        check( std::abs( proc.engine.padParam( 2, Tune ) - 2.f ) < 0.01f, "MPK K1 tunes the picked pad by clicks" );
        proc.engine.setPadParam( 2, Tune, 0.f );
        // Play sends only presses: two presses = play, then stop
        juce::Thread::sleep( 200 );
        cc( 118, 127 );
        check( proc.engine.isRunning(), "MPK Play starts the beat (press only, no release)" );
        juce::Thread::sleep( 200 );
        cc( 118, 127 );
        check( !proc.engine.isRunning(), "...and a second press stops it" );
        // << taps Shift on (the MPK sends no releases); Shift + pad 4 = click, and the pad uses Shift up
        const bool clickWas = proc.engine.clickOn();
        cc( 115, 127 );
        check( proc.mpkShiftShown(), "tapping << turns Shift on" );
        auto pad = one( juce::MidiMessage::noteOn( 10, 39, (juce::uint8)100 ) );
        run( proc, 0.01, &pad );
        auto padOff = one( juce::MidiMessage::noteOff( 10, 39 ) );
        run( proc, 0.01, &padOff );
        pump( 100 );
        check( proc.engine.clickOn() != clickWas && !proc.mpkShiftShown(), "Shift + pad 4 toggles the click and Shift goes off" );
        proc.engine.setClick( clickWas );
        // Shift + K1 = swing (shows on the app's swing control), Shift + K7 = fine end (Shift stays while turning)
        const float swingWas = proc.params.getRawParameterValue( "swing" )->load();
        cc( 115, 127 ); cc( 70, 66 ); cc( 70, 70 );
        check( proc.params.getRawParameterValue( "swing" )->load() > swingWas + 1.f && std::abs( proc.engine.swingPercent() - proc.params.getRawParameterValue( "swing" )->load() ) < 0.01f,
               "Shift + K1 turns the swing up" );
        const float endWas = proc.engine.padParam( 2, End );
        cc( 76, 40 ); cc( 76, 36 );
        check( proc.engine.padParam( 2, End ) < endWas && proc.engine.padParam( 2, End ) > endWas - 0.002f && proc.mpkShiftShown(), "Shift + K7 trims the end in fine steps" );
        proc.engine.setPadParam( 2, End, 1.f );
        // a medium-speed sweep of K6 (no Shift) covers most of the clip
        cc( 115, 127 ); // Shift off
        proc.engine.setPadParam( 2, Start, 0.f );
        cc( 75, 0 );
        for( int v = 1; v <= 100; ++v ) { juce::Thread::sleep( 20 ); cc( 75, v ); }
        check( proc.engine.padParam( 2, Start ) > 0.4f, "a medium sweep of K6 moves the start across the clip" );
        proc.engine.setPadParam( 2, Start, 0.f );
        // Shift on again
        cc( 115, 127 );
        check( proc.mpkShiftShown(), "Shift on" );
        cc( 115, 127 );
        check( !proc.mpkShiftShown(), "<< again turns Shift off" );
        // Shift + >> = previous sequence
        const int seqBefore = proc.engine.currentSequence();
        juce::Thread::sleep( 200 );
        cc( 115, 127 ); cc( 116, 127 );
        pump( 100 );
        run( proc, 0.05 );
        check( proc.engine.currentSequence() == ( seqBefore + NumSequences - 1 ) % NumSequences, "Shift + >> = previous sequence" );
        proc.engine.selectSequence( seqBefore );
        run( proc, 0.05 );
        // joystick
        cc( 2, 100 );
        check( proc.engine.noteRepeatOn(), "joystick up / down = note repeat while pushed" );
        cc( 2, 0 );
        check( !proc.engine.noteRepeatOn(), "...off when let go" );
        cc( 12, 127 );
        check( proc.engine.wheelAmount() > 0.99f, "joystick left / right muffles" );
        cc( 12, 0 );
        check( proc.engine.wheelAmount() < 0.01f, "...and springs back" );
        proc.selectPad( 2 );
        proc.setControllerChoice( SplProcessor::ChooseAuto );
    }

    // ---- MIDI learn ----
    {
        // Auto would pick the MPK profile when an MPK is plugged into this computer (its knobs are CC 70-77)
        proc.setControllerChoice( SplProcessor::ChooseKeyLab );
        proc.setLearnTarget( SplProcessor::TCutoff );
        auto m = one( juce::MidiMessage::controllerEvent( 1, 74, 10 ) );
        run( proc, 0.05, &m );
        check( proc.getCC( SplProcessor::TCutoff ) == 74 && proc.getLearnTarget() == -1, "MIDI learn: filter on CC74" );
        auto m1 = one( juce::MidiMessage::controllerEvent( 1, 74, 40 ) );
        run( proc, 0.05, &m1 );
        auto m2 = one( juce::MidiMessage::controllerEvent( 1, 74, 0 ) );
        run( proc, 0.05, &m2 );
        check( proc.engine.padParam( 2, Cutoff ) < 0.9f, "...and CC74 now moves it" );
        proc.engine.setPadParam( 2, Cutoff, 1.f );
    }

    // ---- record from the KeyLab, then undo ----
    {
        const int before = proc.engine.eventCount( 0 );
        auto rec = one( juce::MidiMessage::controllerEvent( 1, keylab::RecordButton, 127 ) );
        run( proc, 0.5, &rec );
        auto recUp = one( juce::MidiMessage::controllerEvent( 1, keylab::RecordButton, 0 ) );
        run( proc, 0.05, &recUp );
        auto hit = one( juce::MidiMessage::noteOn( keylab::PadChannel, 43, (juce::uint8)100 ) ); // top row, 4th = pad 8 (rim)
        run( proc, 0.1, &hit );
        auto hitOff = one( juce::MidiMessage::noteOff( keylab::PadChannel, 43 ) );
        run( proc, 0.1, &hitOff );
        check( proc.engine.isRecording() && proc.engine.eventCount( 0 ) == before + 1, "Rec + a pad hit records it into the sequence" );
        auto undo = one( juce::MidiMessage::controllerEvent( 1, keylab::UndoButton, 127 ) );
        run( proc, 0.05, &undo );
        auto undoUp = one( juce::MidiMessage::controllerEvent( 1, keylab::UndoButton, 0 ) );
        run( proc, 0.05, &undoUp );
        check( proc.engine.eventCount( 0 ) == before, "KeyLab Undo takes it back" );
        proc.engine.stop();
        run( proc, 0.1 );
    }

    // ---- import a WAV ----
    juce::File tmp = juce::File::getSpecialLocation( juce::File::tempDirectory ).getChildFile( "obspl_test" );
    tmp.createDirectory();
    {
        juce::AudioBuffer<float> a( 1, 22050 );
        for( int i = 0; i < 22050; ++i ) a.setSample( 0, i, 0.5f * (float)std::sin( i * 0.03 ) * ( 1.f - i / 22050.f ) );
        auto f = tmp.getChildFile( "tone.wav" );
        media::writeWav( f, a, 44100.0 );
        proc.importFile( f, 20 );
        for( int i = 0; i < 100 && proc.engine.sampleOn( 20 ) == nullptr; ++i ) juce::MessageManager::getInstance()->runDispatchLoopUntil( 20 );
        auto s = proc.engine.sampleOn( 20 );
        check( s != nullptr && s->frames() == 22050 && s->name == "tone", "importing a WAV puts it on the pad" );
        proc.engine.setPadParam( 20, Tune, 5.f );
    }

    // ---- browse samples from the KeyLab: hear, load ----
    {
        auto dir = SplProcessor::userFolder().getChildFile( "zz browse test" );
        dir.createDirectory();
        juce::AudioBuffer<float> a( 1, 8000 );
        for( int i = 0; i < 8000; ++i ) a.setSample( 0, i, 0.6f * (float)std::sin( i * 0.05 ) );
        media::writeWav( dir.getChildFile( "a-kick.wav" ), a, 44100.0 );
        media::writeWav( dir.getChildFile( "b-snare.wav" ), a, 44100.0 );
        dir.getChildFile( ".c-cloud.wav.icloud" ).replaceWithText( "x" ); // an iCloud file not downloaded yet
        auto pump = [&]( int ms ) {
            float peak = 0;
            for( int i = 0; i < ms / 20; ++i ) { juce::MessageManager::getInstance()->runDispatchLoopUntil( 20 ); peak = std::max( peak, run( proc, 0.02 ) ); }
            return peak;
        };
        auto ev = [&]( keylab::Control c, int v = 0 ) { proc.handleKeyLab( { c, v } ); };
        proc.selectPad( 21 );
        ev( keylab::Context3 );
        check( proc.browsing(), "KeyLab Browse button opens the sample browser" );
        bool found = false;
        ev( keylab::Turn, -100 );
        // where an iCloud Drive "Samples" folder exists (a real Mac), the browser starts there: step into ours
        const bool startsInCloud = proc.keyLabLines().second == "[OB SPL3000 files]";
        if( startsInCloud ) { ev( keylab::Press ); ev( keylab::Turn, -100 ); }
        for( int i = 0; i < 50 && !found; ++i ) { if( proc.keyLabLines().second == "[zz browse test]" ) found = true; else ev( keylab::Turn, 1 ); }
        check( found, "the browser lists folders" );
        ev( keylab::Press );
        check( proc.keyLabLines().second == "a-kick", "pressing a folder opens it, on its first sound" );
        check( pump( 600 ) > 0.3f, "resting on a file plays it (preview)" );
        ev( keylab::Turn, 1 );
        check( proc.keyLabLines().second == "b-snare", "turning moves to the next file" );
        ev( keylab::Turn, 1 );
        check( proc.keyLabLines().second == "c-cloud", "iCloud files that aren't downloaded yet are listed by their name" );
        ev( keylab::Turn, -1 );
        pump( 300 );
        ev( keylab::Press );
        pump( 200 );
        check( proc.engine.sampleOn( 21 ) != nullptr && proc.engine.sampleOn( 21 )->name == "b-snare", "pressing loads the file onto the picked pad" );
        const int empty = proc.firstEmptyPad();
        ev( keylab::Context3 );
        pump( 300 );
        check( empty >= 0 && proc.engine.sampleOn( empty ) != nullptr && proc.engine.sampleOn( empty )->name == "b-snare", "+Empty loads it onto the next empty pad" );
        proc.engine.clearSample( empty );
        ev( keylab::Context1 );
        ev( keylab::Context1 );
        if( startsInCloud ) ev( keylab::Context1 ); // one level more
        check( !proc.browsing(), "Up, Up leaves the browser" );
        dir.deleteRecursively();
    }

    // ---- export ----
    {
        auto f = tmp.getChildFile( "beat.wav" );
        const bool ok = proc.exportBeat( f, 2 );
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r( fm.createReaderFor( f ) );
        const double expect = 2 * 2 * 4 * 60.0 / proc.engine.tempo() * SR;
        check( ok && r != nullptr && std::abs( (double)r->lengthInSamples - expect ) < 4, "export writes the beat (2 loops of 2 bars)" );
    }

    // ---- built-in kits from the screen / menu ----
    {
        proc.engine.selectSequence( 5 );
        run( proc, 0.05 );
        const bool beat = proc.loadKit( 4, 2 ); // Neo-Soul Live on bank C, sequence 6 is empty
        run( proc, 0.05 );
        check( beat && proc.engine.sampleOn( 32 ) != nullptr && proc.engine.sampleOn( 32 )->builtin == "ns-kick", "a kit loads onto its bank" );
        check( proc.engine.eventCount( 5 ) > 12 && std::abs( proc.engine.tempo() - 84.0 ) < 0.1, "...its beat fills the empty sequence, tempo follows" );
        const int before = proc.engine.eventCount( 5 );
        check( !proc.loadKit( 3, 2 ) && proc.engine.eventCount( 5 ) == before, "...a sequence with hits is never replaced" );
        run( proc, 0.05 );
        check( proc.engine.sampleOn( 44 ) != nullptr && proc.engine.sampleOn( 44 )->builtin == "808-bass" && proc.engine.padParam( 44, Voicing ) > 0.5f,
               "...808 bass is mono" );
        proc.engine.selectSequence( 0 );
        run( proc, 0.05 );
    }

    // ---- save and load ----
    {
        proc.engine.chop( 20, 2 );
        run( proc, 0.05 );
        juce::MemoryBlock state;
        proc.getStateInformation( state );
        SplProcessor other;
        other.setStateInformation( state.getData(), (int)state.getSize() );
        auto a = other.engine.sampleOn( 20 ), b = other.engine.sampleOn( 21 );
        check( a != nullptr && b != nullptr && a->frames() == 22050 && a == b && std::abs( other.engine.padParam( 21, Start ) - 0.5f ) < 0.001f,
               "a session keeps imported (and chopped) sounds" );
        check( other.engine.sampleOn( 0 ) != nullptr && other.engine.sampleOn( 0 )->builtin == "kick-boom", "starter sounds come back from their names" );
        check( other.engine.sampleOn( 44 ) != nullptr && other.engine.sampleOn( 44 )->builtin == "808-bass" && other.engine.sampleOn( 44 )->name == "808 Bass",
               "kit sounds come back from their names" );
        check( other.engine.eventCount( 0 ) == proc.engine.eventCount( 0 ) && other.getCC( SplProcessor::TCutoff ) == 74, "sequences and the MIDI map come back" );
        check( std::abs( other.engine.padParam( 20, Tune ) - 5.f ) < 0.01f, "pad settings come back" );
        std::printf( "   (session size %d KB)\n", (int)( state.getSize() / 1024 ) );
    }
    tmp.deleteRecursively();

    std::printf( failures == 0 ? "\nall good\n" : "\n%d FAILED\n", failures );
    return failures == 0 ? 0 : 1;
}
