// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginEditor.h"

namespace fm = openbeat::fm;

namespace colours
{
    static const auto&        skin    = obz::membrane();
    const juce::Colour bg      = skin.bg;
    const juce::Colour panel   = skin.field;
    const juce::Colour screen  = skin.extra[2]; // green LCD
    const juce::Colour lcdInk  = skin.extra[3];
    const juce::Colour text    = skin.ink;
    const juce::Colour dim     = skin.muted;
    const juce::Colour accent  = skin.accent;   // teal (modulators, tiles)
    const juce::Colour carrier = skin.extra[0]; // maroon (operators you hear)
    const juce::Colour beige   = skin.extra[1];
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
    const auto& skin = colours::skin;
    auto inner = getLocalBounds();
    auto lcd   = inner.removeFromLeft( juce::jmax( 200, inner.getWidth() * 3 / 5 ) ).toFloat();
    inner.removeFromLeft( 16 );

    // the one nod: a green backlit LCD
    g.setColour( juce::Colour( 0xff2b2724 ) );
    g.fillRoundedRectangle( lcd, 4.f );
    auto glass = lcd.reduced( 4.f );
    g.setGradientFill( juce::ColourGradient( colours::screen.brighter( 0.06f ), glass.getCentreX(), glass.getCentreY(), colours::screen.darker( 0.18f ),
                                             glass.getX(), glass.getY(), true ) );
    g.fillRoundedRectangle( glass, 2.f );

    auto text = glass.reduced( 14.f, 8.f ).toNearestInt();
    g.setColour( colours::lcdInk.withAlpha( 0.7f ) );
    g.setFont( obz::font( skin, obz::Face::Lcd, 18.f ) );
    g.drawText( source.toUpperCase(), text.removeFromTop( 18 ), juce::Justification::centredLeft );
    g.setColour( colours::lcdInk );
    g.setFont( obz::font( skin, obz::Face::Lcd, juce::jlimit( 22.f, 46.f, (float)text.getHeight() * 0.5f ) ) );
    g.drawFittedText( title.toUpperCase(), text.removeFromTop( text.getHeight() * 3 / 5 ), juce::Justification::centredLeft, 1 );
    g.setColour( colours::lcdInk.withAlpha( 0.8f ) );
    g.setFont( obz::font( skin, obz::Face::Lcd, 22.f ) );
    g.drawText( "ALG " + juce::String( patch.algorithm + 1 ).paddedLeft( '0', 2 ) + "  FB " + juce::String( patch.feedback ), text,
                juce::Justification::centredLeft );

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

    g.setColour( colours::text.withAlpha( 0.5f ) );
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
        g.setColour( patch.feedback > 0 ? colours::text.withAlpha( 0.7f ) : colours::dim.withAlpha( 0.4f ) );
        g.strokePath( p, juce::PathStrokeType( 1.3f ) );
    }

    for( int i = 0; i < fm::kNumOps; ++i )
    {
        const auto c      = centreOf( i );
        const bool isCarr = ( alg.carriers >> i ) & 1;
        const bool silent = patch.op[i].outputLevel == 0;
        auto       r      = juce::Rectangle<float>( box * 1.4f, box ).withCentre( c );
        g.setColour( ( isCarr ? colours::carrier : colours::accent ).withMultipliedAlpha( silent ? 0.35f : 1.f ) );
        g.fillRoundedRectangle( r, 2.5f );
        g.setColour( isCarr ? juce::Colour( 0xfff1e6dc ) : juce::Colour( 0xff11211f ) );
        g.setFont( obz::font( colours::skin, obz::Face::Heading, box * 0.6f ) );
        g.drawText( juce::String( i + 1 ), r, juce::Justification::centred );
    }
    // Carriers go to the output: a line along the bottom.
    g.setColour( colours::dim );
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
        k->slider.setTextBoxStyle( juce::Slider::NoTextBox, true, 0, 0 ); // the tile shows its own value
        k->slider.setDoubleClickReturnValue( true, neutral[(size_t)i] );
        // tile colours, in membrane-key groups: shape (teal), colour (beige), motion (maroon), playing (beige)
        const auto tile = i < 5 ? colours::accent : i == 5 ? colours::beige : i < 10 ? colours::carrier : colours::beige;
        k->slider.getProperties().set( "colour", (juce::int64)tile.getARGB() );
        const auto tileInk = tile.getPerceivedBrightness() > 0.55f ? juce::Colour( 0xff2a2623 ) : juce::Colour( 0xfff1e6dc );
        k->label.setColour( juce::Label::textColourId, tileInk );
        static const char* icons[] = { "tone", "env-a", "env-d", "env-r", "velocity", "warmth", "chorus", "tape", "vibrato", "spread", "glide", "level" };
        k->icon.set( i < 12 ? icons[i] : "", tileInk );
        addAndMakeVisible( k->icon );
        k->attachment = std::make_unique<SliderAttachment>( proc.params, FMProcessor::paramId( i ), k->slider );
        k->label.setText( fm::macroLabel( i ), juce::dontSendNotification );
        k->label.setJustificationType( juce::Justification::centredLeft );
        k->label.setFont( juce::FontOptions( 12.f, juce::Font::bold ) );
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
    const auto& skin = colours::skin;
    obz::background( g, getLocalBounds(), skin );
    auto top = getLocalBounds().removeFromTop( 48 ).reduced( 16, 0 );
    obz::brand( g, top, skin, "FM", skin.accent, 17.f );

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
    top.removeFromLeft( juce::jmax( 150, obz::brandWidth( colours::skin, "FM", 17.f, 48 ) + 16 ) );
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

    auto      grid = area.reduced( 14, 6 );
    const int cols = 6, rows = 2, gap = 8;
    const int cw = ( grid.getWidth() - gap * ( cols - 1 ) ) / cols, rh = ( grid.getHeight() - gap ) / rows;
    for( size_t i = 0; i < knobs.size(); ++i )
    {
        auto cell = juce::Rectangle<int>( grid.getX() + (int)( i % cols ) * ( cw + gap ), grid.getY() + (int)( i / cols ) * ( rh + gap ), cw, rh );
        knobs[i]->cell = cell;
        knobs[i]->slider.setBounds( cell );
        auto lb = cell.reduced( juce::jmin( 12, cw / 12 ) - 3, 6 ).removeFromTop( 20 );
        knobs[i]->icon.setBounds( lb.removeFromLeft( 22 ).withTrimmedLeft( 2 ) );
        knobs[i]->label.setBounds( lb );
    }
}
