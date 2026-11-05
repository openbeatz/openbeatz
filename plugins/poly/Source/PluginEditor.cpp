// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginEditor.h"
#include "../../common/OBZFader.h"

namespace poly = openbeat::poly;

namespace colours
{
    static const auto&        skin   = obz::stripe();
    const juce::Colour bg     = skin.bg;
    const juce::Colour panel  = skin.field;
    const juce::Colour line   = skin.line;
    const juce::Colour text   = skin.ink;
    const juce::Colour dim    = skin.muted;
    const juce::Colour red    = skin.extra[0]; // the five stripes
    const juce::Colour accent = skin.extra[1];
    const juce::Colour amber  = skin.extra[2];
    const juce::Colour lilac  = skin.extra[3];
    const juce::Colour teal   = skin.extra[4];
}

// The icon next to each setting (see plugins/common/OBZIcons.h), by its saved id.
static juce::String iconFor( int p )
{
    static const std::map<juce::String, const char*> table{ { "lforate", "rate" }, { "lfodelay", "hourglass" }, { "lfoshape", "lfo" }, { "lfosync", "sync" }, { "range", "octave" }, { "dcolfo", "vibrato" }, { "pwm", "pwm" }, { "pwmmode", "pwm" }, { "saw", "saw" }, { "pulse", "square" }, { "sub", "sub" }, { "noise", "noise" }, { "hpf", "hpf" }, { "cutoff", "cutoff" }, { "resonance", "resonance" }, { "envamount", "envamt" }, { "envpolarity", "envamt" }, { "vcflfo", "lfo" }, { "keytrack", "keytrack" }, { "attack", "env-a" }, { "decay", "env-d" }, { "sustain", "env-s" }, { "release", "env-r" }, { "vcamode", "level" }, { "chorus", "chorus" }, { "chorusdepth", "depth" }, { "wow", "wow" }, { "saturate", "warmth" }, { "tone", "tone" }, { "hiss", "hiss" }, { "crush", "crush" }, { "spacemix", "mix" }, { "spacesize", "size" }, { "voices", "voices" }, { "voicemode", "voices" }, { "detune", "detune" }, { "glide", "glide" }, { "velocity", "velocity" }, { "analog", "tape" }, { "wheel", "wheel" }, { "wheeldepth", "depth" }, { "bendrange", "bend" }, { "volume", "level" } };
    auto it = table.find( poly::paramInfo( p ).key );
    return it != table.end() ? juce::String( it->second ) : juce::String();
}

static juce::String shortLabel( int p )
{
    switch( p )
    {
        case poly::PwmMode: return "PWM Src";
        case poly::WheelMode: return "Wheel";
        case poly::VoiceMode: return "Mode";
        default: return PolyProcessor::paramLabel( p );
    }
}

// ---------------------------------------------------------------------------------------------

PolyEditor::PolyEditor( PolyProcessor& p )
    : AudioProcessorEditor( &p ), proc( p ), keyboard( p.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard )
{
    setLookAndFeel( &look );

    // Sounds, grouped by type.
    {
        juce::String lastCat;
        const auto&  list = poly::factoryPresets();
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

    const auto defaults = poly::factoryPresets()[0].values;
    for( int i = 0; i < PolyProcessor::NumParams; ++i )
    {
        auto c   = std::make_unique<Control>();
        c->param = i;
        const auto& info = poly::paramInfo( i );
        if( info.choices )
        {
            c->box = std::make_unique<juce::ComboBox>();
            for( int k = 0; k < info.numChoices(); ++k ) c->box->addItem( info.choice( k ), k + 1 );
            addAndMakeVisible( *c->box );
            c->boxAttachment = std::make_unique<ComboAttachment>( proc.params, PolyProcessor::paramId( i ), *c->box );
        }
        else
        {
            c->knob = std::make_unique<obz::Fader>(); // same finger travel for the full range, however short it is drawn
            addAndMakeVisible( *c->knob ); // first, so the value box picks up this look
            c->knob->setSliderStyle( juce::Slider::LinearVertical );
            c->knob->setSliderSnapsToMousePosition( false ); // drag from where it is, good for fingers
            c->knob->setTextBoxStyle( juce::Slider::TextBoxBelow, true, 64, 14 );
            c->knob->setDoubleClickReturnValue( true, defaults[(size_t)i] );
            c->knobAttachment = std::make_unique<SliderAttachment>( proc.params, PolyProcessor::paramId( i ), *c->knob );
        }
        c->label.setText( shortLabel( i ), juce::dontSendNotification );
        c->label.setJustificationType( juce::Justification::centred );
        c->label.setFont( juce::FontOptions( 12.f, juce::Font::bold ) );
        c->label.setMinimumHorizontalScale( 0.7f );
        c->label.setInterceptsMouseClicks( false, false );
        addAndMakeVisible( c->label );
        c->icon.set( iconFor( i ), colours::accent );
        addAndMakeVisible( c->icon );
        controls.push_back( std::move( c ) );
    }

    // The panel, laid out like the classic 80s polys: LFO and oscillator, then filters and contour,
    // then the effects, then how it plays.
    rows = {
        { { "LFO", { poly::LfoRate, poly::LfoDelay, poly::LfoShape, poly::LfoSync }, colours::red },
          { "DCO", { poly::Range, poly::DcoLfo, poly::Pwm, poly::PwmMode, poly::SawLevel, poly::PulseLevel, poly::SubLevel,
                     poly::NoiseLevel }, colours::accent } },
        { { "HPF", { poly::Hpf }, colours::amber },
          { "VCF", { poly::Cutoff, poly::Resonance, poly::EnvAmount, poly::EnvPolarity, poly::VcfLfo, poly::KeyTrack }, colours::amber },
          { "ENV & VCA", { poly::Attack, poly::Decay, poly::Sustain, poly::Release, poly::VcaMode }, colours::amber } },
        { { "CHORUS", { poly::ChorusMode, poly::ChorusDepth }, colours::teal },
          { "TAPE", { poly::Wow, poly::Saturate, poly::Tone, poly::Hiss, poly::Crush }, colours::teal },
          { "SPACE", { poly::SpaceMix, poly::SpaceSize }, colours::teal } },
        { { "VOICES", { poly::Voices, poly::VoiceMode, poly::Detune, poly::Glide }, colours::lilac },
          { "PLAYING", { poly::Velocity, poly::Analog, poly::WheelMode, poly::WheelDepth, poly::BendRange }, colours::lilac },
          { "OUTPUT", { poly::Volume }, colours::accent } },
    };
    for( auto& row : rows )
        for( auto& sec : row )
            for( int p : sec.params )
                {
                    controls[(size_t)p]->icon.set( iconFor( p ), sec.colour );
                    if( auto& k = controls[(size_t)p]->knob ) k->getProperties().set( "colour", (juce::int64)sec.colour.getARGB() );
                }

    // Wheels next to the keys.
    for( auto* w : { &bendWheel, &modWheel } )
    {
        w->setSliderStyle( juce::Slider::LinearVertical );
        w->setTextBoxStyle( juce::Slider::NoTextBox, true, 0, 0 );
        w->setRange( 0.0, 1.0 );
        w->getProperties().set( "obzWheel", true );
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
    setSize( 1024, 740 );
    startTimerHz( 15 );
}

PolyEditor::~PolyEditor()
{
    proc.setLearnTarget( -1 ); // closing the screen mid-learn must not grab the next control moved
    setLookAndFeel( nullptr );
}

void PolyEditor::setLearnMode( bool on )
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

void PolyEditor::refreshLearnLabels()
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

void PolyEditor::mouseDown( const juce::MouseEvent& e )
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

void PolyEditor::timerCallback()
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

void PolyEditor::paint( juce::Graphics& g )
{
    const auto& skin = colours::skin;
    obz::background( g, getLocalBounds(), skin );

    auto top = getLocalBounds().reduced( 12, 0 ).removeFromTop( 46 ).reduced( 14, 0 );
    obz::brand( g, top, skin, "POLY", skin.ink, 15.f );

    // the one nod: a row of colour stripes, one colour per kind of section
    obz::stripes( g, getLocalBounds().reduced( 26, 0 ).withY( 46 ).withHeight( 5 ).toFloat() );

    // sections: a coloured name with a coloured rule under it, no boxes
    for( const auto& row : rows )
        for( const auto& s : row )
        {
            auto b = s.bounds.toFloat();
            g.setColour( s.colour );
            g.fillRect( b.getX() + 4.f, b.getY() + 17.f, b.getWidth() - 8.f, 2.f );
            obz::heading( g, s.title, s.bounds.withHeight( 16 ).withTrimmedLeft( 6 ), skin, s.colour, 10.f );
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

void PolyEditor::resized()
{
    auto area = getLocalBounds().reduced( 12, 0 ); // inside the wood
    auto top  = area.removeFromTop( 46 ).reduced( 14, 9 );
    area.removeFromTop( 8 ); // the stripes
    top.removeFromLeft( 170 );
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

            auto inner = s.bounds.withTrimmedTop( 22 ).reduced( 2, 2 );
            for( size_t k = 0; k < s.params.size(); ++k )
            {
                auto& c    = *controls[(size_t)s.params[k]];
                auto  cell = juce::Rectangle<int>( inner.getX() + juce::roundToInt( cellW * (float)k ), inner.getY(),
                                                   juce::roundToInt( cellW ), inner.getHeight() );
                c.cell = cell;
                const int ih = juce::jlimit( 0, 22, cell.getHeight() / 6 );
                c.icon.setBounds( cell.removeFromTop( ih ).withSizeKeepingCentre( ih, ih ) );
                c.label.setBounds( cell.removeFromTop( 15 ) );
                if( c.knob )
                    c.knob->setBounds( cell.reduced( 1 ) );
                else
                    c.box->setBounds( cell.withSizeKeepingCentre( cell.getWidth() - 4, juce::jmin( 28, cell.getHeight() ) ) );
            }
        }
    }
}
