/*
 * Copyright (c) 2026 OpenBeatz contributors
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

// How the panel knobs reach a fully modelled voice (Tine Model, Reed Model). Every field is a
// multiplier on the fitted value, so the defaults (all 1) play the model exactly as it was fitted.
#pragma once

namespace openbeat::epiano
{
    struct ModelFeel
    {
        float drive   = 1.f; // Bark: how far the tine/reed swings into its pickup (level kept even)
        float decay   = 1.f; // Decay: the long ring's fade rate (2 = fades twice as fast)
        float release = 1.f; // Release: how long the damper takes to stop the note
        float bell    = 1.f; // Bell: the strike's bending-mode "clang" two and a half octaves up
        float noise   = 1.f; // Damper: the felt's thock on the strike and thup on key-up
        float chime   = 0.f; // Bell past its middle: a chime two octaves up (tine) / a twelfth up (reed), 0 = none
        float chimeTime = 0.1f; // ... how long it rings, seconds
    };
}
