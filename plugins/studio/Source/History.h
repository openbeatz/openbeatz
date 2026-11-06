// Undo / Redo for OB Studio.
// What can be undone: clips (recordings, overdubs, deleting, duplicating, importing, renaming),
// a track's name, colour, volume and pan (master volume too), the instrument and effects in its
// slots, and adding, removing and moving tracks. Mute, solo, arm and launching clips are playing,
// not editing, so they are left alone.
//
// Each step keeps only what was there before (one copy); undoing swaps it with what is there now,
// so redo has it. Everything that happens in one tap is one step. Message thread only.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "StudioEngine.h"
#include "PluginHost.h"
#include <array>
#include <memory>

class History
{
public:
    History( obzstudio::StudioEngine& engine, PluginHost& host );
    ~History();

    // the app's own ways of doing these (plugin windows, the screen); the History never records them
    std::function<void( int track, int slot, std::unique_ptr<juce::AudioProcessor> )> putPlugin;
    std::function<void( int track )> removeTrack;
    std::function<void( const juce::String& )> say;
    std::function<void()> rebuilt; // tracks or plugins changed: the screen rebuilds

    void clear();
    bool canUndo();
    bool canRedo() const { return !redos.empty(); }
    juce::String undoName();
    juce::String redoName() const { return redos.empty() ? juce::String() : redos.back().name; }
    bool undo();
    bool redo();
    int steps() const { return changes; } // goes up whenever the lists change (for the buttons)

    // edits the engine doesn't see (the app calls these)
    void beforePlugin( int track, int slot );
    void trackAdded( int track );
    void beforeTrackRemoved( int track );
    void trackMoved( int from, int to );

    static constexpr int MaxSteps = 40;

private:
    struct ClipSnap
    {
        bool empty = true, midi = false;
        juce::AudioBuffer<float> audio;
        std::vector<obzstudio::MidiEvent> events;
        double beats = 0;
        juce::String name;
    };
    struct Props { juce::String name; juce::Colour colour; float volume = 0.f, pan = 0.f, glue = 0.f; std::array<float, obzstudio::NumReturns> sends{};
                   std::array<float, 6> strip{ 0, 0, 0, 1000, 0, 0 }; }; // strip: by obzstudio::Strip
    struct PluginSnap { std::unique_ptr<juce::XmlElement> xml; bool bypass = false; };
    struct TrackSnap
    {
        bool present = false;
        obzstudio::TrackType type = obzstudio::TrackType::Audio;
        Props props;
        bool mute = false, solo = false;
        int input = obzstudio::NoInput;
        obzstudio::Monitor monitor = obzstudio::Monitor::Auto;
        std::array<ClipSnap, obzstudio::NumScenes> clips;
        std::vector<std::pair<int, PluginSnap>> plugins; // slot, plugin
    };
    enum class Kind { Clip, Props, Plugin, Track, Move };
    struct Item
    {
        Kind kind = Kind::Clip;
        int t = 0, s = 0;
        juce::String what;
        ClipSnap clip;
        Props props;
        PluginSnap plugin;
        std::unique_ptr<TrackSnap> track;
    };
    struct Step
    {
        juce::String name;
        std::vector<Item> items;
        juce::uint32 touched = 0;
    };

    Step& step( const juce::String& name );  // the step this tap's edits go into
    void swap( Item& i );                     // put back what the item holds, keep what was there
    bool isNoop( const Step& s );
    void finish( bool rebuild );

    ClipSnap snapClip( int t, int s );
    void putClip( int t, int s, const ClipSnap& c );
    Props snapProps( int t ) const;
    void putProps( int t, const Props& p );
    PluginSnap snapPlugin( int t, int slot ) const;
    void restorePlugin( int t, int slot, const PluginSnap& p );
    std::unique_ptr<TrackSnap> snapTrack( int t );
    void putTrack( int t, const TrackSnap& k );

    obzstudio::StudioEngine& engine;
    PluginHost& host;
    std::vector<Step> undos, redos;
    bool collecting = false;
    int restoring = 0, changes = 0;
    std::shared_ptr<bool> alive = std::make_shared<bool>( true );
};
