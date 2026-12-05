// fheroes2ex: building resource reconciliation. GPL-2.0-or-later.
#include "dialog_building_trade.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <vector>

#include "building_trade.h"
#include "cursor.h"
#include "dialog.h"
#include "game_assets.h"
#include "game_hotkeys.h"
#include "icn.h"
#include "image.h"
#include "localevent.h"
#include "monster.h"
#include "resource_trading.h"
#include "screen.h"
#include "settings.h"
#include "tools.h"
#include "translations.h"
#include "ui_button.h"
#include "ui_dialog.h"
#include "ui_keyboard.h"
#include "ui_text.h"
#include "ui_tool.h"
#include "ui_window.h"

namespace
{
    constexpr std::array<int, 7> resources{ Resource::WOOD, Resource::MERCURY, Resource::ORE, Resource::SULFUR, Resource::CRYSTAL, Resource::GEMS, Resource::GOLD };

    void centeredText( const std::string & text, const fheroes2::Rect & area, const fheroes2::FontType font = fheroes2::FontType::smallWhite() )
    {
        fheroes2::Text label( text, font );
        label.fitToOneRow( area.width );
        label.draw( area.x + ( area.width - label.width() ) / 2, area.y, fheroes2::Display::instance() );
    }

    void resourceCard( const fheroes2::Rect & area, const int resource, const std::string & amount, const bool selected, const bool reserved )
    {
        auto & display = fheroes2::Display::instance();
        const uint8_t border = fheroes2::GetColorId( selected ? 245 : 145, selected ? 175 : 115, selected ? 40 : 75 );
        fheroes2::DrawRect( display, area, border );
        const auto & sprite = Assets::getImage( Settings::Get().isEvilInterfaceEnabled() ? ICN::TRADPOSE : ICN::TRADPOST,
                                                       7 + Resource::getIconIcnIndex( resource ) );
        fheroes2::Blit( sprite, display, area.x + ( area.width - sprite.width() ) / 2, area.y + 3 );
        centeredText( amount, { area.x + 2, area.y + 39, area.width - 4, 12 } );
        if ( reserved ) {
            const uint8_t red = fheroes2::GetColorId( 235, 65, 35 );
            const int32_t x = area.x + area.width / 2;
            for ( int32_t d = -1; d <= 1; ++d ) {
                fheroes2::DrawLine( display, { x - 12 + d, area.y + 7 }, { x + 12 + d, area.y + 30 }, red );
                fheroes2::DrawLine( display, { x + 12 + d, area.y + 7 }, { x - 12 + d, area.y + 30 }, red );
            }
        }
    }

    void arrow( const fheroes2::Rect & area, const bool up )
    {
        auto & display = fheroes2::Display::instance();
        const uint8_t color = fheroes2::GetColorId( 225, 190, 100 );
        fheroes2::DrawRect( display, area, fheroes2::GetColorId( 145, 115, 75 ) );
        for ( int32_t row = 0; row < 6; ++row ) {
            fheroes2::Fill( display, area.x + area.width / 2 - row, area.y + 4 + ( up ? row : 5 - row ), row * 2 + 1, 1, color );
        }
    }
}

namespace fheroes2
{
    static bool showTrade( BuildingTrade & plan, const std::string & purchase, const std::string & confirmation,
                           const Monster * monster = nullptr, uint32_t * count = nullptr, const uint32_t availableCount = 0 )
    {
        auto & display = Display::instance();
        auto & events = LocalEvent::Get();
        const CursorRestorer cursor( true, ::Cursor::POINTER );
        const int32_t offset = count == nullptr ? 0 : 40;
        StandardWindow window( 570, 355 + offset, true );
        const Rect frame = window.activeArea();
        const Rect area( frame.x, frame.y + offset, frame.width, frame.height - offset );
        const Image background = Crop( display, frame.x, frame.y, frame.width, frame.height );
        ButtonSprite buttonBuild, buttonCancel, buttonAuto, buttonClear;
        window.renderTextAdaptedButtonSprite( buttonBuild, confirmation.empty() ? _( "BUILD" ) : confirmation.c_str(), { 18, 8 }, StandardWindow::Padding::BOTTOM_LEFT );
        window.renderTextAdaptedButtonSprite( buttonCancel, _( "CANCEL" ), { 18, 8 }, StandardWindow::Padding::BOTTOM_RIGHT );
        window.renderTextAdaptedButtonSprite( buttonAuto, _( "AUTO" ), { 172, 8 }, StandardWindow::Padding::BOTTOM_LEFT );
        window.renderTextAdaptedButtonSprite( buttonClear, _( "CLEAR" ), { 277, 8 }, StandardWindow::Padding::BOTTOM_LEFT );
        ButtonSprite buttonMax;
        const Rect countArea( frame.x + 215, frame.y + 34, 90, 20 );
        const Rect countDown( frame.x + 184, frame.y + 34, 22, 17 );
        const Rect countUp( frame.x + 314, frame.y + 34, 22, 17 );
        std::string typedCount;
        std::vector<std::pair<int, Rect>> requestAreas;
        std::array<Rect, 7> cards, up, down;
        uint32_t maximum = count != nullptr ? plan.maxAffordableCount( monster->GetCost(), availableCount ) : 0;
        if ( count != nullptr ) {
            *count = maximum;
            plan.setCost( monster->GetCost() * maximum );
        }
        bool autoEnabled = true;
        std::string message;
        const auto updateAutoAssignment = [&]() {
            message.clear();
            if ( autoEnabled && !plan.autoAssign() ) {
                message = _( "Cannot cover the cost with the unreserved resources." );
            }
        };
        updateAutoAssignment();
        int selected = plan.requests().empty() ? 0 : plan.requests().front().id;

        const auto draw = [&]() {
            Copy( background, 0, 0, display, frame );
            centeredText( purchase, { frame.x + 8, frame.y + 6, frame.width - 16, 20 }, FontType::normalYellow() );
            if ( count != nullptr ) {
                centeredText( _( "Troops" ), { frame.x + 80, frame.y + 36, 95, 20 }, FontType::normalWhite() );
                DrawRect( display, countArea, GetColorId( 145, 115, 75 ) );
                centeredText( std::to_string( *count ), countArea, FontType::normalYellow() );
                if ( *count > 0 ) arrow( countDown, false );
                if ( *count < availableCount ) arrow( countUp, true );
                window.renderTextAdaptedButtonSprite( buttonMax, *count == maximum ? _( "MIN" ) : _( "MAX" ),
                                                       { 365, 29 }, StandardWindow::Padding::TOP_LEFT );
            }
            centeredText( _( "Choose a resource you need, then add trades." ), { area.x + 8, area.y + 31, area.width - 16, 14 } );
            std::vector<std::pair<int, bool>> requests;
            if ( plan.cost().gold > plan.initialFunds().gold ) {
                requests.emplace_back( 0, false );
            }
            for ( const auto & request : plan.requests() ) {
                if ( request.id != 0 ) {
                    requests.emplace_back( request.id, request.completion );
                }
            }
            std::stable_sort( requests.begin(), requests.end(), []( const auto & a, const auto & b ) { return a.second < b.second; } );
            if ( plan.cost().gold <= plan.initialFunds().gold && ( plan.remaining( 0 ) > 0 || plan.assigned( 0, Resource::WOOD ) > 0
                 || std::any_of( plan.requests().begin(), plan.requests().end(), []( const auto & request ) { return request.id == 0 && !request.lots.empty(); } ) ) ) {
                requests.emplace_back( 0, true );
            }
            if ( std::none_of( requests.begin(), requests.end(), [&]( const auto & request ) { return request.first == selected; } ) ) {
                selected = requests.empty() ? 0 : requests.front().first;
            }
            requestAreas.clear();
            const int32_t width = std::min<int32_t>( 56, ( area.width - 30 ) / std::max<int32_t>( 1, static_cast<int32_t>( requests.size() ) ) - 3 );
            int32_t x = area.x + 12;
            bool completion = false;
            for ( const auto & item : requests ) {
                if ( item.second && !completion ) {
                    completion = true;
                    DrawLine( display, { x - 3, area.y + 49 }, { x - 3, area.y + 126 }, GetColorId( 245, 175, 40 ) );
                }
                const int id = item.first;
                const auto request = std::find_if( plan.requests().begin(), plan.requests().end(), [id]( const auto & entry ) { return entry.id == id; } );
                const int resource = id == 0 ? Resource::GOLD : request->resource;
                const Rect rect( x, area.y + 68, width, 56 );
                centeredText( item.second ? _( "Complete" ) : _( "Need" ), { x, area.y + 52, width, 12 } );
                resourceCard( rect, resource, std::to_string( plan.remaining( id ) ), id == selected, false );
                requestAreas.emplace_back( id, rect );
                x += width + 3;
            }

            const int target = selected == 0 ? Resource::GOLD
                             : std::find_if( plan.requests().begin(), plan.requests().end(), [&]( const auto & request ) { return request.id == selected; } )->resource;
            centeredText( _( "Available after payment" ), { area.x + 12, area.y + 139, 434, 14 } );
            const Funds available = plan.available();
            for ( size_t i = 0; i < resources.size(); ++i ) {
                const int resource = resources[i];
                x = area.x + 12 + static_cast<int32_t>( i ) * 62;
                cards[i] = { x, area.y + 188, 56, 56 };
                up[i] = { x + 17, area.y + 167, 22, 17 };
                down[i] = { x + 17, area.y + 248, 22, 17 };
                resourceCard( cards[i], resource, std::to_string( available.Get( resource ) ), false, plan.isReserved( resource ) );
                if ( plan.canAssign( selected, resource ) ) {
                    arrow( up[i], true );
                }
                if ( !plan.isReserved( resource ) && plan.assigned( selected, resource ) > 0 ) {
                    arrow( down[i], false );
                }
                const int32_t assigned = plan.assigned( selected, resource );
                if ( resource != target && plan.markets() > 0 && !plan.isReserved( resource ) ) {
                    const uint32_t rate = getTradeCost( plan.markets(), resource, target );
                    const uint64_t lotCount = static_cast<uint64_t>( std::max( 1, assigned ) );
                    const uint64_t input = target == Resource::GOLD ? lotCount : lotCount * rate;
                    const uint64_t output = target == Resource::GOLD ? lotCount * rate : lotCount;
                    centeredText( std::to_string( input ) + " -> " + std::to_string( output ), { x, area.y + 270, 56, 12 },
                                  assigned > 0 ? FontType::smallYellow() : FontType::smallWhite() );
                }
            }
            if ( message.empty() ) {
                std::string shortcuts = count != nullptr ? _( "%{maxKey}: Max/Min. %{autoKey}: Auto. %{clearKey}: Clear." )
                                                         : _( "%{autoKey}: Auto. %{clearKey}: Clear." );
                if ( count != nullptr ) {
                    StringReplace( shortcuts, "%{maxKey}", Game::getHotKeyNameByEventId( Game::HotKeyEvent::DEFAULT_MAX_MIN ) );
                }
                StringReplace( shortcuts, "%{autoKey}", Game::getHotKeyNameByEventId( Game::HotKeyEvent::TRADE_AUTO ) );
                StringReplace( shortcuts, "%{clearKey}", Game::getHotKeyNameByEventId( Game::HotKeyEvent::TRADE_CLEAR ) );
                centeredText( shortcuts, { area.x + 8, area.y + 289, area.width - 16, 12 } );
            }
            else {
                centeredText( message, { area.x + 8, area.y + 289, area.width - 16, 12 } );
            }
            plan.complete() && ( count == nullptr || *count > 0 ) ? buttonBuild.enable() : buttonBuild.disable();
            buttonBuild.draw();
            buttonCancel.draw();
            if ( autoEnabled ) {
                buttonAuto.press();
            }
            else {
                buttonAuto.release();
            }
            buttonAuto.draw();
            buttonClear.draw();
            display.render();
        };
        draw();
        while ( events.HandleEvents() ) {
            buttonBuild.drawOnState( events.isMouseLeftButtonPressedInArea( buttonBuild.area() ) );
            buttonCancel.drawOnState( events.isMouseLeftButtonPressedInArea( buttonCancel.area() ) );
            buttonAuto.drawOnState( autoEnabled || events.isMouseLeftButtonPressedInArea( buttonAuto.area() ) );
            buttonClear.drawOnState( events.isMouseLeftButtonPressedInArea( buttonClear.area() ) );
            if ( count != nullptr ) buttonMax.drawOnState( events.isMouseLeftButtonPressedInArea( buttonMax.area() ) );
            if ( events.MouseClickLeft( buttonCancel.area() ) || Game::HotKeyPressEvent( Game::HotKeyEvent::DEFAULT_CANCEL ) ) {
                events.reset();
                return false;
            }
            if ( buttonBuild.isEnabled() && ( events.MouseClickLeft( buttonBuild.area() ) || Game::HotKeyPressEvent( Game::HotKeyEvent::DEFAULT_OKAY ) ) ) {
                events.reset();
                return true;
            }
            bool changed = false;
            if ( count != nullptr ) {
                uint32_t value = *count;
                if ( const auto typed = processIntegerValueTyping( 0, static_cast<int32_t>( availableCount ), typedCount ); typed ) {
                    value = static_cast<uint32_t>( *typed );
                }
                else if ( events.MouseClickLeft( countArea ) ) {
                    int32_t input = static_cast<int32_t>( value );
                    openVirtualNumpad( input, 0, static_cast<int32_t>( availableCount ) );
                    value = static_cast<uint32_t>( input );
                    typedCount.clear();
                    changed = true;
                }
                else if ( events.MouseClickLeft( buttonMax.area() ) || Game::HotKeyPressEvent( Game::HotKeyEvent::DEFAULT_MAX_MIN ) ) {
                    value = value == maximum ? std::min( 1U, maximum ) : maximum;
                    typedCount.clear();
                }
                else if ( ( events.MouseClickLeft( countUp ) || Game::HotKeyPressEvent( Game::HotKeyEvent::DEFAULT_UP ) ) && value < availableCount ) {
                    ++value;
                    typedCount.clear();
                }
                else if ( ( events.MouseClickLeft( countDown ) || Game::HotKeyPressEvent( Game::HotKeyEvent::DEFAULT_DOWN ) ) && value > 0 ) {
                    --value;
                    typedCount.clear();
                }
                if ( value != *count ) {
                    *count = value;
                    plan.setCost( monster->GetCost() * value );
                    updateAutoAssignment();
                    changed = true;
                }
            }
            if ( events.MouseClickLeft( buttonAuto.area() ) || Game::HotKeyPressEvent( Game::HotKeyEvent::TRADE_AUTO ) ) {
                autoEnabled = true;
                updateAutoAssignment();
                changed = true;
            }
            else if ( events.MouseClickLeft( buttonClear.area() ) || Game::HotKeyPressEvent( Game::HotKeyEvent::TRADE_CLEAR ) ) {
                autoEnabled = false;
                plan.clearAllocations();
                message.clear();
                changed = true;
            }
            for ( const auto & request : requestAreas ) {
                if ( events.MouseClickLeft( request.second ) ) {
                    selected = request.first;
                    changed = true;
                }
            }
            for ( size_t i = 0; i < resources.size(); ++i ) {
                const int resource = resources[i];
                if ( events.MouseClickLeft( cards[i] ) ) {
                    plan.toggleReserved( resource );
                    if ( count != nullptr ) maximum = plan.maxAffordableCount( monster->GetCost(), availableCount );
                    updateAutoAssignment();
                    changed = true;
                }
                else if ( events.MouseClickLeft( up[i] ) && plan.assign( selected, resource ) ) {
                    autoEnabled = false;
                    message.clear();
                    changed = true;
                }
                else if ( events.MouseClickLeft( down[i] ) && !plan.isReserved( resource ) ) {
                    if ( plan.unassign( selected, resource ) ) {
                        autoEnabled = false;
                        message.clear();
                        changed = true;
                    }
                }
                else if ( events.isMouseRightButtonPressedInArea( cards[i] ) ) {
                    showStandardTextMessage( Resource::String( resource ), _( "Up adds one exchange lot. Down removes one. Click the frame to reserve this resource from trading." ), Dialog::ZERO );
                    changed = true;
                }
            }
            if ( changed ) {
                draw();
            }
        }
        return false;
    }

    bool showBuildingTrade( BuildingTrade & plan, const std::string & purchase, const std::string & confirmation )
    {
        return showTrade( plan, purchase, confirmation );
    }

    bool showRecruitmentTrade( BuildingTrade & plan, const Monster & monster, uint32_t & count, const uint32_t available )
    {
        uint32_t limit = std::min<uint32_t>( available, std::numeric_limits<int32_t>::max() );
        const Funds unitCost = monster.GetCost();
        Resource::forEach( Resource::ALL, [&]( const int resource ) {
            if ( unitCost.Get( resource ) > 0 ) limit = std::min<uint32_t>( limit, std::numeric_limits<int32_t>::max() / unitCost.Get( resource ) );
        } );
        if ( count > limit ) {
            count = limit;
            plan.setCost( unitCost * count );
        }
        return showTrade( plan, monster.GetMultiName(), _( "RECRUIT" ), &monster, &count, limit );
    }
}
