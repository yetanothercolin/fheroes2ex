// fheroes2ex integration tests. Licensed under GPL-2.0-or-later.
#include <chrono>
#include <algorithm>
#include <vector>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

#include "army_troop.h"
#include "ai_planner.h"
#include "artifact.h"
#include "battle.h"
#include "battle_arena.h"
#include "battle_only.h"
#include "battle_army.h"
#include "battle_command.h"
#include "battle_tower.h"
#include "buildinginfo.h"
#include "castle.h"
#include "castle_building_info.h"
#include "difficulty.h"
#include "game.h"
#include "game_io.h"
#include "game_static.h"
#include "heroes.h"
#include "kingdom.h"
#include "mageguild.h"
#include "map_format_info.h"
#include "maps.h"
#include "maps_tiles.h"
#include "maps_tiles_helper.h"
#include "map_format_helper.h"
#include "monster.h"
#include "monster_info.h"
#include "payment.h"
#include "players.h"
#include "race.h"
#include "rand.h"
#include "resource.h"
#include "rules_yaml.h"
#include "ruleset_catalog.h"
#include "save_format_version.h"
#include "scenario_rules.h"
#include "serialize.h"
#include "settings.h"
#include "skill.h"
#include "spell.h"
#include "spell_info.h"
#include "world.h"
#include "world_pathfinding.h"

namespace
{
    using Rules = fheroes2ex::ScenarioRules;

    void check( const bool condition, const std::string & message )
    {
        if ( !condition ) {
            throw std::runtime_error( message );
        }
    }

    void load( const std::string & yaml )
    {
        std::string error;
        check( Rules::loadYaml( yaml, error ), "Cannot load rules: " + error );
    }

    const std::string example = R"yaml(version: 1
bans:
  spells: [dimension_door, town_portal, blind]
  skills:
    - diplomacy
    - wisdom
  buildings:
    all: [mage_guild_5]
    warlock: [dwelling_upgrade_7]
units:
  peasant:
    attack: 4
    defense: 3
    damage_min: 2
    damage_max: 4
    hit_points: 12
    speed: 5
    growth: 15
    cost:
      gold: 35
  ranger:
    shots: 16
    cost:
      gold: 0
buildings:
  all:
    mage_guild_1:
      cost:
        wood: 0
        gold: 750
  knight:
    mage_guild_1:
      cost:
        gold: 1200
)yaml";

    void overridesAndReset()
    {
        Rules::reset();
        const Monster peasant( Monster::PEASANT );
        const auto original = fheroes2::getMonsterData( Monster::PEASANT );
        const auto originalArcher = fheroes2::getMonsterData( Monster::ARCHER );
        const auto originalCost = PaymentConditions::BuyBuilding( Race::KNGT, BUILD_MAGEGUILD1 );
        load( example );
        check( peasant.GetAttack() == 4 && peasant.GetDefense() == 3, "unit attack/defense" );
        check( peasant.GetDamageMin() == 2 && peasant.GetDamageMax() == 4, "unit damage" );
        check( peasant.GetHitPoints() == 12 && peasant.GetSpeed() == 5 && peasant.GetGrown() == 15, "unit HP/speed/growth" );
        check( peasant.GetCost().gold == 35 && Monster( Monster::RANGER ).GetCost().gold == 0, "partial/zero unit cost" );
        check( Monster( Monster::RANGER ).GetShots() == 16, "unit shots" );
        check( Troop( Monster::ARCHER, 1 ).GetTotalUpgradeCost().gold == 0, "cheaper upgrade never refunds gold" );
        check( Monster( Monster::ARCHER ).GetAttack() == originalArcher.battleStats.attack, "unmodified unit" );
        check( fheroes2::getMonsterData( Monster::PEASANT ).battleStats.monsterBaseStrength > original.battleStats.monsterBaseStrength, "AI strength refreshed" );
        const auto knight = PaymentConditions::BuyBuilding( Race::KNGT, BUILD_MAGEGUILD1 );
        const auto wizard = BuildingInfo::GetCost( BUILD_MAGEGUILD1, Race::WZRD );
        check( knight.gold == 1200 && knight.wood == 0 && knight.ore == originalCost.ore, "faction building cost overlay" );
        check( wizard.gold == 750 && wizard.wood == 0, "global building cost overlay" );
        check( Castle( 0, 0, Race::KNGT ).CheckBuyBuilding( BUILD_MAGEGUILD5 ) == BuildingStatus::BUILD_DISABLE, "human/AI construction gate" );
        check( Rules::get().isBuildingBanned( Race::WRLK, DWELLING_UPGRADE7 ), "faction building ban" );
        check( !Rules::get().isBuildingBanned( Race::KNGT, DWELLING_UPGRADE7 ), "faction isolation" );
        // A construction ban must not erase map-authored buildings.
        World::Get().generateUninitializedMap( 2 );
        load( example );
        Maps::Map_Format::CastleMetadata metadata;
        metadata.customBuildings = true;
        metadata.builtBuildings = { BUILD_CASTLE, BUILD_MAGEGUILD5 };
        Castle existingCastle( 0, 0, Race::KNGT );
        existingCastle.loadFromResurrectionMap( metadata );
        check( existingCastle.isBuild( BUILD_MAGEGUILD5 ) && existingCastle.CheckBuyBuilding( BUILD_MAGEGUILD5 ) == BuildingStatus::ALREADY_BUILT,
               "existing banned building preserved" );
        World::Get().generateUninitializedMap( 2 );
        check( peasant.GetHitPoints() == original.battleStats.hp, "world reset restores base stats" );
        check( PaymentConditions::BuyBuilding( Race::KNGT, BUILD_MAGEGUILD1 ) == originalCost, "world reset restores costs" );
        check( Rules::get().bannedSpells().empty(), "world reset clears bans" );
    }

    void bansAndPersistence()
    {
        Rules::reset();
        Heroes existing( Heroes::LORDKILBURN, Race::KNGT );
        existing.SpellBookActivate();
        existing.AppendSpellToBook( Spell::BLIND, true );
        existing.LearnSkill( { Skill::Secondary::DIPLOMACY, Skill::Level::BASIC } );
        check( existing.HaveSpell( Spell::BLIND ), "test fixture knows Blind" );
        load( example );
        check( existing.HasSecondarySkill( Skill::Secondary::DIPLOMACY ), "existing skill preserved" );
        existing.LearnSkill( { Skill::Secondary::DIPLOMACY, Skill::Level::EXPERT } );
        check( existing.GetLevelSkill( Skill::Secondary::DIPLOMACY ) == Skill::Level::EXPERT, "explicit skill assignment overrides generation bans" );
        Heroes hero( Heroes::SIRGALLANTH, Race::KNGT );
        hero.SpellBookActivate();
        hero.LearnSkill( { Skill::Secondary::DIPLOMACY, Skill::Level::BASIC } );
        check( hero.HasSecondarySkill( Skill::Secondary::DIPLOMACY ), "explicit skill grant overrides bans" );
        check( hero.CanLearnSpell( Spell::BLIND ), "Wisdom eligibility is independent of generation bans" );
        hero.AppendSpellToBook( Spell::BLIND, true );
        check( hero.HaveSpell( Spell::BLIND ), "explicit spell assignment bypasses the generation ban" );
        check( existing.HaveSpell( Spell::BLIND ), "previously known spells remain available" );
        std::string reason;
        check( existing.CanCastSpell( Spell::BLIND, &reason ), "generation bans do not block an owned spell" );
        const Skill::SecSkills skills;
        for ( uint32_t seed = 0; seed < 100; ++seed ) {
            const auto choices = skills.FindSkillsForLevelUp( Race::WZRD, seed, seed + 1 );
            check( !Rules::get().isSkillBanned( choices.first.Skill() ) && !Rules::get().isSkillBanned( choices.second.Skill() ),
                   "level-up filters all unlearned banned skills, even when Wisdom would be mandatory" );
        }
        for ( const int race : { Race::KNGT, Race::BARB, Race::SORC, Race::WRLK, Race::WZRD, Race::NECR } ) {
            MageGuild guild;
            guild.initialize( race, race == Race::WZRD );
            for ( const auto & spell : guild.GetSpells( 5, race == Race::WZRD ) ) {
                check( !Rules::get().isSpellBanned( spell.GetID() ), "Mage Guild excludes banned spells" );
            }
        }
        RWStreamBuf snapshot;
        snapshot.setBigendian( true );
        fheroes2ex::saveScenarioRules( snapshot );
        load( "version: 1\nunits:\n  peasant:\n    hit_points: 30\n" );
        fheroes2ex::loadScenarioRules( snapshot );
        check( !snapshot.fail() && Rules::get().yaml() == example, "saved rule snapshot restored" );
        check( Monster( Monster::PEASANT ).GetHitPoints() == 12 && Rules::get().isSpellBanned( Spell::BLIND ), "snapshot restores stats and bans" );
        RWStreamBuf upstreamRules;
        Rules::reset();
        fheroes2ex::saveScenarioRules( upstreamRules );
        load( example );
        fheroes2ex::loadScenarioRules( upstreamRules );
        check( !upstreamRules.fail() && Rules::get().yaml().empty(), "empty snapshot resets previous rules" );
    }

    void validation()
    {
        load( example );
        const std::string invalid[] = { "version: 2",
                                        "version: 1\nunknown: 2",
                                        "version: 1\nversion: 1",
                                        "version: 1\nbans:\n  spells: [not_a_spell]",
                                        "version: 1\nbans:\n  skills: [attack]",
                                        "version: 1\nbans:\n  buildings:\n    knight: [not_a_building]",
                                        "version: 1\nunits:\n  peasant:\n    hit_points: 0",
                                        "version: 1\nunits:\n  peasant:\n    damage_min: 2",
                                        "version: 1\nunits:\n  peasant:\n    speed: 10",
                                        "version: 1\nunits:\n  peasant:\n    shots: 1",
                                        "version: 1\nunits:\n  peasant:\n    cost:\n      gold: -1",
                                        "version: 1\nunits:\n  peasant:\n    cost:\n      wood: 256",
                                        "version: 1\nunits:\n  peasant:\n    cost:\n      gold: 99999999999999999999999999",
                                        "version: 1\nunits:\n\tpeasant: 3",
                                        "version: 1\nbans:\n  spells: [blind, BLIND]",
                                        "version: 1\nbans:\n  spells: [blind",
                                        "version: 1\nbans:\n  spells:\n    -",
                                        "version: 1\n---\nversion: 1",
                                        "version: 1\nunits: &units",
                                        "version: 1\nunits:\n  peasant:\n    hit_points: 2\n   cost: 1" };
        for ( const auto & yaml : invalid ) {
            std::string error;
            check( !Rules::loadYaml( yaml, error ) && !error.empty(), "invalid YAML accepted: " + yaml );
            check( Rules::get().yaml() == example && Monster( Monster::PEASANT ).GetHitPoints() == 12, "invalid file partially applied" );
        }
        load( "---\nversion: 1 # comment\nbans:\n  spells: ['Dimension Door', \"Town Portal\",]\n...\n" );
        check( Rules::get().isSpellBanned( Spell::DIMENSIONDOOR ) && Rules::get().isSpellBanned( Spell::TOWNPORTAL ), "quoted identifiers/comments/document markers" );
        const auto quoted = fheroes2ex::parseRulesYaml( "'it''s': \"a#b\"\n" );
        check( quoted.asMap().at( "it's" ).asScalar() == "a#b", "quoted scalar escapes" );
        std::string error;
        check( !Rules::loadYaml( std::string( 65537, 'a' ), error ), "oversized file accepted" );
    }

    void sidecars()
    {
        const auto folder
            = std::filesystem::temp_directory_path() / ( "fheroes2ex-rules-" + std::to_string( std::chrono::steady_clock::now().time_since_epoch().count() ) );
        std::filesystem::create_directory( folder );
        struct Cleanup
        {
            std::filesystem::path path;
            ~Cleanup()
            {
                std::filesystem::remove_all( path );
            }
        } cleanup{ folder };
        const auto map = folder / "A Scenario.fh2m";
        const auto yaml = folder / "A Scenario.yaml";
        const auto yml = folder / "A Scenario.yml";
        std::string error;
        {
            std::ofstream file( yaml );
            file << example;
        }
        check( Rules::loadForMap( map.string(), error ) && Rules::get().isSpellBanned( Spell::BLIND ), "sidecar found by map basename" );
        std::filesystem::rename( yaml, yml );
        check( Rules::loadForMap( map.string(), error ), ".yml sidecar" );
        {
            std::ofstream file( yaml );
            file << example;
        }
        check( !Rules::loadForMap( map.string(), error ), "ambiguous sidecars accepted" );
        std::filesystem::remove( yml );
        {
            std::ofstream file( yaml );
            file << "version: 2";
        }
        check( !Rules::loadForMap( map.string(), error ) && error.find( "A Scenario.yaml" ) != std::string::npos, "invalid sidecar lacks filename diagnostic" );
        {
            std::ofstream file( yaml );
        }
        check( !Rules::loadForMap( map.string(), error ), "empty sidecar accepted" );
        std::filesystem::remove( yaml );
        check( Rules::loadForMap( map.string(), error ) && Rules::get().yaml().empty(), "missing sidecar restores defaults" );

        // Exercise the actual compressed game save/load path, not only the rules serializer.
        World::Get().generateBattleOnlyMap( Maps::Ground::GRASS );
        Settings::Get().SetGameType( Game::TYPE_STANDARD );
        load( example );
        const auto save = folder / "scenario.sav";
        check( Game::Save( save.string(), true ), "game save failed" );
        load( "version: 1\nunits:\n  peasant:\n    hit_points: 40\n" );
        check( Game::Load( save.string() ) == fheroes2::GameMode::START_GAME, "game load failed" );
        check( Rules::get().yaml() == example && Monster( Monster::PEASANT ).GetHitPoints() == 12, "game load did not restore embedded rules" );
    }

    void shippedExample()
    {
        std::ifstream input( std::string( FHEROES2EX_SOURCE_DIR ) + "/examples/balance-example.yaml" );
        check( bool( input ), "Cannot open shipped example" );
        load( std::string( std::istreambuf_iterator<char>( input ), std::istreambuf_iterator<char>() ) );
        check( Monster( Monster::PEASANT ).GetHitPoints() == 3, "shipped example unit override" );
        check( Rules::get().isSpellBanned( Spell::DIMENSIONDOOR ), "shipped example spell ban" );
    }


    std::string readSource( const std::string & name )
    {
        return fheroes2ex::resolveRulesYamlFile( std::string( FHEROES2EX_SOURCE_DIR ) + "/" + name );
    }

    void balancePreset()
    {
        const std::string preset = readSource( "rulesets/exCasters.yaml" );
        load( preset );
        struct Expected { int id; uint32_t attack, defense, low, high, hp, speed, growth, gold; };
        const Expected expected[] = {
            { Monster::PEASANT, 1, 3, 1, 2, 3, 3, 10, 35 }, { Monster::PIKEMAN, 5, 10, 3, 4, 15, 4, 5, 200 },
            { Monster::VETERAN_PIKEMAN, 5, 10, 3, 4, 20, 5, 5, 250 }, { Monster::SWORDSMAN, 7, 9, 4, 6, 25, 5, 4, 250 },
            { Monster::MASTER_SWORDSMAN, 7, 9, 4, 6, 30, 5, 4, 300 }, { Monster::CAVALRY, 10, 9, 5, 10, 50, 6, 3, 400 },
            { Monster::CHAMPION, 10, 9, 6, 12, 75, 7, 3, 750 },
            { Monster::PALADIN, 11, 12, 30, 30, 50, 5, 2, 600 },
            { Monster::CRUSADER, 12, 12, 35, 35, 100, 6, 2, 1500 }, { Monster::GOBLIN, 3, 1, 1, 2, 3, 5, 10, 40 },
            { Monster::TROLL, 10, 6, 5, 7, 40, 4, 3, 600 }, { Monster::WAR_TROLL, 10, 6, 7, 9, 50, 5, 3, 700 },
            { Monster::CYCLOPS, 14, 8, 15, 30, 150, 6, 2, 1500 }, { Monster::UNICORN, 11, 9, 7, 14, 60, 5, 2, 500 },
            { Monster::PHOENIX, 12, 10, 20, 40, 125, 7, 1, 1500 }, { Monster::HYDRA, 8, 9, 6, 12, 100, 3, 2, 800 },
            { Monster::ARCHMAGE, 12, 8, 7, 9, 40, 6, 2, 700 },
            { Monster::TITAN, 15, 15, 20, 30, 250, 6, 1, 5000 }, { Monster::ZOMBIE, 1, 6, 1, 2, 15, 2, 6, 150 },
            { Monster::MUTANT_ZOMBIE, 2, 6, 2, 3, 20, 4, 6, 200 }, { Monster::MUMMY, 6, 6, 4, 6, 25, 4, 4, 250 },
            { Monster::ROYAL_MUMMY, 6, 6, 4, 6, 30, 5, 4, 300 }, { Monster::VAMPIRE_LORD, 8, 6, 5, 7, 40, 5, 3, 600 },
            { Monster::LICH, 7, 12, 8, 10, 30, 5, 2, 600 },
            { Monster::POWER_LICH, 7, 13, 8, 10, 40, 6, 2, 700 },
            { Monster::BONE_DRAGON, 12, 10, 20, 60, 150, 5, 1, 2000 }
        };
        for ( const auto & e : expected ) {
            const Monster monster( e.id );
            check( monster.GetAttack() == e.attack && monster.GetDefense() == e.defense && monster.GetDamageMin() == e.low
                   && monster.GetDamageMax() == e.high && monster.GetHitPoints() == e.hp && monster.GetSpeed() == e.speed
                   && monster.GetGrown() == e.growth && monster.GetCost().gold == static_cast<int32_t>( e.gold ), "preset stats: " + std::string( monster.GetName() ) );
        }
        const Monster hydra( Monster::HYDRA );
        check( hydra.isDragons() && hydra.isAbilityPresent( fheroes2::MonsterAbilityType::UNSTOPPABLE ), "Hydras are Unstoppable Dragons" );
        check( Monster( Monster::CRUSADER ).GetCost().crystal == 1 && Monster( Monster::CYCLOPS ).GetCost().crystal == 1, "crystal recruitment costs" );
        check( Monster( Monster::RED_DRAGON ).GetCost().sulfur == 2, "Red Dragon sulfur" );
        const auto requirement = []( int race, BuildingType building ) { return fheroes2::getBuildingRequirement( race, building ); };
        check( requirement( Race::KNGT, DWELLING_MONSTER3 ) == DWELLING_MONSTER1 && requirement( Race::KNGT, DWELLING_MONSTER4 ) == ( DWELLING_MONSTER1 | DWELLING_MONSTER3 ), "Knight early access" );
        check( requirement( Race::KNGT, DWELLING_UPGRADE2 ) == ( DWELLING_MONSTER2 | DWELLING_MONSTER3 ), "Ranger access" );
        check( requirement( Race::BARB, DWELLING_UPGRADE2 ) == ( DWELLING_MONSTER2 | DWELLING_MONSTER4 ), "Orc Chief access" );
        check( requirement( Race::BARB, DWELLING_MONSTER6 ) == ( DWELLING_MONSTER3 | DWELLING_MONSTER4 | BUILD_SPEC ), "Cyclops access" );
        check( requirement( Race::KNGT, DWELLING_UPGRADE6 ) == ( DWELLING_MONSTER6 | BUILD_MAGEGUILD2 ), "Upgraded Cathedral requires Mage Guild II" );
        const Funds mansionUpgrade = PaymentConditions::BuyBuilding( Race::NECR, DWELLING_UPGRADE4 );
        check( mansionUpgrade.gold == 4000 && mansionUpgrade.wood == 5 && mansionUpgrade.crystal == 5 && mansionUpgrade.gems == 5, "Upgraded Mansion rare resource costs" );
        check( PaymentConditions::BuyBuilding( Race::KNGT, DWELLING_MONSTER6 ).crystal == 10
               && PaymentConditions::BuyBuilding( Race::KNGT, DWELLING_UPGRADE6 ).crystal == 20, "Cathedral crystal split" );
        const auto upgradedCathedral = PaymentConditions::BuyBuilding( Race::KNGT, DWELLING_UPGRADE6 );
        check( upgradedCathedral.gold == 10000 && upgradedCathedral.wood == 10, "Upgraded Cathedral gold and wood costs" );
        const auto pyramid = PaymentConditions::BuyBuilding( Race::BARB, DWELLING_MONSTER6 );
        check( pyramid.gold == 8000 && pyramid.ore == 20 && pyramid.crystal == 20, "Pyramid construction costs" );
        check( PaymentConditions::BuyBuilding( Race::BARB, DWELLING_MONSTER4 ).ore == 5
               && PaymentConditions::BuyBuilding( Race::BARB, DWELLING_UPGRADE4 ).ore == 10, "Adobe ore split" );
        check( PaymentConditions::BuyBuilding( Race::BARB, DWELLING_MONSTER5 ).gold == 3000
               && PaymentConditions::BuyBuilding( Race::NECR, DWELLING_MONSTER5 ).gold == 3000, "tier five construction costs" );
        check( Rules::get().isBuildingBanned( Race::WRLK, DWELLING_UPGRADE7 ), "Black Tower banned" );
        check( Rules::get().isSkillBanned( Skill::Secondary::DIPLOMACY ) && !Rules::get().isSkillBanned( Skill::Secondary::NECROMANCY ), "only Diplomacy banned" );
        for ( int id : { Spell::HAUNT } ) check( !Rules::get().isSpellBanned( id ) && Rules::get().isSpellAllowed( id, Spell::Source::Artifact ) && Rules::get().isSpellLearningBanned( id ), "preset artifact-only restriction" );
        for ( int id : { Spell::VIEWMINES, Spell::VIEWRESOURCES, Spell::VIEWARTIFACTS, Spell::VISIONS, Spell::IDENTIFYHERO, Spell::VIEWHEROES,
                        Spell::VIEWTOWNS, Spell::VIEWALL } ) check( Rules::get().isSpellBanned( id ), "replaced information spells are hard-banned" );
        check( !Rules::get().isSpellBanned( Spell::SUMMONEELEMENT ) && !Rules::get().isSpellBanned( Spell::SETEGUARDIAN ), "Earth spells retained" );
        for ( int id : { Spell::CURE, Spell::MASSCURE } ) check( Spell( id ).Restore() == 10, "healing doubled" );
        for ( int id : { Spell::HOLYWORD, Spell::DEATHWAVE, Spell::COLDRING } ) check( Spell( id ).Damage() == 15 && Spell( id ).spellPoints() == 9, "level three spell tuning" );
        check( Spell( Spell::FIREBALL ).Damage() == 20 && Spell( Spell::FIREBALL ).spellPoints() == 12, "Fireball tuning" );
        check( Spell( Spell::FIREBLAST ).Damage() == 25 && Spell( Spell::HOLYSHOUT ).Damage() == 25 && Spell( Spell::METEORSHOWER ).Damage() == 30
               && Spell( Spell::DEATHRIPPLE ).Damage() == 10 && Spell( Spell::EARTHQUAKE ).spellPoints() == 10, "remaining spell tuning" );
        Heroes hero( Heroes::LORDKILBURN, Race::KNGT );
        check( fheroes2::getHypnotizeMonsterHPPoints( Spell::HYPNOTIZE, 10, &hero ) == 600, "Hypnotize cap" );
        hero.GetBagArtifacts().PushArtifact( Artifact::GOLD_WATCH );
        check( fheroes2::getHypnotizeMonsterHPPoints( Spell::HYPNOTIZE, 10, &hero ) == 1200, "Gold Watch cap" );
        MageGuild guild;
        guild.initialize( Race::WZRD, true, { { 40, Spell::TOWNPORTAL } }, {} );
        check( guild.GetSpells( 5, true ).isPresentSpell( Spell::TOWNPORTAL ), "explicit guild assignment overrides the random spell restriction" );

        const std::string invalid[] = {
            "version: 1\nunits:\n  paladin:\n    magic_resistance: 101",
            "version: 1\nunits:\n  peasant:\n    on_hit_spell_chance: 40",
            "version: 1\nunits:\n  cyclops:\n    on_hit_spell_bypass_mind_immunity: 1",
            "version: 1\nunits:\n  rogue:\n    adventure_skill_bonus:\n      wisdom: 1",
            "version: 1\nunits:\n  zombie:\n    wasting:\n      chance: 20",
            "version: 1\nspell_overrides:\n  slow:\n    power_multiplier: 5",
            "version: 1\nspell_overrides:\n  cure:\n    max_casts_per_turn: 3",
            "version: 1\nspell_overrides:\n  cure:\n    max_casts_per_turn_by_map_size:\n      small: 3",
            "version: 1\nspell_overrides:\n  dimension_door:\n    max_casts_per_turn_by_map_size:\n      tiny: 3",
            "version: 1\nspell_overrides:\n  dimension_door:\n    max_casts_per_turn_by_map_size:\n      xl: 256",
            "version: 1\nbans:\n  spells: [townportal]\nspells:\n  townportal:\n    artifact_only: true",
            "version: 1\nbuildings:\n  knight:\n    dwellingmonster1:\n      requires: [dwellingmonster3]",
            "version: 1\nbuildings:\n  knight:\n    well:\n      requires: [well]"
        };
        for ( const std::string & yaml : invalid ) {
            std::string error;
            check( !Rules::loadYaml( yaml, error ) && !error.empty(), "invalid extension accepted: " + yaml );
            check( Rules::get().yaml() == preset, "invalid extension altered active rules" );
        }
        Rules::reset();
        check( Spell( Spell::CURE ).Restore() == 5 && Spell( Spell::HYPNOTIZE ).ExtraValue() == 25, "spell defaults restored" );
        check( requirement( Race::KNGT, DWELLING_MONSTER3 ) == ( DWELLING_MONSTER1 | BUILD_WELL ), "prerequisites restored" );
    }

    void artifactAccessAndAdventureBonuses()
    {
        Rules::reset();
        Heroes hero( Heroes::LORDKILBURN, Race::KNGT );
        hero.SpellBookActivate();
        hero.AppendSpellToBook( Spell::TOWNPORTAL, true );
        load( readSource( "rulesets/exCasters.yaml" ) );
        check( hero.HaveSpell( Spell::TOWNPORTAL ), "owned Town Portal survives its generation restriction" );
        check( hero.getAllSpells().isPresentSpell( Spell::TOWNPORTAL ), "spell list includes the owned spell" );
        hero.removeSpellFromBook( Spell::TOWNPORTAL );
        Artifact scroll( Artifact::SPELL_SCROLL );
        scroll.SetSpell( Spell::TOWNPORTAL );
        hero.GetBagArtifacts().PushArtifact( scroll );
        check( hero.HaveSpell( Spell::TOWNPORTAL ) && !hero.HaveSpell( Spell::TOWNPORTAL, true ), "scroll grants restricted spell" );
        hero.GetBagArtifacts().RemoveArtifact( scroll );
        check( !hero.HaveSpell( Spell::TOWNPORTAL ), "removing scroll revokes spell" );
        hero.GetBagArtifacts().PushArtifact( Artifact::BATTLE_GARB );
        check( hero.HaveSpell( Spell::TOWNPORTAL ), "Battle Garb grants Town Portal" );
        hero.GetBagArtifacts().RemoveArtifact( Artifact::BATTLE_GARB );
        check( !hero.HaveSpell( Spell::TOWNPORTAL ), "removing Battle Garb revokes spell" );
        hero.GetArmy().Reset();
        const int learnedPathfinding = hero.GetLevelSkill( Skill::Secondary::PATHFINDING );
        hero.GetArmy().GetTroop( 0 )->Set( Monster::NOMAD, 1 );
        check( hero.getEffectiveSecondarySkillLevel( Skill::Secondary::PATHFINDING ) == learnedPathfinding + 1, "Nomad bonus" );
        hero.GetArmy().GetTroop( 1 )->Set( Monster::NOMAD, 100 );
        check( hero.getEffectiveSecondarySkillLevel( Skill::Secondary::PATHFINDING ) == learnedPathfinding + 1, "split Nomads do not stack" );
        hero.LearnSkill( { Skill::Secondary::PATHFINDING, Skill::Level::ADVANCED } );
        check( hero.getEffectiveSecondarySkillLevel( Skill::Secondary::PATHFINDING ) == Skill::Level::EXPERT, "Nomad reaches Expert" );
        hero.LearnSkill( { Skill::Secondary::PATHFINDING, Skill::Level::EXPERT } );
        check( hero.GetLevelSkill( Skill::Secondary::PATHFINDING ) == Skill::Level::EXPERT
               && hero.getEffectiveSecondarySkillLevel( Skill::Secondary::PATHFINDING ) == Skill::Level::EXPERT, "effective bonus does not interfere with learning or exceed Expert" );
        const int scouting = hero.GetScoutingDistance();
        hero.GetArmy().GetTroop( 2 )->Set( Monster::ROGUE, 1 );
        check( hero.GetScoutingDistance() == scouting + 1 && hero.GetLevelSkill( Skill::Secondary::SCOUTING ) == Skill::Level::NONE, "Rogue sight without learned skill" );
        hero.GetArmy().GetTroop( 2 )->Reset();
        check( hero.GetScoutingDistance() == scouting, "Rogue bonus revoked" );

        hero.AppendSpellToBook( Spell::DIMENSIONDOOR, true );
        hero.SetSpellPoints( 100 );
        for ( uint32_t cast = 0; cast < 3; ++cast ) {
            check( hero.getDimensionDoorUses() == cast, "Dimension Door usage before cast" );
            hero.SpellCasted( Spell::DIMENSIONDOOR );
        }
        std::string reason;
        check( !hero.CanCastSpell( Spell::DIMENSIONDOOR, &reason ) && reason == "This hero has used all casts of this spell for today.", "fourth cast refused" );
        Game::SetVersionOfCurrentSaveFile( CURRENT_FORMAT_VERSION );
        RWStreamBuf saved;
        saved << hero;
        hero.setDimensionDoorUsage( 0 );
        saved >> hero;
        check( !saved.fail() && hero.getDimensionDoorUses() == 3, "hero save/load retains casting counter" );
        Game::SetVersionOfCurrentSaveFile( CURRENT_FORMAT_VERSION );
        hero.setDimensionDoorUsage( 3 );
        hero.ActionNewDay();
        check( hero.getDimensionDoorUses() == 0, "next day resets casting counter" );
    }

    void battleBalance()
    {
        World::Get().generateBattleOnlyMap( Maps::Ground::GRASS );
        load( readSource( "rulesets/exCasters.yaml" ) );
        Army attackers, defenders;
        attackers.GetTroop( 0 )->Set( Monster::GHOST, 10 );
        attackers.GetTroop( 1 )->Set( Monster::GHOST, 10 );
        defenders.GetTroop( 0 )->Set( Monster::PEASANT, 100 );
        Rand::PCG32 random( 42 );
        Battle::Arena arena( attackers, defenders, 0, false, random );
        auto & force = arena.getAttackingForce();
        auto * ghost = force.at( 0 );
        auto * other = force.at( 1 );
        auto * peasants = arena.getDefendingForce().at( 0 );
        uint32_t killed = 0;
        peasants->ApplyDamage( *ghost, 90, killed, nullptr );
        check( killed == 30 && ghost->GetCount() == 40, "Ghost combat growth unchanged" );
        other->ApplyDamage( *peasants, 200, killed, nullptr );
        force.syncOriginalArmy();
        check( attackers.getTotalCount() == 20 && attackers.GetTroop( 0 )->GetCount() == 20, "Ghost cap applies across army and can replace losses" );
        ghost->ApplyDamage( *peasants, 720, killed, nullptr );
        force.syncOriginalArmy();
        check( attackers.getTotalCount() == 4, "Ghost settlement preserves remaining losses" );
        check( peasants->applyWasting( 1, 1 ), "Wasting applies to surviving stack" );
        check( peasants->GetAttack() == 1 && peasants->GetDefense() == 2, "Wasting effective stat floor" );
        peasants->removeAffection( Battle::IS_MAGIC );
        check( peasants->GetDefense() == 2, "Dispel cannot remove Wasting" );
        check( peasants->applyWasting( 2, 2 ) && peasants->GetDefense() == 1, "Wasting stacks with floor" );
        Battle::TargetInfo target( peasants );
        peasants->ApplyDamage( *ghost, 1, killed, nullptr );
        check( peasants->ApplySpell( Spell::CURE, nullptr, target ), "Cure applied to damaged stack" );
        check( peasants->GetDefense() == 1, "Cure cannot remove Wasting" );
        peasants->ApplySpell( Spell::ANTIMAGIC, nullptr, target );
        check( !peasants->applyWasting( 1, 1 ), "Anti-Magic blocks Wasting" );
    }

    void battleImmunitiesAndShield()
    {
        World::Get().generateBattleOnlyMap( Maps::Ground::GRASS );
        load( readSource( "rulesets/exCasters.yaml" ) );
        Army attackers, defenders;
        attackers.GetTroop( 0 )->Set( Monster::CRUSADER, 10 );
        attackers.GetTroop( 1 )->Set( Monster::PALADIN, 10 );
        attackers.GetTroop( 2 )->Set( Monster::CYCLOPS, 10 );
        defenders.GetTroop( 0 )->Set( Monster::BLACK_DRAGON, 10 );
        defenders.GetTroop( 1 )->Set( Monster::BONE_DRAGON, 10 );
        Rand::PCG32 random( 77 );
        Battle::Arena arena( attackers, defenders, 0, false, random );
        auto * crusader = arena.getAttackingForce().at( 0 );
        auto * paladin = arena.getAttackingForce().at( 1 );
        auto * cyclops = arena.getAttackingForce().at( 2 );
        auto * dragon = arena.getDefendingForce().at( 0 );
        auto * bone = arena.getDefendingForce().at( 1 );
        check( crusader->GetMagicResist( Spell::BLIND, nullptr ) == 100 && crusader->GetMagicResist( Spell::CURSE, nullptr ) == 100, "Crusader immunities preserved" );
        check( !paladin->AllowApplySpell( Spell::CURSE, nullptr ) && !paladin->AllowApplySpell( Spell::MASSCURSE, nullptr ), "Paladins reject Curse and Mass Curse" );
        check( crusader->GetMagicResist( Spell::PARALYZE, nullptr ) == 20 && paladin->GetMagicResist( Spell::BLIND, nullptr ) == 20, "Paladin line partial resistance" );
        check( cyclops->GetMagicResist( Spell::SLOW, nullptr ) == 100 && cyclops->GetMagicResist( Spell::BLIND, nullptr ) == 100
                   && cyclops->GetMagicResist( Spell::MASSSLOW, nullptr ) == 0, "Unstoppable blocks low-level disables but not Mass Slow" );
        check( !dragon->applyWasting( 2, 2 ) && bone->applyWasting( 2, 2 ) && paladin->applyWasting( 1, 1 ), "Wasting blocks full resistance, allows undead and partial resistance" );
        // Bone Dragon defense is 8 after Wasting. Allow the engine's final floating-point truncation by one point.
        check( crusader->CalculateMinDamage( *dragon ) == 630, "Crusader double damage to dragons" );
        const auto boneDamage = crusader->CalculateMinDamage( *bone );
        check( boneDamage >= 979 && boneDamage <= 980, "Bone Dragon matches both traits but damage doubles only once" );
        Castle castle( 0, 0, Race::KNGT );
        Battle::Tower tower( castle, Battle::TowerType::TWR_CENTER, 99 );
        const uint32_t normal = tower.CalculateMaxDamage( *paladin );
        Battle::TargetInfo target( paladin );
        paladin->ApplySpell( Spell::SHIELD, nullptr, target );
        check( tower.CalculateMaxDamage( *paladin ) == std::max<uint32_t>( normal / 2, 1 ), "Shield protects against central ballista" );
        paladin->removeAffection( Battle::IS_MAGIC );
        paladin->ApplySpell( Spell::MASSSHIELD, nullptr, target );
        check( tower.CalculateMaxDamage( *paladin ) == std::max<uint32_t>( normal / 2, 1 ), "Mass Shield protects against central ballista" );
    }


    void wastingStrikeAndRetaliation()
    {
        World::Get().generateBattleOnlyMap( Maps::Ground::GRASS );
        load( "version: 1\nunits:\n  mutant_zombie:\n    attack: 2\n    defense: 6\n    damage_min: 2\n    damage_max: 2\n    wasting:\n      chance: 100\n      attack_reduction: 1\n      defense_reduction: 1\n" );
        Army attackers, defenders;
        attackers.SetColor( PlayerColor::BLUE );
        defenders.SetColor( PlayerColor::RED );
        attackers.GetTroop( 0 )->Set( Monster::MUTANT_ZOMBIE, 100 );
        defenders.GetTroop( 0 )->Set( Monster::MUTANT_ZOMBIE, 100 );
        Rand::PCG32 random( 99 );
        Battle::Arena arena( attackers, defenders, 0, false, random );
        auto * attacker = arena.getAttackingForce().at( 0 );
        auto * defender = arena.getDefendingForce().at( 0 );
        attacker->SetPosition( 0 );
        defender->SetPosition( 1 );
        Battle::Command command( Battle::Command::ATTACK, attacker->GetUID(), defender->GetUID(), -1, 1, -1 );
        arena.ApplyAction( command );
        check( defender->GetAttack() == 1 && defender->GetDefense() == 5, "initiated strike triggers Wasting" );
        check( attacker->GetAttack() == 1 && attacker->GetDefense() == 5, "retaliation triggers Wasting" );
        check( attacker->GetHitPoints() == 1862, "Wasting weakens retaliation immediately after the first strike" );
    }

    void commandedGhostSettlement()
    {
        World::Get().generateBattleOnlyMap( Maps::Ground::GRASS );
        load( readSource( "rulesets/exCasters.yaml" ) );
        Heroes hero( Heroes::LORDKILBURN, Race::KNGT );
        hero.GetArmy().Reset();
        hero.GetArmy().GetTroop( 0 )->Set( Monster::GHOST, 10 );
        Army defenders;
        defenders.GetTroop( 0 )->Set( Monster::PEASANT, 100 );
        Rand::PCG32 random( 55 );
        Battle::Arena arena( hero.GetArmy(), defenders, 0, false, random );
        auto * ghost = arena.getAttackingForce().at( 0 );
        auto * peasants = arena.getDefendingForce().at( 0 );
        uint32_t killed = 0;
        peasants->ApplyDamage( *ghost, 90, killed, nullptr );
        arena.getAttackingForce().syncOriginalArmy();
        check( ghost->GetCount() == 40 && hero.GetArmy().getTotalCount() == 10, "hero's Ghost growth stays temporary" );
        ghost->applyWasting( 1, 1 );
        Battle::Unit fresh( *hero.GetArmy().GetTroop( 0 ), {}, false, 999 );
        fresh.SetArmy( hero.GetArmy() );
        check( fresh.GetAttack() == static_cast<const ArmyTroop *>( hero.GetArmy().GetTroop( 0 ) )->GetAttack(), "Wasting does not persist into another battle" );
    }


    void activeAdventureBonuses()
    {
        World::Get().generateUninitializedMap( 20 );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const PlayerColor color : PlayerColorsVector( Color::allPlayerColors() ) ) Players::Get( color )->SetControl( CONTROL_AI );
        for ( size_t index = 0; index < world.getSize(); ++index ) world.getTile( static_cast<int32_t>( index ) ).setIndex( static_cast<int32_t>( index ) );
        world.setUniformTerrain( Maps::Ground::DESERT );
        world.resetPathfinder();
        load( readSource( "rulesets/exCasters.yaml" ) );
        Heroes * hero = world.GetHeroes( Heroes::SIRGALLANTH );
        hero->SetColor( PlayerColor::BLUE );
        hero->SetCenter( { 10, 10 } );
        world.getTile( hero->GetIndex() ).setHero( hero );
        world.GetKingdom( PlayerColor::BLUE ).AddHero( hero );
        hero->GetArmy().Reset();
        hero->GetArmy().GetTroop( 0 )->Set( Monster::PEASANT, 1 );
        hero->ActionNewDay();
        hero->Scout( hero->GetIndex() );
        const int fogIndex = Maps::GetIndexFromAbsPoint( { 15, 10 } );
        check( world.getTile( fogIndex ).isFog( PlayerColor::BLUE ), "fixture has fog outside base sight" );
        Troop recruitedRogue( Monster::ROGUE, 1 );
        Army::SwapTroops( *hero->GetArmy().GetTroop( 2 ), recruitedRogue );
        check( !world.getTile( fogIndex ).isFog( PlayerColor::BLUE ), "joining Rogues immediately clears additional fog" );
        const int expanded = hero->GetScoutingDistance();
        hero->GetArmy().GetTroop( 2 )->Reset();
        check( hero->GetScoutingDistance() == expanded - 1 && !world.getTile( fogIndex ).isFog( PlayerColor::BLUE ), "removing Rogues preserves explored terrain" );

        const int destination = hero->GetIndex() + 1;
        hero->calculatePath( destination );
        check( hero->GetPath().GetFrontPenalty() == 200, "base desert route cost" );
        PlayerWorldPathfinder playerPathfinder;
        playerPathfinder.reset();
        playerPathfinder.reEvaluateIfNeeded( *hero );
        check( playerPathfinder.getDistance( destination ) == 200, "base cached player cost" );
        const auto dailyMovement = hero->GetMaxMovePoints();
        hero->GetArmy().GetTroop( 1 )->Set( Monster::NOMAD, 1 );
        check( hero->GetMaxMovePoints() == dailyMovement && hero->GetPath().GetFrontPenalty() == 175, "Nomads refresh selected route without changing slowest unit" );
        playerPathfinder.reEvaluateIfNeeded( *hero );
        check( playerPathfinder.getDistance( destination ) == 175, "Nomads invalidate player route cache" );
        AIWorldPathfinder aiPathfinder;
        aiPathfinder.reset();
        aiPathfinder.reEvaluateIfNeeded( *hero );
        check( aiPathfinder.getDistance( destination ) == 175, "AI uses effective Pathfinding" );
        Troop transferredNomad;
        Army::SwapTroops( *hero->GetArmy().GetTroop( 1 ), transferredNomad );
        check( hero->GetPath().GetFrontPenalty() == 200, "removing last Nomad refreshes selected route" );
        playerPathfinder.reEvaluateIfNeeded( *hero );
        check( playerPathfinder.getDistance( destination ) == 200, "removing Nomads invalidates cached cost" );

        hero->SpellBookActivate();
        hero->AppendSpellToBook( Spell::DIMENSIONDOOR, true );
        hero->SetSpellPoints( 100 );
        check( hero->CanCastSpell( Spell::DIMENSIONDOOR ), "first Dimension Door available" );
        for ( int cast = 0; cast < 3; ++cast ) {
            check( hero->CanCastSpell( Spell::DIMENSIONDOOR ), "first three Dimension Doors available" );
            hero->SpellCasted( Spell::DIMENSIONDOOR );
        }
        check( !hero->CanCastSpell( Spell::DIMENSIONDOOR ), "fourth Dimension Door unavailable despite mana" );
        aiPathfinder.reEvaluateIfNeeded( *hero );
        check( aiPathfinder.buildDimensionDoorPath( fogIndex ).empty(), "AI cannot plan a fourth cast" );
        hero->ActionNewDay();
        check( hero->CanCastSpell( Spell::DIMENSIONDOOR ), "Dimension Door available on next turn" );

        const auto saveFolder = std::filesystem::temp_directory_path() / ( "fheroes2ex-balance-counter-" + std::to_string( std::chrono::steady_clock::now().time_since_epoch().count() ) );
        std::filesystem::create_directories( saveFolder );
        struct Cleanup { std::filesystem::path path; ~Cleanup() { std::filesystem::remove_all( path ); } } cleanup{ saveFolder };
        hero->setDimensionDoorUsage( 3 );
        Settings::Get().SetGameType( Game::TYPE_STANDARD );
        const auto save = saveFolder / "counter.sav";
        check( Game::Save( save.string(), true ), "balance game save" );
        hero->setDimensionDoorUsage( 0 );
        check( Game::Load( save.string() ) == fheroes2::GameMode::START_GAME, "balance game load" );
        hero = world.GetHeroes( Heroes::SIRGALLANTH );
        check( hero->getDimensionDoorUses() == 3 && !hero->CanCastSpell( Spell::DIMENSIONDOOR ), "compressed save/load preserves cap" );
        check( Spell( Spell::HYPNOTIZE ).ExtraValue() == 60 && Rules::get().isSpellAllowed( Spell::TOWNPORTAL, Spell::Source::Artifact ), "compressed save restores extended rules" );
    }


    void rulesetSelection()
    {
        const auto folder = std::filesystem::temp_directory_path() / ( "fheroes2ex-rulesets-" + std::to_string( std::chrono::steady_clock::now().time_since_epoch().count() ) );
        std::filesystem::create_directories( folder / "bundled" );
        std::filesystem::create_directories( folder / "user" );
        struct Cleanup { std::filesystem::path path; ~Cleanup() { std::filesystem::remove_all( path ); } } cleanup{ folder };
        const auto write = []( const std::filesystem::path & path, const std::string & text ) { std::ofstream( path ) << text; };
        write( folder / "bundled" / "balance.yaml", "version: 1\n" );
        write( folder / "bundled" / "other.YML", "version: 1\n" );
        write( folder / "user" / "balance.yaml", "version: 1\nunits:\n  peasant:\n    hit_points: 7\n" );
        write( folder / "user" / "balance.yml", "version: 1\n" );
        write( folder / "user" / "notes.txt", "not a ruleset" );
        write( folder / "user" / "invalid.yaml", "version: 2\n" );
        const auto catalog = fheroes2ex::discoverRulesets( { ( folder / "missing" ).string(), ( folder / "bundled" ).string(), ( folder / "user" ).string() } );
        check( catalog.size() == 5 && catalog.front().id == "original", "ruleset discovery filters extensions, deduplicates filenames and includes Original" );
        const auto balance = std::find_if( catalog.begin(), catalog.end(), []( const auto & entry ) { return entry.id == "balance.yaml"; } );
        check( balance != catalog.end() && balance->path == ( folder / "user" / "balance.yaml" ).string(), "user rulesets override bundled files" );
        check( balance->name.find( "balance.yaml" ) != std::string::npos, "same-stem extensions have distinct display names" );
        check( catalog.back().id == "other.YML", "uppercase extensions and sorted labels" );
        const auto map = folder / "TEST.MP2";
        check( fheroes2ex::prescribedRuleset( map.string(), "balance.yaml", catalog ) == "balance.yaml", "global default used without scenario rules" );
        check( fheroes2ex::prescribedRuleset( map.string(), "deleted.yaml", catalog ) == "original", "missing default falls back visibly to Original" );
        write( folder / "TEST.yml", "version: 1\nunits:\n  peasant:\n    hit_points: 9\n" );
        check( fheroes2ex::prescribedRuleset( map.string(), "balance.yaml", catalog ) == "scenario", "scenario prescription precedes default" );
        check( fheroes2ex::scenarioRulesets( map.string(), catalog ).front().id == "scenario", "scenario rules selectable" );
        std::string error;
        load( "version: 1\nunits:\n  peasant:\n    hit_points: 12\n" );
        const auto before = Rules::get().yaml();
        check( Rules::validateFile( balance->path, error ) && Rules::get().yaml() == before && Monster( Monster::PEASANT ).GetHitPoints() == 12, "browsing validates without changing active balance" );
        check( !Rules::validateFile( ( folder / "user" / "invalid.yaml" ).string(), error ) && !error.empty() && Rules::get().yaml() == before, "invalid files rejected without side effects" );
        check( Rules::loadFile( balance->path, error ) && Monster( Monster::PEASANT ).GetHitPoints() == 7, "load standalone reusable ruleset" );
        auto & settings = Settings::Get();
        const auto previousDefault = settings.getDefaultRuleset();
        settings.setDefaultRuleset( "exCasters.yaml" );
        check( settings.getOptionsString().find( "default ruleset = exCasters.yaml" ) != std::string::npos, "default ruleset written to config" );
        write( folder / "config.cfg", "default ruleset = original\n" );
        check( settings.Read( ( folder / "config.cfg" ).string() ) && settings.getDefaultRuleset() == "original", "default ruleset read from config" );
        settings.setDefaultRuleset( "exCasters.yaml" );
        settings.setScenarioRuleset( "another.mp2", "original" );
        check( fheroes2ex::loadGameRules( map.string(), error ) && Monster( Monster::PEASANT ).GetHitPoints() == 9, "default game load honors map prescription" );
        settings.setScenarioRuleset( map.string(), "original" );
        check( fheroes2ex::loadGameRules( map.string(), error ) && Rules::get().yaml().empty(), "explicit Original bypasses prescribed and default balance" );
        settings.setScenarioRuleset( map.string(), "exCasters.yaml" );
        check( fheroes2ex::loadGameRules( map.string(), error ) && Monster( Monster::CRUSADER ).GetHitPoints() == 100, "explicit preset replaces sidecar rather than merging" );
        settings.setScenarioRuleset( map.string(), "scenario" );
        check( fheroes2ex::loadGameRules( map.string(), error ) && Monster( Monster::PEASANT ).GetHitPoints() == 9, "explicit scenario choice" );
        settings.setScenarioRuleset( map.string(), "deleted.yaml" );
        check( !fheroes2ex::loadGameRules( map.string(), error ), "deleted explicit ruleset cannot silently change game balance" );
        settings.restoreScenarioRulesSnapshot( map.string(), "version: 1\nunits:\n  peasant:\n    hit_points: 11\n" );
        check( fheroes2ex::loadGameRules( map.string(), error ) && Monster( Monster::PEASANT ).GetHitPoints() == 11, "restart retains saved rules rather than current defaults" );
        std::filesystem::remove( folder / "TEST.yml" );
        settings.setScenarioRuleset( "another.mp2", "original" );
        check( fheroes2ex::loadGameRules( map.string(), error ) && Monster( Monster::CRUSADER ).GetHitPoints() == 100, "default preset applies to maps without sidecars" );
        settings.setScenarioRuleset( map.string(), "scenario" );
        check( !fheroes2ex::loadGameRules( map.string(), error ), "missing explicitly selected scenario rules cannot silently disappear" );
        settings.setDefaultRuleset( previousDefault );
        settings.setScenarioRuleset( "", "original" );
        Rules::reset();
    }

    void battleOnlyRulesets()
    {
        auto & settings = Settings::Get();
        const auto previousDefault = settings.getDefaultRuleset();
        settings.setDefaultRuleset( "exCasters.yaml" );
        World::Get().generateBattleOnlyMap( Maps::Ground::GRASS );
        Battle::Only battle;
        std::string error;
        const auto originalHP = fheroes2::getOriginalMonsterData( Monster::CRUSADER ).battleStats.hp;
        check( battle.prepareRules( error ) && battle.rulesetId() == "exCasters.yaml", "Battle Only loads saved default after world reset" );
        check( Monster( Monster::CRUSADER ).GetHitPoints() == 100 && Spell( Spell::HYPNOTIZE ).ExtraValue() == 60, "Battle Only applies creature and spell overrides" );
        const uint32_t startingPeasants = world.GetHeroes( Heroes::LORDKILBURN )->GetArmy().GetCountMonsters( Monster::PEASANT );
        check( startingPeasants >= 15 && startingPeasants <= 25, "Battle Only regenerates default armies after applying abundance rules" );
        check( Rules::get().isSpellBanned( Spell::VIEWALL ) && Rules::get().unitOverride( Monster::MUTANT_ZOMBIE )->wasting.has_value(), "Battle Only applies bans and creature abilities" );
        check( battle.setRuleset( "original", error ) && Monster( Monster::CRUSADER ).GetHitPoints() == originalHP, "Battle Only can override default with Original" );
        World::Get().generateBattleOnlyMap( Maps::Ground::SNOW );
        check( battle.prepareRules( error ) && battle.rulesetId() == "original" && Monster( Monster::CRUSADER ).GetHitPoints() == originalHP, "Battle Only replay preserves explicit ruleset" );
        check( battle.setRuleset( "exCasters.yaml", error ), "Battle Only selects named ruleset" );
        World::Get().generateBattleOnlyMap( Maps::Ground::GRASS );
        check( Monster( Monster::CRUSADER ).GetHitPoints() == originalHP, "battle world creation resets rules before reapplication" );
        check( battle.prepareRules( error ) && Monster( Monster::CRUSADER ).GetHitPoints() == 100, "replay reapplies preset" );
        check( !battle.setRuleset( "missing.yaml", error ) && battle.rulesetId() == "exCasters.yaml" && Monster( Monster::CRUSADER ).GetHitPoints() == 100, "invalid battle selection preserves active rules" );
        settings.setDefaultRuleset( "original" );
        World::Get().generateBattleOnlyMap( Maps::Ground::GRASS );
        check( battle.prepareRules( error ) && battle.rulesetId() == "original", "changed saved default applies on next battle setup" );
        check( battle.setRuleset( "exCasters.yaml", error ), "select preset before reset" );
        battle.reset();
        World::Get().generateBattleOnlyMap( Maps::Ground::GRASS );
        check( battle.prepareRules( error ) && battle.rulesetId() == "original" && Monster( Monster::CRUSADER ).GetHitPoints() == originalHP, "Reset restores saved default" );
        settings.setDefaultRuleset( previousDefault );
        Rules::reset();
    }


    void armyAbundance()
    {
        World::Get().generateBattleOnlyMap( Maps::Ground::GRASS );
        load( readSource( "rulesets/exCasters.yaml" ) );
        const auto randomState = Rand::CurrentThreadRandomDevice();
        struct RestoreRandom {
            Rand::PCG32 state;
            ~RestoreRandom() { Rand::CurrentThreadRandomDevice() = state; }
        } restore{ randomState };
        Heroes knight( Heroes::LORDKILBURN, Race::KNGT );
        Heroes barbarian( Heroes::THUNDAX, Race::BARB );
        for ( uint32_t seed = 0; seed < 64; ++seed ) {
            Rand::CurrentThreadRandomDevice() = Rand::PCG32( seed );
            knight.GetArmy().Reset( true );
            const uint32_t peasants = knight.GetArmy().GetCountMonsters( Monster::PEASANT );
            check( peasants >= 15 && peasants <= 25, "recruited Knight Peasants use reduced range" );
            const uint32_t archers = knight.GetArmy().GetCountMonsters( Monster::ARCHER );
            check( archers == 0 || ( archers >= 3 && archers <= 5 ), "Archer recruitment unchanged" );
            Rand::CurrentThreadRandomDevice() = Rand::PCG32( seed );
            barbarian.GetArmy().Reset( true );
            check( peasants == barbarian.GetArmy().GetCountMonsters( Monster::GOBLIN ), "Peasant and Goblin starting ranges match for identical rolls" );
            Rand::CurrentThreadRandomDevice() = Rand::PCG32( seed );
            const uint32_t wanderingPeasants = Monster( Monster::PEASANT ).GetRNDSize();
            Rand::CurrentThreadRandomDevice() = Rand::PCG32( seed );
            check( wanderingPeasants == Monster( Monster::GOBLIN ).GetRNDSize() && wanderingPeasants >= 25 && wanderingPeasants <= 50,
                   "generated Peasant and Goblin stacks have identical ranges" );
        }
        check( Monster( Monster::PEASANT ).GetGrown() == 10, "town dwelling growth preserved" );
        knight.GetArmy().Reset( false );
        check( knight.GetArmy().GetCountMonsters( Monster::PEASANT ) == 1, "retreat/minimum army is not a full recruitment army" );
        Maps::Map_Format::HeroMetadata heroMetadata;
        heroMetadata.armyMonsterType[0] = Monster::PEASANT;
        heroMetadata.armyMonsterCount[0] = 75;
        check( Maps::loadHeroArmy( knight.GetArmy(), heroMetadata ) && knight.GetArmy().GetCountMonsters( Monster::PEASANT ) == 75,
               "explicit map-authored hero counts preserved" );
        Maps::setMonsterOnTile( world.getTile( 0 ), Monster::PEASANT, 80 );
        check( Maps::getMonsterCountFromTile( world.getTile( 0 ) ) == 80, "explicit wandering stack counts preserved" );
        Maps::setMonsterOnTile( world.getTile( 1 ), Monster::PEASANT, 0 );
        const uint32_t generated = Maps::getMonsterCountFromTile( world.getTile( 1 ) );
        check( generated >= 25 && generated <= 50, "unspecified map stack count uses new generation range" );
        RWStreamBuf snapshot;
        fheroes2ex::saveScenarioRules( snapshot );
        const auto preset = Rules::get().yaml();
        Rules::reset();
        fheroes2ex::loadScenarioRules( snapshot );
        check( !snapshot.fail() && Rules::get().yaml() == preset, "army ranges persist in rule snapshots" );
        knight.GetArmy().Reset( true );
        check( knight.GetArmy().GetCountMonsters( Monster::PEASANT ) <= 25, "restored range applies to future recruits" );
        const std::string invalid[] = {
            "version: 1\nunits:\n  peasant:\n    starting_army:\n      min: 0\n      max: 25",
            "version: 1\nunits:\n  peasant:\n    wandering_army:\n      min: 51\n      max: 50",
            "version: 1\nunits:\n  peasant:\n    starting_army:\n      min: 15",
            "version: 1\nunits:\n  peasant:\n    wandering_army:\n      min: 25\n      max: 65536",
            "version: 1\nunits:\n  peasant:\n    starting_army:\n      min: 15\n      max: 25\n      extra: 1"
        };
        for ( const auto & yaml : invalid ) {
            std::string error;
            check( !Rules::loadYaml( yaml, error ) && !error.empty() && Rules::get().yaml() == preset, "invalid army count ranges rejected transactionally" );
        }
        load( "version: 1\n" );
        for ( uint32_t seed = 0; seed < 16; ++seed ) {
            knight.GetArmy().Reset( true );
            const uint32_t peasants = knight.GetArmy().GetCountMonsters( Monster::PEASANT );
            check( peasants >= 30 && peasants <= 50, "default rules preserve the original starting army range" );
            Rand::CurrentThreadRandomDevice() = Rand::PCG32( seed );
            const uint32_t wandering = Monster( Monster::PEASANT ).GetRNDSize();
            Rand::CurrentThreadRandomDevice() = Rand::PCG32( seed );
            check( wandering == Rand::Get( 40, 80 ), "default rules preserve the original wandering army range" );
        }
        Rules::reset();
    }


    void cyclopsEvilEye()
    {
        const std::string fixture = "version: 1\nunits:\n  cyclops:\n    attack: 1\n    defense: 1\n    damage_min: 1\n    damage_max: 1\n    hit_points: 1000\n";
        const std::string guaranteed = fixture + "    on_hit_spells:\n      paralyze:\n        chance: 0\n    evil_eye:\n      chance: 100\n      creatures_per_kill: 5\n";
        const auto attack = [&]( const uint32_t cyclopes, const int targetId, const uint32_t targetCount, const uint32_t killBudget, const bool retaliation,
                                 const bool twoTargets = false ) {
            World::Get().generateBattleOnlyMap( Maps::Ground::GRASS );
            load( guaranteed + "  " + ( targetId == Monster::TITAN ? std::string( "titan" ) : targetId == Monster::BLACK_DRAGON ? std::string( "black_dragon" ) : std::string( "bone_dragon" ) )
                  + ":\n    attack: 1\n    defense: 1\n    damage_min: 1\n    damage_max: 1\n    hit_points: 1000\n" );
            Army attackers, defenders;
            attackers.SetColor( PlayerColor::BLUE );
            defenders.SetColor( PlayerColor::RED );
            attackers.GetTroop( 0 )->Set( retaliation ? targetId : Monster::CYCLOPS, retaliation ? targetCount : cyclopes );
            defenders.GetTroop( 0 )->Set( retaliation ? Monster::CYCLOPS : targetId, retaliation ? cyclopes : targetCount );
            if ( twoTargets ) {
                defenders.GetTroop( 1 )->Set( targetId, targetCount );
            }
            Rand::PCG32 random( 21 );
            Battle::Arena arena( attackers, defenders, 0, false, random );
            auto * attacker = arena.getAttackingForce().at( 0 );
            auto * defender = arena.getDefendingForce().at( 0 );
            auto * target = retaliation ? attacker : defender;
            auto * cyclops = retaliation ? defender : attacker;
            attacker->SetPosition( 46 );
            defender->SetPosition( 47 );
            uint32_t secondaryCount = 0;
            if ( twoTargets ) {
                auto * secondary = arena.getDefendingForce().at( 1 );
                secondary->SetPosition( 48 );
                secondary->SetModes( Battle::TR_RETALIATED );
                secondaryCount = secondary->GetCount();
            }
            if ( !retaliation ) {
                defender->SetModes( Battle::TR_RETALIATED );
            }
            // Evil Eye must not inherit the immunity restrictions of Paralysis or Holy Word.
            target->SetModes( Battle::SP_ANTIMAGIC );
            const auto initialHP = target->GetHitPoints();
            const auto initialCount = target->GetCount();
            Battle::Command command( Battle::Command::ATTACK, attacker->GetUID(), defender->GetUID(), -1, defender->GetHeadIndex(), -1 );
            arena.ApplyAction( command );
            const uint32_t physicalDamage = cyclops->GetCount(); // Fixture A/D and damage are all 1, with no hero or luck bonus.
            const uint32_t expectedKills = std::min( killBudget, initialCount );
            uint32_t countLoss = initialCount - target->GetCount();
            if ( twoTargets ) {
                countLoss += secondaryCount - arena.getDefendingForce().at( 1 )->GetCount();
            }
            check( countLoss == expectedKills, "Evil Eye kills the correct number in exactly one struck stack" );
            if ( !twoTargets ) {
                check( target->GetHitPoints() == initialHP - std::min( initialHP, physicalDamage + expectedKills * 1000 ), "Evil Eye preserves the surviving creature's partial HP" );
            }
            check( !target->Modes( Battle::SP_PARALYZE ), "Evil Eye never applies paralysis as well" );
        };
        attack( 1, Monster::TITAN, 100, 1, false );
        attack( 4, Monster::TITAN, 100, 1, false );
        attack( 5, Monster::TITAN, 100, 1, false );
        attack( 6, Monster::TITAN, 100, 2, false );
        attack( 9, Monster::BLACK_DRAGON, 100, 2, false );
        attack( 10, Monster::BONE_DRAGON, 100, 2, false );
        attack( 11, Monster::TITAN, 100, 3, false );
        attack( 11, Monster::TITAN, 2, 3, false );
        attack( 1, Monster::BLACK_DRAGON, 100, 1, true );
        attack( 10, Monster::BLACK_DRAGON, 100, 2, true );
        attack( 10, Monster::TITAN, 1500, 2, true ); // Loses a Cyclops before retaliation, leaving nine and still killing two.
        attack( 6, Monster::TITAN, 1500, 1, true ); // Crossing down to five survivors reduces retaliation to one Evil Eye kill.
        attack( 6, Monster::TITAN, 100, 2, false, true );

        load( readSource( "rulesets/exCasters.yaml" ) );
        Troop troop( Monster::CYCLOPS, 10 );
        Battle::Unit cyclops( troop, {}, false, 910 );
        bool seen[101] = {};
        for ( uint32_t seed = 0; seed < 5000; ++seed ) {
            Rand::PCG32 expected( seed ), actual( seed );
            const auto roll = Rand::GetWithGen( 1, 100, expected );
            seen[roll] = true;
            const auto * effect = cyclops.rollOnHitAbility( actual );
            check( roll <= 10 ? effect && effect->type == fheroes2::MonsterAbilityType::EVIL_EYE
                             : roll <= 40 ? effect && effect->type == fheroes2::MonsterAbilityType::SPELL_CASTER
                                          : effect == nullptr, "preset uses exactly 10/15/15/60 mutually exclusive probability ranges" );
            if ( roll > 10 && roll <= 40 ) {
                check( effect->value == ( roll <= 25 ? Spell::PARALYZE : Spell::PETRIFY ), "15 percent each selects paralysis or petrification" );
            }
            check( actual() == expected(), "one random roll selects the on-hit effect" );
        }
        for ( int roll = 1; roll <= 100; ++roll ) check( seen[roll], "exercised every probability boundary" );
        RWStreamBuf snapshot;
        fheroes2ex::saveScenarioRules( snapshot );
        Rules::reset();
        check( !Monster( Monster::CYCLOPS ).isAbilityPresent( fheroes2::MonsterAbilityType::EVIL_EYE ), "original Cyclopes have no Evil Eye" );
        fheroes2ex::loadScenarioRules( snapshot );
        check( Monster( Monster::CYCLOPS ).isAbilityPresent( fheroes2::MonsterAbilityType::EVIL_EYE ), "Evil Eye survives save snapshots" );
        const auto before = Rules::get().yaml();
        const std::string invalid[] = {
            fixture + "    evil_eye:\n      chance: 81\n      creatures_per_kill: 5\n",
            fixture + "    evil_eye:\n      chance: 10\n      creatures_per_kill: 0\n",
            fixture + "    evil_eye:\n      chance: 10\n",
            "version: 1\nunits:\n  peasant:\n    evil_eye:\n      chance: 101\n      creatures_per_kill: 5\n"
        };
        for ( const auto & yaml : invalid ) {
            std::string error;
            check( !Rules::loadYaml( yaml, error ) && !error.empty() && Rules::get().yaml() == before, "invalid Evil Eye rules reject transactionally" );
        }
        Rules::reset();
    }

    void dragonCities()
    {
        World::Get().generateUninitializedMap( 20 );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const PlayerColor color : PlayerColorsVector( Color::allPlayerColors() ) ) Players::Get( color )->SetControl( CONTROL_AI );
        for ( size_t index = 0; index < world.getSize(); ++index ) world.getTile( static_cast<int32_t>( index ) ).setIndex( static_cast<int32_t>( index ) );
        world.setUniformTerrain( Maps::Ground::GRASS );
        load( readSource( "rulesets/exCasters.yaml" ) );
        auto & city = world.getTile( 210 );
        city.setMainObjectType( MP2::OBJ_DRAGON_CITY );
        Maps::setColorOnTile( city, PlayerColor::NONE );
        Maps::setInitialObjectInfo( city );
        check( Rules::get().blackDragonCities() && Maps::getMonsterFromTile( city ) == Monster::BLACK_DRAGON, "preset cities recruit Black Dragons" );
        check( Maps::getMonsterCountFromTile( city ) == 1, "Dragon City initial population" );
        Maps::updateObjectInfoTile( city );
        check( Maps::getMonsterCountFromTile( city ) == 1, "guarded city does not accumulate recruitable dragons" );
        const Army guards( city );
        check( guards.GetCountMonsters( Monster::GREEN_DRAGON ) == 3 && guards.GetCountMonsters( Monster::RED_DRAGON ) == 1
               && guards.GetCountMonsters( Monster::BLACK_DRAGON ) == 1, "Dragon City guards unchanged" );

        Heroes * hero = world.GetHeroes( Heroes::SIRGALLANTH );
        hero->SetColor( PlayerColor::BLUE );
        hero->SetCenter( { 9, 10 } );
        world.GetKingdom( PlayerColor::BLUE ).AddHero( hero );
        auto & army = hero->GetArmy();
        army.Reset();
        army.GetTroop( 0 )->Set( Monster::RED_DRAGON, 3 );
        army.GetTroop( 1 )->Set( Monster::RED_DRAGON, 4 );
        army.GetTroop( 2 )->Set( Monster::BLACK_DRAGON, 2 );
        army.GetTroop( 3 )->Set( Monster::GREEN_DRAGON, 5 );
        army.GetTroop( 4 )->Set( Monster::PEASANT, 10 );
        check( !Maps::upgradeArmyAtDragonCity( city, army ), "guarded city cannot upgrade visitors" );
        Maps::setMonsterCountOnTile( city, 99 );
        Maps::captureDwellingOnTile( city );
        check( Maps::getColorFromTile( city ) == PlayerColor::UNUSED && Maps::getMonsterCountFromTile( city ) == 1, "initial capture always offers exactly one Black Dragon" );
        Maps::updateObjectInfoTile( city );
        Maps::updateObjectInfoTile( city );
        check( Maps::getMonsterCountFromTile( city ) == 3, "unrecruited dragons accumulate one per week" );
        Maps::captureDwellingOnTile( city );
        check( Maps::getMonsterCountFromTile( city ) == 3, "revisiting an unlocked city never resets its population" );

        // No money and no recruits: the AI must still value a city for its free army upgrades.
        Maps::setMonsterCountOnTile( city, 0 );
        hero->GetKingdom().OddFundsResource( hero->GetKingdom().GetFunds() );
        const Funds funds = hero->GetKingdom().GetFunds();
        check( AI::Planner::Get().isValidHeroObject( *hero, city.GetIndex(), false ), "AI visits empty cities to upgrade Red Dragons" );
        check( AI::Planner::Get().getObjectValue( *hero, city.GetIndex(), MP2::OBJ_DRAGON_CITY, 0.0, 1 ) > 0.0, "AI values free Dragon City upgrades without recruitment funds" );
        check( Maps::upgradeArmyAtDragonCity( city, army ), "empty Dragon City upgrades visiting army" );
        check( army.GetTroop( 0 )->GetID() == Monster::BLACK_DRAGON && army.GetTroop( 0 )->GetCount() == 3
               && army.GetTroop( 1 )->GetID() == Monster::BLACK_DRAGON && army.GetTroop( 1 )->GetCount() == 4
               && army.GetCountMonsters( Monster::BLACK_DRAGON ) == 9 && army.GetCountMonsters( Monster::GREEN_DRAGON ) == 5
               && army.GetCountMonsters( Monster::PEASANT ) == 10, "upgrade preserves full army stacks and changes only Red Dragons" );
        check( hero->GetKingdom().GetFunds() == funds && Maps::getMonsterCountFromTile( city ) == 0, "upgrades consume neither resources nor recruitment stock" );
        check( !Maps::upgradeArmyAtDragonCity( city, army ) && !AI::Planner::Get().isValidHeroObject( *hero, city.GetIndex(), false ), "no repeat upgrade benefit without Red Dragons" );

        RWStreamBuf saved;
        fheroes2ex::saveScenarioRules( saved );
        saved << world;
        Rules::reset();
        fheroes2ex::loadScenarioRules( saved );
        saved >> world;
        auto & restored = world.getTile( 210 );
        check( !saved.fail() && Rules::get().blackDragonCities() && Maps::getColorFromTile( restored ) == PlayerColor::UNUSED
               && Maps::getMonsterCountFromTile( restored ) == 0, "save restores city rule, capture state and recruitment pool" );
        Maps::updateObjectInfoTile( restored );
        check( Maps::getTroopFromTile( restored ).GetID() == Monster::BLACK_DRAGON && Maps::getMonsterCountFromTile( restored ) == 1, "empty captured city replenishes one Black Dragon next week after load" );

        const std::string invalid[] = {
            "version: 1\nadventure_map:\n  dragon_city:\n    black_dragons: 1\n",
            "version: 1\nadventure_map:\n  dragon_city:\n    unknown: true\n",
            "version: 1\nadventure_map:\n  unknown:\n    black_dragons: true\n"
        };
        const auto before = Rules::get().yaml();
        for ( const auto & yaml : invalid ) {
            std::string error;
            check( !Rules::loadYaml( yaml, error ) && !error.empty() && Rules::get().yaml() == before, "invalid city rules reject transactionally" );
        }
        load( "version: 1\nadventure_map:\n  dragon_city:\n    black_dragons: false\n" );
        check( !Rules::get().blackDragonCities() && Maps::getMonsterFromTile( restored ) == Monster::RED_DRAGON, "disabled rule restores original recruitment" );
        Maps::setColorOnTile( restored, PlayerColor::NONE );
        Maps::setInitialObjectInfo( restored );
        Maps::captureDwellingOnTile( restored );
        check( Maps::getMonsterCountFromTile( restored ) == 2, "original capture offers two Red Dragons" );
        Army redDragons;
        redDragons.GetTroop( 0 )->Set( Monster::RED_DRAGON, 7 );
        check( !Maps::upgradeArmyAtDragonCity( restored, redDragons ) && redDragons.GetCountMonsters( Monster::RED_DRAGON ) == 7, "original cities do not upgrade visitors" );
        Rules::reset();
    }

    void stoneLithLoops()
    {
        world.generateUninitializedMap( 20 );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( size_t index = 0; index < world.getSize(); ++index ) {
            world.getTile( static_cast<int32_t>( index ) ).setIndex( static_cast<int32_t>( index ) );
        }
        world.setUniformTerrain( Maps::Ground::GRASS );
        load( readSource( "rulesets/exRebalance.yaml" ) );
        const auto lith = []( int index, uint8_t sprite, bool water = false ) {
            auto & tile = world.getTile( index );
            tile.setMainObjectType( MP2::OBJ_STONE_LITHS );
            tile.getMainObjectPart() = Maps::ObjectPart( Maps::OBJECT_LAYER, index + 1, MP2::OBJ_ICN_TYPE_OBJNMUL2, sprite );
            if ( water ) {
                tile.setTerrain( Maps::Ground::WATER_START_IMAGE_INDEX, 0 );
            }
        };
        // Deliberately insert out of order and interleave other networks.
        for ( const int index : { 250, 90, 170 } ) {
            lith( index, 116 );
        }
        lith( 130, 232 );
        lith( 210, 232 );
        lith( 110, 116, true );
        lith( 190, 116, true );
        RWStreamBuf map;
        map << world;
        map >> world;
        check( !map.fail(), "lith network restored through map serialization" );
        check( Rules::get().deterministicStoneLiths(), "rebalance enables lith loops" );
        check( world.GetTeleportEndPoints( 90 ) == MapsIndexes{ 170 } && world.NextTeleport( 170 ) == 250 && world.NextTeleport( 250 ) == 90,
               "stable tile order, wraparound and singleton AI destinations" );
        check( world.NextTeleport( 130 ) == 210 && world.NextTeleport( 110 ) == 190 && world.NextTeleport( 190 ) == 110,
               "different lith types and land/water remain separate" );
        auto * blocker = world.GetHeroes( Heroes::SIRGALLANTH );
        world.getTile( 170 ).setHero( blocker );
        RWStreamBuf occupiedMap;
        occupiedMap << world;
        occupiedMap >> world;
        check( !occupiedMap.fail(), "occupied liths survive saving and cache reconstruction" );
        check( world.NextTeleport( 90 ) == 250, "occupied exit reroutes to the next free lith" );
        check( world.NextTeleport( 170 ) == 250, "a hero may depart an occupied entrance" );
        world.getTile( 250 ).setHero( world.GetHeroes( Heroes::LORDKILBURN ) );
        check( world.GetTeleportEndPoints( 90 ).empty() && world.NextTeleport( 90 ) == 90, "fully occupied exits leave the hero at the entrance" );
        world.getTile( 170 ).setHero( nullptr );
        check( world.NextTeleport( 250 ) == 90 && world.NextTeleport( 90 ) == 170, "vacated exits resume their place in the loop" );
        world.getTile( 250 ).setHero( nullptr );
        Rules::reset();
        check( world.GetTeleportEndPoints( 90 ) == ( MapsIndexes{ 170, 250 } ), "original rules retain all eligible random destinations" );
    }

    void tieredSpellSources()
    {
        load( readSource( "rulesets/exRebalance.yaml" ) );
        Heroes hero( Heroes::SIRGALLANTH, Race::KNGT );
        hero.SpellBookActivate();
        check( !hero.canLearnSpellFromPyramid( Spell::TOWNPORTAL ), "Pyramid reward requires Expert Wisdom" );
        hero.LearnSkill( { Skill::Secondary::WISDOM, Skill::Level::EXPERT } );
        hero.AppendSpellToBook( Spell::TOWNPORTAL, true );
        check( hero.HaveSpell( Spell::TOWNPORTAL ), "explicit teaching overrides the generation restriction" );
        for ( const int spell : { Spell::HAUNT } ) {
            check( !hero.learnSpellFromPyramid( spell ), "other restricted spells remain unavailable from Pyramids" );
            Artifact scroll( Artifact::SPELL_SCROLL );
            scroll.SetSpell( spell );
            hero.GetBagArtifacts().PushArtifact( scroll );
            check( hero.HaveSpell( spell ) && !hero.HaveSpell( spell, true ), "artifact-only restriction permits scroll grants without teaching" );
        }
        check( hero.learnSpellFromPyramid( Spell::TOWNPORTAL ) && hero.HaveSpell( Spell::TOWNPORTAL, true ) && hero.getAllSpells().isPresentSpell( Spell::TOWNPORTAL ),
               "Pyramid teaches permanent Town Portal without an artifact" );
        Game::SetVersionOfCurrentSaveFile( CURRENT_FORMAT_VERSION );
        RWStreamBuf saved;
        saved << hero;
        hero.removeSpellFromBook( Spell::TOWNPORTAL );
        check( !hero.HaveSpell( Spell::TOWNPORTAL ), "removing a learned exception removes its access" );
        saved >> hero;
        check( !saved.fail() && hero.HaveSpell( Spell::TOWNPORTAL, true ), "Pyramid provenance survives full hero serialization" );
        Game::SetVersionOfCurrentSaveFile( CURRENT_FORMAT_VERSION );
        bool pyramidTownPortal = false, scrollSummon = false;
        for ( int trial = 0; trial < 200; ++trial ) {
            const Spell ordinary = Spell::getRandomSpell( 5, Spell::Source::Ordinary );
            const Spell pyramid = Spell::getRandomSpell( 5, Spell::Source::Pyramid );
            const Spell scroll = Spell::getRandomSpell( 5 );
            check( !Rules::get().isSpellLearningBanned( ordinary.GetID() ), "ordinary pool excludes artifact-only spells" );
            check( Rules::get().isSpellPyramidAllowed( pyramid.GetID() ), "Pyramid pool obeys source-specific restrictions" );
            pyramidTownPortal = pyramidTownPortal || pyramid == Spell::TOWNPORTAL;
            scrollSummon = scrollSummon || scroll == Spell::SUMMONELEMENTALS;
        }
        check( pyramidTownPortal && scrollSummon, "Pyramids offer Town Portal and scrolls offer the elemental summon group" );
        Rules::reset();
    }

    void witchHutSkills()
    {
        world.generateUninitializedMap( 20 );
        auto & tile = world.getTile( 0 );
        tile.setMainObjectType( MP2::OBJ_WITCHS_HUT );
        const auto originalSkills = GameStatic::getSecondarySkillsForWitchsHut();
        for ( uint32_t seed = 0; seed < 128; ++seed ) {
            Rand::CurrentThreadRandomDevice() = Rand::PCG32( seed );
            const int expected = Rand::Get( originalSkills );
            Rand::CurrentThreadRandomDevice() = Rand::PCG32( seed );
            tile.metadata().fill( 0 );
            Maps::setInitialObjectInfo( tile );
            check( Maps::getSecondarySkillFromWitchsHut( tile ).Skill() == expected, "original hut distribution and seeded selection are unchanged without bans" );
        }

        load( "version: 1\nbans:\n  skills: [diplomacy]\n" );
        for ( uint32_t seed = 0; seed < 256; ++seed ) {
            Rand::CurrentThreadRandomDevice() = Rand::PCG32( seed );
            tile.metadata().fill( 0 );
            Maps::setInitialObjectInfo( tile );
            const auto skill = Maps::getSecondarySkillFromWitchsHut( tile );
            check( skill.isValid() && !Rules::get().isSkillBanned( skill.Skill() ), "ordinary huts only choose scenario-allowed skills" );
            Maps::setRandomWitchHutSkill( tile, { Skill::Secondary::DIPLOMACY, Skill::Secondary::SCOUTING } );
            Maps::setInitialObjectInfo( tile );
            check( Maps::getSecondarySkillFromWitchsHut( tile ).Skill() == Skill::Secondary::SCOUTING, "map-defined skill pools exclude banned skills" );
        }
        Maps::setRandomWitchHutSkill( tile, { Skill::Secondary::DIPLOMACY } );
        Maps::setInitialObjectInfo( tile );
        check( !Maps::getSecondarySkillFromWitchsHut( tile ).isValid(), "an entirely banned map-defined pool cannot fall back outside its selected skills" );
        RWStreamBuf saved;
        saved << tile;
        Maps::Tile restored;
        saved >> restored;
        Maps::setInitialObjectInfo( restored );
        check( !saved.fail() && !Maps::getSecondarySkillFromWitchsHut( restored ).isValid(), "an empty initialized hut remains empty after serialization" );

        load( "version: 1\nbans:\n  skills: [pathfinding, logistics, scouting, diplomacy, navigation, wisdom, mysticism, luck, ballistics, eagle_eye, estates]\n" );
        tile.metadata().fill( 0 );
        Maps::setInitialObjectInfo( tile );
        check( Maps::getSecondarySkillFromWitchsHut( tile ).Skill() == Skill::Secondary::ARCHERY, "huts use the sole eligible skill" );
        load( "version: 1\nbans:\n  skills: [pathfinding, archery, logistics, scouting, diplomacy, navigation, wisdom, mysticism, luck, ballistics, eagle_eye, estates]\n" );
        tile.metadata().fill( 0 );
        Maps::setInitialObjectInfo( tile );
        check( !Maps::getSecondarySkillFromWitchsHut( tile ).isValid(), "banning every hut skill leaves a safely empty hut" );
        Rules::reset();
    }

    void customArmyMovementSpeeds()
    {
        world.generateBattleOnlyMap( Maps::Ground::GRASS );
        Heroes hero( Heroes::SIRGALLANTH, Race::KNGT );
        hero.GetArmy().Reset();
        hero.GetArmy().GetTroop( 0 )->Set( Monster::PEASANT, 10 );
        const uint32_t expected[] = { 1000, 1000, 1100, 1200, 1300, 1400, 1500, 1500, 1500 };
        for ( uint32_t speed = 1; speed <= 9; ++speed ) {
            load( "version: 1\nunits:\n  peasant:\n    speed: " + std::to_string( speed ) + '\n' );
            check( hero.GetMaxMovePoints( false ) == expected[speed - 1], "custom speeds retain native adventure movement limits without crashing" );
            check( hero.GetArmy().GetTroop( 0 )->GetSpeed() == speed, "adventure movement limits do not change the creature's configured battle speed" );
        }

        for ( const char * preset : { "rulesets/exRebalance.yaml", "rulesets/exCasters.yaml", "rulesets/exUnlimited.yaml" } ) {
            load( readSource( preset ) );
            for ( uint32_t speed = 1; speed <= 9; ++speed ) {
                check( hero.getMaxLandMovePoints( speed ) == std::max( 1200U, expected[speed - 1] ), "ex presets start at Average land movement" );
            }
            check( hero.GetMaxMovePoints( false ) == 1200 && hero.GetMaxMovePoints( true ) == 1500, "a slow army receives the minimum land allowance" );
        }

        load( "version: 1\n"
              "movement:\n  percent: 125\n  by_army_speed:\n    very_slow: 1280\n    ultra_fast: 1800\n    blazing: 2000\n"
              "units:\n  peasant:\n    speed: 1\n  archer:\n    speed: 8\n" );
        hero.GetArmy().GetTroop( 1 )->Set( Monster::ARCHER, 10 );
        hero.LearnSkill( { Skill::Secondary::LOGISTICS, Skill::Level::BASIC } );
        check( hero.GetMaxMovePoints( false ) == 1760, "the slowest stack sets land movement before Logistics and the movement percentage" );
        check( hero.GetMaxMovePoints( true ) == 1875, "army speed is irrelevant at sea" );
        hero.GetArmy().GetTroop( 0 )->Reset();
        check( hero.GetMaxMovePoints( false ) == 2750 && hero.getMaxLandMovePoints( 9 ) == 2475,
               "extreme speeds can override or inherit their default tier" );
        RWStreamBuf snapshot;
        fheroes2ex::saveScenarioRules( snapshot );
        Rules::reset();
        fheroes2ex::loadScenarioRules( snapshot );
        check( !snapshot.fail() && hero.GetMaxMovePoints( false ) == 2750, "the army movement table is stored in saved rules" );
        Rules::reset();
    }

    void movementBonuses()
    {
        for ( const auto size : { Maps::SMALL, Maps::MEDIUM, Maps::LARGE, Maps::XLARGE } ) {
            world.generateUninitializedMap( size );
            Heroes hero( Heroes::SIRGALLANTH, Race::KNGT );
            hero.GetArmy().Reset();
            hero.GetArmy().GetTroop( 0 )->Set( Monster::RANGER, 10 );
            hero.LearnSkill( { Skill::Secondary::LOGISTICS, Skill::Level::EXPERT } );
            hero.LearnSkill( { Skill::Secondary::NAVIGATION, Skill::Level::EXPERT } );
            const uint32_t land = hero.GetMaxMovePoints( false );
            const uint32_t sea = hero.GetMaxMovePoints( true );

            load( readSource( "rulesets/exRebalance.yaml" ) );
            check( hero.GetMaxMovePoints( false ) == land && hero.GetMaxMovePoints( true ) == sea, "exRebalance has no map-size multiplier" );
            const uint32_t percent = size == Maps::LARGE ? 125 : size == Maps::XLARGE ? 150 : 100;
            for ( const char * ruleset : { "rulesets/exCasters.yaml", "rulesets/exUnlimited.yaml" } ) {
                load( readSource( ruleset ) );
                check( hero.GetMaxMovePoints( false ) == land * percent / 100 && hero.GetMaxMovePoints( true ) == sea * percent / 100,
                       "the map-size bonus scales daily movement on both land and sea" );
                hero.ActionNewDay();
                check( hero.GetMovePoints() == land * percent / 100, "the movement bonus is applied when a new day begins" );
            }

            load( "version: 1\nmovement:\n  percent: 90\n  by_map_size:\n    xl: 140\n" );
            const uint32_t customPercent = size == Maps::XLARGE ? 140 : 90;
            RWStreamBuf snapshot;
            fheroes2ex::saveScenarioRules( snapshot );
            Rules::reset();
            fheroes2ex::loadScenarioRules( snapshot );
            check( !snapshot.fail() && hero.GetMaxMovePoints( false ) == land * customPercent / 100,
                   "a saved movement rule keeps its general fallback and map-size override" );
        }
        Rules::reset();
    }

    void dimensionDoorMapSizeLimits()
    {
        const Spell spell( Spell::DIMENSIONDOOR );
        const auto previousDifficulty = Game::getDifficulty();
        for ( const auto size : { Maps::SMALL, Maps::MEDIUM, Maps::LARGE, Maps::XLARGE } ) {
            world.generateUninitializedMap( size );
            for ( size_t index = 0; index < world.getSize(); ++index ) {
                world.getTile( static_cast<int32_t>( index ) ).setIndex( static_cast<int32_t>( index ) );
            }
            world.setUniformTerrain( Maps::Ground::GRASS );
            check( !Rules::get().spellCastLimit( spell.GetID(), size ), "Original Rules have no per-hero Dimension Door cap" );

            Heroes * hero = world.GetHeroes( Heroes::SIRGALLANTH );
            hero->SetColor( PlayerColor::BLUE );
            hero->SetCenter( { 10, 10 } );
            world.getTile( hero->GetIndex() ).setHero( hero );
            hero->GetArmy().GetTroop( 0 )->Set( Monster::PEASANT, 10 );
            hero->SpellBookActivate();
            hero->AppendSpellToBook( spell, true );
            hero->SetSpellPoints( 100 );
            hero->IncreaseMovePoints( 2000 );

            const uint32_t limit = size == Maps::XLARGE ? 5 : size == Maps::LARGE ? 4 : 3;
            for ( const char * preset : { "rulesets/exRebalance.yaml", "rulesets/exCasters.yaml", "rulesets/exUnlimited.yaml" } ) {
                load( readSource( preset ) );
                check( Rules::get().spellCastLimit( spell.GetID(), size ) == limit, "all ex rulesets use the map-size casting limit" );
            }
            hero->setDimensionDoorUsage( limit - 1 );
            check( hero->CanCastSpell( spell ), "the final cast is allowed on this map size" );
            check( fheroes2::getSpellDescription( spell, hero ).find( "Casts per day: " + std::to_string( limit ) + "." ) != std::string::npos,
                   "the spell description displays the effective limit" );

            AIWorldPathfinder pathfinder;
            pathfinder.reset();
            pathfinder.reEvaluateIfNeeded( *hero );
            const int32_t destination = Maps::GetIndexFromAbsPoint( { 13, 10 } );
            Game::saveDifficulty( Difficulty::EXPERT );
            check( pathfinder.buildDimensionDoorPath( destination ).size() == 1, "AI can plan the final cast on this map size" );
            Game::saveDifficulty( Difficulty::EASY );
            check( pathfinder.buildDimensionDoorPath( destination ).empty(), "a lower AI difficulty allowance still applies" );
            Game::saveDifficulty( Difficulty::EXPERT );

            hero->SpellCasted( spell );
            check( !hero->CanCastSpell( spell ), "casts beyond the map-size limit are refused" );
            pathfinder.reEvaluateIfNeeded( *hero );
            check( pathfinder.buildDimensionDoorPath( destination ).empty(), "AI planning stops at the map-size limit" );
        }
        Game::saveDifficulty( previousDifficulty );
        Rules::reset();
    }

    void upgradeCostRules()
    {
        Rules::reset();
        check( !Rules::get().upgradeCostDifferenceOnly() && Troop( Monster::ARCHER, 1 ).GetTotalUpgradeCost().gold == 100,
               "original upgrade formula charges twice the price difference" );
        load( "version: 1\neconomy:\n  upgrade_cost_difference_only: true\n" );
        check( Troop( Monster::ARCHER, 1 ).GetTotalUpgradeCost().gold == 50 && Troop( Monster::ARCHER, 10 ).GetTotalUpgradeCost().gold == 500,
               "difference-only upgrade costs apply to individual creatures and whole stacks" );
        for ( const int unit : { Monster::GIANT, Monster::PALADIN, Monster::OGRE, Monster::ZOMBIE, Monster::CAVALRY, Monster::GREEN_DRAGON, Monster::RED_DRAGON } ) {
            const Monster base( unit );
            check( base.GetCost() + Troop( unit, 1 ).GetTotalUpgradeCost() == base.GetUpgrade().GetCost(), "buying then upgrading costs the same as recruiting the upgraded creature" );
        }
        check( Troop( Monster::PHOENIX, 1 ).GetTotalUpgradeCost() == Funds(), "non-upgradeable creatures have no upgrade cost" );
        RWStreamBuf snapshot; fheroes2ex::saveScenarioRules( snapshot ); Rules::reset(); fheroes2ex::loadScenarioRules( snapshot );
        check( !snapshot.fail() && Rules::get().upgradeCostDifferenceOnly() && Troop( Monster::ARCHER, 1 ).GetTotalUpgradeCost().gold == 50,
               "upgrade pricing survives saved rules" );
        const auto before = Rules::get().yaml();
        for ( const std::string invalid : { "upgrade_cost_difference_only: sometimes", "upgrade_cost_multiplier: 1" } ) {
            std::string error;
            check( !Rules::loadYaml( "version: 1\neconomy:\n  " + invalid + '\n', error ) && !error.empty() && Rules::get().yaml() == before,
                   "invalid economy settings reject transactionally" );
        }
        load( "version: 1\neconomy:\n  upgrade_cost_difference_only: true\nunits:\n  archer:\n    cost:\n      gold: 200\n      wood: 3\n"
              "  ranger:\n    cost:\n      gold: 150\n      wood: 1\n      crystal: 1\n" );
        const auto mixed = Troop( Monster::ARCHER, 1 ).GetTotalUpgradeCost();
        check( mixed.gold == 0 && mixed.wood == 0 && mixed.crystal == 1, "upgrade differences use overridden costs and cannot refund any resource" );

        world.generateUninitializedMap( 20 );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        load( readSource( "rulesets/exRebalance.yaml" ) );
        Castle castle( 2, 2, Race::KNGT );
        Maps::Map_Format::CastleMetadata data;
        data.customBuildings = true;
        data.builtBuildings = { DWELLING_MONSTER6, DWELLING_UPGRADE6 };
        castle.SetColor( PlayerColor::BLUE );
        castle.loadFromResurrectionMap( data );
        castle.GetArmy().Clean();
        castle.GetArmy().GetTroop( 0 )->Set( Monster::PALADIN, 10 );
        auto & kingdom = world.GetKingdom( PlayerColor::BLUE );
        kingdom.OddFundsResource( kingdom.GetFunds() );
        kingdom.AddFundsResource( Funds( 100, 100, 100, 100, 100, 100, 100000 ) );
        const auto funds = kingdom.GetFunds();
        castle.GetArmy().UpgradeTroops( castle );
        const auto paid = funds - kingdom.GetFunds();
        check( castle.GetArmy().GetCountMonsters( Monster::CRUSADER ) == 10 && paid.gold == 9000 && paid.crystal == 10,
               "actual castle upgrades charge only the gold and crystal differences for the stack" );
        Rules::reset();
        check( Troop( Monster::ARCHER, 1 ).GetTotalUpgradeCost().gold == 100, "resetting rules restores original upgrade prices" );
    }

    void necromancerDwellingPurchases()
    {
        world.generateUninitializedMap( 20 );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        load( readSource( "rulesets/exRebalance.yaml" ) );

        Castle castle( 2, 2, Race::NECR );
        castle.SetColor( PlayerColor::BLUE );
        Maps::Map_Format::CastleMetadata metadata;
        metadata.customBuildings = true;
        metadata.builtBuildings = { BUILD_CASTLE, DWELLING_MONSTER1, DWELLING_MONSTER3 };
        castle.loadFromResurrectionMap( metadata );
        auto & kingdom = castle.GetKingdom();
        kingdom.OddFundsResource( kingdom.GetFunds() );
        const Funds budget( Cost{ 20000, 20, 5, 10, 5, 5, 5 } );
        kingdom.AddFundsResource( budget );
        const Funds mansion( Cost{ 3000, 10, 0, 0, 0, 0, 0 } );
        check( !castle.isBuild( BUILD_THIEVESGUILD ) && castle.BuyBuilding( DWELLING_MONSTER4 ) && kingdom.GetFunds() == budget - mansion,
               "a Necromancer can build the Mansion with a Pyramid and no Thieves' Guild" );

        metadata.builtBuildings = { BUILD_CASTLE, DWELLING_MONSTER1, DWELLING_MONSTER2, BUILD_MAGEGUILD1, DWELLING_MONSTER5 };
        castle.loadFromResurrectionMap( metadata );
        const Funds laboratory( Cost{ 12500, 10, 5, 10, 5, 5, 5 } );
        check( castle.BuyBuilding( DWELLING_MONSTER6 ) && kingdom.GetFunds() == budget - mansion - laboratory,
               "the Laboratory purchase charges 12500 gold and its original resource costs" );
        Rules::reset();
    }

    void gildedStatue()
    {
        world.generateUninitializedMap( 20 );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        auto & kingdom = world.GetKingdom( PlayerColor::BLUE );
        const Funds cost( Cost{ 2000, 0, 0, 5, 0, 0, 0 } );
        const Funds budget( Cost{ 5000, 0, 0, 10, 0, 0, 0 } );
        Castle castle( 2, 2, Race::KNGT );
        castle.SetColor( PlayerColor::BLUE );
        Maps::Map_Format::CastleMetadata metadata;
        metadata.customBuildings = true;
        const std::vector<uint32_t> buildings{ BUILD_CASTLE, BUILD_STATUE, BUILD_TAVERN, BUILD_THIEVESGUILD, BUILD_WELL, BUILD_WEL2, BUILD_MAGEGUILD1,
                                                BUILD_SPEC, BUILD_MARKETPLACE };
        metadata.builtBuildings = buildings;
        castle.loadFromResurrectionMap( metadata );
        kingdom.AddCastle( &castle );
        kingdom.OddFundsResource( kingdom.GetFunds() );
        kingdom.AddFundsResource( budget );

        Rules::reset();
        check( castle.CheckBuyBuilding( BUILD_STATUE, true ) == BuildingStatus::BUILD_DISABLE, "Gilded Statue is opt-in" );
        load( readSource( "rulesets/exRebalance.yaml" ) );
        for ( const uint32_t prerequisite : buildings ) {
            if ( prerequisite == BUILD_CASTLE ) continue;
            metadata.builtBuildings = buildings;
            auto & selected = metadata.builtBuildings;
            selected.erase( std::remove( selected.begin(), selected.end(), prerequisite ), selected.end() );
            castle.loadFromResurrectionMap( metadata );
            check( castle.CheckBuyBuilding( BUILD_STATUE, true ) == BuildingStatus::REQUIRES_BUILD, "Every required building, including Marketplace, gates the upgrade" );
        }

        metadata.builtBuildings = buildings;
        castle.loadFromResurrectionMap( metadata );
        const Funds previousIncome = kingdom.GetIncome( Kingdom::INCOME_CASTLES );
        check( castle.BuyBuilding( BUILD_STATUE, true ) && castle.hasGildedStatue() && kingdom.GetFunds() == budget - cost, "Gilding charges exactly 2000 gold and 5 ore" );
        check( kingdom.GetIncome( Kingdom::INCOME_CASTLES ).gold == previousIncome.gold + 750, "Gilded Statue replaces the ordinary Statue's income" );
        check( castle.CheckBuyBuilding( BUILD_STATUE, true ) == BuildingStatus::ALREADY_BUILT && castle.CheckBuyBuilding( BUILD_CAPTAIN ) == BuildingStatus::NOT_TODAY,
               "Gilding is a one-time construction and consumes the town's build for the day" );

        RWStreamBuf saved;
        saved << castle;
        Castle restored;
        saved >> restored;
        check( !saved.fail() && restored.hasGildedStatue() && restored.GetStringBuilding( BUILD_STATUE ) == "Gilded Statue", "Gilding survives a castle save round trip" );
        kingdom.RemoveCastle( &castle );

        Castle necromancer( 3, 3, Race::NECR );
        necromancer.SetColor( PlayerColor::BLUE );
        auto & selected = metadata.builtBuildings;
        selected.erase( std::remove( selected.begin(), selected.end(), BUILD_TAVERN ), selected.end() );
        necromancer.loadFromResurrectionMap( metadata );
        check( necromancer.CheckBuyBuilding( BUILD_STATUE, true ) == BuildingStatus::ALLOW_BUILD, "Necromancer can gild without a Tavern or Shrine" );
        Rules::reset();
    }

    void petrifySpell()
    {
        world.generateBattleOnlyMap( Maps::Ground::GRASS );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) {
            Players::Get( color )->SetControl( CONTROL_AI );
        }
        load( fheroes2ex::resolveRulesYamlFile( FHEROES2EX_SOURCE_DIR "/rulesets/exCasters.yaml" ) );
        const Spell spell( Spell::PETRIFY );
        check( spell.Level() == 4 && spell.spellPoints() == 12 && spell.isSingleTarget() && spell.isApplyToEnemies() && !spell.isMindInfluence()
                   && !spell.isBuiltinOnly(),
               "Petrify is an enabled level 4 non-mind disabler costing 12 MP" );
        const auto pool = Spell::getAllSpellIdsSuitableForSpellBook( 4 );
        check( std::find( pool.begin(), pool.end(), Spell::PETRIFY ) != pool.end(), "Petrify appears in the level 4 learning pool" );
        Heroes caster( Heroes::MYRA, Race::WZRD );
        caster.SetColor( PlayerColor::BLUE );
        caster.SpellBookActivate();
        caster.LearnSkill( { Skill::Secondary::WISDOM, Skill::Level::EXPERT } );
        caster.AppendSpellToBook( spell );
        check( caster.HaveSpell( spell ), "Petrify can be learned normally" );
        for ( const int monster : { Monster::SKELETON, Monster::GIANT, Monster::TITAN, Monster::EARTH_ELEMENT, Monster::BLACK_DRAGON } ) {
            caster.GetArmy().Clean();
            caster.GetArmy().GetTroop( 0 )->Set( Monster::PEASANT, 10 );
            Army enemies;
            enemies.SetColor( PlayerColor::RED );
            enemies.GetTroop( 0 )->Set( monster, 10 );
            Rand::PCG32 random( 49 );
            Battle::Arena arena( caster.GetArmy(), enemies, 0, false, random );
            auto * target = arena.getDefendingForce().at( 0 );
            const bool immune = monster == Monster::EARTH_ELEMENT || monster == Monster::BLACK_DRAGON;
            check( target->AllowApplySpell( spell, &caster ) != immune, "Petrify bypasses undead/mind restrictions but respects earth and dragon immunities" );
            if ( immune ) {
                continue;
            }
            for ( const int power : { 1, 20 } ) {
                RWStreamBuf skills;
                skills << int32_t{ 0 } << int32_t{ 0 } << int32_t{ 2 } << int32_t{ power };
                skills >> static_cast<Skill::Primary &>( caster );
                Battle::TargetInfo info( target );
                target->ApplySpell( spell, &caster, info );
                check( target->Modes( Battle::SP_STONE ) && target->GetAffectedDuration( Battle::SP_STONE ) == 3,
                       "hero Petrify lasts three rounds independent of Power" );
            }
            for ( int round = 0; round < 3; ++round ) {
                target->NewTurn();
            }
            check( !target->Modes( Battle::SP_STONE ), "Petrify expires after three rounds" );
            caster.GetBagArtifacts().PushArtifact( Artifact::ENCHANTED_HOURGLASS );
            Battle::TargetInfo info( target );
            target->ApplySpell( spell, &caster, info );
            check( target->GetAffectedDuration( Battle::SP_STONE ) == 5, "Hourglass adds two rounds" );
            caster.GetBagArtifacts().PushArtifact( Artifact::WIZARD_HAT );
            target->ApplySpell( spell, &caster, info );
            check( target->GetAffectedDuration( Battle::SP_STONE ) == 15, "Wizard Hat adds ten rounds alongside Hourglass" );
            for ( auto & artifact : caster.GetBagArtifacts() ) {
                artifact = Artifact::UNKNOWN;
            }
            caster.SpellBookActivate();
            target->ApplySpell( spell, nullptr, info, nullptr, 7 );
            check( target->GetAffectedDuration( Battle::SP_STONE ) == 7, "innate Petrify retains configured creature Power" );
            target->ApplySpell( Spell::ANTIMAGIC, nullptr, info );
            check( !target->AllowApplySpell( spell, &caster ), "Anti-Magic still blocks Petrify" );
        }
        Rules::reset();
        check( spell.isBuiltinOnly() && Rules::get().isSpellLearningBanned( Spell::PETRIFY ), "Original rules never generate Petrify as a hero spell" );
    }

    void cyclopsParalysis()
    {
        const std::string preset = readSource( "rulesets/exCasters.yaml" );
        const auto * originalSpell = "version: 1\nunits:\n  cyclops:\n    on_hit_spells:\n      paralyze:\n        chance: 100\n";
        const std::string bypassMagic = std::string( originalSpell ) + "    on_hit_spell_bypass_magic_resistance: true\n";

        const auto attack = []( const std::string & yaml, const int targetId, const bool expected, const bool retaliation = false, const bool antiMagic = false ) {
            World::Get().generateBattleOnlyMap( Maps::Ground::GRASS );
            load( yaml );
            Army attackers, defenders;
            attackers.SetColor( PlayerColor::BLUE );
            defenders.SetColor( PlayerColor::RED );
            attackers.GetTroop( 0 )->Set( retaliation ? targetId : Monster::CYCLOPS, retaliation ? 1 : 10 );
            defenders.GetTroop( 0 )->Set( retaliation ? Monster::CYCLOPS : targetId, retaliation ? 1 : 1000 );
            Rand::PCG32 random( 11 );
            Battle::Arena arena( attackers, defenders, 0, false, random );
            auto * attacker = arena.getAttackingForce().at( 0 );
            auto * defender = arena.getDefendingForce().at( 0 );
            auto * cyclops = retaliation ? defender : attacker;
            auto * target = retaliation ? attacker : defender;
            // Keep wide dragons away from the row boundary so both occupied cells are valid.
            attacker->SetPosition( 46 );
            defender->SetPosition( 47 );
            if ( !retaliation ) {
                defender->SetModes( Battle::TR_RETALIATED );
            }
            if ( antiMagic ) {
                Battle::TargetInfo info( target );
                check( target->ApplySpell( Spell::ANTIMAGIC, nullptr, info ), "apply Anti-Magic to paralysis target" );
            }
            check( !target->AllowApplySpell( Spell::PARALYZE, nullptr ), "ordinary Paralysis still respects target immunity" );
            Heroes castingHero( Heroes::LORDKILBURN, Race::KNGT );
            check( target->GetMagicResist( Spell::PARALYZE, &castingHero, cyclops ) == 100, "hero-cast Paralysis cannot use creature bypass" );
            check( target->GetMagicResist( Spell::BLIND, nullptr, cyclops ) == 100, "bypass applies only to the built-in spell" );
            check( target->AllowApplySpell( Spell::PARALYZE, nullptr, false, cyclops ) == expected, "on-hit paralysis target eligibility" );
            Battle::Command command( Battle::Command::ATTACK, attacker->GetUID(), defender->GetUID(), -1, defender->GetHeadIndex(), -1 );
            arena.ApplyAction( command );
            check( target->isValid() && cyclops->isValid(), "paralysis fixture units survive attack" );
            check( target->Modes( Battle::SP_PARALYZE ) == expected, "actual Cyclops attack/retaliation paralysis: " + std::string( target->GetName() ) );
        };

        for ( const int dragon : { Monster::GREEN_DRAGON, Monster::RED_DRAGON, Monster::BLACK_DRAGON } ) {
            attack( originalSpell, dragon, false );
            attack( bypassMagic, dragon, true );
        }
        for ( const int mindImmune : { Monster::GIANT, Monster::TITAN } ) {
            attack( originalSpell, mindImmune, false );
            attack( bypassMagic, mindImmune, false );
        }
        attack( bypassMagic, Monster::BLACK_DRAGON, true, true );
        attack( bypassMagic, Monster::GIANT, false, false, true );
        attack( bypassMagic, Monster::BONE_DRAGON, false );
        attack( bypassMagic, Monster::EARTH_ELEMENT, false );
        attack( bypassMagic + "  black_dragon:\n    spell_immunities:\n      paralyze: 100\n", Monster::BLACK_DRAGON, false );

        // Test the shipped preset with a guaranteed proc while retaining its bypass choices.
        std::string guaranteedPreset = preset;
        const std::string multi = "    on_hit_spells:\n      paralyze:\n        chance: 15\n      petrify:\n        chance: 15\n";
        const auto chance = guaranteedPreset.find( multi );
        check( chance != std::string::npos, "Cyclops preset proc settings" );
        guaranteedPreset.replace( chance, multi.size(), "    on_hit_spells:\n      paralyze:\n        chance: 100\n      petrify:\n        chance: 0\n" );
        const auto eyeChance = guaranteedPreset.find( "      chance: 10\n      creatures_per_kill: 5" );
        check( eyeChance != std::string::npos, "Cyclops preset Evil Eye setting" );
        guaranteedPreset.replace( eyeChance, std::string( "      chance: 10" ).size(), "      chance: 0" );
        attack( guaranteedPreset, Monster::BLACK_DRAGON, true );
        attack( guaranteedPreset, Monster::TITAN, false );

        load( bypassMagic );
        RWStreamBuf snapshot;
        fheroes2ex::saveScenarioRules( snapshot );
        Rules::reset();
        fheroes2ex::loadScenarioRules( snapshot );
        const auto * restored = Rules::get().unitOverride( Monster::CYCLOPS );
        check( restored && restored->onHitSpellBypassMagicResistance.value_or( false ),
               "on-hit bypass options survive save snapshot" );
        {
            Heroes protectedHero( Heroes::LORDKILBURN, Race::KNGT );
            protectedHero.GetArmy().Reset();
            protectedHero.GetArmy().GetTroop( 0 )->Set( Monster::TITAN, 1 );
            protectedHero.GetBagArtifacts().PushArtifact( Artifact::KINETIC_PENDANT );
            Battle::Unit target( *protectedHero.GetArmy().GetTroop( 0 ), {}, true, 901 );
            target.SetArmy( protectedHero.GetArmy() );
            Troop cyclopsTroop( Monster::CYCLOPS, 1 );
            Battle::Unit cyclops( cyclopsTroop, {}, false, 902 );
            check( !target.AllowApplySpell( Spell::PARALYZE, nullptr, false, &cyclops ), "Kinetic Pendant blocks paralysis despite both bypasses" );
        }
        attack( "version: 1\n", Monster::BLACK_DRAGON, false );
        Rules::reset();
    }

    void knightStrikeProfiles()
    {
        for ( const int id : { Monster::PALADIN, Monster::CRUSADER, Monster::MASTER_SWORDSMAN } ) {
            World::Get().generateBattleOnlyMap( Maps::Ground::GRASS );
            load( readSource( "rulesets/exCasters.yaml" ) );
            Army attackers, defenders;
            attackers.SetColor( PlayerColor::BLUE );
            defenders.SetColor( PlayerColor::RED );
            attackers.GetTroop( 0 )->Set( id, 10 );
            defenders.GetTroop( 0 )->Set( Monster::OGRE_LORD, 1000 );
            Rand::PCG32 random( 81 );
            Battle::Arena arena( attackers, defenders, 0, false, random );
            auto * attacker = arena.getAttackingForce().at( 0 );
            auto * defender = arena.getDefendingForce().at( 0 );
            attacker->SetPosition( 44 );
            defender->SetPosition( 45 );
            // Suppress retaliation so stack losses cannot mask the number of strikes performed.
            defender->SetModes( Battle::TR_RETALIATED );
            const uint32_t strikes = id == Monster::MASTER_SWORDSMAN ? 2 : 1;
            check( attacker->isDoubleAttack() == ( strikes == 2 ), "configured Knight strike count" );
            const auto minDamage = attacker->CalculateMinDamage( *defender );
            const auto maxDamage = attacker->CalculateMaxDamage( *defender );
            const auto hp = defender->GetHitPoints();
            Battle::Command attack( Battle::Command::ATTACK, attacker->GetUID(), defender->GetUID(), -1, defender->GetHeadIndex(), -1 );
            arena.ApplyAction( attack );
            const auto damage = hp - defender->GetHitPoints();
            check( damage >= minDamage * strikes && damage <= maxDamage * strikes, "attack action uses configured number of strikes" );
        }
        Rules::reset();
        check( Monster( Monster::PALADIN ).isAbilityPresent( fheroes2::MonsterAbilityType::DOUBLE_MELEE_ATTACK )
               && Monster( Monster::CRUSADER ).isAbilityPresent( fheroes2::MonsterAbilityType::DOUBLE_MELEE_ATTACK )
               && !Monster( Monster::MASTER_SWORDSMAN ).isAbilityPresent( fheroes2::MonsterAbilityType::DOUBLE_MELEE_ATTACK ), "original strike abilities restored without preset" );
        load( "version: 1\nunits:\n  master_swordsman:\n    abilities:\n      double_melee_attack: true\n" );
        const auto before = Rules::get().yaml();
        std::string error;
        check( !Rules::loadYaml( "version: 1\nunits:\n  paladin:\n    abilities:\n      double_melee_attack: 2\n", error )
               && Rules::get().yaml() == before, "double melee override requires a boolean and rejects transactionally" );
        Rules::reset();
    }

    void restrictedMap()
    {
        load(
            "version: 1\nbans:\n  spells: [fireball, fireblast, lightningbolt, chainlightning, teleport, cure, masscure, resurrect, resurrecttrue, haste, masshaste, slow, massslow, blind, bless, massbless, stoneskin, steelskin, curse, masscurse, holyword, holyshout, antimagic, dispel, massdispel, arrow, berserker, armageddon, elementalstorm, meteorshower, paralyze, hypnotize, coldray, coldring, disruptingray, deathripple, deathwave, dragonslayer, bloodlust, animatedead, mirrorimage, shield, massshield, summoneelement, summonaelement, summonfelement, summonwelement, summongenies, earthquake, viewmines, viewresources, viewartifacts, viewtowns, viewheroes, viewall, identifyhero, summonboat, dimensiondoor, towngate, townportal, visions, haunt, seteguardian, setaguardian, setfguardian, setwguardian]\n  skills: [pathfinding, archery, logistics, scouting, diplomacy, navigation, leadership, wisdom, mysticism, luck, ballistics, eagleeye, necromancy, estates]\n" );
        for ( const int race : { Race::KNGT, Race::BARB, Race::SORC, Race::WRLK, Race::WZRD, Race::NECR } ) {
            MageGuild guild;
            guild.initialize( race, race == Race::WZRD );
            for ( const auto & spell : guild.GetSpells( 5, race == Race::WZRD ) ) {
                check( spell == Spell::NONE, "fully banned Mage Guild contains a spell" );
            }
            // Explicit map assignments override random-generation bans.
            guild.initialize( race, race == Race::WZRD, { { 0, Spell::BLIND } }, {} );
            for ( const auto & spell : guild.GetSpells( 5, race == Race::WZRD ) ) {
                check( spell == Spell::NONE || spell == Spell::BLIND, "only the authored spell may bypass the generation ban" );
            }
            const Skill::SecSkills skills;
            const auto choices = skills.FindSkillsForLevelUp( race, 1, 2 );
            check( !choices.first.isValid() && !choices.second.isValid(), "all skills banned leaves an untrained hero without an offer" );
        }
        RWStreamBuf corrupt;
        corrupt << std::string( "version: 2" );
        fheroes2ex::loadScenarioRules( corrupt );
        check( corrupt.fail() && Rules::get().yaml().empty(), "corrupted rule snapshot accepted" );
    }
}

int main( int, char ** argv )
{
    try {
        Settings::Get().SetProgramPath( argv[0] );
        overridesAndReset();
        bansAndPersistence();
        validation();
        sidecars();
        shippedExample();
        restrictedMap();
        balancePreset();
        artifactAccessAndAdventureBonuses();
        battleBalance();
        battleImmunitiesAndShield();
        wastingStrikeAndRetaliation();
        commandedGhostSettlement();
        activeAdventureBonuses();
        rulesetSelection();
        battleOnlyRulesets();
        armyAbundance();
        knightStrikeProfiles();
        cyclopsParalysis();
        dragonCities();
        cyclopsEvilEye();
        stoneLithLoops();
        tieredSpellSources();
        witchHutSkills();
        customArmyMovementSpeeds();
        movementBonuses();
        dimensionDoorMapSizeLimits();
        upgradeCostRules();
        necromancerDwellingPurchases();
        gildedStatue();
        petrifySpell();
        std::cout << "Scenario rules integration tests passed\n";
        return 0;
    }
    catch ( const std::exception & e ) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
