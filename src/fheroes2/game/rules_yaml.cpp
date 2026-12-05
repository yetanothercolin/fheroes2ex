// fheroes2ex: deliberately restricted YAML reader for balance sidecars.
// Licensed under GPL-2.0-or-later.
#include "rules_yaml.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <utility>

#include "ruleset_catalog.h"

namespace
{
    using Node = fheroes2ex::YamlNode;

    std::string trim( const std::string & value )
    {
        const auto first = value.find_first_not_of( " \r\n" );
        return first == std::string::npos ? std::string{} : value.substr( first, value.find_last_not_of( " \r\n" ) - first + 1 );
    }

    // Find a delimiter outside quoted strings; '#' only starts a comment after whitespace.
    size_t delimiter( const std::string & text, const char target )
    {
        char quote = 0;
        for ( size_t i = 0; i < text.size(); ++i ) {
            const char c = text[i];
            if ( quote == '"' && c == '\\' ) {
                ++i;
            }
            else if ( quote && c == quote ) {
                if ( quote == '\'' && i + 1 < text.size() && text[i + 1] == '\'' ) {
                    ++i;
                }
                else {
                    quote = 0;
                }
            }
            else if ( !quote ) {
                if ( c == target && ( target != '#' || i == 0 || text[i - 1] == ' ' ) ) {
                    return i;
                }
                if ( c == '\'' || c == '"' ) {
                    quote = c;
                }
            }
        }
        if ( quote ) {
            throw std::runtime_error( "Unterminated quoted scalar" );
        }
        return std::string::npos;
    }

    std::string scalar( const std::string & text )
    {
        const auto value = trim( text );
        if ( value.empty() ) {
            throw std::runtime_error( "Expected a scalar" );
        }
        if ( value.front() != '\'' && value.front() != '"' ) {
            if ( value.find_first_of( "{}[]&*!|>\"'`@,%" ) != std::string::npos || value == "~" || value == "null" ) {
                throw std::runtime_error( "Unsupported YAML scalar: " + value );
            }
            return value;
        }
        const char quote = value.front();
        if ( value.size() < 2 || value.back() != quote ) {
            throw std::runtime_error( "Unterminated quoted scalar" );
        }
        std::string result;
        for ( size_t i = 1; i + 1 < value.size(); ++i ) {
            char c = value[i];
            if ( c == quote ) {
                if ( quote != '\'' || i + 2 >= value.size() || value[++i] != '\'' ) {
                    throw std::runtime_error( "Unexpected quote in scalar" );
                }
            }
            else if ( quote == '"' && c == '\\' ) {
                if ( ++i + 1 >= value.size() || ( value[i] != '\\' && value[i] != '"' ) ) {
                    throw std::runtime_error( "Only escaped quotes and backslashes are supported" );
                }
                c = value[i];
            }
            result += c;
        }
        return result;
    }

    Node inlineValue( const std::string & text )
    {
        if ( text.empty() ) {
            throw std::runtime_error( "Expected a scalar or sequence" );
        }
        Node node;
        if ( text.front() == '[' ) {
            if ( text.back() != ']' ) {
                throw std::runtime_error( "Expected a single-line sequence ending in ']'" );
            }
            node.type = Node::Type::List;
            std::string rest = trim( text.substr( 1, text.size() - 2 ) );
            while ( !rest.empty() ) {
                const auto comma = delimiter( rest, ',' );
                Node item;
                item.type = Node::Type::Scalar;
                item.scalar = scalar( rest.substr( 0, comma ) );
                node.sequence.push_back( std::move( item ) );
                rest = comma == std::string::npos ? std::string{} : trim( rest.substr( comma + 1 ) );
            }
        }
        else {
            node.type = Node::Type::Scalar;
            node.scalar = scalar( text );
        }
        return node;
    }

    struct Line
    {
        size_t indent;
        size_t number;
        std::string text;
    };

    Node block( const std::vector<Line> & lines, size_t & pos, const size_t depth )
    {
        if ( depth > 8 ) {
            throw std::runtime_error( "YAML nesting is too deep" );
        }
        Node node;
        const auto indent = lines[pos].indent;
        const auto isListItem = []( const std::string & s ) { return s == "-" || s.compare( 0, 2, "- " ) == 0; };
        node.type = isListItem( lines[pos].text ) ? Node::Type::List : Node::Type::Map;
        while ( pos < lines.size() && lines[pos].indent == indent ) {
            const auto line = lines[pos++];
            try {
                if ( node.type == Node::Type::List ) {
                    if ( !isListItem( line.text ) ) {
                        throw std::runtime_error( "Cannot mix a sequence and a mapping" );
                    }
                    auto item = inlineValue( trim( line.text.substr( 1 ) ) );
                    if ( item.type != Node::Type::Scalar ) {
                        throw std::runtime_error( "Only scalar sequence items are supported" );
                    }
                    node.sequence.push_back( std::move( item ) );
                }
                else {
                    const auto colon = delimiter( line.text, ':' );
                    if ( colon == std::string::npos || ( colon + 1 < line.text.size() && line.text[colon + 1] != ' ' ) ) {
                        throw std::runtime_error( "Expected 'key: value' or 'key:'" );
                    }
                    const auto key = scalar( line.text.substr( 0, colon ) );
                    const auto value = trim( line.text.substr( colon + 1 ) );
                    Node child;
                    if ( !value.empty() ) {
                        child = inlineValue( value );
                    }
                    else if ( pos < lines.size() && lines[pos].indent > indent ) {
                        child = block( lines, pos, depth + 1 );
                    }
                    else {
                        throw std::runtime_error( "Empty mapping value: " + key );
                    }
                    if ( !node.mapping.emplace( key, std::move( child ) ).second ) {
                        throw std::runtime_error( "Duplicate key: " + key );
                    }
                }
                if ( pos < lines.size() && lines[pos].indent > indent ) {
                    throw std::runtime_error( "Unexpected indentation" );
                }
            }
            catch ( const std::runtime_error & e ) {
                throw std::runtime_error( "line " + std::to_string( line.number ) + ": " + e.what() );
            }
        }
        return node;
    }
}

namespace
{
    std::string lowerName( std::string text )
    {
        std::transform( text.begin(), text.end(), text.begin(), []( const unsigned char c ) { return static_cast<char>( std::tolower( c ) ); } );
        return text;
    }

    void mergeRules( Node & destination, const Node & source );

    // Field names stay exact; identity keys use the same normalization as the scenario-rule schema.
    void normalizeIdentities( Node & node, const std::vector<std::string> & path = {} )
    {
        if ( node.type != Node::Type::Map ) {
            return;
        }
        const bool identities
            = ( path.size() == 1 && ( path[0] == "units" || path[0] == "spells" || path[0] == "spell_overrides" || path[0] == "buildings" || path[0] == "skills" || path[0] == "hero_classes" ) )
              || ( path.size() == 2
                   && ( path[0] == "buildings" || ( path[0] == "bans" && path[1] == "buildings" )
                        || ( path[0] == "movement" && ( path[1] == "by_map_size" || path[1] == "by_army_speed" ) ) ) )
              || ( path.size() == 3 && path[0] == "units"
                   && ( path[2] == "cost" || path[2] == "abilities" || path[2] == "spell_immunities" || path[2] == "adventure_skill_bonus" ) )
              || ( path.size() == 3 && path[0] == "spell_overrides" && path[2] == "max_casts_per_turn_by_map_size" )
              || ( path.size() == 4 && path[0] == "buildings" && path[3] == "cost" );
        const bool classIdentities = path.size() == 3 && path[0] == "hero_classes"
                                     && ( path[2] == "starting_skills" || path[2] == "skill_weights" || path[2] == "spell_costs" || path[2] == "army_bonuses" );
        std::map<std::string, Node> normalized;
        for ( auto & [key, child] : node.mapping ) {
            std::string name = key;
            if ( identities || classIdentities ) {
                name = lowerName( std::move( name ) );
                name.erase( std::remove_if( name.begin(), name.end(), []( const char c ) { return c == '_' || c == '-' || c == ' '; } ), name.end() );
            }
            auto childPath = path;
            childPath.push_back( name );
            normalizeIdentities( child, childPath );
            if ( !normalized.emplace( name, std::move( child ) ).second ) {
                throw std::runtime_error( "Duplicate identifier: " + key );
            }
        }
        node.mapping = std::move( normalized );
    }

    void mergeRules( Node & destination, const Node & source )
    {
        if ( destination.type != Node::Type::Map || source.type != Node::Type::Map ) {
            destination = source;
            return;
        }
        for ( const auto & [key, value] : source.mapping ) {
            const auto found = destination.mapping.find( key );
            if ( found == destination.mapping.end() ) {
                destination.mapping.emplace( key, value );
            }
            else {
                mergeRules( found->second, value );
            }
        }
    }

    std::string yamlScalar( const std::string & value )
    {
        if ( !value.empty() && value.find_first_not_of( "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-." ) == std::string::npos ) {
            return value;
        }
        std::string quoted = "\"";
        for ( const char c : value ) {
            if ( c == '\\' || c == '"' ) {
                quoted += '\\';
            }
            quoted += c;
        }
        return quoted + '"';
    }

    void writeRules( const Node & node, std::ostringstream & output, const size_t depth = 0 )
    {
        for ( const auto & [key, value] : node.asMap() ) {
            output << std::string( depth * 2, ' ' ) << yamlScalar( key ) << ':';
            if ( value.type == Node::Type::Map ) {
                output << '\n';
                writeRules( value, output, depth + 1 );
            }
            else if ( value.type == Node::Type::Scalar ) {
                output << ' ' << yamlScalar( value.scalar ) << '\n';
            }
            else {
                output << " [";
                for ( size_t i = 0; i < value.sequence.size(); ++i ) {
                    if ( i ) {
                        output << ", ";
                    }
                    output << yamlScalar( value.sequence[i].asScalar() );
                }
                output << "]\n";
            }
        }
    }

    struct ImportResolver
    {
        std::vector<std::filesystem::path> stack;
        std::vector<fheroes2ex::RulesetChoice> catalog;
        size_t files{ 0 };
        bool imported{ false };

        std::filesystem::path locate( const std::string & name, const std::filesystem::path & parent ) const
        {
            if ( name.empty() ) {
                throw std::runtime_error( "Empty ruleset import" );
            }
            const auto reference = std::filesystem::u8path( name );
            auto local = reference.is_absolute() ? reference : parent / reference;
            if ( reference.has_extension() ) {
                const auto extension = lowerName( reference.extension().u8string() );
                if ( extension != ".yaml" && extension != ".yml" ) {
                    throw std::runtime_error( "Imports must name a YAML ruleset: " + name );
                }
                if ( std::filesystem::is_regular_file( local ) ) {
                    return local;
                }
            }
            else {
                auto yaml = local;
                yaml += ".yaml";
                auto yml = local;
                yml += ".yml";
                const bool first = std::filesystem::is_regular_file( yaml ), second = std::filesystem::is_regular_file( yml );
                if ( first && second ) {
                    throw std::runtime_error( "Ambiguous ruleset import (specify .yaml or .yml): " + name );
                }
                if ( first || second ) {
                    return first ? yaml : yml;
                }
            }
            if ( !reference.has_parent_path() ) {
                std::filesystem::path result;
                for ( const auto & choice : catalog ) {
                    if ( choice.path.empty() ) {
                        continue;
                    }
                    const auto filename = std::filesystem::u8path( choice.id );
                    if ( lowerName( reference.has_extension() ? choice.id : filename.stem().u8string() ) != lowerName( name ) ) {
                        continue;
                    }
                    if ( !result.empty() ) {
                        throw std::runtime_error( "Ambiguous catalog import (specify .yaml or .yml): " + name );
                    }
                    result = std::filesystem::u8path( choice.path );
                }
                if ( !result.empty() ) {
                    return result;
                }
            }
            throw std::runtime_error( "Cannot find imported ruleset: " + name );
        }

        Node resolve( const std::filesystem::path & filename, std::string * original = nullptr )
        {
            const auto path = std::filesystem::canonical( filename );
            if ( stack.size() >= 16 ) {
                throw std::runtime_error( "Ruleset import nesting exceeds 16 files: " + path.u8string() );
            }
            if ( ++files > 64 ) {
                throw std::runtime_error( "Ruleset import graph exceeds 64 files" );
            }
            if ( std::find( stack.begin(), stack.end(), path ) != stack.end() ) {
                throw std::runtime_error( "Cyclic ruleset import: " + path.u8string() );
            }
            if ( std::filesystem::file_size( path ) > 64 * 1024 ) {
                throw std::runtime_error( "Rule files must be at most 64 KiB: " + path.u8string() );
            }
            std::ifstream input( path, std::ios::binary );
            if ( !input ) {
                throw std::runtime_error( "Cannot read rule file: " + path.u8string() );
            }
            std::ostringstream content;
            content << input.rdbuf();
            if ( input.bad() ) {
                throw std::runtime_error( "Cannot read rule file: " + path.u8string() );
            }
            if ( original ) {
                *original = content.str();
            }
            stack.push_back( path );
            try {
                auto local = fheroes2ex::parseRulesYaml( content.str() );
                const auto version = local.mapping.find( "version" );
                if ( version != local.mapping.end() && version->second.asScalar() != "1" ) {
                    throw std::runtime_error( "Expected version: 1" );
                }
                normalizeIdentities( local );
                Node merged;
                const auto imports = local.mapping.find( "import" );
                if ( imports != local.mapping.end() ) {
                    imported = true;
                    for ( const auto & item : imports->second.asList() ) {
                        mergeRules( merged, resolve( locate( item.asScalar(), path.parent_path() ) ) );
                    }
                    local.mapping.erase( imports );
                }
                mergeRules( merged, local );
                stack.pop_back();
                return merged;
            }
            catch ( const std::exception & error ) {
                stack.pop_back();
                throw std::runtime_error( path.u8string() + ": " + error.what() );
            }
        }
    };
}

namespace fheroes2ex
{
    std::string resolveRulesYamlFile( const std::string & filename )
    {
        ImportResolver resolver;
        resolver.catalog = discoverRulesets();
        std::string original;
        const auto root = resolver.resolve( std::filesystem::u8path( filename ), &original );
        if ( root.mapping.count( "version" ) == 0 ) {
            throw std::runtime_error( "Expected version: 1" );
        }
        if ( !resolver.imported ) {
            return original;
        }
        std::ostringstream output;
        writeRules( root, output );
        const auto snapshot = output.str();
        if ( snapshot.size() > 64 * 1024 ) {
            throw std::runtime_error( "Resolved rules must be at most 64 KiB" );
        }
        return snapshot;
    }

    const std::map<std::string, YamlNode> & YamlNode::asMap() const
    {
        if ( type != Type::Map ) {
            throw std::runtime_error( "Expected a mapping" );
        }
        return mapping;
    }

    const std::vector<YamlNode> & YamlNode::asList() const
    {
        if ( type != Type::List ) {
            throw std::runtime_error( "Expected a sequence" );
        }
        return sequence;
    }

    const std::string & YamlNode::asScalar() const
    {
        if ( type != Type::Scalar ) {
            throw std::runtime_error( "Expected a scalar" );
        }
        return scalar;
    }

    YamlNode parseRulesYaml( const std::string & yaml )
    {
        if ( yaml.size() > 64 * 1024 ) {
            throw std::runtime_error( "Rule files must be at most 64 KiB" );
        }
        std::istringstream input( yaml );
        std::vector<Line> lines;
        std::string text;
        size_t number = 0;
        bool ended = false;
        while ( std::getline( input, text ) ) {
            ++number;
            if ( text.find_first_of( "\t\0", 0, 2 ) != std::string::npos ) {
                throw std::runtime_error( "Tabs and NUL characters are not allowed (line " + std::to_string( number ) + ")" );
            }
            text = text.substr( 0, delimiter( text, '#' ) );
            const auto value = trim( text );
            if ( value.empty() ) {
                continue;
            }
            if ( value == "---" && lines.empty() && !ended ) {
                continue;
            }
            if ( value == "..." && !ended ) {
                ended = true;
                continue;
            }
            if ( ended ) {
                throw std::runtime_error( "Only one YAML document is allowed" );
            }
            lines.push_back( { text.find_first_not_of( ' ' ), number, value } );
        }
        if ( lines.empty() || lines.front().indent != 0 ) {
            throw std::runtime_error( "Expected a top-level mapping" );
        }
        size_t pos = 0;
        auto result = block( lines, pos, 0 );
        if ( pos != lines.size() || result.type != YamlNode::Type::Map ) {
            throw std::runtime_error( "Invalid top-level mapping or indentation" );
        }
        return result;
    }
}
