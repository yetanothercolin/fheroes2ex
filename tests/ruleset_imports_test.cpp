// fheroes2ex: ruleset inheritance, preset boundaries and portable saves. GPL-2.0-or-later.
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

#include "castle.h"
#include "heroes.h"
#include "maps.h"
#include "monster.h"
#include "payment.h"
#include "race.h"
#include "rules_yaml.h"
#include "ruleset_catalog.h"
#include "scenario_rules.h"
#include "serialize.h"
#include "settings.h"
#include "skill.h"
#include "spell.h"

namespace
{
    using Rules = fheroes2ex::ScenarioRules;
    using Node = fheroes2ex::YamlNode;

    void check( const bool condition, const std::string & message )
    {
        if ( !condition ) {
            throw std::runtime_error( message );
        }
    }

    struct Fixture
    {
        std::filesystem::path path
            = std::filesystem::temp_directory_path() / ( "fheroes2ex-imports-" + std::to_string( std::chrono::steady_clock::now().time_since_epoch().count() ) );
        Fixture()
        {
            std::filesystem::create_directories( path );
        }
        ~Fixture()
        {
            std::filesystem::remove_all( path );
        }

        std::filesystem::path write( const std::string & name, const std::string & yaml ) const
        {
            const auto file = path / name;
            std::filesystem::create_directories( file.parent_path() );
            std::ofstream output( file );
            output << yaml;
            check( bool( output ), "Cannot write fixture " + name );
            return file;
        }
    };

    void load( const std::filesystem::path & path )
    {
        std::string error;
        check( Rules::loadFile( path.string(), error ), error );
    }

    bool sameTree( const Node & a, const Node & b )
    {
        if ( a.type != b.type || a.scalar != b.scalar || a.mapping.size() != b.mapping.size() || a.sequence.size() != b.sequence.size() ) {
            return false;
        }
        for ( const auto & [key, value] : a.mapping ) {
            const auto match = b.mapping.find( key );
            if ( match == b.mapping.end() || !sameTree( value, match->second ) ) {
                return false;
            }
        }
        for ( size_t i = 0; i < a.sequence.size(); ++i ) {
            if ( !sameTree( a.sequence[i], b.sequence[i] ) ) {
                return false;
            }
        }
        return true;
    }

    void precedenceAndPersistence()
    {
        Fixture fixture;
        fixture.write(
            "base.yaml",
            "version: 1\nunits:\n  Veteran Pikeman:\n    defense: 10\n    hit_points: 24\n    cost:\n      GOLD: 300\n      Crystal: 1\nbans:\n  spells: [slow]\n  skills: [diplomacy]\nbuildings:\n  Knight:\n    Dwelling Monster 3:\n      cost:\n        Gold: 1200\n        Wood: 5\n      requires: [dwelling_monster1]\nskills:\n  Eagle Eye:\n    enabled: true\n" );
        fixture.write(
            "nested/second.yml",
            "import: [../base.yaml]\nunits:\n  veteran_pikeman:\n    hit_points: 25\n    cost:\n      gold: 325\nspell_overrides:\n  cure:\n    power_multiplier: 20\nbans:\n  spells: [blind]\n" );
        fixture.write( "third.yaml", "version: 1\nunits:\n  VETERAN-PIKEMAN:\n    hit_points: 26\nspell_overrides:\n  CURE:\n    mana_cost: 7\n" );
        const auto root = fixture.write(
            "game.yaml",
            "import: [nested/second.yml, third]\nunits:\n  veteran pikeman:\n    cost:\n      gold: 350\nbans:\n  spells: []\nbuildings:\n  KNIGHT:\n    dwelling_monster3:\n      cost:\n        gold: 1500\n      requires: []\nskills:\n  eagle_eye:\n    enabled: false\n" );
        load( root );
        const Monster veteran( Monster::VETERAN_PIKEMAN );
        check( veteran.GetDefense() == 10 && veteran.GetHitPoints() == 26, "Later imports override earlier fields while retaining inherited stats" );
        check( veteran.GetCost().gold == 350 && veteran.GetCost().crystal == 1, "Local fields override imports, matching normalized unit/resource identities" );
        const auto cost = PaymentConditions::BuyBuilding( Race::KNGT, DWELLING_MONSTER3 );
        check( cost.gold == 1500 && cost.wood == 5, "Building and faction identities merge recursively" );
        check( Rules::get().buildingRequirements( Race::KNGT, DWELLING_MONSTER3, BUILD_WELL ) == 0, "An empty list clears inherited prerequisites" );
        check( Rules::get().bannedSpells().empty() && Rules::get().isSkillBanned( Skill::Secondary::DIPLOMACY ),
               "Lists replace rather than append; unrelated inherited bans remain" );
        check( Spell( Spell::CURE ).Restore() == 20 && Spell( Spell::CURE ).spellPoints() == 7, "Separate imports merge fields of the same spell" );
        const auto snapshot = Rules::get().yaml();
        check( fheroes2ex::parseRulesYaml( snapshot ).mapping.count( "import" ) == 0, "Snapshots contain no unresolved imports" );
        RWStreamBuf saved;
        fheroes2ex::saveScenarioRules( saved );
        fixture.write( "base.yaml", "version: 1\n" );
        std::filesystem::remove( root );
        std::filesystem::remove( fixture.path / "nested/second.yml" );
        Rules::reset();
        fheroes2ex::loadScenarioRules( saved );
        check( !saved.fail() && Rules::get().yaml() == snapshot && Monster( Monster::VETERAN_PIKEMAN ).GetHitPoints() == 26,
               "Saved resolved rules survive changed and missing source files" );
        fixture.write( "validation.yaml", "import: [third]\nunits:\n  peasant:\n    hit_points: 12\n" );
        std::string error;
        check( Rules::validateFile( ( fixture.path / "validation.yaml" ).string(), error ) && Rules::get().yaml() == snapshot,
               "Import validation leaves active rules and monster data untouched" );
        check( Monster( Monster::PEASANT ).GetHitPoints() != 12, "Validation does not apply imported monster data" );
    }

    void failuresAreTransactional()
    {
        Fixture fixture;
        const auto base = fixture.write( "base.yaml", "version: 1\nunits:\n  peasant:\n    hit_points: 9\n" );
        load( base );
        const auto before = Rules::get().yaml();
        const auto rejects = [&]( const std::string & name, const std::string & yaml, const std::string & diagnostic ) {
            const auto file = fixture.write( name, yaml );
            std::string error;
            check( !Rules::loadFile( file.string(), error ) && error.find( diagnostic ) != std::string::npos, name + ": unexpected error: " + error );
            check( Rules::get().yaml() == before && Monster( Monster::PEASANT ).GetHitPoints() == 9, "Failed imports must retain active rules" );
        };
        rejects( "missing.yaml", "import: [not-present]\n", "Cannot find imported ruleset" );
        rejects( "scalar.yaml", "import: base\n", "Expected a sequence" );
        rejects( "no-version.yaml", "import: []\n", "Expected version: 1" );
        rejects( "extension.yaml", "import: [base.txt]\n", "YAML ruleset" );
        rejects( "empty-name.yaml", "import: ['']\n", "Empty ruleset import" );
        fixture.write( "loop.yml", "import: [cycle.yaml]\n" );
        rejects( "cycle.yaml", "import: [./loop.yml]\n", "Cyclic ruleset import" );
        rejects( "self.yaml", "import: [./self.yaml]\n", "Cyclic ruleset import" );
        fixture.write( "same.yaml", "version: 1\n" );
        fixture.write( "same.yml", "version: 1\n" );
        rejects( "ambiguous.yaml", "import: [same]\n", "Ambiguous ruleset import" );
        rejects( "bad-version.yaml", "import: [base]\nversion: 2\n", "Expected version: 1" );
        fixture.write( "future.yaml", "version: 2\n" );
        rejects( "bad-parent.yaml", "import: [future]\nversion: 1\n", "Expected version: 1" );
        fixture.write( "malformed.yaml", "version: 1\nunits:\n\tbad: 1\n" );
        rejects( "bad-yaml.yaml", "import: [malformed]\n", "Tabs" );
        rejects( "bad-field.yaml", "import: [base]\nunits:\n  peasant:\n    health: 12\n", "health" );
        rejects( "bad-type.yaml", "import: [base]\nunits:\n  peasant: []\n", "Expected a mapping" );
        rejects( "duplicates.yaml", "import: [base]\nunits:\n  PEASANT:\n    hit_points: 10\n  Peasant:\n    defense: 4\n", "Duplicate identifier" );
        rejects( "large.yaml", "version: 1\n#" + std::string( 65536, 'a' ), "64 KiB" );
        for ( int i = 0; i < 17; ++i ) {
            fixture.write( "depth" + std::to_string( i ) + ".yaml", i == 16 ? "version: 1\n" : "import: [depth" + std::to_string( i + 1 ) + "]\n" );
        }
        rejects( "depth-root.yaml", "import: [depth0]\n", "nesting exceeds" );
        std::string repeated = "import: [base";
        for ( int i = 0; i < 64; ++i ) {
            repeated += ", base";
        }
        rejects( "many.yaml", repeated + "]\n", "graph exceeds" );
        fixture.write( "large-a.yaml", "version: 1\na: " + std::string( 40000, 'a' ) + "\n" );
        fixture.write( "large-b.yaml", "version: 1\nb: " + std::string( 40000, 'b' ) + "\n" );
        rejects( "large-merged.yaml", "import: [large-a, large-b]\n", "Resolved rules" );
        std::string error;
        check( !Rules::loadYaml( "version: 1\nimport: [base]\n", error ) && error.find( "loading a rules file" ) != std::string::npos && Rules::get().yaml() == before,
               "In-memory snapshots cannot have unresolved file imports" );
        load( fixture.write( "explicit.yaml", "import: [same.yml]\n" ) );
        check( Rules::get().bannedSpells().empty(), "Explicit extensions disambiguate imports" );
    }

    void bundledTiers()
    {
        const auto catalog = fheroes2ex::discoverRulesets( { FHEROES2EX_SOURCE_DIR "/rulesets" } );
        check( catalog.size() == 4 && catalog.front().id == "original", "Ship exactly the three presets and Original" );
        Fixture fixture;
        Node previous;
        const std::string tiers[] = { "exRebalance", "exCasters", "exUnlimited" };
        for ( size_t tier = 0; tier < 3; ++tier ) {
            const auto & name = tiers[tier];
            const auto found = std::find_if( catalog.begin(), catalog.end(), [&]( const auto & entry ) { return entry.id == name + ".yaml"; } );
            check( found != catalog.end() && found->name == name, "Dropdown preserves preset spelling: " + name );
            // Scenario sidecars resolve bare catalog names, without copying the preset beside the map.
            const auto sidecar = fixture.write( "SCENARIO.yml", "import: [" + name + "]\n" );
            load( sidecar );
            check( Rules::get().isSkillEnabled( Skill::Secondary::EAGLE_EYE ) == ( tier == 0 )
                       && Rules::get().isSkillEnabled( Skill::Secondary::DIVINATION ) == ( tier >= 1 ),
                   "Caster tiers replace Eagle Eye offers with Divination" );
            check( Rules::get().extendedArtifactCombinations() == ( tier == 2 ), "Only exUnlimited enables extended artifact recipes" );
            check( !Rules::get().ultimateArtifactsVanishOnDefeat(), "All ex tiers allow capturing defeated heroes' ultimate artifacts" );
            check( Rules::get().isUnitEnabled( Monster::FROST_WYRM ) == ( tier == 2 ), "Only exUnlimited enables Frost Wyrms" );
            check( Monster( Monster::OGRE ).GetHitPoints() == 50 && Monster( Monster::OGRE_LORD ).GetHitPoints() == 75,
                   "All ex tiers inherit the Ogre and Ogre Lord health increases" );
            check( Rules::get().movementPercent( Maps::LARGE ) == ( tier == 0 ? 100 : 125 )
                       && Rules::get().movementPercent( Maps::XLARGE ) == ( tier == 0 ? 100 : 150 ),
                   "Larger maps grant movement bonuses in the caster tiers" );
            size_t casters = 0;
            for ( int id = Monster::PEASANT; id <= Monster::WATER_ELEMENT; ++id ) {
                const auto * unit = Rules::get().unitOverride( id );
                if ( unit && unit->spellcasting ) {
                    ++casters;
                }
            }
            check( casters == ( tier == 0 ? 0 : 11 ), "Active spellcasters appear only in the two caster tiers" );
            for ( const int id : { Monster::CAVALRY, Monster::CHAMPION } ) {
                const auto * unit = Rules::get().unitOverride( id );
                check( unit && unit->openingBuff && unit->openingBuff->name == "Charge" && unit->openingBuff->selfOnly,
                       "All ex tiers include self-only Charge for both Cavalry and Champions" );
            }
            check( Monster( Monster::PEASANT ).GetHitPoints() == 3 && Monster( Monster::CRUSADER ).GetDamageMin() == 35, "Each tier includes the balance stats" );
            const auto * ogre = Rules::get().unitOverride( Monster::OGRE_LORD );
            check( ogre && !ogre->spellcasting && ogre->onHitSpells && ogre->onHitSpells->count( Spell::BLOODLUST ) && ogre->onHitSpells->at( Spell::BLOODLUST ).chance == 30,
                   "Ogre Bloodlust remains a passive proc in all tiers" );
            check( Rules::get().unitOverride( Monster::PHOENIX )->returning == 10 && Monster( Monster::PHOENIX ).isRegenerating(),
                   "Returning and regeneration belong to the base tier" );
            auto tree = fheroes2ex::parseRulesYaml( Rules::get().yaml() );
            for ( auto & [id, unit] : tree.mapping.at( "units" ).mapping ) {
                unit.mapping.erase( "spellcasting" );
                unit.mapping.erase( "opening_buff" );
                unit.mapping.erase( "enabled" );
            }
            auto & units = tree.mapping.at( "units" ).mapping;
            for ( auto it = units.begin(); it != units.end(); ) {
                if ( it->second.mapping.empty() ) {
                    it = units.erase( it );
                }
                else {
                    ++it;
                }
            }
            if ( tier == 0 ) {
                check( Rules::get().heroClasses().empty(), "Base tier has no hero classes" );
            }
            else {
                check( Rules::get().heroClasses().size() == 12, "Caster tiers include all twelve hero classes" );
            }
            tree.mapping.erase( "hero_classes" );
            tree.mapping.erase( "movement" );
            for ( const char * spell : { "massstoneskin", "massbloodlust", "resistelements", "disjunction", "doom", "petrify", "implosion",
                                         "regeneration", "massresistelements", "phantomarcher", "phantomarchers", "banish" } ) {
                tree.mapping.at( "spells" ).mapping.erase( spell );
            }
            tree.mapping.erase( "skills" );
            tree.mapping.erase( "artifacts" );
            if ( tier != 0 ) {
                check( sameTree( previous, tree ), "All balance fields, passive features, buildings, bans and spells are identical across tiers" );
            }
            previous = std::move( tree );
        }
        // Explicit relative imports and local overrides can also customize a bundled ruleset.
        load( fixture.write( "SCENARIO.yml", "import: [exCasters.yaml]\nunits:\n  peasant:\n    hit_points: 8\n" ) );
        check( Monster( Monster::PEASANT ).GetHitPoints() == 8 && Rules::get().isSkillEnabled( Skill::Secondary::DIVINATION ), "Scenario overrides extend a catalog ruleset" );
        load(
            fixture.write( "SCENARIO.yml", "import: [exCasters]\nhero_classes:\n  CLERIC:\n    skill_weights:\n      Eagle Eye: 7\n    spell_costs:\n      CURE: 4\n" ) );
        const auto * cleric = Rules::get().heroClass( Heroes::LORDKILBURN, Race::KNGT );
        check( cleric && cleric->properties.weightsOfSecondarySkills.eagleeye == 7 && cleric->properties.weightsOfSecondarySkills.wisdom == 5
                   && cleric->spellCost( Spell::CURE, 6 ) == 4,
               "Class and nested skill/spell identities merge across imports" );
        load( fixture.write( "SCENARIO.yml", "import: [exCasters]\nunits:\n  cavalry:\n    opening_buff: false\n  champion:\n    opening_buff: false\n" ) );
        check( !Rules::get().unitOverride( Monster::CAVALRY )->openingBuff && !Rules::get().unitOverride( Monster::CHAMPION )->openingBuff,
               "Local rules can disable inherited opening abilities" );
        load( fixture.write( "SCENARIO.yml", "import: [exCasters]\nmovement:\n  percent: 110\n  by_map_size:\n    XL: 140\n" ) );
        check( Rules::get().movementPercent( Maps::SMALL ) == 110 && Rules::get().movementPercent( Maps::LARGE ) == 125
                   && Rules::get().movementPercent( Maps::XLARGE ) == 140,
               "Local movement rules can override the fallback and individual inherited map sizes" );
        Rules::reset();
    }
}

int main()
{
    try {
        Settings::Get().SetProgramPath( FHEROES2EX_SOURCE_DIR "/fheroes2ex" );
        precedenceAndPersistence();
        failuresAreTransactional();
        bundledTiers();
        std::cout << "Ruleset imports, preset boundaries and portable snapshots passed\n";
        return 0;
    }
    catch ( const std::exception & error ) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
