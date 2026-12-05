// fheroes2ex: reconnaissance, elemental spell groups, and fog-of-war concealment. GPL-2.0-or-later.
#include <SDL.h>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

#include "agg.h"
#include "ai_battle.h"
#include "artifact.h"
#include "battle.h"
#include "battle_arena.h"
#include "battle_command.h"
#include "battle_spell_test_access.h"
#include "battle_army.h"
#include "battle_board.h"
#include "battle_troop.h"
#include "castle.h"
#include "dialog_selectitems.h"
#include "localevent.h"
#include "game.h"
#include "game_hotkeys.h"
#include "game_init.h"
#include "game_assets.h"
#include "ground.h"
#include "h2d.h"
#include "heroes.h"
#include "image.h"
#include "image_tool.h"
#include "image_palette.h"
#include "icn.h"
#include "interface_gamearea.h"
#include "interface_radar.h"
#include "game_interface.h"
#include "kingdom.h"
#include "mageguild.h"
#include "monster_info.h"
#include "maps_tiles.h"
#include "maps_tiles_helper.h"
#include "players.h"
#include "pal.h"
#include "race.h"
#include "rand.h"
#include "resource.h"
#include "scenario_rules.h"
#include "screen.h"
#include "serialize.h"
#include "settings.h"
#include "skill.h"
#include "spell.h"
#include "spell_book.h"
#include "spell_info.h"
#include "view_world.h"
#include "world.h"

namespace AI
{
    struct DisjunctionTestAccess
    {
        static SpellcastOutcome value( Battle::Arena & arena, const Battle::Unit & caster )
        {
            auto & planner = BattlePlanner::Get();
            planner.analyzeBattleState( arena, caster );
            const Battle::Units enemies( arena.getDefendingForce().getUnits(), Battle::Units::REMOVE_INVALID_UNITS );
            return planner.spellDisjunctionValue( enemies );
        }
    };
}

namespace
{
    using Rules = fheroes2ex::ScenarioRules;

    void check( const bool condition, const char * message )
    {
        if ( !condition ) {
            throw std::runtime_error( message );
        }
    }

    void loadPreset()
    {
        std::string error;
        check( Rules::loadFile( FHEROES2EX_SOURCE_DIR "/rulesets/exCasters.yaml", error ), error.c_str() );
    }

    void freshWorld()
    {
        world.generateUninitializedMap( 36 );
        world.setUniformTerrain( Maps::Ground::GRASS );
        for ( size_t i = 0; i < world.getSize(); ++i ) {
            world.getTile( static_cast<int32_t>( i ) ).setIndex( static_cast<int32_t>( i ) );
        }
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const PlayerColor color : PlayerColorsVector( Color::allPlayerColors() ) ) {
            Players::Get( color )->SetControl( CONTROL_AI );
        }
        Settings::Get().SetCurrentColor( PlayerColor::BLUE );
        loadPreset();
    }

    void prepareBook( Heroes & hero, const int wisdom = Skill::Level::EXPERT )
    {
        hero.SpellBookDeactivate();
        hero.SpellBookActivate();
        hero.GetSecondarySkills().ToVector().clear();
        if ( wisdom != Skill::Level::NONE ) {
            hero.LearnSkill( { Skill::Secondary::WISDOM, wisdom } );
        }
        hero.SetSpellPoints( 100 );
    }

    void editorSpellCatalog()
    {
        Rules::reset();
        const auto catalog = Spell::getAllSpellIdsSuitableForSpellBook( -1, {}, true );
        for ( int id = Spell::NONE + 1; id < Spell::SPELL_COUNT; ++id ) {
            check( ( std::find( catalog.begin(), catalog.end(), id ) != catalog.end() ) == ( Spell( id ).Level() > 0 ),
                   "editor catalog contains every real spell and no random placeholders" );
        }
        SpellBook editedBook;
        for ( int id = Spell::PETRIFY; id < Spell::SPELL_COUNT; ++id ) editedBook.Append( id );
        check( editedBook.SetFilter( SpellBook::Filter::ALL, nullptr, true ).size() == editedBook.size(),
               "hero spellbook editing shows authored extension spells without an active ruleset" );
        const auto playable = editedBook.SetFilter( SpellBook::Filter::ALL );
        check( playable.empty(), "ordinary spell sources exclude builtin and pyramid-only extension spells" );
        loadPreset();
        check( catalog == Spell::getAllSpellIdsSuitableForSpellBook( -1, {}, true ), "editor catalog is independent of scenario bans and enabled groups" );
        for ( int level = 1; level <= 5; ++level ) {
            const auto filtered = Spell::getAllSpellIdsSuitableForSpellBook( level, { Spell::DISJUNCTION }, true );
            for ( const int id : filtered ) {
                check( Spell( id ).Level() == level && id != Spell::DISJUNCTION, "editor catalog respects spell level and explicit exclusions" );
            }
        }
        for ( int id = Spell::PETRIFY; id < Spell::SPELL_COUNT; ++id ) {
            Artifact scroll( Artifact::SPELL_SCROLL );
            scroll.SetSpell( id );
            RWStreamBuf saved;
            saved << scroll;
            Artifact restored;
            saved >> restored;
            check( !saved.fail() && restored.GetID() == Artifact::SPELL_SCROLL && restored.getSpellId() == id,
                   "new spells and elemental groups survive scroll serialization" );
        }
    }

    void editorScrollSelectors()
    {
        Rules::reset();
        Game::setHotKeyForEvent( Game::HotKeyEvent::DEFAULT_OKAY, fheroes2::Key::KEY_ENTER );
        auto & display = fheroes2::Display::instance();
        for ( int id = Spell::PETRIFY; id < Spell::SPELL_COUNT; ++id ) {
            LocalEvent::Get().reset();
            bool queued = false;
            display.subscribe( {}, [&]() {
                if ( queued ) return;
                queued = true;
                if ( id == Spell::DISJUNCTION ) fheroes2::Save( display, "/tmp/fheroes2ex-editor-spell-scrolls.bmp" );
                SDL_Event event{};
                event.type = SDL_KEYDOWN;
                event.key.state = SDL_PRESSED;
                event.key.keysym.sym = SDLK_RETURN;
                check( SDL_PushEvent( &event ) == 1, "queue scroll spell selection" );
            } );
            const Spell selected = Dialog::selectSpell( id, true );
            display.subscribe( {}, {} );
            check( queued && selected.GetID() == id, "editor scroll dialog can select every extension without an active ruleset" );
        }
        loadPreset();
        LocalEvent::Get().reset();
    }

    void learningAndSources()
    {
        Rules::reset();
        const auto original = Spell::getAllSpellIdsSuitableForSpellBook();
        for ( const int id : { Spell::SCRY, Spell::CLAIRVOYANCE, Spell::SUMMONELEMENTALS, Spell::SETGUARDIAN,
                              Spell::RESISTELEMENTS, Spell::RESISTFIRE, Spell::RESISTWATER, Spell::RESISTAIR, Spell::RESISTEARTH, Spell::IMPLOSION, Spell::DISJUNCTION } ) {
            check( Rules::get().isSpellBanned( id ) && std::find( original.begin(), original.end(), id ) == original.end(),
                   "extensions do not change original spell-generation pools" );
        }
        loadPreset();
        check( Spell( Spell::SCRY ).Level() == 2 && Spell( Spell::SCRY ).spellPoints() == 3 && Spell( Spell::SCRY ).isAdventure(), "Scry level, cost, and type" );
        check( Spell( Spell::CLAIRVOYANCE ).Level() == 3 && Spell( Spell::CLAIRVOYANCE ).spellPoints() == 6
                   && Spell( Spell::CLAIRVOYANCE ).isAdventure(), "Clairvoyance level, cost, and type" );
        check( Spell( Spell::SCRY ).IndexSprite() == Spell( Spell::VIEWALL ).IndexSprite()
                   && Spell( Spell::CLAIRVOYANCE ).IndexSprite() == Spell( Spell::IDENTIFYHERO ).IndexSprite(), "reconnaissance spells reuse the requested icons" );

        Heroes hero( Heroes::SIRGALLANTH, Race::KNGT );
        prepareBook( hero );
        for ( const int id : { Spell::VIEWMINES, Spell::VIEWRESOURCES, Spell::VIEWARTIFACTS, Spell::VISIONS, Spell::IDENTIFYHERO,
                              Spell::VIEWHEROES, Spell::VIEWTOWNS, Spell::VIEWALL } ) {
            hero.AppendSpellToBook( id, true );
            Artifact scroll( Artifact::SPELL_SCROLL );
            scroll.SetSpell( id );
            hero.GetBagArtifacts().PushArtifact( scroll );
            check( hero.HaveSpell( id ) && hero.getAllSpells().isPresentSpell( id ), "explicit spellbook and scroll assignments override generation bans" );
            hero.GetBagArtifacts().RemoveArtifact( scroll );
        }
        for ( const int group : { Spell::SUMMONELEMENTALS, Spell::SETGUARDIAN, Spell::RESISTELEMENTS, Spell::MASSRESISTELEMENTS } ) {
            prepareBook( hero );
            hero.AppendSpellToBook( group );
            check( hero.getMagicBookSpells().size() == 4 && hero.HaveSpell( group, true ), "each group teaches exactly four spells" );
            check( !hero.getAllSpells().isPresentSpell( group ) && !hero.CanCastSpell( group ), "group representatives are not fifth castable spells" );
            for ( const Spell & variant : Spell( group ).variants() ) {
                check( hero.HaveSpell( variant, true ), "all four elemental variants are permanently learned" );
            }
            RWStreamBuf saved;
            saved << hero;
            Heroes restored;
            saved >> restored;
            check( !saved.fail() && restored.HaveSpell( group, true ) && restored.getMagicBookSpells().size() == 4, "elemental learning survives save/load" );

            prepareBook( hero );
            if ( group != Spell::MASSRESISTELEMENTS ) {
                check( hero.learnSpellFromPyramid( group, true ) && hero.HaveSpell( group, true ) && hero.getMagicBookSpells().size() == 4,
                       "Pyramids expand manually assigned elemental groups into castable variants" );
                prepareBook( hero );
            }
            Artifact scroll( Artifact::SPELL_SCROLL );
            scroll.SetSpell( group );
            hero.GetBagArtifacts().PushArtifact( scroll );
            check( hero.HaveSpell( group ) && !hero.HaveSpell( group, true ) && hero.getAllSpells().size() == 4,
                   "group scroll exposes all variants without teaching them" );
            hero.GetBagArtifacts().RemoveArtifact( scroll );
            check( !hero.HaveSpell( group ) && hero.getAllSpells().empty(), "removing group scroll revokes every variant" );
        }
        prepareBook( hero, Skill::Level::ADVANCED );
        hero.AppendSpellToBook( Spell::SUMMONELEMENTALS );
        check( hero.getMagicBookSpells().empty(), "Summon Elementals requires Expert Wisdom" );
        hero.AppendSpellToBook( Spell::SETGUARDIAN );
        check( hero.getMagicBookSpells().size() == 4, "Set Guardian requires Advanced Wisdom" );

        MageGuild guild;
        guild.initialize( Race::WZRD, true, { { 30, Spell::SETEGUARDIAN }, { 31, Spell::SETAGUARDIAN }, { 40, Spell::SUMMONWELEMENT } }, {} );
        check( guild.GetSpells( 5, true ).isPresentSpell( Spell::SUMMONELEMENTALS )
                   && guild.GetSpells( 5, true ).isPresentSpell( Spell::SETGUARDIAN ), "required map variants normalize to one group entry" );
        for ( const int group : { Spell::SUMMONELEMENTALS, Spell::SETGUARDIAN, Spell::RESISTELEMENTS, Spell::MASSRESISTELEMENTS } ) {
            const auto generated = Spell::getAllSpellIdsSuitableForSpellBook( Spell( group ).Level() );
            check( std::count( generated.begin(), generated.end(), group ) == 1, "spell-generation pools contain one representative per group" );
            for ( const Spell & variant : Spell( group ).variants() ) {
                check( std::find( generated.begin(), generated.end(), variant.GetID() ) == generated.end()
                           && !guild.GetSpells( 5, true ).isPresentSpell( variant ), "individual variants never occupy additional guild slots" );
            }
        }
        check( Spell( Spell::SUMMONELEMENTALS ).IndexSprite() == Spell( Spell::SUMMONEELEMENT ).IndexSprite()
                   && Spell( Spell::SETGUARDIAN ).IndexSprite() == Spell( Spell::SETEGUARDIAN ).IndexSprite(), "guild representatives use Earth icons" );
    }

    void clairvoyanceAndCrystalBall()
    {
        freshWorld();
        Heroes & hero = *world.GetHeroes( Heroes::SIRGALLANTH );
        hero.SetColor( PlayerColor::BLUE );
        hero.SetCenter( { 8, 8 } );
        world.getTile( hero.GetIndex() ).setHero( &hero );
        Kingdom & kingdom = hero.GetKingdom();
        kingdom.AddHero( &hero );
        prepareBook( hero );
        hero.AppendSpellToBook( Spell::CLAIRVOYANCE );
        hero.AppendSpellToBook( Spell::SCRY );
        const int range = hero.GetScoutingDistance();
        hero.Scout( hero.GetIndex() );
        const int edge = 8 * world.w() + 8 + range + 1;
        check( world.getTile( edge ).isFog( PlayerColor::BLUE ), "extra sight ring starts unexplored" );
        hero.applyClairvoyance();
        check( hero.GetScoutingDistance() == range + 1 && !world.getTile( edge ).isFog( PlayerColor::BLUE ), "Clairvoyance immediately scouts one extra ring" );
        check( kingdom.isIdentifyHeroActive() && !hero.CanCastSpell( Spell::CLAIRVOYANCE ), "Clairvoyance identifies heroes and prevents redundant casting" );
        hero.SetCenter( { 18, 18 } );
        check( hero.hasClairvoyance() && kingdom.isMonsterUnderVisionSpell( 18 * world.w() + 20 ), "Visions effect follows the moving hero" );
        check( !kingdom.isMonsterUnderVisionSpell( 18 * world.w() + 28 ), "Visions effect respects its range" );
        RWStreamBuf snapshot;
        snapshot << hero;
        Heroes restored;
        snapshot >> restored;
        check( !snapshot.fail() && restored.hasClairvoyance() && restored.GetScoutingDistance() == range + 1, "turn-long Clairvoyance survives save/load" );
        hero.ActionNewDay();
        check( !hero.hasClairvoyance() && !kingdom.isIdentifyHeroActive() && hero.GetScoutingDistance() == range,
               "temporary sight and identification expire on the next turn" );
        check( !world.getTile( edge ).isFog( PlayerColor::BLUE ), "scouted terrain remains explored after expiration" );
        hero.GetBagArtifacts().PushArtifact( Artifact::CRYSTAL_BALL );
        check( hero.hasClairvoyance() && hero.GetScoutingDistance() == range + 1 && kingdom.isIdentifyHeroActive(), "Crystal Ball grants permanent Clairvoyance" );
        hero.applyClairvoyance();
        check( hero.GetScoutingDistance() == range + 1, "spell and Crystal Ball sight do not stack" );
        hero.ActionNewDay();
        check( hero.hasClairvoyance() && kingdom.isIdentifyHeroActive(), "Crystal Ball survives daily effect expiration" );
        hero.GetBagArtifacts().RemoveArtifact( Artifact::CRYSTAL_BALL );
        check( !hero.hasClairvoyance() && hero.GetScoutingDistance() == range && !kingdom.isIdentifyHeroActive(), "removing Crystal Ball revokes permanent benefits" );
        Rules::reset();
        hero.GetBagArtifacts().PushArtifact( Artifact::CRYSTAL_BALL );
        check( !hero.hasClairvoyance() && hero.GetScoutingDistance() == range, "original rules retain the original Crystal Ball" );
    }

    void massResistance()
    {
        freshWorld();
        Heroes caster( Heroes::MYRA, Race::WZRD );
        caster.SetColor( PlayerColor::BLUE );
        prepareBook( caster );
        caster.AppendSpellToBook( Spell::MASSRESISTELEMENTS );
        caster.SetSpellPoints( 50 );
        caster.GetArmy().Clean();
        caster.GetArmy().GetTroop( 0 )->Set( Monster::PEASANT, 100 );
        caster.GetArmy().GetTroop( 1 )->Set( Monster::ARCHER, 100 );
        Army enemy;
        enemy.SetColor( PlayerColor::RED );
        enemy.GetTroop( 0 )->Set( Monster::ORC, 100 );
        Rand::PCG32 random( 17 );
        Battle::Arena arena( caster.GetArmy(), enemy, 0, false, random );
        auto & first = *arena.getAttackingForce().at( 0 );
        auto & second = *arena.getAttackingForce().at( 1 );
        const auto & opponent = *arena.getDefendingForce().at( 0 );
        Battle::SpellTestAccess::beginTurn( arena, first );

        for ( const Spell & spell : Spell( Spell::MASSRESISTELEMENTS ).variants() ) {
            const auto mode = Battle::Unit::getResistanceMode( spell );
            check( spell.Level() == 3 && spell.spellPoints() == 12 && spell.isMassActions() && spell.isApplyToFriends(),
                   "mass resistance is a level-three allied spell costing 12 MP" );
            Battle::Command cast( Battle::Command::SPELLCAST, spell.GetID(), -1 );
            arena.ApplyAction( cast );
            check( mode && first.GetAffectedDuration( mode ) == static_cast<uint32_t>( caster.GetPower() )
                       && second.GetAffectedDuration( mode ) == static_cast<uint32_t>( caster.GetPower() ) && !opponent.Modes( mode ),
                   "each resistance reaches every ally and leaves opponents unaffected" );
            caster.ResetModes( Heroes::SPELLCASTED );
        }
        check( caster.GetSpellPoints() == 2, "each mass resistance cast pays its cost once" );
    }

    void elementalResistance()
    {
        freshWorld();
        Heroes caster( Heroes::SIRGALLANTH, Race::KNGT ), enemy( Heroes::ALAMAR, Race::WRLK );
        caster.SetColor( PlayerColor::BLUE );
        enemy.SetColor( PlayerColor::RED );
        prepareBook( caster );
        prepareBook( enemy );
        caster.GetArmy().Reset();
        enemy.GetArmy().Reset();
        caster.GetArmy().GetTroop( 0 )->Set( Monster::PEASANT, 10000 );
        enemy.GetArmy().GetTroop( 0 )->Set( Monster::ORC, 100 );
        enemy.GetBagArtifacts().PushArtifact( Artifact::SOLMYRS_LAMP );
        Rand::PCG32 random( 17 );
        Battle::Arena arena( caster.GetArmy(), enemy.GetArmy(), 0, false, random );
        auto & target = *arena.getAttackingForce().at( 0 );
        auto & opponent = *arena.getDefendingForce().at( 0 );
        const uint32_t duration = static_cast<uint32_t>( caster.GetPower() );
        const std::vector<int> attacks{ Spell::FIREBALL, Spell::FIREBLAST, Spell::COLDRAY, Spell::COLDRING, Spell::LIGHTNINGBOLT,
                                        Spell::CHAINLIGHTNING, Spell::METEORSHOWER, Spell::ELEMENTALSTORM, Spell::ARMAGEDDON,
                                        Spell::ARROW, Spell::DEATHRIPPLE, Spell::HOLYWORD, Spell::IMPLOSION };
        for ( const Spell & protection : Spell( Spell::RESISTELEMENTS ).variants() ) {
            check( protection.Level() == 2 && protection.spellPoints() == 5 && protection.ExtraValue() == 75
                       && protection.isSingleTarget() && protection.isApplyToFriends(), "resistance spell cost, level, strength, and target" );
            check( target.AllowApplySpell( protection, &caster ) && !opponent.AllowApplySpell( protection, &caster ), "resistance targets allies only" );
            std::vector<uint32_t> before;
            for ( const int attack : attacks ) {
                before.push_back( target.CalculateSpellDamage( attack, 4, &enemy, 0, false ) );
            }
            Battle::TargetInfo info( &target );
            const auto mode = Battle::Unit::getResistanceMode( protection );
            check( target.ApplySpell( protection, &caster, info ) && target.GetAffectedDuration( mode ) == duration, "resistance duration equals Spell Power" );
            for ( size_t i = 0; i < attacks.size(); ++i ) {
                const Spell attack( attacks[i] );
                const uint32_t expected = attack.resistanceSpell() == protection ? before[i] / 4 : before[i];
                check( target.CalculateSpellDamage( attack, 4, &enemy, 0, false ) == expected,
                       "resistance reduces only matching damage by 75%, including offensive artifact bonuses" );
            }
            check( target.Modes( Battle::IS_GOOD_MAGIC ) && target.Modes( Battle::IS_MAGIC ), "resistance is a normal dispellable beneficial effect" );
            target.ApplySpell( Spell::CURE, &caster, info );
            check( target.Modes( mode ), "Cure preserves beneficial resistance" );
            target.ApplySpell( Spell::DISPEL, &enemy, info );
            check( !target.Modes( mode ), "enemy Dispel removes resistance" );
            check( target.ApplySpell( protection, &caster, info ), "resistance can be reapplied" );
            for ( uint32_t round = 0; round < duration; ++round ) {
                target.NewTurn();
            }
            check( !target.Modes( mode ), "resistance expires after its configured rounds" );
        }
        Battle::TargetInfo info( &target );
        for ( const Spell & protection : Spell( Spell::RESISTELEMENTS ).variants() ) {
            check( target.ApplySpell( protection, &caster, info ), "different elemental protections can coexist" );
        }
        check( target.getCurrentSpellEffects().size() == 4, "all four protections are available to status panes and Dispel evaluation" );
        const uint32_t hp = target.GetHitPoints();
        const uint32_t damage = target.CalculateSpellDamage( Spell::FIREBALL, enemy.GetPower(), &enemy, 0, false );
        check( target.ApplySpell( Spell::FIREBALL, &enemy, info ) && hp - target.GetHitPoints() == damage, "actual spell damage applies the protection" );
        target.ApplySpell( Spell::MASSDISPEL, &enemy, info );
        check( target.getCurrentSpellEffects().empty(), "Mass Dispel clears every elemental protection" );
        caster.GetBagArtifacts().PushArtifact( Artifact::ENCHANTED_HOURGLASS );
        caster.GetBagArtifacts().PushArtifact( Artifact::WIZARD_HAT );
        target.ApplySpell( Spell::RESISTEARTH, &caster, info );
        check( target.GetAffectedDuration( Battle::SP_RESIST_EARTH ) == duration + 12, "duration artifacts extend resistance normally" );
    }

    void implosion()
    {
        freshWorld();
        const Spell spell( Spell::IMPLOSION );
        check( spell.Level() == 5 && spell.isDamage() && spell.isSingleTarget() && spell.isApplyToEnemies() && !spell.isApplyWithoutFocusObject(),
               "Implosion is a level-five single-target enemy damage spell" );
        check( spell.spellPoints() == Spell( Spell::ARMAGEDDON ).spellPoints() && spell.Damage() * 2 == Spell( Spell::ARMAGEDDON ).Damage() * 3,
               "Implosion matches Armageddon's cost and deals 50% more damage per Spell Power" );
        check( spell.resistanceSpell() == Spell::RESISTEARTH && spell.isElementalSpell() && !spell.isAliveOnly() && !spell.isMindInfluence(),
               "Implosion is earth damage and can target undead" );
        Heroes caster( Heroes::SIRGALLANTH, Race::KNGT );
        caster.SetColor( PlayerColor::BLUE );
        prepareBook( caster, Skill::Level::ADVANCED );
        caster.AppendSpellToBook( spell );
        check( !caster.HaveSpell( spell ), "Implosion requires Expert Wisdom" );
        caster.LearnSkill( { Skill::Secondary::WISDOM, Skill::Level::EXPERT } );
        caster.AppendSpellToBook( spell );
        check( caster.HaveSpell( spell ), "Expert Wisdom can learn Implosion" );
        MageGuild guild;
        guild.initialize( Race::WZRD, true, { { 40, Spell::IMPLOSION } }, {} );
        check( guild.GetSpells( 5, true ).isPresentSpell( spell ), "Implosion is available from Mage Guild V" );
        caster.GetArmy().Reset();
        caster.GetArmy().GetTroop( 0 )->Set( Monster::PEASANT, 1000 );
        Army enemy;
        enemy.SetColor( PlayerColor::RED );
        enemy.GetTroop( 0 )->Set( Monster::ORC, 1000 );
        enemy.GetTroop( 1 )->Set( Monster::SKELETON, 1000 );
        Rand::PCG32 random( 17 );
        Battle::Arena arena( caster.GetArmy(), enemy, 0, false, random );
        auto & ally = *arena.getAttackingForce().at( 0 );
        auto & target = *arena.getDefendingForce().at( 0 );
        auto & adjacent = *arena.getDefendingForce().at( 1 );
        ally.SetPosition( 46 );
        target.SetPosition( 47 );
        adjacent.SetPosition( 48 );
        const auto targets = arena.GetTargetsForSpell( &caster, spell, target.GetHeadIndex() );
        check( targets.size() == 1 && targets.front().defender == &target, "Implosion selects exactly one target even beside another enemy" );
        check( arena.GetTargetsForSpell( &caster, spell, ally.GetHeadIndex() ).empty()
                   && arena.GetTargetsForSpell( &caster, spell, 50 ).empty(), "Implosion cannot target allies or empty hexes" );
        check( arena.GetTargetsForSpell( &caster, spell, adjacent.GetHeadIndex() ).size() == 1, "Implosion can target undead stacks" );
        const uint32_t hp = target.GetHitPoints(), adjacentHP = adjacent.GetHitPoints();
        Battle::TargetInfo impact( &target );
        target.ApplySpell( spell, &caster, impact );
        check( hp - target.GetHitPoints() == spell.Damage() * static_cast<uint32_t>( caster.GetPower() ) && adjacent.GetHitPoints() == adjacentHP,
               "actual Implosion damage affects only its selected stack" );
        caster.GetBagArtifacts().PushArtifact( Artifact::SOLMYRS_LAMP );
        check( target.CalculateSpellDamage( spell, 4, &caster, 0, false ) == 600 && fheroes2::getSpellDamage( spell, 4, &caster ) == 600,
               "Solmyr's Lamp boosts Implosion consistently in battle and spell information" );
        target.ApplySpell( Spell::RESISTEARTH, nullptr, impact, nullptr, 2 );
        check( target.CalculateSpellDamage( spell, 4, &caster, 0, false ) == 150, "Resist Earth protects against Implosion after artifact bonuses" );
    }

    void disjunction()
    {
        freshWorld();
        const Spell spell( Spell::DISJUNCTION );
        check( spell.Level() == 4 && spell.spellPoints() == 15 && spell.isCombat() && spell.isSingleTarget() && spell.isApplyToAnyTroops()
                   && !spell.isDamage() && !spell.isEffectDispel(), "Disjunction level, cost, and allied/enemy targeting" );
        Heroes caster( Heroes::MYRA, Race::WZRD );
        caster.SetColor( PlayerColor::BLUE );
        prepareBook( caster, Skill::Level::BASIC );
        caster.AppendSpellToBook( spell );
        check( !caster.HaveSpell( spell ), "Disjunction needs Advanced Wisdom" );
        caster.LearnSkill( { Skill::Secondary::WISDOM, Skill::Level::ADVANCED } );
        caster.AppendSpellToBook( spell );
        check( caster.HaveSpell( spell ), "Advanced Wisdom learns Disjunction" );
        MageGuild guild;
        guild.initialize( Race::WZRD, true, { { 30, Spell::DISJUNCTION } }, {} );
        check( guild.GetSpells( 4, true ).isPresentSpell( spell ), "Disjunction is available from Mage Guild IV" );

        for ( const int monster : { Monster::BLACK_DRAGON, Monster::IRON_GOLEM, Monster::BATTLE_DWARF, Monster::PALADIN, Monster::CRUSADER } ) {
            caster.GetArmy().Clean();
            caster.GetArmy().GetTroop( 0 )->Set( monster, 10 );
            Army enemy;
            enemy.SetColor( PlayerColor::RED );
            enemy.GetTroop( 0 )->Set( monster, 10 );
            enemy.GetTroop( 1 )->Set( Monster::ORC, 100 );
            Rand::PCG32 random( 73 );
            Battle::Arena arena( caster.GetArmy(), enemy, 0, false, random );
            auto & ally = *arena.getAttackingForce().at( 0 );
            auto & target = *arena.getDefendingForce().at( 0 );
            auto & ordinary = *arena.getDefendingForce().at( 1 );
            check( arena.GetTargetsForSpell( &caster, spell, ally.GetHeadIndex() ).size() == 1
                       && arena.GetTargetsForSpell( &caster, spell, target.GetHeadIndex() ).size() == 1,
                   "Disjunction selects protected stacks on either side" );
            check( !ordinary.AllowApplySpell( spell, &caster ) && arena.GetTargetsForSpell( &caster, spell, ordinary.GetHeadIndex() ).empty(),
                   "an unprotected stack is not a valid target" );
            if ( monster == Monster::BLACK_DRAGON ) {
                check( AI::DisjunctionTestAccess::value( arena, ally ).value <= 0, "AI avoids Disjunction without a usable follow-up spell" );
                caster.AppendSpellToBook( Spell::LIGHTNINGBOLT, true );
                const auto outcome = AI::DisjunctionTestAccess::value( arena, ally );
                check( outcome.value > 0 && outcome.cell == target.GetHeadIndex() && !target.isDisjoined(),
                       "AI values opening immunity for a known follow-up without mutating the target" );
                caster.SetSpellPoints( 15 );
                check( AI::DisjunctionTestAccess::value( arena, ally ).value <= 0, "AI reserves mana for the follow-up spell" );
                caster.SetSpellPoints( 100 );
            }
            const uint32_t preview = target.CalculateSpellDamage( Spell::LIGHTNINGBOLT, 4, &caster, 0, false, true );
            Battle::TargetInfo impact( &target );
            check( target.ApplySpell( spell, &caster, impact ) && target.isDisjoined(), "Disjunction bypasses intrinsic immunities and resistance" );
            const uint32_t blindResistance = monster == Monster::IRON_GOLEM || monster == Monster::CRUSADER ? 100 : 0;
            check( target.GetMagicResist( Spell::BLIND, &caster ) == blindResistance && target.GetMagicResist( Spell::LIGHTNINGBOLT, &caster ) == 0
                       && target.GetMagicResist( Spell::PETRIFY, &caster ) == 0, "general resistance is stripped while innate mind and Blind immunities remain" );
            check( preview == target.CalculateSpellDamage( Spell::LIGHTNINGBOLT, 4, &caster, 0, false ), "damage preview matches stripped creature reductions" );
            check( preview == Spell( Spell::LIGHTNINGBOLT ).Damage() * 4, "stripped creatures take full lightning damage" );
            check( fheroes2::getMonsterPropertiesDescription( monster, true ).size() < fheroes2::getMonsterPropertiesDescription( monster ).size(),
                   "troop descriptions omit stripped creature resistance and damage reduction" );
            check( !target.ApplySpell( spell, &caster, impact ) && !target.hasRemovableSpellProtections(), "Disjunction cannot be repeated on the same stack" );
            check( target.AllowApplySpell( Spell::ANTIMAGIC, nullptr ) && target.AllowApplySpell( Spell::RESISTFIRE, nullptr ),
                   "dispelled protections may be cast again" );
            target.ApplySpell( Spell::HASTE, nullptr, impact );
            target.ApplySpell( Spell::DISPEL, nullptr, impact );
            for ( int turn = 0; turn < 20; ++turn ) target.NewTurn();
            check( target.isDisjoined() && target.GetMagicResist( Spell::BLIND, &caster ) == blindResistance, "Dispel and later rounds cannot undo Disjunction" );
            if ( monster == Monster::IRON_GOLEM ) {
                uint32_t killed = 0;
                target.ApplyDamage( ally, target.GetHitPoints(), killed, nullptr );
                Battle::Arena::GetBoard()->removeDeadUnits();
                check( target.ApplySpell( Spell::RESURRECTTRUE, nullptr, impact, nullptr, 10 ) && target.isValid()
                           && target.isDisjoined() && target.GetMagicResist( Spell::BLIND, &caster ) == 100,
                       "Disjunction survives death and true resurrection" );
            }
        }

        for ( const int monster : { Monster::TITAN, Monster::SKELETON, Monster::CYCLOPS, Monster::EARTH_ELEMENT,
                                   Monster::FIRE_ELEMENT, Monster::WATER_ELEMENT, Monster::FROST_WYRM } ) {
            caster.GetArmy().Clean();
            caster.GetArmy().GetTroop( 0 )->Set( Monster::PEASANT, 100 );
            Army enemy;
            enemy.SetColor( PlayerColor::RED );
            enemy.GetTroop( 0 )->Set( monster, 10 );
            Rand::PCG32 random( 79 );
            Battle::Arena arena( caster.GetArmy(), enemy, 0, false, random );
            auto & target = *arena.getDefendingForce().at( 0 );
            const std::vector<int> spells{ Spell::BLIND, Spell::PARALYZE, Spell::BERSERKER, Spell::SLOW, Spell::MASSSLOW,
                                            Spell::CURSE, Spell::DEATHRIPPLE, Spell::HOLYWORD, Spell::LIGHTNINGBOLT, Spell::COLDRAY, Spell::FIREBALL };
            std::vector<uint32_t> original;
            for ( const int id : spells ) original.push_back( target.GetMagicResist( id, &caster ) );
            check( !target.hasRemovableSpellProtections() && !target.AllowApplySpell( spell, &caster ),
                   "undead, mind, Blind, Slow, elemental, and Freeze immunities alone are not Disjunction targets" );
            Battle::TargetInfo impact( &target );
            check( target.ApplySpell( Spell::ANTIMAGIC, nullptr, impact ) && target.ApplySpell( spell, &caster, impact ),
                   "Disjunction can remove Anti-Magic from an otherwise immune stack" );
            for ( size_t i = 0; i < spells.size(); ++i ) {
                check( target.GetMagicResist( spells[i], &caster ) == original[i], "all intrinsic and category-based immunities remain after Disjunction" );
            }
            check( fheroes2::getMonsterPropertiesDescription( monster, true ) == fheroes2::getMonsterPropertiesDescription( monster ),
                   "troop descriptions retain innate immunity features" );
            if ( monster == Monster::CYCLOPS ) {
                target.ApplySpell( Spell::STONESKIN, nullptr, impact );
                caster.SetSpellPoints( 15 );
                check( AI::DisjunctionTestAccess::value( arena, *arena.getAttackingForce().at( 0 ) ).value > 0,
                       "AI values dispelling a defense buff without requiring a follow-up spell" );
                caster.SetSpellPoints( 100 );
                check( target.ApplySpell( spell, &caster, impact ) && !target.Modes( Battle::SP_STONESKIN ), "repeated Disjunction dispels renewed defensive buffs" );
            }
            if ( monster == Monster::FROST_WYRM ) {
                target.applySwordOfFrost( 10 );
                check( !target.isFrostbitten(), "Freeze immunity remains after Disjunction" );
            }
        }

        // Only the selected stack loses artifact damage reductions; specific artifact immunities remain.
        Heroes defender( Heroes::SIRGALLANTH, Race::KNGT );
        defender.SetColor( PlayerColor::RED );
        prepareBook( defender );
        defender.GetBagArtifacts().PushArtifact( Artifact::SEEING_EYE_PENDANT );
        defender.GetBagArtifacts().PushArtifact( Artifact::FIRE_CLOAK );
        defender.GetBagArtifacts().PushArtifact( Artifact::HEART_ICE );
        defender.GetBagArtifacts().PushArtifact( Artifact::ARMAGEDDONS_BLADE );
        caster.GetArmy().Clean();
        caster.GetArmy().GetTroop( 0 )->Set( Monster::PEASANT, 100 );
        defender.GetArmy().Clean();
        defender.GetArmy().GetTroop( 0 )->Set( Monster::ORC, 100 );
        defender.GetArmy().GetTroop( 1 )->Set( Monster::ORC_CHIEF, 100 );
        Rand::PCG32 random( 91 );
        Battle::Arena arena( caster.GetArmy(), defender.GetArmy(), 0, false, random );
        auto & target = *arena.getDefendingForce().at( 0 );
        auto & sibling = *arena.getDefendingForce().at( 1 );
        Battle::TargetInfo impact( &target );
        check( target.GetMagicResist( Spell::BLIND, &caster ) == 100 && target.GetMagicResist( Spell::ARMAGEDDON, &caster ) == 100,
               "artifact immunities are present before Disjunction" );
        const uint32_t fireBefore = target.CalculateSpellDamage( Spell::FIREBALL, 4, &caster, 0, false );
        const uint32_t coldBefore = target.CalculateSpellDamage( Spell::COLDRAY, 4, &caster, 0, false );
        target.ApplySpell( Spell::RESISTEARTH, &defender, impact );
        target.ApplySpell( Spell::STONESKIN, &defender, impact );
        check( target.Modes( Battle::SP_RESIST_EARTH ), "test target has active spell protections" );
        target.applySwordOfFrost( 10 );
        check( target.ApplySpell( spell, &caster, impact ), "Disjunction bypasses artifact immunities" );
        check( !target.Modes( Battle::SP_ANTIMAGIC | Battle::SP_RESIST_EARTH | Battle::SP_STONESKIN ),
               "Disjunction removes resistance spells and physical defense buffs" );
        check( target.isFrostbitten() && target.Modes( Battle::FROZEN ), "Disjunction preserves permanent Frozen penalties and its disable" );
        check( target.GetMagicResist( Spell::BLIND, &caster ) == 100 && target.GetMagicResist( Spell::ARMAGEDDON, &caster ) == 100,
               "artifact-granted specific spell immunities remain" );
        check( sibling.CalculateSpellDamage( Spell::FIREBALL, 4, &caster, 0, false ) == fireBefore,
               "other stacks retain their artifact damage reductions" );
        check( target.CalculateSpellDamage( Spell::FIREBALL, 4, &caster, 0, false ) > fireBefore
                   && target.CalculateSpellDamage( Spell::COLDRAY, 4, &caster, 0, false ) > coldBefore
                   && target.CalculateSpellDamage( Spell::ARMAGEDDON, 4, &caster, 0, false ) == 0,
               "artifact damage reductions are removed while Armageddon immunity remains" );
        check( target.CalculateSpellDamage( Spell::FIREBALL, 4, &caster, 0, false ) == Spell( Spell::FIREBALL ).Damage() * 8,
               "Heart of Ice's fire damage penalty remains after its protection is stripped" );
        auto * mirror = Battle::SpellTestAccess::mirror( arena, target, 60 );
        check( mirror->isDisjoined() && mirror->CalculateSpellDamage( Spell::FIREBALL, 4, &caster, 0, false ) == Spell( Spell::FIREBALL ).Damage() * 8, "Mirror Image inherits removed protections" );
        defender.GetBagArtifacts().RemoveArtifact( Artifact::FIRE_CLOAK );
        defender.GetBagArtifacts().RemoveArtifact( Artifact::HEART_ICE );
        check( !sibling.hasRemovableSpellProtections(), "artifact immunities alone do not qualify a stack for Disjunction" );
        Battle::TargetInfo otherImpact( &sibling );
        check( sibling.ApplySpell( Spell::ANTIMAGIC, &defender, otherImpact ) && sibling.Modes( Battle::SP_ANTIMAGIC ), "ally can apply Anti-Magic before Disjunction" );
        check( sibling.ApplySpell( spell, &caster, otherImpact ) && !sibling.Modes( Battle::SP_ANTIMAGIC ), "Disjunction bypasses and removes Anti-Magic" );
        for ( const int protection : { Spell::STONESKIN, Spell::STEELSKIN, Spell::MASSSTONESKIN, Spell::SHIELD, Spell::MASSSHIELD,
                                      Spell::RESISTFIRE, Spell::RESISTWATER, Spell::RESISTAIR, Spell::RESISTEARTH, Spell::ANTIMAGIC } ) {
            check( !sibling.hasRemovableSpellProtections(), "no defensive magic remains between recasts" );
            sibling.ApplySpell( Spell::HASTE, &defender, otherImpact );
            sibling.ApplySpell( Spell::BLESS, &defender, otherImpact );
            check( sibling.ApplySpell( protection, &defender, otherImpact ) && sibling.hasRemovableSpellProtections(),
                   "all defensive spells may be reapplied after Disjunction" );
            if ( protection == Spell::RESISTFIRE ) {
                check( sibling.CalculateSpellDamage( Spell::FIREBALL, 4, &caster, 0, false ) == Spell( Spell::FIREBALL ).Damage(),
                       "reapplied elemental resistance reduces damage normally" );
            }
            if ( protection == Spell::ANTIMAGIC ) check( sibling.GetMagicResist( Spell::LIGHTNINGBOLT, &caster ) == 100, "reapplied Anti-Magic works normally" );
            check( sibling.ApplySpell( spell, &caster, otherImpact ) && !sibling.hasRemovableSpellProtections(),
                   "Disjunction can dispel newly applied defensive magic again" );
            if ( protection != Spell::ANTIMAGIC ) {
                check( sibling.Modes( Battle::SP_HASTE ) && sibling.Modes( Battle::SP_BLESS ), "Disjunction preserves offensive buffs" );
            }
        }
        uint32_t killed = 0;
        target.ApplyDamage( *arena.getAttackingForce().at( 0 ), target.GetHitPoints(), killed, nullptr );
        check( target.isDisjoined(), "death preserves Disjunction on the stack" );
    }

    bool samePixels( const fheroes2::Image & first, const fheroes2::Image & second )
    {
        return first.width() == second.width() && first.height() == second.height()
               && std::equal( first.image(), first.image() + first.width() * first.height(), second.image() );
    }

    void hiddenHeroMarkers()
    {
        freshWorld();
        Players::Get( PlayerColor::BLUE )->SetControl( CONTROL_HUMAN );
        Heroes & enemy = *world.GetHeroes( Heroes::ALAMAR );
        enemy.SetColor( PlayerColor::RED );
        enemy.SetCenter( { 24, 24 } );
        auto & tile = world.getTile( enemy.GetIndex() );
        tile.setHero( &enemy );
        check( tile.isFog( PlayerColor::BLUE ), "hero marker fixture remains unexplored" );
        auto & interface = Interface::AdventureMap::Get();
        interface.reset();
        auto & gameArea = interface.getGameArea();
        const auto fog = ViewWorld::renderMapImages( PlayerColor::BLUE, ViewWorldMode::OnlyVisible, gameArea, 3 );
        const auto hidden = ViewWorld::renderMapImages( PlayerColor::BLUE, ViewWorldMode::Scry, gameArea, 3 );
        const int sizes[] = { 4, 6, 12 };
        const int resources[] = { ICN::MISC4, ICN::MISC6, ICN::MISC12 };
        for ( size_t zoom = 0; zoom < hidden.size(); ++zoom ) {
            check( !samePixels( hidden[zoom], fog[zoom] ), "Scry reveals an isolated hero under fog at every zoom" );
            auto expected = fog[zoom];
            fheroes2::Sprite marker = Assets::getImage( resources[zoom], 7 );
            fheroes2::ApplyPalette( marker, PAL::GetPalette( PAL::PaletteType::GRAY ) );
            const int center = 24 * sizes[zoom] + sizes[zoom] / 2;
            fheroes2::Blit( marker, expected, center - marker.width() / 2, center - marker.height() / 2 );
            check( samePixels( hidden[zoom], expected ), "unexplored heroes use a recognizable anonymous hero sprite, not a resource marker" );
        }
        enemy.SetColor( PlayerColor::GREEN );
        const auto otherOwner = ViewWorld::renderMapImages( PlayerColor::BLUE, ViewWorldMode::Scry, gameArea, 3 );
        for ( size_t zoom = 0; zoom < hidden.size(); ++zoom ) {
            check( samePixels( hidden[zoom], otherOwner[zoom] ), "unexplored hero icons do not reveal ownership" );
        }
        const auto captureRadar = [&interface, &gameArea]() {
            auto & display = fheroes2::Display::instance();
            interface.getRadar().Build();
            Interface::Radar radar( interface.getRadar(), display );
            const ViewWorld::ZoomROIs roi( ZoomLevel::ZoomLevel1, { 576, 576 }, gameArea.GetROI(), 3 );
            radar.RedrawForViewWorld( roi, ViewWorldMode::Scry, true );
            const auto & area = radar.GetArea();
            return fheroes2::Crop( display, area.x, area.y, area.width, area.height );
        };
        const auto heroOnRadar = captureRadar();
        tile.setHero( nullptr );
        check( !samePixels( heroOnRadar, captureRadar() ), "Scry also reveals an isolated unexplored hero on the minimap" );
        tile.setHero( &enemy );
        tile.ClearFog( Color::allPlayerColors() );
        const auto explored = ViewWorld::renderMapImages( PlayerColor::BLUE, ViewWorldMode::Scry, gameArea, 3 );
        const auto nativeHeroes = ViewWorld::renderMapImages( PlayerColor::BLUE, ViewWorldMode::ViewHeroes, gameArea, 3 );
        enemy.SetColor( PlayerColor::RED );
        const auto exploredOtherOwner = ViewWorld::renderMapImages( PlayerColor::BLUE, ViewWorldMode::Scry, gameArea, 3 );
        for ( size_t zoom = 0; zoom < explored.size(); ++zoom ) {
            check( samePixels( explored[zoom], nativeHeroes[zoom] ) && !samePixels( explored[zoom], exploredOtherOwner[zoom] ),
                   "explored heroes retain the normal owner-colored icons" );
        }
    }

    void renderingConcealment()
    {
        freshWorld();
        Players::Get( PlayerColor::BLUE )->SetControl( CONTROL_HUMAN );
        auto & resource = world.getTile( 24, 24 );
        resource.setMainObjectType( MP2::OBJ_RESOURCE );
        Maps::setResourceOnTile( resource, Resource::WOOD, 5 );
        auto & mine = world.getTile( 20, 20 );
        mine.setMainObjectType( MP2::OBJ_MINE );
        Maps::setResourceOnTile( mine, Resource::ORE, 2 );
        world.CaptureObject( mine.GetIndex(), PlayerColor::RED );
        Heroes & enemy = *world.GetHeroes( Heroes::ALAMAR );
        enemy.SetColor( PlayerColor::RED );
        enemy.SetCenter( { 28, 20 } );
        world.getTile( enemy.GetIndex() ).setHero( &enemy );
        world.getTile( 20, 28 ).setMainObjectType( MP2::OBJ_CASTLE );
        world.addCastle( 28 * world.w() + 20, Race::WRLK, PlayerColor::RED );
        auto * castle = world.getCastleEntrance( { 20, 28 } );
        auto & interface = Interface::AdventureMap::Get();
        interface.reset();
        auto & gameArea = interface.getGameArea();
        const auto captureRadar = [&interface, &gameArea]() {
            auto & display = fheroes2::Display::instance();
            interface.getRadar().Build();
            Interface::Radar radar( interface.getRadar(), display );
            const ViewWorld::ZoomROIs roi( ZoomLevel::ZoomLevel1, { 576, 576 }, gameArea.GetROI(), 3 );
            radar.RedrawForViewWorld( roi, ViewWorldMode::Scry, true );
            const auto & area = radar.GetArea();
            return fheroes2::Crop( display, area.x, area.y, area.width, area.height );
        };
        const auto hiddenRadar = captureRadar();
        const auto hidden = ViewWorld::renderMapImages( PlayerColor::BLUE, ViewWorldMode::Scry, gameArea, 3 );
        const auto fog = ViewWorld::renderMapImages( PlayerColor::BLUE, ViewWorldMode::OnlyVisible, gameArea, 3 );
        check( !samePixels( hidden[2], fog[2] ), "Scry draws object markers on an unexplored map" );
        const auto full = ViewWorld::renderMapImages( PlayerColor::BLUE, ViewWorldMode::ViewAll, gameArea, 3 );
        check( !samePixels( hidden[2], full[2] ), "Scry preserves unexplored terrain while View All reveals it" );
        Maps::setResourceOnTile( resource, Resource::GEMS, 10 );
        Maps::setResourceOnTile( mine, Resource::SULFUR, 1 );
        world.CaptureObject( mine.GetIndex(), PlayerColor::GREEN );
        enemy.SetColor( PlayerColor::GREEN );
        castle->SetColor( PlayerColor::GREEN );
        world.setUniformTerrain( Maps::Ground::WATER );
        const auto changed = ViewWorld::renderMapImages( PlayerColor::BLUE, ViewWorldMode::Scry, gameArea, 3 );
        check( samePixels( hiddenRadar, captureRadar() ), "Scry's minimap hides owners, resource types, and unexplored land/water shape" );
        for ( size_t zoom = 0; zoom < hidden.size(); ++zoom ) {
            check( samePixels( hidden[zoom], changed[zoom] ), "hidden resource types, ownership, and land/water shape cannot leak through Scry" );
        }
        world.setUniformTerrain( Maps::Ground::GRASS );
        resource.ClearFog( Color::allPlayerColors() );
        const auto visible = ViewWorld::renderMapImages( PlayerColor::BLUE, ViewWorldMode::Scry, gameArea, 3 );
        Maps::setResourceOnTile( resource, Resource::WOOD, 5 );
        const auto differentResource = ViewWorld::renderMapImages( PlayerColor::BLUE, ViewWorldMode::Scry, gameArea, 3 );
        check( !samePixels( visible[2], differentResource[2] ), "explored resource types retain their normal detail" );
    }
}

int main()
{
    try {
        Settings::Get().SetProgramPath( FHEROES2EX_SOURCE_DIR "/fheroes2ex" );
        Settings::Get().SetGameType( Game::TYPE_STANDARD );
        freshWorld();
        editorSpellCatalog();
        learningAndSources();
        clairvoyanceAndCrystalBall();
        elementalResistance();
        massResistance();
        implosion();
        disjunction();
        if ( std::getenv( "FHEROES2_DATA" ) != nullptr ) {
            SDL_setenv( "SDL_VIDEODRIVER", "dummy", 1 );
            check( SDL_Init( SDL_INIT_VIDEO | SDL_INIT_TIMER ) == 0, "initialize SDL" );
            AGG::AGGInitializer agg;
            fheroes2::h2d::H2DInitializer h2d;
            fheroes2::setGamePalette( AGG::getDataFromAggFile( "KB.PAL", false ) );
            auto & display = fheroes2::Display::instance();
            display.fheroes2::Image::resize( 640, 480 );
            display.reset();
            Game::initTranslations();
            editorScrollSelectors();
            hiddenHeroMarkers();
            renderingConcealment();
        }
        else {
            std::cout << "Set FHEROES2_DATA to also check world-view rendering.\n";
        }
        std::cout << "Reconnaissance and elemental spell group regressions passed\n";
        return 0;
    }
    catch ( const std::exception & error ) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
