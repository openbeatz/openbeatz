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
        b.setColour( juce::TextButton::textColourOnId, juce::Colours::black );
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

    styleButton( browseButton, cream );
    browseButton.setTooltip( "Every sound of every instrument; tap one to play it" );
    browseButton.onClick = [this] { setBrowser( !browserOn ); };
    styleButton( prevButton, cream );
    styleButton( nextButton, cream );
    prevButton.onClick = [this] { proc.stepSound( -1 ); };
    nextButton.onClick = [this] { proc.stepSound( +1 ); };
    for( auto* b : { &browseButton, &prevButton, &nextButton } ) addAndMakeVisible( *b );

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

    setResizable( true, true );
    setResizeLimits( 760, 520 + BarHeight + SoundBarHeight + FavBarHeight, 1800, 1300 + BarHeight + SoundBarHeight + FavBarHeight );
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
        inner->setVisible( !browserOn );
        inner->toBack();
    }
    resized();
}

void StageEditor::setBrowser( bool on )
{
    browserOn = on;
    browseButton.setToggleState( on, juce::dontSendNotification );
    browser.setVisible( on );
    if( inner ) inner->setVisible( !on );
    refresh();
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
    for( auto* c : columns ) { c->refresh(); c->repaint(); }
    refreshFavorites();
    repaint( 0, 0, getWidth(), BarHeight + SoundBarHeight + FavBarHeight );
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
        repaint( 0, 0, getWidth(), BarHeight );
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
    if( proc.isBrowsing() && !browserOn )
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
    g.setColour( barBg );
    g.fillRect( getLocalBounds().withTrimmedTop( BarHeight + SoundBarHeight ) );
    obz::background( g, getLocalBounds().removeFromTop( BarHeight + SoundBarHeight ), skin );
    {
        // House Lights: the top takes on the colour of whatever is playing
        const auto c  = colourOf( proc, proc.getActiveInstrument() );
        const auto tb = getLocalBounds().removeFromTop( BarHeight + SoundBarHeight ).toFloat();
        g.setGradientFill( juce::ColourGradient( c.withAlpha( 0.2f ), tb.getX() + 260.f, tb.getBottom() - 20.f, c.withAlpha( 0.f ),
                                                 tb.getX() + 900.f, tb.getY(), true ) );
        g.fillRect( tb );
    }
    auto top = getLocalBounds().removeFromTop( BarHeight );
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
    auto sb = getLocalBounds().withTrimmedTop( BarHeight ).removeFromTop( SoundBarHeight );
    g.setColour( barLine );
    g.fillRect( sb.removeFromBottom( 1 ) );
    const int a = proc.getActiveInstrument();
    const int s = proc.instrument( a ).getCurrentProgram();
    auto text = sb.withTrimmedLeft( 14 + 110 + 10 + 52 + 10 ).withTrimmedRight( 52 + 24 );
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

    auto fb = getLocalBounds().withTrimmedTop( BarHeight + SoundBarHeight ).removeFromTop( FavBarHeight );
    g.setColour( barLine );
    g.fillRect( fb.removeFromBottom( 1 ) );
}

void StageEditor::resized()
{
    auto area = getLocalBounds();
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
    sb.removeFromLeft( 10 );
    prevButton.setBounds( sb.removeFromLeft( 52 ) );
    nextButton.setBounds( sb.removeFromRight( 52 ) );

    auto fb = area.removeFromTop( FavBarHeight ).reduced( 14, 7 );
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
    const int cw = ( cols.getWidth() - 4 * 8 ) / StageProcessor::NumInstruments;
    for( auto* c : columns )
    {
        c->setBounds( cols.removeFromLeft( cw ) );
        cols.removeFromLeft( 8 );
    }
    if( inner ) inner->setBounds( area );
}
