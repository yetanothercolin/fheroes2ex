// fheroes2ex: ruleset dropdown shared by menu options and scenario setup. GPL-2.0-or-later.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "math_base.h"
#include "ruleset_catalog.h"

namespace fheroes2ex
{
    void drawRulesetSelect( const fheroes2::Rect & area, const std::vector<RulesetChoice> & choices, const std::string & selected );
    std::optional<std::string> selectRuleset( const fheroes2::Rect & area, const std::vector<RulesetChoice> & choices, const std::string & selected );
}
