/***************************************************************************
 *   fheroes2: https://github.com/ihhub/fheroes2                           *
 *   Copyright (C) 2019 - 2025                                             *
 *                                                                         *
 *   Free Heroes2 Engine: http://sourceforge.net/projects/fheroes2         *
 *   Copyright (C) 2009 by Andrey Afletdinov <fheroes2@gmail.com>          *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 *   This program is distributed in the hope that it will be useful,       *
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of        *
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the         *
 *   GNU General Public License for more details.                          *
 *                                                                         *
 *   You should have received a copy of the GNU General Public License     *
 *   along with this program; if not, write to the                         *
 *   Free Software Foundation, Inc.,                                       *
 *   59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.             *
 ***************************************************************************/

#include "army_troop.h"

#include <cassert>

#include "army.h"
#include "building_trade.h"
#include "castle.h"
#include "color.h"
#include "heroes.h"
#include "heroes_base.h"
#include "kingdom.h"
#include "maps_tiles.h"
#include "monster_info.h"
#include "resource.h"
#include "scenario_rules.h"
#include "serialize.h"
#include "skill.h"
#include "speed.h"
#include "world.h"

bool Troop::isMonster( const int mons ) const
{
    return GetID() == mons;
}

bool ArmyTroop::UpgradeWithTrade( const fheroes2::BuildingTrade & trade )
{
    const Castle * castle = _army == nullptr ? nullptr : _army->inCastle();
    if ( !isValid() || !isAllowUpgrade() || castle == nullptr || castle->GetRace() != GetRace()
         || !castle->isBuild( GetUpgrade().GetDwelling() ) ) {
        return false;
    }
    auto & kingdom = world.GetKingdom( GetColor() );
    if ( !trade.complete() || !( trade.initialFunds() == kingdom.GetFunds() ) || !( trade.cost() == GetTotalUpgradeCost() )
         || trade.markets() != fheroes2::getMarketplaceCount( kingdom ) ) {
        return false;
    }
    const Funds after = trade.finalFunds();
    if ( !( after >= Funds() ) ) {
        return false;
    }
    // No event processing between validating the quote, paying, and upgrading.
    kingdom.OddFundsResource( kingdom.GetFunds() );
    kingdom.AddFundsResource( after );
    Upgrade();
    return true;
}

void Troop::Set( const Troop & troop )
{
    id = troop.GetID();
    _count = troop.GetCount();
    onTroopChanged();
}

void Troop::Set( const Monster & mons, const uint32_t count )
{
    Set( Troop( mons, count ) );
}

void Troop::SetMonster( const Monster & mons )
{
    id = mons.GetID();
    onTroopChanged();
}

const char * Troop::GetName() const
{
    return Monster::GetPluralName( _count );
}

uint32_t Troop::GetHitPoints() const
{
    return Monster::GetHitPoints() * _count;
}

uint32_t Troop::GetDamageMin() const
{
    return Monster::GetDamageMin() * _count;
}

uint32_t Troop::GetDamageMax() const
{
    return Monster::GetDamageMax() * _count;
}

double Troop::GetStrength() const
{
    return Monster::GetMonsterStrength() * _count;
}

double Troop::GetStrengthWithBonus( const int bonusAttack, const int bonusDefense ) const
{
    assert( bonusAttack >= 0 && bonusDefense >= 0 );

    return Monster::GetMonsterStrength( static_cast<int>( Monster::GetAttack() ) + bonusAttack, static_cast<int>( Monster::GetDefense() ) + bonusDefense ) * _count;
}

bool Troop::isValid() const
{
    return Monster::isValid() && _count;
}

Funds Troop::GetTotalCost() const
{
    return GetCost() * _count;
}

Funds Troop::GetTotalUpgradeCost() const
{
    return GetUpgradeCost() * _count;
}

bool Troop::isBattle() const
{
    return false;
}

bool Troop::isModes( const uint32_t /* unused */ ) const
{
    return false;
}

std::string Troop::GetAttackString() const
{
    return std::to_string( GetAttack() );
}

std::string Troop::GetDefenseString() const
{
    return std::to_string( GetDefense() );
}

std::string Troop::GetShotString() const
{
    return std::to_string( GetShots() );
}

std::string Troop::GetSpeedString() const
{
    return GetSpeedString( GetSpeed() );
}

std::string Troop::GetSpeedString( const uint32_t speed )
{
    std::string output( Speed::String( speed ) );
    output += " (";
    output += std::to_string( speed );
    output += ')';

    return output;
}

uint32_t Troop::GetHitPointsLeft() const
{
    return 0;
}

uint32_t Troop::GetSpeed() const
{
    return Monster::GetSpeed();
}

uint32_t Troop::GetAffectedDuration( uint32_t /* unused */ ) const
{
    return 0;
}

bool ArmyTroop::isUndead() const
{
    return Monster::isUndead() || ( _army && _army->GetCommander() && _army->GetCommander()->hasArtifact( Artifact::BLACK_COWL ) );
}

uint32_t ArmyTroop::GetAttack() const
{
    const auto * hero = _army ? _army->GetCommander() : nullptr;
    const auto * profile = hero ? hero->getHeroClass() : nullptr;
    return Troop::GetAttack() + ( hero ? hero->GetAttack() : 0 ) + ( profile ? profile->armyBonus( *this ).attack : 0 );
}

uint32_t ArmyTroop::GetDefense() const
{
    const auto * hero = _army ? _army->GetCommander() : nullptr;
    const auto * profile = hero ? hero->getHeroClass() : nullptr;
    return Troop::GetDefense() + ( hero ? hero->GetDefense() : 0 ) + ( profile ? profile->armyBonus( *this ).defense : 0 );
}

PlayerColor ArmyTroop::GetColor() const
{
    return _army ? _army->GetColor() : PlayerColor::NONE;
}

int ArmyTroop::GetMorale() const
{
    int result = _army && isAffectedByMorale() ? _army->GetMorale() : Troop::GetMorale();
    if ( isAffectedByMorale() ) {
        for ( const auto & ability : fheroes2::getMonsterData( GetID() ).battleStats.abilities )
            if ( ability.type == fheroes2::MonsterAbilityType::MINIMUM_MORALE ) result = std::max( result, static_cast<int>( ability.value ) );
    }
    return result;
}

int ArmyTroop::GetLuck() const
{
    int result = _army ? _army->GetLuck() : Troop::GetLuck();
    for ( const auto & ability : fheroes2::getMonsterData( GetID() ).battleStats.abilities )
        if ( ability.type == fheroes2::MonsterAbilityType::MINIMUM_LUCK ) result = std::max( result, static_cast<int>( ability.value ) );
    return result;
}

std::string ArmyTroop::GetAttackString() const
{
    if ( Troop::GetAttack() == GetAttack() ) {
        return std::to_string( Troop::GetAttack() );
    }

    std::string output( std::to_string( Troop::GetAttack() ) );
    output += " (";
    output += std::to_string( GetAttack() );
    output += ')';

    return output;
}

std::string ArmyTroop::GetDefenseString() const
{
    if ( Troop::GetDefense() == GetDefense() ) {
        return std::to_string( Troop::GetDefense() );
    }

    std::string output( std::to_string( Troop::GetDefense() ) );
    output += " (";
    output += std::to_string( GetDefense() );
    output += ')';

    return output;
}

OStreamBase & operator<<( OStreamBase & stream, const Troop & troop )
{
    return stream << troop.id << troop._count;
}

IStreamBase & operator>>( IStreamBase & stream, Troop & troop )
{
    return stream >> troop.id >> troop._count;
}

void ArmyTroop::onTroopChanged()
{
    if ( !_army || isBattle() || !fheroes2ex::ScenarioRules::get().hasAdventureSkillBonuses() ) {
        return;
    }
    const auto * hero = dynamic_cast<const Heroes *>( _army->GetCommander() );
    if ( !hero || hero->GetColor() == PlayerColor::NONE || !hero->isActive() || hero->GetIndex() < 0
         || static_cast<size_t>( hero->GetIndex() ) >= world.getSize() || world.getTile( hero->GetIndex() ).getHero() != hero ) return;
    // Only actual adventure-map heroes reveal terrain. Deserialization writes fields directly.
    if ( hero->getEffectiveSecondarySkillLevel( Skill::Secondary::SCOUTING ) > hero->GetLevelSkill( Skill::Secondary::SCOUTING ) ) {
        hero->Scout( hero->GetIndex() );
        if ( hero->isControlHuman() ) {
            hero->ScoutRadar();
        }
    }
    // Pathfinding cache keys include the effective level; rebuild an already selected route as well.
    const_cast<Heroes *>( hero )->calculatePath( -1 );
}
