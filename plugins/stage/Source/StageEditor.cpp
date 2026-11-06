// SPDX-License-Identifier: AGPL-3.0-or-later

#include "StageEditor.h"

#ifndef OBZ_VERSION
 #define OBZ_VERSION "1.0"
#endif

namespace
{
    const auto&        skin = obz::house();
    const juce::Colour barBg = skin.bg, panel = skin.field, barLine = skin.line, cream = skin.ink, dim = skin.muted,
                       good = skin.extra[0], warn = skin.extra[1];
    juce::Colour colourOf( StageProcessor& p, int i ) { return p.instrumentColour( i ); }

    void styleButton( juce::TextButton& b, juce::Colour on )
    {
        b.setColour( juce::TextButton::buttonOnColourId, on );
        b.setColour( juce::TextButton::textColourOffId, cream );
        b.setColour( juce::TextButton::textColourOnId, obz::onAccent( on ) );
    }
}

// ---- sound browser column ----------------------------------------------------------------------

StageEditor::SoundColumn::SoundColumn( StageProcessor& p, int i ) : proc( p ), inst( i )
{
    list.setModel( this );
    list.setRowHeight( 34 );
    list.setColour( juce::ListBox::backgroundColourId, panel );
    list.setOutlineThickness( 0 );
    addAndMakeVisible( list );
}

void StageEditor::SoundColumn::refresh()
{
    list.updateContent();
    list.repaint();
    if( proc.isBrowsing() && proc.browseInstrument() == inst ) list.scrollToEnsureRowIsOnscreen( proc.browseSound() );
}

void StageEditor::SoundColumn::resized() { list.setBounds( getLocalBounds().withTrimmedTop( 40 ) ); }

void StageEditor::SoundColumn::paint( juce::Graphics& g )
{
    g.fillAll( panel );
    auto top = getLocalBounds().removeFromTop( 40 );
    const bool playing = proc.getActiveInstrument() == inst;
    g.setColour( playing ? colourOf( proc, inst ) : cream );
    g.setFont( obz::font( skin, obz::Face::Heading, 13.f ) );
    g.drawText( juce::String( StageProcessor::info( inst ).name ).toUpperCase(), top.reduced( 12, 0 ), juce::Justification::centredLeft );
    g.setColour( colourOf( proc, inst ) );
    g.fillRect( top.removeFromBottom( 2 ).withTrimmedRight( playing ? 0 : getWidth() * 3 / 4 ) );
}

int StageEditor::SoundColumn::getNumRows() { return proc.instrument( inst ).getNumPrograms(); }

void StageEditor::SoundColumn::paintListBoxItem( int row, juce::Graphics& g, int w, int h, bool )
{
    const bool playing = proc.getActiveInstrument() == inst && proc.instrument( inst ).getCurrentProgram() == row;
    const bool cursor = proc.isBrowsing() && proc.browseInstrument() == inst && proc.browseSound() == row;
    auto r = juce::Rectangle<int>( 0, 0, w, h ).reduced( 6, 2 );
    if( playing )
    {
        g.setColour( colourOf( proc, inst ) );
        g.fillRoundedRectangle( r.toFloat(), 5.f );
    }
    else if( proc.instrument( inst ).getCurrentProgram() == row ) // this instrument's sound, ready to go
    {
        g.setColour( colourOf( proc, inst ).withAlpha( 0.22f ) );
        g.fillRoundedRectangle( r.toFloat(), 5.f );
    }
    if( cursor ) // where the KeyLab knob is pointing
    {
        g.setColour( cream );
        g.drawRoundedRectangle( r.toFloat().reduced( 1.f ), 5.f, 2.f );
    }
    g.setColour( playing ? juce::Colours::black : cream );
    g.setFont( obz::font( skin, obz::Face::Label, 15.f ) );
    g.drawText( proc.instrument( inst ).getProgramName( row ), r.reduced( 8, 0 ), juce::Justification::centredLeft, true );
}

void StageEditor::SoundColumn::listBoxItemClicked( int row, const juce::MouseEvent& ) { proc.selectSound( inst, row ); }

// ---- effects page ------------------------------------------------------------------------------

namespace
{
    // little line icons so each control can be spotted without reading it
    const char* fxIcon( int p )
    {
        using namespace stagefx;
        switch( p )
        {
            case DriveOn: case DriveAmount: return "drive";
            case ModOn: return "vibrato";
            case DelayOn: case DelayTime: return "time";
            case ReverbOn: return "space";
            case LofiOn: return "tape";
            case LofiAge: return "warmth";
            case LofiWobble: return "wow";
            case LofiNoise: return "hiss";
            case LofiTone: return "tone";
            case DriveTone: case DelayTone: case ReverbTone: return "tone";
            case DriveLevel: return "level";
            case ModRate: return "rate";
            case ModDepth: return "depth";
            case ModMix: case DelayMix: case ReverbMix: return "mix";
            case DelayFeedback: return "feedback";
            case ReverbDecay: return "decay";
            default: return "";
        }
    }
    const char* fxTypeIcon( int typeParam, int k )
    {
        static const char* mod[] = { "phaser", "flanger", "chorus", "tremolo", "autopan" };
        static const char* dly[] = { "dly-tape", "dly-digital", "pingpong" };
        static const char* rev[] = { "spring", "room", "hall", "plate" };
        static const char* lofi[] = { "dly-tape", "vinyl", "crush" };
        if( typeParam == stagefx::ModType && k < 5 ) return mod[k];
        if( typeParam == stagefx::DelayType && k < 3 ) return dly[k];
        if( typeParam == stagefx::ReverbType && k < 4 ) return rev[k];
        if( typeParam == stagefx::LofiType && k < 3 ) return lofi[k];
        return "";
    }
}

StageEditor::FxPage::Section::Section( FxPage& pg, const char* t, int on, int type, std::initializer_list<int> kp )
    : page( pg ), title( t ), onParam( on ), typeParam( type ), knobParams( kp ), titleIcon( fxIcon( on ) )
{
    styleButton( onButton, cream );
    onButton.setClickingTogglesState( true );
    onButton.onClick = [this] {
        page.proc.setFxValue( page.inst, onParam, onButton.getToggleState() ? 1.f : 0.f );
        refresh();
        repaint();
    };
    addAndMakeVisible( onButton );

    if( typeParam >= 0 )
        for( int k = 0; k < stagefx::numChoices( typeParam ); ++k )
        {
            auto* b = typeButtons.add( new juce::TextButton( stagefx::choiceName( typeParam, k ) ) );
            styleButton( *b, cream );
            b->getProperties().set( "obzTextIndent", 18 ); // the text sits beside its icon
            b->onClick = [this, k] {
                page.proc.setFxValue( page.inst, typeParam, stagefx::choiceValue( typeParam, k ) );
                // picking a type also switches the effect on
                page.proc.setFxValue( page.inst, onParam, 1.f );
                refresh();
                repaint();
            };
            addAndMakeVisible( b );
            auto* ic = typeIcons.add( new obz::Icon() );
            ic->set( fxTypeIcon( typeParam, k ), cream );
            b->addAndMakeVisible( ic );
        }

    for( int p : knobParams )
    {
        auto* k = knobs.add( new juce::Slider( juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow ) );
        k->setRange( 0.0, 1.0 );
        k->setTextBoxStyle( juce::Slider::TextBoxBelow, true, 90, 20 );
        k->setColour( juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack );
        k->setColour( juce::Slider::textBoxTextColourId, dim );
        k->setDoubleClickReturnValue( true, stagefx::defaultValue( p ) );
        k->textFromValueFunction = [p]( double v ) { return stagefx::valueText( p, (float)v ); };
        k->onValueChange = [this, p, k] { page.proc.setFxValue( page.inst, p, (float)k->getValue() ); };
        addAndMakeVisible( k );
        auto* l = names.add( new juce::Label( {}, stagefx::paramName( p ) ) );
        l->setJustificationType( juce::Justification::centred );
        l->setColour( juce::Label::textColourId, cream );
        l->setInterceptsMouseClicks( false, false );
        addAndMakeVisible( l );
        auto* ic = knobIcons.add( new obz::Icon() );
        ic->set( fxIcon( p ), cream );
        addAndMakeVisible( ic );
    }
}

void StageEditor::FxPage::Section::refresh()
{
    auto& proc = page.proc;
    const int inst = page.inst;
    const auto col = colourOf( proc, inst );
    const bool on = proc.fxValue( inst, onParam ) > 0.5f;
    onButton.setToggleState( on, juce::dontSendNotification );
    onButton.setButtonText( on ? "On" : "Off" );
    onButton.setColour( juce::TextButton::buttonOnColourId, col );
    if( typeParam >= 0 )
    {
        const int sel = stagefx::choiceIndex( typeParam, proc.fxValue( inst, typeParam ) );
        for( int k = 0; k < typeButtons.size(); ++k )
        {
            typeButtons[k]->setToggleState( k == sel, juce::dontSendNotification );
            typeButtons[k]->setColour( juce::TextButton::buttonOnColourId, on ? col : dim );
            typeIcons[k]->set( fxTypeIcon( typeParam, k ), k == sel ? juce::Colours::black : cream );
        }
    }
    for( int i = 0; i < knobs.size(); ++i )
    {
        auto* k = knobs[i];
        k->getProperties().set( "colour", (juce::int64)( on ? col : dim ).getARGB() );
        if( !k->isMouseButtonDown() ) k->setValue( proc.fxValue( inst, knobParams[(size_t)i] ), juce::dontSendNotification );
        k->setAlpha( on ? 1.f : 0.55f );
        k->repaint();
        knobIcons[i]->set( fxIcon( knobParams[(size_t)i] ), on ? col : dim );
    }
}

void StageEditor::FxPage::Section::resized()
{
    auto r = getLocalBounds().reduced( 14, 10 );
    auto head = r.removeFromTop( 34 );
    onButton.setBounds( head.removeFromRight( 64 ) );
    r.removeFromTop( 10 );
    if( !typeButtons.isEmpty() )
    {
        const int perRow = 2, rows = ( typeButtons.size() + perRow - 1 ) / perRow, bh = 32, g = 6;
        auto tb = r.removeFromTop( rows * bh + ( rows - 1 ) * g );
        const int bw = ( tb.getWidth() - ( perRow - 1 ) * g ) / perRow;
        for( int k = 0; k < typeButtons.size(); ++k )
        {
            typeButtons[k]->setBounds( tb.getX() + ( k % perRow ) * ( bw + g ), tb.getY() + ( k / perRow ) * ( bh + g ), bw, bh );
            typeIcons[k]->setBounds( 6, ( bh - 18 ) / 2, 18, 18 );
        }
        r.removeFromTop( 14 );
    }
    // knobs: two per row, so they stay a good size for fingers
    const int perRow = 2, rows = ( knobs.size() + perRow - 1 ) / perRow;
    const int kh = juce::jmin( 150, r.getHeight() / juce::jmax( 1, rows ) );
    const int kw = r.getWidth() / perRow;
    for( int i = 0; i < knobs.size(); ++i )
    {
        auto cell = juce::Rectangle<int>( r.getX() + ( i % perRow ) * kw, r.getY() + ( i / perRow ) * kh, kw, kh ).reduced( 4 );
        knobIcons[i]->setBounds( cell.removeFromTop( 22 ).withSizeKeepingCentre( 22, 22 ) );
        names[i]->setBounds( cell.removeFromTop( 18 ) );
        knobs[i]->setBounds( cell );
    }
}

void StageEditor::FxPage::Section::paint( juce::Graphics& g )
{
    const bool on = page.proc.fxValue( page.inst, onParam ) > 0.5f;
    auto r = getLocalBounds().toFloat().reduced( 4.f );
    g.setColour( panel );
    g.fillRoundedRectangle( r, 8.f );
    g.setColour( on ? colourOf( page.proc, page.inst ) : barLine );
    g.drawRoundedRectangle( r, 8.f, on ? 1.6f : 1.f );
    auto head = getLocalBounds().reduced( 16, 10 ).removeFromTop( 34 );
    obz::drawIcon( g, titleIcon, head.removeFromLeft( 28 ).withSizeKeepingCentre( 26, 26 ).toFloat(),
                   on ? colourOf( page.proc, page.inst ) : dim, 2.f );
    head.removeFromLeft( 8 );
    g.setColour( on ? cream : dim );
    g.setFont( obz::font( skin, obz::Face::Heading, 15.f ) );
    g.drawText( title.toUpperCase(), head, juce::Justification::centredLeft );
}

StageEditor::FxPage::FxPage( StageProcessor& p ) : proc( p )
{
    using namespace stagefx;
    sections.add( new Section( *this, "Drive", DriveOn, -1, { DriveAmount, DriveTone, DriveLevel } ) );
    sections.add( new Section( *this, "Mod", ModOn, ModType, { ModRate, ModDepth, ModMix } ) );
    sections.add( new Section( *this, "Delay", DelayOn, DelayType, { DelayTime, DelayFeedback, DelayTone, DelayMix } ) );
    sections.add( new Section( *this, "Reverb", ReverbOn, ReverbType, { ReverbDecay, ReverbTone, ReverbMix } ) );
    sections.add( new Section( *this, "Lofi", LofiOn, LofiType, { LofiAge, LofiWobble, LofiNoise, LofiTone } ) );
    for( auto* sct : sections ) addAndMakeVisible( sct );
    styleButton( resetButton, cream );
    resetButton.setTooltip( "Switch every effect of this instrument off and put the knobs back" );
    resetButton.onClick = [this] { proc.resetFx( inst ); refresh(); };
    addAndMakeVisible( resetButton );
}

void StageEditor::FxPage::refresh()
{
    const int a = proc.getActiveInstrument();
    if( a != inst ) { inst = a; repaint(); }
    for( auto* sct : sections ) { sct->refresh(); sct->repaint(); }
}

void StageEditor::FxPage::paint( juce::Graphics& g )
{
    g.fillAll( barBg );
    auto head = getLocalBounds().reduced( 18, 0 ).removeFromTop( 50 );
    g.setColour( colourOf( proc, inst ) );
    g.setFont( obz::font( skin, obz::Face::Heading, 14.f ) );
    const auto t = "EFFECTS  " + juce::String( StageProcessor::info( inst ).name ).toUpperCase();
    g.drawText( t, head, juce::Justification::centredLeft );
    g.setColour( dim );
    g.setFont( obz::font( skin, obz::Face::Label, 13.f ) );
    g.drawText( "Drive > Mod > Delay > Reverb > Lofi   (each instrument keeps its own)", head.withTrimmedLeft( 210 ).withTrimmedRight( 110 ),
                juce::Justification::centredLeft, true );
}

void StageEditor::FxPage::resized()
{
    auto r = getLocalBounds().reduced( 8, 0 );
    auto head = r.removeFromTop( 50 ).reduced( 10, 9 );
    resetButton.setBounds( head.removeFromRight( 90 ) );
    r.removeFromBottom( 8 );
    const int w = r.getWidth() / sections.size();
    for( auto* sct : sections ) sct->setBounds( r.removeFromLeft( w ) );
}

// ---- main screen -------------------------------------------------------------------------------

StageEditor::StageEditor( StageProcessor& p ) : AudioProcessorEditor( p ), proc( p )
{
    setLookAndFeel( &look );
    for( int i = 0; i < StageProcessor::NumInstruments; ++i )
    {
        auto& b = buttons[(size_t)i];
        b.setButtonText( StageProcessor::info( i ).name );
        b.setTooltip( StageProcessor::info( i ).blurb );
        b.setRadioGroupId( 1 );
        styleButton( b, colourOf( proc, i ) );
        b.onClick = [this, i] {
            if( editFavsButton.getToggleState() || juce::ModifierKeys::getCurrentModifiers().isPopupMenu() ) showColourMenu( i );
            else proc.selectInstrument( i );
        };
        addAndMakeVisible( b );

        columns.add( new SoundColumn( proc, i ) );
        browser.addAndMakeVisible( columns.getLast() );
    }
    addChildComponent( browser );

    styleButton( browseButton, obz::brandc::stage ); // app navigation in Stage violet
    browseButton.setTooltip( "Every sound of every instrument; tap one to play it" );
    browseButton.onClick = [this] { setBrowser( !browserOn ); };
    styleButton( fxButton, obz::brandc::stage );
    fxButton.setTooltip( "Effects of the playing instrument: drive, phaser / flanger / chorus, delay, reverb, tape / vinyl / sampler" );
    fxButton.onClick = [this] { setFx( !fxOn ); };
    addChildComponent( fxPage );
    styleButton( loopButton, obz::brandc::stage );
    loopButton.setTooltip( "Looper: record and launch audio / MIDI loops; the KeyLab pads play the clips (KeyLab: Loop button)" );
    loopButton.onClick = [this] { proc.setLoopMode( !proc.isLoopMode() ); setLoop( proc.isLoopMode() ); };
    addAndMakeVisible( loopButton );
    {
        LoopPage::Host h;
        h.colour = [this]( int i ) { return colourOf( proc, i ); };
        h.instrumentName = []( int i ) { return juce::String( StageProcessor::info( i ).name ); };
        h.hasInput = [this] { return proc.hasAudioInput(); };
        h.keyLabLinked = [this] { return proc.keyLab().isConnected(); };
        loopPage = std::make_unique<LoopPage>( proc.looper(), h );
        addChildComponent( *loopPage );
    }
    styleButton( prevButton, cream );
    styleButton( nextButton, cream );
    prevButton.onClick = [this] { proc.stepSound( -1 ); };
    nextButton.onClick = [this] { proc.stepSound( +1 ); };
    for( auto* b : { &browseButton, &fxButton, &prevButton, &nextButton } ) addAndMakeVisible( *b );

    for( int i = 0; i < StageProcessor::NumFavorites; ++i )
    {
        auto& b = favButtons[(size_t)i];
        b.onClick = [this, i] { favoriteClicked( i ); };
        addAndMakeVisible( b );
    }
    styleButton( editFavsButton, cream );
    editFavsButton.setClickingTogglesState( true );
    editFavsButton.setTooltip( "Tap a favorite to save the playing sound there, clear it, or give it a pad / control" );
    editFavsButton.onClick = [this] { refreshFavorites(); };
    styleButton( stageMidiButton, cream );
    stageMidiButton.setTooltip( "Pick controls for next / previous favorite, sound and instrument" );
    stageMidiButton.onClick = [this] { showStageMidiMenu(); };
    addAndMakeVisible( editFavsButton );
    addAndMakeVisible( stageMidiButton );

    // Keys / Pads: hide the on-screen keyboards and the favorites row for more room (saved)
    for( auto* b : { &keysButton, &padsButton } )
    {
        styleButton( *b, cream );
        b->setClickingTogglesState( true );
        addAndMakeVisible( *b );
    }
    keysButton.setTooltip( "Show or hide the instruments' on-screen keyboards" );
    padsButton.setTooltip( "Show or hide the favorites row (the KeyLab pads still work)" );
    keysButton.onClick = [this] { proc.showKeys.store( keysButton.getToggleState() ); resized(); };
    padsButton.onClick = [this] { proc.showFavorites.store( padsButton.getToggleState() ); resized(); repaint(); };
    shownKeys = proc.showKeys.load();
    shownPads = proc.showFavorites.load();
    keysButton.setToggleState( shownKeys, juce::dontSendNotification );
    padsButton.setToggleState( shownPads, juce::dontSendNotification );

    setResizable( true, true );
    setResizeLimits( 700, 480 + BarHeight + SoundBarHeight, 1800, 1300 + BarHeight + SoundBarHeight + FavBarHeight );
    setSize( 1100, 780 + BarHeight + SoundBarHeight + FavBarHeight );

    refresh();
    seenLoads = proc.keyLabLoads.load();
    if( proc.isBrowsing() ) setBrowser( true );
    startTimerHz( 15 );
}

StageEditor::~StageEditor()
{
    stopTimer();
    inner.reset(); // the instrument's own screen goes first (it tells its instrument it has closed)
    setLookAndFeel( nullptr );
}

void StageEditor::showInstrument( int index )
{
    if( index == shown ) return;
    if( inner ) removeChildComponent( inner.get() );
    inner.reset();
    shown = index;

    inner.reset( proc.instrument( index ).createEditorIfNeeded() );
    if( inner )
    {
        inner->setResizable( false, false ); // the whole window resizes instead
        addChildComponent( *inner );
        inner->setVisible( !browserOn && !fxOn && !loopOn );
        inner->toBack();
    }
    resized();
}

void StageEditor::setBrowser( bool on )
{
    browserOn = on;
    if( on ) fxOn = false;
    if( ( browserOn || fxOn ) && loopOn ) // Sounds / FX leave Loop mode
    {
        loopOn = false;
        proc.setLoopMode( false );
    }
    browseButton.setToggleState( browserOn, juce::dontSendNotification );
    fxButton.setToggleState( fxOn, juce::dontSendNotification );
    loopButton.setToggleState( loopOn, juce::dontSendNotification );
    browser.setVisible( browserOn );
    fxPage.setVisible( fxOn );
    loopPage->setVisible( loopOn );
    if( inner ) inner->setVisible( !browserOn && !fxOn && !loopOn );
    refresh();
}

void StageEditor::setLoop( bool on )
{
    loopOn = on;
    if( on ) browserOn = fxOn = false;
    setBrowser( browserOn );
}

void StageEditor::setFx( bool on )
{
    fxOn = on;
    if( on ) browserOn = false;
    setBrowser( browserOn );
}

void StageEditor::refresh()
{
    const int a = proc.getActiveInstrument();
    for( int i = 0; i < StageProcessor::NumInstruments; ++i )
    {
        buttons[(size_t)i].setToggleState( i == a, juce::dontSendNotification );
        buttons[(size_t)i].setColour( juce::TextButton::buttonOnColourId, colourOf( proc, i ) );
    }
    showInstrument( a );
    if( proc.isLoopMode() != loopOn ) { setLoop( proc.isLoopMode() ); return; } // the KeyLab's Loop button
    for( auto* c : columns ) { c->refresh(); c->repaint(); }
    if( fxOn ) fxPage.refresh();
    refreshFavorites();
    repaint( 0, 0, getWidth(), safeTop + BarHeight + SoundBarHeight + FavBarHeight );
    if( proc.showKeys.load() != shownKeys || proc.showFavorites.load() != shownPads ) // changed by a restored session
    {
        keysButton.setToggleState( proc.showKeys.load(), juce::dontSendNotification );
        padsButton.setToggleState( proc.showFavorites.load(), juce::dontSendNotification );
        resized();
        repaint();
    }
}

void StageEditor::showColourMenu( int inst )
{
    static const std::pair<const char*, juce::uint32> choices[] = {
        { "Amber", 0xffd9a35b }, { "Orange", 0xffff9f43 }, { "Coral", 0xffff7b54 }, { "Gold", 0xffe8b04a }, { "Teal", 0xff63c5b5 },
        { "Red", 0xffe0453a }, { "Pink", 0xffff6fb5 }, { "Purple", 0xffa77bff }, { "Blue", 0xff4f8dff }, { "Cyan", 0xff3fd0e8 },
        { "Green", 0xff5fd36a }, { "Lime", 0xffc4e83f },
    };
    juce::PopupMenu m;
    m.addSectionHeader( juce::String( "Colour for " ) + StageProcessor::info( inst ).name + " (screen and pads)" );
    for( int k = 0; k < (int)std::size( choices ); ++k )
        m.addColouredItem( 1 + k, choices[k].first, juce::Colour( choices[k].second ), true,
                           proc.instrumentColour( inst ) == juce::Colour( choices[k].second ) );
    m.showMenuAsync( juce::PopupMenu::Options().withTargetComponent( buttons[(size_t)inst] ), [this, inst]( int r ) {
        if( r > 0 ) proc.setInstrumentColour( inst, juce::Colour( choices[r - 1].second ) );
    } );
}

void StageEditor::refreshFavorites()
{
    const int cur = proc.currentFavorite();
    const bool edit = editFavsButton.getToggleState();
    for( int i = 0; i < StageProcessor::NumFavorites; ++i )
    {
        auto& b = favButtons[(size_t)i];
        const auto& f = proc.favorite( i );
        const auto name = proc.favoriteName( i );
        b.setButtonText( juce::String( i + 1 ) + ( name.isEmpty() ? juce::String( edit ? "  +" : "" ) : "  " + name ) );
        b.setTooltip( f.isEmpty() ? "Empty: tap to save the playing sound here"
                                  : juce::String( StageProcessor::info( f.inst ).name ) + ": " + name + "   (" + proc.describeTarget( i ) + ")" );
        // playing = filled in its colour; filled = its colour as text; empty = dim
        const auto col = f.isEmpty() ? dim : colourOf( proc, f.inst );
        b.setToggleState( i == cur, juce::dontSendNotification );
        b.setColour( juce::TextButton::buttonOnColourId, col );
        b.setColour( juce::TextButton::textColourOnId, juce::Colours::black );
        b.setColour( juce::TextButton::textColourOffId, f.isEmpty() ? dim : col );
    }
}

void StageEditor::favoriteClicked( int slot )
{
    if( !editFavsButton.getToggleState() )
    {
        if( proc.favorite( slot ).isEmpty() )
        {
            // empty slot outside Edit: offer to save there right away
            proc.saveFavorite( slot );
            return;
        }
        proc.recallFavorite( slot );
        return;
    }
    juce::PopupMenu m;
    const int a = proc.getActiveInstrument();
    m.addItem( 1, "Save here: " + juce::String( StageProcessor::info( a ).name ) + " / " + proc.instrument( a ).getProgramName( proc.instrument( a ).getCurrentProgram() ) );
    m.addItem( 2, "Clear", !proc.favorite( slot ).isEmpty() );
    m.addSeparator();
    m.addItem( 3, "Pick a pad / control for it (now: " + proc.describeTarget( slot ) + ")" );
    m.addItem( 4, "Forget its pad / control", proc.describeTarget( slot ) != "-" );
    m.showMenuAsync( juce::PopupMenu::Options().withTargetComponent( favButtons[(size_t)slot] ), [this, slot]( int r ) {
        if( r == 1 ) proc.saveFavorite( slot );
        if( r == 2 ) proc.clearFavorite( slot );
        if( r == 3 ) proc.learnTarget( slot );
        if( r == 4 ) proc.forgetTarget( slot );
    } );
}

void StageEditor::showStageMidiMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader( "Tap a job, then press the pad / button / key you want for it" );
    for( int t = StageProcessor::NextFav; t < StageProcessor::NumTargets; ++t )
        m.addItem( 100 + t, StageProcessor::targetName( t ) + "   (" + proc.describeTarget( t ) + ")" );
    m.addSeparator();
    if( proc.learningTarget() >= 0 ) m.addItem( 1, "Stop picking" );
    m.addItem( 2, "Back to the defaults (KeyLab pads = favorites 1-16)" );
    m.showMenuAsync( juce::PopupMenu::Options().withTargetComponent( stageMidiButton ), [this]( int r ) {
        if( r >= 100 ) proc.learnTarget( r - 100 );
        if( r == 1 ) proc.learnTarget( -1 );
        if( r == 2 ) proc.resetStageMidi();
    } );
}

void StageEditor::timerCallback()
{
    // follows changes from the KeyLab, the host, or the instrument's own screen
    const int c = proc.changed.load();
    if( c != seenChange )
    {
        seenChange = c;
        refresh();
    }
    const auto last = proc.keyLab().lastReceived();
    if( last != lastSeen )
    {
        lastSeen = last;
        repaint( 0, 0, getWidth(), safeTop + BarHeight );
    }
    // KeyLab browsing opens the sound list so you can see where the knob is; pressing the knob loads
    // the sound and goes back to the instrument's own screen (so does giving up on browsing).
    const int loads = proc.keyLabLoads.load();
    if( loads != seenLoads )
    {
        seenLoads = loads;
        if( browserOn ) setBrowser( false );
        openedByKnob = false;
    }
    if( proc.isBrowsing() && !browserOn && !loopOn ) // (in Loop mode the loops stay on screen; the KeyLab shows the name)
    {
        setBrowser( true );
        openedByKnob = true;
    }
    if( !proc.isBrowsing() && openedByKnob )
    {
        openedByKnob = false;
        if( browserOn ) setBrowser( false );
    }
}

void StageEditor::paint( juce::Graphics& g )
{
    if( safeTop > 0 ) obz::background( g, getLocalBounds().removeFromTop( safeTop + BarHeight ), skin ); // under the iPad status bar
    g.setColour( barBg );
    g.fillRect( safeBounds().withTrimmedTop( BarHeight + SoundBarHeight ) );
    obz::background( g, safeBounds().removeFromTop( BarHeight + SoundBarHeight ), skin );
    {
        // House Lights: the top takes on the colour of whatever is playing
        const auto c  = colourOf( proc, proc.getActiveInstrument() );
        const auto tb = safeBounds().removeFromTop( BarHeight + SoundBarHeight ).toFloat();
        g.setGradientFill( juce::ColourGradient( c.withAlpha( 0.2f ), tb.getX() + 260.f, tb.getBottom() - 20.f, c.withAlpha( 0.f ),
                                                 tb.getX() + 900.f, tb.getY(), true ) );
        g.fillRect( tb );
    }
    auto top = safeBounds().removeFromTop( BarHeight );
    g.setColour( barLine );
    g.fillRect( top.removeFromBottom( 1 ) );

    obz::brand( g, top.reduced( 14, 0 ), skin, juce::String( "Stage " ) + OBZ_VERSION, dim, 13.f, true );

    // KeyLab status, top right
    auto& link = proc.keyLab();
    juce::String status = "KeyLab: not connected";
    juce::Colour dot = dim;
    if( link.isConnected() && !link.isInDawMode() ) { status = "KeyLab: press Prog until DAW"; dot = warn; }
    else if( link.isConnected() ) { status = "KeyLab linked"; dot = good; }
    auto st = top.reduced( 14, 0 ).withLeft( buttons.back().getRight() + 18 );
    g.setColour( dot );
    g.fillEllipse( st.removeFromLeft( 12 ).withSizeKeepingCentre( 10, 10 ).toFloat() );
    st.removeFromLeft( 8 );
    g.setColour( dim );
    g.setFont( obz::font( skin, obz::Face::Label, 13.f ) );
    if( link.isConnected() ) // second line: what the keyboard last sent, to check the knob gets through
    {
        g.setFont( obz::font( skin, obz::Face::Label, 13.f ) );
        g.drawText( status, st.removeFromTop( st.getHeight() / 2 ), juce::Justification::bottomLeft, true );
        g.setFont( obz::font( skin, obz::Face::Label, 11.f ) );
        g.drawText( "last: " + ( lastSeen.isEmpty() ? juce::String( "nothing yet" ) : lastSeen ), st, juce::Justification::topLeft, true );
    }
    else
    {
        g.setFont( obz::font( skin, obz::Face::Label, 13.f ) );
        g.drawText( status, st, juce::Justification::centredLeft, true );
    }

    // the playing sound
    auto sb = safeBounds().withTrimmedTop( BarHeight ).removeFromTop( SoundBarHeight );
    g.setColour( barLine );
    g.fillRect( sb.removeFromBottom( 1 ) );
    const int a = proc.getActiveInstrument();
    const int s = proc.instrument( a ).getCurrentProgram();
    auto text = sb.withTrimmedLeft( 14 + 110 + 8 + 64 + 8 + 70 + 10 + 52 + 10 ).withTrimmedRight( 52 + 24 + 2 * ( 70 + 8 ) );
    g.setColour( colourOf( proc, a ) );
    g.setFont( obz::font( skin, obz::Face::Heading, 13.f ) );
    const auto instText = juce::String( StageProcessor::info( a ).name ).toUpperCase() + "  " + juce::String( s + 1 ) + "/" + juce::String( proc.numSounds( a ) );
    g.drawText( instText, text.removeFromLeft( 150 ), juce::Justification::centredLeft );
    g.setColour( cream );
    g.setFont( obz::font( skin, obz::Face::Display, 36.f ) );
    if( proc.learningTarget() >= 0 )
    {
        g.setColour( warn );
        g.setFont( obz::font( skin, obz::Face::Heading, 15.f ) );
        g.drawText( "Press a pad / button / key for: " + StageProcessor::targetName( proc.learningTarget() ), text, juce::Justification::centredLeft, true );
    }
    else
        g.drawText( proc.instrument( a ).getProgramName( s ), text, juce::Justification::centredLeft, true );

    auto fb = safeBounds().withTrimmedTop( BarHeight + SoundBarHeight ).removeFromTop( favBarHeight() );
    g.setColour( barLine );
    g.fillRect( fb.removeFromBottom( 1 ) );
}

void StageEditor::resized()
{
    // the iPad app: below the status bar (time, battery, Wi-Fi); nothing inside a host
    safeTop = obz::topSafeInset( *this, proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone );
    auto area = safeBounds();
    auto bar = area.removeFromTop( BarHeight ).reduced( 0, 7 );
    const int w = 92, gap = 8;
    const int total = StageProcessor::NumInstruments * w + ( StageProcessor::NumInstruments - 1 ) * gap;
    int x = juce::jlimit( 210, juce::jmax( 210, getWidth() - 250 - total ), ( getWidth() - total ) / 2 );
    for( auto& b : buttons )
    {
        b.setBounds( x, bar.getY(), w, bar.getHeight() );
        x += w + gap;
    }

    auto sb = area.removeFromTop( SoundBarHeight ).reduced( 14, 9 );
    browseButton.setBounds( sb.removeFromLeft( 110 ) );
    sb.removeFromLeft( 8 );
    fxButton.setBounds( sb.removeFromLeft( 64 ) );
    sb.removeFromLeft( 8 );
    loopButton.setBounds( sb.removeFromLeft( 70 ) );
    sb.removeFromLeft( 10 );
    prevButton.setBounds( sb.removeFromLeft( 52 ) );
    nextButton.setBounds( sb.removeFromRight( 52 ) );
    sb.removeFromRight( 10 );
    padsButton.setBounds( sb.removeFromRight( 70 ) );
    sb.removeFromRight( 8 );
    keysButton.setBounds( sb.removeFromRight( 70 ) );

    shownKeys = proc.showKeys.load();
    shownPads = proc.showFavorites.load();
    for( auto& b : favButtons ) b.setVisible( shownPads );
    editFavsButton.setVisible( shownPads );
    stageMidiButton.setVisible( shownPads );
    auto fb = area.removeFromTop( favBarHeight() ).reduced( 14, 7 );
    auto side = fb.removeFromRight( 64 );
    editFavsButton.setBounds( side.removeFromTop( side.getHeight() / 2 - 2 ) );
    side.removeFromTop( 4 );
    stageMidiButton.setBounds( side );
    fb.removeFromRight( 12 );
    // laid out like the KeyLab pads: bank A (pads 1-4 on top, 5-8 below), then bank B
    const int fgap = 4, bankGap = 16;
    const int fw = ( fb.getWidth() - 6 * fgap - bankGap ) / 8, fh = ( fb.getHeight() - fgap ) / 2;
    for( int i = 0; i < StageProcessor::NumFavorites; ++i )
    {
        const int bank = i / 8, j = i % 8, row = j / 4, col = j % 4 + bank * 4;
        const int x = fb.getX() + col * ( fw + fgap ) + ( bank ? bankGap - fgap : 0 );
        favButtons[(size_t)i].setBounds( x, fb.getY() + row * ( fh + fgap ), fw, fh );
    }

    browser.setBounds( area );
    auto cols = browser.getLocalBounds().reduced( 8 );
    const int cw = ( cols.getWidth() - ( StageProcessor::NumInstruments - 1 ) * 8 ) / StageProcessor::NumInstruments;
    for( auto* c : columns )
    {
        c->setBounds( cols.removeFromLeft( cw ) );
        cols.removeFromLeft( 8 );
    }
    fxPage.setBounds( area );
    loopPage->setBounds( area );
    layoutInner( area );
}

// The instrument's own screen. With Keys off its keyboard is pushed below the window: the screen is
// made taller by the keyboard's height, so the controls get all the room (the instrument's code is
// unchanged; its keyboard row simply falls outside the window).
void StageEditor::layoutInner( juce::Rectangle<int> area )
{
    if( !inner ) return;
    inner->setBounds( area );
    juce::Component* kb = nullptr;
    std::function<void( juce::Component& )> find = [&]( juce::Component& c ) {
        for( auto* ch : c.getChildren() )
        {
            if( kb ) return;
            if( dynamic_cast<juce::KeyboardComponentBase*>( ch ) ) kb = ch;
            else find( *ch );
        }
    };
    find( *inner );
    if( kb == nullptr ) return;
    kb->setVisible( shownKeys );
    if( shownKeys ) return;
    // the keyboard height can depend on the screen height, so settle it in a few steps
    for( int i = 0; i < 12; ++i )
    {
        const int kbTop = inner->getLocalArea( kb->getParentComponent(), kb->getBounds() ).getY();
        const int h = area.getHeight() + ( inner->getHeight() - kbTop );
        if( std::abs( h - inner->getHeight() ) <= 1 ) break;
        inner->setBounds( area.withHeight( h ) );
    }
}
