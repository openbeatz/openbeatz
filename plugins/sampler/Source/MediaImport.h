// Getting sound into OB SPL3000: audio files of any common kind, and the sound track of videos
// (screen recordings, phone videos). On iPad / Mac the video part uses Apple's AVFoundation; the
// iPad can also pick a video straight from the Photos library.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "SamplerEngine.h"

namespace obzspl::media
{
// Longest sound we take in (a screen recording can be long: trim it, then Crop to free the memory).
constexpr double MaxImportSeconds = 6.0 * 60.0;

// File types the import button offers.
juce::String filePatterns();
bool isVideo( const juce::File& f );

// Decodes a file into a sample (blocking: call it from a background thread). Empty on failure, with
// error set to something you can show.
SamplePtr load( const juce::File& f, juce::String& error );

// Apple only (AVFoundation): the sound of any video or audio file the system can play. False elsewhere.
bool platformDecode( const juce::File& f, juce::AudioBuffer<float>& out, double& rate, double maxSeconds );

// iPad / iPhone: lets you pick a video (or audio) from the Photos library; done gets a temporary copy
// (or an empty File if cancelled). Elsewhere it's not offered.
bool canPickFromPhotos();
void pickFromPhotos( juce::Component& from, std::function<void( juce::File )> done );

// ---- the samples folder you browse from the KeyLab (e.g. iCloud Drive > Samples) ----
// The folder picked last time, or (Mac) iCloud Drive/Samples when it's there. Empty File if none.
// On iPad the folder is reached through a bookmark the system gave us when it was picked.
juce::File sampleFolder();
// Opens the system's folder picker (iPad: the Files picker, Mac / Linux: a folder dialog) and
// remembers the choice. done gets the folder (empty if cancelled). Message thread.
void pickSampleFolder( std::function<void( juce::File )> done );
// iCloud files not on the device yet show up as ".name.wav.icloud": the file they stand for.
juce::File realFileFor( const juce::File& f );
// Makes sure an iCloud file is on the device (downloads it; blocking, call from a background thread).
bool makeLocal( const juce::File& f );
bool isSoundFile( const juce::File& f ); // audio or video we can load (looks through .icloud names)

// Writes a sample as a WAV file (24-bit).
bool writeWav( const juce::File& f, const juce::AudioBuffer<float>& audio, double rate );
} // namespace obzspl::media
