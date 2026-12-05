// fheroes2ex: building resource reconciliation. GPL-2.0-or-later.
#pragma once
#include <string>
#include <cstdint>

class Monster;

namespace fheroes2
{
    class BuildingTrade;
    // Returns a reviewed quote. Neither Auto nor this dialog mutates the kingdom.
    bool showBuildingTrade( BuildingTrade & plan, const std::string & purchase, const std::string & confirmation = {} );
    bool showRecruitmentTrade( BuildingTrade & plan, const Monster & monster, uint32_t & count, uint32_t available );
}
