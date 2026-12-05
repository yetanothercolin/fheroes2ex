// fheroes2ex: exercise actual allocation controls without opening a native window. GPL-2.0-or-later.
#include <SDL.h>
#include <cstdlib>
#include <iostream>
#include <stdexcept>

#include "agg.h"
#include "building_trade.h"
#include "army_troop.h"
#include "castle.h"
#include "dialog.h"
#include "dialog_building_trade.h"
#include "game.h"
#include "game_hotkeys.h"
#include "game_init.h"
#include "h2d.h"
#include "image_palette.h"
#include "image_tool.h"
#include "kingdom.h"
#include "localevent.h"
#include "map_format_info.h"
#include "maps_tiles.h"
#include "players.h"
#include "race.h"
#include "screen.h"
#include "settings.h"
#include "ui_text.h"
#include "world.h"

namespace
{
    void check( const bool value, const char * message )
    {
        if ( !value ) throw std::runtime_error( message );
    }
    void click( const int x, const int y )
    {
        SDL_Event event{};
        event.type = SDL_MOUSEMOTION; event.motion.x = x; event.motion.y = y;
        check( SDL_PushEvent( &event ) == 1, "queue motion" );
        event = {}; event.type = SDL_MOUSEBUTTONDOWN; event.button.button = SDL_BUTTON_LEFT;
        event.button.state = SDL_PRESSED; event.button.x = x; event.button.y = y;
        check( SDL_PushEvent( &event ) == 1, "queue press" );
        event.type = SDL_MOUSEBUTTONUP; event.button.state = SDL_RELEASED;
        check( SDL_PushEvent( &event ) == 1, "queue release" );
    }
    void key( const SDL_Keycode code )
    {
        SDL_Event event{}; event.type = SDL_KEYDOWN; event.key.state = SDL_PRESSED; event.key.keysym.sym = code;
        check( SDL_PushEvent( &event ) == 1, "queue key" );
        event.type = SDL_KEYUP; event.key.state = SDL_RELEASED;
        check( SDL_PushEvent( &event ) == 1, "queue key release" );
    }
}

int main()
{
    if ( std::getenv( "FHEROES2_DATA" ) == nullptr ) return 77;
    try {
        SDL_setenv( "SDL_VIDEODRIVER", "dummy", 1 );
        check( SDL_Init( SDL_INIT_VIDEO | SDL_INIT_TIMER ) == 0, "initialize dummy video" );
        Settings::Get().SetProgramPath( FHEROES2EX_SOURCE_DIR "/fheroes2ex" );
        AGG::AGGInitializer agg;
        fheroes2::h2d::H2DInitializer h2d;
        fheroes2::setGamePalette( AGG::getDataFromAggFile( "KB.PAL", false ) );
        auto & display = fheroes2::Display::instance();
        display.fheroes2::Image::resize( 640, 480 ); display.reset();
        Game::initTranslations();
        Game::setHotKeyForEvent( Game::HotKeyEvent::DEFAULT_OKAY, fheroes2::Key::KEY_ENTER );
        Game::setHotKeyForEvent( Game::HotKeyEvent::DEFAULT_CANCEL, fheroes2::Key::KEY_ESCAPE );
        Game::setHotKeyForEvent( Game::HotKeyEvent::TRADE_AUTO, fheroes2::Key::KEY_A );
        Game::setHotKeyForEvent( Game::HotKeyEvent::TRADE_CLEAR, fheroes2::Key::KEY_C );
        Game::setHotKeyForEvent( Game::HotKeyEvent::DEFAULT_MAX_MIN, fheroes2::Key::KEY_M );
        Funds funds; funds.wood = 4; funds.mercury = 2; funds.crystal = 2; funds.gems = 1;
        fheroes2::BuildingTrade plan( funds, Funds( Resource::SULFUR, 1 ), 8 );
        int phase = 0;
        display.subscribe( {}, [&]() {
            if ( phase == 0 ) {
                phase = 1;
                click( 78, 277 ); // Wood frame: reserve it.
            }
            else if ( phase == 1 && plan.isReserved( Resource::WOOD ) ) {
                phase = 2;
                key( SDLK_a ); // Auto, to the right of the resource row.
            }
            else if ( phase == 2 && plan.complete() ) {
                phase = 3;
                fheroes2::Save( display, "/tmp/fheroes2ex-building-trade.bmp" );
                key( SDLK_ESCAPE );
            }
        } );
        check( !fheroes2::showBuildingTrade( plan, "Red Tower" ), "cancel remains available after Auto" );
        display.subscribe( {}, {} );
        check( phase == 3 && plan.complete() && plan.isReserved( Resource::WOOD ) && plan.finalFunds().wood == 4 && plan.finalFunds().gold == 8,
               "frame reservation and Auto allocate without confirmation" );

        Troop archers( Monster( Monster::ARCHER ), 10 );
        funds.Reset(); funds.mercury = 100;
        fheroes2::BuildingTrade upgrade( funds, archers.GetTotalUpgradeCost(), 8 );
        Game::setHotKeyForEvent( Game::HotKeyEvent::ARMY_UPGRADE_TROOP, fheroes2::Key::KEY_U );
        phase = 0;
        LocalEvent::Get().reset();
        display.subscribe( {}, [&]() {
            if ( phase == 0 ) { phase = 1; key( SDLK_u ); }
            else if ( phase == 1 ) { phase = 2; key( SDLK_RETURN ); } // Trade from insufficient-resources dialog.
            else if ( phase == 2 ) { phase = 3; key( SDLK_a ); } // Auto only assigns.
            else if ( phase == 3 && upgrade.complete() ) {
                phase = 4;
                fheroes2::Save( display, "/tmp/fheroes2ex-upgrade-trade.bmp" );
                key( SDLK_RETURN ); // Explicit Upgrade confirmation.
            }
        } );
        check( Dialog::ArmyInfo( archers, Dialog::BUTTONS | Dialog::UPGRADE | Dialog::UPGRADE_DISABLE, false, 0, &upgrade ) == Dialog::UPGRADE
               && phase == 4 && upgrade.complete() && archers.GetID() == Monster::ARCHER,
               "insufficient-resources Trade opens allocation and returns an upgrade only after confirmation" );
        display.subscribe( {}, {} );

        for ( const uint32_t markets : { 0U, 8U } ) {
            fheroes2::BuildingTrade cancelled( funds, archers.GetTotalUpgradeCost(), markets );
            phase = 0;
            LocalEvent::Get().reset();
            display.subscribe( {}, [&]() {
                if ( phase == 0 ) { phase = 1; key( SDLK_u ); }
                else if ( phase == 1 ) { phase = 2; key( markets > 0 ? SDLK_RETURN : SDLK_ESCAPE ); }
                else if ( phase == 2 || ( markets > 0 && phase == 3 ) ) { ++phase; key( SDLK_ESCAPE ); }
            } );
            check( Dialog::ArmyInfo( archers, Dialog::BUTTONS | Dialog::UPGRADE | Dialog::UPGRADE_DISABLE, false, 0, &cancelled ) == Dialog::CANCEL
                   && cancelled.initialFunds() == funds && archers.GetID() == Monster::ARCHER,
                   "cancelling trade or the no-market warning leaves the upgrade untouched" );
            display.subscribe( {}, {} );
        }
        phase = 0;
        LocalEvent::Get().reset();
        display.subscribe( {}, [&]() {
            if ( phase++ == 0 ) key( SDLK_RETURN );
        } );
        check( fheroes2::showBuildingTrade( plan, "Red Tower" ), "explicit confirmation accepts a complete quote" );
        display.subscribe( {}, {} );

        funds.Reset(); funds.wood = 4; funds.mercury = 2;
        fheroes2::BuildingTrade manual( funds, Funds( Resource::SULFUR, 1 ), 8 );
        phase = 0;
        display.subscribe( {}, [&]() {
            if ( phase == 0 ) {
                check( manual.complete(), "Auto is applied when opening trade" );
                phase = -1; key( SDLK_c );
            }
            else if ( phase == -1 && !manual.complete() ) { phase = 1; click( 78, 237 ); } // Wood up arrow.
            else if ( phase == 1 && manual.requests().size() == 2 ) { phase = 2; click( 136, 158 ); } // Appended wood requirement.
            else if ( phase == 2 ) { phase = 3; click( 146, 237 ); } // Mercury up arrow.
            else if ( phase == 3 && manual.complete() ) {
                phase = 4;
                fheroes2::Save( display, "/tmp/fheroes2ex-building-trade-completion.bmp" );
                key( SDLK_ESCAPE );
            }
        } );
        check( !fheroes2::showBuildingTrade( manual, "Red Tower" ) && phase == 4 && manual.complete(), "manual arrows fund an appended common-lot requirement" );
        display.subscribe( {}, {} );
        const Monster giant( Monster::GIANT );
        funds.Reset(); funds.gold = giant.GetCost().gold; funds.gems = 1; funds.mercury = 40;
        uint32_t count = 1;
        fheroes2::BuildingTrade recruitment( funds, giant.GetCost(), 8 );
        const uint32_t maximum = recruitment.maxAffordableCount( giant.GetCost(), 20 );
        check( maximum > 1, "recruitment fixture affords multiple troops through trade" );
        phase = 0;
        LocalEvent::Get().reset();
        display.subscribe( {}, [&]() {
            switch ( phase++ ) {
            case 0:
                check( count == maximum && recruitment.complete(), "trade opens at a funded maximum" );
                key( SDLK_m );
                break;
            case 1:
                check( count == 1 && recruitment.complete(), "M at max selects the minimum" );
                key( SDLK_m );
                break;
            case 2:
                check( count == maximum && recruitment.complete(), "Auto funds the increased count" );
                key( SDLK_c );
                break;
            case 3:
                check( !recruitment.complete(), "Clear releases the allocation" );
                key( SDLK_m );
                break;
            case 4:
                check( count == 1, "M still selects the minimum after Clear" );
                key( SDLK_m );
                break;
            case 5:
                check( count == maximum && !recruitment.complete(), "quantity changes do not assign lots after Clear" );
                key( SDLK_a );
                break;
            case 6:
                check( recruitment.complete() && recruitment.assigned( 0, Resource::MERCURY ) > 0, "Auto again uses mercury for gold" );
                click( 140, 339 ); // Remove a mercury lot from the selected gold shortage.
                break;
            case 7:
                key( SDLK_m );
                break;
            case 8:
                key( SDLK_m );
                break;
            case 9:
                check( count == maximum && !recruitment.complete(), "editing a lot leaves Auto off as the quantity changes" );
                key( SDLK_ESCAPE );
                break;
            default:
                break;
            }
        } );
        check( !fheroes2::showRecruitmentTrade( recruitment, giant, count, 20 ) && phase == 10,
               "recruitment quotes remain reviewable and can be cancelled" );
        display.subscribe( {}, {} );

        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        Settings::Get().SetCurrentColor( PlayerColor::BLUE );
        world.generateUninitializedMap( 36 );
        for ( size_t i = 0; i < world.getSize(); ++i ) world.getTile( static_cast<int32_t>( i ) ).setIndex( static_cast<int32_t>( i ) );
        Castle castle( 2, 2, Race::KNGT );
        castle.SetColor( PlayerColor::BLUE );
        Maps::Map_Format::CastleMetadata metadata;
        metadata.customBuildings = true;
        metadata.builtBuildings = { BUILD_CASTLE, BUILD_MARKETPLACE, DWELLING_MONSTER2 };
        castle.loadFromResurrectionMap( metadata );
        auto & kingdom = world.GetKingdom( PlayerColor::BLUE );
        kingdom.AddCastle( &castle );
        kingdom.OddFundsResource( kingdom.GetFunds() );
        kingdom.AddFundsResource( Funds( Resource::MERCURY, 100 ) );
        const Funds beforeRecruitment = kingdom.GetFunds();
        fheroes2::BuildingTrade expected( beforeRecruitment, Funds(), 1 );
        const uint32_t recruitMax = expected.maxAffordableCount( archers.GetCost(), 20 );
        std::optional<fheroes2::BuildingTrade> quoted;
        phase = 0;
        LocalEvent::Get().reset();
        display.subscribe( {}, [&]() {
            if ( phase == 0 ) {
                phase = 1;
                fheroes2::Save( display, "/tmp/fheroes2ex-recruitment.bmp" );
                click( 320, 350 ); // Trade between Okay and Cancel, even when zero troops are affordable directly.
            }
            else if ( phase == 1 ) { phase = 2; key( SDLK_RETURN ); }
        } );
        const Troop recruited = Dialog::RecruitMonster( archers, 20, false, 0, &quoted );
        display.subscribe( {}, {} );
        check( phase == 2 && quoted && quoted->complete() && recruited.GetCount() == recruitMax && kingdom.GetFunds() == beforeRecruitment,
               "recruitment Trade button opens an adjustable quote and returns it without spending" );

        phase = 0;
        LocalEvent::Get().reset();
        display.subscribe( {}, [&]() {
            if ( phase == 0 ) { phase = 1; click( 320, 350 ); }
            else if ( phase == 1 ) { phase = 2; key( SDLK_ESCAPE ); }
            else if ( phase == 2 ) { phase = 3; key( SDLK_ESCAPE ); }
        } );
        check( !Dialog::RecruitMonster( archers, 20, false, 0, &quoted ).isValid() && !quoted && kingdom.GetFunds() == beforeRecruitment,
               "cancelling recruitment trade and recruitment leaves treasury untouched" );
        display.subscribe( {}, {} );

        kingdom.AddFundsResource( archers.GetCost() * 20U );
        for ( const int presses : { 1, 2 } ) {
            LocalEvent::Get().reset();
            phase = 0;
            display.subscribe( {}, [&]() { key( phase++ < presses ? SDLK_m : SDLK_RETURN ); } );
            const Troop directRecruit = Dialog::RecruitMonster( archers, 20, false, 0 );
            display.subscribe( {}, {} );
            check( directRecruit.GetCount() == ( presses == 1 ? 1U : 20U ), "M toggles direct recruitment between one and all affordable troops" );

            int32_t splitCount = presses == 1 ? 19 : 1;
            bool fastSplit = false;
            phase = 0;
            LocalEvent::Get().reset();
            display.subscribe( {}, [&]() {
                if ( phase == 0 ) {
                    phase = 1;
                    key( SDLK_m );
                }
                else if ( phase == 1 && LocalEvent::Get().isKeyPressed( fheroes2::Key::KEY_M ) ) {
                    phase = 2;
                    key( SDLK_RETURN );
                }
            } );
            const int split = Dialog::ArmySplitTroop( 2, 19, splitCount, fastSplit, archers.GetMultiName() );
            display.subscribe( {}, {} );
            check( split == 2 && splitCount == ( presses == 1 ? 1 : 19 ), "M toggles a stack split between one and the maximum movable troops" );
        }

        kingdom.RemoveCastle( &castle );
        std::cout << "Building, upgrade and adjustable recruitment trade controls passed\n";
        return 0;
    }
    catch ( const std::exception & error ) {
        fheroes2::Display::instance().subscribe( {}, {} );
        std::cerr << error.what() << '\n';
        return 1;
    }
}
