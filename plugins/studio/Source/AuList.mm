// Lists the Audio Units installed on this iPad / Mac (AUv3 apps too) without opening them, so they
// show up in the slot menus at once, with no scan. Same identifiers as JUCE's AudioUnit format,
// so JUCE opens them as usual when picked.
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginHost.h"
#include <AudioToolbox/AudioToolbox.h>

namespace
{
juce::String fourCC( OSType t )
{
    const char c[5] = { (char)( ( t >> 24 ) & 0xff ), (char)( ( t >> 16 ) & 0xff ), (char)( ( t >> 8 ) & 0xff ), (char)( t & 0xff ), 0 };
    return juce::String::fromUTF8( c, 4 );
}

const char* folderFor( OSType type )
{
    switch( type )
    {
        case kAudioUnitType_MusicDevice: return "Synths/";
        case kAudioUnitType_MusicEffect:
        case kAudioUnitType_Effect: return "Effects/";
        case kAudioUnitType_Generator: return "Generators/";
        case kAudioUnitType_MIDIProcessor: return "MidiEffects/";
        default: return nullptr;
    }
}
}

int obzListAudioUnits( juce::KnownPluginList& known )
{
    int added = 0;
    AudioComponent comp = nullptr;
    for( ;; )
    {
        AudioComponentDescription any{};
        comp = AudioComponentFindNext( comp, &any );
        if( comp == nullptr ) break;
        AudioComponentDescription d{};
        if( AudioComponentGetDescription( comp, &d ) != noErr ) continue;
        const char* folder = folderFor( d.componentType );
        if( folder == nullptr ) continue;
        if( fourCC( d.componentManufacturer ) == "appl" ) continue; // Apple's built-in utility units

        juce::String full, maker, name;
        CFStringRef cf = nullptr;
        if( AudioComponentCopyName( comp, &cf ) == noErr && cf != nullptr ) { full = juce::String::fromCFString( cf ); CFRelease( cf ); }
        name = full;
        if( full.contains( ":" ) ) { maker = full.upToFirstOccurrenceOf( ":", false, false ).trim(); name = full.fromFirstOccurrenceOf( ":", false, false ).trim(); }
        if( maker.containsIgnoreCase( "OpenBeatz" ) ) continue; // already built in

        juce::PluginDescription p;
        p.name = p.descriptiveName = name.isEmpty() ? fourCC( d.componentSubType ) : name;
        p.fileOrIdentifier = juce::String( "AudioUnit:" ) + folder + fourCC( d.componentType ) + "," + fourCC( d.componentSubType ) + "," + fourCC( d.componentManufacturer );
        p.uniqueId = p.deprecatedUid = (int)d.componentType ^ (int)d.componentSubType ^ (int)d.componentManufacturer;
        p.pluginFormatName = "AudioUnit";
        p.manufacturerName = maker;
        p.isInstrument = d.componentType == kAudioUnitType_MusicDevice;
        p.category = p.isInstrument ? "Synth" : d.componentType == kAudioUnitType_MIDIProcessor ? "MIDI" : "Effect";
        p.numInputChannels = p.isInstrument ? 0 : 2;
        p.numOutputChannels = 2;
        UInt32 v = 0;
        if( AudioComponentGetVersion( comp, &v ) == noErr )
            p.version = juce::String( ( v >> 16 ) & 0xffff ) + "." + juce::String( ( v >> 8 ) & 0xff ) + "." + juce::String( v & 0xff );
        p.lastInfoUpdateTime = juce::Time::getCurrentTime();

        bool have = false;
        for( const auto& k : known.getTypes() )
            if( k.fileOrIdentifier == p.fileOrIdentifier ) { have = true; break; }
        if( !have && known.addType( p ) ) ++added;
    }
    return added;
}
