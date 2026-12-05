// fheroes2ex: reusable rulesets and scenario selection. GPL-2.0-or-later.
#pragma once

#include <string>
#include <vector>

namespace fheroes2ex
{
    struct RulesetChoice
    {
        std::string id;
        std::string name;
        std::string path;
    };

    // Later directories override earlier files with the same filename.
    std::vector<RulesetChoice> discoverRulesets( const std::vector<std::string> & directories );
    std::vector<RulesetChoice> discoverRulesets();
    std::vector<RulesetChoice> scenarioRulesets( const std::string & mapPath, const std::vector<RulesetChoice> & catalog );
    std::string prescribedRuleset( const std::string & mapPath, const std::string & defaultId, const std::vector<RulesetChoice> & catalog );
    bool loadRuleset( const std::string & id, std::string & error );
    bool loadGameRules( const std::string & mapPath, std::string & error );
}
