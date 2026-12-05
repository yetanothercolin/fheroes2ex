// fheroes2ex: reserve upgradeable stock except for imminent castle defense. GPL-2.0-or-later.
#include <iostream>
#include <stdexcept>
#include <string>

#include "ai_planner.h"
#include "army_troop.h"
#include "castle.h"
#include "color.h"
#include "heroes.h"
#include "kingdom.h"
#include "map_format_info.h"
#include "monster.h"
#include "players.h"
#include "race.h"
#include "scenario_rules.h"
#include "settings.h"
#include "world.h"

namespace AI
{
    // Exercise the actual purchasing path with the threat state produced by strategic planning.
    struct PlannerRecruitmentTestAccess
    {
        static void reset()
        {
            auto & planner = Planner::Get();
            planner._enemyArmies.clear();
            planner._imminentCastleThreats.clear();
        }
        static void threat( const Castle & castle, const Heroes & hero, const bool imminent )
        {
            reset();
            auto & planner = Planner::Get();
            planner._enemyArmies.emplace( hero.GetIndex(), EnemyArmy( hero.GetIndex(), &hero, hero.GetArmy().GetStrength(), hero.GetMaxMovePoints() ) );
            if ( imminent ) {
                planner._imminentCastleThreats[castle.GetIndex()].insert( hero.GetIndex() );
            }
        }
        static void recruit( Castle & castle )
        {
            Planner::Get().reinforceCastle( castle );
        }
    };
}
namespace
{
    void check( const bool value, const std::string & message )
    {
        if ( !value ) {
            throw std::runtime_error( message );
        }
    }
    void rules( const std::string & yaml = "version: 1\n" )
    {
        std::string error;
        check( fheroes2ex::ScenarioRules::loadYaml( yaml, error ), error );
    }
    struct Family
    {
        int race, unit;
        uint32_t dwelling;
        const char * name;
    };
    const Family families[] = { { Race::WZRD, Monster::GIANT, DWELLING_MONSTER6, "Giant" },
                                { Race::KNGT, Monster::PALADIN, DWELLING_MONSTER6, "Paladin" },
                                { Race::BARB, Monster::OGRE, DWELLING_MONSTER4, "Ogre" },
                                { Race::NECR, Monster::ZOMBIE, DWELLING_MONSTER2, "Zombie" } };
    void stockPolicies()
    {
        for ( const auto & family : families ) {
            Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
            for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) {
                Players::Get( color )->SetControl( CONTROL_AI );
            }
            world.generateUninitializedMap( 20 );
            rules();
            AI::PlannerRecruitmentTestAccess::reset();
            auto * enemy = world.GetHeroes( Heroes::CRAGHACK );
            check( enemy->Recruit( PlayerColor::RED, { 10, 10 } ), "Recruit threatening enemy hero" );
            enemy->GetArmy().Clean();
            enemy->GetArmy().GetTroop( 0 )->Set( Monster::PEASANT, 1 );
            Castle castle( 2, 2, family.race );
            auto & kingdom = world.GetKingdom( PlayerColor::BLUE );
            const auto setup = [&]( const bool upgraded, const bool lowerTier = false ) {
                Maps::Map_Format::CastleMetadata data;
                data.customBuildings = true;
                data.builtBuildings = { family.dwelling };
                if ( upgraded ) {
                    data.builtBuildings.push_back( Monster( family.unit ).GetUpgrade().GetDwelling() );
                }
                if ( lowerTier ) {
                    data.builtBuildings.push_back( DWELLING_MONSTER1 );
                }
                castle.SetColor( PlayerColor::BLUE );
                castle.loadFromResurrectionMap( data );
                castle.GetArmy().Clean();
                kingdom.OddFundsResource( kingdom.GetFunds() );
                kingdom.AddFundsResource( Funds( 100, 100, 100, 100, 100, 100, 100000 ) );
            };
            setup( false );
            const uint32_t reserve = castle.getMonstersInDwelling( family.dwelling );
            check( Monster( family.unit ).isAIRecruitmentDeferred() && !Monster( family.unit ).GetUpgrade().isAIRecruitmentDeferred(),
                   "Defer base form only: " + std::string( family.name ) );
            check( castle.getArmyRecruitmentValue() < 0.01 && castle.getAvailableArmy( kingdom.GetFunds() ).GetStrength() > 0,
                   "Planning excludes deferred purchases while preserving available stock" );
            const auto funds = kingdom.GetFunds();
            AI::PlannerRecruitmentTestAccess::recruit( castle );
            check( castle.getMonstersInDwelling( family.dwelling ) == reserve,
                   "Safe stock " + std::string( family.name ) + " = " + std::to_string( castle.getMonstersInDwelling( family.dwelling ) ) );
            check( !castle.GetArmy().isValid(), "Safe garrison " + std::string( family.name ) );
            check( kingdom.GetFunds() == funds, "Safe spending " + std::string( family.name ) );
            AI::PlannerRecruitmentTestAccess::threat( castle, *enemy, false );
            AI::PlannerRecruitmentTestAccess::recruit( castle );
            check( castle.getMonstersInDwelling( family.dwelling ) == reserve, "Distant threats do not unlock deferred purchases" );
            AI::PlannerRecruitmentTestAccess::threat( castle, *enemy, true );
            castle.GetArmy().GetTroop( 0 )->Set( Monster::PEASANT, 1000 );
            AI::PlannerRecruitmentTestAccess::recruit( castle );
            check( castle.getMonstersInDwelling( family.dwelling ) == reserve, "An adequate garrison does not buy emergency troops" );
            enemy->GetArmy().GetTroop( 0 )->Set( Monster::BLACK_DRAGON, 1000 );
            AI::PlannerRecruitmentTestAccess::recruit( castle );
            check( castle.getMonstersInDwelling( family.dwelling ) == 0 && castle.GetArmy().HasMonster( family.unit ),
                   "Imminent stronger enemy permits emergency recruitment" );
            enemy->GetArmy().GetTroop( 0 )->Set( Monster::PEASANT, 1 );
            setup( false, true );
            AI::PlannerRecruitmentTestAccess::threat( castle, *enemy, true );
            AI::PlannerRecruitmentTestAccess::recruit( castle );
            check( castle.getMonstersInDwelling( DWELLING_MONSTER1 ) == 0 && castle.getMonstersInDwelling( family.dwelling ) == reserve,
                   "Ordinary troops are bought first and can avert emergency purchases" );
            setup( true );
            AI::PlannerRecruitmentTestAccess::reset();
            castle.GetArmy().GetTroop( 0 )->Set( family.unit, 1 );
            AI::PlannerRecruitmentTestAccess::recruit( castle );
            check( castle.getMonstersInDwelling( family.dwelling ) == 0 && castle.GetArmy().HasMonster( Monster( family.unit ).GetUpgrade() )
                       && !castle.GetArmy().HasMonster( family.unit ),
                   "Upgrades and upgraded recruits remain available normally" );
            setup( true );
            kingdom.OddFundsResource( kingdom.GetFunds() );
            kingdom.AddFundsResource( Funds( Monster( family.unit ).GetCost() ) );
            AI::PlannerRecruitmentTestAccess::recruit( castle );
            check( castle.getMonstersInDwelling( family.dwelling ) == reserve, "Cannot fall back to base form merely because upgrade is unaffordable" );
            enemy->GetArmy().GetTroop( 0 )->Set( Monster::BLACK_DRAGON, 1000 );
            AI::PlannerRecruitmentTestAccess::threat( castle, *enemy, true );
            AI::PlannerRecruitmentTestAccess::recruit( castle );
            check( castle.getMonstersInDwelling( family.dwelling ) == reserve - 1 && castle.GetArmy().HasMonster( family.unit ),
                   "Emergency defense can fall back to affordable base form" );
            setup( false );
            Players::Get( PlayerColor::BLUE )->SetControl( CONTROL_HUMAN );
            check( castle.RecruitMonster( Troop( family.unit, 1 ), false ) && castle.getMonstersInDwelling( family.dwelling ) == reserve - 1,
                   "Human recruitment is unrestricted" );
            Players::Get( PlayerColor::BLUE )->SetControl( CONTROL_AI );
            setup( false );
            enemy->GetArmy().GetTroop( 0 )->Set( Monster::PEASANT, 1 );
            auto * guest = world.GetHeroes( Heroes::SIRGALLANTH );
            check( guest->Recruit( PlayerColor::BLUE, { 2, 2 } ), "Recruit visiting defender" );
            guest->GetArmy().Clean();
            guest->GetArmy().GetTroop( 0 )->Set( Monster::PEASANT, 1000 );
            AI::PlannerRecruitmentTestAccess::threat( castle, *enemy, true );
            AI::PlannerRecruitmentTestAccess::recruit( castle );
            check( castle.getMonstersInDwelling( family.dwelling ) == reserve, "A visiting hero can cover the defense without deferred purchases" );
        }
        AI::PlannerRecruitmentTestAccess::reset();
    }
    void balancedRecruitment()
    {
        for ( const std::string preset : { "exRebalance", "exCasters", "exUnlimited" } ) {
            for ( const auto & family : families ) {
                world.generateUninitializedMap( 20 );
                Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
                for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) Players::Get( color )->SetControl( CONTROL_AI );
                std::string error;
                check( fheroes2ex::ScenarioRules::loadFile( FHEROES2EX_SOURCE_DIR "/rulesets/" + preset + ".yaml", error ), error );
                check( fheroes2ex::ScenarioRules::get().upgradeCostDifferenceOnly() && !Monster( family.unit ).isAIRecruitmentDeferred(),
                       preset + " enables difference-only upgrades and normal " + family.name + " recruitment" );
                AI::PlannerRecruitmentTestAccess::reset();
                Castle castle( 2, 2, family.race );
                Maps::Map_Format::CastleMetadata data;
                data.customBuildings = true;
                data.builtBuildings = { family.dwelling };
                castle.SetColor( PlayerColor::BLUE );
                castle.loadFromResurrectionMap( data );
                castle.GetArmy().Clean();
                auto & kingdom = world.GetKingdom( PlayerColor::BLUE );
                kingdom.OddFundsResource( kingdom.GetFunds() );
                kingdom.AddFundsResource( Funds( 100, 100, 100, 100, 100, 100, 100000 ) );
                const auto stock = castle.getMonstersInDwelling( family.dwelling );
                check( stock > 0 && castle.getArmyRecruitmentValue() > 0, "AI planning values previously deferred stock without an imminent threat" );
                AI::PlannerRecruitmentTestAccess::recruit( castle );
                check( castle.getMonstersInDwelling( family.dwelling ) == 0 && castle.GetArmy().GetCountMonsters( family.unit ) == stock,
                       "Actual AI purchasing recruits " + std::string( family.name ) + " without waiting for its upgrade or an emergency" );
            }
        }
        AI::PlannerRecruitmentTestAccess::reset();
        fheroes2ex::ScenarioRules::reset();
    }

    void modularOverrides()
    {
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) {
            Players::Get( color )->SetControl( CONTROL_AI );
        }
        world.generateUninitializedMap( 20 );
        rules( "version: 1\nunits:\n  giant:\n    ai_defense_only_recruitment: false\n  peasant:\n    ai_defense_only_recruitment: true\n" );
        check( !Monster( Monster::GIANT ).isAIRecruitmentDeferred() && Monster( Monster::PEASANT ).isAIRecruitmentDeferred(),
               "Policy can be removed or assigned to arbitrary units" );
        Castle castle( 2, 2, Race::KNGT );
        Maps::Map_Format::CastleMetadata data;
        data.customBuildings = true;
        data.builtBuildings = { DWELLING_MONSTER1 };
        castle.loadFromResurrectionMap( data );
        castle.SetColor( PlayerColor::BLUE );
        castle.GetArmy().Clean();
        world.GetKingdom( PlayerColor::BLUE ).AddFundsResource( Funds( 0, 0, 0, 0, 0, 0, 100000 ) );
        const auto reserve = castle.getMonstersInDwelling( DWELLING_MONSTER1 );
        AI::PlannerRecruitmentTestAccess::recruit( castle );
        check( castle.getMonstersInDwelling( DWELLING_MONSTER1 ) == reserve, "Purchasing follows policy data rather than hard-coded unit IDs" );
        auto before = fheroes2ex::ScenarioRules::get().yaml();
        std::string error;
        check( !fheroes2ex::ScenarioRules::loadYaml( "version: 1\nunits:\n  peasant:\n    ai_defense_only_recruitment: sometimes\n", error )
                   && fheroes2ex::ScenarioRules::get().yaml() == before,
               "Invalid policies reject transactionally" );
        fheroes2ex::ScenarioRules::reset();
    }
}
int main()
{
    try {
        Settings::Get().SetProgramPath( FHEROES2EX_SOURCE_DIR "/fheroes2ex" );
        stockPolicies();
        balancedRecruitment();
        modularOverrides();
        std::cout << "AI recruitment reservation and emergency defense passed\n";
        return 0;
    }
    catch ( const std::exception & error ) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
