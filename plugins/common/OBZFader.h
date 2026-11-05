// Shared OpenBeatz fader. SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace obz
{
    // A fader that moves the same amount for the same finger travel however short it is drawn:
    // the full range takes about 260 points of dragging, so small screens still allow fine moves.
    // It moves from where it is (a tap never jumps), and a double-tap puts it back.
    class Fader : public juce::Slider
    {
    public:
        static constexpr float FullThrow = 260.f;

        Fader() { setSliderSnapsToMousePosition( false ); }

        void mouseDown( const juce::MouseEvent& e ) override
        {
            juce::Slider::mouseDown( e ); // starts the host gesture
            startProportion = (float)valueToProportionOfLength( getValue() );
        }

        void mouseDrag( const juce::MouseEvent& e ) override
        {
            if( !isEnabled() ) return;
            // up/down for vertical faders and vertical-drag knobs, left/right otherwise
            const bool vertical = isVertical() || getSliderStyle() == juce::Slider::RotaryVerticalDrag
                                  || getSliderStyle() == juce::Slider::RotaryHorizontalVerticalDrag;
            const float moved = vertical ? (float)-e.getDistanceFromDragStartY() : (float)e.getDistanceFromDragStartX();
            const float fine = e.mods.isShiftDown() || e.mods.isAltDown() ? 0.25f : 1.f;
            const auto p = juce::jlimit( 0.f, 1.f, startProportion + moved / FullThrow * fine );
            setValue( proportionOfLengthToValue( p ), juce::sendNotificationSync );
        }

    private:
        float startProportion = 0.f;
    };
}
