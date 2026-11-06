// OpenBeatz Studio's main screen, the clip grid:
//   top bar      transport (Play, Stop, Rec, Take), tempo, click, launch quantize, record length, menus
//   tracks       one column per track: name, 8 clip slots, stop, then its mixer (input, monitor,
//                arm, mute, solo, pan, volume + meter)
//   right side   scene launch buttons, Stop all, master volume
//   bottom       the picked track's instrument and 4 effect slots (or the master's effects), and an
//                optional on-screen keyboard
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "StudioApp.h"
#include "OBZSkin.h"

class TrackStrip;
class SceneColumn;
class DeviceBar;

class ClipGrid : public juce::Component, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit ClipGrid( StudioApp& app );
    ~ClipGrid() override;

    void paint( juce::Graphics& ) override;
    void resized() override;

    bool isInterestedInFileDrag( const juce::StringArray& files ) override;
    void filesDropped( const juce::StringArray& files, int x, int y ) override;

    StudioApp& app;
    obzstudio::StudioEngine& engine() { return app.engine; }
    bool masterPicked = false; // the bottom bar shows the effects of a bus (pickedBus) instead of a track
    int pickedBus = obzstudio::MasterTrack; // MasterTrack, ReturnA or ReturnB
    int bottomTrack() { return masterPicked ? pickedBus : engine().selectedTrack(); }

    // shared actions (strips, menus)
    void pickTrack( int t );
    // After an input is picked on an audio track with no effects yet: guitar, bass or mic? Loads OB Amp or OB Preamp ready to play.
    void askWhatsPluggedIn( int t, const juce::String& inputName );
    void clipMenu( int t, int s );
    void trackMenu( int t );
    void importInto( int t, int s, const juce::File& f );
    void slotMenu( int track, int slot, juce::Component* near );
    void rebuild();
    void sessionMenu();
    void saveSession(); // Save, or name it first (the first time)
    void openMenu();    // the saved sessions, newest first
    bool keyPressed( const juce::KeyPress& ) override; // Cmd+S
    void askName( const juce::String& title, const juce::String& start, std::function<void( juce::String )> done );

    // layout shared with the strips
    static constexpr int HeaderH = 34, CellH = 34, StopH = 26, MixerH = 270, StripW = 116, SceneW = 104;
    static int gridH() { return HeaderH + obzstudio::NumScenes * CellH + StopH; }

private:
    void timerCallback() override;
    void syncTop();
    void syncUndo();
    int seenSteps = -1;
    void addTrack( obzstudio::TrackType type );
    juce::TextButton& button( juce::TextButton& b, const juce::String& text, const juce::String& tip );

    obz::SkinLook look{ obz::studio() };
    juce::TooltipWindow tips{ this, 600 };

    juce::TextButton playB, stopB, recB, takeB, clickB, countB, tapB, sessionB, saveB, openB, exportB, settingsB, pluginsB, addAudioB, addMidiB, keysB, undoB, redoB;
    juce::Slider tempo;
    juce::ComboBox quantize, recLen, noteGrid;
    juce::Label status;
    juce::Rectangle<int> topArea, posArea;

    juce::Viewport viewport;
    struct Grid : juce::Component
    {
        std::function<void( juce::Graphics& )> over;
        void paintOverChildren( juce::Graphics& g ) override { if( over ) over( g ); }
    } content;
    int seenApc = -1;
    juce::OwnedArray<TrackStrip> strips;
    std::unique_ptr<SceneColumn> scenes;
    std::unique_ptr<DeviceBar> deviceBar;
    juce::MidiKeyboardComponent keyboard;
    bool showKeys = false;

    int seenChanged = -1, seenTracks = -1, seenStatus = -1;
    friend class TrackStrip;
    friend class SceneColumn;
    friend class DeviceBar;
};
