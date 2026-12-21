// OB Palette Texture: one module of the OB Palette console as its own MPC effect.
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "../../common/PaletteMpc.h"

class OBPaletteTexture : public obp_mpc::ModulePlugin
{
public:
    OBPaletteTexture() : ModulePlugin( obp_mpc::moduleInfo( "OB Palette Texture", MPC_FOURCC( 'O', 'b', 'P', 'X' ), false ), TextureM ) {}
};

MPC_PLUGIN_ENTRY( OBPaletteTexture )
