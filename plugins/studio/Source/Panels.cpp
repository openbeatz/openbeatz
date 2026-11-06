// SPDX-License-Identifier: AGPL-3.0-or-later

#include "Panels.h"
#include "StudioApp.h"
#include "Exporter.h"

using namespace obzstudio;

// ---- plugin window --------------------------------------------------------------------------------

PluginWindow::PluginWindow( juce::AudioProcessor& p, const juce::String& title, std::function<void()> onClose )
    : DocumentWindow( title, obz::studio().bg, DocumentWindow::closeButton ), proc( p ), closed( std::move( onClose ) )
{
    juce::AudioProcessorEditor* ed = p.hasEditor() ? p.createEditorIfNeeded() : nullptr;
    if( ed == nullptr ) ed = new juce::GenericAudioProcessorEditor( p );
    setContentOwned( ed, true );
    setResizable( ed->isResizable(), false );
   #if JUCE_IOS
    setUsingNativeTitleBar( false );
    setTitleBarHeight( 36 );
   #else
    setUsingNativeTitleBar( true );
   #endif
    centreWithSize( juce::jmax( 200, getWidth() ), juce::jmax( 100, getHeight() ) );
    setVisible( true );
    setAlwaysOnTop( false );
    toFront( true );
}

PluginWindow::~PluginWindow() { clearContentComponent(); }

// ---- showing a panel ------------------------------------------------------------------------------

void showPanel( juce::Component* content, const juce::String& title, juce::Component* over )
{
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned( content );
    o.dialogTitle = title;
    o.dialogBackgroundColour = obz::studio().bg;
    o.componentToCentreAround = over;
    o.escapeKeyTriggersCloseButton = true;
    o.resizable = false;
   #if JUCE_IOS
    o.useNativeTitleBar = false;
   #else
    o.useNativeTitleBar = true;
   #endif
    o.launchAsync();
}

namespace
{
    const auto& skin() { return obz::studio(); }

    struct Row
    {
        std::unique_ptr<juce::Label> label;
        juce::Component* control = nullptr;
    };

    juce::Label* makeLabel( const juce::String& text )
    {
        auto* l = new juce::Label( {}, text );
        l->setFont( obz::font( skin(), obz::Face::Label, 14.f ) );
        l->setColour( juce::Label::textColourId, skin().muted );
        return l;
    }

    // ---- Settings -------------------------------------------------------------------------------
    class SettingsPanel : public juce::Component, private juce::ChangeListener
    {
    public:
        ~SettingsPanel() override { app.devices.removeChangeListener( this ); }
        void changeListenerCallback( juce::ChangeBroadcaster* ) override { fillCue(); } // outputs turned on / off
        explicit SettingsPanel( StudioApp& a ) : app( a ), devices( a.devices, 0, 16, 1, 8, true, false, true, false )
        {
            addAndMakeVisible( devices );
            addAndMakeVisible( heading );
            heading.setText( "Recording", juce::dontSendNotification );
            heading.setFont( obz::font( skin(), obz::Face::Heading, 13.f ) );
            heading.setColour( juce::Label::textColourId, skin().accent );

            clipBits.addItem( "24-bit (smaller files)", 24 );
            clipBits.addItem( "32-bit float (never clips)", 32 );
            clipBits.setSelectedId( app.clipBits(), juce::dontSendNotification );
            clipBits.onChange = [this] { app.settings().setValue( "clipBits", clipBits.getSelectedId() ); };
            add( "Audio clip files", clipBits );

            for( int m : { 6, 10, 20, 30, 45, 60, 90 } ) memory.addItem( juce::String( m ) + " minutes of stereo audio (" + juce::String( m * 23 ) + " MB)", m );
            memory.setSelectedId( (int)app.memoryMinutes(), juce::dontSendNotification );
            if( memory.getSelectedId() == 0 ) memory.setSelectedId( 20, juce::dontSendNotification );
            memory.onChange = [this] {
                app.settings().setValue( "memoryMinutes", memory.getSelectedId() );
                app.say( "Recording memory changes the next time OB Studio starts" );
            };
            add( "Recording memory", memory );

            stems.setButtonText( "Also record each track as its own file (stems)" );
            stems.setToggleState( app.recordStems(), juce::dontSendNotification );
            stems.onClick = [this] { app.settings().setValue( "stems", stems.getToggleState() ); };
            addAndMakeVisible( stems );

            addAndMakeVisible( startLabel );
            startLabel.setText( "Recording a clip starts", juce::dontSendNotification );
            addAndMakeVisible( startBox );
            startBox.addItem( "When I start playing (first note or sound)", 1 );
            startBox.addItem( "Right away, or after a count-in (Count-in button)", 2 );
            startBox.setSelectedId( app.engine.recordOnPlayOn() ? 1 : 2, juce::dontSendNotification );
            startBox.setTooltip( "With the clock stopped: a clip you record waits until you play, then the clock and the "
                                 "recording start on your first note. Turn on Count-in for a bar of click first instead." );
            startBox.onChange = [this] {
                const bool onPlay = startBox.getSelectedId() == 1;
                app.engine.setRecordOnPlay( onPlay );
                app.settings().setValue( "recordOnPlay", onPlay );
            };

            // ---- live ----
            addAndMakeVisible( liveHeading );
            liveHeading.setText( "Live", juce::dontSendNotification );
            liveHeading.setFont( obz::font( skin(), obz::Face::Heading, 13.f ) );
            liveHeading.setColour( juce::Label::textColourId, skin().accent );

            clockOut.addItem( "Off", 1 );
            clockIn.addItem( "Off (Studio sets the tempo)", 1 );
            outPorts.clear();
            for( const auto& d : juce::MidiOutput::getAvailableDevices() ) { outPorts.add( d.name ); clockOut.addItem( d.name, outPorts.size() + 1 ); }
            for( const auto& d : juce::MidiInput::getAvailableDevices() ) { inPorts.add( d.name ); clockIn.addItem( d.name, inPorts.size() + 1 ); }
            clockOut.setSelectedId( outPorts.indexOf( app.clockOutName() ) + 2, juce::dontSendNotification );
            if( clockOut.getSelectedId() < 1 ) clockOut.setSelectedId( 1, juce::dontSendNotification );
            clockIn.setSelectedId( inPorts.indexOf( app.clockInName() ) + 2, juce::dontSendNotification );
            if( clockIn.getSelectedId() < 1 ) clockIn.setSelectedId( 1, juce::dontSendNotification );
            clockOut.setTooltip( "Studio's tempo, Start and Stop go to this MIDI port (drum machines, synths, other apps follow Studio)" );
            clockIn.setTooltip( "Studio follows the tempo, Start and Stop of the MIDI clock coming in on this port" );
            clockOut.onChange = [this] { app.setClockOut( clockOut.getSelectedId() > 1 ? outPorts[clockOut.getSelectedId() - 2] : juce::String() ); };
            clockIn.onChange = [this] { app.setClockIn( clockIn.getSelectedId() > 1 ? inPorts[clockIn.getSelectedId() - 2] : juce::String() ); };
            addLive( "Send MIDI clock to", clockOut );
            addLive( "Follow MIDI clock from", clockIn );

            fillCue();
            app.devices.addChangeListener( this );
            cueOut.setTooltip( "Your headphones: tracks you cue (the Cue buttons) play here, or else the whole mix. "
                               "Turn on more outputs of your interface above to see them here." );
            cueOut.onChange = [this] { app.setCueOutput( cueOut.getSelectedId() > 1 ? cueOut.getSelectedId() - 2 : -1 ); };
            addLive( "Headphones (cue)", cueOut );
            clickTo.addItem( "Main outputs", 1 );
            clickTo.addItem( "Headphones only", 2 );
            clickTo.addItem( "Both", 3 );
            clickTo.setSelectedId( (int)app.engine.clickGoesTo() + 1, juce::dontSendNotification );
            clickTo.setTooltip( "Where the click (metronome) plays, when there is a headphone output" );
            clickTo.onChange = [this] { app.setClickTo( clickTo.getSelectedId() - 1 ); };
            addLive( "Click plays on", clickTo );

            info.setText( "Takes are always recorded as 32-bit float WAV at your interface's sample rate, so nothing is lost; "
                          "pick the file type, sample rate and bit depth when you export.\n"
                          "Controllers: KeyLab mk3 in DAW mode (Stop / Play / Rec / Loop = scene / << >> = track / Metronome / "
                          "Tap / Save / Punch = arm; big knob = scene, press = launch). MPK Mini Plus: << >> track, Stop, Play, Rec.",
                          juce::dontSendNotification );
            info.setFont( obz::font( skin(), obz::Face::Label, 13.f ) );
            info.setColour( juce::Label::textColourId, skin().muted );
            info.setJustificationType( juce::Justification::topLeft );
            addAndMakeVisible( info );
            setSize( 1000, 640 );
        }

        void fillCue()
        {
            cueOut.clear( juce::dontSendNotification );
            cueOut.addItem( "None", 1 );
            int outs = 2;
            if( auto* d = app.devices.getCurrentAudioDevice() ) outs = d->getActiveOutputChannels().getHighestBit() + 1;
            const auto names = app.devices.getCurrentAudioDevice() != nullptr ? app.devices.getCurrentAudioDevice()->getOutputChannelNames() : juce::StringArray();
            for( int c = 2; c + 1 < outs; c += 2 )
                cueOut.addItem( "Outputs " + juce::String( c + 1 ) + "-" + juce::String( c + 2 )
                                    + ( names.size() > c + 1 ? "  (" + names[c] + " / " + names[c + 1] + ")" : juce::String() ), c + 2 );
            const int now = app.engine.cueOutput();
            cueOut.setSelectedId( now >= 2 ? now + 2 : 1, juce::dontSendNotification );
            if( cueOut.getSelectedId() == 0 ) cueOut.setSelectedId( 1, juce::dontSendNotification );
        }

        void addLive( const juce::String& name, juce::Component& c )
        {
            liveLabels.add( makeLabel( name ) );
            addAndMakeVisible( liveLabels.getLast() );
            addAndMakeVisible( c );
            liveControls.add( &c );
        }

        void add( const juce::String& name, juce::Component& c )
        {
            labels.add( makeLabel( name ) );
            addAndMakeVisible( labels.getLast() );
            addAndMakeVisible( c );
            controls.add( &c );
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced( 16 );
            devices.setBounds( r.removeFromLeft( 470 ) );
            r.removeFromLeft( 20 );
            heading.setBounds( r.removeFromTop( 28 ) );
            for( int i = 0; i < controls.size(); ++i )
            {
                auto row = r.removeFromTop( 34 );
                labels[i]->setBounds( row.removeFromLeft( 170 ) );
                controls[i]->setBounds( row.reduced( 0, 3 ) );
            }
            stems.setBounds( r.removeFromTop( 32 ) );
            r.removeFromTop( 6 );
            {
                auto row = r.removeFromTop( 30 );
                startLabel.setBounds( row.removeFromLeft( 170 ) );
                startBox.setBounds( row );
            }
            r.removeFromTop( 12 );
            liveHeading.setBounds( r.removeFromTop( 28 ) );
            for( int i = 0; i < liveControls.size(); ++i )
            {
                auto row = r.removeFromTop( 34 );
                liveLabels[i]->setBounds( row.removeFromLeft( 170 ) );
                liveControls[i]->setBounds( row.reduced( 0, 3 ) );
            }
            r.removeFromTop( 8 );
            info.setBounds( r );
        }

    private:
        StudioApp& app;
        juce::AudioDeviceSelectorComponent devices;
        juce::Label heading, info;
        juce::ComboBox clipBits, memory;
        juce::ToggleButton stems;
        juce::Label startLabel;
        juce::ComboBox startBox;
        juce::Label liveHeading;
        juce::ComboBox clockOut, clockIn, cueOut, clickTo;
        juce::StringArray outPorts, inPorts;
        juce::OwnedArray<juce::Label> liveLabels;
        juce::Array<juce::Component*> liveControls;
        juce::OwnedArray<juce::Label> labels;
        juce::Array<juce::Component*> controls;
    };

    // ---- Export ---------------------------------------------------------------------------------
    class ExportPanel : public juce::Component, private juce::Timer
    {
    public:
        explicit ExportPanel( StudioApp& a ) : app( a )
        {
            const auto list = app.takes();
            for( int i = 0; i < list.size(); ++i ) take.addItem( list[i].getFileNameWithoutExtension(), i + 1 );
            takes = list;
            take.setSelectedId( 1, juce::dontSendNotification );
            take.setTextWhenNothingSelected( "No takes yet: press Take (the red button) and play" );
            add( "Take", take );

            type.addItem( "WAV", 1 );
            type.addItem( "AIFF", 2 );
            type.addItem( "FLAC (lossless, smaller)", 3 );
            type.addItem( "MP3", 4 );
            type.setSelectedId( app.settings().getIntValue( "exportType", 1 ), juce::dontSendNotification );
            type.onChange = [this] { refreshChoices(); };
            add( "File type", type );
            add( "Sample rate", rate );
            add( "Bit depth", bits );
            for( int k : { 128, 192, 256, 320 } ) kbps.addItem( juce::String( k ) + " kbps", k );
            kbps.setSelectedId( app.settings().getIntValue( "exportKbps", 320 ), juce::dontSendNotification );
            add( "MP3 quality", kbps );

            normalise.setButtonText( "Normalise (loudest peak to -0.3 dB)" );
            normalise.setToggleState( app.settings().getBoolValue( "exportNormalise", false ), juce::dontSendNotification );
            addAndMakeVisible( normalise );
            dither.setButtonText( "Dither (smoother quiet parts at 16 / 24-bit)" );
            dither.setToggleState( app.settings().getBoolValue( "exportDither", true ), juce::dontSendNotification );
            addAndMakeVisible( dither );
            stems.setButtonText( "Export the stems too (if this take has them)" );
            stems.setToggleState( true, juce::dontSendNotification );
            addAndMakeVisible( stems );

            go.setButtonText( "Export" );
            go.onClick = [this] { start(); };
            addAndMakeVisible( go );
            reveal.setButtonText( "Show the file" );
            reveal.onClick = [this] { if( lastFile.exists() ) lastFile.revealToUser(); };
           #if JUCE_IOS
            reveal.setVisible( false );
           #else
            addChildComponent( reveal );
           #endif
            msg.setFont( obz::font( skin(), obz::Face::Label, 13.f ) );
            msg.setColour( juce::Label::textColourId, skin().muted );
            msg.setJustificationType( juce::Justification::topLeft );
            msg.setText( "Files go to " + app.exportsFolder().getFullPathName()
                         + ( obzIsIOS ? "\n(Files app > On My iPad > OB Studio)" : "" ), juce::dontSendNotification );
            addAndMakeVisible( msg );
            addAndMakeVisible( bar );
            refreshChoices();
            setSize( 560, 470 );
        }

        ~ExportPanel() override { if( job != nullptr ) job->cancel = true; }

        void add( const juce::String& name, juce::ComboBox& c )
        {
            labels.add( makeLabel( name ) );
            addAndMakeVisible( labels.getLast() );
            addAndMakeVisible( c );
            combos.add( &c );
        }

        void refreshChoices()
        {
            const auto t = (FileType)( type.getSelectedId() - 1 );
            const auto keepRate = rate.getSelectedId() != 0 ? rate.getSelectedId() : app.settings().getIntValue( "exportRate", 48000 );
            const auto keepBits = bits.getSelectedId() != 0 ? bits.getSelectedId() : app.settings().getIntValue( "exportBits", 24 );
            rate.clear( juce::dontSendNotification );
            for( auto r : sampleRatesFor( t ) ) rate.addItem( juce::String( r / 1000.0, r == 44100.0 || r == 88200.0 ? 1 : 0 ) + " kHz", (int)r );
            bits.clear( juce::dontSendNotification );
            for( int b : bitDepthsFor( t ) ) bits.addItem( b == 32 ? juce::String( "32-bit float" ) : juce::String( b ) + "-bit", b );
            rate.setSelectedId( keepRate, juce::dontSendNotification );
            if( rate.getSelectedId() == 0 ) rate.setSelectedItemIndex( 0, juce::dontSendNotification );
            bits.setSelectedId( keepBits, juce::dontSendNotification );
            if( bits.getSelectedId() == 0 ) bits.setSelectedItemIndex( bits.getNumItems() - 1, juce::dontSendNotification );
            kbps.setEnabled( t == FileType::Mp3 );
            bits.setEnabled( t != FileType::Mp3 );
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced( 16 );
            for( int i = 0; i < combos.size(); ++i )
            {
                auto row = r.removeFromTop( 36 );
                labels[i]->setBounds( row.removeFromLeft( 120 ) );
                combos[i]->setBounds( row.reduced( 0, 4 ) );
            }
            normalise.setBounds( r.removeFromTop( 30 ) );
            dither.setBounds( r.removeFromTop( 30 ) );
            stems.setBounds( r.removeFromTop( 30 ) );
            r.removeFromTop( 8 );
            auto buttons = r.removeFromTop( 40 );
            go.setBounds( buttons.removeFromLeft( 160 ) );
            buttons.removeFromLeft( 10 );
            reveal.setBounds( buttons.removeFromLeft( 160 ) );
            r.removeFromTop( 8 );
            bar.setBounds( r.removeFromTop( 20 ) );
            msg.setBounds( r.withTrimmedTop( 6 ) );
        }

    private:
        struct Job
        {
            std::atomic<float> progress{ 0 };
            std::atomic<bool> cancel{ false }, done{ false };
            juce::String result;
            juce::File out;
        };

        void start()
        {
            if( job != nullptr ) { job->cancel = true; return; }
            const int i = take.getSelectedId() - 1;
            if( !juce::isPositiveAndBelow( i, takes.size() ) ) { msg.setText( "Record a take first: the red Take button records everything you hear.", juce::dontSendNotification ); return; }
            ExportSettings s;
            s.type = (FileType)( type.getSelectedId() - 1 );
            s.sampleRate = rate.getSelectedId();
            s.bits = s.type == FileType::Mp3 ? 16 : bits.getSelectedId();
            s.mp3Kbps = kbps.getSelectedId();
            s.normalise = normalise.getToggleState();
            s.dither = dither.getToggleState();
            auto& st = app.settings();
            st.setValue( "exportType", type.getSelectedId() );
            st.setValue( "exportRate", rate.getSelectedId() );
            st.setValue( "exportBits", bits.getSelectedId() );
            st.setValue( "exportKbps", kbps.getSelectedId() );
            st.setValue( "exportNormalise", s.normalise );
            st.setValue( "exportDither", s.dither );

            const auto src = takes[i];
            juce::Array<std::pair<juce::File, juce::File>> work;
            const auto folder = app.exportsFolder();
            folder.createDirectory();
            const auto base = src.getFileNameWithoutExtension() + " (" + s.describe() + ")";
            work.add( { src, folder.getChildFile( base + s.extension() ) } );
            const auto stemDir = src.getSiblingFile( src.getFileNameWithoutExtension() + " stems" );
            if( stems.getToggleState() && stemDir.isDirectory() )
                for( const auto& f : stemDir.findChildFiles( juce::File::findFiles, false, "*.wav" ) )
                    work.add( { f, folder.getChildFile( base + " stems" ).getChildFile( f.getFileNameWithoutExtension() + s.extension() ) } );

            job = std::make_shared<Job>();
            job->out = work[0].second;
            auto j = job;
            juce::Thread::launch( [j, work, s] {
                for( int k = 0; k < work.size() && !j->cancel.load(); ++k )
                {
                    work[k].second.getParentDirectory().createDirectory();
                    std::atomic<float> p{ 0 };
                    const auto err = exportAudio( work[k].first, work[k].second, s, &p, &j->cancel );
                    j->progress = (float)( k + 1 ) / (float)work.size();
                    if( err.isNotEmpty() ) { j->result = err; break; }
                }
                j->done = true;
            } );
            go.setButtonText( "Cancel" );
            msg.setText( "Exporting " + juce::String( work.size() ) + ( work.size() == 1 ? " file..." : " files..." ), juce::dontSendNotification );
            startTimerHz( 10 );
        }

        void timerCallback() override
        {
            if( job == nullptr ) return;
            progress = job->progress.load();
            if( !job->done.load() ) return;
            stopTimer();
            go.setButtonText( "Export" );
            if( job->result.isEmpty() )
            {
                lastFile = job->out;
                msg.setText( "Saved: " + job->out.getFullPathName(), juce::dontSendNotification );
                reveal.setVisible( !obzIsIOS );
                app.say( "Exported " + job->out.getFileName() );
            }
            else msg.setText( job->result, juce::dontSendNotification );
            job.reset();
        }

        StudioApp& app;
        juce::Array<juce::File> takes;
        juce::ComboBox take, type, rate, bits, kbps;
        juce::ToggleButton normalise, dither, stems;
        juce::TextButton go, reveal;
        juce::Label msg;
        double progress = 0;
        juce::ProgressBar bar{ progress };
        juce::OwnedArray<juce::Label> labels;
        juce::Array<juce::ComboBox*> combos;
        std::shared_ptr<Job> job;
        juce::File lastFile;
    };

    // ---- Plugin manager (scan) -------------------------------------------------------------------
    class PluginManager : public juce::Component
    {
    public:
        explicit PluginManager( StudioApp& a )
            : list( a.host->formats, a.host->known, a.host->deadMansPedal(), &a.settings(), true )
        {
            list.setNumberOfThreadsForScanning( 1 ); // AUv3 plugins only open off the message thread
            addAndMakeVisible( list );
            note.setText(
               #if JUCE_IOS
                "AUv3 apps on this iPad show up in the slot menus by themselves. Options > Scan only adds details (in / out counts).",
               #else
                "Audio Units show up by themselves. For VST3 and LV2: Options > Scan for new or updated ... plug-ins. A plugin that crashes the scan is skipped next time.",
               #endif
                juce::dontSendNotification );
            note.setFont( obz::font( skin(), obz::Face::Label, 13.f ) );
            note.setColour( juce::Label::textColourId, skin().muted );
            addAndMakeVisible( note );
            setSize( 760, 560 );
        }
        void resized() override
        {
            auto r = getLocalBounds().reduced( 8 );
            note.setBounds( r.removeFromBottom( 40 ) );
            list.setBounds( r );
        }

    private:
        juce::PluginListComponent list;
        juce::Label note;
    };
}

juce::Component* makeSettingsPanel( StudioApp& app ) { return new SettingsPanel( app ); }
juce::Component* makeExportPanel( StudioApp& app ) { return new ExportPanel( app ); }
juce::Component* makePluginManager( StudioApp& app ) { return new PluginManager( app ); }
