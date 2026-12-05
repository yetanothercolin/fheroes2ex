// fheroes2ex: voluntary large-army consolidation, without troop loss or hidden knowledge.
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>

#include "ai_common.h"
#include "ai_planner.h"
#include "army.h"
#include "army_troop.h"
#include "castle.h"
#include "ground.h"
#include "heroes.h"
#include "kingdom.h"
#include "players.h"
#include "scenario_rules.h"
#include "serialize.h"
#include "settings.h"
#include "world.h"

namespace AI
{
    struct PlannerArmyTransferTestAccess
    {
        static void reset()
        {
            Planner::Get()._armyKnowledgeColor.reset();
            Planner::Get()._enemyArmies.clear();
        }
        static void remember( const PlayerColor observer, const Heroes & enemy )
        {
            reset();
            auto & planner = Planner::Get();
            planner._armyKnowledgeColor = observer;
            planner._enemyArmies.emplace( enemy.GetIndex(), EnemyArmy( enemy.GetIndex(), &enemy, enemy.GetArmy().GetStrength(), 1500 ) );
        }
    };
}

namespace
{
    using Rules = fheroes2ex::ScenarioRules;
    void check( const bool value, const char * message ) { if ( !value ) throw std::runtime_error( message ); }
    void setup( const bool enabled = true )
    {
        world.generateBattleOnlyMap( Maps::Ground::GRASS );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) {
            Players::Get( color )->SetControl( CONTROL_AI );
            world.GetKingdom( color ).Init( color );
        }
        std::string error;
        check( Rules::loadYaml( std::string( "version: 1\nai:\n  army_consolidation:\n    enabled: " ) + ( enabled ? "true\n" : "false\n" ), error ), error.c_str() );
        AI::PlannerArmyTransferTestAccess::reset();
    }
    Heroes & hero( const int id, const uint32_t count, const Heroes::Role role = Heroes::Role::FIGHTER, const PlayerColor color = PlayerColor::RED )
    {
        Heroes & result = *world.GetHeroes( id );
        result.SetColor( color );
        result.SetCenter( { id % 5, id % 7 } );
        result.setAIRole( role );
        result.GetArmy().Clean();
        result.GetArmy().GetTroop( 0 )->Set( Monster::BONE_DRAGON, count );
        result.GetBagArtifacts().assign( BagArtifacts::maxCapacity, Artifact::UNKNOWN );
        result.GetSecondarySkills().ToVector().clear();
        RWStreamBuf stats;
        stats << int32_t{ 10 } << int32_t{ 10 } << int32_t{ 3 } << int32_t{ 3 };
        stats >> static_cast<Skill::Primary &>( result );
        world.GetKingdom( color ).AddHero( &result );
        return result;
    }
    uint32_t dragons( const Heroes & hero ) { return hero.GetArmy().GetCountMonsters( Monster::BONE_DRAGON ); }
    std::map<int, uint64_t> counts( const Army & a, const Army & b )
    {
        std::map<int, uint64_t> result;
        for ( const Army * army : { &a, &b } ) {
            for ( size_t i = 0; i < army->Size(); ++i ) {
                const auto * troop = army->GetTroop( i );
                if ( troop->isValid() ) result[troop->GetID()] += troop->GetCount();
            }
        }
        return result;
    }
    void normalAndOversizedArmies()
    {
        setup();
        auto & recipient = hero( Heroes::ZOM, 2, Heroes::Role::CHAMPION );
        auto & donor = hero( Heroes::DARLANA, 2 );
        check( AI::heroArmyTransferValue( donor, recipient ) > 0, "ordinary army reinforcement stays attractive" );
        AI::transferHeroArmy( donor, recipient );
        check( dragons( recipient ) == 3 && dragons( donor ) == 1, "ordinary transfers retain native last-troop behavior" );
        recipient.GetArmy().GetTroop( 0 )->Set( Monster::BONE_DRAGON, 2000 );
        donor.GetArmy().GetTroop( 0 )->Set( Monster::BONE_DRAGON, 300 );
        check( AI::heroArmyTransferValue( donor, recipient ) < 1e-9 && donor.getMeetingValue( recipient ) < 1e-9,
               "an oversized army does not attract another large army just for consolidation" );
        AI::transferHeroArmy( donor, recipient );
        check( dragons( recipient ) == 2000 && dragons( donor ) == 300, "oversized starting armies are kept intact without forced redistribution" );
        setup( false );
        auto & originalRecipient = hero( Heroes::ZOM, 300, Heroes::Role::CHAMPION );
        auto & originalDonor = hero( Heroes::DARLANA, 300 );
        AI::transferHeroArmy( originalDonor, originalRecipient );
        check( dragons( originalRecipient ) > 550 && dragons( originalDonor ) > 0 && dragons( originalDonor ) < 50
               && dragons( originalRecipient ) + dragons( originalDonor ) == 600, "disabled rule preserves original full consolidation" );
    }
    void campaignSizedArmies()
    {
        setup();
        const std::array<int, 8> ids{ Heroes::ZOM, Heroes::DARLANA, Heroes::ZAM, Heroes::RANLOO, Heroes::CHARITY, Heroes::RIALDO, Heroes::ROXANA, Heroes::SANDRO };
        std::array<Heroes *, 8> heroes{};
        for ( size_t i = 0; i < ids.size(); ++i ) {
            heroes[i] = &hero( ids[i], 300, i == 0 ? Heroes::Role::CHAMPION : i == 7 ? Heroes::Role::COURIER : Heroes::Role::FIGHTER );
        }
        check( AI::largeArmyThreshold( *heroes[0] ) < Monster( Monster::BONE_DRAGON ).GetMonsterStrength() * 300,
               "hundreds of Bone Dragons exceed the multiple-month threshold" );
        for ( int round = 0; round < 12; ++round ) {
            for ( size_t i = 1; i < heroes.size(); ++i ) AI::transferHeroArmy( *heroes[i], *heroes[0] );
        }
        uint32_t total = 0, largest = 0, smallest = 3000;
        for ( const auto * current : heroes ) {
            total += dragons( *current );
            largest = std::max( largest, dragons( *current ) );
            smallest = std::min( smallest, dragons( *current ) );
        }
        check( total == 2400 && largest < 600 && smallest > 150, "repeated meetings preserve eight meaningful field armies rather than a 2000-dragon stack" );
        const auto before = dragons( *heroes[0] );
        for ( size_t i = 1; i < heroes.size(); ++i ) AI::transferHeroArmy( *heroes[i], *heroes[0] );
        check( dragons( *heroes[0] ) == before, "splitting donations over repeated meetings cannot bypass the curve" );
        std::cout << "Campaign-scale consolidation: " << largest << " maximum / " << smallest << " minimum Bone Dragons, all " << total << " retained\n";
    }
    void knownThreats()
    {
        setup();
        auto & recipient = hero( Heroes::ZOM, 300, Heroes::Role::CHAMPION );
        auto & donor = hero( Heroes::DARLANA, 300 );
        auto & enemy = hero( Heroes::RANLOO, 300, Heroes::Role::FIGHTER, PlayerColor::BLUE );
        const double limited = AI::heroArmyTransferValue( donor, recipient );
        AI::transferHeroArmy( donor, recipient );
        const auto normalCount = dragons( recipient );
        recipient.GetArmy().GetTroop( 0 )->SetCount( 300 ); donor.GetArmy().GetTroop( 0 )->SetCount( 300 );
        check( std::abs( AI::heroArmyTransferValue( donor, recipient ) - limited ) < 1e-9, "unseen enemy heroes do not affect consolidation" );
        AI::PlannerArmyTransferTestAccess::remember( PlayerColor::RED, enemy );
        check( AI::heroArmyTransferValue( donor, recipient ) > limited, "a known challenging enemy relaxes the curve" );
        AI::transferHeroArmy( donor, recipient );
        check( dragons( recipient ) > normalCount + 100 && dragons( recipient ) + dragons( donor ) == 600,
               "known threat permits substantial additional pooling without changing troop totals" );
        recipient.GetArmy().GetTroop( 0 )->SetCount( 300 ); donor.GetArmy().GetTroop( 0 )->SetCount( 300 );
        enemy.GetArmy().GetTroop( 0 )->SetCount( 1 );
        AI::PlannerArmyTransferTestAccess::remember( PlayerColor::RED, enemy );
        check( std::abs( AI::heroArmyTransferValue( donor, recipient ) - limited ) < 1e-9, "a trivial known enemy does not excuse consolidation" );
        enemy.GetArmy().GetTroop( 0 )->SetCount( 300 );
        AI::PlannerArmyTransferTestAccess::remember( PlayerColor::BLUE, enemy );
        check( std::abs( AI::heroArmyTransferValue( donor, recipient ) - limited ) < 1e-9, "another kingdom's threat cache is not shared implicitly" );
    }
    void smallCouriers()
    {
        setup();
        auto & recipient = hero( Heroes::ZOM, 300, Heroes::Role::CHAMPION );
        hero( Heroes::DARLANA, 300 ); // A second substantial field army.
        auto & courier = hero( Heroes::CHARITY, 2, Heroes::Role::COURIER );
        AI::transferHeroArmy( courier, recipient );
        check( dragons( recipient ) >= 300 && dragons( courier ) <= 2 && dragons( recipient ) + dragons( courier ) == 302,
               "small shipments never redistribute an oversized recipient's existing troops to the courier" );
    }
    void conservationAndCastleDefense()
    {
        setup();
        auto & recipient = hero( Heroes::ZOM, 300, Heroes::Role::CHAMPION );
        auto & donor = hero( Heroes::DARLANA, 300 );
        recipient.GetArmy().GetTroop( 1 )->Set( Monster::POWER_LICH, 120 );
        donor.GetArmy().GetTroop( 1 )->Set( Monster::VAMPIRE_LORD, 120 );
        donor.GetArmy().GetTroop( 2 )->Set( Monster::POWER_LICH, 50 );
        const auto before = counts( recipient.GetArmy(), donor.GetArmy() );
        AI::transferHeroArmy( donor, recipient );
        check( counts( recipient.GetArmy(), donor.GetArmy() ) == before && donor.GetArmy().isValid(), "mixed stack transfers conserve every creature and keep the donor usable" );
        Castle castle( 1, 1, Race::NECR );
        castle.SetColor( PlayerColor::RED );
        castle.GetArmy().Clean();
        donor.GetArmy().GetTroop( 1 )->Set( Monster::ZOMBIE, 100 );
        const auto retained = counts( donor.GetArmy(), castle.GetArmy() );
        const auto donorDragons = dragons( donor );
        AI::transferSlowestTroopsToGarrison( &donor, &castle );
        check( counts( donor.GetArmy(), castle.GetArmy() ) == retained && dragons( donor ) == donorDragons && !castle.GetArmy().isValid(),
               "large field armies are not parked in garrisons as a movement-bonus bypass" );
        castle.GetArmy().GetTroop( 0 )->Set( Monster::BONE_DRAGON, 300 );
        const auto total = dragons( recipient ) + 300;
        check( recipient.GetArmy().ArrangeForCastleDefense( castle.GetArmy() ) && dragons( recipient ) == total,
               "actual castle defense still gathers the full garrison" );
    }
    void garrisonMovementGain()
    {
        setup( false );
        auto & commander = hero( Heroes::ZOM, 1 );
        commander.GetArmy().GetTroop( 0 )->Set( Monster::ZOMBIE, 10 );
        commander.GetArmy().GetTroop( 1 )->Set( Monster::ARCHER, 10 );
        Castle castle( 1, 1, Race::NECR );
        castle.SetColor( PlayerColor::RED );
        castle.GetArmy().Clean();
        const std::string fixture = "version: 1\nunits:\n  zombie:\n    speed: 2\n  archer:\n    speed: 4\n"
                                    "movement:\n  percent: 150\n  by_army_speed:\n    very_slow: 1200\n";
        std::string error;
        check( Rules::loadYaml( fixture, error ), error.c_str() );
        check( !AI::transferSlowestTroopsToGarrison( &commander, &castle ) && !castle.GetArmy().isValid(),
               "the AI keeps slower troops when the tiers grant the same movement" );
        check( Rules::loadYaml( fixture + "    average: 1300\n", error ), error.c_str() );
        check( !AI::transferSlowestTroopsToGarrison( &commander, &castle, 151 ) && !castle.GetArmy().isValid(),
               "the AI rejects a transfer when the actual movement gain falls short" );
        check( AI::transferSlowestTroopsToGarrison( &commander, &castle, 150 ) && commander.GetMaxMovePoints( false ) == 1950
                   && castle.GetArmy().GetCountMonsters( Monster::ZOMBIE ) == 10,
               "the AI applies a sufficient movement increase including the ruleset multiplier" );
    }
    void presetBoundaries()
    {
        std::string error;
        Rules::reset();
        check( !Rules::get().armyConsolidation().enabled, "Original leaves the safeguard disabled" );
        for ( const std::string preset : { "exRebalance", "exCasters", "exUnlimited" } ) {
            check( Rules::loadFile( FHEROES2EX_SOURCE_DIR "/rulesets/" + preset + ".yaml", error ), error.c_str() );
            check( Rules::get().armyConsolidation().enabled && Rules::get().armyConsolidation().thresholdWeeks == 12, "extension tiers inherit the consolidation policy" );
            const auto snapshot = Rules::get().yaml();
            Rules::reset();
            check( Rules::loadYaml( snapshot, error ) && Rules::get().armyConsolidation().enabled, "the policy survives embedded save snapshots" );
        }
        check( !Rules::loadYaml( "version: 1\nai:\n  army_consolidation:\n    decay_percent: 0\n", error ), "zero exponential scale is rejected" );
        Rules::reset();
    }
}

int main()
{
    try {
        Settings::Get().SetProgramPath( FHEROES2EX_SOURCE_DIR "/fheroes2ex" );
        normalAndOversizedArmies(); campaignSizedArmies(); knownThreats(); smallCouriers(); conservationAndCastleDefense(); garrisonMovementGain(); presetBoundaries();
        std::cout << "AI consolidation thresholds, stable transfers, known threats and troop conservation passed\n";
        return 0;
    }
    catch ( const std::exception & error ) { std::cerr << error.what() << '\n'; return 1; }
}
