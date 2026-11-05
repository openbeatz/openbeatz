// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginEditor.h"

namespace fm = openbeat::fm;

namespace colours
{
    const juce::Colour bg{ 0xff12141c };      // midnight
    const juce::Colour panel{ 0xff1d2130 };
    const juce::Colour screen{ 0xff0b1612 };  // dark green-black LCD
    const juce::Colour text{ 0xffe8ecf4 };
    const juce::Colour dim{ 0xff8a93a8 };
    const juce::Colour accent{ 0xff4fd1c5 };  // teal (modulators, knobs)
    const juce::Colour carrier{ 0xffff7aa2 }; // pink (operators you hear)
}

FMLook::FMLook()
{
    setColour( juce::Slider::textBoxTextColourId, colours::dim );
    setColour( juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack );
    setColour( juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack );
    setColour( juce::TextEditor::outlineColourId, juce::Colours::transparentBlack );
    setColour( juce::ComboBox::backgroundColourId, colours::panel );
    setColour( juce::ComboBox::textColourId, colours::text );
    setColour( juce::ComboBox::outlineColourId, colours::accent.withAlpha( 0.5f ) );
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

void FMLook::drawRotarySlider( juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& )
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

// ---------------------------------------------------------------------------------------------

void PatchDisplay::setPatch( const fm::Patch& p, const juce::String& t, const juce::String& s )
{
    patch  = p;
    title  = t;
    source = s;
    repaint();
}

void PatchDisplay::paint( juce::Graphics& g )
{
    auto area = getLocalBounds().toFloat();
    g.setColour( colours::screen );
    g.fillRoundedRectangle( area, 8.f );
    g.setColour( colours::accent.withAlpha( 0.25f ) );
    g.drawRoundedRectangle( area.reduced( 0.5f ), 8.f, 1.f );

    auto inner = getLocalBounds().reduced( 12, 8 );
    auto text  = inner.removeFromLeft( juce::jmax( 160, inner.getWidth() / 2 ) );

    g.setColour( colours::accent );
    g.setFont( juce::FontOptions( 12.f ) );
    g.drawText( source, text.removeFromTop( 16 ), juce::Justification::centredLeft );
    g.setColour( colours::text );
    g.setFont( juce::FontOptions( juce::jlimit( 16.f, 30.f, (float)text.getHeight() * 0.36f ), juce::Font::bold ) );
    g.drawFittedText( title, text.removeFromTop( text.getHeight() * 2 / 3 ), juce::Justification::centredLeft, 2 );
    g.setColour( colours::dim );
    g.setFont( juce::FontOptions( 13.f ) );
    g.drawText( "ALGORITHM " + juce::String( patch.algorithm + 1 ) + "   FEEDBACK " + juce::String( patch.feedback ),
                text, juce::Justification::centredLeft );

    // --- algorithm drawing ---
    const auto& alg = fm::algorithm( patch.algorithm );

    // Each modulator hangs under the lowest-numbered operator it feeds.
    int parent[fm::kNumOps], depth[fm::kNumOps];
    for( int i = 0; i < fm::kNumOps; ++i ) { parent[i] = -1; depth[i] = 0; }
    for( int t = 0; t < fm::kNumOps; ++t )
        for( int m = 0; m < fm::kNumOps; ++m )
            if( ( alg.modulators[t] >> m ) & 1 && parent[m] < 0 ) parent[m] = t;
    for( int i = 0; i < fm::kNumOps; ++i ) // targets always have lower numbers, so one pass works
        if( parent[i] >= 0 ) depth[i] = depth[parent[i]] + 1;
    // Some operators feed several others (e.g. one op into three): put them above the deepest.
    for( int m = fm::kNumOps - 1; m >= 0; --m )
        for( int t = 0; t < fm::kNumOps; ++t )
            if( ( alg.modulators[t] >> m ) & 1 ) depth[m] = juce::jmax( depth[m], depth[t] + 1 );

    float width[fm::kNumOps];
    for( int i = fm::kNumOps - 1; i >= 0; --i )
    {
        float w = 0;
        for( int c = i + 1; c < fm::kNumOps; ++c ) if( parent[c] == i ) w += width[c];
        width[i] = juce::jmax( 1.f, w );
    }
    float xpos[fm::kNumOps];
    std::function<void( int, float )> place = [&]( int i, float left ) {
        xpos[i] = left + width[i] * 0.5f;
        float l = left;
        for( int c = i + 1; c < fm::kNumOps; ++c )
            if( parent[c] == i ) { place( c, l ); l += width[c]; }
    };
    float total = 0;
    for( int i = 0; i < fm::kNumOps; ++i ) if( parent[i] < 0 ) { place( i, total ); total += width[i]; }
    int maxDepth = 0;
    for( int d : depth ) maxDepth = juce::jmax( maxDepth, d );

    auto  diagram = inner.toFloat().reduced( 6.f, 2.f );
    const float cellW = diagram.getWidth() / juce::jmax( 1.f, total );
    const float cellH = diagram.getHeight() / (float)( maxDepth + 1 );
    const float box   = juce::jmin( 26.f, cellW * 0.6f, cellH * 0.62f );
    auto centreOf = [&]( int i ) {
        return juce::Point<float>( diagram.getX() + xpos[i] * cellW, diagram.getBottom() - ( depth[i] + 0.5f ) * cellH );
    };

    g.setColour( colours::dim );
    for( int t = 0; t < fm::kNumOps; ++t )
        for( int m = 0; m < fm::kNumOps; ++m )
            if( ( alg.modulators[t] >> m ) & 1 )
            {
                const auto a = centreOf( m ), b = centreOf( t );
                g.drawLine( a.x, a.y + box * 0.5f, b.x, b.y - box * 0.5f, 1.5f );
            }

    // Feedback loop: a little hook on the right of the operator it goes into.
    {
        const auto to = centreOf( alg.fbTo ), from = centreOf( alg.fbFrom );
        const float r = box * 0.5f;
        juce::Path p;
        p.startNewSubPath( from.x + r, from.y + r * 0.4f );
        p.lineTo( juce::jmax( from.x, to.x ) + r + 7.f, from.y + r * 0.4f );
        p.lineTo( juce::jmax( from.x, to.x ) + r + 7.f, to.y - r - 5.f );
        p.lineTo( to.x, to.y - r - 5.f );
        p.lineTo( to.x, to.y - r );
        g.setColour( patch.feedback > 0 ? colours::accent : colours::dim.withAlpha( 0.5f ) );
        g.strokePath( p, juce::PathStrokeType( 1.3f ) );
    }

    for( int i = 0; i < fm::kNumOps; ++i )
    {
        const auto c       = centreOf( i );
        const bool isCarr  = ( alg.carriers >> i ) & 1;
        const bool silent  = patch.op[i].outputLevel == 0;
        const auto colour  = isCarr ? colours::carrier : colours::accent;
        auto       r       = juce::Rectangle<float>( box, box ).withCentre( c );
        g.setColour( colours::screen );
        g.fillRoundedRectangle( r, 4.f );
        g.setColour( silent ? colour.withAlpha( 0.3f ) : colour );
        g.drawRoundedRectangle( r, 4.f, 1.6f );
        g.setFont( juce::FontOptions( box * 0.55f, juce::Font::bold ) );
        g.drawText( juce::String( i + 1 ), r, juce::Justification::centred );
    }
    // Carriers go to the output: a line along the bottom.
    g.setColour( colours::carrier.withAlpha( 0.6f ) );
    float lx = 1e9f, rx = -1e9f;
    for( int i = 0; i < fm::kNumOps; ++i )
        if( ( alg.carriers >> i ) & 1 ) { lx = juce::jmin( lx, centreOf( i ).x ); rx = juce::jmax( rx, centreOf( i ).x ); }
    const float by = diagram.getBottom() - cellH * 0.5f + box * 0.5f + 4.f;
    for( int i = 0; i < fm::kNumOps; ++i )
        if( ( alg.carriers >> i ) & 1 ) g.drawLine( centreOf( i ).x, by - 4.f, centreOf( i ).x, by, 1.5f );
    g.drawLine( lx, by, rx, by, 1.5f );
}

// ---------------------------------------------------------------------------------------------

FMEditor::FMEditor( FMProcessor& p )
    : AudioProcessorEditor( &p ), proc( p ), keyboard( p.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard )
{
    setLookAndFeel( &look );

    programBox.onChange = [this] {
        if( programBox.getSelectedId() > 0 && programBox.getSelectedId() - 1 != proc.getCurrentProgram() )
            proc.setCurrentProgram( programBox.getSelectedId() - 1 );
    };
    addAndMakeVisible( programBox );

    // Playing options: voice mode, pitch bend range, what the mod wheel does.
    for( int m = 0; m < fm::NumVoiceModes; ++m ) modeBox.addItem( fm::voiceModeName( m ), m + 1 );
    for( int b = 0; b < fm::kNumBendRanges; ++b ) bendBox.addItem( "+/- " + juce::String( fm::kBendRanges[b] ), b + 1 );
    for( int w = 0; w < fm::NumWheelModes; ++w ) wheelBox.addItem( fm::wheelModeName( w ), w + 1 );
    modeAttachment  = std::make_unique<ComboAttachment>( proc.params, FMProcessor::voiceModeId, modeBox );
    bendAttachment  = std::make_unique<ComboAttachment>( proc.params, FMProcessor::bendRangeId, bendBox );
    wheelAttachment = std::make_unique<ComboAttachment>( proc.params, FMProcessor::wheelModeId, wheelBox );
    for( auto* l : { &modeLabel, &bendLabel, &wheelLabel } )
    {
        l->setFont( juce::FontOptions( 13.f, juce::Font::bold ) );
        l->setJustificationType( juce::Justification::centredRight );
        l->setInterceptsMouseClicks( false, false );
        addAndMakeVisible( *l );
    }
    modeLabel.setText( "Voice", juce::dontSendNotification );
    bendLabel.setText( "Bend", juce::dontSendNotification );
    wheelLabel.setText( "Mod wheel", juce::dontSendNotification );
    addAndMakeVisible( modeBox );
    addAndMakeVisible( bendBox );
    addAndMakeVisible( wheelBox );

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

    loadButton.onClick = [this] { loadFile(); };
    saveButton.onClick = [this] { saveFile(); };
    addAndMakeVisible( loadButton );
    addAndMakeVisible( saveButton );
    addAndMakeVisible( display );

    const auto neutral = fm::neutralMacros();
    for( int i = 0; i < fm::NumMacros; ++i )
    {
        auto k = std::make_unique<Knob>();
        k->param = i;
        addAndMakeVisible( k->slider ); // first, so the value box picks up this look
        addAndMakeVisible( k->label );
        k->slider.setSliderStyle( juce::Slider::RotaryVerticalDrag );
        k->slider.setTextBoxStyle( juce::Slider::TextBoxBelow, true, 48, 16 );
        k->slider.setDoubleClickReturnValue( true, neutral[(size_t)i] );
        k->attachment = std::make_unique<SliderAttachment>( proc.params, FMProcessor::paramId( i ), k->slider );
        k->label.setText( fm::macroLabel( i ), juce::dontSendNotification );
        k->label.setJustificationType( juce::Justification::centred );
        k->label.setFont( juce::FontOptions( 13.f, juce::Font::bold ) );
        k->label.setInterceptsMouseClicks( false, false );
        knobs.push_back( std::move( k ) );
    }

    keyboard.setAvailableRange( 24, 108 );
    keyboard.setLowestVisibleKey( 48 );
    keyboard.setColour( juce::MidiKeyboardComponent::keyDownOverlayColourId, colours::accent );
    keyboard.setColour( juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, colours::accent.withAlpha( 0.3f ) );
    addAndMakeVisible( keyboard );

    refreshPrograms();
    refreshDisplay();

    setResizable( true, true );
    setResizeLimits( 560, 420, 1600, 1100 );
    setSize( 860, 580 );
    startTimerHz( 10 );
}

FMEditor::~FMEditor()
{
    proc.setLearnTarget( -1 ); // closing the screen mid-learn must not grab the next control moved
    setLookAndFeel( nullptr );
}

juce::Component* FMEditor::learnableFor( int param )
{
    if( param == FMProcessor::VoiceModeParam ) return &modeBox;
    if( param == FMProcessor::BendRangeParam ) return &bendBox;
    if( param == FMProcessor::WheelModeParam ) return &wheelBox;
    return nullptr;
}

void FMEditor::setLearnMode( bool on )
{
    learning = on;
    learnButton.setToggleState( on, juce::dontSendNotification );
    proc.setLearnTarget( -1 );

    // While learning, a tap picks a setting instead of moving it.
    for( auto& k : knobs ) k->slider.setInterceptsMouseClicks( !on, !on );
    for( auto* c : { &modeBox, &bendBox, &wheelBox } ) c->setInterceptsMouseClicks( !on, !on );
    clearButton.setVisible( on );
    resetButton.setVisible( on );
    learnHint.setVisible( on );

    if( on )
        refreshLearnLabels();
    else
    {
        for( auto& k : knobs ) k->label.setText( FMProcessor::paramLabel( k->param ), juce::dontSendNotification );
        modeLabel.setText( "Voice", juce::dontSendNotification );
        bendLabel.setText( "Bend", juce::dontSendNotification );
        wheelLabel.setText( "Mod wheel", juce::dontSendNotification );
    }
    resized();
    repaint();
}

void FMEditor::refreshLearnLabels()
{
    const int target = proc.getLearnTarget();
    shownTarget      = target;
    shownVersion     = proc.mapVersion.load();

    auto ccText = [this]( int i ) {
        const int cc = proc.getCC( i );
        return cc >= 0 ? "CC " + juce::String( cc ) : juce::String( "none" );
    };
    auto text = [&]( int i, const juce::String& name ) {
        return i == target ? juce::String( "Move..." ) : name + "  " + ccText( i );
    };
    for( auto& k : knobs ) k->label.setText( text( k->param, FMProcessor::paramLabel( k->param ) ), juce::dontSendNotification );
    modeLabel.setText( text( FMProcessor::VoiceModeParam, "Voice" ), juce::dontSendNotification );
    bendLabel.setText( text( FMProcessor::BendRangeParam, "Bend" ), juce::dontSendNotification );
    wheelLabel.setText( text( FMProcessor::WheelModeParam, "Wheel" ), juce::dontSendNotification );

    learnHint.setText( target < 0 ? "Tap a setting, then move a knob, fader or pad on your keyboard."
                                  : "Now move a control for " + FMProcessor::paramLabel( target ) + ".",
                       juce::dontSendNotification );
    clearButton.setEnabled( target >= 0 );
    repaint();
}

void FMEditor::mouseDown( const juce::MouseEvent& e )
{
    if( !learning ) return;
    const auto pos = e.getEventRelativeTo( this ).getPosition();
    int        hit = -1;
    for( auto& k : knobs )
        if( k->cell.contains( pos ) ) hit = k->param;
    for( int i = FMProcessor::VoiceModeParam; i < FMProcessor::NumParams; ++i )
        if( learnableFor( i )->getBounds().expanded( 4 ).contains( pos ) ) hit = i;
    if( hit < 0 ) return;
    proc.setLearnTarget( proc.getLearnTarget() == hit ? -1 : hit ); // tap again to cancel
    refreshLearnLabels();
}

void FMEditor::refreshPrograms()
{
    programBox.clear( juce::dontSendNotification );
    const int nf = proc.numFactoryPrograms(), total = proc.getNumPrograms();
    programBox.addSectionHeading( "OpenBeatz sounds" );
    for( int i = 0; i < nf; ++i ) programBox.addItem( proc.getProgramName( i ), i + 1 );
    if( total > nf )
    {
        programBox.addSeparator();
        programBox.addSectionHeading( proc.getBankName().isNotEmpty() ? proc.getBankName() : juce::String( "Loaded bank" ) );
        for( int i = nf; i < total; ++i ) programBox.addItem( juce::String( i - nf + 1 ).paddedLeft( '0', 2 ) + "  " + proc.getProgramName( i ), i + 1 );
    }
    programBox.setSelectedId( proc.getCurrentProgram() + 1, juce::dontSendNotification );
}

void FMEditor::refreshDisplay()
{
    const int  prog    = proc.getCurrentProgram();
    const bool factory = prog < proc.numFactoryPrograms();
    juce::String src   = factory ? juce::String( "OPENBEATZ SOUND" ) : proc.getBankName().toUpperCase();
    if( status.isNotEmpty() ) src = status;
    display.setPatch( proc.currentPatch(), proc.getProgramName( prog ), src );
}

void FMEditor::timerCallback()
{
    bool changed = false;
    if( proc.programListChanged.exchange( false ) ) { refreshPrograms(); changed = true; }
    const int pc = proc.programChanged.load();
    if( pc != seenProgramChange )
    {
        seenProgramChange = pc;
        programBox.setSelectedId( proc.getCurrentProgram() + 1, juce::dontSendNotification );
        changed = true;
    }
    if( changed ) refreshDisplay();

    if( learning && ( proc.getLearnTarget() != shownTarget || proc.mapVersion.load() != shownVersion ) )
        refreshLearnLabels();
}

void FMEditor::loadFile()
{
#if JUCE_IOS
    const juce::String patterns; // iOS: show all files (.syx has no system file type)
#else
    const juce::String patterns = "*.syx;*.SYX";
#endif
    chooser = std::make_unique<juce::FileChooser>( "Choose a 6-operator FM .syx patch bank", juce::File(), patterns );
    chooser->launchAsync( juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this]( const juce::FileChooser& fc ) {
                              const auto url = fc.getURLResult();
                              if( url.isEmpty() ) return;
                              juce::MemoryBlock data;
                              if( auto in = url.createInputStream( juce::URL::InputStreamOptions( juce::URL::ParameterHandling::inAddress ) ) )
                                  in->readIntoMemoryBlock( data );
                              else if( url.isLocalFile() )
                                  url.getLocalFile().loadFileAsData( data );

                              const auto name = juce::URL::removeEscapeChars( url.getFileName() ).upToLastOccurrenceOf( ".", false, false );
                              const int  n    = data.getSize() > 0 ? proc.loadBank( data.getData(), data.getSize(), name ) : 0;
                              status = n > 0 ? juce::String() : juce::String( "THAT FILE HAS NO FM PATCHES" );
                              refreshPrograms();
                              refreshDisplay();
                          } );
}

void FMEditor::saveFile()
{
    const auto bytes = proc.bankAsSysex();
    auto name        = proc.getBankName().isNotEmpty() ? proc.getBankName() : juce::String( "OpenBeatz FM" );
    auto temp        = juce::File::getSpecialLocation( juce::File::tempDirectory ).getChildFile( name + ".syx" );
    temp.replaceWithData( bytes.data(), bytes.size() );

    chooser = std::make_unique<juce::FileChooser>( "Save the bank as a .syx file", temp, "*.syx" );
    chooser->launchAsync( juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, temp]( const juce::FileChooser& fc ) {
                              const auto url = fc.getURLResult();
                              if( url.isEmpty() ) return;
#if ! JUCE_IOS // on iOS the chooser already exported the file
                              if( url.isLocalFile() ) temp.copyFileTo( url.getLocalFile() );
#endif
                              status = "BANK SAVED";
                              refreshDisplay();
                              status = {};
                          } );
}

void FMEditor::paint( juce::Graphics& g )
{
    g.fillAll( colours::bg );
    auto top = getLocalBounds().removeFromTop( 48 ).reduced( 16, 0 );
    g.setColour( colours::text );
    g.setFont( juce::FontOptions( 22.f, juce::Font::bold ) );
    g.drawText( "OpenBeatz", top, juce::Justification::centredLeft );
    g.setColour( colours::accent );
    g.setFont( juce::FontOptions( 15.f ) );
    g.drawText( "FM", top.withTrimmedLeft( 118 ), juce::Justification::centredLeft );

    if( learning )
    {
        const int target = proc.getLearnTarget();
        for( auto& k : knobs )
        {
            g.setColour( colours::accent.withAlpha( k->param == target ? 0.9f : 0.25f ) );
            g.drawRoundedRectangle( k->cell.toFloat().reduced( 1.f ), 8.f, k->param == target ? 2.5f : 1.f );
        }
        for( int i = FMProcessor::VoiceModeParam; i < FMProcessor::NumParams; ++i )
        {
            g.setColour( colours::accent.withAlpha( i == target ? 0.9f : 0.25f ) );
            g.drawRoundedRectangle( learnableFor( i )->getBounds().toFloat().expanded( 3.f ), 6.f, i == target ? 2.5f : 1.f );
        }
    }
}

void FMEditor::resized()
{
    auto area = getLocalBounds();
    auto top  = area.removeFromTop( 48 ).reduced( 16, 10 );
    top.removeFromLeft( 150 );
    saveButton.setBounds( top.removeFromRight( 90 ) );
    top.removeFromRight( 6 );
    loadButton.setBounds( top.removeFromRight( 90 ) );
    top.removeFromRight( 6 );
    programBox.setBounds( top );

    keyboard.setBounds( area.removeFromBottom( juce::jmax( 70, area.getHeight() / 5 ) ) );
    keyboard.setKeyWidth( juce::jmax( 16.f, (float)keyboard.getWidth() / 36.f ) );
    keyboard.setLowestVisibleKey( 48 );

    display.setBounds( area.removeFromTop( juce::jmax( 90, area.getHeight() * 2 / 7 ) ).reduced( 16, 6 ) );

    // Playing options row: Voice, Bend, Mod wheel ... MIDI Learn.
    auto opts = area.removeFromTop( 34 ).reduced( 16, 4 );
    learnButton.setBounds( opts.removeFromRight( 100 ) );
    auto option = [&]( juce::Label& l, juce::ComboBox& c, int labelW, int boxW ) {
        l.setBounds( opts.removeFromLeft( labelW ) );
        opts.removeFromLeft( 6 );
        c.setBounds( opts.removeFromLeft( boxW ) );
        opts.removeFromLeft( 14 );
    };
    const int lw = learning ? 96 : 70;
    option( modeLabel, modeBox, lw - 20, 84 );
    option( bendLabel, bendBox, lw - 20, 76 );
    option( wheelLabel, wheelBox, lw + 4, 104 );

    if( learning )
    {
        auto row = area.removeFromTop( 28 ).reduced( 16, 2 );
        resetButton.setBounds( row.removeFromRight( 84 ) );
        row.removeFromRight( 6 );
        clearButton.setBounds( row.removeFromRight( 64 ) );
        learnHint.setBounds( row );
    }

    auto      grid = area.reduced( 12, 4 );
    const int cols = 6, rows = 2;
    const int cw = grid.getWidth() / cols, rh = grid.getHeight() / rows;
    for( size_t i = 0; i < knobs.size(); ++i )
    {
        auto cell = juce::Rectangle<int>( grid.getX() + (int)( i % cols ) * cw, grid.getY() + (int)( i / cols ) * rh, cw, rh ).reduced( 4 );
        knobs[i]->cell = cell;
        knobs[i]->label.setBounds( cell.removeFromTop( 18 ) );
        knobs[i]->slider.setBounds( cell );
    }
}
