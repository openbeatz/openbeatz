// Saving and opening Studio sessions. A session is a folder:
//   <name>/Session.obstudio   tracks, clips, mixer, plugins and their settings (XML)
//   <name>/Audio/             each audio clip as a WAV (24-bit or 32-bit float, as set in Settings)
//   <name>/Takes/             what the take recorder wrote (32-bit float WAV) and the stems
//   <name>/Exports/           files made by Export
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include "StudioEngine.h"
#include "PluginHost.h"

namespace sessionfile
{
juce::File sessionsFolder();                     // Documents/OB Studio (made if missing)
juce::File newSessionFolder( const juce::String& name ); // a free folder name inside it
constexpr const char* FileName = "Session.obstudio";

// Returns an empty string when it worked, else what went wrong. clipBits: 24 or 32 (float).
// cache (optional, one per folder): audio files written before and their clip versions; unchanged clips
// aren't written again (saving and autosaving stay quick with lots of audio).
juce::String save( obzstudio::StudioEngine& engine, PluginHost& host, const juce::File& folder, int clipBits,
                   std::map<juce::String, juce::uint32>* cache = nullptr );

// Empties the engine, then loads the session. Plugins load in the background; done() runs when all are in
// (with a list of anything that couldn't be loaded). dispose() gets plugins that were removed.
void load( obzstudio::StudioEngine& engine, PluginHost& host, const juce::File& folder,
           std::function<void( const juce::String& problems )> done );

// Sessions from before Studio 1.9 have no send effects (Studio then puts in the usual reverb and delay).
bool hasSends( const juce::File& folder );

// Removes every track and master effect (plugins are deleted here, on the message thread).
void clear( obzstudio::StudioEngine& engine, PluginHost& host );
}
