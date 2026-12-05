/***************************************************************************
 *   fheroes2: https://github.com/ihhub/fheroes2                           *
 *   Copyright (C) 2020 - 2026                                             *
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

#include "ai_common.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cmath>
#include <numeric>
#include <set>
#include <map>
#include <optional>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

#include "army.h"
#include "army_troop.h"
#include "ai_planner.h"
#include "artifact_ultimate.h"
#include "castle.h"
#include "color.h"
#include "difficulty.h"
#include "game.h"
#include "game_static.h"
#include "heroes.h"
#include "kingdom.h"
#include "logging.h"
#include "maps.h"
#include "maps_tiles.h"
#include "maps_tiles_helper.h"
#include "mp2.h"
#include "payment.h"
#include "players.h"
#include "puzzle.h"
#include "resource.h"
#include "resource_trading.h"
#include "scenario_rules.h"
#include "race.h"
#include "world.h"

bool AI::BuildIfPossible( Castle & castle, const BuildingType building )
{
    switch ( castle.CheckBuyBuilding( building ) ) {
    case BuildingStatus::LACK_RESOURCES: {
        const Funds payment = PaymentConditions::BuyBuilding( castle.GetRace(), building );

        if ( !AI::tradeAtMarketplace( castle.GetKingdom(), payment ) ) {
            return false;
        }

        break;
    }
    case BuildingStatus::ALLOW_BUILD:
        break;
    default:
        return false;
    }

    const bool result = castle.BuyBuilding( building );
    assert( result );

    return result;
}

bool AI::BuildIfEnoughFunds( Castle & castle, const BuildingType building, const uint32_t fundsMultiplier )
{
    if ( fundsMultiplier < 1 || fundsMultiplier > 99 ) {
        return false;
    }

    const Kingdom & kingdom = castle.GetKingdom();
    const Funds requiredFunds = PaymentConditions::BuyBuilding( castle.GetRace(), building ) * fundsMultiplier;

    // Perhaps the kingdom already has the necessary supply of resources
    if ( !kingdom.AllowPayment( requiredFunds ) ) {
        // Even if the kingdom does not have the necessary supply of these resources right now, there may be enough resources of another type available to get the
        // missing resources as a result of resource exchange
        if ( !AI::calculateMarketplaceTransaction( kingdom, requiredFunds ) ) {
            return false;
        }
    }

    return BuildIfPossible( castle, building );
}

void AI::OptimizeTroopsOrder( Army & army )
{
    if ( !army.isValid() ) {
        return;
    }

    army.MergeSameMonsterTroops();

    std::vector<Troop> archers;
    std::vector<Troop> others;

    for ( size_t slot = 0; slot < Army::maximumTroopCount; ++slot ) {
        const Troop * troop = army.GetTroop( slot );
        if ( troop && troop->isValid() ) {
            if ( troop->isArchers() ) {
                archers.push_back( *troop );
            }
            else {
                others.push_back( *troop );
            }
        }
    }

    assert( archers.size() + others.size() <= 5 );

    // Sort troops by tactical priority. For melee units, the order of comparison is as follows:
    // 1. Comparison by speed (faster units first);
    // 2. Comparison by type (flying units first);
    // 3. Comparison by strength.
    std::sort( others.begin(), others.end(), []( const Troop & left, const Troop & right ) {
        if ( left.GetSpeed() != right.GetSpeed() ) {
            return left.GetSpeed() < right.GetSpeed();
        }

        if ( left.isFlying() != right.isFlying() ) {
            return right.isFlying();
        }

        return left.GetStrength() < right.GetStrength();
    } );

    // Archers are sorted solely by strength
    std::sort( archers.begin(), archers.end(), []( const Troop & left, const Troop & right ) { return left.GetStrength() < right.GetStrength(); } );

    std::array<size_t, 5> slotOrder = { 2, 1, 3, 0, 4 };
    switch ( archers.size() ) {
    case 1:
        if ( others.size() == 1 ) {
            slotOrder = { 0, 2, 1, 3, 4 };
        }
        else {
            slotOrder = { 0, 1, 2, 3, 4 };
        }
        break;
    case 2:
        if ( others.size() == 3 ) {
            slotOrder = { 0, 2, 3, 1, 4 };
        }
        else {
            slotOrder = { 0, 4, 2, 1, 3 };
        }
        break;
    case 3:
        if ( others.size() == 1 ) {
            slotOrder = { 0, 4, 2, 1, 3 };
        }
        else {
            slotOrder = { 0, 3, 2, 1, 4 };
        }
        break;
    case 4:
        slotOrder = { 0, 4, 2, 3, 1 };
        break;
    case 5:
        slotOrder = { 0, 4, 1, 2, 3 };
        break;
    default:
        break;
    }

    army.Clean();

    for ( const size_t slot : slotOrder ) {
        if ( !archers.empty() ) {
            army.GetTroop( slot )->Set( archers.back() );

            archers.pop_back();
        }
        else if ( !others.empty() ) {
            army.GetTroop( slot )->Set( others.back() );

            others.pop_back();
        }
        else {
            break;
        }
    }

    if ( Difficulty::allowAIToSplitWeakStacks( Game::getDifficulty() ) ) {
        // Complicate the task of a potential attacker
        army.splitStackOfWeakestUnitsIntoFreeSlots();
    }
}

namespace
{
    double rawArmyStrength( const Troops & troops )
    {
        double strength = 0;
        for ( size_t i = 0; i < troops.Size(); ++i ) {
            const Troop * troop = troops.GetTroop( i );
            if ( troop && troop->isValid() ) strength += Monster( troop->GetID() ).GetMonsterStrength() * troop->GetCount();
        }
        return strength;
    }

    double heroArmyWeight( const Heroes & hero, const double strength, const double threshold )
    {
        if ( hero.getAIRole() <= Heroes::Role::COURIER && strength < threshold ) return 0.05;
        const double role = hero.getAIRole() == Heroes::Role::CHAMPION ? 1.5 : hero.getAIRole() == Heroes::Role::FIGHTER ? 1.25 : 1.0;
        return role * ( 1.0 + std::clamp( hero.getStatsValue(), 0, 100 ) / 100.0 );
    }

    // The value of another unit decays exponentially above the large-army threshold.
    // Integrate the marginal value directly to avoid subtracting two nearly equal totals.
    double additionalArmyUtility( const double from, const double to, const double threshold, const double scale )
    {
        const double linear = std::max( 0.0, std::min( to, threshold ) - from );
        const double start = std::max( from, threshold );
        return linear + ( to > start ? scale * std::exp( -( start - threshold ) / scale ) * -std::expm1( -( to - start ) / scale ) : 0.0 );
    }

    struct HeroArmyTransferPlan
    {
        bool ordinary{ true };
        double value{ 0 };
        std::vector<std::pair<size_t, uint32_t>> moves;
    };

    HeroArmyTransferPlan planHeroArmyTransfer( const Heroes & giver, const Heroes & taker )
    {
        HeroArmyTransferPlan plan;
        const auto & policy = fheroes2ex::ScenarioRules::get().armyConsolidation();
        plan.value = taker.GetArmy().getReinforcementValue( giver.GetArmy() );
        if ( !policy.enabled || !giver.isControlAI() || !taker.isControlAI() || giver.GetColor() != taker.GetColor() ) return plan;
        const double giverStrength = rawArmyStrength( giver.GetArmy() );
        const double takerStrength = rawArmyStrength( taker.GetArmy() );
        const double baseThreshold = std::max( AI::largeArmyThreshold( giver ), AI::largeArmyThreshold( taker ) );
        if ( std::max( giverStrength, takerStrength ) < baseThreshold ) return plan;

        // Small couriers/scouts do not set the kingdom's army-strength reference.
        // An already oversized starting army is never split just to create a peer.
        std::set<const Heroes *> substantial;
        for ( const Heroes * hero : giver.GetKingdom().GetHeroes() ) {
            if ( hero && hero->GetColor() == giver.GetColor() && rawArmyStrength( hero->GetArmy() ) >= baseThreshold ) substantial.insert( hero );
        }
        if ( giverStrength >= baseThreshold ) substantial.insert( &giver );
        if ( takerStrength >= baseThreshold ) substantial.insert( &taker );
        if ( substantial.size() < 2 ) return plan;

        double threshold = baseThreshold;
        const double knownEnemy = AI::Planner::Get().knownEnemyHeroStrength( taker );
        const double strongestArmy = std::max( giver.GetArmy().GetStrength(), taker.GetArmy().GetStrength() );
        if ( knownEnemy > 0 && knownEnemy * 100 >= strongestArmy * policy.challengingEnemyPercent ) {
            const double heroMultiplier = std::max( 1.0, taker.GetArmy().GetStrength() / std::max( 1.0, takerStrength ) );
            threshold = std::max( threshold, knownEnemy * policy.desiredAdvantagePercent / 100.0 / heroMultiplier );
        }
        const double scale = threshold * 100.0 / policy.decayPercent;
        const double takerWeight = heroArmyWeight( taker, takerStrength, baseThreshold );
        const double giverWeight = heroArmyWeight( giver, giverStrength, baseThreshold );
        const auto marginal = [&]( const double amount ) {
            return std::log( takerWeight / giverWeight ) - std::max( 0.0, takerStrength + amount - threshold ) / scale
                   + std::max( 0.0, giverStrength - amount - threshold ) / scale;
        };
        plan.ordinary = false;
        plan.value = 0;
        if ( marginal( 0 ) <= 0 ) return plan;
        // Native pooling leaves about 5% of the combined force with the giver.
        // For a tiny courier this could take troops out of an oversized recipient.
        // Use an incoming-only transfer in that case instead.
        if ( marginal( giverStrength ) >= 0 && giverStrength >= takerStrength / 10 ) {
            plan.ordinary = true;
            plan.value = taker.GetArmy().getReinforcementValue( giver.GetArmy() );
            return plan;
        }
        double low = 0, high = giverStrength;
        for ( int i = 0; i < 48; ++i ) {
            const double middle = ( low + high ) / 2;
            if ( marginal( middle ) > 0 ) low = middle;
            else high = middle;
        }
        double budget = low;
        Troops projectedTaker( taker.GetArmy() ), projectedGiver( giver.GetArmy() );
        std::vector<size_t> slots( projectedGiver.Size() );
        std::iota( slots.begin(), slots.end(), 0 );
        std::stable_sort( slots.begin(), slots.end(), [&]( const size_t left, const size_t right ) {
            return projectedGiver.GetTroop( left )->GetStrength() > projectedGiver.GetTroop( right )->GetStrength();
        } );
        double transferred = 0;
        for ( const size_t slot : slots ) {
            Troop * troop = projectedGiver.GetTroop( slot );
            if ( !troop->isValid() ) continue;
            const double unitStrength = Monster( troop->GetID() ).GetMonsterStrength();
            if ( unitStrength <= 0 ) continue;
            uint32_t count = static_cast<uint32_t>( std::min<double>( troop->GetCount(), std::floor( budget / unitStrength + 1e-9 ) ) );
            if ( projectedGiver.GetOccupiedSlotCount() == 1 && count == troop->GetCount() ) --count;
            if ( count == 0 || !projectedTaker.JoinTroop( troop->GetMonster(), count, false ) ) continue;
            troop->SetCount( troop->GetCount() - count );
            plan.moves.emplace_back( slot, count );
            transferred += unitStrength * count;
            budget = std::max( 0.0, budget - unitStrength * count );
        }
        plan.value = takerWeight * additionalArmyUtility( takerStrength, takerStrength + transferred, threshold, scale )
                     - giverWeight * additionalArmyUtility( giverStrength - transferred, giverStrength, threshold, scale );
        if ( plan.value <= 1e-7 ) {
            plan.value = 0;
            plan.moves.clear();
        }
        return plan;
    }
}

double AI::largeArmyThreshold( const Heroes & hero )
{
    const int race = hero.GetRace();
    double weeklyStrength = 0;
    for ( const uint32_t dwelling : { DWELLING_MONSTER1, DWELLING_MONSTER2, DWELLING_MONSTER3, DWELLING_MONSTER4, DWELLING_MONSTER5, DWELLING_MONSTER6 } ) {
        if ( fheroes2ex::ScenarioRules::get().isBuildingBanned( race, dwelling ) ) continue;
        Monster monster( race, dwelling );
        if ( !monster.isValid() ) continue;
        while ( monster.isAllowUpgrade() && !fheroes2ex::ScenarioRules::get().isBuildingBanned( race, monster.GetUpgrade().GetDwelling() ) ) monster = monster.GetUpgrade();
        const uint32_t growth = monster.GetGrown() + Castle::GetGrownWell() + ( dwelling == DWELLING_MONSTER1 ? Castle::GetGrownWel2() : 0 );
        weeklyStrength += monster.GetMonsterStrength() * growth;
    }
    return std::max( 1.0, weeklyStrength ) * fheroes2ex::ScenarioRules::get().armyConsolidation().thresholdWeeks;
}

double AI::heroArmyTransferValue( const Heroes & giver, const Heroes & taker )
{
    return planHeroArmyTransfer( giver, taker ).value;
}

void AI::transferHeroArmy( Heroes & giver, Heroes & taker )
{
    const auto plan = planHeroArmyTransfer( giver, taker );
    if ( plan.ordinary ) {
        taker.GetArmy().JoinStrongestFromArmy( giver.GetArmy() );
        return;
    }
    for ( const auto & [slot, count] : plan.moves ) {
        Troop * troop = giver.GetArmy().GetTroop( slot );
        if ( taker.GetArmy().JoinTroop( troop->GetMonster(), count, false ) ) {
            if ( count == troop->GetCount() ) troop->Reset();
            else troop->SetCount( troop->GetCount() - count );
        }
        else assert( 0 ); // The matching preview already verified the available slots.
    }
}

bool AI::transferSlowestTroopsToGarrison( Heroes * hero, Castle * castle, const uint32_t minimumGain )
{
    assert( hero != nullptr && castle != nullptr );

    Army & army = hero->GetArmy();
    Army & garrison = castle->GetArmy();

    // Do not bypass the field-army policy by parking huge forces for a movement bonus.
    // Actual garrison reinforcement and emergency castle defense remain unchanged.
    if ( fheroes2ex::ScenarioRules::get().armyConsolidation().enabled && rawArmyStrength( army ) >= largeArmyThreshold( *hero ) ) {
        return false;
    }

    std::vector<Troop *> armyTroops;
    armyTroops.reserve( army.Size() );

    for ( size_t i = 0; i < army.Size(); ++i ) {
        Troop * troop = army.GetTroop( i );
        assert( troop != nullptr );

        if ( troop->isEmpty() ) {
            continue;
        }

        armyTroops.push_back( troop );
    }

    assert( !armyTroops.empty() );

    // Move the slowest units first
    std::sort( armyTroops.begin(), armyTroops.end(), Army::SlowestTroop );

    const uint32_t currentMovement = hero->GetMaxMovePoints( false );
    const uint64_t targetMovement = static_cast<uint64_t>( currentMovement ) + std::max( 1U, minimumGain );
    uint32_t bestMovement = currentMovement;
    size_t transferCount = 0;
    for ( size_t i = 1; i < armyTroops.size(); ++i ) {
        const uint32_t movement = hero->getMaxLandMovePoints( armyTroops[i]->GetSpeed() );
        if ( movement >= targetMovement && movement >= bestMovement ) {
            bestMovement = movement;
            transferCount = i;
        }
    }
    if ( transferCount == 0 ) {
        return false;
    }

    const Troops garrisonBackup{ garrison.getTroops() };
    const Troops armyBackup{ army.getTroops() };
    garrison.MergeSameMonsterTroops();
    for ( size_t i = 0; i < transferCount; ++i ) {
        Troop * troop = armyTroops[i];
        if ( !garrison.JoinTroop( *troop ) ) {
            break;
        }

        troop->Reset();
    }

    if ( hero->GetMaxMovePoints( false ) >= targetMovement ) {
        return true;
    }

    garrison.Assign( garrisonBackup );
    army.Assign( armyBackup );
    return false;
}

std::optional<Funds> AI::calculateMarketplaceTransaction( const Kingdom & kingdom, const Funds & fundsToObtain )
{
    const uint32_t marketplaceCount = kingdom.GetCountMarketplace();
    if ( marketplaceCount == 0 ) {
        return {};
    }

    std::map<int, int32_t> plannedBalance;
    {
        const Funds fundsDiff = kingdom.GetFunds() - fundsToObtain;

        Resource::forEach( Resource::ALL, [&plannedBalance, &fundsDiff]( const int res ) {
            if ( const auto [dummy, inserted] = plannedBalance.try_emplace( res, fundsDiff.Get( res ) ); !inserted ) {
                assert( 0 );
            }
        } );

        assert( !plannedBalance.empty() );
    }

    Funds plannedTransaction;

    const auto exchangeResources = [marketplaceCount, &plannedBalance, &plannedTransaction]( const int fromRes, const int toRes ) {
        assert( fromRes != toRes );

        auto fromResBalanceIter = plannedBalance.find( fromRes );
        auto toResBalanceIter = plannedBalance.find( toRes );

        assert( fromResBalanceIter != plannedBalance.end() && toResBalanceIter != plannedBalance.end() );

        auto & [fromResDummy, fromResBalanceAmount] = *fromResBalanceIter;
        auto & [toResDummy, toResBalanceAmount] = *toResBalanceIter;

        assert( fromResBalanceAmount > 0 && toResBalanceAmount < 0 );

        const int32_t tradeCost = fheroes2::getTradeCost( marketplaceCount, fromRes, toRes );
        assert( tradeCost > 0 );

        int32_t * fromResTransactionAmount = plannedTransaction.GetPtr( fromRes );
        int32_t * toResTransactionAmount = plannedTransaction.GetPtr( toRes );

        assert( fromResTransactionAmount != nullptr && toResTransactionAmount != nullptr && fromResTransactionAmount != toResTransactionAmount );

        // If resources are exchanged for gold, then by giving away one unit of the resource we get several units of gold
        if ( toRes == Resource::GOLD ) {
            fromResBalanceAmount -= 1;
            toResBalanceAmount += tradeCost;

            // Since the planned transaction must be deducted from the funds of the kingdom, the volume of exchanged resources should be positive, and the volume of
            // acquired resources should be negative
            *fromResTransactionAmount += 1;
            *toResTransactionAmount -= tradeCost;
        }
        // Otherwise (when exchanging gold for a resource or a resource for a resource) by giving away several units of a resource, we get only one unit of another
        // resource
        else {
            fromResBalanceAmount -= tradeCost;
            toResBalanceAmount += 1;

            // Since the planned transaction must be deducted from the funds of the kingdom, the volume of exchanged resources should be positive, and the volume of
            // acquired resources should be negative
            *fromResTransactionAmount += tradeCost;
            *toResTransactionAmount -= 1;
        }

        assert( fromResBalanceAmount >= 0 );
    };

    for ( const auto & [missingRes, missingResAmount] : plannedBalance ) {
        if ( missingResAmount >= 0 ) {
            continue;
        }

        while ( missingResAmount < 0 ) {
            // The exchange of resources takes place one unit at a time. Each time, the resource whose relative stock is currently maximum is selected for exchange
            // (that is, the resource whose current stock can be exchanged for the maximum amount of the target resource).

            int resToExchange = Resource::UNKNOWN;
            int32_t maxPotentialRevenue = 0;

            for ( const auto & [res, resAmount] : plannedBalance ) {
                if ( res == missingRes ) {
                    continue;
                }

                if ( resAmount <= 0 ) {
                    continue;
                }

                const int32_t tradeCost = fheroes2::getTradeCost( marketplaceCount, res, missingRes );
                assert( tradeCost > 0 );

                const int32_t potentialRevenue = ( missingRes == Resource::GOLD ? resAmount * tradeCost : resAmount / tradeCost );
                if ( maxPotentialRevenue < potentialRevenue ) {
                    resToExchange = res;
                    maxPotentialRevenue = potentialRevenue;
                }
            }

            if ( resToExchange == Resource::UNKNOWN ) {
                return {};
            }

            exchangeResources( resToExchange, missingRes );
        }

        // If we exchange resources for gold, we can get a little more than the amount we need. In other cases, we should get exactly the amount we need.
        assert( missingRes == Resource::GOLD ? missingResAmount >= 0 : missingResAmount == 0 );
    }

    // If the trade is successful, then we should not have any "debts" in the planned balance...
    assert( std::none_of( plannedBalance.cbegin(), plannedBalance.cend(), []( const auto & item ) { return ( item.second < 0 ); } ) );

    // ... and the kingdom should be able to conduct the planned transaction
    assert( kingdom.AllowPayment( plannedTransaction ) );

    return plannedTransaction;
}

bool AI::tradeAtMarketplace( Kingdom & kingdom, const Funds & fundsToObtain )
{
    const std::optional<Funds> transaction = calculateMarketplaceTransaction( kingdom, fundsToObtain );
    if ( !transaction ) {
        DEBUG_LOG( DBG_AI, DBG_TRACE,
                   Color::String( kingdom.GetColor() ) << " having funds " << kingdom.GetFunds().String() << " failed to obtain funds " << fundsToObtain.String() )

        return false;
    }

    assert( kingdom.AllowPayment( *transaction ) );

    DEBUG_LOG( DBG_AI, DBG_INFO,
               Color::String( kingdom.GetColor() ) << " having funds " << kingdom.GetFunds().String() << " obtains funds " << fundsToObtain.String()
                                                   << " through a transaction " << transaction->String() )

    kingdom.OddFundsResource( *transaction );

    return true;
}

void AI::shareObjectVisitInfoWithAllies( const Kingdom & kingdom, const int32_t tileIndex )
{
    if ( !Difficulty::isObjectVisitInfoSharingAllowedForAI( Game::getDifficulty() ) ) {
        return;
    }

    if ( !kingdom.isControlAI() ) {
        return;
    }

    const PlayerColorsSet friendColors = Players::GetPlayerFriends( kingdom.GetColor() );
    if ( friendColors == 0 ) {
        // No allies.
        return;
    }

    if ( ( friendColors & Players::HumanColors() ) != 0 ) {
        // Some allies are human players.
        return;
    }

    const MP2::MapObjectType objectType = world.getTile( tileIndex ).getMainObjectType( false );

    const PlayerColorsVector playerColors( friendColors );
    for ( const PlayerColor color : playerColors ) {
        ColorBase( color ).GetKingdom().SetVisited( tileIndex, objectType );
    }
}

bool AI::isUltimateArtifactAvailableToHero( const UltimateArtifact & art, const Heroes & hero )
{
    if ( art.isFound() ) {
        return false;
    }

    // The hero's kingdom must have a fully open obelisk map
    if ( !hero.GetKingdom().PuzzleMaps().all() ) {
        return false;
    }

    if ( hero.IsFullBagArtifacts() ) {
        return false;
    }

    const int32_t idx = art.getPosition();

    return Maps::isValidAbsIndex( idx ) && world.getTile( idx ).isSuitableForUltimateArtifact();
}

bool AI::isValuableAdventureMapObject( const Kingdom & kingdom, const MP2::MapObjectType objectType, const int32_t tileIndex )
{
    if ( !MP2::isInGameActionObject( objectType ) ) {
        // Only action objects have any value.
        return false;
    }

    switch ( objectType ) {
    case MP2::OBJ_CASTLE: {
        const Castle * castle = world.getCastleEntrance( Maps::GetPoint( tileIndex ) );
        if ( castle == nullptr ) {
            // How is it possible that a castle does not exist?
            assert( 0 );
            return false;
        }

        if ( kingdom.GetColor() == castle->GetColor() ) {
            return true;
        }

        // We can interact only with enemy castles.
        return !Players::isFriends( kingdom.GetColor(), static_cast<PlayerColorsSet>( castle->GetColor() ) );
    }
    case MP2::OBJ_HERO: {
        const Heroes * otherHero = world.getTile( tileIndex ).getHero();
        if ( otherHero == nullptr ) {
            // It could happen when adding new heroes at the start of game.
            return false;
        }

        if ( kingdom.GetColor() == otherHero->GetColor() ) {
            return true;
        }

        // We can interact only with enemy heroes.
        return !Players::isFriends( kingdom.GetColor(), static_cast<PlayerColorsSet>( otherHero->GetColor() ) );
    }
    case MP2::OBJ_MAGELLANS_MAPS:
        // Magellan's Maps object should be visited only once.
        return !kingdom.isVisited( objectType );
    case MP2::OBJ_ALCHEMIST_LAB:
    case MP2::OBJ_LIGHTHOUSE:
    case MP2::OBJ_MINE:
    case MP2::OBJ_SAWMILL:
        // Heroes cannot re-capture their own or ally's objects.
        return !Players::isFriends( kingdom.GetColor(), static_cast<PlayerColorsSet>( Maps::getColorFromTile( world.getTile( tileIndex ) ) ) );
    case MP2::OBJ_DAEMON_CAVE:
    case MP2::OBJ_LEAN_TO:
    case MP2::OBJ_SKELETON:
    case MP2::OBJ_WAGON:
        // Single visit objects with no resources have no value.
        return Maps::doesTileContainValuableItems( world.getTile( tileIndex ) );
    case MP2::OBJ_OBSERVATION_TOWER: {
        // If Observation Tower uncovers nothing, then we skip it.
        const int32_t fogCountToUncoverByTower
            = Maps::getFogTileCountToBeRevealed( tileIndex, GameStatic::getFogDiscoveryDistance( GameStatic::FogDiscoveryType::OBSERVATION_TOWER ), kingdom.GetColor() );

        return fogCountToUncoverByTower > 0;
    }
    case MP2::OBJ_OBELISK:
        // An obelisk should be visited only once.
        return !kingdom.isVisited( tileIndex, objectType );
    case MP2::OBJ_TRAVELLER_TENT:
        // Traveller's Tent should be visited only once.
        return !kingdom.isTravellerTentVisited( Maps::getBarrierColorFromTile( world.getTile( tileIndex ) ) );
    case MP2::OBJ_DERELICT_SHIP:
    case MP2::OBJ_GRAVEYARD:
    case MP2::OBJ_PYRAMID:
    case MP2::OBJ_SHIPWRECK:
        // Single visit objects with no resources have no value.
        return !kingdom.isVisited( tileIndex, objectType ) && Maps::doesTileContainValuableItems( world.getTile( tileIndex ) );
    case MP2::OBJ_HUT_OF_MAGI:
        // A Hut of Magi should uncover all areas at once so visiting any other similar object makes no sense.
        return !kingdom.isVisited( objectType ) && Maps::doesObjectExistOnMap( MP2::OBJ_EYE_OF_MAGI );
    case MP2::OBJ_BOAT:
    case MP2::OBJ_EYE_OF_MAGI:
    case MP2::OBJ_ORACLE:
    case MP2::OBJ_SIGN:
    case MP2::OBJ_STONE_LITHS:
    case MP2::OBJ_WHIRLPOOL:
        // These objects aren't considered valuable.
        return false;
    default:
        break;
    }

    return true;
}
