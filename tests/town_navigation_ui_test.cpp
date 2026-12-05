// fheroes2ex: town shortcuts and pane navigation. GPL-2.0-or-later.
#include <SDL.h>
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <stdexcept>

#include "agg.h"
#include "building_trade.h"
#include "castle.h"
#include "dialog.h"
#include "game.h"
#include "game_assets.h"
#include "game_hotkeys.h"
#include "game_init.h"
#include "ground.h"
#include "heroes.h"
#include "heroes_recruits.h"
#include "h2d.h"
#include "icn.h"
#include "image_palette.h"
#include "image_tool.h"
#include "kingdom.h"
#include "localevent.h"
#include "map_format_info.h"
#include "maps_tiles.h"
#include "maps.h"
#include "mp2.h"
#include "payment.h"
#include "players.h"
#include "race.h"
#include "scenario_rules.h"
#include "screen.h"
#include "settings.h"
#include "world.h"

namespace
{
    void check( const bool condition, const char * message )
    {
        if ( !condition ) throw std::runtime_error( message );
    }

    void key( const SDL_Keycode code )
    {
        SDL_Event event{};
        event.type = SDL_KEYDOWN;
        event.key.state = SDL_PRESSED;
        event.key.keysym.sym = code;
        check( SDL_PushEvent( &event ) == 1, "queue key" );
        event.type = SDL_KEYUP;
        event.key.state = SDL_RELEASED;
        check( SDL_PushEvent( &event ) == 1, "queue key release" );
    }

    bool matches( const fheroes2::Image & display, const fheroes2::Image & image, const fheroes2::Rect & area, const int imageX = 0, const int imageY = 0 )
    {
        for ( int y = 0; y < area.height; ++y ) {
            const auto * begin = image.image() + ( imageY + y ) * image.width() + imageX;
            if ( !std::equal( begin, begin + area.width, display.image() + ( area.y + y ) * display.width() + area.x ) ) return false;
        }
        return true;
    }

    void resetEvents()
    {
        SDL_FlushEvents( SDL_FIRSTEVENT, SDL_LASTEVENT );
        LocalEvent::Get().reset();
    }

    void click( const int x, const int y, const bool right = false )
    {
        SDL_Event event{};
        event.type = SDL_MOUSEMOTION;
        event.motion.x = x;
        event.motion.y = y;
        check( SDL_PushEvent( &event ) == 1, "queue motion" );
        event = {};
        event.type = SDL_MOUSEBUTTONDOWN;
        event.button.button = right ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT;
        event.button.state = SDL_PRESSED;
        event.button.x = x;
        event.button.y = y;
        check( SDL_PushEvent( &event ) == 1, "queue press" );
        if ( right ) return; // The recruitment preview opens on right-button press.
        event.type = SDL_MOUSEBUTTONUP;
        event.button.state = SDL_RELEASED;
        check( SDL_PushEvent( &event ) == 1, "queue release" );
    }
}

int main()
{
    if ( std::getenv( "FHEROES2_DATA" ) == nullptr ) return 77;
    try {
        SDL_setenv( "SDL_VIDEODRIVER", "dummy", 1 );
        check( SDL_Init( SDL_INIT_VIDEO | SDL_INIT_TIMER ) == 0, "initialize dummy video" );
        auto & settings = Settings::Get();
        settings.SetProgramPath( FHEROES2EX_SOURCE_DIR "/fheroes2ex" );
        AGG::AGGInitializer agg;
        fheroes2::h2d::H2DInitializer h2d;
        fheroes2::setGamePalette( AGG::getDataFromAggFile( "KB.PAL", false ) );
        auto & display = fheroes2::Display::instance();
        display.fheroes2::Image::resize( 640, 480 );
        display.reset();
        Game::initTranslations();
        Game::setHotKeyForEvent( Game::HotKeyEvent::DEFAULT_OKAY, fheroes2::Key::KEY_ENTER );
        Game::setHotKeyForEvent( Game::HotKeyEvent::DEFAULT_CANCEL, fheroes2::Key::KEY_ESCAPE );
        Game::setHotKeyForEvent( Game::HotKeyEvent::DEFAULT_LEFT, fheroes2::Key::KEY_LEFT );
        Game::setHotKeyForEvent( Game::HotKeyEvent::DEFAULT_RIGHT, fheroes2::Key::KEY_RIGHT );
        Game::setHotKeyForEvent( Game::HotKeyEvent::TOWN_CONSTRUCTION, fheroes2::Key::KEY_B );
        Game::setHotKeyForEvent( Game::HotKeyEvent::TOWN_WELL, fheroes2::Key::KEY_W );
        Game::setHotKeyForEvent( Game::HotKeyEvent::TOWN_SHIPYARD, fheroes2::Key::KEY_N );
        settings.GetPlayers().Init( Color::allPlayerColors() );
        settings.SetCurrentColor( PlayerColor::BLUE );
        world.generateUninitializedMap( 36 );
        for ( size_t i = 0; i < world.getSize(); ++i ) world.getTile( static_cast<int32_t>( i ) ).setIndex( static_cast<int32_t>( i ) );

        Castle town( 5, 5, Race::KNGT ), castle( 15, 15, Race::KNGT );
        town.SetColor( PlayerColor::BLUE );
        castle.SetColor( PlayerColor::BLUE );
        Maps::Map_Format::CastleMetadata metadata;
        metadata.customBuildings = true;
        metadata.builtBuildings = { BUILD_TENT, DWELLING_MONSTER1 };
        metadata.customName = "Quiet Village";
        town.loadFromResurrectionMap( metadata );
        metadata.builtBuildings = { BUILD_CASTLE, BUILD_MAGEGUILD1, DWELLING_MONSTER1 };
        metadata.customName = "Royal Castle";
        castle.loadFromResurrectionMap( metadata );
        auto & kingdom = world.GetKingdom( PlayerColor::BLUE );
        kingdom.AddCastle( &town );
        kingdom.AddCastle( &castle );
        Funds rich;
        rich.gold = 100000;
        rich.wood = rich.ore = 100;
        kingdom.AddFundsResource( rich );
        const Funds initialFunds = kingdom.GetFunds();
        using Result = Castle::CastleDialogReturnValue;

        // Entering construction while panning must work without a castle.
        int frames = 0;
        display.subscribe( {}, [&]() {
            if ( frames++ == 0 ) {
                fheroes2::Save( display, "/tmp/fheroes2ex-town-construction.bmp" );
                key( SDLK_RIGHT );
            }
        } );
        check( town.OpenDialog( true, false, false, true ) == Result::NextConstructionWindow,
               "construction stays open in an unfortified town" );
        display.subscribe( {}, {} );
        check( town.CheckBuyBuilding( BUILD_WELL ) == BuildingStatus::NEED_CASTLE && !town.isCastle(), "other construction stays unavailable" );

        // Disabled hero portraits must not recruit when clicked.
        resetEvents();
        frames = 0;
        display.subscribe( {}, [&]() {
            if ( frames++ == 0 ) click( 490, 300 );
            else key( SDLK_RIGHT );
        } );
        const auto heroesBefore = kingdom.GetHeroes().size();
        check( town.OpenDialog( true, false, false, true ) == Result::NextConstructionWindow && kingdom.GetHeroes().size() == heroesBefore
                   && kingdom.GetFunds() == initialFunds,
               "town construction cannot recruit heroes" );
        display.subscribe( {}, {} );

        // W opens population even though neither town has a well.
        resetEvents();
        frames = 0;
        display.subscribe( {}, [&]() {
            if ( frames == 0 ) { ++frames; key( SDLK_w ); }
            else if ( frames == 1 && matches( display, Assets::getImage( ICN::WELLBKG, 0 ), { 310, 20, 20, 410 }, 310, 20 ) ) {
                ++frames;
                fheroes2::Save( display, "/tmp/fheroes2ex-town-well.bmp" );
                key( SDLK_RIGHT );
            }
        } );
        const auto wellResult = town.OpenDialog( false, false, false, true );
        check( wellResult == Result::NextWellWindow && frames == 2 && !town.isBuild( BUILD_WELL ),
               "W opens the unbuilt well and Right stays in the population pane" );
        display.subscribe( {}, {} );
        resetEvents();
        frames = 0;
        display.subscribe( {}, [&]() { if ( frames++ == 0 ) key( SDLK_LEFT ); } );
        check( castle.OpenDialog( false, false, false, true, true ) == Result::PreviousWellWindow,
               "well navigation opens the next town's population pane and supports Left" );
        display.subscribe( {}, {} );

        // A missing guild renders folded scrolls and still allows navigation.
        resetEvents();
        frames = 0;
        display.subscribe( {}, [&]() {
            if ( frames++ == 0 ) {
                fheroes2::Save( display, "/tmp/fheroes2ex-town-empty-guild.bmp" );
                key( SDLK_LEFT );
            }
        } );
        check( town.OpenDialog( false, true, false, true ) == Result::PreviousMageGuildWindow && town.GetLevelMageGuild() == 0,
               "missing guild keeps the mage guild pane open" );
        display.subscribe( {}, {} );

        // B must open an actual purchase dialog, with one payment and normal construction.
        resetEvents();
        frames = 0;
        bool sentConfirmation = false;
        fheroes2::Sprite mainArmy;
        const fheroes2::Rect armyArea( 220, 270, 180, 45 );
        display.subscribe( {}, [&]() {
            check( ++frames < 250, "castle construction dialog must finish" );
            if ( frames == 1 ) {
                mainArmy = fheroes2::Crop( display, armyArea.x, armyArea.y, armyArea.width, armyArea.height );
                key( SDLK_b );
            }
            else if ( !sentConfirmation && !matches( display, mainArmy, armyArea ) ) {
                sentConfirmation = true;
                fheroes2::Save( display, "/tmp/fheroes2ex-town-buy-castle.bmp" );
                key( SDLK_RETURN );
            }
            else if ( town.isCastle() ) key( SDLK_ESCAPE );
        } );
        check( town.OpenDialog( false, false, false, true ) == Result::Close && sentConfirmation && town.isCastle()
                   && kingdom.GetFunds() == initialFunds - PaymentConditions::BuyBuilding( Race::KNGT, BUILD_CASTLE ),
               "B builds the castle after confirmation and charges once" );
        display.subscribe( {}, {} );

        // The replacement for Captain's Quarters uses the same confirmation and payment path.
        metadata.builtBuildings = { BUILD_TENT, DWELLING_MONSTER1 };
        town.loadFromResurrectionMap( metadata );
        const Funds beforeButton = kingdom.GetFunds();
        resetEvents();
        frames = 0;
        sentConfirmation = false;
        fheroes2::Sprite constructionArmy;
        display.subscribe( {}, [&]() {
            check( ++frames < 250, "castle button must finish" );
            if ( frames == 1 ) {
                constructionArmy = fheroes2::Crop( display, armyArea.x, armyArea.y, armyArea.width, armyArea.height );
                click( 530, 200 );
            }
            else if ( !sentConfirmation && !matches( display, constructionArmy, armyArea ) ) {
                sentConfirmation = true;
                key( SDLK_RETURN );
            }
            else if ( town.isCastle() ) key( SDLK_ESCAPE );
        } );
        check( town.OpenDialog( true, false, false, true ) == Result::Close && sentConfirmation && town.isCastle()
                   && kingdom.GetFunds() == beforeButton - PaymentConditions::BuyBuilding( Race::KNGT, BUILD_CASTLE ),
               "Build Castle button confirms and pays for a castle" );
        display.subscribe( {}, {} );

        // One-town kingdoms cannot pan out of the population screen.
        kingdom.RemoveCastle( &castle );
        resetEvents();
        frames = 0;
        display.subscribe( {}, [&]() {
            if ( frames++ == 0 ) key( SDLK_LEFT );
            else key( SDLK_ESCAPE );
        } );
        check( town.OpenDialog( false, false, false, true, true ) == Result::Close, "one-town well navigation stays in the current town" );
        display.subscribe( {}, {} );
        // Reroll is a paid hire/dismiss, subject to normal hiring restrictions
        // and a safe one-square exit. No ruleset is required.
        for ( size_t i = 0; i < world.getSize(); ++i ) {
            auto & tile = world.getTile( static_cast<int32_t>( i ) );
            tile.setTerrain( Maps::Ground::GRASS_START_IMAGE_INDEX, 0 );
            tile.setInitialPassability();
        }
        world.getTile( town.GetIndex() ).setMainObjectType( MP2::OBJ_CASTLE );
        world.getTile( town.GetIndex() ).setInitialPassability();
        auto * candidate = kingdom.GetRecruits().GetHero1();
        check( candidate && town.CanRerollHero( candidate ), "ordinary recruit can leave town and be rerolled" );
        const auto fundsBeforeReroll = kingdom.GetFunds();
        const auto otherOffer = kingdom.GetRecruits().GetHero2();
        candidate->SetModes( Heroes::NOTDISMISS );
        check( !town.CanRerollHero( candidate ) && !town.RerollHero( candidate ) && kingdom.GetFunds() == fundsBeforeReroll,
               "scenario-protected heroes cannot be rerolled" );
        candidate->ResetModes( Heroes::NOTDISMISS );
        candidate->SetModes( Heroes::SAVEMP );
        candidate->ResetMovePoints();
        check( !town.CanRerollHero( candidate ), "a retreating hero without movement cannot be rerolled" );
        candidate->ResetModes( Heroes::SAVEMP );
        for ( const auto index : Maps::getAroundIndexes( town.GetIndex() ) ) world.getTile( index ).setTerrain( Maps::Ground::WATER_START_IMAGE_INDEX, 0 );
        check( !town.CanRerollHero( candidate ), "reroll requires a walkable exit" );
        for ( const auto index : Maps::getAroundIndexes( town.GetIndex() ) ) world.getTile( index ).setTerrain( Maps::Ground::GRASS_START_IMAGE_INDEX, 0 );

        Game::setHotKeyForEvent( Game::HotKeyEvent::TOWN_REROLL_HERO, fheroes2::Key::KEY_R );
        resetEvents();
        frames = 0;
        int phase = 0;
        fheroes2::Sprite buildBackground;
        const fheroes2::Rect centerArea( 215, 160, 210, 180 );
        fheroes2::Sprite previewBackground;
        int previewRenders = 0;
        const auto & rerollButton = Assets::getImage( ICN::BUTTON_VERTICAL_REROLL, 0 );
        const auto & dismissButton = Assets::getImage( ICN::BUTTON_VERTICAL_DISMISS, 0 );
        check( rerollButton.width() == dismissButton.width() && rerollButton.height() == dismissButton.height(), "Reroll fits the Dismiss slot" );
        const fheroes2::Rect labelArea( 17, 378 - rerollButton.height() / 2 + 8, 11, rerollButton.height() - 16 );
        display.subscribe( {}, [&]() {
            check( ++frames < 100, "reroll confirmation must finish" );
            if ( phase == 0 ) {
                buildBackground = fheroes2::Crop( display, centerArea.x, centerArea.y, centerArea.width, centerArea.height );
                fheroes2::Sprite portrait( 102, 93, 0, 0 );
                candidate->PortraitRedraw( 0, 0, PORT_BIG, portrait );
                check( matches( display, portrait, { 517, 325, 24, 24 }, 74, 65 ), "the build portrait has no dice overlay" );
                phase = 1;
                click( 480, 287, true );
            }
            else if ( phase == 1 && matches( display, rerollButton, labelArea, 8, 8 ) && ++previewRenders == 2 ) {
                previewBackground = fheroes2::Crop( display, centerArea.x, centerArea.y, centerArea.width, centerArea.height );
                fheroes2::Save( display, "/tmp/fheroes2ex-reroll-preview.bmp" );
                phase = 2;
                click( 22, 378 );
            }
            else if ( phase == 2 && !matches( display, previewBackground, centerArea ) ) {
                phase = 3;
                key( SDLK_ESCAPE );
            }
            else if ( phase == 3 && matches( display, previewBackground, centerArea ) ) {
                check( kingdom.GetFunds() == fundsBeforeReroll && kingdom.GetRecruits().GetHero1() == candidate,
                       "declining reroll preserves gold and offer" );
                phase = 4;
                key( SDLK_r );
            }
            else if ( phase == 4 && !matches( display, previewBackground, centerArea ) ) {
                phase = 5;
                key( SDLK_RETURN );
            }
            else if ( phase == 5 && kingdom.GetRecruits().GetHero1() != candidate && matches( display, buildBackground, centerArea ) ) {
                key( SDLK_ESCAPE );
            }
        } );
        check( town.OpenDialog( true, false, false, true ) == Result::Close && phase == 5
                   && kingdom.GetFunds() == fundsBeforeReroll - PaymentConditions::RecruitHero()
                   && candidate->isAvailableForHire() && world.GetHero( town ) == nullptr && kingdom.GetHeroes().size() == heroesBefore
                   && kingdom.GetRecruits().GetHero1() != candidate && kingdom.GetRecruits().GetHero2() == otherOffer,
               "preview Reroll confirms one paid replacement and keeps the build screen open" );
        display.subscribe( {}, {} );

        const auto * firstReplacement = kingdom.GetRecruits().GetHero1();
        const auto * secondDismissed = kingdom.GetRecruits().GetHero2();
        phase = 0;
        frames = 0;
        fheroes2::Sprite recruitBackground;
        resetEvents();
        display.subscribe( {}, [&]() {
            check( ++frames < 100, "recruit dialog reroll must finish" );
            if ( phase == 0 ) {
                buildBackground = fheroes2::Crop( display, centerArea.x, centerArea.y, centerArea.width, centerArea.height );
                phase = 1; click( 480, 385 );
            }
            else if ( phase == 1 && !matches( display, buildBackground, centerArea ) ) {
                recruitBackground = fheroes2::Crop( display, centerArea.x, centerArea.y, centerArea.width, centerArea.height );
                fheroes2::Save( display, "/tmp/fheroes2ex-reroll-recruit.bmp" );
                phase = 2; key( SDLK_r );
            }
            else if ( phase == 2 && !matches( display, recruitBackground, centerArea ) ) { phase = 3; key( SDLK_RETURN ); }
            else if ( phase == 3 && kingdom.GetRecruits().GetHero2() != secondDismissed && matches( display, buildBackground, centerArea ) ) {
                key( SDLK_ESCAPE );
            }
        } );
        check( town.OpenDialog( true, false, false, true ) == Result::Close && phase == 3
                   && kingdom.GetFunds() == fundsBeforeReroll - PaymentConditions::RecruitHero() * 2
                   && kingdom.GetRecruits().GetHero1() == firstReplacement && kingdom.GetRecruits().GetHero2() != secondDismissed,
               "R in the recruit dialog replaces the selected second offer without hiring it permanently" );
        display.subscribe( {}, {} );

        candidate = kingdom.GetRecruits().GetHero1();
        const auto fundsAfterReroll = kingdom.GetFunds();
        kingdom.OddFundsResource( kingdom.GetFunds() );
        check( !town.CanRerollHero( candidate ) && !town.RerollHero( candidate ), "unaffordable rerolls do not replace offers" );
        kingdom.AddFundsResource( fundsAfterReroll );
        check( town.RecruitHero( candidate ) && !town.CanRerollHero( kingdom.GetRecruits().GetHero1() ),
               "visiting heroes block rerolls" );
        candidate->Dismiss( 0 );
        kingdom.RemoveCastle( &town );

        std::string rulesError;
        check( fheroes2ex::ScenarioRules::loadYaml( "version: 1\neconomy:\n  gilded_statue: true\n", rulesError ), rulesError.c_str() );
        Castle gildingTown( 10, 10, Race::SORC );
        gildingTown.SetColor( PlayerColor::BLUE );
        metadata.builtBuildings = { BUILD_CASTLE, BUILD_STATUE, BUILD_TAVERN, BUILD_THIEVESGUILD, BUILD_WELL, BUILD_WEL2, BUILD_MAGEGUILD1,
                                    BUILD_SPEC, BUILD_MARKETPLACE };
        gildingTown.loadFromResurrectionMap( metadata );
        kingdom.AddCastle( &gildingTown );
        kingdom.OddFundsResource( kingdom.GetFunds() );
        kingdom.AddFundsResource( Funds( Resource::GOLD, 20000 ) );
        const fheroes2::BuildingTrade quote( kingdom.GetFunds(), gildingTown.getBuildingPurchaseCost( BUILD_STATUE, true ), 1 );
        auto expectedQuote = quote;
        check( gildingTown.CheckBuyBuilding( BUILD_STATUE, true ) == BuildingStatus::LACK_RESOURCES && expectedQuote.autoAssign(),
               "Gilding with gold and no ore requires the trade dialog" );

        resetEvents();
        phase = 0;
        display.subscribe( {}, [&]() {
            if ( phase == 0 ) {
                phase = 1;
                click( 194, 251 );
            }
            else if ( phase == 1 ) {
                phase = 2;
                key( SDLK_RETURN ); // Open the trade dialog from the building purchase dialog.
            }
            else if ( phase == 2 ) {
                phase = 3;
                key( SDLK_RETURN ); // Confirm the automatically assigned trade quote.
            }
            else if ( phase == 3 && gildingTown.hasGildedStatue() ) {
                key( SDLK_ESCAPE );
            }
        } );
        check( gildingTown.OpenDialog( true, false, false, true ) == Result::Close && phase == 3 && gildingTown.hasGildedStatue()
                   && kingdom.GetFunds() == expectedQuote.finalFunds(), "The Statue slot can buy its upgrade through the market at the advertised price" );
        display.subscribe( {}, {} );
        CastleDialog::redrawAllBuildings( gildingTown, { 0, 0 }, CastleDialog::BuildingsRenderQueue( gildingTown, { 0, 0 } ), CastleDialog::FadeBuilding(), 0 );
        fheroes2::Save( display, "/tmp/fheroes2ex-gilded-statue-sorceress.bmp" );
        kingdom.RemoveCastle( &gildingTown );
        fheroes2ex::ScenarioRules::reset();

        Castle port( 10, 10, Race::KNGT );
        port.SetColor( PlayerColor::BLUE );
        auto & launchTile = world.getTile( 10, 12 );
        launchTile.setTerrain( Maps::Ground::WATER_START_IMAGE_INDEX, 0 );
        metadata.builtBuildings = { BUILD_CASTLE, BUILD_SHIPYARD, BUILD_MARKETPLACE };
        port.loadFromResurrectionMap( metadata );
        kingdom.AddCastle( &port );
        kingdom.OddFundsResource( kingdom.GetFunds() );
        kingdom.AddFundsResource( Funds( Resource::GOLD, 30000 ) );
        const Funds beforeBoat = kingdom.GetFunds();
        fheroes2::BuildingTrade boatQuote( beforeBoat, PaymentConditions::BuyBoat(), fheroes2::getMarketplaceCount( kingdom ) );
        check( port.AllowBuyBoat( false ) && !port.AllowBuyBoat( true ) && boatQuote.autoAssign(), "the shipyard can build a boat with trade" );

        resetEvents();
        phase = 0;
        display.subscribe( {}, [&]() {
            if ( phase == 0 ) {
                ++phase;
                key( SDLK_RETURN );
            }
            else if ( phase < 3 ) {
                ++phase;
                key( SDLK_ESCAPE );
            }
        } );
        check( !Dialog::BuyBoat( port ) && phase == 3 && kingdom.GetFunds() == beforeBoat && !port.HasBoatNearby(),
               "cancelling the shipyard trade leaves the treasury and coast untouched" );
        display.subscribe( {}, {} );

        resetEvents();
        phase = 0;
        display.subscribe( {}, [&]() {
            if ( phase == 0 ) {
                ++phase;
                key( SDLK_n );
            }
            else if ( phase < 3 ) {
                ++phase;
                key( SDLK_RETURN );
            }
            else if ( port.HasBoatNearby() ) {
                key( SDLK_ESCAPE );
            }
        } );
        check( port.OpenDialog( false, false, false, true ) == Result::Close && phase == 3 && kingdom.GetFunds() == boatQuote.finalFunds()
                   && launchTile.getMainObjectType() == MP2::OBJ_BOAT && launchTile.getBoatOwnerColor() == PlayerColor::BLUE,
               "confirming the shipyard trade pays for and launches the player's boat" );
        display.subscribe( {}, {} );
        check( !port.BuyBoat( &boatQuote ) && kingdom.GetFunds() == boatQuote.finalFunds(), "an occupied launch site cannot charge for a second boat" );
        kingdom.RemoveCastle( &port );
        std::cout << "Town shortcuts, construction, well and guild navigation, and shipyard trades passed\n";
        return 0;
    }
    catch ( const std::exception & error ) {
        fheroes2::Display::instance().subscribe( {}, {} );
        std::cerr << error.what() << '\n';
        return 1;
    }
}
