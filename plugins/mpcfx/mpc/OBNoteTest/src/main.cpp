// OB Note Test for the MPC Sample: a test of how an add-on can play our instruments inside the stock app.
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// The MPC Sample loads effects only and (per the SDK) gives them no MIDI. This effect checks, on the real device,
// every way a plugin running inside the stock app could still hear notes:
//   1. Host   - MIDI the host passes to process() (we ask for it with wantsMidi, just in case the Sample does).
//   2. Seq    - the ALSA sequencer (libasound, opened with dlopen): we subscribe to every MIDI source except the
//               MPC's own surface. Works only if the stock app reads MIDI through the sequencer, or leaves the port free.
//   3. Raw    - the raw MIDI device /dev/snd/midiC<n>D0 of each USB MIDI card, if nobody else holds it.
// Whatever route gives notes plays a simple electric piano (added to the audio going through, so it works in Knob FX
// and in Input FX with monitoring, where it is also recorded into the sample).
//
// It writes "OB Note Test report.txt" at the top of the SD card (found from this file's own path), rewritten every
// 10 s for 10 minutes: the process, its libraries, its open sound devices, the ALSA cards and sequencer clients
// (with who is connected to whom), which routes worked and the first notes heard. SHIFT + K3 "Status" shows the
// route and note count (turn it a notch to refresh the text).
#include "mpc_plugin.h"

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

namespace
{
    // ---------------------------------------------------------------- lock-free note queue (thread -> audio)
    struct Msg { uint8_t b0, b1, b2, route; };
    struct Queue
    {
        static constexpr int N = 1024;
        Msg                   m[N];
        std::atomic<uint32_t> w{ 0 }, r{ 0 };
        void push( Msg x )
        {
            const uint32_t wi = w.load( std::memory_order_relaxed );
            if( wi - r.load( std::memory_order_acquire ) >= (uint32_t)N ) return;
            m[wi % N] = x;
            w.store( wi + 1, std::memory_order_release );
        }
        bool pop( Msg& x )
        {
            const uint32_t ri = r.load( std::memory_order_relaxed );
            if( ri == w.load( std::memory_order_acquire ) ) return false;
            x = m[ri % N];
            r.store( ri + 1, std::memory_order_release );
            return true;
        }
    };

    std::string readFile( const char* path, size_t max = 16384 )
    {
        std::string s;
        if( FILE* f = std::fopen( path, "r" ) )
        {
            char b[1024];
            size_t n;
            while( s.size() < max && ( n = std::fread( b, 1, sizeof b, f ) ) > 0 ) s.append( b, n );
            std::fclose( f );
        }
        else s = std::string( "(cannot read: " ) + std::strerror( errno ) + ")\n";
        for( char& c : s ) if( c == 0 ) c = ' ';
        return s;
    }

    std::string linkOf( const std::string& p )
    {
        char b[512];
        const ssize_t n = readlink( p.c_str(), b, sizeof b - 1 );
        if( n <= 0 ) return "?";
        b[n] = 0;
        return b;
    }

    // ---------------------------------------------------------------- ALSA sequencer through dlopen (no link-time dependency)
    struct SeqEv // snd_seq_event_t, 28 bytes on every Linux ABI
    {
        uint8_t  type, flags, tag, queue;
        uint32_t time[2];
        uint8_t  srcClient, srcPort, dstClient, dstPort;
        union
        {
            struct { uint8_t channel, note, velocity, offVelocity; uint32_t duration; } note;
            struct { uint8_t channel, u0, u1, u2; uint32_t param; int32_t value; } ctrl;
            uint8_t raw[12];
        } data;
    };
    static_assert( sizeof( SeqEv ) == 28, "snd_seq_event_t layout" );

    struct Alsa
    {
        void* lib{};
        int ( *open )( void**, const char*, int, int ){};
        int ( *setName )( void*, const char* ){};
        int ( *createPort )( void*, const char*, unsigned, unsigned ){};
        int ( *connectFrom )( void*, int, int, int ){};
        int ( *eventInput )( void*, SeqEv** ){};
        int ( *clientId )( void* ){};
        size_t ( *ciSize )(){};
        size_t ( *piSize )(){};
        void ( *ciSetClient )( void*, int ){};
        int ( *queryNextClient )( void*, void* ){};
        int ( *ciGetClient )( const void* ){};
        const char* ( *ciGetName )( const void* ){};
        void ( *piSetClient )( void*, int ){};
        void ( *piSetPort )( void*, int ){};
        int ( *queryNextPort )( void*, void* ){};
        unsigned ( *piGetCap )( const void* ){};
        int ( *piGetPort )( const void* ){};
        const char* ( *piGetName )( const void* ){};
        const char* ( *strerror_ )( int ){};
        int ( *close )( void* ){};

        bool load( std::string& why )
        {
            for( const char* n : { "libasound.so.2", "libasound.so" } )
                if( ( lib = dlopen( n, RTLD_NOW | RTLD_LOCAL ) ) ) break;
            if( !lib )
            {
                const char* err = dlerror();
                why = std::string( "dlopen libasound failed: " ) + ( err ? err : "?" );
                return false;
            }
            bool ok = true;
            auto sym = [&]( auto& fn, const char* name ) {
                fn = reinterpret_cast<std::remove_reference_t<decltype( fn )>>( dlsym( lib, name ) );
                if( !fn ) { ok = false; why += std::string( " missing " ) + name; }
            };
            sym( open, "snd_seq_open" ), sym( setName, "snd_seq_set_client_name" ), sym( createPort, "snd_seq_create_simple_port" );
            sym( connectFrom, "snd_seq_connect_from" ), sym( eventInput, "snd_seq_event_input" ), sym( clientId, "snd_seq_client_id" );
            sym( ciSize, "snd_seq_client_info_sizeof" ), sym( piSize, "snd_seq_port_info_sizeof" );
            sym( ciSetClient, "snd_seq_client_info_set_client" ), sym( queryNextClient, "snd_seq_query_next_client" );
            sym( ciGetClient, "snd_seq_client_info_get_client" ), sym( ciGetName, "snd_seq_client_info_get_name" );
            sym( piSetClient, "snd_seq_port_info_set_client" ), sym( piSetPort, "snd_seq_port_info_set_port" );
            sym( queryNextPort, "snd_seq_query_next_port" ), sym( piGetCap, "snd_seq_port_info_get_capability" );
            sym( piGetPort, "snd_seq_port_info_get_port" ), sym( piGetName, "snd_seq_port_info_get_name" );
            sym( strerror_, "snd_strerror" ), sym( close, "snd_seq_close" );
            return ok;
        }
    };

    enum Route { kHost = 0, kSeq, kRaw, kRoutes };
    const char* routeName[kRoutes] = { "Host", "Seq", "Raw" };

    // ---------------------------------------------------------------- the probe (one per plugin instance)
    class Probe
    {
    public:
        Queue                 queue;
        std::atomic<int>      notes[kRoutes]{};
        std::atomic<int>      hostNotes{ 0 };

        void start()
        {
            if( running.exchange( true ) ) return;
            thread = std::thread( [this] { run(); } );
        }
        void stop()
        {
            if( !running.exchange( false ) ) return;
            if( thread.joinable() ) thread.join();
        }
        ~Probe() { stop(); }

        // called from the audio thread for host MIDI: only counters and the queue
        void hostEvent( const mpc::MidiEvent& e )
        {
            if( e.isNoteOn() ) notes[kHost].fetch_add( 1, std::memory_order_relaxed );
        }

        std::string status() const
        {
            int best = -1, n = 0;
            for( int r = 0; r < kRoutes; ++r )
                if( notes[r].load() > n ) n = notes[r].load(), best = r;
            char b[32];
            if( best < 0 ) std::snprintf( b, sizeof b, "%s", seqState.load() == 1 ? "Wait" : "No MIDI" );
            else std::snprintf( b, sizeof b, "%s %d", routeName[best], n );
            return b;
        }

    private:
        std::atomic<bool> running{ false };
        std::atomic<int>  seqState{ 0 }; // 0 off, 1 listening, 2 failed
        std::thread       thread;
        std::string       seqLog, rawLog, firstNotes;
        int               firstCount = 0;

        void note( int route, uint8_t b0, uint8_t b1, uint8_t b2, const char* from )
        {
            queue.push( { b0, b1, b2, (uint8_t)route } );
            if( ( b0 & 0xF0 ) == 0x90 && b2 ) notes[route].fetch_add( 1 );
            if( firstCount < 40 )
            {
                char b[160];
                std::snprintf( b, sizeof b, "  %-4s %02X %3d %3d  from %s\n", routeName[route], b0, b1, b2, from );
                firstNotes += b, ++firstCount;
            }
        }

        static std::string cardRoot()
        {
            Dl_info info{};
            if( !dladdr( (void*)&cardRoot, &info ) || !info.dli_fname ) return {};
            std::string p = info.dli_fname; // <card>/VST2 Plugins/<folder>/VST/<file>.so
            for( int i = 0; i < 4; ++i )
            {
                const size_t s = p.find_last_of( '/' );
                if( s == std::string::npos ) return {};
                p.erase( s );
            }
            return p;
        }

        void run()
        {
            Alsa  a;
            void* seq  = nullptr;
            int   myPort = -1;
            std::string why;
            if( a.load( why ) )
            {
                const int e = a.open( &seq, "default", 2 /*SND_SEQ_OPEN_INPUT*/, 1 /*SND_SEQ_NONBLOCK*/ );
                if( e < 0 ) { seqLog += std::string( "snd_seq_open failed: " ) + a.strerror_( e ) + "\n"; seq = nullptr; }
            }
            else seqLog += why + "\n";

            std::vector<std::string> srcNames( 256 * 4 );
            if( seq )
            {
                a.setName( seq, "OB Note Test" );
                myPort = a.createPort( seq, "in", ( 1u << 1 ) | ( 1u << 6 ) /*WRITE|SUBS_WRITE*/, ( 1u << 1 ) | ( 1u << 20 ) );
                std::vector<char> ci( a.ciSize() ), pi( a.piSize() );
                a.ciSetClient( ci.data(), -1 );
                const int me = a.clientId( seq );
                while( a.queryNextClient( seq, ci.data() ) >= 0 )
                {
                    const int c = a.ciGetClient( ci.data() );
                    const std::string cname = a.ciGetName( ci.data() );
                    a.piSetClient( pi.data(), c );
                    a.piSetPort( pi.data(), -1 );
                    while( a.queryNextPort( seq, pi.data() ) >= 0 )
                    {
                        const int      p   = a.piGetPort( pi.data() );
                        const unsigned cap = a.piGetCap( pi.data() );
                        char b[256];
                        std::snprintf( b, sizeof b, "client %d:%d \"%s\" / \"%s\" cap=0x%x", c, p, cname.c_str(), a.piGetName( pi.data() ), cap );
                        seqLog += b;
                        const bool readable = ( cap & ( 1u << 0 ) ) && ( cap & ( 1u << 5 ) ); // READ|SUBS_READ
                        if( c == me || c == 0 || !readable ) { seqLog += "  (skipped)\n"; continue; }
                        if( c < 256 && p < 4 ) srcNames[c * 4 + p] = cname;
                        const int e = a.connectFrom( seq, myPort, c, p );
                        seqLog += e < 0 ? std::string( "  subscribe FAILED: " ) + a.strerror_( e ) + "\n" : "  subscribed\n";
                    }
                }
                seqState = 1;
            }
            else seqState = 2;

            // raw MIDI devices: every /dev/snd/midiC*D* we can open
            std::vector<int>         rawFd;
            std::vector<std::string> rawName;
            std::vector<uint8_t>     rawStatus;
            if( DIR* d = opendir( "/dev/snd" ) )
            {
                while( dirent* de = readdir( d ) )
                {
                    if( std::strncmp( de->d_name, "midiC", 5 ) ) continue;
                    const std::string path = std::string( "/dev/snd/" ) + de->d_name;
                    int card = -1;
                    std::sscanf( de->d_name, "midiC%d", &card );
                    std::string id = readFile( ( "/proc/asound/card" + std::to_string( card ) + "/id" ).c_str(), 64 );
                    while( !id.empty() && ( id.back() == '\n' || id.back() == ' ' ) ) id.pop_back();
                    const int fd = ::open( path.c_str(), O_RDONLY | O_NONBLOCK );
                    rawLog += path + " (card id " + id + "): " + ( fd < 0 ? std::string( "open FAILED: " ) + std::strerror( errno ) : "opened" ) + "\n";
                    if( fd >= 0 ) rawFd.push_back( fd ), rawName.push_back( id ), rawStatus.push_back( 0 );
                }
                closedir( d );
            }

            const std::string root = cardRoot();
            const auto        t0   = std::chrono::steady_clock::now();
            auto              lastWrite = t0 - std::chrono::seconds( 9 ); // first report after 1 s
            uint8_t           rb[256];
            std::vector<uint8_t> rawRunning( rawFd.size() ), rawHave( rawFd.size() ), rawData( rawFd.size() * 2 );
            while( running )
            {
                bool any = false;
                if( seq )
                {
                    SeqEv* ev = nullptr;
                    while( a.eventInput( seq, &ev ) >= 0 && ev )
                    {
                        any = true;
                        const char* from = ev->srcPort < 4 ? srcNames[ev->srcClient * 4 + ev->srcPort].c_str() : "?";
                        switch( ev->type )
                        {
                            case 6: note( kSeq, 0x90 | ( ev->data.note.channel & 15 ), ev->data.note.note, ev->data.note.velocity, from ); break;
                            case 7: note( kSeq, 0x80 | ( ev->data.note.channel & 15 ), ev->data.note.note, 0, from ); break;
                            case 10: note( kSeq, 0xB0 | ( ev->data.ctrl.channel & 15 ), ev->data.ctrl.param & 127, ev->data.ctrl.value & 127, from ); break;
                            case 13:
                            {
                                const int v = ev->data.ctrl.value + 8192;
                                note( kSeq, 0xE0 | ( ev->data.ctrl.channel & 15 ), v & 127, ( v >> 7 ) & 127, from );
                                break;
                            }
                            default: break;
                        }
                        ev = nullptr;
                    }
                }
                for( size_t i = 0; i < rawFd.size(); ++i )
                {
                    const ssize_t n = ::read( rawFd[i], rb, sizeof rb );
                    for( ssize_t k = 0; k < n; ++k )
                    {
                        any = true;
                        const uint8_t b = rb[k];
                        if( b >= 0xF8 ) continue;           // clock etc.
                        if( b & 0x80 ) { rawRunning[i] = b < 0xF0 ? b : 0; rawHave[i] = 0; continue; }
                        if( !rawRunning[i] ) continue;
                        rawData[i * 2 + rawHave[i]++] = b;
                        const uint8_t st = rawRunning[i] & 0xF0;
                        const int need = ( st == 0xC0 || st == 0xD0 ) ? 1 : 2;
                        if( rawHave[i] >= need )
                        {
                            note( kRaw, rawRunning[i], rawData[i * 2], need == 2 ? rawData[i * 2 + 1] : 0, rawName[i].c_str() );
                            rawHave[i] = 0;
                        }
                    }
                }
                const auto now = std::chrono::steady_clock::now();
                if( now - lastWrite >= std::chrono::seconds( 10 ) && now - t0 < std::chrono::minutes( 10 ) )
                {
                    lastWrite = now;
                    writeReport( root, (int)std::chrono::duration_cast<std::chrono::seconds>( now - t0 ).count() );
                }
                if( !any ) usleep( 1000 );
            }
            if( std::chrono::steady_clock::now() - t0 < std::chrono::minutes( 10 ) )
                writeReport( root, (int)std::chrono::duration_cast<std::chrono::seconds>( std::chrono::steady_clock::now() - t0 ).count() );
            for( int fd : rawFd ) ::close( fd );
            if( seq ) a.close( seq );
        }

        void writeReport( const std::string& root, int secs )
        {
            if( root.empty() ) return;
            std::string r;
            char        b[256];
            std::snprintf( b, sizeof b, "OB Note Test 1.0 report, %d s after the plugin loaded\n\n", secs );
            r += b;
            r += "== Notes heard (note-ons) per route\n";
            for( int i = 0; i < kRoutes; ++i ) { std::snprintf( b, sizeof b, "  %-5s %d\n", routeName[i], notes[i].load() ); r += b; }
            r += "\n== First messages\n" + ( firstNotes.empty() ? std::string( "  (none yet)\n" ) : firstNotes );
            r += "\n== Sequencer\n" + seqLog;
            r += "\n== Raw MIDI devices\n" + rawLog;
            r += "\n== Process\n  exe " + linkOf( "/proc/self/exe" ) + "\n  cmdline " + readFile( "/proc/self/cmdline", 1024 ) + "\n";
            std::snprintf( b, sizeof b, "  pid %d uid %d\n", (int)getpid(), (int)getuid() );
            r += b;
            {
                const std::string env = readFile( "/proc/self/environ", 65536 );
                for( const char* key : { "LD_PRELOAD=", "LD_LIBRARY_PATH=" } )
                {
                    const size_t p = env.find( key );
                    if( p != std::string::npos ) r += "  " + env.substr( p, env.find( ' ', p ) - p ) + "\n";
                }
            }
            r += "\n== Open sound devices of this process\n";
            if( DIR* d = opendir( "/proc/self/fd" ) )
            {
                while( dirent* de = readdir( d ) )
                {
                    const std::string l = linkOf( std::string( "/proc/self/fd/" ) + de->d_name );
                    if( l.find( "/dev/snd" ) != std::string::npos || l.find( "/dev/input" ) != std::string::npos )
                        r += "  fd " + std::string( de->d_name ) + " -> " + l + "\n";
                }
                closedir( d );
            }
            r += "\n== Libraries (audio/MIDI/UI related)\n";
            {
                const std::string maps = readFile( "/proc/self/maps", 1 << 20 );
                std::vector<std::string> seen;
                size_t p = 0;
                while( p < maps.size() )
                {
                    size_t e = maps.find( '\n', p );
                    if( e == std::string::npos ) e = maps.size();
                    const std::string line = maps.substr( p, e - p );
                    p = e + 1;
                    const size_t s = line.find( '/' );
                    if( s == std::string::npos ) continue;
                    const std::string path = line.substr( s );
                    bool dup = false;
                    for( auto& x : seen ) dup |= x == path;
                    if( dup ) continue;
                    seen.push_back( path );
                    r += "  " + path + "\n";
                }
            }
            r += "\n== /proc/asound/cards\n" + readFile( "/proc/asound/cards" );
            r += "\n== /proc/asound/seq/clients\n" + readFile( "/proc/asound/seq/clients" );
            r += "\n== /dev/snd\n";
            if( DIR* d = opendir( "/dev/snd" ) )
            {
                while( dirent* de = readdir( d ) ) if( de->d_name[0] != '.' ) r += std::string( "  " ) + de->d_name + "\n";
                closedir( d );
            }
            r += "\n== uname\n" + readFile( "/proc/version" );
            r += "\n== mounts\n" + readFile( "/proc/mounts" );

            const std::string path = root + "/OB Note Test report.txt", tmp = path + ".tmp";
            if( FILE* f = std::fopen( tmp.c_str(), "w" ) )
            {
                std::fwrite( r.data(), 1, r.size(), f );
                std::fflush( f );
                fsync( fileno( f ) );
                std::fclose( f );
                std::rename( tmp.c_str(), path.c_str() );
            }
        }
    };

    // ---------------------------------------------------------------- a simple tine-ish electric piano
    struct Voice
    {
        int   note = -1;
        bool  held = false, sustained = false;
        float phase = 0, mphase = 0, inc = 0, amp = 0, env = 0, menv = 0, decay = 0, mdecay = 0, rel = 0;
        bool  releasing = false;
    };
} // namespace

class OBNoteTest : public mpc::Plugin
{
public:
    enum { kOutput = 0, kVolume, kTone, kDecay, kThru, kOctave, kStatus };

    OBNoteTest() : mpc::Plugin( info() )
    {
        addParam( mpc::floatParam( "out", "Output", -24.f, 12.f, 0.f, "dB", 1 ) );
        addParam( mpc::floatParam( "vol", "Volume", 0.f, 100.f, 70.f, "%", 0 ) );
        addParam( mpc::floatParam( "tone", "Tone", 0.f, 100.f, 40.f, "%", 0 ) );
        addParam( mpc::floatParam( "dec", "Decay", 0.f, 100.f, 50.f, "%", 0 ) );
        addParam( mpc::floatParam( "thru", "Thru", 0.f, 100.f, 100.f, "%", 0 ) );
        addParam( mpc::intParam( "oct", "Octave", -2, 2, 0 ) );
        addParam( mpc::intParam( "status", "Status", 0, 100, 0 ) );
        probe.start();
    }
    ~OBNoteTest() override { probe.stop(); }

    static mpc::PluginInfo info()
    {
        mpc::PluginInfo i;
        i.name = "OB Note Test", i.vendor = "OpenBeatz", i.uniqueId = MPC_FOURCC( 'O', 'b', 'N', 't' ), i.version = 1000;
        i.numInputs = 2, i.numOutputs = 2, i.wantsMidi = true, i.tailSamples = 0;
        return i;
    }

    void prepare( double rate, int ) override { sr = (float)rate; }
    void reset() override { for( auto& v : voices ) v = Voice{}; }

    bool formatValue( int index, float plain, std::string& out ) override
    {
        char b[24];
        switch( index )
        {
            case kStatus: out = probe.status(); return true;
            case kVolume: case kTone: case kDecay: case kThru: std::snprintf( b, sizeof b, "%d%%", (int)std::lround( plain ) ); out = b; return true;
            case kOctave: std::snprintf( b, sizeof b, "%+d", (int)std::lround( plain ) ); out = b; return true;
            default: return false;
        }
    }

    void process( mpc::ProcessContext& ctx ) override
    {
        for( int i = 0; i < ctx.numMidiEvents; ++i )
        {
            probe.hostEvent( ctx.midi[i] );
            handle( ctx.midi[i].data[0], ctx.midi[i].data[1], ctx.midi[i].data[2] );
        }
        Msg m;
        while( probe.queue.pop( m ) ) handle( m.b0, m.b1, m.b2 );

        const float vol  = get( kVolume ) / 100.f;
        const float thru = get( kThru ) / 100.f;
        const float outG = std::pow( 10.f, get( kOutput ) / 20.f );
        float*      L    = ctx.numOutputs > 0 ? ctx.outputs[0] : nullptr;
        float*      R    = ctx.numOutputs > 1 ? ctx.outputs[1] : nullptr;
        const float* inL = ctx.numInputs > 0 && ctx.inputs ? ctx.inputs[0] : nullptr;
        const float* inR = ctx.numInputs > 1 && ctx.inputs ? ctx.inputs[1] : inL;
        if( !L ) return;
        constexpr float twoPi = 6.28318530718f;
        for( int f = 0; f < ctx.numFrames; ++f )
        {
            const float il = inL ? inL[f] : 0.f, ir = inR ? inR[f] : il;
            float s = 0.f;
            for( auto& v : voices )
            {
                if( v.note < 0 ) continue;
                const float mod = std::sin( v.mphase * twoPi ) * v.menv;
                s += std::sin( ( v.phase + mod * 0.25f ) * twoPi ) * v.env * v.amp;
                v.phase += v.inc, v.phase -= (float)(int)v.phase;
                v.mphase += v.inc * 1.f, v.mphase -= (float)(int)v.mphase;
                v.env *= v.releasing ? v.rel : v.decay;
                v.menv *= v.mdecay;
                if( v.env < 1e-4f ) v.note = -1;
            }
            s = std::tanh( s * vol * 0.6f ) * outG;
            L[f] = il * thru + s;
            if( R ) R[f] = ir * thru + s;
        }
    }

private:
    void handle( uint8_t b0, uint8_t b1, uint8_t b2 )
    {
        const uint8_t st = b0 & 0xF0;
        if( st == 0x90 && b2 ) noteOn( b1, b2 );
        else if( st == 0x80 || st == 0x90 ) noteOff( b1 );
        else if( st == 0xB0 && b1 == 64 )
        {
            sustain = b2 >= 64;
            if( !sustain )
                for( auto& v : voices ) if( v.sustained && !v.held ) v.releasing = true, v.sustained = false;
        }
        else if( st == 0xB0 && ( b1 == 123 || b1 == 120 ) ) for( auto& v : voices ) v.releasing = true;
    }

    void noteOn( int n, int vel )
    {
        const int played = n + 12 * (int)std::lround( get( kOctave ) );
        Voice* v = nullptr;
        for( auto& x : voices ) if( x.note < 0 ) { v = &x; break; }
        if( !v )
        {
            v = &voices[0];
            for( auto& x : voices ) if( x.env < v->env ) v = &x;
        }
        const float hz   = 440.f * std::pow( 2.f, ( played - 69 ) / 12.f );
        const float velN = vel / 127.f;
        const float tone = get( kTone ) / 100.f;
        const float dsec = 1.f + 9.f * get( kDecay ) / 100.f * std::pow( 2.f, ( 60 - played ) / 24.f );
        *v           = Voice{};
        v->note      = n;
        v->held      = true;
        v->inc       = hz / sr;
        v->amp       = 0.15f + 0.45f * velN * velN;
        v->env       = 1.f;
        v->menv      = ( 0.3f + 2.2f * tone ) * ( 0.4f + 0.6f * velN );
        v->decay     = std::exp( -1.f / ( dsec * sr ) );
        v->mdecay    = std::exp( -1.f / ( 0.25f * sr ) );
        v->rel       = std::exp( -1.f / ( 0.08f * sr ) );
    }

    void noteOff( int n )
    {
        for( auto& v : voices )
            if( v.note == n && v.held && !v.releasing )
            {
                v.held = false;
                if( sustain ) v.sustained = true;
                else v.releasing = true;
            }
    }

    Probe probe;
    Voice voices[16];
    bool  sustain = false;
    float sr      = 48000.f;
};

MPC_PLUGIN_ENTRY( OBNoteTest )
