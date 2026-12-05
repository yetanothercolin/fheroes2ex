// fheroes2ex: ruleset-defined hero classes, separate from native faction. GPL-2.0-or-later.
#pragma once
#include <map>
#include <string>

#include "skill_static.h"

class Monster;
namespace fheroes2ex
{
    struct HeroClass
    {
        std::string name, description;
        int faction{ 0 };
        bool magic{ false };
        Skill::FactionProperties properties{};
        // Positive selectors are unit IDs; negative selectors describe native combat roles.
        static constexpr int groundMelee = -1, ranged = -2, flying = -3;
        struct ArmyBonus
        {
            uint32_t attack{ 0 }, defense{ 0 };
        };
        std::map<int, ArmyBonus> armyBonuses;
        std::map<int, uint32_t> spellCosts;
        uint32_t lowLevelDamageDiscount{ 0 };
        ArmyBonus armyBonus( const Monster & monster ) const;
        uint32_t spellCost( int spell, uint32_t cost ) const;
    };

    uint8_t & secondaryClassValue( Skill::SecondarySkillValues & values, int skill );
}
