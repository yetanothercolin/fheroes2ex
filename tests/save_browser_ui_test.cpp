// fheroes2ex: grouped save navigation with the real SDL dialog. GPL-2.0-or-later.
#include <SDL.h>
#include <cstdlib>
#include <array>
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <string>

#include "agg.h"
#include "campaign_scenariodata.h"
#include "dialog_save_browser.h"
#include "game_assets.h"
#include "game_hotkeys.h"
#include "game_init.h"
#include "h2d.h"
#include "image_tool.h"
#include "image_palette.h"
#include "localevent.h"
#include "save_browser.h"
#include "screen.h"
#include "settings.h"

namespace
{
    std::array<fheroes2::Sprite, 2> pathViews;
    const fheroes2::Rect pathRoi( 171, 87, 398, 20 );

    bool hasPathView( const size_t index )
    {
        const auto & expected = pathViews[index];
        const auto & display = fheroes2::Display::instance();
        for ( int y = 0; y < pathRoi.height; ++y ) {
            if ( !std::equal( expected.image() + y * expected.width(), expected.image() + ( y + 1 ) * expected.width(),
                             display.image() + ( pathRoi.y + y ) * display.width() + pathRoi.x ) ) return false;
        }
        return true;
    }
    void check( const bool condition, const char * message ) { if ( !condition ) throw std::runtime_error( message ); }
    void key( const SDL_Keycode code )
    {
        SDL_Event event{};
        event.type = SDL_KEYDOWN; event.key.state = SDL_PRESSED; event.key.keysym.sym = code;
        check( SDL_PushEvent( &event ) == 1, "queue key press" );
        event.type = SDL_KEYUP; event.key.state = SDL_RELEASED;
        check( SDL_PushEvent( &event ) == 1, "queue key release" );
    }
    void click( const int x, const int y )
    {
        SDL_Event event{};
        event.type = SDL_MOUSEMOTION; event.motion.x = x; event.motion.y = y; SDL_PushEvent( &event );
        event = {}; event.type = SDL_MOUSEBUTTONDOWN; event.button.button = SDL_BUTTON_LEFT;
        event.button.state = SDL_PRESSED; event.button.x = x; event.button.y = y; SDL_PushEvent( &event );
        event.type = SDL_MOUSEBUTTONUP; event.button.state = SDL_RELEASED; SDL_PushEvent( &event );
    }
    MapsFileInfoList files()
    {
        MapsFileInfoList result;
        for ( const std::string name : { "AUTOSAVE", "alliance0", "alliance1", "alliance2", "campaign1", "campaign2", "campaign3" } ) {
            Maps::FileInfo info;
            info.filename = "/tmp/" + name + ".sav"; info.timestamp = 1796000000;
            info.worldDay = 3; info.worldWeek = 2; info.worldMonth = 1;
            info.saveGrouping.hasSeed = true;
            info.name = "Broken Alliance"; info.saveGrouping.scenarioFile = "BROKENA.MP2"; info.saveGrouping.seed = name == "alliance2" ? 22 : 11;
            if ( name == "alliance0" ) info.timestamp = 1794000000;
            if ( name == "alliance2" ) info.timestamp = 1795900000;
            if ( name == "AUTOSAVE" ) info.timestamp += 60;
            if ( name.find( "campaign" ) == 0 ) {
                info.name = name == "campaign2" ? "The Gauntlet" : "Uprising";
                info.saveGrouping.isCampaign = true;
                info.saveGrouping.campaign = Campaign::PRICE_OF_LOYALTY_CAMPAIGN;
                info.saveGrouping.campaignRun = name == "campaign3" ? 222 : 111;
                info.saveGrouping.chapter = name == "campaign2" ? 1 : 0;
                info.timestamp = name == "campaign3" ? 1795700000 : 1795800000;
            }
            result.push_back( std::move( info ) );
        }
        return result;
    }

    void keyboardNavigation()
    {
        auto & display = fheroes2::Display::instance();
        LocalEvent::Get().reset();
        int phase = 0;
        display.subscribe( {}, [&]() {
            switch ( phase++ ) {
            case 0: pathViews[0] = fheroes2::Crop( display, pathRoi.x, pathRoi.y, pathRoi.width, pathRoi.height );
                fheroes2::Save( display, "/tmp/fheroes2ex-save-browser-root.bmp" ); key( SDLK_DOWN ); break;
            case 1: key( SDLK_RETURN ); break;
            case 2: pathViews[1] = fheroes2::Crop( display, pathRoi.x, pathRoi.y, pathRoi.width, pathRoi.height );
                fheroes2::Save( display, "/tmp/fheroes2ex-save-browser-instance.bmp" ); key( SDLK_LEFT ); break;
            case 3: case 4: key( SDLK_DOWN ); break;
            case 5: key( SDLK_RETURN ); break;
            case 6: fheroes2::Save( display, "/tmp/fheroes2ex-save-browser-campaign.bmp" ); key( SDLK_RETURN ); break;
            case 7: fheroes2::Save( display, "/tmp/fheroes2ex-save-browser-chapters.bmp" ); key( SDLK_DOWN ); break;
            case 8: key( SDLK_RETURN ); break;
            case 9: fheroes2::Save( display, "/tmp/fheroes2ex-save-browser-chapter-saves.bmp" ); key( SDLK_RETURN ); break;
            default: key( SDLK_ESCAPE ); break;
            }
        } );
        const auto selected = fheroes2ex::showSaveBrowser( files() );
        display.subscribe( {}, {} );
        check( selected == "/tmp/campaign2.sav" && phase == 10, "navigate top-level scenario runs, Back, campaign instances and chapters to load the selected save" );
    }

    void pinnedAutosave()
    {
        auto & display = fheroes2::Display::instance();
        LocalEvent::Get().reset();
        int phase = 0;
        display.subscribe( {}, [&]() {
            switch ( phase++ ) {
            case 0: key( SDLK_DOWN ); break;
            case 1: key( SDLK_RETURN ); break;
            case 2: key( SDLK_HOME ); break;
            case 3: key( SDLK_RETURN ); break;
            default: key( SDLK_ESCAPE ); break;
            }
        } );
        const auto selected = fheroes2ex::showSaveBrowser( files() );
        display.subscribe( {}, {} );
        check( selected == "/tmp/AUTOSAVE.sav", "Autosave remains directly loadable inside an instance" );
    }

    void mouseBackAndCancel()
    {
        auto & display = fheroes2::Display::instance();
        LocalEvent::Get().reset();
        int phase = 0;
        display.subscribe( {}, [&]() {
            // Cursor motion can render another frame before the click is processed. Advance only after navigation actually finishes.
            const size_t expected = phase == 1 ? 1 : 0;
            if ( !hasPathView( expected ) ) return;
            switch ( phase++ ) {
            case 0: click( 100, 197 ); break; // Open scenario run directly.
            case 1: click( 91, 94 ); break; // Back to root.
            default: key( SDLK_ESCAPE ); break;
            }
        } );
        const auto selected = fheroes2ex::showSaveBrowser( files() );
        display.subscribe( {}, {} );
        check( selected.empty() && phase == 3, "single-click top-level runs and Back button navigation" );
        LocalEvent::Get().reset();
        int step = 0;
        display.subscribe( {}, [&]() { ++step; key( SDLK_ESCAPE ); } );
        check( fheroes2ex::showSaveBrowser( {} ).empty() && step == 1, "empty load browser cancels cleanly" );
        display.subscribe( {}, {} );
    }

    void sorting()
    {
        auto & display = fheroes2::Display::instance();
        auto & settings = Settings::Get();
        LocalEvent::Get().reset();
        int phase = 0;
        display.subscribe( {}, [&]() {
            if ( phase == 0 ) { ++phase; key( SDLK_DOWN ); }
            else if ( phase == 1 ) { ++phase; key( SDLK_RETURN ); }
            else if ( phase == 2 && hasPathView( 1 ) ) { ++phase; key( SDLK_HOME ); }
            else if ( phase == 3 ) { ++phase; key( SDLK_DOWN ); }
            else if ( phase == 4 ) { ++phase; key( SDLK_RETURN ); }
        } );
        const auto selected = fheroes2ex::showSaveBrowser( files() );
        display.subscribe( {}, {} );
        check( selected == "/tmp/alliance1.sav" && phase == 5 && settings.getSaveFileSortingMethod() == SaveFileSortingMethod::FILENAME,
               "newest save is first even when the stored preference says to sort by filename" );
    }

    void resumeCurrentScenario()
    {
        auto & display = fheroes2::Display::instance();
        for ( const auto & choice : std::array<std::pair<std::string, std::string>, 6>{ {
                  { "alliance0", "alliance1" }, { "alliance2", "alliance2" }, { "AUTOSAVE", "alliance1" },
                  { "campaign1", "campaign1" }, { "campaign2", "campaign2" }, { "campaign3", "campaign3" } } } ) {
            const auto & currentName = choice.first;
            const auto & expected = choice.second;
            auto saves = files();
            const auto found = std::find_if( saves.begin(), saves.end(), [&]( const auto & file ) { return file.filename == "/tmp/" + currentName + ".sav"; } );
            check( found != saves.end(), "current scenario fixture exists" );
            const Maps::FileInfo current = *found;
            SDL_FlushEvents( SDL_FIRSTEVENT, SDL_LASTEVENT );
            LocalEvent::Get().reset();
            int frames = 0;
            display.subscribe( {}, [&]() {
                if ( frames++ == 0 ) {
                    if ( currentName == "alliance0" ) fheroes2::Save( display, "/tmp/fheroes2ex-save-browser-resume.bmp" );
                    key( SDLK_RETURN );
                }
            } );
            const auto selected = fheroes2ex::showSaveBrowser( std::move( saves ), "/tmp/campaign3.sav", &current );
            display.subscribe( {}, {} );
            check( selected == "/tmp/" + expected + ".sav" && frames == 1,
                   "opening from a game lands directly in its exact run/chapter with the newest save selected" );
        }
    }
}

int main()
{
    if ( std::getenv( "FHEROES2_DATA" ) == nullptr ) return 77;
    try {
        SDL_setenv( "SDL_VIDEODRIVER", "dummy", 1 );
        check( SDL_Init( SDL_INIT_VIDEO | SDL_INIT_TIMER ) == 0, "initialize SDL" );
        Settings::Get().SetProgramPath( FHEROES2EX_SOURCE_DIR "/fheroes2ex" );
        Settings::Get().setSaveFileSortingMethod( SaveFileSortingMethod::FILENAME );
        AGG::AGGInitializer agg;
        fheroes2::h2d::H2DInitializer h2d;
        fheroes2::setGamePalette( AGG::getDataFromAggFile( "KB.PAL", false ) );
        auto & display = fheroes2::Display::instance();
        display.fheroes2::Image::resize( 640, 480 ); display.reset();
        Game::initTranslations();
        Game::setHotKeyForEvent( Game::HotKeyEvent::DEFAULT_OKAY, fheroes2::Key::KEY_ENTER );
        Game::setHotKeyForEvent( Game::HotKeyEvent::DEFAULT_CANCEL, fheroes2::Key::KEY_ESCAPE );
        keyboardNavigation(); pinnedAutosave(); mouseBackAndCancel(); sorting(); resumeCurrentScenario();
        std::cout << "Grouped load dialog regressions passed\n"; return 0;
    }
    catch ( const std::exception & error ) { std::cerr << error.what() << '\n'; return 1; }
}
