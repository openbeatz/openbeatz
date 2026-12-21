// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginEditor.h"

namespace organ = openbeat::organ;

namespace
{
    const obz::Skin& skin() { return obz::tonewheel(); }

    // The icon over each knob (see plugins/common/OBZIcons.h).
    juce::String iconFor( int p )
    {
        switch( p )
        {
            case organ::Click: return "bark";
            case organ::Drive: return "drive";
            case organ::Swell: return "level";
            case organ::Volume: return "power";
            case organ::Leakage: return "noise";
            case organ::Age: return "wow";
            case organ::ClickTone: return "tone";
            case organ::PedalSustain: return "release";
            case organ::HornSlow: case organ::HornFast: case organ::DrumSlow: case organ::DrumFast: return "rate";
            case organ::Ramp: return "glide";
            case organ::HornDrum: return "mix";
            case organ::MicSpread: return "spread";
            case organ::MicDistance: return "spread";
            case organ::Room: return "room";
            case organ::Tone: return "tone";
            case organ::Split: case organ::SplitPoint: return "keytrack";
            case organ::WheelMode: return "wheel";
            case organ::PedalMode: return "damper";
            case organ::BendRange: return "bend";
            case organ::AmpModel: return "drive";
            default: return {};
        }
    }

    // Drawbar tip colours, as on the instrument: brown for the sub-octaves, white for the octaves,
    // black for the fifths and thirds.
    int tipKind( int p )
    {
        if( p == organ::P16 ) return 0;
        if( p == organ::P8 ) return 1;
        const int k = ( p - organ::U16 ) % organ::kNumDrawbars;
        if( k <= 1 ) return 0;
        return ( k == 2 || k == 3 || k == 5 || k == 8 ) ? 1 : 2;
    }

    juce::String shortFeet( int p )
    {
        if( p == organ::P16 ) return "16";
        if( p == organ::P8 ) return "8";
        static const char* f[] = { "16", "5\xe2\x85\x93", "8", "4", "2\xe2\x85\x94", "2", "1\xe2\x85\x97", "1\xe2\x85\x93", "1" };
        return juce::String::fromUTF8( f[( p - organ::U16 ) % organ::kNumDrawbars] );
    }
}

// =============================================================================================== Drawbar

Drawbar::Drawbar( juce::RangedAudioParameter& p, juce::Colour tipColour, juce::Colour numberColour )
    : tip( tipColour ), number( numberColour ),
      attachment( p, [this]( float v ) { value = juce::roundToInt( v ); repaint(); }, nullptr )
{
    attachment.sendInitialUpdate();
}

int Drawbar::stepAt( float y ) const
{
    const float top = 4.f, len = (float)getHeight() - 8.f;
    return juce::jlimit( 0, 8, juce::roundToInt( ( y - top ) / len * 8.f ) );
}

void Drawbar::mouseDown( const juce::MouseEvent& e )
{
    attachment.beginGesture();
    mouseDrag( e );
}

void Drawbar::mouseDrag( const juce::MouseEvent& e )
{
    const int v = stepAt( (float)e.position.y );
    if( v != value ) attachment.setValueAsPartOfGesture( (float)v );
}

void Drawbar::mouseUp( const juce::MouseEvent& ) { attachment.endGesture(); }

void Drawbar::paint( juce::Graphics& g )
{
    const auto& s     = skin();
    auto        r     = getLocalBounds().toFloat();
    const float w     = juce::jmin( r.getWidth() * 0.62f, 34.f );
    const float cx    = r.getCentreX();
    const float top   = 4.f, len = r.getHeight() - 8.f;
    const float tipH  = juce::jlimit( 16.f, 30.f, len / 8.f );

    // slot with a faint mark per step
    g.setColour( s.field.darker( 0.35f ) );
    g.fillRoundedRectangle( cx - w * 0.5f - 2.f, 0.f, w + 4.f, r.getHeight(), 4.f );
    g.setColour( s.muted.withAlpha( 0.18f ) );
    for( int i = 1; i <= 8; ++i )
    {
        const float y = top + len * (float)i / 8.f;
        g.fillRect( cx - w * 0.5f - 1.f, y - 0.5f, 3.f, 1.f );
        g.fillRect( cx + w * 0.5f - 2.f, y - 0.5f, 3.f, 1.f );
    }

    // the rod, pulled out to the current step, with the coloured tip at its end
    const float end = top + len * (float)value / 8.f;
    const float rodTop = top - 2.f;
    if( end - tipH > rodTop )
    {
        g.setColour( s.line.brighter( 0.25f ) );
        g.fillRect( cx - w * 0.18f, rodTop, w * 0.36f, end - tipH - rodTop + 1.f );
        g.setColour( s.muted.withAlpha( 0.35f ) );
        for( int i = 1; i < value; ++i ) // the numbers stamped on the rod
            g.fillRect( cx - w * 0.12f, top + len * (float)i / 8.f - tipH * 0.5f, w * 0.24f, 1.f );
    }
    auto tipR = juce::Rectangle<float>( cx - w * 0.5f, juce::jmax( 0.f, end - tipH ), w, tipH );
    g.setColour( juce::Colours::black.withAlpha( 0.45f ) );
    g.fillRoundedRectangle( tipR.translated( 0.f, 2.f ), 4.f );
    g.setColour( tip );
    g.fillRoundedRectangle( tipR, 4.f );
    g.setColour( number );
    g.setFont( obz::font( s, obz::Face::Value, juce::jmin( 16.f, tipH * 0.62f ) ) );
    g.drawText( juce::String( value ), tipR, juce::Justification::centred );
}

// =============================================================================================== RotorView

void RotorView::advance( float h, float d, float dt )
{
    hornHz = h;
    hornAngle = std::fmod( hornAngle + juce::MathConstants<float>::twoPi * h * dt, juce::MathConstants<float>::twoPi );
    drumAngle = std::fmod( drumAngle - juce::MathConstants<float>::twoPi * d * dt + juce::MathConstants<float>::twoPi,
                           juce::MathConstants<float>::twoPi );
    repaint();
}

void RotorView::paint( juce::Graphics& g )
{
    const auto& s = skin();
    auto        r = getLocalBounds().toFloat().reduced( 2.f );
    const float side = juce::jmin( r.getWidth(), r.getHeight() );
    const auto  c = r.getCentre();
    const float R = side * 0.5f;

    g.setColour( s.line );
    g.drawEllipse( juce::Rectangle<float>( side, side ).withCentre( c ), 1.f );

    // drum: a wide scoop turning one way
    juce::Path scoop;
    scoop.addCentredArc( c.x, c.y, R * 0.62f, R * 0.62f, drumAngle, -0.9f, 0.9f, true );
    g.setColour( s.muted );
    g.strokePath( scoop, juce::PathStrokeType( juce::jmax( 2.f, R * 0.12f ), juce::PathStrokeType::curved, juce::PathStrokeType::rounded ) );

    // horn: two arms (one is the dummy) turning the other way, brighter when fast
    const float fastness = juce::jlimit( 0.f, 1.f, hornHz / 6.f );
    const auto  col = s.muted.interpolatedWith( s.accent, 0.35f + 0.65f * fastness );
    for( int arm = 0; arm < 2; ++arm )
    {
        const float a  = hornAngle + (float)arm * juce::MathConstants<float>::pi;
        const auto  tipP = c.getPointOnCircumference( R * 0.9f, a );
        g.setColour( arm == 0 ? col : col.withMultipliedAlpha( 0.45f ) );
        g.drawLine( { c, tipP }, juce::jmax( 1.5f, R * 0.08f ) );
        if( arm == 0 ) g.fillEllipse( juce::Rectangle<float>( R * 0.26f, R * 0.26f ).withCentre( tipP ) );
    }
    g.setColour( s.ink );
    g.fillEllipse( juce::Rectangle<float>( R * 0.14f, R * 0.14f ).withCentre( c ) );
}

// =============================================================================================== Editor

OrganEditor::OrganEditor( OrganProcessor& p )
    : AudioProcessorEditor( &p ), proc( p ), keyboard( p.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard )
{
    setLookAndFeel( &look );
    const auto& s = skin();

    // Sounds, grouped by type.
    {
        juce::String lastCat;
        const auto&  list = organ::factoryPresets();
        for( size_t i = 0; i < list.size(); ++i )
        {
            if( list[i].category != lastCat.toStdString() )
            {
                if( i > 0 ) programBox.addSeparator();
                lastCat = list[i].category;
                programBox.addSectionHeading( lastCat );
            }
            programBox.addItem( list[i].name, (int)i + 1 );
        }
    }
    programBox.onChange = [this] {
        if( programBox.getSelectedId() > 0 && programBox.getSelectedId() - 1 != proc.getCurrentProgram() )
            proc.setCurrentProgram( programBox.getSelectedId() - 1 );
    };
    addAndMakeVisible( programBox );

    for( auto* t : { &playTab, &voiceTab } )
    {
        t->getProperties().set( "obzTab", true );
        t->setClickingTogglesState( false );
        addAndMakeVisible( *t );
    }
    playTab.onClick  = [this] { showPage( 0 ); };
    voiceTab.onClick = [this] { showPage( 1 ); };

    // ---- drawbars
    const juce::Colour tips[3]    = { s.extra[0], s.extra[1], s.extra[2] };
    const juce::Colour numbers[3] = { s.ink, s.bg, s.ink };
    for( int i = organ::U16; i <= organ::P8; ++i )
    {
        const int k = tipKind( i );
        drawbars.push_back( std::make_unique<Drawbar>( *proc.params.getParameter( OrganProcessor::paramId( i ) ), tips[k], numbers[k] ) );
        addAndMakeVisible( *drawbars.back() );
    }

    // ---- switches: vibrato selector, percussion, rotary
    const char* vibNames[] = { "V1", "C1", "V2", "C2", "V3", "C3" };
    for( int m : { organ::V1, organ::V2, organ::V3, organ::C1, organ::C2, organ::C3 } )
        addSwitch( organ::VibMode, vibNames[m], m );
    addSwitch( organ::VibUpper, "Upper" );
    addSwitch( organ::VibLower, "Lower" );
    addSwitch( organ::PercOn, "Perc" );
    addSwitch( organ::PercVolume, "", -1, -1, true ); // shows its choice, no lit state
    addSwitch( organ::PercDecay, "", -1, -1, true ); // shows its choice, no lit state
    addSwitch( organ::PercHarmonic, "", -1, -1, true ); // shows its choice, no lit state
    speedSwitch = &addSwitch( organ::Speed, "", -1, organ::SpeedFast, true );
    addSwitch( organ::Speed, "Stop", organ::SpeedBrake, organ::SpeedBrake );
    addSwitch( organ::Rotary, "Rotary" );
    addSwitch( organ::AmpModel, "", -1, -1, true ); // 122 / 145
    addAndMakeVisible( rotor );

    // ---- knobs and drop-downs
    for( int i : { organ::Click, organ::Drive, organ::Swell, organ::Volume, organ::Leakage, organ::Age, organ::ClickTone,
                   organ::PedalSustain, organ::Tone, organ::HornSlow, organ::HornFast, organ::DrumSlow, organ::DrumFast,
                   organ::Ramp, organ::HornDrum, organ::MicSpread, organ::MicDistance, organ::Room, organ::Split, organ::SplitPoint,
                   organ::WheelMode, organ::PedalMode, organ::BendRange, organ::AmpModel } )
        addControl( i );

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
    modLabel.setText( "ROTOR", juce::dontSendNotification );

    octDown.onClick = [this] { lowestKey = juce::jmax( 12, lowestKey - 12 ); keyboard.setLowestVisibleKey( lowestKey ); };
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

    keyboard.setAvailableRange( 24, 108 );
    keyboard.setLowestVisibleKey( lowestKey );
    addAndMakeVisible( keyboard );

    programBox.setSelectedId( proc.getCurrentProgram() + 1, juce::dontSendNotification );

    showPage( 0 );
    setResizable( true, true );
    setResizeLimits( 640, 440, 1800, 1200 );
    setSize( 1024, 700 );
    lastTick = juce::Time::getMillisecondCounterHiRes();
    startTimerHz( 30 );
}

OrganEditor::~OrganEditor()
{
    proc.setLearnTarget( -1 ); // closing the screen mid-learn must not grab the next control moved
    setLookAndFeel( nullptr );
}

OrganEditor::Switch& OrganEditor::addSwitch( int param, const juce::String& text, int setTo, int onIndex, bool showChoice )
{
    auto  sw = std::make_unique<Switch>();
    auto& w  = *sw;
    w.param      = param;
    w.setTo      = setTo;
    w.onIndex    = setTo >= 0 ? setTo : onIndex;
    w.showChoice = showChoice;
    w.button.setButtonText( text );
    auto* rp = proc.params.getParameter( OrganProcessor::paramId( param ) );
    const auto& info = organ::paramInfo( param );
    w.attachment = std::make_unique<juce::ParameterAttachment>(
        *rp,
        [&w, info]( float v ) {
            w.value = juce::roundToInt( v );
            w.button.setToggleState( w.value == w.onIndex, juce::dontSendNotification );
            if( w.showChoice )
            {
                juce::String t = info.choice( w.value );
                if( w.param == organ::Speed ) t = w.value == organ::SpeedBrake ? "Stopped" : t;
                w.button.setButtonText( t );
            }
        },
        nullptr );
    w.button.onClick = [this, &w] {
        int next;
        if( w.param == organ::Speed && w.setTo < 0 ) // the half-moon: slow <-> fast
            next = w.value == organ::SpeedFast ? organ::SpeedSlow : organ::SpeedFast;
        else if( w.setTo >= 0 )
            next = ( w.param == organ::Speed && w.value == w.setTo ) ? organ::SpeedSlow : w.setTo; // Stop again lets it run
        else
            next = ( w.value + 1 ) % organ::paramInfo( w.param ).numChoices();
        w.attachment->setValueAsCompleteGesture( (float)next );
    };
    w.attachment->sendInitialUpdate();
    addAndMakeVisible( w.button );
    switches.push_back( std::move( sw ) );
    return w;
}

OrganEditor::Control& OrganEditor::addControl( int i )
{
    auto        c    = std::make_unique<Control>();
    const auto& info = organ::paramInfo( i );
    c->param         = i;
    if( info.choices )
    {
        c->box = std::make_unique<juce::ComboBox>();
        for( int k = 0; k < info.numChoices(); ++k ) c->box->addItem( info.choice( k ), k + 1 );
        addAndMakeVisible( *c->box );
        c->boxAttachment = std::make_unique<ComboAttachment>( proc.params, OrganProcessor::paramId( i ), *c->box );
    }
    else
    {
        c->knob = std::make_unique<obz::Fader>();
        addAndMakeVisible( *c->knob ); // first, so the value box picks up this look
        c->knob->setSliderStyle( juce::Slider::RotaryVerticalDrag );
        c->knob->setTextBoxStyle( juce::Slider::TextBoxBelow, true, 72, 14 );
        c->knob->setDoubleClickReturnValue( true, info.def );
        c->knobAttachment = std::make_unique<SliderAttachment>( proc.params, OrganProcessor::paramId( i ), *c->knob );
    }
    c->label.setText( info.label, juce::dontSendNotification );
    c->label.setJustificationType( juce::Justification::centred );
    c->label.setFont( juce::FontOptions( 12.f, juce::Font::bold ) );
    c->label.setMinimumHorizontalScale( 0.7f );
    c->label.setInterceptsMouseClicks( false, false );
    addAndMakeVisible( c->label );
    c->icon.set( iconFor( i ), skin().ink.withAlpha( 0.85f ) );
    addAndMakeVisible( c->icon );
    controls.push_back( std::move( c ) );
    return *controls.back();
}

void OrganEditor::showPage( int newPage )
{
    page = newPage;
    playTab.setToggleState( page == 0, juce::dontSendNotification );
    voiceTab.setToggleState( page == 1, juce::dontSendNotification );
    const bool play = page == 0;
    for( auto& d : drawbars ) d->setVisible( play );
    for( auto& w : switches ) w->button.setVisible( play );
    rotor.setVisible( play );
    for( auto& c : controls )
    {
        const bool onPlay = c->param == organ::Click || c->param == organ::Drive || c->param == organ::Swell || c->param == organ::Volume;
        const bool vis    = onPlay == play;
        c->component()->setVisible( vis );
        c->label.setVisible( vis );
        c->icon.setVisible( vis && iconFor( c->param ).isNotEmpty() );
    }
    resized();
    repaint();
}

std::vector<std::pair<int, juce::Component*>> OrganEditor::learnables() const
{
    std::vector<std::pair<int, juce::Component*>> list;
    for( size_t i = 0; i < drawbars.size(); ++i )
        if( drawbars[i]->isVisible() ) list.emplace_back( organ::U16 + (int)i, drawbars[i].get() );
    for( auto& w : switches )
        if( w->button.isVisible() && w->setTo < 0 ) list.emplace_back( w->param, &w->button );
    for( auto& c : controls )
        if( c->component()->isVisible() ) list.emplace_back( c->param, c->component() );
    return list;
}

void OrganEditor::setLearnMode( bool on )
{
    learning = on;
    learnButton.setToggleState( on, juce::dontSendNotification );
    proc.setLearnTarget( -1 );

    // While learning, a tap picks a setting instead of moving it.
    for( auto& d : drawbars ) d->setInterceptsMouseClicks( !on, !on );
    for( auto& w : switches ) w->button.setInterceptsMouseClicks( !on, !on );
    for( auto& c : controls ) c->component()->setInterceptsMouseClicks( !on, !on );
    rotor.setInterceptsMouseClicks( false, false );
    clearButton.setVisible( on );
    resetButton.setVisible( on );
    learnHint.setVisible( on );
    shownTarget = -2;
    resized();
    repaint();
}

void OrganEditor::mouseDown( const juce::MouseEvent& e )
{
    if( !learning ) return;
    const auto pos = e.getEventRelativeTo( this ).getPosition();
    for( auto& [param, comp] : learnables() )
        if( comp->getBounds().expanded( 3 ).contains( pos ) )
        {
            proc.setLearnTarget( proc.getLearnTarget() == param ? -1 : param ); // tap again to cancel
            shownTarget = -2;
            repaint();
            return;
        }
}

void OrganEditor::timerCallback()
{
    const int pc = proc.programChanged.load();
    if( pc != seenProgramChange )
    {
        seenProgramChange = pc;
        programBox.setSelectedId( proc.getCurrentProgram() + 1, juce::dontSendNotification );
    }
    // follow the keyboard's own wheels
    if( !bendWheel.isMouseButtonDown() ) bendWheel.setValue( proc.shownBend.load() / 16383.0, juce::dontSendNotification );
    if( !modWheel.isMouseButtonDown() ) modWheel.setValue( proc.shownWheel.load() / 127.0, juce::dontSendNotification );

    const double now = juce::Time::getMillisecondCounterHiRes();
    const float  dt  = (float)juce::jlimit( 0.0, 0.2, ( now - lastTick ) * 0.001 );
    lastTick = now;
    if( rotor.isVisible() ) rotor.advance( proc.hornHz.load(), proc.drumHz.load(), dt );

    if( learning && ( proc.getLearnTarget() != shownTarget || proc.mapVersion.load() != shownVersion ) )
    {
        shownTarget  = proc.getLearnTarget();
        shownVersion = proc.mapVersion.load();
        learnHint.setText( shownTarget < 0 ? "Tap a setting, then move a knob, fader or pad on your keyboard."
                                           : "Now move a control for " + juce::String( organ::paramInfo( shownTarget ).label ) + ".",
                           juce::dontSendNotification );
        clearButton.setEnabled( shownTarget >= 0 );
        repaint();
    }
}

void OrganEditor::paint( juce::Graphics& g )
{
    const auto& s = skin();
    obz::background( g, getLocalBounds(), s );

    auto top = getLocalBounds().removeFromTop( 46 ).reduced( 16, 0 );
    obz::brand( g, top, s, "Tonewheel", s.accent, 24.f );
    g.setColour( s.muted );
    g.setFont( obz::font( s, obz::Face::Label, 11.f ) );
    g.drawText( OBZ_VERSION, getLocalBounds().removeFromTop( 46 ).reduced( 16, 0 ).withTrimmedLeft( 205 ).withWidth( 40 ),
                juce::Justification::centredLeft );

    // section headings and hairlines
    g.setColour( s.line );
    g.fillRect( 12, 46, getWidth() - 24, 1 );
    for( auto& sec : sections )
    {
        g.setColour( s.line );
        g.fillRect( (float)sec.bounds.getX(), (float)sec.bounds.getY() - 2.f, (float)sec.bounds.getWidth(), 1.f );
        obz::heading( g, sec.title, sec.bounds.withHeight( 16 ).withTrimmedLeft( 2 ).translated( 0, 2 ), s, s.muted, 11.f );
    }

    // drawbar feet under each bar
    if( page == 0 )
    {
        g.setFont( obz::font( s, obz::Face::Label, 12.f ) );
        for( size_t i = 0; i < drawbars.size(); ++i )
        {
            auto b = drawbars[i]->getBounds();
            g.setColour( s.muted );
            g.drawText( shortFeet( organ::U16 + (int)i ), b.getX() - 4, b.getBottom() + 2, b.getWidth() + 8, 14, juce::Justification::centred );
        }
    }
}

void OrganEditor::paintOverChildren( juce::Graphics& g )
{
    if( !learning ) return;
    const auto& s      = skin();
    const int   target = proc.getLearnTarget();
    g.setFont( obz::font( s, obz::Face::Label, 11.f ) );
    for( auto& [param, comp] : learnables() )
    {
        auto       r  = comp->getBounds().toFloat().expanded( 2.f );
        const bool on = param == target;
        g.setColour( s.accent.withAlpha( on ? 0.95f : 0.3f ) );
        g.drawRoundedRectangle( r, 5.f, on ? 2.5f : 1.f );
        const int    cc  = proc.getCC( param );
        juce::String txt = on ? "Move..." : ( cc >= 0 ? "CC " + juce::String( cc ) : juce::String() );
        if( txt.isEmpty() ) continue;
        auto tag = r.withHeight( 15.f ).withY( r.getY() - 1.f );
        g.setColour( s.bg.withAlpha( 0.85f ) );
        g.fillRoundedRectangle( tag.withSizeKeepingCentre( juce::jmin( r.getWidth(), 50.f ), 15.f ), 3.f );
        g.setColour( s.accent );
        g.drawText( txt, tag, juce::Justification::centred );
    }
}

// Lays out knobs / drop-downs in a row, each cell as wide as the row allows.
void OrganEditor::layoutControls( juce::Rectangle<int> r, const std::vector<int>& params, const juce::String& title )
{
    sections.push_back( { title, r } );
    auto      inner = r.withTrimmedTop( 18 ).reduced( 2, 2 );
    const int n     = (int)params.size();
    const int cellW = inner.getWidth() / juce::jmax( 1, n );
    for( int k = 0; k < n; ++k )
        for( auto& c : controls )
            if( c->param == params[(size_t)k] )
            {
                auto cell = juce::Rectangle<int>( inner.getX() + k * cellW, inner.getY(), cellW, inner.getHeight() );
                c->cell   = cell;
                const int ih = juce::jlimit( 0, 22, cell.getHeight() / 6 );
                c->icon.setBounds( cell.removeFromTop( ih ).withSizeKeepingCentre( ih, ih ) );
                c->label.setBounds( cell.removeFromTop( 15 ) );
                if( c->knob )
                    c->knob->setBounds( cell.reduced( 2, 0 ).withSizeKeepingCentre( juce::jmin( cell.getWidth() - 4, 96 ), cell.getHeight() ) );
                else
                    c->box->setBounds( cell.withSizeKeepingCentre( juce::jmin( cell.getWidth() - 8, 150 ), juce::jmin( 30, cell.getHeight() ) ) );
            }
}

void OrganEditor::resized()
{
    sections.clear();
    auto area = getLocalBounds();
    auto top  = area.removeFromTop( 46 ).reduced( 14, 9 );
    top.removeFromLeft( juce::jmax( 240, obz::brandWidth( skin(), "Tonewheel", 24.f, 46 ) + 16 ) );
    learnButton.setBounds( top.removeFromRight( 100 ) );
    top.removeFromRight( 10 );
    voiceTab.setBounds( top.removeFromRight( 64 ) );
    playTab.setBounds( top.removeFromRight( 56 ) );
    top.removeFromRight( 12 );
    programBox.setBounds( top.withSizeKeepingCentre( juce::jmin( 320, top.getWidth() ), top.getHeight() ) );

    if( learning )
    {
        auto row = area.removeFromTop( 26 ).reduced( 14, 1 );
        resetButton.setBounds( row.removeFromRight( 84 ) );
        row.removeFromRight( 6 );
        clearButton.setBounds( row.removeFromRight( 64 ) );
        learnHint.setBounds( row );
    }

    // keys with the two wheels and octave buttons on the left
    auto keys   = area.removeFromBottom( juce::jmax( 80, area.getHeight() / 5 ) );
    auto wheels = keys.removeFromLeft( 92 ).reduced( 10, 6 );
    auto wl     = wheels.removeFromBottom( 14 );
    bendLabel.setBounds( wl.removeFromLeft( wheels.getWidth() / 2 ) );
    modLabel.setBounds( wl );
    auto oct = wheels.removeFromTop( 24 );
    octDown.setBounds( oct.removeFromLeft( oct.getWidth() / 2 ).reduced( 1, 0 ) );
    octUp.setBounds( oct.reduced( 1, 0 ) );
    wheels.removeFromTop( 4 );
    bendWheel.setBounds( wheels.removeFromLeft( wheels.getWidth() / 2 ).reduced( 4, 0 ) );
    modWheel.setBounds( wheels.reduced( 4, 0 ) );
    keyboard.setBounds( keys.withTrimmedRight( 4 ) );
    keyboard.setKeyWidth( juce::jmax( 16.f, (float)keyboard.getWidth() / 29.f ) );
    keyboard.setLowestVisibleKey( lowestKey );

    auto panel = area.reduced( 14, 6 );

    if( page == 0 )
    {
        // ---- drawbars: upper 9 | lower 9 | pedal 2, as tall as they can be
        auto bars = panel.removeFromTop( juce::roundToInt( (float)panel.getHeight() * 0.56f ) );
        drawbarArea = bars;
        const int gap   = 22;
        const int unitW = ( bars.getWidth() - 2 * gap ) / 20;
        auto      lay   = [&]( int first, int count, const juce::String& title ) {
            auto r = bars.removeFromLeft( unitW * count );
            sections.push_back( { title, r } );
            auto inner = r.withTrimmedTop( 20 ).withTrimmedBottom( 18 );
            for( int k = 0; k < count; ++k )
                drawbars[(size_t)( first + k )]->setBounds( inner.getX() + k * unitW, inner.getY(), unitW, inner.getHeight() );
            bars.removeFromLeft( gap );
        };
        lay( 0, 9, "Upper" );
        lay( 9, 9, "Lower" );
        lay( 18, 2, "Pedal" );

        // ---- switches and the four main knobs
        panel.removeFromTop( 8 );
        auto row = panel;
        const float total = 3.f + 2.6f + 2.6f + 4.f, fullW = (float)row.getWidth();
        auto take = [&]( float weight ) { return row.removeFromLeft( juce::roundToInt( fullW * weight / total ) ).reduced( 4, 0 ); };
        auto vib  = take( 3.f );
        auto perc = take( 2.6f );
        auto rot  = take( 2.6f );
        auto knobs = row;

        auto findSwitch = [&]( int param, int setTo ) -> Switch* {
            for( auto& w : switches )
                if( w->param == param && w->setTo == setTo ) return w.get();
            return nullptr;
        };
        auto grid = [&]( juce::Rectangle<int> r, std::vector<Switch*> items, int cols ) {
            const int rows = ( (int)items.size() + cols - 1 ) / cols;
            const int ch   = r.getHeight() / juce::jmax( 1, rows );
            const int cw   = r.getWidth() / cols;
            for( size_t i = 0; i < items.size(); ++i )
                if( items[i] )
                    items[i]->button.setBounds( r.getX() + (int)( i % (size_t)cols ) * cw, r.getY() + (int)( i / (size_t)cols ) * ch, cw, ch )
                        ;
            for( auto* it : items )
                if( it ) it->button.setBounds( it->button.getBounds().reduced( 3 ) );
        };

        sections.push_back( { "Vibrato & Chorus", vib } );
        grid( vib.withTrimmedTop( 20 ),
              { findSwitch( organ::VibMode, organ::V1 ), findSwitch( organ::VibMode, organ::V2 ), findSwitch( organ::VibMode, organ::V3 ),
                findSwitch( organ::VibMode, organ::C1 ), findSwitch( organ::VibMode, organ::C2 ), findSwitch( organ::VibMode, organ::C3 ),
                findSwitch( organ::VibUpper, -1 ), nullptr, findSwitch( organ::VibLower, -1 ) },
              3 );
        if( auto* u = findSwitch( organ::VibUpper, -1 ) ) // the on/off pair spans the bottom row
        {
            auto b = u->button.getBounds();
            auto* l = findSwitch( organ::VibLower, -1 );
            const int half = ( vib.getWidth() ) / 2;
            u->button.setBounds( vib.getX() + 3, b.getY(), half - 6, b.getHeight() );
            l->button.setBounds( vib.getX() + half + 3, b.getY(), half - 6, b.getHeight() );
        }

        sections.push_back( { "Percussion", perc } );
        grid( perc.withTrimmedTop( 20 ),
              { findSwitch( organ::PercOn, -1 ), findSwitch( organ::PercVolume, -1 ), findSwitch( organ::PercDecay, -1 ),
                findSwitch( organ::PercHarmonic, -1 ) },
              2 );

        sections.push_back( { "Rotary", rot } );
        {
            auto r    = rot.withTrimmedTop( 20 );
            auto rows = r.getHeight() / 3;
            auto big  = r.removeFromTop( rows * 2 );
            rotor.setBounds( big.removeFromRight( juce::jmin( big.getHeight(), big.getWidth() / 3 ) ).reduced( 4 ) );
            speedSwitch->button.setBounds( big.reduced( 3 ) );
            auto bottom = r;
            const int third = bottom.getWidth() / 3;
            if( auto* st = findSwitch( organ::Speed, organ::SpeedBrake ) ) st->button.setBounds( bottom.removeFromLeft( third ).reduced( 3 ) );
            if( auto* am = findSwitch( organ::AmpModel, -1 ) ) am->button.setBounds( bottom.removeFromLeft( third ).reduced( 3 ) );
            if( auto* ro = findSwitch( organ::Rotary, -1 ) ) ro->button.setBounds( bottom.reduced( 3 ) );
        }
        layoutControls( knobs.reduced( 4, 0 ), { organ::Click, organ::Drive, organ::Swell, organ::Volume }, "Main" );
    }
    else
    {
        // ---- voicing page: three rows
        const int rowH = panel.getHeight() / 3;
        auto      r1   = panel.removeFromTop( rowH ).reduced( 0, 4 );
        auto      r2   = panel.removeFromTop( rowH ).reduced( 0, 4 );
        auto      r3   = panel.reduced( 0, 4 );
        auto      gen  = r1.removeFromLeft( r1.getWidth() * 4 / 6 );
        layoutControls( gen.reduced( 4, 0 ), { organ::Leakage, organ::Age, organ::ClickTone, organ::PedalSustain }, "Tonewheels" );
        layoutControls( r1.reduced( 4, 0 ), { organ::AmpModel, organ::Tone }, "Amp & tone" );
        layoutControls( r2.reduced( 4, 0 ),
                        { organ::HornSlow, organ::HornFast, organ::DrumSlow, organ::DrumFast, organ::Ramp, organ::HornDrum, organ::MicSpread, organ::MicDistance, organ::Room },
                        "Rotary cabinet" );
        layoutControls( r3.reduced( 4, 0 ), { organ::Split, organ::SplitPoint, organ::WheelMode, organ::PedalMode, organ::BendRange }, "Playing" );
    }
}
