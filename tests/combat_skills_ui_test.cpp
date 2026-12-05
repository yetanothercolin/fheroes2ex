// fheroes2ex: actual secondary skill art and editor selection. GPL-2.0-or-later.
#include <SDL.h>
#include <cstdlib>
#include <iostream>
#include <stdexcept>

#include "agg.h"
#include "artifact_art.h"
#include "cursor.h"
#include "dialog.h"
#include "dialog_selectitems.h"
#include "game_assets.h"
#include "game_hotkeys.h"
#include "game_init.h"
#include "h2d.h"
#include "heroes.h"
#include "icn.h"
#include "image_palette.h"
#include "image_tool.h"
#include "localevent.h"
#include "race.h"
#include "screen.h"
#include "settings.h"
#include "skill.h"
#include "spell.h"
#include "ui_dialog.h"

namespace
{
    void check( const bool value, const char * message )
    {
        if ( !value ) throw std::runtime_error( message );
    }
    void accept()
    {
        SDL_Event event{};
        event.type = SDL_KEYDOWN; event.key.state = SDL_PRESSED; event.key.keysym.sym = SDLK_RETURN;
        check( SDL_PushEvent( &event ) == 1, "queue acceptance" );
        event.type = SDL_KEYUP; event.key.state = SDL_RELEASED;
        check( SDL_PushEvent( &event ) == 1, "queue release" );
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
        Game::initTranslations();
        Game::setHotKeyForEvent( Game::HotKeyEvent::DEFAULT_OKAY, fheroes2::Key::KEY_ENTER );
        auto & display = fheroes2::Display::instance();
        display.fheroes2::Image::resize( 640, 480 ); display.reset();
        Heroes hero( Heroes::SIRGALLANTH, Race::KNGT );
        int x = 65;
        for ( const int id : { Skill::Secondary::ARMORER, Skill::Secondary::OFFENSE, Skill::Secondary::DIVINATION, Skill::Secondary::HEALING } ) {
            const Skill::Secondary skill( id, Skill::Level::EXPERT );
            fheroes2::Sprite supplied;
            check( fheroes2ex::loadSkillIcon( id, false, supplied ) && supplied.width() == 64 && supplied.height() == 40,
                   "large skill foreground uses the shared canvas" );
            check( fheroes2ex::loadSkillIcon( id, true, supplied ) && supplied.width() == 32 && supplied.height() == 32,
                   "compact skill art is embedded at its render size" );
            const auto & large = Assets::getImage( ICN::SECSKILL, skill.GetIndexSprite1() );
            const auto & compact = Assets::getImage( ICN::MINISS, skill.GetIndexSprite2() );
            const auto & native = Assets::getImage( ICN::MINISS, 0 );
            std::cout << "Skill " << id << " large " << large.width() << 'x' << large.height() << " compact " << compact.width() << 'x' << compact.height() << '\n';
            const auto & originalLarge = Assets::getImage( ICN::SECSKILL, 0 );
            check( large.width() == originalLarge.width() && large.height() == originalLarge.height() && compact.width() == native.width() && compact.height() == native.height(),
                   "new art uses the native large and compact slot sizes" );
            check( skill.GetIndexSprite1() != 15 && !Assets::getImage( ICN::SECSKILL, 15 ).empty(), "the shared secondary-skill frame is preserved" );
            fheroes2::SecondarySkillDialogElement( skill, hero ).draw( display, { x, 110 } );
            fheroes2::Blit( compact, display, x + 20, 210 );
            x += 150;
        }
        for ( const int cursor : { Cursor::SP_PETRIFY, Cursor::SP_IMPLOSION, Cursor::SP_DISJUNCTION, Cursor::SP_REGENERATION, Cursor::SP_DOOM, Cursor::SP_BANISH } ) {
            for ( const int icn : { ICN::SPELCO, ICN::MONO_CURSOR_SPELBW } ) {
                const auto & sprite = Assets::getImage( icn, cursor & 0xff );
                check( sprite.width() == 32 && sprite.height() == 32 && sprite.x() == 0 && sprite.y() == 0,
                       "custom targeting cursors retain their centered hotspot in both modes" );
            }
        }
        for ( const int index : { 11, 15, 16, 17, 18, 19, 20, 21, 22, 23 } ) {
            const auto & sprite = Assets::getImage( ICN::SPELLINL, index );
            check( sprite.width() == 32 && sprite.height() == 32, "custom status indicators use the same canvas" );
        }
        fheroes2::Save( display, "/tmp/fheroes2ex-combat-skills-icons.bmp" );
        bool captured = false;
        display.subscribe( {}, [&]() {
            if ( captured ) return;
            captured = true;
            fheroes2::Save( display, "/tmp/fheroes2ex-combat-skills-editor.bmp" );
            accept();
        } );
        const auto selected = Dialog::selectSecondarySkill( hero, ( Skill::Secondary::HEALING - 1 ) * 3 + 2 );
        display.subscribe( {}, {} );
        check( captured && selected.Skill() == Skill::Secondary::HEALING && selected.Level() == Skill::Level::EXPERT,
               "native editor picker includes and accepts the new skill masteries" );
        std::cout << "Combat skill artwork and native editor picker passed\n";
        return 0;
    }
    catch ( const std::exception & error ) {
        fheroes2::Display::instance().subscribe( {}, {} );
        std::cerr << error.what() << '\n';
        return 1;
    }
}
