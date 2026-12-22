// OpenBeatz screens on the stock MPC Sample: our own plugin screen over Akai's, and the controls handed back cleanly.
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// The MPC Sample gives plugins no screen. But a plugin runs inside the stock app, so it can watch two of the app's
// calls into Linux (found with OB Note Test on firmware 1.4, 2026-12-22, and SampleBoot's notes):
//   * ioctl() on the display (/dev/dri/card0): the app shows each new picture with a DRM page flip (legacy
//     DRM_IOCTL_MODE_PAGE_FLIP, 320x240 XRGB8888 dumb buffers, st7796s SPI panel).
//   * read() on the control surface's raw MIDI port (ALSA card "Surface"): buttons are channel-1 notes, K1-K3
//     CC 16-18, the wheel CC 100 (relative), pads channel 10.
// While our screen is open:
//   * the picture: we show our own two buffers (made with the same size and format). When the app flips one of
//     its buffers, we pass the flip on with our buffer instead, so its flip-done event still comes and it carries on
//     drawing into its own buffers, which we never touch. Closing flips the app's last buffer back: its picture
//     is exactly as it left it.
//   * the controls: K1-K3, the wheel and the buttons go to us instead of the app. SHIFT always goes to the app (so it
//     never thinks SHIFT is stuck), a release goes wherever its press went, and the pads, main volume and fader
//     always go to the app.
// Holding KNOB FX (0.6 s) opens the screen of the OB plugin playing most recently; KNOB FX closes it. A tap of KNOB FX
// and SHIFT + KNOB FX stay the app's own. A file "OB Screen off" at the top of the card turns all of this off.
//
// How the calls are watched: the app's (and libdrm's and libasound's) imported ioctl and read are pointed at ours, in
// their GOT tables, once an OB plugin really plays (never during the app's startup scan of the plugin folder), and put
// back when the last one unloads; our file then stays in memory. Safety: "OB Screen starting" on the card is removed
// after 20 s; if it is still there next time, the hooks are skipped once. A crash while hooked is noted in
// "OB Screen crash.txt" and then handled exactly as the app would have. Standard ELF and Linux only,
// no Akai code is touched or read; if anything looks unexpected (no page flips seen, atomic modesetting) the screen
// simply does not open. "OB Screen log.txt" on the card says what was found.
#pragma once

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <elf.h>
#include <fcntl.h>
#include <functional>
#include <link.h>
#include <mutex>
#include <string>
#include <signal.h>
#include <sys/ioctl.h>
#include <ucontext.h>
#include <sys/mman.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace obscreen
{
    using Clock = std::chrono::steady_clock;
#if defined( __aarch64__ )
    constexpr unsigned kJumpSlot = R_AARCH64_JUMP_SLOT, kGlobDat = R_AARCH64_GLOB_DAT;
#elif defined( __x86_64__ )
    constexpr unsigned kJumpSlot = R_X86_64_JUMP_SLOT, kGlobDat = R_X86_64_GLOB_DAT; // the desktop test host
#else
    constexpr unsigned kJumpSlot = ~0u, kGlobDat = ~0u; // 32-bit MPCs: no screen (they have plugin screens of their own)
#ifndef OBSCREEN_OFF
#define OBSCREEN_OFF 1
#endif
#endif

    // ------------------------------------------------------------------ what a plugin gives the screen
    struct Canvas
    {
        uint32_t* px = nullptr;
        int       w = 0, h = 0, stride = 0; // stride in pixels
        void fill( int x, int y, int ww, int hh, uint32_t c )
        {
            const int x0 = std::max( 0, x ), y0 = std::max( 0, y ), x1 = std::min( w, x + ww ), y1 = std::min( h, y + hh );
            for( int j = y0; j < y1; ++j ) std::fill( px + j * stride + x0, px + j * stride + x1, c );
        }
        void blend( int x, int y, uint32_t c, int a ) // a 0..255
        {
            if( x < 0 || y < 0 || x >= w || y >= h || a <= 0 ) return;
            uint32_t& d = px[y * stride + x];
            auto mix = [&]( int s ) { return ( ( ( c >> s ) & 255 ) * a + ( ( d >> s ) & 255 ) * ( 255 - a ) ) / 255; };
            d = 0xff000000u | ( mix( 16 ) << 16 ) | ( mix( 8 ) << 8 ) | mix( 0 );
        }
    };

    enum class Input { Knob, Wheel, Button };
    struct Client
    {
        virtual ~Client() = default;
        virtual void screenDraw( Canvas& c ) = 0;
        // Knob: index 0-2 (K1-K3), value 0-127. Wheel: value = steps (+ right). Button: index = surface note, value 1/0.
        virtual void screenInput( Input kind, int index, int value ) = 0;
        virtual void screenOpened( bool open ) { (void)open; }
    };

    // ------------------------------------------------------------------ the manager (one per process)
    class Screen
    {
    public:
        static Screen& get()
        {
            static Screen* s = new Screen; // never destroyed: no destructor may run after the plugin file is unloaded
            return *s;
        }

        // every OB plugin instance: attach on construction, detach in its destructor
        void attach( Client* c )
        {
            std::lock_guard<std::mutex> g( clientsLock );
            clients.push_back( c );
            if( clients.size() == 1 ) install();
        }
        void detach( Client* c )
        {
            {
                std::lock_guard<std::mutex> g( clientsLock );
                if( active.load() == c ) closeScreen();
                clients.erase( std::remove( clients.begin(), clients.end(), c ), clients.end() );
                if( playing.load() == c ) playing = nullptr;
                if( !clients.empty() ) return;
            }
            uninstall();
        }
        // the plugin's audio callback says it is the one in use
        void playingNow( Client* c ) { playing.store( c, std::memory_order_relaxed ); }
        // the plugin's picture changed
        void redraw() { dirty = true; }
        bool isOpen( const Client* c ) const { return active.load() == c; }

        // ---- the hooks (called from the app's threads) ----
        static int hookIoctl( int fd, unsigned long req, void* arg ) { return get().onIoctl( fd, req, arg ); }
        static ssize_t hookRead( int fd, void* buf, size_t n ) { return get().onRead( fd, buf, n ); }
        // the "checked" read a program built with _FORTIFY_SOURCE calls instead of read
        static ssize_t hookReadChk( int fd, void* buf, size_t n, size_t room ) { return get().onRead( fd, buf, n < room ? n : room ); }

    private:
        Screen() = default;
        ~Screen() = default; // never destroyed while hooked: uninstall() runs from the last plugin's destructor

        using IoctlFn = int ( * )( int, unsigned long, void* );
        using ReadFn  = ssize_t ( * )( int, void*, size_t );
        struct Slot { void** at; void* old; int prot; };

        // ------------------------------------------------ GOT hooking
        static int protOf( uintptr_t a )
        {
            int prot = PROT_READ;
            if( FILE* f = std::fopen( "/proc/self/maps", "r" ) )
            {
                char line[512];
                while( std::fgets( line, sizeof line, f ) )
                {
                    unsigned long lo, hi;
                    char          perm[8] = {};
                    if( std::sscanf( line, "%lx-%lx %7s", &lo, &hi, perm ) == 3 && a >= lo && a < hi )
                    {
                        prot = ( perm[0] == 'r' ? PROT_READ : 0 ) | ( perm[1] == 'w' ? PROT_WRITE : 0 ) | ( perm[2] == 'x' ? PROT_EXEC : 0 );
                        break;
                    }
                }
                std::fclose( f );
            }
            return prot;
        }

        struct Found { void** at; void* to; std::string module, sym; };
        struct Scan { Screen* s; uintptr_t self; std::vector<Found> found; };
        static int scanModule( dl_phdr_info* info, size_t, void* data )
        {
            auto*       sc   = static_cast<Scan*>( data );
            const char* name = info->dlpi_name ? info->dlpi_name : "";
            if( info->dlpi_addr == sc->self ) return 0;                                       // our own plugin
            // only where the app talks to the display and the control surface: the app itself, libdrm, libasound
            if( *name && !std::strstr( name, "/libdrm.so" ) && !std::strstr( name, "/libasound.so" ) && !getenv( "OB_SCREEN_TEST_SURFACE" ) ) return 0;
            const ElfW( Dyn )* dyn = nullptr;
            for( int i = 0; i < info->dlpi_phnum; ++i )
                if( info->dlpi_phdr[i].p_type == PT_DYNAMIC ) dyn = (const ElfW( Dyn )*)( info->dlpi_addr + info->dlpi_phdr[i].p_vaddr );
            if( !dyn ) return 0;
            uintptr_t symtab = 0, strtab = 0, jmprel = 0, rela = 0;
            size_t    pltsz = 0, relasz = 0;
            for( const ElfW( Dyn )* d = dyn; d->d_tag != DT_NULL; ++d )
                switch( d->d_tag )
                {
                    case DT_SYMTAB: symtab = d->d_un.d_ptr; break;
                    case DT_STRTAB: strtab = d->d_un.d_ptr; break;
                    case DT_JMPREL: jmprel = d->d_un.d_ptr; break;
                    case DT_PLTRELSZ: pltsz = d->d_un.d_val; break;
                    case DT_RELA: rela = d->d_un.d_ptr; break;
                    case DT_RELASZ: relasz = d->d_un.d_val; break;
                    default: break;
                }
            auto fix = [&]( uintptr_t p ) { return p && p < info->dlpi_addr ? p + info->dlpi_addr : p; };
            symtab = fix( symtab ), strtab = fix( strtab ), jmprel = fix( jmprel ), rela = fix( rela );
            if( !symtab || !strtab ) return 0;
            auto walk = [&]( uintptr_t table, size_t bytes ) {
                if( !table ) return;
                for( size_t k = 0; k < bytes / sizeof( ElfW( Rela ) ); ++k )
                {
                    const ElfW( Rela )& r = ( (const ElfW( Rela )*)table )[k];
                    const auto type = (unsigned)ELF64_R_TYPE( r.r_info );
                    if( type != kJumpSlot && type != kGlobDat ) continue;
                    const ElfW( Sym )& sym = ( (const ElfW( Sym )*)symtab )[ELF64_R_SYM( r.r_info )];
                    const char* sn = (const char*)( strtab + sym.st_name );
                    void*       to = !std::strcmp( sn, "ioctl" ) ? (void*)&Screen::hookIoctl : !std::strcmp( sn, "read" ) ? (void*)&Screen::hookRead
                                        : !std::strcmp( sn, "__read_chk" ) ? (void*)&Screen::hookReadChk : nullptr;
                    if( !to ) continue;
                    // patched after the walk: dladdr() inside dl_iterate_phdr's callback would deadlock the loader
                    sc->found.push_back( { (void**)( info->dlpi_addr + r.r_offset ), to, name, sn } );
                }
            };
            walk( jmprel, pltsz );
            walk( rela, relasz );
            return 0;
        }

        void patch( void** at, void* to, const char* module, const char* sym )
        {
            for( auto& s : slots ) if( s.at == at ) return;
            const int prot = protOf( (uintptr_t)at );
            const uintptr_t page = (uintptr_t)at & ~(uintptr_t)( getpagesize() - 1 );
            if( !( prot & PROT_WRITE ) && mprotect( (void*)page, getpagesize(), prot | PROT_WRITE ) != 0 ) { addLog( "  cannot write GOT of " + std::string( module ) + "\n" ); return; }
            void* old = __atomic_load_n( at, __ATOMIC_ACQUIRE );
            Dl_info di{};
            // another OB plugin (a different file) watches these calls already: leave it to that one, or unloading
            // either plugin could leave the app calling code that is gone
            if( old && dladdr( old, &di ) && di.dli_fname && std::strstr( di.dli_fname, "VST2 Plugins/OpenBeatz" ) )
            {
                if( !( prot & PROT_WRITE ) ) mprotect( (void*)page, getpagesize(), prot );
                addLog( std::string( "  left to another OB plugin: " ) + sym + "\n" );
                return;
            }
            // keep a hook someone else (SampQOL) put there before us: call it, not libc
            if( old && dladdr( old, &di ) && di.dli_fname && !std::strstr( di.dli_fname, "/libc.so" ) && di.dli_sname && !std::strcmp( di.dli_sname, sym ) )
            {
                if( to == (void*)&Screen::hookIoctl ) realIoctl = (IoctlFn)old;
                else if( to == (void*)&Screen::hookRead ) realRead = (ReadFn)old;
                addLog( std::string( "  chained to " ) + sym + " in " + di.dli_fname + "\n" );
            }
            __atomic_store_n( at, to, __ATOMIC_RELEASE );
            if( !( prot & PROT_WRITE ) ) mprotect( (void*)page, getpagesize(), prot );
            slots.push_back( { at, old, prot } );
            addLog( std::string( "  hooked " ) + sym + " in " + ( *module ? module : "(the app)" ) + "\n" );
        }

        // The first OB plugin loads: only our own thread starts. Nothing of the app's is touched until a plugin
        // really plays audio (the app's startup scan of the plugin folder never does), see loop().
        void install()
        {
#ifdef OBSCREEN_OFF
            return;
#endif
            realIoctl = (IoctlFn)dlsym( RTLD_DEFAULT, "ioctl" );
            realRead  = (ReadFn)dlsym( RTLD_DEFAULT, "read" );
            if( !realIoctl || !realRead ) { addLog( "no ioctl/read in libc?\n" ); return; }
            running = true;
            thread  = std::thread( [this] { loop(); } );
        }

        // from our thread, once a plugin plays
        void hookUp()
        {
            hookTried = true;
            const std::string root = cardRoot();
            // screens are a test for now: only with a file "OB Screen on" at the top of the card
            if( access( ( root + "/OB Screen on" ).c_str(), F_OK ) != 0 || access( ( root + "/OB Screen off" ).c_str(), F_OK ) == 0 )
            {
                addLog( "screens off (put an empty file \"OB Screen on\" at the top of the card to test them)\n" );
                writeLog();
                return;
            }
            // the last time the hooks went in, the app did not live 20 s: skip this once (and try again next time)
            const std::string mark = root + "/OB Screen starting";
            if( access( mark.c_str(), F_OK ) == 0 )
            {
                unlink( mark.c_str() );
                addLog( "the app stopped soon after the screen hooks went in last time: skipped once. Remove the plugin or add \"OB Screen off\" if this repeats.\n" );
                writeLog();
                return;
            }
            if( FILE* f = std::fopen( mark.c_str(), "w" ) ) { std::fputs( "OB screen hooks going in\n", f ); std::fflush( f ); fsync( fileno( f ) ); std::fclose( f ); }
            markAt = Clock::now();
            // our code stays in memory for good from now on: an app thread may sit inside our hook (a blocking read)
            // whenever the plugin is unloaded
            Dl_info me{};
            dladdr( (void*)&Screen::get, &me );
            if( me.dli_fname ) dlopen( me.dli_fname, RTLD_NOW | RTLD_NOLOAD | RTLD_NODELETE );
            findSurface();
            Scan sc{ this, (uintptr_t)me.dli_fbase, {} };
            addLog( "install:\n" );
            dl_iterate_phdr( &Screen::scanModule, &sc );
            for( auto& f : sc.found ) patch( f.at, f.to, f.module.c_str(), f.sym.c_str() );
            hooked = !slots.empty();
            crashWatch( true );
            writeLog();
        }

        void uninstall()
        {
            running = false;
            if( thread.joinable() ) thread.join();
            unhook();
        }

        void unhook()
        {
            for( auto& s : slots )
            {
                const uintptr_t page = (uintptr_t)s.at & ~(uintptr_t)( getpagesize() - 1 );
                if( !( s.prot & PROT_WRITE ) ) mprotect( (void*)page, getpagesize(), s.prot | PROT_WRITE );
                void* now = __atomic_load_n( s.at, __ATOMIC_ACQUIRE );
                if( now == (void*)&Screen::hookIoctl || now == (void*)&Screen::hookRead || now == (void*)&Screen::hookReadChk ) __atomic_store_n( s.at, s.old, __ATOMIC_RELEASE );
                if( !( s.prot & PROT_WRITE ) ) mprotect( (void*)page, getpagesize(), s.prot );
            }
            const bool was = hooked;
            slots.clear();
            hooked = false;
            crashWatch( false );
            for( int i = 0; i < 2000 && inFlight.load() > 0; ++i ) usleep( 1000 );
            freeBuffers();
            if( was ) writeLog();
        }

        // ---- if the app crashes while we are hooked in, say where (the log on the card), then let it crash as before
        static constexpr int kSigs[5] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT };
        struct sigaction oldAct[5]{};
        bool             watching = false;
        int              crashFd  = -1;
        uintptr_t        selfLo = 0, selfHi = 0;

        void crashWatch( bool on )
        {
            if( on && !watching )
            {
                const std::string p = cardRoot() + "/OB Screen crash.txt";
                crashFd = open( p.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644 );
                selfRange();
                for( int i = 0; i < 5; ++i )
                {
                    struct sigaction a{};
                    a.sa_sigaction = &Screen::onCrash;
                    a.sa_flags     = SA_SIGINFO | SA_ONSTACK;
                    sigemptyset( &a.sa_mask );
                    sigaction( kSigs[i], &a, &oldAct[i] );
                }
                watching = true;
            }
            else if( !on && watching )
            {
                for( int i = 0; i < 5; ++i )
                {
                    struct sigaction now{};
                    sigaction( kSigs[i], nullptr, &now );
                    if( ( now.sa_flags & SA_SIGINFO ) && now.sa_sigaction == &Screen::onCrash ) sigaction( kSigs[i], &oldAct[i], nullptr );
                }
                watching = false;
            }
        }

        static int selfPhdr( dl_phdr_info* info, size_t, void* data )
        {
            auto* s = static_cast<Screen*>( data );
            Dl_info me{};
            if( !dladdr( (void*)&Screen::get, &me ) || info->dlpi_addr != (uintptr_t)me.dli_fbase ) return 0;
            for( int i = 0; i < info->dlpi_phnum; ++i )
                if( info->dlpi_phdr[i].p_type == PT_LOAD )
                {
                    const uintptr_t lo = info->dlpi_addr + info->dlpi_phdr[i].p_vaddr, hi = lo + info->dlpi_phdr[i].p_memsz;
                    if( !s->selfLo || lo < s->selfLo ) s->selfLo = lo;
                    if( hi > s->selfHi ) s->selfHi = hi;
                }
            return 1;
        }
        void selfRange() { selfLo = selfHi = 0; dl_iterate_phdr( &Screen::selfPhdr, this ); }

        static void putHex( char*& o, const char* label, uint64_t v )
        {
            while( *label ) *o++ = *label++;
            *o++ = '0', *o++ = 'x';
            for( int i = 15; i >= 0; --i ) *o++ = "0123456789abcdef"[( v >> ( i * 4 ) ) & 15];
        }

        static void onCrash( int sig, siginfo_t* si, void* uc )
        {
            Screen& s = get();
            uint64_t pc = 0, lr = 0;
#if defined( __aarch64__ )
            pc = ( (ucontext_t*)uc )->uc_mcontext.pc, lr = ( (ucontext_t*)uc )->uc_mcontext.regs[30];
#elif defined( __x86_64__ )
            pc = (uint64_t)( (ucontext_t*)uc )->uc_mcontext.gregs[REG_RIP];
#endif
            char  b[400];
            char* o = b;
            putHex( o, "CRASH signal ", (uint64_t)sig );
            putHex( o, " addr ", (uint64_t)(uintptr_t)( si ? si->si_addr : nullptr ) );
            putHex( o, " pc ", pc );
            putHex( o, " lr ", lr );
            putHex( o, " ob ", s.selfLo );
            putHex( o, "-", s.selfHi );
            putHex( o, " pc-in-ob ", pc >= s.selfLo && pc < s.selfHi ? pc - s.selfLo : ~0ull );
            putHex( o, " lr-in-ob ", lr >= s.selfLo && lr < s.selfHi ? lr - s.selfLo : ~0ull );
            putHex( o, " atomics ", (uint64_t)s.seenAtomic.load() );
            putHex( o, " step ", (uint64_t)s.step.load() );
            *o++ = '\n';
            if( s.crashFd >= 0 ) { (void)!write( s.crashFd, b, (size_t)( o - b ) ); fsync( s.crashFd ); }
            // hand the signal on as if we were never here
            for( int i = 0; i < 5; ++i )
                if( kSigs[i] == sig ) sigaction( sig, &s.oldAct[i], nullptr );
        }

        void findSurface()
        {
            if( const char* t = getenv( "OB_SCREEN_TEST_SURFACE" ) ) { surfacePath = t; addLog( "surface port (test): " + surfacePath + "\n" ); return; }
            if( FILE* f = std::fopen( "/proc/asound/cards", "r" ) )
            {
                char line[256];
                while( std::fgets( line, sizeof line, f ) )
                {
                    int  n = -1;
                    char id[64] = {};
                    if( std::sscanf( line, " %d [%63[^] ]", &n, id ) == 2 && !std::strcmp( id, "Surface" ) )
                        surfacePath = "/dev/snd/midiC" + std::to_string( n ) + "D0";
                }
                std::fclose( f );
            }
            addLog( "surface port: " + ( surfacePath.empty() ? std::string( "NOT FOUND" ) : surfacePath ) + "\n" );
        }

        bool isSurface( int fd )
        {
            if( fd < 0 || fd >= 1024 || surfacePath.empty() ) return false;
            int k = fdKind[fd].load( std::memory_order_relaxed );
            if( k == 0 )
            {
                char b[128];
                const ssize_t n = readlink( ( "/proc/self/fd/" + std::to_string( fd ) ).c_str(), b, sizeof b - 1 );
                k = n > 0 && std::string( b, (size_t)n ) == surfacePath ? 1 : 2;
                fdKind[fd].store( k, std::memory_order_relaxed );
            }
            return k == 1;
        }

        // ------------------------------------------------ the display
        struct InFlight { std::atomic<int>& n; InFlight( std::atomic<int>& x ) : n( x ) { ++n; } ~InFlight() { --n; } };

        int onIoctl( int fd, unsigned long req, void* arg )
        {
            InFlight f( inFlight );
            if( _IOC_TYPE( req ) != DRM_IOCTL_BASE ) return realIoctl( fd, req, arg );
            if( req == DRM_IOCTL_MODE_ATOMIC ) { step = 1; const int r = onAtomic( fd, req, static_cast<drm_mode_atomic*>( arg ) ); step = 0; return r; }
            if( req == DRM_IOCTL_MODE_DIRTYFB ) ++seenDirty;
            if( req != DRM_IOCTL_MODE_PAGE_FLIP && req != DRM_IOCTL_MODE_SETCRTC ) return realIoctl( fd, req, arg );

            std::lock_guard<std::mutex> g( flipLock );
            uint32_t* fbField = nullptr;
            if( req == DRM_IOCTL_MODE_PAGE_FLIP )
            {
                auto* p = static_cast<drm_mode_crtc_page_flip*>( arg );
                ++seenFlips;
                drmFd = fd, crtc = p->crtc_id, appFb = p->fb_id;
                fbField = &p->fb_id;
            }
            else
            {
                auto* c = static_cast<drm_mode_crtc*>( arg );
                ++seenSetCrtc;
                if( !c->fb_id ) return realIoctl( fd, req, arg );
                drmFd = fd, crtc = c->crtc_id, appFb = c->fb_id;
                fbField = &c->fb_id;
            }
            const bool     wantsEvent = req == DRM_IOCTL_MODE_PAGE_FLIP && ( static_cast<drm_mode_crtc_page_flip*>( arg )->flags & DRM_MODE_PAGE_FLIP_EVENT );
            const uint32_t mine = shownFb.load();
            if( !mine )
            {
                const int r = realIoctl( fd, req, arg );
                lastAppFlip = Clock::now();
                if( r == 0 && wantsEvent ) appFlipPending = true;
                return r;
            }
            // ours is showing: the app's flip shows ours instead (it still gets its flip-done event)
            waitAfter( lastOurFlip, 60 );
            const uint32_t theirs = *fbField;
            *fbField = mine;
            int r = realIoctl( fd, req, arg );
            for( int i = 0; r < 0 && errno == EBUSY && i < 40; ++i ) { usleep( 5000 ); r = realIoctl( fd, req, arg ); }
            if( r < 0 )
            {
                // never leave the app with a failed flip: give up our screen and let its own picture through
                *fbField = theirs;
                shownFb  = 0;
                command  = 2;
                ++appFlipErrors;
                r = realIoctl( fd, req, arg );
                for( int i = 0; r < 0 && errno == EBUSY && i < 40; ++i ) { usleep( 5000 ); r = realIoctl( fd, req, arg ); }
            }
            *fbField = theirs; // the caller's struct as it was
            lastAppFlip = Clock::now();
            if( r == 0 && wantsEvent ) appFlipPending = true;
            return r;
        }

        // property ids are the same for the whole device: learn each one's name once
        std::string propName( int fd, uint32_t id )
        {
            for( auto& p : propNames ) if( p.first == id ) return p.second;
            drm_mode_get_property gp{};
            gp.prop_id = id;
            std::string n = realIoctl( fd, DRM_IOCTL_MODE_GETPROPERTY, &gp ) == 0 ? std::string( gp.name, strnlen( gp.name, sizeof gp.name ) ) : std::string( "?" );
            if( propNames.size() < 256 ) propNames.emplace_back( id, n );
            return n;
        }

        // The stock app shows its pictures with atomic commits: its plane's FB_ID is the picture.
        int onAtomic( int fd, unsigned long req, drm_mode_atomic* a )
        {
            ++seenAtomic;
            if( a->flags & DRM_MODE_ATOMIC_TEST_ONLY ) return realIoctl( fd, req, a );
            std::lock_guard<std::mutex> g( flipLock );
            auto* objs   = reinterpret_cast<uint32_t*>( (uintptr_t)a->objs_ptr );
            auto* counts = reinterpret_cast<uint32_t*>( (uintptr_t)a->count_props_ptr );
            auto* props  = reinterpret_cast<uint32_t*>( (uintptr_t)a->props_ptr );
            auto* vals   = reinterpret_cast<uint64_t*>( (uintptr_t)a->prop_values_ptr );
            uint64_t* fbVal = nullptr, *damageVal = nullptr;
            if( objs && counts && props && vals )
                for( uint32_t o = 0, at = 0; o < a->count_objs && o < 64; at += counts[o], ++o )
                    for( uint32_t k = 0; k < counts[o] && k < 64; ++k )
                    {
                        const std::string n = propName( fd, props[at + k] );
                        if( n == "FB_ID" && vals[at + k] && !fbVal ) fbVal = &vals[at + k], plane = objs[o], fbProp = props[at + k];
                        else if( n == "CRTC_ID" && vals[at + k] ) crtc = (uint32_t)vals[at + k];
                        else if( n == "FB_DAMAGE_CLIPS" ) damageVal = &vals[at + k];
                    }
            if( !fbVal ) return realIoctl( fd, req, a );
            ++seenFlips;
            usesAtomic = true;
            drmFd = fd, appFb = (uint32_t)*fbVal;
            const bool     wantsEvent = a->flags & DRM_MODE_PAGE_FLIP_EVENT;
            const uint32_t mine       = shownFb.load();
            if( !mine )
            {
                const int r = realIoctl( fd, req, a );
                lastAppFlip = Clock::now();
                if( r == 0 && wantsEvent ) appFlipPending = true;
                return r;
            }
            // ours is showing: the app's commit shows ours instead, whole (its damage area is for its own picture)
            waitAfter( lastOurFlip, 60 );
            const uint64_t theirs = *fbVal, theirDamage = damageVal ? *damageVal : 0;
            *fbVal = mine;
            if( damageVal ) *damageVal = 0;
            int r = realIoctl( fd, req, a );
            for( int i = 0; r < 0 && errno == EBUSY && i < 40; ++i ) { usleep( 5000 ); r = realIoctl( fd, req, a ); }
            *fbVal = theirs;
            if( damageVal ) *damageVal = theirDamage;
            if( r < 0 )
            {
                shownFb = 0, command = 2;
                ++appFlipErrors;
                r = realIoctl( fd, req, a );
                for( int i = 0; r < 0 && errno == EBUSY && i < 40; ++i ) { usleep( 5000 ); r = realIoctl( fd, req, a ); }
            }
            lastAppFlip = Clock::now();
            if( r == 0 && wantsEvent ) appFlipPending = true;
            return r;
        }

        static void waitAfter( Clock::time_point t, int ms )
        {
            const auto gap = std::chrono::milliseconds( ms ); // the SPI panel takes ~40 ms to take a whole picture
            const auto now = Clock::now();
            if( now - t < gap ) std::this_thread::sleep_for( gap - ( now - t ) );
        }

        struct Buf { uint32_t handle = 0, fb = 0, pitch = 0; uint64_t size = 0; void* map = nullptr; };

        bool makeBuffers()
        {
            if( bufs[0].fb ) return true;
            drm_mode_fb_cmd info{};
            info.fb_id = appFb;
            if( realIoctl( drmFd, DRM_IOCTL_MODE_GETFB, &info ) < 0 ) { addLog( "GETFB failed " + std::string( strerror( errno ) ) + "\n" ); return false; }
            W = (int)info.width, H = (int)info.height;
            char b[128];
            std::snprintf( b, sizeof b, "app picture: %ux%u pitch %u bpp %u depth %u\n", info.width, info.height, info.pitch, info.bpp, info.depth );
            addLog( b );
            if( info.bpp != 32 ) { addLog( "not 32-bit: screen not opened\n" ); return false; }
            for( auto& x : bufs )
            {
                drm_mode_create_dumb cd{};
                cd.width = info.width, cd.height = info.height, cd.bpp = 32;
                if( realIoctl( drmFd, DRM_IOCTL_MODE_CREATE_DUMB, &cd ) < 0 ) { addLog( "CREATE_DUMB failed\n" ); freeBuffers(); return false; }
                x.handle = cd.handle, x.pitch = cd.pitch, x.size = cd.size;
                drm_mode_fb_cmd fc{};
                fc.width = info.width, fc.height = info.height, fc.pitch = cd.pitch, fc.bpp = 32, fc.depth = info.depth ? info.depth : 24, fc.handle = cd.handle;
                if( realIoctl( drmFd, DRM_IOCTL_MODE_ADDFB, &fc ) < 0 ) { addLog( "ADDFB failed\n" ); freeBuffers(); return false; }
                x.fb = fc.fb_id;
                drm_mode_map_dumb md{};
                md.handle = cd.handle;
                if( realIoctl( drmFd, DRM_IOCTL_MODE_MAP_DUMB, &md ) < 0 ) { addLog( "MAP_DUMB failed\n" ); freeBuffers(); return false; }
                x.map = mmap( nullptr, cd.size, PROT_READ | PROT_WRITE, MAP_SHARED, drmFd, (off_t)md.offset );
                if( x.map == MAP_FAILED ) { x.map = nullptr; addLog( "mmap failed\n" ); freeBuffers(); return false; }
            }
            addLog( "our two pictures made\n" );
            return true;
        }

        void freeBuffers()
        {
            for( auto& x : bufs )
            {
                if( x.map ) munmap( x.map, x.size );
                if( x.fb ) { uint32_t id = x.fb; realIoctl( drmFd, DRM_IOCTL_MODE_RMFB, &id ); }
                if( x.handle ) { drm_mode_destroy_dumb dd{}; dd.handle = x.handle; realIoctl( drmFd, DRM_IOCTL_MODE_DESTROY_DUMB, &dd ); }
                x = Buf{};
            }
        }

        // our own flip (no event: the app's event handler must only ever see its own)
        bool flipTo( uint32_t fb )
        {
            // the app's own flip must be over first (it reads its flip-done event), and some time after it
            for( int i = 0; i < 200 && appFlipPending.load(); ++i ) usleep( 1000 );
            std::lock_guard<std::mutex> g( flipLock );
            waitAfter( lastAppFlip, 5 );
            int r;
            if( usesAtomic )
            {
                // one plane, one property: the picture. No event, so the app never sees a flip-done that isn't its own.
                uint32_t       obj = plane, count = 1, prop = fbProp;
                uint64_t       val = fb;
                drm_mode_atomic a{};
                a.flags = DRM_MODE_ATOMIC_NONBLOCK, a.count_objs = 1;
                a.objs_ptr = (uintptr_t)&obj, a.count_props_ptr = (uintptr_t)&count, a.props_ptr = (uintptr_t)&prop, a.prop_values_ptr = (uintptr_t)&val;
                r = realIoctl( drmFd, DRM_IOCTL_MODE_ATOMIC, &a );
                for( int i = 0; r < 0 && errno == EBUSY && i < 40; ++i ) { usleep( 5000 ); r = realIoctl( drmFd, DRM_IOCTL_MODE_ATOMIC, &a ); }
            }
            else
            {
                drm_mode_crtc_page_flip p{};
                p.crtc_id = crtc, p.fb_id = fb;
                r = realIoctl( drmFd, DRM_IOCTL_MODE_PAGE_FLIP, &p );
                for( int i = 0; r < 0 && errno == EBUSY && i < 40; ++i ) { usleep( 5000 ); r = realIoctl( drmFd, DRM_IOCTL_MODE_PAGE_FLIP, &p ); }
            }
            if( r < 0 ) { addLog( "our flip failed: " + std::string( strerror( errno ) ) + "\n" ); return false; }
            lastOurFlip = Clock::now();
            return true;
        }

        // ------------------------------------------------ open / close / draw (our thread)
        void openScreen( Client* c )
        {
            if( !c || seenFlips.load() == 0 || drmFd < 0 || ( usesAtomic && ( !plane || !fbProp ) ) )
            {
                char b[160];
                std::snprintf( b, sizeof b, "not opened: client %d, flips %d, atomic %d\n", c ? 1 : 0, seenFlips.load(), seenAtomic.load() );
                addLog( b );
                return;
            }
            if( !makeBuffers() ) return;
            active = c;
            c->screenOpened( true );
            dirty = true;
            wantOpen = true;
        }

        void closeScreen()
        {
            Client* c = active.exchange( nullptr );
            if( !c ) return;
            wantOpen = false;
            c->screenOpened( false );
            if( shownFb.load() )
            {
                shownFb = 0;           // from now on the app's flips go through as they are
                if( appFb ) flipTo( appFb ); // and its last picture comes back now
            }
        }

        void loop()
        {
            int back = 0;
            auto lastLog = Clock::now();
            const auto started = Clock::now();
            while( running )
            {
                if( !hookTried && playing.load() ) hookUp();
                if( hooked && markAt != Clock::time_point{} && Clock::now() - markAt > std::chrono::seconds( 20 ) )
                {
                    unlink( ( cardRoot() + "/OB Screen starting" ).c_str() );
                    markAt = Clock::time_point{};
                    addLog( "20 s fine with the hooks in\n" );
                    writeLog();
                }
                const int cmd = command.exchange( 0 );
                if( cmd == 1 ) { { std::lock_guard<std::mutex> g( clientsLock ); openScreen( playing.load() ); } writeLog(); }
                if( cmd == 2 ) { { std::lock_guard<std::mutex> g( clientsLock ); closeScreen(); } writeLog(); }
                checkHold();
                bool drawn = false;
                {
                    std::lock_guard<std::mutex> cl( clientsLock ); // the client stays while it draws
                    Client* c = active.load();
                    if( c && wantOpen && dirty.exchange( false ) )
                    {
                        Buf&   b = bufs[back];
                        Canvas cv;
                        cv.px = (uint32_t*)b.map, cv.w = W, cv.h = H, cv.stride = (int)( b.pitch / 4 );
                        c->screenDraw( cv );
                        drawn = true;
                    }
                }
                if( drawn ) // the flip outside the lock: nothing the app's threads wait for is held meanwhile
                {
                    if( flipTo( bufs[back].fb ) ) { shownFb = bufs[back].fb; back ^= 1; }
                    else { addLog( "closing: flip failed\n" ); std::lock_guard<std::mutex> cl( clientsLock ); closeScreen(); writeLog(); }
                }
                if( hooked && Clock::now() - lastLog > std::chrono::seconds( Clock::now() - started < std::chrono::minutes( 1 ) ? 1 : 5 ) && Clock::now() - started < std::chrono::minutes( 5 ) ) { writeLog(); lastLog = Clock::now(); }
                usleep( 15000 ); // ~60 pictures a second at most
            }
            if( active.load() ) closeScreen();
        }

        // ------------------------------------------------ the surface
        // The app must never see anything it would not get from the port itself: the same bytes, minus whole
        // messages that are ours, and never an error it would not get. (1.0 returned EAGAIN when a read held only part
        // of a message or only our messages; the app reads the port in blocking mode and lost its controls.)
        //
        // Sorts one whole MIDI message; what the app gets goes into emit (nothing, the message, or more).
        // KNOB FX: a tap is the app's (passed on when it is let go, press and release together); held for 0.6 s it
        // opens our screen; with SHIFT it is always the app's (its FX Select shortcut). While our screen is open,
        // KNOB FX closes it.
        template<class Emit> void route( const uint8_t* m, int len, Emit&& emit )
        {
            const uint8_t st = m[0] & 0xF0, ch = m[0] & 15;
            auto pass = [&] { for( int k = 0; k < len; ++k ) emit( m[k] ); };
            if( ch != 0 || len < 3 ) return pass(); // pads (channel 10) and anything else: the app's
            const bool open = active.load() != nullptr;
            if( st == 0x90 || st == 0x80 )
            {
                const int  note = m[1];
                const bool down = st == 0x90 && m[2];
                if( note == 49 ) { shiftDown = down; return pass(); } // SHIFT: always the app's
                if( note == 0 )
                {
                    if( down )
                    {
                        if( open ) { ownPress[0] = true; command = 2; return; }      // close
                        if( shiftDown ) return pass();                              // the app's shortcut
                        knobFxHeld = true, knobFxOpened = false;                    // tap or hold? decided later
                        knobFxDownAt.store( Clock::now().time_since_epoch().count() );
                        return;
                    }
                    if( knobFxHeld.exchange( false ) )
                    {
                        if( knobFxOpened ) return;                                  // it opened our screen
                        const uint8_t press[3] = { 0x90, 0, 127 };                  // a tap: the app gets both now
                        for( uint8_t x : press ) emit( x );
                        return pass();
                    }
                    if( ownPress[0] ) { ownPress[0] = false; return; }
                    return pass();
                }
                if( !down ) { const bool ours = ownPress[note]; ownPress[note] = false; if( !ours ) pass(); return; }
                if( !open ) return pass();
                ownPress[note] = true;
                toClient( Input::Button, note, 1 );
                return;
            }
            if( st == 0xB0 && open )
            {
                if( m[1] >= 16 && m[1] <= 18 ) return toClient( Input::Knob, m[1] - 16, m[2] );
                if( m[1] == 100 ) return toClient( Input::Wheel, 0, m[2] < 64 ? m[2] : m[2] - 128 );
            }
            pass();
        }

        // never blocks the app's thread: if the screen is busy, the input is dropped
        void toClient( Input kind, int index, int value )
        {
            std::unique_lock<std::mutex> g( clientsLock, std::try_to_lock );
            if( !g.owns_lock() ) return;
            if( Client* c = active.load() ) c->screenInput( kind, index, value );
        }

        ssize_t onRead( int fd, void* buf, size_t n )
        {
            InFlight f( inFlight );
            if( fd >= 0 && fd == drmFd )
            {
                // the app reading its display events: a flip-done means its flip is over
                step = 2;
                const ssize_t r = realRead( fd, buf, n );
                step = 3;
                for( ssize_t at = 0; r > 0 && at + 8 <= r; )
                {
                    uint32_t type, len;
                    std::memcpy( &type, (const char*)buf + at, 4 ), std::memcpy( &len, (const char*)buf + at + 4, 4 );
                    if( type == DRM_EVENT_FLIP_COMPLETE ) appFlipPending = false;
                    if( len < 8 ) break;
                    at += len;
                }
                step = 0;
                return r;
            }
            ++readsSeen;
            if( !isSurface( fd ) || n == 0 ) return realRead( fd, buf, n );
            uint8_t* b   = static_cast<uint8_t*>( buf );
            size_t   out = 0;
            {
                std::lock_guard<std::mutex> g( parseLock );
                while( out < n && pendHead < pendTail ) b[out++] = pend[pendHead++]; // what did not fit last time
                if( pendHead == pendTail ) pendHead = pendTail = 0;
            }
            if( out ) return (ssize_t)out;
            const int  fl          = fcntl( fd, F_GETFL );
            const bool nonblocking = fl >= 0 && ( fl & O_NONBLOCK );
            for( ;; )
            {
                uint8_t       tmp[256];
                const ssize_t r = realRead( fd, tmp, std::min( n, sizeof tmp ) );
                if( r <= 0 ) return r; // the port's own answer, as it is
                {
                    std::lock_guard<std::mutex> g( parseLock );
                    surfaceBytes += (int)r;
                    for( ssize_t i = 0; i < r && firstBytes.size() < 96; ++i )
                    {
                        char h[4];
                        std::snprintf( h, sizeof h, "%02X ", tmp[i] );
                        firstBytes += h;
                    }
                    auto emit = [&]( uint8_t x ) {
                        if( out < n ) b[out++] = x;
                        else if( pendTail < sizeof pend ) pend[pendTail++] = x;
                    };
                    for( ssize_t i = 0; i < r; ++i ) parse( tmp[i], emit );
                }
                if( out ) return (ssize_t)out;
                // nothing for the app yet (part of a message, or only ours): a blocking port waits for more, as the
                // real one would; a non-blocking one says "nothing yet", as the real one would
                if( nonblocking ) { errno = EAGAIN; return -1; }
            }
        }

        template<class Emit> void parse( uint8_t x, Emit& emit )
        {
            if( x >= 0xF8 ) { emit( x ); return; }                                 // real time: through
            if( inSysex ) { emit( x ); if( x == 0xF7 ) inSysex = false; return; }
            if( x == 0xF0 ) { inSysex = true; emit( x ); have = 0; return; }
            if( x & 0x80 ) { running_ = x; have = 0; if( x >= 0xF0 ) { emit( x ); running_ = 0; } return; }
            if( !running_ ) { emit( x ); return; }
            msg[1 + have++] = x;
            const uint8_t st   = running_ & 0xF0;
            const int     need = ( st == 0xC0 || st == 0xD0 ) ? 1 : 2;
            if( have < need ) return;
            msg[0] = running_;
            have   = 0;
            route( msg, need + 1, emit );
        }

        // the loop thread: KNOB FX held long enough opens our screen
        void checkHold()
        {
            if( !knobFxHeld.load() || knobFxOpened.load() ) return;
            const auto down = Clock::time_point( Clock::duration( knobFxDownAt.load() ) );
            if( Clock::now() - down < std::chrono::milliseconds( 600 ) ) return;
            knobFxOpened = true;
            command      = 1;
        }

        void addLog( const std::string& t )
        {
            std::lock_guard<std::mutex> g( logLock );
            if( log.size() < 16384 ) log += t;
        }

        static std::string cardRoot()
        {
            Dl_info me{};
            if( !dladdr( (void*)&Screen::get, &me ) || !me.dli_fname ) return {};
            std::string p = me.dli_fname;
            for( int i = 0; i < 4; ++i ) { const size_t s = p.find_last_of( '/' ); if( s == std::string::npos ) return {}; p.erase( s ); }
            return p;
        }

        void writeLog()
        {
            const std::string p = cardRoot();
            if( p.empty() ) return;
            char b[400];
            std::snprintf( b, sizeof b, "\nnow: hooked %d, flips %d, setcrtc %d, dirtyfb %d, atomic %d, drm fd %d, crtc %u, app picture %u, ours showing %u, app flip errors %d, atomic plane %u, step %d, button bytes %d\n",
                           hooked ? 1 : 0, seenFlips.load(), seenSetCrtc.load(), seenDirty.load(), seenAtomic.load(), drmFd, crtc, appFb, shownFb.load(), appFlipErrors.load(), plane, step.load(), surfaceBytes.load() );
            std::string text;
            std::string fb;
            { std::lock_guard<std::mutex> g( parseLock ); fb = firstBytes; }
            { std::lock_guard<std::mutex> g( logLock ); text = "OB Screen log\n" + log + b + "reads seen " + std::to_string( readsSeen.load() ) + ", first button bytes: " + fb + "\n"; }
            const std::string path = p + "/OB Screen log.txt";
            if( FILE* f = std::fopen( path.c_str(), "w" ) ) { std::fwrite( text.data(), 1, text.size(), f ); std::fflush( f ); fsync( fileno( f ) ); std::fclose( f ); }
        }

        // state
        std::mutex              clientsLock, flipLock, parseLock, logLock;
        std::vector<Client*>    clients;
        std::atomic<Client*>    playing{ nullptr }, active{ nullptr };
        std::vector<Slot>       slots;
        IoctlFn                 realIoctl = nullptr;
        ReadFn                  realRead = nullptr;
        bool                    hooked = false, hookTried = false;
        Clock::time_point       markAt{};
        std::atomic<int>        step{ 0 }, surfaceBytes{ 0 };
        std::string             firstBytes;
        std::atomic<int>        readsSeen{ 0 };
        std::atomic<int>        inFlight{ 0 }, command{ 0 };
        std::atomic<int>        seenFlips{ 0 }, seenSetCrtc{ 0 }, seenDirty{ 0 }, seenAtomic{ 0 }, appFlipErrors{ 0 };
        std::atomic<bool>       appFlipPending{ false };
        std::atomic<bool>       running{ false }, dirty{ false }, wantOpen{ false };
        std::thread             thread;
        std::string             surfacePath, log;
        std::atomic<int>        fdKind[1024]{};
        int                     drmFd = -1, W = 0, H = 0;
        uint32_t                crtc = 0, appFb = 0, plane = 0, fbProp = 0;
        bool                    usesAtomic = false;
        std::vector<std::pair<uint32_t, std::string>> propNames;
        std::atomic<uint32_t>   shownFb{ 0 };
        Buf                     bufs[2];
        Clock::time_point       lastAppFlip{}, lastOurFlip{};
        // surface parser
        uint8_t                 running_ = 0, msg[3] = {};
        int                     have = 0;
        bool                    inSysex = false, shiftDown = false, ownPress[128] = {};
        uint8_t                 pend[64] = {};
        size_t                  pendHead = 0, pendTail = 0;
        std::atomic<bool>       knobFxHeld{ false }, knobFxOpened{ false };
        std::atomic<Clock::rep> knobFxDownAt{ 0 };
    };
} // namespace obscreen
