// fheroes2ex: deliberately restricted YAML reader for balance sidecars.
// Licensed under GPL-2.0-or-later.
#pragma once

#include <map>
#include <string>
#include <vector>

namespace fheroes2ex
{
    struct YamlNode
    {
        enum class Type
        {
            Scalar,
            Map,
            List
        };
        Type type{ Type::Map };
        std::string scalar;
        std::map<std::string, YamlNode> mapping;
        std::vector<YamlNode> sequence;

        const std::map<std::string, YamlNode> & asMap() const;
        const std::vector<YamlNode> & asList() const;
        const std::string & asScalar() const;
    };

    // Supports block mappings, scalar block/flow sequences, quoted/plain scalars,
    // comments and optional document markers. Rejects unsupported YAML features.
    YamlNode parseRulesYaml( const std::string & yaml );

    // Resolve imports relative to their file, falling back to the ruleset catalog for bare names.
    // Imported mappings merge recursively; later imports and the local file override earlier values.
    // The result is a self-contained YAML snapshot with no imports.
    std::string resolveRulesYamlFile( const std::string & filename );
}
