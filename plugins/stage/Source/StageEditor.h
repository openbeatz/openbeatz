// The OpenBeatz Stage screen: instrument buttons and the KeyLab status on top, the playing sound with
// previous / next under it, then either the picked instrument's own screen or the sound browser
// (every instrument's sounds side by side; tap one to play it).
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "StageProcessor.h"
#include "OBZSkin.h"
#include "LoopPage.h"

class StageEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit StageEditor( StageProcessor& );
    ~StageEditor() override;

    void paint( juce::Graphics& ) override;
    void resized() override;
    void setFx( bool on ); // show / hide the effects page
    void setLoop( bool on ); // Loop mode: the looper page, and the KeyLab pads launch clips

    static constexpr int BarHeight = 46, SoundBarHeight = 54, FavBarHeight = 76;
    int favBarHeight() const { return proc.showFavorites.load() ? FavBarHeight : 0; }

    // One column of the sound browser.
    class SoundColumn : public juce::Component, private juce::ListBoxModel
    {
    public:
        SoundColumn( StageProcessor&, int instrument );
        void refresh();
        void resized() override;
        void paint( juce::Graphics& ) override;

    private:
        int getNumRows() override;
        void paintListBoxItem( int row, juce::Graphics&, int w, int h, bool selected ) override;
        void listBoxItemClicked( int row, const juce::MouseEvent& ) override;

        StageProcessor& proc;
        const int inst;
        juce::ListBox list;
    };

    // The effects page: the playing instrument's own chain, Drive -> Mod -> Delay -> Reverb.
    class FxPage : public juce::Component
    {
    public:
        explicit FxPage( StageProcessor& );
        void refresh(); // follows the playing instrument and changes made elsewhere
        void resized() override;
        void paint( juce::Graphics& ) override;

    private:
        struct Section : public juce::Component
        {
            Section( FxPage&, const char* title, int onParam, int typeParam, std::initializer_list<int> knobParams );
            void refresh();
            void resized() override;
            void paint( juce::Graphics& ) override;
            FxPage& page;
            juce::String title;
            int onParam, typeParam;
            std::vector<int> knobParams;
            juce::TextButton onButton;
            juce::OwnedArray<juce::TextButton> typeButtons;
            juce::OwnedArray<juce::Slider> knobs;
            juce::OwnedArray<juce::Label> names;
            juce::String titleIcon;
            juce::OwnedArray<obz::Icon> typeIcons, knobIcons;
        };
        StageProcessor& proc;
        int inst = 0;
        juce::OwnedArray<Section> sections;
        juce::TextButton resetButton{ "All off" };
    };

private:
    void timerCallback() override;
    void showInstrument( int index );
    void setBrowser( bool on );
    void refresh();
    void favoriteClicked( int slot );
    void showStageMidiMenu();
    void refreshFavorites();
    void showColourMenu( int instrument );

    StageProcessor& proc;
    int safeTop = 0; // the iPad app: room for the status bar (time, battery, Wi-Fi)
    juce::Rectangle<int> safeBounds() const { return getLocalBounds().withTrimmedTop( safeTop ); }
    obz::SkinLook   look{ obz::house() };
    std::array<juce::TextButton, StageProcessor::NumInstruments> buttons;
    juce::TextButton browseButton{ "Sounds" }, fxButton{ "FX" }, loopButton{ "Loop" }, prevButton{ "<" }, nextButton{ ">" };
    std::array<juce::TextButton, StageProcessor::NumFavorites> favButtons;
    juce::TextButton editFavsButton{ "Edit" }, stageMidiButton{ "MIDI" };
    juce::TextButton keysButton{ "Keys" }, padsButton{ "Pads" };
    void layoutInner( juce::Rectangle<int> area );
    bool shownKeys = false, shownPads = true;
    std::unique_ptr<juce::AudioProcessorEditor> inner; // the picked instrument's own screen
    juce::OwnedArray<SoundColumn> columns;
    juce::Component browser;
    FxPage fxPage{ proc };
    std::unique_ptr<LoopPage> loopPage;
    bool browserOn = false, fxOn = false, loopOn = false;
    int shown = -1, seenChange = -1;
    juce::String lastSeen;
    int seenLoads = 0;
    bool openedByKnob = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR( StageEditor )
};
