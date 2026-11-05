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
    juce::Colour colourOf( int i ) { return juce::Colour( StageProcessor::info( i ).colour ); }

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
    g.setColour( playing ? colourOf( inst ) : cream );
    g.setFont( obz::font( skin, obz::Face::Heading, 13.f ) );
    g.drawText( juce::String( StageProcessor::info( inst ).name ).toUpperCase(), top.reduced( 12, 0 ), juce::Justification::centredLeft );
    g.setColour( colourOf( inst ) );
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
        g.setColour( colourOf( inst ) );
        g.fillRoundedRectangle( r.toFloat(), 5.f );
    }
    else if( proc.instrument( inst ).getCurrentProgram() == row ) // this instrument's sound, ready to go
    {
        g.setColour( colourOf( inst ).withAlpha( 0.22f ) );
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
        styleButton( b, colourOf( i ) );
        b.onClick = [this, i] { proc.selectInstrument( i ); };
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

    setResizable( true, true );
    setResizeLimits( 760, 520 + BarHeight + SoundBarHeight, 1800, 1300 + BarHeight + SoundBarHeight );
    setSize( 1100, 780 + BarHeight + SoundBarHeight );

    refresh();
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
        buttons[(size_t)i].setToggleState( i == a, juce::dontSendNotification );
    showInstrument( a );
    for( auto* c : columns ) { c->refresh(); c->repaint(); }
    repaint( 0, 0, getWidth(), BarHeight + SoundBarHeight );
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
    // KeyLab browsing opens the browser so you can see where the knob is
    if( proc.isBrowsing() && !browserOn ) setBrowser( true );
}

void StageEditor::paint( juce::Graphics& g )
{
    g.setColour( barBg );
    g.fillRect( getLocalBounds().withTrimmedTop( BarHeight + SoundBarHeight ) );
    obz::background( g, getLocalBounds().removeFromTop( BarHeight + SoundBarHeight ), skin );
    {
        // House Lights: the top takes on the colour of whatever is playing
        const auto c  = colourOf( proc.getActiveInstrument() );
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
    g.setColour( colourOf( a ) );
    g.setFont( obz::font( skin, obz::Face::Heading, 13.f ) );
    const auto instText = juce::String( StageProcessor::info( a ).name ).toUpperCase() + "  " + juce::String( s + 1 ) + "/" + juce::String( proc.numSounds( a ) );
    g.drawText( instText, text.removeFromLeft( 150 ), juce::Justification::centredLeft );
    g.setColour( cream );
    g.setFont( obz::font( skin, obz::Face::Display, 36.f ) );
    g.drawText( proc.instrument( a ).getProgramName( s ), text, juce::Justification::centredLeft, true );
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
