// Plays a chord through the plugin (no host, no screen) on every sound and checks it makes sound
// and goes quiet; checks .syx bank loading and that a saved session restores.
// Build with -DOBZ_BUILD_TESTS=ON, then run OpenBeatzFMTest.
// SPDX-License-Identifier: AGPL-3.0-or-later

#include "PluginProcessor.h"

namespace fm = openbeat::fm;

static bool playChord( FMProcessor& proc, const juce::String& label )
{
    const int block = 256;
    juce::AudioBuffer<float> buf( 2, block );
    float peak = 0, tail = 0;
    for( int b = 0; b < 48000 * 7 / block; ++b )
    {
        juce::MidiBuffer midi;
        if( b == 0 )
            for( int n : { 48, 55, 60, 64 } ) midi.addEvent( juce::MidiMessage::noteOn( 1, n, (juce::uint8)100 ), 17 );
        if( b == 48000 / block )
            for( int n : { 48, 55, 60, 64 } ) midi.addEvent( juce::MidiMessage::noteOff( 1, n ), 3 );
        proc.processBlock( buf, midi );
        const float m = buf.getMagnitude( 0, block );
        if( !std::isfinite( m ) ) { peak = -1; break; }
        if( b < 48000 / block ) peak = std::max( peak, m );
        if( b >= 48000 * 6 / block ) tail = std::max( tail, m );
    }
    const bool ok = peak > 0.02f && peak < 1.01f && tail < 0.01f;
    std::printf( "%-20s peak %.3f  tail %.5f  %s\n", label.toRawUTF8(), peak, tail, ok ? "ok" : "FAIL" );
    return ok;
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    FMProcessor proc;
    proc.setPlayConfigDetails( 0, 2, 48000.0, 256 );
    proc.prepareToPlay( 48000.0, 256 );

    int failures = 0;
    for( int i = 0; i < proc.getNumPrograms(); ++i )
    {
        proc.setCurrentProgram( i );
        failures += playChord( proc, proc.getProgramName( i ) ) ? 0 : 1;
    }

    // Load a bank (the factory sounds exported as .syx) and play its patches.
    const auto bank = proc.bankAsSysex();
    const int  n    = proc.loadBank( bank.data(), bank.size(), "Test Bank" );
    const bool loaded = n == fm::kBankVoices && proc.getNumPrograms() == proc.numFactoryPrograms() + n
                        && proc.getProgramName( proc.numFactoryPrograms() ) == "GLASS KEYS";
    std::printf( "bank load %s (%d patches)\n", loaded ? "ok" : "FAIL", n );
    failures += loaded ? 0 : 1;
    proc.setCurrentProgram( proc.numFactoryPrograms() + 6 );
    failures += playChord( proc, "bank patch 7" ) ? 0 : 1;

    const char junk[] = "not a patch file";
    if( proc.loadBank( junk, sizeof junk, "junk" ) != 0 ) { std::printf( "junk accepted: FAIL\n" ); ++failures; }

    // Save/restore keeps the knobs, the chosen sound and the loaded bank.
    proc.setCurrentProgram( proc.numFactoryPrograms() + 3 );
    proc.params.getParameter( "wobble" )->setValueNotifyingHost( 0.8f );
    juce::MemoryBlock state;
    proc.getStateInformation( state );

    FMProcessor other;
    other.setStateInformation( state.getData(), (int)state.getSize() );
    const bool restored = other.getCurrentProgram() == proc.numFactoryPrograms() + 3
                          && other.getNumPrograms() == proc.getNumPrograms()
                          && std::abs( other.params.getRawParameterValue( "wobble" )->load() - 0.8f ) < 1e-4f
                          && other.currentPatch().displayName() == proc.currentPatch().displayName();
    std::printf( "state restore %s\n", restored ? "ok" : "FAIL" );
    failures += restored ? 0 : 1;

    std::printf( failures ? "%d FAILED\n" : "all ok\n", failures );
    return failures == 0 ? 0 : 1;
}
