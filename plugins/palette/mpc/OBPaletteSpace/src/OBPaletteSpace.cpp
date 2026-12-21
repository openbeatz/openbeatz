// OB Palette Space: one module of the OB Palette console as its own MPC effect.
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "../../common/PaletteMpc.h"

class OBPaletteSpace : public obp_mpc::ModulePlugin
{
public:
    OBPaletteSpace() : ModulePlugin( obp_mpc::moduleInfo( "OB Palette Space", MPC_FOURCC( 'O', 'b', 'P', 'S' ), true ), SpaceM ) {}
};

MPC_PLUGIN_ENTRY( OBPaletteSpace )
