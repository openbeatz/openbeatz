// OB Palette Tone: one module of the OB Palette console as its own MPC effect.
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "../../common/PaletteMpc.h"

class OBPaletteTone : public obp_mpc::ModulePlugin
{
public:
    OBPaletteTone() : ModulePlugin( obp_mpc::moduleInfo( "OB Palette Tone", MPC_FOURCC( 'O', 'b', 'P', 'T' ), false ), ToneM ) {}
};

MPC_PLUGIN_ENTRY( OBPaletteTone )
