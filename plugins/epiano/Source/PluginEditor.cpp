// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginEditor.h"

namespace ep = openbeat::epiano;

namespace colours
{
    const juce::Colour bg{ 0xff1b1714 };     // dark walnut
    const juce::Colour panel{ 0xff2a231e };
    const juce::Colour text{ 0xfff1e6d6 };   // warm ivory
    const juce::Colour dim{ 0xffa8988a };
    const juce::Colour accent{ 0xffe0a458 }; // amber
}

EPianoLook::EPianoLook()
{
    setColour( juce::Slider::textBoxTextColourId, colours::dim );
    setColour( juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack );
    setColour( juce::Label::outlineColourId, juce::Colours::transparentBlack );
    setColour( juce::TextEditor::outlineColourId, juce::Colours::transparentBlack );
    setColour( juce::ComboBox::backgroundColourId, colours::panel );
    setColour( juce::ComboBox::textColourId, colours::text );
    setColour( juce::ComboBox::outlineColourId, colours::accent.withAlpha( 0.5f ) );
    setColour( juce::ComboBox::arrowColourId, colours::accent );
    setColour( juce::PopupMenu::backgroundColourId, colours::panel );
    setColour( juce::PopupMenu::textColourId, colours::text );
    setColour( juce::PopupMenu::highlightedBackgroundColourId, colours::accent );
    setColour( juce::PopupMenu::highlightedTextColourId, colours::bg );
    setColour( juce::Label::textColourId, colours::text );
    setColour( juce::TextButton::buttonColourId, colours::panel );
    setColour( juce::TextButton::buttonOnColourId, colours::accent );
    setColour( juce::TextButton::textColourOffId, colours::text );
    setColour( juce::TextButton::textColourOnId, colours::bg );
}

void EPianoLook::drawRotarySlider( juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& )
{
    const auto  bounds = juce::Rectangle<int>( x, y, w, h ).toFloat().reduced( 4.f );
    const float radius = juce::jmin( bounds.getWidth(), bounds.getHeight() ) / 2.f;
    const auto  centre = bounds.getCentre();
    const float angle  = start + pos * ( end - start );
    const float track  = juce::jmax( 3.f, radius * 0.12f );

    juce::Path bgArc, valArc;
    bgArc.addCentredArc( centre.x, centre.y, radius - track, radius - track, 0.f, start, end, true );
    valArc.addCentredArc( centre.x, centre.y, radius - track, radius - track, 0.f, start, angle, true );
    g.setColour( colours::panel.brighter( 0.15f ) );
    g.strokePath( bgArc, juce::PathStrokeType( track, juce::PathStrokeType::curved, juce::PathStrokeType::rounded ) );
    g.setColour( colours::accent );
    g.strokePath( valArc, juce::PathStrokeType( track, juce::PathStrokeType::curved, juce::PathStrokeType::rounded ) );

    const float knobR = radius - track * 2.2f;
    g.setColour( colours::panel.brighter( 0.05f ) );
    g.fillEllipse( centre.x - knobR, centre.y - knobR, knobR * 2, knobR * 2 );

    juce::Path pointer;
    pointer.addRoundedRectangle( -1.5f, -knobR, 3.f, knobR * 0.55f, 1.5f );
    g.setColour( colours::text );
    g.fillPath( pointer, juce::AffineTransform::rotation( angle ).translated( centre ) );
}

EPianoEditor::EPianoEditor( EPianoProcessor& p )
    : AudioProcessorEditor( &p ), proc( p ), keyboard( p.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard )
{
    setLookAndFeel( &look );

    for( int i = 0; i < proc.getNumPrograms(); ++i )
        presetBox.addItem( proc.getProgramName( i ), i + 1 );
    presetBox.setSelectedId( proc.getCurrentProgram() + 1, juce::dontSendNotification );
    presetBox.onChange = [this] {
        if( presetBox.getSelectedId() > 0 ) proc.setCurrentProgram( presetBox.getSelectedId() - 1 );
    };
    addAndMakeVisible( presetBox );

    for( int m = 0; m < ep::NumModels; ++m ) modelBox.addItem( ep::modelName( m ), m + 1 );
    modelAttachment = std::make_unique<ComboAttachment>( proc.params, EPianoProcessor::paramId( ep::Model ), modelBox );
    addAndMakeVisible( modelBox );

    // Knob order on screen: the EQ sits right after Filter, then everything else in engine order.
    std::vector<int> order{ ep::Tone, ep::Bass, ep::Mid, ep::Treble };
    for( int i = 0; i < ep::NumParams; ++i )
        if( i != ep::Model && std::find( order.begin(), order.end(), i ) == order.end() ) order.push_back( i );

    for( const int i : order )
    {
        auto k = std::make_unique<Knob>();
        k->param = i;
        k->slider.setSliderStyle( juce::Slider::RotaryVerticalDrag );
        k->slider.setTextBoxStyle( juce::Slider::TextBoxBelow, true, 48, 16 );
        k->slider.setDoubleClickReturnValue( true, ep::factoryPresets()[0].values[(size_t)i] );
        k->attachment = std::make_unique<SliderAttachment>( proc.params, EPianoProcessor::paramId( i ), k->slider );
        k->label.setText( ep::paramLabel( i ), juce::dontSendNotification );
        k->label.setJustificationType( juce::Justification::centred );
        k->label.setFont( juce::FontOptions( 13.f, juce::Font::bold ) );
        k->label.setInterceptsMouseClicks( false, false );
        addAndMakeVisible( k->slider );
        addAndMakeVisible( k->label );
        knobs.push_back( std::move( k ) );
    }

    keyboard.setAvailableRange( 36, 96 );
    keyboard.setLowestVisibleKey( 48 );
    keyboard.setColour( juce::MidiKeyboardComponent::keyDownOverlayColourId, colours::accent );
    keyboard.setColour( juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, colours::accent.withAlpha( 0.3f ) );
    addAndMakeVisible( keyboard );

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

    setResizable( true, true );
    setResizeLimits( 480, 320, 1600, 1000 );
    setSize( 860, 440 );
    startTimerHz( 10 );
}

EPianoEditor::~EPianoEditor()
{
    proc.setLearnTarget( -1 ); // closing the screen mid-learn must not grab the next control moved
    setLookAndFeel( nullptr );
}

void EPianoEditor::timerCallback()
{
    const int changed = proc.presetChangedTo.exchange( -1 );
    if( changed >= 0 ) presetBox.setSelectedId( changed + 1, juce::dontSendNotification );

    if( learning && ( proc.getLearnTarget() != shownTarget || proc.mapVersion.load() != shownVersion ) )
        refreshLearnLabels();
}

void EPianoEditor::setLearnMode( bool On )
{
    learning = On;
    learnButton.setToggleState( On, juce::dontSendNotification );
    proc.setLearnTarget( -1 );

    // While learning, a tap picks a setting instead of moving it.
    for( auto& k : knobs ) k->slider.setInterceptsMouseClicks( !On, !On );
    modelBox.setInterceptsMouseClicks( !On, !On );
    clearButton.setVisible( On );
    resetButton.setVisible( On );
    learnHint.setVisible( On );

    if( On )
        refreshLearnLabels();
    else
        for( auto& k : knobs ) k->label.setText( ep::paramLabel( k->param ), juce::dontSendNotification );
    resized();
    repaint();
}

void EPianoEditor::refreshLearnLabels()
{
    const int target = proc.getLearnTarget();
    shownTarget      = target;
    shownVersion     = proc.mapVersion.load();

    auto ccText = [this]( int Id ) {
        const int cc = proc.getCC( Id );
        return cc >= 0 ? "CC " + juce::String( cc ) : juce::String( "none" );
    };
    for( auto& k : knobs )
        k->label.setText( k->param == target ? juce::String( "Move a control..." ) : juce::String( ep::paramLabel( k->param ) ) + "  " + ccText( k->param ),
                          juce::dontSendNotification );

    juce::String hint = target < 0 ? "Tap a setting, then move a knob, fader or pad on your keyboard."
                                   : "Now move a control for " + juce::String( ep::paramLabel( target ) ) + ".";
    hint << "   Model: " << ( target == ep::Model ? "learning..." : ccText( ep::Model ) );
    learnHint.setText( hint, juce::dontSendNotification );
    clearButton.setEnabled( target >= 0 );
    repaint();
}

void EPianoEditor::mouseDown( const juce::MouseEvent& e )
{
    if( !learning ) return;
    const auto pos = e.getEventRelativeTo( this ).getPosition();
    int        hit = -1;
    for( auto& k : knobs )
        if( k->cell.contains( pos ) ) hit = k->param;
    if( modelBox.getBounds().contains( pos ) ) hit = ep::Model;
    if( hit < 0 ) return;
    proc.setLearnTarget( proc.getLearnTarget() == hit ? -1 : hit ); // tap again to cancel
    refreshLearnLabels();
}

void EPianoEditor::paint( juce::Graphics& g )
{
    g.fillAll( colours::bg );
    auto top = getLocalBounds().removeFromTop( 48 ).reduced( 16, 0 );
    g.setColour( colours::text );
    g.setFont( juce::FontOptions( 22.f, juce::Font::bold ) );
    g.drawText( "OpenBeatz", top, juce::Justification::centredLeft );
    g.setColour( colours::accent );
    g.setFont( juce::FontOptions( 15.f ) );
    g.drawText( "ELECTRIC PIANO", top.withTrimmedLeft( 118 ), juce::Justification::centredLeft );
    g.setColour( colours::dim );
    g.setFont( juce::FontOptions( 13.f ) );
    g.drawText( "v" OBZ_VERSION, top.withTrimmedLeft( 244 ), juce::Justification::centredLeft );

    if( learning )
    {
        const int target = proc.getLearnTarget();
        for( auto& k : knobs )
        {
            g.setColour( colours::accent.withAlpha( k->param == target ? 0.9f : 0.25f ) );
            g.drawRoundedRectangle( k->cell.toFloat().reduced( 1.f ), 8.f, k->param == target ? 2.5f : 1.f );
        }
        g.setColour( colours::accent.withAlpha( target == ep::Model ? 0.9f : 0.25f ) );
        g.drawRoundedRectangle( modelBox.getBounds().toFloat().expanded( 3.f ), 6.f, target == ep::Model ? 2.5f : 1.f );
    }
}

void EPianoEditor::resized()
{
    auto area = getLocalBounds();
    auto top  = area.removeFromTop( 48 ).reduced( 16, 10 );
    presetBox.setBounds( top.removeFromRight( juce::jmin( 200, top.getWidth() / 3 ) ) );
    top.removeFromRight( 8 );
    modelBox.setBounds( top.removeFromRight( 90 ) );
    top.removeFromRight( 8 );
    learnButton.setBounds( top.removeFromRight( 96 ) );

    if( learning )
    {
        auto row = area.removeFromTop( 30 ).reduced( 16, 2 );
        resetButton.setBounds( row.removeFromRight( 84 ) );
        row.removeFromRight( 6 );
        clearButton.setBounds( row.removeFromRight( 64 ) );
        learnHint.setBounds( row );
    }

    keyboard.setBounds( area.removeFromBottom( juce::jmax( 70, area.getHeight() / 4 ) ) );
    keyboard.setKeyWidth( juce::jmax( 16.f, (float)keyboard.getWidth() / 36.f * 1.0f ) );

    // Knobs: two rows.
    auto       grid = area.reduced( 12, 8 );
    const int  rows = 2, cols = ( (int)knobs.size() + rows - 1 ) / rows;
    const int  cw = grid.getWidth() / cols, rh = grid.getHeight() / rows;
    for( size_t i = 0; i < knobs.size(); ++i )
    {
        auto cell = juce::Rectangle<int>( grid.getX() + (int)( i % cols ) * cw, grid.getY() + (int)( i / cols ) * rh, cw, rh ).reduced( 4 );
        knobs[i]->cell = cell;
        knobs[i]->label.setBounds( cell.removeFromTop( 18 ) );
        knobs[i]->slider.setBounds( cell );
    }
}
