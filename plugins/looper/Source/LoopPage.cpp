// SPDX-License-Identifier: AGPL-3.0-or-later

#include "LoopPage.h"

using namespace obzloop;

namespace
{
    const auto&        skin = obz::house();
    const juce::Colour panel = skin.field, line = skin.line, cream = skin.ink, dim = skin.muted, bg = skin.bg,
                       good = skin.extra[0], warn = skin.extra[1], red = juce::Colour( 0xffe8473a );

    // The looper's own icons (24 x 24 grid, drawn as strokes like the OBZ icon set).
    const char* loopIcon( const juce::String& id )
    {
        static const std::map<juce::String, const char*> table = {
            { "play", "M8 5v14l11-7z" },
            { "pause", "M8 5v14M16 5v14" },
            { "stop", "M6 6h12v12H6z" },
            { "rec", "M12 12m-6 0a6 6 0 1 0 12 0a6 6 0 1 0-12 0" },
            { "overdub", "M10 12m-6 0a6 6 0 1 0 12 0a6 6 0 1 0-12 0M19 8v8M15 12h8" },
            { "undo", "M9 14L4 9l5-5M4 9h11a5 5 0 0 1 0 10h-3" },
            { "redo", "M15 14l5-5-5-5M20 9H9a5 5 0 0 0 0 10h3" },
            { "tap", "M9 12V5.5a2 2 0 0 1 4 0V11M13 10.5a2 2 0 0 1 4 0V15c0 3.5-2.2 6-5.5 6S6 18.5 6 15.5V13a1.5 1.5 0 0 1 3 0" },
            { "minus", "M6 12h12" },
            { "plus", "M6 12h12M12 6v12" },
            { "metronome", "M9 3h6l4 18H5zM7 16h10M12 16l5-10" },
            { "countin", "M12 13m-8 0a8 8 0 1 0 16 0a8 8 0 1 0-16 0M12 9v4l3 2M9 2h6" },
            { "mic", "M12 3a3 3 0 0 0-3 3v6a3 3 0 0 0 6 0V6a3 3 0 0 0-3-3zM5.5 11a6.5 6.5 0 0 0 13 0M12 17.5V21" },
            { "clear", "M4 7h16M9 7V4h6v3M6 7l1 13h10l1-13" },
            { "wave", "M3 12h2.5l2-6 3 12 3-9 2 5 1.5-2H21" },
            { "midi", "M12 12m-8.5 0a8.5 8.5 0 1 0 17 0a8.5 8.5 0 1 0-17 0M7.5 12h.01M16.5 12h.01M12 7.5h.01M8.8 8.8h.01M15.2 8.8h.01M10 17h4" },
            { "keys", "M3 5h18v14H3zM7.5 5v8M12 5v8M16.5 5v8" },
            { "both", "M3 5h11v14H3zM6.5 5v8M10 5v8M19 6a2 2 0 0 0-2 2v4a2 2 0 0 0 4 0V8a2 2 0 0 0-2-2zM19 16v3" },
            { "mute", "M4 9h4l5-4v14l-5-4H4zM16 9l5 6M21 9l-5 6" },
            { "loop", "M17 3l3 3-3 3M4 11V9a3 3 0 0 1 3-3h13M7 21l-3-3 3-3M20 13v2a3 3 0 0 1-3 3H4" },
        };
        auto it = table.find( id );
        return it != table.end() ? it->second : nullptr;
    }

    void drawLoopIcon( juce::Graphics& g, const juce::String& id, juce::Rectangle<float> r, juce::Colour c )
    {
        const char* d = loopIcon( id );
        if( d == nullptr || r.isEmpty() ) return;
        static std::map<juce::String, juce::Path> cache;
        auto& p = cache[id];
        if( p.isEmpty() ) p = juce::Drawable::parseSVGPath( d );
        const float side = juce::jmin( r.getWidth(), r.getHeight() ), scale = side / 24.f;
        auto t = juce::AffineTransform::scale( scale ).translated( r.getCentreX() - side / 2.f, r.getCentreY() - side / 2.f );
        g.setColour( c );
        if( id == "play" || id == "stop" || id == "rec" ) g.fillPath( p, t ); // the transport symbols are solid
        else g.strokePath( p, juce::PathStrokeType( juce::jmax( 1.2f, 1.7f * scale ), juce::PathStrokeType::curved, juce::PathStrokeType::rounded ), t );
    }

    juce::Font labelFont( float h ) { return obz::font( skin, obz::Face::Label, h ); }
    juce::Font headFont( float h ) { return obz::font( skin, obz::Face::Heading, h ); }

    void style( juce::TextButton& b, juce::Colour on )
    {
        b.setColour( juce::TextButton::buttonOnColourId, on );
        b.setColour( juce::TextButton::textColourOffId, cream );
        b.setColour( juce::TextButton::textColourOnId, juce::Colours::black );
    }
}

// ---- icon button --------------------------------------------------------------------------------

LoopPage::IconButton::IconButton( const juce::String& text, const juce::String& i ) : juce::TextButton( text ), icon( i ) {}

void LoopPage::IconButton::paintButton( juce::Graphics& g, bool over, bool down )
{
    auto& lf = getLookAndFeel();
    const bool on = getToggleState();
    lf.drawButtonBackground( g, *this, findColour( on ? buttonOnColourId : buttonColourId ), over, down );
    const auto c = findColour( on ? textColourOnId : textColourOffId ).withMultipliedAlpha( isEnabled() ? 1.f : 0.4f );
    auto r = getLocalBounds().toFloat().reduced( 8.f, 4.f );
    const float iconSide = juce::jmin( 20.f, r.getHeight() * 0.62f );
    const auto text = getButtonText();
    g.setFont( labelFont( juce::jmin( 15.f, r.getHeight() * 0.42f ) ) );
    if( text.isEmpty() ) { drawLoopIcon( g, icon, r.withSizeKeepingCentre( iconSide, iconSide ), c ); return; }
    if( icon.isEmpty() || loopIcon( icon ) == nullptr )
    {
        g.setColour( c );
        g.drawFittedText( text, r.toNearestInt(), juce::Justification::centred, 1 );
        return;
    }
    const float tw = juce::GlyphArrangement::getStringWidth( g.getCurrentFont(), text );
    const float total = iconSide + 6.f + tw;
    auto content = r.withSizeKeepingCentre( juce::jmin( total, r.getWidth() ), r.getHeight() );
    drawLoopIcon( g, icon, content.removeFromLeft( iconSide ).withSizeKeepingCentre( iconSide, iconSide ), c );
    content.removeFromLeft( 6.f );
    g.setColour( c );
    g.drawFittedText( text, content.toNearestInt(), juce::Justification::centredLeft, 1, 0.8f );
}

// ---- clip cell -----------------------------------------------------------------------------------

LoopPage::ClipCell::ClipCell( LoopPage& p, int c ) : page( p ), clip( c ) {}

void LoopPage::ClipCell::mouseDown( const juce::MouseEvent& ) { page.loops.pressPad( clip ); }
void LoopPage::ClipCell::mouseUp( const juce::MouseEvent& ) { page.loops.releasePad( clip ); }

void LoopPage::ClipCell::paint( juce::Graphics& g )
{
    const auto st = page.loops.clip( clip );
    const bool blink = ( page.tick / 5 ) % 2 == 0;
    const bool running = page.loops.isRunning();
    const bool selected = page.loops.selectedTrack() == trackOf( clip );
    auto r = getLocalBounds().toFloat().reduced( 2.f );
    const float rad = 9.f;
    const auto col = st.instrument >= 0 && page.host.colour ? page.host.colour( st.instrument ) : cream;

    juce::Colour fill = panel, text = dim;
    juce::String big, small;
    juce::String icon;
    switch( st.state )
    {
        case ClipState::Empty:
            big = "";
            icon = "rec";
            break;
        case ClipState::Recording:
            fill = red.withAlpha( blink ? 0.95f : 0.75f );
            text = juce::Colours::white;
            big = "REC";
            small = juce::String( st.bars ) + ( st.bars == 1 ? " bar" : " bars" );
            break;
        case ClipState::Playing:
            fill = running ? col : col.withAlpha( 0.45f );
            text = juce::Colours::black;
            icon = running ? ( st.midi ? "midi" : "wave" ) : "pause";
            big = st.overdub ? "DUB" : "";
            small = juce::String( st.bars ) + ( st.bars == 1 ? " bar" : " bars" );
            break;
        case ClipState::Stopped:
            fill = col.withAlpha( 0.22f );
            text = cream;
            icon = "play";
            small = juce::String( st.bars ) + ( st.bars == 1 ? " bar" : " bars" );
            break;
    }
    if( st.pending != Pending::None ) // waiting for the bar: says so where the length goes
        small = st.pending == Pending::Record ? "rec on bar" : st.pending == Pending::Play ? "plays on bar"
              : st.pending == Pending::Stop ? "stops on bar" : "loops on bar";
    g.setColour( fill );
    g.fillRoundedRectangle( r, rad );

    // where the loop is (playing) or how far a fixed-length recording has got
    if( st.progress > 0.f && ( st.state == ClipState::Playing || st.state == ClipState::Recording ) )
    {
        auto bar = r.reduced( 6.f, 0.f ).removeFromBottom( 5.f ).translated( 0.f, -5.f );
        g.setColour( juce::Colours::black.withAlpha( 0.25f ) );
        g.fillRoundedRectangle( bar, 2.5f );
        g.setColour( juce::Colours::black.withAlpha( 0.6f ) );
        g.fillRoundedRectangle( bar.withWidth( bar.getWidth() * st.progress ), 2.5f );
    }

    // outline: selected track, waiting for the bar (blinks), overdubbing (red)
    juce::Colour edge = selected ? cream.withAlpha( 0.55f ) : line;
    float edgeW = selected ? 1.5f : 1.f;
    if( st.pending != Pending::None ) { edge = ( st.pending == Pending::Record ? red : cream ).withAlpha( blink ? 1.f : 0.25f ); edgeW = 3.f; }
    if( st.overdub ) { edge = red; edgeW = 3.f; }
    g.setColour( edge );
    g.drawRoundedRectangle( r.reduced( edgeW / 2.f ), rad, edgeW );

    auto inner = r.reduced( 8.f, 6.f );
    // pad number, as on the KeyLab (bank A 1-8, bank B 9-16)
    g.setColour( st.state == ClipState::Playing && running ? juce::Colours::black.withAlpha( 0.55f ) : dim );
    g.setFont( labelFont( 11.f ) );
    const auto padNo = juce::String( slotOf( clip ) * 8 + trackOf( clip ) + 1 );
    g.drawText( getWidth() < 110 ? padNo : juce::String( slotOf( clip ) == 0 ? "A" : "B" ) + " pad " + padNo,
                inner.removeFromTop( 13.f ).toNearestInt(), juce::Justification::topLeft );
    const float side = juce::jmin( 26.f, inner.getHeight() * 0.5f );
    if( icon.isNotEmpty() )
    {
        auto ic = juce::Rectangle<float>( side, side ).withCentre( inner.getCentre().translated( 0.f, small.isEmpty() ? 0.f : -6.f ) );
        drawLoopIcon( g, icon, ic, st.state == ClipState::Empty ? ( selected ? red.withAlpha( 0.6f ) : dim.withAlpha( 0.45f ) ) : text );
    }
    if( big.isNotEmpty() )
    {
        g.setColour( text );
        g.setFont( headFont( juce::jmin( 18.f, inner.getHeight() * 0.35f ) ) );
        g.drawText( big, inner.toNearestInt().withTrimmedBottom( small.isEmpty() ? 0 : 14 ), juce::Justification::centred );
    }
    if( small.isNotEmpty() )
    {
        g.setColour( text.withAlpha( 0.8f ) );
        g.setFont( labelFont( 12.f ) );
        g.drawText( small, inner.removeFromBottom( 16.f ).toNearestInt(), juce::Justification::centred );
    }
}

// ---- track strip ---------------------------------------------------------------------------------

LoopPage::Strip::Strip( LoopPage& p, int t ) : page( p ), track( t ), a( p, clipIndex( t, 0 ) ), b( p, clipIndex( t, 1 ) )
{
    for( auto* btn : { &typeButton, &sourceButton, &muteButton } )
    {
        style( *btn, cream );
        addAndMakeVisible( *btn );
    }
    style( muteButton, warn );
    muteButton.setClickingTogglesState( true );
    typeButton.setTooltip( "Audio records the sound; MIDI records the notes and plays them on their instrument" );
    sourceButton.setTooltip( "What an audio loop records: the keys (OB Stage's sound), the audio input, or both" );
    typeButton.onClick = [this] { page.loops.setTrackMidi( track, !page.loops.trackIsMidi( track ) ); page.loops.selectTrack( track ); refresh(); };
    sourceButton.onClick = [this] {
        const int next = ( (int)page.loops.trackSourceOf( track ) + 1 ) % 3;
        page.loops.setTrackSource( track, (Source)next );
        refresh();
    };
    muteButton.onClick = [this] { page.loops.setTrackMute( track, muteButton.getToggleState() ); };
    addAndMakeVisible( a );
    addAndMakeVisible( b );
    fader.setSliderStyle( juce::Slider::LinearVertical );
    fader.setTextBoxStyle( juce::Slider::NoTextBox, true, 0, 0 );
    fader.setRange( 0.0, 1.0 );
    fader.setDoubleClickReturnValue( true, 0.8 );
    fader.onValueChange = [this] { page.loops.setTrackVolume( track, (float)fader.getValue() ); };
    addAndMakeVisible( fader );
    refresh();
}

void LoopPage::Strip::refresh()
{
    const bool midi = page.loops.trackIsMidi( track );
    typeButton.setButtonText( midi ? "MIDI" : "Audio" );
    typeButton.icon = midi ? "midi" : "wave";
    const auto src = page.loops.trackSourceOf( track );
    const bool input = page.host.hasInput && page.host.hasInput();
    sourceButton.setVisible( !midi && input );
    sourceButton.setButtonText( src == Source::Keys ? "Keys" : src == Source::Input ? "Input" : "Both" );
    sourceButton.icon = src == Source::Keys ? "keys" : src == Source::Input ? "mic" : "both";
    muteButton.setToggleState( page.loops.trackMuted( track ), juce::dontSendNotification );
    if( !fader.isMouseButtonDown() ) fader.setValue( page.loops.trackVolumeOf( track ), juce::dontSendNotification );
    typeButton.repaint();
    sourceButton.repaint();
    a.repaint();
    b.repaint();
    repaint( getLocalBounds().removeFromTop( 30 ) );
}

void LoopPage::Strip::resized()
{
    auto r = getLocalBounds();
    r.removeFromTop( 28 ); // number + what plays (painted)
    const int bh = juce::jlimit( 26, 36, getHeight() / 14 );
    typeButton.setBounds( r.removeFromTop( bh ).reduced( 2, 0 ) );
    r.removeFromTop( 4 );
    const int cellH = juce::jlimit( 54, 150, ( r.getHeight() - 2 * bh - 150 ) / 2 );
    a.setBounds( r.removeFromTop( cellH ) );
    r.removeFromTop( 4 );
    b.setBounds( r.removeFromTop( cellH ) );
    r.removeFromTop( 6 );
    auto low = r.removeFromBottom( bh );
    muteButton.setBounds( low.reduced( 2, 0 ) );
    r.removeFromBottom( 4 );
    sourceButton.setBounds( r.removeFromTop( bh ).reduced( 2, 0 ) ); // (room kept when hidden, so the faders line up)
    r.removeFromTop( 4 );
    fader.setBounds( r.withSizeKeepingCentre( juce::jmin( 44, r.getWidth() ), r.getHeight() ) );
}

void LoopPage::Strip::paint( juce::Graphics& g )
{
    const bool sel = page.loops.selectedTrack() == track;
    auto r = getLocalBounds().removeFromTop( 26 );
    g.setColour( sel ? cream : dim );
    g.setFont( headFont( 15.f ) );
    g.drawText( juce::String( track + 1 ), r.removeFromLeft( 22 ).withTrimmedLeft( 4 ), juce::Justification::centredLeft );
    // what this track's playing clip is (instrument for MIDI)
    juce::String what;
    for( int s = 0; s < NumSlots; ++s )
    {
        const auto st = page.loops.clip( clipIndex( track, s ) );
        if( st.state != ClipState::Empty && st.instrument >= 0 && page.host.instrumentName )
        {
            what = page.host.instrumentName( st.instrument );
            if( st.state == ClipState::Playing ) break;
        }
    }
    g.setColour( dim );
    g.setFont( labelFont( 12.f ) );
    g.drawText( what, r.reduced( 2, 0 ), juce::Justification::centredRight, true );
    if( sel )
    {
        g.setColour( cream );
        g.fillRect( getLocalBounds().removeFromTop( 27 ).removeFromBottom( 2 ).reduced( 4, 0 ) );
    }
    // fader scale
    const auto fb = fader.getBounds();
    g.setColour( line );
    for( int i = 0; i <= 4; ++i )
    {
        const int y = fb.getY() + 10 + ( fb.getHeight() - 20 ) * i / 4;
        g.drawHorizontalLine( y, (float)fb.getX() - 6.f, (float)fb.getX() );
        g.drawHorizontalLine( y, (float)fb.getRight(), (float)fb.getRight() + 6.f );
    }
}

// ---- the page --------------------------------------------------------------------------------------

LoopPage::LoopPage( LoopEngine& e, Host h ) : loops( e ), host( std::move( h ) )
{
    for( int t = 0; t < NumTracks; ++t )
    {
        strips.add( new Strip( *this, t ) );
        addAndMakeVisible( strips.getLast() );
    }
    for( auto* b : { &playButton, &stopButton, &dubButton, &undoButton, &redoButton, &tapButton, &minusButton, &plusButton,
                     &clickButton, &countInButton, &hearButton, &clearButton } )
    {
        style( *b, cream );
        addAndMakeVisible( *b );
    }
    style( playButton, good );
    style( dubButton, red );
    style( clickButton, warn );
    style( countInButton, warn );
    style( hearButton, warn );
    playButton.setTooltip( "Start / pause every loop (KeyLab: Play)" );
    stopButton.setTooltip( "Stop every loop on the next bar; tap twice to stop at once (KeyLab: Stop)" );
    dubButton.setTooltip( "Layer onto the picked track's loop, or record its next empty clip (KeyLab: Rec)" );
    undoButton.setTooltip( "Take back the picked track's last pass (KeyLab: Undo)" );
    redoButton.setTooltip( "Put it back (KeyLab: Redo)" );
    tapButton.setTooltip( "Tap the tempo (KeyLab: Tap). The tempo is set while there are no loops." );
    clickButton.setTooltip( "Metronome click (KeyLab: Metronome)" );
    countInButton.setTooltip( "One bar of clicks before the first loop records" );
    hearButton.setTooltip( "Hear the audio input through OB Stage (use headphones, or it feeds back)" );
    clearButton.setTooltip( "Clear every loop (hold a clip to clear just that one)" );
    playButton.onClick = [this] { loops.togglePlay(); };
    stopButton.onClick = [this] { loops.stopAll(); };
    dubButton.onClick = [this] { loops.toggleOverdub(); };
    undoButton.onClick = [this] { loops.undo(); };
    redoButton.onClick = [this] { loops.redo(); };
    tapButton.onClick = [this] { loops.tapTempo(); };
    minusButton.onClick = [this] { loops.setTempo( std::round( loops.tempo() ) - 1.0 ); };
    plusButton.onClick = [this] { loops.setTempo( std::round( loops.tempo() ) + 1.0 ); };
    clickButton.onClick = [this] { loops.setClick( !loops.clickOn() ); refresh(); };
    countInButton.onClick = [this] { loops.setCountIn( !loops.countInOn() ); refresh(); };
    hearButton.onClick = [this] { loops.setMonitorInput( !loops.monitorOn() ); refresh(); };
    clearButton.onClick = [this] {
        juce::PopupMenu m;
        m.addItem( 1, "Clear every loop" );
        m.showMenuAsync( juce::PopupMenu::Options().withTargetComponent( clearButton ), [this]( int r ) { if( r == 1 ) loops.clearAll(); } );
    };

    const char* qNames[] = { "Bar", "Beat", "Free" };
    const char* qTips[] = { "Loops start and stop on the next bar", "Loops start and stop on the next beat (lengths in beats)",
                            "Loops start and stop right away" };
    for( int i = 0; i < 3; ++i )
    {
        auto* b = quantButtons.add( new IconButton( qNames[i], "" ) );
        style( *b, cream );
        b->setTooltip( qTips[i] );
        b->onClick = [this, i] { loops.setQuantize( (Quantize)i ); refresh(); };
        addAndMakeVisible( b );
    }
    const char* lNames[] = { "Open", "1", "2", "4", "8" };
    const int lBars[] = { 0, 1, 2, 4, 8 };
    for( int i = 0; i < 5; ++i )
    {
        auto* b = lengthButtons.add( new IconButton( lNames[i], "" ) );
        style( *b, cream );
        b->setTooltip( i == 0 ? "Recording goes on until you tap the clip again (it closes on the bar)"
                              : "Recording stops by itself after " + juce::String( lBars[i] ) + ( lBars[i] == 1 ? " bar" : " bars" ) );
        b->onClick = [this, bars = lBars[i]] { loops.setRecordBars( bars ); refresh(); };
        addAndMakeVisible( b );
    }

    masterFader.setSliderStyle( juce::Slider::LinearVertical );
    masterFader.setTextBoxStyle( juce::Slider::NoTextBox, true, 0, 0 );
    masterFader.setRange( 0.0, 1.0 );
    masterFader.setDoubleClickReturnValue( true, 0.8 );
    masterFader.setTooltip( "All loops (KeyLab: fader 9 in Loop mode)" );
    masterFader.onValueChange = [this] { loops.setMasterVolume( (float)masterFader.getValue() ); };
    addAndMakeVisible( masterFader );

    refresh();
    startTimerHz( 20 );
}

LoopPage::~LoopPage() { stopTimer(); }

void LoopPage::refresh()
{
    const bool running = loops.isRunning();
    playButton.setToggleState( running, juce::dontSendNotification );
    playButton.setButtonText( running ? "Pause" : "Play" );
    playButton.icon = running ? "pause" : "play";
    dubButton.setToggleState( loops.isRecordingAnything(), juce::dontSendNotification );
    clickButton.setToggleState( loops.clickOn(), juce::dontSendNotification );
    countInButton.setToggleState( loops.countInOn(), juce::dontSendNotification );
    hearButton.setToggleState( loops.monitorOn(), juce::dontSendNotification );
    hearButton.setVisible( host.hasInput && host.hasInput() );
    const bool locked = loops.hasAnyClips();
    for( auto* b : { &tapButton, &minusButton, &plusButton } ) b->setEnabled( !locked );
    for( int i = 0; i < quantButtons.size(); ++i ) quantButtons[i]->setToggleState( (int)loops.quantizeMode() == i, juce::dontSendNotification );
    const int lBars[] = { 0, 1, 2, 4, 8 };
    for( int i = 0; i < lengthButtons.size(); ++i ) lengthButtons[i]->setToggleState( loops.recordLength() == lBars[i], juce::dontSendNotification );
    if( !masterFader.isMouseButtonDown() ) masterFader.setValue( loops.masterVolume(), juce::dontSendNotification );
    for( auto* s : strips ) s->refresh();
    repaint( tempoBox.getUnion( positionBox ).getUnion( messageBox ) );
    repaint( masterBox );
    playButton.repaint();
}

void LoopPage::timerCallback()
{
    ++tick;
    const auto msg = loops.newMessage( seenMessage );
    if( msg.isNotEmpty() ) { message = msg; messageTime = juce::Time::getMillisecondCounter(); }
    const int c = loops.changed.load();
    if( c != seenChange ) { seenChange = c; refresh(); }
    // blinking (queued clips) and the progress bars
    for( auto* s : strips ) { s->a.repaint(); s->b.repaint(); }
    if( message.isNotEmpty() && juce::Time::getMillisecondCounter() - messageTime > 3000 ) { message = {}; repaint( messageBox ); }
}

void LoopPage::resized()
{
    auto r = getLocalBounds().reduced( 10, 8 );
    const bool wide = r.getWidth() >= 1180, compact = r.getWidth() < 1000;
    const int rowH = 40;
    auto row1 = r.removeFromTop( rowH );
    r.removeFromTop( 8 );
    auto place = [&]( juce::Rectangle<int>& row, juce::Component& c, int w, int gap = 6 ) { c.setBounds( row.removeFromLeft( w ) ); row.removeFromLeft( gap ); };
    // row 1: transport and tempo (and on a wide screen everything else too)
    dubButton.setButtonText( compact ? "Dub" : "Overdub" );
    countInButton.setButtonText( compact ? "Count" : "Count-in" );
    clearButton.setButtonText( compact ? "" : "Clear all" );
    hearButton.setButtonText( compact ? "Input" : "Hear input" );
    place( row1, playButton, compact ? 90 : 104 );
    place( row1, stopButton, compact ? 80 : 92 );
    place( row1, dubButton, compact ? 84 : 118 );
    place( row1, undoButton, 42 );
    place( row1, redoButton, 42, 12 );
    tempoBox = row1.removeFromLeft( compact ? 112 : 128 );
    row1.removeFromLeft( 4 );
    place( row1, minusButton, 38 );
    place( row1, plusButton, 38 );
    place( row1, tapButton, compact ? 66 : 76, 12 );

    juce::Rectangle<int> row2;
    if( wide ) row2 = row1;
    else
    {
        positionBox = row1;
        row2 = r.removeFromTop( rowH );
        r.removeFromTop( 8 );
    }
    place( row2, clickButton, compact ? 84 : 92 );
    place( row2, countInButton, compact ? 92 : 112, 14 );
    quantLabel = compact ? juce::Rectangle<int>() : row2.removeFromLeft( 64 );
    for( auto* b : quantButtons ) place( row2, *b, compact ? 50 : 56, 3 );
    row2.removeFromLeft( 12 );
    lengthLabel = compact ? juce::Rectangle<int>() : row2.removeFromLeft( 56 );
    for( auto* b : lengthButtons ) place( row2, *b, b->getButtonText() == "Open" ? ( compact ? 56 : 60 ) : ( compact ? 36 : 40 ), 3 );
    row2.removeFromLeft( 12 );
    clearButton.setBounds( row2.removeFromRight( compact ? 44 : 112 ) );
    row2.removeFromRight( 6 );
    if( hearButton.isVisible() ) { hearButton.setBounds( row2.removeFromRight( compact ? 88 : 128 ) ); row2.removeFromRight( 6 ); }
    if( wide ) positionBox = row2;

    messageBox = r.removeFromBottom( 22 );
    // tracks + the master fader
    masterBox = r.removeFromRight( compact ? 60 : 74 );
    r.removeFromRight( 8 );
    const int gap = compact ? 4 : 6, w = ( r.getWidth() - gap * ( NumTracks - 1 ) ) / NumTracks;
    for( auto* s : strips )
    {
        s->setBounds( r.removeFromLeft( w ) );
        r.removeFromLeft( gap );
    }
    auto mb = masterBox.withTrimmedTop( 28 + 34 );
    masterFader.setBounds( mb.withTrimmedBottom( 30 ).withSizeKeepingCentre( 44, mb.getHeight() - 30 ) );
}

void LoopPage::paint( juce::Graphics& g )
{
    g.fillAll( bg );

    // tempo
    {
        auto t = tempoBox.toFloat();
        g.setColour( panel );
        g.fillRoundedRectangle( t, 8.f );
        g.setColour( cream );
        g.setFont( obz::font( skin, obz::Face::Lcd, 24.f ) );
        g.drawText( juce::String( loops.tempo(), 1 ), t.withTrimmedRight( 40.f ).toNearestInt(), juce::Justification::centredRight );
        g.setColour( dim );
        g.setFont( labelFont( 11.f ) );
        g.drawText( "BPM", t.withTrimmedLeft( t.getWidth() - 40.f ).toNearestInt(), juce::Justification::centred );
    }
    // position: bar and beat dots
    {
        auto p = positionBox.reduced( 4, 0 );
        const int b = loops.bar(), bt = loops.beat();
        const bool counting = loops.isCountingIn();
        g.setFont( headFont( 14.f ) );
        g.setColour( counting ? warn : loops.isRunning() ? cream : dim );
        const auto txt = !loops.isRunning() ? juce::String( "Stopped" ) : counting ? juce::String( "Count-in" ) : "Bar " + juce::String( b );
        g.drawText( txt, p.removeFromLeft( 84 ), juce::Justification::centredLeft );
        for( int i = 1; i <= 4; ++i )
        {
            auto d = p.removeFromLeft( 22 ).toFloat().withSizeKeepingCentre( 12.f, 12.f );
            const bool on = loops.isRunning() && i == bt;
            g.setColour( on ? ( i == 1 ? warn : cream ) : line );
            g.fillEllipse( d );
        }
        p.removeFromLeft( 10 );
        const float mem = loops.memoryUsed();
        if( mem > 0.f )
        {
            g.setColour( mem > 0.85f ? red : dim );
            g.setFont( labelFont( 12.f ) );
            g.drawText( "memory " + juce::String( juce::roundToInt( mem * 100.f ) ) + "%", p, juce::Justification::centredLeft, true );
        }
    }
    g.setColour( dim );
    g.setFont( labelFont( 12.f ) );
    g.drawText( "Start on", quantLabel, juce::Justification::centredLeft );
    g.drawText( "Length", lengthLabel, juce::Justification::centredLeft );

    // master
    {
        auto m = masterBox;
        g.setColour( cream );
        g.setFont( headFont( 13.f ) );
        g.drawText( "LOOPS", m.removeFromTop( 26 ), juce::Justification::centred );
        g.setColour( dim );
        g.setFont( labelFont( 11.f ) );
        g.drawText( "all tracks", m.removeFromTop( 30 ), juce::Justification::centredTop );
        g.drawText( juce::String( juce::roundToInt( loops.masterVolume() * 100.f ) ) + "%", masterBox.removeFromBottom( 26 ), juce::Justification::centred );
    }

    // the last thing that happened, or how to drive it from the KeyLab
    g.setFont( labelFont( 13.f ) );
    if( message.isNotEmpty() )
    {
        g.setColour( cream );
        g.drawText( message, messageBox, juce::Justification::centredLeft, true );
    }
    else
    {
        g.setColour( dim );
        g.drawText( host.keyLabLinked && host.keyLabLinked()
                        ? "KeyLab: pads = clips  |  hold pad = clear  |  hold Stop + pad = mute  |  Save = length (hold: start on)  |  Metronome (hold: count-in)  |  knob 9 = tempo"
                        : "Tap a clip to record; tap again to loop it; tap to stop / play. Hold to clear. Loops start on the bar.",
                    messageBox, juce::Justification::centredLeft, true );
    }
}
