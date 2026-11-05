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

// Writes a sample as a WAV file (24-bit).
bool writeWav( const juce::File& f, const juce::AudioBuffer<float>& audio, double rate );
} // namespace obzspl::media
