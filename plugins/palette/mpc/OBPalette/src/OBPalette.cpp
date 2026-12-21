// OB Palette: the whole four-module colour console as one MPC effect.
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// MPC Sample Knob FX: Scene, Amount, Mix  |  SHIFT: Tone, Speed, Drift.
// Every other setting (each module's type and knobs, levels, order, sync) is a parameter too, for
// the MPCs with screens and for OB apps; with Scene on "Manual" those settings are what you hear.
#include "../../common/PaletteMpc.h"

using namespace obp_mpc;

class OBPalette : public mpc::Plugin
{
public:
    enum P
    {
        kOutput = 0, kScene, kAmount, kMix, kTone, kSpeed, kDrift,
        kToneType, kMotionType, kSpaceType, kTextureType,
        kTilt, kRate, kTime,
        kToneAmt, kMotionAmt, kSpaceAmt, kTextureAmt,
        kSense, kMotionDrift, kSpaceDrift,
        kToneLvl, kMotionLvl, kSpaceLvl, kTextureLvl,
        kFilterStyle, kOrder, kSync,
        kNumParams
    };

    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name        = "OB Palette";
        i.vendor      = "OpenBeatz";
        i.uniqueId    = MPC_FOURCC( 'O', 'b', 'P', 'l' );
        i.version     = 1000;
        i.isInstrument = false;
        i.numInputs = 2, i.numOutputs = 2;
        i.tailSamples = 48000 * 14;
        return i;
    }

    OBPalette() : mpc::Plugin( makeInfo() )
    {
        using namespace mpc;
        std::vector<std::string> sceneNames;
        for( auto& s : obp::scenes() ) sceneNames.push_back( s.name );
        addParam( floatParam( "out", "Output", -24.f, 12.f, 0.f, "dB", 1 ) ); // param 0 is nudged by the MPC: harmless
        addParam( choiceParam( "scene", "Scene", sceneNames, 1 ) );
        addParam( floatParam( "amount", "Amount", 0.f, 100.f, 50.f, "%", 0 ) );
        addParam( floatParam( "mix", "Mix", 0.f, 100.f, 100.f, "%", 0 ) );
        addParam( floatParam( "tone", "Tone", -50.f, 50.f, 0.f, "", 0 ) ); // text: Dark / Flat / Bright
        addParam( floatParam( "speed", "Speed", 0.f, 100.f, 50.f, "%", 0 ) );
        addParam( floatParam( "drift", "Drift", 0.f, 100.f, 50.f, "%", 0 ) );
        addParam( choiceParam( "toneType", "Tone Type", toneTypes(), 0 ) );
        addParam( choiceParam( "motionType", "Motion Type", motionTypes(), 5 ) );
        addParam( choiceParam( "spaceType", "Space Type", spaceTypes(), 2 ) );
        addParam( choiceParam( "textureType", "Texture Type", textureTypes(), 5 ) );
        addParam( floatParam( "tilt", "Tilt", 0.f, 100.f, 50.f, "", 0 ) );
        addParam( floatParam( "rate", "Rate", 0.f, 100.f, 50.f, "", 0 ) );
        addParam( floatParam( "time", "Time", 0.f, 100.f, 50.f, "", 0 ) );
        addParam( floatParam( "toneAmt", "Tone Amount", 0.f, 100.f, 30.f, "%", 0 ) );
        addParam( floatParam( "motionAmt", "Motion Amount", 0.f, 100.f, 50.f, "%", 0 ) );
        addParam( floatParam( "spaceAmt", "Space Amount", 0.f, 100.f, 30.f, "%", 0 ) );
        addParam( floatParam( "textureAmt", "Texture Amount", 0.f, 100.f, 50.f, "%", 0 ) );
        addParam( floatParam( "sense", "Sensitivity", -12.f, 12.f, 0.f, "dB", 1 ) );
        addParam( floatParam( "motionDrift", "Motion Drift", 0.f, 100.f, 0.f, "%", 0 ) );
        addParam( floatParam( "spaceDrift", "Space Drift", 0.f, 100.f, 0.f, "%", 0 ) );
        addParam( floatParam( "toneLvl", "Tone Level", -24.f, 6.f, 0.f, "dB", 1 ) );
        addParam( floatParam( "motionLvl", "Motion Level", -24.f, 6.f, 0.f, "dB", 1 ) );
        addParam( floatParam( "spaceLvl", "Space Level", -24.f, 6.f, 0.f, "dB", 1 ) );
        addParam( floatParam( "textureLvl", "Texture Level", -24.f, 6.f, 0.f, "dB", 1 ) );
        addParam( choiceParam( "filterStyle", "Filter Style", filterStyles(), 0 ) );
        addParam( choiceParam( "order", "Order", orders(), 0 ) );
        addParam( boolParam( "sync", "Tempo Sync", false ) );
        if( numParams() != kNumParams ) mpc::log( "OB Palette: parameter count mismatch\n" );
    }

    void prepare( double sampleRate, int maxBlockSize ) override { engine.prepare( (float)sampleRate, std::max( 32, maxBlockSize ) ); }
    void reset() override { engine.reset(); }

    obp::ModuleSettings manual() const
    {
        obp::ModuleSettings s;
        s.toneType = typeOf( getInt( kToneType ) ), s.motionType = typeOf( getInt( kMotionType ) );
        s.spaceType = typeOf( getInt( kSpaceType ) ), s.textureType = typeOf( getInt( kTextureType ) );
        s.tilt = get( kTilt ) * 0.01f, s.rate = get( kRate ) * 0.01f, s.time = get( kTime ) * 0.01f;
        s.toneAmt = get( kToneAmt ) * 0.01f, s.motionAmt = get( kMotionAmt ) * 0.01f;
        s.spaceAmt = get( kSpaceAmt ) * 0.01f, s.textureAmt = get( kTextureAmt ) * 0.01f;
        s.sense = 0.5f + get( kSense ) / 24.f;
        s.motionDrift = get( kMotionDrift ) * 0.01f, s.spaceDrift = get( kSpaceDrift ) * 0.01f;
        s.toneLevel = obp::dbToGain( get( kToneLvl ) ), s.motionLevel = obp::dbToGain( get( kMotionLvl ) );
        s.spaceLevel = obp::dbToGain( get( kSpaceLvl ) ), s.textureLevel = obp::dbToGain( get( kTextureLvl ) );
        s.filterStyle = getInt( kFilterStyle ), s.order = getInt( kOrder );
        return s;
    }
    obp::Macros macros() const
    {
        obp::Macros m;
        m.scene = getInt( kScene );
        m.amount = get( kAmount ) * 0.01f, m.mix = get( kMix ) * 0.01f;
        m.tone = 0.5f + get( kTone ) * 0.01f, m.speed = get( kSpeed ) * 0.01f, m.drift = get( kDrift ) * 0.01f;
        m.output = obp::dbToGain( get( kOutput ) );
        return m;
    }

    void process( mpc::ProcessContext& ctx ) override
    {
        float *L, *R;
        stereoIO( ctx, L, R );
        lastBpm = ctx.transport.tempoValid ? ctx.transport.bpm : 0.0;
        engine.process( L, R, ctx.numFrames, manual(), macros(), lastBpm, getBool( kSync ) );
    }

    bool formatValue( int index, float v, std::string& out ) override
    {
        const obp::ModuleSettings s = engine.resolve( manual(), macros() );
        switch( index )
        {
            case kTone: { out = tiltText( 0.5f + v * 0.01f ); return true; }
            case kTilt: { out = tiltText( v * 0.01f ); return true; }
            case kRate: { out = rateText( s.motionType, v * 0.01f, lastBpm, getBool( kSync ) ); return true; }
            case kTime: { out = timeText( s.spaceType, v * 0.01f, lastBpm, getBool( kSync ) ); return true; }
            default: return false;
        }
    }

private:
    obp::PaletteEngine engine;
    double             lastBpm{ 0 };
};

MPC_PLUGIN_ENTRY( OBPalette )
