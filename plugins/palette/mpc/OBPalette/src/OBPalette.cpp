// OB Palette: the whole four-module colour console as one MPC effect, with rows.
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// MPC Sample Knob FX (6 knobs): K1-K3 = the three dials of the current row,
// SHIFT+K1 = Row (Scene, Tone, Motion, Space, Texture), SHIFT+K2 = Type, SHIFT+K3 = Level.
//
//   Row      K1        K2        K3        SHIFT+K2   SHIFT+K3
//   Scene    Scene     Amount    Mix       Order      Output
//   Tone     Amount    Tone      Sense     Type       Level
//   Motion   Rate      Amount    Drift     Type       Level
//   Space    Time      Amount    Drift     Type       Echo level
//   Texture  Amount    Style     Tone      Type       Level
//
// How it works: parameters 2..6 are "dials" that mirror one stored setting each, chosen by the row.
// Turning a dial writes the stored setting; changing the row loads the stored settings back into the
// dials and tells the host. Picking a scene loads it into all stored settings, which can then be
// changed row by row. The stored settings are ordinary parameters too, so MPCs with screens and our
// own apps can show everything at once.
#include "../../common/PaletteMpc.h"

using namespace obp_mpc;

class OBPalette : public mpc::Plugin
{
public:
    enum P
    {
        kOutput = 0, kRow, kD1, kD2, kD3, kType, kLevel,
        // stored settings
        kScene, kAmount, kMix,
        kToneType, kMotionType, kSpaceType, kTextureType,
        kTilt, kRate, kTime,
        kToneAmt, kMotionAmt, kSpaceAmt, kTextureAmt,
        kSense, kMotionDrift, kSpaceDrift,
        kToneLvl, kMotionLvl, kSpaceLvl, kTextureLvl,
        kFilterStyle, kOrder, kSync, kTextureTone,
        kNumParams
    };
    enum Row { RScene = 0, RTone, RMotion, RSpace, RTexture, kNumRows };

    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name         = "OB Palette";
        i.vendor       = "OpenBeatz";
        i.uniqueId     = MPC_FOURCC( 'O', 'b', 'P', 'l' );
        i.version      = 1100;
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
        addParam( choiceParam( "row", "Row", { "Scene", "Tone", "Motion", "Space", "Texture" }, 0 ) );
        addParam( floatParam( "d1", "Dial 1", 0.f, 1.f, 0.f, "", 3 ) );
        addParam( floatParam( "d2", "Dial 2", 0.f, 1.f, 0.f, "", 3 ) );
        addParam( floatParam( "d3", "Dial 3", 0.f, 1.f, 0.f, "", 3 ) );
        addParam( floatParam( "dtype", "Type", 0.f, 1.f, 0.f, "", 3 ) );
        addParam( floatParam( "dlevel", "Level", 0.f, 1.f, 0.f, "", 3 ) );
        addParam( choiceParam( "scene", "Scene", sceneNames, 1 ) );
        addParam( floatParam( "amount", "Amount", 0.f, 100.f, 50.f, "%", 0 ) );
        addParam( floatParam( "mix", "Mix", 0.f, 100.f, 100.f, "%", 0 ) );
        addParam( choiceParam( "toneType", "Tone Type", toneTypes(), 0 ) );
        addParam( choiceParam( "motionType", "Motion Type", motionTypes(), 5 ) );
        addParam( choiceParam( "spaceType", "Space Type", spaceTypes(), 2 ) );
        addParam( choiceParam( "textureType", "Texture Type", textureTypes(), 5 ) );
        addParam( floatParam( "tilt", "Tone Tilt", 0.f, 100.f, 50.f, "", 0 ) );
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
        addParam( floatParam( "spaceLvl", "Echo Level", -24.f, 6.f, 0.f, "dB", 1 ) );
        addParam( floatParam( "textureLvl", "Texture Level", -24.f, 6.f, 0.f, "dB", 1 ) );
        addParam( choiceParam( "filterStyle", "Filter Style", filterStyles(), 0 ) );
        addParam( choiceParam( "order", "Order", orders(), 0 ) );
        addParam( boolParam( "sync", "Tempo Sync", false ) );
        addParam( floatParam( "textureTone", "Texture Tone", 0.f, 100.f, 50.f, "", 0 ) );
        if( numParams() != kNumParams ) mpc::log( "OB Palette: parameter count mismatch\n" );
        busy = true;
        loadScene( getInt( kScene ) );
        syncDials( false );
        busy = false;
    }

    // which stored setting each dial of a row stands for
    static int storeFor( int row, int dial )
    {
        static const int map[kNumRows][5] = {
            { kScene, kAmount, kMix, kOrder, kOutput },
            { kToneAmt, kTilt, kSense, kToneType, kToneLvl },
            { kRate, kMotionAmt, kMotionDrift, kMotionType, kMotionLvl },
            { kTime, kSpaceAmt, kSpaceDrift, kSpaceType, kSpaceLvl },
            { kTextureAmt, kFilterStyle, kTextureTone, kTextureType, kTextureLvl },
        };
        return map[std::min( std::max( row, 0 ), kNumRows - 1 )][dial];
    }
    static int dialIndex( int p ) { return p >= kD1 && p <= kLevel ? p - kD1 : -1; }

    void parameterChanged( int index, float plain ) override
    {
        if( busy ) return;
        busy = true;
        if( index == kRow ) syncDials( true );
        else if( const int d = dialIndex( index ); d >= 0 )
        {
            const int st = storeFor( getInt( kRow ), d );
            setNormalised( st, getNormalised( index ) );
            if( st == kScene && getInt( kScene ) != lastScene ) loadScene( getInt( kScene ) );
        }
        else
        {
            if( index == kScene && (int)std::lround( plain ) != lastScene ) loadScene( (int)std::lround( plain ) );
            // a stored setting moved (project load, automation, another MPC's screen): keep the dials in step
            syncDials( false );
        }
        busy = false;
    }

    void prepare( double sampleRate, int maxBlockSize ) override { engine.prepare( (float)sampleRate, std::max( 32, maxBlockSize ) ); }
    void reset() override { engine.reset(); }

    obp::ModuleSettings settings() const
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
        s.textureTone = get( kTextureTone ) * 0.01f;
        return s;
    }

    void process( mpc::ProcessContext& ctx ) override
    {
        float *L, *R;
        stereoIO( ctx, L, R );
        lastBpm = ctx.transport.tempoValid ? ctx.transport.bpm : 0.0;
        obp::Macros m; // scenes are loaded into the stored settings, so the engine runs them as "manual"
        m.scene = 0, m.amount = get( kAmount ) * 0.01f, m.mix = get( kMix ) * 0.01f, m.output = obp::dbToGain( get( kOutput ) );
        engine.process( L, R, ctx.numFrames, settings(), m, lastBpm, getBool( kSync ) );
    }

    bool formatValue( int index, float v, std::string& out ) override
    {
        const int d = dialIndex( index );
        if( d >= 0 )
        {
            // a dial shows its setting in about 8 characters, with a short name where the value alone is unclear
            const int   row   = std::min( std::max( getInt( kRow ), 0 ), kNumRows - 1 );
            const int   st    = storeFor( row, d );
            const float plain = param( st ).toPlain( v );
            char        b[32];
            auto        db = [&]( const char* nm ) { std::snprintf( b, sizeof b, "%s %+.0fdB", nm, (double)plain ); return std::string( b ); };
            auto        pc = [&]( const char* nm ) { std::snprintf( b, sizeof b, "%s %d%%", nm, (int)std::lround( plain ) ); return std::string( b ); };
            switch( st )
            {
                case kOutput: out = db( "Out" ); break;
                case kToneLvl:
                case kMotionLvl:
                case kSpaceLvl:
                case kTextureLvl: out = db( "Lvl" ); break;
                case kSense: out = db( "Sns" ); break;
                case kAmount:
                case kToneAmt:
                case kMotionAmt:
                case kSpaceAmt:
                case kTextureAmt: out = pc( "Amt" ); break;
                case kMix: out = pc( "Mix" ); break;
                case kMotionDrift:
                case kSpaceDrift: out = pc( "Drift" ); break;
                case kTilt:
                case kTextureTone:
                case kRate:
                case kTime: formatValue( st, plain, out ); break;
                default: out = param( st ).display( plain ); break; // choices: scene, type, order, style
            }
            return true;
        }
        const obp::ModuleSettings s = settings();
        switch( index )
        {
            case kTilt:
            case kTextureTone: out = tiltText( v * 0.01f ); return true;
            case kRate: out = rateText( s.motionType, v * 0.01f, lastBpm, getBool( kSync ) ); return true;
            case kTime: out = timeText( s.spaceType, v * 0.01f, lastBpm, getBool( kSync ) ); return true;
            default: return false;
        }
    }

private:
    // copy the stored settings of the current row into the dials; notify = tell the host so its knobs follow
    void syncDials( bool notify )
    {
        const int row = getInt( kRow );
        for( int d = 0; d < 5; ++d )
        {
            setNormalised( kD1 + d, getNormalised( storeFor( row, d ) ) );
            if( notify ) notifyHostParameterChanged( kD1 + d );
        }
    }

    void putPlain( int i, float plain ) { setNormalised( i, param( i ).toNormalised( plain ) ); }
    static int choiceOf( int type ) { return type < 0 ? 5 : type; }

    void loadScene( int sc )
    {
        lastScene = sc;
        const auto& list = obp::scenes();
        if( sc <= 0 || sc >= (int)list.size() ) return; // "Manual": keep what is set
        const obp::ModuleSettings& s = list[(size_t)sc].s;
        putPlain( kToneType, (float)choiceOf( s.toneType ) ), putPlain( kMotionType, (float)choiceOf( s.motionType ) );
        putPlain( kSpaceType, (float)choiceOf( s.spaceType ) ), putPlain( kTextureType, (float)choiceOf( s.textureType ) );
        putPlain( kTilt, s.tilt * 100.f ), putPlain( kRate, s.rate * 100.f ), putPlain( kTime, s.time * 100.f );
        putPlain( kToneAmt, s.toneAmt * 100.f ), putPlain( kMotionAmt, s.motionAmt * 100.f );
        putPlain( kSpaceAmt, s.spaceAmt * 100.f ), putPlain( kTextureAmt, s.textureAmt * 100.f );
        putPlain( kSense, ( s.sense - 0.5f ) * 24.f );
        putPlain( kMotionDrift, s.motionDrift * 100.f ), putPlain( kSpaceDrift, s.spaceDrift * 100.f );
        putPlain( kToneLvl, obp::gainToDb( s.toneLevel ) ), putPlain( kMotionLvl, obp::gainToDb( s.motionLevel ) );
        putPlain( kSpaceLvl, obp::gainToDb( s.spaceLevel ) ), putPlain( kTextureLvl, obp::gainToDb( s.textureLevel ) );
        putPlain( kFilterStyle, (float)s.filterStyle ), putPlain( kOrder, (float)s.order ), putPlain( kTextureTone, 50.f );
        putPlain( kAmount, 50.f );
    }

    obp::PaletteEngine engine;
    double             lastBpm{ 0 };
    int                lastScene{ -1 };
    bool               busy{ false };
};

MPC_PLUGIN_ENTRY( OBPalette )
