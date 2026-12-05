// fheroes2ex: reusable rulesets and scenario selection. GPL-2.0-or-later.
#include "ruleset_catalog.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <map>
#include <system_error>

#include "scenario_rules.h"
#include "settings.h"
#include "translations.h"

namespace
{
    std::string lower( std::string value )
    {
        std::transform( value.begin(), value.end(), value.begin(), []( const unsigned char c ) { return static_cast<char>( std::tolower( c ) ); } );
        return value;
    }

    bool hasScenarioRules( const std::string & mapPath )
    {
        if ( mapPath.empty() ) {
            return false;
        }
        auto path = std::filesystem::u8path( mapPath );
        std::error_code error;
        path.replace_extension( ".yaml" );
        if ( std::filesystem::exists( path, error ) ) {
            return true;
        }
        path.replace_extension( ".yml" );
        return std::filesystem::exists( path, error );
    }
}

namespace fheroes2ex
{
    std::vector<RulesetChoice> discoverRulesets( const std::vector<std::string> & directories )
    {
        std::map<std::string, RulesetChoice> files;
        for ( const auto & directory : directories ) {
            std::error_code error;
            const auto path = std::filesystem::u8path( directory );
            for ( std::filesystem::directory_iterator it( path, std::filesystem::directory_options::skip_permission_denied, error ), end;
                  !error && it != end; it.increment( error ) ) {
                std::error_code fileError;
                if ( !it->is_regular_file( fileError ) || fileError ) {
                    continue;
                }
                const auto extension = lower( it->path().extension().u8string() );
                if ( extension != ".yml" && extension != ".yaml" ) {
                    continue;
                }
                const std::string id = it->path().filename().u8string();
                std::string name = it->path().stem().u8string();
                std::replace( name.begin(), name.end(), '-', ' ' );
                std::replace( name.begin(), name.end(), '_', ' ' );
                const bool mixedCase = std::any_of( name.begin(), name.end(), []( const unsigned char c ) { return c >= 'A' && c <= 'Z'; } );
                if ( !mixedCase && !name.empty() && static_cast<unsigned char>( name.front() ) < 128 ) {
                    name.front() = static_cast<char>( std::toupper( static_cast<unsigned char>( name.front() ) ) );
                }
                files[lower( id )] = { id, std::move( name ), it->path().u8string() };
            }
        }
        std::map<std::string, size_t> nameCounts{ { lower( _( "Original rules" ) ), 1 }, { lower( _( "Scenario rules" ) ), 1 } };
        for ( const auto & [id, choice] : files ) {
            ++nameCounts[lower( choice.name )];
        }
        std::vector<RulesetChoice> result;
        for ( auto & [id, choice] : files ) {
            if ( nameCounts[lower( choice.name )] > 1 ) {
                choice.name += " (" + choice.id + ')';
            }
            result.push_back( std::move( choice ) );
        }
        std::sort( result.begin(), result.end(), []( const auto & a, const auto & b ) { return lower( a.name ) < lower( b.name ); } );
        result.insert( result.begin(), { "original", _( "Original rules" ), {} } );
        return result;
    }

    std::vector<RulesetChoice> discoverRulesets()
    {
        std::vector<std::string> directories;
        for ( const auto & root : Settings::GetRootDirs() ) {
            directories.push_back( ( std::filesystem::u8path( root ) / "rulesets" ).u8string() );
        }
        return discoverRulesets( directories );
    }

    std::vector<RulesetChoice> scenarioRulesets( const std::string & mapPath, const std::vector<RulesetChoice> & catalog )
    {
        auto result = catalog;
        if ( hasScenarioRules( mapPath ) ) {
            result.insert( result.begin(), { "scenario", _( "Scenario rules" ), {} } );
        }
        return result;
    }

    std::string prescribedRuleset( const std::string & mapPath, const std::string & defaultId, const std::vector<RulesetChoice> & catalog )
    {
        if ( hasScenarioRules( mapPath ) ) {
            return "scenario";
        }
        const auto it = std::find_if( catalog.begin(), catalog.end(), [&]( const auto & choice ) { return choice.id == defaultId; } );
        return it == catalog.end() ? "original" : it->id;
    }

    bool loadGameRules( const std::string & mapPath, std::string & error )
    {
        const auto & settings = Settings::Get();
        if ( settings.getScenarioRulesetMap() == mapPath && settings.getScenarioRuleset() == "saved" ) {
            return ScenarioRules::loadYaml( settings.getScenarioRulesSnapshot(), error );
        }
        const auto catalog = discoverRulesets();
        const std::string id = settings.getScenarioRulesetMap() == mapPath ? settings.getScenarioRuleset()
                                                                         : prescribedRuleset( mapPath, settings.getDefaultRuleset(), catalog );
        if ( id == "scenario" ) {
            // Explicit selection must not silently fall back if the file disappeared.
            if ( !hasScenarioRules( mapPath ) ) {
                error = "The selected scenario rules file no longer exists: " + mapPath;
                return false;
            }
            return ScenarioRules::loadForMap( mapPath, error );
        }
        return loadRuleset( id, error );
    }

    bool loadRuleset( const std::string & id, std::string & error )
    {
        const auto catalog = discoverRulesets();
        if ( id == "original" ) {
            ScenarioRules::reset();
            error.clear();
            return true;
        }
        const auto it = std::find_if( catalog.begin(), catalog.end(), [&]( const auto & choice ) { return choice.id == id; } );
        if ( it == catalog.end() ) {
            error = "The selected ruleset is no longer available: " + id;
            return false;
        }
        return ScenarioRules::loadFile( it->path, error );
    }
}
