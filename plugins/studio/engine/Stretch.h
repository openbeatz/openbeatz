// Time-stretching a loop to a new length without changing its pitch (Signalsmith Stretch, MIT).
// The loop's end is put before its start and its start after its end while stretching, so the
// seam where it goes round stays smooth. Runs off the audio thread (a background job).
// SPDX-License-Identifier: AGPL-3.0-or-later

#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "../../common/third_party/signalsmith/signalsmith-stretch.h"

namespace obzstudio
{
inline void stretchLoop( const juce::AudioBuffer<float>& in, juce::AudioBuffer<float>& out, int outLength, double sampleRate )
{
    const int len = in.getNumSamples();
    out.setSize( 2, juce::jmax( 1, outLength ) );
    out.clear();
    if( len < 64 || outLength < 64 ) return;

    const int ctx = juce::jmin( len, (int)( sampleRate * 0.25 ) ); // a quarter second of loop each side
    const int extLen = len + 2 * ctx;
    juce::AudioBuffer<float> ext( 2, extLen );
    for( int ch = 0; ch < 2; ++ch )
    {
        const int src = juce::jmin( ch, in.getNumChannels() - 1 );
        for( int i = 0; i < extLen; ++i )
            ext.setSample( ch, i, in.getSample( src, ( ( i - ctx ) % len + len ) % len ) );
    }

    const double ratio = (double)outLength / (double)len;
    const int extOut = (int)std::llround( extLen * ratio );
    juce::AudioBuffer<float> stretched( 2, extOut );
    signalsmith::stretch::SignalsmithStretch<float> st;
    st.presetDefault( 2, (float)sampleRate );
    st.exact( ext.getArrayOfReadPointers(), extLen, stretched.getArrayOfWritePointers(), extOut );

    const int start = (int)std::llround( ctx * ratio );
    for( int ch = 0; ch < 2; ++ch )
        out.copyFrom( ch, 0, stretched, ch, juce::jmin( start, extOut - outLength ), outLength );
}
} // namespace obzstudio
