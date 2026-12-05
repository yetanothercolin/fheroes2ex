// fheroes2ex: modular class traits. GPL-2.0-or-later.
#include "hero_class.h"

#include <algorithm>
#include <stdexcept>

#include "monster.h"
#include "skill.h"
#include "spell.h"

namespace fheroes2ex
{
    uint8_t & secondaryClassValue( Skill::SecondarySkillValues & v, const int skill )
    {
        switch ( skill ) {
        case Skill::Secondary::ARCHERY:
            return v.archery;
        case Skill::Secondary::ARMORER:
            return v.armorer;
        case Skill::Secondary::OFFENSE:
            return v.offense;
        case Skill::Secondary::BALLISTICS:
            return v.ballistics;
        case Skill::Secondary::DIPLOMACY:
            return v.diplomacy;
        case Skill::Secondary::EAGLE_EYE:
            return v.eagleeye;
        case Skill::Secondary::DIVINATION:
            return v.divination;
        case Skill::Secondary::HEALING:
            return v.healing;
        case Skill::Secondary::ESTATES:
            return v.estates;
        case Skill::Secondary::LEADERSHIP:
            return v.leadership;
        case Skill::Secondary::LOGISTICS:
            return v.logistics;
        case Skill::Secondary::LUCK:
            return v.luck;
        case Skill::Secondary::MYSTICISM:
            return v.mysticism;
        case Skill::Secondary::NAVIGATION:
            return v.navigation;
        case Skill::Secondary::NECROMANCY:
            return v.necromancy;
        case Skill::Secondary::PATHFINDING:
            return v.pathfinding;
        case Skill::Secondary::SCOUTING:
            return v.scouting;
        case Skill::Secondary::WISDOM:
            return v.wisdom;
        default:
            throw std::runtime_error( "Unknown secondary skill" );
        }
    }

    HeroClass::ArmyBonus HeroClass::armyBonus( const Monster & monster ) const
    {
        ArmyBonus result;
        const Monster native( monster.GetID() );
        for ( const auto & [selector, bonus] : armyBonuses ) {
            if ( selector == monster.GetID() || ( selector == groundMelee && !native.isArchers() && !native.isFlying() ) || ( selector == ranged && native.isArchers() )
                 || ( selector == flying && native.isFlying() ) ) {
                result.attack += bonus.attack;
                result.defense += bonus.defense;
            }
        }
        return result;
    }

    uint32_t HeroClass::spellCost( const int spellId, uint32_t cost ) const
    {
        if ( cost == 0 ) {
            return 0;
        }
        const auto found = spellCosts.find( spellId );
        if ( found != spellCosts.end() ) {
            cost = std::min( cost, found->second );
        }
        cost = std::max( uint32_t{ 1 }, cost );
        const Spell spell( spellId );
        if ( spell.isDamage() && spell.Level() <= 2 ) {
            cost -= std::min( cost - 1, lowLevelDamageDiscount );
        }
        return std::max( uint32_t{ 1 }, cost );
    }
}
