// SPDX-License-Identifier: AGPL-3.0-or-later
//
// OpenBeatz skins: one small theme per instrument (colours, two or three fonts, one signature detail),
// shared by every app. Minimal and flat with a fine film grain; each skin only hints at the gear that
// inspired it. Mockups: /mnt/project-files/skins/openbeatz-skins.html
//
//   Felt      E-Piano  red felt strip above the keys, ivory knobs, soft serif names
//   Stripe    Poly     colour stripes per section, slim faders
//   Walnut    Mono     thin wood ends, black knobs, condensed lettering
//   Program   Penta    red number display, LED switches, gold hairline
//   Membrane  FM       green LCD, teal / maroon / beige tiles
//   House     Stage / Synths bar: neutral, takes the colour of what is playing
//
// Brand (OpenBeatz Brand & UX Guide v1.0): every skin sits on the same dark neutral palette with
// the brand fonts (Sora titles, Manrope labels, IBM Plex Mono values) and its own accent colour.
// The only picture is the supplied OpenBeatz logo (plugins/common/brand), drawn by obz::brand.
// Fonts (SIL Open Font License) are in plugins/common/fonts; both are built in through
// plugins/common/OBZSkin.cmake.

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <map>
#include "OBZFonts.h"
#include "OBZFader.h"
#include "OBZIcons.h"

namespace obz
{
    enum class Face { Brand, Title, Heading, Label, Value, Lcd, Display, Count };
    enum class KnobStyle { Ivory, Black, Outline, Tile };

    struct Skin
    {
        juce::Colour bg, field, line, ink, muted, accent;
        juce::Colour arc, track, cap, pointer;
        juce::Colour whiteKey, blackKey;
        juce::Colour extra[5]; // skin's own colours (wood, LED, LCD, stripes ...)
        KnobStyle    knob;
        float        grain;   // film grain strength
        float        radius;  // corner radius of boxes and buttons
        const char*  fonts[(int)Face::Count];
        float        tracking[(int)Face::Count];
    };

    // ---- brand tokens (OpenBeatz Brand & UX Guide v1.0) ------------------------------------------

    namespace brandc
    {
        // core accents
        inline const juce::Colour purple { 0xff9b30ff }, blue { 0xff2f8fff }, indigo { 0xff6255ff }, cyan { 0xff23c9e8 };
        inline const juce::Colour purpleText { 0xffb98aff }; // purple for small text on the dark canvas
        // neutrals
        inline const juce::Colour canvas { 0xff0f1014 }, panel { 0xff16181e }, raised { 0xff20232c }, border { 0xff363b46 };
        inline const juce::Colour text { 0xfff4f5fa }, textDim { 0xffa7abba }, textOff { 0xff737a8c };
        // apps and instruments
        inline const juce::Colour stage { 0xff9b30ff }, studio { 0xff2f8fff }, epiano { 0xffe3af79 }, organ { 0xffe68c61 },
                                  mono { 0xffc4d85b }, poly { 0xff829fff }, penta { 0xffb58ee8 }, fm { 0xff35d1cc }, spl3000 { 0xffee7f9c };
        // transport
        inline const juce::Colour record { 0xfffc6269 };
    }

    // Brand fonts for every skin, by Face: Brand, Title, Heading, Label, Value, Lcd, Display.
    #define OBZ_BRAND_FONTS { "SoraBold_ttf", "SoraSemiBold_ttf", "IBMPlexMonoMedium_ttf", "ManropeMedium_ttf", \
                              "IBMPlexMonoRegular_ttf", "IBMPlexMonoMedium_ttf", "SoraSemiBold_ttf" }
    #define OBZ_BRAND_TRACKING { 0.f, 0.f, 0.08f, 0.f, 0.f, 0.02f, 0.f }
    // Neutral surfaces, as the first five colours of a Skin: bg, field, line, ink, muted.
    #define OBZ_BRAND_NEUTRALS juce::Colour( 0xff0f1014 ), juce::Colour( 0xff16181e ), juce::Colour( 0xff363b46 ), \
                               juce::Colour( 0xfff4f5fa ), juce::Colour( 0xffa7abba )

    // ---- the six skins --------------------------------------------------------------------------

    inline const Skin& felt()
    {
        static const Skin s{ OBZ_BRAND_NEUTRALS, juce::Colour( 0xffe3af79 ),
                             juce::Colour( 0xffe3af79 ), juce::Colour( 0xff363b46 ), juce::Colour( 0xffe9dfcd ), juce::Colour( 0xff2a2420 ),
                             juce::Colour( 0xffece3d3 ), juce::Colour( 0xff1d1a18 ),
                             { juce::Colour( 0xffa8402f ), juce::Colour( 0xff7d2e22 ), juce::Colour( 0xffc9c3b8 ), juce::Colour( 0xff171514 ), {} },
                             KnobStyle::Ivory, 0.07f, 99.f,
                             OBZ_BRAND_FONTS, OBZ_BRAND_TRACKING };
        return s;
    }

    inline const Skin& stripe()
    {
        static const Skin s{ OBZ_BRAND_NEUTRALS, juce::Colour( 0xff829fff ),
                             juce::Colour( 0xff829fff ), juce::Colour( 0xff363b46 ), juce::Colour( 0xffe9e6df ), juce::Colour( 0xff2a292b ),
                             juce::Colour( 0xffe6e3dc ), juce::Colour( 0xff222124 ),
                             { juce::Colour( 0xffd65a3c ), juce::Colour( 0xffe3913d ), juce::Colour( 0xffe2c050 ), juce::Colour( 0xff7fa7c6 ),
                               juce::Colour( 0xff9cb788 ) },
                             KnobStyle::Ivory, 0.06f, 3.f,
                             OBZ_BRAND_FONTS, OBZ_BRAND_TRACKING };
        return s;
    }

    inline const Skin& walnut()
    {
        static const Skin s{ OBZ_BRAND_NEUTRALS, juce::Colour( 0xffc4d85b ),
                             juce::Colour( 0xffc4d85b ), juce::Colour( 0xff363b46 ), juce::Colour( 0xff121110 ), juce::Colour( 0xfff1ebdf ),
                             juce::Colour( 0xffeee8dc ), juce::Colour( 0xff151413 ),
                             { juce::Colour( 0xff5b3a24 ), juce::Colour( 0xff7d5235 ), {}, {}, {} },
                             KnobStyle::Black, 0.07f, 2.f,
                             OBZ_BRAND_FONTS, OBZ_BRAND_TRACKING };
        return s;
    }

    inline const Skin& program()
    {
        static const Skin s{ OBZ_BRAND_NEUTRALS, juce::Colour( 0xffb58ee8 ),
                             juce::Colour( 0xffb58ee8 ), juce::Colour( 0xff363b46 ), juce::Colour( 0xff1b1b1e ), juce::Colour( 0xffefebe4 ),
                             juce::Colour( 0xffebe7df ), juce::Colour( 0xff141416 ),
                             { juce::Colour( 0xffff4b3e ), juce::Colour( 0xffcdb88f ), juce::Colour( 0xff0a0a0b ), {}, {} },
                             KnobStyle::Outline, 0.06f, 2.f,
                             OBZ_BRAND_FONTS, OBZ_BRAND_TRACKING };
        return s;
    }

    inline const Skin& membrane()
    {
        static const Skin s{ OBZ_BRAND_NEUTRALS, juce::Colour( 0xff35d1cc ),
                             juce::Colour( 0xff35d1cc ), juce::Colour( 0xff363b46 ), juce::Colour( 0xffcbbd9f ), juce::Colour( 0xff2a2623 ),
                             juce::Colour( 0xffe8e0d0 ), juce::Colour( 0xff2a2522 ),
                             { juce::Colour( 0xff8b3f42 ), juce::Colour( 0xffcbbd9f ), juce::Colour( 0xffb4cf9c ), juce::Colour( 0xff1f2c1f ), {} },
                             KnobStyle::Tile, 0.07f, 3.f,
                             OBZ_BRAND_FONTS, OBZ_BRAND_TRACKING };
        return s;
    }

    inline const Skin& house()
    {
        static const Skin s{ OBZ_BRAND_NEUTRALS, juce::Colour( 0xff9b30ff ),
                             juce::Colour( 0xff9b30ff ), juce::Colour( 0xff363b46 ), juce::Colour( 0xffe9e6df ), juce::Colour( 0xff1b1c1f ),
                             juce::Colour( 0xffefeae2 ), juce::Colour( 0xff1a1918 ),
                             { juce::Colour( 0xff6fbf73 ), juce::Colour( 0xffe8b04a ), {}, {}, {} },
                             KnobStyle::Ivory, 0.05f, 99.f,
                             OBZ_BRAND_FONTS, OBZ_BRAND_TRACKING };
        return s;
    }

    // OB Studio: the house skin in Electric Blue.
    inline const Skin& studio()
    {
        static const Skin s = [] { auto k = house(); k.accent = k.arc = brandc::studio; return k; }();
        return s;
    }

    // Accent of each instrument, for the Stage and Synths bars.
    inline juce::Colour epianoAccent() { return felt().accent; }
    inline juce::Colour monoAccent() { return walnut().accent; }
    inline juce::Colour polyAccent() { return stripe().accent; }
    inline juce::Colour pentaAccent() { return program().accent; }
    inline juce::Colour fmAccent() { return membrane().accent; }

    // Text or icons drawn on top of an accent fill: dark on the light accents, white on purple.
    inline juce::Colour onAccent( juce::Colour accent ) { return accent.getPerceivedBrightness() > 0.5f ? brandc::canvas : brandc::text; }
    // An accent used as small text on the dark canvas (purple needs its lighter tint to be readable).
    inline juce::Colour accentText( juce::Colour accent ) { return accent == brandc::purple ? brandc::purpleText : accent; }

    // ---- fonts ----------------------------------------------------------------------------------

    // Fonts and the grain tile are kept until JUCE shuts down, then let go with it. (Held in plain
    // statics they would be destroyed after JUCE has shut down, which crashes the app on quit.)
    struct SkinCache : juce::DeletedAtShutdown
    {
        std::map<juce::String, juce::Typeface::Ptr> fonts;
        juce::Image                                 grain;
        juce::Image                                 logo;       // the supplied PNG, transparent margin cropped
        std::map<int, juce::Image>                  logoSizes;  // ready-scaled, by height in device pixels
        ~SkinCache() override { clearSingletonInstance(); }
        JUCE_DECLARE_SINGLETON_INLINE( SkinCache, false )
    };

    inline juce::Typeface::Ptr typeface( const char* resource )
    {
        auto& t = SkinCache::getInstance()->fonts[resource];
        if( t == nullptr )
        {
            int size = 0;
            if( const char* data = OBZFonts::getNamedResource( resource, size ) )
                t = juce::Typeface::createSystemTypefaceFor( data, (size_t)size );
        }
        return t;
    }

    inline juce::Font font( const Skin& s, Face f, float height )
    {
        auto tf = typeface( s.fonts[(int)f] );
        auto o  = tf != nullptr ? juce::FontOptions( tf ) : juce::FontOptions();
        return juce::Font( o.withHeight( height ).withKerningFactor( s.tracking[(int)f] ) );
    }

    // ---- drawing helpers ------------------------------------------------------------------------

    // Fine film grain over an area (a small tile of noise, made once).
    inline void grain( juce::Graphics& g, juce::Rectangle<int> r, float amount )
    {
        auto& tile = SkinCache::getInstance()->grain;
        if( tile.isNull() ) tile = [] {
            juce::Image img( juce::Image::ARGB, 128, 128, true );
            juce::Random rnd( 7 );
            for( int y = 0; y < 128; ++y )
                for( int x = 0; x < 128; ++x )
                {
                    const auto v = (juce::uint8)( rnd.nextBool() ? 255 : 0 );
                    img.setPixelAt( x, y, juce::Colour( v, v, v, (juce::uint8)rnd.nextInt( 90 ) ) );
                }
            return img;
        }();
        g.saveState();
        g.setTiledImageFill( tile, 0, 0, amount );
        g.fillRect( r );
        g.restoreState();
    }

    inline void background( juce::Graphics& g, juce::Rectangle<int> r, const Skin& s )
    {
        g.setColour( s.bg );
        g.fillRect( r );
        grain( g, r, s.grain );
    }

    // ---- logo -----------------------------------------------------------------------------------

    // The approved OpenBeatz logo, exactly as supplied (plugins/common/brand); only its empty
    // transparent margin is cropped off, once.
    inline const juce::Image& logo()
    {
        auto& img = SkinCache::getInstance()->logo;
        if( img.isNull() )
        {
            int size = 0;
            if( const char* data = OBZFonts::getNamedResource( "openbeatz_logo_white_purple_square_png", size ) )
            {
                auto full = juce::ImageFileFormat::loadFrom( data, (size_t)size ).convertedToFormat( juce::Image::ARGB );
                juce::Rectangle<int> box;
                const juce::Image::BitmapData px( full, juce::Image::BitmapData::readOnly );
                for( int y = 0; y < full.getHeight(); ++y )
                    for( int x = 0; x < full.getWidth(); ++x )
                        if( px.getPixelColour( x, y ).getAlpha() > 8 ) box = box.isEmpty() ? juce::Rectangle<int>( x, y, 1, 1 ) : box.getUnion( { x, y, 1, 1 } );
                img = box.isEmpty() ? full : full.getClippedImage( box ).createCopy();
            }
        }
        return img;
    }

    // Draws the logo at the left of r, a given height tall and vertically centred. Returns its width.
    inline int drawLogo( juce::Graphics& g, juce::Rectangle<int> r, float height )
    {
        const auto& src = logo();
        if( src.isNull() ) return 0;
        const float w     = height * (float)src.getWidth() / (float)src.getHeight();
        const float scale = juce::jmax( 1.f, g.getInternalContext().getPhysicalPixelScaleFactor() );
        const int   ph    = juce::roundToInt( height * scale );
        auto&       img   = SkinCache::getInstance()->logoSizes[ph];
        if( img.isNull() )
        {
            // halve step by step, then one last smooth step: stays crisp at small sizes
            juce::Image cur = src;
            while( cur.getHeight() > ph * 2 )
                cur = cur.rescaled( cur.getWidth() / 2, cur.getHeight() / 2, juce::Graphics::highResamplingQuality );
            img = cur.rescaled( juce::jmax( 1, juce::roundToInt( (float)ph * (float)src.getWidth() / (float)src.getHeight() ) ), ph,
                                juce::Graphics::highResamplingQuality );
        }
        const auto dest = juce::Rectangle<float>( (float)r.getX(), (float)r.getCentreY() - height * 0.5f, w, height );
        g.setImageResamplingQuality( juce::Graphics::highResamplingQuality );
        g.setOpacity( 1.f ); // never take on the alpha of an earlier colour
        g.drawImage( img, dest, juce::RectanglePlacement::stretchToFit );
        return juce::roundToInt( w );
    }

    inline float logoHeight( int headerHeight ) { return juce::jlimit( 12.f, 22.f, (float)headerHeight * 0.5f ); }

    // How wide obz::brand draws (logo, gap, title), so a layout can leave room for it.
    inline int brandWidth( const Skin& s, const juce::String& title, float titleSize, int headerHeight, bool upper = false )
    {
        const auto& src = logo();
        const float lh  = logoHeight( headerHeight );
        const int   lw  = src.isNull() ? juce::roundToInt( juce::GlyphArrangement::getStringWidth( font( s, Face::Brand, 21.f ), "OpenBeatz" ) ) + 2
                                       : juce::roundToInt( lh * (float)src.getWidth() / (float)src.getHeight() );
        const auto t = upper ? title.toUpperCase() : title;
        return lw + 12 + juce::roundToInt( juce::GlyphArrangement::getStringWidth( font( s, Face::Title, titleSize ), t ) ) + 4;
    }

    // The OpenBeatz logo plus the instrument's own name in the title face. Returns where the title ends.
    inline int brand( juce::Graphics& g, juce::Rectangle<int> r, const Skin& s, const juce::String& title, juce::Colour titleColour,
                      float titleSize, bool upper = false )
    {
        const int lw = drawLogo( g, r, logoHeight( r.getHeight() ) );
        if( lw == 0 )
        {
            // no logo in this build: the name in the brand face
            const auto bf = font( s, Face::Brand, 21.f );
            const int  bw = juce::roundToInt( juce::GlyphArrangement::getStringWidth( bf, "OpenBeatz" ) ) + 2;
            g.setColour( s.ink );
            g.setFont( bf );
            g.drawText( "OpenBeatz", r.removeFromLeft( bw ), juce::Justification::centredLeft );
        }
        else
            r.removeFromLeft( lw );
        r.removeFromLeft( 12 );
        const auto tf = font( s, Face::Title, titleSize );
        const auto t  = upper ? title.toUpperCase() : title;
        const int  tw = juce::roundToInt( juce::GlyphArrangement::getStringWidth( tf, t ) ) + 4;
        g.setColour( accentText( titleColour ) );
        g.setFont( tf );
        g.drawText( t, r.removeFromLeft( tw ), juce::Justification::centredLeft );
        return r.getX();
    }

    // Small uppercase section name.
    inline void heading( juce::Graphics& g, const juce::String& text, juce::Rectangle<int> r, const Skin& s, juce::Colour c,
                         float size = 10.5f, juce::Justification j = juce::Justification::centredLeft )
    {
        g.setColour( c );
        g.setFont( font( s, Face::Heading, size ) );
        g.drawText( text.toUpperCase(), r, j, true );
    }

    // Thin metal line (Felt).
    inline void chromeLine( juce::Graphics& g, float x1, float x2, float y )
    {
        juce::ColourGradient cg( juce::Colour( 0x00c9c3b8 ), x1, y, juce::Colour( 0x008a857e ), x2, y, false );
        cg.addColour( 0.2, juce::Colour( 0x8cc9c3b8 ) );
        cg.addColour( 0.8, juce::Colour( 0x8c8a857e ) );
        g.setGradientFill( cg );
        g.fillRect( x1, y, x2 - x1, 1.f );
    }

    // Red felt strip, as under the lid of a stage piano (Felt).
    inline void feltStrip( juce::Graphics& g, juce::Rectangle<float> r )
    {
        g.setGradientFill( juce::ColourGradient::vertical( felt().extra[0], r.getY(), felt().extra[1], r.getBottom() ) );
        g.fillRect( r );
        g.setColour( juce::Colour( 0x33d9775f ) );
        g.fillRect( r.withHeight( 1.f ) );
    }

    // Walnut end piece (Walnut).
    inline void walnutEnd( juce::Graphics& g, juce::Rectangle<int> r )
    {
        const auto& s = walnut();
        juce::ColourGradient cg( s.extra[0], (float)r.getX(), 0.f, s.extra[0], (float)r.getRight(), 0.f, false );
        cg.addColour( 0.5, s.extra[1] );
        g.setGradientFill( cg );
        g.fillRect( r );
        g.setColour( juce::Colours::black.withAlpha( 0.12f ) );
        juce::Random rnd( r.getX() + 3 );
        for( int i = 0; i < 6; ++i )
        {
            const float x = (float)r.getX() + 1.f + rnd.nextFloat() * ( (float)r.getWidth() - 2.f );
            g.drawVerticalLine( (int)x, (float)r.getY(), (float)r.getBottom() );
        }
    }

    // Row of colour stripes (Stripe).
    inline void stripes( juce::Graphics& g, juce::Rectangle<float> r )
    {
        const float gap = 4.f, w = ( r.getWidth() - gap * 4.f ) / 5.f;
        for( int i = 0; i < 5; ++i )
        {
            g.setColour( stripe().extra[i] );
            g.fillRect( r.getX() + (float)i * ( w + gap ), r.getY(), w, r.getHeight() );
        }
    }

    // Glowing red number display (Program).
    inline void ledDisplay( juce::Graphics& g, juce::Rectangle<float> r, const juce::String& text )
    {
        const auto& s = program();
        g.setColour( s.extra[2] );
        g.fillRoundedRectangle( r, 2.f );
        const auto f = font( s, Face::Lcd, r.getHeight() * 0.78f );
        g.setFont( f );
        g.setColour( s.extra[0].withAlpha( 0.25f ) );
        for( auto d : { -1.f, 1.f } )
            g.drawText( text, r.translated( d, 0.f ), juce::Justification::centred );
        g.setColour( s.extra[0] );
        g.drawText( text, r, juce::Justification::centred );
    }

    // ---- look and feel --------------------------------------------------------------------------

    class SkinLook : public juce::LookAndFeel_V4
    {
    public:
        explicit SkinLook( const Skin& sk ) : skin( sk )
        {
            const auto& s = skin;
            setColour( juce::ResizableWindow::backgroundColourId, s.bg );
            setColour( juce::Slider::textBoxTextColourId, s.muted );
            setColour( juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack );
            setColour( juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack );
            setColour( juce::Slider::textBoxHighlightColourId, s.accent.withAlpha( 0.4f ) );
            setColour( juce::TextEditor::outlineColourId, juce::Colours::transparentBlack );
            setColour( juce::TextEditor::focusedOutlineColourId, s.accent );
            setColour( juce::TextEditor::textColourId, s.ink );
            setColour( juce::TextEditor::backgroundColourId, s.field );
            setColour( juce::CaretComponent::caretColourId, s.accent );
            setColour( juce::ComboBox::backgroundColourId, s.field );
            setColour( juce::ComboBox::textColourId, s.ink );
            setColour( juce::ComboBox::outlineColourId, s.line );
            setColour( juce::ComboBox::arrowColourId, s.muted );
            setColour( juce::ComboBox::focusedOutlineColourId, s.accent );
            setColour( juce::PopupMenu::backgroundColourId, s.field );
            setColour( juce::PopupMenu::textColourId, s.ink );
            setColour( juce::PopupMenu::headerTextColourId, accentText( s.accent ) );
            setColour( juce::PopupMenu::highlightedBackgroundColourId, s.accent );
            setColour( juce::PopupMenu::highlightedTextColourId, onAccent( s.accent ) );
            setColour( juce::TextButton::buttonColourId, s.field );
            setColour( juce::TextButton::buttonOnColourId, s.accent );
            setColour( juce::TextButton::textColourOffId, s.ink );
            setColour( juce::TextButton::textColourOnId, onAccent( s.accent ) );
            setColour( juce::Label::outlineColourId, juce::Colours::transparentBlack );
            setColour( juce::Label::textColourId, s.ink );
            setColour( juce::ListBox::backgroundColourId, s.bg );
            setColour( juce::ScrollBar::thumbColourId, s.line );
            setColour( juce::TooltipWindow::backgroundColourId, s.field );
            setColour( juce::TooltipWindow::textColourId, s.ink );
            setColour( juce::TooltipWindow::outlineColourId, s.line );
            setColour( juce::AlertWindow::backgroundColourId, s.field );
            setColour( juce::AlertWindow::textColourId, s.ink );
            setColour( juce::MidiKeyboardComponent::whiteNoteColourId, s.whiteKey );
            setColour( juce::MidiKeyboardComponent::blackNoteColourId, s.blackKey );
            setColour( juce::MidiKeyboardComponent::keySeparatorLineColourId, juce::Colours::black.withAlpha( 0.22f ) );
            setColour( juce::MidiKeyboardComponent::keyDownOverlayColourId, s.accent.withAlpha( 0.55f ) );
            setColour( juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, s.accent.withAlpha( 0.18f ) );
            setColour( juce::MidiKeyboardComponent::shadowColourId, juce::Colours::black.withAlpha( 0.25f ) );
            setColour( juce::MidiKeyboardComponent::textLabelColourId, s.muted );
            setColour( juce::MidiKeyboardComponent::upDownButtonBackgroundColourId, s.field );
            setColour( juce::MidiKeyboardComponent::upDownButtonArrowColourId, s.muted );

            if( auto tf = typeface( s.fonts[(int)Face::Label] ) ) setDefaultSansSerifTypeface( tf );
        }

        const Skin& skin;

        juce::Font f( Face face, float h ) const { return font( skin, face, h ); }

        // Every label takes the skin's face at its own size; a slider's value box uses the value face.
        juce::Font getLabelFont( juce::Label& l ) override
        {
            const float h = l.getFont().getHeight();
            if( l.getProperties().contains( "obzFace" ) ) return f( (Face)(int)l.getProperties()["obzFace"], h );
            if( dynamic_cast<juce::Slider*>( l.getParentComponent() ) != nullptr )
                return f( Face::Value, h * 0.92f );
            return f( Face::Label, h );
        }

        juce::Font getTextButtonFont( juce::TextButton&, int h ) override { return f( Face::Label, juce::jmin( 15.f, (float)h * 0.48f ) ); }
        juce::Font getComboBoxFont( juce::ComboBox& b ) override { return f( Face::Label, juce::jlimit( 11.f, 16.f, (float)b.getHeight() * 0.5f ) ); }
        juce::Font getPopupMenuFont() override { return f( Face::Label, 16.f ); }

        void positionComboBoxText( juce::ComboBox& b, juce::Label& l ) override
        {
            l.setBounds( 0, 0, b.getWidth() - 14, b.getHeight() );
            l.setBorderSize( juce::BorderSize<int>( 0, juce::jmin( 10, b.getWidth() / 12 + 3 ), 0, 0 ) );
            l.setFont( getComboBoxFont( b ) );
            l.setMinimumHorizontalScale( 0.6f );
        }

        float corner( float h ) const { return juce::jmin( skin.radius, h * 0.5f ); }

        void drawComboBox( juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box ) override
        {
            auto r = juce::Rectangle<int>( 0, 0, w, h ).toFloat().reduced( 0.5f );
            g.setColour( box.findColour( juce::ComboBox::backgroundColourId ) );
            g.fillRoundedRectangle( r, corner( r.getHeight() ) );
            g.setColour( box.hasKeyboardFocus( false ) ? skin.accent : box.findColour( juce::ComboBox::outlineColourId ) );
            g.drawRoundedRectangle( r, corner( r.getHeight() ), 1.f );
            const float ax = (float)w - 10.f, ay = (float)h * 0.5f;
            juce::Path arrow;
            arrow.startNewSubPath( ax - 3.5f, ay - 1.8f );
            arrow.lineTo( ax, ay + 1.8f );
            arrow.lineTo( ax + 3.5f, ay - 1.8f );
            g.setColour( box.findColour( juce::ComboBox::arrowColourId ) );
            g.strokePath( arrow, juce::PathStrokeType( 1.4f ) );
        }

        // Flat buttons with a thin outline; "on" fills with the accent. Buttons with the "obzTab"
        // property are drawn as words with an underline (the e-piano models).
        void drawButtonBackground( juce::Graphics& g, juce::Button& b, const juce::Colour& bgColour, bool over, bool down ) override
        {
            if( b.getProperties().contains( "obzTab" ) )
            {
                if( b.getToggleState() )
                {
                    g.setColour( skin.accent );
                    g.fillRect( 0.f, (float)b.getHeight() - 3.f, (float)b.getWidth(), 2.f );
                }
                return;
            }
            auto r  = b.getLocalBounds().toFloat().reduced( 0.5f );
            auto c  = b.getToggleState() ? b.findColour( juce::TextButton::buttonOnColourId ) : bgColour;
            if( !b.getToggleState() ) c = juce::Colours::transparentBlack;
            if( down ) c = c.isTransparent() ? skin.field : c.darker( 0.15f );
            else if( over && c.isTransparent() ) c = skin.field;
            g.setColour( c );
            g.fillRoundedRectangle( r, corner( r.getHeight() ) );
            g.setColour( b.getToggleState() ? c : skin.line );
            g.drawRoundedRectangle( r, corner( r.getHeight() ), 1.f );
        }

        void drawButtonText( juce::Graphics& g, juce::TextButton& b, bool, bool ) override
        {
            if( b.getProperties().contains( "obzTab" ) )
            {
                g.setColour( b.getToggleState() ? skin.ink : skin.muted );
                g.setFont( f( b.getToggleState() ? Face::Title : Face::Display, juce::jmin( 26.f, (float)b.getHeight() * 0.62f ) ) );
                g.drawText( b.getButtonText(), b.getLocalBounds().withTrimmedBottom( 4 ), juce::Justification::centredLeft, false );
                return;
            }
            g.setFont( getTextButtonFont( b, b.getHeight() ) );
            const auto textCol = b.findColour( b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId )
                                     .withMultipliedAlpha( b.isEnabled() ? 1.f : 0.4f );
            g.setColour( textCol );
            // "obzIcon": an OBZ icon drawn left of the text, the two centred together;
            // "obzIconColour" (optional) tints it while the button is off
            if( b.getProperties().contains( "obzIcon" ) )
            {
                auto area = b.getLocalBounds().toFloat().reduced( 6.f, 2.f );
                const float side = juce::jmin( 18.f, (float)b.getHeight() * 0.5f );
                const auto font = getTextButtonFont( b, b.getHeight() );
                const float textW = juce::jmin( area.getWidth() - side - 5.f,
                                                juce::GlyphArrangement::getStringWidth( font, b.getButtonText() ) );
                auto group = area.withSizeKeepingCentre( side + 5.f + juce::jmax( 0.f, textW ), area.getHeight() );
                auto iconCol = textCol;
                if( !b.getToggleState() && b.getProperties().contains( "obzIconColour" ) )
                    iconCol = colourProperty( b, textCol, "obzIconColour" ).withMultipliedAlpha( b.isEnabled() ? 1.f : 0.4f );
                drawIcon( g, b.getProperties()["obzIcon"].toString(), group.removeFromLeft( side ), iconCol, 2.f );
                group.removeFromLeft( 5.f );
                g.setColour( textCol );
                g.drawFittedText( b.getButtonText(), group.toNearestInt(), juce::Justification::centredLeft, 1, 0.7f );
                return;
            }
            // "obzTextIndent": room on the left for an icon drawn on top of the button
            const int indent = (int)b.getProperties().getWithDefault( "obzTextIndent", 0 );
            g.drawFittedText( b.getButtonText(), b.getLocalBounds().withTrimmedLeft( indent ).reduced( 6, 2 ), juce::Justification::centred, 1, 0.7f );
        }

        static juce::Colour colourProperty( juce::Component& c, juce::Colour fallback, const char* key = "colour" )
        {
            return c.getProperties().contains( key ) ? juce::Colour( (juce::uint32)(juce::int64)c.getProperties()[key] ) : fallback;
        }

        void drawRotarySlider( juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& s ) override
        {
            const auto& k = skin;
            if( k.knob == KnobStyle::Tile ) { drawTile( g, juce::Rectangle<int>( x, y, w, h ).toFloat(), pos, s ); return; }

            const auto  bounds = juce::Rectangle<int>( x, y, w, h ).toFloat().reduced( 3.f );
            const float radius = juce::jmin( bounds.getWidth(), bounds.getHeight() ) / 2.f;
            const auto  c      = bounds.getCentre();
            const float angle  = start + pos * ( end - start );
            const float track  = juce::jmax( 1.6f, radius * ( k.knob == KnobStyle::Black ? 0.05f : 0.09f ) );

            juce::Path bgArc, valArc;
            bgArc.addCentredArc( c.x, c.y, radius - track, radius - track, 0.f, start, end, true );
            valArc.addCentredArc( c.x, c.y, radius - track, radius - track, 0.f, start, angle, true );
            const juce::PathStrokeType stroke( track, juce::PathStrokeType::curved, juce::PathStrokeType::butt );
            g.setColour( k.track );
            g.strokePath( bgArc, stroke );
            g.setColour( colourProperty( s, k.arc ) );
            g.strokePath( valArc, stroke );

            const float capR = radius - track * ( k.knob == KnobStyle::Black ? 2.6f : 2.2f );
            if( k.knob == KnobStyle::Ivory )
            {
                g.setColour( juce::Colours::black.withAlpha( 0.3f ) );
                g.fillEllipse( c.x - capR, c.y - capR + 1.5f, capR * 2, capR * 2 );
                g.setGradientFill( juce::ColourGradient::vertical( k.cap.brighter( 0.06f ), c.y - capR, k.cap.darker( 0.12f ), c.y + capR ) );
                g.fillEllipse( c.x - capR, c.y - capR, capR * 2, capR * 2 );
            }
            else if( k.knob == KnobStyle::Black )
            {
                g.setColour( juce::Colours::black.withAlpha( 0.55f ) );
                g.fillEllipse( c.x - capR, c.y - capR + 2.f, capR * 2, capR * 2 );
                g.setGradientFill( juce::ColourGradient( juce::Colour( 0xff3a3735 ), c.x - capR * 0.3f, c.y - capR * 0.4f, k.cap, c.x + capR * 0.5f,
                                                         c.y + capR * 0.9f, true ) );
                g.fillEllipse( c.x - capR, c.y - capR, capR * 2, capR * 2 );
            }
            else
            {
                g.setColour( k.cap );
                g.fillEllipse( c.x - capR, c.y - capR, capR * 2, capR * 2 );
                g.setColour( k.line.brighter( 0.25f ) );
                g.drawEllipse( c.x - capR, c.y - capR, capR * 2, capR * 2, 1.2f );
            }

            juce::Path pointer;
            const float pw = juce::jmax( 1.8f, capR * 0.09f );
            pointer.addRoundedRectangle( -pw * 0.5f, -capR * 0.86f, pw, capR * 0.4f, pw * 0.5f );
            g.setColour( k.pointer );
            g.fillPath( pointer, juce::AffineTransform::rotation( angle ).translated( c ) );
        }

        // FM tile: a flat membrane key that shows its value; drag up and down as before.
        void drawTile( juce::Graphics& g, juce::Rectangle<float> r, float pos, juce::Slider& s )
        {
            const auto col = colourProperty( s, skin.accent );
            const auto ink = col.getPerceivedBrightness() > 0.55f ? juce::Colour( 0xff2a2623 ) : juce::Colour( 0xfff1e6dc );
            r = r.reduced( 1.f );
            g.setColour( col );
            g.fillRoundedRectangle( r, 3.f );
            if( s.isMouseOverOrDragging() )
            {
                g.setColour( juce::Colours::white.withAlpha( 0.06f ) );
                g.fillRoundedRectangle( r, 3.f );
            }
            auto inner = r.reduced( juce::jmin( 12.f, r.getWidth() * 0.08f ), juce::jmin( 10.f, r.getHeight() * 0.1f ) );
            auto bar   = inner.removeFromBottom( 3.f );
            g.setColour( juce::Colours::black.withAlpha( 0.2f ) );
            g.fillRect( bar );
            g.setColour( ink.withAlpha( 0.75f ) );
            g.fillRect( bar.withWidth( bar.getWidth() * pos ) );
            g.setColour( ink );
            g.setFont( f( Face::Value, juce::jlimit( 18.f, 40.f, inner.getHeight() * 0.42f ) ) );
            g.drawText( s.getTextFromValue( s.getValue() ), inner.withTrimmedTop( inner.getHeight() * 0.3f ), juce::Justification::centredLeft );
        }

        // Faders (slot + cap with a coloured line) and the pitch / mod wheels ("obzWheel" property).
        void drawLinearSlider( juce::Graphics& g, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                               juce::Slider::SliderStyle style, juce::Slider& s ) override
        {
            auto r = juce::Rectangle<int>( x, y, w, h ).toFloat();
            if( s.getProperties().contains( "obzWheel" ) )
            {
                g.setColour( skin.field );
                g.fillRoundedRectangle( r, juce::jmin( 6.f, r.getWidth() * 0.25f ) );
                const float ly = juce::jlimit( r.getY() + 4.f, r.getBottom() - 4.f, pos );
                g.setColour( skin.accent );
                g.fillRoundedRectangle( r.getX() + r.getWidth() * 0.18f, ly - 1.5f, r.getWidth() * 0.64f, 3.f, 1.f );
                return;
            }
            if( style != juce::Slider::LinearVertical )
            {
                LookAndFeel_V4::drawLinearSlider( g, x, y, w, h, pos, minPos, maxPos, style, s );
                return;
            }
            const auto  col  = colourProperty( s, skin.accent );
            const float cx   = r.getCentreX();
            const float capH = juce::jlimit( 9.f, 18.f, r.getHeight() * 0.13f );
            const float capW = juce::jlimit( 16.f, 32.f, r.getWidth() * 0.66f );
            const float top = r.getY() + capH * 0.5f, bottom = r.getBottom() - capH * 0.5f;

            g.setColour( skin.muted.withAlpha( 0.25f ) );
            for( int i = 0; i <= 10; ++i )
            {
                const float ty = juce::jmap( (float)i, 0.f, 10.f, top, bottom );
                const float tw = ( i % 5 == 0 ) ? capW * 0.42f : capW * 0.26f;
                g.fillRect( cx - capW * 0.5f - 3.f - tw * 0.5f, ty, tw * 0.5f, 1.f );
                g.fillRect( cx + capW * 0.5f + 3.f, ty, tw * 0.5f, 1.f );
            }
            g.setColour( skin.field.darker( 0.5f ) );
            g.fillRoundedRectangle( cx - 2.5f, top, 5.f, bottom - top, 2.5f );

            const float py = juce::jlimit( top, bottom, pos );
            auto cap = juce::Rectangle<float>( capW, capH ).withCentre( { cx, py } );
            g.setColour( juce::Colours::black.withAlpha( 0.4f ) );
            g.fillRoundedRectangle( cap.translated( 0.f, 2.f ), 2.f );
            g.setColour( skin.cap );
            g.fillRoundedRectangle( cap, 2.f );
            g.setColour( col );
            g.fillRect( cap.reduced( capW * 0.12f, 0.f ).withSizeKeepingCentre( capW * 0.76f, 2.f ) );
        }

        void drawPopupMenuBackground( juce::Graphics& g, int w, int h ) override
        {
            g.fillAll( skin.field );
            g.setColour( skin.line );
            g.drawRect( 0, 0, w, h );
        }

        void drawTooltip( juce::Graphics& g, const juce::String& text, int w, int h ) override
        {
            g.fillAll( skin.field );
            g.setColour( skin.line );
            g.drawRect( 0, 0, w, h );
            g.setColour( skin.ink );
            g.setFont( f( Face::Label, 14.f ) );
            g.drawFittedText( text, juce::Rectangle<int>( w, h ).reduced( 6, 2 ), juce::Justification::centredLeft, 3 );
        }
    };

    // On the iPad, an app that fills the screen must keep clear of the status bar (time, battery,
    // Wi-Fi) at the top: how many pixels to leave free there. 0 on the Mac and inside a host.
    inline int topSafeInset( const juce::Component& c, bool fillsScreen = true )
    {
       #if JUCE_IOS
        if( !fillsScreen ) return 0;
        const auto& displays = juce::Desktop::getInstance().getDisplays();
        const auto* d = c.isShowing() ? displays.getDisplayForRect( c.getScreenBounds() ) : displays.getPrimaryDisplay();
        if( d == nullptr ) return 0;
        // only when the component reaches the top of the screen
        return c.isShowing() && c.getScreenY() > d->totalArea.getY() + 4 ? 0 : d->safeAreaInsets.getTop();
       #else
        juce::ignoreUnused( c, fillsScreen );
        return 0;
       #endif
    }

}
