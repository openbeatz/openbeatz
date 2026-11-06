// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginEditor.h"

namespace ep = openbeat::epiano;

namespace colours
{
    static const auto&        skin   = obz::felt();
    const juce::Colour bg     = skin.bg;
    const juce::Colour panel  = skin.field;
    const juce::Colour text   = skin.ink;
    const juce::Colour dim    = skin.muted;
    const juce::Colour accent = skin.accent;
}

// The icon next to each setting (see plugins/common/OBZIcons.h).
static juce::String iconFor( int p )
{
    switch( p )
    {
        case ep::Model: return "model";
        case ep::Tone: return "cutoff";
        case ep::Bark: return "bark";
        case ep::Decay: return "decay";
        case ep::Bell: return "bell";
        case ep::TremDepth: return "tremolo";
        case ep::TremRate: return "rate";
        case ep::VelSens: return "velocity";
        case ep::Release: return "release";
        case ep::Spread: return "spread";
        case ep::Level: return "level";
        case ep::Drive: return "drive";
        case ep::Chorus: return "chorus";
        case ep::Bass: return "eq-low";
        case ep::Mid: return "eq-mid";
        case ep::Treble: return "eq-high";
        case ep::Voicing: return "tune";
        case ep::Ping: return "sine";
        case ep::Damper: return "damper";
        case ep::Warmth: return "warmth";
        default: return {};
    }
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
    addChildComponent( modelBox ); // hidden: the model words below drive it
    for( int m = 0; m < ep::NumModels; ++m )
    {
        auto t = std::make_unique<juce::TextButton>( ep::modelName( m ) );
        t->getProperties().set( "obzTab", true );
        t->setRadioGroupId( 7 );
        t->onClick = [this, m] { modelBox.setSelectedId( m + 1, juce::sendNotificationSync ); syncModelTabs(); };
        addAndMakeVisible( *t );
        modelTabs.push_back( std::move( t ) );
    }
    modelBox.onChange = [this] { syncModelTabs(); refreshCharacter(); };
    syncModelTabs();

    // Knob order on screen: the EQ sits right after Filter, then everything else in engine order.
    std::vector<int> order{ ep::Tone, ep::Bass, ep::Mid, ep::Treble };
    for( int i = 0; i < ep::NumParams; ++i )
        if( i != ep::Model && std::find( order.begin(), order.end(), i ) == order.end() ) order.push_back( i );

    for( const int i : order )
    {
        auto k = std::make_unique<Knob>();
        k->param = i;
        addAndMakeVisible( k->slider ); // first, so the value box picks up this look
        k->slider.setSliderStyle( juce::Slider::RotaryVerticalDrag );
        k->slider.setTextBoxStyle( juce::Slider::TextBoxBelow, true, 48, 16 );
        k->slider.setDoubleClickReturnValue( true, ep::factoryPresets()[0].values[(size_t)i] );
        k->attachment = std::make_unique<SliderAttachment>( proc.params, EPianoProcessor::paramId( i ), k->slider );
        k->label.setText( ep::paramLabel( i ), juce::dontSendNotification );
        k->label.setJustificationType( juce::Justification::centred );
        k->label.setFont( juce::FontOptions( 13.f, juce::Font::bold ) );
        k->label.setInterceptsMouseClicks( false, false );
        addAndMakeVisible( k->label );
        k->icon.set( iconFor( i ), colours::accent );
        addAndMakeVisible( k->icon );
        knobs.push_back( std::move( k ) );
    }

    groups = {
        { { "Tone", { ep::Tone, ep::Bark, ep::Bell, ep::Drive } },
          { "Touch", { ep::Decay, ep::Release, ep::VelSens } },
          { "Motion", { ep::TremDepth, ep::TremRate, ep::Chorus } } },
        { { "Character", { ep::Voicing, ep::Ping, ep::Damper, ep::Warmth } }, { "Space", { ep::Spread } },
          { "EQ", { ep::Bass, ep::Mid, ep::Treble } }, { "Out", { ep::Level } } },
    };

    refreshCharacter();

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
    setResizeLimits( 600, 420, 1800, 1200 );
    setSize( 1024, 640 );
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
    for( auto& t : modelTabs ) t->setInterceptsMouseClicks( !On, !On );
    clearButton.setVisible( On );
    resetButton.setVisible( On );
    learnHint.setVisible( On );

    if( On )
        refreshLearnLabels();
    else
        for( auto& k : knobs ) k->label.setText( knobLabel( k->param ), juce::dontSendNotification );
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
        k->label.setText( k->param == target ? juce::String( "Move a control..." ) : knobLabel( k->param ) + "  " + ccText( k->param ),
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

// The Character knobs belong to Tine 2.0 / Reed 2.0 and the full models: dimmed on the other models, and the strike
// knob is called "Tine" or "Reed" after the model.
void EPianoEditor::refreshCharacter()
{
    const int  m      = modelBox.getSelectedId() - 1;
    const bool hybrid = ep::hasCharacter( m );
    for( int id : { (int)ep::Voicing, (int)ep::Ping, (int)ep::Damper, (int)ep::Warmth } )
        if( auto* k = knobFor( id ) ) k->slider.setAlpha( hybrid ? 1.f : 0.35f ), k->label.setAlpha( hybrid ? 1.f : 0.35f ), k->icon.setAlpha( hybrid ? 1.f : 0.35f );
    if( !learning )
        if( auto* k = knobFor( ep::Ping ) ) k->label.setText( knobLabel( ep::Ping ), juce::dontSendNotification );
}

juce::String EPianoEditor::knobLabel( int param ) const
{
    if( param == ep::Ping && ep::isReedModel( modelBox.getSelectedId() - 1 ) ) return "Reed";
    if( param == ep::Ping && modelBox.getSelectedId() - 1 == ep::ModelGrandModel ) return "Hammer";
    return ep::paramLabel( param );
}

void EPianoEditor::syncModelTabs()
{
    const int m = modelBox.getSelectedId() - 1;
    for( size_t i = 0; i < modelTabs.size(); ++i ) modelTabs[i]->setToggleState( (int)i == m, juce::dontSendNotification );
}

EPianoEditor::Knob* EPianoEditor::knobFor( int param )
{
    for( auto& k : knobs )
        if( k->param == param ) return k.get();
    return nullptr;
}

void EPianoEditor::paint( juce::Graphics& g )
{
    const auto& skin = colours::skin;
    obz::background( g, getLocalBounds(), skin );

    auto top = getLocalBounds().removeFromTop( 52 ).reduced( 18, 0 );
    const int x = obz::brand( g, top, skin, "Electric Piano", skin.ink, 26.f );
    obz::heading( g, "v" OBZ_VERSION, top.withLeft( x + 4 ), skin, skin.muted, 11.f );
    obz::chromeLine( g, 18.f, (float)getWidth() - 18.f, 52.f );

    obz::heading( g, "Model", modelBox.getBounds().withLeft( getWidth() - 100 ).withRight( getWidth() - 18 ), skin, skin.muted, 10.f,
                  juce::Justification::centredRight );

    // knob groups: small spaced names, hairlines between groups
    for( const auto& row : groups )
        for( size_t gi = 0; gi < row.size(); ++gi )
        {
            const auto& gr = row[gi];
            obz::heading( g, gr.title, gr.bounds.withHeight( 14 ).withTrimmedLeft( 4 ), skin, skin.accent, 10.f );
            if( gi + 1 < row.size() )
            {
                g.setColour( skin.line );
                g.fillRect( (float)gr.bounds.getRight() + 6.f, (float)gr.bounds.getY() + 2.f, 1.f, (float)gr.bounds.getHeight() - 4.f );
            }
        }

    // the one nod: red felt above the keys
    obz::feltStrip( g, keyboard.getBounds().toFloat().withHeight( 7.f ).translated( 0.f, -7.f ).withX( 0.f ).withWidth( (float)getWidth() ) );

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
    auto top  = area.removeFromTop( 52 ).reduced( 18, 10 );
    presetBox.setBounds( top.removeFromRight( juce::jmin( 260, top.getWidth() / 3 ) ) );
    top.removeFromRight( 8 );
    learnButton.setBounds( top.removeFromRight( 104 ) );

    // the models, as words
    auto tabs = area.removeFromTop( 50 ).reduced( 18, 6 );
    modelBox.setBounds( tabs );
    {
        auto t = tabs.withTrimmedRight( 70 );
        // the words shrink together (smaller type, tighter gaps) when they don't all fit
        float total = 0.f;
        std::vector<float> widths;
        for( auto& b : modelTabs )
        {
            // a tab is drawn upright when off and in the title face when on: room for the wider one
            const auto text = b->getButtonText();
            widths.push_back( juce::jmax( juce::GlyphArrangement::getStringWidth( obz::font( colours::skin, obz::Face::Title, 24.f ), text ),
                                          juce::GlyphArrangement::getStringWidth( obz::font( colours::skin, obz::Face::Display, 24.f ), text ) )
                              + 8.f );
            total += widths.back() + 22.f;
        }
        const float scale = juce::jlimit( 0.5f, 1.f, (float)t.getWidth() / juce::jmax( 1.f, total - 22.f ) );
        const int   h     = juce::roundToInt( (float)t.getHeight() * scale );
        t = t.withSizeKeepingCentre( t.getWidth(), h );
        for( size_t i = 0; i < modelTabs.size(); ++i )
        {
            modelTabs[i]->setBounds( t.removeFromLeft( juce::roundToInt( widths[i] * scale ) ) );
            t.removeFromLeft( juce::roundToInt( 22.f * scale ) );
        }
    }

    if( learning )
    {
        auto row = area.removeFromTop( 30 ).reduced( 18, 2 );
        resetButton.setBounds( row.removeFromRight( 84 ) );
        row.removeFromRight( 6 );
        clearButton.setBounds( row.removeFromRight( 64 ) );
        learnHint.setBounds( row );
    }

    keyboard.setBounds( area.removeFromBottom( juce::jmax( 80, area.getHeight() / 3 ) ) );
    keyboard.setKeyWidth( juce::jmax( 16.f, (float)keyboard.getWidth() / 29.f ) );
    area.removeFromBottom( 10 ); // felt strip

    // Knobs: two rows of groups; every knob cell is the same width (from the longest row).
    auto grid = area.reduced( 14, 6 );
    size_t most = 0;
    for( auto& row : groups )
    {
        size_t n = 0;
        for( auto& gr : row ) n += gr.params.size();
        most = juce::jmax( most, n );
    }
    const int gap = 14;
    const int cw  = ( grid.getWidth() - gap * 2 ) / (int)most;
    const int rh  = grid.getHeight() / (int)groups.size();
    for( size_t r = 0; r < groups.size(); ++r )
    {
        int x = grid.getX();
        const int y = grid.getY() + (int)r * rh;
        for( auto& gr : groups[r] )
        {
            gr.bounds = juce::Rectangle<int>( x, y, cw * (int)gr.params.size(), rh - 6 );
            auto cells = gr.bounds.withTrimmedTop( 16 );
            for( int p : gr.params )
                if( auto* k = knobFor( p ) )
                {
                    auto cell = cells.removeFromLeft( cw ).reduced( 3, 0 );
                    k->cell   = cell;
                    const int ih = juce::jlimit( 0, 22, cell.getHeight() / 6 );
                    k->icon.setBounds( cell.removeFromTop( ih ).withSizeKeepingCentre( ih, ih ) );
                    k->label.setBounds( cell.removeFromTop( 18 ) );
                    k->slider.setBounds( cell );
                }
            x += gr.bounds.getWidth() + gap;
        }
    }
}
