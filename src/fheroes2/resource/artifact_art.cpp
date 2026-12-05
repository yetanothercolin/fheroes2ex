// fheroes2ex artifact artwork. GPL-2.0-or-later.
#include "artifact_art.h"

#include <algorithm>
#include <iterator>

#include "artifact_art_data.h"
#include "image.h"
#include "zzlib.h"

namespace
{
    void addSpellOutline( fheroes2::Sprite & image )
    {
        // Match the outline color in the original SPELLS.ICN.
        constexpr uint8_t outlineColor = 114;
        fheroes2::Blit( fheroes2::CreateContour( image, outlineColor ), image );
    }

    bool decode( const fheroes2ex::art_data::Image & source, fheroes2::Sprite & image, const bool mapSprite = false )
    {
        const size_t pixels = static_cast<size_t>( source.width ) * source.height;
        const auto rgba = Compression::unzipData( source.data, source.size, pixels * 4 );
        if ( rgba.size() != pixels * 4 ) {
            return false;
        }
        image.resize( source.width, source.height );
        image.reset();
        image.setPosition( 0, 0 );
        for ( size_t i = 0; i < pixels; ++i ) {
            const auto * color = rgba.data() + i * 4;
            const bool shadow = color[0] == 0 && color[1] == 0 && color[2] == 0 && color[3] < 255;
            // The palette renderer has no partial opacity for colored pixels.
            // Reject faint map-art fringe instead of turning it into opaque speckles.
            if ( color[3] == 0 || ( mapSprite && !shadow && color[3] < 128 ) ) {
                continue;
            }
            // Match the native image loader's handling of translucent black shadows.
            if ( shadow ) {
                image.transform()[i] = 2;
            }
            else {
                image.image()[i] = fheroes2::GetColorId( color[0], color[1], color[2] );
                image.transform()[i] = 0;
            }
        }
        if ( mapSprite ) {
            // Native contour generation outlines the body, excluding ground shadows.
            // The supplied sprites have enough transparent padding to stay at 32x32.
            const auto contour = fheroes2::CreateContour( image, fheroes2::GetColorId( 30, 23, 18 ) );
            fheroes2::Blit( contour, image );
        }
        return true;
    }
}

namespace fheroes2ex
{
    bool loadSkillIcon( const int skill, const bool compact, fheroes2::Sprite & image )
    {
        const auto found = std::find_if( std::begin( art_data::skills ), std::end( art_data::skills ),
                                         [skill]( const auto & entry ) { return entry.id == skill; } );
        return found != std::end( art_data::skills ) && decode( compact ? found->compact : found->large, image );
    }

    bool loadArtifactPortrait( const int artifact, fheroes2::Sprite & image )
    {
        const auto found
            = std::find_if( std::begin( art_data::images ), std::end( art_data::images ), [artifact]( const auto & entry ) { return entry.id == artifact; } );
        return found != std::end( art_data::images ) && decode( found->portrait, image );
    }

    bool loadArtifactMapSprite( const int artifact, fheroes2::Sprite & image )
    {
        const auto found
            = std::find_if( std::begin( art_data::images ), std::end( art_data::images ), [artifact]( const auto & entry ) { return entry.id == artifact; } );
        return found != std::end( art_data::images ) && decode( found->map, image, true );
    }
    bool loadSpellIcon( const int spell, fheroes2::Sprite & image )
    {
        const auto found = std::find_if( std::begin( art_data::spells ), std::end( art_data::spells ), [spell]( const auto & entry ) { return entry.id == spell; } );
        fheroes2::Sprite art;
        if ( found == std::end( art_data::spells ) || !decode( found->icon, art ) ) {
            return false;
        }

        image.resize( art.width() + 2, art.height() + 2 );
        image.reset();
        image.setPosition( 0, 0 );
        fheroes2::Copy( art, 0, 0, image, 1, 1, art.width(), art.height() );
        addSpellOutline( image );
        return true;
    }

    bool loadSpellIndicator( const SpellIndicator indicator, fheroes2::Sprite & image )
    {
        const auto found = std::find_if( std::begin( art_data::indicators ), std::end( art_data::indicators ),
                                       [indicator]( const auto & entry ) { return entry.id == indicator; } );
        if ( found == std::end( art_data::indicators ) || !decode( found->icon, image ) ) {
            return false;
        }
        addSpellOutline( image );
        return true;
    }

}
