// OpenBeatz Studio windows: a plugin's own screen, Settings (audio interface, recording quality,
// controllers) and Export (WAV / AIFF / FLAC / MP3, sample rate, bit depth).
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "OBZSkin.h"

class StudioApp;

#if JUCE_IOS
constexpr bool obzIsIOS = true;
#else
constexpr bool obzIsIOS = false;
#endif

// A plugin's own screen in a window. onClose runs when you close it.
class PluginWindow : public juce::DocumentWindow
{
public:
    PluginWindow( juce::AudioProcessor& p, const juce::String& title, std::function<void()> onClose );
    ~PluginWindow() override;
    void closeButtonPressed() override { if( closed ) closed(); }

private:
    juce::AudioProcessor& proc;
    std::function<void()> closed;
};

// Opens a panel over the main window (a dialog on the Mac, full screen-ish on the iPad).
void showPanel( juce::Component* content, const juce::String& title, juce::Component* over );

juce::Component* makeSettingsPanel( StudioApp& app );
juce::Component* makeExportPanel( StudioApp& app );
juce::Component* makePluginManager( StudioApp& app );
