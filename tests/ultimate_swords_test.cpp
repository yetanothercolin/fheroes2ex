// fheroes2ex: buried ultimate swords and their combat counters. GPL-2.0-or-later.
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>

#include "artifact.h"
#include "ai_battle.h"
#include "army.h"
#include "battle.h"
#include "battle_arena.h"
#include "battle_army.h"
#include "battle_troop.h"
#include "battle_command.h"
#include "monster_info.h"
#include "map_object_info.h"
#include "game.h"
#include "ground.h"
#include "heroes.h"
#include "maps_tiles.h"
#include "maps_tiles_helper.h"
#include "kingdom.h"
#include "players.h"
#include "race.h"
#include "rand.h"
#include "scenario_rules.h"
#include "serialize.h"
#include "settings.h"
#include "skill.h"
#include "speed.h"
#include "spell.h"
#include "spell_info.h"
#include "world.h"

namespace
{
    void check( const bool value, const char * message ) { if ( !value ) throw std::runtime_error( message ); }
    void setup()
    {
        world.generateBattleOnlyMap( Maps::Ground::GRASS );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) Players::Get( color )->SetControl( CONTROL_AI );
        fheroes2ex::ScenarioRules::reset();
    }
    void prepare( Heroes & hero, const PlayerColor color, const int monster = Monster::PEASANT )
    {
        hero.SetColor( color );
        hero.GetBagArtifacts().assign( BagArtifacts::maxCapacity, Artifact::UNKNOWN );
        hero.GetSecondarySkills().ToVector().clear();
        hero.SpellBookActivate();
        hero.GetArmy().Clean();
        hero.GetArmy().GetTroop( 0 )->Set( monster, 100 );
        hero.SetSpellPoints( 1000 );
    }
    void setPrimaryStats( HeroBase & hero, const int attack, const int defense, const int power, const int knowledge )
    {
        RWStreamBuf stream;
        stream << static_cast<int32_t>( attack ) << static_cast<int32_t>( defense ) << static_cast<int32_t>( knowledge ) << static_cast<int32_t>( power );
        stream >> static_cast<Skill::Primary &>( hero );
        check( !stream.fail(), "load reference hero primary stats" );
    }
    void dataAndPools()
    {
        setup();
        for ( int id = Artifact::UNKNOWN; id < Artifact::ARTIFACT_COUNT; ++id ) {
            const auto & data = fheroes2::getArtifactData( id );
            const char * discovery = Artifact::getDiscoveryDescription( Artifact( id ) );
            check( ( discovery == nullptr ) == ( data.untranslatedDiscoveryEventDescription == nullptr ),
                   "missing discovery text uses generic pickup fallback without translating null" );
        }
        for ( const int id : { Artifact::ARMAGEDDONS_BLADE, Artifact::SWORD_OF_FROST } ) {
            const Artifact sword( id );
            check( sword.isUltimate() && sword.Level() == Artifact::ART_NORANDOM && !sword.isExtendedCombination(), "swords default to no random pool and no recipe" );
            check( Artifact::getArtifactFromMapSpriteIndex( sword.IndexSpriteMap() ) == sword, "sword map sprite round trip" );
            BagArtifacts bag; bag.PushArtifact( sword );
            const std::array<int, 4> expected = id == Artifact::ARMAGEDDONS_BLADE ? std::array<int, 4>{ 4, 4, 16, 16 } : std::array<int, 4>{ 16, 16, 4, 4 };
            size_t statIndex = 0;
            for ( const auto stat : { fheroes2::ArtifactBonusType::ATTACK_SKILL, fheroes2::ArtifactBonusType::DEFENCE_SKILL,
                                      fheroes2::ArtifactBonusType::SPELL_POWER_SKILL, fheroes2::ArtifactBonusType::KNOWLEDGE_SKILL } ) {
                check( bag.getTotalArtifactEffectValue( stat ) == expected[statIndex++], "sword grants its specified primary skill bonuses" );
            }
            RWStreamBuf stream; stream << bag;
            BagArtifacts restored; stream >> restored;
            check( !stream.fail() && restored.isPresentArtifact( id ), "sword survives artifact serialization" );
        }
        std::string error;
        check( fheroes2ex::ScenarioRules::loadFile( FHEROES2EX_SOURCE_DIR "/rulesets/exUnlimited.yaml", error ), error.c_str() );
        check( fheroes2ex::ScenarioRules::get().ultimateSwords(), "exUnlimited enables buried swords" );
        RWStreamBuf savedRules;
        fheroes2ex::saveScenarioRules( savedRules );
        fheroes2ex::ScenarioRules::reset();
        fheroes2ex::loadScenarioRules( savedRules );
        check( !savedRules.fail() && fheroes2ex::ScenarioRules::get().ultimateSwords(), "saved games retain ultimate sword pool setting" );
        bool blade = false, frost = false;
        fheroes2::ResetArtifactStats();
        for ( int i = 0; i < 32; ++i ) {
            const int id = Artifact::Rand( Artifact::ART_ULTIMATE );
            blade = blade || id == Artifact::ARMAGEDDONS_BLADE;
            frost = frost || id == Artifact::SWORD_OF_FROST;
            const int ordinary = Artifact::Rand( Artifact::ART_LEVEL_ALL_NORMAL );
            check( ordinary != Artifact::ARMAGEDDONS_BLADE && ordinary != Artifact::SWORD_OF_FROST, "ultimate swords never enter ordinary random pool" );
        }
        check( blade && frost, "both swords occur in exUnlimited ultimate selection" );
        check( fheroes2ex::ScenarioRules::loadFile( FHEROES2EX_SOURCE_DIR "/rulesets/exCasters.yaml", error ), error.c_str() );
        check( !fheroes2ex::ScenarioRules::get().ultimateSwords(), "exCasters does not enable buried swords" );
    }
    void bladeAndCounter()
    {
        setup();
        Heroes hero( Heroes::SIRGALLANTH, Race::KNGT ), enemy( Heroes::LORDKILBURN, Race::KNGT );
        prepare( hero, PlayerColor::BLUE ); prepare( enemy, PlayerColor::RED );
        hero.GetBagArtifacts().PushArtifact( Artifact::ARMAGEDDONS_BLADE );
        enemy.GetBagArtifacts().PushArtifact( Artifact::SPHERE_NEGATION );
        check( hero.HaveSpell( Spell::ARMAGEDDON ) && !hero.HaveSpell( Spell::ARMAGEDDON, true ), "Blade grants artifact-dependent Armageddon without Wisdom" );
        check( Spell( Spell::ARMAGEDDON ).spellPoints( &hero ) == Spell( Spell::ARMAGEDDON ).spellPoints() / 2, "Blade halves Armageddon cost" );
        Rand::PCG32 random( 19 );
        {
            Battle::Arena arena( hero.GetArmy(), enemy.GetArmy(), 0, false, random );
            const auto * ally = arena.getAttackingForce().at( 0 );
            const auto * opponent = arena.getDefendingForce().at( 0 );
            check( !arena.isSpellcastDisabled( &hero ) && arena.isSpellcastDisabled( &enemy ), "Blade bypasses Sphere of Negation for its owner only" );
            enemy.GetBagArtifacts().RemoveArtifact( Artifact::SPHERE_NEGATION );
            enemy.GetBagArtifacts().PushArtifact( Artifact::SPHERE_SUPPRESSION );
            check( !arena.isSpellcastDisabled( &hero ), "Blade bypasses opposing suppression" );
            const uint32_t ordinary = Spell( Spell::ARMAGEDDON ).Damage() * hero.GetPower();
            check( fheroes2::getSpellDamage( Spell::ARMAGEDDON, hero.GetPower(), &hero ) == ordinary * 2
                   && opponent->CalculateSpellDamage( Spell::ARMAGEDDON, hero.GetPower(), &hero, 0, false ) == ordinary * 2,
                   "damage previews and actual target calculations share doubled spell power" );
            check( ally->GetMagicResist( Spell::ARMAGEDDON, &hero ) == 100
                   && ally->CalculateSpellDamage( Spell::ARMAGEDDON, hero.GetPower(), &hero, 0, false ) == 0,
                   "Blade protects army from all Armageddon damage" );
            enemy.GetBagArtifacts().PushArtifact( Artifact::SWORD_OF_FROST );
            check( !hero.hasEmpoweredArmageddon() && Spell( Spell::ARMAGEDDON ).spellPoints( &hero ) == Spell( Spell::ARMAGEDDON ).spellPoints(),
                   "opposing Frost cancels enhanced power and mana discount" );
            check( opponent->CalculateSpellDamage( Spell::ARMAGEDDON, hero.GetPower(), &hero, 0, false ) == ordinary, "Frost cancels damage multiplier" );
            arena.applyOpeningUnitBuffs();
            check( !ally->isFrostbitten(), "opposing Blade prevents freeze" );
        }
        hero.GetBagArtifacts().RemoveArtifact( Artifact::ARMAGEDDONS_BLADE );
        check( !hero.HaveSpell( Spell::ARMAGEDDON ), "removing Blade removes artifact-only spell" );
    }

    void frostWyrmDataAndRewards()
    {
        setup();
        std::string error;
        check( fheroes2ex::ScenarioRules::loadYaml( "version: 1\nunits:\n  frost_wyrm:\n    enabled: true\n", error ), error.c_str() );
        const Monster wyrm( Monster::FROST_WYRM );
        check( wyrm.isValid() && wyrm.GetRace() == Race::NONE && wyrm.GetAttack() == 20 && wyrm.GetDefense() == 20
               && wyrm.GetDamageMin() == 70 && wyrm.GetDamageMax() == 80 && wyrm.GetHitPoints() == 1000 && wyrm.GetSpeed() == Speed::AVERAGE,
               "neutral Frost Wyrm has the requested stats" );
        check( wyrm.isUndead() && wyrm.isFlying() && wyrm.isDragons() && wyrm.isWide(), "Frost Wyrm retains its dragon/undead/flier identity" );
        const auto & abilities = fheroes2::getMonsterData( Monster::FROST_WYRM ).battleStats.abilities;
        const auto freeze = std::find( abilities.begin(), abilities.end(), fheroes2::MonsterAbilityType::FREEZE );
        check( freeze != abilities.end() && freeze->percentage == 30 && freeze->value == 10, "Frost Wyrm has 30 percent Freeze" );
        bool any = false, strongest = false;
        for ( int i = 0; i < 4096; ++i ) {
            any = any || Monster::Rand( Monster::LevelType::LEVEL_ANY ).GetID() == Monster::FROST_WYRM;
            strongest = strongest || Monster::Rand( Monster::LevelType::LEVEL_4 ).GetID() == Monster::FROST_WYRM;
            const uint32_t count = wyrm.GetRNDSize();
            check( count == 1 || count == 2, "wandering Frost Wyrms start in groups of one or two" );
        }
        check( any && strongest, "Frost Wyrms are available in wandering monster pools" );
        auto & tile = world.getTile( 1 );
        tile.setMainObjectType( MP2::OBJ_MONSTER );
        tile.getMainObjectPart().icnType = MP2::OBJ_ICN_TYPE_MONS32;
        tile.getMainObjectPart().icnIndex = Monster::FROST_WYRM - 1;
        Maps::setMonsterCountOnTile( tile, 100 );
        Maps::updateMonstersOnTile( tile, 1000 );
        check( Maps::getTroopFromTile( tile ).GetCount() == 101, "Frost Wyrm wandering growth is one percent, rather than one seventh" );

        Heroes hero( Heroes::SIRGALLANTH, Race::KNGT );
        prepare( hero, PlayerColor::BLUE );
        hero.GetBagArtifacts().PushArtifact( Artifact::SWORD_OF_FROST );
        check( !hero.raiseSwordTroops( 999 ).isValid(), "partial Frost Wyrms do not raise" );
        const Troop raised = hero.raiseSwordTroops( 2999 );
        check( raised.GetID() == Monster::FROST_WYRM && raised.GetCount() == 2 && hero.GetArmy().GetCountMonsters( wyrm ) == 2,
               "Frost raises whole creatures from HP without needing Necromancy" );
        check( Army::GetJoinSolution( hero, tile, Troop( wyrm, 1000 ) ).reason == NeutralMonsterJoiningCondition::Reason::Free,
               "wandering Frost Wyrms recognize their sword regardless of strength ratio" );
        prepare( hero, PlayerColor::BLUE );
        hero.GetBagArtifacts().PushArtifact( Artifact::ARMAGEDDONS_BLADE );
        const uint32_t phoenixHP = Monster( Monster::PHOENIX ).GetHitPoints();
        check( !hero.raiseSwordTroops( phoenixHP - 1 ).isValid() && hero.raiseSwordTroops( phoenixHP * 3 + 1 ).GetCount() == 3,
               "Blade raises only complete Phoenixes at their effective HP" );
        check( Army::GetJoinSolution( hero, tile, Troop( Monster::PHOENIX, 1000 ) ).reason == NeutralMonsterJoiningCondition::Reason::Free,
               "wandering Phoenixes recognize Armageddon's Blade" );

        prepare( hero, PlayerColor::BLUE );
        hero.GetBagArtifacts().PushArtifact( Artifact::ARMAGEDDONS_BLADE );
        hero.GetBagArtifacts().PushArtifact( Artifact::SWORD_OF_FROST );
        bool phoenixes = false, wyrms = false;
        for ( int i = 0; i < 128; ++i ) {
            const Troop result = hero.raiseSwordTroops( 2000 );
            phoenixes = phoenixes || result.GetID() == Monster::PHOENIX;
            wyrms = wyrms || result.GetID() == Monster::FROST_WYRM;
        }
        check( phoenixes && wyrms, "both swords choose randomly between eligible raising effects" );
        for ( const int canFit : { Monster::PHOENIX, Monster::FROST_WYRM } ) {
            hero.GetArmy().Clean();
            hero.GetArmy().GetTroop( 0 )->Set( canFit, 1 );
            for ( size_t i = 1; i < 5; ++i ) hero.GetArmy().GetTroop( i )->Set( Monster::PEASANT + static_cast<int>( i ), 1 );
            check( hero.raiseSwordTroops( 2000 ).GetID() == canFit, "both swords choose the only creature that fits a full army" );
        }
        hero.GetArmy().Clean();
        for ( size_t i = 0; i < 5; ++i ) hero.GetArmy().GetTroop( i )->Set( Monster::PEASANT + static_cast<int>( i ), 1 );
        hero.GetSecondarySkills().AddSkill( Skill::Secondary( Skill::Secondary::NECROMANCY, Skill::Level::BASIC ) );
        check( !hero.raiseSwordTroops( 2000 ).isValid(), "no sword reward replaces an occupied unrelated stack" );
    }

    void frostCombatAndCasualties()
    {
        setup();
        std::string error;
        check( fheroes2ex::ScenarioRules::loadYaml( "version: 1\nunits:\n  peasant:\n    freeze_chance: 100\n  frost_wyrm:\n    enabled: true\n", error ), error.c_str() );
        Army a, b;
        a.SetColor( PlayerColor::BLUE ); b.SetColor( PlayerColor::RED );
        a.GetTroop( 0 )->Set( Monster::PEASANT, 100 );
        b.GetTroop( 0 )->Set( Monster::FROST_WYRM, 2 );
        Rand::PCG32 random( 126 );
        {
            Battle::Arena arena( a, b, 0, false, random );
            auto * attacker = arena.getAttackingForce().at( 0 );
            auto * wyrm = arena.getDefendingForce().at( 0 );
            wyrm->applySwordOfFrost();
            check( !wyrm->isFrostbitten() && wyrm->GetAffectedDuration( Battle::FROZEN ) == 0, "explicit Freeze immunity also blocks Sword of Frost" );
            check( wyrm->CalculateSpellDamage( Spell::ARMAGEDDON, 3, nullptr, 0, true ) == Spell( Spell::ARMAGEDDON ).Damage() * 6,
                   "Frost Wyrms take double Armageddon damage" );
            uint32_t killed = 0;
            attacker->ApplyDamage( *wyrm, 10, killed, nullptr );
            wyrm->ApplyDamage( *attacker, 1000, killed, nullptr );
            check( arena.getAttackingForce().calculateLostHitPoints() == 10 && arena.getDefendingForce().calculateLostHitPoints() == 1000,
                   "casualty accounting includes lost creatures on both sides at their own HP" );
        }
        a.GetTroop( 0 )->Set( Monster::PEASANT, 1 );
        b.GetTroop( 0 )->Set( Monster::TITAN, 10 );
        {
            Battle::Arena arena( a, b, 0, false, random );
            auto * attacker = arena.getAttackingForce().at( 0 );
            auto * target = arena.getDefendingForce().at( 0 );
            // Move next to the target, exercising a real attack with Freeze on a non-Wyrm.
            attacker->SetPosition( target->GetHeadIndex() - 1 );
            Battle::Command attack( Battle::Command::ATTACK, attacker->GetUID(), target->GetUID(), -1, target->GetHeadIndex(), -1 );
            arena.ApplyAction( attack );
            check( target->isFrostbitten() && target->GetAffectedDuration( Battle::FROZEN ) == 10 && target->GetDefense() == 0,
                   "Freeze is modular, applies after a real attack, and bypasses Titan mind immunity" );
        }
        check( fheroes2ex::ScenarioRules::loadYaml( "version: 1\nunits:\n  frost_wyrm:\n    enabled: true\n    freeze_chance: 100\n", error ), error.c_str() );
        a.GetTroop( 0 )->Set( Monster::FROST_WYRM, 1 );
        b.GetTroop( 0 )->Set( Monster::TITAN, 10 );
        {
            Battle::Arena arena( a, b, 0, false, random );
            auto * attacker = arena.getAttackingForce().at( 0 );
            auto * target = arena.getDefendingForce().at( 0 );
            attacker->SetPosition( target->GetHeadIndex() - 1 );
            const auto attack = [&]() {
                attacker->NewTurn();
                Battle::Command command( Battle::Command::ATTACK, attacker->GetUID(), target->GetUID(), -1, target->GetHeadIndex(), -1 );
                arena.ApplyAction( command );
                check( target->isFrostbitten() && target->Modes( Battle::FROZEN ) && target->GetAffectedDuration( Battle::FROZEN ) == 10
                       && target->GetDefense() == 0, "Frost Wyrm attack reapplies the full disable without stacking permanent penalties" );
            };
            attack();
            for ( int i = 0; i < 7; ++i ) target->NewTurn();
            check( target->GetAffectedDuration( Battle::FROZEN ) == 3, "Freeze duration ticks down before the next hit" );
            attack();
            uint32_t killed = 0;
            target->ApplyDamage( *attacker, 1, killed, nullptr );
            check( target->isFrostbitten() && !target->Modes( Battle::FROZEN ), "damage thaws a creature while permanent frost remains" );
            attack();
            for ( int i = 0; i < 10; ++i ) target->NewTurn();
            check( target->isFrostbitten() && !target->Modes( Battle::FROZEN ), "disable expires while permanent frost remains" );
            attack();
        }
    }

    void ultimateArtifactsAfterDefeat()
    {
        for ( const bool captureUltimates : { false, true } ) {
            setup();
            Settings::Get().SetGameType( Game::TYPE_STANDARD );
            if ( captureUltimates ) {
                std::string error;
                check( fheroes2ex::ScenarioRules::loadFile( FHEROES2EX_SOURCE_DIR "/rulesets/exRebalance.yaml", error ), error.c_str() );
            }

            auto & winner = *world.GetHeroes( Heroes::SIRGALLANTH );
            auto & loser = *world.GetHeroes( Heroes::LORDKILBURN );
            prepare( winner, PlayerColor::BLUE, Monster::TITAN );
            prepare( loser, PlayerColor::RED );
            winner.GetBagArtifacts().RemoveArtifact( Artifact::MAGIC_BOOK );
            loser.GetArmy().GetTroop( 0 )->SetCount( 1 );
            world.GetKingdom( PlayerColor::BLUE ).AddHero( &winner );
            world.GetKingdom( PlayerColor::RED ).AddHero( &loser );
            for ( const int id : { Artifact::GOLDEN_GOOSE, Artifact::ARMAGEDDONS_BLADE, Artifact::RABBIT_FOOT } ) {
                check( loser.GetBagArtifacts().PushArtifact( id ), "give the losing hero loot" );
            }

            const auto result = Battle::Loader( winner.GetArmy(), loser.GetArmy(), 0 );
            check( result.isAttackerWin() && result.getDefenderResult() == Battle::RESULT_LOSS, "defeat the enemy before they can retreat" );
            for ( const int id : { Artifact::GOLDEN_GOOSE, Artifact::ARMAGEDDONS_BLADE } ) {
                check( winner.hasArtifact( id ) == captureUltimates && !loser.hasArtifact( id ),
                       "Ultimate artifacts vanish in Original and transfer to the winner in exRebalance" );
            }
            check( winner.hasArtifact( Artifact::RABBIT_FOOT ) && !winner.hasArtifact( Artifact::MAGIC_BOOK ) && loser.hasArtifact( Artifact::MAGIC_BOOK ),
                   "ordinary loot transfers and the losing hero's spellbook stays out of loot" );
        }
    }

    void swordRewardsAfterBattle()
    {
        for ( const int kind : { 0, 1, 2, 3, 4, 5 } ) {
            setup();
            std::string error;
            check( fheroes2ex::ScenarioRules::loadYaml( "version: 1\nunits:\n  frost_wyrm:\n    enabled: true\n", error ), error.c_str() );
            Settings::Get().SetGameType( Game::TYPE_STANDARD );
            auto * hero = world.GetHeroes( Heroes::SIRGALLANTH );
            prepare( *hero, PlayerColor::BLUE, Monster::CAVALRY );
            hero->GetArmy().GetTroop( 0 )->SetCount( 1000 );
            hero->GetBagArtifacts().PushArtifact( kind == 3 ? Artifact::ARMAGEDDONS_BLADE : Artifact::SWORD_OF_FROST );
            if ( kind != 0 ) hero->GetSecondarySkills().AddSkill( Skill::Secondary( Skill::Secondary::NECROMANCY, Skill::Level::BASIC ) );
            if ( kind == 1 ) hero->GetBagArtifacts().PushArtifact( Artifact::BLACK_COWL );
            if ( kind == 4 ) {
                for ( const int creature : { Monster::PEASANT, Monster::ARCHER, Monster::GOBLIN, Monster::SKELETON } ) {
                    check( hero->GetArmy().JoinTroop( creature, 1000, false ), "fill the army before battle" );
                }
            }
            hero->SetCenter( { 1, 1 } );
            world.GetKingdom( PlayerColor::BLUE ).AddHero( hero );
            Army enemies;
            const uint32_t losses = kind == 2 || kind == 4 ? 1500 : kind == 3 ? 3 * Monster( Monster::PHOENIX ).GetHitPoints() + 1 : 100;
            enemies.GetTroop( 0 )->Set( Monster::PEASANT, losses );
            const auto result = Battle::Loader( hero->GetArmy(), enemies, 0 );
            check( result.isAttackerWin(), "sword reward fixture wins the battle" );
            if ( kind == 0 ) {
                check( hero->GetArmy().GetCountMonsters( Monster::FROST_WYRM ) == 0 && hero->GetArmy().GetCountMonsters( Monster::SKELETON ) == 0,
                       "insufficient HP and no Necromancy produces no reward" );
            }
            else if ( kind == 1 ) {
                check( hero->GetArmy().GetCountMonsters( Monster::GHOST ) == 40 && hero->GetArmy().GetCountMonsters( Monster::FROST_WYRM ) == 0,
                       "insufficient HP falls back to the Cowl's normal Ghost necromancy" );
            }
            else if ( kind == 4 || kind == 5 ) {
                const uint32_t raised = result.numOfDeadUnitsForNecromancy / 10;
                check( raised > 0 && hero->GetArmy().GetCountMonsters( Monster::SKELETON ) == raised + ( kind == 4 ? 1000 : 0 )
                       && hero->GetArmy().GetCountMonsters( Monster::FROST_WYRM ) == 0,
                       "no room or insufficient HP falls back to ordinary Skeleton necromancy" );
            }
            else {
                const int creature = kind == 2 ? Monster::FROST_WYRM : Monster::PHOENIX;
                check( hero->GetArmy().GetCountMonsters( creature ) == losses / Monster( creature ).GetHitPoints()
                       && hero->GetArmy().GetCountMonsters( Monster::SKELETON ) == 0,
                       "accepted battle raises sword creatures from casualty HP instead of Skeletons" );
            }
        }
    }

    void frostWyrmsOnlyInUnlimited()
    {
        setup();
        std::string error;
        std::string snapshot;
        // Revisit both enabled and disabled presets after the random roster is cached.
        for ( const std::string preset : { "", "exUnlimited", "exCasters", "exRebalance", "exUnlimited", "" } ) {
            if ( preset.empty() ) fheroes2ex::ScenarioRules::reset();
            else check( fheroes2ex::ScenarioRules::loadFile( FHEROES2EX_SOURCE_DIR "/rulesets/" + preset + ".yaml", error ), error.c_str() );
            const bool enabled = preset == "exUnlimited";
            check( fheroes2ex::ScenarioRules::get().isUnitEnabled( Monster::FROST_WYRM ) == enabled
                   && Monster( Monster::FROST_WYRM ).isRandomPoolEligible() == enabled, "only exUnlimited enables Frost Wyrms" );
            bool seen = false;
            for ( int i = 0; i < 4096; ++i ) {
                const bool wyrm = Monster::Rand( Monster::LevelType::LEVEL_ANY ).GetID() == Monster::FROST_WYRM
                                  || Monster::Rand( Monster::LevelType::LEVEL_4 ).GetID() == Monster::FROST_WYRM;
                seen = seen || wyrm;
                check( enabled || !wyrm, "switching away from Unlimited excludes Frost Wyrms from cached wandering pools" );
            }
            check( seen == enabled, "Unlimited wandering pools retain Frost Wyrms" );
            Heroes hero( Heroes::SIRGALLANTH, Race::KNGT );
            prepare( hero, PlayerColor::BLUE );
            hero.GetBagArtifacts().PushArtifact( Artifact::SWORD_OF_FROST );
            check( hero.raiseSwordTroops( 2000 ).isValid() == enabled, "Sword of Frost only raises Wyrms when the creature is enabled" );
            if ( enabled ) snapshot = fheroes2ex::ScenarioRules::get().yaml();
        }
        check( fheroes2ex::ScenarioRules::loadYaml( snapshot, error ) && fheroes2ex::ScenarioRules::get().isUnitEnabled( Monster::FROST_WYRM ),
               "Unlimited's embedded rules snapshot preserves Frost Wyrm availability" );
        check( fheroes2ex::ScenarioRules::loadYaml( "version: 1\nunits:\n  frost_wyrm:\n    enabled: false\n", error ), error.c_str() );
        check( !Monster( Monster::FROST_WYRM ).isRandomPoolEligible(), "an explicit override disables Wyrms after an enabled snapshot" );
        check( fheroes2ex::ScenarioRules::loadYaml( "version: 1\nartifacts:\n  ultimate_swords: true\n  extended_combinations: true\n", error )
               && !Monster( Monster::FROST_WYRM ).isRandomPoolEligible(), "a custom ruleset must enable Frost Wyrms explicitly" );
    }
    void freeze()
    {
        setup();
        Heroes hero( Heroes::SIRGALLANTH, Race::KNGT ), enemy( Heroes::LORDKILBURN, Race::KNGT );
        prepare( hero, PlayerColor::BLUE ); prepare( enemy, PlayerColor::RED, Monster::BLACK_DRAGON );
        hero.GetBagArtifacts().PushArtifact( Artifact::SWORD_OF_FROST );
        const int monsters[] = { Monster::BLACK_DRAGON, Monster::TITAN, Monster::EARTH_ELEMENT, Monster::SKELETON, Monster::WAR_TROLL };
        for ( size_t i = 0; i < 5; ++i ) enemy.GetArmy().GetTroop( static_cast<int>( i ) )->Set( monsters[i], 10 );
        Rand::PCG32 random( 29 );
        Battle::Arena arena( hero.GetArmy(), enemy.GetArmy(), 0, false, random );
        auto * protectedTroll = arena.getDefendingForce().at( 4 );
        Battle::TargetInfo protection( protectedTroll );
        protectedTroll->ApplySpell( Spell::ANTIMAGIC, &enemy, protection );
        check( protectedTroll->Modes( Battle::SP_ANTIMAGIC ), "fixture has Anti-Magic before freezing" );
        arena.applyOpeningUnitBuffs();
        auto * attacker = arena.getAttackingForce().at( 0 );
        for ( auto * target : arena.getDefendingForce() ) {
            check( target->isFrostbitten() && target->Modes( Battle::FROZEN ) && target->GetAffectedDuration( Battle::FROZEN ) == 10,
                   "freeze ignores dragon, mind, elemental and undead immunities" );
            check( target->isImmovable() && target->GetSpeed() == Speed::STANDING && target->GetDefense() == 0 && !target->isRetaliationAllowed(), "initial freeze disables actions and retaliation" );
            uint32_t killed = 0;
            target->ApplyDamage( *attacker, 1, killed, nullptr );
            check( !target->Modes( Battle::FROZEN ) && target->isFrostbitten(), "damage breaks initial disable but retains affliction" );
            check( target->GetSpeed( true, true ) == Speed::getSlowSpeedFromSpell( target->Monster::GetSpeed() ) && target->GetDefense() == 0
                   && target->EstimateRetaliatoryDamage( 1 ) == 0 && !target->isRetaliationAllowed(), "persistent slow, zero defense and no retaliation" );
            const uint32_t hp = target->GetHitPoints();
            target->NewTurn();
            check( target->GetHitPoints() == hp, "frozen troll cannot regenerate" );
            for ( const int spell : { Spell::CURE, Spell::RESURRECTTRUE, Spell::ANIMATEDEAD } ) {
                check( !target->AllowApplySpell( spell, &enemy ), "frozen units cannot heal or revive" );
            }
            Battle::TargetInfo info( target );
            target->ApplySpell( Spell::HASTE, &enemy, info );
            target->ApplySpell( Spell::STONESKIN, &enemy, info );
            target->ApplySpell( Spell::DISPEL, &enemy, info );
            check( target->GetDefense() == 0 && target->GetSpeed( true, true ) == Speed::getSlowSpeedFromSpell( target->Monster::GetSpeed() ), "buffs and dispel do not counter permanent frost" );
        }
        auto * target = arena.getDefendingForce().at( 0 );
        uint32_t killed = 0;
        target->ApplyDamage( *attacker, target->GetHitPoints(), killed, nullptr );
        check( !target->tryReturning() && target->GetMagicResist( Spell::RESURRECTTRUE, &enemy ) == 100, "frozen corpses remain unable to revive" );
    }
    void perceivedStrengthAndFear()
    {
        setup();
        Settings::Get().SetGameType( Game::TYPE_STANDARD );
        Players::Get( PlayerColor::BLUE )->SetControl( CONTROL_HUMAN );
        auto & tile = world.getTile( 0 );
        tile.setMainObjectType( MP2::OBJ_MONSTER );
        Maps::setMonsterOnTileJoinCondition( tile, Monster::JOIN_CONDITION_SKIP );
        const Troop neutrals( Monster::PEASANT, 500 );
        for ( const int id : { Artifact::ARMAGEDDONS_BLADE, Artifact::SWORD_OF_FROST } ) {
            Heroes hero( Heroes::SIRGALLANTH, Race::KNGT ), reference( Heroes::LORDKILBURN, Race::KNGT );
            prepare( hero, PlayerColor::BLUE ); prepare( reference, PlayerColor::RED );
            hero.GetBagArtifacts().RemoveArtifact( Artifact::MAGIC_BOOK );
            reference.GetBagArtifacts().RemoveArtifact( Artifact::MAGIC_BOOK );
            check( Army::GetJoinSolution( hero, tile, neutrals ).reason == NeutralMonsterJoiningCondition::Reason::None, "ordinary outnumbered army cannot scare neutrals" );
            hero.GetBagArtifacts().PushArtifact( id );
            setPrimaryStats( reference, hero.GetAttack(), hero.GetDefense(), hero.GetPower(), hero.GetKnowledge() );
            check( std::abs( hero.getArmyStrengthMultiplier() - 50 ) < 1e-9 && std::abs( hero.GetArmy().GetStrength() / reference.GetArmy().GetStrength() - 50 ) < 1e-9,
                   "each sword makes strategic army estimates fifty times a stat-matched army" );
            check( Artifact( id ).getArtifactValue() > 50 * Artifact( Artifact::ULTIMATE_CROWN ).getArtifactValue(), "swords have exceptionally high pickup and retention value" );
            check( Army::GetJoinSolution( hero, tile, neutrals ).reason == NeutralMonsterJoiningCondition::Reason::RunAway, "sword fear reaches neutral flee threshold" );
            check( Army::GetJoinSolution( hero, tile, Troop( Monster::PEASANT, 100000 ) ).reason == NeutralMonsterJoiningCondition::Reason::None,
                   "fear is a strength multiplier rather than an unconditional flee" );
            Maps::setMonsterOnTileJoinCondition( tile, Monster::JOIN_CONDITION_FREE );
            check( Army::GetJoinSolution( hero, tile, neutrals ).reason == NeutralMonsterJoiningCondition::Reason::RunAway, "sword fear takes precedence over a joining offer" );
            Maps::setMonsterOnTileJoinCondition( tile, Monster::JOIN_CONDITION_SKIP );
            const auto message = Army::getMonsterFleeingMessage( hero, neutrals );
            check( message.find( Artifact( id ).GetName() ) != std::string::npos && message.find( "peasants" ) != std::string::npos && message.find( "%{" ) == std::string::npos,
                   "fear message identifies the sword and substitutes the actual creatures" );
            hero.GetBagArtifacts().PushArtifact( id == Artifact::ARMAGEDDONS_BLADE ? Artifact::SWORD_OF_FROST : Artifact::ARMAGEDDONS_BLADE );
            check( std::abs( hero.getArmyStrengthMultiplier() - 50 ) < 1e-9, "holding both swords does not multiply perceived strength to 2500" );
            bool blade = false, frost = false;
            for ( int i = 0; i < 128; ++i ) {
                const auto both = Army::getMonsterFleeingMessage( hero, neutrals );
                const bool bladeMessage = both.find( "Armageddon's Blade" ) != std::string::npos;
                const bool frostMessage = both.find( "Sword of Frost" ) != std::string::npos;
                check( bladeMessage != frostMessage, "each encounter chooses exactly one sword fear message" );
                blade = blade || bladeMessage; frost = frost || frostMessage;
            }
            check( blade && frost, "both sword fear messages can be selected" );
            hero.GetBagArtifacts().RemoveArtifact( Artifact::ARMAGEDDONS_BLADE );
            hero.GetBagArtifacts().RemoveArtifact( Artifact::SWORD_OF_FROST );
            check( std::abs( hero.getArmyStrengthMultiplier() - 1 ) < 1e-9 && Army::getMonsterFleeingMessage( hero, neutrals ).find( "awed by the power" ) != std::string::npos,
                   "removing swords restores ordinary strength and flee wording" );
        }
    }

    void battleAIRetreat()
    {
        for ( const bool sword : { false, true } ) {
            setup();
            auto * hero = world.GetHeroes( Heroes::SIRGALLANTH );
            auto * enemy = world.GetHeroes( Heroes::LORDKILBURN );
            prepare( *hero, PlayerColor::BLUE ); prepare( *enemy, PlayerColor::RED );
            hero->GetBagArtifacts().RemoveArtifact( Artifact::MAGIC_BOOK );
            enemy->GetBagArtifacts().RemoveArtifact( Artifact::MAGIC_BOOK );
            hero->GetBagArtifacts().PushArtifact( Artifact::RABBIT_FOOT );
            enemy->GetArmy().GetTroop( 0 )->SetCount( 50 );
            world.GetKingdom( PlayerColor::BLUE ).AddHero( hero );
            world.GetKingdom( PlayerColor::RED ).AddHero( enemy );
            if ( sword ) enemy->GetBagArtifacts().PushArtifact( Artifact::ARMAGEDDONS_BLADE );
            else setPrimaryStats( *enemy, enemy->GetAttack() + 4, enemy->GetDefense() + 4, enemy->GetPower() + 16, enemy->GetKnowledge() + 16 );
            Rand::PCG32 random( 61 );
            Battle::Arena arena( hero->GetArmy(), enemy->GetArmy(), 0, false, random );
            AI::BattlePlanner::Get().battleBegins();
            arena.Turns();
            const bool retreats = ( arena.GetResult().attacker & Battle::RESULT_RETREAT ) != 0;
            check( retreats == sword, "battle AI retreats from exceptional sword power rather than the same primary stats alone" );
        }
    }

    void durationAndRegen()
    {
        setup();
        std::string error;
        check( fheroes2ex::ScenarioRules::loadYaml( "version: 1\nunits:\n  phoenix:\n    abilities:\n      regeneration: true\n    returning: 10\n", error ), error.c_str() );
        Army a, b; a.SetColor( PlayerColor::BLUE ); b.SetColor( PlayerColor::RED );
        a.GetTroop( 0 )->Set( Monster::PEASANT, 100 ); b.GetTroop( 0 )->Set( Monster::PHOENIX, 10 );
        Rand::PCG32 random( 39 );
        Battle::Arena arena( a, b, 0, false, random );
        auto * target = arena.getDefendingForce().at( 0 );
        target->applySwordOfFrost();
        for ( int i = 0; i < 9; ++i ) target->NewTurn();
        check( target->isImmovable(), "disable lasts full ten turns" );
        arena.applyOpeningUnitBuffs();
        check( target->GetAffectedDuration( Battle::FROZEN ) == 1, "opening effect does not reset manually applied frost" );
        target->NewTurn();
        check( !target->isImmovable() && target->isFrostbitten() && target->GetDefense() == 0, "only initial disable expires" );
        uint32_t killed = 0;
        target->ApplyDamage( *arena.getAttackingForce().at( 0 ), 1, killed, nullptr );
        const auto hp = target->GetHitPoints(); target->NewTurn();
        check( target->GetHitPoints() == hp && target->getBattleSettlementCount() == 10, "frost blocks regeneration and post-battle returning" );
        target->ApplyDamage( *arena.getAttackingForce().at( 0 ), target->GetHitPoints(), killed, nullptr );
        check( !target->tryReturning(), "frost blocks phoenix returning on death" );
    }
}

int main()
{
    try {
        Settings::Get().SetProgramPath( FHEROES2EX_SOURCE_DIR "/fheroes2ex" );
        dataAndPools(); bladeAndCounter(); frostWyrmDataAndRewards(); frostCombatAndCasualties(); swordRewardsAfterBattle(); frostWyrmsOnlyInUnlimited();
        freeze(); durationAndRegen(); perceivedStrengthAndFear(); battleAIRetreat(); ultimateArtifactsAfterDefeat();
        fheroes2ex::ScenarioRules::reset();
        std::cout << "Ultimate sword pools, spell suppression, Armageddon and permanent frost passed\n";
        return 0;
    }
    catch ( const std::exception & error ) { std::cerr << error.what() << '\n'; return 1; }
}
