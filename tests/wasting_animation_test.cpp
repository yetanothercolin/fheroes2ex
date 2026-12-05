// fheroes2ex: regressions for creature on-hit animations without a hero. GPL-2.0-or-later.
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include <SDL.h>

#include "agg.h"
#include "artifact.h"
#include "artifact_art.h"
#include "army_troop.h"
#include "battle_arena.h"
#include "battle_spell_test_access.h"
#include "battle_army.h"
#include "battle_board.h"
#include "battle_command.h"
#include "battle_interface.h"
#include "battle.h"
#include "game_delays.h"
#include "game_assets.h"
#include "game_init.h"
#include "game_hotkeys.h"
#include "dialog.h"
#include "cursor.h"
#include "h2d.h"
#include "heroes.h"
#include "ground.h"
#include "image_palette.h"
#include "image_tool.h"
#include "icn.h"
#include "localevent.h"
#include "m82.h"
#include "maps_tiles.h"
#include "monster_anim.h"
#include "players.h"
#include "pal.h"
#include "race.h"
#include "rand.h"
#include "scenario_rules.h"
#include "spell.h"
#include "til.h"
#include "screen.h"
#include "settings.h"
#include "world.h"
#include "ui_dialog.h"
#include "ui_constants.h"
#include "ui_text.h"

namespace
{
    void check( const bool condition, const char * message )
    {
        if ( !condition ) {
            throw std::runtime_error( message );
        }
    }

    bool samePixels( const fheroes2::Image & one, const fheroes2::Image & two )
    {
        return one.width() == two.width() && one.height() == two.height() && one.singleLayer() == two.singleLayer()
               && std::equal( one.image(), one.image() + one.width() * one.height(), two.image() )
               && ( one.singleLayer() || std::equal( one.transform(), one.transform() + one.width() * one.height(), two.transform() ) );
    }

    void captureStatus( const Battle::Unit & unit, const int index, const char * path )
    {
        auto & display = fheroes2::Display::instance();
        const auto & sprite = Assets::getImage( ICN::SPELLINL, index );
        bool captured = false;
        LocalEvent::Get().reset();
        display.subscribe( {}, [&]() {
            if ( captured ) return;
            captured = true;
            // Compare opaque pixels so transparency may retain the panel background.
            const auto & panel = Assets::getImage( ICN::VIEWARMY, 0 );
            const uint32_t duration
                = index == 20 ? 0 : index == 22 ? unit.getDoomedRounds() : unit.GetAffectedDuration( index == 19 ? Battle::FROZEN : Battle::SP_STONE );
            const int durationWidth = duration >= 10 ? 12 : duration > 0 ? 7 : 0;
            const int x = ( display.width() - panel.width() ) / 2 + 395 - ( sprite.width() + durationWidth ) / 2;
            const int y = ( display.height() - panel.height() ) / 2 + 184 + 32 - sprite.height();
            int matched = 0;
            for ( int row = 0; row < sprite.height(); ++row ) {
                for ( int col = 0; col < sprite.width(); ++col ) {
                    const int pixel = row * sprite.width() + col;
                    if ( sprite.transform()[pixel] == 0 && display.image()[( y + row ) * display.width() + x + col] == sprite.image()[pixel] ) ++matched;
                }
            }
            check( matched > ( index == 20 || index == 22 ? 20 : 100 ), "troop status row draws the supplied indicator" );
            fheroes2::Save( display, path );
            SDL_Event event{};
            event.type = SDL_KEYDOWN; event.key.state = SDL_PRESSED; event.key.keysym.sym = SDLK_RETURN;
            check( SDL_PushEvent( &event ) == 1, "queue troop status close" );
        } );
        Dialog::ArmyInfo( unit, Dialog::BUTTONS );
        display.subscribe( {}, {} );
        check( captured, "capture the troop status panel" );
    }

    void checkArtifactMapOutlines()
    {
        const uint8_t outline = fheroes2::GetColorId( 30, 23, 18 );
        fheroes2::Image gallery( ( Artifact::ARTIFACT_COUNT - Artifact::BLACK_COWL ) * 64, 192 );
        gallery._disableTransformLayer();
        for ( int id = Artifact::BLACK_COWL; id < Artifact::ARTIFACT_COUNT; ++id ) {
            const auto & sprite = Assets::getImage( ICN::OBJNARTI, Artifact( id ).IndexSpriteMap() );
            int outlined = 0;
            for ( int y = 0; y < sprite.height(); ++y ) {
                for ( int x = 0; x < sprite.width(); ++x ) {
                    const int offset = y * sprite.width() + x;
                    if ( sprite.transform()[offset] != 0 ) continue;
                    if ( sprite.image()[offset] == outline ) { ++outlined; continue; }
                    for ( const fheroes2::Point delta : { fheroes2::Point( -1, 0 ), { 1, 0 }, { 0, -1 }, { 0, 1 } } ) {
                        const int nx = x + delta.x, ny = y + delta.y;
                        check( nx >= 0 && ny >= 0 && nx < sprite.width() && ny < sprite.height()
                                   && sprite.transform()[ny * sprite.width() + nx] == 0,
                               "colored artifact pixels are enclosed by a solid outline" );
                    }
                }
            }
            check( outlined > 20, "each custom map artifact has a visible dark outline" );
            int row = 0;
            for ( const int ground : { Maps::Ground::SNOW, Maps::Ground::GRASS, Maps::Ground::DIRT } ) {
                fheroes2::Image tile = Assets::getTileImage( TIL::GROUND32, Maps::Ground::getRandomTerrainImageIndex( ground, false ), 0 );
                fheroes2::Blit( sprite, tile );
                fheroes2::Image scaled( 64, 64 );
                fheroes2::Resize( tile, scaled );
                fheroes2::Copy( scaled, 0, 0, gallery, ( id - Artifact::BLACK_COWL ) * 64, row++ * 64, 64, 64 );
            }
        }
        fheroes2::Save( gallery, "/tmp/fheroes2ex-artifact-map-outlines.bmp" );
    }

    void animateModularSpell( const std::string & spell )
    {
        world.generateBattleOnlyMap( Maps::Ground::GRASS );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) Players::Get( color )->SetControl( CONTROL_AI );
        std::string error;
        check( fheroes2ex::ScenarioRules::loadYaml( "version: 1\nunits:\n  peasant:\n    damage_min: 1\n    damage_max: 1\n    hit_points: 1000\n"
                "    on_hit_spells:\n      " + spell + ":\n        chance: 100\n        power: 2\n  orc:\n    hit_points: "
                + ( spell == "hypnotize" ? "10\n" : "1000\n" ) + ( spell == "disjunction" ? "    magic_resistance: 20\n" : spell == "petrify" ? "    abilities:\n      construct: true\n" : "" ), error ), "load modular spell animation rules" );
        Army blue, neutral;
        blue.SetColor( PlayerColor::BLUE ); blue.GetTroop( 0 )->Set( Monster::ORC, spell == "hypnotize" ? 1 : 100 );
        neutral.GetTroop( 0 )->Set( Monster::PEASANT, 10 );
        Rand::PCG32 random( 32 );
        Battle::Arena arena( blue, neutral, 0, true, random );
        auto * victim = arena.getAttackingForce().at( 0 ); auto * caster = arena.getDefendingForce().at( 0 );
        victim->SetPosition( 46 ); caster->SetPosition( 47 );
        Battle::Command command( Battle::Command::ATTACK, caster->GetUID(), victim->GetUID(), -1, victim->GetHeadIndex(), -1 );
        arena.ApplyAction( command );
        check( caster->isValid(), "modular spell caster survives graphical fixture" );
        if ( spell == "petrify" ) check( victim->Modes( Battle::SP_STONE ) && victim->isConstruct(), "animated on-hit Petrify affects a Construct" );
        if ( spell == "disjunction" ) check( victim->isDisjoined(), "animated modular Disjunction strips the attacked stack" );
        if ( spell == "hypnotize" ) check( victim->Modes( Battle::SP_HYPNOTIZE ), "animated creature-cast Hypnotize applies" );
        if ( spell.rfind( "resist_", 0 ) == 0 ) check( caster->Modes( Battle::SP_RESIST_FIRE | Battle::SP_RESIST_WATER | Battle::SP_RESIST_AIR | Battle::SP_RESIST_EARTH ),
                                                    "animated resistance is applied to the creature caster" );
        std::cout << "Animated neutral Peasant on-hit " << spell << " passed\n";
    }

    void animateCharge()
    {
        world.generateBattleOnlyMap( Maps::Ground::GRASS );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) Players::Get( color )->SetControl( CONTROL_AI );
        std::string error;
        check( fheroes2ex::ScenarioRules::loadFile( FHEROES2EX_SOURCE_DIR "/rulesets/exRebalance.yaml", error ), "load Charge preset" );
        Heroes hero( Heroes::SIRGALLANTH, Race::KNGT );
        hero.SetColor( PlayerColor::BLUE ); hero.GetArmy().Reset();
        hero.GetArmy().GetTroop( 0 )->Set( Monster::CAVALRY, 10 );
        hero.GetArmy().GetTroop( 1 )->Set( Monster::CHAMPION, 10 );
        hero.GetArmy().GetTroop( 2 )->Set( Monster::NOMAD, 10 );
        Army enemy; enemy.SetColor( PlayerColor::RED ); enemy.GetTroop( 0 )->Set( Monster::PEASANT, 10 );
        Rand::PCG32 random( 19 );
        Battle::Arena arena( hero.GetArmy(), enemy, 0, true, random );
        arena.getAttackingForce().NewTurn(); arena.getDefendingForce().NewTurn();
        arena.applyOpeningUnitBuffs();
        for ( const auto * unit : arena.getAttackingForce() ) {
            const uint32_t duration = unit->GetID() == Monster::NOMAD ? 0 : 1;
            check( unit->GetAffectedDuration( Battle::SP_HASTE ) == duration && unit->GetAffectedDuration( Battle::SP_BLOODLUST ) == duration
                       && unit->GetAffectedDuration( Battle::SP_STONESKIN ) == duration && !unit->Modes( Battle::MORALE_GOOD ),
                   "morale-style Charge animation grants one-round buffs only to Cavalry and Champions" );
        }
        std::cout << "Animated Charge passed\n";
    }

    void animateBloodlustRefresh()
    {
        world.generateBattleOnlyMap( Maps::Ground::GRASS );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) Players::Get( color )->SetControl( CONTROL_AI );
        std::string error;
        check( fheroes2ex::ScenarioRules::loadYaml( "version: 1\nunits:\n  ogre_lord:\n    attack: 5\n    damage_min: 10\n    damage_max: 10\n"
                "    on_hit_spells:\n      bloodlust:\n        chance: 100\n  orc:\n    defense: 1\n    hit_points: 1000\n", error ), "load guaranteed Ogre Bloodlust" );
        Army blue, neutral; blue.SetColor( PlayerColor::BLUE ); blue.GetTroop( 0 )->Set( Monster::ORC, 100 ); neutral.GetTroop( 0 )->Set( Monster::OGRE_LORD, 10 );
        Rand::PCG32 random( 32 ); Battle::Arena arena( blue, neutral, 0, true, random );
        auto * victim = arena.getAttackingForce().at( 0 ); auto * caster = arena.getDefendingForce().at( 0 );
        victim->SetPosition( 46 ); caster->SetPosition( 47 ); victim->SetModes( Battle::TR_RETALIATED );
        for ( int strike = 0; strike < 2; ++strike ) {
            if ( strike ) { caster->NewTurn(); check( caster->GetAffectedDuration( Battle::SP_BLOODLUST ) == 2, "animated Bloodlust ticks before refresh" ); }
            const auto hp = victim->GetHitPoints();
            Battle::Command command( Battle::Command::ATTACK, caster->GetUID(), victim->GetUID(), -1, victim->GetHeadIndex(), -1 ); arena.ApplyAction( command );
            check( hp - victim->GetHitPoints() == 170 && caster->GetAffectedDuration( Battle::SP_BLOODLUST ) == 3, "animated first proc and silent refresh both boost the triggering strike" );
        }
        std::cout << "Neutral Ogre pre-attack Bloodlust and silent refresh passed\n";
    }

    void animateAlliedSpell( const int id, const bool clickTarget = false, const Battle::CellDirection side = Battle::CellDirection::UNKNOWN, const bool blocked = false )
    {
        world.generateBattleOnlyMap( Maps::Ground::GRASS );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) Players::Get( color )->SetControl( CONTROL_AI );
        std::string error;
        check( fheroes2ex::ScenarioRules::loadFile( FHEROES2EX_SOURCE_DIR "/rulesets/exCasters.yaml", error ), "load spellcaster preset" );
        Army blue, neutral;
        blue.SetColor( PlayerColor::BLUE ); blue.GetTroop( 0 )->Set( Monster::ORC, 100 );
        neutral.GetTroop( 0 )->Set( id, 50 );
        neutral.GetTroop( 1 )->Set( id == Monster::POWER_LICH ? Monster::ZOMBIE : Monster::ARCHER, 30 );
        Rand::PCG32 random( 32 ); Battle::Arena arena( blue, neutral, 0, true, random );
        for ( auto & cell : *Battle::Arena::GetBoard() ) cell.SetObject( 0 );
        auto * caster = arena.getDefendingForce().at( 0 ); auto * ally = arena.getDefendingForce().at( 1 );
        caster->SetPosition( 46 ); ally->SetPosition( 50 ); arena.getAttackingForce().at( 0 )->SetPosition( 54 );
        const auto & config = *caster->getSpellcasting();
        const bool directional = side != Battle::CellDirection::UNKNOWN;
        Battle::Unit * target = config.selfOnly || ( clickTarget && !directional ) ? caster : ally;
        if ( directional ) caster->SetPosition( 48 );
        if ( blocked ) Battle::Board::GetCell( Battle::Board::GetIndexDirection( target->GetHeadIndex(), side ) )->SetObject( 1 );
        int32_t expectedDestination = -1;
        if ( id == Monster::ARCHMAGE ) { Battle::TargetInfo info( ally ); ally->ApplySpell( Spell::CURSE, nullptr, info ); }
        if ( id == Monster::WATER_ELEMENT || id == Monster::POWER_LICH ) {
            uint32_t killed = 0; ally->ApplyDamage( *arena.getAttackingForce().at( 0 ), id == Monster::POWER_LICH ? ally->GetHitPoints() : 9, killed, nullptr );
            Battle::Arena::GetBoard()->removeDeadUnits();
        }
        Battle::Actions actions;
        if ( clickTarget ) {
            // Exercise the actual board interaction and contextual shield cursor without a hero.
            Settings::Get().SetBattleMouseShaded( false );
            LocalEvent::Get().reset();
            const auto & rect = Battle::Board::GetCell( target->GetHeadIndex() )->GetPos();
            int x = rect.x + rect.width / 2, y = rect.y + rect.height / 2;
            if ( directional ) {
                switch ( side ) {
                case Battle::CellDirection::TOP_LEFT: x -= 10; y -= 10; break;
                case Battle::CellDirection::TOP_RIGHT: x += 10; y -= 10; break;
                case Battle::CellDirection::RIGHT: x += 12; break;
                case Battle::CellDirection::BOTTOM_RIGHT: x += 10; y += 10; break;
                case Battle::CellDirection::BOTTOM_LEFT: x -= 10; y += 10; break;
                case Battle::CellDirection::LEFT: x -= 12; break;
                default: break;
                }
                check( Battle::Board::GetCell( target->GetHeadIndex() )->GetTriangleDirection( { x, y } ) == Battle::asAttackDirection( side ), "mouse fixture selects requested sector" );
                expectedDestination = Battle::Board::GetIndexDirection( target->GetHeadIndex(), blocked ? Battle::CellDirection::BOTTOM_RIGHT : side );
            }
            SDL_Event event{}; event.type = SDL_MOUSEMOTION; event.motion.x = x; event.motion.y = y;
            check( SDL_PushEvent( &event ) == 1, "queue spell target mouse motion" );
            event = {}; event.type = SDL_MOUSEBUTTONDOWN; event.button.button = SDL_BUTTON_LEFT; event.button.state = SDL_PRESSED;
            event.button.x = x; event.button.y = y; check( SDL_PushEvent( &event ) == 1, "queue spell target press" );
            event.type = SDL_MOUSEBUTTONUP; event.button.state = SDL_RELEASED; check( SDL_PushEvent( &event ) == 1, "queue spell target release" );
            Battle::Arena::GetInterface()->HumanTurn( *caster, actions );
            check( Cursor::Get().Themes() == Cursor::SP_SHIELD && actions.size() == 1 && actions.front().GetType() == Battle::CommandType::UNIT_SPELLCAST,
                   "clicking ally or self selects Protect with shield cursor" );
            check( actions.front().size() == 3 && ( !directional || actions.front().at( 0 ) == expectedDestination ),
                   "Protect command preserves cursor-selected hex, with clockwise fallback for blocked side" );
            Settings::Get().SetBattleMouseShaded( true );
        }
        else actions.emplace_back( Battle::Command::UNIT_SPELLCAST, caster->GetUID(), target->GetUID() );
        auto & display = fheroes2::Display::instance();
        bool animatedAttack = false;
        const uint32_t shots = caster->GetShots();
        display.subscribe( {}, [&]() {
            const int state = caster->GetAnimationState();
            animatedAttack |= state >= Monster_Info::MELEE_TOP && state <= Monster_Info::RANG_BOT_END;
        } );
        arena.ApplyAction( actions.front() );
        display.subscribe( {}, {} );
        check( animatedAttack == !config.protect && caster->GetShots() == shots, "active casts play the attack animation without spending a shot, except Protect" );
        if ( directional ) check( caster->GetHeadIndex() == expectedDestination, "Protect executes exact mouse-selected destination" );
        check( caster->getSpellcastsUsed() == 1 && caster->Modes( Battle::TR_MOVED ), "animated active cast consumes one action and use" );
        if ( id == Monster::POWER_LICH ) check( ally->isValid(), "animated Animate Dead resurrects corpse" );
        if ( id == Monster::VETERAN_PIKEMAN ) check( caster->Modes( Battle::SP_SHIELD ) && target->Modes( Battle::SP_STONESKIN ), "animated Protect grants buffs" );
        std::cout << "Animated allied spell by " << caster->GetName() << " passed\n";
    }

    void animateMassBuff( const int spellId )
    {
        world.generateBattleOnlyMap( Maps::Ground::GRASS );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) Players::Get( color )->SetControl( CONTROL_AI );
        std::string error;
        check( fheroes2ex::ScenarioRules::loadFile( FHEROES2EX_SOURCE_DIR "/rulesets/exCasters.yaml", error ), "load mass spell rules" );
        const bool stoneskin = spellId == Spell::MASSSTONESKIN;
        Heroes caster( stoneskin ? Heroes::MYRA : Heroes::THUNDAX, stoneskin ? Race::WZRD : Race::BARB );
        caster.SetColor( PlayerColor::BLUE ); caster.GetArmy().Clean(); caster.SetSpellPoints( 20 );
        caster.AppendSpellToBook( spellId, true );
        caster.GetArmy().GetTroop( 0 )->Set( Monster::PEASANT, 100 );
        caster.GetArmy().GetTroop( 1 )->Set( Monster::ARCHER, 100 );
        Army opponents; opponents.SetColor( PlayerColor::RED ); opponents.GetTroop( 0 )->Set( Monster::OGRE, 100 );
        Rand::PCG32 random( 55 ); Battle::Arena arena( caster.GetArmy(), opponents, 0, true, random );
        // Pixel assertions require unobscured creatures, independently of earlier fixtures' terrain RNG.
        for ( auto & cell : *Battle::Arena::GetBoard() ) cell.SetObject( 0 );
        arena.getAttackingForce().at( 0 )->SetPosition( 46 );
        arena.getAttackingForce().at( 1 )->SetPosition( 68 );
        auto targets = arena.GetTargetsForSpell( &caster, spellId, -1 );
        check( caster.CanCastSpell( spellId ), "Hero can cast the new mass spell" );
        struct Sample { int x, y; uint8_t color; };
        std::vector<std::vector<Sample>> samples;
        bool simultaneous = false;
        auto & display = fheroes2::Display::instance();
        if ( !stoneskin ) {
            for ( const auto & target : targets ) {
                const auto & unit = *target.defender;
                const auto & original = Assets::getImage( unit.GetMonsterSprite(), unit.GetFrame() );
                fheroes2::Sprite red( original ), mixed( original );
                fheroes2::ApplyPalette( red, PAL::GetPalette( PAL::PaletteType::RED ) );
                fheroes2::AlphaBlit( red, mixed, 100 );
                const auto & cell = unit.GetRectPosition();
                auto & pixels = samples.emplace_back();
                for ( int y = 0; y < original.height(); ++y ) {
                    for ( int x = 0; x < original.width(); ++x ) {
                        const int offset = y * original.width() + x;
                        if ( original.transform()[offset] == 0 && original.image()[offset] != mixed.image()[offset] )
                            pixels.push_back( { cell.x + cell.width / 2 + original.x() + x, cell.y + cell.height + original.y() - 9 + y, mixed.image()[offset] } );
                    }
                }
                check( pixels.size() > 20, "Bloodlust screenshot has enough colored creature pixels" );
            }
            display.subscribe( {}, [&]() {
                bool all = true;
                for ( const auto & pixels : samples ) {
                    size_t matched = 0;
                    for ( const auto & pixel : pixels ) {
                        if ( pixel.x >= 0 && pixel.y >= 0 && pixel.x < display.width() && pixel.y < display.height()
                             && display.image()[pixel.y * display.width() + pixel.x] == pixel.color ) ++matched;
                    }
                    all = all && matched * 10 > pixels.size() * 9;
                }
                simultaneous = simultaneous || all;
            } );
        }
        arena.GetInterface()->redrawActionSpellCastPart1( spellId, -1, &caster, targets );
        display.subscribe( {}, {} );
        if ( !stoneskin ) check( simultaneous, "Mass Bloodlust tints both creature sprites during the same rendered frame" );
        for ( auto & target : targets ) target.defender->ApplySpell( spellId, &caster, target );
        arena.GetInterface()->redrawActionSpellCastPart2( spellId, targets );
        caster.SpellCasted( spellId );
        check( caster.GetSpellPoints() == 11, "Animated mass cast pays class cost of nine MP" );
        for ( const auto * unit : arena.getAttackingForce().getUnits() ) {
            check( unit->Modes( stoneskin ? Battle::SP_STONESKIN : Battle::SP_BLOODLUST ), "Animated mass buff affects both allied stacks" );
        }
        check( !Assets::getImage( ICN::SPELLS, Spell( spellId ).IndexSprite() ).empty(), "New mass spell has a native mass-style icon" );
    }

    void animateOpeningSpells()
    {
        world.generateBattleOnlyMap( Maps::Ground::GRASS );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) Players::Get( color )->SetControl( CONTROL_AI );
        std::string error;
        check( fheroes2ex::ScenarioRules::loadFile( FHEROES2EX_SOURCE_DIR "/rulesets/exUnlimited.yaml", error ), "load automatic artifact buffs" );
        Heroes hero( Heroes::SIRGALLANTH, Race::KNGT );
        hero.SetColor( PlayerColor::BLUE ); hero.GetArmy().Clean();
        hero.GetArmy().GetTroop( 0 )->Set( Monster::PEASANT, 10 );
        hero.GetArmy().GetTroop( 1 )->Set( Monster::ARCHER, 10 );
        hero.GetBagArtifacts().PushArtifact( Artifact::PANOPLY_DRAGON_SLAYER );
        hero.GetBagArtifacts().PushArtifact( Artifact::SIEGE_MASTERS_ARSENAL );
        Army enemy; enemy.SetColor( PlayerColor::RED ); enemy.GetTroop( 0 )->Set( Monster::OGRE, 100 );
        Rand::PCG32 random( 19 ); Battle::Arena arena( hero.GetArmy(), enemy, 0, true, random );
        arena.getAttackingForce().NewTurn(); arena.getDefendingForce().NewTurn();
        unsigned frames = 0;
        auto & display = fheroes2::Display::instance();
        display.subscribe( {}, [&]() { ++frames; } );
        const auto mana = hero.GetSpellPoints();
        arena.applyOpeningUnitBuffs();
        const unsigned firstFrames = frames;
        arena.applyOpeningUnitBuffs();
        display.subscribe( {}, {} );
        check( firstFrames > 0 && frames == firstFrames && hero.GetSpellPoints() == mana, "automatic artifact spells animate once without spending mana" );
        for ( const auto * unit : arena.getAttackingForce() ) {
            for ( const auto mode : { Battle::SP_DRAGONSLAYER, Battle::SP_STONESKIN, Battle::SP_SHIELD } )
                check( unit->GetAffectedDuration( mode ) == 10, "animated opening spells retain full ten-round duration on every ally" );
            check( !unit->Modes( Battle::TR_MOVED ), "automatic spell animation does not consume unit actions" );
        }
        check( !arena.getDefendingForce().at( 0 )->Modes( Battle::SP_DRAGONSLAYER | Battle::SP_STONESKIN | Battle::SP_SHIELD ),
               "automatic buffs do not affect the opposing army" );
        std::cout << "Automatic opening artifact spell animations passed\n";
    }

    void animateAlternateAction( const int id, const bool alternate, const bool ground, const bool rebind = false, const bool rightShift = false,
                                 const bool staleShift = false )
    {
        world.generateBattleOnlyMap( Maps::Ground::GRASS );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) Players::Get( color )->SetControl( CONTROL_AI );
        std::string error;
        check( fheroes2ex::ScenarioRules::loadFile( FHEROES2EX_SOURCE_DIR "/rulesets/exRebalance.yaml", error ), "load alternate battle actions" );
        Army blue, red; blue.SetColor( PlayerColor::BLUE ); red.SetColor( PlayerColor::RED );
        blue.GetTroop( 0 )->Set( id, 10 ); red.GetTroop( 0 )->Set( Monster::OGRE, 1000 );
        Rand::PCG32 random( 32 ); Battle::Arena arena( blue, red, 0, true, random );
        for ( auto & cell : *Battle::Arena::GetBoard() ) cell.SetObject( 0 );
        auto * source = arena.getAttackingForce().at( 0 ); auto * target = arena.getDefendingForce().at( 0 );
        source->SetPosition( 45 ); target->SetPosition( ground ? 49 : 48 );
        const auto shots = source->GetShots(), hp = target->GetHitPoints();
        const bool mouseShaded = Settings::Get().BattleShowMouseShadow();
        Settings::Get().SetBattleMouseShaded( false );
        LocalEvent::Get().reset();
        SDL_SetModState( alternate && !rebind ? ( rightShift ? KMOD_RSHIFT : KMOD_LSHIFT ) : KMOD_NONE );
        Game::setHotKeyForEvent( Game::HotKeyEvent::BATTLE_ALTERNATE_ACTION, rebind ? fheroes2::Key::KEY_F2 : fheroes2::Key::KEY_LEFT_SHIFT );
        const auto & rect = Battle::Board::GetCell( 48 )->GetPos();
        const int x = rect.x + rect.width / 2 - 10, y = rect.y + rect.height / 2;
        SDL_Event event{}; event.type = SDL_MOUSEMOTION; event.motion.x = x; event.motion.y = y;
        check( SDL_PushEvent( &event ) == 1, "queue attack target motion" );
        // A missed key-up (for example after switching windows) must not override SDL's released Shift state.
        if ( alternate || staleShift ) {
            SDL_Event key{}; key.type = SDL_KEYDOWN; key.key.state = SDL_PRESSED;
            key.key.keysym.sym = rebind ? SDLK_F2 : rightShift ? SDLK_RSHIFT : SDLK_LSHIFT;
            check( SDL_PushEvent( &key ) == 1, "queue alternate-action key" );
        }
        event = {}; event.type = SDL_MOUSEBUTTONDOWN; event.button.button = SDL_BUTTON_LEFT; event.button.state = SDL_PRESSED;
        event.button.x = x; event.button.y = y; check( SDL_PushEvent( &event ) == 1, "queue attack press" );
        event.type = SDL_MOUSEBUTTONUP; event.button.state = SDL_RELEASED; check( SDL_PushEvent( &event ) == 1, "queue attack release" );
        Game::setHotKeyForEvent( Game::HotKeyEvent::BATTLE_SKIP, fheroes2::Key::KEY_SPACE );
        const auto timeout = SDL_AddTimer( 3000, []( Uint32, void * ) -> Uint32 {
            SDL_Event skip{}; skip.type = SDL_KEYDOWN; skip.key.state = SDL_PRESSED; skip.key.keysym.sym = SDLK_SPACE;
            SDL_PushEvent( &skip );
            return 0;
        }, nullptr );
        Battle::Actions actions; Battle::Arena::GetInterface()->HumanTurn( *source, actions );
        SDL_RemoveTimer( timeout );
        Settings::Get().SetBattleMouseShaded( mouseShaded );
        SDL_SetModState( KMOD_NONE ); LocalEvent::Get().reset();
        Game::setHotKeyForEvent( Game::HotKeyEvent::BATTLE_ALTERNATE_ACTION, fheroes2::Key::KEY_LEFT_SHIFT );
        const auto expected = ground ? ( alternate ? Battle::CommandType::AREA_SHOT : Battle::CommandType::MOVE ) : Battle::CommandType::ATTACK;
        check( actions.size() == 1 && actions.front().GetType() == expected, "contextual click creates the selected alternate or ordinary action" );
        arena.ApplyAction( actions.front() );
        if ( !ground && ( alternate || shots == 0 ) ) check( source->GetHeadIndex() != 45 && source->GetShots() == shots && hp > target->GetHitPoints(), "melee moves, strikes, and preserves shots" );
        else if ( !ground || alternate ) check( source->GetHeadIndex() == 45 && source->GetShots() == shots - 1 && hp > target->GetHitPoints(), "ranged animation hits the selected unit or ground cloud without moving" );
        else check( source->GetHeadIndex() == 48 && source->GetShots() == shots, "releasing alternate action restores ordinary movement" );
        std::cout << "Animated alternate action for " << source->GetName() << " passed\n";
    }

    void animateGroundCloudEdges()
    {
        world.generateBattleOnlyMap( Maps::Ground::GRASS );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) Players::Get( color )->SetControl( CONTROL_AI );
        std::string error;
        check( fheroes2ex::ScenarioRules::loadFile( FHEROES2EX_SOURCE_DIR "/rulesets/exRebalance.yaml", error ), "load cloud edge cases" );
        Army blue, red; blue.SetColor( PlayerColor::BLUE ); red.SetColor( PlayerColor::RED );
        blue.GetTroop( 0 )->Set( Monster::LICH, 10 ); red.GetTroop( 0 )->Set( Monster::OGRE, 100 );
        Rand::PCG32 random( 32 ); Battle::Arena arena( blue, red, 0, true, random );
        auto * shooter = arena.getAttackingForce().at( 0 ); auto * enemy = arena.getDefendingForce().at( 0 );
        shooter->SetPosition( 45 ); enemy->SetPosition( 49 );
        const auto hp = enemy->GetHitPoints(), ownHP = shooter->GetHitPoints(), ammo = shooter->GetShots();
        Battle::Command empty( Battle::Command::AREA_SHOT, shooter->GetUID(), 10 ); arena.ApplyAction( empty );
        check( shooter->GetHitPoints() == ownHP && enemy->GetHitPoints() == hp && shooter->GetShots() == ammo - 1,
               "a cloud with no victims still animates and spends a shot" );
        shooter->NewTurn();
        uint32_t killed = 0; shooter->ApplyDamage( *enemy, ownHP - 1, killed, nullptr );
        Battle::Command selfHit( Battle::Command::AREA_SHOT, shooter->GetUID(), 46 ); arena.ApplyAction( selfHit );
        check( !shooter->isValid() && shooter->GetShots() == ammo - 2 && enemy->GetHitPoints() == hp,
               "friendly-fire cloud can kill its shooter without invalidating animation or ammunition accounting" );
        check( shooter->GetAnimationState() == Monster_Info::KILL && shooter->isFinishAnimFrame(), "lethal self-hit leaves the shooter in its final death frame" );
        Battle::Arena::GetBoard()->removeDeadUnits();
        std::cout << "Animated empty cloud and lethal self-hit passed\n";
    }

    void showOpeningDivination()
    {
        world.generateBattleOnlyMap( Maps::Ground::GRASS );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) {
            Players::Get( color )->SetControl( CONTROL_AI );
        }
        std::string error;
        check( fheroes2ex::ScenarioRules::loadYaml( "version: 1\nskills:\n  divination:\n    enabled: true\n", error ), "load opening Divination" );
        Heroes learner( Heroes::SIRGALLANTH, Race::KNGT ), source( Heroes::ALAMAR, Race::WRLK );
        learner.SetColor( PlayerColor::BLUE );
        source.SetColor( PlayerColor::RED );
        learner.SpellBookDeactivate();
        learner.SpellBookActivate();
        source.SpellBookDeactivate();
        source.SpellBookActivate();
        learner.LearnSkill( Skill::Secondary( Skill::Secondary::DIVINATION, Skill::Level::EXPERT ) );
        learner.LearnSkill( Skill::Secondary( Skill::Secondary::WISDOM, Skill::Level::EXPERT ) );
        for ( const int id : { Spell::FIREBALL, Spell::COLDRING, Spell::DEATHWAVE } ) {
            source.AppendSpellToBook( id, true );
        }
        learner.GetArmy().Reset();
        source.GetArmy().Reset();
        learner.GetArmy().GetTroop( 0 )->Set( Monster::PEASANT, 10 );
        source.GetArmy().GetTroop( 0 )->Set( Monster::PEASANT, 10 );
        Players::Get( PlayerColor::BLUE )->SetControl( CONTROL_HUMAN );
        LocalEvent::Get().reset();
        SDL_Event event{};
        event.type = SDL_KEYDOWN;
        event.key.state = SDL_PRESSED;
        event.key.keysym.sym = SDLK_RETURN;
        check( SDL_PushEvent( &event ) == 1, "queue the single opening Divination dialog close" );
        SpellStorage learned;
        {
            // Quick combat announces learning before simulating the battle and showing its result pane.
            Rand::PCG32 random( 17 );
            Battle::Arena arena( learner.GetArmy(), source.GetArmy(), 0, false, random );
            learned = learner.getMagicBookSpells();
            check( arena.GetTurnNumber() == 0 && !learned.empty(), "opening spells learned and announced before any quick-combat turn" );
            arena.undoOpeningSpellLearning();
        }
        LocalEvent::Get().reset();
        {
            // There is deliberately no close event: a repeated dialog would hang this regression.
            Rand::PCG32 random( 17 );
            Battle::Arena arena( learner.GetArmy(), source.GetArmy(), 0, true, random, false );
            check( learner.getMagicBookSpells() == learned, "manual replay retains seeded learning without announcing it twice" );
        }
        std::cout << "Opening Divination single announcement and replay passed\n";
    }

    void animateHeroPetrify()
    {
        world.generateBattleOnlyMap( Maps::Ground::GRASS );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) {
            Players::Get( color )->SetControl( CONTROL_AI );
        }
        std::string error;
        check( fheroes2ex::ScenarioRules::loadFile( FHEROES2EX_SOURCE_DIR "/rulesets/exCasters.yaml", error ), "load Petrify rules" );
        Heroes caster( Heroes::MYRA, Race::WZRD );
        caster.SetColor( PlayerColor::BLUE );
        caster.SetSpellPoints( 20 );
        caster.AppendSpellToBook( Spell::PETRIFY, true );
        caster.GetArmy().Clean();
        caster.GetArmy().GetTroop( 0 )->Set( Monster::PEASANT, 100 );
        Army enemies;
        enemies.SetColor( PlayerColor::RED );
        enemies.GetTroop( 0 )->Set( Monster::TITAN, 10 );
        Rand::PCG32 random( 31 );
        Battle::Arena arena( caster.GetArmy(), enemies, 0, true, random );
        auto * titan = arena.getDefendingForce().at( 0 );
        auto targets = arena.GetTargetsForSpell( &caster, Spell::PETRIFY, titan->GetHeadIndex() );
        check( caster.CanCastSpell( Spell::PETRIFY ) && targets.size() == 1, "hero can target a Titan with Petrify" );
        arena.GetInterface()->redrawActionSpellCastPart1( Spell::PETRIFY, titan->GetHeadIndex(), &caster, targets );
        for ( auto & target : targets ) {
            target.defender->ApplySpell( Spell::PETRIFY, &caster, target );
        }
        arena.GetInterface()->redrawActionSpellCastPart2( Spell::PETRIFY, targets );
        caster.SpellCasted( Spell::PETRIFY );
        check( caster.GetSpellPoints() == 8 && titan->GetAffectedDuration( Battle::SP_STONE ) == 3, "animated Petrify pays 12 MP and petrifies for three rounds" );
        fheroes2::Sprite icon;
        check( fheroes2ex::loadSpellIcon( Spell::PETRIFY, icon ) && samePixels( icon, Assets::getImage( ICN::SPELLS, Spell( Spell::PETRIFY ).IndexSprite() ) ),
               "Petrify uses the supplied petrified-face illustration" );
        check( !Assets::getImage( ICN::SPELLINL, 11 ).empty(), "Petrify status icon uses the new illustration" );
        captureStatus( *titan, 11, "/tmp/fheroes2ex-petrify-indicator.bmp" );
        std::cout << "Hero Petrify animation and icon passed\n";
    }

    void animateHeroDoom()
    {
        world.generateBattleOnlyMap( Maps::Ground::GRASS );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) {
            Players::Get( color )->SetControl( CONTROL_AI );
        }
        std::string error;
        check( fheroes2ex::ScenarioRules::loadFile( FHEROES2EX_SOURCE_DIR "/rulesets/exCasters.yaml", error ), "load Doom rules" );
        Heroes caster( Heroes::MYRA, Race::WZRD );
        caster.SetColor( PlayerColor::BLUE );
        caster.SetSpellPoints( 20 );
        caster.AppendSpellToBook( Spell::DOOM, true );
        caster.GetArmy().Clean();
        caster.GetArmy().GetTroop( 0 )->Set( Monster::PEASANT, 100 );
        Army enemies;
        enemies.SetColor( PlayerColor::RED );
        enemies.GetTroop( 0 )->Set( Monster::TITAN, 10 );
        Rand::PCG32 random( 31 );
        Battle::Arena arena( caster.GetArmy(), enemies, 0, true, random );
        auto * titan = arena.getDefendingForce().at( 0 );
        const uint32_t hp = titan->GetHitPoints();
        Battle::SpellTestAccess::beginTurn( arena, *arena.getAttackingForce().at( 0 ) );
        Battle::Command cast( Battle::Command::SPELLCAST, Spell::DOOM, titan->GetHeadIndex() );
        arena.ApplyAction( cast );
        check( caster.GetSpellPoints() == 5 && titan->getDoomedRounds() == 3 && hp - titan->GetHitPoints() == static_cast<uint32_t>( 30 * caster.GetPower() ),
               "animated hero Doom reaches its target, inflicts damage and costs 15 MP" );
        captureStatus( *titan, 22, "/tmp/fheroes2ex-doom-indicator.bmp" );
        std::cout << "Hero Doom animation and indicator passed\n";
    }

    void animatePhantomsAndSuspension()
    {
        world.generateBattleOnlyMap( Maps::Ground::GRASS );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) {
            Players::Get( color )->SetControl( CONTROL_AI );
        }
        std::string error;
        check( fheroes2ex::ScenarioRules::loadFile( FHEROES2EX_SOURCE_DIR "/rulesets/exCasters.yaml", error ), "load Phantom and Banish rules" );
        Heroes caster( Heroes::MYRA, Race::WZRD );
        caster.SetColor( PlayerColor::BLUE );
        caster.SetSpellPoints( 50 );
        caster.AppendSpellToBook( Spell::PHANTOMARCHER, true );
        caster.AppendSpellToBook( Spell::BANISH, true );
        caster.GetArmy().Clean();
        caster.GetArmy().GetTroop( 0 )->Set( Monster::PEASANT, 100 );
        Heroes opposingHero( Heroes::ALAMAR, Race::WRLK );
        opposingHero.SetColor( PlayerColor::RED );
        auto & enemies = opposingHero.GetArmy();
        enemies.Clean();
        enemies.GetTroop( 0 )->Set( Monster::ORC, 100 );
        Rand::PCG32 random( 31 );
        Battle::Arena arena( caster.GetArmy(), enemies, 0, true, random );
        for ( auto & cell : *Battle::Arena::GetBoard() ) cell.SetObject( 0 );
        auto & mover = *arena.getAttackingForce().at( 0 );
        auto & target = *arena.getDefendingForce().at( 0 );
        Battle::SpellTestAccess::beginTurn( arena, mover );
        Battle::Command summon( Battle::Command::SPELLCAST, Spell::PHANTOMARCHER, -1 );
        arena.ApplyAction( summon );
        auto & phantom = *arena.getAttackingForce().at( 1 );
        check( phantom.GetCustomAlpha() == 255 && phantom.hasMagicArrows()
                   && !samePixels( Assets::getImage( phantom.GetMonsterSprite(), 1 ), Assets::getImage( ICN::ARCHER2, 1 ) ),
               "summoning animates a phantasmal Ranger sprite" );

        const auto hp = target.GetHitPoints();
        Battle::Command shoot( Battle::Command::ATTACK, phantom.GetUID(), target.GetUID(), -1, target.GetHeadIndex(), -1 );
        auto & display = fheroes2::Display::instance();
        bool firstShotAnimated = false;
        bool secondShotAnimated = false;
        display.subscribe( {}, [&]() {
            const int state = phantom.GetAnimationState();
            if ( state >= Monster_Info::RANG_TOP && state <= Monster_Info::RANG_BOT_END ) {
                firstShotAnimated |= phantom.GetShots() == 8;
                secondShotAnimated |= phantom.GetShots() == 7;
            }
        } );
        arena.ApplyAction( shoot );
        display.subscribe( {}, {} );
        check( target.GetHitPoints() < hp && phantom.GetShots() == 6 && firstShotAnimated && secondShotAnimated,
               "both Magic Arrows play a shooting animation" );

        while ( phantom.GetShots() > 1 ) {
            phantom.PostShotAction();
        }
        phantom.NewTurn();
        bool expirationFaded = false;
        display.subscribe( {}, [&]() { expirationFaded |= phantom.isValid() && phantom.GetCustomAlpha() < 255; } );
        Battle::Command finalArrow( Battle::Command::ATTACK, phantom.GetUID(), target.GetUID(), -1, target.GetHeadIndex(), -1 );
        arena.ApplyAction( finalArrow );
        display.subscribe( {}, {} );
        check( expirationFaded && !phantom.isValid() && phantom.GetCustomAlpha() == 0, "an expiring Phantom stack fades away before it leaves" );

        caster.ResetModes( Heroes::SPELLCASTED );
        mover.SetPosition( 44 );
        target.SetPosition( 45 );
        Battle::Command suspend( Battle::Command::SPELLCAST, Spell::BANISH, target.GetHeadIndex() );
        bool fadeRendered = false;
        display.subscribe( {}, [&]() { fadeRendered |= target.GetCustomAlpha() < 255; } );
        arena.ApplyAction( suspend );
        display.subscribe( {}, {} );
        check( target.isSuspended() && fadeRendered && target.GetCustomAlpha() == 255 && M82::FromSpell( Spell::BANISH ) == M82::SUMNELM,
               "animated Banish shades a suspended target with the summoning sound" );
        Battle::Command walk( Battle::Command::MOVE, mover.GetUID(), 46 );
        arena.ApplyAction( walk );
        check( mover.GetHeadIndex() == 46 && Battle::Board::GetCell( 45 )->GetUnit() == &target, "animated walk preserves the suspended occupant" );

        auto * elemental = arena.summonCreatures( Spell::SUMMONFELEMENT, opposingHero );
        check( elemental && elemental->isValid(), "prepare a summoned Elemental for the erasure" );
        caster.ResetModes( Heroes::SPELLCASTED );
        Battle::Command erase( Battle::Command::SPELLCAST, Spell::BANISH, elemental->GetHeadIndex() );
        arena.ApplyAction( erase );
        check( !elemental->isValid() && elemental->GetCustomAlpha() == 0, "Banish erases summoned stacks completely" );
    }

    void animateDisjunction()
    {
        world.generateBattleOnlyMap( Maps::Ground::GRASS );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) {
            Players::Get( color )->SetControl( CONTROL_AI );
        }
        std::string error;
        check( fheroes2ex::ScenarioRules::loadFile( FHEROES2EX_SOURCE_DIR "/rulesets/exCasters.yaml", error ), "load Disjunction rules" );
        Heroes caster( Heroes::MYRA, Race::WZRD );
        caster.SetColor( PlayerColor::BLUE );
        caster.SetSpellPoints( 30 );
        caster.AppendSpellToBook( Spell::DISJUNCTION, true );
        caster.GetArmy().Clean();
        caster.GetArmy().GetTroop( 0 )->Set( Monster::PEASANT, 100 );
        Army enemies;
        enemies.SetColor( PlayerColor::RED );
        enemies.GetTroop( 0 )->Set( Monster::BLACK_DRAGON, 10 );
        Rand::PCG32 random( 31 );
        Battle::Arena arena( caster.GetArmy(), enemies, 0, true, random );
        auto * dragon = arena.getDefendingForce().at( 0 );
        auto targets = arena.GetTargetsForSpell( &caster, Spell::DISJUNCTION, dragon->GetHeadIndex() );
        check( caster.CanCastSpell( Spell::DISJUNCTION ) && targets.size() == 1, "hero can target a Black Dragon with Disjunction" );
        Battle::SpellTestAccess::beginTurn( arena, *arena.getAttackingForce().at( 0 ) );
        Battle::Command cast( Battle::Command::SPELLCAST, Spell::DISJUNCTION, dragon->GetHeadIndex() );
        arena.ApplyAction( cast );
        check( caster.GetSpellPoints() == 15 && dragon->isDisjoined() && dragon->GetMagicResist( Spell::BLIND, &caster ) == 0,
               "animated Disjunction pays 15 MP and removes dragon immunity" );
        fheroes2::Sprite supplied;
        check( fheroes2ex::loadSpellIcon( Spell::DISJUNCTION, supplied ) && supplied.width() == 48 && supplied.height() == 44
                   && samePixels( Assets::getImage( ICN::SPELLS, Spell( Spell::DISJUNCTION ).IndexSprite() ), supplied ),
               "Disjunction uses the supplied art on the standard spellbook canvas" );
        check( fheroes2ex::loadSpellIndicator( fheroes2ex::SpellIndicator::DISJUNCTION, supplied )
                   && samePixels( Assets::getImage( ICN::SPELCO, Cursor::SP_DISJUNCTION & 0xff ), supplied )
                   && samePixels( Assets::getImage( ICN::SPELLINL, 20 ), supplied ),
               "Disjunction uses the supplied status art for its targeting cursor and troop indicator" );
        check( !Assets::getImage( ICN::SPELCO, Cursor::SP_DISJUNCTION & 0xff ).empty()
                   && !Assets::getImage( ICN::MONO_CURSOR_SPELBW, Cursor::SP_DISJUNCTION & 0xff ).empty(), "new spell has color and monochrome targeting cursors" );
        check( Assets::getImageCount( ICN::DISJUNCTION_IMPACT ) == Assets::getImageCount( ICN::ICECLOUD )
                   && !samePixels( Assets::getImage( ICN::DISJUNCTION_IMPACT, 0 ), Assets::getImage( ICN::ICECLOUD, 0 ) ),
               "Disjunction's white impact preserves Cold Ray animation frames" );
        captureStatus( *dragon, 20, "/tmp/fheroes2ex-disjunction-indicator.bmp" );
        std::cout << "Disjunction animation and permanent indicator passed\n";
    }

    void animateReturning()
    {
        world.generateBattleOnlyMap( Maps::Ground::GRASS );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) Players::Get( color )->SetControl( CONTROL_AI );
        std::string error;
        check( fheroes2ex::ScenarioRules::loadYaml( "version: 1\nunits:\n  phoenix:\n    hit_points: 125\n    returning: 10\n"
                "  peasant:\n    attack: 255\n    damage_min: 150\n    damage_max: 150\n", error ), "load Returning animation rules" );
        Army blue, neutral;
        blue.SetColor( PlayerColor::BLUE ); blue.GetTroop( 0 )->Set( Monster::PEASANT, 1 ); neutral.GetTroop( 0 )->Set( Monster::PHOENIX, 1 );
        Rand::PCG32 random( 33 );
        Battle::Arena arena( blue, neutral, 0, true, random );
        auto * attacker = arena.getAttackingForce().at( 0 ); auto * phoenix = arena.getDefendingForce().at( 0 );
        attacker->SetPosition( 46 ); phoenix->SetPosition( 47 );
        Battle::Command command( Battle::Command::ATTACK, attacker->GetUID(), phoenix->GetUID(), -1, phoenix->GetHeadIndex(), -1 );
        arena.ApplyAction( command ); Battle::Arena::GetBoard()->removeDeadUnits();
        check( phoenix->isValid() && phoenix->hasReturned() && phoenix->GetHitPoints() == 12, "animated neutral Phoenix returns with partial HP" );
        std::cout << "Animated Phoenix Returning passed\n";
    }

    void animateGenieSummoning( const bool defendingHero )
    {
        World::Get().generateBattleOnlyMap( Maps::Ground::GRASS );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const PlayerColor color : PlayerColorsVector( Color::allPlayerColors() ) ) Players::Get( color )->SetControl( CONTROL_AI );
        Heroes hero( Heroes::LORDKILBURN, Race::KNGT );
        hero.SetColor( defendingHero ? PlayerColor::RED : PlayerColor::BLUE );
        hero.GetArmy().Reset();
        hero.GetArmy().GetTroop( 0 )->Set( Monster::PEASANT, 100 );
        hero.GetBagArtifacts().PushArtifact( Artifact::SOLMYRS_LAMP );
        hero.SpellBookActivate();
        Army neutrals;
        neutrals.GetTroop( 0 )->Set( Monster::PEASANT, 100 );
        Rand::PCG32 random( 23 );
        Battle::Arena arena( defendingHero ? neutrals : hero.GetArmy(), defendingHero ? hero.GetArmy() : neutrals, 0, true, random );
        auto * genie = arena.summonCreatures( Spell::SUMMONGENIES, hero );
        check( genie && genie->GetID() == Monster::GENIE, "create animated Genie summon" );
        Battle::TargetsInfo targets;
        targets.emplace_back( genie );
        arena.GetInterface()->redrawActionSpellCastPart1( Spell::SUMMONGENIES, genie->GetHeadIndex(), &hero, targets );
        arena.GetInterface()->redrawActionSpellCastPart2( Spell::SUMMONGENIES, targets );
        check( genie->GetCustomAlpha() == 255, "Genie summon becomes fully visible" );
        std::cout << "Animated Genie summon on " << ( defendingHero ? "defending" : "attacking" ) << " side passed\n";
    }

    void animateSolmyr( const bool alternate )
    {
        world.generateBattleOnlyMap( Maps::Ground::GRASS );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) Players::Get( color )->SetControl( CONTROL_AI );
        std::string error;
        check( fheroes2ex::ScenarioRules::loadYaml( "version: 1\nartifacts:\n  extended_combinations: true\n", error ), "enable Lamp fixture" );
        Heroes hero( Heroes::SIRGALLANTH, Race::KNGT );
        hero.SetColor( PlayerColor::BLUE );
        hero.GetArmy().Reset();
        hero.GetArmy().GetTroop( 0 )->Set( Monster::PEASANT, 100 );
        hero.GetBagArtifacts().PushArtifact( Artifact::SOLMYRS_LAMP );
        Army enemies;
        enemies.GetTroop( 0 )->Set( Monster::OGRE, 1000 );
        Rand::PCG32 random( 91 );
        Battle::Arena arena( hero.GetArmy(), enemies, 0, true, random );
        for ( auto & cell : *Battle::Arena::GetBoard() ) cell.SetObject( 0 );
        auto * solmyr = arena.summonCreatures( Spell::SUMMONGENIE, hero );
        check( solmyr && solmyr->isSolmyr(), "create graphical Solmyr summon" );
        solmyr->SetCustomAlpha( 0 );
        Battle::TargetsInfo summons; summons.emplace_back( solmyr );
        arena.GetInterface()->redrawActionSpellCastPart1( Spell::SUMMONGENIE, solmyr->GetHeadIndex(), &hero, summons );
        check( solmyr->GetCustomAlpha() == 255, "Solmyr becomes visible after summoning" );
        auto * target = arena.getDefendingForce().at( 0 );
        solmyr->SetPosition( 45 ); target->SetPosition( 48 );
        Battle::SpellTestAccess::beginTurn( arena, *solmyr );
        SDL_FlushEvents( SDL_FIRSTEVENT, SDL_LASTEVENT );
        LocalEvent::Get().reset();
        SDL_SetModState( alternate ? KMOD_LSHIFT : KMOD_NONE );
        Game::setHotKeyForEvent( Game::HotKeyEvent::BATTLE_ALTERNATE_ACTION, fheroes2::Key::KEY_LEFT_SHIFT );
        const auto & rect = Battle::Board::GetCell( target->GetHeadIndex() )->GetPos();
        const int x = rect.x + rect.width / 2 - 10, y = rect.y + rect.height / 2;
        SDL_Event event{};
        event.type = SDL_MOUSEMOTION; event.motion.x = x; event.motion.y = y;
        check( SDL_PushEvent( &event ) == 1, "queue Solmyr target" );
        event = {}; event.type = SDL_MOUSEBUTTONDOWN; event.button.button = SDL_BUTTON_LEFT;
        event.button.state = SDL_PRESSED; event.button.x = x; event.button.y = y;
        check( SDL_PushEvent( &event ) == 1, "queue Solmyr click" );
        event.type = SDL_MOUSEBUTTONUP; event.button.state = SDL_RELEASED;
        check( SDL_PushEvent( &event ) == 1, "queue Solmyr release" );
        Game::setHotKeyForEvent( Game::HotKeyEvent::BATTLE_SKIP, fheroes2::Key::KEY_SPACE );
        const auto timeout = SDL_AddTimer( 3000, []( Uint32, void * ) -> Uint32 {
            SDL_Event skip{}; skip.type = SDL_KEYDOWN; skip.key.state = SDL_PRESSED; skip.key.keysym.sym = SDLK_SPACE;
            SDL_PushEvent( &skip ); return 0;
        }, nullptr );
        Battle::Actions actions;
        arena.GetInterface()->HumanTurn( *solmyr, actions );
        SDL_RemoveTimer( timeout );
        SDL_SetModState( KMOD_NONE );
        check( actions.size() == 1 && actions.front().GetType() == ( alternate ? Battle::CommandType::ATTACK : Battle::CommandType::SOLMYR_SPELLCAST ),
               "Solmyr primary casts; Shift selects ordinary Genie melee" );
        fheroes2::Save( fheroes2::Display::instance(), alternate ? "/tmp/fheroes2ex-solmyr-melee.bmp" : "/tmp/fheroes2ex-solmyr-spell.bmp" );
        arena.ApplyAction( actions.front() );
        if ( alternate ) check( solmyr->getSpellcastsUsed() == 0, "melee does not consume one of Solmyr's spells" );
        else {
            solmyr->NewTurn();
            Battle::Command second( Battle::Command::SOLMYR_SPELLCAST, solmyr->GetUID(), target->GetHeadIndex() );
            arena.ApplyAction( second );
            solmyr->NewTurn();
            Battle::Command third( Battle::Command::SOLMYR_SPELLCAST, solmyr->GetUID(), target->GetHeadIndex() );
            arena.ApplyAction( third );
            check( !solmyr->isValid() && solmyr->getSpellcastsUsed() == 3, "animated final chain makes Solmyr vanish" );
        }
        std::cout << "Solmyr summon, cursor, action and disappearance animation passed\n";
    }

    void animateEvilEye( const bool neutralAttacksFirst, const bool killsStack )
    {
        World::Get().generateBattleOnlyMap( Maps::Ground::GRASS );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const PlayerColor color : PlayerColorsVector( Color::allPlayerColors() ) ) Players::Get( color )->SetControl( CONTROL_AI );
        std::string error;
        check( fheroes2ex::ScenarioRules::loadYaml(
            "version: 1\nunits:\n  cyclops:\n    attack: 1\n    defense: 1\n    damage_min: 1\n    damage_max: 1\n    hit_points: 1000\n"
            "    on_hit_spells:\n      paralyze:\n        chance: 0\n    evil_eye:\n      chance: 100\n      creatures_per_kill: 5\n"
            "  peasant:\n    damage_min: 1\n    damage_max: 1\n    hit_points: 1000\n", error ), "cannot load Evil Eye animation rules" );
        Heroes hero( Heroes::LORDKILBURN, Race::KNGT );
        hero.SetColor( PlayerColor::BLUE );
        hero.GetArmy().Reset();
        const uint32_t initialCount = killsStack ? 2 : 100;
        hero.GetArmy().GetTroop( 0 )->Set( Monster::PEASANT, initialCount );
        Army neutrals;
        neutrals.GetTroop( 0 )->Set( Monster::CYCLOPS, 10 );
        Rand::PCG32 random( 13 );
        Battle::Arena arena( hero.GetArmy(), neutrals, 0, true, random );
        auto * commanded = arena.getAttackingForce().at( 0 );
        auto * neutral = arena.getDefendingForce().at( 0 );
        commanded->SetPosition( 46 );
        neutral->SetPosition( 47 );
        auto * attacker = neutralAttacksFirst ? neutral : commanded;
        auto * defender = neutralAttacksFirst ? commanded : neutral;
        Battle::Command attack( Battle::Command::ATTACK, attacker->GetUID(), defender->GetUID(), -1, defender->GetHeadIndex(), -1 );
        arena.ApplyAction( attack );
        check( commanded->GetCount() == initialCount - 2 && neutral->isValid(), "animated Evil Eye attack/retaliation casualty count" );
        check( !commanded->Modes( Battle::SP_PARALYZE ), "animated Evil Eye cannot paralyze as well" );
        std::cout << "Animated Evil Eye " << ( neutralAttacksFirst ? "attack" : "retaliation" ) << ( killsStack ? " killing stack" : " wounding stack" ) << " passed\n";
    }

    void animateNeutralAttack( const int monster, const bool neutralAttacksFirst )
    {
        World::Get().generateBattleOnlyMap( Maps::Ground::GRASS );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const PlayerColor color : PlayerColorsVector( Color::allPlayerColors() ) ) {
            Players::Get( color )->SetControl( CONTROL_AI );
        }
        const std::string unit = monster == Monster::BONE_DRAGON ? "bone_dragon" : monster == Monster::ZOMBIE ? "zombie" : "mutant_zombie";
        std::string error;
        check( fheroes2ex::ScenarioRules::loadYaml( "version: 1\nunits:\n  " + unit
                   + ":\n    damage_min: 1\n    damage_max: 1\n    wasting:\n      chance: 100\n      attack_reduction: 1\n      defense_reduction: 1\n", error ), "cannot load test rules" );
        Heroes hero( Heroes::LORDKILBURN, Race::KNGT );
        hero.SetColor( PlayerColor::BLUE );
        hero.GetArmy().Reset();
        hero.GetArmy().GetTroop( 0 )->Set( Monster::MUTANT_ZOMBIE, 100 );
        Army neutrals;
        neutrals.GetTroop( 0 )->Set( monster, 100 );
        Rand::PCG32 random( 13 );
        // This must create the actual battle interface: the no-interface test cannot detect a missing caster sprite.
        Battle::Arena arena( hero.GetArmy(), neutrals, 0, true, random );
        Battle::Unit * commanded = arena.getAttackingForce().at( 0 );
        Battle::Unit * neutral = arena.getDefendingForce().at( 0 );
        commanded->SetPosition( 44 );
        neutral->SetPosition( 45 );
        const auto attackBefore = commanded->GetAttack();
        const auto defenseBefore = commanded->GetDefense();
        Battle::Unit * attacker = neutralAttacksFirst ? neutral : commanded;
        Battle::Unit * defender = neutralAttacksFirst ? commanded : neutral;
        Battle::Command attack( Battle::Command::ATTACK, attacker->GetUID(), defender->GetUID(), -1, defender->GetHeadIndex(), -1 );
        arena.ApplyAction( attack );
        check( commanded->GetAttack() == attackBefore - 1 && commanded->GetDefense() == defenseBefore - 1,
               "animated neutral strike/retaliation did not apply Wasting" );
        check( commanded->isValid() && neutral->isValid(), "fixture unexpectedly killed a stack" );
        std::cout << "Animated " << unit << ( neutralAttacksFirst ? " attack" : " retaliation" ) << " passed\n";
    }
}

namespace
{
    void animateSwordOfFrost()
    {
        world.generateBattleOnlyMap( Maps::Ground::GRASS );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) Players::Get( color )->SetControl( CONTROL_AI );
        fheroes2ex::ScenarioRules::reset();
        Heroes hero( Heroes::SIRGALLANTH, Race::KNGT );
        hero.SetColor( PlayerColor::BLUE ); hero.GetArmy().Clean();
        hero.GetArmy().GetTroop( 0 )->Set( Monster::PALADIN, 10 );
        hero.GetBagArtifacts().PushArtifact( Artifact::SWORD_OF_FROST );
        Army enemies; enemies.SetColor( PlayerColor::RED );
        enemies.GetTroop( 0 )->Set( Monster::BLACK_DRAGON, 10 );
        enemies.GetTroop( 1 )->Set( Monster::TITAN, 10 );
        Rand::PCG32 random( 49 );
        Battle::Arena arena( hero.GetArmy(), enemies, 0, true, random );
        auto & display = fheroes2::Display::instance();
        int frames = 0;
        display.subscribe( {}, [&]() { ++frames; } );
        arena.applyOpeningUnitBuffs();
        display.subscribe( {}, {} );
        check( frames >= 20 && arena.getDefendingForce().at( 0 )->isFrostbitten() && arena.getDefendingForce().at( 1 )->isFrostbitten(),
               "full-screen freeze animation affects all immune enemy stacks" );
        fheroes2::Save( display, "/tmp/fheroes2ex-sword-of-frost.bmp" );
        auto * frozen = arena.getDefendingForce().at( 0 );
        captureStatus( *frozen, 19, "/tmp/fheroes2ex-freeze-indicator.bmp" );
        frozen->removeAffection( Battle::FROZEN );
        check( frozen->GetAffectedDuration( Battle::FROZEN ) == 0 && frozen->isFrostbitten(), "thawing clears the countdown but retains battle-long frost" );
        captureStatus( *frozen, 19, "/tmp/fheroes2ex-thawed-indicator.bmp" );
        std::cout << "Animated Sword of Frost opening effect passed\n";
    }

    void animateFrostWyrm()
    {
        world.generateBattleOnlyMap( Maps::Ground::GRASS );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) Players::Get( color )->SetControl( CONTROL_AI );
        std::string error;
        check( fheroes2ex::ScenarioRules::loadYaml( "version: 1\nunits:\n  frost_wyrm:\n    enabled: true\n    freeze_chance: 100\n", error ), error.c_str() );
        const Monster wyrm( Monster::FROST_WYRM );
        check( Assets::getImageCount( ICN::FROST_WYRM ) == Assets::getImageCount( ICN::DRAGBONE ), "Frost Wyrm has every Bone Dragon animation frame" );
        check( !samePixels( Assets::getImage( ICN::FROST_WYRM, 1 ), Assets::getImage( ICN::DRAGBONE, 1 ) ), "Frost Wyrm animation uses its own dark blue palette" );
        check( !Assets::getImage( wyrm.ICNMonh(), 0 ).empty() && !Assets::getImage( ICN::MONS32, wyrm.GetSpriteIndex() ).empty(),
               "Frost Wyrm has portrait and army icons" );
        for ( int frame = 0; frame < 9; ++frame ) {
            check( !Assets::getImage( ICN::MINI_MONSTER_IMAGE, wyrm.GetSpriteIndex() * 9 + frame ).empty(), "Frost Wyrm has all adventure-map animation frames" );
        }
        Army a, b;
        a.SetColor( PlayerColor::BLUE ); b.SetColor( PlayerColor::RED );
        a.GetTroop( 0 )->Set( wyrm, 1 ); b.GetTroop( 0 )->Set( Monster::BLACK_DRAGON, 10 );
        Rand::PCG32 random( 83 );
        Battle::Arena arena( a, b, 0, true, random );
        auto * attacker = arena.getAttackingForce().at( 0 );
        auto * target = arena.getDefendingForce().at( 0 );
        attacker->SetPosition( target->GetHeadIndex() - 1 );
        Battle::Command attack( Battle::Command::ATTACK, attacker->GetUID(), target->GetUID(), -1, target->GetHeadIndex(), -1 );
        arena.ApplyAction( attack );
        check( target->isFrostbitten() && attacker->GetHitPoints() == 1000, "animated Freeze affects a magic-immune dragon and prevents retaliation" );
        fheroes2::Save( fheroes2::Display::instance(), "/tmp/fheroes2ex-frost-wyrm.bmp" );
        std::cout << "Animated Frost Wyrm frames, palette and on-hit Freeze passed\n";
    }
}

int main()
{
    std::cout << std::unitbuf;
    if ( std::getenv( "FHEROES2_DATA" ) == nullptr ) {
        std::cout << "Set FHEROES2_DATA to original game assets to run the graphical Wasting regression.\n";
        return 77;
    }
    try {
        SDL_setenv( "SDL_VIDEODRIVER", "dummy", 1 );
        check( SDL_Init( SDL_INIT_VIDEO | SDL_INIT_TIMER ) == 0, "cannot initialize SDL dummy video" );
        Settings::Get().SetProgramPath( FHEROES2EX_SOURCE_DIR "/fheroes2ex" );
        Settings::Get().SetBattleSpeed( 10 );
        AGG::AGGInitializer agg;
        fheroes2::h2d::H2DInitializer h2d;
        fheroes2::setGamePalette( AGG::getDataFromAggFile( "KB.PAL", false ) );
        auto & display = fheroes2::Display::instance();
        display.fheroes2::Image::resize( 640, 480 );
        display.reset();
        Game::initTranslations();
        Game::initAnimateDelays();
        for ( int id = Artifact::BLACK_COWL; id < Artifact::ARTIFACT_COUNT; ++id ) {
            check( !Assets::getImage( ICN::ARTIFACT, Artifact( id ).IndexSprite64() ).empty(), "large combination artifact icon exists" );
            check( !Assets::getImage( ICN::ARTFX, Artifact( id ).IndexSprite32() ).empty(), "small combination artifact icon exists" );
            const fheroes2::Text description( Artifact( id ).GetDescription(), fheroes2::FontType::normalWhite() );
            std::cout << Artifact( id ).GetName() << " description height: " << description.height( fheroes2::boxAreaWidthPx ) << '\n';
            check( description.height( fheroes2::boxAreaWidthPx ) < 270, "artifact description fits the 640x480 popup with its icon" );
            LocalEvent::Get().reset();
            Game::setHotKeyForEvent( Game::HotKeyEvent::DEFAULT_OKAY, fheroes2::Key::KEY_ENTER );
            SDL_Event event{};
            event.type = SDL_KEYDOWN;
            event.key.state = SDL_PRESSED;
            event.key.keysym.sym = SDLK_RETURN;
            check( SDL_PushEvent( &event ) == 1, "queue artifact popup close" );
            fheroes2::ArtifactDialogElement( Artifact( id ) ).showPopup( Dialog::OK );
        }
        for ( int id = Artifact::BLACK_COWL; id < Artifact::ARTIFACT_COUNT; ++id ) {
            fheroes2::Sprite portrait, map;
            check( fheroes2ex::loadArtifactPortrait( id, portrait ) && portrait.width() == 64 && portrait.height() == 64,
                   "all supplied portraits are embedded in the executable" );
            for ( const int size : { 32, 64 } ) {
                fheroes2::Sprite expected( size, size );
                SubpixelResize( portrait, expected );
                const auto & actual
                    = Assets::getImage( size == 64 ? ICN::ARTIFACT : ICN::ARTFX, size == 64 ? Artifact( id ).IndexSprite64() : Artifact( id ).IndexSprite32() );
                check( samePixels( expected, actual ), "inventory and artifact panes use supplied artwork instead of component placeholders" );
            }
            check( fheroes2ex::loadArtifactMapSprite( id, map ) && map.width() == 32 && map.height() == 32, "all individual map sprites are embedded" );
            check( samePixels( map, Assets::getImage( ICN::OBJNARTI, Artifact( id ).IndexSpriteMap() ) ), "adventure map renderer uses the matching supplied sprite" );
            check( std::count( map.transform(), map.transform() + 32 * 32, uint8_t{ 1 } ) > 0
                       && std::count( map.transform(), map.transform() + 32 * 32, uint8_t{ 0 } ) > 0,
                   "map sprite transparency survives packing and palette conversion" );
        }
        for ( const int spell : { Spell::PETRIFY, Spell::SUMMONGENIES, Spell::RESISTFIRE, Spell::RESISTWATER, Spell::RESISTAIR, Spell::RESISTEARTH,
                                 Spell::IMPLOSION, Spell::DISJUNCTION, Spell::REGENERATION, Spell::DOOM,
                                 Spell::PHANTOMARCHER, Spell::BANISH } ) {
            fheroes2::Sprite icon;
            check( fheroes2ex::loadSpellIcon( spell, icon ) && icon.width() == 48 && icon.height() == 44, "custom spellbook icons use the shared canvas" );
            check( samePixels( icon, Assets::getImage( ICN::SPELLS, Spell( spell ).IndexSprite() ) ), "spellbook renderer uses the new illustration" );
            const auto * transforms = icon.transform();
            check( std::count( transforms, transforms + icon.width() * icon.height(), uint8_t{ 1 } ) > 0,
                   "spellbook art retains transparency around its outline" );
            size_t goldPixels = 0;
            for ( int32_t i = 0; i < icon.width() * icon.height(); ++i ) {
                if ( transforms[i] == 0 && icon.image()[i] == 114 ) {
                    ++goldPixels;
                }
            }
            check( goldPixels > 0, "spellbook art uses the original yellow edge color" );
        }
        const auto & singlePhantomIcon = Assets::getImage( ICN::SPELLS, Spell( Spell::PHANTOMARCHER ).IndexSprite() );
        const auto & massPhantomIcon = Assets::getImage( ICN::SPELLS, Spell( Spell::PHANTOMARCHERS ).IndexSprite() );
        fheroes2::Sprite unused;
        check( !fheroes2ex::loadSpellIcon( Spell::PHANTOMARCHERS, unused ) && massPhantomIcon.width() == singlePhantomIcon.width() + 8
                   && massPhantomIcon.height() == singlePhantomIcon.height() + 8 && massPhantomIcon.x() == singlePhantomIcon.x() + 4
                   && massPhantomIcon.y() == singlePhantomIcon.y() + 4,
               "Phantom Archers uses the generated Mass spell icon" );
        checkArtifactMapOutlines();
        for ( const auto indicator : { fheroes2ex::SpellIndicator::FREEZE, fheroes2ex::SpellIndicator::PETRIFY, fheroes2ex::SpellIndicator::IMPLOSION } ) {
            fheroes2::Sprite icon;
            check( fheroes2ex::loadSpellIndicator( indicator, icon ) && icon.width() == 32 && icon.height() == 32,
                   "cursor/status artwork is embedded at native 32x32" );
            if ( indicator == fheroes2ex::SpellIndicator::FREEZE ) {
                check( samePixels( icon, Assets::getImage( ICN::SPELLINL, 19 ) ), "Freeze status uses supplied blue-face artwork" );
            }
            else {
                const int theme = indicator == fheroes2ex::SpellIndicator::PETRIFY ? Cursor::SP_PETRIFY : Cursor::SP_IMPLOSION;
                check( samePixels( icon, Assets::getImage( ICN::SPELCO, theme & 0xff ) ), "targeting cursor uses supplied artwork" );
                fheroes2::ApplyPalette( icon, PAL::GetPalette( PAL::PaletteType::GRAY ) );
                check( samePixels( icon, Assets::getImage( ICN::MONO_CURSOR_SPELBW, theme & 0xff ) ), "new targeting cursors support monochrome mode" );
            }
        }
        check( Assets::getImage( ICN::SPELCO, Cursor::SP_LIGHTNINGBOLT & 0xff ).width() == 25
               && Assets::getImage( ICN::SPELCO, Cursor::SP_LIGHTNINGBOLT & 0xff ).height() == 29, "native Lightning Bolt cursor remains unchanged" );
        check( !Assets::getImage( ICN::SPELLS, Spell( Spell::SUMMONGENIES ).IndexSprite() ).empty(), "Genie spell icon exists" );
        for ( const int monster : { Monster::ZOMBIE, Monster::MUTANT_ZOMBIE, Monster::BONE_DRAGON } ) {
            animateNeutralAttack( monster, true );
            animateNeutralAttack( monster, false );
        }
        for ( const bool killsStack : { false, true } ) {
            animateEvilEye( true, killsStack );
            animateEvilEye( false, killsStack );
        }
        animateGenieSummoning( false );
        animateGenieSummoning( true );
        animateSolmyr( false );
        animateSolmyr( true );
        animateCharge();
        animateOpeningSpells();
        animateSwordOfFrost();
        animateFrostWyrm();
        animateAlternateAction( Monster::ARCHER, true, false );
        animateAlternateAction( Monster::ARCHER, true, false, true );
        animateAlternateAction( Monster::ARCHER, true, false, false, true );
        animateAlternateAction( Monster::ARCHER, false, false );
        animateAlternateAction( Monster::PEASANT, false, false );
        animateAlternateAction( Monster::PEASANT, true, false );
        animateAlternateAction( Monster::LICH, true, false );
        animateAlternateAction( Monster::LICH, true, true );
        animateAlternateAction( Monster::POWER_LICH, true, true );
        animateAlternateAction( Monster::LICH, false, true );
        animateAlternateAction( Monster::POWER_LICH, false, true );
        animateAlternateAction( Monster::LICH, false, true, false, false, true );
        animateAlternateAction( Monster::POWER_LICH, false, true, false, false, true );
        animateAlternateAction( Monster::POWER_LICH, true, true, true );
        animateAlternateAction( Monster::GIANT, false, false );
        animateGroundCloudEdges();
        for ( const std::string spell : { "bloodlust", "curse", "death_ripple", "fireball", "chain_lightning", "lightning_bolt", "arrow", "cold_ray", "disrupting_ray",
                                         "hypnotize", "mass_bless", "teleport", "mirror_image", "summon_e_element",
                                         "resist_fire", "resist_water", "resist_air", "resist_earth", "implosion", "disjunction", "petrify" } ) {
            animateModularSpell( spell );
        }
        animateBloodlustRefresh();
        animateReturning();
        animateMassBuff( Spell::MASSSTONESKIN );
        animateMassBuff( Spell::MASSBLOODLUST );
        showOpeningDivination();
        animateHeroPetrify();
        animateHeroDoom();
        animatePhantomsAndSuspension();
        animateDisjunction();
        for ( const int id : { Monster::VETERAN_PIKEMAN, Monster::IRON_GOLEM, Monster::STEEL_GOLEM, Monster::ARCHMAGE,
                              Monster::AIR_ELEMENT, Monster::FIRE_ELEMENT, Monster::WATER_ELEMENT,
                              Monster::CYCLOPS, Monster::POWER_LICH, Monster::GREATER_DRUID, Monster::UNICORN } ) animateAlliedSpell( id );
        animateAlliedSpell( Monster::VETERAN_PIKEMAN, true );
        for ( const auto side : { Battle::CellDirection::TOP_LEFT, Battle::CellDirection::TOP_RIGHT, Battle::CellDirection::RIGHT,
                                  Battle::CellDirection::BOTTOM_RIGHT, Battle::CellDirection::BOTTOM_LEFT, Battle::CellDirection::LEFT } )
            animateAlliedSpell( Monster::VETERAN_PIKEMAN, true, side );
        animateAlliedSpell( Monster::VETERAN_PIKEMAN, true, Battle::CellDirection::RIGHT, true );
        return 0;
    }
    catch ( const std::exception & error ) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
