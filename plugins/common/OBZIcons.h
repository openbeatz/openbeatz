// SPDX-License-Identifier: AGPL-3.0-or-later
//
// OpenBeatz control icons: small line icons drawn next to each label so a panel can be read at a
// glance on stage. One set for every app; each icon takes the skin's colour. Drawn from SVG path
// data on a 24 x 24 grid (no image files). Paths with "|" are drawn as separate strokes; the
// envelope icons ("env-a/d/s/r") draw the whole envelope faint and their own stage thick.
// Preview of the whole set: /mnt/project-files/skins/openbeatz-skins-2.html

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <map>

namespace obz
{
    inline const char* iconData( const juce::String& id )
    {
        static const std::map<juce::String, const char*> table{
            { "saw", "M3 17L9 7v10l6-10v10l6-10" },
            { "square", "M3 16h4V8h5v8h5V8h4" },
            { "triangle", "M3 15l4.5-7 4.5 8 4.5-8 4.5 7" },
            { "sine", "M3 12c2-5 4.5-5 6 0s4 5 6 0 4-5 6 0" },
            { "pwm", "M3 17h4V8h3v9h11M12 5h6m-2-2 2 2-2 2" },
            { "noise", "M3 12l2-4 1.5 7 2-9 1.5 8 2-5 1.5 6 2-8 1.5 7 1.5-3" },
            { "sub", "M3 9c3-4 6-4 9 0s6 4 9 0M12 14v6m-2.5-2.5L12 20l2.5-2.5" },
            { "tune", "M9 3v7a3 3 0 0 0 6 0V3M12 13v8" },
            { "fine", "M12 4v16M7 8h10M9 12h6M10.5 16h3" },
            { "sync", "M10 14a4 4 0 0 0 5.7 0l3-3a4 4 0 0 0-5.7-5.7l-1 1M14 10a4 4 0 0 0-5.7 0l-3 3a4 4 0 0 0 5.7 5.7l1-1" },
            { "cutoff", "M3 8h8c3 0 4.5 2 5.5 5L19 20M11 4v16" },
            { "resonance", "M3 14h7c1.5 0 2-8 3.5-8s2 7 3 9l2.5 5" },
            { "envamt", "M3 19L8 6l4 7h4l3 6M17 4v5m-2.5-2.5h5" },
            { "hpf", "M21 8h-8c-3 0-4.5 2-5.5 5L5 20" },
            { "env-a", "M3 19L8 5l4 7h5l4 7|M3 19L8 5" },
            { "env-d", "M3 19L8 5l4 7h5l4 7|M8 5l4 7" },
            { "env-s", "M3 19L8 5l4 7h5l4 7|M12 12h5" },
            { "env-r", "M3 19L8 5l4 7h5l4 7|M17 12l4 7" },
            { "keytrack", "M3 15h18v5H3zM8 15v5M13 15v5M18 15v5M5 11l13-6m-3-.5L18 5l-.5 3" },
            { "rate", "M8 21h8L13.5 4h-3zM12 15l5-8" },
            { "lfo", "M3 12c2-5 4.5-5 6 0s4 5 6 0 4-5 6 0M3 20h18" },
            { "hourglass", "M7 3h10M7 21h10M8 3c0 6 8 6 8 9s-8 3-8 9M16 3c0 6-8 6-8 9s8 3 8 9" },
            { "glide", "M4 18c7 0 9-12 16-12M4 18m-1.5 0a1.5 1.5 0 1 0 3 0a1.5 1.5 0 1 0-3 0M20 6m-1.5 0a1.5 1.5 0 1 0 3 0a1.5 1.5 0 1 0-3 0" },
            { "velocity", "M5 20v-4M10 20v-7M15 20v-10M20 20V4" },
            { "drive", "M3 14c1.5-5 3-7 4.5-7H10c1.5 0 2.5 10 4 10h2.5c1.5 0 3-2 4.5-7" },
            { "chorus", "M3 11c2-5 4.5-5 6 0s4 5 6 0 4-5 6 0|M3 15c2-5 4.5-5 6 0s4 5 6 0 4-5 6 0" },
            { "tremolo", "M4 12h.01M7 9v6M10 6v12M13 9v6M16 6v12M19 9v6" },
            { "vibrato", "M3 12c1-3 2-3 3 0s2 3 3 0 2-3 3 0 2 3 3 0 2-3 3 0 2 3 3 0" },
            { "spread", "M9 12H3m3-3-3 3 3 3M15 12h6m-3-3 3 3-3 3M12 9v6" },
            { "level", "M4 9h4l5-4v14l-5-4H4zM16.5 9a4 4 0 0 1 0 6M19 6.5a7.5 7.5 0 0 1 0 11" },
            { "bend", "M8 3h8v18H8zM12 7v4m-2-2 2-2 2 2M12 17v-4m-2 2 2 2 2-2" },
            { "wheel", "M8 3h8v18H8zM8 8h8M8 12h8M8 16h8" },
            { "voices", "M8 13a3 3 0 1 0 .01 0M16 13a3 3 0 1 0 .01 0M12 6a3 3 0 1 0 .01 0" },
            { "eq-low", "M3 8h5c3 0 4 8 7 8h6" },
            { "eq-mid", "M3 16h5c2 0 2.5-9 4-9s2 9 4 9h5" },
            { "eq-high", "M3 16h6c3 0 4-8 7-8h5" },
            { "bark", "M3 14l3-4 2 6 3-9 2 8 3-5 2 4 3-2" },
            { "bell", "M6 17h12M8 17v-6a4 4 0 0 1 8 0v6M11 20a1 1 0 0 0 2 0M12 5V4" },
            { "decay", "M3 5c2 9 8 13 18 14" },
            { "release", "M3 8h6c2 0 4 9 12 11" },
            { "warmth", "M12 3c3 4 5 6 5 10a5 5 0 0 1-10 0c0-2 1-3 2-4 0 2 1 3 2 3 0-4-1-6 1-9z" },
            { "tape", "M3 6h18v12H3zM8 12m-2 0a2 2 0 1 0 4 0a2 2 0 1 0-4 0M16 12m-2 0a2 2 0 1 0 4 0a2 2 0 1 0-4 0M7 18l1.5-3h7L17 18" },
            { "wow", "M3 10c3-2 6 2 9 0s6-2 9 0|M3 15c3-2 6 2 9 0s6-2 9 0" },
            { "hiss", "M5 7h.01M10 9h.01M15 6h.01M19 10h.01M7 13h.01M12 14h.01M17 15h.01M5 18h.01M14 18h.01M19 18h.01" },
            { "crush", "M3 18h4v-4h4v-4h4V6h6" },
            { "vinyl", "M11 13m-8 0a8 8 0 1 0 16 0a8 8 0 1 0-16 0M11 13m-2.5 0a2.5 2.5 0 1 0 5 0a2.5 2.5 0 1 0-5 0M21 3v6l-5 5" },
            { "space", "M4 7v10M8 8.5v7M12 10v4M16 11v2M20 11.5v1" },
            { "tone", "M3 17L21 7M12 12m-2 0a2 2 0 1 0 4 0a2 2 0 1 0-4 0" },
            { "detune", "M3 9h18M3 15h18M14 6l3 3-3 3" },
            { "mix", "M9 12m-5 0a5 5 0 1 0 10 0a5 5 0 1 0-10 0M15 12m-5 0a5 5 0 1 0 10 0a5 5 0 1 0-10 0" },
            { "depth", "M12 3v18M8 7l4-4 4 4M8 17l4 4 4-4" },
            { "time", "M12 12m-8 0a8 8 0 1 0 16 0a8 8 0 1 0-16 0M12 7v5l3 2" },
            { "feedback", "M4 12a8 8 0 1 0 2.3-5.7M4 4v4h4" },
            { "size", "M4 9V4h5M20 9V4h-5M4 15v5h5M20 15v5h-5" },
            { "power", "M12 3v8M7 6.5a7 7 0 1 0 10 0" },
            { "phaser", "M3 9h3c1.5 0 1.5 6 3 6s1.5-6 3-6 1.5 6 3 6 1.5-6 3-6h3" },
            { "flanger", "M5 19V9M9 19v-6M13 19V9M17 19v-6M21 19V9M4 5h16m-2-2 2 2-2 2" },
            { "autopan", "M4 17a8 8 0 0 1 16 0M17.5 10.5m-2 0a2 2 0 1 0 4 0a2 2 0 1 0-4 0" },
            { "dly-tape", "M7 11m-4 0a4 4 0 1 0 8 0a4 4 0 1 0-8 0M17 11m-4 0a4 4 0 1 0 8 0a4 4 0 1 0-8 0M3 19h18" },
            { "dly-digital", "M3 8h5v8H3zM11 9.5h4v5h-4zM18 11h3v2h-3z" },
            { "pingpong", "M4 18l4-11 4 11 4-11 4 11" },
            { "spring", "M3 12c1-4 2-4 3 0s2 4 3 0 2-4 3 0 2 4 3 0 2-4 3 0 2 4 3 0" },
            { "room", "M4 8l8-4 8 4v8l-8 4-8-4zM4 8l8 4 8-4M12 12v8" },
            { "hall", "M4 20V10a8 8 0 0 1 16 0v10M8 20v-8M16 20v-8M4 20h16" },
            { "plate", "M6 7h12v10H6zM6 7 3 4M18 7l3-3M6 17l-3 3M18 17l3 3" },
            { "model", "M3 5h18v14H3zM8 5v8M13 5v8M18 5v8" },
            { "favorite", "M12 4l2.4 5 5.6.8-4 3.9.9 5.5L12 16.6 7.1 19.2 8 13.7 4 9.8 9.6 9z" },
            { "damper", "M3 16h18M7 16V9h10v7M12 5v4" },
            { "octave", "M5 19h14M8 14h8M10 9h4M12 4v0" },
            { "undo", "M9 14L4 9l5-5M4 9h10.5a5.5 5.5 0 0 1 0 11H11" },
            { "redo", "M15 14l5-5-5-5M20 9H9.5a5.5 5.5 0 0 0 0 11H13" },
            { "play", "M7 4.5v15l12-7.5z" },
            { "pause", "M8 5v14M16 5v14" },
            { "stop", "M6 6h12v12H6z" },
            { "rec", "M12 12m-6.5 0a6.5 6.5 0 1 0 13 0a6.5 6.5 0 1 0-13 0M12 12m-2.5 0a2.5 2.5 0 1 0 5 0a2.5 2.5 0 1 0-5 0" },
            { "take", "M3 12h2l2-5 3 10 3-12 3 10 2-3h3" },
            { "metronome", "M9 3h6l4 18H5zM7 15h10M12 15l5-9" },
            { "countin", "M12 13.5m-7 0a7 7 0 1 0 14 0a7 7 0 1 0-14 0M12 9.5v4l2.5 1.5M10 3h4M12 3v3.5" },
            { "tap", "M12 13m-2 0a2 2 0 1 0 4 0a2 2 0 1 0-4 0M7.8 8.8a6 6 0 0 1 8.4 0M5 6a10 10 0 0 1 14 0" },
            { "polymod", "M3 8c2-4 4-4 6 0s4 4 6 0 4-4 6 0M3 17h18M12 11v4" }
        };
        auto it = table.find( id );
        return it != table.end() ? it->second : nullptr;
    }

    // Draws icon `id` centred in r (square, scaled from the 24 grid) in colour c.
    inline void drawIcon( juce::Graphics& g, const juce::String& id, juce::Rectangle<float> r, juce::Colour c, float strokeWidth = 1.7f )
    {
        const char* d = iconData( id );
        if( d == nullptr || r.isEmpty() ) return;
        static std::map<juce::String, juce::Array<juce::Path>> cache; // parsed once per icon (message thread only)
        auto& paths = cache[id];
        if( paths.isEmpty() )
            for( auto& part : juce::StringArray::fromTokens( d, "|", "" ) )
                paths.add( juce::Drawable::parseSVGPath( part ) );

        const float side  = juce::jmin( r.getWidth(), r.getHeight() );
        const float scale = side / 24.f;
        const auto  t     = juce::AffineTransform::scale( scale ).translated( r.getCentreX() - side * 0.5f, r.getCentreY() - side * 0.5f );
        const bool  env   = id.startsWith( "env-" );
        for( int i = 0; i < paths.size(); ++i )
        {
            const float w = ( env && i == 1 ? 2.6f : strokeWidth ) * scale;
            g.setColour( env && i == 0 ? c.withMultipliedAlpha( 0.35f ) : c );
            g.strokePath( paths.getReference( i ),
                          juce::PathStrokeType( juce::jmax( 1.f, w ), juce::PathStrokeType::curved, juce::PathStrokeType::rounded ), t );
        }
    }

    // A control's icon as a component: place it above or beside the label.
    class Icon : public juce::Component
    {
    public:
        Icon() { setInterceptsMouseClicks( false, false ); }
        void set( const juce::String& newId, juce::Colour newColour )
        {
            id     = newId;
            colour = newColour;
            setVisible( id.isNotEmpty() );
            repaint();
        }
        void paint( juce::Graphics& g ) override { drawIcon( g, id, getLocalBounds().toFloat().reduced( 1.f ), colour ); }

    private:
        juce::String id;
        juce::Colour colour;
    };
}
