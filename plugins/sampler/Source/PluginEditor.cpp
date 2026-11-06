// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginEditor.h"
#include "MediaImport.h"
#include "Kits.h"

using namespace obzspl;

namespace
{
    const obz::Skin& skin() { return obz::concrete(); }
    constexpr int PeakFrames = 32;

    juce::String padLabel( int pad )
    {
        return juce::String::charToString( (juce::juce_wchar)( 'A' + pad / PadsPerBank ) ) + juce::String( pad % PadsPerBank + 1 ).paddedLeft( '0', 2 );
    }

    const char* iconFor( int p )
    {
        switch( p )
        {
            case Tune: return "tune";
            case Fine: return "fine";
            case Level: return "level";
            case Pan: return "spread";
            case Attack: return "env-a";
            case Decay: return "env-d";
            case Cutoff: return "cutoff";
            case Resonance: return "resonance";
            case VelSens: return "velocity";
            default: return "";
        }
    }

    int targetFor( int p )
    {
        switch( p )
        {
            case Tune: return SplProcessor::TTune;
            case Fine: return SplProcessor::TFine;
            case Level: return SplProcessor::TLevel;
            case Pan: return SplProcessor::TPan;
            case Attack: return SplProcessor::TAttack;
            case Decay: return SplProcessor::TDecay;
            case Cutoff: return SplProcessor::TCutoff;
            case Resonance: return SplProcessor::TReso;
            default: return -1;
        }
    }
}

// =================================================================================================
// Pads

juce::Rectangle<float> PadGrid::padBounds( int slot ) const
{
    const float gap = juce::jmax( 6.f, (float)getWidth() * 0.018f );
    const float w = ( (float)getWidth() - gap * 3.f ) / 4.f, h = ( (float)getHeight() - gap * 3.f ) / 4.f;
    const int col = slot % 4, row = 3 - slot / 4; // pad 1 bottom-left
    return { (float)col * ( w + gap ), (float)row * ( h + gap ), w, h };
}

int PadGrid::slotAt( juce::Point<int> p ) const
{
    for( int s = 0; s < PadsPerBank; ++s )
        if( padBounds( s ).contains( p.toFloat() ) ) return s;
    return -1;
}

void PadGrid::paint( juce::Graphics& g )
{
    const auto& s = skin();
    const int sel = proc.selectedPad.load();
    const auto sixteen = proc.engine.sixteenLevels();
    for( int slot = 0; slot < PadsPerBank; ++slot )
    {
        const int pad = proc.padForSlot( slot );
        auto r = padBounds( slot );
        const bool has = proc.engine.sampleOn( pad ) != nullptr || sixteen != SixteenLevels::Off;
        const float glow = proc.engine.padGlow( pad );

        g.setColour( juce::Colours::black.withAlpha( 0.35f ) );
        g.fillRoundedRectangle( r.translated( 0, 2.f ), 6.f );
        auto base = has ? s.extra[1] : s.extra[0];
        g.setColour( base.interpolatedWith( s.accent, glow * 0.75f ) );
        g.fillRoundedRectangle( r, 6.f );
        // soft top light, like a rubber pad
        g.setGradientFill( juce::ColourGradient::vertical( juce::Colours::white.withAlpha( 0.06f ), r.getY(), juce::Colours::transparentWhite, r.getCentreY() ) );
        g.fillRoundedRectangle( r, 6.f );
        if( pad == sel && sixteen == SixteenLevels::Off )
        {
            g.setColour( s.accent );
            g.drawRoundedRectangle( r.reduced( 1.f ), 6.f, 2.f );
        }

        auto inner = r.reduced( 9.f, 7.f );
        g.setColour( s.muted );
        g.setFont( obz::font( s, obz::Face::Heading, juce::jlimit( 10.f, 13.f, r.getHeight() * 0.12f ) ) );
        juce::String top = padLabel( pad );
        if( sixteen == SixteenLevels::Tune ) top = ( slot - 8 > 0 ? "+" : "" ) + juce::String( slot - 8 ) + " st";
        else if( sixteen == SixteenLevels::Velocity ) top = "vel " + juce::String( 8 * ( slot + 1 ) - 1 );
        g.drawText( top, inner.removeFromTop( 16.f ), juce::Justification::topLeft );
        const auto name = sixteen != SixteenLevels::Off ? proc.padName( proc.engine.sixteenLevelsSource() ) : proc.padName( pad );
        g.setColour( has ? s.ink : s.muted.withAlpha( 0.5f ) );
        g.setFont( obz::font( s, obz::Face::Label, juce::jlimit( 11.f, 15.f, r.getHeight() * 0.13f ) ) );
        g.drawFittedText( name.isEmpty() ? juce::String( "empty" ) : name, inner.toNearestInt(), juce::Justification::bottomLeft, 2, 0.8f );

        // where it's playing in its sample
        const float prog = proc.engine.padProgress( pad );
        if( prog >= 0.f )
        {
            g.setColour( s.accent.withAlpha( 0.9f ) );
            g.fillRect( r.getX() + 6.f, r.getBottom() - 4.f, ( r.getWidth() - 12.f ) * juce::jlimit( 0.f, 1.f, prog ), 2.f );
        }
    }
}

void PadGrid::mouseDown( const juce::MouseEvent& e )
{
    const int slot = slotAt( e.getPosition() );
    if( slot < 0 ) return;
    const int pad = proc.padForSlot( slot );
    if( onPick && onPick != nullptr )
    {
        auto* ed = findParentComponentOfClass<SplEditor>();
        if( ed != nullptr && ed->isPicking() ) { onPick( pad ); return; }
    }
    // higher on the pad = harder (like hitting it nearer its centre)
    const auto r = padBounds( slot );
    const float y = juce::jlimit( 0.f, 1.f, ( (float)e.y - r.getY() ) / r.getHeight() );
    const int vel = (int)juce::jmap( y, 0.f, 1.f, 127.f, 70.f );
    proc.engine.hit( pad, vel );
    if( proc.engine.sixteenLevels() == SixteenLevels::Off ) proc.selectPad( pad );
    fingers[e.source.getIndex()] = pad;
}

void PadGrid::mouseUp( const juce::MouseEvent& e )
{
    auto it = fingers.find( e.source.getIndex() );
    if( it == fingers.end() ) return;
    proc.engine.release( it->second );
    fingers.erase( it );
}

// =================================================================================================
// Waveform with start / end

void WaveView::buildPeaks( const Sample& s )
{
    peaksFor = &s;
    const int n = s.frames();
    peaks.assign( (size_t)( n / PeakFrames + 1 ), 0.f );
    for( int c = 0; c < s.audio.getNumChannels(); ++c )
    {
        const float* d = s.audio.getReadPointer( c );
        for( int i = 0; i < n; ++i ) peaks[(size_t)( i / PeakFrames )] = juce::jmax( peaks[(size_t)( i / PeakFrames )], std::abs( d[i] ) );
    }
}

void WaveView::paint( juce::Graphics& g )
{
    const auto& s = skin();
    auto r = getLocalBounds().toFloat();
    g.setColour( s.field );
    g.fillRoundedRectangle( r, 4.f );
    const int pad = proc.selectedPad.load();
    auto smp = proc.engine.sampleOn( pad );
    if( smp == nullptr )
    {
        g.setColour( s.muted );
        g.setFont( obz::font( s, obz::Face::Label, 15.f ) );
        g.drawFittedText( "Pad " + padLabel( pad ) + " is empty.\nImport a sound (or a video), record one, or resample your beat onto it.", getLocalBounds().reduced( 20 ),
                          juce::Justification::centred, 3 );
        return;
    }
    if( peaksFor != smp.get() ) buildPeaks( *smp );

    const float a = proc.engine.padParam( pad, Start ), b = proc.engine.padParam( pad, End );
    const float mid = r.getCentreY(), half = r.getHeight() * 0.45f;
    const int n = smp->frames();
    // outside the trim: dim
    for( int x = 0; x < getWidth(); ++x )
    {
        const float p0 = xToPos( (float)x ), p1 = xToPos( (float)x + 1.f );
        const int i0 = (int)( p0 * n / PeakFrames ), i1 = juce::jmax( i0 + 1, (int)( p1 * n / PeakFrames ) );
        float pk = 0;
        for( int i = i0; i < i1 && i < (int)peaks.size(); ++i ) pk = juce::jmax( pk, peaks[(size_t)i] );
        const bool in = p0 >= juce::jmin( a, b ) && p0 <= juce::jmax( a, b );
        g.setColour( in ? s.ink.withAlpha( 0.85f ) : s.muted.withAlpha( 0.35f ) );
        const float h = juce::jmax( 0.5f, pk * half );
        g.fillRect( (float)x, mid - h, 1.f, h * 2.f );
    }
    // handles
    for( int k = 0; k < 2; ++k )
    {
        const float x = posToX( k == 0 ? a : b );
        g.setColour( k == 0 ? s.extra[4] : s.extra[3] );
        g.fillRect( x - 1.f, r.getY(), 2.f, r.getHeight() );
        juce::Path flag;
        const float fy = r.getY() + 2.f;
        if( k == 0 ) flag.addTriangle( x, fy, x + 14.f, fy, x, fy + 14.f );
        else flag.addTriangle( x, fy, x - 14.f, fy, x, fy + 14.f );
        g.fillPath( flag );
    }
    // playhead
    const float prog = proc.engine.padProgress( pad );
    if( prog >= 0.f )
    {
        g.setColour( s.accent );
        g.fillRect( posToX( prog ) - 0.5f, r.getY(), 1.5f, r.getHeight() );
    }
    // info
    g.setColour( s.muted );
    g.setFont( obz::font( s, obz::Face::Lcd, 13.f ) );
    const double secs = std::abs( b - a ) * n / smp->rate;
    g.drawText( smp->name + "   " + juce::String( secs, 3 ) + " s of " + juce::String( n / smp->rate, 2 ) + " s", getLocalBounds().reduced( 8, 4 ),
                juce::Justification::bottomLeft );
}

float WaveView::snapToZero( float pos ) const
{
    auto smp = proc.engine.sampleOn( proc.selectedPad.load() );
    if( smp == nullptr ) return pos;
    const int n = smp->frames(), at = (int)( pos * ( n - 1 ) );
    const float* d = smp->audio.getReadPointer( 0 );
    const int reach = (int)( 0.004 * smp->rate );
    for( int k = 0; k < reach; ++k )
        for( int i : { at - k, at + k } )
            if( i > 0 && i < n && ( d[i - 1] <= 0.f ) != ( d[i] <= 0.f ) ) return (float)i / (float)( n - 1 );
    return pos;
}

void WaveView::mouseDown( const juce::MouseEvent& e )
{
    const int pad = proc.selectedPad.load();
    if( proc.engine.sampleOn( pad ) == nullptr ) return;
    const float xa = posToX( proc.engine.padParam( pad, Start ) ), xb = posToX( proc.engine.padParam( pad, End ) );
    const float x = (float)e.x;
    const float grab = 28.f;
    if( std::abs( x - xa ) < grab && std::abs( x - xa ) <= std::abs( x - xb ) ) dragging = 0;
    else if( std::abs( x - xb ) < grab ) dragging = 1;
    else
    {
        dragging = -1;
        proc.engine.audition( pad );
    }
}

void WaveView::mouseDrag( const juce::MouseEvent& e )
{
    if( dragging < 0 ) return;
    const int pad = proc.selectedPad.load();
    proc.engine.setPadParam( pad, dragging == 0 ? Start : End, xToPos( (float)e.x ) );
    if( onTrimMoved ) onTrimMoved();
    repaint();
}

void WaveView::mouseUp( const juce::MouseEvent& )
{
    if( dragging < 0 ) return;
    const int pad = proc.selectedPad.load();
    const int p = dragging == 0 ? Start : End;
    proc.engine.setPadParam( pad, p, snapToZero( proc.engine.padParam( pad, p ) ) );
    dragging = -1;
    proc.engine.audition( pad );
    if( onTrimMoved ) onTrimMoved();
    repaint();
}

void WaveView::zoomToTrim()
{
    const int pad = proc.selectedPad.load();
    float a = proc.engine.padParam( pad, Start ), b = proc.engine.padParam( pad, End );
    if( b < a ) std::swap( a, b );
    const float m = juce::jmax( 0.002f, ( b - a ) * 0.08f );
    v0 = juce::jmax( 0.f, a - m );
    v1 = juce::jmin( 1.f, b + m );
    if( v1 - v0 < 0.001f ) { v0 = 0; v1 = 1; }
    repaint();
}

void WaveView::zoom( float factor )
{
    const float c = ( v0 + v1 ) * 0.5f, w = juce::jlimit( 0.0005f, 1.f, ( v1 - v0 ) * factor );
    v0 = juce::jlimit( 0.f, 1.f - w, c - w * 0.5f );
    v1 = v0 + w;
    repaint();
}

// =================================================================================================
// Step grid

juce::Rectangle<int> StepGrid::gridArea() const { return getLocalBounds().withTrimmedLeft( juce::jmin( 150, getWidth() / 5 ) ); }

void StepGrid::refresh()
{
    if( proc.engine.getView( view ) ) repaint();
    page = juce::jlimit( 0, juce::jmax( 0, view.bars - 1 ), page );
}

void StepGrid::paint( juce::Graphics& g )
{
    const auto& s = skin();
    const auto grid = gridArea();
    const float rowH = (float)getHeight() / 16.f, colW = (float)grid.getWidth() / 16.f;
    const int step = TicksPerBar / 16, barStart = page * TicksPerBar;
    const int sel = proc.selectedPad.load();

    for( int row = 0; row < 16; ++row )
    {
        const int slot = 15 - row, pad = proc.padForSlot( slot ); // pad 16 on top, like the pads
        const float y = (float)row * rowH;
        g.setColour( pad == sel ? s.accent.withAlpha( 0.12f ) : ( row % 2 ? s.field : s.bg ) );
        g.fillRect( 0.f, y, (float)getWidth(), rowH );
        g.setColour( pad == sel ? s.ink : s.muted );
        g.setFont( obz::font( s, obz::Face::Label, juce::jlimit( 10.f, 14.f, rowH * 0.5f ) ) );
        const auto name = proc.padName( pad );
        g.drawFittedText( padLabel( pad ) + "  " + ( name.isEmpty() ? juce::String( "-" ) : name ), juce::Rectangle<int>( 6, (int)y, grid.getX() - 10, (int)rowH ),
                          juce::Justification::centredLeft, 1, 0.7f );
        for( int c = 0; c < 16; ++c )
        {
            auto cell = juce::Rectangle<float>( (float)grid.getX() + (float)c * colW, y, colW, rowH ).reduced( 1.5f );
            g.setColour( ( c / 4 ) % 2 ? s.line.withAlpha( 0.55f ) : s.line.withAlpha( 0.9f ) );
            g.fillRoundedRectangle( cell, 2.f );
        }
    }
    // hits
    for( const auto& e : view.events )
    {
        if( e.tick < barStart || e.tick >= barStart + TicksPerBar ) continue;
        const int slot = e.pad - proc.bank.load() * PadsPerBank;
        if( slot < 0 || slot >= 16 ) continue;
        const int row = 15 - slot;
        const float t = (float)( e.tick - barStart ) / (float)step;
        const int c = (int)t;
        const bool onGrid = e.tick % step == 0;
        auto cell = juce::Rectangle<float>( (float)grid.getX() + (float)c * colW, (float)row * rowH, colW, rowH ).reduced( 2.5f );
        const auto col = s.accent.withMultipliedBrightness( 0.55f + 0.45f * e.vel / 127.f );
        g.setColour( col );
        if( onGrid ) g.fillRoundedRectangle( cell, 2.f );
        else g.fillRect( (float)grid.getX() + t * colW - 1.f, cell.getY(), 3.f, cell.getHeight() ); // off the grid: a thin mark where it is
    }
    // playhead
    if( proc.engine.isRunning() )
    {
        const double pos = proc.engine.position();
        if( pos >= barStart && pos < barStart + TicksPerBar )
        {
            g.setColour( s.ink.withAlpha( 0.5f ) );
            g.fillRect( (float)grid.getX() + (float)( ( pos - barStart ) / step ) * colW, 0.f, 2.f, (float)getHeight() );
        }
    }
}

void StepGrid::mouseDown( const juce::MouseEvent& e )
{
    const auto grid = gridArea();
    const int row = juce::jlimit( 0, 15, (int)( e.y / ( getHeight() / 16.f ) ) );
    const int pad = proc.padForSlot( 15 - row );
    if( e.x < grid.getX() ) { proc.selectPad( pad ); proc.engine.audition( pad ); repaint(); return; }
    const int c = juce::jlimit( 0, 15, (int)( ( e.x - grid.getX() ) / ( grid.getWidth() / 16.f ) ) );
    proc.engine.toggleStep( pad, page * TicksPerBar + c * TicksPerBar / 16, 100 );
}

// =================================================================================================
// The editor

SplEditor::SplEditor( SplProcessor& p )
    : AudioProcessorEditor( p ), proc( p ), pads( p ), wave( p ), steps( p ), browser( p )
{
    setLookAndFeel( &look );
    const auto& s = skin();

    addAndMakeVisible( pads );
    pads.onPick = [this]( int pad ) {
        if( pickAction ) { auto a = pickAction; pickAction = nullptr; hint.setVisible( learning ); a( pad ); repaint(); }
    };
    addAndMakeVisible( wave );
    wave.onTrimMoved = [this] { pads.repaint(); };
    addChildComponent( steps );

    // pad knobs
    for( int prm : { (int)Tune, (int)Fine, (int)Level, (int)Pan, (int)Attack, (int)Decay, (int)Cutoff, (int)Resonance, (int)VelSens } )
    {
        auto k = std::make_unique<PadKnob>();
        k->param = prm;
        k->target = targetFor( prm );
        const auto& info = padParamInfo( prm );
        addAndMakeVisible( k->knob );
        k->knob.setSliderStyle( juce::Slider::RotaryVerticalDrag );
        k->knob.setTextBoxStyle( juce::Slider::TextBoxBelow, true, 70, 14 );
        k->knob.setRange( info.min, info.max, info.stepped ? 1.0 : 0.0 );
        k->knob.setDoubleClickReturnValue( true, info.def );
        k->knob.textFromValueFunction = [prm]( double v ) { return padValueText( prm, (float)v ); };
        k->knob.updateText();
        k->knob.onValueChange = [this, raw = k.get()] { proc.engine.setPadParam( proc.selectedPad.load(), raw->param, (float)raw->knob.getValue() ); };
        k->label.setText( info.label, juce::dontSendNotification );
        k->label.setJustificationType( juce::Justification::centred );
        k->label.setFont( juce::FontOptions( 12.f, juce::Font::bold ) );
        k->label.setInterceptsMouseClicks( false, false );
        addAndMakeVisible( k->label );
        k->icon.set( iconFor( prm ), s.ink.withAlpha( 0.85f ) );
        addAndMakeVisible( k->icon );
        knobs.push_back( std::move( k ) );
    }
    auto toggleParam = [this]( juce::TextButton& b, int prm ) {
        addAndMakeVisible( b );
        b.onClick = [this, prm] {
            const int pad = proc.selectedPad.load();
            const auto& info = padParamInfo( prm );
            const float v = proc.engine.padParam( pad, prm );
            proc.engine.setPadParam( pad, prm, v + 1 > info.max ? info.min : v + 1 );
            refreshPadControls();
        };
    };
    toggleParam( modeButton, Mode );
    toggleParam( loopButton, Loop );
    toggleParam( reverseButton, Reverse );
    toggleParam( voicingButton, Voicing );
    for( int c = 0; c < 5; ++c ) chokeBox.addItem( c == 0 ? juce::String( "Choke: none" ) : "Choke group " + juce::String( c ), c + 1 );
    chokeBox.onChange = [this] { proc.engine.setPadParam( proc.selectedPad.load(), Choke, (float)( chokeBox.getSelectedId() - 1 ) ); };
    addAndMakeVisible( chokeBox );

    // transport
    for( auto* b : { &playButton, &stopButton, &recButton, &tapButton, &clickButton, &countInButton, &seqDown, &seqUp, &doubleButton, &clearSeqButton, &undoButton,
                     &redoButton } )
        addAndMakeVisible( *b );
    playButton.setColour( juce::TextButton::buttonOnColourId, s.extra[4] );
    recButton.setColour( juce::TextButton::buttonOnColourId, s.extra[3] );
    playButton.onClick = [this] { proc.engine.togglePlay(); };
    stopButton.onClick = [this] { proc.engine.stop(); };
    recButton.onClick = [this] { proc.engine.toggleRecord(); };
    tapButton.onClick = [this] { proc.engine.tapTempo(); };
    clickButton.onClick = [this] { proc.engine.setClick( !proc.engine.clickOn() ); };
    countInButton.onClick = [this] { proc.engine.setCountIn( !proc.engine.countInOn() ); };
    auto seqStep = [this]( int d ) {
        const int cur = proc.engine.pendingSequence() >= 0 ? proc.engine.pendingSequence() : proc.engine.currentSequence();
        proc.engine.selectSequence( ( cur + d + NumSequences ) % NumSequences );
    };
    seqDown.onClick = [seqStep] { seqStep( -1 ); };
    seqUp.onClick = [seqStep] { seqStep( 1 ); };
    doubleButton.onClick = [this] { proc.engine.doubleSequence(); };
    clearSeqButton.onClick = [this] { proc.engine.clearSequence(); };
    undoButton.onClick = [this] { proc.engine.undo(); };
    redoButton.onClick = [this] { proc.engine.redo(); };

    for( int b : { 1, 2, 4, 8, 16 } ) barsBox.addItem( juce::String( b ) + ( b == 1 ? " bar" : " bars" ), b );
    barsBox.onChange = [this] { proc.engine.setBars( barsBox.getSelectedId() ); };
    addAndMakeVisible( barsBox );
    for( int i = 0; i < 6; ++i ) quantizeBox.addItem( juce::String( "Quantize " ) + gridName( i ), i + 1 );
    addAndMakeVisible( quantizeBox );
    quantizeAtt = std::make_unique<ComboAttachment>( proc.params, "quantize", quantizeBox );

    auto setupKnob = [this]( obz::Fader& k, juce::Label& l, const juce::String& text ) {
        addAndMakeVisible( k );
        k.setSliderStyle( juce::Slider::RotaryVerticalDrag );
        k.setTextBoxStyle( juce::Slider::TextBoxRight, true, 62, 16 );
        l.setText( text, juce::dontSendNotification );
        l.setFont( juce::FontOptions( 12.f, juce::Font::bold ) );
        l.setJustificationType( juce::Justification::centredRight );
        addAndMakeVisible( l );
    };
    setupKnob( swingKnob, swingLabel, "Swing" );
    setupKnob( tempoKnob, tempoLabel, "Tempo" );
    setupKnob( masterKnob, masterLabel, "Master" );
    swingAtt = std::make_unique<SliderAttachment>( proc.params, "swing", swingKnob );
    tempoAtt = std::make_unique<SliderAttachment>( proc.params, "tempo", tempoKnob );
    masterAtt = std::make_unique<SliderAttachment>( proc.params, "master", masterKnob );
    swingKnob.textFromValueFunction = []( double v ) { return juce::String( v, 1 ) + "%"; };
    tempoKnob.textFromValueFunction = []( double v ) { return juce::String( v, 1 ); };
    masterKnob.textFromValueFunction = []( double v ) { return juce::String( juce::roundToInt( v * 100 ) ) + "%"; };
    for( auto* k : { &swingKnob, &tempoKnob, &masterKnob } ) k->updateText();

    // pads
    for( int b = 0; b < NumBanks; ++b )
    {
        bankButtons[b].setButtonText( "Bank " + juce::String::charToString( (juce::juce_wchar)( 'A' + b ) ) );
        bankButtons[b].onClick = [this, b] { proc.setBank( b ); };
        addAndMakeVisible( bankButtons[b] );
    }
    for( auto* b : { &repeatButton, &fullButton, &sixteenButton, &eraseButton } ) addAndMakeVisible( *b );
    repeatButton.onClick = [this] { proc.engine.setNoteRepeat( !proc.engine.noteRepeatOn() ); };
    fullButton.onClick = [this] { proc.engine.setFullLevel( !proc.engine.fullLevelOn() ); };
    sixteenButton.onClick = [this] {
        proc.setSixteenLevels( proc.engine.sixteenLevels() == SixteenLevels::Off ? SixteenLevels::Tune
                               : proc.engine.sixteenLevels() == SixteenLevels::Tune ? SixteenLevels::Velocity : SixteenLevels::Off );
    };
    eraseButton.setColour( juce::TextButton::buttonOnColourId, s.extra[3] );
    eraseButton.onClick = [this] { proc.engine.setErase( !proc.engine.eraseOn() ); };

    // tabs
    for( auto* t : { &sampleTab, &browseTab, &stepsTab, &setupTab } )
    {
        t->getProperties().set( "obzTab", true );
        addAndMakeVisible( *t );
    }
    addChildComponent( browser );
    browser.pickFolder = [this] { proc.pickSamplesFolder( [this] { bringBack(); } ); };
    sampleTab.onClick = [this] { showTab( 0 ); };
    browseTab.onClick = [this] { showTab( 3 ); };
    stepsTab.onClick = [this] { showTab( 1 ); };
    setupTab.onClick = [this] { showTab( 2 ); };

    // sample tab
    for( auto* b : { &importButton, &photosButton, &folderButton, &recordButton, &resampleButton, &zoomInButton, &zoomOutButton, &zoomTrimButton, &cropButton, &chopButton,
                     &normButton, &clearPadButton, &kitButton } )
        addAndMakeVisible( *b );
    photosButton.setVisible( media::canPickFromPhotos() );
    importButton.onClick = [this] { importFile(); };
    photosButton.onClick = [this] { importPhotos(); };
    folderButton.setTooltip( "Pick your samples folder (e.g. iCloud Drive > Samples) to browse from the KeyLab" );
    folderButton.onClick = [this] { proc.pickSamplesFolder( [this] { bringBack(); } ); };
    recordButton.setColour( juce::TextButton::buttonOnColourId, s.extra[3] );
    recordButton.onClick = [this] {
        if( proc.engine.recState() != RecState::Idle && proc.engine.recSource() == RecSource::Input ) { proc.engine.stopRecording(); return; }
        if( proc.getTotalNumInputChannels() == 0 ) { proc.setStatus( "Recording needs the app (inside a host there's no input)." ); return; }
        proc.engine.recordInput( proc.selectedPad.load(), true );
        proc.setStatus( "Recording onto " + padLabel( proc.selectedPad.load() ) + ": starts when it hears sound. Tap Record again to stop." );
    };
    resampleButton.setColour( juce::TextButton::buttonOnColourId, s.extra[3] );
    resampleButton.onClick = [this] {
        if( proc.engine.recState() != RecState::Idle && proc.engine.recSource() == RecSource::Output ) { proc.engine.cancelRecording(); return; }
        pickPadThen( "Tap the pad to resample the beat onto", [this]( int pad ) {
            proc.engine.resample( pad );
            proc.setStatus( "Resampling sequence " + juce::String( proc.engine.currentSequence() + 1 ) + " onto " + padLabel( pad ) + " (from the top of the loop)..." );
        } );
    };
    zoomInButton.onClick = [this] { wave.zoom( 0.5f ); };
    zoomOutButton.onClick = [this] { wave.zoom( 2.f ); };
    zoomTrimButton.onClick = [this] { wave.zoomToTrim(); };
    cropButton.onClick = [this] { proc.cropToTrim( proc.selectedPad.load() ); wave.zoomAll(); };
    chopButton.onClick = [this] { chopMenu(); };
    normButton.onClick = [this] { proc.normalise( proc.selectedPad.load() ); };
    clearPadButton.onClick = [this] { proc.engine.clearSample( proc.selectedPad.load() ); proc.engine.resetPad( proc.selectedPad.load() ); };
    kitButton.setTooltip( "Built-in drum kits: put one on this bank (its beat comes along when the sequence is empty)" );
    kitButton.onClick = [this] { kitMenu(); };

    // steps tab
    for( int b = 0; b < MaxBars; ++b )
    {
        barButtons[b].setButtonText( juce::String( b + 1 ) );
        barButtons[b].onClick = [this, b] { steps.page = b; steps.repaint(); };
        addChildComponent( barButtons[b] );
    }
    addChildComponent( clearRowButton );
    clearRowButton.onClick = [this] { proc.engine.clearPadEvents( proc.selectedPad.load() ); };

    // setup tab
    for( int i = 0; i < 4; ++i ) characterBox.addItem( juce::String( "Character: " ) + characterName( i ), i + 1 );
    addChildComponent( characterBox );
    characterAtt = std::make_unique<ComboAttachment>( proc.params, "character", characterBox );
    keysBox.addItem( "Keys: pads on 36-51, others play the picked pad", 1 );
    keysBox.addItem( "Keys: every key plays the picked pad (C3 = as is)", 2 );
    keysBox.onChange = [this] { proc.keysMode = keysBox.getSelectedId() - 1; };
    addChildComponent( keysBox );
    for( int c = 0; c < SplProcessor::NumChoices; ++c ) controllerBox.addItem( juce::String( "Controller: " ) + SplProcessor::controllerChoiceName( c ), c + 1 );
    controllerBox.onChange = [this] { proc.setControllerChoice( controllerBox.getSelectedId() - 1 ); repaint(); };
    addChildComponent( controllerBox );
    addChildComponent( exportButton );
    exportButton.onClick = [this] { exportBeat(); };
    addAndMakeVisible( learnButton );
    learnButton.onClick = [this] { setLearnMode( !learning ); };
    addChildComponent( clearLearnButton );
    addChildComponent( resetLearnButton );
    clearLearnButton.onClick = [this] { if( proc.getLearnTarget() >= 0 ) { proc.clearCC( proc.getLearnTarget() ); proc.setLearnTarget( -1 ); } };
    resetLearnButton.onClick = [this] { proc.resetCCs(); };
    hint.setColour( juce::Label::textColourId, s.accent );
    hint.setFont( juce::FontOptions( 14.f ) );
    hint.setInterceptsMouseClicks( false, false );
    addChildComponent( hint );

    showTab( 0 );
    refreshPadControls();
    setResizable( true, true );
    setResizeLimits( 760, 560, 2000, 1400 );
    setSize( 1180, 800 );
    startTimerHz( 30 );
}

SplEditor::~SplEditor()
{
    proc.setLearnTarget( -1 );
    if( tab == 3 && proc.browsing() && !proc.keyLabConnected() ) proc.closeBrowser();
    setLookAndFeel( nullptr );
}

void SplEditor::pickPadThen( const juce::String& what, std::function<void( int )> then )
{
    pickAction = std::move( then );
    pickWhat = what;
    hint.setText( what + " (or tap here to cancel)", juce::dontSendNotification );
    hint.setVisible( true );
    repaint();
}

void SplEditor::showTab( int t )
{
    tab = t;
    sampleTab.setToggleState( t == 0, juce::dontSendNotification );
    stepsTab.setToggleState( t == 1, juce::dontSendNotification );
    setupTab.setToggleState( t == 2, juce::dontSendNotification );
    browseTab.setToggleState( t == 3, juce::dontSendNotification );
    const bool smp = t == 0, stp = t == 1, set = t == 2;
    if( t == 3 ) { proc.screenBrowseOpen(); browser.refresh(); }
    else if( proc.browsing() && !proc.keyLabConnected() ) proc.closeBrowser();
    browser.setVisible( t == 3 );
    wave.setVisible( smp );
    for( auto* b : { &importButton, &folderButton, &recordButton, &resampleButton, &zoomInButton, &zoomOutButton, &zoomTrimButton, &cropButton, &chopButton, &normButton,
                     &clearPadButton, &kitButton, &modeButton, &loopButton, &reverseButton, &voicingButton } )
        b->setVisible( smp );
    photosButton.setVisible( smp && media::canPickFromPhotos() );
    chokeBox.setVisible( smp );
    for( auto& k : knobs ) { k->knob.setVisible( smp ); k->label.setVisible( smp ); k->icon.setVisible( smp && juce::String( iconFor( k->param ) ).isNotEmpty() ); }
    steps.setVisible( stp );
    clearRowButton.setVisible( stp );
    for( int b = 0; b < MaxBars; ++b ) barButtons[b].setVisible( stp && b < proc.engine.barsOf( proc.engine.currentSequence() ) );
    characterBox.setVisible( set );
    keysBox.setVisible( set );
    controllerBox.setVisible( set );
    exportButton.setVisible( set );
    masterKnob.setVisible( set );
    masterLabel.setVisible( set );
    resized();
    repaint();
}

void SplEditor::refreshPadControls()
{
    const int pad = proc.selectedPad.load();
    for( auto& k : knobs )
        if( !k->knob.isMouseButtonDown() ) k->knob.setValue( proc.engine.padParam( pad, k->param ), juce::dontSendNotification );
    auto showChoice = [&]( juce::TextButton& b, int prm, const juce::String& prefix ) {
        const float v = proc.engine.padParam( pad, prm );
        b.setButtonText( prefix + padValueText( prm, v ) );
        b.setToggleState( v >= 0.5f, juce::dontSendNotification );
    };
    showChoice( modeButton, Mode, "" );
    showChoice( loopButton, Loop, "Loop " );
    showChoice( reverseButton, Reverse, "Reverse " );
    showChoice( voicingButton, Voicing, "" );
    chokeBox.setSelectedId( (int)proc.engine.padParam( pad, Choke ) + 1, juce::dontSendNotification );
    keysBox.setSelectedId( proc.keysMode.load() + 1, juce::dontSendNotification );
    controllerBox.setSelectedId( proc.controllerChoice.load() + 1, juce::dontSendNotification );
}

juce::String SplEditor::lcdLine() const
{
    auto& e = proc.engine;
    if( proc.keyLabMenuOpen() )
    {
        const auto [l1, l2] = proc.keyLabLines();
        return juce::String( proc.browsing() ? "BROWSE  " : "MENU  " ) + l1.toUpperCase() + "  " + l2;
    }
    if( proc.mpkShiftShown() ) return "SHIFT   pads 1-16: UNDO REDO ERASE CLICK / REPEAT CROP 16LVL COUNT / QUANT BARS X2 CLR / RESAMP REC BROWSE CHOP";
    juce::String seq = "SEQ " + juce::String( e.currentSequence() + 1 ).paddedLeft( '0', 2 );
    if( e.pendingSequence() >= 0 ) seq << ">" << juce::String( e.pendingSequence() + 1 ).paddedLeft( '0', 2 );
    juce::String pos = "--.-";
    if( e.isCountingIn() ) pos = "COUNT " + juce::String( e.beat() );
    else if( e.isRunning() ) pos = juce::String( e.bar() ).paddedLeft( '0', 2 ) + "." + juce::String( e.beat() );
    return seq + "  " + pos + "  " + juce::String( e.tempo(), 1 ) + " BPM  SW " + juce::String( (int)std::lround( e.swingPercent() ) ) + "%";
}

void SplEditor::timerCallback()
{
    auto& e = proc.engine;
    pads.repaint();
    if( wave.isVisible() && ( e.padProgress( proc.selectedPad.load() ) >= 0.f || proc.selectedPad.load() != seenSel ) ) wave.repaint();
    if( steps.isVisible() ) { steps.refresh(); if( e.isRunning() ) steps.repaint(); }

    const int ui = proc.uiChanged.load(), en = e.changed.load();
    if( ui != seenUi || en != seenEngine || proc.selectedPad.load() != seenSel )
    {
        const bool selChanged = proc.selectedPad.load() != seenSel;
        seenUi = ui; seenEngine = en; seenSel = proc.selectedPad.load();
        refreshPadControls();
        if( browser.isVisible() ) browser.refresh();
        if( selChanged ) wave.zoomAll();
        if( wave.isVisible() ) wave.repaint(); // a knob moved start / end: show it now
        playButton.setToggleState( e.isRunning(), juce::dontSendNotification );
        recButton.setToggleState( e.isRecording(), juce::dontSendNotification );
        clickButton.setToggleState( e.clickOn(), juce::dontSendNotification );
        countInButton.setToggleState( e.countInOn(), juce::dontSendNotification );
        repeatButton.setToggleState( e.noteRepeatOn(), juce::dontSendNotification );
        fullButton.setToggleState( e.fullLevelOn(), juce::dontSendNotification );
        eraseButton.setToggleState( e.eraseOn(), juce::dontSendNotification );
        sixteenButton.setToggleState( e.sixteenLevels() != SixteenLevels::Off, juce::dontSendNotification );
        sixteenButton.setButtonText( e.sixteenLevels() == SixteenLevels::Velocity ? "16 lv: velocity" : e.sixteenLevels() == SixteenLevels::Tune ? "16 lv: tune" : "16 levels" );
        undoButton.setEnabled( e.canUndo() );
        redoButton.setEnabled( e.canRedo() );
        for( int b = 0; b < NumBanks; ++b ) bankButtons[b].setToggleState( proc.bank.load() == b, juce::dontSendNotification );
        barsBox.setSelectedId( e.barsOf( e.currentSequence() ), juce::dontSendNotification );
        const bool recIn = e.recState() != RecState::Idle && e.recSource() == RecSource::Input;
        const bool recOut = e.recState() != RecState::Idle && e.recSource() == RecSource::Output;
        recordButton.setToggleState( recIn, juce::dontSendNotification );
        recordButton.setButtonText( recIn ? ( e.recState() == RecState::Armed ? "Waiting..." : "Stop" ) : "Record" );
        resampleButton.setToggleState( recOut, juce::dontSendNotification );
        resampleButton.setButtonText( recOut ? ( e.recState() == RecState::Armed ? "Waiting for top" : "Resampling" ) : "Resample" );
        if( tab == 1 )
            for( int b = 0; b < MaxBars; ++b ) barButtons[b].setVisible( b < e.barsOf( e.currentSequence() ) );
        for( int b = 0; b < MaxBars; ++b ) barButtons[b].setToggleState( steps.page == b, juce::dontSendNotification );
        if( tab == 1 ) resized();
        repaint( lcdArea );
        repaint( statusArea );
    }
    else if( e.isRunning() || e.recState() != RecState::Idle )
    {
        repaint( lcdArea );
        repaint( statusArea );
    }

    if( learning && ( proc.getLearnTarget() != shownTarget || proc.mapVersion.load() != shownMap ) )
    {
        shownTarget = proc.getLearnTarget();
        shownMap = proc.mapVersion.load();
        hint.setText( shownTarget < 0 ? "MIDI Learn: tap a knob or button, then move a control on your keyboard."
                                      : "Now move a knob, fader or button for " + juce::String( SplProcessor::targetName( shownTarget ) ) + ".",
                      juce::dontSendNotification );
        repaint();
    }
}

void SplEditor::paint( juce::Graphics& g )
{
    const auto& s = skin();
    obz::background( g, getLocalBounds(), s );
    auto top = getLocalBounds().withTrimmedTop( safeTop ).removeFromTop( 52 ).reduced( 14, 0 );
    const int x = obz::brand( g, top, s, "SPL3000", s.ink, 22.f );
    g.setColour( s.muted );
    g.setFont( obz::font( s, obz::Face::Label, 11.f ) );
    g.drawText( OBZ_VERSION, x - 4, top.getY(), 40, top.getHeight(), juce::Justification::centredLeft );

    // the LCD
    auto lcd = lcdArea.toFloat();
    g.setColour( s.extra[2] );
    g.fillRoundedRectangle( lcd, 3.f );
    g.setColour( juce::Colours::black.withAlpha( 0.25f ) );
    g.drawRoundedRectangle( lcd.reduced( 0.5f ), 3.f, 1.f );
    g.setColour( juce::Colour( 0xff1f2a1c ) );
    g.setFont( obz::font( s, obz::Face::Lcd, juce::jmin( 19.f, lcd.getHeight() * 0.62f ) ) );
    g.drawFittedText( lcdLine(), lcdArea.reduced( 10, 0 ), juce::Justification::centredLeft, 1, 0.6f );

    g.setColour( s.line );
    g.fillRect( 12, safeTop + 52, getWidth() - 24, 1 );
    g.fillRect( leftArea.getRight() + 9, leftArea.getY(), 1, leftArea.getHeight() );

    // status line
    auto& e = proc.engine;
    juce::String st = proc.status();
    if( e.recState() == RecState::Recording ) st = ( e.recSource() == RecSource::Output ? "Resampling " : "Recording " ) + juce::String( e.recordedSeconds(), 1 ) + " s";
    else if( e.recState() == RecState::Armed && e.recSource() == RecSource::Input )
        st = "Waiting for sound... input level " + juce::String( juce::roundToInt( juce::Decibels::gainToDecibels( e.inputLevel(), -60.f ) ) ) + " dB";
    if( pickAction ) st = pickWhat;
    g.setColour( s.muted );
    g.setFont( obz::font( s, obz::Face::Label, 13.f ) );
    g.drawFittedText( st, statusArea, juce::Justification::centredLeft, 1, 0.7f );
    g.setColour( proc.keyLabConnected() ? s.extra[4] : s.muted.withAlpha( 0.5f ) );
    g.drawText( ( proc.lastMidiText().isNotEmpty() ? proc.lastMidiText() + "   " : juce::String() ) + ( proc.keyLabConnected() ? "KeyLab linked" : "" ),
                statusArea, juce::Justification::centredRight );

    if( tab == 2 )
    {
        g.setColour( s.muted );
        g.setFont( obz::font( s, obz::Face::Label, 13.f ) );
        g.drawFittedText( proc.controllerMapText() + "  Everything can be re-learned with MIDI Learn.",
            setupInfoArea, juce::Justification::topLeft, 10, 0.9f );
    }
}

void SplEditor::paintOverChildren( juce::Graphics& g )
{
    const auto& s = skin();
    if( pickAction )
    {
        g.setColour( s.accent );
        g.drawRoundedRectangle( pads.getBounds().toFloat().expanded( 4.f ), 6.f, 2.f );
    }
    if( !learning ) return;
    const int target = proc.getLearnTarget();
    g.setFont( obz::font( s, obz::Face::Label, 11.f ) );
    for( auto& [t, comp] : learnables() )
    {
        if( !comp->isVisible() ) continue;
        auto r = comp->getBounds().toFloat().expanded( 2.f );
        const bool on = t == target;
        g.setColour( s.accent.withAlpha( on ? 0.95f : 0.3f ) );
        g.drawRoundedRectangle( r, 5.f, on ? 2.5f : 1.f );
        const int cc = proc.getCC( t );
        const juce::String txt = on ? "Move..." : ( cc >= 0 ? "CC " + juce::String( cc ) : juce::String() );
        if( txt.isEmpty() ) continue;
        auto tag = r.withHeight( 15.f ).withY( r.getY() - 1.f );
        g.setColour( s.bg.withAlpha( 0.85f ) );
        g.fillRoundedRectangle( tag.withSizeKeepingCentre( juce::jmin( r.getWidth(), 52.f ), 15.f ), 3.f );
        g.setColour( s.accent );
        g.drawText( txt, tag, juce::Justification::centred );
    }
}

std::vector<std::pair<int, juce::Component*>> SplEditor::learnables()
{
    std::vector<std::pair<int, juce::Component*>> l;
    for( auto& k : knobs ) if( k->target >= 0 ) l.emplace_back( k->target, &k->knob );
    l.emplace_back( SplProcessor::TSwing, &swingKnob );
    l.emplace_back( SplProcessor::TTempo, &tempoKnob );
    l.emplace_back( SplProcessor::TMaster, &masterKnob );
    l.emplace_back( SplProcessor::TPlay, &playButton );
    l.emplace_back( SplProcessor::TStop, &stopButton );
    l.emplace_back( SplProcessor::TRecord, &recButton );
    l.emplace_back( SplProcessor::TTap, &tapButton );
    l.emplace_back( SplProcessor::TClick, &clickButton );
    l.emplace_back( SplProcessor::TPrevSeq, &seqDown );
    l.emplace_back( SplProcessor::TNextSeq, &seqUp );
    l.emplace_back( SplProcessor::TUndo, &undoButton );
    l.emplace_back( SplProcessor::TRedo, &redoButton );
    l.emplace_back( SplProcessor::TRepeat, &repeatButton );
    l.emplace_back( SplProcessor::TFullLevel, &fullButton );
    l.emplace_back( SplProcessor::TSixteen, &sixteenButton );
    l.emplace_back( SplProcessor::TErase, &eraseButton );
    l.emplace_back( SplProcessor::TBankDown, &bankButtons[0] );
    l.emplace_back( SplProcessor::TBankUp, &bankButtons[NumBanks - 1] );
    return l;
}

void SplEditor::setLearnMode( bool on )
{
    learning = on;
    learnButton.setToggleState( on, juce::dontSendNotification );
    proc.setLearnTarget( -1 );
    for( auto& [t, comp] : learnables() ) comp->setInterceptsMouseClicks( !on, !on );
    clearLearnButton.setVisible( on );
    resetLearnButton.setVisible( on );
    hint.setVisible( on || pickAction != nullptr );
    shownTarget = -2;
    resized();
    repaint();
}

void SplEditor::mouseDown( const juce::MouseEvent& e )
{
    const auto pos = e.getEventRelativeTo( this ).getPosition();
    if( pickAction && hint.getBounds().contains( pos ) ) { pickAction = nullptr; hint.setVisible( learning ); repaint(); return; }
    if( !learning ) return;
    for( auto& [t, comp] : learnables() )
        if( comp->isVisible() && comp->getBounds().expanded( 3 ).contains( pos ) )
        {
            proc.setLearnTarget( proc.getLearnTarget() == t ? -1 : t );
            shownTarget = -2;
            repaint();
            return;
        }
}

void SplEditor::importFile()
{
    chooser = std::make_unique<juce::FileChooser>( "Pick a sound or a video", juce::File(), media::filePatterns() );
    chooser->launchAsync( juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this]( const juce::FileChooser& fc ) {
        bringBack();
        const auto url = fc.getURLResult();
        if( url.isEmpty() ) return;
        juce::File f = url.isLocalFile() ? url.getLocalFile() : juce::File();
        if( f == juce::File() ) { proc.setStatus( "Can't open that one (only files on this device)" ); return; }
        proc.importFile( f, proc.selectedPad.load() );
    } );
}

void SplEditor::importPhotos()
{
    const int pad = proc.selectedPad.load();
    media::pickFromPhotos( *this, [this, pad]( juce::File f ) {
        if( f.existsAsFile() ) proc.importFile( f, pad );
    } );
}

void SplEditor::exportBeat()
{
    const auto tmp = juce::File::getSpecialLocation( juce::File::tempDirectory ).getChildFile( "OB SPL3000 beat.wav" );
    proc.setStatus( "Rendering the beat..." );
    if( !proc.exportBeat( tmp, 4 ) ) { proc.setStatus( "Couldn't render the beat" ); return; }
    chooser = std::make_unique<juce::FileChooser>( "Save the beat", tmp, "*.wav" );
    chooser->launchAsync( juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [this, tmp]( const juce::FileChooser& fc ) {
        const auto url = fc.getURLResult();
        if( url.isEmpty() ) { proc.setStatus( "Not saved" ); return; }
        if( url.isLocalFile() && url.getLocalFile() != tmp )
        {
            if( !tmp.copyFileTo( url.getLocalFile() ) ) { proc.setStatus( "Couldn't save there" ); return; }
        }
        proc.setStatus( "Saved the beat (4 loops, ready to loop)" );
    } );
}

void SplEditor::kitMenu()
{
    const int b = proc.bank.load();
    const auto bankName = juce::String::charToString( (juce::juce_wchar)( 'A' + b ) );
    juce::PopupMenu m;
    m.addSectionHeader( "Put a kit on bank " + bankName + " (replaces its 16 pads)" );
    for( int k = 0; k < kits::count(); ++k ) m.addItem( k + 1, kits::name( k ), true, k == proc.lastKit.load() );
    m.showMenuAsync( juce::PopupMenu::Options().withTargetComponent( &kitButton ), [this, b, bankName]( int r ) {
        if( r <= 0 ) return;
        const bool beat = proc.loadKit( r - 1, b );
        proc.setStatus( juce::String( kits::name( r - 1 ) ) + " kit on bank " + bankName
                        + ( beat ? " with its beat in sequence " + juce::String( proc.engine.currentSequence() + 1 ) : juce::String() ) );
    } );
}

void SplEditor::chopMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader( "Cut the trimmed part into equal slices on the next pads" );
    for( int n : { 2, 4, 8, 16 } ) m.addItem( n, juce::String( n ) + " slices" );
    m.showMenuAsync( juce::PopupMenu::Options().withTargetComponent( &chopButton ), [this]( int n ) {
        if( n <= 0 ) return;
        const int pad = proc.selectedPad.load();
        proc.engine.chop( pad, n );
        proc.setStatus( "Chopped into " + juce::String( n ) + " slices: " + padLabel( pad ) + " to " + padLabel( ( pad + n - 1 ) % NumPads ) );
    } );
}

void SplEditor::resized()
{
    // the iPad app: below the status bar (time, battery, Wi-Fi); nothing inside a host
    safeTop = obz::topSafeInset( *this, proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone );
    auto r = getLocalBounds().withTrimmedTop( safeTop );
    auto top = r.removeFromTop( 52 ).reduced( 14, 8 );
    // transport on the right of the top bar
    const int bw = juce::jlimit( 52, 74, getWidth() / 18 );
    for( auto* b : { &countInButton, &clickButton, &recButton, &stopButton, &playButton } ) { b->setBounds( top.removeFromRight( bw ) ); top.removeFromRight( 6 ); }
    top.removeFromLeft( juce::jmax( 230, obz::brandWidth( skin(), "SPL3000", 22.f, 52 ) + 46 ) ); // logo, name, version
    lcdArea = top.reduced( 10, 0 );

    statusArea = r.removeFromBottom( 26 ).reduced( 16, 2 );
    auto bar = r.removeFromTop( 50 ).reduced( 14, 7 );
    auto place = [&]( juce::Component& c, int w ) { c.setBounds( bar.removeFromLeft( w ) ); bar.removeFromLeft( 6 ); };
    place( seqDown, 36 );
    place( seqUp, 36 );
    place( barsBox, 90 );
    place( doubleButton, 44 );
    place( clearSeqButton, 58 );
    place( undoButton, 56 );
    place( redoButton, 56 );
    place( quantizeBox, 136 );
    bar.removeFromLeft( 4 );
    auto knobAt = [&]( obz::Fader& k, juce::Label& l, int w ) {
        l.setBounds( bar.removeFromLeft( 46 ) );
        k.setBounds( bar.removeFromLeft( w ) );
        bar.removeFromLeft( 6 );
    };
    knobAt( swingKnob, swingLabel, 100 );
    knobAt( tempoKnob, tempoLabel, 100 );
    place( tapButton, 50 );
    learnButton.setBounds( bar.removeFromRight( 100 ) );

    r.reduce( 14, 6 );
    leftArea = r.removeFromLeft( juce::jmin( (int)( r.getWidth() * 0.44f ), r.getHeight() - 70 ) );
    r.removeFromLeft( 20 );
    rightArea = r;

    auto left = leftArea;
    auto banks = left.removeFromTop( 34 );
    const int bankW = ( banks.getWidth() - 6 * ( NumBanks - 1 ) ) / NumBanks;
    for( int b = 0; b < NumBanks; ++b ) { bankButtons[b].setBounds( banks.removeFromLeft( bankW ) ); banks.removeFromLeft( 6 ); }
    left.removeFromTop( 10 );
    auto perf = left.removeFromBottom( 40 );
    left.removeFromBottom( 10 );
    pads.setBounds( left );
    const int pw = ( perf.getWidth() - 18 ) / 4;
    for( auto* b : { &repeatButton, &fullButton, &sixteenButton, &eraseButton } ) { b->setBounds( perf.removeFromLeft( pw ) ); perf.removeFromLeft( 6 ); }

    auto right = rightArea;
    auto tabs = right.removeFromTop( 36 );
    for( auto* t : { &sampleTab, &browseTab, &stepsTab, &setupTab } ) t->setBounds( tabs.removeFromLeft( juce::jmin( 120, tabs.getWidth() / 4 ) ) );
    if( learning ) { resetLearnButton.setBounds( tabs.removeFromRight( 84 ) ); tabs.removeFromRight( 6 ); clearLearnButton.setBounds( tabs.removeFromRight( 64 ) ); }
    right.removeFromTop( 8 );
    hint.setBounds( right.removeFromBottom( hint.isVisible() ? 24 : 0 ) );

    if( tab == 0 )
    {
        auto row1 = right.removeFromTop( 36 );
        const int n1 = media::canPickFromPhotos() ? 6 : 5;
        const int w1 = ( row1.getWidth() - 6 * ( n1 - 1 ) ) / n1;
        for( auto* b : { &importButton, &photosButton, &folderButton, &recordButton, &resampleButton, &kitButton } )
        {
            if( b == &photosButton && !media::canPickFromPhotos() ) continue;
            b->setBounds( row1.removeFromLeft( w1 ) );
            row1.removeFromLeft( 6 );
        }
        right.removeFromTop( 8 );
        auto knobsArea = right.removeFromBottom( juce::jmin( 250, right.getHeight() / 2 ) );
        auto row2 = right.removeFromBottom( 34 );
        right.removeFromBottom( 8 );
        wave.setBounds( right );
        const int w2 = ( row2.getWidth() - 6 * 6 ) / 7;
        for( auto* b : { &zoomInButton, &zoomOutButton, &zoomTrimButton, &cropButton, &chopButton, &normButton, &clearPadButton } )
        {
            b->setBounds( row2.removeFromLeft( w2 ) );
            row2.removeFromLeft( 6 );
        }
        knobsArea.removeFromTop( 10 );
        auto switches = knobsArea.removeFromBottom( 34 );
        const int w3 = ( switches.getWidth() - 6 * 4 ) / 5;
        for( juce::Component* c : { (juce::Component*)&modeButton, (juce::Component*)&voicingButton, (juce::Component*)&loopButton, (juce::Component*)&reverseButton,
                                    (juce::Component*)&chokeBox } )
        {
            c->setBounds( switches.removeFromLeft( w3 ) );
            switches.removeFromLeft( 6 );
        }
        knobsArea.removeFromBottom( 6 );
        const int cellW = knobsArea.getWidth() / (int)knobs.size();
        for( size_t i = 0; i < knobs.size(); ++i )
        {
            auto cell = juce::Rectangle<int>( knobsArea.getX() + (int)i * cellW, knobsArea.getY(), cellW, knobsArea.getHeight() );
            const int ih = juce::jlimit( 0, 20, cell.getHeight() / 7 );
            knobs[i]->icon.setBounds( cell.removeFromTop( ih ).withSizeKeepingCentre( ih, ih ) );
            knobs[i]->label.setBounds( cell.removeFromTop( 16 ) );
            knobs[i]->knob.setBounds( cell.withSizeKeepingCentre( juce::jmin( cell.getWidth() - 2, 90 ), cell.getHeight() ) );
        }
    }
    else if( tab == 3 )
        browser.setBounds( right );
    else if( tab == 1 )
    {
        auto row = right.removeFromTop( 32 );
        clearRowButton.setBounds( row.removeFromRight( 150 ) );
        for( int b = 0; b < MaxBars; ++b )
            if( barButtons[b].isVisible() ) { barButtons[b].setBounds( row.removeFromLeft( 38 ) ); row.removeFromLeft( 4 ); }
        right.removeFromTop( 8 );
        steps.setBounds( right );
    }
    else
    {
        auto row = right.removeFromTop( 36 );
        characterBox.setBounds( row.removeFromLeft( 220 ) );
        row.removeFromLeft( 10 );
        masterLabel.setBounds( row.removeFromLeft( 52 ) );
        masterKnob.setBounds( row.removeFromLeft( 110 ) );
        right.removeFromTop( 10 );
        keysBox.setBounds( right.removeFromTop( 36 ).withWidth( juce::jmin( 420, right.getWidth() ) ) );
        right.removeFromTop( 8 );
        controllerBox.setBounds( right.removeFromTop( 36 ).withWidth( juce::jmin( 420, right.getWidth() ) ) );
        right.removeFromTop( 10 );
        exportButton.setBounds( right.removeFromTop( 40 ).withWidth( 220 ) );
        right.removeFromTop( 16 );
        setupInfoArea = right.removeFromTop( 200 );
    }
}

void SplEditor::bringBack()
{
    // macOS gives the focus back to the host's main window when a file picker closes (OB Studio):
    // put this window in front again
    juce::Component::SafePointer<SplEditor> me( this );
    juce::MessageManager::callAsync( [me] {
        if( me != nullptr )
            if( auto* w = me->getTopLevelComponent() ) w->toFront( true );
    } );
}

// ---- Browse tab -----------------------------------------------------------------------------------

BrowsePanel::BrowsePanel( SplProcessor& p ) : proc( p )
{
    for( auto* b : { &upButton, &folderButton, &hearButton, &loadButton, &emptyButton } ) addAndMakeVisible( *b );
    addAndMakeVisible( list );
    list.setRowHeight( 30 );
    list.setColour( juce::ListBox::backgroundColourId, obz::concrete().field );
    list.setColour( juce::ListBox::outlineColourId, obz::concrete().line );
    list.setOutlineThickness( 1 );
    upButton.onClick = [this] { proc.browseUp(); };
    folderButton.setTooltip( "Pick your samples folder (e.g. iCloud Drive > Samples)" );
    folderButton.onClick = [this] { if( pickFolder ) pickFolder(); };
    hearButton.onClick = [this] { proc.browseSelect( proc.browseSelected() ); };
    loadButton.setTooltip( "Put this sound on the picked pad (or double-tap it)" );
    loadButton.onClick = [this] {
        const int i = proc.browseSelected();
        if( juce::isPositiveAndBelow( i, (int)proc.browseList().size() ) && !proc.browseList()[(size_t)i].isDir ) proc.browseOpenEntry( i );
    };
    emptyButton.setTooltip( "Put this sound on the next empty pad of this bank, then pick the next sound" );
    emptyButton.onClick = [this] { proc.browseLoadToEmpty(); };
}

void BrowsePanel::refresh()
{
    const auto folder = proc.browseFolder().getFullPathName() + "|" + juce::String( (int)proc.browseList().size() );
    if( folder != shownFolder ) { shownFolder = folder; list.updateContent(); }
    const juce::ScopedValueSetter<bool> svs( syncing, true );
    const int i = proc.browseSelected();
    if( juce::isPositiveAndBelow( i, getNumRows() ) && list.getSelectedRow() != i )
    {
        list.selectRow( i, false, true );
    }
    upButton.setEnabled( proc.browseFolder() != proc.browseRoot() );
    loadButton.setButtonText( "Load to " + padLabel( proc.selectedPad.load() ) );
    list.repaint();
    repaint();
}

void BrowsePanel::paintListBoxItem( int row, juce::Graphics& g, int w, int h, bool selected )
{
    const auto& s = obz::concrete();
    if( !juce::isPositiveAndBelow( row, getNumRows() ) ) return;
    const auto& e = proc.browseList()[(size_t)row];
    if( selected ) { g.setColour( s.accent.withAlpha( 0.25f ) ); g.fillRect( 0, 0, w, h ); }
    g.setColour( e.isDir ? s.accent : s.ink );
    g.setFont( obz::font( s, obz::Face::Label, 15.f ) );
    g.drawText( e.label, 12, 0, w - 24, h, juce::Justification::centredLeft, true );
}

void BrowsePanel::paint( juce::Graphics& g )
{
    const auto& s = obz::concrete();
    g.setColour( s.muted );
    g.setFont( obz::font( s, obz::Face::Label, 13.f ) );
    auto r = getLocalBounds().removeFromTop( 36 ).withTrimmedLeft( 76 ).withTrimmedRight( 150 );
    g.drawText( proc.browseFolder().getFileName(), r, juce::Justification::centredLeft, true );
    g.drawText( "Tap a sound to hear it, double-tap to load it onto the picked pad",
                getLocalBounds().removeFromBottom( 22 ), juce::Justification::centredLeft, true );
}

void BrowsePanel::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop( 36 );
    upButton.setBounds( top.removeFromLeft( 70 ) );
    folderButton.setBounds( top.removeFromRight( 140 ) );
    r.removeFromTop( 8 );
    r.removeFromBottom( 24 );
    auto bottom = r.removeFromBottom( 40 );
    r.removeFromBottom( 8 );
    list.setBounds( r );
    const int w = ( bottom.getWidth() - 12 ) / 3;
    hearButton.setBounds( bottom.removeFromLeft( w ) );
    bottom.removeFromLeft( 6 );
    loadButton.setBounds( bottom.removeFromLeft( w ) );
    bottom.removeFromLeft( 6 );
    emptyButton.setBounds( bottom );
}
