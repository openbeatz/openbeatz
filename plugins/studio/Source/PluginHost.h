// OpenBeatz Studio plugin host: makes the instruments and effects that go on tracks.
//   - OpenBeatz: every OB instrument (E-Piano, Mono, Poly, Penta, FM, Tonewheel), OB SPL3000,
//     OB Stage (all instruments + its Looper) and OB FX, built into the app from their own folders,
//     so they are the very same code as the single apps.
//   - Your plugins: AUv3 on iPad; AU, AUv3 and VST3 on the Mac (VST3 on Linux / Windows), found by a scan.
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include <map>

class PluginHost
{
public:
    explicit PluginHost( juce::PropertiesFile& settings );
    ~PluginHost();

    struct Internal { juce::String id, name, blurb; bool instrument; };
    static const std::vector<Internal>& internals();

    // Makes a plugin. "ob:<id>" for an OpenBeatz one, else a description from the scanned list.
    // The callback runs on the message thread (plugins may need to load asynchronously, AUv3 do).
    using Done = std::function<void( std::unique_ptr<juce::AudioProcessor>, const juce::String& error )>;
    void createInternal( const juce::String& id, Done done );
    void createPlugin( const juce::PluginDescription& d, double rate, int block, Done done );

    // Saving: what a slot holds (plugin identity + its state), and making it again from that.
    std::unique_ptr<juce::XmlElement> describe( juce::AudioProcessor& p ) const;
    void restore( const juce::XmlElement& e, double rate, int block, Done done );
    juce::String displayName( juce::AudioProcessor* p ) const;
    bool isInternal( juce::AudioProcessor* p ) const { return p != nullptr && ids.count( p ) > 0; }
    void forget( juce::AudioProcessor* p ) { ids.erase( p ); }

    // Menus for the slot buttons. Item ids: 1..999 OpenBeatz, 1000+ scanned plugins, 9000 scan, 9001 remove.
    enum { ScanItem = 9000, RemoveItem = 9001, PluginBase = 1000 };
    juce::PopupMenu menu( bool instruments, bool canRemove );
    void runMenuChoice( int id, bool instruments, double rate, int block, Done done ); // 0 / Remove handled by the caller

    juce::AudioPluginFormatManager formats;
    juce::KnownPluginList known;
    juce::File deadMansPedal() const;
    int findAudioUnits(); // adds installed AU / AUv3 (iPad apps too) without a scan; returns how many were new
    void saveList();
    juce::PropertiesFile& props;

private:
    std::map<juce::AudioProcessor*, juce::String> ids;
    juce::Array<int> menuList( bool instruments ) const; // indexes into known.getTypes()
    void listChanged();
    struct Listener;
    std::unique_ptr<juce::ChangeListener> listener;
};
