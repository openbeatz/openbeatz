// OB SPL3000 screen: 16 pads on the left, the picked pad's sample (trim, sound) or the step grid on
// the right, transport and groove along the top. Made for an iPad in landscape, fingers first.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "PluginProcessor.h"
#include "OBZSkin.h"

// "Concrete" skin: charcoal body, soft grey pads, a backlit green LCD strip (the one nod to the
// early-90s machines), a dusty blue accent and a red Rec.
namespace obz
{
    inline const Skin& concrete()
    {
        static const Skin s{ juce::Colour( 0xff1a1a1c ), juce::Colour( 0xff242427 ), juce::Colour( 0xff36363a ), juce::Colour( 0xffefebe3 ),
                             juce::Colour( 0xff8f8c86 ), juce::Colour( 0xff8fb3d9 ),
                             juce::Colour( 0xff8fb3d9 ), juce::Colour( 0xff36363a ), juce::Colour( 0xffd6d1c6 ), juce::Colour( 0xff242427 ),
                             juce::Colour( 0xffece7dd ), juce::Colour( 0xff1a1a1c ),
                             // pad grey, pad (with a sound), LCD glass, Rec red, Play green
                             { juce::Colour( 0xff2c2c30 ), juce::Colour( 0xff4b4b50 ), juce::Colour( 0xffa9b58e ), juce::Colour( 0xffe5533d ),
                               juce::Colour( 0xff6fbf73 ) },
                             KnobStyle::Ivory, 0.06f, 4.f,
                             { "InstrumentSansSemiBold_ttf", "MichromaRegular_ttf", "ArchivoNarrowSemiBold_ttf", "InstrumentSansRegular_ttf",
                               "InstrumentSansRegular_ttf", "ShareTechMonoRegular_ttf", "MichromaRegular_ttf" },
                             { 0.f, 0.08f, 0.18f, 0.02f, 0.02f, 0.04f, 0.f } };
        return s;
    }
    inline juce::Colour samplerAccent() { return concrete().accent; }
}

class SplLook : public obz::SkinLook
{
public:
    SplLook() : obz::SkinLook( obz::concrete() ) {}
};

class SplEditor;

// The 4 x 4 pads (pad 1 bottom-left). Several fingers at once; tap = hit.
class PadGrid : public juce::Component
{
public:
    explicit PadGrid( SplProcessor& p ) : proc( p ) {}
    void paint( juce::Graphics& ) override;
    void mouseDown( const juce::MouseEvent& ) override;
    void mouseUp( const juce::MouseEvent& ) override;
    int slotAt( juce::Point<int> p ) const;
    juce::Rectangle<float> padBounds( int slot ) const;
    std::function<void( int pad )> onPick; // when the screen is picking a pad (import target ...) instead of playing

private:
    SplProcessor& proc;
    std::map<int, int> fingers; // touch -> pad it hit
};

// The picked pad's sample, with start / end handles. Drag a handle; tap between them to hear it.
class WaveView : public juce::Component
{
public:
    explicit WaveView( SplProcessor& p ) : proc( p ) {}
    void paint( juce::Graphics& ) override;
    void mouseDown( const juce::MouseEvent& ) override;
    void mouseDrag( const juce::MouseEvent& ) override;
    void mouseUp( const juce::MouseEvent& ) override;
    void zoomToTrim();
    void zoomAll() { v0 = 0; v1 = 1; repaint(); }
    void zoom( float factor );
    std::function<void()> onTrimMoved;

private:
    float xToPos( float x ) const { return v0 + ( v1 - v0 ) * juce::jlimit( 0.f, 1.f, x / (float)getWidth() ); }
    float posToX( float p ) const { return ( p - v0 ) / ( v1 - v0 ) * (float)getWidth(); }
    void buildPeaks( const obzspl::Sample& s );
    float snapToZero( float pos ) const;

    SplProcessor& proc;
    const obzspl::Sample* peaksFor = nullptr;
    std::vector<float> peaks; // max |x| per 32 frames
    float v0 = 0, v1 = 1;
    int dragging = -1; // 0 start, 1 end
};

// Steps: one row per pad of the bank, 16 steps per bar. Tap a step to add / remove a hit.
class StepGrid : public juce::Component
{
public:
    explicit StepGrid( SplProcessor& p ) : proc( p ) {}
    void paint( juce::Graphics& ) override;
    void mouseDown( const juce::MouseEvent& ) override;
    void refresh();
    int page = 0; // which bar is shown

private:
    juce::Rectangle<int> gridArea() const;
    SplProcessor& proc;
    obzspl::SequenceView view;
};

// Your samples folder on the screen: tap a sound to hear it, double-tap (or Load) to put it on the
// picked pad, "Next empty pad" to fill the kit one pad after another. Folders open with a double-tap.
class BrowsePanel : public juce::Component, private juce::ListBoxModel
{
public:
    explicit BrowsePanel( SplProcessor& p );
    void refresh(); // the folder or the list changed
    void resized() override;
    void paint( juce::Graphics& ) override;
    std::function<void()> pickFolder;

private:
    int getNumRows() override { return (int)proc.browseList().size(); }
    void paintListBoxItem( int row, juce::Graphics&, int w, int h, bool selected ) override;
    void listBoxItemClicked( int row, const juce::MouseEvent& ) override { proc.browseSelect( row ); }
    void listBoxItemDoubleClicked( int row, const juce::MouseEvent& ) override { proc.browseOpenEntry( row ); }
    void returnKeyPressed( int row ) override { proc.browseOpenEntry( row ); }
    void selectedRowsChanged( int row ) override { if( !syncing && row >= 0 && row != proc.browseSelected() ) proc.browseSelect( row ); }

    SplProcessor& proc;
    juce::ListBox list{ "Sounds", this };
    juce::TextButton upButton{ "Up" }, folderButton{ "Samples folder" }, hearButton{ "Hear" }, loadButton{ "Load to pad" }, emptyButton{ "Next empty pad" };
    juce::String shownFolder;
    bool syncing = false;
};

class SplEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SplEditor( SplProcessor& );
    ~SplEditor() override;

    void paint( juce::Graphics& ) override;
    void paintOverChildren( juce::Graphics& ) override;
    void resized() override;
    void mouseDown( const juce::MouseEvent& ) override;

    // picking a pad on the grid for the next action (import, resample, record)
    void pickPadThen( const juce::String& what, std::function<void( int )> then );
    bool isPicking() const { return pickAction != nullptr; }

private:
    void timerCallback() override;
    void showTab( int t );
    void refreshPadControls();
    void setLearnMode( bool on );
    void importFile();
    void importPhotos();
    void exportBeat();
    void chopMenu();
    juce::String lcdLine() const;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    SplProcessor& proc;
    SplLook look;

    PadGrid pads;
    WaveView wave;
    StepGrid steps;

    // a pad setting on the screen
    struct PadKnob
    {
        int param = 0, target = -1;
        obz::Fader knob;
        juce::Label label;
        obz::Icon icon;
    };
    std::vector<std::unique_ptr<PadKnob>> knobs;
    juce::TextButton modeButton, loopButton, reverseButton, voicingButton;
    juce::ComboBox chokeBox;

    // top: transport, sequence, groove
    juce::TextButton playButton{ "Play" }, stopButton{ "Stop" }, recButton{ "Rec" }, tapButton{ "Tap" }, clickButton{ "Click" }, countInButton{ "Count-in" };
    juce::TextButton seqDown{ "<" }, seqUp{ ">" }, doubleButton{ "x2" }, clearSeqButton{ "Clear" }, undoButton{ "Undo" }, redoButton{ "Redo" };
    juce::ComboBox barsBox, quantizeBox, characterBox, keysBox, controllerBox;
    obz::Fader swingKnob, tempoKnob, masterKnob;
    juce::Label swingLabel, tempoLabel, masterLabel;
    std::unique_ptr<SliderAttachment> swingAtt, tempoAtt, masterAtt;
    std::unique_ptr<ComboAttachment> quantizeAtt, characterAtt;

    // pads
    juce::TextButton bankButtons[obzspl::NumBanks];
    juce::TextButton repeatButton{ "Note repeat" }, fullButton{ "Full level" }, sixteenButton{ "16 levels" }, eraseButton{ "Erase" };

    // tabs
    juce::TextButton sampleTab{ "Sample" }, browseTab{ "Browse" }, stepsTab{ "Steps" }, setupTab{ "Setup" };
    BrowsePanel browser;
    void bringBack(); // a system file picker closed: this window to the front again (inside OB Studio too)
    int tab = 0;
    juce::TextButton importButton{ "Import" }, photosButton{ "From Photos" }, folderButton{ "Samples folder" }, recordButton{ "Record" }, resampleButton{ "Resample" };
    juce::TextButton zoomInButton{ "Zoom +" }, zoomOutButton{ "Zoom -" }, zoomTrimButton{ "Fit trim" }, cropButton{ "Crop" }, chopButton{ "Chop" },
        normButton{ "Normalise" }, clearPadButton{ "Clear pad" }, kitButton{ "Starter kit" };
    juce::TextButton barButtons[obzspl::MaxBars];
    juce::TextButton clearRowButton{ "Clear pad's hits" };
    juce::TextButton exportButton{ "Export beat (WAV)" }, learnButton{ "MIDI Learn" }, clearLearnButton{ "Clear" }, resetLearnButton{ "Reset all" };
    juce::Label hint;

    std::function<void( int )> pickAction;
    juce::String pickWhat;
    std::unique_ptr<juce::FileChooser> chooser;

    // MIDI learn
    bool learning = false;
    int shownTarget = -2, shownMap = -1;
    std::vector<std::pair<int, juce::Component*>> learnables();

    int seenUi = -1, seenEngine = -1, seenSel = -1;
    int safeTop = 0; // the iPad app: room for the status bar (time, battery, Wi-Fi)
    juce::Rectangle<int> lcdArea, leftArea, rightArea, statusArea, setupInfoArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR( SplEditor )
};
