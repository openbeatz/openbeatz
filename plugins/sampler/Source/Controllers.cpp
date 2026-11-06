// Controller profiles for OB SPL3000: which controller is plugged in, and what its controls do.
//  - KeyLab Essential mk3: pads, knobs, faders, transport and its screen (PluginProcessor.cpp,
//    KeyLabMenu.cpp).
//  - MPK Mini Plus: pads 1-16, knobs K1-K8 (a second layer with Shift), transport, and MPC-style
//    Shift + pad jobs. It has no screen we can write to, so what happens shows on the app's screen.
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginProcessor.h"

using namespace obzspl;

namespace mpk
{
    // What the MPK Mini Plus sends in its "MPC" program (read from Mike's unit): pads channel 10,
    // notes 36-51; knobs CC 70-77 (channel 1). Transport: CC 115-119 (rewind, forward, stop, play, rec).
    constexpr int FirstKnobCC = 70;
    constexpr int Rewind = 115, Forward = 116, Stop = 117, Play = 118, Record = 119;
    // Joystick: up and down both send CC 2, left and right both CC 12 (0 at rest .. 127 at the edge).
    // Pitch wheel = pitch bend, mod wheel = CC 1 (handled like any keyboard's).
    constexpr int JoyUpDown = 2, JoyLeftRight = 12;
    // The MPK's own Shift button sends nothing, and its transport buttons send only presses (127,
    // no release). So << is SPL's Shift: tap it, then a pad / button / knob does its second job.
    // Knob turns keep Shift on (10 s after the last turn); a pad or button uses it up; << again cancels.
    constexpr int ShiftCC = Rewind;
    constexpr juce::uint32 LatchedShiftMs = 10000;

    // K1-K8 without and with Shift
    enum Knob { KTune, KDecay, KFilter, KReso, KAttack, KStart, KEnd, KLevel,
                KSwing, KTempo, KMaster, KPan, KFine, KStartFine, KEndFine, KBank, KMuffle, KPickPad };
    constexpr Knob layer1[8] = { KTune, KDecay, KFilter, KReso, KAttack, KStart, KEnd, KLevel };
    constexpr Knob layer2[8] = { KSwing, KTempo, KMaster, KPan, KFine, KStartFine, KEndFine, KBank };

    // Shift + pad 1-16 (MPC style)
    const char* const shiftPadNames[16] = { "Undo", "Redo", "Erase", "Click",
                                            "Note repeat", "Crop", "16 levels", "Count-in",
                                            "Quantize", "Bars", "Double", "Clear hits",
                                            "Resample", "Record in", "Browse", "Chop 8" };
}

const char* SplProcessor::controllerChoiceName( int c )
{
    static const char* const names[] = { "Auto (finds the controller)", "Arturia KeyLab Essential mk3", "Akai MPK Mini Plus" };
    return names[juce::jlimit( 0, (int)NumChoices - 1, c )];
}

void SplProcessor::setControllerChoice( int c )
{
    controllerChoice = juce::jlimit( 0, (int)NumChoices - 1, c );
    detectController();
    ++uiChanged;
}

// Auto: an MPK on its own makes the MPK profile; a KeyLab (or nothing known) the KeyLab one.
void SplProcessor::detectController()
{
    int p = (int)Profile::KeyLab;
    if( controllerChoice.load() == ChooseMpk ) p = (int)Profile::MpkMiniPlus;
    else if( controllerChoice.load() == ChooseAuto )
    {
        bool mpkThere = false, keyLabThere = false;
        for( const auto& d : juce::MidiInput::getAvailableDevices() )
        {
            if( d.name.containsIgnoreCase( "MPK" ) ) mpkThere = true;
            if( d.name.containsIgnoreCase( "KeyLab" ) || d.name.containsIgnoreCase( "KL Essential" ) ) keyLabThere = true;
        }
        if( mpkThere && !keyLabThere ) p = (int)Profile::MpkMiniPlus;
    }
    if( activeProfile.exchange( p ) != p ) ++uiChanged;
}

// ---- MPK Mini Plus (audio thread) ---------------------------------------------------------------

bool SplProcessor::mpkShiftActive() const
{
    if( !mpkShift.load() ) return false;
    return mpkMomentary || juce::Time::getMillisecondCounter() - mpkShiftMs.load() < mpk::LatchedShiftMs;
}

void SplProcessor::mpkShiftConsume()
{
    if( !mpkMomentary ) mpkShift = false;
    mpkShiftWasUsed = true;
    ++uiChanged;
}

void SplProcessor::mpkShiftUsed()
{
    mpkShiftWasUsed = true;
    mpkShiftMs = juce::Time::getMillisecondCounter(); // a latched Shift stays while you keep using it
    ++uiChanged;
}

bool SplProcessor::handleMpk( int cc, int v )
{
    const auto now = juce::Time::getMillisecondCounter();
    const bool shift = mpkShiftActive();

    // ---- knobs ----
    const int k = cc - mpk::FirstKnobCC;
    if( juce::isPositiveAndBelow( k, 8 ) )
    {
        // absolute values -> clicks; at the ends of travel the knob keeps sending 0 / 127
        auto& last = mpkLast[(size_t)k];
        int d = last < 0 ? 0 : v - last;
        if( d == 0 && last >= 0 && ( v == 0 || v == 127 ) ) d = v == 0 ? -1 : 1;
        last = v;
        if( d == 0 ) return true;
        if( shift ) mpkShiftUsed();
        const int sel = selectedPad.load();
        auto jog = [&]( int per ) {
            auto& acc = mpkJog[(size_t)k];
            acc += d;
            const int steps = acc / per;
            acc -= steps * per;
            return steps;
        };
        auto setParam = [&]( const char* id, float plain ) {
            if( auto* p = params.getParameter( id ) ) p->setValueNotifyingHost( p->convertTo0to1( plain ) );
        };
        const auto dt = now - mpkMs[(size_t)k];
        const float fast = dt > 60 ? 1.f : dt > 30 ? 2.f : dt > 15 ? 4.f : 8.f;
        switch( shift ? mpk::layer2[k] : mpk::layer1[k] )
        {
            case mpk::KTune: nudgePad( sel, Tune, d, mpkMs[(size_t)k] ); break;
            case mpk::KDecay: nudgePad( sel, Decay, d, mpkMs[(size_t)k] ); break;
            case mpk::KFilter: nudgePad( sel, Cutoff, d, mpkMs[(size_t)k] ); break;
            case mpk::KReso: nudgePad( sel, Resonance, d, mpkMs[(size_t)k] ); break;
            case mpk::KAttack: nudgePad( sel, Attack, d, mpkMs[(size_t)k] ); break;
            case mpk::KStart: nudgePad( sel, Start, d, mpkMs[(size_t)k], false, true ); break;
            case mpk::KEnd: nudgePad( sel, End, d, mpkMs[(size_t)k], false, true ); break;
            case mpk::KLevel:
                if( browseOpenA.load() ) { if( const int s = jog( 4 ) ) pushAction( ABrowseTurn + 50 + juce::jlimit( -50, 50, s ) ); }
                else nudgePad( sel, Level, d, mpkMs[(size_t)k] );
                break;
            case mpk::KSwing: mpkMs[(size_t)k] = now; setParam( "swing", engine.swingPercent() + 0.5f * (float)d ); editParam = EditSwing; editStamp = (int)now; break;
            case mpk::KTempo: mpkMs[(size_t)k] = now; setParam( "tempo", (float)engine.tempo() + 0.5f * fast * (float)d ); editParam = EditTempo; editStamp = (int)now; break;
            case mpk::KMaster: mpkMs[(size_t)k] = now; setParam( "master", engine.masterLevel() + 0.01f * (float)d ); editParam = EditMaster; editStamp = (int)now; break;
            case mpk::KPan: nudgePad( sel, Pan, d, mpkMs[(size_t)k] ); break;
            case mpk::KFine: nudgePad( sel, Fine, d, mpkMs[(size_t)k] ); break;
            case mpk::KStartFine: nudgePad( sel, Start, d, mpkMs[(size_t)k], true ); break;
            case mpk::KEndFine: nudgePad( sel, End, d, mpkMs[(size_t)k], true ); break;
            case mpk::KMuffle:
                mpkMs[(size_t)k] = now;
                modWheel = juce::jlimit( 0.f, 1.f, modWheel.load() + (float)d / 127.f );
                applyMuffle();
                break;
            case mpk::KPickPad: if( const int s = jog( 4 ) ) selectPad( ( sel + s % NumPads + NumPads ) % NumPads ); break;
            case mpk::KBank: if( const int s = jog( 8 ) ) setBank( ( bank.load() + s % NumBanks + NumBanks ) % NumBanks ); break;
            default: break;
        }
        ++uiChanged;
        return true;
    }

    // ---- joystick: up / down (CC 2) = note repeat while pushed, left / right (CC 12) = muffle,
    // springing back like a DJ filter. Each axis only tells how far, not which way. ----
    if( cc == mpk::JoyUpDown )
    {
        const bool on = joyRepeat ? v > 8 : v > 24;
        if( on != joyRepeat ) { joyRepeat = on; engine.setNoteRepeat( on ); ++uiChanged; }
        return true;
    }
    if( cc == mpk::JoyLeftRight )
    {
        joyMuffle = (float)v / 127.f;
        applyMuffle();
        return true;
    }

    // ---- Shift (tap rewind) ----
    if( cc == mpk::ShiftCC )
    {
        if( v > 0 )
        {
            if( shift && !mpkMomentary )
            {
                // no releases from this unit: a second tap ends the latched Shift (or, unused, steps back)
                mpkShift = false; // << again: Shift off
                if( browseOpenA.load() ) pushAction( ABrowseUp );
            }
            else
            {
                mpkShift = true;
                mpkShiftWasUsed = false;
                mpkShiftMs = now;
            }
        }
        else
        {
            // a release: this unit sends them, so Shift is "while held"
            mpkMomentary = true;
            if( mpkShift.load() && !mpkShiftWasUsed && now - mpkShiftMs.load() < 500 && browseOpenA.load() ) pushAction( ABrowseUp );
            mpkShift = false;
        }
        ++uiChanged;
        return true;
    }

    // ---- transport: act on the press (some units send no release) ----
    if( cc == mpk::Forward || cc == mpk::Stop || cc == mpk::Play || cc == mpk::Record )
    {
        if( v == 0 ) return true;
        auto tap = [&]( int t ) { runTarget( t, 127 ); runTarget( t, 0 ); };
        if( shift )
        {
            mpkShiftConsume();
            if( cc == mpk::Forward ) pushAction( APrevSeq );
            else if( cc == mpk::Stop ) tap( TUndo );
            else if( cc == mpk::Play ) tap( TTap );
            else pushAction( AResample );
            return true;
        }
        if( cc == mpk::Forward ) pushAction( browseOpenA.load() ? ABrowsePress : ANextSeq );
        else if( cc == mpk::Stop ) tap( TStop );
        else if( cc == mpk::Play ) tap( TPlay );
        else tap( TRecord );
        return true;
    }
    return false;
}

// ---- jobs on the message thread ----------------------------------------------------------------

void SplProcessor::pushAction( int a )
{
    const auto scope = actionFifo.write( 1 );
    if( scope.blockSize1 > 0 ) actionBuf[(size_t)scope.startIndex1] = a;
    else if( scope.blockSize2 > 0 ) actionBuf[(size_t)scope.startIndex2] = a;
}

void SplProcessor::runActions()
{
    while( actionFifo.getNumReady() > 0 )
    {
        int a = -1;
        {
            const auto scope = actionFifo.read( 1 );
            if( scope.blockSize1 > 0 ) a = actionBuf[(size_t)scope.startIndex1];
            else if( scope.blockSize2 > 0 ) a = actionBuf[(size_t)scope.startIndex2];
        }
        if( a >= 0 ) runAction( a );
    }
}

void SplProcessor::runAction( int a )
{
    auto say = [this]( const juce::String& s ) { setStatus( s ); popup( "SPL3000", s ); };
    const int sel = selectedPad.load();
    const int seqNext = engine.pendingSequence() >= 0 ? engine.pendingSequence() : engine.currentSequence();
    if( a >= ABrowseTurn && a < ABrowsePress ) { handleKeyLab( { keylab::Turn, a - ABrowseTurn - 50 } ); return; }
    switch( a )
    {
        case ABrowsePress: handleKeyLab( { keylab::Press, 0 } ); return;
        case ABrowseUp: handleKeyLab( { keylab::Context1, 0 } ); return;
        case ABrowseToggle:
            if( browseOpen ) closeBrowser(); else openBrowser();
            say( browseOpen ? "Browse: K8 = next sample (you hear it), >> = load onto the picked pad, << = up / out" : "Browser closed" );
            showFooter();
            return;
        case AResample: quickResample(); return;
        case ACrop: cropToTrim( sel ); say( "Cropped to the trim" ); return;
        case APrevSeq: engine.selectSequence( ( seqNext + NumSequences - 1 ) % NumSequences ); return;
        case ANextSeq: engine.selectSequence( ( seqNext + 1 ) % NumSequences ); return;
        default: break;
    }
    if( a < ShiftPad1 || a >= ShiftPad1 + 16 ) return;
    const int job = a - ShiftPad1;
    const juce::String name = mpk::shiftPadNames[job];
    switch( job )
    {
        case 0: engine.undo(); say( "Undo" ); break;
        case 1: engine.redo(); say( "Redo" ); break;
        case 2: engine.setErase( !engine.eraseOn() ); say( engine.eraseOn() ? "Erase on: hold pads while it plays to remove their hits" : "Erase off" ); break;
        case 3: engine.setClick( !engine.clickOn() ); say( engine.clickOn() ? "Click on" : "Click off" ); break;
        case 4: engine.setNoteRepeat( !engine.noteRepeatOn() ); say( engine.noteRepeatOn() ? "Note repeat on (at the quantize value)" : "Note repeat off" ); break;
        case 5: cropToTrim( sel ); say( "Cropped the picked pad to its start / end" ); break;
        case 6:
            setSixteenLevels( engine.sixteenLevels() == SixteenLevels::Off ? SixteenLevels::Tune : SixteenLevels::Off );
            say( engine.sixteenLevels() == SixteenLevels::Off ? "16 levels off" : "16 levels: the pads play the picked sound in 16 pitches" );
            break;
        case 7: engine.setCountIn( !engine.countInOn() ); say( engine.countInOn() ? "Count-in on" : "Count-in off" ); break;
        case 8:
            if( auto* p = dynamic_cast<juce::AudioParameterChoice*>( params.getParameter( "quantize" ) ) )
                p->setValueNotifyingHost( p->convertTo0to1( (float)( ( p->getIndex() + 1 ) % p->choices.size() ) ) );
            say( "Quantize " + juce::String( gridName( (int)engine.quantizeGrid() ) ) );
            break;
        case 9:
        {
            static const int bars[] = { 1, 2, 4, 8, 16 };
            const int now = engine.barsOf( engine.currentSequence() );
            int next = 1;
            for( int b : bars ) if( b > now ) { next = b; break; }
            engine.setBars( next );
            say( juce::String( next ) + ( next == 1 ? " bar" : " bars" ) );
            break;
        }
        case 10: engine.doubleSequence(); say( "Doubled the sequence" ); break;
        case 11:
        {
            const auto t = juce::Time::getMillisecondCounter();
            if( t - clearHitsArmedMs < 2000 ) { engine.clearPadEvents( sel ); clearHitsArmedMs = 0; say( "Cleared the picked pad's hits" ); }
            else { clearHitsArmedMs = t; say( "Clear hits: Shift + pad 12 again to clear the picked pad's hits" ); }
            break;
        }
        case 12: quickResample(); break;
        case 13:
            if( engine.recState() != RecState::Idle && engine.recSource() == RecSource::Input ) { engine.stopRecording(); say( "Recording stopped" ); break; }
            if( getTotalNumInputChannels() == 0 ) { say( "No audio input here" ); break; }
            engine.recordInput( recordTarget(), true );
            say( "Recording onto the next empty pad: starts on sound. Shift + pad 14 again to stop." );
            break;
        case 14: runAction( ABrowseToggle ); break;
        case 15:
            if( engine.sampleOn( sel ) == nullptr ) { say( "Chop: the picked pad is empty" ); break; }
            engine.chop( sel, 8 );
            say( "Chopped into 8 slices onto the next pads" );
            break;
        default: break;
    }
    juce::ignoreUnused( name );
    ++uiChanged;
}

juce::String SplProcessor::controllerMapText() const
{
    if( profile() == Profile::MpkMiniPlus )
        return "MPK Mini Plus (its MPC program): pads = pads 1-16 (Pad Bank A / B). Knobs K1-K8 = Tune, Decay, Filter, Reso, Attack, Start, End, Level "
               "of the picked pad (turn slowly for fine steps). Tap << = Shift (SHIFT shows on the screen; << again = off): K1-K8 = Swing, Tempo, Master, Pan, Fine tune, Start (fine), End (fine), Bank A-D. The MPK's own Shift button can't be seen by apps: use <<. "
               "Transport: Play, Stop, Rec (overdub), >> = next sequence, Shift + >> = previous. Shift + Stop = Undo, Shift + Play = Tap tempo, Shift + Rec = Resample. "
               "Shift + pads 1-16 = Undo, Redo, Erase, Click / Note repeat, Crop, 16 levels, Count-in / Quantize, Bars, Double, "
               "Clear hits / Resample, Record in, Browse, Chop 8. Browsing: K8 = next sample (you hear it), >> = load onto the picked pad, << = up / out. "
               "Joystick: push up / down = note repeat while pushed (hold pads to roll), left / right = muffle the beat (springs back). "
               "Pitch wheel bends, mod wheel muffles. The MPK's own Shift, Note Repeat, Full Level, Arp and Tap work inside the MPK.";
    return "KeyLab (DAW mode): pads = pads 1-16, knobs 1-7 = Tune, Decay, Filter, Reso, Attack, Start, End of the picked pad (slow = fine steps), knob 8 = Swing, "
           "knob 9 = Tempo, faders 1-8 = pad levels (1-8 or 9-16, following Pad Bank), fader 9 = master. Play, Stop, Rec, Tap, Loop = note repeat (hold), "
           "<< >> = sequence, Metronome = click, Save = full level, Punch = erase (hold), Undo, Redo. Big knob picks the pad; PRESS IT for the menu on the "
           "KeyLab screen (resample, record, chop, crop, pad settings, bars, quantize, save the beat ...): turn = choose, press = do / edit, buttons Back - + Exit. "
           "Browse button: your samples folder (pick it once with Samples folder, e.g. iCloud Drive > Samples): turn = hear each file, press = load onto the picked pad, "
           "buttons Up Hear +Empty Exit. Home screen buttons: bank down / up, Browse, Resample. Mod wheel muffles the beat, pitch bend bends it.";
}
