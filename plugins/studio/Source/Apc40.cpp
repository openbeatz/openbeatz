// SPDX-License-Identifier: AGPL-3.0-or-later

#include "Apc40.h"

using namespace obzstudio;

namespace
{
    // The APC40 MK2's 128 pad colours (velocity = colour), from the colour table in Akai's
    // APC40 Mk2 Communications Protocol v1.2.
    const juce::uint32 palette[128] = {
        0x000000, 0x1e1e1e, 0x7f7f7f, 0xffffff, 0xff4c4c, 0xff0000, 0x590000, 0x190000, 0xffbd6c, 0xff5400, 0x591d00,
        0x271b00, 0xffff4c, 0xffff00, 0x595900, 0x191900, 0x88ff4c, 0x54ff00, 0x1d5900, 0x142b00, 0x4cff4c, 0x00ff00,
        0x005900, 0x001900, 0x4cff5e, 0x00ff19, 0x00590d, 0x001902, 0x4cff88, 0x00ff55, 0x00591d, 0x001f12, 0x4cffb7,
        0x00ff99, 0x005935, 0x001912, 0x4cc3ff, 0x00a9ff, 0x004152, 0x001019, 0x4c88ff, 0x0055ff, 0x001d59, 0x000819,
        0x4c4cff, 0x0000ff, 0x000059, 0x000019, 0x874cff, 0x5400ff, 0x190064, 0x0f0030, 0xff4cff, 0xff00ff, 0x590059,
        0x190019, 0xff4c87, 0xff0054, 0x59001d, 0x220013, 0xff1500, 0x993500, 0x795100, 0x436400, 0x033900, 0x005735,
        0x00547f, 0x0000ff, 0x00454f, 0x2500cc, 0x7f7f7f, 0x202020, 0xff0000, 0xbdff2d, 0xafed06, 0x64ff09, 0x108b00,
        0x00ff87, 0x00a9ff, 0x002aff, 0x3f00ff, 0x7a00ff, 0xb21a7d, 0x402100, 0xff4a00, 0x88e106, 0x72ff15, 0x00ff00,
        0x3bff26, 0x59ff71, 0x38ffcc, 0x5b8aff, 0x3151c6, 0x877fe9, 0xd31dff, 0xff005d, 0xff7f00, 0xb9b000, 0x90ff00,
        0x835d07, 0x392b00, 0x144c10, 0x0d5038, 0x15152a, 0x16205a, 0x693c1c, 0xa8000a, 0xde513d, 0xd86a1c, 0xffe126,
        0x9ee12f, 0x67b50f, 0x1e1e30, 0xdcff6b, 0x80ffbd, 0x9a99ff, 0x8e66ff, 0x404040, 0x757575, 0xe0ffff, 0xa00000,
        0x350000, 0x1ad000, 0x074200, 0xb9b000, 0x3f3100, 0xb35f00, 0x4b1502 };

    enum Colour { Off = 0, White = 3, Red = 5, RedDim = 6, RedFaint = 7, Amber = 9, Green = 21, GreenDim = 22 };
    enum Ring { RingOff = 0, RingSingle = 1, RingVolume = 2, RingPan = 3 };
    constexpr int On = 127;

    int key( bool note, int ch, int num ) { return ( note ? 1 << 16 : 0 ) | ( ch << 8 ) | num; }
}

juce::MidiMessage Apc40::introduction()
{
    // F0 47 7F 29 60 00 04 41 <version> F7: Akai, any device, APC40 MK2, "introduction", mode 0x41 (the protocol's clip-launch mode)
    const juce::uint8 data[] = { 0x47, 0x7f, 0x29, 0x60, 0x00, 0x04, 0x41, 0x01, 0x01, 0x00 };
    return juce::MidiMessage::createSysExMessage( data, (int)sizeof( data ) );
}

int Apc40::paletteIndex( juce::Colour c )
{
    // compare at full brightness: the pads are much darker than a screen
    const float top = juce::jmax( c.getFloatRed(), c.getFloatGreen(), c.getFloatBlue() );
    if( top < 0.05f ) return Off;
    const float r = c.getFloatRed() / top, g = c.getFloatGreen() / top, b = c.getFloatBlue() / top;
    int best = White;
    float bestD = 1e9f;
    for( int i = 1; i < 128; ++i )
    {
        const juce::Colour p( palette[i] | 0xff000000 );
        const float pt = juce::jmax( p.getFloatRed(), p.getFloatGreen(), p.getFloatBlue() );
        if( pt < 0.9f ) continue; // only the bright ones
        const float d = juce::square( p.getFloatRed() - r ) + juce::square( p.getFloatGreen() - g ) + juce::square( p.getFloatBlue() - b );
        if( d < bestD ) { bestD = d; best = i; }
    }
    return best;
}

float Apc40::faderToDb( int v )
{
    if( v <= 0 ) return -70.f;
    const float p = (float)v / 127.f;
    if( p >= 0.85f ) return ( p - 0.85f ) / 0.15f * 6.f;               // top: 0 .. +6 dB
    return juce::jmax( -70.f, 60.f * std::log10( p / 0.85f ) );        // 0 dB at 108, about -14 dB at the middle, off at the bottom
}

int Apc40::dbToFader( float dB )
{
    if( dB <= -69.9f ) return 0;
    if( dB >= 0.f ) return juce::jlimit( 0, 127, juce::roundToInt( ( 0.85f + dB / 6.f * 0.15f ) * 127.f ) );
    return juce::jlimit( 1, 127, juce::roundToInt( 0.85f * std::pow( 10.f, dB / 60.f ) * 127.f ) );
}

// ---- connection ------------------------------------------------------------------------------------

void Apc40::connected()
{
    connectedNow = true;
    lights.clear();
    if( send ) send( introduction() );
    refresh(); // the light cache is empty, so every light (and knob position) is sent
    say( "APC40 connected" );
}

void Apc40::disconnected() { connectedNow = false; lights.clear(); shift = false; }

void Apc40::lightsOff()
{
    if( !connectedNow || !send ) return;
    for( auto& [k, v] : lights )
        if( v != 0 )
        {
            const bool note = ( k >> 16 ) != 0;
            const int ch = ( k >> 8 ) & 0xff, num = k & 0xff;
            send( note ? juce::MidiMessage::noteOn( ch + 1, num, (juce::uint8)0 ) : juce::MidiMessage::controllerEvent( ch + 1, num, 0 ) );
            v = 0;
        }
}

void Apc40::out( bool note, int ch, int num, int value )
{
    const int k = key( note, ch, num );
    if( auto it = lights.find( k ); it != lights.end() && it->second == value ) return;
    lights[k] = value;
    if( !send ) return;
    send( note ? juce::MidiMessage::noteOn( ch + 1, num, (juce::uint8)juce::jlimit( 0, 127, value ) )
               : juce::MidiMessage::controllerEvent( ch + 1, num, juce::jlimit( 0, 127, value ) ) );
}

// ---- input -----------------------------------------------------------------------------------------

void Apc40::handle( const juce::MidiMessage& m )
{
    const int ch = m.getChannel() - 1;
    if( m.isNoteOn() ) press( ch, m.getNoteNumber() );
    else if( m.isNoteOff() ) { if( ch == 0 ) release( m.getNoteNumber() ); }
    else if( m.isController() ) knob( ch, m.getControllerNumber(), m.getControllerValue() );
}

void Apc40::release( int note )
{
    if( note == Shift ) shift = false;
}

void Apc40::press( int ch, int note )
{
    auto& e = engine;
    const int n = e.numTracks();

    if( note < 40 && ch == 0 ) // the pad grid: 32-39 is the top row, 0-7 the bottom one
    {
        const int t = trackOff + note % 8, s = sceneOff + ( 4 - note / 8 );
        if( t >= n || s >= NumScenes ) return;
        if( shift ) // Shift + pad: delete that clip (and pick it)
        {
            pickTrack( t );
            e.selectScene( s );
            if( e.clip( t, s ).state != ClipState::Empty ) { e.deleteClip( t, s ); say( e.trackName( t ) + ": clip " + juce::String( s + 1 ) + " deleted" ); }
            return;
        }
        e.selectScene( s );
        if( t != e.selectedTrack() ) pickTrack( t );
        e.launchClip( t, s );
        return;
    }
    if( note >= SceneLaunch && note < SceneLaunch + Height && ch == 0 )
    {
        const int s = sceneOff + note - SceneLaunch;
        e.selectScene( s );
        if( !shift ) e.launchScene( s );
        return;
    }
    if( ch < 8 && note >= Arm && note <= ClipStop )
    {
        const int t = trackOff + ch;
        if( note == Select && shift ) // launch quantize (Shift + the first five Track Selects)
        {
            static const Quantize q[] = { Quantize::None, Quantize::Beat, Quantize::Bar, Quantize::TwoBars, Quantize::FourBars };
            static const char* names[] = { "now", "1 beat", "1 bar", "2 bars", "4 bars" };
            if( ch < 5 ) { e.setQuantize( q[ch] ); say( juce::String( "Launch: " ) + names[ch] ); }
            return;
        }
        if( t >= n ) return;
        switch( note )
        {
            case Arm: e.setArm( t, !e.arm( t ) ); break;
            case Solo: e.setSolo( t, !e.solo( t ) ); break;
            case Activator: e.setMute( t, !e.mute( t ) ); break;
            case Select: pickTrack( t ); break;
            case ClipStop: e.stopTrack( t ); break;
            default: break;
        }
        return;
    }
    if( ch != 0 ) return;
    if( note >= DeviceButton && note < DeviceButton + 8 )
    {
        const int i = note - DeviceButton;
        if( shift ) // Shift + device buttons: setting bank 1-8
        {
            const int banks = ( params().size() + 7 ) / 8;
            if( i < banks ) { bank = i; say( "Knobs: settings " + juce::String( i * 8 + 1 ) + "-" + juce::String( i * 8 + 8 ) ); }
            return;
        }
        fixDevice();
        switch( i )
        {
            case 0: pickDevice( -1 ); break;
            case 1: pickDevice( +1 ); break;
            case 2: if( bank > 0 ) --bank; break;
            case 3: if( ( bank + 1 ) * 8 < params().size() ) ++bank; break;
            case 4: if( device() != nullptr ) e.setBypass( deviceTrack(), devSlot, !e.bypass( deviceTrack(), devSlot ) ); break;
            case 5: lockedTrack = lockedTrack == -2 ? deviceTrack() : -2; say( lockedTrack == -2 ? "Device follows the picked track" : "Device locked" ); break;
            case 6:
            case 7: if( device() != nullptr && onShowDevice ) onShowDevice( deviceTrack(), devSlot ); break;
            default: break;
        }
        if( i == 2 || i == 3 ) say( "Knobs: settings " + juce::String( bank * 8 + 1 ) + "-" + juce::String( bank * 8 + 8 ) );
        return;
    }
    switch( note )
    {
        case Shift: shift = true; break;
        case Bank: bankMode = !bankMode; break;
        case Left: move( shift || bankMode ? -Width : -1, 0 ); break;
        case Right: move( shift || bankMode ? Width : 1, 0 ); break;
        case Up: move( 0, shift || bankMode ? -Height : -1 ); break;
        case Down: move( 0, shift || bankMode ? Height : 1 ); break;
        case StopAll: if( shift ) e.stop(); else e.stopAllClips(); break;
        case MasterSelect: masterPicked = true; devTrack = -2; fixDevice(); if( onPicked ) onPicked( true ); break;
        case Pan: knobMode = KnobMode::Pan; break;
        case Sends: knobMode = KnobMode::Sends; say( "Sends come with return tracks (not yet): the top knobs do nothing here" ); break;
        case User: knobMode = KnobMode::User; say( "Top knobs send MIDI CC 48-55 to the picked track (for MIDI Learn)" ); break;
        case Metronome: e.setMetronome( !e.metronome() ); say( e.metronome() ? "Click on" : "Click off" ); break;
        case Play: if( shift || e.isPlaying() ) e.stop(); else e.play(); break;
        case Record: if( onTake ) onTake(); break;
        case Session: e.sessionRecord(); break;
        case Tap: e.tapTempo(); break;
        case NudgeDown:
        case NudgeUp:
            if( !e.setTempo( e.tempo() + ( note == NudgeUp ? 1.0 : -1.0 ) ) ) say( "The tempo is locked while there are audio clips" );
            break;
        default: break;
    }
}

void Apc40::knob( int ch, int cc, int v )
{
    auto& e = engine;
    if( cc == Fader && ch < 8 ) { const int t = trackOff + ch; if( t < e.numTracks() ) e.setVolume( t, faderToDb( v ) ); return; }
    if( ch != 0 ) return;
    if( cc == MasterFader ) { e.setVolume( MasterTrack, faderToDb( v ) ); return; }
    if( cc >= TrackKnob && cc < TrackKnob + 8 )
    {
        const int t = trackOff + cc - TrackKnob;
        if( knobMode == KnobMode::Pan ) { if( t < e.numTracks() ) e.setPan( t, juce::jlimit( -1.f, 1.f, ( v - 64 ) / 63.f ) ); }
        else if( knobMode == KnobMode::User ) e.addLiveMidi( juce::MidiMessage::controllerEvent( 1, cc, v ) );
        lights[key( false, 0, cc )] = v; // the APC already shows where it is
        return;
    }
    if( cc >= DeviceKnob && cc < DeviceKnob + 8 )
    {
        fixDevice();
        const auto ps = params();
        const int i = bank * 8 + cc - DeviceKnob;
        if( i < ps.size() ) ps[i]->setValueNotifyingHost( (float)v / 127.f );
        lights[key( false, 0, cc )] = v;
        return;
    }
    if( cc == TempoKnob )
    {
        const int d = v < 64 ? v : v - 128;
        if( d != 0 && !e.setTempo( juce::jlimit( 40.0, 240.0, e.tempo() + d * ( shift ? 0.1 : 1.0 ) ) ) )
            say( "The tempo is locked while there are audio clips" );
        return;
    }
    if( cc == FootPedal )
    {
        const bool down = v >= 64;
        if( down && !footDown ) e.sessionRecord();
        footDown = down;
    }
}

void Apc40::move( int dt, int ds )
{
    const int n = engine.numTracks();
    trackOff = juce::jlimit( 0, juce::jmax( 0, n - Width ), trackOff + dt );
    sceneOff = juce::jlimit( 0, NumScenes - Height, sceneOff + ds );
}

void Apc40::pickTrack( int t )
{
    masterPicked = false;
    engine.selectTrack( t );
    fixDevice();
    if( onPicked ) onPicked( false );
}

// ---- devices (the right-hand knobs) ------------------------------------------------------------------

int Apc40::deviceTrack() const
{
    if( lockedTrack != -2 ) return lockedTrack;
    return masterPicked ? MasterTrack : engine.selectedTrack();
}

std::vector<int> Apc40::slotsWithDevices( int t ) const
{
    std::vector<int> out;
    for( int s = InstrumentSlot; s < MaxInserts; ++s )
        if( engine.processor( t, s ) != nullptr ) out.push_back( s );
    return out;
}

void Apc40::fixDevice()
{
    const int t = deviceTrack();
    const auto slots = slotsWithDevices( t );
    if( t != devTrack || std::find( slots.begin(), slots.end(), devSlot ) == slots.end() )
    {
        if( t != devTrack || slots.empty() ) bank = 0;
        devTrack = t;
        devSlot = slots.empty() ? InstrumentSlot : slots.front();
    }
    if( bank * 8 >= juce::jmax( 8, params().size() ) ) bank = 0;
}

void Apc40::pickDevice( int dir )
{
    const auto slots = slotsWithDevices( deviceTrack() );
    if( slots.empty() ) { say( "No instrument or effect on this track yet" ); return; }
    auto it = std::find( slots.begin(), slots.end(), devSlot );
    int i = it == slots.end() ? 0 : (int)( it - slots.begin() );
    i = juce::jlimit( 0, (int)slots.size() - 1, i + dir );
    if( slots[(size_t)i] != devSlot ) bank = 0;
    devSlot = slots[(size_t)i];
    if( auto* p = device() ) say( "Knobs: " + p->getName() );
}

juce::AudioProcessor* Apc40::device() const { return engine.processor( deviceTrack(), devSlot ); }

juce::Array<juce::AudioProcessorParameter*> Apc40::params() const
{
    juce::Array<juce::AudioProcessorParameter*> out;
    if( auto* p = device() )
        for( auto* q : p->getParameters() )
            if( q->isAutomatable() ) out.add( q );
    return out;
}

// ---- lights ----------------------------------------------------------------------------------------

int Apc40::padColour( int t, int s, double beatPos, bool blinkOn ) const
{
    if( t >= engine.numTracks() || s >= NumScenes ) return Off;
    const auto st = engine.clip( t, s );
    const bool firstHalf = engine.isPlaying() ? std::fmod( juce::jmax( 0.0, beatPos ), 1.0 ) < 0.5 : true;
    if( st.pending == Pending::Record ) return blinkOn ? Red : Off; // recording starts on the bar
    // (a recording that will finish by itself, fixed length, keeps pulsing red)
    if( st.pending == Pending::Play || st.pending == Pending::Stop ) return blinkOn ? Green : Off;
    switch( st.state )
    {
        case ClipState::Recording: return firstHalf ? Red : RedDim;
        case ClipState::Playing: return firstHalf ? Green : GreenDim;
        case ClipState::Stopped: return paletteIndex( engine.trackColour( t ) );
        case ClipState::Empty: return engine.arm( t ) ? RedFaint : Off;
    }
    return Off;
}

void Apc40::refresh()
{
    if( !connectedNow ) return;
    auto& e = engine;
    const int n = e.numTracks();
    trackOff = juce::jlimit( 0, juce::jmax( 0, n - Width ), trackOff );
    fixDevice();
    const bool blinkOn = ( juce::Time::getMillisecondCounter() / 200 ) % 2 == 0;
    const double beatPos = e.beatPosition();

    for( int row = 0; row < Height; ++row )
        for( int col = 0; col < Width; ++col )
            out( true, 0, 32 + col - 8 * row, padColour( trackOff + col, sceneOff + row, beatPos, blinkOn ) );

    for( int row = 0; row < Height; ++row )
    {
        const int s = sceneOff + row;
        bool any = false, pending = false;
        for( int t = 0; t < n; ++t )
        {
            const auto st = e.clip( t, s );
            any = any || st.state != ClipState::Empty;
            pending = pending || st.pending == Pending::Play;
        }
        out( true, 0, SceneLaunch + row, pending ? ( blinkOn ? Green : Off ) : s == e.selectedSceneIndex() ? White : any ? Green : Off );
    }

    for( int col = 0; col < Width; ++col )
    {
        const int t = trackOff + col;
        const bool has = t < n;
        bool stopPending = false, playing = false;
        if( has )
            for( int s = 0; s < NumScenes; ++s )
            {
                const auto st = e.clip( t, s );
                stopPending = stopPending || st.pending == Pending::Stop;
                playing = playing || st.state == ClipState::Playing || st.state == ClipState::Recording;
            }
        out( true, col, ClipStop, !has ? 0 : stopPending ? 2 : playing ? 1 : 0 );
        out( true, col, Select, has && !masterPicked && e.selectedTrack() == t ? On : 0 );
        out( true, col, Arm, has && e.arm( t ) ? On : 0 );
        out( true, col, Solo, has && e.solo( t ) ? On : 0 );
        out( true, col, Activator, has && !e.mute( t ) ? On : 0 );
        out( true, col, Crossfade, 0 );

        // top knobs: pan rings (the knob jumps to where the track is)
        if( knobMode == KnobMode::Pan && has )
        {
            out( false, 0, TrackRing + col, RingPan );
            out( false, 0, TrackKnob + col, juce::jlimit( 0, 127, juce::roundToInt( 64.f + e.pan( t ) * 63.f ) ) );
        }
        else out( false, 0, TrackRing + col, knobMode == KnobMode::User ? RingSingle : RingOff );
    }

    // right knobs: the picked device's settings
    const auto ps = params();
    for( int i = 0; i < 8; ++i )
    {
        const int pi = bank * 8 + i;
        if( pi < ps.size() )
        {
            auto* p = ps[pi];
            out( false, 0, DeviceRing + i, p->isDiscrete() ? RingSingle : RingVolume );
            out( false, 0, DeviceKnob + i, juce::jlimit( 0, 127, juce::roundToInt( p->getValue() * 127.f ) ) );
        }
        else out( false, 0, DeviceRing + i, RingOff );
    }
    const bool hasDevice = device() != nullptr;
    const auto slots = slotsWithDevices( deviceTrack() );
    out( true, 0, DeviceButton + 0, hasDevice && !slots.empty() && slots.front() != devSlot ? On : 0 );
    out( true, 0, DeviceButton + 1, hasDevice && !slots.empty() && slots.back() != devSlot ? On : 0 );
    out( true, 0, DeviceButton + 2, bank > 0 ? On : 0 );
    out( true, 0, DeviceButton + 3, ( bank + 1 ) * 8 < ps.size() ? On : 0 );
    out( true, 0, DeviceButton + 4, hasDevice && !e.bypass( deviceTrack(), devSlot ) ? On : 0 );
    out( true, 0, DeviceButton + 5, lockedTrack != -2 ? On : 0 );
    out( true, 0, DeviceButton + 6, 0 );
    out( true, 0, DeviceButton + 7, 0 );

    out( true, 0, MasterSelect, masterPicked ? On : 0 );
    out( true, 0, Pan, knobMode == KnobMode::Pan ? On : 0 );
    out( true, 0, Sends, knobMode == KnobMode::Sends ? On : 0 );
    out( true, 0, User, knobMode == KnobMode::User ? On : 0 );
    out( true, 0, Metronome, e.metronome() ? On : 0 );
    out( true, 0, Play, e.isPlaying() ? On : 0 );
    out( true, 0, Record, e.isTakeRecording() ? On : 0 );
    bool recording = false;
    for( int t = 0; t < n && !recording; ++t )
        for( int s = 0; s < NumScenes; ++s )
            if( e.clip( t, s ).state == ClipState::Recording || e.clip( t, s ).pending == Pending::Record ) { recording = true; break; }
    out( true, 0, Session, recording ? On : 0 );
    out( true, 0, Bank, bankMode ? On : 0 );
}
