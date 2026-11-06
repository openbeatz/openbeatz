// The clip editor: notes of a MIDI clip (a piano roll), or the audio of an audio clip (trim, fades,
// gain, reverse). Every change goes to the clip when you let go, while it keeps playing, and each
// one is a step of Undo. Made for fingers: tap to add a note, tap a note to remove it, drag to
// move, drag its right edge to make it longer.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "StudioEngine.h"

class StudioApp;

juce::Component* makeClipEditor( StudioApp& app, int track, int scene );
