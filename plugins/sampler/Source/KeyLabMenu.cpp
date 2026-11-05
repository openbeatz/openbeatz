// The KeyLab side of OB SPL3000: the big knob picks a pad, pressing it opens a menu on the KeyLab's
// screen with every job the iPad screen can do (resample, record, load, chop, crop, pad settings,
// bars, quantize, saving the beat ...). The four buttons under the screen: <Bank Bank> 16Lvl Resamp
// at home, Back - + Exit in the menu.
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginProcessor.h"

using namespace obzspl;

namespace
{
    juce::String padLabel( int pad )
    {
        return juce::String::charToString( (juce::juce_wchar)( 'A' + pad / PadsPerBank ) ) + juce::String( pad % PadsPerBank + 1 ).paddedLeft( '0', 2 );
    }

    const int barChoices[] = { 1, 2, 4, 8, 16 };
    const int chopChoices[] = { 2, 4, 8, 16 };

    template <size_t N>
    int stepChoice( const int ( &list )[N], int now, int steps )
    {
        int i = 0;
        while( i < (int)N - 1 && list[i] < now ) ++i;
        return list[juce::jlimit( 0, (int)N - 1, i + steps )];
    }

    bool isMediaFile( const juce::File& f )
    {
        return f.hasFileExtension( "wav;aif;aiff;mp3;m4a;caf;flac;ogg;mov;mp4;m4v" );
    }
}

juce::File SplProcessor::userFolder()
{
    return juce::File::getSpecialLocation( juce::File::userDocumentsDirectory ).getChildFile( "OB SPL3000" );
}

juce::File SplProcessor::saveBeatToFolder()
{
    auto dir = userFolder();
    if( !dir.createDirectory() ) return {};
    const auto name = "Beat Seq" + juce::String( engine.currentSequence() + 1 ).paddedLeft( '0', 2 ) + " "
                      + juce::Time::getCurrentTime().formatted( "%Y-%m-%d %H%M%S" ) + ".wav";
    auto f = dir.getChildFile( name );
    return exportBeat( f, 4 ) ? f : juce::File();
}

int SplProcessor::recordTarget() const
{
    const int p = firstEmptyPad();
    return p >= 0 ? p : selectedPad.load();
}

void SplProcessor::copyPad( int from, int to )
{
    if( from == to || engine.sampleOn( from ) == nullptr ) return;
    engine.assignSample( to, engine.sampleOn( from ), false );
    for( int p = 0; p < NumPadParams; ++p ) engine.setPadParam( to, p, engine.padParam( from, p ) );
    ++uiChanged;
}

void SplProcessor::quickResample()
{
    if( engine.recState() != RecState::Idle && engine.recSource() == RecSource::Output )
    {
        engine.cancelRecording();
        popup( "Resample", "Cancelled" );
        return;
    }
    const int pad = recordTarget();
    engine.resample( pad );
    popup( "Resampling", "Seq " + juce::String( engine.currentSequence() + 1 ) + " onto " + padLabel( pad ) );
    setStatus( "Resampling sequence " + juce::String( engine.currentSequence() + 1 ) + " onto " + padLabel( pad ) + " (from the top of the loop)..." );
}

std::vector<SplProcessor::MenuItem> SplProcessor::menuItems()
{
    std::vector<MenuItem> m;
    const int sel = selectedPad.load();
    auto onOff = []( bool b ) { return juce::String( b ? "On" : "Off" ); };

    auto padSwitch = [&]( const char* name, int pp, const char* off, const char* on ) {
        MenuItem i;
        i.name = name;
        i.isSwitch = true;
        i.value = [this, sel, pp, off, on] { return juce::String( engine.padParam( sel, pp ) > 0.5f ? on : off ); };
        i.change = [this, sel, pp]( int ) { engine.setPadParam( sel, pp, engine.padParam( sel, pp ) > 0.5f ? 0.f : 1.f ); };
        m.push_back( i );
    };
    auto padValue = [&]( const char* name, int pp, float step ) {
        MenuItem i;
        i.name = name;
        i.value = [this, sel, pp] { return padValueText( pp, engine.padParam( sel, pp ) ); };
        i.change = [this, sel, pp, step]( int d ) {
            const auto& info = padParamInfo( pp );
            engine.setPadParam( sel, pp, juce::jlimit( info.min, info.max, engine.padParam( sel, pp ) + step * (float)d ) );
        };
        m.push_back( i );
    };
    auto action = [&]( const char* name, std::function<void()> run, bool confirm = false, std::function<juce::String()> value = {} ) {
        MenuItem i;
        i.name = name;
        i.run = std::move( run );
        i.confirm = confirm;
        i.value = std::move( value );
        m.push_back( i );
    };
    auto setChoice = [this]( const char* id, int index ) {
        if( auto* p = dynamic_cast<juce::AudioParameterChoice*>( params.getParameter( id ) ) )
            p->setValueNotifyingHost( p->convertTo0to1( (float)juce::jlimit( 0, p->choices.size() - 1, index ) ) );
    };

    // ---- getting sounds onto pads ----
    action( "Resample", [this] { quickResample(); }, false, [this] {
        return engine.recState() != RecState::Idle && engine.recSource() == RecSource::Output ? juce::String( "cancel" ) : "> " + padLabel( recordTarget() );
    } );
    action( "Record in", [this] {
        if( engine.recState() != RecState::Idle && engine.recSource() == RecSource::Input )
        {
            engine.stopRecording();
            popup( "Recording", "Stopped" );
            return;
        }
        if( getTotalNumInputChannels() == 0 ) { popup( "Recording", "No input here" ); return; }
        const int pad = recordTarget();
        engine.recordInput( pad, true );
        popup( "Rec onto " + padLabel( pad ), "Starts on sound" );
        setStatus( "Recording onto " + padLabel( pad ) + ": starts when it hears sound. Press again to stop." );
    }, false, [this] {
        return engine.recState() != RecState::Idle && engine.recSource() == RecSource::Input ? juce::String( "stop" ) : "> " + padLabel( recordTarget() );
    } );
    {
        MenuItem i;
        i.name = "Load";
        i.onEnter = [this] {
            menuFiles.clear();
            for( const auto& e : juce::RangedDirectoryIterator( userFolder(), false, "*", juce::File::findFiles ) )
                if( isMediaFile( e.getFile() ) ) menuFiles.add( e.getFile() );
            std::sort( menuFiles.begin(), menuFiles.end(), []( const juce::File& a, const juce::File& b ) {
                return a.getLastModificationTime() > b.getLastModificationTime(); // newest first
            } );
            menuFile = 0;
        };
        i.value = [this] {
            if( !menuEdit ) return juce::String( "file > " ) + padLabel( selectedPad.load() );
            return menuFiles.isEmpty() ? juce::String( "(folder empty)" ) : menuFiles[menuFile].getFileNameWithoutExtension();
        };
        i.change = [this]( int d ) { if( !menuFiles.isEmpty() ) menuFile = ( menuFile + d % menuFiles.size() + menuFiles.size() ) % menuFiles.size(); };
        i.run = [this] {
            if( !juce::isPositiveAndBelow( menuFile, menuFiles.size() ) ) return;
            importFile( menuFiles[menuFile], selectedPad.load() );
            popup( "Loading", menuFiles[menuFile].getFileNameWithoutExtension() );
        };
        m.push_back( i );
    }

    // ---- the picked pad's sound ----
    {
        MenuItem i;
        i.name = "Chop";
        i.value = [this] { return juce::String( menuChop ) + " slices"; };
        i.change = [this]( int d ) { menuChop = stepChoice( chopChoices, menuChop, d ); };
        i.run = [this] {
            const int pad = selectedPad.load();
            if( engine.sampleOn( pad ) == nullptr ) { popup( "Chop", "Pad is empty" ); return; }
            engine.chop( pad, menuChop );
            popup( "Chopped " + juce::String( menuChop ), padLabel( pad ) + " to " + padLabel( ( pad + menuChop - 1 ) % NumPads ) );
            ++uiChanged;
        };
        m.push_back( i );
    }
    action( "Crop to trim", [this, sel] { cropToTrim( sel ); popup( "Cropped", padLabel( sel ) ); } );
    action( "Normalise", [this, sel] { normalise( sel ); popup( "Normalised", padLabel( sel ) ); } );
    padSwitch( "Reverse", Reverse, "Off", "On" );
    padSwitch( "Loop", Loop, "Off", "On" );
    padSwitch( "Play", Mode, "One shot", "While held" );
    padSwitch( "Voicing", Voicing, "Poly", "Mono" );
    padValue( "Choke", Choke, 1.f );
    padValue( "Pan", Pan, 0.1f );
    padValue( "Fine", Fine, 5.f );
    padValue( "Velocity", VelSens, 0.1f );
    padValue( "Level", Level, 0.05f );
    action( "Copy pad", [this, sel] {
        const int to = firstEmptyPad();
        if( to < 0 || engine.sampleOn( sel ) == nullptr ) { popup( "Copy pad", to < 0 ? "No empty pad" : "Pad is empty" ); return; }
        copyPad( sel, to );
        popup( "Copied " + padLabel( sel ), "to " + padLabel( to ) );
    }, false, [this, sel] { const int to = firstEmptyPad(); return to < 0 ? juce::String( "no room" ) : "> " + padLabel( to ); } );
    action( "Clear pad", [this, sel] { engine.clearSample( sel ); engine.resetPad( sel ); popup( "Cleared", padLabel( sel ) ); ++uiChanged; }, true );

    // ---- the beat ----
    {
        MenuItem i;
        i.name = "Bars";
        i.value = [this] { return juce::String( engine.barsOf( engine.currentSequence() ) ); };
        i.change = [this]( int d ) { engine.setBars( stepChoice( barChoices, engine.barsOf( engine.currentSequence() ), d ) ); };
        m.push_back( i );
    }
    {
        MenuItem i;
        i.name = "Quantize";
        i.value = [this] { return juce::String( gridName( (int)engine.quantizeGrid() ) ); };
        i.change = [this, setChoice]( int d ) { setChoice( "quantize", (int)engine.quantizeGrid() + d ); };
        m.push_back( i );
    }
    {
        MenuItem i;
        i.name = "Count-in";
        i.isSwitch = true;
        i.value = [this, onOff] { return onOff( engine.countInOn() ); };
        i.change = [this]( int ) { engine.setCountIn( !engine.countInOn() ); };
        m.push_back( i );
    }
    action( "Double bars", [this] { engine.doubleSequence(); popup( "Doubled", juce::String( juce::jmin( MaxBars, engine.barsOf( engine.currentSequence() ) * 2 ) ) + " bars" ); } );
    action( "Clear hits", [this, sel] { engine.clearPadEvents( sel ); popup( "Cleared hits", padLabel( sel ) ); }, true,
            [sel] { return padLabel( sel ); } );
    action( "Clear seq", [this] { engine.clearSequence(); popup( "Cleared", "Seq " + juce::String( engine.currentSequence() + 1 ) ); }, true );
    {
        MenuItem i;
        i.name = "Character";
        i.value = [this] { return juce::String( characterName( (int)engine.characterMode() ) ); };
        i.change = [this, setChoice]( int d ) { setChoice( "character", (int)engine.characterMode() + d ); };
        m.push_back( i );
    }
    {
        MenuItem i;
        i.name = "Keys";
        i.isSwitch = true;
        i.value = [this] { return juce::String( keysMode.load() == (int)KeysMode::Pads ? "Pads+pitch" : "All pitch" ); };
        i.change = [this]( int ) { keysMode = keysMode.load() == (int)KeysMode::Pads ? (int)KeysMode::Chromatic : (int)KeysMode::Pads; };
        m.push_back( i );
    }
    action( "Starter kit", [this] { loadStarterKit( bank.load() ); popup( "Starter kit", "on bank " + juce::String::charToString( (juce::juce_wchar)( 'A' + bank.load() ) ) ); }, true,
            [this] { return "bank " + juce::String::charToString( (juce::juce_wchar)( 'A' + bank.load() ) ); } );
    action( "Save beat", [this] {
        popup( "Saving", "the beat as WAV" );
        const auto f = saveBeatToFolder();
        if( f == juce::File() ) { popup( "Save beat", "Failed" ); setStatus( "Couldn't save the beat" ); return; }
        popup( "Saved", f.getFileNameWithoutExtension().fromFirstOccurrenceOf( "Beat ", false, false ) );
        setStatus( "Saved " + f.getFileName() + " in Documents/OB SPL3000 (Files app)" );
    }, false, [] { return juce::String( "WAV" ); } );
    return m;
}

std::pair<juce::String, juce::String> SplProcessor::keyLabLines()
{
    // a recording in progress shows on line 1 wherever you are
    juce::String rec;
    if( engine.recState() == RecState::Recording )
        rec = ( engine.recSource() == RecSource::Output ? "Resamp " : "Rec " ) + juce::String( (int)engine.recordedSeconds() ) + "s";
    else if( engine.recState() == RecState::Armed )
        rec = engine.recSource() == RecSource::Output ? "Resamp wait" : "Rec wait";

    if( menuOpen )
    {
        auto items = menuItems();
        menuSel = juce::jlimit( 0, (int)items.size() - 1, menuSel );
        const auto& it = items[(size_t)menuSel];
        const auto v = it.value ? it.value() : juce::String();
        if( menuEdit ) return { rec.isNotEmpty() ? rec : it.name, "< " + v + " >" };
        juce::String line2 = it.name + ( v.isNotEmpty() ? " " + v : juce::String() );
        if( menuArmed == menuSel ) line2 = "Sure? Press again";
        return { rec.isNotEmpty() ? rec : "Menu " + juce::String( menuSel + 1 ) + "/" + juce::String( (int)items.size() ), line2 };
    }

    const int sel = selectedPad.load();
    const auto name = padName( sel );
    return { rec.isNotEmpty() ? rec : "SPL Seq" + juce::String( engine.currentSequence() + 1 ).paddedLeft( '0', 2 ),
             padLabel( sel ) + " " + ( name.isEmpty() ? "(empty)" : name ) };
}

void SplProcessor::popup( const juce::String& a, const juce::String& b )
{
    if( link.isConnected() ) link.send( keylab::popup( a, b ) );
}

void SplProcessor::showFooter()
{
    if( footerIsMenu == menuOpen ) return;
    footerIsMenu = menuOpen;
    if( link.isConnected() )
        link.send( menuOpen ? keylab::footer( { "Back", "-", "+", "Exit" } ) : keylab::footer( { "<Bank", "Bank>", "16Lvl", "Resamp" } ) );
}

void SplProcessor::showOnKeyLab()
{
    if( !link.isConnected() ) return;
    const int seqNo = engine.currentSequence();
    if( seqNo != shownSeq && shownSeq >= 0 ) popup( "Sequence", juce::String( seqNo + 1 ).paddedLeft( '0', 2 ) );
    shownSel = selectedPad.load(); shownSeq = seqNo; shownBankK = bank.load();
    const auto [l1, l2] = keyLabLines();
    if( l1 == sentLine1 && l2 == sentLine2 ) return;
    sentLine1 = l1; sentLine2 = l2;
    link.send( keylab::screen( l1, l2, keylab::NoIcon ) );
}

void SplProcessor::handleKeyLab( keylab::Event e )
{
    if( e.control == keylab::ProgramChanged )
    {
        if( e.value == 1 ) { sentLine1 = sentLine2 = {}; showOnKeyLab(); }
        return;
    }
    if( menuOpen )
        menuEvent( e );
    else
        switch( e.control )
        {
            case keylab::Turn: selectPad( ( selectedPad.load() + e.value % NumPads + NumPads ) % NumPads ); break;
            case keylab::Press: menuOpen = true; menuEdit = false; menuArmed = -1; break;
            case keylab::Context1: setBank( ( bank.load() + NumBanks - 1 ) % NumBanks ); popup( "Bank", juce::String::charToString( 'A' + bank.load() ) ); break;
            case keylab::Context2: setBank( ( bank.load() + 1 ) % NumBanks ); popup( "Bank", juce::String::charToString( 'A' + bank.load() ) ); break;
            case keylab::Context3:
                setSixteenLevels( engine.sixteenLevels() == SixteenLevels::Off ? SixteenLevels::Tune : SixteenLevels::Off );
                popup( "16 levels", engine.sixteenLevels() == SixteenLevels::Off ? "Off" : "Pads play " + padLabel( selectedPad.load() ) );
                break;
            case keylab::Context4: quickResample(); break;
            default: break;
        }
    showFooter();
    showOnKeyLab();
    ++uiChanged;
}

void SplProcessor::menuEvent( keylab::Event e )
{
    auto items = menuItems();
    menuSel = juce::jlimit( 0, (int)items.size() - 1, menuSel );
    auto& it = items[(size_t)menuSel];
    auto close = [this] { menuOpen = menuEdit = false; menuArmed = -1; };
    switch( e.control )
    {
        case keylab::Turn:
            if( menuEdit ) { if( it.change ) it.change( e.value ); }
            else { menuSel = juce::jlimit( 0, (int)items.size() - 1, menuSel + e.value ); menuArmed = -1; }
            break;
        case keylab::Press:
            if( menuEdit ) { if( it.run ) it.run(); menuEdit = false; }
            else if( it.isSwitch ) it.change( 1 );
            else if( it.change ) { if( it.onEnter ) it.onEnter(); menuEdit = true; }
            else if( it.run )
            {
                if( it.confirm && menuArmed != menuSel ) { menuArmed = menuSel; break; }
                menuArmed = -1;
                it.run();
            }
            break;
        case keylab::Context1: if( menuEdit ) menuEdit = false; else close(); break;
        case keylab::Context2:
        case keylab::Context3:
            if( it.change )
            {
                if( it.onEnter && !menuEdit ) { it.onEnter(); menuEdit = true; }
                it.change( e.control == keylab::Context2 ? -1 : 1 );
            }
            break;
        case keylab::Context4: close(); break;
        default: break;
    }
}
