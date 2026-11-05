// SPDX-License-Identifier: AGPL-3.0-or-later

#include "MediaImport.h"

namespace obzspl::media
{
namespace
{
    const char* const videoExtensions[] = { "mp4", "mov", "m4v", "3gp" };
}

juce::String filePatterns() { return "*.wav;*.aif;*.aiff;*.mp3;*.m4a;*.aac;*.caf;*.flac;*.ogg;*.mp4;*.mov;*.m4v;*.3gp"; }

bool isVideo( const juce::File& f )
{
    const auto ext = f.getFileExtension().trimCharactersAtStart( "." ).toLowerCase();
    for( auto* v : videoExtensions ) if( ext == v ) return true;
    return false;
}

SamplePtr load( const juce::File& fileIn, juce::String& error )
{
    const auto f = realFileFor( fileIn );
    makeLocal( f ); // an iCloud file: fetch it first
    if( !f.existsAsFile() ) { error = "Can't open that file"; return nullptr; }

    auto s = std::make_shared<Sample>();
    s->name = f.getFileNameWithoutExtension().substring( 0, 40 );
    bool ok = false;

    if( !isVideo( f ) )
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        if( std::unique_ptr<juce::AudioFormatReader> reader{ formats.createReaderFor( f ) } )
        {
            const auto frames = juce::jmin( reader->lengthInSamples, (juce::int64)( MaxImportSeconds * reader->sampleRate ) );
            if( frames > 0 && reader->sampleRate > 1000 )
            {
                const int ch = juce::jlimit( 1, 2, (int)reader->numChannels );
                s->audio.setSize( ch, (int)frames );
                reader->read( &s->audio, 0, (int)frames, 0, true, ch > 1 );
                s->rate = reader->sampleRate;
                ok = true;
            }
        }
    }
    if( !ok )
    {
        double rate = 0;
        ok = platformDecode( f, s->audio, rate, MaxImportSeconds ) && s->audio.getNumSamples() > 0;
        s->rate = rate;
    }
    if( !ok )
    {
        error = isVideo( f ) ? "Couldn't get the sound out of that video" : "Couldn't read that file";
        return nullptr;
    }
    // silent? (a video without sound)
    if( s->audio.getMagnitude( 0, s->audio.getNumSamples() ) < 1.0e-5f ) { error = "That file has no sound"; return nullptr; }
    return s;
}

bool writeWav( const juce::File& f, const juce::AudioBuffer<float>& audio, double rate )
{
    f.deleteFile();
    std::unique_ptr<juce::OutputStream> os( f.createOutputStream().release() );
    if( os == nullptr ) return false;
    juce::WavAudioFormat wav;
    auto opts = juce::AudioFormatWriterOptions{}.withSampleRate( rate ).withNumChannels( audio.getNumChannels() ).withBitsPerSample( 24 );
    if( auto w = wav.createWriterFor( os, opts ) )
        return w->writeFromAudioSampleBuffer( audio, 0, audio.getNumSamples() );
    return false;
}

juce::File realFileFor( const juce::File& f )
{
    const auto n = f.getFileName();
    if( n.startsWithChar( '.' ) && n.endsWithIgnoreCase( ".icloud" ) )
        return f.getSiblingFile( n.substring( 1, n.length() - 7 ) );
    return f;
}

bool isSoundFile( const juce::File& f )
{
    const auto real = realFileFor( f );
    if( real.getFileName().startsWithChar( '.' ) ) return false;
    return real.hasFileExtension( "wav;aif;aiff;mp3;m4a;aac;caf;flac;ogg;mp4;mov;m4v;3gp" );
}

#if !JUCE_IOS
namespace
{
    juce::File folderSettingFile()
    {
        return juce::File::getSpecialLocation( juce::File::userApplicationDataDirectory ).getChildFile( "OpenBeatz" ).getChildFile( "OB SPL3000 samples folder.txt" );
    }
}

juce::File sampleFolder()
{
    const auto saved = folderSettingFile().loadFileAsString().trim();
    if( saved.isNotEmpty() && juce::File::isAbsolutePath( saved ) && juce::File( saved ).isDirectory() ) return juce::File( saved );
   #if JUCE_MAC
    const auto cloud = juce::File::getSpecialLocation( juce::File::userHomeDirectory ).getChildFile( "Library/Mobile Documents/com~apple~CloudDocs/Samples" );
    if( cloud.isDirectory() ) return cloud;
   #endif
    return {};
}

void pickSampleFolder( std::function<void( juce::File )> done )
{
    auto chooser = std::make_shared<juce::FileChooser>( "Pick your samples folder", sampleFolder() );
    chooser->launchAsync( juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [chooser, done]( const juce::FileChooser& fc ) {
        const auto f = fc.getResult();
        if( f.isDirectory() )
        {
            folderSettingFile().getParentDirectory().createDirectory();
            folderSettingFile().replaceWithText( f.getFullPathName() );
        }
        if( done ) done( f.isDirectory() ? f : juce::File() );
    } );
}
#endif

#if !( JUCE_MAC || JUCE_IOS )
bool makeLocal( const juce::File& f ) { return f.existsAsFile(); }
#endif

#if !( JUCE_MAC || JUCE_IOS )
bool platformDecode( const juce::File&, juce::AudioBuffer<float>&, double&, double ) { return false; }
#endif
#if !JUCE_IOS
bool canPickFromPhotos() { return false; }
void pickFromPhotos( juce::Component&, std::function<void( juce::File )> done ) { if( done ) done( {} ); }
#endif
} // namespace obzspl::media
