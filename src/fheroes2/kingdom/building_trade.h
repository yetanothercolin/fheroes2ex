// fheroes2ex: whole-lot funding for building purchases. GPL-2.0-or-later.
#pragma once

#include <cstdint>
#include <vector>

#include "resource.h"

class Kingdom;

namespace fheroes2
{
    // Trading posts count as three markets. Access is shared by the player's markets.
    uint32_t getMarketplaceCount( const Kingdom & kingdom, bool visitingTradingPost = false );

    struct BuildingTradeLot
    {
        int id;
        int source;
        int32_t count;
        int32_t nativeInput;
        int completion = -1;
    };

    struct BuildingTradeRequest
    {
        int id;
        int resource;
        int32_t amount;
        bool completion;
        std::vector<BuildingTradeLot> lots;
    };

    // This is a quote, never a treasury mutation. Native building payments are protected.
    // Non-gold output belongs to its request; only excess gold returns to the shared purse.
    class BuildingTrade
    {
    public:
        BuildingTrade( const Funds & funds, const Funds & cost, uint32_t markets );

        const Funds & initialFunds() const { return _initial; }
        const Funds & cost() const { return _cost; }
        uint32_t markets() const { return _markets; }
        const std::vector<BuildingTradeRequest> & requests() const { return _requests; }
        Funds available() const;
        int64_t goldBalance() const;
        int32_t remaining( int request ) const;
        bool complete() const;
        bool isReserved( int resource ) const { return ( _reserved & resource ) != 0; }
        void toggleReserved( int resource );

        // Request 0 is the shared gold requirement. Other IDs remain stable while editing.
        bool canAssign( int request, int source ) const;
        bool assign( int request, int source, int32_t count = 1 );
        bool unassign( int request, int source );
        int32_t assigned( int request, int source ) const;

        // Replaces allocations on success, retaining reservations. Never commits a purchase.
        bool autoAssign( bool optimize = true );
        void clearAllocations();
        Funds finalFunds() const;

        // Retain earlier allocations when a variable purchase changes; pop excess lots newest first.
        void setCost( const Funds & cost );
        uint32_t maxAffordableCount( const Funds & unitCost, uint32_t available ) const;
        bool validForPayment( const Kingdom & kingdom, const Funds & cost ) const;
        bool pay( Kingdom & kingdom, const Funds & cost ) const;

    private:
        friend class BuildingTradeSearch;
        const BuildingTradeRequest * findRequest( int id ) const;
        BuildingTradeRequest * findRequest( int id );
        void removeCompletion( int id );
        int32_t inputPerLot( int source, int target ) const;
        bool canCompleteLot( int requiredResource, int commonResource, int32_t missing, Funds funds, int64_t spent, int64_t gold ) const;
        bool canFundCompletion( const BuildingTradeRequest & request, int source, int32_t count ) const;

        Funds _initial;
        Funds _cost;
        Funds _surplus;
        uint32_t _markets;
        int _reserved = 0;
        int _nextId = 1;
        int32_t _goldShortage = 0;
        std::vector<BuildingTradeRequest> _requests;
    };
}
