// SPDX-License-Identifier: AGPL-3.0-or-later

#include "ClipEditor.h"
#include "StudioApp.h"
#include "OBZSkin.h"

using namespace obzstudio;

namespace
{
const obz::Skin& sk() { return obz::studio(); }

// ================================================================================================
// MIDI: a piano roll
// ================================================================================================
struct Note { double start = 0, length = 0.25; int pitch = 60, velocity = 100, channel = 1; };

class PianoRoll : public juce::Component
{
public:
    static constexpr int RowH = 22, KeysW = 46, Lowest = 24, Highest = 108; // C1 .. C8

    std::vector<Note> notes;
    std::vector<MidiEvent> others; // controllers, pitch bend ...: kept as they are
    double beats = 4, grid = 0.25;
    float pxPerBeat = 90.f;
    juce::Colour colour;
    std::function<void()> changed;  // a gesture ended: write the clip
    double playhead = -1;           // in beats, -1 = not playing

    void load( const std::vector<MidiEvent>& events, double clipBeats )
    {
        beats = clipBeats > 0 ? clipBeats : 4.0;
        notes.clear();
        others.clear();
        std::map<int, size_t> open; // channel * 128 + pitch -> index in notes
        for( const auto& e : events )
        {
            juce::MidiMessage m( e.data, e.size );
            const int key = ( m.getChannel() - 1 ) * 128 + m.getNoteNumber();
            if( m.isNoteOn() )
            {
                if( auto it = open.find( key ); it != open.end() ) notes[it->second].length = juce::jmax( 0.01, e.beat - notes[it->second].start );
                Note n;
                n.start = e.beat;
                n.pitch = m.getNoteNumber();
                n.velocity = m.getVelocity();
                n.channel = m.getChannel();
                n.length = -1;
                open[key] = notes.size();
                notes.push_back( n );
            }
            else if( m.isNoteOff() )
            {
                if( auto it = open.find( key ); it != open.end() )
                {
                    auto& n = notes[it->second];
                    n.length = e.beat >= n.start ? e.beat - n.start : beats - n.start + e.beat; // wraps round the loop
                    open.erase( it );
                }
            }
            else others.push_back( e );
        }
        for( auto& n : notes )
            if( n.length < 0 ) n.length = juce::jmax( 0.01, beats - n.start );
        sizeToFit();
    }

    std::vector<MidiEvent> save() const
    {
        std::vector<MidiEvent> out = others;
        for( const auto& n : notes )
        {
            MidiEvent on, off;
            on.beat = juce::jlimit( 0.0, beats - 1.0e-4, n.start );
            auto mOn = juce::MidiMessage::noteOn( n.channel, n.pitch, (juce::uint8)juce::jlimit( 1, 127, n.velocity ) );
            std::memcpy( on.data, mOn.getRawData(), 3 );
            on.size = 3;
            double end = n.start + n.length;
            if( end >= beats ) end = std::fmod( end, beats ); // past the end: it ends after the loop goes round
            off.beat = juce::jlimit( 0.0, beats - 1.0e-4, end );
            auto mOff = juce::MidiMessage::noteOff( n.channel, n.pitch );
            std::memcpy( off.data, mOff.getRawData(), 3 );
            off.size = 3;
            out.push_back( on );
            out.push_back( off );
        }
        return out;
    }

    void sizeToFit() { setSize( KeysW + (int)std::ceil( beats * pxPerBeat ) + 2, ( Highest - Lowest + 1 ) * RowH ); }

    int rowY( int pitch ) const { return ( Highest - pitch ) * RowH; }
    int pitchAt( int y ) const { return juce::jlimit( Lowest, Highest, Highest - y / RowH ); }
    float xOf( double beat ) const { return (float)KeysW + (float)( beat * pxPerBeat ); }
    double beatAt( float x ) const { return juce::jmax( 0.0, (double)( x - (float)KeysW ) / pxPerBeat ); }
    double snap( double b ) const { return grid > 0 ? std::floor( b / grid + 1.0e-6 ) * grid : b; }
    juce::Rectangle<float> noteRect( const Note& n ) const
    {
        return { xOf( n.start ), (float)rowY( n.pitch ) + 1.f, juce::jmax( 6.f, (float)( n.length * pxPerBeat ) ), (float)RowH - 2.f };
    }
    int centreRow() const
    {
        if( notes.empty() ) return rowY( 60 );
        int sum = 0;
        for( auto& n : notes ) sum += n.pitch;
        return rowY( sum / (int)notes.size() );
    }

    void paint( juce::Graphics& g ) override
    {
        g.fillAll( sk().bg );
        const auto clip = g.getClipBounds();
        // rows
        for( int p = Lowest; p <= Highest; ++p )
        {
            const int y = rowY( p );
            if( y + RowH < clip.getY() || y > clip.getBottom() ) continue;
            const bool black = juce::MidiMessage::isMidiNoteBlack( p );
            g.setColour( black ? sk().bg.darker( 0.25f ) : sk().field.withAlpha( 0.35f ) );
            g.fillRect( KeysW, y, getWidth() - KeysW, RowH );
            // the keys on the left
            g.setColour( black ? juce::Colour( 0xff22252c ) : juce::Colour( 0xffd9dbe3 ) );
            g.fillRect( 0, y, KeysW - 2, RowH - 1 );
            if( p % 12 == 0 )
            {
                g.setColour( juce::Colour( 0xff22252c ) );
                g.setFont( obz::font( sk(), obz::Face::Label, 11.f ) );
                g.drawText( juce::MidiMessage::getMidiNoteName( p, true, true, 3 ), 2, y, KeysW - 6, RowH, juce::Justification::centredRight );
                g.setColour( sk().line.withAlpha( 0.6f ) );
                g.drawHorizontalLine( y + RowH - 1, (float)KeysW, (float)getWidth() );
            }
        }
        // beats and bars
        for( double b = 0; b <= beats + 1.0e-6; b += grid )
        {
            const bool bar = std::fmod( b, 4.0 ) < 1.0e-6, beat = std::fmod( b, 1.0 ) < 1.0e-6;
            g.setColour( bar ? sk().ink.withAlpha( 0.35f ) : beat ? sk().line : sk().line.withAlpha( 0.35f ) );
            g.drawVerticalLine( (int)xOf( b ), (float)clip.getY(), (float)clip.getBottom() );
        }
        // notes
        for( size_t i = 0; i < notes.size(); ++i )
        {
            const auto r = noteRect( notes[i] );
            if( !r.toNearestInt().intersects( clip ) ) continue;
            const float a = 0.45f + 0.55f * (float)notes[i].velocity / 127.f;
            g.setColour( ( (int)i == dragging ? colour.brighter( 0.3f ) : colour ).withAlpha( a ) );
            g.fillRoundedRectangle( r, 3.f );
            g.setColour( sk().bg.withAlpha( 0.6f ) );
            g.fillRect( r.withLeft( r.getRight() - 4.f ).reduced( 0.f, 4.f ) ); // the handle for the length
        }
        if( playhead >= 0 )
        {
            g.setColour( sk().ink );
            g.drawVerticalLine( (int)xOf( playhead ), (float)clip.getY(), (float)clip.getBottom() );
        }
    }

    void mouseDown( const juce::MouseEvent& e ) override
    {
        moved = false;
        dragging = -1;
        const auto p = e.position;
        if( p.x < KeysW ) return;
        for( int i = (int)notes.size() - 1; i >= 0; --i )
            if( noteRect( notes[(size_t)i] ).expanded( 0.f, 1.f ).contains( p ) )
            {
                dragging = i;
                const auto r = noteRect( notes[(size_t)i] );
                resizing = p.x > r.getRight() - juce::jmin( 16.f, r.getWidth() * 0.4f );
                fresh = false;
                startNote = notes[(size_t)i];
                return;
            }
        // empty: a new note, one grid step long (drag to make it longer)
        Note n;
        n.start = juce::jmin( snap( beatAt( p.x ) ), beats - grid );
        n.length = grid;
        n.pitch = pitchAt( (int)p.y );
        n.velocity = lastVelocity;
        notes.push_back( n );
        dragging = (int)notes.size() - 1;
        resizing = true;
        fresh = true;
        startNote = n;
        repaint();
    }

    void mouseDrag( const juce::MouseEvent& e ) override
    {
        if( dragging < 0 ) return;
        if( e.getDistanceFromDragStart() > 5 ) moved = true;
        if( !moved ) return;
        auto& n = notes[(size_t)dragging];
        const double d = ( e.position.x - e.mouseDownPosition.x ) / pxPerBeat;
        if( resizing )
        {
            const double end = juce::jmax( startNote.start + grid * 0.5, snap( startNote.start + startNote.length + d + grid * 0.5 ) );
            n.length = juce::jmin( end, beats ) - n.start;
            n.length = juce::jmax( grid > 0 ? grid : 0.05, n.length );
        }
        else
        {
            n.start = juce::jlimit( 0.0, beats - grid, snap( startNote.start + d + grid * 0.5 ) );
            n.pitch = pitchAt( (int)e.position.y );
        }
        repaint();
    }

    void mouseUp( const juce::MouseEvent& ) override
    {
        if( dragging < 0 ) return;
        if( !moved && !fresh ) notes.erase( notes.begin() + dragging ); // a tap on a note removes it
        else lastVelocity = notes[(size_t)dragging].velocity;
        dragging = -1;
        repaint();
        if( changed ) changed();
    }

private:
    int dragging = -1, lastVelocity = 100;
    bool resizing = false, moved = false, fresh = false;
    Note startNote;
};

// ================================================================================================
// Audio: trim, fades, gain, reverse
// ================================================================================================
class Waveform : public juce::Component
{
public:
    juce::AudioBuffer<float> original;     // as it was when the editor opened
    double beats = 4;                       // of the original
    int start = 0, end = 0, fadeIn = 0, fadeOut = 0;
    float gainDb = 0.f;
    bool reverse = false, snapOn = true;
    juce::Colour colour;
    std::function<void()> changed;
    double playhead = -1;                   // 0..1 of the edited clip

    void load( const juce::AudioBuffer<float>& a, double b )
    {
        original.makeCopyOf( a );
        beats = b;
        start = 0;
        end = a.getNumSamples();
        fadeIn = fadeOut = 0;
        gainDb = 0.f;
        reverse = false;
        makePeaks();
    }

    double samplesPerBeat() const { return beats > 0 ? original.getNumSamples() / beats : 48000.0; }
    double editedBeats() const { return ( end - start ) / samplesPerBeat(); }

    juce::AudioBuffer<float> render() const
    {
        const int len = juce::jmax( 1, end - start );
        juce::AudioBuffer<float> out( 2, len );
        for( int ch = 0; ch < 2; ++ch )
            out.copyFrom( ch, 0, original, juce::jmin( ch, original.getNumChannels() - 1 ), start, len );
        if( reverse ) out.reverse( 0, len );
        out.applyGain( juce::Decibels::decibelsToGain( gainDb ) );
        if( fadeIn > 0 ) out.applyGainRamp( 0, juce::jmin( fadeIn, len ), 0.f, 1.f );
        if( fadeOut > 0 ) { const int f = juce::jmin( fadeOut, len ); out.applyGainRamp( len - f, f, 1.f, 0.f ); }
        return out;
    }

    void paint( juce::Graphics& g ) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour( sk().bg.darker( 0.2f ) );
        g.fillRoundedRectangle( r, 6.f );
        const int n = original.getNumSamples();
        if( n == 0 || peaks.empty() ) return;
        // beats
        for( double b = 0; b <= beats + 1.0e-6; b += 1.0 )
        {
            g.setColour( std::fmod( b, 4.0 ) < 1.0e-6 ? sk().ink.withAlpha( 0.3f ) : sk().line.withAlpha( 0.6f ) );
            g.drawVerticalLine( (int)xOf( (int)( b * samplesPerBeat() ) ), r.getY(), r.getBottom() );
        }
        // the wave
        const float mid = r.getCentreY(), h = r.getHeight() * 0.45f;
        for( int x = 0; x < (int)peaks.size(); ++x )
        {
            const int s = (int)( (double)x / (double)peaks.size() * n );
            const bool in = s >= start && s < end;
            g.setColour( in ? colour : sk().muted.withAlpha( 0.35f ) );
            g.drawVerticalLine( x, mid - peaks[(size_t)x] * h, mid + peaks[(size_t)x] * h + 1.f );
        }
        // trimmed-off parts, fades, handles
        g.setColour( juce::Colours::black.withAlpha( 0.45f ) );
        g.fillRect( r.withRight( xOf( start ) ) );
        g.fillRect( r.withLeft( xOf( end ) ) );
        g.setColour( sk().ink );
        juce::Path fades;
        fades.startNewSubPath( xOf( start ), r.getBottom() );
        fades.lineTo( xOf( start + fadeIn ), r.getY() );
        fades.lineTo( xOf( end - fadeOut ), r.getY() );
        fades.lineTo( xOf( end ), r.getBottom() );
        g.strokePath( fades, juce::PathStrokeType( 1.5f ) );
        for( int x : { (int)xOf( start ), (int)xOf( end ) } )
        {
            g.setColour( sk().accent );
            g.fillRect( x - 2, 0, 4, getHeight() );
            g.fillRoundedRectangle( (float)x - 9.f, r.getBottom() - 30.f, 18.f, 30.f, 4.f ); // easy to grab
        }
        for( float x : { xOf( start + fadeIn ), xOf( end - fadeOut ) } )
        {
            g.setColour( sk().ink );
            g.fillEllipse( x - 8.f, r.getY() + 2.f, 16.f, 16.f );
        }
        if( playhead >= 0 )
        {
            g.setColour( sk().ink.withAlpha( 0.8f ) );
            g.drawVerticalLine( (int)xOf( start + (int)( playhead * ( end - start ) ) ), r.getY(), r.getBottom() );
        }
    }

    void resized() override { makePeaks(); }

    void mouseDown( const juce::MouseEvent& e ) override
    {
        const float x = e.position.x;
        auto near = [x]( float hx ) { return std::abs( x - hx ) < 22.f; };
        what = None;
        if( e.position.y < 34.f && near( xOf( start + fadeIn ) ) ) what = FadeIn;
        else if( e.position.y < 34.f && near( xOf( end - fadeOut ) ) ) what = FadeOut;
        else if( std::abs( x - xOf( start ) ) <= std::abs( x - xOf( end ) ) ) what = near( xOf( start ) ) ? Start : None;
        else what = near( xOf( end ) ) ? End : None;
    }

    void mouseDrag( const juce::MouseEvent& e ) override
    {
        if( what == None ) return;
        const int n = original.getNumSamples();
        int s = juce::jlimit( 0, n, sampleAt( e.position.x ) );
        const int minLen = juce::jmax( 64, (int)( samplesPerBeat() / 16 ) );
        if( snapOn && ( what == Start || what == End ) )
        {
            const double step = samplesPerBeat() / 4.0; // 1/16 notes
            s = juce::jlimit( 0, n, (int)std::llround( std::round( s / step ) * step ) );
        }
        if( what == Start ) start = juce::jlimit( 0, end - minLen, s );
        else if( what == End ) end = juce::jlimit( start + minLen, n, s );
        else if( what == FadeIn ) fadeIn = juce::jlimit( 0, ( end - start ) / 2, s - start );
        else if( what == FadeOut ) fadeOut = juce::jlimit( 0, ( end - start ) / 2, end - s );
        repaint();
    }

    void mouseUp( const juce::MouseEvent& ) override
    {
        if( what != None && changed ) changed();
        what = None;
    }

private:
    enum What { None, Start, End, FadeIn, FadeOut } what = None;
    std::vector<float> peaks;

    float xOf( int sample ) const { return original.getNumSamples() > 0 ? (float)sample / (float)original.getNumSamples() * (float)getWidth() : 0.f; }
    int sampleAt( float x ) const { return (int)std::llround( x / juce::jmax( 1.f, (float)getWidth() ) * original.getNumSamples() ); }

    void makePeaks()
    {
        const int w = juce::jmax( 1, getWidth() ), n = original.getNumSamples();
        peaks.assign( (size_t)w, 0.f );
        if( n == 0 ) return;
        for( int x = 0; x < w; ++x )
        {
            const int a = (int)( (double)x / w * n ), b = juce::jmax( a + 1, (int)( (double)( x + 1 ) / w * n ) );
            float m = 0.f;
            for( int ch = 0; ch < original.getNumChannels(); ++ch ) m = juce::jmax( m, original.getMagnitude( ch, a, juce::jmin( b, n ) - a ) );
            peaks[(size_t)x] = juce::jmin( 1.f, m );
        }
    }
};

// ================================================================================================
// The editor
// ================================================================================================
class ClipEditor : public juce::Component, private juce::Timer
{
public:
    ClipEditor( StudioApp& a, int track, int scene ) : app( a ), t( track ), s( scene )
    {
        setLookAndFeel( &look );
        auto& e = app.engine;
        midi = e.trackType( t ) == TrackType::Midi;
        const auto col = e.trackColour( t );
        version = e.clipVersion( t, s );

        for( auto* b : { &oneB, &twoB, &threeB, &fourB } ) addAndMakeVisible( b );
        if( midi )
        {
            double beats = 0;
            roll.load( e.clipMidi( t, s, beats ), beats );
            roll.pxPerBeat = juce::jlimit( 45.f, 200.f, 880.f / (float)roll.beats ); // the whole clip fits at first
            roll.sizeToFit();
            roll.colour = col;
            roll.changed = [this] { commit(); };
            view.setViewedComponent( &roll, false );
            view.setScrollBarsShown( true, true );
            addAndMakeVisible( view );
            for( auto [label, g] : { std::pair{ "1/4", 1.0 }, { "1/8", 0.5 }, { "1/16", 0.25 }, { "1/32", 0.125 } } )
                gridBox.addItem( juce::String( "Grid " ) + label, (int)std::lround( 1.0 / g * 4 ) );
            gridBox.setSelectedId( 16, juce::dontSendNotification );
            gridBox.onChange = [this] { roll.grid = 4.0 / gridBox.getSelectedId(); roll.repaint(); };
            addAndMakeVisible( gridBox );
            for( int bars : { 1, 2, 4, 8, 16 } ) lengthBox.addItem( juce::String( bars ) + ( bars == 1 ? " bar" : " bars" ), bars * 4 );
            const int beatsNow = (int)std::lround( roll.beats );
            if( lengthBox.indexOfItemId( beatsNow ) < 0 ) lengthBox.addItem( juce::String( roll.beats / 4.0, 2 ) + " bars", beatsNow );
            lengthBox.setSelectedId( beatsNow, juce::dontSendNotification );
            lengthBox.onChange = [this] { roll.beats = lengthBox.getSelectedId(); roll.sizeToFit(); commit(); };
            addAndMakeVisible( lengthBox );
            oneB.setButtonText( "Quantize" );
            oneB.setTooltip( "Move every note to the grid" );
            oneB.onClick = [this] { for( auto& n : roll.notes ) n.start = juce::jlimit( 0.0, roll.beats - roll.grid, std::round( n.start / roll.grid ) * roll.grid ); roll.repaint(); commit(); };
            twoB.setButtonText( "Octave -" );
            twoB.onClick = [this] { for( auto& n : roll.notes ) n.pitch = juce::jmax( 0, n.pitch - 12 ); roll.repaint(); commit(); };
            threeB.setButtonText( "Octave +" );
            threeB.onClick = [this] { for( auto& n : roll.notes ) n.pitch = juce::jmin( 127, n.pitch + 12 ); roll.repaint(); commit(); };
            fourB.setButtonText( "Zoom" );
            fourB.setTooltip( "Wider / narrower" );
            fourB.onClick = [this] { roll.pxPerBeat = roll.pxPerBeat >= 200.f ? 45.f : roll.pxPerBeat * 2.f; roll.sizeToFit(); };
            hint.setText( "Tap: add a note   Tap a note: remove it   Drag: move   Drag its right edge: longer / shorter", juce::dontSendNotification );
        }
        else
        {
            juce::AudioBuffer<float> audio;
            double beats = 0;
            e.clipAudio( t, s, audio, beats );
            wave.load( audio, beats );
            wave.colour = col;
            wave.changed = [this] { commit(); };
            addAndMakeVisible( wave );
            oneB.setButtonText( "Snap" );
            oneB.setClickingTogglesState( true );
            oneB.setToggleState( true, juce::dontSendNotification );
            oneB.setTooltip( "Trim on 1/16 notes" );
            oneB.onClick = [this] { wave.snapOn = oneB.getToggleState(); };
            twoB.setButtonText( "Reverse" );
            twoB.setClickingTogglesState( true );
            twoB.onClick = [this] { wave.reverse = twoB.getToggleState(); wave.repaint(); commit(); };
            threeB.setButtonText( "Normalise" );
            threeB.setTooltip( "Loudest peak to -1 dB" );
            threeB.onClick = [this] {
                float pk = 0.f;
                for( int ch = 0; ch < wave.original.getNumChannels(); ++ch ) pk = juce::jmax( pk, wave.original.getMagnitude( ch, wave.start, wave.end - wave.start ) );
                if( pk > 1.0e-5f ) wave.gainDb = juce::Decibels::gainToDecibels( 0.891f / pk );
                gain.setValue( wave.gainDb, juce::dontSendNotification );
                commit();
            };
            fourB.setButtonText( "Reset" );
            fourB.setTooltip( "Back to how it was when you opened the editor" );
            fourB.onClick = [this] {
                wave.start = 0; wave.end = wave.original.getNumSamples(); wave.fadeIn = wave.fadeOut = 0; wave.gainDb = 0.f; wave.reverse = false;
                twoB.setToggleState( false, juce::dontSendNotification );
                gain.setValue( 0.0, juce::dontSendNotification );
                wave.repaint();
                commit();
            };
            gain.setSliderStyle( juce::Slider::LinearBar );
            gain.textFromValueFunction = []( double v ) { return "Gain " + juce::String( v, 1 ) + " dB"; };
            gain.setRange( -24.0, 12.0, 0.1 );
            gain.setValue( 0.0, juce::dontSendNotification );
            gain.updateText();
            gain.setDoubleClickReturnValue( true, 0.0 );
            gain.onDragEnd = [this] { commit(); };
            gain.onValueChange = [this] { wave.gainDb = (float)gain.getValue(); if( !gain.isMouseButtonDown() ) commit(); };
            addAndMakeVisible( gain );
            hint.setText( "Drag the blue handles to trim (start / end), the round ones at the top for fades", juce::dontSendNotification );
        }
        hint.setFont( obz::font( sk(), obz::Face::Label, 13.f ) );
        hint.setColour( juce::Label::textColourId, sk().muted );
        addAndMakeVisible( hint );
        setSize( 980, 560 );
        if( midi ) view.setViewPosition( 0, juce::jmax( 0, roll.centreRow() - 200 ) );
        startTimerHz( 20 );
    }

    ~ClipEditor() override { setLookAndFeel( nullptr ); }

    void resized() override
    {
        auto r = getLocalBounds().reduced( 10 );
        auto bar = r.removeFromTop( 36 );
        if( midi )
        {
            gridBox.setBounds( bar.removeFromLeft( 120 ).reduced( 0, 2 ) );
            bar.removeFromLeft( 8 );
            lengthBox.setBounds( bar.removeFromLeft( 110 ).reduced( 0, 2 ) );
            bar.removeFromLeft( 8 );
        }
        else
        {
            gain.setBounds( bar.removeFromLeft( 200 ).reduced( 0, 4 ) );
            bar.removeFromLeft( 8 );
        }
        for( auto* b : { &oneB, &twoB, &threeB, &fourB } ) { b->setBounds( bar.removeFromLeft( 100 ).reduced( 0, 2 ) ); bar.removeFromLeft( 6 ); }
        hint.setBounds( r.removeFromBottom( 24 ) );
        r.removeFromTop( 6 );
        if( midi ) view.setBounds( r );
        else wave.setBounds( r );
    }

    void paint( juce::Graphics& g ) override { g.fillAll( sk().bg ); }

private:
    void commit()
    {
        auto& e = app.engine;
        if( e.clip( t, s ).state == ClipState::Empty ) { app.say( "That clip is gone" ); return; }
        if( midi ) e.editClipMidi( t, s, roll.save(), roll.beats );
        else e.editClipAudio( t, s, wave.render(), wave.editedBeats() );
        version = e.clipVersion( t, s );
    }

    void timerCallback() override
    {
        const auto st = app.engine.clip( t, s );
        const double p = st.state == ClipState::Playing ? st.progress : -1.0;
        if( midi ) { roll.playhead = p >= 0 ? p * roll.beats : -1; roll.repaint(); }
        else { wave.playhead = p; wave.repaint(); }
    }

    StudioApp& app;
    const int t, s;
    bool midi = false;
    juce::uint32 version = 0;
    obz::SkinLook look{ obz::studio() };
    PianoRoll roll;
    juce::Viewport view;
    Waveform wave;
    juce::ComboBox gridBox, lengthBox;
    juce::TextButton oneB, twoB, threeB, fourB;
    juce::Slider gain;
    juce::Label hint;
};
} // namespace

juce::Component* makeClipEditor( StudioApp& app, int track, int scene ) { return new ClipEditor( app, track, scene ); }
