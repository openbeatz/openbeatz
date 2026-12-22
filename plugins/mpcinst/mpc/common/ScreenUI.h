// OpenBeatz plugin screens on the stock MPC Sample: drawing (fonts, colours, the instrument page).
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// The look is OB Sampler's: dark neutrals, one red accent, the pixel font (Press Start 2P) for titles and big
// values, Manrope for small text. Both fonts are SIL OFL 1.1 (third_party/OFL-1.1-*.txt).
#pragma once

#include "ScreenHook.h"

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "third_party/stb_truetype.h"
#include "brand_fonts.inc"

#include <string>

namespace obscreen
{
    namespace col
    {
        constexpr uint32_t well = 0xff0d0d0e, panel = 0xff1c1c1f, line = 0xff2a2a2e, text = 0xfff2f2f0, dim = 0xff8f8f94,
                           red = 0xffe2231a, deep = 0xff5c0f0b;
    }

    class Font
    {
    public:
        explicit Font( const unsigned char* data )
        {
            ok = stbtt_InitFont( &info, data, stbtt_GetFontOffsetForIndex( data, 0 ) ) != 0;
        }
        // draws text with its top-left at x, y; returns the width
        int draw( Canvas& c, int x, int y, float px, const std::string& s, uint32_t colour, int maxW = 10000 )
        {
            if( !ok ) return 0;
            const float sc = stbtt_ScaleForPixelHeight( &info, px );
            int asc, desc, gap;
            stbtt_GetFontVMetrics( &info, &asc, &desc, &gap );
            const int base = y + (int)std::lround( asc * sc );
            float pen = (float)x;
            for( size_t i = 0; i < s.size(); ++i )
            {
                const int ch = (unsigned char)s[i];
                int adv, lsb;
                stbtt_GetCodepointHMetrics( &info, ch, &adv, &lsb );
                if( pen + adv * sc > x + maxW ) break;
                int x0, y0, x1, y1;
                stbtt_GetCodepointBitmapBox( &info, ch, sc, sc, &x0, &y0, &x1, &y1 );
                const int gw = x1 - x0, gh = y1 - y0;
                if( gw > 0 && gh > 0 && gw * gh <= (int)sizeof bm )
                {
                    stbtt_MakeCodepointBitmap( &info, bm, gw, gh, gw, sc, sc, ch );
                    const int ox = (int)std::lround( pen ) + x0, oy = base + y0;
                    for( int j = 0; j < gh; ++j )
                        for( int k = 0; k < gw; ++k ) c.blend( ox + k, oy + j, colour, bm[j * gw + k] );
                }
                pen += adv * sc;
                if( i + 1 < s.size() ) pen += sc * stbtt_GetCodepointKernAdvance( &info, ch, (unsigned char)s[i + 1] );
            }
            return (int)std::lround( pen ) - x;
        }
        int width( float px, const std::string& s )
        {
            if( !ok ) return 0;
            const float sc = stbtt_ScaleForPixelHeight( &info, px );
            float w = 0;
            for( unsigned char ch : s ) { int adv, lsb; stbtt_GetCodepointHMetrics( &info, ch, &adv, &lsb ); w += adv * sc; }
            return (int)std::lround( w );
        }

    private:
        stbtt_fontinfo info{};
        bool           ok = false;
        unsigned char  bm[64 * 64];
    };

    inline Font& pixelFont() { static Font* f = new Font( pixel_font_data ); return *f; }
    inline Font& textFont() { static Font* f = new Font( text_font_data ); return *f; }

    inline std::string upper( std::string s ) { for( char& c : s ) c = (char)std::toupper( (unsigned char)c ); return s; }

    // ------------------------------------------------------------------ an instrument's page
    // Row 0 is Sound (K1 picks the sound, K2 Output level); rows 1-5 are the instrument's settings, three per row
    // on K1-K3. The wheel picks the row. KNOB FX goes back to the MPC's own screen.
    struct PageModel
    {
        std::string title, sound, output;
        int         soundIndex = 0, soundCount = 1;
        std::string names[15], values[15];
        float       amounts[15] = {};
        int         row = 0, rows = 6;
    };

    inline void drawPage( Canvas& c, const PageModel& m )
    {
        Font& px = pixelFont();
        Font& tx = textFont();
        c.fill( 0, 0, c.w, c.h, col::well );
        // title bar
        c.fill( 0, 0, c.w, 24, col::panel );
        c.fill( 8, 8, 8, 8, col::red );
        px.draw( c, 22, 7, 10, upper( m.title ), col::text );
        const std::string back = "KNOB FX: back";
        tx.draw( c, c.w - tx.width( 11, back ) - 8, 6, 11, back, col::dim );

        // sound row
        const bool s0 = m.row == 0;
        c.fill( 0, 28, c.w, 40, s0 ? col::deep : col::well );
        if( s0 ) c.fill( 0, 28, 3, 40, col::red );
        tx.draw( c, 10, 31, 11, "SOUND  " + std::to_string( m.soundIndex + 1 ) + "/" + std::to_string( m.soundCount ), col::dim );
        px.draw( c, 10, 47, 12, upper( m.sound ), col::text, 230 );
        tx.draw( c, c.w - 70, 31, 11, "OUTPUT", col::dim );
        tx.draw( c, c.w - 70, 46, 14, m.output, col::text );

        // settings: rows of three
        const int y0 = 72, rh = 30, cw = c.w / 3;
        for( int r = 1; r < m.rows; ++r )
        {
            const int  y   = y0 + ( r - 1 ) * rh;
            const bool sel = m.row == r;
            if( sel ) { c.fill( 0, y, c.w, rh - 1, col::deep ); c.fill( 0, y, 3, rh - 1, col::red ); }
            for( int k = 0; k < 3; ++k )
            {
                const int i = ( r - 1 ) * 3 + k;
                if( i >= 15 || m.names[i].empty() || m.names[i] == "-" ) continue;
                const int x = k * cw + 10;
                tx.draw( c, x, y + 2, 11, ( sel ? "K" + std::to_string( k + 1 ) + "  " : std::string() ) + m.names[i], sel ? col::text : col::dim, cw - 14 );
                tx.draw( c, x, y + 13, 12, m.values[i], col::text, cw - 14 );
                const int bw = cw - 20, fillW = (int)std::lround( bw * std::clamp( m.amounts[i], 0.f, 1.f ) );
                c.fill( x, y + rh - 4, bw, 2, col::line );
                c.fill( x, y + rh - 4, fillW, 2, sel ? col::red : col::dim );
            }
        }
        // hint
        const std::string hint = m.row == 0 ? "WHEEL: row   K1: sound   K2: output" : "WHEEL: row   K1-K3: change";
        tx.draw( c, 10, c.h - 14, 10, hint, col::dim );
    }
} // namespace obscreen
