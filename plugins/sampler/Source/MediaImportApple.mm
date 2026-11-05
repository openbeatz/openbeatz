// Apple side of the import: the sound of any video / audio file through AVFoundation, and (iPad /
// iPhone) picking a video from the Photos library.
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "MediaImport.h"

#import <AVFoundation/AVFoundation.h>
#if JUCE_IOS
 #import <UIKit/UIKit.h>
 #import <PhotosUI/PhotosUI.h>
 #import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#endif

namespace obzspl::media
{
bool platformDecode( const juce::File& f, juce::AudioBuffer<float>& out, double& rate, double maxSeconds )
{
    @autoreleasepool
    {
        NSURL* url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:f.getFullPathName().toRawUTF8()]];
        const BOOL scoped = [url startAccessingSecurityScopedResource];

        AVURLAsset* asset = [AVURLAsset URLAssetWithURL:url options:nil];
        NSError* err = nil;
        AVAssetReader* reader = [AVAssetReader assetReaderWithAsset:asset error:&err];
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        NSArray<AVAssetTrack*>* tracks = [asset tracksWithMediaType:AVMediaTypeAudio];
#pragma clang diagnostic pop
        if( reader == nil || tracks.count == 0 )
        {
            if( scoped ) [url stopAccessingSecurityScopedResource];
            return false;
        }

        const double sr = 48000.0;
        NSDictionary* settings = @{
            AVFormatIDKey : @( kAudioFormatLinearPCM ),
            AVSampleRateKey : @( sr ),
            AVNumberOfChannelsKey : @2,
            AVLinearPCMBitDepthKey : @32,
            AVLinearPCMIsFloatKey : @YES,
            AVLinearPCMIsNonInterleaved : @NO,
            AVLinearPCMIsBigEndianKey : @NO,
        };
        // all the audio tracks, mixed (a screen recording can have the app sound and the mic)
        AVAssetReaderAudioMixOutput* output = [AVAssetReaderAudioMixOutput assetReaderAudioMixOutputWithAudioTracks:tracks audioSettings:settings];
        if( ![reader canAddOutput:output] )
        {
            if( scoped ) [url stopAccessingSecurityScopedResource];
            return false;
        }
        [reader addOutput:output];
        if( ![reader startReading] )
        {
            if( scoped ) [url stopAccessingSecurityScopedResource];
            return false;
        }

        const int maxFrames = (int)( maxSeconds * sr );
        std::vector<float> interleaved;
        interleaved.reserve( (size_t)sr * 2 * 30 );
        while( reader.status == AVAssetReaderStatusReading && (int)( interleaved.size() / 2 ) < maxFrames )
        {
            CMSampleBufferRef buffer = [output copyNextSampleBuffer];
            if( buffer == nullptr ) break;
            if( CMBlockBufferRef block = CMSampleBufferGetDataBuffer( buffer ) )
            {
                const size_t bytes = CMBlockBufferGetDataLength( block );
                const size_t at = interleaved.size();
                interleaved.resize( at + bytes / sizeof( float ) );
                CMBlockBufferCopyDataBytes( block, 0, bytes, interleaved.data() + at );
            }
            CFRelease( buffer );
        }
        [reader cancelReading];
        if( scoped ) [url stopAccessingSecurityScopedResource];

        const int frames = juce::jmin( maxFrames, (int)( interleaved.size() / 2 ) );
        if( frames <= 0 ) return false;
        out.setSize( 2, frames );
        float* l = out.getWritePointer( 0 );
        float* r = out.getWritePointer( 1 );
        for( int i = 0; i < frames; ++i ) { l[i] = interleaved[(size_t)i * 2]; r[i] = interleaved[(size_t)i * 2 + 1]; }
        rate = sr;
        return true;
    }
}

bool makeLocal( const juce::File& fIn )
{
    const auto f = realFileFor( fIn );
    @autoreleasepool
    {
        NSURL* url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:f.getFullPathName().toRawUTF8()]];
        NSNumber* ubiquitous = nil;
        [url getResourceValue:&ubiquitous forKey:NSURLIsUbiquitousItemKey error:nil];
        if( ubiquitous == nil || !ubiquitous.boolValue ) return f.existsAsFile();
        // reading through a file coordinator waits until iCloud has brought the file down
        __block BOOL ok = NO;
        NSError* err = nil;
        NSFileCoordinator* fc = [[NSFileCoordinator alloc] initWithFilePresenter:nil];
        [fc coordinateReadingItemAtURL:url options:NSFileCoordinatorReadingWithoutChanges error:&err byAccessor:^( NSURL* newURL ) {
            ok = [[NSFileManager defaultManager] fileExistsAtPath:newURL.path];
        }];
       #if !__has_feature( objc_arc )
        [fc release];
       #endif
        return ok || f.existsAsFile();
    }
}
} // namespace obzspl::media



#if JUCE_IOS
using PickDone = std::function<void( juce::File )>;

@interface OBZPhotoPicker : NSObject <PHPickerViewControllerDelegate>
@property ( nonatomic, assign ) PickDone* done;
@end

@implementation OBZPhotoPicker
- (void)picker:(PHPickerViewController*)picker didFinishPicking:(NSArray<PHPickerResult*>*)results
{
    [picker dismissViewControllerAnimated:YES completion:nil];
    PickDone* done = self.done;
    self.done = nullptr;
    auto finish = [done]( juce::File f ) {
        juce::MessageManager::callAsync( [done, f] {
            if( done != nullptr ) { if( *done ) ( *done )( f ); delete done; }
        } );
    };
    if( results.count == 0 ) { finish( {} ); return; }

    NSItemProvider* item = results.firstObject.itemProvider;
    NSString* type = [item hasItemConformingToTypeIdentifier:UTTypeMovie.identifier] ? UTTypeMovie.identifier
                   : [item hasItemConformingToTypeIdentifier:UTTypeAudio.identifier] ? UTTypeAudio.identifier : nil;
    if( type == nil ) { finish( {} ); return; }
    [item loadFileRepresentationForTypeIdentifier:type
                                completionHandler:^( NSURL* url, NSError* error ) {
                                    juce::ignoreUnused( error );
                                    // the file only lives while this runs: copy it out
                                    juce::File copy;
                                    if( url != nil )
                                    {
                                        const juce::File src( juce::String::fromUTF8( url.path.UTF8String ) );
                                        copy = juce::File::getSpecialLocation( juce::File::tempDirectory )
                                                   .getChildFile( "OB SPL3000 import" )
                                                   .getChildFile( src.getFileName() );
                                        copy.getParentDirectory().createDirectory();
                                        copy.deleteFile();
                                        if( !src.copyFileTo( copy ) ) copy = juce::File();
                                    }
                                    finish( copy );
                                }];
}
@end

using FolderDone = std::function<void( juce::File )>;
static NSString* const OBZFolderKey = @"OBZSampleFolderBookmark";

@interface OBZFolderPicker : NSObject <UIDocumentPickerDelegate>
@property ( nonatomic, assign ) FolderDone* done;
@end

@implementation OBZFolderPicker
- (void)finish:(juce::File)f
{
    FolderDone* done = self.done;
    self.done = nullptr;
    juce::MessageManager::callAsync( [done, f] {
        if( done != nullptr ) { if( *done ) ( *done )( f ); delete done; }
    } );
}
- (void)documentPicker:(UIDocumentPickerViewController*)controller didPickDocumentsAtURLs:(NSArray<NSURL*>*)urls
{
    juce::ignoreUnused( controller );
    NSURL* url = urls.firstObject;
    if( url == nil ) { [self finish:{}]; return; }
    [url startAccessingSecurityScopedResource]; // kept open while the app runs
    NSError* err = nil;
    NSData* bookmark = [url bookmarkDataWithOptions:0 includingResourceValuesForKeys:nil relativeToURL:nil error:&err];
    if( bookmark != nil ) [[NSUserDefaults standardUserDefaults] setObject:bookmark forKey:OBZFolderKey];
    [self finish:juce::File( juce::String::fromUTF8( url.path.UTF8String ) )];
}
- (void)documentPickerWasCancelled:(UIDocumentPickerViewController*)controller
{
    juce::ignoreUnused( controller );
    [self finish:{}];
}
@end

namespace obzspl::media
{
static UIViewController* topController()
{
    UIViewController* top = nil;
    for( UIScene* scene in UIApplication.sharedApplication.connectedScenes )
        if( [scene isKindOfClass:[UIWindowScene class]] )
            for( UIWindow* w in ( (UIWindowScene*)scene ).windows )
                if( w.isKeyWindow || top == nil ) top = w.rootViewController;
    while( top != nil && top.presentedViewController != nil ) top = top.presentedViewController;
    return top;
}

juce::File sampleFolder()
{
    static juce::File resolved;
    static NSData* resolvedFrom = nil;
    @autoreleasepool
    {
        NSData* bookmark = [[NSUserDefaults standardUserDefaults] objectForKey:OBZFolderKey];
        if( bookmark == nil ) return {};
        if( resolvedFrom != nil && [resolvedFrom isEqualToData:bookmark] && resolved.isDirectory() ) return resolved;
        BOOL stale = NO;
        NSError* err = nil;
        NSURL* url = [NSURL URLByResolvingBookmarkData:bookmark options:0 relativeToURL:nil bookmarkDataIsStale:&stale error:&err];
        if( url == nil ) return {};
        [url startAccessingSecurityScopedResource]; // kept open while the app runs
        if( stale )
            if( NSData* fresh = [url bookmarkDataWithOptions:0 includingResourceValuesForKeys:nil relativeToURL:nil error:nil] )
                [[NSUserDefaults standardUserDefaults] setObject:fresh forKey:OBZFolderKey];
       #if !__has_feature( objc_arc )
        [resolvedFrom release];
        resolvedFrom = [bookmark retain];
       #else
        resolvedFrom = bookmark;
       #endif
        resolved = juce::File( juce::String::fromUTF8( url.path.UTF8String ) );
        return resolved;
    }
}

void pickSampleFolder( std::function<void( juce::File )> done )
{
    static OBZFolderPicker* delegate = [[OBZFolderPicker alloc] init];
    UIViewController* top = topController();
    if( top == nil ) { if( done ) done( {} ); return; }
    UIDocumentPickerViewController* picker = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[ UTTypeFolder ]];
    delete delegate.done;
    delegate.done = new FolderDone( std::move( done ) );
    picker.delegate = delegate;
    picker.allowsMultipleSelection = NO;
    [top presentViewController:picker animated:YES completion:nil];
   #if !__has_feature( objc_arc )
    [picker release];
   #endif
}

bool canPickFromPhotos() { return true; }

void pickFromPhotos( juce::Component& from, std::function<void( juce::File )> done )
{
    static OBZPhotoPicker* delegate = [[OBZPhotoPicker alloc] init];
    UIViewController* top = nil;
    if( auto* peer = from.getPeer() )
        if( UIView* view = (UIView*)peer->getNativeHandle() )
        {
            top = view.window.rootViewController;
            while( top.presentedViewController != nil ) top = top.presentedViewController;
        }
    if( top == nil ) { if( done ) done( {} ); return; }

    PHPickerConfiguration* config = [[PHPickerConfiguration alloc] init];
    config.selectionLimit = 1;
    config.filter = [PHPickerFilter anyFilterMatchingSubfilters:@[ PHPickerFilter.videosFilter ]];
    config.preferredAssetRepresentationMode = PHPickerConfigurationAssetRepresentationModeCurrent;
    PHPickerViewController* picker = [[PHPickerViewController alloc] initWithConfiguration:config];
    delete delegate.done;
    delegate.done = new PickDone( std::move( done ) );
    picker.delegate = delegate;
    [top presentViewController:picker animated:YES completion:nil];
   #if !__has_feature( objc_arc )
    [picker release];
    [config release];
   #endif
}
} // namespace obzspl::media
#endif
