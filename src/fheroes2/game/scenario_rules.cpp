// fheroes2ex: map-specific balance rules. Licensed under GPL-2.0-or-later.
#include "scenario_rules.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <utility>

#include "castle.h"
#include "castle_building_info.h"
#include "game_static.h"
#include "heroes.h"
#include "maps.h"
#include "monster.h"
#include "monster_info.h"
#include "race.h"
#include "resource.h"
#include "rules_yaml.h"
#include "serialize.h"
#include "skill.h"
#include "speed.h"
#include "spell.h"

namespace
{
    fheroes2ex::ScenarioRules & activeRules()
    {
        static fheroes2ex::ScenarioRules rules;
        return rules;
    }

    std::string normalized( const std::string & value )
    {
        std::string result;
        for ( const unsigned char c : value ) {
            if ( c == '_' || c == '-' || c == ' ' ) {
                continue;
            }
            result += static_cast<char>( std::tolower( c ) );
        }
        return result;
    }

    using Ability = fheroes2::MonsterAbilityType;
    // Only animation-independent abilities belong here. Attack footprint, flight and ranged/melee role remain native.
    const std::map<std::string, Ability> abilityIds{ { "undead", Ability::UNDEAD },
                                                     { "construct", Ability::CONSTRUCT },
                                                     { "unstoppable", Ability::UNSTOPPABLE },
                                                     { "elemental", Ability::ELEMENTAL },
                                                     { "dragon", Ability::DRAGON },
                                                     { "regeneration", Ability::HP_REGENERATION },
                                                     { "doublemeleeattack", Ability::DOUBLE_MELEE_ATTACK },
                                                     { "doubleshooting", Ability::DOUBLE_SHOOTING },
                                                     { "doubledamagetoundead", Ability::DOUBLE_DAMAGE_TO_UNDEAD },
                                                     { "doubledamagetodragons", Ability::DOUBLE_DAMAGE_TO_DRAGONS },
                                                     { "unlimitedretaliation", Ability::UNLIMITED_RETALIATION },
                                                     { "nomeleepenalty", Ability::NO_MELEE_PENALTY },
                                                     { "noenemyretaliation", Ability::NO_ENEMY_RETALIATION },
                                                     { "hpdrain", Ability::HP_DRAIN },
                                                     { "souleater", Ability::SOUL_EATER },
                                                     { "mindspellimmunity", Ability::MIND_SPELL_IMMUNITY },
                                                     { "elementalspellimmunity", Ability::ELEMENTAL_SPELL_IMMUNITY },
                                                     { "firespellimmunity", Ability::FIRE_SPELL_IMMUNITY },
                                                     { "coldspellimmunity", Ability::COLD_SPELL_IMMUNITY },
                                                     { "earthcreature", Ability::EARTH_CREATURE },
                                                     { "aircreature", Ability::AIR_CREATURE },
                                                     { "firecreature", Ability::FIRE_CREATURE },
                                                     { "watercreature", Ability::WATER_CREATURE },
                                                     { "freezeimmunity", Ability::FREEZE_IMMUNITY } };

    // Stable, language-independent identifiers. See docs/fheroes2ex.md.
    const std::map<std::string, uint32_t> unitIds{
        { "peasant", Monster::PEASANT },
        { "archer", Monster::ARCHER },
        { "ranger", Monster::RANGER },
        { "pikeman", Monster::PIKEMAN },
        { "veteranpikeman", Monster::VETERAN_PIKEMAN },
        { "swordsman", Monster::SWORDSMAN },
        { "masterswordsman", Monster::MASTER_SWORDSMAN },
        { "cavalry", Monster::CAVALRY },
        { "champion", Monster::CHAMPION },
        { "paladin", Monster::PALADIN },
        { "crusader", Monster::CRUSADER },
        { "goblin", Monster::GOBLIN },
        { "orc", Monster::ORC },
        { "orcchief", Monster::ORC_CHIEF },
        { "wolf", Monster::WOLF },
        { "ogre", Monster::OGRE },
        { "ogrelord", Monster::OGRE_LORD },
        { "troll", Monster::TROLL },
        { "wartroll", Monster::WAR_TROLL },
        { "cyclops", Monster::CYCLOPS },
        { "sprite", Monster::SPRITE },
        { "dwarf", Monster::DWARF },
        { "battledwarf", Monster::BATTLE_DWARF },
        { "elf", Monster::ELF },
        { "grandelf", Monster::GRAND_ELF },
        { "druid", Monster::DRUID },
        { "greaterdruid", Monster::GREATER_DRUID },
        { "unicorn", Monster::UNICORN },
        { "phoenix", Monster::PHOENIX },
        { "centaur", Monster::CENTAUR },
        { "gargoyle", Monster::GARGOYLE },
        { "griffin", Monster::GRIFFIN },
        { "minotaur", Monster::MINOTAUR },
        { "minotaurking", Monster::MINOTAUR_KING },
        { "hydra", Monster::HYDRA },
        { "greendragon", Monster::GREEN_DRAGON },
        { "reddragon", Monster::RED_DRAGON },
        { "blackdragon", Monster::BLACK_DRAGON },
        { "halfling", Monster::HALFLING },
        { "boar", Monster::BOAR },
        { "irongolem", Monster::IRON_GOLEM },
        { "steelgolem", Monster::STEEL_GOLEM },
        { "roc", Monster::ROC },
        { "mage", Monster::MAGE },
        { "archmage", Monster::ARCHMAGE },
        { "giant", Monster::GIANT },
        { "titan", Monster::TITAN },
        { "skeleton", Monster::SKELETON },
        { "zombie", Monster::ZOMBIE },
        { "mutantzombie", Monster::MUTANT_ZOMBIE },
        { "mummy", Monster::MUMMY },
        { "royalmummy", Monster::ROYAL_MUMMY },
        { "vampire", Monster::VAMPIRE },
        { "vampirelord", Monster::VAMPIRE_LORD },
        { "lich", Monster::LICH },
        { "powerlich", Monster::POWER_LICH },
        { "bonedragon", Monster::BONE_DRAGON },
        { "rogue", Monster::ROGUE },
        { "nomad", Monster::NOMAD },
        { "ghost", Monster::GHOST },
        { "genie", Monster::GENIE },
        { "medusa", Monster::MEDUSA },
        { "earthelement", Monster::EARTH_ELEMENT },
        { "airelement", Monster::AIR_ELEMENT },
        { "fireelement", Monster::FIRE_ELEMENT },
        { "waterelement", Monster::WATER_ELEMENT },
        { "frostwyrm", Monster::FROST_WYRM },
        { "solmyr", Monster::SOLMYR },
        { "phantomarcher", Monster::PHANTOM_ARCHER },
    };

    const std::map<std::string, uint32_t> spellIds{
        { "fireball", Spell::FIREBALL },
        { "fireblast", Spell::FIREBLAST },
        { "lightningbolt", Spell::LIGHTNINGBOLT },
        { "chainlightning", Spell::CHAINLIGHTNING },
        { "teleport", Spell::TELEPORT },
        { "cure", Spell::CURE },
        { "masscure", Spell::MASSCURE },
        { "resurrect", Spell::RESURRECT },
        { "resurrecttrue", Spell::RESURRECTTRUE },
        { "haste", Spell::HASTE },
        { "masshaste", Spell::MASSHASTE },
        { "slow", Spell::SLOW },
        { "massslow", Spell::MASSSLOW },
        { "blind", Spell::BLIND },
        { "bless", Spell::BLESS },
        { "massbless", Spell::MASSBLESS },
        { "stoneskin", Spell::STONESKIN },
        { "steelskin", Spell::STEELSKIN },
        { "curse", Spell::CURSE },
        { "masscurse", Spell::MASSCURSE },
        { "holyword", Spell::HOLYWORD },
        { "holyshout", Spell::HOLYSHOUT },
        { "antimagic", Spell::ANTIMAGIC },
        { "dispel", Spell::DISPEL },
        { "massdispel", Spell::MASSDISPEL },
        { "arrow", Spell::ARROW },
        { "berserker", Spell::BERSERKER },
        { "armageddon", Spell::ARMAGEDDON },
        { "elementalstorm", Spell::ELEMENTALSTORM },
        { "meteorshower", Spell::METEORSHOWER },
        { "paralyze", Spell::PARALYZE },
        { "petrify", Spell::PETRIFY },
        { "hypnotize", Spell::HYPNOTIZE },
        { "coldray", Spell::COLDRAY },
        { "coldring", Spell::COLDRING },
        { "disruptingray", Spell::DISRUPTINGRAY },
        { "deathripple", Spell::DEATHRIPPLE },
        { "deathwave", Spell::DEATHWAVE },
        { "dragonslayer", Spell::DRAGONSLAYER },
        { "bloodlust", Spell::BLOODLUST },
        { "animatedead", Spell::ANIMATEDEAD },
        { "mirrorimage", Spell::MIRRORIMAGE },
        { "shield", Spell::SHIELD },
        { "massshield", Spell::MASSSHIELD },
        { "massstoneskin", Spell::MASSSTONESKIN },
        { "massbloodlust", Spell::MASSBLOODLUST },
        { "summoneelement", Spell::SUMMONEELEMENT },
        { "summonaelement", Spell::SUMMONAELEMENT },
        { "summonfelement", Spell::SUMMONFELEMENT },
        { "summonwelement", Spell::SUMMONWELEMENT },
        { "summongenies", Spell::SUMMONGENIES },
        { "summongenie", Spell::SUMMONGENIE },
        { "earthquake", Spell::EARTHQUAKE },
        { "viewmines", Spell::VIEWMINES },
        { "viewresources", Spell::VIEWRESOURCES },
        { "viewartifacts", Spell::VIEWARTIFACTS },
        { "viewtowns", Spell::VIEWTOWNS },
        { "viewheroes", Spell::VIEWHEROES },
        { "viewall", Spell::VIEWALL },
        { "scry", Spell::SCRY },
        { "clairvoyance", Spell::CLAIRVOYANCE },
        { "summonelementals", Spell::SUMMONELEMENTALS },
        { "setguardian", Spell::SETGUARDIAN },
        { "resistelements", Spell::RESISTELEMENTS },
        { "resistfire", Spell::RESISTFIRE },
        { "resistwater", Spell::RESISTWATER },
        { "resistair", Spell::RESISTAIR },
        { "resistearth", Spell::RESISTEARTH },
        { "implosion", Spell::IMPLOSION },
        { "disjunction", Spell::DISJUNCTION },
        { "regeneration", Spell::REGENERATION },
        { "doom", Spell::DOOM },
        { "massresistelements", Spell::MASSRESISTELEMENTS },
        { "massresistfire", Spell::MASSRESISTFIRE },
        { "massresistwater", Spell::MASSRESISTWATER },
        { "massresistair", Spell::MASSRESISTAIR },
        { "massresistearth", Spell::MASSRESISTEARTH },
        { "phantomarcher", Spell::PHANTOMARCHER },
        { "phantomarchers", Spell::PHANTOMARCHERS },
        { "banish", Spell::BANISH },
        { "identifyhero", Spell::IDENTIFYHERO },
        { "summonboat", Spell::SUMMONBOAT },
        { "dimensiondoor", Spell::DIMENSIONDOOR },
        { "towngate", Spell::TOWNGATE },
        { "townportal", Spell::TOWNPORTAL },
        { "visions", Spell::VISIONS },
        { "haunt", Spell::HAUNT },
        { "seteguardian", Spell::SETEGUARDIAN },
        { "setaguardian", Spell::SETAGUARDIAN },
        { "setfguardian", Spell::SETFGUARDIAN },
        { "setwguardian", Spell::SETWGUARDIAN },
    };

    const std::map<std::string, uint32_t> skillIds{
        { "pathfinding", Skill::Secondary::PATHFINDING }, { "archery", Skill::Secondary::ARCHERY },
        { "logistics", Skill::Secondary::LOGISTICS },     { "scouting", Skill::Secondary::SCOUTING },
        { "diplomacy", Skill::Secondary::DIPLOMACY },     { "navigation", Skill::Secondary::NAVIGATION },
        { "leadership", Skill::Secondary::LEADERSHIP },   { "wisdom", Skill::Secondary::WISDOM },
        { "mysticism", Skill::Secondary::MYSTICISM },     { "luck", Skill::Secondary::LUCK },
        { "ballistics", Skill::Secondary::BALLISTICS },   { "eagleeye", Skill::Secondary::EAGLE_EYE },
        { "necromancy", Skill::Secondary::NECROMANCY },   { "estates", Skill::Secondary::ESTATES },
        { "armorer", Skill::Secondary::ARMORER }, { "offense", Skill::Secondary::OFFENSE },
        { "divination", Skill::Secondary::DIVINATION },
        { "healing", Skill::Secondary::HEALING },
    };

    const std::map<std::string, uint32_t> buildingIds{
        { "thievesguild", BUILD_THIEVESGUILD },
        { "tavern", BUILD_TAVERN },
        { "shipyard", BUILD_SHIPYARD },
        { "well", BUILD_WELL },
        { "statue", BUILD_STATUE },
        { "leftturret", BUILD_LEFTTURRET },
        { "rightturret", BUILD_RIGHTTURRET },
        { "marketplace", BUILD_MARKETPLACE },
        { "wel2", BUILD_WEL2 },
        { "moat", BUILD_MOAT },
        { "spec", BUILD_SPEC },
        { "castle", BUILD_CASTLE },
        { "captain", BUILD_CAPTAIN },
        { "shrine", BUILD_SHRINE },
        { "mageguild1", BUILD_MAGEGUILD1 },
        { "mageguild2", BUILD_MAGEGUILD2 },
        { "mageguild3", BUILD_MAGEGUILD3 },
        { "mageguild4", BUILD_MAGEGUILD4 },
        { "mageguild5", BUILD_MAGEGUILD5 },
        { "dwellingmonster1", DWELLING_MONSTER1 },
        { "dwellingmonster2", DWELLING_MONSTER2 },
        { "dwellingmonster3", DWELLING_MONSTER3 },
        { "dwellingmonster4", DWELLING_MONSTER4 },
        { "dwellingmonster5", DWELLING_MONSTER5 },
        { "dwellingmonster6", DWELLING_MONSTER6 },
        { "dwellingupgrade2", DWELLING_UPGRADE2 },
        { "dwellingupgrade3", DWELLING_UPGRADE3 },
        { "dwellingupgrade4", DWELLING_UPGRADE4 },
        { "dwellingupgrade5", DWELLING_UPGRADE5 },
        { "dwellingupgrade6", DWELLING_UPGRADE6 },
        { "dwellingupgrade7", DWELLING_UPGRADE7 },
    };

    const std::map<std::string, uint32_t> heroIds{
        { "lordkilburn", Heroes::LORDKILBURN },
        { "sirgallant", Heroes::SIRGALLANTH },
        { "ector", Heroes::ECTOR },
        { "gwenneth", Heroes::GVENNETH },
        { "tyro", Heroes::TYRO },
        { "ambrose", Heroes::AMBROSE },
        { "ruby", Heroes::RUBY },
        { "maximus", Heroes::MAXIMUS },
        { "dimitry", Heroes::DIMITRY },
        { "thundax", Heroes::THUNDAX },
        { "fineous", Heroes::FINEOUS },
        { "jojosh", Heroes::JOJOSH },
        { "craghack", Heroes::CRAGHACK },
        { "jezebel", Heroes::JEZEBEL },
        { "jaclyn", Heroes::JACLYN },
        { "ergon", Heroes::ERGON },
        { "tsabu", Heroes::TSABU },
        { "atlas", Heroes::ATLAS },
        { "astra", Heroes::ASTRA },
        { "natasha", Heroes::NATASHA },
        { "troyan", Heroes::TROYAN },
        { "vatawna", Heroes::VATAWNA },
        { "rebecca", Heroes::REBECCA },
        { "gem", Heroes::GEM },
        { "ariel", Heroes::ARIEL },
        { "carlawn", Heroes::CARLAWN },
        { "luna", Heroes::LUNA },
        { "arie", Heroes::ARIE },
        { "alamar", Heroes::ALAMAR },
        { "vesper", Heroes::VESPER },
        { "crodo", Heroes::CRODO },
        { "barok", Heroes::BAROK },
        { "kastore", Heroes::KASTORE },
        { "agar", Heroes::AGAR },
        { "falagar", Heroes::FALAGAR },
        { "wrathmont", Heroes::WRATHMONT },
        { "myra", Heroes::MYRA },
        { "flint", Heroes::FLINT },
        { "dawn", Heroes::DAWN },
        { "halon", Heroes::HALON },
        { "myrini", Heroes::MYRINI },
        { "wilfrey", Heroes::WILFREY },
        { "sarakin", Heroes::SARAKIN },
        { "kalindra", Heroes::KALINDRA },
        { "mandigal", Heroes::MANDIGAL },
        { "zom", Heroes::ZOM },
        { "darlana", Heroes::DARLANA },
        { "zam", Heroes::ZAM },
        { "ranloo", Heroes::RANLOO },
        { "charity", Heroes::CHARITY },
        { "rialdo", Heroes::RIALDO },
        { "roxana", Heroes::ROXANA },
        { "sandro", Heroes::SANDRO },
        { "celia", Heroes::CELIA },
        { "roland", Heroes::ROLAND },
        { "lordcorlagon", Heroes::CORLAGON },
        { "sistereliza", Heroes::ELIZA },
        { "archibald", Heroes::ARCHIBALD },
        { "lordhalton", Heroes::HALTON },
        { "brotherbrax", Heroes::BRAX },
        { "solmyr", Heroes::SOLMYR },
        { "dainwin", Heroes::DAINWIN },
        { "mog", Heroes::MOG },
        { "uncleivan", Heroes::UNCLEIVAN },
        { "joseph", Heroes::JOSEPH },
        { "gallavant", Heroes::GALLAVANT },
        { "elderian", Heroes::ELDERIAN },
        { "ceallach", Heroes::CEALLACH },
        { "drakonia", Heroes::DRAKONIA },
        { "martine", Heroes::MARTINE },
        { "jarkonas", Heroes::JARKONAS },
    };

    const std::map<std::string, uint32_t> raceIds{ { "all", Race::ALL },      { "knight", Race::KNGT }, { "barbarian", Race::BARB },  { "sorceress", Race::SORC },
                                                   { "warlock", Race::WRLK }, { "wizard", Race::WZRD }, { "necromancer", Race::NECR } };
    const std::map<std::string, uint32_t> resourceIds{ { "gold", Resource::GOLD },       { "wood", Resource::WOOD },     { "ore", Resource::ORE },
                                                       { "mercury", Resource::MERCURY }, { "sulfur", Resource::SULFUR }, { "crystal", Resource::CRYSTAL },
                                                       { "gems", Resource::GEMS } };
    const std::map<std::string, uint32_t> mapSizes{ { "small", Maps::SMALL }, { "medium", Maps::MEDIUM }, { "large", Maps::LARGE }, { "xl", Maps::XLARGE } };

    uint32_t identifier( const std::string & name, const std::map<std::string, uint32_t> & values, const std::string & kind )
    {
        const auto it = values.find( normalized( name ) );
        if ( it == values.end() ) {
            throw std::runtime_error( "Unknown " + kind + ": " + name );
        }
        return it->second;
    }

    uint32_t integer( const fheroes2ex::YamlNode & node, const uint32_t minimum, const uint32_t maximum )
    {
        const auto & value = node.asScalar();
        if ( value.empty() || value.find_first_not_of( "0123456789" ) != std::string::npos ) {
            throw std::runtime_error( "Expected a nonnegative decimal integer: " + value );
        }
        uint64_t result = 0;
        for ( const char c : value ) {
            result = result * 10 + static_cast<unsigned>( c - '0' );
            if ( result > maximum ) {
                throw std::runtime_error( "Integer out of range: " + value );
            }
        }
        if ( result < minimum ) {
            throw std::runtime_error( "Integer out of range: " + value );
        }
        return static_cast<uint32_t>( result );
    }

    bool boolean( const fheroes2ex::YamlNode & node )
    {
        if ( node.asScalar() == "true" ) {
            return true;
        }
        if ( node.asScalar() == "false" ) {
            return false;
        }
        throw std::runtime_error( "Expected true or false" );
    }

    fheroes2ex::ArmyCountRange armyCountRange( const fheroes2ex::YamlNode & node )
    {
        const auto & values = node.asMap();
        if ( values.size() != 2 || !values.count( "min" ) || !values.count( "max" ) ) {
            throw std::runtime_error( "Army count ranges require min and max" );
        }
        fheroes2ex::ArmyCountRange range{ integer( values.at( "min" ), 1, 65535 ), integer( values.at( "max" ), 1, 65535 ) };
        if ( range.minimum > range.maximum ) {
            throw std::runtime_error( "Army count min must not exceed max" );
        }
        return range;
    }

    fheroes2ex::CostOverride cost( const fheroes2ex::YamlNode & node )
    {
        fheroes2ex::CostOverride result;
        for ( const auto & [key, value] : node.asMap() ) {
            const int resource = static_cast<int>( identifier( key, resourceIds, "resource" ) );
            // Keep values representable in the engine's Cost structure.
            if ( !result.resources.emplace( resource, integer( value, 0, resource == Resource::GOLD ? 65535 : 255 ) ).second ) {
                throw std::runtime_error( "Duplicate resource: " + key );
            }
        }
        return result;
    }

    std::set<int> bans( const fheroes2ex::YamlNode & node, const std::map<std::string, uint32_t> & ids, const std::string & kind )
    {
        std::set<int> result;
        for ( const auto & value : node.asList() ) {
            const int id = static_cast<int>( identifier( value.asScalar(), ids, kind ) );
            if ( !result.insert( id ).second ) {
                throw std::runtime_error( "Duplicate " + kind + ": " + value.asScalar() );
            }
        }
        return result;
    }
}

namespace fheroes2ex
{
    const ScenarioRules & ScenarioRules::get()
    {
        return activeRules();
    }

    void ScenarioRules::reset()
    {
        activeRules() = {};
        fheroes2::refreshMonsterData();
    }

    bool ScenarioRules::loadYaml( const std::string & yaml, std::string & error )
    {
        return parseYaml( yaml, error, true );
    }

    bool ScenarioRules::parseYaml( const std::string & yaml, std::string & error, const bool apply )
    {
        error.clear();
        try {
            ScenarioRules rules;
            if ( !yaml.empty() ) {
                const auto root = parseRulesYaml( yaml );
                const auto & mapping = root.asMap();
                if ( mapping.count( "import" ) ) {
                    throw std::runtime_error( "Imports require loading a rules file" );
                }
                const auto version = mapping.find( "version" );
                if ( version == mapping.end() || integer( version->second, 1, 1 ) != 1 ) {
                    throw std::runtime_error( "Expected version: 1" );
                }
                for ( const auto & [section, content] : mapping ) {
                    if ( section == "version" ) {
                        continue;
                    }
                    if ( section == "bans" ) {
                        for ( const auto & [kind, values] : content.asMap() ) {
                            if ( kind == "spells" ) {
                                rules._spells = bans( values, spellIds, "spell" );
                            }
                            else if ( kind == "skills" ) {
                                rules._skills = bans( values, skillIds, "skill" );
                            }
                            else if ( kind == "buildings" ) {
                                for ( const auto & [race, buildings] : values.asMap() ) {
                                    const int raceId = static_cast<int>( identifier( race, raceIds, "faction" ) );
                                    if ( rules._buildings.count( raceId ) ) {
                                        throw std::runtime_error( "Duplicate faction: " + race );
                                    }
                                    uint32_t mask = 0;
                                    for ( const auto & building : buildings.asList() ) {
                                        const auto id = identifier( building.asScalar(), buildingIds, "building" );
                                        if ( mask & id ) {
                                            throw std::runtime_error( "Duplicate building ban" );
                                        }
                                        mask |= id;
                                    }
                                    rules._buildings.emplace( raceId, mask );
                                }
                            }
                            else {
                                throw std::runtime_error( "Unknown ban category: " + kind );
                            }
                        }
                    }
                    else if ( section == "units" ) {
                        for ( const auto & [name, values] : content.asMap() ) {
                            const int id = static_cast<int>( identifier( name, unitIds, "unit" ) );
                            UnitOverride unit;
                            for ( const auto & [key, value] : values.asMap() ) {
                                if ( key == "enabled" ) {
                                    unit.enabled = boolean( value );
                                }
                                else if ( key == "cost" ) {
                                    unit.cost = cost( value );
                                }
                                else if ( key == "starting_army" ) {
                                    unit.startingArmy = armyCountRange( value );
                                }
                                else if ( key == "wandering_army" ) {
                                    unit.wanderingArmy = armyCountRange( value );
                                }
                                else if ( key == "magic_resistance" ) {
                                    unit.magicResistance = integer( value, 0, 100 );
                                }
                                else if ( key == "on_hit_spells" ) {
                                    unit.onHitSpells.emplace();
                                    for ( const auto & [spellName, settings] : value.asMap() ) {
                                        const int spell = identifier( spellName, spellIds, "spell" );
                                        if ( !Spell( spell ).isCombat() || !Spell( spell ).isValid() || Spell( spell ).isSpellGroup() ) {
                                            throw std::runtime_error( "on_hit_spells requires combat spells" );
                                        }
                                        UnitOverride::OnHitSpell effect;
                                        for ( const auto & [field, setting] : settings.asMap() ) {
                                            if ( field == "chance" ) effect.chance = integer( setting, 0, 100 );
                                            else if ( field == "power" ) effect.power = integer( setting, 1, 255 );
                                            else throw std::runtime_error( "Unknown on_hit_spells field: " + field );
                                        }
                                        if ( !unit.onHitSpells->emplace( spell, effect ).second ) {
                                            throw std::runtime_error( "Duplicate on-hit spell: " + spellName );
                                        }
                                    }
                                }
                                else if ( key == "spellcasting" ) {
                                    UnitSpellcast cast;
                                    bool hasSpell = false;
                                    for ( const auto & [field, setting] : value.asMap() ) {
                                        if ( field == "spell" ) {
                                            hasSpell = true;
                                            cast.protect = normalized( setting.asScalar() ) == "protect";
                                            cast.spell = cast.protect ? Spell::SHIELD : static_cast<int>( identifier( setting.asScalar(), spellIds, "spell" ) );
                                            switch ( cast.spell ) {
                                            case Spell::BLESS:
                                            case Spell::BLOODLUST:
                                            case Spell::CURE:
                                            case Spell::HASTE:
                                            case Spell::SHIELD:
                                            case Spell::STONESKIN:
                                            case Spell::STEELSKIN:
                                            case Spell::DRAGONSLAYER:
                                            case Spell::ANTIMAGIC:
                                            case Spell::RESISTFIRE:
                                            case Spell::RESISTWATER:
                                            case Spell::RESISTAIR:
                                            case Spell::RESISTEARTH:
                                            case Spell::DISPEL:
                                            case Spell::ANIMATEDEAD:
                                            case Spell::RESURRECT:
                                            case Spell::RESURRECTTRUE:
                                                break;
                                            default:
                                                throw std::runtime_error( "spellcasting requires a single-target allied buff, healing, resurrection or Dispel spell" );
                                            }
                                        }
                                        else if ( field == "casts" ) {
                                            cast.casts = integer( setting, 0, 65535 );
                                        }
                                        else if ( field == "duration" ) {
                                            cast.duration = integer( setting, 1, 255 );
                                        }
                                        else if ( field == "power" ) {
                                            cast.power = integer( setting, 1, 255 );
                                        }
                                        else if ( field == "creatures_per_power" ) {
                                            cast.creaturesPerPower = integer( setting, 1, 65535 );
                                        }
                                        else if ( field == "max_power" ) {
                                            cast.maxPower = integer( setting, 1, 255 );
                                        }
                                        else if ( field == "self_only" ) {
                                            cast.selfOnly = boolean( setting );
                                        }
                                        else {
                                            throw std::runtime_error( "Unknown spellcasting field: " + field );
                                        }
                                    }
                                    if ( !hasSpell ) {
                                        throw std::runtime_error( "spellcasting requires spell" );
                                    }
                                    unit.spellcasting = cast;
                                }
                                else if ( key == "opening_buff" ) {
                                    if ( value.type == YamlNode::Type::Scalar ) {
                                        if ( boolean( value ) ) {
                                            throw std::runtime_error( "opening_buff requires a mapping or false" );
                                        }
                                        continue;
                                    }
                                    UnitOverride::OpeningBuff buff;
                                    for ( const auto & [field, setting] : value.asMap() ) {
                                        if ( field == "name" ) {
                                            buff.name = setting.asScalar();
                                            if ( buff.name.empty() || buff.name.size() > 64 ) {
                                                throw std::runtime_error( "opening_buff name must contain 1–64 characters" );
                                            }
                                        }
                                        else if ( field == "spells" ) {
                                            std::set<int> unique;
                                            for ( const auto & entry : setting.asList() ) {
                                                const int spell = static_cast<int>( identifier( entry.asScalar(), spellIds, "spell" ) );
                                                switch ( spell ) {
                                                case Spell::BLESS:
                                                case Spell::BLOODLUST:
                                                case Spell::HASTE:
                                                case Spell::SHIELD:
                                                case Spell::STONESKIN:
                                                case Spell::STEELSKIN:
                                                case Spell::DRAGONSLAYER:
                                                case Spell::ANTIMAGIC:
                                                case Spell::RESISTFIRE:
                                                case Spell::RESISTWATER:
                                                case Spell::RESISTAIR:
                                                case Spell::RESISTEARTH:
                                                    break;
                                                default:
                                                    throw std::runtime_error( "opening_buff spells must be single-target timed allied buffs" );
                                                }
                                                if ( !unique.insert( spell ).second ) {
                                                    throw std::runtime_error( "Duplicate opening_buff spell" );
                                                }
                                                buff.spells.push_back( spell );
                                            }
                                        }
                                        else if ( field == "targets" ) {
                                            buff.selfOnly = setting.type == YamlNode::Type::Scalar && normalized( setting.asScalar() ) == "self";
                                            if ( !buff.selfOnly ) {
                                                buff.targets = bans( setting, unitIds, "unit" );
                                                if ( buff.targets.empty() ) {
                                                    throw std::runtime_error( "opening_buff targets must be self or a nonempty unit list" );
                                                }
                                            }
                                        }
                                        else if ( field == "duration" ) {
                                            buff.duration = integer( setting, 1, 255 );
                                        }
                                        else if ( field == "attacking_hero_only" ) {
                                            buff.attackingHeroOnly = boolean( setting );
                                        }
                                        else if ( field == "morale_animation" ) {
                                            buff.moraleAnimation = boolean( setting );
                                        }
                                        else {
                                            throw std::runtime_error( "Unknown opening_buff field: " + field );
                                        }
                                    }
                                    if ( buff.spells.empty() ) {
                                        throw std::runtime_error( "opening_buff requires at least one spell" );
                                    }
                                    unit.openingBuff = std::move( buff );
                                }
                                else if ( key == "minimum_morale" ) {
                                    unit.minimumMorale = integer( value, 0, 3 );
                                }
                                else if ( key == "minimum_luck" ) {
                                    unit.minimumLuck = integer( value, 0, 3 );
                                }
                                else if ( key == "battle_spell_cost_reduction" ) {
                                    unit.battleSpellCostReduction = integer( value, 0, 255 );
                                }
                                else if ( key == "halving_chance" ) {
                                    unit.halvingChance = integer( value, 0, 100 );
                                }
                                else if ( key == "morale_penalty" ) {
                                    unit.moralePenalty = integer( value, 0, 3 );
                                }
                                else if ( key == "returning" ) {
                                    unit.returning = integer( value, 0, 100 );
                                }
                                else if ( key == "freeze_chance" ) {
                                    unit.freezeChance = integer( value, 0, 100 );
                                }
                                else if ( key == "doom_chance" ) {
                                    unit.doomChance = integer( value, 0, 100 );
                                }
                                else if ( key == "wandering_growth_percent" ) {
                                    unit.wanderingGrowthPercent = integer( value, 0, 100 );
                                }
                                else if ( key == "abilities" ) {
                                    for ( const auto & [abilityName, enabled] : value.asMap() ) {
                                        const auto ability = abilityIds.find( normalized( abilityName ) );
                                        if ( ability == abilityIds.end() ) {
                                            throw std::runtime_error( "Unknown or animation-bound ability: " + abilityName );
                                        }
                                        if ( !unit.abilities.emplace( static_cast<int>( ability->second ), boolean( enabled ) ).second ) {
                                            throw std::runtime_error( "Duplicate ability: " + abilityName );
                                        }
                                    }
                                }
                                else if ( key == "on_hit_spell_bypass_magic_resistance" ) {
                                    unit.onHitSpellBypassMagicResistance = boolean( value );
                                }
                                else if ( key == "ai_defense_only_recruitment" ) {
                                    unit.aiDefenseOnlyRecruitment = boolean( value );
                                }
                                else if ( key == "retain_battle_growth" ) {
                                    unit.retainBattleGrowth = boolean( value );
                                }
                                else if ( key == "spell_immunities" ) {
                                    for ( const auto & [spell, percentage] : value.asMap() ) {
                                        if ( !unit.spellImmunities.emplace( identifier( spell, spellIds, "spell" ), integer( percentage, 0, 100 ) ).second ) {
                                            throw std::runtime_error( "Duplicate spell immunity" );
                                        }
                                    }
                                }
                                else if ( key == "adventure_skill_bonus" ) {
                                    for ( const auto & [skill, levels] : value.asMap() ) {
                                        const int skillId = identifier( skill, skillIds, "skill" );
                                        if ( skillId != Skill::Secondary::PATHFINDING && skillId != Skill::Secondary::SCOUTING ) {
                                            throw std::runtime_error( "Only Pathfinding and Scouting army bonuses are supported" );
                                        }
                                        if ( !unit.adventureSkillBonus.emplace( skillId, integer( levels, 0, 3 ) ).second ) {
                                            throw std::runtime_error( "Duplicate adventure skill bonus" );
                                        }
                                    }
                                }
                                else if ( key == "evil_eye" ) {
                                    const auto & fields = value.asMap();
                                    if ( fields.size() != 2 || !fields.count( "chance" ) || !fields.count( "creatures_per_kill" ) ) {
                                        throw std::runtime_error( "evil_eye requires chance and creatures_per_kill" );
                                    }
                                    UnitOverride::EvilEye effect;
                                    effect.chance = integer( fields.at( "chance" ), 0, 100 );
                                    effect.creaturesPerKill = integer( fields.at( "creatures_per_kill" ), 1, 65535 );
                                    unit.evilEye = effect;
                                }
                                else if ( key == "wasting" ) {
                                    UnitOverride::Wasting effect;
                                    const auto & fields = value.asMap();
                                    if ( fields.size() != 3 || !fields.count( "chance" ) || !fields.count( "attack_reduction" )
                                         || !fields.count( "defense_reduction" ) ) {
                                        throw std::runtime_error( "wasting requires chance, attack_reduction and defense_reduction" );
                                    }
                                    effect.chance = integer( fields.at( "chance" ), 0, 100 );
                                    effect.attackReduction = integer( fields.at( "attack_reduction" ), 1, 255 );
                                    effect.defenseReduction = integer( fields.at( "defense_reduction" ), 1, 255 );
                                    unit.wasting = effect;
                                }
                                else if ( key == "attack" ) {
                                    unit.attack = integer( value, 0, 255 );
                                }
                                else if ( key == "defense" ) {
                                    unit.defense = integer( value, 0, 255 );
                                }
                                else if ( key == "damage_min" ) {
                                    unit.damageMin = integer( value, 1, 65535 );
                                }
                                else if ( key == "damage_max" ) {
                                    unit.damageMax = integer( value, 1, 65535 );
                                }
                                else if ( key == "hit_points" ) {
                                    unit.hitPoints = integer( value, 1, 65535 );
                                }
                                else if ( key == "speed" ) {
                                    unit.speed = integer( value, 1, 9 );
                                }
                                else if ( key == "shots" ) {
                                    unit.shots = integer( value, 0, 255 );
                                }
                                else if ( key == "growth" ) {
                                    unit.growth = integer( value, 0, 255 );
                                }
                                else {
                                    throw std::runtime_error( "Unknown unit field: " + key );
                                }
                            }
                            const auto & original = fheroes2::getOriginalMonsterData( id ).battleStats;
                            const auto doubleShot = unit.abilities.find( static_cast<int>( Ability::DOUBLE_SHOOTING ) );
                            if ( doubleShot != unit.abilities.end() && doubleShot->second && unit.shots.value_or( original.shots ) == 0 ) {
                                throw std::runtime_error( "double_shooting requires a ranged unit" );
                            }
                            uint32_t spellChance = 0;
                            if ( unit.onHitSpells ) {
                                for ( const auto & [spell, effect] : *unit.onHitSpells ) {
                                    spellChance += effect.chance;
                                }
                            }
                            else {
                                for ( const auto & ability : original.abilities ) {
                                    if ( ability.type == Ability::SPELL_CASTER ) {
                                        spellChance += ability.percentage;
                                    }
                                }
                            }
                            if ( spellChance + ( unit.evilEye ? unit.evilEye->chance : 0 ) > 100 ) {
                                throw std::runtime_error( name + ": on-hit spell and evil_eye chances must total at most 100" );
                            }
                            if ( unit.damageMin.value_or( original.damageMin ) > unit.damageMax.value_or( original.damageMax ) ) {
                                throw std::runtime_error( name + ": damage_min must not exceed damage_max" );
                            }
                            if ( unit.shots && id != Monster::GIANT && ( ( *unit.shots > 0 ) != ( original.shots > 0 ) ) ) {
                                throw std::runtime_error( name + ": shots must preserve the unit's ranged/melee role" );
                            }
                            for ( const auto & [skill, levels] : unit.adventureSkillBonus ) {
                                if ( levels > 0 ) {
                                    rules._hasAdventureSkillBonuses = true;
                                }
                            }
                            if ( !rules._units.emplace( id, std::move( unit ) ).second ) {
                                throw std::runtime_error( "Duplicate unit: " + name );
                            }
                        }
                    }
                    else if ( section == "spells" || section == "spell_overrides" ) {
                        for ( const auto & [name, fields] : content.asMap() ) {
                            const int id = identifier( name, spellIds, "spell" );
                            if ( section == "spells" ) {
                                uint8_t sources = 0;
                                for ( const auto & entry : fields.asList() ) {
                                    const std::string source = entry.asScalar();
                                    const uint8_t bit = static_cast<uint8_t>( source == "guild_castle" ? Spell::Source::CastleGuild
                                                                         : source == "guild_adventure_map" ? Spell::Source::AdventureGuild
                                                                         : source == "pyramid" ? Spell::Source::Pyramid
                                                                         : source == "artifact" ? Spell::Source::Artifact
                                                                         : throw std::runtime_error( "Unknown spell source: " + source ) );
                                    if ( sources & bit ) throw std::runtime_error( "Duplicate spell source: " + source );
                                    sources |= bit;
                                }
                                if ( !rules._spellSources.emplace( id, sources ).second ) throw std::runtime_error( "Duplicate spell source entry" );
                                continue;
                            }
                            SpellOverride patch;
                            for ( const auto & [key, value] : fields.asMap() ) {
                                if ( key == "mana_cost" ) {
                                    patch.manaCost = integer( value, 1, 255 );
                                }
                                else if ( key == "power_multiplier" ) {
                                    const Spell spell( id );
                                    if ( !spell.isDamage() && !spell.isRestore() && !spell.isResurrect() && id != Spell::HYPNOTIZE && !spell.isSummon() ) {
                                        throw std::runtime_error( "power_multiplier requires a spell that scales with Power" );
                                    }
                                    patch.powerMultiplier = integer( value, 1, 65535 );
                                }
                                else if ( key == "max_casts_per_turn" || key == "max_casts_per_turn_by_map_size" ) {
                                    if ( id != Spell::DIMENSIONDOOR ) {
                                        throw std::runtime_error( "Casting limits currently support Dimension Door only" );
                                    }
                                    if ( key == "max_casts_per_turn" ) {
                                        patch.maxCastsPerTurn = integer( value, 0, 255 );
                                    }
                                    else {
                                        for ( const auto & [size, limit] : value.asMap() ) {
                                            const int mapSize = static_cast<int>( identifier( size, mapSizes, "map size" ) );
                                            if ( !patch.maxCastsPerTurnByMapSize.emplace( mapSize, integer( limit, 0, 255 ) ).second ) {
                                                throw std::runtime_error( "Duplicate casting limit map size: " + size );
                                            }
                                        }
                                    }
                                }
                                else if ( key == "castle_defense_protection" ) {
                                    if ( id != Spell::SHIELD && id != Spell::MASSSHIELD ) {
                                        throw std::runtime_error( "Castle protection requires Shield or Mass Shield" );
                                    }
                                    patch.castleDefenseProtection = boolean( value );
                                }
                                else {
                                    throw std::runtime_error( "Unknown spell field: " + key );
                                }
                            }
                            if ( !rules._spellOverrides.emplace( id, std::move( patch ) ).second ) {
                                throw std::runtime_error( "Duplicate spell override" );
                            }
                        }
                    }
                    else if ( section == "hero_classes" ) {
                        for ( const auto & [name, fields] : content.asMap() ) {
                            const auto & settings = fields.asMap();
                            const auto faction = settings.find( "faction" );
                            if ( faction == settings.end() ) {
                                throw std::runtime_error( "Hero class requires faction" );
                            }
                            HeroClass profile;
                            profile.faction = static_cast<int>( identifier( faction->second.asScalar(), raceIds, "faction" ) );
                            if ( profile.faction == Race::ALL ) {
                                throw std::runtime_error( "Hero class requires a single faction" );
                            }
                            profile.properties = *GameStatic::GetFactionProperties( profile.faction );
                            profile.name = name;
                            profile.magic = Race::isMagicalRace( profile.faction );
                            const auto primary = []( const YamlNode & value, const bool growth ) {
                                const auto & list = value.asList();
                                if ( list.size() != 4 ) {
                                    throw std::runtime_error( "Class stats require [attack, defense, power, knowledge]" );
                                }
                                Skill::PrimarySkillValues result{ static_cast<uint8_t>( integer( list[0], 0, growth ? 100 : 99 ) ),
                                                                  static_cast<uint8_t>( integer( list[1], 0, growth ? 100 : 99 ) ),
                                                                  static_cast<uint8_t>( integer( list[2], growth ? 0 : 1, growth ? 100 : 99 ) ),
                                                                  static_cast<uint8_t>( integer( list[3], growth ? 0 : 1, growth ? 100 : 99 ) ) };
                                if ( growth && result.attack + result.defense + result.power + result.knowledge != 100 ) {
                                    throw std::runtime_error( "Class growth weights must total 100" );
                                }
                                return result;
                            };
                            for ( const auto & [field, value] : settings ) {
                                if ( field == "faction" || field == "heroes" || field == "default" ) {
                                    continue;
                                }
                                if ( field == "name" ) {
                                    profile.name = value.asScalar();
                                    if ( profile.name.empty() || profile.name.size() > 40 ) {
                                        throw std::runtime_error( "Class names must contain 1-40 bytes" );
                                    }
                                }
                                else if ( field == "description" ) {
                                    profile.description = value.asScalar();
                                }
                                else if ( field == "magic" ) {
                                    profile.magic = boolean( value );
                                }
                                else if ( field == "starting_stats" ) {
                                    profile.properties.heroInitialPrimarySkills = primary( value, false );
                                }
                                else if ( field == "growth_low" ) {
                                    profile.properties.weightsOfPrimarySkillsForLowLevels = primary( value, true );
                                }
                                else if ( field == "growth_high" ) {
                                    profile.properties.weightsOfPrimarySkillsForHighLevels = primary( value, true );
                                }
                                else if ( field == "growth_boundary" ) {
                                    profile.properties.boundaryBetweenLowAndHighLevels = static_cast<uint8_t>( integer( value, 2, 255 ) );
                                }
                                else if ( field == "starting_spell" ) {
                                    profile.properties.initialSpell = static_cast<uint8_t>(
                                        normalized( value.asScalar() ) == "none" ? Spell::NONE : identifier( value.asScalar(), spellIds, "spell" ) );
                                }
                                else if ( field == "starting_skills" || field == "skill_weights" ) {
                                    auto & values
                                        = field == "starting_skills" ? profile.properties.heroInitialSecondarySkills : profile.properties.weightsOfSecondarySkills;
                                    if ( field == "starting_skills" ) {
                                        values = {};
                                    }
                                    std::set<int> seen;
                                    for ( const auto & [skill, weight] : value.asMap() ) {
                                        const int id = static_cast<int>( identifier( skill, skillIds, "skill" ) );
                                        if ( !seen.insert( id ).second ) {
                                            throw std::runtime_error( "Duplicate class skill" );
                                        }
                                        secondaryClassValue( values, id ) = static_cast<uint8_t>( integer( weight, 0, field == "starting_skills" ? 3 : 255 ) );
                                    }
                                }
                                else if ( field == "spell_costs" ) {
                                    for ( const auto & [spell, amount] : value.asMap() ) {
                                        const int id = static_cast<int>( identifier( spell, spellIds, "spell" ) );
                                        if ( !profile.spellCosts.emplace( id, integer( amount, 1, 255 ) ).second ) {
                                            throw std::runtime_error( "Duplicate class spell cost" );
                                        }
                                    }
                                }
                                else if ( field == "low_level_damage_discount" ) {
                                    profile.lowLevelDamageDiscount = integer( value, 0, 255 );
                                }
                                else if ( field == "army_bonuses" ) {
                                    for ( const auto & [group, bonuses] : value.asMap() ) {
                                        const auto key = normalized( group );
                                        const int selector = key == "groundmelee" ? HeroClass::groundMelee
                                                             : key == "ranged"    ? HeroClass::ranged
                                                             : key == "flying"    ? HeroClass::flying
                                                                                  : static_cast<int>( identifier( group, unitIds, "unit" ) );
                                        HeroClass::ArmyBonus bonus;
                                        for ( const auto & [stat, amount] : bonuses.asMap() ) {
                                            if ( stat == "attack" ) {
                                                bonus.attack = integer( amount, 0, 255 );
                                            }
                                            else if ( stat == "defense" ) {
                                                bonus.defense = integer( amount, 0, 255 );
                                            }
                                            else {
                                                throw std::runtime_error( "Unknown class army bonus: " + stat );
                                            }
                                        }
                                        if ( !profile.armyBonuses.emplace( selector, bonus ).second ) {
                                            throw std::runtime_error( "Duplicate class army bonus" );
                                        }
                                    }
                                }
                                else {
                                    throw std::runtime_error( "Unknown hero class field: " + field );
                                }
                            }
                            if ( profile.name.empty() || profile.name.size() > 40 ) {
                                throw std::runtime_error( "Class names must contain 1-40 bytes" );
                            }
                            int startingCount = 0, totalWeight = 0;
                            for ( const auto & [skill, id] : skillIds ) {
                                startingCount += secondaryClassValue( profile.properties.heroInitialSecondarySkills, static_cast<int>( id ) ) != 0;
                                totalWeight += secondaryClassValue( profile.properties.weightsOfSecondarySkills, static_cast<int>( id ) );
                            }
                            if ( startingCount > Heroes::maxNumOfSecSkills || totalWeight == 0 ) {
                                throw std::runtime_error( "Invalid class secondary skills" );
                            }
                            const auto key = normalized( name );
                            if ( key.empty() || !rules._heroClasses.emplace( key, profile ).second ) {
                                throw std::runtime_error( "Duplicate or empty hero class" );
                            }
                            const auto isDefault = settings.find( "default" );
                            if ( isDefault != settings.end() && boolean( isDefault->second ) && !rules._defaultClasses.emplace( profile.faction, key ).second ) {
                                throw std::runtime_error( "Duplicate default hero class for faction" );
                            }
                            const auto heroes = settings.find( "heroes" );
                            if ( heroes != settings.end() ) {
                                for ( const int id : bans( heroes->second, heroIds, "hero" ) ) {
                                    if ( !rules._classAssignments.emplace( id, key ).second ) {
                                        throw std::runtime_error( "Hero assigned to multiple classes" );
                                    }
                                }
                            }
                        }
                    }
                    else if ( section == "skills" ) {
                        for ( const auto & [skill, fields] : content.asMap() ) {
                            const int skillId = identifier( skill, skillIds, "skill" );
                            for ( const auto & [field, value] : fields.asMap() ) {
                                if ( field == "enabled" ) {
                                    if ( boolean( value ) ) { rules._enabledSkills.insert( skillId ); rules._disabledSkills.erase( skillId ); }
                                    else { rules._enabledSkills.erase( skillId ); rules._disabledSkills.insert( skillId ); }
                                }
                                else throw std::runtime_error( "Unknown skill field: " + field );
                            }
                        }
                    }
                    else if ( section == "battle" ) {
                        for ( const auto & [field, value] : content.asMap() ) {
                            if ( field != "alternate_actions" ) throw std::runtime_error( "Unknown battle field: " + field );
                            rules._alternateBattleActions = boolean( value );
                        }
                    }
                    else if ( section == "economy" ) {
                        for ( const auto & [field, value] : content.asMap() ) {
                            if ( field == "upgrade_cost_difference_only" ) {
                                rules._upgradeCostDifferenceOnly = boolean( value );
                            }
                            else if ( field == "gilded_statue" ) {
                                rules._gildedStatueEnabled = boolean( value );
                            }
                            else {
                                throw std::runtime_error( "Unknown economy field: " + field );
                            }
                        }
                    }
                    else if ( section == "movement" ) {
                        for ( const auto & [field, value] : content.asMap() ) {
                            if ( field == "percent" ) {
                                rules._movementPercent = integer( value, 1, 1000 );
                            }
                            else if ( field == "by_map_size" ) {
                                for ( const auto & [size, percent] : value.asMap() ) {
                                    const int mapSize = static_cast<int>( identifier( size, mapSizes, "map size" ) );
                                    if ( !rules._movementPercentBySize.emplace( mapSize, integer( percent, 1, 1000 ) ).second ) {
                                        throw std::runtime_error( "Duplicate movement map size: " + size );
                                    }
                                }
                            }
                            else if ( field == "by_army_speed" ) {
                                static const std::map<std::string, uint32_t> speedIds{ { "crawling", Speed::CRAWLING },   { "veryslow", Speed::VERYSLOW },
                                                                                     { "slow", Speed::SLOW },           { "average", Speed::AVERAGE },
                                                                                     { "fast", Speed::FAST },           { "veryfast", Speed::VERYFAST },
                                                                                     { "ultrafast", Speed::ULTRAFAST }, { "blazing", Speed::BLAZING },
                                                                                     { "instant", Speed::INSTANT } };
                                for ( const auto & [name, points] : value.asMap() ) {
                                    const auto speed = identifier( name, speedIds, "army speed" );
                                    if ( !rules._movementPointsByArmySpeed.emplace( speed, integer( points, 1, 65535 ) ).second ) {
                                        throw std::runtime_error( "Duplicate movement army speed: " + name );
                                    }
                                }
                            }
                            else {
                                throw std::runtime_error( "Unknown movement field: " + field );
                            }
                        }
                    }
                    else if ( section == "artifacts" ) {
                        for ( const auto & [field, value] : content.asMap() ) {
                            if ( field == "ultimate_swords" ) {
                                rules._ultimateSwords = boolean( value );
                            }
                            else if ( field == "extended_combinations" ) {
                                rules._extendedArtifactCombinations = boolean( value );
                            }
                            else if ( field == "ultimate_vanish_on_defeat" ) {
                                rules._ultimateArtifactsVanishOnDefeat = boolean( value );
                            }
                            else {
                                throw std::runtime_error( "Unknown artifact field: " + field );
                            }
                        }
                    }
                    else if ( section == "ai" ) {
                        for ( const auto & [name, fields] : content.asMap() ) {
                            if ( name != "army_consolidation" ) throw std::runtime_error( "Unknown AI rule: " + name );
                            auto & policy = rules._armyConsolidation;
                            for ( const auto & [field, value] : fields.asMap() ) {
                                if ( field == "enabled" ) policy.enabled = boolean( value );
                                else if ( field == "threshold_weeks" ) policy.thresholdWeeks = integer( value, 1, 104 );
                                else if ( field == "decay_percent" ) policy.decayPercent = integer( value, 1, 1000 );
                                else if ( field == "challenging_enemy_percent" ) policy.challengingEnemyPercent = integer( value, 1, 100 );
                                else if ( field == "desired_advantage_percent" ) policy.desiredAdvantagePercent = integer( value, 100, 300 );
                                else throw std::runtime_error( "Unknown army consolidation field: " + field );
                            }
                        }
                    }
                    else if ( section == "adventure_map" ) {
                        for ( const auto & [object, fields] : content.asMap() ) {
                            if ( object == "adapt_to_terrain" ) {
                                rules._adaptToTerrain = boolean( fields );
                                continue;
                            }
                            if ( object != "dragon_city" && object != "stone_liths" ) {
                                throw std::runtime_error( "Unknown adventure map object: " + object );
                            }
                            for ( const auto & [field, value] : fields.asMap() ) {
                                if ( object == "dragon_city" && field == "black_dragons" ) {
                                    rules._blackDragonCities = boolean( value );
                                }
                                else if ( object == "stone_liths" && field == "deterministic_loop" ) {
                                    rules._deterministicStoneLiths = boolean( value );
                                }
                                else {
                                    throw std::runtime_error( "Unknown adventure map field: " + field );
                                }
                            }
                        }
                    }
                    else if ( section == "buildings" ) {
                        for ( const auto & [race, buildings] : content.asMap() ) {
                            const int raceId = static_cast<int>( identifier( race, raceIds, "faction" ) );
                            if ( rules._buildingOverrides.count( raceId ) ) {
                                throw std::runtime_error( "Duplicate faction: " + race );
                            }
                            auto & costs = rules._buildingOverrides[raceId];
                            for ( const auto & [name, fields] : buildings.asMap() ) {
                                const auto id = identifier( name, buildingIds, "building" );
                                BuildingOverride patch;
                                for ( const auto & [field, value] : fields.asMap() ) {
                                    if ( field == "cost" ) {
                                        patch.cost = cost( value );
                                    }
                                    else if ( field == "requires" ) {
                                        uint32_t mask = 0;
                                        for ( const int prerequisite : bans( value, buildingIds, "building" ) ) {
                                            mask |= prerequisite;
                                        }
                                        if ( mask & id ) {
                                            throw std::runtime_error( "A building cannot require itself" );
                                        }
                                        patch.requires = mask;
                                    }
                                    else {
                                        throw std::runtime_error( "Unknown building field: " + field );
                                    }
                                }
                                if ( !costs.emplace( id, std::move( patch ) ).second ) {
                                    throw std::runtime_error( "Duplicate building override" );
                                }
                            }
                        }
                    }
                    else {
                        throw std::runtime_error( "Unknown section: " + section );
                    }
                }
            }
            // Validate the effective prerequisite graph, including unchanged dependencies.
            for ( const int race : { Race::KNGT, Race::BARB, Race::SORC, Race::WRLK, Race::WZRD, Race::NECR } ) {
                std::map<uint32_t, int> visited;
                std::function<void( uint32_t )> visit = [&]( const uint32_t id ) {
                    if ( visited[id] == 1 ) {
                        throw std::runtime_error( "Cyclic building prerequisites" );
                    }
                    if ( visited[id] == 2 ) {
                        return;
                    }
                    visited[id] = 1;
                    const uint32_t mask = rules.buildingRequirements( race, id, fheroes2::getOriginalBuildingRequirement( race, static_cast<BuildingType>( id ) ) );
                    for ( uint32_t bit = 1; bit; bit <<= 1 ) {
                        if ( mask & bit ) {
                            visit( bit );
                        }
                    }
                    visited[id] = 2;
                };
                for ( const auto & [name, id] : buildingIds ) {
                    visit( id );
                }
            }
            rules._yaml = yaml;
            if ( apply ) {
                activeRules() = std::move( rules );
                fheroes2::refreshMonsterData();
            }
            return true;
        }
        catch ( const std::exception & e ) {
            error = e.what();
            return false;
        }
    }

    bool ScenarioRules::loadForMap( const std::string & mapPath, std::string & error )
    {
        error.clear();
        try {
            auto path = std::filesystem::u8path( mapPath );
            auto alternate = path;
            path.replace_extension( ".yaml" );
            alternate.replace_extension( ".yml" );
            const bool hasYaml = std::filesystem::exists( path );
            const bool hasYml = std::filesystem::exists( alternate );
            if ( hasYaml && hasYml ) {
                throw std::runtime_error( "Both .yaml and .yml sidecars exist for " + mapPath );
            }
            if ( !hasYaml && !hasYml ) {
                reset();
                return true;
            }
            if ( !hasYaml ) {
                path = alternate;
            }
            return loadFile( path.u8string(), error );
        }
        catch ( const std::exception & e ) {
            error = e.what();
            return false;
        }
    }

    bool ScenarioRules::loadFile( const std::string & path, std::string & error )
    {
        return readFile( path, error, true );
    }

    bool ScenarioRules::validateFile( const std::string & path, std::string & error )
    {
        return readFile( path, error, false );
    }

    bool ScenarioRules::readFile( const std::string & filename, std::string & error, const bool apply )
    {
        error.clear();
        try {
            const std::string resolved = resolveRulesYamlFile( filename );
            if ( !parseYaml( resolved, error, apply ) ) {
                error = filename + ": " + error;
                return false;
            }
            return true;
        }
        catch ( const std::exception & e ) {
            error = filename + ": " + e.what();
            return false;
        }
    }

    const HeroClass * ScenarioRules::heroClass( const int hero, const int faction ) const
    {
        const auto assigned = _classAssignments.find( hero );
        if ( assigned != _classAssignments.end() ) {
            const auto & profile = _heroClasses.at( assigned->second );
            if ( profile.faction == faction ) {
                return &profile;
            }
        }
        const auto fallback = _defaultClasses.find( faction );
        return fallback == _defaultClasses.end() ? nullptr : &_heroClasses.at( fallback->second );
    }

    uint8_t ScenarioRules::spellSources( const int spell ) const
    {
        if ( !Spell( spell ).isValid() || Spell( spell ).Level() < 1 ) return 0;
        if ( const auto entry = _spellSources.find( spell ); entry != _spellSources.end() ) return entry->second;
        if ( _spells.count( spell ) != 0 ) return 0;

        // Only original spells have implicit generation sources. New spells are opt-in.
        constexpr uint8_t all = static_cast<uint8_t>( Spell::Source::CastleGuild ) | static_cast<uint8_t>( Spell::Source::AdventureGuild )
                                | static_cast<uint8_t>( Spell::Source::Pyramid ) | static_cast<uint8_t>( Spell::Source::Artifact );
        uint8_t sources = spell < Spell::PETRIFY ? all : 0;
        const int group = spell >= Spell::SUMMONEELEMENT && spell <= Spell::SUMMONWELEMENT ? Spell::SUMMONELEMENTALS
                          : spell >= Spell::SETEGUARDIAN && spell <= Spell::SETWGUARDIAN ? Spell::SETGUARDIAN
                          : Spell( spell ).isElementalResistance() ? Spell::RESISTELEMENTS
                          : Spell( spell ).isMassElementalResistance() ? Spell::MASSRESISTELEMENTS : spell;
        if ( group != spell && groupsSpellVariants( group ) ) {
            sources = spellSources( group );
        }
        return sources;
    }

    bool ScenarioRules::isSpellAllowed( const int spell, const Spell::Source source ) const
    {
        return ( spellSources( spell ) & static_cast<uint8_t>( source ) ) != 0;
    }

    bool ScenarioRules::isSpellEnabled( const int spell ) const
    {
        return spellSources( spell ) != 0;
    }

    bool ScenarioRules::groupsSpellVariants( const int spell ) const
    {
        return isSpellEnabled( spell );
    }

    bool ScenarioRules::isSpellBanned( const int spell ) const
    {
        return Spell( spell ).isValid() && !isSpellEnabled( spell );
    }
    const UnitOverride * ScenarioRules::unitOverride( const int unit ) const
    {
        const auto it = _units.find( unit );
        return it == _units.end() ? nullptr : &it->second;
    }

    bool ScenarioRules::isUnitEnabled( const int unit ) const
    {
        const auto * patch = unitOverride( unit );
        if ( patch && patch->enabled ) return *patch->enabled;
        return unit != Monster::FROST_WYRM;
    }

    const SpellOverride & ScenarioRules::spellOverride( const int spell ) const
    {
        static const SpellOverride original;
        const auto it = _spellOverrides.find( spell );
        return it == _spellOverrides.end() ? original : it->second;
    }

    std::optional<uint32_t> ScenarioRules::spellCastLimit( const int spell, const int mapSize ) const
    {
        const auto & patch = spellOverride( spell );
        if ( const auto it = patch.maxCastsPerTurnByMapSize.find( mapSize ); it != patch.maxCastsPerTurnByMapSize.end() ) {
            return it->second;
        }
        return patch.maxCastsPerTurn;
    }

    std::set<int> ScenarioRules::learningBannedSpells() const
    {
        std::set<int> excluded;
        for ( int spell = Spell::NONE + 1; spell < Spell::SPELL_COUNT; ++spell ) {
            if ( !isSpellAllowed( spell, Spell::Source::CastleGuild ) ) excluded.insert( spell );
        }
        return excluded;
    }

    bool ScenarioRules::isSpellPyramidAllowed( const int spell ) const
    {
        return isSpellAllowed( spell, Spell::Source::Pyramid );
    }

    bool ScenarioRules::isSpellLearningBanned( const int spell ) const
    {
        return !isSpellAllowed( spell, Spell::Source::CastleGuild );
    }

    uint32_t ScenarioRules::buildingRequirements( const int race, const uint32_t building, uint32_t original ) const
    {
        for ( const int faction : { int( Race::ALL ), race } ) {
            const auto it = _buildingOverrides.find( faction );
            if ( it != _buildingOverrides.end() ) {
                const auto patch = it->second.find( building );
                if ( patch != it->second.end() && patch->second.requires ) {
                    original = *patch->second.requires;
                }
            }
            if ( race == Race::ALL ) {
                break;
            }
        }
        return original;
    }

    uint32_t ScenarioRules::movementPercent( const int mapSize ) const
    {
        const auto it = _movementPercentBySize.find( mapSize );
        return it == _movementPercentBySize.end() ? _movementPercent : it->second;
    }

    uint32_t ScenarioRules::armySpeedMovementPoints( const uint32_t speed ) const
    {
        if ( speed == Speed::STANDING ) {
            return 0;
        }
        if ( const auto it = _movementPointsByArmySpeed.find( speed ); it != _movementPointsByArmySpeed.end() ) {
            return it->second;
        }

        // The extreme battle speeds share the nearest original land movement tier by default.
        const uint32_t tier = std::clamp<uint32_t>( speed, Speed::VERYSLOW, Speed::ULTRAFAST );
        if ( const auto it = _movementPointsByArmySpeed.find( tier ); it != _movementPointsByArmySpeed.end() ) {
            return it->second;
        }
        return 1000 + 100 * ( tier - Speed::VERYSLOW );
    }

    bool ScenarioRules::isSkillBanned( const int skill ) const
    {
        return !isSkillEnabled( skill ) || _skills.count( skill ) != 0;
    }

    bool ScenarioRules::isSkillEnabled( const int skill ) const
    {
        return _disabledSkills.count( skill ) == 0
               && ( skill <= Skill::Secondary::ESTATES || _enabledSkills.count( skill ) != 0 );
    }

    bool ScenarioRules::isBuildingBanned( const int race, const uint32_t building ) const
    {
        for ( const auto & [faction, mask] : _buildings ) {
            if ( ( faction & race ) && ( mask & building ) ) {
                return true;
            }
        }
        return false;
    }

    Funds ScenarioRules::buildingCost( const int race, const uint32_t building, Funds original ) const
    {
        for ( const int faction : { int( Race::ALL ), race } ) {
            const auto it = _buildingOverrides.find( faction );
            if ( it != _buildingOverrides.end() ) {
                const auto value = it->second.find( building );
                if ( value != it->second.end() ) {
                    value->second.cost.apply( original );
                }
            }
            if ( race == Race::ALL ) {
                break;
            }
        }
        return original;
    }

    void CostOverride::apply( Funds & funds ) const
    {
        for ( const auto & [resource, value] : resources ) {
            *funds.GetPtr( resource ) = static_cast<int32_t>( value );
        }
    }

    void CostOverride::apply( Cost & value ) const
    {
        Funds funds( value );
        apply( funds );
        value
            = Cost{ static_cast<uint16_t>( funds.gold ),  static_cast<uint8_t>( funds.wood ),    static_cast<uint8_t>( funds.mercury ), static_cast<uint8_t>( funds.ore ),
                    static_cast<uint8_t>( funds.sulfur ), static_cast<uint8_t>( funds.crystal ), static_cast<uint8_t>( funds.gems ) };
    }

    void ScenarioRules::applyUnit( const int unit, fheroes2::MonsterData & data ) const
    {
        const auto it = _units.find( unit );
        if ( it == _units.end() ) {
            return;
        }
        const auto & patch = it->second;
        auto & stats = data.battleStats;
        stats.attack = patch.attack.value_or( stats.attack );
        stats.defense = patch.defense.value_or( stats.defense );
        stats.damageMin = patch.damageMin.value_or( stats.damageMin );
        stats.damageMax = patch.damageMax.value_or( stats.damageMax );
        stats.hp = patch.hitPoints.value_or( stats.hp );
        stats.speed = patch.speed.value_or( stats.speed );
        stats.shots = patch.shots.value_or( stats.shots );
        if ( unit == Monster::GIANT && stats.shots > 0 ) {
            data.sounds.rangeAttack = fheroes2::getOriginalMonsterData( Monster::TITAN ).sounds.rangeAttack;
        }
        data.generalStats.baseGrowth = patch.growth.value_or( data.generalStats.baseGrowth );
        patch.cost.apply( data.generalStats.cost );
        if ( patch.aiDefenseOnlyRecruitment ) {
            data.generalStats.aiDefenseOnlyRecruitment = *patch.aiDefenseOnlyRecruitment;
        }
        auto & abilities = stats.abilities;
        const auto setAbility = [&]( const fheroes2::MonsterAbility & ability, const bool present ) {
            abilities.erase( std::remove_if( abilities.begin(), abilities.end(),
                                             [&]( const auto & existing ) {
                                                 return existing.type == ability.type
                                                        && ( ability.type != fheroes2::MonsterAbilityType::IMMUNE_TO_CERTAIN_SPELL || existing.value == ability.value );
                                             } ),
                             abilities.end() );
            if ( present ) {
                abilities.push_back( ability );
            }
        };
        using Type = fheroes2::MonsterAbilityType;
        if ( patch.minimumMorale ) {
            setAbility( fheroes2::MonsterAbility( Type::MINIMUM_MORALE, 0, *patch.minimumMorale ), *patch.minimumMorale > 0 );
        }
        if ( patch.minimumLuck ) {
            setAbility( fheroes2::MonsterAbility( Type::MINIMUM_LUCK, 0, *patch.minimumLuck ), *patch.minimumLuck > 0 );
        }
        for ( const auto & [type, enabled] : patch.abilities ) {
            setAbility( fheroes2::MonsterAbility( static_cast<Type>( type ) ), enabled );
        }
        if ( patch.halvingChance ) {
            setAbility( fheroes2::MonsterAbility( Type::ENEMY_HALVING, *patch.halvingChance, 0 ), *patch.halvingChance > 0 );
        }
        if ( patch.moralePenalty ) {
            setAbility( fheroes2::MonsterAbility( Type::MORAL_DECREMENT, 100, *patch.moralePenalty ), *patch.moralePenalty > 0 );
        }
        if ( patch.returning ) {
            setAbility( fheroes2::MonsterAbility( Type::RETURNING, *patch.returning, 0 ), *patch.returning > 0 );
        }
        if ( patch.freezeChance ) {
            setAbility( fheroes2::MonsterAbility( Type::FREEZE, *patch.freezeChance, 10 ), *patch.freezeChance > 0 );
        }
        if ( patch.doomChance ) {
            setAbility( fheroes2::MonsterAbility( Type::DOOM_ON_HIT, *patch.doomChance, 0 ), *patch.doomChance > 0 );
        }
        if ( patch.magicResistance ) {
            setAbility( fheroes2::MonsterAbility( Type::MAGIC_RESISTANCE, *patch.magicResistance, 0 ), *patch.magicResistance > 0 );
        }
        for ( const auto & [spell, percentage] : patch.spellImmunities ) {
            setAbility( fheroes2::MonsterAbility( Type::IMMUNE_TO_CERTAIN_SPELL, percentage, spell ), percentage > 0 );
        }
        if ( patch.onHitSpells ) {
            setAbility( fheroes2::MonsterAbility( Type::SPELL_CASTER ), false );
            for ( const auto & [spell, effect] : *patch.onHitSpells ) {
                if ( effect.chance == 0 ) continue;
                fheroes2::MonsterAbility caster( Type::SPELL_CASTER, effect.chance, spell );
                caster.secondaryValue = effect.power;
                abilities.push_back( caster );
            }
        }
        if ( patch.wasting ) {
            fheroes2::MonsterAbility ability( Type::WASTING, patch.wasting->chance, patch.wasting->attackReduction );
            ability.secondaryValue = patch.wasting->defenseReduction;
            setAbility( ability, patch.wasting->chance > 0 );
        }
        if ( patch.evilEye ) {
            setAbility( fheroes2::MonsterAbility( Type::EVIL_EYE, patch.evilEye->chance, patch.evilEye->creaturesPerKill ), patch.evilEye->chance > 0 );
        }
        for ( const auto & [skill, levels] : patch.adventureSkillBonus ) {
            setAbility( fheroes2::MonsterAbility( skill == Skill::Secondary::PATHFINDING ? Type::PATHFINDING_BONUS : Type::SCOUTING_BONUS, 0, levels ), levels > 0 );
        }
        if ( patch.retainBattleGrowth ) {
            for ( auto & ability : abilities ) {
                if ( ability.type == Type::SOUL_EATER ) {
                    ability.value = *patch.retainBattleGrowth ? 0 : 1;
                }
            }
        }
    }

    void saveScenarioRules( OStreamBase & stream )
    {
        stream << ScenarioRules::get().yaml();
    }

    void loadScenarioRules( IStreamBase & stream )
    {
        std::string yaml, error;
        stream >> yaml;
        if ( stream.fail() || !ScenarioRules::loadYaml( yaml, error ) ) {
            ScenarioRules::reset();
            stream.setFail();
        }
    }
}
