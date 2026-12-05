// fheroes2ex: class rosters, growth, traits, map customization, mass spells and persistence. GPL-2.0-or-later.
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

#include "army_troop.h"
#include "battle_arena.h"
#include "battle_army.h"
#include "battle_board.h"
#include "battle_command.h"
#include "battle_only.h"
#include "battle_troop.h"
#include "color.h"
#include "game_static.h"
#include "hero_class.h"
#include "heroes.h"
#include "map_format_info.h"
#include "maps_tiles.h"
#include "players.h"
#include "race.h"
#include "rand.h"
#include "rules_yaml.h"
#include "scenario_rules.h"
#include "serialize.h"
#include "settings.h"
#include "skill.h"
#include "spell.h"
#include "world.h"

namespace
{
    using Rules = fheroes2ex::ScenarioRules;
    void check( const bool ok, const std::string & message )
    {
        if ( !ok ) {
            throw std::runtime_error( message );
        }
    }
    void load( const char * name = "exCasters" )
    {
        std::string error;
        check( Rules::loadFile( std::string( FHEROES2EX_SOURCE_DIR ) + "/rulesets/" + name + ".yaml", error ), error );
    }
    void yaml( const std::string & text )
    {
        std::string error;
        check( Rules::loadYaml( text, error ), error );
    }

    struct Profile
    {
        int hero, faction;
        const char * name;
        std::array<int, 4> initial, low, high;
        int skill1, level1, skill2, level2, spell;
    };
    const Profile profiles[]
        = { { Heroes::SIRGALLANTH,
              Race::KNGT,
              "Knight",
              { 2, 2, 1, 1 },
              { 35, 45, 10, 10 },
              { 25, 25, 25, 25 },
              Skill::Secondary::LEADERSHIP,
              1,
              Skill::Secondary::BALLISTICS,
              1,
              Spell::NONE },
            { Heroes::LORDKILBURN,
              Race::KNGT,
              "Cleric",
              { 0, 2, 1, 2 },
              { 10, 40, 10, 40 },
              { 15, 30, 20, 35 },
              Skill::Secondary::WISDOM,
              1,
              Skill::Secondary::LEADERSHIP,
              1,
              Spell::CURE },
            { Heroes::CRAGHACK, Race::BARB, "Barbarian", { 3, 1, 1, 1 }, { 55, 35, 5, 5 }, { 30, 30, 20, 20 }, Skill::Secondary::PATHFINDING, 2, 0, 0, Spell::NONE },
            { Heroes::THUNDAX,
              Race::BARB,
              "Battle Mage",
              { 1, 0, 3, 1 },
              { 25, 10, 45, 20 },
              { 30, 15, 30, 25 },
              Skill::Secondary::WISDOM,
              1,
              Skill::Secondary::PATHFINDING,
              1,
              Spell::BLOODLUST },
            { Heroes::GEM,
              Race::SORC,
              "Sorceress",
              { 0, 0, 2, 3 },
              { 10, 10, 30, 50 },
              { 20, 20, 30, 30 },
              Skill::Secondary::WISDOM,
              1,
              Skill::Secondary::NAVIGATION,
              2,
              Spell::BLESS },
            { Heroes::ASTRA,
              Race::SORC,
              "Warden",
              { 2, 1, 1, 2 },
              { 35, 30, 10, 25 },
              { 30, 25, 20, 25 },
              Skill::Secondary::ARCHERY,
              1,
              Skill::Secondary::SCOUTING,
              1,
              Spell::NONE },
            { Heroes::ARIE,
              Race::WRLK,
              "Warlock",
              { 0, 0, 3, 2 },
              { 10, 10, 50, 30 },
              { 20, 20, 30, 30 },
              Skill::Secondary::WISDOM,
              1,
              Skill::Secondary::SCOUTING,
              2,
              Spell::CURSE },
            { Heroes::ALAMAR,
              Race::WRLK,
              "Overlord",
              { 3, 1, 1, 1 },
              { 45, 30, 15, 10 },
              { 30, 30, 20, 20 },
              Skill::Secondary::LEADERSHIP,
              1,
              Skill::Secondary::SCOUTING,
              1,
              Spell::NONE },
            { Heroes::MYRA, Race::WZRD, "Wizard", { 0, 1, 2, 2 }, { 10, 10, 40, 40 }, { 20, 20, 30, 30 }, Skill::Secondary::WISDOM, 2, 0, 0, Spell::STONESKIN },
            { Heroes::FLINT,
              Race::WZRD,
              "Alchemist",
              { 1, 2, 2, 1 },
              { 25, 40, 20, 15 },
              { 25, 30, 25, 20 },
              Skill::Secondary::WISDOM,
              1,
              Skill::Secondary::LUCK,
              1,
              Spell::STONESKIN },
            { Heroes::SANDRO,
              Race::NECR,
              "Necromancer",
              { 1, 0, 2, 2 },
              { 15, 15, 35, 35 },
              { 25, 25, 25, 25 },
              Skill::Secondary::WISDOM,
              1,
              Skill::Secondary::NECROMANCY,
              1,
              Spell::HASTE },
            { Heroes::ZOM, Race::NECR, "Death Knight", { 2, 2, 1, 1 }, { 35, 35, 15, 15 }, { 30, 30, 20, 20 }, Skill::Secondary::NECROMANCY, 2, 0, 0, Spell::NONE } };

    void rosterAndDefaults()
    {
        load();
        check( Rules::get().heroClasses().size() == 12, "Twelve configurable classes" );
        const int alternate[6][4]
            = { { Heroes::DIMITRY, Heroes::GVENNETH, Heroes::LORDKILBURN, Heroes::TYRO }, { Heroes::ERGON, Heroes::JACLYN, Heroes::THUNDAX, Heroes::FINEOUS },
                { Heroes::ARIEL, Heroes::TROYAN, Heroes::VATAWNA, Heroes::ASTRA },        { Heroes::ALAMAR, Heroes::KASTORE, Heroes::WRATHMONT, Heroes::CRODO },
                { Heroes::MANDIGAL, Heroes::FLINT, Heroes::WILFREY, Heroes::MYRINI },     { Heroes::RIALDO, Heroes::ZOM, Heroes::DARLANA, Heroes::CHARITY } };
        for ( int faction = 0; faction < 6; ++faction ) {
            int count = 0;
            for ( int id = faction * 9 + 1; id <= faction * 9 + 9; ++id ) {
                bool isAlternate = false;
                for ( const int alt : alternate[faction] ) {
                    isAlternate |= alt == id;
                }
                Heroes hero( id, profiles[faction * 2].faction );
                const auto & expected = profiles[faction * 2 + isAlternate];
                check( hero.getClassName() == std::string( expected.name ) && hero.GetRace() == expected.faction,
                       "Correct class and native faction for " + std::string( hero.GetName() ) );
                check( std::array<int, 4>{ hero.GetAttack(), hero.GetDefense(), hero.GetPower(), hero.GetKnowledge() } == expected.initial,
                       "Class starting primary stats" );
                check( hero.GetLevelSkill( expected.skill1 ) == expected.level1 && hero.GetSecondarySkills().Count() == ( expected.skill2 ? 2 : 1 ),
                       "Exact initial skills, including advanced-only Death Knight" );
                if ( expected.skill2 ) {
                    check( hero.GetLevelSkill( expected.skill2 ) == expected.level2, "Second initial skill" );
                }
                check( hero.HaveSpellBook() == ( expected.spell != Spell::NONE ), "Starting spellbook belongs to class" );
                if ( expected.spell ) {
                    check( hero.HaveSpell( expected.spell ), "Class starting spell" );
                }
                check( hero.GetArmy().GetTroop( 0 )->GetRace() == expected.faction, "Starting troops still follow faction" );
                count += isAlternate;
            }
            check( count == 4, "Four alternate and five original heroes in each faction" );
        }
        Heroes campaign( Heroes::SOLMYR, Race::WZRD );
        check( campaign.getClassName() == std::string( "Wizard" ), "Unassigned campaign heroes use original faction class" );
        Heroes alteredRace( Heroes::ALAMAR, Race::KNGT );
        check( alteredRace.getClassName() == std::string( "Knight" ), "Map-authored native faction takes precedence over incompatible roster assignment" );
        for ( const auto & expected : profiles ) {
            for ( const int level : { 9, 10 } ) {
                std::array<int, 4> counts{};
                Heroes hero( expected.hero, expected.faction );
                for ( uint32_t seed = 0; seed < 3000; ++seed ) {
                    ++counts[hero.LevelUp( expected.faction, level, seed, &hero.getHeroClass()->properties ) - 1];
                }
                for ( size_t stat = 0; stat < 4; ++stat ) {
                    const auto & weights = level == 9 ? expected.low : expected.high;
                    check( std::abs( counts[stat] / 30.0 - weights[stat] ) < 4.0, "Class growth distribution and level-10 boundary" );
                }
            }
        }
        load( "exRebalance" );
        Heroes vanilla( Heroes::LORDKILBURN, Race::KNGT );
        check( !vanilla.getHeroClass() && vanilla.GetAttack() == 2 && !vanilla.HaveSpellBook(), "Base tier retains original heroes" );
        check( Rules::get().isSpellBanned( Spell::MASSSTONESKIN ) && Rules::get().isSpellBanned( Spell::MASSBLOODLUST ), "Base tier has no new mass spells" );
        load( "exUnlimited" );
        check( Heroes( Heroes::THUNDAX, Race::BARB ).getClassName() == std::string( "Battle Mage" ), "Unlimited inherits classes" );
    }

    void skillOffersAndCosts()
    {
        load();
        Heroes cleric( Heroes::LORDKILBURN, Race::KNGT ), mage( Heroes::THUNDAX, Race::BARB ), warden( Heroes::ASTRA, Race::SORC );
        auto & clericSkills = cleric.GetSecondarySkills();
        clericSkills.AddSkill( { Skill::Secondary::SCOUTING, 1 } );
        auto & wardenSkills = warden.GetSecondarySkills();
        wardenSkills.AddSkill( { Skill::Secondary::LOGISTICS, 1 } );
        bool wardenCanMissWisdom = false;
        for ( uint32_t seed = 0; seed < 100; ++seed ) {
            const auto offer = clericSkills.FindSkillsForLevelUp( Race::KNGT, seed, seed + 1, cleric.getHeroClass() );
            check( offer.first.Skill() == Skill::Secondary::WISDOM, "Cleric gets magic-class Wisdom guarantee despite Knight faction" );
            const auto mightOffer = wardenSkills.FindSkillsForLevelUp( Race::SORC, seed, seed + 1, warden.getHeroClass() );
            wardenCanMissWisdom |= mightOffer.first.Skill() != Skill::Secondary::WISDOM;
            check( offer.first.Skill() != Skill::Secondary::DIPLOMACY && offer.second.Skill() != Skill::Secondary::DIPLOMACY,
                   "Class weights still honor independent bans" );
        }
        check( wardenCanMissWisdom, "Warden has no magic-class guarantee despite Sorceress faction" );
        auto c = cleric.getHeroClass()->properties.weightsOfSecondarySkills;
        auto b = mage.getHeroClass()->properties.weightsOfSecondarySkills;
        check( c.wisdom == 5 && c.mysticism == 4 && c.leadership == 4 && c.diplomacy == 3, "Final Cleric weights" );
        check( b.archery == 5 && b.pathfinding == 4 && b.wisdom == 4 && b.mysticism == 1, "Final Battle Mage weights" );
        check( Spell( Spell::CURE ).spellPoints( &cleric ) == 5 && Spell( Spell::MASSCURE ).spellPoints( &cleric ) == 12, "Cleric costs" );
        check( Spell( Spell::BLOODLUST ).spellPoints( &mage ) == 2 && Spell( Spell::MASSBLOODLUST ).spellPoints( &mage ) == 9, "Battle Mage costs" );
        Heroes sorc( Heroes::GEM, Race::SORC ), warlock( Heroes::ARIE, Race::WRLK ), wizard( Heroes::MYRA, Race::WZRD ), necro( Heroes::SANDRO, Race::NECR );
        check( Spell( Spell::BLESS ).spellPoints( &sorc ) == 2 && Spell( Spell::MASSBLESS ).spellPoints( &sorc ) == 9, "Sorceress costs" );
        check( Spell( Spell::ARROW ).spellPoints( &warlock ) == 2 && Spell( Spell::LIGHTNINGBOLT ).spellPoints( &warlock ) == 6
                   && Spell( Spell::FIREBALL ).spellPoints( &warlock ) == 12 && Spell( Spell::HASTE ).spellPoints( &warlock ) == 3,
               "Warlock discount applies only to level 1-2 damage" );
        for ( const auto [id, cost] :
              { std::pair<int, int>{ Spell::STONESKIN, 2 }, { Spell::STEELSKIN, 4 }, { Spell::SHIELD, 2 }, { Spell::MASSSHIELD, 5 }, { Spell::MASSSTONESKIN, 9 } } ) {
            check( Spell( id ).spellPoints( &wizard ) == static_cast<uint32_t>( cost ), "Wizard protection costs" );
        }
        check( Spell( Spell::HASTE ).spellPoints( &necro ) == 2 && Spell( Spell::MASSHASTE ).spellPoints( &necro ) == 7, "Necromancer costs" );
        cleric.SetSpellPoints( 5 );
        check( cleric.CanCastSpell( Spell::CURE ), "Discount is used by mana eligibility" );
        cleric.SpellCasted( Spell::CURE );
        check( cleric.GetSpellPoints() == 0, "Discount is used by actual mana payment" );
        yaml(
            "version: 1\nhero_classes:\n  custom:\n    faction: warlock\n    default: true\n    low_level_damage_discount: 10\n    skill_weights:\n      diplomacy: 255\nspell_overrides:\n  arrow:\n    mana_cost: 1\n" );
        Heroes custom( Heroes::ARIE, Race::WRLK );
        check( Spell( Spell::ARROW ).spellPoints( &custom ) == 1, "Discounts clamp to one MP" );
        bool offeredDiplomacy = false;
        for ( uint32_t seed = 0; seed < 100; ++seed ) {
            const auto offers = custom.GetSecondarySkills().FindSkillsForLevelUp( Race::WRLK, seed, seed + 1, custom.getHeroClass() );
            offeredDiplomacy |= offers.first.Skill() == Skill::Secondary::DIPLOMACY || offers.second.Skill() == Skill::Secondary::DIPLOMACY;
        }
        check( offeredDiplomacy, "Class skill tables work without the preset's Diplomacy ban" );
        yaml(
            "version: 1\nhero_classes:\n  custom:\n    faction: barbarian\n    default: true\n    growth_boundary: 3\n    growth_low: [0, 0, 100, 0]\n    growth_high: [0, 0, 0, 100]\n" );
        Heroes leveling( Heroes::THUNDAX, Race::BARB );
        leveling.IncreaseExperience( Heroes::GetExperienceFromLevel( 1 ) - leveling.GetExperience(), true );
        check( leveling.GetPower() == 2 && leveling.GetKnowledge() == 1, "Actual hero level-up uses class growth" );
        leveling.IncreaseExperience( Heroes::GetExperienceFromLevel( 2 ) - leveling.GetExperience(), true );
        check( leveling.GetPower() == 2 && leveling.GetKnowledge() == 2, "Actual hero level-up switches at configured class boundary" );
    }

    void armyTraits()
    {
        world.generateBattleOnlyMap( Maps::Ground::GRASS );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) {
            Players::Get( color )->SetControl( CONTROL_AI );
        }
        load();
        struct Bonus
        {
            int hero, race, unit, attack, defense;
        };
        const Bonus cases[] = { { Heroes::SIRGALLANTH, Race::KNGT, Monster::PEASANT, 0, 1 }, { Heroes::SIRGALLANTH, Race::KNGT, Monster::ARCHER, 0, 0 },
                                { Heroes::SIRGALLANTH, Race::KNGT, Monster::ROC, 0, 0 },     { Heroes::SIRGALLANTH, Race::KNGT, Monster::OGRE, 0, 1 },
                                { Heroes::CRAGHACK, Race::BARB, Monster::CYCLOPS, 1, 0 },    { Heroes::CRAGHACK, Race::BARB, Monster::TROLL, 0, 0 },
                                { Heroes::ASTRA, Race::SORC, Monster::TITAN, 1, 0 },         { Heroes::ASTRA, Race::SORC, Monster::SPRITE, 0, 0 },
                                { Heroes::ALAMAR, Race::WRLK, Monster::GRIFFIN, 0, 1 },      { Heroes::ALAMAR, Race::WRLK, Monster::MINOTAUR, 0, 0 },
                                { Heroes::FLINT, Race::WZRD, Monster::HALFLING, 0, 1 },      { Heroes::FLINT, Race::WZRD, Monster::STEEL_GOLEM, 0, 0 },
                                { Heroes::ZOM, Race::NECR, Monster::SKELETON, 1, 0 },        { Heroes::ZOM, Race::NECR, Monster::BONE_DRAGON, 1, 0 },
                                { Heroes::ZOM, Race::NECR, Monster::ZOMBIE, 0, 0 } };
        for ( const auto & test : cases ) {
            Heroes hero( test.hero, test.race );
            hero.SetColor( PlayerColor::BLUE );
            hero.GetArmy().Clean();
            hero.GetArmy().GetTroop( 0 )->Set( test.unit, 10 );
            const auto * troop = hero.GetArmy().GetTroop( 0 );
            check( troop->GetAttack() == Monster( test.unit ).GetAttack() + hero.GetAttack() + test.attack, "Army class Attack bonus" );
            check( troop->GetDefense() == Monster( test.unit ).GetDefense() + hero.GetDefense() + test.defense, "Army class Defense bonus" );
            Army opponent;
            opponent.SetColor( PlayerColor::RED );
            opponent.GetTroop( 0 )->Set( Monster::PEASANT, 10 );
            Rand::PCG32 random( 17 );
            Battle::Arena arena( hero.GetArmy(), opponent, 0, false, random );
            const auto * unit = arena.getAttackingForce().at( 0 );
            check( unit->GetAttack() == troop->GetAttack() && unit->GetDefense() == troop->GetDefense(), "Bonuses agree in army UI and battle" );
        }
        yaml( "version: 1\nhero_classes:\n  custom:\n    faction: knight\n    default: true\n    army_bonuses:\n      peasant:\n        attack: 7\n" );
        Heroes custom( Heroes::SIRGALLANTH, Race::KNGT );
        check( custom.getHeroClass()->armyBonus( Monster( Monster::PEASANT ) ).attack == 7, "Army traits are configurable for arbitrary classes and units" );
    }

    void massSpellsAndPersistence()
    {
        world.generateBattleOnlyMap( Maps::Ground::GRASS );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) {
            Players::Get( color )->SetControl( CONTROL_AI );
        }
        load();
        Heroes caster( Heroes::MYRA, Race::WZRD );
        caster.SetColor( PlayerColor::BLUE );
        caster.GetArmy().Clean();
        caster.GetArmy().GetTroop( 0 )->Set( Monster::PEASANT, 10 );
        caster.GetArmy().GetTroop( 1 )->Set( Monster::ARCHER, 10 );
        caster.GetArmy().GetTroop( 2 )->Set( Monster::ORC, 10 );
        Army enemies;
        enemies.SetColor( PlayerColor::RED );
        enemies.GetTroop( 0 )->Set( Monster::OGRE, 100 );
        Rand::PCG32 random( 45 );
        Battle::Arena arena( caster.GetArmy(), enemies, 0, false, random );
        auto * one = arena.getAttackingForce().at( 0 );
        auto * two = arena.getAttackingForce().at( 1 );
        auto * three = arena.getAttackingForce().at( 2 );
        auto * enemy = arena.getDefendingForce().at( 0 );
        Battle::TargetInfo target( two );
        two->ApplySpell( Spell::STEELSKIN, &caster, target );
        Battle::TargetInfo third( three );
        three->ApplySpell( Spell::ANTIMAGIC, &caster, third );
        auto targets = arena.GetTargetsForSpell( &caster, Spell::MASSSTONESKIN, -1 );
        check( targets.size() == 1 && targets.front().defender == one, "Mass Stoneskin targets allies without downgrading Steelskin or bypassing Anti-Magic" );
        const auto defense = one->GetDefense();
        one->ApplySpell( Spell::MASSSTONESKIN, &caster, targets.front() );
        check( one->GetDefense() == defense + 3 && one->GetAffectedDuration( Battle::SP_STONESKIN ) == static_cast<uint32_t>( caster.GetPower() ),
               "Mass Stoneskin uses normal defense and duration" );
        targets = arena.GetTargetsForSpell( &caster, Spell::MASSBLOODLUST, -1 );
        check( targets.size() == 2, "Mass Bloodlust targets all eligible allies only" );
        const auto attack = one->GetAttack();
        for ( auto & info : targets ) {
            info.defender->ApplySpell( Spell::MASSBLOODLUST, &caster, info );
        }
        check( one->GetAttack() == attack + 3 && two->Modes( Battle::SP_BLOODLUST ) && !enemy->Modes( Battle::SP_BLOODLUST ),
               "Mass Bloodlust attack bonus and allegiance" );
        check( one->GetAffectedDuration( Battle::SP_BLOODLUST ) == 3, "Mass Bloodlust has fixed three-round duration" );
        check( Spell( Spell::MASSSTONESKIN ).Level() == 3 && Spell( Spell::MASSBLOODLUST ).Level() == 3 && Spell( Spell::MASSSTONESKIN ).spellPoints() == 12,
               "New spell levels and baseline costs" );
        RWStreamBuf rules;
        fheroes2ex::saveScenarioRules( rules );
        RWStreamBuf hero;
        hero << caster;
        Rules::reset();
        fheroes2ex::loadScenarioRules( rules );
        Heroes restored;
        hero >> restored;
        check( !hero.fail() && !rules.fail() && restored.getClassName() == std::string( "Wizard" ) && Spell( Spell::MASSSTONESKIN ).spellPoints( &restored ) == 9,
               "Rules and hero serialization retain class and new spell behavior" );
    }

    void mapCustomizationAndValidation()
    {
        world.generateBattleOnlyMap( Maps::Ground::GRASS );
        load();
        auto * hero = world.GetHeroes( Heroes::LORDKILBURN );
        Maps::Map_Format::HeroMetadata metadata;
        metadata.race = Race::KNGT;
        metadata.customAttack = 17;
        metadata.customDefense = 19;
        metadata.secondarySkill[0] = Skill::Secondary::SCOUTING;
        metadata.secondarySkillLevel[0] = 3;
        hero->applyHeroMetadata( metadata, false, false );
        check( hero->getClassName() == std::string( "Cleric" ) && hero->GetAttack() == 17 && hero->GetDefense() == 19
                   && hero->GetLevelSkill( Skill::Secondary::SCOUTING ) == 3,
               "Map-authored custom stats and skills survive class defaults" );
        const auto before = Rules::get().yaml();
        const std::string invalid[] = { "hero_classes:\n  bad:\n    faction: all\n",
                                        "hero_classes:\n  bad:\n    faction: knight\n    growth_low: [20,20,20,20]\n",
                                        "hero_classes:\n  bad:\n    faction: knight\n    starting_stats: [1,2,0,1]\n",
                                        "hero_classes:\n  bad:\n    faction: knight\n    skill_weights:\n      madeup: 1\n",
                                        "hero_classes:\n  bad:\n    faction: knight\n    heroes: [not_a_hero]\n",
                                        "hero_classes:\n  bad:\n    faction: knight\n    spell_costs:\n      cure: 0\n",
                                        "hero_classes:\n  one:\n    faction: knight\n    default: true\n  two:\n    faction: knight\n    default: true\n",
                                        "hero_classes:\n  one:\n    faction: knight\n    heroes: [tyro]\n  two:\n    faction: knight\n    heroes: [tyro]\n" };
        for ( const auto & fragment : invalid ) {
            std::string error;
            check( !Rules::loadYaml( "version: 1\n" + fragment, error ) && !error.empty() && Rules::get().yaml() == before,
                   "Invalid class definitions reject transactionally" );
        }
        Battle::Only setup;
        auto & settings = Settings::Get();
        const auto old = settings.getDefaultRuleset();
        settings.setDefaultRuleset( "exCasters.yaml" );
        world.generateBattleOnlyMap( Maps::Ground::GRASS );
        std::string error;
        check( setup.prepareRules( error ), error );
        const auto * fresh = world.GetHeroes( Heroes::LORDKILBURN );
        check( fresh->GetAttack() == 0 && fresh->HaveSpellBook() && fresh->GetLevelSkill( Skill::Secondary::WISDOM ) == 1,
               "Battle Only applies class defaults after world reset" );
        const auto * campaign = world.GetHeroes( Heroes::ROLAND );
        check( campaign->GetLevel() > 1 && campaign->getTotalPrimarySkillLevel() == 5 + campaign->GetLevel() - 1,
               "Battle Only preserves campaign experience and rebuilds all primary gains" );
        check( setup.setRuleset( "original", error ), error );
        check( world.GetHeroes( Heroes::LORDKILBURN )->GetAttack() == 2 && !world.GetHeroes( Heroes::LORDKILBURN )->HaveSpellBook(),
               "Battle Only ruleset changes rebase untouched hero defaults" );
        check( setup.setRuleset( "exCasters.yaml", error ), error );
        auto * edited = world.GetHeroes( Heroes::LORDKILBURN );
        check( edited->GetAttack() == 0 && edited->HaveSpell( Spell::CURE ), "Battle Only selector applies Cleric starter" );
        edited->IncreasePrimarySkill( Skill::Primary::ATTACK );
        check( setup.setRuleset( "original", error ) && edited->GetAttack() == 1 && edited->HaveSpellBook(), "Battle Only ruleset changes preserve customized heroes" );
        settings.setDefaultRuleset( old );
        Rules::reset();
    }
}
int main()
{
    try {
        Settings::Get().SetProgramPath( FHEROES2EX_SOURCE_DIR "/fheroes2ex" );
        std::cout << "Rosters and defaults" << std::endl;
        rosterAndDefaults();
        std::cout << "Skill offers and costs" << std::endl;
        skillOffersAndCosts();
        std::cout << "Army traits" << std::endl;
        armyTraits();
        std::cout << "Mass spells and persistence" << std::endl;
        massSpellsAndPersistence();
        std::cout << "Map customization and validation" << std::endl;
        mapCustomizationAndValidation();
        std::cout << "Hero classes, mass buffs, map customization and persistence passed\n";
        return 0;
    }
    catch ( const std::exception & error ) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
