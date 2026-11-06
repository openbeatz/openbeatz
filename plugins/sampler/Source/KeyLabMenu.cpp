// The KeyLab side of OB SPL3000: the big knob picks a pad, pressing it opens a menu on the KeyLab's
// screen with every job the iPad screen can do (resample, record, chop, crop, pad settings, bars,
// quantize, saving the beat ...), and the Browse button opens your samples folder: turn to hear each
// file, press to load it onto the picked pad. The four buttons under the screen: <Bank Bank> Browse
// Resamp at home, Back - + Exit in the menu, Up Hear +Empty Exit in the browser.
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginProcessor.h"
#include "Kits.h"
#include "MediaImport.h"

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

juce::String SplProcessor::lastMidiText() const
{
    const int v = lastCC.load();
    if( v < 0 ) return {};
    if( ( v >> 16 ) == 0x7f ) return "MIDI in: MMC " + juce::String( v & 0xff );
    return "MIDI in: CC" + juce::String( v & 0xff ) + "=" + juce::String( ( v >> 8 ) & 0xff ) + " ch" + juce::String( v >> 16 );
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
    action( "Browse", [this] { menuOpen = false; openBrowser(); }, false, [this] { return browseRoot().getFileName(); } );
    action( "Samples folder", [this] { pickSamplesFolder(); popup( "Pick a folder", "on the iPad screen" ); }, false, [] { return juce::String( "pick" ); } );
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
    {
        MenuItem i;
        i.name = "16 levels";
        i.isSwitch = true;
        i.value = [this] { return juce::String( engine.sixteenLevels() == SixteenLevels::Off ? "Off" : "On" ); };
        i.change = [this]( int ) { setSixteenLevels( engine.sixteenLevels() == SixteenLevels::Off ? SixteenLevels::Tune : SixteenLevels::Off ); };
        m.push_back( i );
    }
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
    {
        // turn to pick a kit, press to put it on the bank (and its beat into an empty sequence)
        MenuItem i;
        i.name = "Kit";
        i.onEnter = [this] { menuKit = lastKit.load(); };
        i.value = [this] { return juce::String( kits::name( menuKit ) ); };
        i.change = [this]( int d ) { menuKit = juce::jlimit( 0, kits::count() - 1, menuKit + d ); };
        i.run = [this] {
            const auto bankName = juce::String::charToString( (juce::juce_wchar)( 'A' + bank.load() ) );
            const bool beat = loadKit( menuKit, bank.load() );
            popup( kits::name( menuKit ), "on bank " + bankName + ( beat ? " + beat" : "" ) );
            setStatus( juce::String( kits::name( menuKit ) ) + " kit on bank " + bankName + ( beat ? " with its beat" : "" ) );
        };
        m.push_back( i );
    }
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

    if( browseOpen )
    {
        if( browseEntries.empty() ) return { rec.isNotEmpty() ? rec : browseDir.getFileName().substring( 0, 11 ), "(no sounds here)" };
        const auto& e = browseEntries[(size_t)browseIndex];
        return { rec.isNotEmpty() ? rec : juce::String( browseIndex + 1 ) + "/" + juce::String( (int)browseEntries.size() ) + " " + browseDir.getFileName(),
                 e.label };
    }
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
    const int mode = browseOpen ? 2 : menuOpen ? 1 : 0;
    if( footerShown == mode || !link.isConnected() ) return;
    footerShown = mode;
    link.send( mode == 2 ? keylab::footer( { "Up", "Hear", "+Empty", "Exit" } )
             : mode == 1 ? keylab::footer( { "Back", "-", "+", "Exit" } )
                         : keylab::footer( { "<Bank", "Bank>", "Browse", "Resamp" } ) );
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
    if( browseOpen )
        browseEvent( e );
    else if( menuOpen )
        menuEvent( e );
    else
        switch( e.control )
        {
            case keylab::Turn: selectPad( ( selectedPad.load() + e.value % NumPads + NumPads ) % NumPads ); break;
            case keylab::Press: menuOpen = true; menuEdit = false; menuArmed = -1; break;
            case keylab::Context1: setBank( ( bank.load() + NumBanks - 1 ) % NumBanks ); popup( "Bank", juce::String::charToString( 'A' + bank.load() ) ); break;
            case keylab::Context2: setBank( ( bank.load() + 1 ) % NumBanks ); popup( "Bank", juce::String::charToString( 'A' + bank.load() ) ); break;
            case keylab::Context3: openBrowser(); break;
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

// ---- the sample browser ---------------------------------------------------------------------------

juce::File SplProcessor::browseRoot() const
{
    const auto f = media::sampleFolder();
    return f.isDirectory() ? f : userFolder();
}

void SplProcessor::pickSamplesFolder( std::function<void()> done )
{
    auto aliveFlag = alive;
    media::pickSampleFolder( [this, aliveFlag, done]( juce::File f ) {
        if( !*aliveFlag ) return;
        if( done ) done();
        if( !f.isDirectory() ) return;
        browseDir = f;
        browseMemory.clear();
        setStatus( "Samples folder: " + f.getFileName() + ". Browse it on the Browse tab or from the KeyLab." );
        if( browseOpen ) scanBrowseDir();
        popup( "Samples folder", f.getFileName() );
        ++uiChanged;
    } );
}

void SplProcessor::openBrowser()
{
    const auto root = browseRoot();
    if( root == userFolder() ) root.createDirectory();
    const auto mine = userFolder();
    const bool known = browseDir == root || browseDir == mine || browseDir.isAChildOf( root ) || browseDir.isAChildOf( mine );
    if( !browseDir.isDirectory() || !known ) browseDir = root;
    browseOpen = true;
    browseOpenA = true;
    menuOpen = menuEdit = false;
    scanBrowseDir();
    previewCountdown = 6;
}

void SplProcessor::closeBrowser()
{
    browseOpen = false;
    browseOpenA = false;
    previewCountdown = -1;
    stopPreview();
}

void SplProcessor::scanBrowseDir()
{
    browseEntries.clear();
    const auto root = browseRoot();
    // at the top of your samples folder, the app's own folder is one step away too
    if( browseDir == root && root != userFolder() ) browseEntries.push_back( { userFolder(), true, "[OB SPL3000 files]" } );
    std::vector<BrowseEntry> dirs, files;
    for( const auto& it : juce::RangedDirectoryIterator( browseDir, false, "*", juce::File::findFilesAndDirectories ) )
    {
        const auto f = it.getFile();
        if( it.isDirectory() )
        {
            if( !f.getFileName().startsWithChar( '.' ) ) dirs.push_back( { f, true, "[" + f.getFileName() + "]" } );
        }
        else if( media::isSoundFile( f ) )
            files.push_back( { f, false, media::realFileFor( f ).getFileNameWithoutExtension() } );
        if( dirs.size() + files.size() > 3000 ) break;
    }
    auto byName = []( const BrowseEntry& a, const BrowseEntry& b ) { return a.label.compareNatural( b.label ) < 0; };
    std::sort( dirs.begin(), dirs.end(), byName );
    std::sort( files.begin(), files.end(), byName );
    browseEntries.insert( browseEntries.end(), dirs.begin(), dirs.end() );
    browseEntries.insert( browseEntries.end(), files.begin(), files.end() );
    auto it = browseMemory.find( browseDir.getFullPathName() );
    browseIndex = juce::jlimit( 0, juce::jmax( 0, (int)browseEntries.size() - 1 ), it != browseMemory.end() ? it->second : 0 );
    // start on the first sound rather than a folder when there are sounds
    if( it == browseMemory.end() )
        for( int i = 0; i < (int)browseEntries.size(); ++i )
            if( !browseEntries[(size_t)i].isDir ) { browseIndex = i; break; }
}

void SplProcessor::loadBrowsed( int pad )
{
    if( !juce::isPositiveAndBelow( browseIndex, (int)browseEntries.size() ) || pad < 0 ) return;
    const auto f = browseEntries[(size_t)browseIndex].file;
    if( cachedSample != nullptr && cachedFile == f )
    {
        engine.assignSample( pad, cachedSample );
        engine.resetPad( pad );
        selectPad( pad );
        setStatus( "Loaded " + cachedSample->name + " onto pad " + padLabel( pad ) );
    }
    else
        importFile( f, pad );
    popup( "Loaded > " + padLabel( pad ), browseEntries[(size_t)browseIndex].label );
    ++uiChanged;
}

void SplProcessor::browseEvent( keylab::Event e )
{
    switch( e.control )
    {
        case keylab::Turn:
            if( browseEntries.empty() ) break;
            browseIndex = juce::jlimit( 0, (int)browseEntries.size() - 1, browseIndex + e.value );
            browseMemory[browseDir.getFullPathName()] = browseIndex;
            stopPreview();
            previewCountdown = 6; // hear it once the knob rests (0.2 s)
            break;
        case keylab::Press:
            if( browseEntries.empty() ) break;
            if( browseEntries[(size_t)browseIndex].isDir )
            {
                browseDir = browseEntries[(size_t)browseIndex].file;
                scanBrowseDir();
                stopPreview();
                previewCountdown = 6;
            }
            else
                loadBrowsed( selectedPad.load() );
            break;
        case keylab::Context1: // up a folder; from the top, out
        {
            const auto root = browseRoot(), mine = userFolder();
            if( browseDir == root ) { closeBrowser(); break; }
            if( browseDir == mine || !( browseDir.isAChildOf( root ) || browseDir.isAChildOf( mine ) ) )
            {
                browseDir = root; // back from the app's own folder to your samples folder
                scanBrowseDir();
                stopPreview();
                break;
            }
            const auto from = browseDir;
            browseDir = browseDir.getParentDirectory();
            scanBrowseDir();
            for( int i = 0; i < (int)browseEntries.size(); ++i )
                if( browseEntries[(size_t)i].file == from ) browseIndex = i;
            stopPreview();
            break;
        }
        case keylab::Context2:
            if( juce::isPositiveAndBelow( browseIndex, (int)browseEntries.size() ) && !browseEntries[(size_t)browseIndex].isDir )
                previewFile( browseEntries[(size_t)browseIndex].file );
            break;
        case keylab::Context3:
            if( juce::isPositiveAndBelow( browseIndex, (int)browseEntries.size() ) && !browseEntries[(size_t)browseIndex].isDir )
            {
                const int pad = firstEmptyPad();
                if( pad < 0 ) popup( "No empty pad", "Press = picked pad" );
                else loadBrowsed( pad );
            }
            break;
        case keylab::Context4: closeBrowser(); break;
        default: break;
    }
}

// ---- the browser on the screen ------------------------------------------------------------------

void SplProcessor::screenBrowseOpen()
{
    if( !browseOpen ) openBrowser();
    else scanBrowseDir();
    previewCountdown = -1; // nothing plays until you tap a sound
    ++uiChanged;
}

void SplProcessor::browseSelect( int i )
{
    if( !juce::isPositiveAndBelow( i, (int)browseEntries.size() ) ) return;
    browseIndex = i;
    browseMemory[browseDir.getFullPathName()] = i;
    stopPreview();
    previewCountdown = -1;
    if( !browseEntries[(size_t)i].isDir ) previewFile( browseEntries[(size_t)i].file );
    ++uiChanged;
}

void SplProcessor::browseOpenEntry( int i )
{
    if( !juce::isPositiveAndBelow( i, (int)browseEntries.size() ) ) return;
    browseIndex = i;
    browseMemory[browseDir.getFullPathName()] = i;
    if( browseEntries[(size_t)i].isDir )
    {
        browseDir = browseEntries[(size_t)i].file;
        scanBrowseDir();
        stopPreview();
        previewCountdown = -1;
    }
    else
        loadBrowsed( selectedPad.load() );
    ++uiChanged;
}

void SplProcessor::browseUp()
{
    if( browseDir == browseRoot() ) return; // the top: the screen keeps the list open
    browseEvent( { keylab::Context1, 0 } );
    previewCountdown = -1;
    ++uiChanged;
}

void SplProcessor::browseLoadToEmpty()
{
    browseEvent( { keylab::Context3, 0 } );
    ++uiChanged;
}

void SplProcessor::previewFile( const juce::File& f )
{
    if( cachedSample != nullptr && cachedFile == f ) { setPreview( cachedSample ); return; }
    const int gen = ++previewGen;
    auto aliveFlag = alive;
    juce::Thread::launch( [this, f, gen, aliveFlag] {
        juce::String error;
        auto s = media::load( f, error );
        juce::MessageManager::callAsync( [this, f, s, gen, error, aliveFlag] {
            if( !*aliveFlag ) return;
            if( s != nullptr ) { cachedFile = f; cachedSample = s; }
            if( gen != previewGen || !browseOpen ) return; // the knob moved on
            if( s == nullptr ) { popup( "Can't play", error ); return; }
            setPreview( s );
        } );
    } );
}

void SplProcessor::stopPreview()
{
    ++previewGen;
    setPreview( nullptr );
}

void SplProcessor::setPreview( SamplePtr s )
{
    if( previewHolder != nullptr ) previewRetired.push_back( { previewHolder, juce::Time::getMillisecondCounter() } );
    previewHolder = std::move( s );
    previewPtr.store( previewHolder.get() );
    ++previewStartCount;
}

// audio thread: plays the preview once, on top of everything (resampled to the device rate)
void SplProcessor::renderPreview( juce::AudioBuffer<float>& out, int n )
{
    const Sample* p = previewPtr.load();
    previewSeen.store( p );
    const int start = previewStartCount.load();
    if( start != previewStartSeen ) { previewStartSeen = start; previewPos = 0; }
    if( p == nullptr || out.getNumChannels() < 1 ) return;
    const int frames = p->frames();
    if( frames < 2 || previewPos >= frames - 1 ) return;
    const double step = p->rate / ( lastRate > 0 ? lastRate : 48000.0 );
    const float* l = p->audio.getReadPointer( 0 );
    const float* r = p->audio.getReadPointer( juce::jmin( 1, p->audio.getNumChannels() - 1 ) );
    float* ol = out.getWritePointer( 0 );
    float* or_ = out.getWritePointer( juce::jmin( 1, out.getNumChannels() - 1 ) );
    const bool stereoOut = out.getNumChannels() > 1;
    for( int i = 0; i < n && previewPos < frames - 1; ++i )
    {
        const int k = (int)previewPos;
        const float t = (float)( previewPos - k );
        const float a = ( l[k] + ( l[k + 1] - l[k] ) * t ) * 0.8f, b = ( r[k] + ( r[k + 1] - r[k] ) * t ) * 0.8f;
        ol[i] += a;
        if( stereoOut ) or_[i] += b;
        previewPos += step;
    }
}
