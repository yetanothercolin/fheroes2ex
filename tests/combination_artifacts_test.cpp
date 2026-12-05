// fheroes2ex: extended artifact recipes and gameplay regressions. GPL-2.0-or-later.
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

#include "artifact.h"
#include "army.h"
#include "battle.h"
#include "battle_arena.h"
#include "battle_army.h"
#include "battle_troop.h"
#include "battle_catapult.h"
#include "battle_board.h"
#include "battle_command.h"
#include "battle_pathfinding.h"
#include "buildinginfo.h"
#include "castle.h"
#include "map_format_info.h"
#include "heroes.h"
#include "game.h"
#include "game_io.h"
#include "game_mode.h"
#include "kingdom.h"
#include "maps_tiles.h"
#include "mageguild.h"
#include "monster_info.h"
#include "players.h"
#include "profit.h"
#include "race.h"
#include "rand.h"
#include "save_format_version.h"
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
    using Rules = fheroes2ex::ScenarioRules;
    void check( const bool ok, const std::string & message ) { if ( !ok ) throw std::runtime_error( message ); }
    void load( const std::string & yaml ) { std::string error; check( Rules::loadYaml( yaml, error ), error ); }

    void setup()
    {
        World::Get().generateBattleOnlyMap( Maps::Ground::GRASS );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) Players::Get( color )->SetControl( CONTROL_AI );
        load( "version: 1\nartifacts:\n  extended_combinations: true\n" );
    }

    void prepareHero( Heroes & hero, const PlayerColor color, const int creature = Monster::PEASANT )
    {
        hero.SetColor( color );
        hero.GetArmy().Reset();
        hero.GetArmy().GetTroop( 0 )->Set( creature, 100 );
    }

    void recipesAndInheritance()
    {
        setup();
        for ( int id = Artifact::BLACK_COWL; id <= Artifact::CORNUCOPIA; ++id ) {
            const auto & parts = fheroes2::getArtifactSetComponents( id );
            check( !parts.empty(), "missing recipe" );
            BagArtifacts unassembled;
            for ( const int part : parts ) check( unassembled.PushArtifact( part ), "recipe fits artifact bag" );
            auto complete = unassembled;
            unassembled.RemoveArtifact( parts.back() );
            check( unassembled.assembleArtifactSetIfPossible().empty(), "incomplete set must not assemble" );
            const auto sets = complete.assembleArtifactSetIfPossible();
            check( sets.size() == 1 && complete.isPresentArtifact( id ), "complete set assembles exactly once" );
            for ( const int part : parts ) check( !complete.isPresentArtifact( part ), "assembly consumes all constituent artifacts" );
            check( complete.assembleArtifactSetIfPossible().empty(), "assembly does not repeat without parts" );
            const Artifact combined( id );
            check( !combined.isUltimate() && !( combined.Level() & ( Artifact::ART_ULTIMATE | Artifact::ART_LEVEL_ALL_NORMAL ) ), "combinations excluded from obelisk and ordinary random pools" );
            check( combined.getArtifactValue() > 0 && !combined.GetDescription().empty(), "combined artifact has AI value and description" );

            BagArtifacts components;
            for ( const int part : parts ) {
                if ( id != Artifact::SPHERE_SUPPRESSION || part != Artifact::SPHERE_NEGATION ) {
                    components.PushArtifact( part );
                }
            }
            using Bonus = fheroes2::ArtifactBonusType;
            for ( const auto bonus : { Bonus::ATTACK_SKILL, Bonus::DEFENCE_SKILL, Bonus::SPELL_POWER_SKILL, Bonus::LAND_MOBILITY, Bonus::SEA_MOBILITY,
                                       Bonus::NECROMANCY_SKILL, Bonus::EXTRA_CATAPULT_SHOTS } ) {
                const int extra = id == Artifact::SIEGE_MASTERS_ARSENAL && ( bonus == Bonus::ATTACK_SKILL || bonus == Bonus::DEFENCE_SKILL ) ? 3 : 0;
                check( complete.getTotalArtifactEffectValue( bonus ) == components.getTotalArtifactEffectValue( bonus ) + extra,
                       "assembly preserves component totals plus set bonuses" );
            }
            for ( const auto bonus :
                  { Bonus::FIRE_SPELL_DAMAGE_REDUCTION_PERCENT, Bonus::COLD_SPELL_DAMAGE_REDUCTION_PERCENT, Bonus::COLD_SPELL_EXTRA_EFFECTIVENESS_PERCENT,
                    Bonus::FIRE_SPELL_EXTRA_EFFECTIVENESS_PERCENT, Bonus::LIGHTNING_SPELL_EXTRA_EFFECTIVENESS_PERCENT, Bonus::SUMMONING_SPELL_COST_REDUCTION_PERCENT,
                    Bonus::SUMMONING_SPELL_EXTRA_EFFECTIVENESS_PERCENT, Bonus::CURSE_SPELL_COST_REDUCTION_PERCENT } ) {
                auto before = components.getTotalArtifactMultipliedPercent( bonus ), after = complete.getTotalArtifactMultipliedPercent( bonus );
                std::sort( before.begin(), before.end() );
                std::sort( after.begin(), after.end() );
                if ( id == Artifact::SOLMYRS_LAMP
                     && ( bonus == Bonus::COLD_SPELL_EXTRA_EFFECTIVENESS_PERCENT || bonus == Bonus::FIRE_SPELL_EXTRA_EFFECTIVENESS_PERCENT
                          || bonus == Bonus::LIGHTNING_SPELL_EXTRA_EFFECTIVENESS_PERCENT ) ) {
                    check( after.empty(), "Lamp replaces component damage boosts instead of compounding them" );
                }
                else {
                    check( before == after, "assembly preserves constituent percentage effects" );
                }
            }
            for ( const auto curse : { fheroes2::ArtifactCurseType::COLD_SPELL_EXTRA_DAMAGE_PERCENT, fheroes2::ArtifactCurseType::FIRE_SPELL_EXTRA_DAMAGE_PERCENT } ) {
                if ( id == Artifact::SOLMYRS_LAMP ) {
                    check( complete.getTotalArtifactMultipliedPercent( curse ).empty(), "Lamp removes Heart damage penalties" );
                }
                else check( components.getTotalArtifactMultipliedPercent( curse ) == complete.getTotalArtifactMultipliedPercent( curse ), "other sets preserve component curses" );
            }
            RWStreamBuf stream;
            stream << complete;
            BagArtifacts restored;
            stream >> restored;
            check( !stream.fail() && restored.isPresentArtifact( id ), "combined artifact survives bag serialization" );
        }
        const auto & siegeParts = fheroes2::getArtifactSetComponents( Artifact::SIEGE_MASTERS_ARSENAL );
        check( siegeParts.size() == 9 && std::find( siegeParts.begin(), siegeParts.end(), Artifact::STEALTH_SHIELD ) != siegeParts.end(), "Arsenal includes Stealth Shield" );
        Rules::reset();
        BagArtifacts original;
        for ( const int part : fheroes2::getArtifactSetComponents( Artifact::BLACK_COWL ) ) original.PushArtifact( part );
        check( original.assembleArtifactSetIfPossible().empty(), "original rules do not assemble extended sets" );
        for ( const int part : fheroes2::getArtifactSetComponents( Artifact::BATTLE_GARB ) ) original.PushArtifact( part );
        check( original.assembleArtifactSetIfPossible().size() == 1 && original.isPresentArtifact( Artifact::BATTLE_GARB ), "Anduran assembly unchanged" );
    }

    void incomeArtifacts()
    {
        setup();
        const auto & goldParts = fheroes2::getArtifactSetComponents( Artifact::GOLDEN_DOWN );
        check( goldParts == std::vector<int32_t>{ Artifact::ENDLESS_SACK_GOLD, Artifact::ENDLESS_BAG_GOLD, Artifact::ENDLESS_PURSE_GOLD },
               "Golden Down uses all three ordinary gold generators" );
        const auto & resourceParts = fheroes2::getArtifactSetComponents( Artifact::CORNUCOPIA );
        check( resourceParts.size() == 6, "Cornucopia requires all six resource generators" );
        auto * hero = world.GetHeroes( Heroes::SIRGALLANTH );
        prepareHero( *hero, PlayerColor::BLUE );
        Players::Get( PlayerColor::BLUE )->SetControl( CONTROL_HUMAN );
        auto & kingdom = world.GetKingdom( PlayerColor::BLUE );
        kingdom.AddHero( hero );
        auto & bag = hero->GetBagArtifacts();
        bag.PushArtifact( Artifact::GOLDEN_GOOSE );
        for ( const int part : goldParts ) {
            bag.PushArtifact( part );
        }
        check( kingdom.GetIncome( Kingdom::INCOME_ARTIFACTS ).gold == 12250, "original gold generators yield 2250 alongside the Goose" );
        check( bag.assembleArtifactSetIfPossible().size() == 1 && bag.isPresentArtifact( Artifact::GOLDEN_DOWN ) && bag.isPresentArtifact( Artifact::GOLDEN_GOOSE ),
               "Golden Down assembles while preserving the Golden Goose" );
        check( ProfitConditions::FromArtifact( Artifact::GOLDEN_DOWN ) == Funds( Resource::GOLD, 3000 ), "Golden Down produces exactly 3000 gold" );
        for ( const int part : resourceParts ) {
            bag.PushArtifact( part );
        }
        check( bag.assembleArtifactSetIfPossible().size() == 1 && bag.isPresentArtifact( Artifact::CORNUCOPIA ), "six resource generators assemble into Cornucopia" );
        Funds resources;
        resources.wood = resources.ore = resources.mercury = resources.sulfur = resources.crystal = resources.gems = 2;
        check( ProfitConditions::FromArtifact( Artifact::CORNUCOPIA ) == resources, "Cornucopia produces two of each non-gold resource" );
        Funds total = resources;
        total.gold = 13000;
        check( kingdom.GetIncome( Kingdom::INCOME_ARTIFACTS ) == total, "kingdom income uses combined totals without double-counting consumed components" );
        bag.PushArtifact( Artifact::ENDLESS_SACK_GOLD );
        check( kingdom.GetIncome( Kingdom::INCOME_ARTIFACTS ).gold == 14000, "extra income artifacts stack with assembled artifacts" );
        bag.RemoveArtifact( Artifact::ENDLESS_SACK_GOLD );
        bag.RemoveArtifact( Artifact::GOLDEN_DOWN );
        total.gold = 10000;
        check( kingdom.GetIncome( Kingdom::INCOME_ARTIFACTS ) == total, "removing Golden Down immediately removes its income" );
        bag.RemoveArtifact( Artifact::CORNUCOPIA );
        check( kingdom.GetIncome( Kingdom::INCOME_ARTIFACTS ) == Funds( Resource::GOLD, 10000 ), "removing Cornucopia removes its resource income" );

        Rules::reset();
        for ( const int id : { Artifact::GOLDEN_DOWN, Artifact::CORNUCOPIA } ) {
            BagArtifacts original;
            for ( const int part : fheroes2::getArtifactSetComponents( id ) ) {
                original.PushArtifact( part );
            }
            check( original.assembleArtifactSetIfPossible().empty(), "new economic recipes remain disabled by default" );
        }
    }

    void handAndNecromancy()
    {
        setup();
        Heroes hero( Heroes::SIRGALLANTH, Race::KNGT );
        prepareHero( hero, PlayerColor::BLUE );
        const auto skillCount = hero.GetSecondarySkills().Count();
        hero.GetBagArtifacts().PushArtifact( Artifact::BLACK_COWL );
        check( hero.GetArmy().GetTroop( 0 )->isUndead() && hero.GetArmy().AllTroopsAreUndead(), "Hand makes original army creatures undead" );
        check( hero.GetLevelSkill( Skill::Secondary::NECROMANCY ) == Skill::Level::NONE
                   && hero.getEffectiveSecondarySkillLevel( Skill::Secondary::NECROMANCY ) == Skill::Level::EXPERT
                   && hero.GetSecondarySkills().Count() == skillCount,
               "Cowl grants temporary Expert Necromancy without consuming a learned slot" );
        check( Skill::GetNecromancyBonus( hero ) == 1 && Skill::GetNecromancyPercent( hero ) == 40, "Expert Necromancy retains the +1 artifact bonus" );
        const auto description = Skill::Secondary( Skill::Secondary::NECROMANCY, Skill::Level::BASIC ).GetDescription( hero );
        check( description.find( "40" ) != std::string::npos && description.find( "Ghosts" ) != std::string::npos && description.find( "Expert" ) != std::string::npos,
               "Necromancy tooltip reflects the effective Expert skill, bonus and raised creature" );
        const auto firstRaised = hero.raiseNecromancyTroops( 100 );
        check( firstRaised == 40 && hero.GetArmy().GetCountMonsters( Monster::GHOST ) == 40, "Cowl raises Ghosts without any learned Necromancy" );
        hero.GetBagArtifacts().RemoveArtifact( Artifact::BLACK_COWL );
        check( hero.getEffectiveSecondarySkillLevel( Skill::Secondary::NECROMANCY ) == Skill::Level::NONE && hero.raiseNecromancyTroops( 100 ) == 0,
               "unlearned Necromancy disappears when the Cowl is removed" );
        hero.GetBagArtifacts().PushArtifact( Artifact::BLACK_COWL );
        hero.LearnSkill( Skill::Secondary( Skill::Secondary::NECROMANCY, Skill::Level::BASIC ) );
        const auto expected = Skill::GetNecromancyPercent( hero );
        check( hero.raiseNecromancyTroops( 100 ) == expected && hero.GetArmy().GetCountMonsters( Monster::GHOST ) == firstRaised + expected
               && hero.GetArmy().GetCountMonsters( Monster::SKELETON ) == 0, "Necromancy raises Ghosts at the current percentage" );
        Army enemy;
        enemy.SetColor( PlayerColor::RED ); enemy.GetTroop( 0 )->Set( Monster::CRUSADER, 10 );
        Rand::PCG32 random( 5 );
        {
            Battle::Arena arena( hero.GetArmy(), enemy, 0, false, random );
            auto * peasant = arena.getAttackingForce().at( 0 );
            check( peasant->isUndead() && !peasant->isAffectedByMorale(), "Hand applies to battle morale and undead identity" );
            check( peasant->GetMagicResist( Spell::BLIND, nullptr ) == 100 && peasant->GetMagicResist( Spell::DEATHWAVE, nullptr ) == 100
                   && peasant->GetMagicResist( Spell::BLESS, nullptr ) == 100, "Hand gives standard undead spell immunities" );
            check( peasant->AllowApplySpell( Spell::HOLYWORD, nullptr ), "Hand creatures can be damaged by holy spells" );
            uint32_t killed = 0;
            peasant->ApplyDamage( *arena.getDefendingForce().at( 0 ), 1, killed, nullptr );
            check( peasant->AllowApplySpell( Spell::ANIMATEDEAD, nullptr ) && !peasant->AllowApplySpell( Spell::RESURRECTTRUE, nullptr ), "Hand changes resurrection eligibility" );
        }
        hero.GetBagArtifacts().RemoveArtifact( Artifact::BLACK_COWL );
        check( !hero.GetArmy().GetTroop( 0 )->isUndead(), "transferring Hand restores living creature identity" );
        check( hero.GetLevelSkill( Skill::Secondary::NECROMANCY ) == Skill::Level::BASIC
                   && hero.getEffectiveSecondarySkillLevel( Skill::Secondary::NECROMANCY ) == Skill::Level::BASIC,
               "removing Cowl preserves the actual learned skill level" );
        check( hero.raiseNecromancyTroops( 100 ) == 10 && hero.GetArmy().GetCountMonsters( Monster::SKELETON ) == 10, "ordinary Necromancy resumes after removal" );
    }

    void cowlAfterBattle()
    {
        setup();
        Settings::Get().SetGameType( Game::TYPE_STANDARD );
        auto * hero = world.GetHeroes( Heroes::SIRGALLANTH );
        prepareHero( *hero, PlayerColor::BLUE );
        hero->GetSecondarySkills().ToVector().clear();
        hero->GetArmy().Clean();
        hero->GetArmy().GetTroop( 0 )->Set( Monster::CAVALRY, 1000 );
        hero->GetBagArtifacts().PushArtifact( Artifact::BLACK_COWL );
        hero->SetCenter( { 1, 1 } );
        world.GetKingdom( PlayerColor::BLUE ).AddHero( hero );
        Army enemy;
        enemy.GetTroop( 0 )->Set( Monster::PEASANT, 100 );
        const auto result = Battle::Loader( hero->GetArmy(), enemy, 0 );
        check( result.isAttackerWin() && hero->GetArmy().GetCountMonsters( Monster::GHOST ) == 40
                   && hero->GetLevelSkill( Skill::Secondary::NECROMANCY ) == Skill::Level::NONE,
               "actual battle resolution raises forty Ghosts with only the Cowl's temporary skill" );
    }

    void skillsAndMovement()
    {
        setup();
        Heroes hero( Heroes::SIRGALLANTH, Race::KNGT ); prepareHero( hero, PlayerColor::BLUE );
        hero.GetBagArtifacts().PushArtifact( Artifact::WINGED_SANDALS );
        for ( const int skill : { Skill::Secondary::LOGISTICS, Skill::Secondary::PATHFINDING, Skill::Secondary::NAVIGATION } ) {
            check( hero.getEffectiveSecondarySkillLevel( skill ) == Skill::Level::EXPERT, "Sandals grant Expert skill" );
        }
        const auto slowArmyMovement = hero.GetMaxMovePoints( false );
        hero.GetArmy().GetTroop( 0 )->Set( Monster::CYCLOPS, 100 );
        load( "version: 1\nunits:\n  cyclops:\n    speed: 6\n" );
        check( hero.GetMaxMovePoints( false ) == slowArmyMovement, "Sandals use at least Very Fast for slowest adventure stack" );
        hero.GetArmy().GetTroop( 0 )->Set( Monster::PHOENIX, 100 );
        check( hero.GetMaxMovePoints( false ) > slowArmyMovement, "Sandals do not reduce an Ultra Fast army" );
        hero.GetBagArtifacts().RemoveArtifact( Artifact::WINGED_SANDALS );
        check( hero.GetLevelSkill( Skill::Secondary::LOGISTICS ) == Skill::Level::NONE && hero.getEffectiveSecondarySkillLevel( Skill::Secondary::LOGISTICS ) == Skill::Level::NONE, "artifact skills consume no learned slots and disappear on removal" );
        const int attack = hero.GetAttack(), defense = hero.GetDefense();
        hero.GetBagArtifacts().PushArtifact( Artifact::SIEGE_MASTERS_ARSENAL );
        check( hero.GetAttack() == attack + 7 && hero.GetDefense() == defense + 7, "Arsenal grants seven total Attack and Defense" );
        check( hero.getEffectiveSecondarySkillLevel( Skill::Secondary::BALLISTICS ) == Skill::Level::EXPERT
               && hero.GetSecondarySkillValue( Skill::Secondary::ARCHERY ) == Skill::Secondary( Skill::Secondary::ARCHERY, Skill::Level::EXPERT ).GetValue(), "Arsenal grants combat skills" );
        Battle::Catapult catapult( hero );
        Rand::PCG32 random( 6 );
        check( catapult.GetShots() == 3 && catapult.GetDamage( random ) == 2 && catapult.IsNextShotHit( random ), "Arsenal applies Expert Ballistics and inherited extra catapult shot" );
    }

    void battleSetsAndLamp()
    {
        setup();
        Heroes hero( Heroes::SIRGALLANTH, Race::KNGT ), foe( Heroes::LORDKILBURN, Race::KNGT );
        prepareHero( hero, PlayerColor::BLUE ); prepareHero( foe, PlayerColor::RED, Monster::BLACK_DRAGON );
        hero.GetBagArtifacts().PushArtifact( Artifact::PANOPLY_DRAGON_SLAYER );
        hero.GetBagArtifacts().PushArtifact( Artifact::SIEGE_MASTERS_ARSENAL );
        hero.GetBagArtifacts().PushArtifact( Artifact::SOLMYRS_LAMP );
        hero.GetBagArtifacts().PushArtifact( Artifact::SPHERE_SUPPRESSION );
        hero.SpellBookActivate(); hero.SetSpellPoints( 999 );
        check( Spell( Spell::SUMMONGENIES ).Level() == 5 && Spell( Spell::SUMMONGENIES ).isSummon(), "Genie spell level and type" );
        check( !hero.HaveSpell( Spell::CHAINLIGHTNING ) && !hero.HaveSpell( Spell::SUMMONGENIES ) && hero.getAllSpells().isPresentSpell( Spell::SUMMONGENIE ), "Lamp grants only its unique Summon Genie spell" );
        check( fheroes2::getSummonMonsterCount( Spell::SUMMONGENIES, 7, nullptr ) == 7 && fheroes2::getSummonMonsterCount( Spell::SUMMONGENIES, 7, &hero ) == 14, "Genies summon one per Power, doubled by Book of Elements" );
        check( Spell( Spell::SUMMONGENIES ).spellPoints( &hero ) == 15, "Elemental Ring halves Genie spell mana" );
        check( !fheroes2ex::ScenarioRules::get().isSpellEnabled( Spell::SUMMONGENIE ), "Solmyr's summon has no random sources" );
        MageGuild guild; guild.initialize( Race::WZRD, true, { { 40, Spell::SUMMONGENIES } }, {} );
        check( guild.GetSpells( 5, true ).isPresentSpell( Spell::SUMMONGENIES ), "explicitly authored Genies overrides its pyramid-only generation policy" );
        Rand::PCG32 random( 9 );
        {
            Battle::Arena arena( hero.GetArmy(), foe.GetArmy(), 0, false, random );
            auto * unit = arena.getAttackingForce().at( 0 ); auto * dragon = arena.getDefendingForce().at( 0 );
            // Match the round-one order used by Arena::Turns.
            unit->NewTurn(); unit->applyArtifactBattleBonuses();
            for ( const auto mode : { Battle::SP_DRAGONSLAYER, Battle::SP_STONESKIN, Battle::SP_SHIELD } ) check( unit->GetAffectedDuration( mode ) == 10, "opening buffs start with ten rounds" );
            for ( const int spell : { Spell::ARROW, Spell::LIGHTNINGBOLT, Spell::FIREBALL } ) {
                check( dragon->GetMagicResist( spell, &hero ) == 100, "enemy dragons resist level 1 through 3 spells with Panoply" );
            }
            foe.GetBagArtifacts().PushArtifact( Artifact::PANOPLY_DRAGON_SLAYER );
            for ( const int spell : { Spell::METEORSHOWER, Spell::IMPLOSION } ) {
                check( dragon->GetMagicResist( spell, &hero ) == 0 && dragon->GetMagicResist( spell, &foe ) == 100,
                       "Panoply penetrates enemy dragons' immunity with level 4 and 5 spells" );
            }
            foe.GetBagArtifacts().RemoveArtifact( Artifact::PANOPLY_DRAGON_SLAYER );
            dragon->SetModes( Battle::SP_ANTIMAGIC );
            check( dragon->GetMagicResist( Spell::METEORSHOWER, &hero ) == 100, "Anti-Magic still protects a dragon" );
            dragon->ResetModes( Battle::SP_ANTIMAGIC );
            check( !arena.isSpellcastDisabled( &hero ) && arena.isSpellcastDisabled( &foe ), "Suppression blocks only opposing caster" );
            check( !hero.GetBagArtifacts().isArtifactBonusPresent( fheroes2::ArtifactBonusType::DISABLE_ALL_SPELL_COMBAT_CASTING ), "Suppression does not inherit global negation" );
            auto * genie = arena.summonCreatures( Spell::SUMMONGENIES, hero );
            check( genie && genie->GetID() == Monster::GENIE && genie->GetCount() == static_cast<uint32_t>( 2 * hero.GetPower() ) && genie->Modes( Battle::CAP_SUMMONELEM ), "real Genie stack creation" );
            check( !arena.summonCreatures( Spell::SUMMONEELEMENT, hero ), "one summoned creature type per battle" );
            arena.getAttackingForce().syncOriginalArmy();
            check( !hero.GetArmy().HasMonster( Monster::GENIE ), "summoned Genies never persist into adventure army" );
            for ( int round = 2; round <= 10; ++round ) {
                unit->NewTurn(); check( unit->Modes( Battle::SP_SHIELD | Battle::SP_STONESKIN | Battle::SP_DRAGONSLAYER ), "buffs last through round ten" );
            }
            unit->NewTurn(); check( !unit->Modes( Battle::SP_SHIELD | Battle::SP_STONESKIN | Battle::SP_DRAGONSLAYER ), "buffs expire at round eleven" );
            foe.GetBagArtifacts().PushArtifact( Artifact::SPHERE_SUPPRESSION );
            check( arena.isSpellcastDisabled( &hero ) && arena.isSpellcastDisabled( &foe ), "two opposing Suppression spheres block both sides" );
            foe.GetBagArtifacts().RemoveArtifact( Artifact::SPHERE_SUPPRESSION );
            hero.GetBagArtifacts().PushArtifact( Artifact::SPHERE_NEGATION );
            check( arena.isSpellcastDisabled( &hero ) && arena.isSpellcastDisabled( &foe ), "original sphere still blocks both sides" );
        }
        hero.GetBagArtifacts().RemoveArtifact( Artifact::SOLMYRS_LAMP );
        check( !hero.HaveSpell( Spell::SUMMONGENIE ), "Lamp summon disappears on transfer" );
    }

    void lampDamageAndProtections()
    {
        setup();
        BagArtifacts parts;
        for ( const int part : fheroes2::getArtifactSetComponents( Artifact::SOLMYRS_LAMP ) ) {
            if ( part != Artifact::EVERHOT_LAVA_ROCK ) {
                parts.PushArtifact( part );
            }
        }
        check( fheroes2::getArtifactSetComponents( Artifact::SOLMYRS_LAMP ).size() == 7 && parts.assembleArtifactSetIfPossible().empty(),
               "old six-piece Lamp recipe is incomplete" );
        parts.PushArtifact( Artifact::EVERHOT_LAVA_ROCK );
        check( parts.assembleArtifactSetIfPossible().size() == 1 && parts.isPresentArtifact( Artifact::SOLMYRS_LAMP ), "seven-piece Lamp requires Everhot Lava Rock" );
        Heroes hero( Heroes::SIRGALLANTH, Race::KNGT ), foe( Heroes::LORDKILBURN, Race::KNGT );
        prepareHero( hero, PlayerColor::BLUE );
        prepareHero( foe, PlayerColor::RED );
        hero.GetBagArtifacts().PushArtifact( Artifact::SOLMYRS_LAMP );
        Rand::PCG32 random( 73 );
        Battle::Arena arena( hero.GetArmy(), foe.GetArmy(), 0, false, random );
        auto * own = arena.getAttackingForce().at( 0 );
        auto * enemy = arena.getDefendingForce().at( 0 );
        for ( const int id : { Spell::FIREBALL, Spell::FIREBLAST, Spell::COLDRAY, Spell::COLDRING, Spell::LIGHTNINGBOLT, Spell::CHAINLIGHTNING, Spell::METEORSHOWER,
                               Spell::ELEMENTALSTORM, Spell::ARMAGEDDON } ) {
            const Spell spell( id );
            const uint32_t expected = spell.Damage() * 10 * 2;
            check( fheroes2::getSpellDamage( spell, 10, &hero ) == expected, "spellbook reports exactly double elemental damage" );
            check( enemy->CalculateSpellDamage( spell, 10, &hero, 0, false ) == expected, "battle damage matches spellbook including Meteor Shower" );
        }
        for ( const int id : { Spell::ARROW, Spell::DEATHRIPPLE, Spell::HOLYWORD } ) {
            check( fheroes2::getSpellDamage( id, 10, &hero ) == Spell( id ).Damage() * 10, "non-elemental damage does not gain the Lamp bonus" );
        }
        for ( const int id : { Spell::FIREBALL, Spell::COLDRAY } ) {
            check( own->CalculateSpellDamage( id, 10, &foe, 0, false ) == Spell( id ).Damage() * 10 / 2,
                   "Lamp retains Heart protections without double-damage penalties" );
        }
        Battle::TargetInfo info( enemy );
        const auto hp = enemy->GetHitPoints();
        const auto meteorDamage = fheroes2::getSpellDamage( Spell::METEORSHOWER, hero.GetPower(), &hero );
        check( enemy->ApplySpell( Spell::METEORSHOWER, &hero, info ) && hp - enemy->GetHitPoints() == meteorDamage,
               "real Meteor Shower application uses the combined elemental bonus" );
        hero.GetBagArtifacts().RemoveArtifact( Artifact::SOLMYRS_LAMP );
        check( fheroes2::getSpellDamage( Spell::METEORSHOWER, 10, &hero ) == Spell( Spell::METEORSHOWER ).Damage() * 10, "removing Lamp removes Meteor Shower bonus" );
    }

    void arsenalMoatCrossing()
    {
        for ( const int id : { Monster::PEASANT, Monster::CAVALRY } ) {
            setup();
            world.generateUninitializedMap( 20 );
            load( "version: 1\nartifacts:\n  extended_combinations: true\nunits:\n  peasant:\n    speed: 9\n" );
            world.getTile( 210 ).setIndex( 210 );
            world.getTile( 210 ).setMainObjectType( MP2::OBJ_CASTLE );
            world.addCastle( 210, Race::KNGT, PlayerColor::RED );
            auto * castle = world.getCastleEntrance( { 10, 10 } );
            check( castle != nullptr, "siege fixture castle entrance" );
            Maps::Map_Format::CastleMetadata data;
            data.customBuildings = true;
            data.builtBuildings = { BUILD_CASTLE, BUILD_MOAT };
            castle->loadFromResurrectionMap( data );
            Heroes hero( Heroes::SIRGALLANTH, Race::KNGT );
            prepareHero( hero, PlayerColor::BLUE, id );
            Army guards;
            guards.SetColor( PlayerColor::RED );
            guards.GetTroop( 0 )->Set( Monster::PEASANT, 10 );
            Rand::PCG32 random( 94 );
            Battle::Arena arena( hero.GetArmy(), guards, 210, false, random );
            check( Battle::Arena::GetCastle() != nullptr, "battle has a real castle moat" );
            // Breach the walls so movement is constrained by the moat alone.
            for ( auto & cell : *Battle::Arena::GetBoard() ) {
                cell.SetObject( 0 );
            }
            auto * unit = arena.getAttackingForce().at( 0 );
            auto * enemy = arena.getDefendingForce().at( 0 );
            enemy->SetPosition( 98 );
            unit->SetPosition( 5 );
            Battle::BattlePathfinder pathfinder;
            const auto destination = Battle::Position::GetPosition( *unit, 9 );
            check( !pathfinder.isPositionReachable( *unit, destination, true ), "ordinary walking troops must stop in the moat" );
            check( !Battle::Board::CanAttackFromCell( *unit, 7 ), "ordinary troops cannot move into the moat and attack" );
            const auto ordinaryDefense = unit->GetDefense();
            unit->SetPosition( 7 );
            check( unit->GetDefense() < ordinaryDefense, "ordinary troops lose Defense in the moat" );
            unit->SetPosition( 5 );
            hero.GetBagArtifacts().PushArtifact( Artifact::SIEGE_MASTERS_ARSENAL );
            check( unit->isIgnoringMoat() && !enemy->isIgnoringMoat(), "Arsenal protects only its own army" );
            check( pathfinder.isPositionReachable( *unit, destination, true ), "Arsenal permits crossing the moat in one move for narrow and wide troops" );
            check( Battle::Board::CanAttackFromCell( *unit, 7 ), "Arsenal permits attacking after entering the moat" );
            const auto protectedDefense = unit->GetDefense();
            unit->SetPosition( 7 );
            check( unit->GetDefense() == protectedDefense, "Arsenal prevents the moat Defense penalty" );
            unit->SetPosition( 5 );
            Battle::Command move( Battle::Command::MOVE, unit->GetUID(), 9 );
            arena.ApplyAction( move );
            check( unit->GetHeadIndex() == 9, "real movement command crosses the moat" );
            unit->SetPosition( 5 );
            hero.GetBagArtifacts().RemoveArtifact( Artifact::SIEGE_MASTERS_ARSENAL );
            check( !pathfinder.isPositionReachable( *unit, destination, true ), "pathfinding cache notices moat protection being removed" );
        }
    }

    void savedGame()
    {
        setup();
        auto * hero = world.GetHeroes( Heroes::SIRGALLANTH );
        prepareHero( *hero, PlayerColor::BLUE );
        hero->SetCenter( { 1, 1 } );
        world.getTile( hero->GetIndex() ).setHero( hero );
        world.GetKingdom( PlayerColor::BLUE ).AddHero( hero );
        hero->GetArmy().GetTroop( 1 )->Set( Monster::GHOST, 7 );
        hero->GetSecondarySkills().ToVector().clear();
        for ( int id = Artifact::BLACK_COWL; id <= Artifact::CORNUCOPIA; ++id ) {
            hero->GetBagArtifacts().PushArtifact( id );
        }
        hero->SpellBookActivate();
        Settings::Get().SetGameType( Game::TYPE_STANDARD );
        const auto path = std::filesystem::temp_directory_path()
                          / ( "fheroes2ex-artifacts-" + std::to_string( std::chrono::steady_clock::now().time_since_epoch().count() ) + ".sav" );
        struct Cleanup
        {
            std::filesystem::path path;
            ~Cleanup()
            {
                std::filesystem::remove( path );
            }
        } cleanup{ path };
        check( Game::Save( path.string(), true ), "save actual game with all combination artifacts" );
        Rules::reset();
        check( Game::Load( path.string() ) == fheroes2::GameMode::START_GAME, "load actual game with new artifact and spell IDs" );
        hero = world.GetHeroes( Heroes::SIRGALLANTH );
        check( Rules::get().extendedArtifactCombinations(), "save embeds extended recipe setting" );
        check( hero->GetLevelSkill( Skill::Secondary::NECROMANCY ) == Skill::Level::NONE
                   && hero->getEffectiveSecondarySkillLevel( Skill::Secondary::NECROMANCY ) == Skill::Level::EXPERT && Skill::GetNecromancyPercent( *hero ) == 40,
               "save restores temporary Expert Necromancy and +1 without learning the skill" );
        for ( int id = Artifact::BLACK_COWL; id <= Artifact::CORNUCOPIA; ++id ) {
            check( hero->hasArtifact( id ), "save restores assembled artifact" );
        }
        check( hero->GetBagArtifacts().getTotalArtifactEffectValue( fheroes2::ArtifactBonusType::GOLD_INCOME ) == 3000
               && hero->GetBagArtifacts().getTotalArtifactEffectValue( fheroes2::ArtifactBonusType::WOOD_INCOME ) == 2,
               "save restores combined gold and resource yields" );
        check( hero->GetArmy().AllTroopsAreUndead() && hero->GetArmy().GetCountMonsters( Monster::GHOST ) == 7, "save restores army identity without changing counts" );
        check( !hero->HaveSpell( Spell::CHAINLIGHTNING ) && !hero->HaveSpell( Spell::SUMMONGENIES ) && hero->HaveSpell( Spell::SUMMONGENIE )
                   && !hero->getMagicBookSpells().isPresentSpell( Spell::SUMMONGENIE ), "save restores the artifact's unique summon without permanent learning" );
        check( hero->GetLevelSkill( Skill::Secondary::LOGISTICS ) == Skill::Level::NONE && hero->getEffectiveSecondarySkillLevel( Skill::Secondary::LOGISTICS ) == Skill::Level::EXPERT, "save preserves learned and artifact skills separately" );
    }
}

int main()
{
    try {
        recipesAndInheritance(); incomeArtifacts(); handAndNecromancy(); cowlAfterBattle(); skillsAndMovement(); battleSetsAndLamp(); lampDamageAndProtections(); arsenalMoatCrossing(); savedGame();
        Rules::reset(); std::cout << "Combination artifact regressions passed\n"; return 0;
    }
    catch ( const std::exception & error ) { std::cerr << error.what() << '\n'; return 1; }
}
