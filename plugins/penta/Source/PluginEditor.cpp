// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginEditor.h"
#include "../../common/OBZFader.h"

namespace penta = openbeat::penta;

namespace colours
{
    const juce::Colour bg{ 0xff1d1d1f };      // charcoal panel
    const juce::Colour panel{ 0xff2a2a2d };
    const juce::Colour line{ 0xff414146 };
    const juce::Colour text{ 0xfff3ede2 };    // cream lettering
    const juce::Colour dim{ 0xffa39d94 };
    const juce::Colour accent{ 0xffff7b54 };  // warm coral
    const juce::Colour amber{ 0xffffb347 };
    const juce::Colour teal{ 0xff63c5b5 };
    const juce::Colour lilac{ 0xffb9a3ff };
    const juce::Colour wood{ 0xff3c3e42 };    // end caps (dark metal)
}

static juce::String shortLabel( int p )
{
    switch( p )
    {
        case penta::WheelMode: return "Wheel";
        case penta::FEnvAmount: return "Env";
        case penta::VoiceMode: return "Mode";
        default: return PentaProcessor::paramLabel( p );
    }
}

PentaLook::PentaLook()
{
    setColour( juce::Slider::textBoxTextColourId, colours::dim );
    setColour( juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack );
    setColour( juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack );
    setColour( juce::TextEditor::outlineColourId, juce::Colours::transparentBlack );
    setColour( juce::ComboBox::backgroundColourId, colours::panel );
    setColour( juce::ComboBox::textColourId, colours::text );
    setColour( juce::ComboBox::outlineColourId, colours::accent.withAlpha( 0.45f ) );
    setColour( juce::ComboBox::arrowColourId, colours::accent );
    setColour( juce::PopupMenu::backgroundColourId, colours::panel );
    setColour( juce::PopupMenu::textColourId, colours::text );
    setColour( juce::PopupMenu::headerTextColourId, colours::accent );
    setColour( juce::PopupMenu::highlightedBackgroundColourId, colours::accent );
    setColour( juce::PopupMenu::highlightedTextColourId, colours::bg );
    setColour( juce::TextButton::buttonColourId, colours::panel );
    setColour( juce::TextButton::buttonOnColourId, colours::accent );
    setColour( juce::TextButton::textColourOffId, colours::text );
    setColour( juce::TextButton::textColourOnId, colours::bg );
    setColour( juce::Label::outlineColourId, juce::Colours::transparentBlack );
    setColour( juce::Label::textColourId, colours::text );
}

// Black knob with a skirt, silver cap and a cream pointer; the amber arc shows the setting.
void PentaLook::drawRotarySlider( juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& )
{
    const auto  bounds = juce::Rectangle<int>( x, y, w, h ).toFloat().reduced( 3.f );
    const float radius = juce::jmin( bounds.getWidth(), bounds.getHeight() ) / 2.f;
    const auto  c      = bounds.getCentre();
    const float angle  = start + pos * ( end - start );
    const float track  = juce::jmax( 2.f, radius * 0.09f );

    juce::Path bgArc, valArc;
    bgArc.addCentredArc( c.x, c.y, radius - track, radius - track, 0.f, start, end, true );
    valArc.addCentredArc( c.x, c.y, radius - track, radius - track, 0.f, start, angle, true );
    g.setColour( colours::line );
    g.strokePath( bgArc, juce::PathStrokeType( track, juce::PathStrokeType::curved, juce::PathStrokeType::rounded ) );
    g.setColour( colours::accent );
    g.strokePath( valArc, juce::PathStrokeType( track, juce::PathStrokeType::curved, juce::PathStrokeType::rounded ) );

    const float skirt = radius - track * 2.4f;
    g.setGradientFill( juce::ColourGradient( juce::Colour( 0xff3a3734 ), c.x, c.y - skirt, juce::Colour( 0xff0c0b0b ), c.x, c.y + skirt, false ) );
    g.fillEllipse( c.x - skirt, c.y - skirt, skirt * 2, skirt * 2 );
    const float cap = skirt * 0.62f;
    g.setGradientFill( juce::ColourGradient( juce::Colour( 0xffd9d6cf ), c.x - cap, c.y - cap, juce::Colour( 0xff77736c ), c.x + cap, c.y + cap, false ) );
    g.fillEllipse( c.x - cap, c.y - cap, cap * 2, cap * 2 );

    juce::Path pointer;
    pointer.addRoundedRectangle( -1.6f, -skirt, 3.2f, skirt * 0.5f, 1.5f );
    g.setColour( colours::text );
    g.fillPath( pointer, juce::AffineTransform::rotation( angle ).translated( c ) );
}

void PentaLook::drawComboBox( juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box )
{
    auto r = juce::Rectangle<int>( 0, 0, w, h ).toFloat().reduced( 0.5f );
    g.setColour( box.findColour( juce::ComboBox::backgroundColourId ) );
    g.fillRoundedRectangle( r, 4.f );
    g.setColour( box.findColour( juce::ComboBox::outlineColourId ) );
    g.drawRoundedRectangle( r, 4.f, 1.f );
    const float ax = (float)w - 9.f, ay = (float)h * 0.5f;
    juce::Path arrow;
    arrow.startNewSubPath( ax - 3.5f, ay - 2.f );
    arrow.lineTo( ax, ay + 2.f );
    arrow.lineTo( ax + 3.5f, ay - 2.f );
    g.setColour( box.findColour( juce::ComboBox::arrowColourId ) );
    g.strokePath( arrow, juce::PathStrokeType( 1.6f ) );
}

// Faders (black slot, tick marks, grey cap with a coloured line) and the two wheels next to the keys.
void PentaLook::drawLinearSlider( juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                                 juce::Slider::SliderStyle, juce::Slider& s )
{
    auto r = juce::Rectangle<int>( x, y, w, h ).toFloat();
    if( dynamic_cast<WheelSlider*>( &s ) != nullptr )
    {
        g.setColour( juce::Colours::black );
        g.fillRoundedRectangle( r, 6.f );
        const float wh = juce::jmin( 44.f, r.getHeight() * 0.35f );
        auto wheel = juce::Rectangle<float>( r.getX() + 3, pos - wh / 2, r.getWidth() - 6, wh );
        g.setGradientFill( juce::ColourGradient( juce::Colour( 0xff4a4a4e ), wheel.getX(), wheel.getY(), juce::Colour( 0xff151517 ), wheel.getX(), wheel.getBottom(), false ) );
        g.fillRoundedRectangle( wheel, 4.f );
        g.setColour( juce::Colours::black.withAlpha( 0.6f ) );
        for( float yy = wheel.getY() + 4; yy < wheel.getBottom() - 2; yy += 4 ) g.drawHorizontalLine( (int)yy, wheel.getX() + 2, wheel.getRight() - 2 );
        g.setColour( colours::accent );
        g.fillRect( wheel.getX() + 2, wheel.getCentreY() - 1.f, wheel.getWidth() - 4, 2.f );
        return;
    }

    const auto  colour = s.getProperties().contains( "colour" ) ? juce::Colour( (juce::uint32)(juce::int64)s.getProperties()["colour"] ) : colours::accent;
    const float cx     = r.getCentreX();
    const float capH   = juce::jlimit( 8.f, 16.f, r.getHeight() * 0.14f );
    const float capW   = juce::jlimit( 14.f, 30.f, r.getWidth() * 0.62f );
    const float top = r.getY() + capH * 0.5f, bottom = r.getBottom() - capH * 0.5f;

    // tick marks
    g.setColour( colours::dim.withAlpha( 0.35f ) );
    for( int i = 0; i <= 10; ++i )
    {
        const float yy = bottom - ( bottom - top ) * (float)i / 10.f;
        const float len = ( i % 5 == 0 ) ? capW * 0.5f : capW * 0.32f;
        g.drawHorizontalLine( (int)yy, cx - len - 4.f, cx - 4.f );
        g.drawHorizontalLine( (int)yy, cx + 4.f, cx + len + 4.f );
    }
    // slot, lit below the cap
    g.setColour( juce::Colours::black );
    g.fillRoundedRectangle( cx - 2.5f, top, 5.f, bottom - top, 2.5f );
    g.setColour( colour.withAlpha( 0.55f ) );
    g.fillRoundedRectangle( cx - 1.5f, pos, 3.f, juce::jmax( 0.f, bottom - pos ), 1.5f );

    // cap
    auto cap = juce::Rectangle<float>( cx - capW / 2, pos - capH / 2, capW, capH );
    g.setColour( juce::Colours::black.withAlpha( 0.45f ) );
    g.fillRoundedRectangle( cap.translated( 0, 2 ), 2.5f );
    g.setGradientFill( juce::ColourGradient( juce::Colour( 0xffd8d6d2 ), cap.getX(), cap.getY(), juce::Colour( 0xff6f6d69 ), cap.getX(), cap.getBottom(), false ) );
    g.fillRoundedRectangle( cap, 2.5f );
    g.setColour( colour );
    g.fillRect( cap.getX() + 2, cap.getCentreY() - 1.f, cap.getWidth() - 4, 2.f );
}

// ---------------------------------------------------------------------------------------------

PentaEditor::PentaEditor( PentaProcessor& p )
    : AudioProcessorEditor( &p ), proc( p ), keyboard( p.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard )
{
    setLookAndFeel( &look );

    // Sounds, grouped by type.
    {
        juce::String lastCat;
        const auto&  list = penta::factoryPresets();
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

    const auto defaults = penta::factoryPresets()[0].values;
    for( int i = 0; i < PentaProcessor::NumParams; ++i )
    {
        auto c   = std::make_unique<Control>();
        c->param = i;
        const auto& info = penta::paramInfo( i );
        if( info.choices )
        {
            c->box = std::make_unique<juce::ComboBox>();
            for( int k = 0; k < info.numChoices(); ++k ) c->box->addItem( info.choice( k ), k + 1 );
            addAndMakeVisible( *c->box );
            c->boxAttachment = std::make_unique<ComboAttachment>( proc.params, PentaProcessor::paramId( i ), *c->box );
        }
        else
        {
            c->knob = std::make_unique<obz::Fader>(); // same finger travel for the full range, however short it is drawn
            addAndMakeVisible( *c->knob ); // first, so the value box picks up this look
            c->knob->setSliderStyle( juce::Slider::LinearVertical );
            c->knob->setSliderSnapsToMousePosition( false ); // drag from where it is, good for fingers
            c->knob->setTextBoxStyle( juce::Slider::TextBoxBelow, true, 64, 14 );
            c->knob->setDoubleClickReturnValue( true, defaults[(size_t)i] );
            c->knobAttachment = std::make_unique<SliderAttachment>( proc.params, PentaProcessor::paramId( i ), *c->knob );
        }
        c->label.setText( shortLabel( i ), juce::dontSendNotification );
        c->label.setJustificationType( juce::Justification::centred );
        c->label.setFont( juce::FontOptions( 12.f, juce::Font::bold ) );
        c->label.setMinimumHorizontalScale( 0.7f );
        c->label.setInterceptsMouseClicks( false, false );
        addAndMakeVisible( c->label );
        controls.push_back( std::move( c ) );
    }

    // The panel, laid out like the classic late-70s two-oscillator polys: oscillators and mixer,
    // then Poly-Mod, filter and LFO, then the two envelopes and voices, then playing and effects.
    rows = {
        { { "OSC A", { penta::AOct, penta::AShape, penta::APw, penta::ASync }, colours::accent },
          { "OSC B", { penta::BOct, penta::BTune, penta::BFine, penta::BShape, penta::BPw, penta::BLow, penta::BKey }, colours::accent },
          { "MIXER", { penta::ALevel, penta::BLevel, penta::Noise }, colours::accent } },
        { { "POLY-MOD", { penta::PmEnv, penta::PmOscB, penta::PmDest }, colours::lilac },
          { "FILTER", { penta::FilterType, penta::Cutoff, penta::Resonance, penta::Drive, penta::FEnvAmount, penta::KeyTrack }, colours::amber },
          { "LFO", { penta::LfoRate, penta::LfoShape, penta::LfoDelay, penta::LfoSync, penta::LfoPitch, penta::LfoPw, penta::LfoFilter }, colours::lilac } },
        { { "FILTER ENV", { penta::FAttack, penta::FDecay, penta::FSustain, penta::FRelease }, colours::amber },
          { "AMP ENV", { penta::AAttack, penta::ADecay, penta::ASustain, penta::ARelease }, colours::amber },
          { "VOICES", { penta::Voices, penta::VoiceMode, penta::Detune, penta::Glide }, colours::lilac },
          { "OUTPUT", { penta::Spread, penta::Volume }, colours::accent } },
        { { "PLAYING", { penta::Velocity, penta::Vintage, penta::WheelMode, penta::WheelDepth, penta::BendRange }, colours::lilac },
          { "CHORUS", { penta::ChorusMode, penta::ChorusDepth }, colours::teal },
          { "TAPE", { penta::Wow, penta::Saturate, penta::Tone, penta::Hiss, penta::Crush }, colours::teal },
          { "SPACE", { penta::SpaceMix, penta::SpaceSize }, colours::teal } },
    };
    for( auto& row : rows )
        for( auto& sec : row )
            for( int p : sec.params )
                if( auto& k = controls[(size_t)p]->knob ) k->getProperties().set( "colour", (juce::int64)sec.colour.getARGB() );

    // Wheels next to the keys.
    for( auto* w : { &bendWheel, &modWheel } )
    {
        w->setSliderStyle( juce::Slider::LinearVertical );
        w->setTextBoxStyle( juce::Slider::NoTextBox, true, 0, 0 );
        w->setRange( 0.0, 1.0 );
        addAndMakeVisible( *w );
    }
    bendWheel.springBack = true;
    bendWheel.setValue( 0.5, juce::dontSendNotification );
    bendWheel.onValueChange = [this] { proc.setScreenBend( juce::jlimit( 0, 16383, juce::roundToInt( bendWheel.getValue() * 16383.0 ) ) ); };
    modWheel.onValueChange  = [this] { proc.setScreenWheel( juce::roundToInt( modWheel.getValue() * 127.0 ) ); };
    for( auto* l : { &bendLabel, &modLabel } )
    {
        l->setFont( juce::FontOptions( 11.f, juce::Font::bold ) );
        l->setJustificationType( juce::Justification::centred );
        l->setColour( juce::Label::textColourId, colours::dim );
        addAndMakeVisible( *l );
    }
    bendLabel.setText( "PITCH", juce::dontSendNotification );
    modLabel.setText( "MOD", juce::dontSendNotification );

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
    learnHint.setColour( juce::Label::textColourId, colours::accent );
    learnHint.setInterceptsMouseClicks( false, false );
    addAndMakeVisible( learnButton );
    addChildComponent( clearButton );
    addChildComponent( resetButton );
    addChildComponent( learnHint );

    keyboard.setAvailableRange( 12, 108 );
    keyboard.setLowestVisibleKey( lowestKey );
    keyboard.setColour( juce::MidiKeyboardComponent::keyDownOverlayColourId, colours::accent );
    keyboard.setColour( juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, colours::accent.withAlpha( 0.3f ) );
    addAndMakeVisible( keyboard );

    programBox.setSelectedId( proc.getCurrentProgram() + 1, juce::dontSendNotification );

    setResizable( true, true );
    setResizeLimits( 700, 520, 1800, 1300 );
    setSize( 1100, 780 );
    startTimerHz( 15 );
}

PentaEditor::~PentaEditor()
{
    proc.setLearnTarget( -1 ); // closing the screen mid-learn must not grab the next control moved
    setLookAndFeel( nullptr );
}

void PentaEditor::setLearnMode( bool on )
{
    learning = on;
    learnButton.setToggleState( on, juce::dontSendNotification );
    proc.setLearnTarget( -1 );

    // While learning, a tap picks a setting instead of moving it.
    for( auto& c : controls ) c->component()->setInterceptsMouseClicks( !on, !on );
    clearButton.setVisible( on );
    resetButton.setVisible( on );
    learnHint.setVisible( on );

    if( on )
        refreshLearnLabels();
    else
        for( auto& c : controls ) c->label.setText( shortLabel( c->param ), juce::dontSendNotification );
    resized();
    repaint();
}

void PentaEditor::refreshLearnLabels()
{
    const int target = proc.getLearnTarget();
    shownTarget      = target;
    shownVersion     = proc.mapVersion.load();

    for( auto& c : controls )
    {
        const int cc = proc.getCC( c->param );
        c->label.setText( c->param == target ? juce::String( "Move..." )
                                             : ( cc >= 0 ? "CC " + juce::String( cc ) : juce::String( "-" ) ),
                          juce::dontSendNotification );
    }
    learnHint.setText( target < 0 ? "Tap a setting, then move a knob, fader or pad on your keyboard."
                                  : "Now move a control for " + shortLabel( target ) + ".",
                       juce::dontSendNotification );
    clearButton.setEnabled( target >= 0 );
    repaint();
}

void PentaEditor::mouseDown( const juce::MouseEvent& e )
{
    if( !learning ) return;
    const auto pos = e.getEventRelativeTo( this ).getPosition();
    for( auto& c : controls )
        if( c->cell.contains( pos ) )
        {
            proc.setLearnTarget( proc.getLearnTarget() == c->param ? -1 : c->param ); // tap again to cancel
            refreshLearnLabels();
            return;
        }
}

void PentaEditor::timerCallback()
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

    if( learning && ( proc.getLearnTarget() != shownTarget || proc.mapVersion.load() != shownVersion ) )
        refreshLearnLabels();
}

void PentaEditor::paint( juce::Graphics& g )
{
    g.fillAll( colours::bg );

    // wooden end cheeks
    auto drawWood = [&]( juce::Rectangle<int> r ) {
        g.setGradientFill( juce::ColourGradient( colours::wood.brighter( 0.25f ), (float)r.getX(), 0.f, colours::wood.darker( 0.5f ),
                                                 (float)r.getRight(), 0.f, false ) );
        g.fillRect( r );
        g.setColour( juce::Colours::white.withAlpha( 0.05f ) );
        for( int y = r.getY() + 3; y < r.getBottom(); y += 3 ) g.drawHorizontalLine( y, (float)r.getX(), (float)r.getRight() );
    };
    drawWood( getLocalBounds().removeFromLeft( 12 ) );
    drawWood( getLocalBounds().removeFromRight( 12 ) );

    auto top = getLocalBounds().reduced( 12, 0 ).removeFromTop( 46 ).reduced( 14, 0 );
    g.setColour( colours::text );
    g.setFont( juce::FontOptions( 21.f, juce::Font::bold ) );
    g.drawText( "OpenBeatz", top, juce::Justification::centredLeft );
    g.setColour( colours::accent );
    g.setFont( juce::FontOptions( 15.f, juce::Font::bold ) );
    g.drawText( "PENTA", top.withTrimmedLeft( 112 ), juce::Justification::centredLeft );
    g.setColour( colours::dim );
    g.setFont( juce::FontOptions( 11.f ) );
    g.drawText( juce::String( "v" ) + penta::kVersion, top.withTrimmedLeft( 166 ), juce::Justification::centredLeft );

    for( const auto& row : rows )
        for( const auto& s : row )
        {
            auto b = s.bounds.toFloat();
            g.setColour( colours::panel );
            g.fillRoundedRectangle( b, 6.f );
            g.setColour( colours::line );
            g.drawRoundedRectangle( b.reduced( 0.5f ), 6.f, 1.f );
            g.setColour( s.colour.withAlpha( 0.8f ) );
            g.fillRect( b.reduced( 6.f, 0.f ).withHeight( 2.f ).translated( 0.f, 1.f ) );
            g.setColour( s.colour.withAlpha( 0.95f ) );
            g.setFont( juce::FontOptions( 10.5f, juce::Font::bold ) );
            g.drawText( s.title, s.bounds.withHeight( 15 ).translated( 0, 2 ), juce::Justification::centred );
        }

    if( learning )
    {
        const int target = proc.getLearnTarget();
        for( auto& c : controls )
        {
            g.setColour( colours::accent.withAlpha( c->param == target ? 0.9f : 0.25f ) );
            g.drawRoundedRectangle( c->cell.toFloat().reduced( 1.f ), 6.f, c->param == target ? 2.5f : 1.f );
        }
    }
}

void PentaEditor::resized()
{
    auto area = getLocalBounds().reduced( 12, 0 ); // inside the wood
    auto top  = area.removeFromTop( 46 ).reduced( 14, 9 );
    top.removeFromLeft( 200 );
    learnButton.setBounds( top.removeFromRight( 100 ) );
    top.removeFromRight( 10 );
    octUp.setBounds( top.removeFromRight( 54 ) );
    top.removeFromRight( 4 );
    octDown.setBounds( top.removeFromRight( 54 ) );
    top.removeFromRight( 12 );
    programBox.setBounds( top.withSizeKeepingCentre( juce::jmin( 340, top.getWidth() ), top.getHeight() ) );

    if( learning )
    {
        auto row = area.removeFromTop( 26 ).reduced( 14, 1 );
        resetButton.setBounds( row.removeFromRight( 84 ) );
        row.removeFromRight( 6 );
        clearButton.setBounds( row.removeFromRight( 64 ) );
        learnHint.setBounds( row );
    }

    // keys with the two wheels on the left
    auto keys   = area.removeFromBottom( juce::jmax( 80, area.getHeight() / 6 ) );
    auto wheels = keys.removeFromLeft( 92 ).reduced( 10, 6 );
    auto wl     = wheels.removeFromBottom( 14 );
    bendLabel.setBounds( wl.removeFromLeft( wheels.getWidth() / 2 ) );
    modLabel.setBounds( wl );
    bendWheel.setBounds( wheels.removeFromLeft( wheels.getWidth() / 2 ).reduced( 4, 0 ) );
    modWheel.setBounds( wheels.reduced( 4, 0 ) );
    keyboard.setBounds( keys.withTrimmedRight( 4 ) );
    keyboard.setKeyWidth( juce::jmax( 16.f, (float)keyboard.getWidth() / 29.f ) );
    keyboard.setLowestVisibleKey( lowestKey );

    // the panel: three rows of sections, each section as wide as the settings it holds
    auto      panel = area.reduced( 10, 6 );
    const int rowH  = panel.getHeight() / (int)rows.size();
    for( auto& row : rows )
    {
        auto r     = panel.removeFromTop( rowH ).reduced( 0, 3 );
        int  cells = 0;
        for( auto& s : row ) cells += (int)s.params.size();
        const int   gap   = 6;
        const float cellW = (float)( r.getWidth() - gap * ( (int)row.size() - 1 ) ) / (float)cells;
        float       x     = (float)r.getX();
        for( auto& s : row )
        {
            const float w = cellW * (float)s.params.size();
            s.bounds      = juce::Rectangle<int>( juce::roundToInt( x ), r.getY(), juce::roundToInt( w ), r.getHeight() );
            x += w + gap;

            auto inner = s.bounds.withTrimmedTop( 16 ).reduced( 2, 2 );
            for( size_t k = 0; k < s.params.size(); ++k )
            {
                auto& c    = *controls[(size_t)s.params[k]];
                auto  cell = juce::Rectangle<int>( inner.getX() + juce::roundToInt( cellW * (float)k ), inner.getY(),
                                                   juce::roundToInt( cellW ), inner.getHeight() );
                c.cell = cell;
                c.label.setBounds( cell.removeFromTop( 15 ) );
                if( c.knob )
                    c.knob->setBounds( cell.reduced( 1 ) );
                else
                    c.box->setBounds( cell.withSizeKeepingCentre( cell.getWidth() - 4, juce::jmin( 28, cell.getHeight() ) ) );
            }
        }
    }
}
