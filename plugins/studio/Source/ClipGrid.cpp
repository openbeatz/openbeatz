// SPDX-License-Identifier: AGPL-3.0-or-later

#include "ClipGrid.h"
#include "SessionFile.h"
#include "Panels.h"
#include "ClipEditor.h"
#include "Exporter.h"
#include "../../sampler/Source/PluginProcessor.h"

using namespace obzstudio;

namespace
{
    const obz::Skin& sk() { return obz::studio(); }
    const juce::Colour recRed( 0xfffc6269 ), playGreen( 0xff6fbf73 ), amber( 0xffe8b04a );
    juce::Colour sendColour( int bus ) { return bus == 0 ? juce::Colour( 0xff5ec8c0 ) : juce::Colour( 0xffc59bf0 ); } // A teal, B lilac
    constexpr int LongPressMs = 420;   // hold a clip / header this long: its menu opens (finger still down)
    constexpr int SwipeUp = 36;        // drag a clip up this far (pixels) and let go: delete it

    // menus with finger-sized rows on the iPad
    juce::PopupMenu::Options menuAt( juce::Component* c )
    {
        auto o = juce::PopupMenu::Options().withTargetComponent( c );
       #if JUCE_IOS
        o = o.withStandardItemHeight( 40 );
       #endif
        return o;
    }

    juce::String dbText( float db ) { return db <= -69.9f ? juce::String( "-inf" ) : juce::String( db, 1 ) + " dB"; }

    void drawMeter( juce::Graphics& g, juce::Rectangle<float> r, float level )
    {
        g.setColour( sk().field.darker( 0.3f ) );
        g.fillRoundedRectangle( r, 2.f );
        const float db = juce::Decibels::gainToDecibels( level, -60.f );
        const float frac = juce::jlimit( 0.f, 1.f, ( db + 60.f ) / 66.f );
        auto lit = r.withTop( r.getBottom() - r.getHeight() * frac );
        g.setColour( level > 1.f ? recRed : level > 0.5f ? amber : playGreen );
        g.fillRoundedRectangle( lit, 2.f );
    }

    juce::String inputName( int sel, const juce::StringArray& names )
    {
        if( sel == NoInput ) return "No input";
        if( sel >= StereoBase )
        {
            const int a = sel - StereoBase;
            return ( juce::isPositiveAndBelow( a, names.size() ) ? names[a] : "In " + juce::String( a + 1 ) ) + " + " + juce::String( a + 2 );
        }
        return juce::isPositiveAndBelow( sel, names.size() ) ? names[sel] : "In " + juce::String( sel + 1 );
    }
}

// ================================================================================================
// One track column
// ================================================================================================
class TrackStrip : public juce::Component
{
public:
    TrackStrip( ClipGrid& v, int index ) : view( v ), t( index )
    {
        auto& e = view.engine();
        const bool audio = e.trackType( t ) == TrackType::Audio;
        if( audio )
        {
            addAndMakeVisible( input );
            input.setTooltip( "What this track records: an input of your audio interface (mono), or a stereo pair" );
            input.onChange = [this] {
                const int sel = input.getSelectedId() - 2;
                view.engine().setInput( t, sel );
                if( sel != NoInput ) view.askWhatsPluggedIn( t, input.getText() );
            };
            addAndMakeVisible( monitorB );
            monitorB.setTooltip( "Hear the input: Auto = while the track is armed, In = always, Off = never (use headphones!)" );
            monitorB.onClick = [this] {
                auto& en = view.engine();
                en.setMonitor( t, (Monitor)( ( (int)en.monitor( t ) + 1 ) % 3 ) );
            };
        }
        else
        {
            addAndMakeVisible( midiIn );
            midiIn.setText( "All MIDI in", juce::dontSendNotification );
            midiIn.setJustificationType( juce::Justification::centred );
            midiIn.setFont( obz::font( sk(), obz::Face::Label, 12.f ) );
            midiIn.setColour( juce::Label::textColourId, sk().muted );
        }
        for( auto* b : { &armB, &muteB, &soloB } )
        {
            addAndMakeVisible( *b );
            b->setClickingTogglesState( false );
        }
        armB.setButtonText( "Arm" );
        armB.setTooltip( "Arm: this track records when you press an empty clip slot or Rec" );
        armB.setColour( juce::TextButton::buttonOnColourId, recRed );
        armB.setTriggeredOnMouseDown( true );
        armB.onClick = [this] { view.engine().setArm( t, !view.engine().arm( t ) ); sync(); };
        muteB.setButtonText( "M" );
        muteB.setTooltip( "Mute" );
        muteB.setColour( juce::TextButton::buttonOnColourId, amber );
        muteB.setTriggeredOnMouseDown( true );
        muteB.onClick = [this] { view.engine().setMute( t, !view.engine().mute( t ) ); sync(); };
        soloB.setButtonText( "S" );
        soloB.setTooltip( "Solo" );
        soloB.setColour( juce::TextButton::buttonOnColourId, juce::Colour( 0xff6fa8dc ) );
        soloB.setTriggeredOnMouseDown( true );
        soloB.onClick = [this] {
            auto& e = view.engine();
            if( e.cueOutput() >= 2 ) e.setCue( t, !e.cue( t ) ); // with a headphone output: S becomes Cue
            else e.setSolo( t, !e.solo( t ) );
            sync();
        };

        addAndMakeVisible( pan );
        pan.setSliderStyle( juce::Slider::RotaryHorizontalVerticalDrag );
        pan.setTextBoxStyle( juce::Slider::NoTextBox, false, 0, 0 );
        pan.setRange( -1.0, 1.0, 0.01 );
        pan.setDoubleClickReturnValue( true, 0.0 );
        pan.setTooltip( "Pan (double-click: centre)" );
        pan.onValueChange = [this] { view.engine().setPan( t, (float)pan.getValue() ); };

        for( int b = 0; b < NumReturns; ++b )
        {
            auto& k = sends[(size_t)b];
            addAndMakeVisible( k );
            k.setSliderStyle( juce::Slider::RotaryHorizontalVerticalDrag );
            k.setTextBoxStyle( juce::Slider::NoTextBox, false, 0, 0 );
            k.setRange( 0.0, 1.0, 0.01 );
            k.setDoubleClickReturnValue( true, 0.0 );
            k.setColour( juce::Slider::rotarySliderFillColourId, sendColour( b ) );
            k.setTooltip( juce::String( "Send " ) + ( b == 0 ? "A (reverb)" : "B (delay)" ) + ": how much of this track goes to that effect. Double-click: none" );
            k.onValueChange = [this, b] { view.engine().setSend( t, b, (float)sends[(size_t)b].getValue() ); };
        }

        addAndMakeVisible( vol );
        vol.textFromValueFunction = []( double v ) { return dbText( (float)v ); };
        vol.valueFromTextFunction = []( const juce::String& s ) { return s.trim().startsWith( "-inf" ) ? -70.0 : s.getDoubleValue(); };
        vol.setSliderStyle( juce::Slider::LinearVertical );
        vol.setTextBoxStyle( juce::Slider::TextBoxBelow, false, 70, 18 );
        vol.setRange( -70.0, 6.0, 0.1 );
        vol.setSkewFactorFromMidPoint( -12.0 );
        vol.setDoubleClickReturnValue( true, 0.0 );
        vol.onValueChange = [this] { view.engine().setVolume( t, (float)vol.getValue() ); };
        sync();
    }

    void sync()
    {
        auto& e = view.engine();
        if( input.isVisible() )
        {
            const auto names = view.app.inputNames();
            if( names != shownInputs || input.getNumItems() == 0 ) // rebuild the list only when the interface changed
            {
                shownInputs = names;
                input.clear( juce::dontSendNotification );
                input.addItem( "No input", NoInput + 2 );
                for( int i = 0; i < names.size(); ++i ) input.addItem( names[i], i + 2 );
                for( int i = 0; i + 1 < names.size(); i += 2 ) input.addItem( names[i] + " + " + names[i + 1] + " (stereo)", StereoBase + i + 2 );
            }
            input.setSelectedId( e.input( t ) + 2, juce::dontSendNotification );
            if( input.getSelectedId() == 0 ) input.setText( inputName( e.input( t ), names ), juce::dontSendNotification );
            static const char* mon[] = { "Auto", "In", "Off" };
            monitorB.setButtonText( juce::String( "Hear: " ) + mon[(int)e.monitor( t )] );
            monitorB.setToggleState( e.monitor( t ) == Monitor::In, juce::dontSendNotification );
        }
        armB.setToggleState( e.arm( t ), juce::dontSendNotification );
        muteB.setToggleState( e.mute( t ), juce::dontSendNotification );
        const bool cueMode = e.cueOutput() >= 2;
        soloB.setButtonText( cueMode ? "Cue" : "S" );
        soloB.setTooltip( cueMode ? "Cue: hear this track in your headphones (Settings > Headphones)" : "Solo" );
        soloB.setToggleState( cueMode ? e.cue( t ) : e.solo( t ), juce::dontSendNotification );
        if( !pan.isMouseButtonDown() ) pan.setValue( e.pan( t ), juce::dontSendNotification );
        for( int b = 0; b < NumReturns; ++b )
            if( !sends[(size_t)b].isMouseButtonDown() ) sends[(size_t)b].setValue( e.send( t, b ), juce::dontSendNotification );
        if( !vol.isMouseButtonDown() ) vol.setValue( e.volume( t ), juce::dontSendNotification );
        repaint();
    }

    juce::Rectangle<int> cellRect( int s ) const { return { 4, ClipGrid::HeaderH + s * ClipGrid::CellH, getWidth() - 8, ClipGrid::CellH - 4 }; }
    juce::Rectangle<int> stopRect() const { return { 4, ClipGrid::HeaderH + NumScenes * ClipGrid::CellH, getWidth() - 8, ClipGrid::StopH - 4 }; }
    juce::Rectangle<int> headerRect() const { return { 0, 0, getWidth(), ClipGrid::HeaderH - 4 }; }

    void resized() override
    {
        auto r = getLocalBounds().withTop( ClipGrid::gridH() + 6 ).reduced( 6, 0 );
        auto row = r.removeFromTop( 26 );
        if( input.isVisible() ) input.setBounds( row );
        else midiIn.setBounds( row );
        r.removeFromTop( 4 );
        row = r.removeFromTop( 26 );
        if( monitorB.isVisible() ) monitorB.setBounds( row );
        r.removeFromTop( 4 );
        row = r.removeFromTop( 28 );
        const int w = row.getWidth() / 3;
        armB.setBounds( row.removeFromLeft( w ).reduced( 1, 0 ) );
        muteB.setBounds( row.removeFromLeft( w ).reduced( 1, 0 ) );
        soloB.setBounds( row.reduced( 1, 0 ) );
        r.removeFromTop( 2 );
        auto knobs = r.removeFromTop( 36 );
        knobLabels = r.removeFromTop( 11 );
        const int kw = knobs.getWidth() / 3;
        sends[0].setBounds( knobs.removeFromLeft( kw ).withSizeKeepingCentre( 34, 34 ) );
        sends[1].setBounds( knobs.removeFromRight( kw ).withSizeKeepingCentre( 34, 34 ) );
        pan.setBounds( knobs.withSizeKeepingCentre( 34, 34 ) );
        auto volArea = r.reduced( 0, 2 );
        meterArea = volArea.removeFromRight( 10 ).withTrimmedBottom( 20 );
        vol.setBounds( volArea );
    }

    void paint( juce::Graphics& g ) override
    {
        auto& e = view.engine();
        const auto col = e.trackColour( t );
        const bool picked = !view.masterPicked && e.selectedTrack() == t;

        // header
        auto h = headerRect().reduced( 2, 2 ).toFloat();
        g.setColour( picked ? col : col.withAlpha( 0.55f ) );
        g.fillRoundedRectangle( h, 5.f );
        g.setColour( sk().bg );
        g.setFont( obz::font( sk(), obz::Face::Heading, 13.f ) );
        g.drawText( e.trackName( t ), h.reduced( 8, 0 ).withTrimmedRight( 30 ), juce::Justification::centredLeft, true );
        g.setFont( obz::font( sk(), obz::Face::Label, 10.f ) );
        g.drawText( e.trackType( t ) == TrackType::Midi ? "MIDI" : "AUDIO", h.reduced( 6, 0 ), juce::Justification::centredRight );

        // clips
        const bool armed = e.arm( t );
        const auto blink = ( juce::Time::getMillisecondCounter() / 250 ) % 2 == 0;
        for( int s = 0; s < NumScenes; ++s )
        {
            const bool lifting = swipe > 0.f && s == sceneAt( downPos ); // being swiped up (to delete)
            auto r = cellRect( s ).toFloat().translated( 0.f, lifting ? -swipe : 0.f );
            const auto st = e.clip( t, s );
            const bool sceneRow = s == e.selectedSceneIndex();
            juce::Colour fill = sk().field;
            if( st.state == ClipState::Recording ) fill = recRed;
            else if( st.state == ClipState::Playing ) fill = col;
            else if( st.state == ClipState::Stopped ) fill = col.withMultipliedSaturation( 0.55f ).withMultipliedBrightness( 0.6f );
            if( st.pending != Pending::None && blink ) fill = st.pending == Pending::Record ? recRed.withAlpha( 0.6f ) : fill.brighter( 0.4f );
            if( lifting ) fill = swipe >= (float)SwipeUp ? recRed : fill.interpolatedWith( recRed, swipe / (float)SwipeUp * 0.5f );
            g.setColour( fill );
            g.fillRoundedRectangle( r, 4.f );
            if( sceneRow && picked )
            {
                g.setColour( sk().ink.withAlpha( 0.8f ) );
                g.drawRoundedRectangle( r.reduced( 0.5f ), 4.f, 1.2f );
            }
            auto icon = r.removeFromLeft( 24 ).withSizeKeepingCentre( 10, 10 );
            if( st.state == ClipState::Empty )
            {
                g.setColour( armed ? recRed.withAlpha( 0.8f ) : sk().line.brighter( 0.2f ) );
                if( armed ) g.fillEllipse( icon );
                else g.fillRect( icon.withSizeKeepingCentre( 6, 6 ) );
                continue;
            }
            const bool lit = st.state == ClipState::Playing || st.state == ClipState::Recording;
            g.setColour( lit ? sk().bg : sk().ink.withAlpha( 0.8f ) );
            if( st.state == ClipState::Recording ) g.fillEllipse( icon );
            else
            {
                juce::Path p;
                p.addTriangle( icon.getX(), icon.getY(), icon.getX(), icon.getBottom(), icon.getRight(), icon.getCentreY() );
                g.fillPath( p );
            }
            g.setFont( obz::font( sk(), obz::Face::Label, 12.f ) );
            auto name = e.clipName( t, s );
            if( name.isEmpty() ) name = st.midi ? "MIDI" : "Audio";
            if( st.overdub ) name = "+ " + name;
            if( lifting && swipe >= (float)SwipeUp ) name = "Let go: delete";
            g.drawText( name, r.reduced( 2, 0 ), juce::Justification::centredLeft, true );
            if( lit )
            {
                auto bar = cellRect( s ).toFloat().removeFromBottom( 3.f ).reduced( 4.f, 0 );
                g.setColour( sk().bg.withAlpha( 0.35f ) );
                g.fillRect( bar );
                g.setColour( sk().bg.withAlpha( 0.8f ) );
                g.fillRect( bar.withWidth( bar.getWidth() * st.progress ) );
            }
        }
        // stop
        auto sr = stopRect().toFloat();
        g.setColour( sk().field.darker( 0.2f ) );
        g.fillRoundedRectangle( sr, 4.f );
        g.setColour( sk().muted );
        g.fillRect( sr.withSizeKeepingCentre( 9, 9 ) );

        // meter
        drawMeter( g, meterArea.toFloat(), e.peak( t ) );
        g.setFont( obz::font( sk(), obz::Face::Label, 9.5f ) );
        const int kw = knobLabels.getWidth() / 3;
        g.setColour( sendColour( 0 ) );
        g.drawText( "A", knobLabels.withWidth( kw ), juce::Justification::centred );
        g.setColour( sk().muted );
        g.drawText( "Pan", knobLabels.withTrimmedLeft( kw ).withWidth( kw ), juce::Justification::centred );
        g.setColour( sendColour( 1 ) );
        g.drawText( "B", knobLabels.withTrimmedLeft( kw * 2 ), juce::Justification::centred );
        // divider
        g.setColour( sk().line );
        g.drawVerticalLine( getWidth() - 1, 0.f, (float)getHeight() );
    }

    void mouseDown( const juce::MouseEvent& ev ) override
    {
        downPos = ev.getPosition();
        menuShown = false;
        swipe = 0.f;
        const int press = ++pressId;
        if( ev.mods.isPopupMenu() ) return;
        // hold still: the menu opens without lifting the finger
        juce::Component::SafePointer<TrackStrip> me( this );
        juce::Timer::callAfterDelay( LongPressMs, [me, press] {
            if( me == nullptr || me->pressId != press || !me->isMouseButtonDown() || me->menuShown || me->moved ) return;
            me->menuShown = true;
            me->openMenuAt( me->downPos );
        } );
        moved = false;
    }

    void mouseDrag( const juce::MouseEvent& ev ) override
    {
        if( ev.getDistanceFromDragStart() > 12 ) moved = true;
        // a clip follows the finger up a little: let go past the line and it's deleted
        const int s = sceneAt( downPos );
        const float up = (float)-ev.getDistanceFromDragStartY();
        const float was = swipe;
        swipe = s >= 0 && view.engine().clip( t, s ).state != ClipState::Empty && std::abs( ev.getDistanceFromDragStartX() ) < 30 ? juce::jlimit( 0.f, 60.f, up ) : 0.f;
        if( swipe != was && s >= 0 ) repaint( cellRect( s ).expanded( 2, 64 ) );
    }

    void mouseUp( const juce::MouseEvent& ev ) override
    {
        const int s0 = sceneAt( downPos );
        const float swiped = swipe;
        if( swipe > 0.f ) { swipe = 0.f; if( s0 >= 0 ) repaint( cellRect( s0 ).expanded( 2, 64 ) ); }
        if( menuShown ) return;
        if( s0 >= 0 && swiped >= (float)SwipeUp )
        {
            auto& en = view.engine();
            const auto name = en.clipName( t, s0 );
            en.deleteClip( t, s0 );
            view.app.say( ( name.isNotEmpty() ? name : "Clip" ) + " deleted (swipe up)" );
            return;
        }
        if( ev.getDistanceFromDragStart() > 12 ) return;
        if( ev.mods.isPopupMenu() ) { openMenuAt( downPos ); return; }
        auto& e = view.engine();
        const auto p = downPos;
        if( headerRect().contains( p ) ) { view.pickTrack( t ); return; }
        if( stopRect().contains( p ) ) { e.stopTrack( t ); return; }
        for( int s = 0; s < NumScenes; ++s )
            if( cellRect( s ).contains( p ) )
            {
                view.pickTrack( t );
                e.selectScene( s );
                e.launchClip( t, s );
                return;
            }
        if( p.y < ClipGrid::gridH() + 4 ) view.pickTrack( t );
    }

    void openMenuAt( juce::Point<int> p )
    {
        if( headerRect().contains( p ) ) { view.pickTrack( t ); view.trackMenu( t ); return; }
        const int s = sceneAt( p );
        if( s < 0 ) return;
        view.pickTrack( t );
        view.engine().selectScene( s );
        view.clipMenu( t, s );
    }

    // only what moves (clips, meter): the knobs and menus below don't need redrawing 30 times a second
    void repaintLive()
    {
        repaint( 0, ClipGrid::HeaderH, getWidth(), NumScenes * ClipGrid::CellH + ClipGrid::StopH );
        repaint( meterArea.expanded( 2 ) );
    }

    int sceneAt( juce::Point<int> p ) const
    {
        for( int s = 0; s < NumScenes; ++s )
            if( cellRect( s ).contains( p ) ) return s;
        return -1;
    }

    ClipGrid& view;
    const int t;

private:
    juce::ComboBox input;
    juce::Label midiIn;
    juce::TextButton monitorB, armB, muteB, soloB;
    juce::Slider pan, vol;
    std::array<juce::Slider, NumReturns> sends;
    juce::Rectangle<int> meterArea, knobLabels;
    juce::Point<int> downPos;
    juce::StringArray shownInputs;
    int pressId = 0;
    bool menuShown = false, moved = false;
    float swipe = 0.f; // how far the touched clip is being pushed up
};

// ================================================================================================
// Scene launchers + master
// ================================================================================================
class SceneColumn : public juce::Component
{
public:
    explicit SceneColumn( ClipGrid& v ) : view( v )
    {
        addAndMakeVisible( vol );
        vol.textFromValueFunction = []( double x ) { return dbText( (float)x ); };
        vol.valueFromTextFunction = []( const juce::String& s ) { return s.trim().startsWith( "-inf" ) ? -70.0 : s.getDoubleValue(); };
        vol.setSliderStyle( juce::Slider::LinearVertical );
        vol.setTextBoxStyle( juce::Slider::TextBoxBelow, false, 70, 18 );
        vol.setRange( -70.0, 6.0, 0.1 );
        vol.setSkewFactorFromMidPoint( -12.0 );
        vol.setDoubleClickReturnValue( true, 0.0 );
        vol.onValueChange = [this] { view.engine().setVolume( MasterTrack, (float)vol.getValue() ); };
        addAndMakeVisible( fxB );
        fxB.setButtonText( "Master FX" );
        fxB.setColour( juce::TextButton::buttonColourId, sk().field.brighter( 0.08f ) );
        fxB.setTooltip( "Effects on everything (a limiter, tape, reverb ...)" );
        fxB.onClick = [this] { pickBus( MasterTrack ); };
        for( int b = 0; b < NumReturns; ++b )
        {
            auto& sb = sendB[(size_t)b];
            addAndMakeVisible( sb );
            sb.setButtonText( b == 0 ? "A" : "B" );
            sb.setColour( juce::TextButton::buttonColourId, sendColour( b ).withAlpha( 0.25f ) );
            sb.setColour( juce::TextButton::buttonOnColourId, sendColour( b ) );
            sb.setColour( juce::TextButton::textColourOffId, sendColour( b ) );
            sb.setColour( juce::TextButton::textColourOnId, sk().bg );
            sb.setTooltip( juce::String( "Send effect " ) + ( b == 0 ? "A (a reverb to start with)" : "B (a delay to start with)" )
                           + ": its effects and level. Each track has an A and a B knob." );
            sb.onClick = [this, b] { pickBus( returnTrack( b ) ); };
        }
        addAndMakeVisible( limB );
        limB.setButtonText( "Limiter" );
        limB.setColour( juce::TextButton::buttonOnColourId, sk().line.brighter( 0.3f ) );
        limB.setTooltip( "Master limiter: nothing goes over -0.3 dB, so it never clips. Lights up while it works." );
        limB.setTriggeredOnMouseDown( true );
        limB.onClick = [this] { auto& e = view.engine(); e.setLimiter( !e.limiter() ); view.app.say( e.limiter() ? "Limiter on" : "Limiter off" ); sync(); };
        sync();
    }
    void pickBus( int bus )
    {
        view.masterPicked = true;
        view.pickedBus = bus;
        view.app.apc.masterPicked = bus == MasterTrack;
        view.rebuild();
    }
    void sync()
    {
        auto& e = view.engine();
        if( !vol.isMouseButtonDown() ) vol.setValue( e.volume( MasterTrack ), juce::dontSendNotification );
        for( int b = 0; b < NumReturns; ++b ) sendB[(size_t)b].setToggleState( view.masterPicked && view.pickedBus == returnTrack( b ), juce::dontSendNotification );
        fxB.setToggleState( view.masterPicked && view.pickedBus == MasterTrack, juce::dontSendNotification );
        limB.setToggleState( e.limiter(), juce::dontSendNotification );
        repaint();
    }
    void repaintLive() // the scenes and the meter only
    {
        repaint( 0, ClipGrid::HeaderH, getWidth(), NumScenes * ClipGrid::CellH + ClipGrid::StopH );
        repaint( meterArea.expanded( 2 ) );
        repaint( limB.getBounds().expanded( 2 ) );
    }

    juce::Rectangle<int> sceneRect( int s ) const { return { 4, ClipGrid::HeaderH + s * ClipGrid::CellH, getWidth() - 8, ClipGrid::CellH - 4 }; }
    juce::Rectangle<int> stopAllRect() const { return { 4, ClipGrid::HeaderH + NumScenes * ClipGrid::CellH, getWidth() - 8, ClipGrid::StopH - 4 }; }

    void resized() override
    {
        auto r = getLocalBounds().withTop( ClipGrid::gridH() + 6 ).reduced( 8, 0 );
        fxB.setBounds( r.removeFromTop( 28 ) );
        r.removeFromTop( 4 );
        auto row = r.removeFromTop( 28 );
        sendB[0].setBounds( row.removeFromLeft( row.getWidth() / 2 - 2 ) );
        sendB[1].setBounds( row.withTrimmedLeft( 2 ) );
        r.removeFromTop( 4 );
        limB.setBounds( r.removeFromTop( 26 ) );
        r.removeFromTop( 6 );
        meterArea = r.removeFromRight( 12 ).withTrimmedBottom( 20 );
        vol.setBounds( r );
    }

    void paint( juce::Graphics& g ) override
    {
        auto& e = view.engine();
        g.setColour( sk().bg.darker( 0.15f ) );
        g.fillRect( getLocalBounds() );
        obz::heading( g, "Scenes", juce::Rectangle<int>( 0, 0, getWidth(), ClipGrid::HeaderH - 4 ), sk(), sk().muted, 11.f, juce::Justification::centred );
        for( int s = 0; s < NumScenes; ++s )
        {
            auto r = sceneRect( s ).toFloat();
            const bool picked = s == e.selectedSceneIndex();
            g.setColour( picked ? sk().line.brighter( 0.25f ) : sk().field );
            g.fillRoundedRectangle( r, 4.f );
            auto icon = r.removeFromLeft( 24 ).withSizeKeepingCentre( 10, 10 );
            juce::Path p;
            p.addTriangle( icon.getX(), icon.getY(), icon.getX(), icon.getBottom(), icon.getRight(), icon.getCentreY() );
            g.setColour( sk().ink.withAlpha( 0.85f ) );
            g.fillPath( p );
            g.setFont( obz::font( sk(), obz::Face::Label, 12.f ) );
            g.drawText( "Scene " + juce::String( s + 1 ), r, juce::Justification::centredLeft );
        }
        auto sr = stopAllRect().toFloat();
        g.setColour( sk().field.darker( 0.2f ) );
        g.fillRoundedRectangle( sr, 4.f );
        g.setColour( sk().muted );
        g.setFont( obz::font( sk(), obz::Face::Label, 11.f ) );
        g.drawText( "Stop all", sr, juce::Justification::centred );
        drawMeter( g, meterArea.toFloat(), e.peak( MasterTrack ) );
        if( e.limiter() && e.limiting() < -0.5f ) // working: an amber edge on the button
        {
            g.setColour( amber.withAlpha( juce::jlimit( 0.3f, 1.f, -e.limiting() / 6.f ) ) );
            g.drawRoundedRectangle( limB.getBounds().toFloat().reduced( 0.5f ), 6.f, 2.f );
        }
    }

    void mouseUp( const juce::MouseEvent& ev ) override
    {
        if( ev.getDistanceFromDragStart() > 12 ) return;
        auto& e = view.engine();
        if( stopAllRect().contains( ev.getMouseDownPosition() ) ) { e.stopAllClips(); return; }
        for( int s = 0; s < NumScenes; ++s )
            if( sceneRect( s ).contains( ev.getMouseDownPosition() ) ) { e.launchScene( s ); return; }
    }

private:
    ClipGrid& view;
    juce::Slider vol;
    juce::TextButton fxB, limB;
    std::array<juce::TextButton, NumReturns> sendB;
    juce::Rectangle<int> meterArea;
};

// ================================================================================================
// The picked track's channel strip (Low Cut + EQ + Comp), or the master's Glue
// ================================================================================================
class MixKnobs : public juce::Component
{
public:
    explicit MixKnobs( ClipGrid& v ) : view( v )
    {
        auto hz = []( double x ) { return x >= 1000.0 ? juce::String( x / 1000.0, 1 ) + " kHz" : juce::String( juce::roundToInt( x ) ) + " Hz"; };
        auto db = []( double x ) { return std::abs( x ) < 0.05 ? juce::String( "0 dB" ) : ( x > 0 ? "+" : "" ) + juce::String( x, 1 ) + " dB"; };
        auto pct = []( double x ) { return x <= 0.0 ? juce::String( "Off" ) : juce::String( juce::roundToInt( x * 100.0 ) ) + "%"; };
        setup( Strip::LowCut, "Cut", 0.0, 500.0, 0.0, 120.0, [hz]( double x ) { return x < 20.0 ? juce::String( "Off" ) : hz( x ); },
               "Low cut: takes away rumble and mud below this (off at the left). Double-click: off" );
        setup( Strip::Low, "Low", -12.0, 12.0, 0.0, 0.0, db, "Low: more or less bass (100 Hz and below). Double-click: flat" );
        setup( Strip::Mid, "Mid", -12.0, 12.0, 0.0, 0.0, db, "Mid: more or less of the middle, at the Freq knob. Double-click: flat" );
        setup( Strip::MidFreq, "Freq", 200.0, 5000.0, 1000.0, 1000.0, hz, "Freq: where the Mid knob works (200 Hz boxy .. 5 kHz bite). Double-click: 1 kHz" );
        setup( Strip::High, "High", -12.0, 12.0, 0.0, 0.0, db, "High: more or less brightness and air (8 kHz and up). Double-click: flat" );
        setup( Strip::Comp, "Comp", 0.0, 1.0, 0.0, 0.3, pct, "Compressor: evens out the level (a little = smooth, a lot = squashed). Its level stays the same. Double-click: off" );
        glueK = make( "Glue", 0.0, 1.0, 0.0, 0.3, pct, "Glue: a gentle compressor on the whole mix that makes it sit together. Around 30-50% is a good start. Double-click: off" );
        glueK->onValueChange = [this] { view.engine().setGlue( (float)glueK->getValue() ); };
    }

    void sync()
    {
        auto& e = view.engine();
        const int t = view.bottomTrack();
        master = view.masterPicked && t == MasterTrack;
        track = !view.masterPicked && juce::isPositiveAndBelow( t, e.numTracks() );
        for( int i = 0; i < (int)knobs.size(); ++i )
        {
            knobs[(size_t)i]->setVisible( track );
            if( track && !knobs[(size_t)i]->isMouseButtonDown() ) knobs[(size_t)i]->setValue( e.strip( t, (Strip)i ), juce::dontSendNotification );
        }
        glueK->setVisible( master );
        if( master && !glueK->isMouseButtonDown() ) glueK->setValue( e.glue(), juce::dontSendNotification );
        if( track ) eq = e.eqSettings( t );
        resized();
        repaint();
    }
    int wanted() const { return track ? 6 * KnobW + CurveW + 22 : master ? KnobW + 64 : 0; }

    void resized() override
    {
        auto r = getLocalBounds();
        labels = r.removeFromBottom( 12 );
        if( track )
        {
            auto row = r;
            for( int i = 0; i < 5; ++i ) knobs[(size_t)i]->setBounds( row.removeFromLeft( KnobW ).withSizeKeepingCentre( 34, 34 ) );
            row.removeFromLeft( 4 );
            curve = row.removeFromLeft( CurveW ).reduced( 0, 2 );
            row.removeFromLeft( 18 );
            knobs[(size_t)Strip::Comp]->setBounds( row.removeFromLeft( KnobW ).withSizeKeepingCentre( 34, 34 ) );
        }
        if( master ) glueK->setBounds( r.removeFromLeft( KnobW ).withSizeKeepingCentre( 34, 34 ) );
    }

    void paint( juce::Graphics& g ) override
    {
        if( !track && !master ) return;
        g.setFont( obz::font( sk(), obz::Face::Label, 9.5f ) );
        g.setColour( sk().muted );
        for( auto* k : allKnobs() )
            if( k->isVisible() )
                g.drawText( k->getName(), juce::Rectangle<int>( k->getBounds().getCentreX() - KnobW / 2, labels.getY(), KnobW, labels.getHeight() ), juce::Justification::centred );
        auto& e = view.engine();
        if( track )
        {
            // the EQ curve, 20 Hz .. 20 kHz, +-12 dB
            auto c = curve.toFloat();
            g.setColour( sk().field.darker( 0.2f ) );
            g.fillRoundedRectangle( c, 3.f );
            g.setColour( sk().line );
            g.drawHorizontalLine( juce::roundToInt( c.getCentreY() ), c.getX() + 2, c.getRight() - 2 );
            juce::Path p;
            for( int x = 0; x <= (int)c.getWidth(); x += 2 )
            {
                const float f = 20.f * std::pow( 1000.f, (float)x / c.getWidth() );
                const float d = juce::jlimit( -14.f, 14.f, obz::ChannelEQ::responseDb( eq, f, e.sampleRate() ) );
                const float y = c.getCentreY() - d / 14.f * ( c.getHeight() * 0.5f - 2.f );
                if( x == 0 ) p.startNewSubPath( c.getX() + (float)x, y ); else p.lineTo( c.getX() + (float)x, y );
            }
            g.setColour( eq.flat() ? sk().muted : e.trackColour( view.bottomTrack() ) );
            g.strokePath( p, juce::PathStrokeType( 1.5f ) );
            g.setColour( sk().muted );
            g.drawText( "EQ", juce::Rectangle<int>( curve.getX(), labels.getY(), curve.getWidth(), labels.getHeight() ), juce::Justification::centred );
            drawReduction( g, knobs[(size_t)Strip::Comp]->getBounds(), e.compReduction( view.bottomTrack() ) );
        }
        if( master ) drawReduction( g, glueK->getBounds(), e.glueReduction() );
    }
    void repaintLive() // the compressors' meters
    {
        if( track ) repaint( knobs[(size_t)Strip::Comp]->getBounds().withWidth( KnobW + 12 ) );
        if( master ) repaint( glueK->getBounds().withWidth( KnobW + 12 ) );
    }

private:
    static constexpr int KnobW = 44, CurveW = 76;
    ClipGrid& view;
    std::array<std::unique_ptr<juce::Slider>, 6> knobs;
    std::unique_ptr<juce::Slider> glueK;
    obz::ChannelEQ::Settings eq;
    juce::Rectangle<int> labels, curve;
    bool track = false, master = false;

    std::vector<juce::Slider*> allKnobs() { std::vector<juce::Slider*> v; for( auto& k : knobs ) v.push_back( k.get() ); v.push_back( glueK.get() ); return v; }

    // a thin bar beside the knob: how much the compressor is turning down (0 .. 12 dB)
    void drawReduction( juce::Graphics& g, juce::Rectangle<int> knob, float db )
    {
        auto bar = juce::Rectangle<float>( (float)knob.getRight() + 3.f, (float)knob.getY() + 2.f, 4.f, (float)knob.getHeight() - 4.f );
        g.setColour( sk().field.darker( 0.3f ) );
        g.fillRoundedRectangle( bar, 1.5f );
        const float frac = juce::jlimit( 0.f, 1.f, db / 12.f );
        g.setColour( amber );
        g.fillRoundedRectangle( bar.withHeight( bar.getHeight() * frac ), 1.5f ); // grows down, like a console's GR meter
    }

    std::unique_ptr<juce::Slider> make( const juce::String& name, double lo, double hi, double dflt, double mid,
                                        std::function<juce::String( double )> text, const juce::String& tip )
    {
        auto k = std::make_unique<juce::Slider>( name );
        addChildComponent( *k );
        k->setSliderStyle( juce::Slider::RotaryHorizontalVerticalDrag );
        k->setTextBoxStyle( juce::Slider::NoTextBox, false, 0, 0 );
        k->setRange( lo, hi, 0.0 );
        if( mid > lo && mid < hi && name != "Low" && name != "Mid" && name != "High" ) k->setSkewFactorFromMidPoint( mid );
        k->setDoubleClickReturnValue( true, dflt );
        k->textFromValueFunction = std::move( text );
        k->setPopupDisplayEnabled( true, true, &view );
        k->setTooltip( tip );
        return k;
    }
    void setup( Strip which, const juce::String& name, double lo, double hi, double dflt, double mid,
                std::function<juce::String( double )> text, const juce::String& tip )
    {
        auto& k = knobs[(size_t)which];
        k = make( name, lo, hi, dflt, mid, std::move( text ), tip );
        auto* raw = k.get();
        k->onValueChange = [this, which, raw] {
            view.engine().setStrip( view.bottomTrack(), which, (float)raw->getValue() );
            eq = view.engine().eqSettings( view.bottomTrack() );
            repaint( curve );
        };
    }
};

// ================================================================================================
// Instrument + effect slots of the picked track
// ================================================================================================
class DeviceBar : public juce::Component
{
public:
    explicit DeviceBar( ClipGrid& v ) : view( v ), mixKnobs( v )
    {
        addAndMakeVisible( mixKnobs );
        addChildComponent( level );
        level.setSliderStyle( juce::Slider::LinearBar );
        level.textFromValueFunction = []( double x ) { return dbText( (float)x ); };
        level.valueFromTextFunction = []( const juce::String& t ) { return t.trim().startsWith( "-inf" ) ? -70.0 : t.getDoubleValue(); };
        level.setRange( -70.0, 6.0, 0.1 );
        level.setSkewFactorFromMidPoint( -12.0 );
        level.setDoubleClickReturnValue( true, 0.0 );
        level.setTooltip( "How loud this send effect comes back (double-click: 0 dB)" );
        level.onValueChange = [this] { view.engine().setVolume( view.bottomTrack(), (float)level.getValue() ); };
        for( int i = 0; i < 1 + MaxInserts; ++i )
        {
            auto* b = slots.add( new juce::TextButton() );
            addAndMakeVisible( b );
            const int slot = i - 1;
            b->onClick = [this, slot, b] { view.slotMenu( view.bottomTrack(), slot, b ); };
        }
        sync();
    }

    void sync()
    {
        auto& e = view.engine();
        const int t = view.bottomTrack();
        const bool midi = !view.masterPicked && e.trackType( t ) == TrackType::Midi;
        const int bus = returnIndex( t );
        level.setVisible( bus >= 0 );
        if( bus >= 0 && !level.isMouseButtonDown() ) level.setValue( e.volume( t ), juce::dontSendNotification );
        for( int i = 0; i < slots.size(); ++i )
        {
            const int slot = i - 1;
            auto* b = slots[i];
            b->setVisible( slot >= 0 || midi );
            auto* p = e.processor( t, slot );
            juce::String text = p != nullptr ? view.app.host->displayName( p ) : juce::String( slot < 0 ? "+ Instrument" : "+ Effect" );
            if( p != nullptr && e.bypass( t, slot ) ) text << " (off)";
            b->setButtonText( text );
            b->setToggleState( p != nullptr && !e.bypass( t, slot ), juce::dontSendNotification );
            b->setColour( juce::TextButton::buttonOnColourId, slot < 0 ? e.trackColour( t ).withMultipliedBrightness( 0.85f ) : sk().line.brighter( 0.3f ) );
            b->setColour( juce::TextButton::textColourOnId, slot < 0 ? sk().bg : sk().ink );
            b->setTooltip( p != nullptr ? "Tap: open its screen, bypass, replace or remove" : "Tap: pick an OpenBeatz or plugin " + juce::String( slot < 0 ? "instrument" : "effect" ) );
        }
        title = bus >= 0 ? juce::String( "Send " ) + ( bus == 0 ? "A" : "B" ) : view.masterPicked ? juce::String( "Master" ) : e.trackName( t );
        subtitle = bus >= 0 ? "send effect, level:" : view.masterPicked ? "effects on everything" : midi ? "instrument + effects" : "effects";
        mixKnobs.sync();
        resized();
        repaint();
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced( 10, 8 );
        level.setBounds( r.getX() + 104, r.getCentreY() - 2, 112, 22 );
        r.removeFromLeft( 220 );
        mixKnobs.setBounds( r.removeFromRight( mixKnobs.wanted() ).withTrimmedTop( -4 ).withTrimmedBottom( -4 ) );
        r.removeFromRight( 8 );
        for( auto* b : slots )
        {
            if( !b->isVisible() ) continue;
            b->setBounds( r.removeFromLeft( juce::jmin( 200, r.getWidth() / 5 + 20 ) ).reduced( 4, 4 ) );
        }
    }

    void paint( juce::Graphics& g ) override
    {
        g.setColour( sk().bg.darker( 0.25f ) );
        g.fillRect( getLocalBounds() );
        g.setColour( sk().line );
        g.drawHorizontalLine( 0, 0.f, (float)getWidth() );
        auto r = getLocalBounds().reduced( 14, 10 ).withWidth( 200 );
        g.setColour( sk().ink );
        g.setFont( obz::font( sk(), obz::Face::Heading, 14.f ) );
        g.drawText( title, r.removeFromTop( r.getHeight() / 2 ), juce::Justification::bottomLeft, true );
        g.setColour( sk().muted );
        g.setFont( obz::font( sk(), obz::Face::Label, 12.f ) );
        g.drawText( subtitle, r, juce::Justification::topLeft, true );
    }

private:
    ClipGrid& view;
    juce::Slider level; // a send bus's return level
    juce::OwnedArray<juce::TextButton> slots;
    juce::String title, subtitle;
    MixKnobs mixKnobs;
public:
    void repaintLive() { mixKnobs.repaintLive(); }
};

// ================================================================================================
// The view
// ================================================================================================
ClipGrid::ClipGrid( StudioApp& a )
    : app( a ), keyboard( a.engine.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard )
{
    setLookAndFeel( &look );
    button( playB, "Play", "Start / stop the clock (clips you launched start with it)" ).onClick = [this] { engine().isPlaying() ? engine().stop() : engine().play(); };
    button( stopB, "Stop", "Stop everything (what is recording is kept)" ).onClick = [this] { engine().stop(); };
    button( recB, "Rec", "Session record: armed tracks record a new clip in the picked scene (MIDI clips that play: overdub)" ).onClick = [this] { engine().sessionRecord(); };
    recB.setColour( juce::TextButton::buttonOnColourId, recRed );
    button( takeB, "Take", "Record everything you hear to a take (32-bit WAV), then Export it as WAV / MP3" ).onClick = [this] { app.toggleTake(); };
    takeB.setColour( juce::TextButton::buttonOnColourId, recRed );
    button( clickB, "Click", "Metronome" ).onClick = [this] { engine().setMetronome( !engine().metronome() ); syncTop(); };
    button( countB, "Count-in", "One bar of click before recording starts (when the clock is stopped)" ).onClick = [this] { engine().setCountIn( !engine().countInOn() ); syncTop(); };
    button( tapB, "Tap", "Tap tempo (audio clips stretch to it)" ).onClick = [this] { engine().tapTempo(); };
    button( sessionB, "Session", "New, open, save as" ).onClick = [this] { sessionMenu(); };
    button( saveB, "Save", "Save this session (clips, recordings, instruments, mixer)" ).onClick = [this] { saveSession(); };
    saveB.setColour( juce::TextButton::buttonColourId, sk().accent.withAlpha( 0.35f ) );
    button( openB, "Open", "Open a saved session" ).onClick = [this] { openMenu(); };
    setWantsKeyboardFocus( true );
    button( exportB, "Export", "Make a WAV, AIFF, FLAC or MP3 from a take" ).onClick = [this] { showPanel( makeExportPanel( app ), "Export", this ); };
    button( settingsB, "Settings", "Audio interface, inputs, sample rate, buffer size, recording quality" ).onClick = [this] { showPanel( makeSettingsPanel( app ), "Settings", this ); };
    button( pluginsB, "Plugins", "Find your AUv3 / AU / VST3 plugins" ).onClick = [this] { showPanel( makePluginManager( app ), "Plugins", this ); };
    button( addAudioB, "+ Audio", "Add an audio track (records your interface: guitar, keys, vocals)" ).onClick = [this] { addTrack( TrackType::Audio ); };
    button( addMidiB, "+ MIDI", "Add a MIDI track (plays an instrument)" ).onClick = [this] { addTrack( TrackType::Midi ); };
    button( undoB, "Undo", "Undo the last edit (clips, tracks, mixer, plugins).  Cmd+Z" ).onClick = [this] { app.undo(); syncUndo(); };
    button( redoB, "Redo", "Redo what you undid.  Shift+Cmd+Z" ).onClick = [this] { app.redo(); syncUndo(); };
    button( keysB, "Keys", "Show / hide the on-screen keyboard" ).onClick = [this] { showKeys = !showKeys; keysB.setToggleState( showKeys, juce::dontSendNotification ); resized(); };
    // transport icons, so Play / Stop / Rec stand out at a glance
    auto icon = []( juce::Button& b, const char* id, juce::Colour tint ) { b.getProperties().set( "obzIcon", id ); b.getProperties().set( "obzIconColour", (juce::int64)tint.getARGB() ); };
    icon( playB, "play", juce::Colour( 0xff5fd38d ) );
    icon( stopB, "stop", sk().ink );
    icon( recB, "rec", recRed );
    icon( takeB, "take", recRed );
    icon( tapB, "tap", sk().ink );
    icon( clickB, "metronome", sk().ink );
    icon( countB, "countin", sk().ink );
    icon( undoB, "undo", sk().ink );
    icon( redoB, "redo", sk().ink );

    addAndMakeVisible( tempo );
    tempo.setSliderStyle( juce::Slider::IncDecButtons );
    tempo.setIncDecButtonsMode( juce::Slider::incDecButtonsDraggable_Vertical );
    tempo.setTextBoxStyle( juce::Slider::TextBoxLeft, false, 70, 28 );
    tempo.setRange( 40.0, 240.0, 0.1 );
    tempo.setTextValueSuffix( " BPM" );
    tempo.setTooltip( "Tempo (drag or type). Locked while there are audio clips: no time-stretching yet" );
    tempo.onValueChange = [this] { if( !engine().setTempo( tempo.getValue() ) ) tempo.setValue( engine().tempo(), juce::dontSendNotification ); };

    addAndMakeVisible( quantize );
    for( auto [id, name] : { std::pair<int, const char*>{ 1, "Launch: now" }, { 2, "Launch: beat" }, { 3, "Launch: bar" }, { 4, "Launch: 2 bars" }, { 5, "Launch: 4 bars" } } ) quantize.addItem( name, id );
    quantize.setTooltip( "When clips start, stop and finish recording" );
    quantize.onChange = [this] { engine().setQuantize( (Quantize)( quantize.getSelectedId() - 1 ) ); };
    addAndMakeVisible( recLen );
    recLen.addItem( "Rec: open", 1 );
    for( int b : { 1, 2, 4, 8, 16 } ) recLen.addItem( "Rec: " + juce::String( b ) + ( b == 1 ? " bar" : " bars" ), b + 1 );
    recLen.setTooltip( "Open: press the clip again to finish. Or a fixed length that finishes by itself" );
    recLen.onChange = [this] { engine().setRecordBars( recLen.getSelectedId() - 1 ); };
    addAndMakeVisible( noteGrid );
    for( auto [id, name] : { std::pair<int, const char*>{ 1, "Notes: as played" }, { 2, "Notes: 1/8" }, { 3, "Notes: 1/16" }, { 4, "Notes: 1/32" } } ) noteGrid.addItem( name, id );
    noteGrid.setTooltip( "Record quantize for MIDI notes" );
    noteGrid.onChange = [this] { engine().setNoteGrid( (NoteGrid)( noteGrid.getSelectedId() - 1 ) ); };

    addAndMakeVisible( status );
    status.setFont( obz::font( sk(), obz::Face::Label, 13.f ) );
    status.setColour( juce::Label::textColourId, sk().muted );
    status.setJustificationType( juce::Justification::centredRight );

    addAndMakeVisible( viewport );
    viewport.setViewedComponent( &content, false );
    viewport.setScrollBarsShown( false, true );
    scenes = std::make_unique<SceneColumn>( *this );
    addAndMakeVisible( *scenes );
    deviceBar = std::make_unique<DeviceBar>( *this );
    addAndMakeVisible( *deviceBar );
    addChildComponent( keyboard );
    keyboard.setAvailableRange( 24, 108 );
    keyboard.setLowestVisibleKey( 48 );

    app.onSessionChanged = [this] { rebuild(); };
    app.onSceneOrTrackPicked = [this] { masterPicked = false; app.apc.masterPicked = false; deviceBar->sync(); };
    app.apc.onPicked = [this]( bool master ) { masterPicked = master; pickedBus = MasterTrack; deviceBar->sync(); scenes->sync(); };
    // the APC40's red box: the 8 tracks x 5 scenes its pads play
    content.over = [this]( juce::Graphics& g ) {
        if( !app.apc.isConnected() || engine().numTracks() == 0 ) return;
        const int t0 = app.apc.trackOffset(), w = juce::jmin( Apc40::Width, engine().numTracks() - t0 );
        if( w <= 0 ) return;
        const juce::Rectangle<int> box( t0 * StripW + 1, HeaderH - 3 + app.apc.sceneOffset() * CellH, w * StripW - 2, Apc40::Height * CellH + 2 );
        g.setColour( juce::Colour( 0xffe0463c ) );
        g.drawRect( box, 2 );
    };
    rebuild();
    setSize( 1280, 820 );
    startTimerHz( 30 );
}

ClipGrid::~ClipGrid()
{
    app.onSessionChanged = nullptr;
    app.onSceneOrTrackPicked = nullptr;
    app.apc.onPicked = nullptr;
    content.over = nullptr;
    setLookAndFeel( nullptr );
}

juce::TextButton& ClipGrid::button( juce::TextButton& b, const juce::String& text, const juce::String& tip )
{
    // transport and on/off buttons act the moment they're touched; the rest on release, like any app
    for( auto* fast : { &playB, &stopB, &recB, &takeB, &clickB, &countB, &tapB, &keysB } )
        if( &b == fast ) b.setTriggeredOnMouseDown( true );
    b.setButtonText( text );
    b.setTooltip( tip );
    addAndMakeVisible( b );
    return b;
}

void ClipGrid::rebuild()
{
    strips.clear();
    for( int t = 0; t < engine().numTracks(); ++t ) content.addAndMakeVisible( strips.add( new TrackStrip( *this, t ) ) );
    seenTracks = engine().numTracks();
    addAudioB.setEnabled( seenTracks < MaxTracks );
    addMidiB.setEnabled( seenTracks < MaxTracks );
    deviceBar->sync();
    scenes->sync();
    syncTop();
    resized();
    repaint();
}

void ClipGrid::syncUndo()
{
    seenSteps = app.history->steps();
    const bool u = app.history->canUndo(), r = app.history->canRedo();
    undoB.setEnabled( u );
    redoB.setEnabled( r );
    undoB.setTooltip( u ? "Undo " + app.history->undoName() + "  (Cmd+Z)" : juce::String( "Nothing to undo" ) );
    redoB.setTooltip( r ? "Redo " + app.history->redoName() + "  (Shift+Cmd+Z)" : juce::String( "Nothing to redo" ) );
}

void ClipGrid::syncTop()
{
    auto& e = engine();
    playB.setToggleState( e.isPlaying(), juce::dontSendNotification );
    playB.setButtonText( e.isPlaying() ? "Pause" : "Play" );
    playB.getProperties().set( "obzIcon", e.isPlaying() ? "pause" : "play" );
    takeB.setToggleState( e.isTakeRecording(), juce::dontSendNotification );
    clickB.setToggleState( e.metronome(), juce::dontSendNotification );
    countB.setToggleState( e.countInOn(), juce::dontSendNotification );
    bool recording = false;
    for( int t = 0; t < e.numTracks(); ++t )
        for( int s = 0; s < NumScenes; ++s ) recording |= e.clip( t, s ).state == ClipState::Recording || e.clip( t, s ).pending == Pending::Record;
    recB.setToggleState( recording, juce::dontSendNotification );
    if( !tempo.isMouseButtonDown() && !tempo.isMouseOverOrDragging() ) tempo.setValue( e.tempo(), juce::dontSendNotification );
    tempo.setEnabled( true ); // audio clips stretch to the tempo
    tapB.setEnabled( true );
    quantize.setSelectedId( (int)e.quantize() + 1, juce::dontSendNotification );
    recLen.setSelectedId( e.recordLength() + 1, juce::dontSendNotification );
    noteGrid.setSelectedId( (int)e.noteGrid_() + 1, juce::dontSendNotification );
}

void ClipGrid::timerCallback()
{
    auto& e = engine();
    if( e.numTracks() != seenTracks ) { rebuild(); return; }
    const int ch = e.changed.load();
    if( ch != seenChanged )
    {
        seenChanged = ch;
        for( auto* s : strips ) s->sync();
        scenes->sync();
        deviceBar->sync();
        syncTop();
        syncUndo();
    }
    else if( app.history->steps() != seenSteps ) syncUndo();
    if( app.statusSeq != seenStatus )
    {
        seenStatus = app.statusSeq;
        status.setText( app.status, juce::dontSendNotification );
    }
    else if( status.getText().isNotEmpty() && juce::Time::getMillisecondCounter() - app.statusTime > 8000 ) status.setText( {}, juce::dontSendNotification );
    for( auto* s : strips ) s->repaintLive();
    scenes->repaintLive();
    deviceBar->repaintLive();
    if( const int apcBox = app.apc.isConnected() ? app.apc.trackOffset() * 16 + app.apc.sceneOffset() : -1; apcBox != seenApc )
    {
        seenApc = apcBox;
        content.repaint();
    }
    repaint( posArea );
    playB.setToggleState( e.isPlaying(), juce::dontSendNotification );
    saveB.setButtonText( app.isDirty() ? "Save *" : "Save" );
}

void ClipGrid::paint( juce::Graphics& g )
{
    obz::background( g, getLocalBounds(), sk() );
    auto top = topArea;
    obz::brand( g, top.reduced( 14, 0 ), sk(), "Studio " OBZ_STUDIO_VERSION, sk().accent, 18.f );

    auto& e = engine();
    auto r = posArea.toFloat();
    g.setColour( sk().field );
    g.fillRoundedRectangle( r, 6.f );
    juce::String pos = e.isPlaying() ? ( e.bar() < 0 ? juce::String( "Count-in " ) + juce::String( e.beat() ) : juce::String( e.bar() ) + " . " + juce::String( e.beat() ) ) : juce::String( "1 . 1" );
    g.setColour( e.isPlaying() ? sk().ink : sk().muted );
    g.setFont( obz::font( sk(), obz::Face::Lcd, 20.f ) );
    g.drawText( pos, r.withTrimmedBottom( 14 ), juce::Justification::centred );
    g.setFont( obz::font( sk(), obz::Face::Label, 10.f ) );
    g.setColour( sk().muted );
    juce::String sub = "CPU " + juce::String( juce::roundToInt( app.cpu() * 100 ) ) + "%  mem " + juce::String( juce::roundToInt( e.memoryUsed() * 100 ) ) + "%";
    if( e.isTakeRecording() ) sub = "TAKE " + juce::String( (int)e.takeSeconds() / 60 ) + ":" + juce::String( (int)e.takeSeconds() % 60 ).paddedLeft( '0', 2 );
    g.drawText( sub, r.withTrimmedTop( 26 ), juce::Justification::centred );

    g.setColour( sk().line );
    g.drawHorizontalLine( topArea.getBottom() - 1, 0.f, (float)getWidth() );
    g.drawHorizontalLine( topArea.getBottom() + 47, 0.f, (float)getWidth() );
    if( e.numTracks() == 0 )
    {
        g.setColour( sk().muted );
        g.setFont( obz::font( sk(), obz::Face::Display, 26.f ) );
        g.drawText( "Add a track: + Audio (guitar, keys, vocals) or + MIDI (instruments)", viewport.getBounds(), juce::Justification::centred );
    }
}

void ClipGrid::resized()
{
    auto r = getLocalBounds().withTrimmedTop( obz::topSafeInset( *this ) ); // iPad: below the status bar
    topArea = r.removeFromTop( 52 );
    auto t = topArea.reduced( 8, 9 );
    t.removeFromLeft( obz::brandWidth( sk(), "Studio " OBZ_STUDIO_VERSION, 18.f, topArea.getHeight() ) + 14 ); // logo + name
    auto place = [&t]( juce::Component& c, int w ) { c.setBounds( t.removeFromLeft( w ) ); t.removeFromLeft( 6 ); };
    place( playB, 84 );
    place( stopB, 76 );
    place( recB, 70 );
    place( takeB, 76 );
    t.removeFromLeft( 6 );
    posArea = t.removeFromLeft( 120 );
    t.removeFromLeft( 10 );
    place( tempo, 150 );
    place( tapB, 66 );
    place( clickB, 74 );
    place( countB, 98 );
    t.removeFromLeft( 4 );
    status.setBounds( t ); // the rest of the top bar: what just happened

    // second bar: tracks and recording on the left, the session (always in view) on the right
    auto bar2 = r.removeFromTop( 48 ).reduced( 8, 9 );
    auto placeR = [&bar2]( juce::Component& c, int w ) { c.setBounds( bar2.removeFromRight( w ) ); bar2.removeFromRight( 6 ); };
    placeR( settingsB, 76 );
    placeR( pluginsB, 70 );
    placeR( exportB, 66 );
    placeR( sessionB, 72 );
    placeR( openB, 60 );
    placeR( saveB, 64 );
    bar2.removeFromRight( 6 );
    placeR( redoB, 76 );
    placeR( undoB, 76 );
    auto place2 = [&bar2]( juce::Component& c, int w ) { c.setBounds( bar2.removeFromLeft( w ) ); bar2.removeFromLeft( 6 ); };
    place2( addAudioB, 76 );
    place2( addMidiB, 70 );
    bar2.removeFromLeft( 10 );
    place2( quantize, 130 );
    place2( recLen, 120 );
    place2( noteGrid, 140 );
    place2( keysB, 54 );

    if( showKeys ) keyboard.setBounds( r.removeFromBottom( 90 ) );
    keyboard.setVisible( showKeys );
    deviceBar->setBounds( r.removeFromBottom( 60 ) );
    scenes->setBounds( r.removeFromRight( SceneW ) );
    viewport.setBounds( r );
    const int h = juce::jmax( gridH() + MixerH, r.getHeight() - ( viewport.isHorizontalScrollBarShown() ? 10 : 0 ) );
    content.setSize( juce::jmax( r.getWidth(), StripW * strips.size() ), h );
    for( int i = 0; i < strips.size(); ++i ) strips[i]->setBounds( i * StripW, 0, StripW, h );
}

// ---- actions --------------------------------------------------------------------------------------

void ClipGrid::pickTrack( int t )
{
    masterPicked = false;
    app.apc.masterPicked = false;
    engine().selectTrack( t );
    deviceBar->sync();
}

void ClipGrid::addTrack( TrackType type )
{
    const int t = engine().addTrack( type );
    if( t < 0 ) { app.say( "16 tracks is the limit for now" ); return; }
    app.history->trackAdded( t );
    if( type == TrackType::Midi )
        app.host->createInternal( "epiano", [this, t]( std::unique_ptr<juce::AudioProcessor> p, const juce::String& ) { app.putPlugin( t, InstrumentSlot, std::move( p ), false ); deviceBar->sync(); } );
    pickTrack( t );
    rebuild();
    viewport.setViewPosition( juce::jmax( 0, content.getWidth() - viewport.getWidth() ), 0 );
}

void ClipGrid::askWhatsPluggedIn( int t, const juce::String& inputName )
{
    if( engine().processor( t, 0 ) != nullptr ) return; // already set up: leave it alone
    // what to load, and which of its starting sounds
    struct Choice { const char* label; const char* id; const char* sound; };
    static const Choice choices[] = {
        { "Electric guitar", "amp", "Neo Soul Clean" },
        { "Bass guitar", "amp", "Round Bass" },
        { "Vocal mic", "preamp", "Warm Vocal" },
        { "Acoustic guitar or instrument mic", "preamp", "Acoustic Guitar" },
    };
    juce::PopupMenu m;
    m.addSectionHeader( "What's plugged into " + inputName + "?" );
    for( int i = 0; i < (int)std::size( choices ); ++i ) m.addItem( i + 1, choices[i].label );
    m.addItem( 99, "Keys, drum machine or line (nothing added)" );
    m.showMenuAsync( menuAt( strips[t] ), [this, t]( int r ) {
        if( r < 1 || r > (int)std::size( choices ) ) return;
        const auto& c = choices[r - 1];
        app.host->createInternal( c.id, [this, t, sound = juce::String( c.sound )]( std::unique_ptr<juce::AudioProcessor> p, const juce::String& ) {
            if( p == nullptr ) return;
            for( int i = 0; i < p->getNumPrograms(); ++i )
                if( p->getProgramName( i ) == sound ) { p->setCurrentProgram( i ); break; }
            app.putPlugin( t, 0, std::move( p ) );
            pickTrack( t );
            app.say( "Ready: arm the track to play through it. Change the sound in its first effect slot." );
        } );
    } );
}

void ClipGrid::askName( const juce::String& title, const juce::String& start, std::function<void( juce::String )> done )
{
    auto* w = new juce::AlertWindow( title, {}, juce::MessageBoxIconType::NoIcon, this );
    w->addTextEditor( "name", start );
    w->addButton( "OK", 1, juce::KeyPress( juce::KeyPress::returnKey ) );
    w->addButton( "Cancel", 0, juce::KeyPress( juce::KeyPress::escapeKey ) );
    w->enterModalState( true, juce::ModalCallbackFunction::create( [w, done]( int r ) {
        if( r == 1 ) done( w->getTextEditorContents( "name" ).trim() );
    } ), true );
}

void ClipGrid::trackMenu( int t )
{
    juce::PopupMenu m;
    m.addSectionHeader( engine().trackName( t ) );
    m.addItem( 1, "Rename..." );
    m.addItem( 5, "Colour..." ); // its own menu: a submenu opens late on a touch screen
    m.addItem( 2, "Move left", t > 0 );
    m.addItem( 3, "Move right", t < engine().numTracks() - 1 );
    m.addSeparator();
    m.addItem( 4, "Delete track" );
    m.showMenuAsync( menuAt( strips[t] ), [this, t]( int r ) {
        auto& e = engine();
        if( r == 1 ) askName( "Track name", e.trackName( t ), [this, t]( juce::String n ) { if( n.isNotEmpty() ) engine().setTrackName( t, n ); } );
        else if( r == 5 )
        {
            juce::PopupMenu colours;
            for( int i = 0; i < 12; ++i ) colours.addColouredItem( 100 + i, "Colour " + juce::String( i + 1 ), defaultTrackColour( i ) );
            colours.showMenuAsync( menuAt( strips[t] ), [this, t]( int c ) { if( c >= 100 ) engine().setTrackColour( t, defaultTrackColour( c - 100 ) ); } );
        }
        else if( r == 2 && t > 0 ) { e.moveTrack( t, t - 1 ); app.history->trackMoved( t, t - 1 ); e.selectTrack( t - 1 ); rebuild(); }
        else if( r == 3 && t + 1 < e.numTracks() ) { e.moveTrack( t, t + 1 ); app.history->trackMoved( t, t + 1 ); e.selectTrack( t + 1 ); rebuild(); }
        else if( r == 4 ) { app.removeTrack( t ); rebuild(); }
    } );
}

void ClipGrid::clipMenu( int t, int s )
{
    auto& e = engine();
    const auto st = e.clip( t, s );
    const bool audioTrack = e.trackType( t ) == TrackType::Audio;
    juce::PopupMenu m;
    m.addSectionHeader( e.trackName( t ) + ", scene " + juce::String( s + 1 ) );
    const bool has = st.state != ClipState::Empty && st.state != ClipState::Recording;
    if( has )
    {
        m.addItem( 7, st.midi ? "Edit notes..." : "Edit audio..." );
        m.addItem( 1, "Rename..." );
        m.addItem( 2, "Duplicate (into the next empty slot)" );
        if( !st.midi )
        {
            m.addItem( 5, "Export clip as WAV" );
            m.addItem( 6, "Send to OB SPL3000 (next empty pad)" );
        }
        m.addSeparator();
        m.addItem( 3, "Delete" );
    }
    if( audioTrack && st.state != ClipState::Recording ) m.addItem( 4, "Import audio file..." );
    if( m.getNumItems() <= 1 ) m.addItem( -1, "Empty slot (arm the track and tap to record)", false );
    m.showMenuAsync( menuAt( strips[t] ), [this, t, s]( int r ) {
        auto& en = engine();
        if( r == 1 ) askName( "Clip name", en.clipName( t, s ), [this, t, s]( juce::String n ) { engine().setClipName( t, s, n ); } );
        else if( r == 2 ) en.duplicateClip( t, s );
        else if( r == 7 ) showPanel( makeClipEditor( app, t, s ), "Edit clip", this );
        else if( r == 3 ) en.deleteClip( t, s );
        else if( r == 4 )
        {
            auto chooser = std::make_shared<juce::FileChooser>( "Import audio", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg;*.m4a;*.caf" );
            chooser->launchAsync( juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this, t, s, chooser]( const juce::FileChooser& fc ) {
                if( fc.getResult() != juce::File() ) importInto( t, s, fc.getResult() );
            } );
        }
        else if( r == 5 || r == 6 )
        {
            juce::AudioBuffer<float> audio;
            double beats = 0;
            if( !en.clipAudio( t, s, audio, beats ) ) return;
            auto name = en.clipName( t, s ).isNotEmpty() ? en.clipName( t, s ) : en.trackName( t ) + " " + juce::String( s + 1 );
            if( r == 5 )
            {
                ExportSettings es;
                es.bits = 24;
                es.sampleRate = en.sampleRate();
                auto f = app.exportsFolder().getChildFile( juce::File::createLegalFileName( name ) + ".wav" );
                app.exportsFolder().createDirectory();
                const auto err = exportBuffer( audio, en.sampleRate(), f, es );
                app.say( err.isEmpty() ? "Saved " + f.getFullPathName() : err );
                return;
            }
            for( int k = 0; k < en.numTracks(); ++k )
                if( auto* spl = dynamic_cast<SplProcessor*>( en.processor( k, InstrumentSlot ) ) )
                {
                    const int pad = spl->firstEmptyPad();
                    if( pad < 0 ) { app.say( "OB SPL3000: this bank has no empty pad" ); return; }
                    auto smp = std::make_shared<obzspl::Sample>();
                    smp->audio = audio;
                    smp->rate = en.sampleRate();
                    smp->name = name;
                    spl->engine.assignSample( pad, smp );
                    spl->selectPad( pad );
                    app.say( name + " is on OB SPL3000 pad " + juce::String( pad % 16 + 1 ) + " (" + en.trackName( k ) + ")" );
                    return;
                }
            app.say( "Put OB SPL3000 on a MIDI track first (its instrument slot)" );
        }
    } );
}

void ClipGrid::importInto( int t, int s, const juce::File& f )
{
    auto& e = engine();
    if( e.trackType( t ) != TrackType::Audio ) { app.say( "Audio files go on audio tracks" ); return; }
    juce::AudioBuffer<float> audio;
    if( !loadAudioFile( f, e.sampleRate(), audio, 600.0 ) ) { app.say( "Can't read " + f.getFileName() ); return; }
    if( e.setClipAudio( t, s, audio ) )
    {
        e.setClipName( t, s, f.getFileNameWithoutExtension() );
        app.say( "Imported " + f.getFileName() + " (plays at its own speed: no time-stretching yet)" );
    }
}

void ClipGrid::slotMenu( int track, int slot, juce::Component* near )
{
    auto& e = engine();
    const bool instrument = slot == InstrumentSlot;
    auto* p = e.processor( track, slot );
    auto pick = [this, track, slot, instrument]( int id ) {
        if( id == 0 ) return;
        if( id == PluginHost::ScanItem ) { showPanel( makePluginManager( app ), "Plugins", this ); return; }
        if( id == PluginHost::RemoveItem ) { app.putPlugin( track, slot, nullptr ); deviceBar->sync(); return; }
        app.say( "Loading..." );
        app.host->runMenuChoice( id, instrument, engine().sampleRate(), engine().blockSize(),
                                 [this, track, slot]( std::unique_ptr<juce::AudioProcessor> np, const juce::String& err ) {
                                     if( np == nullptr ) { app.say( "Couldn't load it: " + err ); return; }
                                     app.putPlugin( track, slot, std::move( np ) );
                                     app.say( {} );
                                     deviceBar->sync();
                                     app.showEditor( track, slot );
                                 } );
    };
    if( p == nullptr )
    {
        app.host->menu( instrument, false ).showMenuAsync( menuAt( near ), pick );
        return;
    }
    juce::PopupMenu m;
    m.addSectionHeader( app.host->displayName( p ) );
    m.addItem( 9100, "Open its screen" );
    m.addItem( 9101, e.bypass( track, slot ) ? "Turn on" : "Turn off (bypass)" );
    m.addItem( 9102, "Replace with..." ); // opens the list right away (a submenu waits on a touch screen)
    m.addSeparator();
    m.addItem( PluginHost::RemoveItem, "Remove" );
    juce::Component::SafePointer<juce::Component> where( near );
    m.showMenuAsync( menuAt( near ), [this, track, slot, pick, instrument, where]( int r ) {
        if( r == 9100 ) app.showEditor( track, slot );
        else if( r == 9101 ) { engine().setBypass( track, slot, !engine().bypass( track, slot ) ); deviceBar->sync(); }
        else if( r == 9102 ) app.host->menu( instrument, false ).showMenuAsync( menuAt( where.getComponent() ), pick );
        else pick( r );
    } );
}

void ClipGrid::sessionMenu()
{
    juce::PopupMenu m, recent;
    m.addSectionHeader( app.sessionName() + ( app.isDirty() ? " (changed)" : "" ) );
    m.addItem( 1, "New session" );
    const auto list = app.savedSessions();
    for( int i = 0; i < juce::jmin( 20, list.size() ); ++i ) recent.addItem( 100 + i, list[i].getFileName() );
    m.addSubMenu( "Open", recent, !list.isEmpty() );
    m.addItem( 2, "Save", app.sessionFolder != juce::File() );
    m.addItem( 3, "Save as..." );
    m.addSeparator();
    m.addItem( 4, "Show sessions folder", !obzIsIOS );
    m.showMenuAsync( menuAt( &sessionB ), [this, list]( int r ) {
        auto confirmThen = [this]( std::function<void()> f ) {
            if( !app.isDirty() ) { f(); return; }
            juce::AlertWindow::showAsync( juce::MessageBoxOptions().withTitle( "Unsaved changes" ).withMessage( "Forget the changes to " + app.sessionName() + "?" )
                                              .withButton( "Forget them" ).withButton( "Cancel" ).withAssociatedComponent( this ),
                                          [f]( int b ) { if( b == 1 ) f(); } );
        };
        if( r == 1 ) confirmThen( [this] { app.newSession(); } );
        else if( r >= 100 ) { auto f = list[r - 100]; confirmThen( [this, f] { app.open( f ); } ); }
        else if( r == 2 ) { const auto err = app.save(); app.say( err.isEmpty() ? "Saved " + app.sessionName() : err ); }
        else if( r == 3 )
            askName( "Save session as", app.sessionFolder == juce::File() ? juce::String( "My song" ) : app.sessionName(), [this]( juce::String n ) {
                if( n.isEmpty() ) return;
                const auto err = app.saveAs( n );
                app.say( err.isEmpty() ? "Saved " + app.sessionName() : err );
            } );
        else if( r == 4 ) app.sessionFolder.exists() ? app.sessionFolder.revealToUser() : juce::File( app.takesFolder().getParentDirectory() ).revealToUser();
    } );
}

void ClipGrid::saveSession()
{
    if( app.sessionFolder != juce::File() ) { const auto err = app.save(); app.say( err.isEmpty() ? "Saved " + app.sessionName() : err ); return; }
    askName( "Name this session", "My song", [this]( juce::String n ) {
        if( n.isEmpty() ) return;
        const auto err = app.saveAs( n );
        app.say( err.isEmpty() ? "Saved " + app.sessionName() + " (Session > Open brings it back)" : err );
    } );
}

void ClipGrid::openMenu()
{
    const auto list = app.savedSessions();
    juce::PopupMenu m;
    m.addSectionHeader( list.isEmpty() ? "No saved sessions yet (press Save)" : "Open a session" );
    for( int i = 0; i < juce::jmin( 30, list.size() ); ++i )
        m.addItem( 100 + i, list[i].getFileName() + "   " + list[i].getChildFile( sessionfile::FileName ).getLastModificationTime().toString( true, true, false ) );
    m.showMenuAsync( menuAt( &openB ), [this, list]( int r ) {
        if( r < 100 ) return;
        const auto f = list[r - 100];
        if( !app.isDirty() ) { app.open( f ); return; }
        juce::AlertWindow::showAsync( juce::MessageBoxOptions().withTitle( "Unsaved changes" )
                                          .withMessage( app.sessionName() + " has changes. Save them before opening " + f.getFileName() + "?" )
                                          .withButton( "Save, then open" ).withButton( "Don't save" ).withButton( "Cancel" ).withAssociatedComponent( this ),
                                      [this, f]( int b ) {
                                          if( b == 0 ) return;
                                          if( b == 1 && app.sessionFolder != juce::File() ) app.save();
                                          else if( b == 1 ) { app.saveAs( "My song " + juce::Time::getCurrentTime().formatted( "%Y-%m-%d %H.%M" ) ); }
                                          app.open( f );
                                      } );
    } );
}

bool ClipGrid::keyPressed( const juce::KeyPress& k )
{
    if( k == juce::KeyPress( 's', juce::ModifierKeys::commandModifier, 0 ) ) { saveSession(); return true; }
    if( k == juce::KeyPress( 'z', juce::ModifierKeys::commandModifier, 0 ) ) { app.undo(); syncUndo(); return true; }
    if( k == juce::KeyPress( 'z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0 ) ) { app.redo(); syncUndo(); return true; }
    return false;
}

// ---- drag and drop (Mac) --------------------------------------------------------------------------

bool ClipGrid::isInterestedInFileDrag( const juce::StringArray& files )
{
    for( const auto& f : files )
        if( juce::File( f ).hasFileExtension( "wav;aif;aiff;flac;mp3;ogg;m4a;caf" ) ) return true;
    return false;
}

void ClipGrid::filesDropped( const juce::StringArray& files, int x, int y )
{
    const auto p = juce::Point<int>( x, y );
    for( auto* s : strips )
    {
        const auto local = s->getLocalPoint( this, p );
        if( !s->getLocalBounds().contains( local ) ) continue;
        int scene = s->sceneAt( local );
        if( scene < 0 ) scene = engine().selectedSceneIndex();
        for( const auto& f : files )
        {
            if( scene >= NumScenes ) break;
            importInto( s->t, scene++, juce::File( f ) );
        }
        return;
    }
    app.say( "Drop audio files on a clip slot of an audio track" );
}
