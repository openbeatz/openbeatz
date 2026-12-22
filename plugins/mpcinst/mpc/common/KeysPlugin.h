// OpenBeatz instruments for the stock MPC Sample (and SampQOL): one of OB Loops' instruments as an MPC plugin.
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// The MPC Sample loads plugins only as effects (Knob FX, Input FX) and gives them six knobs and no MIDI. So each
// instrument is an effect that hears the MIDI keyboard itself (SeqMidi.h) and adds its sound to the audio passing
// through. In Input FX with Monitor on, you hear it as you play and it is recorded into the sample like a mic.
// Talker (talk box / vocoder) is the exception: it needs your voice, so it replaces the input with the effect.
//
// The sound engines are OB Loops' (engine/obloops/keys.h: every instrument, presets and settings), so the
// instruments sound the same in OB Loops, OB Sampler and on stock.
//
// Parameters (NEVER reorder: the MPC saves them by index):
//   0 Output (the MPC nudges parameter 0 on every prepare), 1 Sound (the preset), 2..16 the instrument's 15
//   settings (0..1, as OB Loops' knobs; unused ones show "-"), 17 MIDI channel.
// Knobs: K1-K3 = settings 1-3; SHIFT: K1 Sound, K2 setting 4, K3 the Volume setting (or setting 5).
// The preset comes before the settings so that loading a project picks it first and then puts every setting back.
#pragma once

#include "mpc_plugin.h"
#include "SeqMidi.h"
// Own screens on the stock MPC Sample were tried (1.0-1.2, 2026-12-22) and dropped: the stock controls and screen are
// used. The screen code is compiled out unless OBINST_WITH_SCREEN is defined, so nothing of the app's is touched.
#ifndef OBINST_WITH_SCREEN
#ifndef OBSCREEN_OFF
#define OBSCREEN_OFF 1
#endif
#endif
#include "ScreenUI.h"
#include "obloops/keys.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <string>
#include <vector>

namespace obinst
{
    using obloops::Instrument;
    using obloops::KeyEvent;
    using obloops::Keys;

    constexpr int kSettings = obloops::KeySettings; // 15

    // where this plugin's file is: <card>/VST2 Plugins/<folder>/VST/<file>.so -> <card>
    inline std::string cardRoot()
    {
        Dl_info info{};
        if( !dladdr( (void*)&cardRoot, &info ) || !info.dli_fname ) return {};
        std::string p = info.dli_fname;
        for( int i = 0; i < 4; ++i )
        {
            const size_t s = p.find_last_of( '/' );
            if( s == std::string::npos ) return {};
            p.erase( s );
        }
        return p;
    }

    // tiny numbers to zero while the instrument renders (reverb and filter tails)
    struct FlushDenormals
    {
#if defined( __aarch64__ )
        uint64_t old;
        FlushDenormals() { asm volatile( "mrs %0, fpcr" : "=r"( old ) ); asm volatile( "msr fpcr, %0" ::"r"( old | ( 1ull << 24 ) ) ); }
        ~FlushDenormals() { asm volatile( "msr fpcr, %0" ::"r"( old ) ); }
#elif defined( __x86_64__ )
        unsigned old;
        FlushDenormals() { old = __builtin_ia32_stmxcsr(); __builtin_ia32_ldmxcsr( old | 0x8040 ); }
        ~FlushDenormals() { __builtin_ia32_ldmxcsr( old ); }
#endif
    };

    class KeysPlugin : public mpc::Plugin, public obscreen::Client
    {
    public:
        enum Fixed { kOutput = 0, kSound, kFirst, kChannel = kFirst + kSettings };
        enum Channel { kAllBut10 = 0, kAll = 1 }; // then 2..17 = channel 1..16

        KeysPlugin( Instrument which, const char* name, uint32_t uid, int version )
            : mpc::Plugin( info( name, uid, version, which ) ), inst( which ), midi( name ), info_name( name )
        {
            std::vector<std::string> sounds;
            for( int p = 0; p < Keys::presets( inst ); ++p ) sounds.push_back( Keys::preset_name( inst, p ) );
            addParam( mpc::floatParam( "out", "Output", -24.f, 12.f, 0.f, "dB", 1 ) );
            addParam( mpc::choiceParam( "sound", "Sound", sounds, 0 ) );
            static const char* ids[kSettings] = { "s1", "s2", "s3", "s4", "s5", "s6", "s7", "s8", "s9", "s10", "s11", "s12", "s13", "s14", "s15" };
            for( int k = 0; k < kSettings; ++k )
            {
                const char* n = Keys::macro_name( inst, k );
                addParam( mpc::floatParam( ids[k], *n ? n : "-", 0.f, 1.f, 0.5f, "", 3 ) );
            }
            std::vector<std::string> ch = { "All but 10", "All" };
            for( int c = 1; c <= 16; ++c ) ch.push_back( "Ch " + std::to_string( c ) );
            addParam( mpc::choiceParam( "chan", "MIDI Ch", ch, inst == Instrument::Drums ? kAll : kAllBut10 ) );

            // The instrument is built on our own thread: building it takes a moment on the MPC, and the app must not
            // wait for it (it froze the MPC's screen and buttons while the plugin was being selected). Until it is
            // ready the plugin passes its input through.
            wantRate = 44100.0;
            builder  = std::thread( [this] { buildLoop(); } );
            midi.start();
            obscreen::Screen::get().attach( this );
        }
        ~KeysPlugin() override
        {
            obscreen::Screen::get().detach( this ); // first: no screen call may reach us after this
            midi.stop();
            { std::lock_guard<std::mutex> g( buildLock ); stopping = true; }
            buildCv.notify_all();
            if( builder.joinable() ) builder.join();
        }

        // ---------------- our own screen (SHIFT + KNOB FX on the MPC Sample) ----------------
        void screenOpened( bool open ) override
        {
            if( open ) for( auto& k : knobLast ) k = -1; // knobs move settings from where they are: no jumps
        }

        void screenDraw( obscreen::Canvas& c ) override
        {
            obscreen::PageModel m;
            m.title      = info_name;
            m.soundIndex = getInt( kSound );
            m.soundCount = Keys::presets( inst );
            m.sound      = Keys::preset_name( inst, m.soundIndex );
            formatValue( kOutput, get( kOutput ), m.output );
            int last = 0;
            for( int k = 0; k < kSettings; ++k )
            {
                const char* n = Keys::macro_name( inst, k );
                m.names[k] = *n ? n : "-";
                if( m.names[k] != "-" ) last = k;
                formatValue( kFirst + k, get( kFirst + k ), m.values[k] );
                m.amounts[k] = get( kFirst + k );
            }
            m.rows = 1 + last / 3 + 1;
            m.row  = std::min( screenRow.load(), m.rows - 1 );
            obscreen::drawPage( c, m );
        }

        void screenInput( obscreen::Input kind, int index, int value ) override
        {
            const int rows = 1 + ( Keys::setting_count( inst ) + 2 ) / 3;
            if( kind == obscreen::Input::Wheel )
            {
                screenRow = std::clamp( screenRow.load() + value, 0, rows - 1 );
                for( auto& k : knobLast ) k = -1;
            }
            else if( kind == obscreen::Input::Knob && index >= 0 && index < 3 )
            {
                const int prev = knobLast[index];
                knobLast[index] = value;
                if( prev < 0 ) return; // the first value only says where the knob is
                const float d = ( value - prev ) / 127.f;
                const int   row = screenRow.load();
                int         p = -1;
                if( row == 0 ) p = index == 0 ? kSound : index == 1 ? kOutput : -1;
                else
                {
                    const int s = ( row - 1 ) * 3 + index;
                    if( s < kSettings && *Keys::macro_name( inst, s ) && std::string( Keys::macro_name( inst, s ) ) != "-" ) p = kFirst + s;
                }
                if( p < 0 ) return;
                if( p == kSound )
                {
                    soundAcc += d * 2.f * (float)Keys::presets( inst ); // two turns of the knob through every sound
                    const int step = (int)soundAcc;
                    if( !step ) return;
                    soundAcc -= (float)step;
                    set( kSound, (float)std::clamp( getInt( kSound ) + step, 0, Keys::presets( inst ) - 1 ) );
                }
                else
                {
                    const auto& pr = param( p );
                    set( p, std::clamp( get( p ) + d * ( pr.max - pr.min ), pr.min, pr.max ) );
                }
                notifyHostParameterChanged( p );
                if( p == kSound ) for( int k = 0; k < kSettings; ++k ) notifyHostParameterChanged( kFirst + k );
            }
            obscreen::Screen::get().redraw();
        }

        void prepare( double rate, int ) override
        {
            { std::lock_guard<std::mutex> g( buildLock ); wantRate = rate; }
            buildCv.notify_all();
        }

        void reset() override
        {
            std::lock_guard<std::mutex> g( lock );
            if( keys ) { KeyEvent e; e.kind = KeyEvent::Kind::AllOff; keys->handle( e ); }
        }

        void parameterChanged( int index, float plain ) override
        {
            obscreen::Screen::get().redraw();
            if( !keys && index >= kFirst && index < kFirst + kSettings ) everSet = true; // the project's own settings: keep them
            if( busy || !keys ) return;
            busy = true;
            if( index == kSound )
            {
                const int p = (int)std::lround( plain );
                float     mac[kSettings];
                {
                    std::lock_guard<std::mutex> g( lock );
                    if( !keys ) { busy = false; return; }
                    KeyEvent e; e.kind = KeyEvent::Kind::Preset; e.a = p;
                    keys->handle( e );
                    for( int k = 0; k < kSettings; ++k ) mac[k] = keys->macro( k );
                }
                for( int k = 0; k < kSettings; ++k ) // the knobs follow the preset
                {
                    set( kFirst + k, mac[k] );
                    notifyHostParameterChanged( kFirst + k );
                }
            }
            else if( index >= kFirst && index < kFirst + kSettings )
            {
                std::lock_guard<std::mutex> g( lock );
                KeyEvent e; e.kind = KeyEvent::Kind::Macro; e.a = index - kFirst; e.value = plain;
                if( keys ) keys->handle( e );
            }
            busy = false;
        }

        bool formatValue( int index, float plain, std::string& out ) override
        {
            if( index == kOutput )
            {
                char b[16];
                std::snprintf( b, sizeof b, std::fabs( plain ) < 0.05f ? "0dB" : "%+.1fdB", (double)plain );
                out = b;
                return true;
            }
            if( index >= kFirst && index < kFirst + kSettings )
            {
                const std::string t = Keys::setting_text( inst, index - kFirst, plain );
                out = t.empty() ? "-" : t;
                return true;
            }
            return false;
        }

        void process( mpc::ProcessContext& ctx ) override
        {
            FlushDenormals ftz;
            const int    n   = ctx.numFrames;
            float*       L   = ctx.numOutputs > 0 ? ctx.outputs[0] : nullptr;
            float*       R   = ctx.numOutputs > 1 ? ctx.outputs[1] : nullptr;
            const float* inL = ctx.numInputs > 0 && ctx.inputs ? ctx.inputs[0] : nullptr;
            const float* inR = ctx.numInputs > 1 && ctx.inputs ? ctx.inputs[1] : inL;
            if( !L ) return;
            obscreen::Screen::get().playingNow( this );
            if( !played.exchange( true ) ) buildCv.notify_all(); // first real use: the builder may start now
            // in place: keep the input before writing the output
            for( int f = 0; f < n; ++f ) dryL[(size_t)f] = inL ? inL[f] : 0.f, dryR[(size_t)f] = inR ? inR[f] : 0.f;

            std::unique_lock<std::mutex> g( lock, std::try_to_lock );
            const bool talker = inst == Instrument::Talker;
            if( !g.owns_lock() || !keys )
            {
                for( int f = 0; f < n; ++f ) L[f] = talker ? 0.f : dryL[(size_t)f], R ? R[f] = talker ? 0.f : dryR[(size_t)f] : 0.f;
                return;
            }
            for( int i = 0; i < ctx.numMidiEvents; ++i ) handle( ctx.midi[i].data[0], ctx.midi[i].data[1], ctx.midi[i].data[2] );
            Midi m;
            while( midi.queue.pop( m ) ) handle( m.b0, m.b1, m.b2 );

            const float g0 = std::pow( 10.f, get( kOutput ) / 20.f );
            for( int at = 0; at < n; at += 256 )
            {
                const int c = std::min( 256, n - at );
                std::fill( wl.begin(), wl.begin() + c, 0.f );
                std::fill( wr.begin(), wr.begin() + c, 0.f );
                if( talker )
                {
                    for( int f = 0; f < c; ++f ) voice[(size_t)f] = 0.5f * ( dryL[(size_t)( at + f )] + dryR[(size_t)( at + f )] );
                    keys->set_voice( voice.data() );
                }
                keys->render( wl.data(), wr.data(), c );
                for( int f = 0; f < c; ++f )
                {
                    const size_t s = (size_t)( at + f );
                    float        a = wl[(size_t)f] * g0, b = wr[(size_t)f] * g0;
                    if( std::fabs( a ) < 1e-15f ) a = 0.f; // no denormals out of an instrument tail
                    if( std::fabs( b ) < 1e-15f ) b = 0.f;
                    L[at + f] = ( talker ? 0.f : dryL[s] ) + a;
                    if( R ) R[at + f] = ( talker ? 0.f : dryR[s] ) + b;
                }
            }
        }

    private:
        static mpc::PluginInfo info( const char* name, uint32_t uid, int version, Instrument which )
        {
            mpc::PluginInfo i;
            i.name = name, i.vendor = "OpenBeatz", i.uniqueId = uid, i.version = version;
            i.numInputs = 2, i.numOutputs = 2, i.wantsMidi = true;
            i.tailSamples = 0;
            (void)which;
            return i;
        }

        void buildLoop()
        {
            std::unique_lock<std::mutex> g( buildLock );
            // a short wait first: the app makes and drops a plugin at once when it only looks at it (its plugin scan)
            buildCv.wait_for( g, std::chrono::milliseconds( 400 ), [this] { return stopping; } );
            while( !stopping )
            {
                // Nothing is built (and no sound bank is read) until the app really plays us: the app also makes
                // plugins it only looks at (its startup scan), and nine banks at once would not fit in memory.
                if( played && std::fabs( wantRate - builtRate ) > 0.5 )
                {
                    const double r = wantRate;
                    g.unlock();
                    build( r );
                    g.lock();
                    continue;
                }
                buildCv.wait_for( g, std::chrono::milliseconds( 200 ) );
            }
        }

        void build( double rate )
        {
            auto k = std::make_unique<Keys>( rate, int( inst ) );
            const std::string root = cardRoot();
            auto find = [&]( std::initializer_list<const char*> rels ) -> std::string {
                for( const char* rel : rels )
                    if( !root.empty() && access( ( root + rel ).c_str(), R_OK ) == 0 ) return root + rel;
                return {};
            };
            // The recorded pianos live on the card (they are big, and some may only be used on your own MPC).
            if( inst == Instrument::Wurly )
            {
                const std::string b = find( { "/OB Instruments/reed3_worlitzer.obzbank", "/OB Instruments/OB Wurly.obzbank" } );
                if( !b.empty() ) k->load_ep_bank( b, 3 );
            }
            if( inst == Instrument::EPiano )
            {
                const std::string b = find( { "/OB Instruments/tine3_wonder.obzbank", "/OB Instruments/OB E-Piano.obzbank" } );
                if( !b.empty() ) k->load_ep_bank( b, 2 );
            }
            { KeyEvent e; e.kind = KeyEvent::Kind::Select; e.a = int( inst ); k->handle( e ); }
            if( inst == Instrument::Piano )
            {
                const std::string b = find( { "/OB Instruments/piano.obzpiano", "/OB Loops/Instruments/piano.obzpiano", "/OB Sampler/Instruments/piano.obzpiano",
                                              "/VST2 Plugins/OpenBeatz - VST - OB Piano/piano.obzpiano" } );
                if( !b.empty() ) k->load_piano( b );
            }
            std::lock_guard<std::mutex> g( lock );
            keys = std::move( k );
            builtRate = rate;
            // put back the sound and every setting as the parameters have them
            busy = true;
            { KeyEvent e; e.kind = KeyEvent::Kind::Preset; e.a = getInt( kSound ); keys->handle( e ); }
            if( everSet )
                for( int s = 0; s < kSettings; ++s ) { KeyEvent e; e.kind = KeyEvent::Kind::Macro; e.a = s; e.value = get( kFirst + s ); keys->handle( e ); }
            else
                for( int s = 0; s < kSettings; ++s ) set( kFirst + s, keys->macro( s ) );
            everSet = true;
            busy = false;
        }

        bool wanted( uint8_t b0 ) const
        {
            const int ch = b0 & 15, mode = getInt( kChannel );
            if( mode == kAll ) return true;
            if( mode == kAllBut10 ) return ch != 9;
            return ch == mode - 2;
        }

        void handle( uint8_t b0, uint8_t b1, uint8_t b2 )
        {
            if( b0 < 0x80 || b0 >= 0xF0 || !wanted( b0 ) ) return;
            KeyEvent e;
            switch( b0 & 0xF0 )
            {
                case 0x90: if( b2 ) { e.kind = KeyEvent::Kind::NoteOn; e.a = b1; e.b = b2; break; } [[fallthrough]];
                case 0x80: e.kind = KeyEvent::Kind::NoteOff; e.a = b1; break;
                case 0xE0: e.kind = KeyEvent::Kind::Bend; e.a = b1 | ( b2 << 7 ); break;
                case 0xD0: e.kind = KeyEvent::Kind::Pressure; e.a = b1; break;
                case 0xB0:
                    if( b1 == 1 ) { e.kind = KeyEvent::Kind::Mod; e.a = b2; break; }
                    if( b1 == 64 ) { e.kind = KeyEvent::Kind::Sustain; e.a = b2; break; }
                    if( b1 == 120 || b1 == 123 ) { e.kind = KeyEvent::Kind::AllOff; break; }
                    return;
                default: return;
            }
            keys->handle( e );
        }

        const Instrument      inst;
        SeqMidi               midi;
        const char*           info_name;
        std::atomic<int>      screenRow{ 0 };
        int                   knobLast[3] = { -1, -1, -1 };
        float                 soundAcc = 0;
        std::unique_ptr<Keys> keys;
        std::mutex            lock;
        std::atomic<double>   builtRate{ 0 };
        double                wantRate = 0;
        std::mutex            buildLock;
        std::condition_variable buildCv;
        bool                  stopping = false;
        std::thread           builder;
        std::atomic<bool>     busy{ false }, everSet{ false }, played{ false };
        std::vector<float>    dryL = std::vector<float>( 8192 ), dryR = std::vector<float>( 8192 );
        std::vector<float>    wl = std::vector<float>( 256 ), wr = std::vector<float>( 256 ), voice = std::vector<float>( 256 );
    };
} // namespace obinst

#define OBINST_PLUGIN( Class, Which, Name, a, b, c, d, Version )                                                   \
    class Class : public obinst::KeysPlugin                                                                         \
    {                                                                                                               \
    public:                                                                                                         \
        Class() : obinst::KeysPlugin( obloops::Instrument::Which, Name, MPC_FOURCC( a, b, c, d ), Version ) {}      \
    };                                                                                                              \
    MPC_PLUGIN_ENTRY( Class )
