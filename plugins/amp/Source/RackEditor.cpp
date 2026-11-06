// SPDX-License-Identifier: AGPL-3.0-or-later
#include "RackEditor.h"

#if JucePlugin_Build_Standalone
 #include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#endif

namespace
{
    const char* noteNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
}

// ---- tuner ------------------------------------------------------------------------------------

void TunerView::update( const obzrack::Scope& scope, double rate )
{
    constexpr int N = 2048, W = 1024;
    float x[N];
    scope.copyLast( x, N );
    float pk = 0;
    for( float v : x ) pk = std::max( pk, std::fabs( v ) );
    if( pk < 0.003f || rate <= 0 ) { if( ++quiet > 8 ) note = -1; repaint(); return; }
    // YIN: difference function, cumulative mean normalised, first dip under the threshold
    const int tMin = std::max( 2, (int)( rate / 1300.0 ) ), tMax = std::min( N - W - 1, (int)( rate / 38.0 ) );
    std::vector<float> d( (size_t)tMax + 2, 1.f );
    float run = 0;
    for( int tau = 1; tau <= tMax + 1; ++tau )
    {
        float s = 0;
        for( int i = 0; i < W; ++i ) { const float e = x[i] - x[i + tau]; s += e * e; }
        run += s;
        d[(size_t)tau] = run > 0 ? s * (float)tau / run : 1.f;
    }
    int best = -1;
    for( int tau = tMin; tau <= tMax; ++tau )
        if( d[(size_t)tau] < 0.15f )
        {
            while( tau + 1 <= tMax && d[(size_t)tau + 1] < d[(size_t)tau] ) ++tau;
            best = tau;
            break;
        }
    if( best < 0 ) { if( ++quiet > 8 ) note = -1; repaint(); return; }
    quiet = 0;
    const float a = d[(size_t)best - 1], b = d[(size_t)best], c = d[(size_t)best + 1];
    const float den = a - 2 * b + c, shift = std::fabs( den ) > 1e-9f ? 0.5f * ( a - c ) / den : 0.f;
    hz = (float)rate / ( (float)best + shift );
    const float m = 69.f + 12.f * std::log2( hz / 440.f );
    note = (int)std::lround( m );
    cents = ( m - (float)note ) * 100.f;
    shown += 0.4f * ( cents - shown );
    repaint();
}

void TunerView::paint( juce::Graphics& g )
{
    auto r = getLocalBounds().toFloat().reduced( 2 );
    g.setColour( skin.field );
    g.fillRoundedRectangle( r, 10.f );
    if( note < 0 )
    {
        obz::heading( g, "Play a string", r.toNearestInt(), skin, skin.muted, 11.f, juce::Justification::centred );
        return;
    }
    const bool inTune = std::fabs( shown ) < 4.f;
    const auto col = inTune ? skin.accent : skin.ink;
    g.setColour( col );
    g.setFont( obz::font( skin, obz::Face::Display, r.getHeight() * 0.42f ) );
    g.drawText( noteNames[( note % 12 + 12 ) % 12], r.removeFromTop( r.getHeight() * 0.62f ), juce::Justification::centred );
    // the needle: a bar from the middle, left = flat, right = sharp
    auto bar = r.reduced( 14, r.getHeight() * 0.3f );
    g.setColour( skin.track );
    g.fillRoundedRectangle( bar, 2 );
    const float mid = bar.getCentreX(), pos = juce::jlimit( -50.f, 50.f, shown ) / 50.f * bar.getWidth() * 0.5f;
    g.setColour( col );
    g.fillRect( juce::Rectangle<float>( juce::jmin( mid, mid + pos ), bar.getY() - 2, std::fabs( pos ) + 2, bar.getHeight() + 4 ) );
    g.fillRect( mid - 1, bar.getY() - 5, 2.f, bar.getHeight() + 10 );
}

// ---- editor -----------------------------------------------------------------------------------

RackEditor::RackEditor( RackProcessor& p )
    : AudioProcessorEditor( p ), proc( p ), isAmp( p.kind == RackProcessor::Kind::Amp ),
      skin( isAmp ? obz::ampSkin() : obz::preampSkin() ), look( skin ), tuner( skin )
{
    setLookAndFeel( &look );

    // starting sounds
    addAndMakeVisible( sounds );
    sounds.setTextWhenNothingSelected( "Sounds" );
    sounds.setTooltip( "Starting sounds: pick one, then shape it with the knobs" );
    for( int i = 0; i < proc.getNumPrograms(); ++i ) sounds.addItem( proc.getProgramName( i ), i + 1 );
    sounds.onChange = [this] { if( sounds.getSelectedId() > 0 ) proc.setCurrentProgram( sounds.getSelectedId() - 1 ); };
    for( auto* b : { &prevB, &nextB } ) addAndMakeVisible( *b );
    prevB.onClick = [this] { const int n = proc.getNumPrograms(); proc.setCurrentProgram( ( proc.getCurrentProgram() + n - 1 ) % n ); };
    nextB.onClick = [this] { proc.setCurrentProgram( ( proc.getCurrentProgram() + 1 ) % proc.getNumPrograms() ); };

    // types
    typeParam = isAmp ? "model" : "type";
    const int nTypes = isAmp ? obzamp::NumAmpModels : obzamp::NumPreampTypes;
    for( int i = 0; i < nTypes; ++i )
    {
        auto* b = types.add( new juce::TextButton( isAmp ? obzamp::ampName( i ) : obzamp::preampName( i ) ) );
        b->setTooltip( isAmp ? obzamp::ampBlurb( i ) : obzamp::preampBlurb( i ) );
        b->setClickingTogglesState( false );
        b->onClick = [this, i] { pickType( i ); };
        b->setTriggeredOnMouseDown( true );
        addAndMakeVisible( b );
    }

    // the four big knobs
    if( isAmp ) makeKnob( knobs[0], "gain", "Gain", "drive", true );
    else makeKnob( knobs[0], "drive", "Drive", "drive", true );
    makeKnob( knobs[1], "tone", "Tone", "tone", true );
    makeKnob( knobs[2], "body", "Body", "eq-low", true );
    makeKnob( knobs[3], "level", "Level", "level", true );
    knobs[0].slider.setTooltip( isAmp ? "How hard you hit the amp: clean at the bottom, breaking up as you turn it up (the volume stays even)"
                                      : "How hard you hit the preamp: more colour and thickness (the volume stays even)" );
    knobs[1].slider.setTooltip( "Dark to bright" );
    knobs[2].slider.setTooltip( isAmp ? "Thin to full: the low end of the amp" : "Thin to full: the low end (turned right down it also cuts rumble)" );
    knobs[3].slider.setTooltip( "Output level" );

    if( isAmp )
    {
        addAndMakeVisible( cab );
        for( int i = 0; i < obzamp::NumCabinets; ++i ) cab.addItem( obzamp::cabName( i ), i + 1 );
        cab.setTooltip( "Speaker cabinet and mic. Picking an amp picks its own cabinet; choose another here. \"No cabinet\" for your own cabinet plugin." );
        cabAtt = std::make_unique<ComboAttachment>( proc.params, "cab", cab );
        addAndMakeVisible( setLevel );
        setLevel.setTooltip( "Tap, then play your hardest for 4 seconds: the amp sets your input level so it reacts like your guitar plugged into the real amp" );
        setLevel.onClick = [this] { if( auto* a = dynamic_cast<ObAmpProcessor*>( &proc ) ) a->startLevelLearn(); };
        addAndMakeVisible( tunerB );
        tunerB.setClickingTogglesState( true );
        tunerB.setToggleState( true, juce::dontSendNotification );
        tunerB.onClick = [this] { tuner.setVisible( tunerB.getToggleState() ); };
        addAndMakeVisible( tuner );
        makePedal( *pedals.add( new Pedal ), "gateOn", "gate", "Gate", "hpf" );
        makePedal( *pedals.add( new Pedal ), "compOn", "comp", "Comp", "level" );
        makePedal( *pedals.add( new Pedal ), "wahOn", "wah", "Auto-wah", "resonance" );
        makePedal( *pedals.add( new Pedal ), "driveOn", "drive", "Drive", "drive" );
    }
    else
    {
        addAndMakeVisible( lowCut );
        lowCut.setClickingTogglesState( true );
        lowCut.setTooltip( "Cuts rumble and handling noise below 80 Hz" );
        lowCutAtt = std::make_unique<ButtonAttachment>( proc.params, "lowCut", lowCut );
        makePedal( *pedals.add( new Pedal ), "compOn", "comp", "Comp", "level" );
        makePedal( *pedals.add( new Pedal ), "deessOn", "deess", "De-ess", "hiss" );
    }
    makePedal( *pedals.add( new Pedal ), "modOn", "mod", "Mod", "chorus", "modType" );
    makePedal( *pedals.add( new Pedal ), "delayOn", "delay", "Delay", "time", "delayType" );
    makePedal( *pedals.add( new Pedal ), "reverbOn", "reverb", "Reverb", "space", "reverbType" );

   #if JucePlugin_Build_Standalone
    if( proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone )
        if( auto* holder = juce::StandalonePluginHolder::getInstance() )
        {
            addAndMakeVisible( latencyB );
            latencyB.setTooltip( "Delay from your strings to your ears. Tap to change it: lower feels tighter, too low can crackle." );
            latencyB.onClick = [this] { pickBuffer(); };
            // You play through it, so you must hear the input (the app mutes it by default against feedback).
            holder->getMuteInputValue().setValue( false );
            // First run: a low buffer, so playing feels connected. Remembered after that.
            auto* props = holder->settings.get();
            if( props != nullptr && !props->getBoolValue( "obzLowLatency", false ) )
                if( auto* dev = holder->deviceManager.getCurrentAudioDevice() )
                {
                    int best = dev->getCurrentBufferSizeSamples();
                    for( int b : dev->getAvailableBufferSizes() )
                        if( b >= 64 ) { best = b; break; }
                    auto setup = holder->deviceManager.getAudioDeviceSetup();
                    setup.bufferSize = best;
                    holder->deviceManager.setAudioDeviceSetup( setup, true );
                    props->setValue( "obzLowLatency", true );
                    props->saveIfNeeded();
                }
        }
   #endif
    refreshTypes();
    refreshPresets();
    setResizable( true, true );
    setResizeLimits( 640, 400, 2400, 1500 );
    setSize( 980, 600 );
    startTimerHz( 20 );
}

RackEditor::~RackEditor() { setLookAndFeel( nullptr ); }

void RackEditor::makeKnob( Knob& k, const char* id, const char* label, const char* icon, bool )
{
    k.slider.setSliderStyle( juce::Slider::RotaryHorizontalVerticalDrag );
    k.slider.setTextBoxStyle( juce::Slider::TextBoxBelow, false, 60, 18 );
    k.slider.setDoubleClickReturnValue( true, proc.params.getParameter( id )->getDefaultValue() );
    k.label = label, k.icon = icon;
    addAndMakeVisible( k.slider );
    k.att = std::make_unique<SliderAttachment>( proc.params, id, k.slider );
}

void RackEditor::makePedal( Pedal& p, const char* onId, const char* knobId, const char* label, const char* icon, const char* typeId )
{
    p.on.setButtonText( label );
    p.on.setClickingTogglesState( true );
    p.on.setTooltip( juce::String( "Turn " ) + label + " on or off" );
    addAndMakeVisible( p.on );
    p.onAtt = std::make_unique<ButtonAttachment>( proc.params, onId, p.on );
    p.knob.setSliderStyle( juce::Slider::RotaryHorizontalVerticalDrag );
    p.knob.setTextBoxStyle( juce::Slider::NoTextBox, false, 0, 0 );
    addAndMakeVisible( p.knob );
    p.knobAtt = std::make_unique<SliderAttachment>( proc.params, knobId, p.knob );
    p.icon = icon;
    if( typeId != nullptr )
    {
        p.typeId = typeId;
        addAndMakeVisible( p.type );
        p.type.setTooltip( "Tap to change the kind" );
        p.type.onClick = [this, &p] {
            auto* prm = dynamic_cast<juce::AudioParameterChoice*>( proc.params.getParameter( p.typeId ) );
            if( prm == nullptr ) return;
            const int next = ( prm->getIndex() + 1 ) % prm->choices.size();
            prm->beginChangeGesture();
            prm->setValueNotifyingHost( prm->convertTo0to1( (float)next ) );
            prm->endChangeGesture();
        };
    }
}

void RackEditor::pickType( int i )
{
    auto set = [this]( const juce::String& id, float plain ) {
        if( auto* prm = proc.params.getParameter( id ) )
        {
            prm->beginChangeGesture();
            prm->setValueNotifyingHost( prm->convertTo0to1( plain ) );
            prm->endChangeGesture();
        }
    };
    set( typeParam, (float)i );
    if( isAmp ) set( "cab", (float)obzamp::defaultCab( i ) ); // each amp comes with its own cabinet
    refreshTypes();
}

void RackEditor::refreshTypes()
{
    const int cur = proc.reader.choice( typeParam.toRawUTF8() );
    lastType = cur;
    for( int i = 0; i < types.size(); ++i ) types[i]->setToggleState( i == cur, juce::dontSendNotification );
    for( auto* p : pedals )
        if( p->typeId.isNotEmpty() )
            if( auto* prm = dynamic_cast<juce::AudioParameterChoice*>( proc.params.getParameter( p->typeId ) ) )
                p->type.setButtonText( prm->getCurrentChoiceName() );
}

void RackEditor::showLatency()
{
   #if JucePlugin_Build_Standalone
    if( !latencyB.isVisible() ) return;
    if( auto* holder = juce::StandalonePluginHolder::getInstance() )
        if( auto* dev = holder->deviceManager.getCurrentAudioDevice() )
        {
            const double sr = dev->getCurrentSampleRate();
            const int samples = 2 * dev->getCurrentBufferSizeSamples() + dev->getInputLatencyInSamples() + dev->getOutputLatencyInSamples()
                              + obzamp::AmpEngine::latency();
            latencyB.setButtonText( sr > 0 ? juce::String( 1000.0 * samples / sr, 1 ) + " ms" : "-" );
        }
   #endif
}

void RackEditor::pickBuffer()
{
   #if JucePlugin_Build_Standalone
    auto* holder = juce::StandalonePluginHolder::getInstance();
    auto* dev = holder != nullptr ? holder->deviceManager.getCurrentAudioDevice() : nullptr;
    if( dev == nullptr ) return;
    juce::PopupMenu m;
    m.addSectionHeader( "Buffer size (lower = less delay)" );
    const double sr = dev->getCurrentSampleRate();
    for( int b : dev->getAvailableBufferSizes() )
        if( b >= 16 && b <= 1024 )
            m.addItem( b, juce::String( b ) + " samples  (" + juce::String( 1000.0 * b / sr, 1 ) + " ms)", true, b == dev->getCurrentBufferSizeSamples() );
    m.addSeparator();
    m.addItem( 1, "All audio settings..." );
    m.showMenuAsync( juce::PopupMenu::Options().withTargetComponent( &latencyB ), [holder]( int r ) {
        if( r == 1 ) { holder->showAudioSettingsDialog(); return; }
        if( r < 16 ) return;
        auto setup = holder->deviceManager.getAudioDeviceSetup();
        setup.bufferSize = r;
        holder->deviceManager.setAudioDeviceSetup( setup, true );
    } );
   #endif
}

void RackEditor::refreshPresets()
{
    lastPreset = proc.presetChanged.load();
    sounds.setSelectedId( proc.getCurrentProgram() + 1, juce::dontSendNotification );
}

void RackEditor::timerCallback()
{
    if( proc.presetChanged.load() != lastPreset ) refreshPresets();
    showLatency();
    if( isAmp ) showLevel();
    refreshTypes();
    inShown = std::max( proc.inPeak.load(), inShown * 0.85f );
    outShown = std::max( proc.outPeak.load(), outShown * 0.85f );
    repaint( meterArea );
    if( isAmp && tuner.isVisible() ) tuner.update( proc.scope, proc.scopeRate() );
}

void RackEditor::paint( juce::Graphics& g )
{
    obz::background( g, getLocalBounds(), skin );
    const int x = obz::brand( g, header.withTrimmedLeft( 16 ), skin, isAmp ? "Amp" : "Preamp", skin.accent, 21.f );
    juce::ignoreUnused( x );

    obz::heading( g, isAmp ? "Amp" : "Preamp", typeArea.withHeight( 16 ).translated( 0, -18 ), skin, skin.muted );
    // blurb of the current type
    const int cur = juce::jlimit( 0, types.size() - 1, lastType );
    g.setColour( skin.muted );
    g.setFont( obz::font( skin, obz::Face::Label, 13.f ) );
    g.drawText( isAmp ? obzamp::ampBlurb( cur ) : obzamp::preampBlurb( cur ), typeArea.withY( typeArea.getBottom() + 4 ).withHeight( 18 ),
                juce::Justification::centredLeft );

    // knob labels with icons
    for( auto& k : knobs )
    {
        const auto b = k.slider.getBounds();
        auto lab = juce::Rectangle<int>( b.getX(), b.getY() - 24, b.getWidth(), 20 );
        const auto tw = juce::GlyphArrangement::getStringWidth( obz::font( skin, obz::Face::Heading, 12.f ), k.label.toUpperCase() );
        const int total = 22 + (int)( tw * 1.15f ) + 12; // room for the heading face's letter spacing
        auto row = lab.withSizeKeepingCentre( total, 20 );
        obz::drawIcon( g, k.icon, row.removeFromLeft( 18 ).toFloat(), skin.accent );
        row.removeFromLeft( 4 );
        obz::heading( g, k.label, row, skin, skin.ink, 12.f );
    }

    // pedal boxes
    obz::heading( g, isAmp ? "Pedals and effects" : "Dynamics and effects", pedalArea.withHeight( 16 ).translated( 0, -20 ), skin, skin.muted );
    for( auto* p : pedals )
    {
        auto box = p->on.getBounds().getUnion( p->knob.getBounds() ).getUnion( p->type.isVisible() ? p->type.getBounds() : p->knob.getBounds() ).expanded( 6 );
        g.setColour( skin.field );
        g.fillRoundedRectangle( box.toFloat(), 10.f );
        if( p->on.getToggleState() )
        {
            g.setColour( skin.accent.withAlpha( 0.5f ) );
            g.drawRoundedRectangle( box.toFloat().reduced( 0.5f ), 10.f, 1.2f );
        }
    }

    // meters: in and out
    auto m = meterArea;
    auto bar = [&]( juce::Rectangle<int> r, float v, const char* label ) {
        obz::heading( g, label, r.removeFromLeft( 26 ), skin, skin.muted, 10.f );
        g.setColour( skin.track );
        g.fillRoundedRectangle( r.toFloat(), 2 );
        const float db = juce::Decibels::gainToDecibels( v, -60.f ), f = juce::jlimit( 0.f, 1.f, ( db + 60.f ) / 60.f );
        g.setColour( v > 0.98f ? obz::brandc::record : db > -6.f ? juce::Colour( 0xfff2c94c ) : skin.accent );
        g.fillRoundedRectangle( r.toFloat().withWidth( r.getWidth() * f ), 2 );
    };
    bar( m.removeFromTop( m.getHeight() / 2 ).reduced( 0, 3 ), inShown, "IN" );
    bar( m.reduced( 0, 3 ), outShown, "OUT" );
}

void RackEditor::showLevel()
{
    auto* a = dynamic_cast<ObAmpProcessor*>( &proc );
    if( a == nullptr ) return;
    juce::String t;
    if( a->learningLevel() ) t = "Play hard...";
    else
    {
        const float db = ObAmpProcessor::trimDb( proc.reader.get( "trim" ) );
        t = "Set level (" + juce::String( db > 0.05f ? "+" : "" ) + juce::String( db, 0 ) + " dB)";
    }
    if( setLevel.getButtonText() != t ) setLevel.setButtonText( t );
    setLevel.setToggleState( a->learningLevel(), juce::dontSendNotification );
}

void RackEditor::resized()
{
    auto r = getLocalBounds().reduced( 16, 0 );
    r.removeFromTop( obz::topSafeInset( *this, false ) );
    header = r.removeFromTop( 56 );
    {
        auto h = header;
        h.removeFromLeft( obz::brandWidth( skin, isAmp ? "Amp" : "Preamp", 21.f, 56 ) + 24 );
        meterArea = h.removeFromRight( juce::jmin( 200, h.getWidth() / 4 ) ).reduced( 0, 12 );
        h.removeFromRight( 12 );
        if( isAmp ) { tunerB.setBounds( h.removeFromRight( 80 ).reduced( 0, 12 ) ); h.removeFromRight( 8 ); }
        if( latencyB.isVisible() ) { latencyB.setBounds( h.removeFromRight( 84 ).reduced( 0, 12 ) ); h.removeFromRight( 8 ); }
        nextB.setBounds( h.removeFromRight( 40 ).reduced( 0, 12 ) );
        sounds.setBounds( h.removeFromRight( juce::jmin( 260, h.getWidth() - 50 ) ).reduced( 4, 12 ) );
        prevB.setBounds( h.removeFromRight( 40 ).reduced( 0, 12 ) );
    }
    r.removeFromTop( 22 );
    typeArea = r.removeFromTop( 46 );
    {
        auto t = typeArea;
        const int w = t.getWidth() / juce::jmax( 1, types.size() );
        for( auto* b : types ) b->setBounds( t.removeFromLeft( w ).reduced( 3, 0 ) );
    }
    r.removeFromTop( 26 + 28 );

    const int pedalH = juce::jmax( 110, r.getHeight() * 30 / 100 );
    auto bottom = r.removeFromBottom( pedalH + 16 );
    knobArea = r;
    {
        auto k = knobArea;
        auto side = k.removeFromRight( juce::jmax( 180, k.getWidth() / 4 ) );
        if( isAmp )
        {
            cab.setBounds( side.removeFromTop( 34 ).reduced( 8, 0 ) );
            side.removeFromTop( 8 );
            setLevel.setBounds( side.removeFromTop( 34 ).reduced( 8, 0 ) );
            side.removeFromTop( 8 );
            tuner.setBounds( side.removeFromTop( juce::jmin( side.getHeight() - 8, 130 ) ).reduced( 8, 0 ) );
        }
        else lowCut.setBounds( side.removeFromTop( 40 ).reduced( 8, 0 ) );
        const int w = k.getWidth() / 4;
        for( auto& kn : knobs )
        {
            auto cell = k.removeFromLeft( w ).reduced( 10, 0 );
            const int s = juce::jmin( cell.getWidth(), cell.getHeight() - 4 );
            kn.slider.setBounds( cell.withSizeKeepingCentre( s, s ) );
        }
    }

    bottom.removeFromTop( 16 );
    pedalArea = bottom.removeFromBottom( pedalH ).reduced( 0, 8 );
    {
        auto p = pedalArea;
        const int w = p.getWidth() / juce::jmax( 1, pedals.size() );
        for( auto* pd : pedals )
        {
            auto cell = p.removeFromLeft( w ).reduced( 10, 6 );
            pd->on.setBounds( cell.removeFromTop( 30 ) );
            if( pd->typeId.isNotEmpty() ) pd->type.setBounds( cell.removeFromBottom( 24 ) );
            cell.removeFromTop( 4 );
            const int s = juce::jmin( cell.getWidth(), cell.getHeight() );
            pd->knob.setBounds( cell.withSizeKeepingCentre( s, s ) );
        }
    }
}
