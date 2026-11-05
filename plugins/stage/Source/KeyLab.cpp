// SPDX-License-Identifier: AGPL-3.0-or-later

#include "KeyLab.h"

namespace keylab
{
namespace
{
    const juce::uint8 header[] = { 0x00, 0x20, 0x6B, 0x7F, 0x42 }; // Arturia, all devices, keyboard protocol

    juce::MidiMessage sysex( std::initializer_list<int> body, const std::vector<juce::uint8>& extra = {} )
    {
        std::vector<juce::uint8> d( std::begin( header ), std::end( header ) );
        for( int b : body ) d.push_back( (juce::uint8)( b & 0x7F ) );
        d.insert( d.end(), extra.begin(), extra.end() );
        return juce::MidiMessage::createSysExMessage( d.data(), (int)d.size() );
    }

    // Plain ASCII only (the screen has no accents), never a 0 byte, cut to fit.
    void addText( std::vector<juce::uint8>& d, const juce::String& text, int maxChars )
    {
        int n = 0;
        for( auto c : text )
        {
            if( n >= maxChars ) break;
            const int ch = (int)c;
            d.push_back( (juce::uint8)( ch >= 32 && ch < 127 ? ch : '?' ) );
            ++n;
        }
    }

    constexpr int Line1Chars = 11, Line2Chars = 18, ButtonChars = 6;
}

juce::MidiMessage connect() { return sysex( { 0x02, 0x0F, 0x40, 0x5A, 0x01 } ); }
juce::MidiMessage disconnect() { return sysex( { 0x02, 0x0F, 0x40, 0x5A, 0x00 } ); }
juce::MidiMessage requestProgram() { return sysex( { 0x01, 0x11, 0x40, 0x02 } ); }
juce::MidiMessage selectDawProgram() { return sysex( { 0x21, 0x11, 0x40, 0x02, 0x00, 0x01 } ); }

juce::MidiMessage screen( const juce::String& line1, const juce::String& line2, int icon )
{
    std::vector<juce::uint8> d{ 0x01 };
    addText( d, line1, Line1Chars );
    d.push_back( 0x00 );
    d.push_back( 0x02 );
    addText( d, line2, Line2Chars );
    d.push_back( 0x00 );
    if( icon > 0 )
    {
        d.push_back( 0x03 );
        d.push_back( (juce::uint8)( icon & 0x7F ) );
        d.push_back( 0x00 );
    }
    return sysex( { 0x04, 0x01, 0x60, icon > 0 ? 0x1A : 0x12 }, d );
}

juce::MidiMessage popup( const juce::String& line1, const juce::String& line2 )
{
    std::vector<juce::uint8> d{ 0x01 };
    addText( d, line1, Line2Chars );
    d.push_back( 0x00 );
    d.push_back( 0x02 );
    addText( d, line2, Line2Chars );
    d.push_back( 0x00 );
    return sysex( { 0x04, 0x01, 0x60, 0x17 }, d );
}

juce::MidiMessage footer( const juce::StringArray& labels )
{
    std::vector<juce::uint8> d;
    for( int i = 0; i < 4; ++i )
    {
        d.push_back( (juce::uint8)( ( i + 1 ) * 0x10 + 1 ) ); // button i+1, text
        addText( d, labels[i].isEmpty() ? juce::String( " " ) : labels[i], ButtonChars );
        d.push_back( 0x00 );
    }
    return sysex( { 0x04, 0x01, 0x60, 0x03 }, d );
}

int padNote( int pad )
{
    // Measured on Mike's mk3 (DAW mode, channel 11): pads 1-4 (top row) play 40-43, pads 5-8 (bottom
    // row) play 36-39; Pad Bank B adds 8.
    pad = juce::jlimit( 0, 15, pad );
    const int base = 36 + 8 * ( pad / 8 ), j = pad % 8;
    return j < 4 ? base + 4 + j : base + ( j - 4 );
}

juce::MidiMessage padColour( int pad, juce::Colour c )
{
    // light id for each pad note, from Ableton Live's KeyLab Essential mk3 script
    static const int lightForNote[16] = { 0x20, 0x21, 0x22, 0x23, 0x1C, 0x1D, 0x1E, 0x1F, 0x28, 0x29, 0x2A, 0x2B, 0x24, 0x25, 0x26, 0x27 };
    const int id = lightForNote[padNote( pad ) - 36];
    return sysex( { 0x04, 0x01, 0x16, id, c.getRed() >> 1, c.getGreen() >> 1, c.getBlue() >> 1 } );
}

Event parse( const juce::MidiMessage& m )
{
    if( m.isSysEx() )
    {
        // keyboard program changed: 00 20 6B 7F 42 21 11 40 02 00 <program>
        const auto* d = m.getSysExData();
        const juce::uint8 prog[] = { 0x00, 0x20, 0x6B, 0x7F, 0x42, 0x21, 0x11, 0x40, 0x02, 0x00 };
        if( m.getSysExDataSize() > (int)sizeof( prog ) && std::memcmp( d, prog, sizeof( prog ) ) == 0 )
            return { ProgramChanged, d[sizeof( prog )] == 0x01 ? 1 : 0 };
        return {};
    }
    if( !m.isController() ) return {};
    const int cc = m.getControllerNumber(), v = m.getControllerValue();
    if( cc == 116 ) return v == 64 ? Event{} : Event{ Turn, v > 64 ? 1 : -1 }; // one message per click: 65/66 right, 63/62 left
    if( v == 0 ) return {}; // buttons act when pressed, not when let go
    switch( cc )
    {
        case 117: return { Press, 1 };
        case 118: return { Bank, 1 };
        case 119: return { Part, 1 };
        case 44: return { Context1, 1 };
        case 45: return { Context2, 1 };
        case 46: return { Context3, 1 };
        case 47: return { Context4, 1 };
        default: return {};
    }
}

bool isKnobOrFader( const juce::MidiMessage& m )
{
    return m.isController() && m.getControllerNumber() >= 96 && m.getControllerNumber() <= 113;
}

bool isTransportCC( const juce::MidiMessage& m )
{
    if( !m.isController() || m.getChannel() != 1 ) return false;
    const int cc = m.getControllerNumber();
    return ( cc >= StopButton && cc <= MetronomeButton ) || ( cc >= SaveButton && cc <= RedoButton );
}

juce::MidiMessage buttonLight( int cc, juce::Colour c )
{
    // light id of each button, from Ableton Live's KeyLab Essential mk3 script
    int id = cc; // stop, play, record, tap
    if( cc >= LoopButton && cc <= MetronomeButton ) id = 16 + ( cc - LoopButton );
    if( cc >= SaveButton && cc <= RedoButton ) id = 12 + ( cc - SaveButton );
    return sysex( { 0x04, 0x01, 0x16, id, c.getRed() >> 1, c.getGreen() >> 1, c.getBlue() >> 1 } );
}

int padForNote( int note )
{
    for( int p = 0; p < 16; ++p )
        if( padNote( p ) == note ) return p;
    return -1;
}

int faderIndex( const juce::MidiMessage& m )
{
    if( !m.isController() ) return -1;
    const int cc = m.getControllerNumber();
    return cc >= 105 && cc <= 113 ? cc - 105 : -1;
}

bool isNavigationCC( const juce::MidiMessage& m )
{
    if( !m.isController() ) return false;
    const int cc = m.getControllerNumber();
    return ( cc >= 116 && cc <= 119 ) || ( cc >= 44 && cc <= 47 );
}

juce::MidiDeviceInfo findDawPort( const juce::Array<juce::MidiDeviceInfo>& ports )
{
    auto isKeyLab = []( const juce::String& n ) {
        return n.containsIgnoreCase( "keylab" ) || n.containsIgnoreCase( "kl essential" ) || n.containsIgnoreCase( "arturia" );
    };
    // The mk3 does its DAW talk on its main port, named "KL Essential 61 mk3 MIDI" on a Mac (its other
    // ports are DINTHRU, MCU/HUI and ALV, which stay silent). A port actually named "DAW" wins.
    for( const auto& p : ports )
        if( isKeyLab( p.name ) && p.name.containsIgnoreCase( "daw" ) ) return p;
    for( const auto& p : ports )
        if( isKeyLab( p.name ) && p.name.endsWithIgnoreCase( "midi" ) ) return p;
    for( const auto& p : ports ) // otherwise the first KeyLab port that isn't one of the others
        if( isKeyLab( p.name ) && !p.name.containsIgnoreCase( "dinthru" ) && !p.name.containsIgnoreCase( "mcu" )
            && !p.name.containsIgnoreCase( "alv" ) && !p.name.containsIgnoreCase( "hui" ) )
            return p;
    return {};
}

juce::Array<juce::MidiDeviceInfo> findKeyLabPorts( const juce::Array<juce::MidiDeviceInfo>& ports )
{
    juce::Array<juce::MidiDeviceInfo> out;
    const auto daw = findDawPort( ports );
    if( daw.identifier.isNotEmpty() ) out.add( daw );
    return out;
}

juce::String describe( const juce::MidiMessage& m )
{
    if( m.isController() ) return "CC" + juce::String( m.getControllerNumber() ) + "=" + juce::String( m.getControllerValue() ) + " ch" + juce::String( m.getChannel() );
    if( m.isNoteOn() ) return "note " + juce::String( m.getNoteNumber() ) + " ch" + juce::String( m.getChannel() );
    if( m.isNoteOff() ) return "note off " + juce::String( m.getNoteNumber() );
    if( m.isSysEx() ) return "sysex " + juce::String::toHexString( m.getSysExData(), juce::jmin( 12, m.getSysExDataSize() ) );
    if( m.isPitchWheel() ) return "pitch bend";
    if( m.isProgramChange() ) return "program " + juce::String( m.getProgramChangeNumber() );
    return "other";
}
} // namespace keylab

// ------------------------------------------------------------------------------------------------

KeyLabLink::KeyLabLink() = default;

KeyLabLink::~KeyLabLink() { stop(); }

void KeyLabLink::start()
{
    running = true;
    tryConnect();
    startTimer( 50 );
}

void KeyLabLink::stop()
{
    running = false;
    stopTimer();
    dropConnection();
}

void KeyLabLink::send( const juce::MidiMessage& m )
{
    for( auto& o : outputs ) o->sendMessageNow( m );
}

juce::String KeyLabLink::lastReceived() const
{
    const juce::ScopedLock sl( lock );
    return lastText;
}

void KeyLabLink::dropConnection()
{
    send( keylab::disconnect() );
    for( auto& i : inputs ) i->stop();
    inputs.clear();
    outputs.clear();
    inputIds.clear();
    const bool had = connectedName.isNotEmpty();
    connectedName = {};
    if( had && onStatusChanged ) onStatusChanged();
}

void KeyLabLink::tryConnect()
{
    const auto ins = keylab::findKeyLabPorts( juce::MidiInput::getAvailableDevices() );
    const auto outs = keylab::findKeyLabPorts( juce::MidiOutput::getAvailableDevices() );

    if( isConnected() )
    {
        juce::StringArray now;
        for( const auto& p : ins ) now.add( p.identifier );
        if( now == inputIds && !outs.isEmpty() ) return; // still there
        dropConnection(); // unplugged or changed: connect again next time
        return;
    }
    if( ins.isEmpty() || outs.isEmpty() ) return;

    juce::StringArray names;
    for( const auto& p : ins )
        if( auto in = juce::MidiInput::openDevice( p.identifier, this ) )
        {
            in->start();
            inputs.push_back( std::move( in ) );
            inputIds.add( p.identifier );
            names.add( p.name );
        }
    for( const auto& p : outs )
        if( auto out = juce::MidiOutput::openDevice( p.identifier ) ) outputs.push_back( std::move( out ) );
    if( !isConnected() )
    {
        dropConnection();
        return;
    }
    connectedName = names.joinIntoString( " + " );
    dawMode = true;
    askedForDaw = false;
    send( keylab::connect() );
    send( keylab::requestProgram() );
    if( onConnected ) onConnected();
    if( onStatusChanged ) onStatusChanged();
}

void KeyLabLink::handleIncomingMidiMessage( juce::MidiInput* source, const juce::MidiMessage& m )
{
    if( m.isActiveSense() || m.isMidiClock() ) return;
    {
        const juce::ScopedLock sl( lock );
        lastText = keylab::describe( m ) + ( source != nullptr ? " (" + source->getName() + ")" : juce::String() );
    }
    if( keylab::isKnobOrFader( m ) )
    {
        if( onKnob ) onKnob( m );
        return;
    }
    if( keylab::parse( m ).control == keylab::None ) return;
    const juce::ScopedLock sl( lock );
    pending.push_back( m );
}

void KeyLabLink::handleFromKeyboard( const juce::MidiMessage& m )
{
    handleIncomingMidiMessage( nullptr, m );
    timerCallback();
}

void KeyLabLink::timerCallback()
{
    std::vector<juce::MidiMessage> todo;
    {
        const juce::ScopedLock sl( lock );
        todo.swap( pending );
    }
    // Several knob clicks that arrived together count as one bigger turn, so the screen keeps up.
    int turn = 0;
    auto flushTurn = [&] {
        if( turn != 0 && onEvent ) onEvent( { keylab::Turn, turn } );
        turn = 0;
    };
    for( const auto& m : todo )
    {
        const auto e = keylab::parse( m );
        if( e.control == keylab::Turn ) { turn += e.value; continue; }
        flushTurn();
        if( e.control == keylab::ProgramChanged )
        {
            const bool was = dawMode;
            dawMode = e.value == 1;
            if( dawMode && !was && onConnected ) onConnected(); // back in DAW mode: draw our screen again
            if( !dawMode && !askedForDaw ) // first answer after plugging in: ask for DAW mode once
            {
                askedForDaw = true;
                send( keylab::selectDawProgram() );
            }
            if( onStatusChanged ) onStatusChanged();
        }
        if( onEvent ) onEvent( e );
    }
    flushTurn();

    // look for the keyboard every 2 seconds (plugged in, unplugged)
    static constexpr int ticksPerScan = 40;
    if( running && ++scanTick >= ticksPerScan )
    {
        scanTick = 0;
        tryConnect();
    }
}
