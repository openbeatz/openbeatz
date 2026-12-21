// OB Palette Motion: one module of the OB Palette console as its own MPC effect.
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "../../common/PaletteMpc.h"

class OBPaletteMotion : public obp_mpc::ModulePlugin
{
public:
    OBPaletteMotion() : ModulePlugin( obp_mpc::moduleInfo( "OB Palette Motion", MPC_FOURCC( 'O', 'b', 'P', 'M' ), false ), MotionM ) {}
};

MPC_PLUGIN_ENTRY( OBPaletteMotion )
