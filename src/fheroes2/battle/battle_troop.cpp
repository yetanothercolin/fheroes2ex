/***************************************************************************
 *   fheroes2: https://github.com/ihhub/fheroes2                           *
 *   Copyright (C) 2019 - 2026                                             *
 *                                                                         *
 *   Free Heroes2 Engine: http://sourceforge.net/projects/fheroes2         *
 *   Copyright (C) 2010 by Andrey Afletdinov <fheroes2@gmail.com>          *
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

#include "battle_troop.h"

#include <algorithm>
#include <cassert>
#include <optional>
#include <sstream>

#include "army.h"
#include "artifact.h"
#include "artifact_info.h"
#include "battle.h"
#include "battle_arena.h"
#include "battle_army.h"
#include "battle_board.h"
#include "battle_cell.h"
#include "battle_grave.h"
#include "battle_interface.h"
#include "battle_tower.h"
#include "castle.h"
#include "color.h"
#include "game_assets.h"
#include "game_static.h"
#include "heroes_base.h"
#include "image.h"
#include "logging.h"
#include "m82.h"
#include "monster.h"
#include "monster_anim.h"
#include "monster_info.h"
#include "morale.h"
#include "rand.h"
#include "resource.h"
#include "scenario_rules.h"
#include "skill.h"
#include "speed.h"
#include "spell.h"
#include "spell_info.h"
#include "tools.h"
#include "translations.h"

namespace
{
    constexpr uint32_t disjunctionSpellModes = Battle::SP_ANTIMAGIC | Battle::SP_RESIST_FIRE | Battle::SP_RESIST_WATER | Battle::SP_RESIST_AIR
                                               | Battle::SP_RESIST_EARTH | Battle::SP_STONESKIN | Battle::SP_STEELSKIN | Battle::SP_SHIELD | Battle::SP_REGENERATION;

    Artifact getImmunityArtifactForSpell( const HeroBase * hero, const Spell & spell )
    {
        if ( hero == nullptr ) {
            return { Artifact::UNKNOWN };
        }

        switch ( spell.GetID() ) {
        case Spell::ARMAGEDDON:
            return hero->hasArtifact( Artifact::ARMAGEDDONS_BLADE ) ? Artifact( Artifact::ARMAGEDDONS_BLADE ) : Artifact( Artifact::UNKNOWN );
        case Spell::CURSE:
        case Spell::MASSCURSE:
            return hero->GetBagArtifacts().getFirstArtifactWithBonus( fheroes2::ArtifactBonusType::CURSE_SPELL_IMMUNITY );
        case Spell::HYPNOTIZE:
            return hero->GetBagArtifacts().getFirstArtifactWithBonus( fheroes2::ArtifactBonusType::HYPNOTIZE_SPELL_IMMUNITY );
        case Spell::DEATHRIPPLE:
        case Spell::DEATHWAVE:
            return hero->GetBagArtifacts().getFirstArtifactWithBonus( fheroes2::ArtifactBonusType::DEATH_SPELL_IMMUNITY );
        case Spell::BERSERKER:
            return hero->GetBagArtifacts().getFirstArtifactWithBonus( fheroes2::ArtifactBonusType::BERSERK_SPELL_IMMUNITY );
        case Spell::BLIND:
            return hero->GetBagArtifacts().getFirstArtifactWithBonus( fheroes2::ArtifactBonusType::BLIND_SPELL_IMMUNITY );
        case Spell::PARALYZE:
            return hero->GetBagArtifacts().getFirstArtifactWithBonus( fheroes2::ArtifactBonusType::PARALYZE_SPELL_IMMUNITY );
        case Spell::HOLYWORD:
        case Spell::HOLYSHOUT:
            return hero->GetBagArtifacts().getFirstArtifactWithBonus( fheroes2::ArtifactBonusType::HOLY_SPELL_IMMUNITY );
        case Spell::DISPEL:
        case Spell::MASSDISPEL:
            return hero->GetBagArtifacts().getFirstArtifactWithBonus( fheroes2::ArtifactBonusType::DISPEL_SPELL_IMMUNITY );
        default:
            break;
        }

        return { Artifact::UNKNOWN };
    }
}

uint32_t Battle::ModesAffected::GetMode( const uint32_t mode ) const
{
    const const_iterator it = std::find_if( begin(), end(), [mode]( const Battle::ModeDuration & v ) { return v.isMode( mode ); } );
    return it == end() ? 0 : it->second;
}

void Battle::ModesAffected::AddMode( const uint32_t mode, const uint32_t duration )
{
    const iterator it = std::find_if( begin(), end(), [mode]( const Battle::ModeDuration & v ) { return v.isMode( mode ); } );
    if ( it == end() ) {
        emplace_back( mode, duration );
    }
    else {
        it->second = duration;
    }
}

void Battle::ModesAffected::RemoveMode( const uint32_t mode )
{
    erase( std::remove_if( begin(), end(), [mode]( const Battle::ModeDuration & v ) { return v.isMode( mode ); } ), end() );
}

void Battle::ModesAffected::DecreaseDuration()
{
    std::for_each( begin(), end(), []( Battle::ModeDuration & v ) { v.DecreaseDuration(); } );
}

uint32_t Battle::ModesAffected::FindZeroDuration() const
{
    const const_iterator it = std::find_if( begin(), end(), []( const Battle::ModeDuration & v ) { return v.isZeroDuration(); } );
    return it == end() ? 0 : ( *it ).first;
}

Battle::Unit::Unit( const Troop & troop, const Position & pos, const bool isReflected, const uint32_t uid )
    : ArmyTroop( nullptr, troop )
    , animation( id )
    , _uid( uid )
    , _hitPoints( troop.GetHitPoints() )
    , _initialCount( troop.GetCount() )
    , _maxCount( troop.GetCount() )
    , _shotsLeft( troop.GetShots() )
    , _idleTimer( animation.getIdleDelay() )
    , _isReflected( isReflected )
{
    SetPosition( pos );
}

void Battle::Unit::SetPosition( const int32_t index )
{
    Position pos;
    pos.Set( index, isWide(), _isReflected );
    SetPosition( pos );
}

void Battle::Unit::SetPosition( const Position & pos )
{
    // Position may be empty if this unit is a castle tower.
    assert( pos.isValidForUnit( this ) || pos.isEmpty() );

    for ( Cell * cell : { _position.GetHead(), _position.GetTail() } ) {
        if ( cell && cell->GetUnit() == this ) {
            cell->SetUnit( nullptr );
        }
    }

    _position = pos;

    for ( Cell * cell : { _position.GetHead(), _position.GetTail() } ) {
        // A unit passing through suspension leaves the suspended unit on the board.
        if ( cell && ( !cell->GetUnit() || !cell->GetUnit()->isSuspended() ) ) {
            cell->SetUnit( this );
        }
    }

    if ( isWide() && _position.GetHead() && _position.GetTail() ) {
        _isReflected = GetHeadIndex() < GetTailIndex();
    }
}

void Battle::Unit::SetReflection( const bool isReflected )
{
    if ( _isReflected != isReflected ) {
        _position.Swap();

        _isReflected = isReflected;
    }
}

void Battle::Unit::UpdateDirection()
{
    const Arena * arena = GetArena();
    assert( arena != nullptr );

    SetReflection( arena->getAttackingArmyColor() != GetArmyColor() );
}

bool Battle::Unit::UpdateDirection( const fheroes2::Rect & pos )
{
    if ( _position.GetRect().x == pos.x ) {
        return false;
    }

    const bool isReflected = _position.GetRect().x > pos.x;
    if ( isReflected != _isReflected ) {
        SetReflection( isReflected );
        return true;
    }

    return false;
}

bool Battle::Unit::isBattle() const
{
    return true;
}

bool Battle::Unit::isModes( const uint32_t modes_ ) const
{
    return Modes( modes_ );
}

std::string Battle::Unit::GetShotString() const
{
    if ( Troop::GetShots() == GetShots() ) {
        return std::to_string( Troop::GetShots() );
    }

    std::string output( std::to_string( Troop::GetShots() ) );
    output += " (";
    output += std::to_string( GetShots() );
    output += ')';

    return output;
}

std::string Battle::Unit::GetSpeedString() const
{
    const uint32_t speed = GetSpeed( true, false );
    return Troop::GetSpeedString( speed );
}

uint32_t Battle::Unit::GetHitPointsLeft() const
{
    return GetHitPoints() - ( GetCount() - 1 ) * Monster::GetHitPoints();
}

uint32_t Battle::Unit::GetMissingHitPoints() const
{
    const uint32_t totalHitPoints = _maxCount * Monster::GetHitPoints();
    assert( totalHitPoints >= _hitPoints );
    return totalHitPoints - _hitPoints;
}

uint32_t Battle::Unit::_getOverhealLimit() const
{
    const HeroBase * hero = GetCommander();
    return hero ? Monster::GetHitPoints() * Skill::getHealingOverhealPercent( hero->GetLevelSkill( Skill::Secondary::HEALING ) ) / 100 : 0;
}

uint32_t Battle::Unit::getHealableHitPoints() const
{
    if ( _isHealingBlocked() || !isValid() ) {
        return 0;
    }
    const uint32_t limit = _getOverhealLimit();
    return ArmyTroop::GetHitPoints() - _hitPoints + limit - std::min( limit, _overhealHitPoints );
}

void Battle::Unit::_healTopCreature( const uint32_t points )
{
    if ( _isHealingBlocked() || !isValid() ) {
        return;
    }
    const uint32_t baseRestored = std::min( points, ArmyTroop::GetHitPoints() - _hitPoints );
    _hitPoints += baseRestored;
    const uint32_t limit = _getOverhealLimit();
    _overhealHitPoints += std::min( points - baseRestored, limit - std::min( limit, _overhealHitPoints ) );
}

uint32_t Battle::Unit::getDamageForKills( const uint32_t kills ) const
{
    return kills > 0 ? static_cast<uint32_t>( std::min<uint64_t>( UINT32_MAX, uint64_t{ kills } * Monster::GetHitPoints() + _overhealHitPoints ) ) : 0;
}

uint32_t Battle::Unit::GetAffectedDuration( const uint32_t mode ) const
{
    return _affected.GetMode( mode );
}

uint32_t Battle::Unit::GetSpeed() const
{
    return GetSpeed( false, false );
}

int Battle::Unit::GetMorale() const
{
    const Arena * arena = GetArena();
    assert( arena != nullptr );

    int armyTroopMorale = ArmyTroop::GetMorale();

    if ( isAffectedByMorale() ) {
        uint32_t penalty = 0;
        for ( const auto * enemy : arena->getEnemyForce( GetArmyColor() ) ) {
            if ( !enemy->isValid() ) continue;
            const auto & abilities = fheroes2::getMonsterData( enemy->GetID() ).battleStats.abilities;
            const auto fear = std::find( abilities.begin(), abilities.end(), fheroes2::MonsterAbilityType::MORAL_DECREMENT );
            if ( fear != abilities.end() ) penalty = std::max( penalty, fear->value );
        }
        armyTroopMorale = std::max( static_cast<int>( Morale::TREASON ), armyTroopMorale - static_cast<int>( penalty ) );
    }

    if ( isAffectedByMorale() ) {
        for ( const auto & ability : fheroes2::getMonsterData( GetID() ).battleStats.abilities )
            if ( ability.type == fheroes2::MonsterAbilityType::MINIMUM_MORALE ) armyTroopMorale = std::max( armyTroopMorale, static_cast<int>( ability.value ) );
    }
    return armyTroopMorale;
}

int32_t Battle::Unit::GetHeadIndex() const
{
    return _position.GetHead() ? _position.GetHead()->GetIndex() : -1;
}

int32_t Battle::Unit::GetTailIndex() const
{
    return _position.GetTail() ? _position.GetTail()->GetIndex() : -1;
}

void Battle::Unit::SetRandomMorale( Rand::PCG32 & randomGenerator )
{
    const int morale = GetMorale();

    if ( morale > 0 && static_cast<int>( Rand::GetWithGen( 1, 24, randomGenerator ) ) <= morale ) {
        SetModes( MORALE_GOOD );
    }
    else if ( morale < 0 && static_cast<int>( Rand::GetWithGen( 1, 12, randomGenerator ) ) <= -morale ) {
        // AI is given a cheeky 25% chance to avoid it - because they build armies from random troops
        if ( isControlHuman() || ( Rand::GetWithGen( 1, 4, randomGenerator ) != 1 ) ) {
            SetModes( MORALE_BAD );
        }
    }
}

void Battle::Unit::SetRandomLuck( Rand::PCG32 & randomGenerator )
{
    const int32_t luck = GetLuck();
    const int32_t chance = static_cast<int32_t>( Rand::GetWithGen( 1, 24, randomGenerator ) );

    if ( luck > 0 && chance <= luck ) {
        SetModes( LUCK_GOOD );
    }
    else if ( luck < 0 && chance <= -luck ) {
        SetModes( LUCK_BAD );
    }

    // Bless, Curse and Luck do stack
}

bool Battle::Unit::isFlying() const
{
    return ( ArmyTroop::isFlying() && !Modes( SP_SLOW ) && !_frostbitten ) || _simulatingTeleport;
}

bool Battle::Unit::isOutOfCastleWalls() const
{
    return Board::isOutOfWallsIndex( GetHeadIndex() ) || ( isWide() && Board::isOutOfWallsIndex( GetTailIndex() ) );
}

bool Battle::Unit::isHandFighting() const
{
    assert( isValid() );

    // Towers never fight in close combat
    if ( Modes( CAP_TOWER ) ) {
        return false;
    }

    for ( const int32_t nearbyIdx : Board::GetAroundIndexes( *this ) ) {
        const Unit * nearbyUnit = Board::GetCell( nearbyIdx )->GetUnit();
        if ( nearbyUnit == nullptr || nearbyUnit->isSuspended() ) {
            continue;
        }

        if ( nearbyUnit->GetColor() == GetCurrentColor() ) {
            continue;
        }

        return true;
    }

    return false;
}

bool Battle::Unit::isHandFighting( const Unit & attacker, const Unit & defender )
{
    assert( attacker.isValid() );

    // Towers never fight in close combat
    if ( attacker.Modes( CAP_TOWER ) || defender.Modes( CAP_TOWER ) ) {
        return false;
    }

    const uint32_t distance = Board::GetDistance( attacker.GetPosition(), defender.GetPosition() );
    assert( distance > 0 );

    // If the attacker and the defender are next to each other, then this is a melee attack, otherwise it's a shot
    return ( distance == 1 );
}

bool Battle::Unit::isIdling() const
{
    return GetAnimationState() == Monster_Info::IDLE;
}

void Battle::Unit::applySwordOfFrost( const uint32_t duration )
{
    if ( isAbilityPresent( fheroes2::MonsterAbilityType::FREEZE_IMMUNITY ) ) return;
    _frostbitten = true;
    // An artifact affliction, outside IS_MAGIC: immunity, Cure, Dispel and
    // Anti-Magic cannot remove it. Damage breaks the disable; another Freeze can reapply it.
    if ( duration > 0 ) _addAffection( FROZEN, duration );
}

void Battle::Unit::applyDoom()
{
    _doomedRounds = 3;
}

void Battle::Unit::_applyBanishmentLosses()
{
    const uint32_t losses = HowManyWillBeKilled( _banishDamageOnReturn );
    _banishDamageOnReturn = 0;
    if ( losses == 0 ) {
        return;
    }

    if ( losses == GetCount() ) {
        // Use normal defeat bookkeeping, including cleanup of any linked mirror.
        _applyDamage( GetHitPoints() );
        if ( SwitchAnimation( Monster_Info::KILL ) ) {
            while ( !isFinishAnimFrame() ) {
                IncreaseAnimFrame();
            }
        }
        PostKilledAction();
    }
    else {
        // Only whole creatures are lost. The returning creatures keep their existing wounds.
        SetCount( GetCount() - losses );
        _hitPoints -= losses * Monster::GetHitPoints();
        _deadCount += losses;
    }

    if ( auto * interface = Arena::GetInterface() ) {
        std::string message = _n( "%{count} %{creature} was banished permanently", "%{count} %{creature} were banished permanently", losses );
        StringReplace( message, "%{count}", losses );
        StringReplaceWithLowercase( message, "%{creature}", Monster::GetPluralName( losses ) );
        interface->setStatus( message, true );
    }
}

bool Battle::Unit::hasDispellableMagic() const
{
    return Modes( IS_MAGIC ) || isDoomed();
}

void Battle::Unit::NewTurn()
{
    _solmyrCastThisTurn = false;
    if ( _suspendedRounds > 0 && --_suspendedRounds == 0 && _banishDamageOnReturn > 0 ) {
        _applyBanishmentLosses();
        if ( !isValid() ) {
            return;
        }
    }
    if ( isDoomed() ) {
        if ( isValid() ) {
            const uint32_t damage = std::min( GetHitPointsLeft(), std::max( 1U, Monster::GetHitPoints() / 4 ) );
            _applyDamage( damage );
            if ( !isValid() ) {
                if ( SwitchAnimation( Monster_Info::KILL ) ) {
                    while ( !isFinishAnimFrame() ) {
                        IncreaseAnimFrame();
                    }
                }
                // Returning is still blocked if the final tick killed this stack.
                PostKilledAction();
            }
        }
        --_doomedRounds;
    }
    else if ( isRegenerating() || Modes( SP_REGENERATION ) ) {
        _healTopCreature( getHealableHitPoints() );
    }

    ResetModes( TR_RETALIATED );
    ResetModes( TR_MOVED );
    ResetModes( TR_SKIP );
    ResetModes( LUCK_GOOD );
    ResetModes( LUCK_BAD );
    ResetModes( MORALE_GOOD );
    ResetModes( MORALE_BAD );

    _affected.DecreaseDuration();

    for ( uint32_t mode = _affected.FindZeroDuration(); mode != 0; mode = _affected.FindZeroDuration() ) {
        assert( Modes( mode ) );

        if ( mode == CAP_MIRROROWNER ) {
            assert( _mirrorUnit != nullptr && _mirrorUnit->Modes( CAP_MIRRORIMAGE ) && _mirrorUnit->_mirrorUnit == this );

            if ( Arena::GetInterface() ) {
                Arena::GetInterface()->RedrawActionRemoveMirrorImage( { _mirrorUnit } );
            }

            _mirrorUnit->_hitPoints = 0;
            _mirrorUnit->_overhealHitPoints = 0;
            _mirrorUnit->SetCount( 0 );
            // Affection will be removed here
            _mirrorUnit->PostKilledAction();
        }
        else {
            removeAffection( mode );
        }
    }
}

uint32_t Battle::Unit::GetSpeed( const bool skipStandingCheck, const bool skipMovedCheck ) const
{
    if ( !skipStandingCheck ) {
        uint32_t modesToCheck = SP_BLIND | IS_PARALYZE_MAGIC;
        if ( !skipMovedCheck ) {
            modesToCheck |= TR_MOVED;
        }

        if ( GetCount() == 0 || isSuspended() || Modes( modesToCheck ) ) {
            return Speed::STANDING;
        }
    }

    const uint32_t speed = Monster::GetSpeed();

    if ( _frostbitten ) {
        return Speed::getSlowSpeedFromSpell( speed );
    }
    if ( Modes( SP_HASTE ) ) {
        return Speed::getHasteSpeedFromSpell( speed );
    }
    if ( Modes( SP_SLOW ) ) {
        return Speed::getSlowSpeedFromSpell( speed );
    }

    return speed;
}

uint32_t Battle::Unit::EstimateRetaliatoryDamage( const uint32_t damageTaken, const Unit * opponent ) const
{
    if ( _frostbitten ) return 0;
    // The entire unit is destroyed, no retaliation
    if ( damageTaken >= GetHitPoints() ) {
        return 0;
    }

    // Mirror images are destroyed anyway and hypnotized units never respond to an attack
    if ( Modes( TR_RETALIATED | CAP_MIRRORIMAGE | SP_HYPNOTIZE ) ) {
        return 0;
    }

    // Units with this ability retaliate even when under the influence of paralyzing spells
    if ( Modes( IS_PARALYZE_MAGIC ) && !isAbilityPresent( fheroes2::MonsterAbilityType::UNLIMITED_RETALIATION ) ) {
        return 0;
    }

    const uint32_t unitsLeft = GetCount() - HowManyWillBeKilled( damageTaken );
    assert( unitsLeft > 0 );

    const uint32_t damagePerUnit = [this]() {
        if ( Modes( SP_CURSE ) ) {
            return Monster::GetDamageMin();
        }

        if ( Modes( SP_BLESS ) ) {
            return Monster::GetDamageMax();
        }

        return ( Monster::GetDamageMin() + Monster::GetDamageMax() ) / 2;
    }();

    double scaledDamage = static_cast<double>( unitsLeft ) * damagePerUnit;
    if ( GetCommander() ) scaledDamage *= 1 + GetCommander()->GetSecondarySkillValue( Skill::Secondary::OFFENSE ) / 100.0;
    if ( opponent && opponent->GetCommander() ) scaledDamage *= ( 100 - opponent->GetCommander()->GetSecondarySkillValue( Skill::Secondary::ARMORER ) ) / 100.0;
    const uint32_t retaliatoryDamage = static_cast<uint32_t>( scaledDamage );

    if ( !Modes( SP_BLIND ) ) {
        return retaliatoryDamage;
    }

    // The retaliatory damage of a blinded unit is reduced
    const uint32_t reductionPercent = Spell( Spell::BLIND ).ExtraValue();
    assert( reductionPercent <= 100 );

    return retaliatoryDamage * ( 100 - reductionPercent ) / 100;
}

uint32_t Battle::Unit::CalculateMinDamage( const Unit & enemy, const AttackType type ) const
{
    return CalculateDamageUnit( enemy, ArmyTroop::GetDamageMin(), type );
}

uint32_t Battle::Unit::CalculateMaxDamage( const Unit & enemy, const AttackType type ) const
{
    return CalculateDamageUnit( enemy, ArmyTroop::GetDamageMax(), type );
}

uint32_t Battle::Unit::getPotentialDamage( const Unit & enemy ) const
{
    if ( Modes( Battle::SP_CURSE ) ) {
        return CalculateMinDamage( enemy );
    }

    if ( Modes( Battle::SP_BLESS ) ) {
        return CalculateMaxDamage( enemy );
    }

    return ( CalculateMinDamage( enemy ) + CalculateMaxDamage( enemy ) ) / 2;
}

uint32_t Battle::Unit::CalculateDamageUnit( const Unit & enemy, double dmg, const AttackType type ) const
{
    if ( hasMagicArrows() ) {
        if ( !isArchers() || isHandFighting() || type == AttackType::MELEE ) {
            return 0;
        }

        const Spell arrow( Spell::ARROW );
        const uint32_t resist = enemy.GetMagicResist( arrow, nullptr, this );
        return static_cast<uint32_t>( uint64_t{ enemy.CalculateSpellDamage( arrow, GetCount(), nullptr, 0, false, false, this ) }
                                      * std::min( 2U, GetShots() ) * ( 100 - resist ) / 100 );
    }

    const bool ranged = isArchers() && ( type == AttackType::RANGED
                                       || ( type == AttackType::AUTOMATIC && !isHandFighting() && !isHandFighting( *this, enemy ) ) );
    if ( isArchers() ) {
        // Melee penalty can be applied either if the archer is blocked by enemy units and cannot shoot,
        // or if he is not blocked, but was attacked by a friendly unit (for example, in the case of using
        // Berserk or Hypnotize spells) and deals retaliatory damage
        if ( ranged ) {
            // Hero's Archery skill may increase damage
            if ( GetCommander() ) {
                dmg += ( dmg * GetCommander()->GetSecondarySkillValue( Skill::Secondary::ARCHERY ) / 100 );
            }

            const Arena * arena = GetArena();
            assert( arena != nullptr );

            // Penalty for damage to castle defenders behind the castle walls
            if ( arena->IsShootingPenalty( *this, enemy ) ) {
                dmg *= 1 - ( GameStatic::getCastleWallRangedPenalty() / 100.0 );
            }

            // Castle protection is taken from the Shield variant actually applied to this stack.
            if ( enemy.Modes( SP_SHIELD ) && ( !Modes( CAP_TOWER ) || enemy._shieldCastleProtection ) ) {
                dmg /= Spell( Spell::SHIELD ).ExtraValue();
            }
        }
        else if ( !isAbilityPresent( fheroes2::MonsterAbilityType::NO_MELEE_PENALTY ) ) {
            dmg /= 2;
        }
    }

    // The retaliatory damage of a blinded unit is reduced
    if ( _blindRetaliation ) {
        // Petrified units cannot attack, respectively, there should be no retaliation
        assert( !enemy.Modes( SP_STONE ) );

        const uint32_t reductionPercent = Spell( Spell::BLIND ).ExtraValue();
        assert( reductionPercent <= 100 );

        dmg = dmg * ( 100 - reductionPercent ) / 100;
    }

    // A petrified unit takes only half of the damage
    if ( enemy.Modes( SP_STONE ) ) {
        // Petrified units cannot attack, respectively, there should be no retaliation
        assert( !_blindRetaliation );

        dmg /= 2;
    }

    // If multiple options are suitable at the same time, the damage should be doubled only once
    if ( ( isAbilityPresent( fheroes2::MonsterAbilityType::DOUBLE_DAMAGE_TO_UNDEAD ) && enemy.isUndead() )
         || ( isAbilityPresent( fheroes2::MonsterAbilityType::DOUBLE_DAMAGE_TO_DRAGONS ) && enemy.isDragons() )
         || ( isAbilityPresent( fheroes2::MonsterAbilityType::EARTH_CREATURE )
              && enemy.isWeaknessPresent( fheroes2::MonsterWeaknessType::DOUBLE_DAMAGE_FROM_EARTH_CREATURES ) )
         || ( isAbilityPresent( fheroes2::MonsterAbilityType::AIR_CREATURE )
              && enemy.isWeaknessPresent( fheroes2::MonsterWeaknessType::DOUBLE_DAMAGE_FROM_AIR_CREATURES ) )
         || ( isAbilityPresent( fheroes2::MonsterAbilityType::FIRE_CREATURE )
              && enemy.isWeaknessPresent( fheroes2::MonsterWeaknessType::DOUBLE_DAMAGE_FROM_FIRE_CREATURES ) )
         || ( isAbilityPresent( fheroes2::MonsterAbilityType::WATER_CREATURE )
              && enemy.isWeaknessPresent( fheroes2::MonsterWeaknessType::DOUBLE_DAMAGE_FROM_WATER_CREATURES ) ) ) {
        dmg *= 2;
    }

    int r = GetAttack() - enemy.GetDefense();
    if ( enemy.isDragons() && Modes( SP_DRAGONSLAYER ) ) {
        r += Spell( Spell::DRAGONSLAYER ).ExtraValue();
    }

    // Attack bonus is 20% to 300%
    dmg *= 1 + ( 0 < r ? 0.1 * std::min( r, 20 ) : 0.05 * std::max( r, -16 ) );

    // Independent factors, outside the Attack/Defense cap. These also feed the
    // damage preview and battle AI; fixed-kill procs have their own damage paths.
    if ( !ranged && GetCommander() ) dmg *= 1 + GetCommander()->GetSecondarySkillValue( Skill::Secondary::OFFENSE ) / 100.0;
    if ( enemy.GetCommander() ) dmg *= ( 100 - enemy.GetCommander()->GetSecondarySkillValue( Skill::Secondary::ARMORER ) ) / 100.0;

    return std::max<uint32_t>( fheroes2::checkedCast<uint32_t>( dmg ).value(), 1U );
}

uint32_t Battle::Unit::GetDamage( const Unit & enemy, Rand::PCG32 & randomGenerator, const AttackType type ) const
{
    uint32_t res = 0;
    const auto minimum = CalculateMinDamage( enemy, type );
    const auto maximum = CalculateMaxDamage( enemy, type );

    if ( Modes( SP_BLESS ) ) {
        res = maximum;
    }
    else if ( Modes( SP_CURSE ) ) {
        res = minimum;
    }
    else {
        res = Rand::GetWithGen( minimum, maximum, randomGenerator );
    }

    if ( Modes( LUCK_GOOD ) ) {
        res *= 2;
    }
    else if ( Modes( LUCK_BAD ) ) {
        res /= 2;
    }

    return std::max<uint32_t>( res, 1U );
}

uint32_t Battle::Unit::HowManyWillBeKilled( const uint32_t dmg ) const
{
    if ( Modes( CAP_MIRRORIMAGE ) ) {
        return GetCount();
    }

    const uint32_t baseDamage = dmg - std::min( dmg, _overhealHitPoints );
    return baseDamage >= _hitPoints ? GetCount() : GetCount() - Monster::GetCountFromHitPoints( *this, _hitPoints - baseDamage );
}

uint32_t Battle::Unit::_applyDamage( const uint32_t dmg )
{
    assert( !AllModes( CAP_MIRROROWNER | CAP_MIRRORIMAGE ) );

    if ( dmg == 0 || GetCount() == 0 ) {
        return 0;
    }

    const uint32_t killed = HowManyWillBeKilled( dmg );

    DEBUG_LOG( DBG_BATTLE, DBG_TRACE, dmg << " to " << String() << " and killed: " << killed )

    if ( Modes( IS_PARALYZE_MAGIC ) ) {
        // Units with this ability retaliate even when under the influence of paralyzing spells
        if ( !isAbilityPresent( fheroes2::MonsterAbilityType::UNLIMITED_RETALIATION ) ) {
            SetModes( TR_RETALIATED );
        }

        SetModes( TR_MOVED );

        removeAffection( IS_PARALYZE_MAGIC );
    }

    if ( Modes( SP_BLIND ) ) {
        SetModes( TR_MOVED );

        removeAffection( SP_BLIND );
    }

    if ( killed >= GetCount() ) {
        _deadCount += GetCount();

        SetCount( 0 );
    }
    else {
        _deadCount += killed;

        SetCount( GetCount() - killed );
    }

    if ( Modes( CAP_MIRRORIMAGE ) ) {
        _hitPoints = 0;
        _overhealHitPoints = 0;
    }
    else {
        const uint32_t absorbed = std::min( _overhealHitPoints, dmg );
        _overhealHitPoints -= absorbed;
        _hitPoints -= std::min( _hitPoints, dmg - absorbed );
    }

    if ( Modes( CAP_MIRROROWNER ) && !isValid() ) {
        assert( _mirrorUnit != nullptr && _mirrorUnit->Modes( CAP_MIRRORIMAGE ) && _mirrorUnit->_mirrorUnit == this );

        _mirrorUnit->_applyDamage( _mirrorUnit->_hitPoints );
    }

    return killed;
}

bool Battle::Unit::applyOpeningBuff( const Spell & spell, const uint32_t duration )
{
    uint32_t mode = getResistanceMode( spell );
    switch ( spell.GetID() ) {
    case Spell::BLESS:
        mode = SP_BLESS;
        break;
    case Spell::BLOODLUST:
        mode = SP_BLOODLUST;
        break;
    case Spell::HASTE:
        mode = SP_HASTE;
        break;
    case Spell::SHIELD:
        mode = SP_SHIELD;
        break;
    case Spell::STONESKIN:
        if ( Modes( SP_STEELSKIN ) ) {
            return false;
        }
        mode = SP_STONESKIN;
        break;
    case Spell::STEELSKIN:
        mode = SP_STEELSKIN;
        break;
    case Spell::DRAGONSLAYER:
        mode = SP_DRAGONSLAYER;
        break;
    case Spell::ANTIMAGIC:
        mode = SP_ANTIMAGIC;
        break;
    default:
        break;
    }
    if ( !mode || GetAffectedDuration( mode ) >= duration ) {
        return false;
    }
    // Innate opening effects have a fixed duration, independent of the hero's Power and duration artifacts.
    _spellModesAction( spell, duration, nullptr );
    if ( spell == Spell::BLOODLUST ) {
        _affected.AddMode( SP_BLOODLUST, duration );
    }
    return true;
}

void Battle::Unit::applyArtifactBattleBonuses( const uint32_t duration )
{
    const HeroBase * hero = GetCommander();
    if ( !hero ) return;
    if ( hero->hasArtifact( Artifact::PANOPLY_DRAGON_SLAYER ) ) _addAffection( SP_DRAGONSLAYER, duration );
    if ( hero->hasArtifact( Artifact::SIEGE_MASTERS_ARSENAL ) ) {
        _addAffection( SP_STONESKIN, duration );
        _addAffection( SP_SHIELD, duration );
        _shieldCastleProtection = fheroes2ex::ScenarioRules::get().spellOverride( Spell::SHIELD ).castleDefenseProtection.value_or( false );
    }
}

void Battle::Unit::PostKilledAction()
{
    if ( tryReturning() ) return;
    assert( !AllModes( CAP_MIRROROWNER | CAP_MIRRORIMAGE ) );

    if ( Modes( CAP_MIRROROWNER ) ) {
        assert( _mirrorUnit != nullptr && _mirrorUnit->Modes( CAP_MIRRORIMAGE ) && _mirrorUnit->_mirrorUnit == this );

        _mirrorUnit = nullptr;

        removeAffection( CAP_MIRROROWNER );
    }

    if ( Modes( CAP_MIRRORIMAGE ) ) {
        // CAP_MIRROROWNER may have already been removed from the mirror owner,
        // since this method may already have been called for it
        assert( _mirrorUnit != nullptr );

        // But we still need to remove it if it is present
        if ( _mirrorUnit->Modes( CAP_MIRROROWNER ) ) {
            assert( _mirrorUnit->_mirrorUnit == this );

            _mirrorUnit->_mirrorUnit = nullptr;
            _mirrorUnit->removeAffection( CAP_MIRROROWNER );
        }

        _mirrorUnit = nullptr;
    }

    // Remove all spells
    _suspendedRounds = 0;
    _banishDamageOnReturn = 0;
    removeAffection( IS_MAGIC );
    assert( _affected.empty() );

    // Save to the graveyard if possible
    if ( !Modes( CAP_MIRRORIMAGE | CAP_SUMMONELEM ) && !hasMagicArrows() ) {
        Graveyard * graveyard = Arena::GetGraveyard();
        assert( graveyard != nullptr );

        graveyard->addUnit( this );
    }

    Cell * head = _position.GetHead();
    assert( head != nullptr );

    head->SetUnit( nullptr );

    if ( isWide() ) {
        Cell * tail = _position.GetTail();
        assert( tail != nullptr );

        tail->SetUnit( nullptr );
    }

    DEBUG_LOG( DBG_BATTLE, DBG_TRACE, String() )
}

bool Battle::Unit::tryReturning()
{
    if ( _isHealingBlocked() || isValid() || _returningUsed || Modes( CAP_MIRRORIMAGE ) ) return false;
    const auto & abilities = fheroes2::getMonsterData( GetID() ).battleStats.abilities;
    const auto ability = std::find( abilities.begin(), abilities.end(), fheroes2::MonsterAbilityType::RETURNING );
    if ( ability == abilities.end() || ability->percentage == 0 ) return false;
    _returningUsed = true;
    const uint64_t hp = static_cast<uint64_t>( _initialCount ) * Monster::GetHitPoints() * ability->percentage / 100;
    const uint32_t points = static_cast<uint32_t>( std::max<uint64_t>( 1, std::min<uint64_t>( hp, UINT32_MAX ) ) );
    TargetsInfo targets;
    targets.emplace_back( this );
    if ( auto * interface = Arena::GetInterface() ) {
        interface->redrawActionSpellCastPart1( Spell::RESURRECTTRUE, GetHeadIndex(), nullptr, targets, this );
    }
    removeAffection( IS_MAGIC );
    const auto raised = _resurrect( points, false, false );
    SetModes( TR_MOVED | TR_RETALIATED );
    SwitchAnimation( Monster_Info::STATIC );
    if ( auto * interface = Arena::GetInterface() ) {
        interface->redrawActionSpellCastPart2( Spell::RESURRECTTRUE, targets );
        if ( GetID() == Monster::PHOENIX ) {
            std::string message = _n( "1 phoenix rises from the ashes", "%{count} phoenixes rise from the ashes", raised );
            StringReplace( message, "%{count}", raised );
            interface->setStatus( message, true );
        }
        else {
            interface->showRevivalStatus( *this, raised );
        }
    }
    return isValid();
}

uint32_t Battle::Unit::getBattleSettlementCount() const
{
    const uint32_t count = _deadCount >= _maxCount ? 0 : _maxCount - _deadCount;
    if ( _isHealingBlocked() || _returningUsed || !isValid() || Modes( CAP_MIRRORIMAGE | CAP_SUMMONELEM ) ) return count;
    const auto & abilities = fheroes2::getMonsterData( GetID() ).battleStats.abilities;
    const auto ability = std::find( abilities.begin(), abilities.end(), fheroes2::MonsterAbilityType::RETURNING );
    if ( ability == abilities.end() || ability->percentage == 0 ) return count;
    const uint64_t creatureHP = Monster::GetHitPoints();
    const uint64_t wounds = static_cast<uint64_t>( GetCount() ) * creatureHP - _hitPoints;
    const uint64_t persistentHP = static_cast<uint64_t>( count ) * creatureHP;
    const uint64_t recoveredHP = persistentHP - std::min( persistentHP, wounds ) + std::max<uint64_t>( 1, static_cast<uint64_t>( _initialCount ) * creatureHP * ability->percentage / 100 );
    return static_cast<uint32_t>( std::min<uint64_t>( std::max( count, _initialCount ), ( recoveredHP + creatureHP - 1 ) / creatureHP ) );
}

uint32_t Battle::Unit::getOnHitSpellPower( const int spellId ) const
{
    if ( isSolmyr() && _solmyrPower ) return _solmyrPower;
    const auto & abilities = fheroes2::getMonsterData( GetID() ).battleStats.abilities;
    const auto spell = std::find_if( abilities.begin(), abilities.end(), [spellId]( const auto & ability ) {
        return ability.type == fheroes2::MonsterAbilityType::SPELL_CASTER && ( spellId == 0 || static_cast<int>( ability.value ) == spellId );
    } );
    return spell == abilities.end() || spell->secondaryValue == 0 ? fheroes2::spellPowerForBuiltinMonsterSpells : spell->secondaryValue;
}

uint32_t Battle::Unit::_resurrect( const uint32_t points, const bool allowToExceedMaxCount, const bool isTemporary )
{
    if ( _isHealingBlocked() ) return 0;
    uint32_t resurrect = Monster::GetCountFromHitPoints( *this, _hitPoints + points ) - GetCount();

    SetCount( GetCount() + resurrect );
    _hitPoints += points;

    if ( allowToExceedMaxCount ) {
        _maxCount = std::max( _maxCount, GetCount() );
    }
    else if ( GetCount() > _maxCount ) {
        resurrect -= GetCount() - _maxCount;
        SetCount( _maxCount );
        _hitPoints = ArmyTroop::GetHitPoints();
    }

    if ( !isTemporary ) {
        _deadCount -= ( resurrect < _deadCount ? resurrect : _deadCount );
    }

    return resurrect;
}

bool Battle::Unit::rollDodge( Rand::PCG32 & randomGenerator ) const
{
    const auto & abilities = fheroes2::getMonsterData( GetID() ).battleStats.abilities;
    const auto dodge = std::find( abilities.begin(), abilities.end(), fheroes2::MonsterAbilityType::DODGE );
    return dodge != abilities.end() && Rand::GetWithGen( 1, 100, randomGenerator ) <= dodge->percentage;
}

bool Battle::Unit::isImmovable() const
{
    return isSuspended() || Modes( SP_BLIND | IS_PARALYZE_MAGIC );
}

uint32_t Battle::Unit::ApplyDamage( Unit & enemy, const uint32_t dmg, uint32_t & killed, uint32_t * ptrResurrected )
{
    killed = _applyDamage( dmg );

    if ( killed == 0 ) {
        if ( ptrResurrected != nullptr ) {
            *ptrResurrected = 0;
        }
        return killed;
    }

    uint32_t resurrected = 0;

    if ( enemy.isAbilityPresent( fheroes2::MonsterAbilityType::SOUL_EATER ) ) {
        resurrected = enemy._resurrect( killed * enemy.Monster::GetHitPoints(), true, false );
    }
    else if ( enemy.isAbilityPresent( fheroes2::MonsterAbilityType::HP_DRAIN ) ) {
        resurrected = enemy._resurrect( killed * Monster::GetHitPoints(), false, false );
    }

    if ( resurrected > 0 ) {
        DEBUG_LOG( DBG_BATTLE, DBG_TRACE, String() << ", enemy: " << enemy.String() << ", resurrected: " << resurrected )
    }

    if ( ptrResurrected != nullptr ) {
        *ptrResurrected = resurrected;
    }

    return killed;
}

bool Battle::Unit::applyWasting( const uint32_t attackReduction, const uint32_t defenseReduction )
{
    if ( !isValid() || !AllowApplySpell( Spell::DISRUPTINGRAY, nullptr ) ) {
        return false;
    }
    // Effective skill values are bounded; saturation also prevents unbounded counters in long fights.
    _wastingAttack = std::min<uint32_t>( _wastingAttack + std::min<uint32_t>( attackReduction, 65535 ), 65535 );
    _wastingDefense = std::min<uint32_t>( _wastingDefense + std::min<uint32_t>( defenseReduction, 65535 ), 65535 );
    return true;
}

void Battle::Unit::initializeSolmyr( const uint32_t summonerPower )
{
    assert( isSolmyr() );
    _solmyrPower = 20 + std::max( 10U, summonerPower / 2 );
}

Spell Battle::Unit::getSolmyrSpell() const
{
    if ( !isSolmyr() || !_solmyrPower || _spellcastsUsed >= 3 || Modes( CAP_MIRRORIMAGE ) ) return {};
    return _spellcastsUsed < 2 ? Spell::LIGHTNINGBOLT : Spell::CHAINLIGHTNING;
}

bool Battle::Unit::canSolmyrCast() const
{
    return getSolmyrSpell().isValid() && isValid() && !isImmovable() && !_solmyrCastThisTurn && !Modes( TR_MOVED | SP_BERSERKER );
}

void Battle::Unit::_dismissSummon()
{
    assert( Modes( CAP_SUMMONELEM ) );
    _hitPoints = 0;
    _overhealHitPoints = 0;
    SetCount( 0 );
    SetCustomAlpha( 0 );
    PostKilledAction();
}

void Battle::Unit::finishSolmyrCast()
{
    ++_spellcastsUsed;
    _solmyrCastThisTurn = true;
    SetModes( TR_MOVED );
    if ( _spellcastsUsed == 3 && isValid() ) _dismissSummon();
}

const fheroes2ex::UnitSpellcast * Battle::Unit::getSpellcasting() const
{
    const auto * patch = fheroes2ex::ScenarioRules::get().unitOverride( GetID() );
    return patch && patch->spellcasting ? &*patch->spellcasting : nullptr;
}

uint32_t Battle::Unit::getActiveSpellPower() const
{
    const auto * cast = getSpellcasting();
    if ( !cast ) return 0;
    return cast->creaturesPerPower ? std::min( cast->maxPower, std::max( 1U, GetCount() / cast->creaturesPerPower ) ) : cast->power;
}

bool Battle::Unit::canCastOnAlly( const Unit & target ) const
{
    const auto * cast = getSpellcasting();
    if ( !cast || !isValid() || isImmovable() || Modes( TR_MOVED | CAP_MIRRORIMAGE | SP_BERSERKER )
         || ( cast->casts && _spellcastsUsed >= cast->casts )
         || ( GetCurrentColor() != target.GetCurrentColor()
              && !( Spell( cast->spell ).isEffectDispel() && target.GetArmyColor() == GetCurrentColor() && target.Modes( SP_HYPNOTIZE ) ) )
         || ( cast->selfOnly && &target != this ) ) return false;
    const Spell spell( cast->spell );
    if ( !target.isValid() ) {
        if ( !spell.isResurrect() || target.Modes( CAP_MIRRORIMAGE | CAP_SUMMONELEM ) ) return false;
        // Resurrection must never overwrite a living creature occupying either half of a corpse.
        for ( const auto * cell : { target.GetPosition().GetHead(), target.GetPosition().GetTail() } )
            if ( cell && cell->GetUnit() && cell->GetUnit() != &target ) return false;
    }
    const auto useful = [&]( const Spell & effect ) {
        if ( !target.AllowApplySpell( effect, nullptr, false, this ) ) return false;
        if ( effect == Spell::DISPEL ) return target.hasDispellableMagic();
        // Refresh a buff only when it would extend its remaining duration.
        for ( const auto & current : target.getCurrentSpellEffects() ) {
            if ( current != effect ) continue;
            uint32_t mode = 0;
            switch ( effect.GetID() ) {
            case Spell::BLESS: mode = SP_BLESS; break;
            case Spell::BLOODLUST:
    case Spell::MASSBLOODLUST: mode = SP_BLOODLUST; break;
            case Spell::HASTE: mode = SP_HASTE; break;
            case Spell::SHIELD: mode = SP_SHIELD; break;
            case Spell::STONESKIN:
    case Spell::MASSSTONESKIN: mode = SP_STONESKIN; break;
            case Spell::STEELSKIN: mode = SP_STEELSKIN; break;
            case Spell::DRAGONSLAYER: mode = SP_DRAGONSLAYER; break;
            default: mode = getResistanceMode( effect ); break;
            }
            if ( mode && target.GetAffectedDuration( mode ) >= cast->duration ) return false;
        }
        return true;
    };
    return useful( spell ) || ( cast->protect && useful( Spell::STONESKIN ) );
}

bool Battle::Unit::applyActiveSpell( Unit & target, const Spell & spell )
{
    const auto * cast = getSpellcasting();
    if ( !cast ) return false;
    TargetInfo info( &target );
    return target.ApplySpell( spell, nullptr, info, this, getActiveSpellPower(), cast->duration );
}

bool Battle::Unit::AllowApplySpell( const Spell & spell, const HeroBase * applyingHero, const bool forceApplyToAlly, const Unit * creatureCaster ) const
{
    if ( spell.isResurrect() && !isValid() ) {
        for ( const Cell * cell : { _position.GetHead(), _position.GetTail() } ) {
            if ( cell && cell->GetUnit() && cell->GetUnit() != this ) {
                return false;
            }
        }
    }

    if ( Modes( CAP_MIRRORIMAGE ) && ( spell == Spell::ANTIMAGIC || spell == Spell::MIRRORIMAGE ) ) {
        return false;
    }

    if ( Modes( CAP_MIRROROWNER ) && spell == Spell::MIRRORIMAGE ) {
        return false;
    }

    const auto applyingColor = applyingHero ? applyingHero->GetColor() : creatureCaster ? creatureCaster->GetCurrentColor() : PlayerColor::NONE;
    const auto targetColor = creatureCaster && !applyingHero ? GetCurrentColor() : GetColor();
    const bool hasCaster = applyingHero || creatureCaster;
    const bool freeingAlly = creatureCaster && spell.isEffectDispel() && GetArmyColor() == applyingColor && Modes( SP_HYPNOTIZE );
    if ( hasCaster && spell.isApplyToFriends() && targetColor != applyingColor && !freeingAlly ) {
        return false;
    }
    if ( hasCaster && spell.isApplyToEnemies() && targetColor == applyingColor && !forceApplyToAlly ) {
        return false;
    }

    return ( GetMagicResist( spell, applyingHero, creatureCaster ) < 100 );
}

bool Battle::Unit::ApplySpell( const Spell & spell, const HeroBase * applyingHero, TargetInfo & target, const Unit * creatureCaster, const uint32_t power, const uint32_t duration )
{
    // HACK!!! Chain lightning is the only spell which can't be cast on allies but could be applied on them
    const bool isForceApply = ( spell.GetID() == Spell::CHAINLIGHTNING );

    if ( !AllowApplySpell( spell, applyingHero, isForceApply, creatureCaster ) ) {
        return false;
    }

    DEBUG_LOG( DBG_BATTLE, DBG_TRACE, spell.GetName() << " to " << String() )

    const uint32_t spoint = power ? power : applyingHero ? applyingHero->GetPower() : creatureCaster ? creatureCaster->getOnHitSpellPower( spell.GetID() ) : fheroes2::spellPowerForBuiltinMonsterSpells;

    if ( spell.isDamage() ) {
        _spellApplyDamage( spell, spoint, applyingHero, target, creatureCaster );
    }
    else if ( spell.isRestore() || spell.isResurrect() ) {
        _spellRestoreAction( spell, spoint, applyingHero );
    }
    else {
        _spellModesAction( spell, duration ? duration : spoint, applyingHero );
        if ( duration && spell == Spell::BLOODLUST ) _affected.AddMode( SP_BLOODLUST, duration );
    }

    return true;
}

std::vector<Spell> Battle::Unit::getCurrentSpellEffects() const
{
    std::vector<Spell> spellList;
    for ( const int spell : { Spell::RESISTFIRE, Spell::RESISTWATER, Spell::RESISTAIR, Spell::RESISTEARTH } ) {
        if ( Modes( getResistanceMode( spell ) ) ) {
            spellList.emplace_back( spell );
        }
    }

    if ( Modes( SP_BLESS ) ) {
        spellList.emplace_back( Spell::BLESS );
    }
    if ( Modes( SP_REGENERATION ) ) {
        spellList.emplace_back( Spell::REGENERATION );
    }
    if ( Modes( SP_CURSE ) ) {
        spellList.emplace_back( Spell::CURSE );
    }
    if ( isDoomed() ) {
        spellList.emplace_back( Spell::DOOM );
    }
    if ( Modes( SP_HASTE ) ) {
        spellList.emplace_back( Spell::HASTE );
    }
    if ( Modes( SP_SLOW ) ) {
        spellList.emplace_back( Spell::SLOW );
    }
    if ( Modes( SP_SHIELD ) ) {
        spellList.emplace_back( Spell::SHIELD );
    }
    if ( Modes( SP_BLOODLUST ) ) {
        spellList.emplace_back( Spell::BLOODLUST );
    }
    if ( Modes( SP_STONESKIN ) ) {
        spellList.emplace_back( Spell::STONESKIN );
    }
    if ( Modes( SP_STEELSKIN ) ) {
        spellList.emplace_back( Spell::STEELSKIN );
    }
    if ( Modes( SP_BLIND ) ) {
        spellList.emplace_back( Spell::BLIND );
    }
    if ( Modes( SP_PARALYZE ) ) {
        spellList.emplace_back( Spell::PARALYZE );
    }
    if ( Modes( SP_STONE ) ) {
        spellList.emplace_back( Spell::PETRIFY );
    }
    if ( Modes( SP_DRAGONSLAYER ) ) {
        spellList.emplace_back( Spell::DRAGONSLAYER );
    }
    if ( Modes( SP_BERSERKER ) ) {
        spellList.emplace_back( Spell::BERSERKER );
    }
    if ( Modes( SP_HYPNOTIZE ) ) {
        spellList.emplace_back( Spell::HYPNOTIZE );
    }
    if ( Modes( CAP_MIRROROWNER ) ) {
        spellList.emplace_back( Spell::MIRRORIMAGE );
    }

    return spellList;
}

std::string Battle::Unit::String( const bool more /* = false */ ) const
{
    std::stringstream ss;

    ss << "Unit: "
       << "[ " <<
        // info
        GetCount() << " " << GetName() << ", " << Color::String( GetColor() ) << ", pos: " << GetHeadIndex() << ", " << GetTailIndex()
       << ( _isReflected ? ", reflect" : "" );

    if ( more )
        ss << ", mode(" << GetHexString( modes ) << ")"
           << ", uid(" << GetHexString( _uid ) << ")"
           << ", speed(" << Speed::String( GetSpeed() ) << ", " << GetSpeed() << ")"
           << ", hp(" << _hitPoints << ")"
           << ", died(" << _deadCount << ")";

    ss << " ]";

    return ss.str();
}

bool Battle::Unit::isRetaliationAllowed() const
{
    if ( _frostbitten || hasMagicArrows() || isSuspended() ) return false;
    // Hypnotized units never respond to an attack
    if ( Modes( SP_HYPNOTIZE ) ) {
        return false;
    }

    // Blindness can be cast by an attacking unit. There should never be any retaliation in this case.
    if ( Modes( SP_BLIND ) && !_blindRetaliation ) {
        return false;
    }

    // Paralyzing magic can be cast by an attacking unit. There should never be any retaliation in this case.
    if ( Modes( IS_PARALYZE_MAGIC ) ) {
        return false;
    }

    return ( !Modes( TR_RETALIATED ) );
}

void Battle::Unit::setRetaliationAsCompleted()
{
    if ( isAbilityPresent( fheroes2::MonsterAbilityType::UNLIMITED_RETALIATION ) ) {
        return;
    }

    SetModes( TR_RETALIATED );
}

void Battle::Unit::PostAttackAction( const Unit & enemy )
{
    if ( isArchers() && !isHandFighting( *this, enemy ) ) {
        PostShotAction();
    }
    else {
        ResetModes( LUCK_GOOD | LUCK_BAD );
    }
}

void Battle::Unit::PostShotAction()
{
    assert( isArchers() );
    if ( hasMagicArrows() ) {
        if ( --_shotsLeft == 0 ) {
            _dismissSummon();
        }
        return;
    }
    const HeroBase * hero = GetCommander();

    if ( hero == nullptr || !hero->GetBagArtifacts().isArtifactBonusPresent( fheroes2::ArtifactBonusType::ENDLESS_AMMUNITION ) ) {
        assert( !Modes( CAP_TOWER ) && _shotsLeft > 0 );

        --_shotsLeft;
    }
    ResetModes( LUCK_GOOD | LUCK_BAD );
}

uint32_t Battle::Unit::GetAttack() const
{
    uint32_t res = ArmyTroop::GetAttack();

    if ( Modes( SP_BLOODLUST ) ) {
        res += Spell( Spell::BLOODLUST ).ExtraValue();
    }

    return _wastingAttack ? ( res > _wastingAttack ? res - _wastingAttack : 1U ) : res;
}

bool Battle::Unit::isIgnoringMoat() const
{
    const HeroBase * commander = GetCommander();
    return commander && commander->GetBagArtifacts().isArtifactBonusPresent( fheroes2::ArtifactBonusType::IGNORE_MOAT );
}

uint32_t Battle::Unit::GetDefense() const
{
    if ( _frostbitten ) return 0;
    uint32_t res = ArmyTroop::GetDefense();

    if ( Modes( SP_STONESKIN ) ) {
        res += Spell( Spell::STONESKIN ).ExtraValue();
    }
    else if ( Modes( SP_STEELSKIN ) ) {
        res += Spell( Spell::STEELSKIN ).ExtraValue();
    }

    if ( _disruptingRaysNum ) {
        const uint32_t step = _disruptingRaysNum * Spell( Spell::DISRUPTINGRAY ).ExtraValue();

        if ( step >= res ) {
            res = 1;
        }
        else {
            res -= step;
        }
    }

    if ( _wastingDefense ) {
        res = res > _wastingDefense ? res - _wastingDefense : 1U;
    }

    const Castle * castle = Arena::GetCastle();

    if ( !isIgnoringMoat() && castle && castle->isBuild( BUILD_MOAT ) && ( Board::isMoatIndex( GetHeadIndex(), *this ) || Board::isMoatIndex( GetTailIndex(), *this ) ) ) {
        const uint32_t step = GameStatic::GetBattleMoatReduceDefense();

        if ( step >= res ) {
            res = 1;
        }
        else {
            res -= step;
        }
    }

    return res;
}

double Battle::Unit::evaluateThreatForUnit( const Unit & defender ) const
{
    const Unit & attacker = *this;

    const uint32_t attackerDamageToDefender = attacker.getPotentialDamage( defender );
    double attackerThreat = attackerDamageToDefender;

    {
        const double distanceModifier = [&defender, &attacker]() {
            if ( defender.Modes( CAP_TOWER ) ) {
                return 1.0;
            }

            if ( attacker.isFlying() || attacker.isArchers() ) {
                return 1.0;
            }

            const uint32_t attackerSpeed = attacker.GetSpeed( true, false );
            assert( attackerSpeed > Speed::STANDING );

            const uint32_t attackRange = attackerSpeed + 1;

            const uint32_t distance = Board::GetDistance( attacker.GetPosition(), defender.GetPosition() );
            assert( distance > 0 );

            if ( distance <= attackRange ) {
                return 1.0;
            }

            return 1.5 * static_cast<double>( distance ) / static_cast<double>( attackerSpeed );
        }();

        attackerThreat /= distanceModifier;
    }

    if ( attacker.isDoubleAttack() ) {
        // The following logic of accounting for potential retaliatory damage is intended only for the case when one unit directly attacks another, and will not work in
        // cases where one unit attacks several units at once
        assert( !attacker.isAbilityPresent( fheroes2::MonsterAbilityType::TWO_CELL_MELEE_ATTACK )
                && !attacker.isAbilityPresent( fheroes2::MonsterAbilityType::ALL_ADJACENT_CELL_MELEE_ATTACK )
                && !attacker.isAbilityPresent( fheroes2::MonsterAbilityType::AREA_SHOT ) );

        const uint32_t retaliatoryDamage = [&defender, &attacker, attackerDamageToDefender]() -> uint32_t {
            if ( defender.Modes( CAP_TOWER ) ) {
                return 0;
            }

            if ( attacker.isIgnoringRetaliation() ) {
                return 0;
            }

            if ( attacker.isArchers() && !attacker.isHandFighting() ) {
                return 0;
            }

            return defender.EstimateRetaliatoryDamage( attackerDamageToDefender, &attacker );
        }();

        // If the defender is able to retaliate the attacker after his first attack, then the attacker's second attack can cause less damage than the first
        if ( retaliatoryDamage > 0 ) {
            assert( attacker.GetHitPoints() > 0 );

            // Rough but quick estimate
            attackerThreat += attackerThreat * ( 1.0 - std::min( static_cast<double>( retaliatoryDamage ) / static_cast<double>( attacker.GetHitPoints() ), 1.0 ) );
        }
        // Otherwise, estimate the second attack as approximately equal to the first in damage
        else {
            attackerThreat *= 2;
        }
    }

    if ( attacker.isAbilityPresent( fheroes2::MonsterAbilityType::ENEMY_HALVING ) ) {
        attackerThreat *= 2;
    }

    if ( attacker.isAbilityPresent( fheroes2::MonsterAbilityType::SOUL_EATER ) ) {
        attackerThreat *= 3;
    }

    if ( attacker.isAbilityPresent( fheroes2::MonsterAbilityType::HP_DRAIN ) ) {
        attackerThreat *= 1.3;
    }

    if ( attacker.isAbilityPresent( fheroes2::MonsterAbilityType::DOUBLE_DAMAGE_TO_DRAGONS ) && defender.isDragons() ) {
        attackerThreat *= 1.15;
    }
    if ( attacker.isAbilityPresent( fheroes2::MonsterAbilityType::WASTING ) && defender.AllowApplySpell( Spell::DISRUPTINGRAY, nullptr ) ) {
        attackerThreat *= 1.1;
    }

    {
        const std::vector<fheroes2::MonsterAbility> & attackerAbilities = fheroes2::getMonsterData( id ).battleStats.abilities;

        if ( const auto doom = std::find( attackerAbilities.begin(), attackerAbilities.end(), fheroes2::MonsterAbilityType::DOOM_ON_HIT );
             doom != attackerAbilities.end() && !defender.isDoomed() && defender.AllowApplySpell( Spell::DOOM, nullptr, false, &attacker ) ) {
            const uint32_t tick = std::max( 1U, defender.Monster::GetHitPoints() / 4 );
            attackerThreat += std::min<double>( defender.GetHitPoints(), tick * 2.0 ) * doom->percentage / 100.0;
        }

        if ( const auto eye = std::find( attackerAbilities.begin(), attackerAbilities.end(), fheroes2::MonsterAbilityType::EVIL_EYE ); eye != attackerAbilities.end() ) {
            const uint32_t killBudget = attacker.GetCount() / eye->value + ( attacker.GetCount() % eye->value != 0 ? 1U : 0U );
            const uint32_t kills = std::min( killBudget, defender.GetCount() );
            const double damage = std::min( static_cast<double>( defender.GetHitPoints() ), static_cast<double>( kills ) * defender.Monster::GetHitPoints() );
            attackerThreat += damage * eye->percentage / 100.0;
        }

        for ( auto abilityIter = attackerAbilities.begin(); abilityIter != attackerAbilities.end(); ++abilityIter ) {
            if ( abilityIter->type != fheroes2::MonsterAbilityType::SPELL_CASTER ) continue;
            const auto getDefenderDamage = [&defender]() {
                if ( defender.Modes( SP_CURSE ) ) {
                    return defender.GetDamageMin();
                }

                if ( defender.Modes( SP_BLESS ) ) {
                    return defender.GetDamageMax();
                }

                return ( defender.GetDamageMin() + defender.GetDamageMax() ) / 2;
            };

            switch ( abilityIter->value ) {
            case Spell::BLIND:
            case Spell::PARALYZE:
            case Spell::PETRIFY:
                // Creature's built-in magic resistance (not 100% immunity but resistance, as, for example, with Dwarves) never works against the built-in magic of
                // another creature (for example, Unicorn's Blind ability). Only the probability of triggering the built-in magic matters.
                if ( defender.AllowApplySpell( static_cast<int32_t>( abilityIter->value ), nullptr, false, &attacker ) ) {
                    attackerThreat += static_cast<double>( getDefenderDamage() ) * abilityIter->percentage / 100.0;
                }
                break;
            case Spell::DISPEL:
                // TODO: add the logic to evaluate this spell value.
                break;
            case Spell::CURSE:
                // Creature's built-in magic resistance (not 100% immunity but resistance, as, for example, with Dwarves) never works against the built-in magic of
                // another creature (for example, Unicorn's Blind ability). Only the probability of triggering the built-in magic matters.
                if ( defender.AllowApplySpell( static_cast<int32_t>( abilityIter->value ), nullptr, false, &attacker ) ) {
                    attackerThreat += static_cast<double>( getDefenderDamage() ) * abilityIter->percentage / 100.0 / 10.0;
                }
                break;
            default:
                if ( const Spell spell( abilityIter->value ); spell.isDamage() && defender.AllowApplySpell( spell, nullptr, false, &attacker ) ) {
                    attackerThreat += defender.CalculateSpellDamage( spell, attacker.getOnHitSpellPower( spell.GetID() ), nullptr, 0, false ) * abilityIter->percentage / 100.0;
                }
                break;
            }
        }
    }

    // Give the mirror images a higher priority, as they can be destroyed in 1 hit
    if ( attacker.Modes( CAP_MIRRORIMAGE ) ) {
        attackerThreat *= 10;
    }

    // Heavy penalty for hitting our own units
    if ( attacker.GetColor() == defender.GetCurrentColor() ) {
        // TODO: remove this temporary assertion
        assert( dynamic_cast<const Battle::Tower *>( this ) == nullptr );

        attackerThreat *= -2;
    }
    // Negative value of units that changed the side
    else if ( attacker.GetColor() != attacker.GetCurrentColor() ) {
        attackerThreat *= -1;
    }
    // Ignore disabled enemy units
    else if ( attacker.isImmovable() ) {
        attackerThreat = 0;
    }
    // Reduce the priority of those enemy units that have already got their turn
    else if ( attacker.Modes( TR_MOVED ) ) {
        attackerThreat /= 1.25;
    }

    return attackerThreat;
}

Funds Battle::Unit::GetSurrenderCost() const
{
    // Resurrected (not truly resurrected) units should not be taken into account when calculating the cost of surrender
    return GetCost() * ( GetDead() > GetMaxCount() ? 0 : GetMaxCount() - GetDead() );
}

int Battle::Unit::GetControl() const
{
    return !GetArmy() ? CONTROL_AI : GetArmy()->GetControl();
}

uint32_t Battle::Unit::getResistanceMode( const Spell & spell )
{
    switch ( spell.GetID() ) {
    case Spell::RESISTFIRE:
    case Spell::MASSRESISTFIRE: return SP_RESIST_FIRE;
    case Spell::RESISTWATER:
    case Spell::MASSRESISTWATER: return SP_RESIST_WATER;
    case Spell::RESISTAIR:
    case Spell::MASSRESISTAIR: return SP_RESIST_AIR;
    case Spell::RESISTEARTH:
    case Spell::MASSRESISTEARTH: return SP_RESIST_EARTH;
    default: return 0;
    }
}

void Battle::Unit::_spellModesAction( const Spell & spell, uint32_t duration, const HeroBase * applyingHero )
{
    if ( applyingHero && spell != Spell::REGENERATION ) {
        if ( spell == Spell::PETRIFY ) {
            duration = 3;
        }
        duration += applyingHero->GetBagArtifacts().getTotalArtifactEffectValue( fheroes2::ArtifactBonusType::EVERY_COMBAT_SPELL_DURATION );
    }

    switch ( spell.GetID() ) {
    case Spell::DISJUNCTION:
        applyDisjunction();
        break;
    case Spell::REGENERATION:
        _addAffection( SP_REGENERATION, duration );
        break;
    case Spell::RESISTFIRE:
    case Spell::RESISTWATER:
    case Spell::RESISTAIR:
    case Spell::RESISTEARTH:
    case Spell::MASSRESISTFIRE:
    case Spell::MASSRESISTWATER:
    case Spell::MASSRESISTAIR:
    case Spell::MASSRESISTEARTH:
        _addAffection( getResistanceMode( spell ), duration );
        break;
    case Spell::BLESS:
    case Spell::MASSBLESS:
        _replaceAffection( SP_CURSE, SP_BLESS, duration );
        break;

    case Spell::BLOODLUST:
    case Spell::MASSBLOODLUST:
        _addAffection( SP_BLOODLUST, 3 );
        break;

    case Spell::CURSE:
    case Spell::MASSCURSE:
        _replaceAffection( SP_BLESS, SP_CURSE, duration );
        break;

    case Spell::HASTE:
    case Spell::MASSHASTE:
        _replaceAffection( SP_SLOW, SP_HASTE, duration );
        break;

    case Spell::DISPEL:
    case Spell::MASSDISPEL:
        _doomedRounds = 0;
        removeAffection( IS_MAGIC );
        break;

    case Spell::SHIELD:
    case Spell::MASSSHIELD:
        _addAffection( SP_SHIELD, duration );
        _shieldCastleProtection = fheroes2ex::ScenarioRules::get().spellOverride( spell.GetID() ).castleDefenseProtection.value_or( false );
        break;

    case Spell::SLOW:
    case Spell::MASSSLOW:
        _replaceAffection( SP_HASTE, SP_SLOW, duration );
        break;

    case Spell::STONESKIN:
    case Spell::MASSSTONESKIN:
        _replaceAffection( SP_STEELSKIN, SP_STONESKIN, duration );
        break;

    case Spell::BLIND:
        _addAffection( SP_BLIND, duration );
        // Blindness can be cast by an attacking unit. In this case, there should be no response to the attack.
        _blindRetaliation = false;
        break;

    case Spell::DRAGONSLAYER:
        _addAffection( SP_DRAGONSLAYER, duration );
        break;

    case Spell::STEELSKIN:
        _replaceAffection( SP_STONESKIN, SP_STEELSKIN, duration );
        break;

    case Spell::ANTIMAGIC:
        _doomedRounds = 0;
        _replaceAffection( IS_MAGIC, SP_ANTIMAGIC, duration );
        break;

    case Spell::PARALYZE:
        _addAffection( SP_PARALYZE, duration );
        break;

    case Spell::BERSERKER:
        _replaceAffection( SP_HYPNOTIZE, SP_BERSERKER, duration );
        break;

    case Spell::HYPNOTIZE:
        _replaceAffection( SP_BERSERKER, SP_HYPNOTIZE, duration );
        break;

    case Spell::PETRIFY:
        _addAffection( SP_STONE, duration );
        break;

    case Spell::MIRRORIMAGE:
        // Special case, CAP_MIRROROWNER mode will be set when mirror image unit will be created
        _affected.AddMode( CAP_MIRROROWNER, duration );
        break;

    case Spell::DISRUPTINGRAY:
        ++_disruptingRaysNum;
        break;

    default:
        assert( 0 );
        break;
    }
}

void Battle::Unit::_spellApplyDamage( const Spell & spell, const uint32_t spellPower, const HeroBase * applyingHero, TargetInfo & target, const Unit * creatureCaster )
{
    assert( spell.isDamage() );

    const uint32_t dmg = CalculateSpellDamage( spell, spellPower, applyingHero, target.damage, false /* ignore defending hero */, false, creatureCaster );

    if ( spell == Spell::DOOM ) {
        applyDoom();
    }
    if ( spell == Spell::BANISH ) {
        if ( !Modes( CAP_SUMMONELEM | CAP_MIRRORIMAGE ) ) {
            _suspendedRounds = Spell::banishmentDuration;
            _banishDamageOnReturn = dmg;
            SwitchAnimation( Monster_Info::STATIC );
            return;
        }
        // Allow no automatic return from banishment.
        _returningUsed = true;
    }

    // apply damage
    if ( dmg ) {
        target.damage = dmg;
        target.killed = _applyDamage( dmg );
    }
}

uint32_t Battle::Unit::CalculateSpellDamage( const Spell & spell, uint32_t spellPower, const HeroBase * applyingHero, const uint32_t targetDamage,
                                             const bool ignoreDefendingHero, const bool ignoreSpellProtections, const Unit * creatureCaster ) const
{
    assert( spell.isDamage() );

    if ( spell == Spell::BANISH ) {
        if ( Modes( CAP_SUMMONELEM | CAP_MIRRORIMAGE ) ) {
            return GetHitPoints();
        }
        if ( !isElemental() ) {
            return 0;
        }
    }

    const bool stripped = _disjoined || ignoreSpellProtections;
    const HeroBase * defendingCommander = GetCommander();
    if ( spell == Spell::ARMAGEDDON && defendingCommander && defendingCommander->hasArtifact( Artifact::ARMAGEDDONS_BLADE ) ) return 0;
    const bool solmyr = creatureCaster && creatureCaster->isSolmyr();
    const uint32_t damagePerPower = solmyr && spell == Spell::LIGHTNINGBOLT ? Spell( Spell::CHAINLIGHTNING ).Damage() : spell.Damage();
    uint32_t dmg = damagePerPower * fheroes2::getEffectiveSpellPower( spell, spellPower, applyingHero );
    if ( spell == Spell::BANISH ) {
        dmg = fheroes2::getSummoningSpellEffect( dmg, applyingHero );
    }

    // If multiple options are suitable at the same time, then the abilities are considered first (in order from more specific to less specific),
    // and then the weaknesses are considered (also in order from more specific to less specific)
    {
        const std::vector<fheroes2::MonsterAbility> & abilities = fheroes2::getMonsterData( GetID() ).battleStats.abilities;
        const std::vector<fheroes2::MonsterWeakness> & weaknesses = fheroes2::getMonsterData( GetID() ).battleStats.weaknesses;

        // Abilities
        //
        if ( const auto certainSpellDmgRedIter
             = std::find( abilities.begin(), abilities.end(),
                          std::make_pair( fheroes2::MonsterAbilityType::CERTAIN_SPELL_DAMAGE_REDUCTION, static_cast<uint32_t>( spell.GetID() ) ) );
             !stripped && certainSpellDmgRedIter != abilities.end() ) {
            dmg = dmg * certainSpellDmgRedIter->percentage / 100;
        }
        else if ( const auto elementalSpellDmgRedIter = std::find( abilities.begin(), abilities.end(), fheroes2::MonsterAbilityType::ELEMENTAL_SPELL_DAMAGE_REDUCTION );
                  !stripped && elementalSpellDmgRedIter != abilities.end() && spell.isElementalSpell() ) {
            dmg = dmg * elementalSpellDmgRedIter->percentage / 100;
        }
        //
        // Weaknesses
        //
        else if ( const auto certainSpellExtraDmgIter
                  = std::find( weaknesses.begin(), weaknesses.end(),
                               std::make_pair( fheroes2::MonsterWeaknessType::EXTRA_DAMAGE_FROM_CERTAIN_SPELL, static_cast<uint32_t>( spell.GetID() ) ) );
                  certainSpellExtraDmgIter != weaknesses.end() ) {
            dmg = dmg * ( 100 + certainSpellExtraDmgIter->percentage ) / 100;
        }
        else if ( ( isWeaknessPresent( fheroes2::MonsterWeaknessType::DOUBLE_DAMAGE_FROM_FIRE_SPELLS ) && spell.isFire() )
                  || ( isWeaknessPresent( fheroes2::MonsterWeaknessType::DOUBLE_DAMAGE_FROM_COLD_SPELLS ) && spell.isCold() ) ) {
            dmg *= 2;
        }
    }

    {
        const HeroBase * defendingHero = GetCommander();
        const bool useDefendingHeroArts = defendingHero && !ignoreDefendingHero;

        switch ( spell.GetID() ) {
        case Spell::COLDRAY:
        case Spell::COLDRING: {
            std::vector<int32_t> extraDamagePercent
                = applyingHero ? applyingHero->GetBagArtifacts().getTotalArtifactMultipliedPercent( fheroes2::ArtifactBonusType::COLD_SPELL_EXTRA_EFFECTIVENESS_PERCENT ) : std::vector<int32_t>{};
            for ( const int32_t value : extraDamagePercent ) {
                dmg = dmg * ( 100 + value ) / 100;
            }

            if ( useDefendingHeroArts && !stripped ) {
                const std::vector<int32_t> damageReductionPercent
                    = defendingHero->GetBagArtifacts().getTotalArtifactMultipliedPercent( fheroes2::ArtifactBonusType::COLD_SPELL_DAMAGE_REDUCTION_PERCENT );
                for ( const int32_t value : damageReductionPercent ) {
                    dmg = dmg * ( 100 - value ) / 100;
                }
            }

            if ( useDefendingHeroArts ) {
                extraDamagePercent = defendingHero->GetBagArtifacts().getTotalArtifactMultipliedPercent( fheroes2::ArtifactCurseType::COLD_SPELL_EXTRA_DAMAGE_PERCENT );
                for ( const int32_t value : extraDamagePercent ) {
                    dmg = dmg * ( 100 + value ) / 100;
                }
            }

            break;
        }
        case Spell::FIREBALL:
        case Spell::FIREBLAST: {
            std::vector<int32_t> extraDamagePercent
                = applyingHero ? applyingHero->GetBagArtifacts().getTotalArtifactMultipliedPercent( fheroes2::ArtifactBonusType::FIRE_SPELL_EXTRA_EFFECTIVENESS_PERCENT ) : std::vector<int32_t>{};
            for ( const int32_t value : extraDamagePercent ) {
                dmg = dmg * ( 100 + value ) / 100;
            }

            if ( useDefendingHeroArts && !stripped ) {
                const std::vector<int32_t> damageReductionPercent
                    = defendingHero->GetBagArtifacts().getTotalArtifactMultipliedPercent( fheroes2::ArtifactBonusType::FIRE_SPELL_DAMAGE_REDUCTION_PERCENT );
                for ( const int32_t value : damageReductionPercent ) {
                    dmg = dmg * ( 100 - value ) / 100;
                }
            }

            if ( useDefendingHeroArts ) {
                extraDamagePercent = defendingHero->GetBagArtifacts().getTotalArtifactMultipliedPercent( fheroes2::ArtifactCurseType::FIRE_SPELL_EXTRA_DAMAGE_PERCENT );
                for ( const int32_t value : extraDamagePercent ) {
                    dmg = dmg * ( 100 + value ) / 100;
                }
            }

            break;
        }
        case Spell::LIGHTNINGBOLT:
        case Spell::CHAINLIGHTNING: {
            const std::vector<int32_t> extraDamagePercent
                = applyingHero ? applyingHero->GetBagArtifacts().getTotalArtifactMultipliedPercent( fheroes2::ArtifactBonusType::LIGHTNING_SPELL_EXTRA_EFFECTIVENESS_PERCENT ) : std::vector<int32_t>{};
            for ( const int32_t value : extraDamagePercent ) {
                dmg = dmg * ( 100 + value ) / 100;
            }

            if ( useDefendingHeroArts && !stripped ) {
                const std::vector<int32_t> damageReductionPercent
                    = defendingHero->GetBagArtifacts().getTotalArtifactMultipliedPercent( fheroes2::ArtifactBonusType::LIGHTNING_SPELL_DAMAGE_REDUCTION_PERCENT );
                for ( const int32_t value : damageReductionPercent ) {
                    dmg = dmg * ( 100 - value ) / 100;
                }
            }

            if ( spell.GetID() == Spell::CHAINLIGHTNING ) {
                switch ( targetDamage ) {
                case 0:
                    break;
                case 1:
                    dmg /= 2;
                    break;
                case 2:
                    dmg /= 4;
                    break;
                case 3:
                    dmg /= 8;
                    break;
                default:
                    break;
                }
            }

            break;
        }
        case Spell::ELEMENTALSTORM:
        case Spell::ARMAGEDDON: {
            if ( useDefendingHeroArts && !stripped ) {
                const std::vector<int32_t> damageReductionPercent
                    = defendingHero->GetBagArtifacts().getTotalArtifactMultipliedPercent( fheroes2::ArtifactBonusType::ELEMENTAL_SPELL_DAMAGE_REDUCTION_PERCENT );
                for ( const int32_t value : damageReductionPercent ) {
                    dmg = dmg * ( 100 - value ) / 100;
                }
            }

            break;
        }
        default:
            break;
        }
    }

    dmg = fheroes2::applyElementalArtifactDamageBonuses( spell, dmg, applyingHero );
    if ( solmyr ) dmg *= 2;
    const Spell protection = spell.resistanceSpell();
    if ( !ignoreSpellProtections && protection.isValid() && Modes( getResistanceMode( protection ) ) ) {
        dmg = static_cast<uint32_t>( static_cast<uint64_t>( dmg ) * ( 100 - protection.ExtraValue() ) / 100 );
    }
    return dmg;
}

void Battle::Unit::_spellRestoreAction( const Spell & spell, const uint32_t spellPoints, const HeroBase * applyingHero )
{
    switch ( spell.GetID() ) {
    case Spell::CURE:
    case Spell::MASSCURE:
        // clear bad magic
        removeAffection( IS_BAD_MAGIC );

        _healTopCreature( fheroes2::getHPRestorePoints( spell, spellPoints, applyingHero ) );
        break;

    case Spell::RESURRECT:
    case Spell::ANIMATEDEAD:
    case Spell::RESURRECTTRUE: {
        if ( !isValid() ) {
            Graveyard * graveyard = Arena::GetGraveyard();
            assert( graveyard != nullptr );

            graveyard->removeUnit( this );
        }

        const uint32_t restore = fheroes2::getResurrectPoints( spell, spellPoints, applyingHero );
        const uint32_t missing = GetMissingHitPoints();
        const uint32_t resurrect = _resurrect( restore, false, ( spell == Spell::RESURRECT ) );
        if ( restore > missing ) {
            _healTopCreature( restore - missing );
        }

        // Put the unit back on the board
        SetPosition( GetPosition() );

        if ( Arena::GetInterface() ) {
            std::string str( _n( "%{count} %{name} rises from the dead!", "%{count} %{name} rise from the dead!", resurrect ) );
            StringReplace( str, "%{count}", resurrect );
            StringReplace( str, "%{name}", Monster::GetPluralName( resurrect ) );
            Arena::GetInterface()->setStatus( str, true );
        }
        break;
    }

    default:
        assert( 0 );
        break;
    }
}

bool Battle::Unit::isDoubleAttack() const
{
    if ( !isArchers() || isHandFighting() ) {
        return isAbilityPresent( fheroes2::MonsterAbilityType::DOUBLE_MELEE_ATTACK );
    }

    // Archers with double shooting ability can only fire a second shot if they have enough ammo
    if ( isAbilityPresent( fheroes2::MonsterAbilityType::DOUBLE_SHOOTING ) ) {
        return GetShots() > 1;
    }

    return false;
}

bool Battle::Unit::hasRemovableSpellProtections() const
{
    if ( Modes( disjunctionSpellModes ) ) return true;
    if ( _disjoined ) return false;

    for ( const auto & ability : fheroes2::getMonsterData( GetID() ).battleStats.abilities ) {
        switch ( ability.type ) {
        case fheroes2::MonsterAbilityType::MAGIC_RESISTANCE:
            if ( ability.percentage > 0 ) return true;
            break;
        case fheroes2::MonsterAbilityType::ELEMENTAL_SPELL_DAMAGE_REDUCTION:
        case fheroes2::MonsterAbilityType::CERTAIN_SPELL_DAMAGE_REDUCTION:
            if ( ability.percentage < 100 ) return true;
            break;
        default:
            break;
        }
    }

    if ( const HeroBase * commander = GetCommander() ) {
        const auto & bag = commander->GetBagArtifacts();
        for ( const auto bonus : { fheroes2::ArtifactBonusType::COLD_SPELL_DAMAGE_REDUCTION_PERCENT,
                                  fheroes2::ArtifactBonusType::FIRE_SPELL_DAMAGE_REDUCTION_PERCENT,
                                  fheroes2::ArtifactBonusType::LIGHTNING_SPELL_DAMAGE_REDUCTION_PERCENT,
                                  fheroes2::ArtifactBonusType::ELEMENTAL_SPELL_DAMAGE_REDUCTION_PERCENT } ) {
            if ( bag.isArtifactBonusPresent( bonus ) ) return true;
        }
    }
    return false;
}

void Battle::Unit::applyDisjunction()
{
    _disjoined = true;
    removeAffection( disjunctionSpellModes );
}

uint32_t Battle::Unit::GetMagicResist( const Spell & spell, const HeroBase * applyingHero, const Unit * creatureCaster, const bool ignoreSpellProtections ) const
{
    if ( isSuspended() ) {
        return 100;
    }
    if ( spell == Spell::DISJUNCTION ) {
        return hasRemovableSpellProtections() ? 0 : 100;
    }
    const bool stripped = _disjoined || ignoreSpellProtections;
    if ( !ignoreSpellProtections && Modes( SP_ANTIMAGIC ) ) {
        return 100;
    }
    if ( spell == Spell::MIRRORIMAGE && hasMagicArrows() ) {
        return 100;
    }

    if ( spell == Spell::MASSSTONESKIN && Modes( SP_STEELSKIN ) ) return 100;
    switch ( spell.GetID() ) {
    case Spell::CURE:
    case Spell::MASSCURE:
        if ( getHealableHitPoints() == 0 && !( modes & IS_BAD_MAGIC ) ) {
            return 100;
        }
        break;

    case Spell::RESURRECT:
    case Spell::RESURRECTTRUE:
    case Spell::ANIMATEDEAD:
        if ( _isHealingBlocked() || GetCount() == _maxCount ) {
            return 100;
        }
        break;

    case Spell::DISPEL:
    case Spell::MASSDISPEL:
        if ( !hasDispellableMagic() ) {
            return 100;
        }
        break;

    case Spell::REGENERATION:
        if ( _isHealingBlocked() || isRegenerating() ) {
            return 100;
        }
        break;

    case Spell::HYPNOTIZE:
        if ( fheroes2::getHypnotizeMonsterHPPoints( spell, applyingHero ? applyingHero->GetPower() : creatureCaster ? creatureCaster->getOnHitSpellPower( spell.GetID() )
                                                                                                               : fheroes2::spellPowerForBuiltinMonsterSpells, applyingHero ) < GetHitPoints() ) {
            return 100;
        }
        break;

    default:
        break;
    }

    const Artifact spellImmunityArt = getImmunityArtifactForSpell( GetCommander(), spell );
    if ( spellImmunityArt.isValid() ) {
        return 100;
    }

    bool bypassMagicResistance = false;
    if ( creatureCaster != nullptr && applyingHero == nullptr ) {
        const auto & abilities = fheroes2::getMonsterData( creatureCaster->GetID() ).battleStats.abilities;
        const bool isBuiltinSpell = std::any_of( abilities.begin(), abilities.end(), [&spell]( const fheroes2::MonsterAbility & ability ) {
            return ability.type == fheroes2::MonsterAbilityType::SPELL_CASTER && static_cast<int>( ability.value ) == spell.GetID();
        } );
        if ( const auto * rules = fheroes2ex::ScenarioRules::get().unitOverride( creatureCaster->GetID() ); rules != nullptr && isBuiltinSpell ) {
            bypassMagicResistance = rules->onHitSpellBypassMagicResistance.value_or( false );
        }
    }
    if ( applyingHero && isDragons() && applyingHero->GetColor() != GetArmyColor() && spell.Level() >= 4 && spell.Level() <= 5
         && applyingHero->hasArtifact( Artifact::PANOPLY_DRAGON_SLAYER ) ) {
        bypassMagicResistance = true;
    }
    return fheroes2::getSpellResistance( id, spell.GetID(), bypassMagicResistance, isUndead(), stripped );
}

const fheroes2::MonsterAbility * Battle::Unit::rollOnHitAbility( Rand::PCG32 & randomGenerator ) const
{
    const std::vector<fheroes2::MonsterAbility> & abilities = fheroes2::getMonsterData( GetID() ).battleStats.abilities;

    const auto abilityIter = std::find( abilities.begin(), abilities.end(), fheroes2::MonsterAbilityType::SPELL_CASTER );
    const auto eye = std::find( abilities.begin(), abilities.end(), fheroes2::MonsterAbilityType::EVIL_EYE );
    if ( abilityIter == abilities.end() && eye == abilities.end() ) {
        return nullptr;
    }

    const uint32_t roll = Rand::GetWithGen( 1, 100, randomGenerator );
    const uint32_t eyeChance = eye == abilities.end() ? 0 : eye->percentage;
    if ( roll <= eyeChance ) {
        return &*eye;
    }
    uint32_t limit = eyeChance;
    for ( const auto & ability : abilities ) {
        if ( ability.type != fheroes2::MonsterAbilityType::SPELL_CASTER ) continue;
        limit += ability.percentage;
        if ( roll <= limit ) return &ability;
    }
    return nullptr;
}

bool Battle::Unit::SwitchAnimation( const int rule, const bool reverse /* = false */ )
{
    if ( rule == Monster_Info::STATIC && GetAnimationState() != Monster_Info::IDLE ) {
        // Reset the delay before switching to the 'IDLE' animation from 'STATIC'.
        checkIdleDelay();
    }

    return ( animation.switchAnimation( rule, reverse ) && animation.isValid() );
}

bool Battle::Unit::SwitchAnimation( const std::vector<int> & animationList, const bool reverse /* = false */ )
{
    return ( animation.switchAnimation( animationList, reverse ) && animation.isValid() );
}

int Battle::Unit::M82Attk( const Unit & enemy ) const
{
    const fheroes2::MonsterSound & sounds = fheroes2::getMonsterData( id ).sounds;

    if ( isArchers() && !isHandFighting( *this, enemy ) ) {
        // Added a new shooter without sound? Grant him a voice!
        assert( sounds.rangeAttack != M82::UNKNOWN );
        return sounds.rangeAttack;
    }

    assert( sounds.meleeAttack != M82::UNKNOWN );
    return sounds.meleeAttack;
}

int Battle::Unit::M82Kill() const
{
    return fheroes2::getMonsterData( id ).sounds.death;
}

int Battle::Unit::M82Move() const
{
    return fheroes2::getMonsterData( id ).sounds.movement;
}

int Battle::Unit::M82Wnce() const
{
    return fheroes2::getMonsterData( id ).sounds.wince;
}

int Battle::Unit::M82Expl() const
{
    return fheroes2::getMonsterData( id ).sounds.explosion;
}

int Battle::Unit::M82Tkof() const
{
    return fheroes2::getMonsterData( id ).sounds.takeoff;
}

int Battle::Unit::M82Land() const
{
    return fheroes2::getMonsterData( id ).sounds.landing;
}

fheroes2::Point Battle::Unit::GetBackPoint() const
{
    const fheroes2::Rect & rt = _position.GetRect();
    return _isReflected ? fheroes2::Point( rt.x + rt.width, rt.y + rt.height / 2 ) : fheroes2::Point( rt.x, rt.y + rt.height / 2 );
}

fheroes2::Point Battle::Unit::GetCenterPoint() const
{
    const fheroes2::Sprite & sprite = Assets::getImage( GetMonsterSprite(), GetFrame() );

    const fheroes2::Rect & pos = _position.GetRect();
    const int32_t centerY = pos.y + pos.height + sprite.y() / 2 - 10;

    return { pos.x + pos.width / 2, centerY };
}

fheroes2::Point Battle::Unit::GetStartMissileOffset( const size_t direction ) const
{
    return animation.getProjectileOffset( direction );
}

PlayerColor Battle::Unit::GetCurrentColor() const
{
    if ( Modes( SP_BERSERKER ) ) {
        return PlayerColor::UNUSED; // Be aware of unknown color
    }

    if ( Modes( SP_HYPNOTIZE ) ) {
        const Arena * arena = GetArena();
        assert( arena != nullptr );

        return arena->GetOppositeColor( GetArmyColor() );
    }

    return GetColor();
}

PlayerColor Battle::Unit::GetCurrentOrArmyColor() const
{
    const PlayerColor color = GetCurrentColor();

    // Unknown color in case of SP_BERSERKER mode
    if ( color == PlayerColor::UNUSED ) {
        return GetArmyColor();
    }

    return color;
}

int Battle::Unit::GetCurrentControl() const
{
    // Let's say that berserkers belong to AI, which is not present in the battle
    if ( Modes( SP_BERSERKER ) ) {
        return CONTROL_AI;
    }

    if ( Modes( SP_HYPNOTIZE ) ) {
        const Arena * arena = GetArena();
        assert( arena != nullptr );

        return arena->getForce( GetCurrentColor() ).GetControl();
    }

    return GetControl();
}

const HeroBase * Battle::Unit::GetCommander() const
{
    return GetArmy() ? GetArmy()->GetCommander() : nullptr;
}

const HeroBase * Battle::Unit::GetCurrentOrArmyCommander() const
{
    const Arena * arena = GetArena();
    assert( arena != nullptr );

    return arena->getCommander( GetCurrentOrArmyColor() );
}

void Battle::Unit::_addAffection( const uint32_t mode, const uint32_t duration )
{
    assert( CountBits( mode ) == 1 );

    SetModes( mode );

    _affected.AddMode( mode, duration );
}

void Battle::Unit::removeAffection( const uint32_t mode )
{
    ResetModes( mode );

    _affected.RemoveMode( mode );
}

void Battle::Unit::_replaceAffection( const uint32_t modeToReplace, const uint32_t replacementMode, const uint32_t duration )
{
    removeAffection( modeToReplace & ~FROZEN );
    _addAffection( replacementMode, duration );
}
