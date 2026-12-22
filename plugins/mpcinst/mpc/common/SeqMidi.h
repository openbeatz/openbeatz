// OpenBeatz instruments for the stock MPC Sample: hearing the MIDI keyboard.
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// The MPC Sample loads plugins as effects and never gives an effect MIDI. But the stock app reads MIDI through the
// ALSA sequencer, which lets more than one program listen to the same port. So each instrument opens its own
// sequencer client (libasound, opened with dlopen: the stock app already has it loaded) and subscribes to every MIDI
// source except the MPC's own control surface: "External MIDI" (the 5-pin / TRS input) and "f_midi" (USB from a
// computer). Found with OB Note Test on firmware 1.4 (2026-12-22): the surface port refuses a second reader anyway,
// so the MPC's pads stay drums.
//
// A thread of its own reads the events and hands them to the audio thread through a lock-free queue. Nothing here
// touches Akai's code, only standard Linux ALSA, so it keeps working when the firmware changes.
#pragma once

#include <atomic>
#include <cstdint>
#include <cstring>
#include <dlfcn.h>
#include <string>
#include <thread>
#include <type_traits>
#include <unistd.h>
#include <vector>

namespace obinst
{
    struct Midi { uint8_t b0, b1, b2; };

    // single producer (the MIDI thread), single consumer (the audio thread)
    struct MidiQueue
    {
        static constexpr int N = 1024;
        Midi                  m[N];
        std::atomic<uint32_t> w{ 0 }, r{ 0 };
        void push( Midi x )
        {
            const uint32_t wi = w.load( std::memory_order_relaxed );
            if( wi - r.load( std::memory_order_acquire ) >= (uint32_t)N ) return;
            m[wi % N] = x;
            w.store( wi + 1, std::memory_order_release );
        }
        bool pop( Midi& x )
        {
            const uint32_t ri = r.load( std::memory_order_relaxed );
            if( ri == w.load( std::memory_order_acquire ) ) return false;
            x = m[ri % N];
            r.store( ri + 1, std::memory_order_release );
            return true;
        }
    };

    class SeqMidi
    {
    public:
        MidiQueue queue;

        SeqMidi( const char* clientName ) : name( clientName ) {}
        ~SeqMidi() { stop(); }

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
        bool listening() const { return state.load() == 1; }

    private:
        struct SeqEv // snd_seq_event_t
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

        template<class F> static bool sym( void* lib, F& fn, const char* n )
        {
            fn = reinterpret_cast<F>( dlsym( lib, n ) );
            return fn != nullptr;
        }

        void run()
        {
            void* lib = dlopen( "libasound.so.2", RTLD_NOW | RTLD_LOCAL );
            if( !lib ) { state = 2; return; }
            int ( *open )( void**, const char*, int, int ){};
            int ( *close )( void* ){};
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
            bool ok = sym( lib, open, "snd_seq_open" ) && sym( lib, close, "snd_seq_close" ) && sym( lib, setName, "snd_seq_set_client_name" )
                    && sym( lib, createPort, "snd_seq_create_simple_port" ) && sym( lib, connectFrom, "snd_seq_connect_from" )
                    && sym( lib, eventInput, "snd_seq_event_input" ) && sym( lib, clientId, "snd_seq_client_id" )
                    && sym( lib, ciSize, "snd_seq_client_info_sizeof" ) && sym( lib, piSize, "snd_seq_port_info_sizeof" )
                    && sym( lib, ciSetClient, "snd_seq_client_info_set_client" ) && sym( lib, queryNextClient, "snd_seq_query_next_client" )
                    && sym( lib, ciGetClient, "snd_seq_client_info_get_client" ) && sym( lib, ciGetName, "snd_seq_client_info_get_name" )
                    && sym( lib, piSetClient, "snd_seq_port_info_set_client" ) && sym( lib, piSetPort, "snd_seq_port_info_set_port" )
                    && sym( lib, queryNextPort, "snd_seq_query_next_port" ) && sym( lib, piGetCap, "snd_seq_port_info_get_capability" )
                    && sym( lib, piGetPort, "snd_seq_port_info_get_port" );
            void* seq = nullptr;
            if( !ok || open( &seq, "default", 2 /*input*/, 1 /*nonblock*/ ) < 0 ) { state = 2; dlclose( lib ); return; }
            setName( seq, name );
            const int port = createPort( seq, "in", ( 1u << 1 ) | ( 1u << 6 ) /*WRITE|SUBS_WRITE*/, ( 1u << 1 ) | ( 1u << 20 ) );
            std::vector<char> ci( ciSize() ), pi( piSize() );
            const int me = clientId( seq );
            ciSetClient( ci.data(), -1 );
            while( queryNextClient( seq, ci.data() ) >= 0 )
            {
                const int c = ciGetClient( ci.data() );
                if( c == me || c == 0 || !std::strcmp( ciGetName( ci.data() ), "Control Surface" ) ) continue;
                piSetClient( pi.data(), c );
                piSetPort( pi.data(), -1 );
                while( queryNextPort( seq, pi.data() ) >= 0 )
                {
                    const unsigned cap = piGetCap( pi.data() );
                    if( ( cap & 1u ) && ( cap & ( 1u << 5 ) ) ) connectFrom( seq, port, c, piGetPort( pi.data() ) ); // READ|SUBS_READ
                }
            }
            state = 1;
            while( running )
            {
                SeqEv* ev = nullptr;
                bool   any = false;
                while( eventInput( seq, &ev ) >= 0 && ev )
                {
                    any = true;
                    const uint8_t ch = ev->data.note.channel & 15;
                    switch( ev->type )
                    {
                        case 6: queue.push( { uint8_t( 0x90 | ch ), ev->data.note.note, ev->data.note.velocity } ); break;
                        case 7: queue.push( { uint8_t( 0x80 | ch ), ev->data.note.note, 0 } ); break;
                        case 10: queue.push( { uint8_t( 0xB0 | ch ), uint8_t( ev->data.ctrl.param & 127 ), uint8_t( ev->data.ctrl.value & 127 ) } ); break;
                        case 12: queue.push( { uint8_t( 0xD0 | ch ), uint8_t( ev->data.ctrl.value & 127 ), 0 } ); break; // channel pressure
                        case 13:
                        {
                            const int v = ev->data.ctrl.value + 8192;
                            queue.push( { uint8_t( 0xE0 | ch ), uint8_t( v & 127 ), uint8_t( ( v >> 7 ) & 127 ) } );
                            break;
                        }
                        default: break;
                    }
                    ev = nullptr;
                }
                if( !any ) usleep( 1000 );
            }
            close( seq );
            // libasound stays loaded: the stock app uses it anyway
        }

        const char*       name;
        std::atomic<bool> running{ false };
        std::atomic<int>  state{ 0 };
        std::thread       thread;
    };
} // namespace obinst
