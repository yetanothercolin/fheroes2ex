// fheroes2ex: Solmyr's Lamp and unique creature casting. GPL-2.0-or-later.
#include <algorithm>
#include <iostream>
#include <stdexcept>

#include "ai_battle.h"
#include "artifact.h"
#include "battle_arena.h"
#include "battle_army.h"
#include "battle_command.h"
#include "battle_spell_test_access.h"
#include "battle_troop.h"
#include "ground.h"
#include "heroes.h"
#include "monster_info.h"
#include "players.h"
#include "race.h"
#include "rand.h"
#include "scenario_rules.h"
#include "settings.h"
#include "speed.h"
#include "spell.h"
#include "spell_info.h"
#include "world.h"

namespace
{
    void check( const bool value, const char * message )
    {
        if ( !value ) throw std::runtime_error( message );
    }

    struct Fixture
    {
        Heroes hero{ Heroes::SIRGALLANTH, Race::KNGT }, enemy{ Heroes::LORDKILBURN, Race::KNGT };
        Rand::PCG32 random{ 19 };
        Fixture()
        {
            world.generateBattleOnlyMap( Maps::Ground::GRASS );
            Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
            for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) Players::Get( color )->SetControl( CONTROL_AI );
            std::string error;
            check( fheroes2ex::ScenarioRules::loadYaml( "version: 1\nartifacts:\n  extended_combinations: true\n", error ), "enable combination artifacts" );
            hero.SetColor( PlayerColor::BLUE ); enemy.SetColor( PlayerColor::RED );
            hero.GetArmy().Reset(); enemy.GetArmy().Reset();
            hero.GetArmy().GetTroop( 0 )->Set( Monster::PEASANT, 100000 );
            for ( size_t i = 0; i < 5; ++i ) enemy.GetArmy().GetTroop( i )->Set( Monster::PEASANT, 100000 );
            hero.GetBagArtifacts().PushArtifact( Artifact::SOLMYRS_LAMP );
            hero.SpellBookActivate(); hero.SetSpellPoints( 100 );
        }
    };

    void castsAndDeparture()
    {
        Fixture fixture;
        Battle::Arena arena( fixture.hero.GetArmy(), fixture.enemy.GetArmy(), 0, false, fixture.random );
        auto & ally = *arena.getAttackingForce().at( 0 );
        auto & target = *arena.getDefendingForce().at( 0 );
        Battle::SpellTestAccess::beginTurn( arena, ally );
        check( Spell( Spell::SUMMONGENIE ).spellPoints() == 30 && Spell( Spell::SUMMONGENIE ).spellPoints( &fixture.hero ) == 15,
               "unique summon costs 30 MP, halved by Lamp" );
        Battle::Command summon( Battle::Command::SPELLCAST, Spell::SUMMONGENIE, -1 );
        arena.ApplyAction( summon );
        auto * solmyr = arena.getAttackingForce().back();
        check( solmyr->isSolmyr() && solmyr->GetCount() == 1 && solmyr->GetHitPoints() == 300 && fixture.hero.GetSpellPoints() == 85,
               "hero casts the summon and pays only once" );
        check( solmyr->getSolmyrPower() == 30 && solmyr->GetSpeed() == Speed::VERYFAST,
               "Solmyr has a minimum of 30 Power and is Very Fast" );
        const auto & stats = fheroes2::getMonsterData( Monster::SOLMYR );
        check( stats.battleStats.attack == 15 && stats.battleStats.defense == 15 && stats.battleStats.damageMin == 20 && stats.battleStats.damageMax == 30,
               "Solmyr uses specified stats and ordinary Genie melee damage" );
        check( !Monster( Monster::SOLMYR ).isRandomPoolEligible(), "unique summon is never a wandering monster" );
        for ( const int id : { Spell::FIREBALL, Spell::COLDRING, Spell::CHAINLIGHTNING, Spell::METEORSHOWER, Spell::IMPLOSION, Spell::ELEMENTALSTORM,
                              Spell::ARMAGEDDON, Spell::BLIND, Spell::SLOW } ) {
            check( solmyr->GetMagicResist( id, &fixture.enemy ) == 100, "elemental immunity and Unstoppable protect Solmyr" );
        }
        check( solmyr->GetMagicResist( Spell::PARALYZE, &fixture.enemy ) == 0, "Unstoppable does not become full mind immunity" );
        check( !arena.summonCreatures( Spell::SUMMONGENIE, fixture.hero ), "second summon is blocked while he lives" );
        check( arena.summonCreatures( Spell::SUMMONEELEMENT, fixture.hero ), "Solmyr coexists with ordinary elemental summons" );

        check( solmyr->getSolmyrSpell() == Spell::LIGHTNINGBOLT, "Solmyr opens with Lightning Bolt" );
        check( arena.getSolmyrSpellTargets( *solmyr, ally.GetHeadIndex() ).empty(), "Lightning Bolt targets enemies" );
        target.SetModes( Battle::SP_ANTIMAGIC );
        check( arena.getSolmyrSpellTargets( *solmyr, target.GetHeadIndex() ).empty(), "Lightning Bolt targeting respects Anti-Magic" );
        target.ResetModes( Battle::SP_ANTIMAGIC );
        const uint32_t expectedDamage = Spell( Spell::CHAINLIGHTNING ).Damage() * solmyr->getSolmyrPower() * 2;
        const uint32_t hp = target.GetHitPoints();
        Battle::Command first( Battle::Command::SOLMYR_SPELLCAST, solmyr->GetUID(), target.GetHeadIndex() );
        arena.ApplyAction( first );
        check( hp - target.GetHitPoints() == expectedDamage && solmyr->getSpellcastsUsed() == 1 && !solmyr->canSolmyrCast(),
               "Lightning Bolt deals Chain Lightning damage with the Lamp bonus and consumes Solmyr's action" );
        solmyr->ResetModes( Battle::TR_MOVED );
        check( !solmyr->canSolmyrCast(), "morale cannot grant a second spell in one round" );
        solmyr->NewTurn();
        check( solmyr->getSolmyrSpell() == Spell::LIGHTNINGBOLT && solmyr->canSolmyrCast(), "next round exposes the second Lightning Bolt" );
        solmyr->PostAttackAction( target );
        check( solmyr->getSpellcastsUsed() == 1 && solmyr->getSolmyrSpell() == Spell::LIGHTNINGBOLT, "melee does not advance the spell sequence" );
        solmyr->NewTurn();
        const uint32_t afterFirstBolt = target.GetHitPoints();
        Battle::Command second( Battle::Command::SOLMYR_SPELLCAST, solmyr->GetUID(), target.GetHeadIndex() );
        arena.ApplyAction( second );
        check( afterFirstBolt - target.GetHitPoints() == expectedDamage, "the second bolt deals the same damage as the first" );
        solmyr->NewTurn();
        check( arena.getSolmyrSpellTargets( *solmyr, ally.GetHeadIndex() ).empty(), "final Chain Lightning cannot start on an ally" );
        const auto chain = arena.getSolmyrSpellTargets( *solmyr, target.GetHeadIndex() );
        check( chain.size() == 4 && solmyr->getSolmyrSpell() == Spell::CHAINLIGHTNING, "third spell chains through four enemies" );
        uint32_t before[4]{};
        for ( size_t i = 0; i < chain.size(); ++i ) {
            check( chain[i].defender->GetArmyColor() == PlayerColor::RED && chain[i].damage == 0, "final chain has no allied targets or damage falloff" );
            before[i] = chain[i].defender->GetHitPoints();
        }
        const auto allyHP = ally.GetHitPoints();
        const auto lastCell = solmyr->GetHeadIndex();
        Battle::Command third( Battle::Command::SOLMYR_SPELLCAST, solmyr->GetUID(), target.GetHeadIndex() );
        arena.ApplyAction( third );
        for ( size_t i = 0; i < chain.size(); ++i ) {
            check( before[i] - chain[i].defender->GetHitPoints() == expectedDamage, "every final-chain target takes full damage" );
        }
        check( ally.GetHitPoints() == allyHP && !solmyr->isValid() && !arena.GetTroopBoard( lastCell ) && arena.getGraveyardUnits( lastCell ).empty(),
               "final spell leaves allies intact and removes Solmyr without a corpse" );
        check( !arena.summonCreatures( Spell::SUMMONGENIE, fixture.hero ), "departure never resets once-per-battle restriction" );
        check( fixture.hero.GetSpellPoints() == 85, "all three creature spells cost no additional hero mana" );
        arena.getAttackingForce().syncOriginalArmy();
        check( !fixture.hero.GetArmy().HasMonster( Monster::SOLMYR ), "Solmyr cannot persist after battle" );
    }

    void deathAndAI()
    {
        Fixture fixture;
        for ( int i = 0; i < 40; ++i ) {
            fixture.hero.IncreasePrimarySkill( Skill::Primary::POWER );
        }
        Battle::Arena arena( fixture.hero.GetArmy(), fixture.enemy.GetArmy(), 0, false, fixture.random );
        auto * solmyr = arena.summonCreatures( Spell::SUMMONGENIE, fixture.hero );
        check( solmyr, "summon for AI fixture" );
        check( solmyr->getSolmyrPower() == 20U + fixture.hero.GetPower() / 2U && solmyr->getSolmyrPower() > 30, "higher summoner power scales Solmyr above the minimum" );
        Battle::SpellTestAccess::beginTurn( arena, *solmyr );
        fixture.hero.SetModes( Heroes::SPELLCASTED );
        Battle::Actions actions;
        AI::BattlePlanner::Get().battleBegins();
        AI::BattlePlanner::Get().BattleTurn( arena, *solmyr, actions );
        check( std::any_of( actions.begin(), actions.end(), []( const auto & command ) { return command.GetType() == Battle::CommandType::SOLMYR_SPELLCAST; } ),
               "AI uses Solmyr's primary spell" );
        const auto cell = solmyr->GetHeadIndex();
        uint32_t killed = 0;
        solmyr->ApplyDamage( *arena.getDefendingForce().at( 0 ), 300, killed, nullptr );
        solmyr->PostKilledAction();
        check( !solmyr->isValid() && arena.getGraveyardUnits( cell ).empty() && !arena.GetTroopBoard( cell ), "slain Solmyr leaves no corpse" );
        check( !arena.summonCreatures( Spell::SUMMONGENIE, fixture.hero ), "death never permits a second summon" );
    }
}

int main()
{
    try { castsAndDeparture(); deathAndAI(); std::cout << "Solmyr summon, damage, actions and lifecycle passed\n"; return 0; }
    catch ( const std::exception & error ) { std::cerr << error.what() << '\n'; return 1; }
}
