// fheroes2ex: map-specific balance rules. Licensed under GPL-2.0-or-later.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "hero_class.h"
#include "spell.h"

class IStreamBase;
class OStreamBase;
struct Cost;
struct Funds;

namespace fheroes2
{
    struct MonsterData;
}

namespace fheroes2ex
{
    struct ArmyConsolidationRules
    {
        bool enabled{ false };
        uint32_t thresholdWeeks{ 12 }, decayPercent{ 100 }, challengingEnemyPercent{ 50 }, desiredAdvantagePercent{ 150 };
    };
    struct CostOverride
    {
        std::map<int, uint32_t> resources;

        void apply( Cost & cost ) const;
        void apply( Funds & funds ) const;
    };

    struct ArmyCountRange
    {
        uint32_t minimum{ 1 };
        uint32_t maximum{ 1 };
    };

    struct UnitSpellcast
    {
        int spell{ 0 };
        uint32_t casts{ 1 }, duration{ 3 }, power{ 1 }, creaturesPerPower{ 0 }, maxPower{ 10 };
        bool selfOnly{ false }, protect{ false };
    };

    struct UnitOverride
    {
        std::optional<bool> enabled;
        std::optional<uint32_t> attack, defense, damageMin, damageMax, hitPoints, speed, shots, growth;
        std::optional<uint32_t> magicResistance, doomChance;
        uint32_t battleSpellCostReduction{ 0 };
        struct OnHitSpell
        {
            uint32_t chance{ 20 }, power{ 3 };
        };
        std::optional<std::map<int, OnHitSpell>> onHitSpells;
        std::optional<uint32_t> halvingChance, returning, moralePenalty, freezeChance, wanderingGrowthPercent;
        std::map<int, bool> abilities;
        std::optional<UnitSpellcast> spellcasting;
        struct OpeningBuff
        {
            std::string name{ "Opening Buff" };
            std::vector<int> spells;
            std::set<int> targets;
            uint32_t duration{ 1 };
            bool selfOnly{ true }, attackingHeroOnly{ true }, moraleAnimation{ false };
        };
        std::optional<OpeningBuff> openingBuff;
        std::optional<uint32_t> minimumMorale, minimumLuck;
        std::optional<bool> onHitSpellBypassMagicResistance;
        std::map<int, uint32_t> spellImmunities, adventureSkillBonus;
        std::optional<bool> retainBattleGrowth, aiDefenseOnlyRecruitment;
        struct Wasting
        {
            uint32_t chance{ 0 }, attackReduction{ 0 }, defenseReduction{ 0 };
        };
        std::optional<Wasting> wasting;
        struct EvilEye
        {
            uint32_t chance{ 0 }, creaturesPerKill{ 5 };
        };
        std::optional<EvilEye> evilEye;
        std::optional<ArmyCountRange> startingArmy, wanderingArmy;
        CostOverride cost;
    };

    struct SpellOverride
    {
        std::optional<uint32_t> manaCost, powerMultiplier, maxCastsPerTurn;
        std::map<int, uint32_t> maxCastsPerTurnByMapSize;
        std::optional<bool> castleDefenseProtection;
    };

    struct BuildingOverride
    {
        CostOverride cost;
        std::optional<uint32_t> requires;
    };

    class ScenarioRules
    {
    public:
        static const ScenarioRules & get();

        // Parsing is transactional. A failure leaves the previous rules intact.
        static bool loadYaml( const std::string & yaml, std::string & error );
        // File loading resolves imports and stores a self-contained snapshot.
        static bool loadFile( const std::string & path, std::string & error );
        static bool validateFile( const std::string & path, std::string & error );
        // A missing sidecar is normal and activates the original rules.
        static bool loadForMap( const std::string & mapPath, std::string & error );
        static void reset();

        bool hasAdventureSkillBonuses() const
        {
            return _hasAdventureSkillBonuses;
        }
        bool deterministicStoneLiths() const
        {
            return _deterministicStoneLiths;
        }
        bool adaptToTerrain() const { return _adaptToTerrain; }
        uint32_t movementPercent( int mapSize ) const;
        uint32_t armySpeedMovementPoints( uint32_t speed ) const;
        bool isSpellPyramidAllowed( int spell ) const;
        bool isSpellAllowed( int spell, Spell::Source source ) const;
        bool isSpellEnabled( int spell ) const;
        bool groupsSpellVariants( int spell ) const;
        bool blackDragonCities() const
        {
            return _blackDragonCities;
        }
        bool extendedArtifactCombinations() const
        {
            return _extendedArtifactCombinations;
        }
        bool ultimateSwords() const { return _ultimateSwords; }
        bool ultimateArtifactsVanishOnDefeat() const { return _ultimateArtifactsVanishOnDefeat; }
        bool upgradeCostDifferenceOnly() const
        {
            return _upgradeCostDifferenceOnly;
        }
        bool gildedStatueEnabled() const
        {
            return _gildedStatueEnabled;
        }
        bool alternateBattleActions() const
        {
            return _alternateBattleActions;
        }
        const HeroClass * heroClass( int hero, int faction ) const;
        const std::map<std::string, HeroClass> & heroClasses() const
        {
            return _heroClasses;
        }
        bool isSpellBanned( int spell ) const;
        bool isSpellLearningBanned( int spell ) const;
        std::set<int> learningBannedSpells() const;
        bool isSkillBanned( int skill ) const;
        bool isSkillEnabled( int skill ) const;
        bool isBuildingBanned( int race, uint32_t building ) const;
        Funds buildingCost( int race, uint32_t building, Funds original ) const;
        uint32_t buildingRequirements( int race, uint32_t building, uint32_t original ) const;
        const UnitOverride * unitOverride( int unit ) const;
        bool isUnitEnabled( int unit ) const;
        const ArmyConsolidationRules & armyConsolidation() const { return _armyConsolidation; }
        const SpellOverride & spellOverride( int spell ) const;
        std::optional<uint32_t> spellCastLimit( int spell, int mapSize ) const;
        void applyUnit( int unit, fheroes2::MonsterData & data ) const;

        const std::set<int> & bannedSpells() const
        {
            return _spells;
        }
        const std::string & yaml() const
        {
            return _yaml;
        }

    private:
        static bool parseYaml( const std::string & yaml, std::string & error, bool apply );
        static bool readFile( const std::string & path, std::string & error, bool apply );
        std::set<int> _spells, _skills;
        std::set<int> _enabledSkills;
        std::set<int> _disabledSkills;
        std::map<int, uint32_t> _buildings;
        std::map<int, UnitOverride> _units;
        std::map<int, std::map<uint32_t, BuildingOverride>> _buildingOverrides;
        std::map<int, SpellOverride> _spellOverrides;
        uint32_t _movementPercent{ 100 };
        std::map<int, uint32_t> _movementPercentBySize;
        std::map<uint32_t, uint32_t> _movementPointsByArmySpeed;
        std::map<int, uint8_t> _spellSources;
        uint8_t spellSources( int spell ) const;
        std::map<std::string, HeroClass> _heroClasses;
        std::map<int, std::string> _classAssignments, _defaultClasses;
        std::string _yaml;
        bool _hasAdventureSkillBonuses{ false };
        bool _blackDragonCities{ false };
        bool _deterministicStoneLiths{ false };
        bool _adaptToTerrain{ false };
        bool _extendedArtifactCombinations{ false };
        bool _ultimateSwords{ false };
        bool _ultimateArtifactsVanishOnDefeat{ true };
        bool _upgradeCostDifferenceOnly{ false };
        bool _gildedStatueEnabled{ false };
        bool _alternateBattleActions{ false };
        ArmyConsolidationRules _armyConsolidation;
    };

    void saveScenarioRules( OStreamBase & stream );
    void loadScenarioRules( IStreamBase & stream );
}
