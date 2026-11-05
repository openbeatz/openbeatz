// SPDX-License-Identifier: AGPL-3.0-or-later

#include "SynthsEditor.h"

#ifndef OBZ_VERSION
 #define OBZ_VERSION "1.0"
#endif

namespace
{
    const juce::Colour barBg{ 0xff141416 }, barLine{ 0xff3a3a40 }, cream{ 0xfff3ede2 }, dim{ 0xffa39d94 };
    // one colour per synth, picked from each synth's own screen
    const juce::Colour synthColour[] = { juce::Colour( 0xffff9f43 ), juce::Colour( 0xffff7b54 ), juce::Colour( 0xffe8b04a ),
                                         juce::Colour( 0xff63c5b5 ) };
}

SynthsEditor::SynthsEditor( SynthsProcessor& p ) : AudioProcessorEditor( p ), proc( p )
{
    for( int i = 0; i < SynthsProcessor::NumSynths; ++i )
    {
        auto& b = buttons[(size_t)i];
        b.setButtonText( SynthsProcessor::synthName( i ) );
        b.setTooltip( SynthsProcessor::synthBlurb( i ) );
        b.setClickingTogglesState( false );
        b.setRadioGroupId( 1 );
        b.setColour( juce::TextButton::buttonColourId, juce::Colour( 0xff26262a ) );
        b.setColour( juce::TextButton::buttonOnColourId, synthColour[i] );
        b.setColour( juce::TextButton::textColourOffId, cream );
        b.setColour( juce::TextButton::textColourOnId, juce::Colours::black );
        b.onClick = [this, i] { proc.selectSynth( i ); showSynth( i ); };
        addAndMakeVisible( b );
    }

    setResizable( true, true );
    setResizeLimits( 700, 520 + BarHeight, 1800, 1300 + BarHeight );
    setSize( 1100, 780 + BarHeight );

    seenChange = proc.synthChanged.load();
    showSynth( proc.getActiveSynth() );
    startTimerHz( 10 );
}

SynthsEditor::~SynthsEditor()
{
    stopTimer();
    inner.reset(); // the synth's own screen goes first (it tells its synth it has closed)
}

void SynthsEditor::showSynth( int index )
{
    if( index == shown ) return;
    if( inner ) removeChildComponent( inner.get() );
    inner.reset();

    shown = index;
    for( int i = 0; i < SynthsProcessor::NumSynths; ++i )
        buttons[(size_t)i].setToggleState( i == index, juce::dontSendNotification );

    inner.reset( proc.synth( index ).createEditorIfNeeded() );
    if( inner )
    {
        inner->setResizable( false, false ); // the whole window resizes instead (corner at the bottom right)
        addAndMakeVisible( *inner );
        inner->toBack();
    }
    resized();
    repaint();
}

void SynthsEditor::timerCallback()
{
    // follows a synth change that came from the host (e.g. a saved session loading)
    const int c = proc.synthChanged.load();
    if( c != seenChange )
    {
        seenChange = c;
        showSynth( proc.getActiveSynth() );
    }
}

void SynthsEditor::paint( juce::Graphics& g )
{
    g.fillAll( barBg );
    auto bar = getLocalBounds().removeFromTop( BarHeight );
    g.setColour( barLine );
    g.fillRect( bar.removeFromBottom( 1 ) );

    auto left = bar.reduced( 14, 0 );
    g.setColour( cream );
    g.setFont( juce::FontOptions( 19.f, juce::Font::bold ) );
    g.drawText( "OpenBeatz", left.removeFromLeft( 104 ), juce::Justification::centredLeft );
    g.setColour( dim );
    g.setFont( juce::FontOptions( 15.f ) );
    g.drawText( juce::String( "Synths " ) + OBZ_VERSION, left.removeFromLeft( 90 ), juce::Justification::centredLeft );

    if( juce::isPositiveAndBelow( shown, SynthsProcessor::NumSynths ) )
    {
        g.setColour( dim );
        g.setFont( juce::FontOptions( 13.f ) );
        g.drawText( SynthsProcessor::synthBlurb( shown ), bar.reduced( 14, 0 ), juce::Justification::centredRight );
    }
}

void SynthsEditor::resized()
{
    auto area = getLocalBounds();
    auto bar = area.removeFromTop( BarHeight ).reduced( 0, 7 );
    const int w = 92, gap = 8;
    const int total = SynthsProcessor::NumSynths * w + ( SynthsProcessor::NumSynths - 1 ) * gap;
    int x = juce::jmax( 210, ( getWidth() - total ) / 2 );
    for( auto& b : buttons )
    {
        b.setBounds( x, bar.getY(), w, bar.getHeight() );
        x += w + gap;
    }
    if( inner ) inner->setBounds( area );
}
