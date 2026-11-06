// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginEditor.h"

namespace pn = obz::piano;

namespace
{
    const obz::Skin& skin() { return obz::grand(); }

    juce::String iconFor( int p )
    {
        switch( p )
        {
            case pn::Tone: return "tone";
            case pn::Felt: return "damper";
            case pn::Touch: return "velocity";
            case pn::Room: return "room";
            case pn::Lofi: return "tape";
            case pn::Volume: return "level";
            default: return {};
        }
    }

    // What each knob does, in a few words, under its name.
    juce::String hintFor( int p )
    {
        switch( p )
        {
            case pn::Tone: return "dark - bright";
            case pn::Felt: return "soft felt piano";
            case pn::Touch: return "light - heavy";
            case pn::Room: return "dry - hall";
            case pn::Lofi: return "tape & dust";
            case pn::Volume: return "";
            default: return {};
        }
    }
}

PianoEditor::PianoEditor( PianoProcessor& p )
    : AudioProcessorEditor( &p ), proc( p ), keyboard( p.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard )
{
    setLookAndFeel( &look );
    const auto& s = skin();

    // the sounds, one tap each
    const auto& list = pn::presets();
    for( size_t i = 0; i < list.size(); ++i )
    {
        auto b = std::make_unique<juce::TextButton>( list[i].name );
        b->getProperties().set( "obzTab", true );
        b->onClick = [this, i] { proc.setCurrentProgram( (int)i ); };
        addAndMakeVisible( *b );
        sounds.push_back( std::move( b ) );
    }

    for( int i = 0; i < pn::NumParams; ++i )
    {
        auto k   = std::make_unique<Knob>();
        k->param = i;
        addAndMakeVisible( k->knob ); // first, so the value box picks up this look
        k->knob.setSliderStyle( juce::Slider::RotaryVerticalDrag );
        k->knob.setTextBoxStyle( juce::Slider::TextBoxBelow, true, 72, 16 );
        k->knob.setDoubleClickReturnValue( true, pn::presets()[0].v[(size_t)i] );
        k->attachment = std::make_unique<SliderAttachment>( proc.params, PianoProcessor::paramId( i ), k->knob );
        k->label.setText( pn::paramName( i ), juce::dontSendNotification );
        k->label.setJustificationType( juce::Justification::centred );
        k->label.setFont( obz::font( s, obz::Face::Label, 14.f ) );
        k->label.setInterceptsMouseClicks( false, false );
        addAndMakeVisible( k->label );
        k->icon.set( iconFor( i ), s.ink.withAlpha( 0.85f ) );
        addAndMakeVisible( k->icon );
        knobs.push_back( std::move( k ) );
    }

    // ---- wheels and keys
    for( auto* w : { &bendWheel, &modWheel } )
    {
        w->setSliderStyle( juce::Slider::LinearVertical );
        w->setTextBoxStyle( juce::Slider::NoTextBox, true, 0, 0 );
        w->setRange( 0.0, 1.0 );
        w->getProperties().set( "obzWheel", true );
        addAndMakeVisible( *w );
    }
    bendWheel.setValue( 0.5, juce::dontSendNotification );
    bendWheel.onValueChange = [this] { proc.setScreenBend( juce::jlimit( 0, 16383, juce::roundToInt( bendWheel.getValue() * 16383.0 ) ) ); };
    bendWheel.onDragEnd     = [this] { bendWheel.setValue( 0.5, juce::sendNotificationSync ); }; // springs back
    modWheel.onValueChange  = [this] { proc.setScreenWheel( juce::roundToInt( modWheel.getValue() * 127.0 ) ); };
    for( auto* l : { &bendLabel, &modLabel } )
    {
        l->setFont( juce::FontOptions( 11.f, juce::Font::bold ) );
        l->setJustificationType( juce::Justification::centred );
        l->setColour( juce::Label::textColourId, s.muted );
        addAndMakeVisible( *l );
    }
    bendLabel.setText( "PITCH", juce::dontSendNotification );
    modLabel.setText( "WOBBLE", juce::dontSendNotification );

    octDown.onClick = [this] { lowestKey = juce::jmax( 21, lowestKey - 12 ); keyboard.setLowestVisibleKey( lowestKey ); };
    octUp.onClick   = [this] { lowestKey = juce::jmin( 72, lowestKey + 12 ); keyboard.setLowestVisibleKey( lowestKey ); };
    addAndMakeVisible( octDown );
    addAndMakeVisible( octUp );

    learnButton.setClickingTogglesState( true );
    learnButton.onClick = [this] { setLearnMode( learnButton.getToggleState() ); };
    clearButton.onClick = [this] {
        proc.clearCC( proc.getLearnTarget() );
        proc.setLearnTarget( -1 );
    };
    resetButton.onClick = [this] {
        proc.setLearnTarget( -1 );
        proc.resetCCs();
    };
    learnHint.setFont( juce::FontOptions( 13.f ) );
    learnHint.setColour( juce::Label::textColourId, s.accent );
    learnHint.setInterceptsMouseClicks( false, false );
    addAndMakeVisible( learnButton );
    addChildComponent( clearButton );
    addChildComponent( resetButton );
    addChildComponent( learnHint );

    keyboard.setAvailableRange( 21, 108 );
    keyboard.setLowestVisibleKey( lowestKey );
    addAndMakeVisible( keyboard );

    syncSoundButtons();
    setResizable( true, true );
    setResizeLimits( 640, 420, 1800, 1200 );
    setSize( 1024, 640 );
    startTimerHz( 30 );
}

PianoEditor::~PianoEditor()
{
    proc.setLearnTarget( -1 ); // closing the screen mid-learn must not grab the next control moved
    setLookAndFeel( nullptr );
}

void PianoEditor::syncSoundButtons()
{
    const int cur = proc.getCurrentProgram();
    for( size_t i = 0; i < sounds.size(); ++i ) sounds[i]->setToggleState( (int)i == cur, juce::dontSendNotification );
}

void PianoEditor::setLearnMode( bool on )
{
    learning = on;
    learnButton.setToggleState( on, juce::dontSendNotification );
    proc.setLearnTarget( -1 );
    for( auto& k : knobs ) k->knob.setInterceptsMouseClicks( !on, !on ); // a tap picks a knob instead of moving it
    clearButton.setVisible( on );
    resetButton.setVisible( on );
    learnHint.setVisible( on );
    shownTarget = -2;
    resized();
    repaint();
}

void PianoEditor::mouseDown( const juce::MouseEvent& e )
{
    if( !learning ) return;
    const auto pos = e.getEventRelativeTo( this ).getPosition();
    for( auto& k : knobs )
        if( k->knob.getBounds().expanded( 3 ).contains( pos ) )
        {
            proc.setLearnTarget( proc.getLearnTarget() == k->param ? -1 : k->param ); // tap again to cancel
            shownTarget = -2;
            repaint();
            return;
        }
}

void PianoEditor::timerCallback()
{
    const int pc = proc.programChanged.load();
    if( pc != seenProgramChange )
    {
        seenProgramChange = pc;
        syncSoundButtons();
    }
    if( !bendWheel.isMouseButtonDown() ) bendWheel.setValue( proc.shownBend.load() / 16383.0, juce::dontSendNotification );
    if( !modWheel.isMouseButtonDown() ) modWheel.setValue( proc.shownWheel.load() / 127.0, juce::dontSendNotification );
    if( proc.sustainDown.load() != shownSustain )
    {
        shownSustain = proc.sustainDown.load();
        repaint( infoArea );
    }

    if( learning && ( proc.getLearnTarget() != shownTarget || proc.mapVersion.load() != shownVersion ) )
    {
        shownTarget  = proc.getLearnTarget();
        shownVersion = proc.mapVersion.load();
        learnHint.setText( shownTarget < 0 ? "Tap a knob, then move a knob or fader on your keyboard."
                                           : "Now move a control for " + juce::String( pn::paramName( shownTarget ) ) + ".",
                           juce::dontSendNotification );
        clearButton.setEnabled( shownTarget >= 0 );
        repaint();
    }
}

void PianoEditor::paint( juce::Graphics& g )
{
    const auto& s = skin();
    obz::background( g, getLocalBounds(), s );

    auto top = getLocalBounds().removeFromTop( 50 ).reduced( 16, 0 );
    const int x = obz::brand( g, top, s, "Piano", s.accent, 24.f );
    g.setColour( s.muted );
    g.setFont( obz::font( s, obz::Face::Label, 11.f ) );
    g.drawText( OBZ_VERSION, x + 2, top.getY(), 40, top.getHeight(), juce::Justification::centredLeft );

    g.setColour( s.line );
    g.fillRect( 12, 50, getWidth() - 24, 1 );

    // section names
    obz::heading( g, "Sound", soundArea.withHeight( 16 ).translated( 2, -18 ), s, s.muted, 11.f );
    obz::heading( g, "Shape it", knobArea.withHeight( 16 ).translated( 2, -18 ), s, s.muted, 11.f );

    // the hint under each knob's name
    g.setFont( obz::font( s, obz::Face::Label, 11.f ) );
    for( auto& k : knobs )
    {
        const auto h = hintFor( k->param );
        if( h.isEmpty() ) continue;
        auto lb = k->label.getBounds();
        g.setColour( s.muted.withAlpha( 0.8f ) );
        g.drawText( h, lb.translated( 0, lb.getHeight() - 1 ).withHeight( 13 ), juce::Justification::centred );
    }

    // a strip of red felt above the keys, as on a real piano
    auto feltStrip = juce::Rectangle<int>( 0, keyboard.getY() - 4, getWidth(), 3 );
    g.setColour( s.extra[0] );
    g.fillRect( feltStrip );

    // the bottom line: sustain pedal and whose recordings these are (the licence asks for the credit)
    g.setFont( obz::font( s, obz::Face::Label, 11.f ) );
    auto info = infoArea;
    if( shownSustain )
    {
        auto pill = info.removeFromLeft( 70 ).reduced( 0, 2 ).toFloat();
        g.setColour( s.accent );
        g.fillRoundedRectangle( pill, 8.f );
        g.setColour( obz::onAccent( s.accent ) );
        g.drawText( "PEDAL", pill, juce::Justification::centred );
        info.removeFromLeft( 10 );
    }
    g.setColour( proc.hasBank() ? s.muted.withAlpha( 0.7f ) : s.accent );
    g.drawText( proc.hasBank() ? "Recordings: Salamander Grand Piano by Alexander Holm (CC BY 3.0)"
                               : "Piano recordings missing from this build: no sound. Rebuild with the piano bank.",
                info, juce::Justification::centredRight );
}

void PianoEditor::paintOverChildren( juce::Graphics& g )
{
    if( !learning ) return;
    const auto& s      = skin();
    const int   target = proc.getLearnTarget();
    g.setFont( obz::font( s, obz::Face::Label, 11.f ) );
    for( auto& k : knobs )
    {
        auto       r  = k->knob.getBounds().toFloat().expanded( 2.f );
        const bool on = k->param == target;
        g.setColour( s.accent.withAlpha( on ? 0.95f : 0.3f ) );
        g.drawRoundedRectangle( r, 5.f, on ? 2.5f : 1.f );
        const int    cc  = proc.getCC( k->param );
        juce::String txt = on ? "Move..." : ( cc >= 0 ? "CC " + juce::String( cc ) : juce::String() );
        if( txt.isEmpty() ) continue;
        auto tag = r.withHeight( 15.f ).withY( r.getY() - 1.f );
        g.setColour( s.bg.withAlpha( 0.85f ) );
        g.fillRoundedRectangle( tag.withSizeKeepingCentre( juce::jmin( r.getWidth(), 50.f ), 15.f ), 3.f );
        g.setColour( s.accent );
        g.drawText( txt, tag, juce::Justification::centred );
    }
}

void PianoEditor::resized()
{
    auto area = getLocalBounds();
    auto top  = area.removeFromTop( 50 ).reduced( 14, 10 );
    top.removeFromLeft( obz::brandWidth( skin(), "Piano", 24.f, 50 ) + 60 );
    learnButton.setBounds( top.removeFromRight( 100 ) );

    if( learning )
    {
        auto row = area.removeFromTop( 26 ).reduced( 14, 1 );
        resetButton.setBounds( row.removeFromRight( 84 ) );
        row.removeFromRight( 6 );
        clearButton.setBounds( row.removeFromRight( 64 ) );
        learnHint.setBounds( row );
    }

    // keys with the two wheels and octave buttons on the left
    auto keys   = area.removeFromBottom( juce::jmax( 90, area.getHeight() * 2 / 7 ) );
    auto wheels = keys.removeFromLeft( 96 ).reduced( 10, 6 );
    auto wl     = wheels.removeFromBottom( 14 );
    bendLabel.setBounds( wl.removeFromLeft( wheels.getWidth() / 2 ) );
    modLabel.setBounds( wl );
    auto oct = wheels.removeFromTop( 24 );
    octDown.setBounds( oct.removeFromLeft( oct.getWidth() / 2 ).reduced( 1, 0 ) );
    octUp.setBounds( oct.reduced( 1, 0 ) );
    wheels.removeFromTop( 4 );
    bendWheel.setBounds( wheels.removeFromLeft( wheels.getWidth() / 2 ).reduced( 4, 0 ) );
    modWheel.setBounds( wheels.reduced( 4, 0 ) );
    keyboard.setBounds( keys.withTrimmedRight( 4 ).withTrimmedTop( 4 ) );
    keyboard.setKeyWidth( juce::jmax( 16.f, (float)keyboard.getWidth() / 29.f ) );
    keyboard.setLowestVisibleKey( lowestKey );

    auto panel = area.reduced( 16, 6 );
    infoArea   = panel.removeFromBottom( 20 );

    // sounds: two rows of four
    panel.removeFromTop( 20 );
    soundArea = panel.removeFromTop( juce::jlimit( 64, 96, panel.getHeight() / 4 ) );
    {
        const int cols = 4, rows = ( (int)sounds.size() + cols - 1 ) / cols;
        const int cw = soundArea.getWidth() / cols, ch = soundArea.getHeight() / juce::jmax( 1, rows );
        for( size_t i = 0; i < sounds.size(); ++i )
            sounds[i]->setBounds( juce::Rectangle<int>( soundArea.getX() + (int)( i % cols ) * cw, soundArea.getY() + (int)( i / cols ) * ch, cw, ch ).reduced( 4 ) );
    }

    // six big knobs
    panel.removeFromTop( 26 );
    knobArea        = panel;
    const int n     = (int)knobs.size();
    const int cellW = knobArea.getWidth() / juce::jmax( 1, n );
    for( int i = 0; i < n; ++i )
    {
        auto& k    = *knobs[(size_t)i];
        auto  cell = juce::Rectangle<int>( knobArea.getX() + i * cellW, knobArea.getY(), cellW, knobArea.getHeight() );
        const int ih = juce::jlimit( 0, 22, cell.getHeight() / 7 );
        k.icon.setBounds( cell.removeFromTop( ih ).withSizeKeepingCentre( ih, ih ) );
        k.label.setBounds( cell.removeFromTop( 18 ) );
        cell.removeFromTop( 14 ); // the hint line
        const int side = juce::jmin( cell.getWidth() - 8, 130, cell.getHeight() - 20 ); // knob plus its value below
        k.knob.setBounds( cell.removeFromTop( side + 22 ).withSizeKeepingCentre( side, side + 22 ) );
    }
}
