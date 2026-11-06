// OpenBeatz Studio: the app (one window with the clip grid).
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "StudioApp.h"
#include "ClipGrid.h"

class StudioWindow : public juce::DocumentWindow
{
public:
    StudioWindow( StudioApp& app )
        : DocumentWindow( "OB Studio " OBZ_STUDIO_VERSION, obz::studio().bg, DocumentWindow::allButtons )
    {
       #if JUCE_IOS
        setUsingNativeTitleBar( false );
        setTitleBarHeight( 0 );
        setFullScreen( true );
        setContentOwned( new ClipGrid( app ), false );
       #else
        setUsingNativeTitleBar( true );
        setContentOwned( new ClipGrid( app ), true );
        setResizable( true, true );
        setResizeLimits( 1000, 640, 10000, 10000 );
        centreWithSize( 1320, 860 );
       #endif
        setVisible( true );
    }

    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
};

class StudioApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "OB Studio"; }
    const juce::String getApplicationVersion() override { return OBZ_STUDIO_VERSION; }
    bool moreThanOneInstanceAllowed() override { return false; }

    void initialise( const juce::String& ) override
    {
        app = std::make_unique<StudioApp>();
        window = std::make_unique<StudioWindow>( *app );
    }

    void shutdown() override
    {
        window.reset();
        app.reset();
    }

    void systemRequestedQuit() override
    {
        if( app == nullptr || !app->isDirty() || app->engine.numTracks() == 0 ) { quit(); return; }
        juce::AlertWindow::showAsync( juce::MessageBoxOptions()
                                          .withTitle( "Save before quitting?" )
                                          .withMessage( "Your session \"" + app->sessionName() + "\" has changes." )
                                          .withButton( "Save" )
                                          .withButton( "Don't save" )
                                          .withButton( "Cancel" )
                                          .withAssociatedComponent( window.get() ),
                                      [this]( int b ) {
                                          if( b == 1 )
                                          {
                                              if( app->sessionFolder == juce::File() ) app->saveAs( "Session " + juce::Time::getCurrentTime().formatted( "%Y-%m-%d %H-%M" ) );
                                              else app->save();
                                              quit();
                                          }
                                          else if( b == 2 ) quit();
                                      } );
    }

    void suspended() override
    {
        // iPad: going to the background saves (iOS may close the app any time after this)
        if( app == nullptr ) return;
        if( app->sessionFolder != juce::File() && app->isDirty() && !app->engine.isTakeRecording() ) app->save();
        else app->autosave();
        app->markRunning( false ); // iOS may close a background app without asking: that's not a crash
    }

    void resumed() override
    {
        if( app != nullptr ) app->markRunning( true );
    }

private:
    std::unique_ptr<StudioApp> app;
    std::unique_ptr<StudioWindow> window;
};

START_JUCE_APPLICATION( StudioApplication )
