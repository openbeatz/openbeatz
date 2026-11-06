// The plugin's entry point: OB Amp or OB Preamp, picked by the build (OBZ_RACK_PREAMP).
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "RackProcessor.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
   #if OBZ_RACK_PREAMP
    return new ObPreampProcessor();
   #else
    return new ObAmpProcessor();
   #endif
}
