/***************************************************************************
 *   fheroes2: https://github.com/ihhub/fheroes2                           *
 *   Copyright (C) 2019 - 2026                                             *
 *                                                                         *
 *   Free Heroes2 Engine: http://sourceforge.net/projects/fheroes2         *
 *   Copyright (C) 2009 by Andrey Afletdinov <fheroes2@gmail.com>          *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 *   This program is distributed in the hope that it will be useful,       *
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of        *
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the         *
 *   GNU General Public License for more details.                          *
 *                                                                         *
 *   You should have received a copy of the GNU General Public License     *
 *   along with this program; if not, write to the                         *
 *   Free Software Foundation, Inc.,                                       *
 *   59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.             *
 ***************************************************************************/

#include <optional>

#include "building_trade.h"
#include "castle.h"
#include "cursor.h"
#include "dialog.h" // IWYU pragma: associated
#include "dialog_building_trade.h"
#include "game_assets.h"
#include "icn.h"
#include "image.h"
#include "kingdom.h"
#include "localevent.h"
#include "math_base.h"
#include "payment.h"
#include "resource.h"
#include "screen.h"
#include "translations.h"
#include "ui_button.h"
#include "ui_text.h"

bool Dialog::BuyBoat( const Castle & castle )
{
    fheroes2::Display & display = fheroes2::Display::instance();

    // setup cursor
    const CursorRestorer cursorRestorer( true, Cursor::POINTER );

    const Funds cost = PaymentConditions::BuyBoat();
    const Kingdom & kingdom = castle.GetKingdom();
    const bool canLaunch = castle.AllowBuyBoat( false );
    const bool canBuy = canLaunch && kingdom.AllowPayment( cost );
    std::optional<fheroes2::BuildingTrade> trade;
    if ( canLaunch && !canBuy ) {
        const uint32_t markets = fheroes2::getMarketplaceCount( kingdom );
        if ( markets > 0 ) {
            trade.emplace( kingdom.GetFunds(), cost, markets );
            if ( !trade->autoAssign( false ) ) {
                trade.reset();
            }
        }
    }

    Resource::BoxSprite rbs( cost, fheroes2::boxAreaWidthPx );

    const fheroes2::Sprite & sprite = Assets::getImage( ICN::BOATWIND, 0 );
    fheroes2::Text text{ _( "Build a new ship:" ), fheroes2::FontType::normalWhite() };
    const int spacer = 10;

    Dialog::FrameBox box( text.height() + spacer + sprite.height() + spacer + text.height() + spacer + rbs.GetArea().height - 20, true );

    const fheroes2::Rect & box_rt = box.GetArea();
    fheroes2::Point dst_pt( box_rt.x + ( box_rt.width - text.width() ) / 2, box_rt.y );
    text.draw( dst_pt.x, dst_pt.y + 2, display );

    dst_pt.x = box_rt.x + ( box_rt.width - sprite.width() ) / 2;
    dst_pt.y = box_rt.y + text.height() + spacer;
    fheroes2::Blit( sprite, display, dst_pt.x, dst_pt.y );

    text.set( _( "Resource cost:" ), fheroes2::FontType::normalWhite() );
    dst_pt.x = box_rt.x + ( box_rt.width - text.width() ) / 2;
    dst_pt.y = dst_pt.y + sprite.height() + spacer;
    text.draw( dst_pt.x, dst_pt.y + 2, display );

    rbs.SetPos( box_rt.x, dst_pt.y + spacer );
    rbs.Redraw();

    // buttons
    fheroes2::ButtonGroup buttonGroup( box_rt, ( trade ? Dialog::TRADE : Dialog::OK ) | Dialog::CANCEL );
    fheroes2::ButtonBase & buttonOkay = buttonGroup.button( 0 );

    if ( !canBuy && !trade ) {
        buttonOkay.press();
        buttonOkay.disable();
    }

    buttonGroup.draw();
    display.render();

    LocalEvent & le = LocalEvent::Get();

    // message loop
    while ( le.HandleEvents() ) {
        const int result = buttonGroup.processEvents();
        if ( result == Dialog::CANCEL ) {
            break;
        }
        if ( result == Dialog::OK ) {
            return castle.BuyBoat();
        }
        if ( result == Dialog::TRADE ) {
            if ( fheroes2::showBuildingTrade( *trade, _( "Boat" ) ) ) {
                return castle.BuyBoat( &*trade );
            }
            display.render();
        }
    }

    return false;
}
