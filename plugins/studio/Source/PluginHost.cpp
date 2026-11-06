// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginHost.h"
#include "ObFx.h"
#include "../../epiano/Source/PluginProcessor.h"
#include "../../mono/Source/PluginProcessor.h"
#include "../../poly/Source/PluginProcessor.h"
#include "../../penta/Source/PluginProcessor.h"
#include "../../fm/Source/PluginProcessor.h"
#include "../../organ/Source/PluginProcessor.h"
#include "../../piano/Source/PluginProcessor.h"
#include "../../sampler/Source/PluginProcessor.h"
#include "../../stage/Source/StageProcessor.h"
#include "../../amp/Source/RackProcessor.h"

struct PluginHost::Listener : juce::ChangeListener
{
    explicit Listener( PluginHost& h ) : host( h ) {}
    void changeListenerCallback( juce::ChangeBroadcaster* ) override { host.saveList(); }
    PluginHost& host;
};

PluginHost::PluginHost( juce::PropertiesFile& settings ) : props( settings )
{
    formats.addDefaultFormats();
    if( auto xml = props.getXmlValue( "pluginList" ) ) known.recreateFromXml( *xml );
    listener = std::make_unique<Listener>( *this );
    known.addChangeListener( listener.get() );
    findAudioUnits(); // plugins installed since last time show up straight away
}

#if JUCE_MAC || JUCE_IOS
int obzListAudioUnits( juce::KnownPluginList& known ); // AuList.mm
#endif

int PluginHost::findAudioUnits()
{
   #if JUCE_MAC || JUCE_IOS
    return obzListAudioUnits( known );
   #else
    return 0;
   #endif
}

PluginHost::~PluginHost() { known.removeChangeListener( listener.get() ); }

juce::File PluginHost::deadMansPedal() const { return props.getFile().getSiblingFile( "PluginScanCrash.txt" ); }

void PluginHost::saveList()
{
    if( auto xml = known.createXml() ) props.setValue( "pluginList", xml.get() );
    props.saveIfNeeded();
}

const std::vector<PluginHost::Internal>& PluginHost::internals()
{
    static const std::vector<Internal> list{
        { "epiano", "OB EPiano", "Tine, reed and electric grand models", true },
        { "mono", "OB Mono", "Fat mono synth (bass, leads)", true },
        { "poly", "OB Poly", "Warm 80s poly", true },
        { "penta", "OB Penta", "Two-oscillator poly", true },
        { "fm", "OB FM", "6-operator FM, loads .syx banks", true },
        { "organ", "OB Tonewheel", "Tonewheel organ + rotary", true },
        { "piano", "OB Piano", "Acoustic grand: felt, lofi, room", true },
        { "spl3000", "OB SPL3000", "Pad sampler and drum sequencer", true },
        { "stage", "OB Stage", "Every OB instrument + Stage FX + the Looper", true },
        { "amp", "OB Amp", "Guitar and bass amps, cabinets, pedals", false },
        { "preamp", "OB Preamp", "Mic preamps for vocals and acoustic, comp, de-ess", false },
        { "obfx", "OB FX", "Drive, mod, delay, reverb, lofi (from Stage)", false },
    };
    return list;
}

void PluginHost::createInternal( const juce::String& id, Done done )
{
    std::unique_ptr<juce::AudioProcessor> p;
    if( id == "epiano" ) p = std::make_unique<EPianoProcessor>();
    else if( id == "mono" ) p = std::make_unique<MonoProcessor>();
    else if( id == "poly" ) p = std::make_unique<PolyProcessor>();
    else if( id == "penta" ) p = std::make_unique<PentaProcessor>();
    else if( id == "fm" ) p = std::make_unique<FMProcessor>();
    else if( id == "organ" ) p = std::make_unique<OrganProcessor>();
    else if( id == "piano" ) p = std::make_unique<PianoProcessor>();
    else if( id == "spl3000" ) p = std::make_unique<SplProcessor>();
    else if( id == "stage" ) p = std::make_unique<StageProcessor>();
    else if( id == "obfx" ) p = std::make_unique<ObFxProcessor>();
    else if( id == "amp" ) p = std::make_unique<ObAmpProcessor>();
    else if( id == "preamp" ) p = std::make_unique<ObPreampProcessor>();
    if( p == nullptr ) { done( nullptr, "Unknown OpenBeatz plugin: " + id ); return; }
    ids[p.get()] = id;
    done( std::move( p ), {} );
}

void PluginHost::createPlugin( const juce::PluginDescription& d, double rate, int block, Done done )
{
    formats.createPluginInstanceAsync( d, rate, block, [done]( std::unique_ptr<juce::AudioPluginInstance> inst, const juce::String& err ) {
        done( std::unique_ptr<juce::AudioProcessor>( inst.release() ), err );
    } );
}

std::unique_ptr<juce::XmlElement> PluginHost::describe( juce::AudioProcessor& p ) const
{
    auto e = std::make_unique<juce::XmlElement>( "Plugin" );
    if( auto it = ids.find( &p ); it != ids.end() ) e->setAttribute( "ob", it->second );
    else if( auto* inst = dynamic_cast<juce::AudioPluginInstance*>( &p ) ) e->addChildElement( inst->getPluginDescription().createXml().release() );
    juce::MemoryBlock state;
    p.getStateInformation( state );
    e->setAttribute( "state", state.toBase64Encoding() );
    return e;
}

void PluginHost::restore( const juce::XmlElement& e, double rate, int block, Done done )
{
    auto state = std::make_shared<juce::MemoryBlock>();
    state->fromBase64Encoding( e.getStringAttribute( "state" ) );
    auto withState = [state, done]( std::unique_ptr<juce::AudioProcessor> p, const juce::String& err ) {
        if( p != nullptr && state->getSize() > 0 ) p->setStateInformation( state->getData(), (int)state->getSize() );
        done( std::move( p ), err );
    };
    if( e.hasAttribute( "ob" ) ) { createInternal( e.getStringAttribute( "ob" ), withState ); return; }
    juce::PluginDescription d;
    if( auto* x = e.getChildByName( "PLUGIN" ); x != nullptr && d.loadFromXml( *x ) )
    {
        // prefer the copy the scan found (paths can move between versions)
        for( const auto& k : known.getTypes() )
            if( k.isDuplicateOf( d ) ) { d = k; break; }
        createPlugin( d, rate, block, withState );
        return;
    }
    done( nullptr, "Unknown plugin in the session" );
}

juce::String PluginHost::displayName( juce::AudioProcessor* p ) const
{
    if( p == nullptr ) return {};
    if( auto it = ids.find( p ); it != ids.end() )
        for( const auto& i : internals() )
            if( i.id == it->second ) return i.name;
    return p->getName();
}

juce::Array<int> PluginHost::menuList( bool instruments ) const
{
    const auto types = known.getTypes();
    juce::Array<int> out;
    for( int i = 0; i < types.size(); ++i )
        if( types.getReference( i ).isInstrument == instruments ) out.add( i );
    std::sort( out.begin(), out.end(), [&types]( int x, int y ) {
        const auto& a = types.getReference( x );
        const auto& b = types.getReference( y );
        return a.manufacturerName == b.manufacturerName ? a.name.compareNatural( b.name ) < 0 : a.manufacturerName.compareNatural( b.manufacturerName ) < 0;
    } );
    return out;
}

juce::PopupMenu PluginHost::menu( bool instruments, bool canRemove )
{
    findAudioUnits(); // cheap: picks up apps installed while Studio was open
    juce::PopupMenu m;
    m.addSectionHeader( "OpenBeatz" );
    const auto& in = internals();
    for( int i = 0; i < (int)in.size(); ++i )
        if( in[(size_t)i].instrument == instruments ) m.addItem( i + 1, in[(size_t)i].name + "   - " + in[(size_t)i].blurb );

    const auto list = menuList( instruments );
    const auto types = known.getTypes();
    m.addSectionHeader( instruments ? "Your instruments" : "Your effects" );
    if( list.isEmpty() ) m.addItem( -1, instruments ? "No other instruments found" : "No other effects found", false );
   #if JUCE_IOS
    // iPad: one flat list with a heading per maker (submenus open late on touch)
    juce::String lastMaker = "-";
    for( int i = 0; i < list.size(); ++i )
    {
        const auto& d = types.getReference( list[i] );
        if( d.manufacturerName != lastMaker ) { lastMaker = d.manufacturerName; m.addSectionHeader( lastMaker.isEmpty() ? "Other" : lastMaker ); }
        m.addItem( PluginBase + list[i], d.name );
    }
   #else
    juce::String maker;
    juce::PopupMenu sub;
    auto flush = [&] { if( sub.getNumItems() > 0 ) m.addSubMenu( maker.isEmpty() ? "Other" : maker, sub ); sub = {}; };
    for( int i = 0; i < list.size(); ++i )
    {
        const auto& d = types.getReference( list[i] );
        if( d.manufacturerName != maker ) { flush(); maker = d.manufacturerName; }
        sub.addItem( PluginBase + list[i], d.name + " (" + d.pluginFormatName + ")" );
    }
    flush();
   #endif
    m.addSeparator();
    m.addItem( ScanItem, "Scan for plugins..." );
    if( canRemove ) m.addItem( RemoveItem, "Remove" );
    return m;
}

void PluginHost::runMenuChoice( int id, bool, double rate, int block, Done done )
{
    const auto& in = internals();
    if( id >= 1 && id <= (int)in.size() ) { createInternal( in[(size_t)id - 1].id, std::move( done ) ); return; }
    if( id >= PluginBase && id < ScanItem )
    {
        const auto types = known.getTypes();
        if( juce::isPositiveAndBelow( id - PluginBase, types.size() ) ) createPlugin( types[id - PluginBase], rate, block, std::move( done ) );
    }
}
