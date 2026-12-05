// fheroes2ex: regressions for hardware navigation in the virtual keyboard. GPL-2.0-or-later.
#include <cstdlib>
#include <initializer_list>
#include <iostream>
#include <stdexcept>
#include <string>

#include <SDL.h>

#include "agg.h"
#include "game_hotkeys.h"
#include "game_init.h"
#include "h2d.h"
#include "image_palette.h"
#include "localevent.h"
#include "screen.h"
#include "settings.h"
#include "ui_keyboard.h"

namespace
{
    void check( const bool condition, const char * message )
    {
        if ( !condition ) throw std::runtime_error( message );
    }

    void queueKeys( const std::initializer_list<SDL_Keycode> keys )
    {
        LocalEvent::Get().reset();
        SDL_FlushEvents( SDL_KEYDOWN, SDL_KEYUP );
        for ( const auto key : keys ) {
            SDL_Event event{};
            event.type = SDL_KEYDOWN;
            event.key.state = SDL_PRESSED;
            event.key.keysym.sym = key;
            check( SDL_PushEvent( &event ) == 1, "cannot queue key press" );
            event.type = SDL_KEYUP;
            event.key.state = SDL_RELEASED;
            check( SDL_PushEvent( &event ) == 1, "cannot queue key release" );
        }
    }
}

int main()
{
    if ( std::getenv( "FHEROES2_DATA" ) == nullptr ) {
        std::cout << "Set FHEROES2_DATA to original game assets to run the virtual keyboard regression.\n";
        return 77;
    }
    try {
        SDL_setenv( "SDL_VIDEODRIVER", "dummy", 1 );
        check( SDL_Init( SDL_INIT_VIDEO | SDL_INIT_TIMER ) == 0, "cannot initialize SDL dummy video" );
        Settings::Get().SetProgramPath( FHEROES2EX_SOURCE_DIR "/fheroes2ex" );
        AGG::AGGInitializer agg;
        fheroes2::h2d::H2DInitializer h2d;
        fheroes2::setGamePalette( AGG::getDataFromAggFile( "KB.PAL", false ) );
        auto & display = fheroes2::Display::instance();
        display.fheroes2::Image::resize( 640, 480 );
        display.reset();
        Game::initTranslations();
        Game::setHotKeyForEvent( Game::HotKeyEvent::DEFAULT_OKAY, fheroes2::Key::KEY_ENTER );
        Game::setHotKeyForEvent( Game::HotKeyEvent::DEFAULT_CANCEL, fheroes2::Key::KEY_ESCAPE );

        int32_t value = 12;
        queueKeys( { SDLK_UP, SDLK_DOWN, SDLK_RETURN } );
        fheroes2::openVirtualNumpad( value, 0, 99 );
        check( value == 12, "vertical arrows must leave a numeric value unchanged" );

        queueKeys( { SDLK_DOWN, SDLK_UP, SDLK_LEFT, SDLK_KP_3, SDLK_RETURN } );
        fheroes2::openVirtualNumpad( value, 0, 999 );
        check( value == 132, "horizontal navigation and digit entry still work" );

        value = -12;
        queueKeys( { SDLK_DOWN, SDLK_UP, SDLK_HOME, SDLK_RIGHT, SDLK_KP_3, SDLK_END, SDLK_RETURN } );
        fheroes2::openVirtualNumpad( value, -999, 999 );
        check( value == -312, "signed numpad navigation and digit entry still work" );

        std::string text = "ab";
        queueKeys( { SDLK_UP, SDLK_DOWN, SDLK_LEFT, SDLK_BACKSPACE, SDLK_SPACE, SDLK_RETURN } );
        fheroes2::openVirtualKeyboard( text, 20, false );
        check( text == " b", "single-line keyboard ignores vertical arrows and preserves normal editing" );

        text = "ab\ncd";
        queueKeys( { SDLK_UP, SDLK_BACKSPACE, SDLK_RETURN } );
        fheroes2::openVirtualKeyboard( text, 20, true );
        check( text == "a\ncd", "multiline Up still moves to the previous line" );
        text = "ab\ncd";
        queueKeys( { SDLK_HOME, SDLK_DOWN, SDLK_BACKSPACE, SDLK_RETURN } );
        fheroes2::openVirtualKeyboard( text, 20, true );
        check( text == "abcd", "multiline Down still moves to the next line" );
        std::cout << "Virtual keyboard navigation regressions passed\n";
        return 0;
    }
    catch ( const std::exception & error ) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
