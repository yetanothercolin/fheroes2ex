// fheroes2ex: ruleset dropdown shared by menu options and scenario setup. GPL-2.0-or-later.
#include "dialog_ruleset.h"

#include <algorithm>

#include "dialog.h"
#include "game_assets.h"
#include "game_hotkeys.h"
#include "icn.h"
#include "image.h"
#include "localevent.h"
#include "scenario_rules.h"
#include "screen.h"
#include "settings.h"
#include "translations.h"
#include "ui_dialog.h"
#include "ui_text.h"

namespace
{
    constexpr int32_t rowHeight = 24;

    void drawRow( const fheroes2::Rect & area, const std::string & name, const bool highlighted, const int32_t rightInset )
    {
        auto & display = fheroes2::Display::instance();
        const int icn = Settings::Get().isEvilInterfaceEnabled() ? ICN::DROPLISL_EVIL : ICN::DROPLISL;
        const auto & background = Assets::getImage( icn, 0 );
        const auto image = fheroes2::Stretch( background, 0, 0, background.width(), background.height(), area.width, area.height );
        fheroes2::Copy( image, 0, 0, display, area );
        fheroes2::Text text( name, highlighted ? fheroes2::FontType::normalYellow() : fheroes2::FontType::normalWhite() );
        text.fitToOneRow( area.width - rightInset - 12 );
        text.draw( area.x + 6, area.y + ( area.height - text.height() ) / 2, display );
    }
}

namespace fheroes2ex
{
    void drawRulesetSelect( const fheroes2::Rect & area, const std::vector<RulesetChoice> & choices, const std::string & selected )
    {
        const auto it = std::find_if( choices.begin(), choices.end(), [&]( const auto & choice ) { return choice.id == selected; } );
        drawRow( area, it == choices.end() ? _( "Original rules" ) : it->name, false, 26 );
        const int icn = Settings::Get().isEvilInterfaceEnabled() ? ICN::DROPLISL_EVIL : ICN::DROPLISL;
        const auto & arrow = Assets::getImage( icn, 1 );
        fheroes2::Blit( arrow, fheroes2::Display::instance(), area.x + area.width - arrow.width(), area.y + ( area.height - arrow.height() ) / 2 );
    }

    std::optional<std::string> selectRuleset( const fheroes2::Rect & area, const std::vector<RulesetChoice> & choices, const std::string & selected )
    {
        if ( choices.empty() ) {
            return std::nullopt;
        }
        auto & display = fheroes2::Display::instance();
        auto & events = LocalEvent::Get();
        const auto current = std::find_if( choices.begin(), choices.end(), [&]( const auto & choice ) { return choice.id == selected; } );
        int32_t highlighted = current == choices.end() ? 0 : static_cast<int32_t>( std::distance( choices.begin(), current ) );
        const int32_t count = static_cast<int32_t>( choices.size() );
        const int32_t visible = std::min( count, 8 );
        int32_t first = std::clamp( highlighted - visible / 2, 0, count - visible );
        const int32_t height = rowHeight * visible + 2;
        const int32_t y = area.y + area.height + height <= display.height() - 4 ? area.y + area.height : area.y - height;
        const fheroes2::Rect popup( area.x, y, area.width, height );
        fheroes2::ImageRestorer restorer( display, popup.x, popup.y, popup.width, popup.height );
        const auto draw = [&]() {
            for ( int32_t row = 0; row < visible; ++row ) {
                const fheroes2::Rect item( popup.x + 1, popup.y + 1 + row * rowHeight, popup.width - 2, rowHeight );
                drawRow( item, choices[first + row].name, highlighted == first + row, count > visible ? 18 : 0 );
            }
            fheroes2::DrawRect( display, popup, 115 );
            if ( first > 0 ) {
                fheroes2::Text( "^", fheroes2::FontType::normalWhite() ).draw( popup.x + popup.width - 15, popup.y + 4, display );
            }
            if ( first + visible < count ) {
                fheroes2::Text( "v", fheroes2::FontType::normalWhite() ).draw( popup.x + popup.width - 15, popup.y + popup.height - rowHeight + 3, display );
            }
            display.render( popup );
        };
        draw();
        auto previousMouse = events.getMouseCursorPos();
        std::optional<std::string> result;
        while ( events.HandleEvents() ) {
            const auto mouse = events.getMouseCursorPos();
            bool redraw = false;
            if ( Game::HotKeyPressEvent( Game::HotKeyEvent::DEFAULT_CANCEL ) || events.MouseClickRight() ) {
                break;
            }
            if ( events.MouseClickLeft() ) {
                if ( !( popup & mouse ) ) {
                    break;
                }
                const int32_t row = std::clamp( ( mouse.y - popup.y - 1 ) / rowHeight, 0, visible - 1 );
                if ( mouse.x >= popup.x + popup.width - 18 && row == 0 && first > 0 ) {
                    --first;
                    redraw = true;
                }
                else if ( mouse.x >= popup.x + popup.width - 18 && row == visible - 1 && first + visible < count ) {
                    ++first;
                    redraw = true;
                }
                else {
                    result = choices[first + row].id;
                    break;
                }
            }
            if ( events.isKeyPressed( fheroes2::Key::KEY_UP ) ) {
                highlighted = std::max( 0, highlighted - 1 );
                first = std::min( first, highlighted );
                redraw = true;
            }
            else if ( events.isKeyPressed( fheroes2::Key::KEY_DOWN ) ) {
                highlighted = std::min( count - 1, highlighted + 1 );
                first = std::max( first, highlighted - visible + 1 );
                redraw = true;
            }
            else if ( Game::HotKeyPressEvent( Game::HotKeyEvent::DEFAULT_OKAY ) ) {
                result = choices[highlighted].id;
                break;
            }
            if ( events.isMouseWheelUpInArea( popup ) && first > 0 ) {
                --first;
                redraw = true;
            }
            else if ( events.isMouseWheelDownInArea( popup ) && first + visible < count ) {
                ++first;
                redraw = true;
            }
            if ( ( popup & mouse ) && mouse != previousMouse ) {
                highlighted = first + std::clamp( ( mouse.y - popup.y - 1 ) / rowHeight, 0, visible - 1 );
                redraw = true;
            }
            highlighted = std::clamp( highlighted, first, first + visible - 1 );
            previousMouse = mouse;
            if ( redraw ) {
                draw();
            }
        }
        restorer.restore();
        display.render( popup );
        // Do not let a selecting Enter/click also start the scenario or close its parent window.
        events.reset();
        if ( result ) {
            const auto choice = std::find_if( choices.begin(), choices.end(), [&]( const auto & entry ) { return entry.id == *result; } );
            if ( choice != choices.end() && !choice->path.empty() ) {
                std::string error;
                if ( !ScenarioRules::validateFile( choice->path, error ) ) {
                    fheroes2::showStandardTextMessage( _( "Cannot load ruleset" ), error, Dialog::OK );
                    return std::nullopt;
                }
            }
        }
        return result;
    }
}
