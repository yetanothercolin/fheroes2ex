// fheroes2ex: whole-lot allocation and atomic construction. GPL-2.0-or-later.
#include <iostream>
#include <algorithm>
#include <array>
#include <functional>
#include <stdexcept>
#include <string>

#include "building_trade.h"
#include "army.h"
#include "army_troop.h"
#include "castle.h"
#include "heroes.h"
#include "kingdom.h"
#include "map_format_info.h"
#include "maps_tiles.h"
#include "payment.h"
#include "players.h"
#include "race.h"
#include "resource_trading.h"
#include "scenario_rules.h"
#include "settings.h"
#include "world.h"

namespace
{
    using Plan = fheroes2::BuildingTrade;
    void check( const bool value, const std::string & message )
    {
        if ( !value ) throw std::runtime_error( message );
    }
    int requestFor( const Plan & plan, const int resource, const bool completion = false )
    {
        for ( const auto & request : plan.requests() ) {
            if ( request.resource == resource && request.completion == completion ) return request.id;
        }
        throw std::runtime_error( "missing requirement" );
    }
    void audit( const Plan & plan )
    {
        check( plan.complete(), "audit only a funded quote" );
        Funds live = plan.initialFunds();
        const auto execute = [&]( const int source, const int target, const int32_t count ) {
            const int32_t rate = static_cast<int32_t>( fheroes2::getTradeCost( plan.markets(), source, target ) );
            const int32_t input = target == Resource::GOLD ? count : count * rate;
            const int32_t output = target == Resource::GOLD ? count * rate : count;
            check( live.Get( source ) >= input, "quoted trade must have its full input at execution" );
            *live.GetPtr( source ) -= input;
            *live.GetPtr( target ) += output;
        };
        // Direct sales fund the common purse; nested common production precedes its parent.
        for ( const auto & request : plan.requests() ) {
            if ( request.resource == Resource::GOLD ) {
                for ( const auto & lot : request.lots ) execute( lot.source, Resource::GOLD, lot.count );
            }
        }
        std::function<void( int )> executeRequest = [&]( const int id ) {
            for ( const auto & request : plan.requests() ) {
                if ( request.id != id ) continue;
                for ( const auto & lot : request.lots ) {
                    if ( lot.completion >= 0 ) executeRequest( lot.completion );
                    execute( lot.source, request.resource, lot.count );
                }
            }
        };
        for ( const auto & request : plan.requests() ) {
            if ( !request.completion && request.resource != Resource::GOLD ) executeRequest( request.id );
        }
        check( live >= plan.cost() && live - plan.cost() == plan.finalFunds(), "replayed exchanges and building payment equal quoted result" );
    }
    void manualLots()
    {
        Funds funds;
        funds.wood = 5; funds.ore = 6; funds.mercury = 3; funds.crystal = 2;
        Plan plan( funds, Funds( Resource::SULFUR, 3 ), 6 );
        const int sulfur = requestFor( plan, Resource::SULFUR );
        check( !plan.assign( sulfur, Resource::UNKNOWN ) && !plan.assign( sulfur, Resource::WOOD | Resource::ORE ), "reject unknown and mixed resource identities" );
        check( plan.assign( sulfur, Resource::MERCURY ) && plan.assign( sulfur, Resource::ORE ) && plan.assign( sulfur, Resource::WOOD ), "allocate three lots" );
        const int wood = requestFor( plan, Resource::WOOD, true );
        check( plan.remaining( wood ) == 1 && !plan.complete(), "one wood still needed" );
        check( plan.assign( wood, Resource::CRYSTAL ) && plan.complete() && plan.finalFunds() == Funds(), "complete the lot with two crystals" );
        audit( plan );
        check( !plan.canAssign( wood, Resource::WOOD ) && !plan.canAssign( sulfur, Resource::MERCURY ), "no excess or identity trades" );
        plan.toggleReserved( Resource::CRYSTAL );
        check( !plan.complete() && plan.available().crystal == 2 && plan.remaining( wood ) == 1, "reservation removes child funding" );
        plan.toggleReserved( Resource::CRYSTAL );
        check( plan.assign( wood, Resource::CRYSTAL ), "restore child funding" );
        check( plan.unassign( sulfur, Resource::WOOD ) && plan.available().wood == 5 && plan.available().crystal == 2, "remove parent and refund child allocations" );
        check( plan.requests().size() == 1 && plan.remaining( sulfur ) == 1, "remove obsolete completion requirement" );
        check( plan.assign( sulfur, Resource::WOOD ), "recreate partial lot" );
        plan.toggleReserved( Resource::WOOD );
        check( plan.requests().size() == 1 && plan.available().wood == 5 && !plan.canAssign( sulfur, Resource::WOOD ), "reserve parent and remove subtree" );
    }
    void goldAndCommons()
    {
        Funds funds;
        funds.wood = 4; funds.mercury = 1; funds.crystal = 1; funds.gems = 1;
        Plan plan( funds, Funds( Resource::SULFUR, 1 ), 8 );
        const int sulfur = requestFor( plan, Resource::SULFUR );
        check( plan.assign( sulfur, Resource::WOOD ), "select incomplete wood lot" );
        const int wood = requestFor( plan, Resource::WOOD, true );
        check( plan.assign( wood, Resource::GOLD ) && plan.remaining( 0 ) == 556, "gold funds the missing common unit" );
        for ( const int resource : { Resource::MERCURY, Resource::CRYSTAL, Resource::GEMS } ) check( plan.assign( 0, resource ), "pool individual premium fragments" );
        check( plan.complete() && plan.finalFunds().gold == 116, "gold overpayment returns to purse" );
        audit( plan );
        check( plan.unassign( wood, Resource::GOLD ) && plan.available().gold == 672 && plan.remaining( wood ) == 1, "removing gold purchase releases its funding" );
        Plan common( funds, Funds( Resource::ORE, 1 ), 8 );
        const int ore = requestFor( common, Resource::ORE );
        check( common.assign( ore, Resource::WOOD ), "direct common-to-common lot" );
        check( common.finalFunds().wood == 1 && common.requests().size() == 1, "no manufactured common sub-lot" );
        funds.wood = 2;
        Plan incomplete( funds, Funds( Resource::ORE, 1 ), 8 );
        check( !incomplete.canAssign( requestFor( incomplete, Resource::ORE ), Resource::WOOD ), "incomplete common lot is unnecessary for common target" );
        check( incomplete.autoAssign() && incomplete.complete(), "common target can pool gold instead" );
    }
    void efficientPartialLots()
    {
        for ( uint32_t markets = 1; markets <= 9; ++markets ) {
            for ( const int common : { Resource::WOOD, Resource::ORE } ) {
                const int32_t lot = static_cast<int32_t>( fheroes2::getTradeCost( markets, common, Resource::SULFUR ) );
                const int32_t commonPrice = static_cast<int32_t>( fheroes2::getTradeCost( markets, Resource::GOLD, common ) );
                const int32_t directPrice = static_cast<int32_t>( fheroes2::getTradeCost( markets, Resource::GOLD, Resource::SULFUR ) );
                for ( const int32_t missing : { 1, 2, 3 } ) {
                    Funds funds;
                    *funds.GetPtr( common ) = lot - missing;
                    funds.gold = missing * commonPrice;
                    Plan plan( funds, Funds( Resource::SULFUR, 1 ), markets );
                    const int sulfur = requestFor( plan, Resource::SULFUR );
                    const bool efficient = funds.Get( common ) > 0 && funds.gold <= directPrice;
                    check( plan.canAssign( sulfur, common ) == efficient, "compare extra gold completion cost at every market level" );
                    check( plan.assign( sulfur, common ) == efficient, "manual assignment enforces the same completion limit" );
                    if ( efficient ) {
                        check( plan.assign( requestFor( plan, common, true ), Resource::GOLD, missing ) && plan.complete(), "allow cheaper and equal-cost completion" );
                        audit( plan );
                    }
                    else if ( funds.gold >= directPrice ) {
                        check( plan.autoAssign() && plan.complete(), "Auto buys directly when completing the common lot costs more" );
                        check( std::none_of( plan.requests().begin(), plan.requests().end(), []( const auto & request ) { return request.completion; } ),
                               "Auto does not create an expensive completion request" );
                        audit( plan );
                    }
                }
            }
        }

        Funds funds;
        funds.wood = 5; funds.mercury = 2; funds.crystal = 2; funds.gold = 2000;
        Plan mixed( funds, Funds( Resource::SULFUR, 1 ), 5 );
        const int sulfur = requestFor( mixed, Resource::SULFUR );
        check( mixed.assign( sulfur, Resource::WOOD ), "mixed premium payments can complete a lot at the direct purchase price" );
        const int wood = requestFor( mixed, Resource::WOOD, true );
        check( !mixed.canAssign( wood, Resource::GOLD ) && !mixed.assign( wood, Resource::GOLD, 2 ), "hide gold funding that would make total completion cost exceed direct purchase" );
        check( mixed.assign( wood, Resource::MERCURY ) && mixed.assign( wood, Resource::CRYSTAL ) && mixed.complete(), "whole mixed-resource funding remains available at equal cost" );
        audit( mixed );
        check( mixed.unassign( wood, Resource::MERCURY ) && !mixed.canAssign( wood, Resource::GOLD ), "include previous child payments when checking remaining completion cost" );

        Plan reserved( funds, Funds( Resource::SULFUR, 1 ), 5 );
        reserved.toggleReserved( Resource::MERCURY );
        check( !reserved.canAssign( requestFor( reserved, Resource::SULFUR ), Resource::WOOD ), "reserved resources cannot make an otherwise expensive completion appear efficient" );

        funds.Reset(); funds.wood = 3; funds.mercury = 4;
        Plan premium( funds, Funds( Resource::SULFUR, 1 ), 8 );
        check( !premium.canAssign( requestFor( premium, Resource::SULFUR ), Resource::WOOD ), "four mercury to complete wood is worse than buying sulfur for three" );
        check( premium.autoAssign() && premium.finalFunds().wood == 3 && premium.finalFunds().mercury == 1, "Auto keeps existing wood and takes the cheaper direct barter" );
    }

    void resourcePairs()
    {
        constexpr std::array<int, 6> resources{ Resource::WOOD, Resource::ORE, Resource::MERCURY, Resource::SULFUR, Resource::CRYSTAL, Resource::GEMS };
        for ( uint32_t markets = 1; markets <= 9; ++markets ) {
            for ( const int target : resources ) {
                for ( const int source : resources ) {
                    if ( source == target ) continue;
                    Funds funds;
                    *funds.GetPtr( source ) = static_cast<int32_t>( fheroes2::getTradeCost( markets, source, target ) );
                    funds.gold = static_cast<int32_t>( fheroes2::getTradeCost( markets, Resource::GOLD, target ) );
                    Plan plan( funds, Funds( target, 2 ), markets );
                    check( plan.autoAssign(), "mixed barter and gold payment for every resource pair and market level" );
                    audit( plan );
                }
            }
        }
    }
    void variablePurchases()
    {
        Funds funds;
        funds.wood = 10; funds.mercury = 3;
        Plan plan( funds, Funds( Resource::SULFUR, 3 ), 8 );
        const int sulfur = requestFor( plan, Resource::SULFUR );
        check( plan.assign( sulfur, Resource::WOOD ) && plan.assign( sulfur, Resource::WOOD ) && plan.assign( sulfur, Resource::MERCURY ),
               "assign recruitment lots in a known order" );
        const int earliest = plan.requests().front().lots.front().id;
        plan.setCost( Funds( Resource::SULFUR, 2 ) );
        check( plan.complete() && plan.assigned( sulfur, Resource::MERCURY ) == 0 && plan.available().mercury == 3,
               "decreasing count pops the most recently assigned resource lot" );
        audit( plan );
        plan.setCost( Funds( Resource::SULFUR, 1 ) );
        check( plan.complete() && plan.assigned( sulfur, Resource::WOOD ) == 1 && plan.requests().front().lots.front().id == earliest,
               "earliest lot survives another decrease" );
        audit( plan );
        plan.setCost( Funds() );
        check( plan.complete() && plan.requests().empty() && plan.finalFunds() == funds, "zero troops releases all allocations" );

        funds.Reset(); funds.wood = 4; funds.mercury = 2;
        Plan nested( funds, Funds( Resource::SULFUR, 1 ), 8 );
        check( nested.assign( requestFor( nested, Resource::SULFUR ), Resource::WOOD )
               && nested.assign( requestFor( nested, Resource::WOOD, true ), Resource::MERCURY ), "prepare a funded partial lot" );
        nested.setCost( Funds() );
        check( nested.complete() && nested.requests().empty() && nested.finalFunds() == funds, "popping a parent lot releases its completion payments" );

        funds.Reset(); funds.wood = 10; funds.mercury = 4;
        Plan gold( funds, Funds( Resource::GOLD, 900 ), 8 );
        check( gold.assign( 0, Resource::WOOD, 5 ) && gold.assign( 0, Resource::MERCURY, 2 ), "assign pooled gold lots" );
        gold.setCost( Funds( Resource::GOLD, 600 ) );
        check( gold.complete() && gold.assigned( 0, Resource::MERCURY ) == 1 && gold.assigned( 0, Resource::WOOD ) == 4,
               "trim excess gold in whole sale units newest first" );
        audit( gold );

        funds.Reset(); funds.wood = 5;
        Plan growing( funds, Funds( Resource::SULFUR, 1 ), 8 );
        check( growing.assign( requestFor( growing, Resource::SULFUR ), Resource::WOOD ), "allocate common stock before increasing native cost" );
        Funds cost( Resource::SULFUR, 1 ); cost.wood = 1;
        growing.setCost( cost );
        check( !growing.complete() && growing.available().wood == 4, "increased native payments release conflicting trade allocations" );

        for ( uint32_t markets = 0; markets <= 9; ++markets ) {
            Funds stock; stock.gold = 1357; stock.wood = 9; stock.ore = 6; stock.mercury = 5; stock.crystal = 3;
            Funds unit; unit.gold = 200; unit.sulfur = 1;
            Plan quantity( stock, Funds(), markets );
            const uint32_t max = quantity.maxAffordableCount( unit, 20 );
            for ( uint32_t count = 0; count <= 20; ++count ) {
                Plan candidate( stock, unit * count, markets );
                check( candidate.autoAssign( false ) == ( count <= max ), "Max matches exhaustive whole-lot feasibility at every market level" );
            }
            Plan resized( stock, unit * max, markets );
            check( resized.autoAssign(), "fund the maximum variable purchase" );
            for ( int32_t count = static_cast<int32_t>( max ); count >= 0; --count ) {
                resized.setCost( unit * count );
                check( resized.complete(), "every decreasing quantity retains a funded quote" );
                audit( resized );
            }
            quantity.toggleReserved( Resource::MERCURY );
            const uint32_t reservedMax = quantity.maxAffordableCount( unit, 20 );
            check( reservedMax <= max && quantity.maxAffordableCount( unit, 1 ) <= 1, "Max honors reserves and dwelling stock" );
            Plan reservedQuote( stock, unit * reservedMax, markets );
            reservedQuote.toggleReserved( Resource::MERCURY );
            check( reservedQuote.autoAssign( false ), "Max with reserved resources has an executable quote" );
            audit( reservedQuote );
        }
    }
    void autoAllocations()
    {
        // Equivalent wood/ore trades should share the burden instead of draining
        // whichever resource happens to be first in the resource array.
        for ( uint32_t markets = 1; markets <= 9; ++markets ) {
            const int32_t rate = fheroes2::getTradeCost( markets, Resource::WOOD, Resource::SULFUR );
            Funds stock; stock.wood = stock.ore = rate * 4;
            Plan balanced( stock, Funds( Resource::SULFUR, 4 ), markets );
            check( balanced.autoAssign() && balanced.finalFunds().wood == rate * 2 && balanced.finalFunds().ore == rate * 2,
                   "Auto balances equally efficient barter across common stocks" );
            audit( balanced );
            stock.Reset(); stock.mercury = stock.crystal = 10;
            Plan sales( stock, Funds( Resource::GOLD, 8 * fheroes2::getTradeCost( markets, Resource::MERCURY, Resource::GOLD ) ), markets );
            check( sales.autoAssign() && sales.finalFunds().mercury == 6 && sales.finalFunds().crystal == 6,
                   "Auto balances gold sales across equal stocks" );
            audit( sales );
            sales.toggleReserved( Resource::CRYSTAL );
            check( sales.autoAssign() && sales.finalFunds().crystal == 10 && sales.finalFunds().mercury == 2,
                   "balanced Auto still preserves reserved resources" );
            sales.clearAllocations();
            check( !sales.complete() && sales.isReserved( Resource::CRYSTAL ) && sales.available() == stock,
                   "Clear refunds all lots while preserving reservations" );
            stock.Reset(); stock.wood = stock.ore = rate * 40000;
            Plan large( stock, Funds( Resource::SULFUR, 40000 ), markets );
            check( large.autoAssign() && large.finalFunds().wood == rate * 20000 && large.finalFunds().ore == rate * 20000,
                   "large purchases find a balanced split before the optimization limit" );
        }
        for ( uint32_t markets = 1; markets <= 9; ++markets ) {
            Funds funds;
            funds.wood = static_cast<int32_t>( fheroes2::getTradeCost( markets, Resource::WOOD, Resource::SULFUR ) ) - 1;
            funds.mercury = static_cast<int32_t>( fheroes2::getTradeCost( markets, Resource::MERCURY, Resource::WOOD ) );
            Plan plan( funds, Funds( Resource::SULFUR, 1 ), markets );
            check( plan.autoAssign() && plan.complete(), "common completion at market " + std::to_string( markets ) );
            check( plan.finalFunds() == Funds(), "integer common completion spends exactly available inputs" );
            funds.Reset();
            funds.mercury = static_cast<int32_t>( fheroes2::getTradeCost( markets, Resource::MERCURY, Resource::WOOD ) );
            for ( const int target : { Resource::WOOD, Resource::ORE } ) {
                Plan common( funds, Funds( target, 1 ), markets );
                check( common.autoAssign() && common.complete(), "common root at every rate" );
                check( common.finalFunds() == Funds(), "direct common root has no extra cost" );
            }
        }
        Funds funds;
        funds.mercury = 2; funds.crystal = 2; funds.gems = 1;
        Plan pooled( funds, Funds( Resource::SULFUR, 1 ), 8 );
        check( pooled.autoAssign() && pooled.finalFunds().gold == 8, "eight-market gold pooling hotspot" );
        funds.wood = 4; funds.mercury = 1; funds.crystal = 1;
        Plan hybrid( funds, Funds( Resource::SULFUR, 1 ), 8 );
        check( hybrid.autoAssign() && hybrid.finalFunds().gold == 116, "auto favors common completion over liquidating all holdings" );
        Funds mixed;
        mixed.crystal = 3; mixed.gold = 1112;
        Plan mixedPayment( mixed, Funds( Resource::GEMS, 2 ), 8 );
        check( mixedPayment.autoAssign() && mixedPayment.finalFunds() == Funds(), "mix a premium barter lot with a gold-funded lot" );
        funds.mercury = 2; funds.crystal = 2;
        Plan reserved( funds, Funds( Resource::SULFUR, 1 ), 8 );
        reserved.toggleReserved( Resource::WOOD );
        check( reserved.autoAssign() && reserved.finalFunds().wood == 4 && reserved.finalFunds().gold == 8, "auto respects reserved wood" );
        reserved.toggleReserved( Resource::CRYSTAL );
        const Funds before = reserved.available();
        check( !reserved.autoAssign() && reserved.available() == before, "failed auto leaves manual allocations intact" );

        funds.Reset(); funds.sulfur = 43; funds.mercury = 4;
        Funds cost; cost.sulfur = 20; cost.wood = 1; cost.ore = 1;
        Plan shared( funds, cost, 8 );
        check( shared.available().sulfur == 23, "deduct existing building contribution before allocating" );
        shared.toggleReserved( Resource::SULFUR );
        check( shared.autoAssign() && shared.finalFunds().sulfur == 23 && shared.finalFunds().mercury == 0, "two shortages share resources without double spending" );
        funds.mercury = 3;
        Plan shortfall( funds, cost, 8 );
        shortfall.toggleReserved( Resource::SULFUR );
        check( !shortfall.autoAssign(), "cannot promise two lots from three mercury" );
        Plan noMarket( funds, cost, 0 );
        check( !noMarket.autoAssign(), "no market access cannot exchange" );
    }
    void construction()
    {
        fheroes2ex::ScenarioRules::reset();
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        world.generateUninitializedMap( 36 );
        for ( size_t i = 0; i < world.getSize(); ++i ) world.getTile( static_cast<int32_t>( i ) ).setIndex( static_cast<int32_t>( i ) );
        auto & kingdom = world.GetKingdom( PlayerColor::BLUE );
        kingdom.OddFundsResource( kingdom.GetFunds() );
        Castle castle( 2, 2, Race::KNGT );
        castle.SetColor( PlayerColor::BLUE );
        Maps::Map_Format::CastleMetadata metadata;
        metadata.customBuildings = true;
        metadata.builtBuildings = { BUILD_CASTLE, BUILD_MARKETPLACE };
        castle.loadFromResurrectionMap( metadata );
        castle.SetModes( Castle::ALLOW_TO_BUILD_TODAY );
        kingdom.AddCastle( &castle );
        check( fheroes2::getMarketplaceCount( kingdom ) == 1, "city market access" );
        check( fheroes2::getMarketplaceCount( kingdom, true ) == 3, "visiting trading post access" );
        auto * hero = world.GetHeroes( Heroes::LORDKILBURN );
        check( hero->Recruit( PlayerColor::BLUE, { 10, 10 } ), "recruit trading post visitor" );
        hero->setObjectTypeUnderHero( MP2::OBJ_TRADING_POST );
        check( fheroes2::getMarketplaceCount( kingdom ) == 3, "occupied post improves rates kingdom-wide" );
        hero->setObjectTypeUnderHero( MP2::OBJ_NONE );
        check( fheroes2::getMarketplaceCount( kingdom ) == 1, "leaving post removes shared access" );
        const Funds cost = PaymentConditions::BuyBuilding( Race::KNGT, BUILD_WELL );
        kingdom.AddFundsResource( Funds( Resource::MERCURY, static_cast<uint32_t>( cost.gold / 50 + 10 ) ) );
        const Funds initial = kingdom.GetFunds();
        Plan quote( initial, cost, fheroes2::getMarketplaceCount( kingdom ) );
        check( quote.autoAssign() && kingdom.GetFunds() == initial && !castle.isBuild( BUILD_WELL ), "auto does not buy or mutate treasury" );
        hero->setObjectTypeUnderHero( MP2::OBJ_TRADING_POST );
        check( !castle.BuyBuildingWithTrade( BUILD_WELL, quote ) && kingdom.GetFunds() == initial, "changed market access rejects stale rate quote" );
        hero->setObjectTypeUnderHero( MP2::OBJ_NONE );
        kingdom.AddFundsResource( Funds( Resource::WOOD, 1 ) );
        const Funds changed = kingdom.GetFunds();
        check( !castle.BuyBuildingWithTrade( BUILD_WELL, quote ) && kingdom.GetFunds() == changed && !castle.isBuild( BUILD_WELL ), "stale quote rejects atomically" );
        kingdom.OddFundsResource( Funds( Resource::WOOD, 1 ) );
        castle.ResetModes( Castle::ALLOW_TO_BUILD_TODAY );
        check( !castle.BuyBuildingWithTrade( BUILD_WELL, quote ) && kingdom.GetFunds() == initial, "construction restrictions survive trade" );
        castle.SetModes( Castle::ALLOW_TO_BUILD_TODAY );
        check( castle.BuyBuildingWithTrade( BUILD_WELL, quote ) && castle.isBuild( BUILD_WELL ) && kingdom.GetFunds() == quote.finalFunds(), "trade and construction commit together" );
        const Funds after = kingdom.GetFunds();
        check( !castle.BuyBuildingWithTrade( BUILD_WELL, quote ) && kingdom.GetFunds() == after, "cannot replay a committed quote" );

        metadata.builtBuildings = { BUILD_CASTLE, BUILD_MARKETPLACE, DWELLING_MONSTER2, DWELLING_UPGRADE2 };
        castle.loadFromResurrectionMap( metadata );
        auto & troop = static_cast<ArmyTroop &>( *castle.GetArmy().GetTroop( 0 ) );
        troop.Set( Monster( Monster::ARCHER ), 10 );
        kingdom.OddFundsResource( kingdom.GetFunds() );
        kingdom.AddFundsResource( Funds( Resource::MERCURY, 100 ) );
        const Funds upgradeFunds = kingdom.GetFunds();
        Plan upgrade( upgradeFunds, troop.GetTotalUpgradeCost(), fheroes2::getMarketplaceCount( kingdom ) );
        check( !troop.UpgradeWithTrade( upgrade ) && kingdom.GetFunds() == upgradeFunds && troop.GetID() == Monster::ARCHER,
               "incomplete upgrade leaves resources and troop unchanged" );
        check( upgrade.autoAssign() && kingdom.GetFunds() == upgradeFunds && troop.GetID() == Monster::ARCHER,
               "upgrade Auto only prepares a quote" );
        audit( upgrade );
        Plan wrongCost( upgradeFunds, Funds( Resource::GOLD, 1 ), upgrade.markets() );
        check( wrongCost.autoAssign() && !troop.UpgradeWithTrade( wrongCost ) && kingdom.GetFunds() == upgradeFunds,
               "upgrade rejects a quote for a different price" );
        kingdom.AddFundsResource( Funds( Resource::WOOD, 1 ) );
        check( !troop.UpgradeWithTrade( upgrade ) && troop.GetID() == Monster::ARCHER, "upgrade rejects stale treasury" );
        kingdom.OddFundsResource( Funds( Resource::WOOD, 1 ) );
        hero->setObjectTypeUnderHero( MP2::OBJ_TRADING_POST );
        check( !troop.UpgradeWithTrade( upgrade ) && kingdom.GetFunds() == upgradeFunds, "upgrade rejects stale market rates" );
        hero->setObjectTypeUnderHero( MP2::OBJ_NONE );
        check( troop.UpgradeWithTrade( upgrade ) && troop.GetID() == Monster::RANGER && troop.GetCount() == 10
               && kingdom.GetFunds() == upgrade.finalFunds(), "exchange and troop upgrade commit once at the quoted price" );
        const Funds upgradedFunds = kingdom.GetFunds();
        check( !troop.UpgradeWithTrade( upgrade ) && kingdom.GetFunds() == upgradedFunds, "upgrade quote cannot be replayed" );

        troop.Set( Monster( Monster::ARCHER ), 1 );
        kingdom.AddFundsResource( troop.GetTotalUpgradeCost() );
        Plan affordable( kingdom.GetFunds(), troop.GetTotalUpgradeCost(), fheroes2::getMarketplaceCount( kingdom ) );
        check( affordable.complete() && troop.UpgradeWithTrade( affordable ) && kingdom.GetFunds() == affordable.finalFunds(),
               "ordinary affordable upgrades still deduct exactly their cost" );

        kingdom.OddFundsResource( kingdom.GetFunds() );
        kingdom.AddFundsResource( Funds( Resource::MERCURY, 100 ) );
        const uint32_t dwellingStock = castle.getMonstersInDwelling( DWELLING_MONSTER2 );
        const Troop recruits( Monster( Monster::ARCHER ), 2 );
        Plan recruitment( kingdom.GetFunds(), recruits.GetTotalCost(), fheroes2::getMarketplaceCount( kingdom ) );
        check( recruitment.autoAssign(), "prepare recruitment trade" );
        const Funds recruitmentFunds = kingdom.GetFunds();
        kingdom.AddFundsResource( Funds( Resource::WOOD, 1 ) );
        check( !castle.RecruitMonster( recruits, false, &recruitment ) && castle.getMonstersInDwelling( DWELLING_MONSTER2 ) == dwellingStock,
               "stale recruitment quote does not consume dwelling stock" );
        kingdom.OddFundsResource( Funds( Resource::WOOD, 1 ) );
        for ( size_t i = 0; i < 5; ++i ) castle.GetArmy().GetTroop( i )->Set( Monster( Monster::PEASANT + static_cast<int>( i ) + 2 ), 1 );
        check( !castle.RecruitMonster( recruits, false, &recruitment ) && kingdom.GetFunds() == recruitmentFunds,
               "full garrison rejects recruitment without spending trade resources" );
        castle.GetArmy().Reset();
        check( castle.RecruitMonster( recruits, false, &recruitment ) && kingdom.GetFunds() == recruitment.finalFunds()
               && castle.GetArmy().GetCountMonsters( recruits ) == 2 && castle.getMonstersInDwelling( DWELLING_MONSTER2 ) == dwellingStock - 2,
               "recruitment commits trades, units and dwelling stock exactly once" );
        check( !castle.RecruitMonster( recruits, false, &recruitment ), "recruitment quote cannot be replayed" );
        kingdom.RemoveCastle( &castle );
    }
}

int main()
{
    try {
        Settings::Get().SetProgramPath( FHEROES2EX_SOURCE_DIR "/fheroes2ex" );
        manualLots();
        goldAndCommons();
        efficientPartialLots();
        autoAllocations();
        resourcePairs();
        variablePurchases();
        construction();
        std::cout << "Building trade allocation, reservations, rate selection, and atomic construction passed\n";
        return 0;
    }
    catch ( const std::exception & error ) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
