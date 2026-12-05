// fheroes2ex: whole-lot funding for building purchases. GPL-2.0-or-later.
#include "building_trade.h"

#include <algorithm>
#include <array>
#include <functional>
#include <limits>
#include <numeric>
#include <sstream>
#include <unordered_set>
#include <utility>

#include "heroes.h"
#include "kingdom.h"
#include "maps_tiles.h"
#include "mp2.h"
#include "resource_trading.h"
#include "world.h"

namespace
{
    constexpr std::array<int, 7> resources{ Resource::WOOD, Resource::ORE, Resource::MERCURY, Resource::SULFUR, Resource::CRYSTAL, Resource::GEMS, Resource::GOLD };
    bool common( const int resource ) { return resource == Resource::WOOD || resource == Resource::ORE; }
    bool premium( const int resource ) { return resource != Resource::GOLD && !common( resource ) && ( resource & Resource::ALL ) != 0; }

    // Express each currency as an exact fraction of its direct purchase price.
    // A full scale buys one required unit. This also compares mixed payments
    // without treating unlike resources as interchangeable exchange inputs.
    int64_t directPurchaseScale( const uint32_t markets, const int target )
    {
        int64_t scale = 1;
        for ( const int source : resources ) {
            if ( source != target ) scale = std::lcm( scale, static_cast<int64_t>( fheroes2::getTradeCost( markets, source, target ) ) );
        }
        return scale;
    }

    int64_t paymentValue( const uint32_t markets, const int target, const int source, const int64_t amount, const int64_t scale )
    {
        const int64_t directPrice = source == target ? 1 : fheroes2::getTradeCost( markets, source, target );
        return amount * ( scale / directPrice );
    }
}

uint32_t fheroes2::getMarketplaceCount( const Kingdom & kingdom, const bool visitingTradingPost )
{
    uint32_t count = visitingTradingPost ? 3 : 0;
    for ( const auto * hero : kingdom.GetHeroes() ) {
        if ( hero != nullptr && hero->GetIndex() >= 0 && world.getTile( hero->GetIndex() ).getMainObjectType( false ) == MP2::OBJ_TRADING_POST ) {
            count = std::max( count, 3U );
            break;
        }
    }
    return std::min( 9U, std::max( count, kingdom.GetCountMarketplace() ) );
}

fheroes2::BuildingTrade::BuildingTrade( const Funds & funds, const Funds & cost, const uint32_t markets )
    : _initial( funds )
    , _cost( cost )
    , _surplus( funds - cost )
    , _markets( std::min( markets, 9U ) )
    , _goldShortage( std::max( 0, cost.gold - funds.gold ) )
{
    _surplus.Trim();
    for ( const int resource : resources ) {
        if ( resource != Resource::GOLD && cost.Get( resource ) > funds.Get( resource ) ) {
            _requests.push_back( { _nextId++, resource, cost.Get( resource ) - funds.Get( resource ), false, {} } );
        }
    }
}

const fheroes2::BuildingTradeRequest * fheroes2::BuildingTrade::findRequest( const int id ) const
{
    const auto it = std::find_if( _requests.begin(), _requests.end(), [id]( const auto & request ) { return request.id == id; } );
    return it == _requests.end() ? nullptr : &*it;
}

fheroes2::BuildingTradeRequest * fheroes2::BuildingTrade::findRequest( const int id )
{
    return const_cast<BuildingTradeRequest *>( std::as_const( *this ).findRequest( id ) );
}

int32_t fheroes2::BuildingTrade::inputPerLot( const int source, const int target ) const
{
    if ( _markets == 0 || source == target ) {
        return 0;
    }
    return target == Resource::GOLD ? 1 : static_cast<int32_t>( getTradeCost( _markets, source, target ) );
}

Funds fheroes2::BuildingTrade::available() const
{
    Funds funds = _surplus;
    for ( const auto & request : _requests ) {
        for ( const auto & lot : request.lots ) {
            if ( lot.source != Resource::GOLD ) {
                *funds.GetPtr( lot.source ) -= lot.nativeInput;
            }
        }
    }
    funds.gold = static_cast<int32_t>( std::clamp<int64_t>( goldBalance(), 0, std::numeric_limits<int32_t>::max() ) );
    return funds;
}

int64_t fheroes2::BuildingTrade::goldBalance() const
{
    int64_t gold = static_cast<int64_t>( _surplus.gold ) - _goldShortage;
    for ( const auto & request : _requests ) {
        for ( const auto & lot : request.lots ) {
            if ( request.resource == Resource::GOLD ) {
                gold += static_cast<int64_t>( lot.count ) * getTradeCost( _markets, lot.source, Resource::GOLD );
            }
            else if ( lot.source == Resource::GOLD ) {
                gold -= static_cast<int64_t>( lot.count ) * inputPerLot( Resource::GOLD, request.resource );
            }
        }
    }
    return gold;
}

int32_t fheroes2::BuildingTrade::remaining( const int id ) const
{
    if ( id == 0 ) {
        return static_cast<int32_t>( std::min<int64_t>( std::numeric_limits<int32_t>::max(), std::max<int64_t>( 0, -goldBalance() ) ) );
    }
    const auto * request = findRequest( id );
    if ( request == nullptr ) {
        return 0;
    }
    int32_t amount = request->amount;
    for ( const auto & lot : request->lots ) {
        amount -= lot.count;
    }
    return amount;
}

bool fheroes2::BuildingTrade::complete() const
{
    return goldBalance() >= 0 && std::all_of( _requests.begin(), _requests.end(), [this]( const auto & request ) { return remaining( request.id ) == 0; } );
}

bool fheroes2::BuildingTrade::canCompleteLot( const int requiredResource, const int commonResource, const int32_t missing,
                                            Funds funds, const int64_t spent, const int64_t gold ) const
{
    const int64_t budget = directPurchaseScale( _markets, requiredResource );
    std::function<bool( int32_t, int64_t, int64_t )> complete = [&]( const int32_t left, const int64_t paid, const int64_t cash ) {
        if ( paid > budget ) return false;
        if ( left == 0 ) {
            int64_t availableGold = cash;
            for ( const int source : resources ) {
                if ( source != Resource::GOLD && !isReserved( source ) ) {
                    availableGold += static_cast<int64_t>( funds.Get( source ) ) * getTradeCost( _markets, source, Resource::GOLD );
                }
            }
            return availableGold >= 0;
        }
        int64_t cheapest = std::numeric_limits<int64_t>::max();
        for ( const int source : resources ) {
            if ( source == commonResource || isReserved( source ) ) continue;
            const int32_t input = inputPerLot( source, commonResource );
            if ( source != Resource::GOLD && funds.Get( source ) < input ) continue;
            cheapest = std::min( cheapest, paymentValue( _markets, requiredResource, source, input, budget ) );
        }
        if ( cheapest == std::numeric_limits<int64_t>::max() || cheapest * left > budget - paid ) return false;
        for ( const int source : resources ) {
            if ( source == commonResource || isReserved( source ) ) continue;
            const int32_t input = inputPerLot( source, commonResource );
            const int64_t price = paymentValue( _markets, requiredResource, source, input, budget );
            if ( source == Resource::GOLD ) {
                // Gold can be pooled from direct sales after the barter inputs are reserved.
                if ( complete( left - 1, paid + price, cash - input ) ) return true;
            }
            else if ( funds.Get( source ) >= input ) {
                *funds.GetPtr( source ) -= input;
                const bool possible = complete( left - 1, paid + price, cash );
                *funds.GetPtr( source ) += input;
                if ( possible ) return true;
            }
        }
        return false;
    };
    return complete( missing, spent, gold );
}

bool fheroes2::BuildingTrade::canFundCompletion( const BuildingTradeRequest & request, const int source, const int32_t count ) const
{
    int target = Resource::UNKNOWN;
    for ( const auto & parent : _requests ) {
        if ( std::any_of( parent.lots.begin(), parent.lots.end(), [&]( const auto & lot ) { return lot.completion == request.id; } ) ) {
            target = parent.resource;
            break;
        }
    }
    if ( target == Resource::UNKNOWN ) return false;
    const int64_t scale = directPurchaseScale( _markets, target );
    int64_t spent = 0;
    for ( const auto & lot : request.lots ) {
        spent += paymentValue( _markets, target, lot.source, static_cast<int64_t>( inputPerLot( lot.source, request.resource ) ) * lot.count, scale );
    }
    Funds funds = available();
    int64_t gold = goldBalance();
    const int64_t input = static_cast<int64_t>( inputPerLot( source, request.resource ) ) * count;
    if ( source == Resource::GOLD ) gold -= input;
    else {
        if ( input > funds.Get( source ) ) return false;
        *funds.GetPtr( source ) -= static_cast<int32_t>( input );
    }
    spent += paymentValue( _markets, target, source, input, scale );
    return canCompleteLot( target, request.resource, remaining( request.id ) - count, funds, spent, gold );
}

bool fheroes2::BuildingTrade::canAssign( const int id, const int source ) const
{
    if ( _markets == 0 || std::find( resources.begin(), resources.end(), source ) == resources.end() || isReserved( source ) || remaining( id ) == 0 ) {
        return false;
    }
    const auto * request = findRequest( id );
    const int target = id == 0 ? Resource::GOLD : request == nullptr ? Resource::UNKNOWN : request->resource;
    if ( target == Resource::UNKNOWN || target == source ) {
        return false;
    }
    if ( request != nullptr && request->completion ) {
        return canFundCompletion( *request, source, 1 );
    }
    if ( source == Resource::GOLD ) {
        // Gold may be pooled by direct sales, shown as one shared funding requirement.
        return true;
    }
    Funds funds = available();
    const int32_t have = funds.Get( source );
    const int32_t input = inputPerLot( source, target );
    if ( have >= input ) return true;
    if ( have > 0 && common( source ) && premium( target ) && request != nullptr ) {
        // Existing wood/ore is already available for the lot; compare only the
        // extra funding. Do not offer a lot whose completion exceeds a direct buy.
        *funds.GetPtr( source ) = 0;
        return canCompleteLot( target, source, input - have, funds, 0, goldBalance() );
    }
    return false;
}

bool fheroes2::BuildingTrade::assign( const int id, const int source, const int32_t count )
{
    if ( count <= 0 || !canAssign( id, source ) ) {
        return false;
    }
    if ( id == 0 && findRequest( 0 ) == nullptr ) {
        _requests.push_back( { 0, Resource::GOLD, _goldShortage, false, {} } );
    }
    auto * request = findRequest( id );
    const int32_t rate = inputPerLot( source, request->resource );
    const int32_t have = available().Get( source );
    if ( request->resource != Resource::GOLD && count > remaining( id ) ) {
        return false;
    }
    if ( request->completion && !canFundCompletion( *request, source, count ) ) return false;
    const int64_t input = static_cast<int64_t>( count ) * rate;
    if ( input > std::numeric_limits<int32_t>::max() ) {
        return false;
    }
    if ( source != Resource::GOLD && input > have && !( count == 1 && common( source ) && premium( request->resource ) && !request->completion && have > 0 ) ) {
        return false;
    }
    BuildingTradeLot lot{ _nextId++, source, count, source == Resource::GOLD ? 0 : std::min( have, static_cast<int32_t>( input ) ) };
    if ( source != Resource::GOLD && input > have ) {
        lot.completion = _nextId++;
        const int child = lot.completion;
        request->lots.push_back( lot );
        _requests.push_back( { child, source, static_cast<int32_t>( input ) - have, true, {} } );
    }
    else {
        request->lots.push_back( lot );
    }
    return true;
}

void fheroes2::BuildingTrade::removeCompletion( const int id )
{
    _requests.erase( std::remove_if( _requests.begin(), _requests.end(), [id]( const auto & request ) { return request.id == id; } ), _requests.end() );
}

bool fheroes2::BuildingTrade::unassign( const int id, const int source )
{
    auto * request = findRequest( id );
    if ( request == nullptr ) {
        return false;
    }
    for ( size_t i = request->lots.size(); i > 0; --i ) {
        auto & lot = request->lots[i - 1];
        if ( lot.source != source ) {
            continue;
        }
        if ( lot.count > 1 ) {
            --lot.count;
            lot.nativeInput -= source == Resource::GOLD ? 0 : inputPerLot( source, request->resource );
        }
        else {
            const int child = lot.completion;
            request->lots.erase( request->lots.begin() + static_cast<ptrdiff_t>( i - 1 ) );
            if ( child >= 0 ) {
                removeCompletion( child );
            }
        }
        return true;
    }
    return false;
}

int32_t fheroes2::BuildingTrade::assigned( const int id, const int source ) const
{
    const auto * request = findRequest( id );
    int32_t count = 0;
    if ( request != nullptr ) {
        for ( const auto & lot : request->lots ) {
            if ( lot.source == source ) {
                count += lot.count;
            }
        }
    }
    return count;
}

void fheroes2::BuildingTrade::toggleReserved( const int resource )
{
    _reserved ^= resource;
    if ( !isReserved( resource ) ) {
        return;
    }
    std::vector<int> children;
    for ( auto & request : _requests ) {
        auto & lots = request.lots;
        for ( const auto & lot : lots ) {
            if ( lot.source == resource && lot.completion >= 0 ) {
                children.push_back( lot.completion );
            }
        }
        lots.erase( std::remove_if( lots.begin(), lots.end(), [resource]( const auto & lot ) { return lot.source == resource; } ), lots.end() );
    }
    for ( const int child : children ) {
        removeCompletion( child );
    }
}

void fheroes2::BuildingTrade::clearAllocations()
{
    _requests.erase( std::remove_if( _requests.begin(), _requests.end(), []( const auto & request ) { return request.completion || request.id == 0; } ), _requests.end() );
    for ( auto & request : _requests ) {
        request.lots.clear();
    }
    _nextId = 1;
    for ( const auto & request : _requests ) {
        _nextId = std::max( _nextId, request.id + 1 );
    }
}

Funds fheroes2::BuildingTrade::finalFunds() const
{
    return complete() ? available() : _initial;
}

bool fheroes2::BuildingTrade::validForPayment( const Kingdom & kingdom, const Funds & cost ) const
{
    return complete() && _initial == kingdom.GetFunds() && _cost == cost && _markets == getMarketplaceCount( kingdom ) && finalFunds() >= Funds();
}

bool fheroes2::BuildingTrade::pay( Kingdom & kingdom, const Funds & cost ) const
{
    if ( !validForPayment( kingdom, cost ) ) return false;
    const Funds after = finalFunds();
    kingdom.OddFundsResource( kingdom.GetFunds() );
    kingdom.AddFundsResource( after );
    return true;
}

void fheroes2::BuildingTrade::setCost( const Funds & cost )
{
    _cost = cost;
    _surplus = _initial - cost;
    _surplus.Trim();
    _goldShortage = std::max( 0, cost.gold - _initial.gold );
    const auto remove = [&]( const int requestId, const int lotId, const int32_t count ) {
        auto * request = findRequest( requestId );
        const auto it = std::find_if( request->lots.begin(), request->lots.end(), [lotId]( const auto & lot ) { return lot.id == lotId; } );
        if ( count < it->count ) {
            it->count -= count;
            if ( it->source != Resource::GOLD ) it->nativeInput -= count * inputPerLot( it->source, request->resource );
        }
        else {
            const int child = it->completion;
            request->lots.erase( it );
            if ( child >= 0 ) removeCompletion( child );
        }
    };
    for ( const int resource : resources ) {
        if ( resource == Resource::GOLD ) continue;
        const int32_t amount = std::max( 0, cost.Get( resource ) - _initial.Get( resource ) );
        auto it = std::find_if( _requests.begin(), _requests.end(), [resource]( const auto & request ) {
            return !request.completion && request.resource == resource;
        } );
        if ( it == _requests.end() ) {
            if ( amount > 0 ) _requests.push_back( { _nextId++, resource, amount, false, {} } );
            continue;
        }
        const int id = it->id;
        it->amount = amount;
        while ( remaining( id ) < 0 ) {
            const auto & lot = findRequest( id )->lots.back();
            remove( id, lot.id, std::min( lot.count, -remaining( id ) ) );
        }
        if ( amount == 0 ) removeCompletion( id );
    }
    // Increasing the native payment may claim stock previously assigned to trades.
    // Release the newest conflicting allocations without changing earlier choices.
    while ( true ) {
        const Funds free = available();
        int requestId = -1, lotId = -1;
        int32_t count = 0;
        for ( const auto & request : _requests ) {
            for ( const auto & lot : request.lots ) {
                if ( lot.source != Resource::GOLD && free.Get( lot.source ) < 0 && lot.id > lotId ) {
                    requestId = request.id;
                    lotId = lot.id;
                    const int32_t rate = inputPerLot( lot.source, request.resource );
                    count = std::min( lot.count, static_cast<int32_t>( ( -static_cast<int64_t>( free.Get( lot.source ) ) + rate - 1 ) / rate ) );
                }
            }
        }
        if ( lotId < 0 ) break;
        remove( requestId, lotId, count );
    }
    // Gold outputs are pooled. Keep only whole sale lots still needed, newest first.
    if ( auto * request = findRequest( 0 ) ) {
        request->amount = _goldShortage;
        for ( size_t i = request->lots.size(); i > 0; --i ) {
            const auto lot = findRequest( 0 )->lots[i - 1];
            const int64_t excess = goldBalance() / getTradeCost( _markets, lot.source, Resource::GOLD );
            if ( excess > 0 ) remove( 0, lot.id, static_cast<int32_t>( std::min<int64_t>( lot.count, excess ) ) );
        }
    }
}

uint32_t fheroes2::BuildingTrade::maxAffordableCount( const Funds & unitCost, uint32_t availableCount ) const
{
    availableCount = std::min<uint32_t>( availableCount, std::numeric_limits<int32_t>::max() );
    for ( const int resource : resources ) {
        if ( unitCost.Get( resource ) > 0 ) {
            availableCount = std::min<uint32_t>( availableCount, std::numeric_limits<int32_t>::max() / unitCost.Get( resource ) );
        }
    }
    uint32_t low = 0, high = availableCount;
    while ( low < high ) {
        const uint32_t mid = low + ( high - low + 1 ) / 2;
        BuildingTrade candidate( _initial, unitCost * mid, _markets );
        candidate._reserved = _reserved;
        if ( candidate.autoAssign( false ) ) low = mid;
        else high = mid - 1;
    }
    return low;
}

namespace fheroes2
{
    // Search complete integer lots, with gold as a pooled fallback. A lower bound on
    // resale value prunes impossible quotes; no fractional resources or credit are used.
    class BuildingTradeSearch
    {
    public:
        explicit BuildingTradeSearch( const BuildingTrade & plan, const bool optimize )
            : _best( plan )
            , _optimize( optimize )
        {}

        bool run( BuildingTrade & plan )
        {
            plan.clearAllocations();
            solve( plan );
            if ( _found ) {
                plan = std::move( _best );
            }
            return _found;
        }

    private:
        int64_t potential( const BuildingTrade & plan ) const
        {
            int64_t value = plan.goldBalance();
            const auto funds = plan.available();
            for ( const int resource : resources ) {
                if ( resource != Resource::GOLD && !plan.isReserved( resource ) ) {
                    value += static_cast<int64_t>( funds.Get( resource ) ) * getTradeCost( plan.markets(), resource, Resource::GOLD );
                }
            }
            return value;
        }

        int64_t lowerBound( const BuildingTrade & plan ) const
        {
            int64_t total = 0;
            const Funds funds = plan.available();
            for ( const auto & request : plan.requests() ) {
                if ( request.resource == Resource::GOLD ) {
                    continue;
                }
                int64_t cheapest = plan.isReserved( Resource::GOLD ) ? std::numeric_limits<int32_t>::max()
                                                                  : getTradeCost( plan.markets(), Resource::GOLD, request.resource );
                for ( const int source : resources ) {
                    if ( source != Resource::GOLD && source != request.resource && !plan.isReserved( source ) && funds.Get( source ) > 0 ) {
                        cheapest = std::min( cheapest, static_cast<int64_t>( getTradeCost( plan.markets(), source, request.resource ) )
                                                          * getTradeCost( plan.markets(), source, Resource::GOLD ) );
                    }
                }
                total += cheapest * plan.remaining( request.id );
            }
            return total;
        }

        // Compare stocks in resale-gold equivalents, so a pile of gold does not
        // dwarf every other resource simply because its unit is smaller.
        long double imbalance( const BuildingTrade & plan ) const
        {
            const Funds funds = plan.finalFunds();
            long double score = 0;
            for ( const int resource : resources ) {
                const long double value = static_cast<long double>( funds.Get( resource ) )
                                          * ( resource == Resource::GOLD ? 1 : getTradeCost( plan.markets(), resource, Resource::GOLD ) );
                score += value * value;
            }
            return score;
        }

        void finishWithGold( BuildingTrade plan )
        {
            if ( !plan.isReserved( Resource::GOLD ) ) {
                const auto requests = plan.requests();
                for ( const auto & request : requests ) {
                    if ( request.resource != Resource::GOLD && plan.remaining( request.id ) > 0 ) {
                        plan.assign( request.id, Resource::GOLD, plan.remaining( request.id ) );
                    }
                }
            }
            for ( const auto & request : plan.requests() ) {
                if ( request.resource != Resource::GOLD && plan.remaining( request.id ) > 0 ) {
                    return;
                }
            }
            if ( potential( plan ) < 0 ) {
                return;
            }
            // Lower the largest stocks together. Find a shared resale-value floor
            // in logarithmic time, then finish with at most one lot per resource.
            const Funds available = plan.available();
            const int64_t shortage = plan.remaining( 0 );
            const auto proceeds = [&]( const int64_t floor ) {
                int64_t total = 0;
                for ( const int source : resources ) {
                    if ( source == Resource::GOLD || plan.isReserved( source ) ) continue;
                    const int64_t rate = getTradeCost( plan.markets(), source, Resource::GOLD );
                    total += std::max<int64_t>( 0, available.Get( source ) - floor / rate ) * rate;
                }
                return total;
            };
            int64_t low = 0, high = std::max<int64_t>( 1, potential( plan ) + shortage );
            while ( low < high ) {
                const int64_t mid = low + ( high - low ) / 2;
                if ( proceeds( mid ) > shortage ) low = mid + 1;
                else high = mid;
            }
            for ( const int source : resources ) {
                if ( source == Resource::GOLD || plan.isReserved( source ) || plan.remaining( 0 ) == 0 ) continue;
                const int64_t rate = getTradeCost( plan.markets(), source, Resource::GOLD );
                const int32_t count = static_cast<int32_t>( std::max<int64_t>( 0, available.Get( source ) - low / rate ) );
                if ( count > 0 ) plan.assign( 0, source, count );
            }
            while ( plan.remaining( 0 ) > 0 ) {
                const Funds left = plan.available();
                int source = 0;
                int64_t largest = 0;
                for ( const int resource : resources ) {
                    if ( resource == Resource::GOLD || plan.isReserved( resource ) ) continue;
                    const int64_t value = static_cast<int64_t>( left.Get( resource ) ) * getTradeCost( plan.markets(), resource, Resource::GOLD );
                    if ( value > largest ) { largest = value; source = resource; }
                }
                if ( source == 0 || !plan.assign( 0, source ) ) return;
            }
            const int64_t value = potential( plan );
            const long double balance = imbalance( plan );
            if ( plan.complete() && ( !_found || value > _bestValue || ( value == _bestValue && balance < _bestImbalance ) ) ) {
                _bestValue = value;
                _bestImbalance = balance;
                _best = std::move( plan );
                _found = true;
            }
        }

        void solve( const BuildingTrade & plan )
        {
            // Once a feasible answer exists, bound optimization work. Feasibility itself
            // remains exhaustive, so a tradeable building always has an executable quote.
            if ( _found && ( !_optimize || ++_optimized > 20000 ) ) {
                return;
            }
            const int64_t upper = potential( plan ) - lowerBound( plan );
            if ( upper < 0 || ( _found && upper < _bestValue ) ) {
                return;
            }
            std::ostringstream key;
            const auto funds = plan.available();
            key << plan.goldBalance() << ':';
            for ( const int resource : resources ) {
                key << funds.Get( resource ) << ',';
            }
            int id = -1;
            // Finish a common lot before proceeding to other purchase requirements.
            for ( const auto & request : plan.requests() ) {
                if ( request.resource != Resource::GOLD && plan.remaining( request.id ) > 0 ) {
                    key << request.resource << '/' << request.completion << '/' << plan.remaining( request.id ) << ';';
                    if ( request.completion ) {
                        for ( const auto & parent : plan.requests() ) {
                            for ( const auto & lot : parent.lots ) {
                                if ( lot.completion == request.id ) key << "target=" << parent.resource << ';';
                            }
                        }
                        for ( const auto & lot : request.lots ) key << lot.source << ':' << lot.count << ',';
                    }
                    if ( id < 0 || request.completion ) {
                        id = request.id;
                    }
                }
            }
            if ( !_seen.insert( key.str() ).second ) {
                return;
            }
            finishWithGold( plan );
            if ( id >= 0 ) {
                fill( plan, id, 0 );
            }
        }

        void fill( const BuildingTrade & plan, const int id, const size_t sourceIndex )
        {
            if ( plan.remaining( id ) == 0 ) {
                solve( plan );
                return;
            }
            if ( _found && ( !_optimize || _optimized > 20000 ) ) {
                return;
            }
            if ( sourceIndex >= resources.size() - 1 ) {
                if ( !plan.isReserved( Resource::GOLD ) ) {
                    auto next = plan;
                    if ( next.assign( id, Resource::GOLD, next.remaining( id ) ) ) solve( next );
                }
                return;
            }
            const int source = resources[sourceIndex];
            const auto * request = plan.findRequest( id );
            if ( request == nullptr || source == request->resource || plan.isReserved( source ) ) {
                fill( plan, id, sourceIndex + 1 );
                return;
            }
            const int32_t have = plan.available().Get( source );
            const int32_t rate = plan.inputPerLot( source, request->resource );
            const int32_t max = std::min( have / rate, plan.remaining( id ) );
            // Visit a balanced split first, including for very large purchases
            // where enumerating every equally efficient split would hit the cap.
            const int64_t lotValue = static_cast<int64_t>( rate ) * getTradeCost( plan.markets(), source, Resource::GOLD );
            const Funds stock = plan.available();
            const auto lotsAbove = [&]( const int resource, const int64_t floor ) -> int64_t {
                const int64_t sale = getTradeCost( plan.markets(), resource, Resource::GOLD );
                if ( resource == request->resource || plan.isReserved( resource )
                     || static_cast<int64_t>( plan.inputPerLot( resource, request->resource ) ) * sale != lotValue ) return 0;
                return std::clamp<int64_t>( ( static_cast<int64_t>( stock.Get( resource ) ) * sale - floor + lotValue - 1 ) / lotValue,
                                            0, stock.Get( resource ) / plan.inputPerLot( resource, request->resource ) );
            };
            int64_t low = 0, high = std::max<int64_t>( 0, potential( plan ) );
            while ( low < high ) {
                const int64_t mid = low + ( high - low ) / 2;
                int64_t lots = 0;
                for ( size_t i = sourceIndex; i < resources.size() - 1; ++i ) lots += lotsAbove( resources[i], mid );
                if ( lots > plan.remaining( id ) ) low = mid + 1;
                else high = mid;
            }
            const int32_t preferred = static_cast<int32_t>( std::min<int64_t>( max, lotsAbove( source, low ) ) );
            for ( int64_t attempt = static_cast<int64_t>( max ) + 1; attempt >= 0; --attempt ) {
                const int32_t count = attempt > max ? preferred : static_cast<int32_t>( attempt );
                if ( attempt <= max && count == preferred ) continue;
                BuildingTrade next = plan;
                if ( count > 0 && !next.assign( id, source, count ) ) continue;
                const int32_t left = next.available().Get( source );
                if ( next.remaining( id ) > 0 && left > 0 && left < rate && common( source ) && premium( request->resource ) && !request->completion ) {
                    auto partial = next;
                    if ( partial.assign( id, source ) ) solve( partial );
                }
                fill( next, id, sourceIndex + 1 );
                if ( _found && ( !_optimize || ++_optimized > 20000 ) ) {
                    return;
                }
            }
        }

        BuildingTrade _best;
        bool _optimize;
        bool _found = false;
        int64_t _bestValue = -1;
        long double _bestImbalance = 0;
        size_t _optimized = 0;
        std::unordered_set<std::string> _seen;
    };
}

bool fheroes2::BuildingTrade::autoAssign( const bool optimize )
{
    if ( _markets == 0 ) {
        return complete();
    }
    BuildingTrade candidate = *this;
    BuildingTradeSearch search( candidate, optimize );
    if ( !search.run( candidate ) ) {
        return false;
    }
    *this = std::move( candidate );
    return true;
}
