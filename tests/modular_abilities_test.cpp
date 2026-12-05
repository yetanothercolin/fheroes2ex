// fheroes2ex: creature-independent traits, arbitrary combat procs and Returning. GPL-2.0-or-later.
#include <algorithm>
#include <iostream>
#include <cmath>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>

#include "army.h"
#include "artifact.h"
#include "battle.h"
#include "battle_arena.h"
#include "battle_spell_test_access.h"
#include "battle_army.h"
#include "battle_board.h"
#include "battle_command.h"
#include "battle_troop.h"
#include "monster_info.h"
#include "heroes.h"
#include "race.h"
#include "players.h"
#include "rand.h"
#include "rules_yaml.h"
#include "scenario_rules.h"
#include "serialize.h"
#include "settings.h"
#include "spell.h"
#include "world.h"

namespace
{
    using Rules = fheroes2ex::ScenarioRules;
    void check( const bool ok, const std::string & message ) { if ( !ok ) throw std::runtime_error( message ); }
    void setup( const std::string & yaml )
    {
        world.generateBattleOnlyMap( Maps::Ground::GRASS );
        std::string error; check( Rules::loadYaml( yaml, error ), error );
    }
    const std::string fixture = "version: 1\nunits:\n  orc:\n    attack: 1\n    defense: 1\n    hit_points: 1000\n"
                                "  peasant:\n    attack: 1\n    defense: 1\n    damage_min: 1\n    damage_max: 1\n    hit_points: 1000\n";

    struct Duel
    {
        Army attackers, defenders;
        Rand::PCG32 random{ 17 };
        Battle::Arena * arena{ nullptr };
        Battle::Unit * attacker{ nullptr }, * defender{ nullptr };
        Duel( const int id, const uint32_t count, const int enemy = Monster::ORC, const uint32_t enemyCount = 100, const int ally = Monster::UNKNOWN, const uint32_t allyCount = 10, const int extraEnemy = Monster::UNKNOWN, const uint32_t extraEnemyCount = 1 )
        {
            attackers.SetColor( PlayerColor::BLUE ); defenders.SetColor( PlayerColor::RED );
            attackers.GetTroop( 0 )->Set( id, count ); defenders.GetTroop( 0 )->Set( enemy, enemyCount );
            if ( ally != Monster::UNKNOWN ) attackers.GetTroop( 1 )->Set( ally, allyCount );
            if ( extraEnemy != Monster::UNKNOWN ) defenders.GetTroop( 1 )->Set( extraEnemy, extraEnemyCount );
            arena = new Battle::Arena( attackers, defenders, 0, false, random );
            attacker = arena->getAttackingForce().at( 0 ); defender = arena->getDefendingForce().at( 0 );
            attacker->SetPosition( 46 ); defender->SetPosition( 47 );
            defender->SetModes( Battle::TR_RETALIATED );
        }
        ~Duel() { delete arena; }
        void attack()
        {
            Battle::Command command( Battle::Command::ATTACK, attacker->GetUID(), defender->GetUID(), -1, defender->GetHeadIndex(), -1 );
            arena->ApplyAction( command );
            Battle::Arena::GetBoard()->removeDeadUnits();
        }
        void hurt( Battle::Unit & victim, const uint32_t damage )
        {
            uint32_t killed = 0;
            victim.ApplyDamage( victim.GetUID() == attacker->GetUID() ? *defender : *attacker, damage, killed, nullptr );
            Battle::Arena::GetBoard()->removeDeadUnits();
        }
    };

    void suspensionBlocksSplash()
    {
        setup( fixture );
        Duel duel( Monster::LICH, 1, Monster::ORC, 100, Monster::UNKNOWN, 1, Monster::ORC, 100 );
        auto & extra = *duel.arena->getDefendingForce().at( 1 );
        duel.attacker->SetPosition( 41 );
        duel.defender->SetPosition( 47 );
        extra.SetPosition( 48 );
        Battle::TargetInfo info( &extra );
        check( extra.ApplySpell( Spell::BANISH, nullptr, info ) && extra.isSuspended(), "prepare suspended splash target" );
        const uint32_t primaryHp = duel.defender->GetHitPoints();
        const uint32_t protectedHp = extra.GetHitPoints();
        duel.attack();
        check( duel.defender->GetHitPoints() < primaryHp && extra.GetHitPoints() == protectedHp, "Lich splash cannot damage suspended stacks" );
    }

    void phantomDodge()
    {
        setup( fixture + "    on_hit_spells:\n      bloodlust:\n        chance: 100\n"
                         "  phantom_archer:\n    hit_points: 2\n    enabled: true\n" );
        check( !Monster( Monster::PHANTOM_ARCHER ).isRandomPoolEligible(), "Phantom Archer overrides preserve its summon-only roster" );
        int misses = 0;
        for ( uint64_t stream = 0; stream < 64; ++stream ) {
            Duel battle( Monster::PEASANT, 1, Monster::PHANTOM_ARCHER, 100 );
            battle.random = Rand::PCG32( 17, stream );
            const uint32_t hp = battle.defender->GetHitPoints();
            check( hp == 200, "Phantom Archer reads its HP override from the unit rules" );
            battle.attack();
            const bool missed = battle.defender->GetHitPoints() == hp;
            misses += missed ? 1 : 0;
            check( battle.attacker->Modes( Battle::SP_BLOODLUST ) == !missed, "a dodged attack suppresses its on-hit Bloodlust" );
        }
        check( misses > 16 && misses < 48, "physical attacks can hit and miss a Phantom stack" );
    }

    void doomOnHit()
    {
        setup( fixture + "    doom_chance: 100\n" );
        {
            Duel duel( Monster::PEASANT, 1 );
            const uint32_t hp = duel.defender->GetHitPoints();
            duel.attack();
            check( duel.defender->getDoomedRounds() == 3 && duel.defender->GetHitPoints() == hp - 1,
                   "the modular Doom proc applies the condition with no extra direct damage" );
        }
        {
            Duel duel( Monster::PEASANT, 1, Monster::SKELETON, 100 );
            duel.attack();
            check( !duel.defender->isDoomed(), "the Doom proc respects undead immunity" );
        }
    }

    void nonNativeTraits()
    {
        setup( fixture + "    evil_eye:\n      chance: 100\n      creatures_per_kill: 5\n" );
        for ( const auto & [count, kills] : { std::pair{ 1U, 1U }, { 4U, 1U }, { 5U, 1U }, { 6U, 2U }, { 10U, 2U }, { 11U, 3U }, { 20U, 4U } } ) {
            Duel battle( Monster::PEASANT, count );
            check( std::abs( battle.attacker->evaluateThreatForUnit( *battle.defender ) - ( count + kills * 1000 ) ) < 0.001,
                   "AI threat includes rounded-up Evil Eye kills for small and non-divisible stacks" );
            battle.attack();
            check( battle.defender->GetCount() == 100 - kills, "Evil Eye rounds up each group on non-native creatures" );
        }
        setup( fixture + "    halving_chance: 100\n" );
        {
            Duel battle( Monster::PEASANT, 1 ); battle.attack();
            check( battle.defender->GetCount() == 50, "Genie halving works on Peasants" );
        }
        setup( fixture + "    abilities:\n      soul_eater: true\n    retain_battle_growth: false\n" );
        {
            Duel battle( Monster::PEASANT, 10 ); battle.hurt( *battle.defender, 5000 );
            check( battle.attacker->GetCount() == 15, "Soul Eater works on Peasants" );
            battle.arena->getAttackingForce().syncOriginalArmy();
            check( battle.attackers.GetCountMonsters( Monster::PEASANT ) == 10, "battle growth cap is creature-independent" );
        }
        setup( fixture + "    morale_penalty: 2\n    abilities:\n      undead: true\n      no_enemy_retaliation: true\n" );
        {
            Duel battle( Monster::PEASANT, 10 );
            check( battle.attacker->isUndead() && battle.attacker->isIgnoringRetaliation(), "safe traits work on other creatures" );
            check( battle.defender->GetMorale() == -2, "morale penalty works without Bone Dragons" );
        }
    }

    void spellProcs()
    {
        setup( fixture + "    on_hit_spells:\n      curse:\n        chance: 100\n        power: 7\n" );
        {
            Duel battle( Monster::PEASANT, 10 ); battle.attack();
            check( battle.defender->GetAffectedDuration( Battle::SP_CURSE ) == 7, "new caster gains Curse with configured power" );
        }
        setup( fixture + "    on_hit_spells:\n      death_ripple:\n        chance: 100\n        power: 7\n" );
        {
            Duel battle( Monster::PEASANT, 10 ); const auto enemyHP = battle.defender->GetHitPoints(), ownHP = battle.attacker->GetHitPoints();
            battle.attack();
            const auto damage = Spell( Spell::DEATHRIPPLE ).Damage() * 7;
            check( battle.defender->GetHitPoints() == enemyHP - 10 - damage && battle.attacker->GetHitPoints() == ownHP - damage,
                   "Death Ripple uses normal global targeting and friendly fire" );
            check( battle.attacker->evaluateThreatForUnit( *battle.defender ) > 0, "AI can evaluate arbitrary on-hit spells" );
        }
        setup( "version: 1\nunits:\n  peasant:\n    damage_min: 1\n    damage_max: 2\n    on_hit_spells:\n      mass_bless:\n        chance: 100\n" );
        {
            Duel battle( Monster::PEASANT, 10 ); battle.attack();
            check( battle.attacker->Modes( Battle::SP_BLESS ) && !battle.defender->Modes( Battle::SP_BLESS ), "friendly mass buffs affect caster's side only" );
        }
        setup( fixture + "    on_hit_spells:\n      hypnotize:\n        chance: 100\n        power: 100\n" );
        {
            Duel battle( Monster::PEASANT, 10, Monster::ORC, 1 ); battle.defender->ResetModes( Battle::TR_RETALIATED ); battle.attack();
            check( battle.defender->Modes( Battle::SP_HYPNOTIZE ) && battle.attacker->GetHitPoints() == 10000, "on-hit Hypnotize works and newly allied targets do not retaliate" );
        }
        // Every combat spell identifier is selectable; special spells gracefully require their normal context.
        const char * spells[] = { "fireball", "fireblast", "lightningbolt", "chainlightning", "teleport", "cure", "masscure", "resurrect", "resurrecttrue",
            "haste", "masshaste", "slow", "massslow", "blind", "bless", "massbless", "stoneskin", "steelskin", "curse", "masscurse", "holyword",
            "holyshout", "antimagic", "dispel", "massdispel", "arrow", "berserker", "armageddon", "elementalstorm", "meteorshower", "paralyze",
            "hypnotize", "coldray", "coldring", "disruptingray", "deathripple", "deathwave", "dragonslayer", "bloodlust", "animatedead", "mirrorimage",
            "shield", "massshield", "summoneelement", "summonaelement", "summonfelement", "summonwelement", "summongenies", "earthquake", "petrify" };
        for ( const auto spell : spells ) {
            std::cout << "On-hit " << spell << std::endl;
            setup( fixture + "    on_hit_spells:\n      " + spell + ":\n        chance: 100\n" );
            Duel battle( Monster::PEASANT, 10 ); battle.attack();
        }
    }

    const std::string phoenixRules = "version: 1\nunits:\n  phoenix:\n    hit_points: 125\n    returning: 10\n    abilities:\n      regeneration: true\n";

    void returningAndRecovery()
    {
        setup( phoenixRules );
        {
            Duel battle( Monster::PHOENIX, 1 ); battle.hurt( *battle.attacker, 125 );
            check( battle.attacker->GetCount() == 1 && battle.attacker->GetHitPoints() == 12 && battle.attacker->hasReturned(), "one Phoenix returns with partial HP on first death" );
            check( battle.attacker->GetDead() == 0 && battle.arena->getAttackingForce().isValid(), "Returning is permanent and prevents a premature defeat" );
            battle.attacker->NewTurn();
            check( battle.attacker->GetHitPoints() == 125, "Phoenix regeneration heals the returned stack" );
            battle.hurt( *battle.attacker, 125 );
            check( !battle.attacker->isValid(), "Returning works only once per battle" );
            battle.arena->getAttackingForce().syncOriginalArmy();
            check( battle.attackers.GetCountMonsters( Monster::PHOENIX ) == 0, "used Returning cannot recover the stack again after battle" );
        }
        setup( phoenixRules );
        {
            Duel battle( Monster::PHOENIX, 10 ); battle.hurt( *battle.attacker, 1250 );
            check( battle.attacker->GetCount() == 1 && battle.attacker->GetHitPoints() == 125, "Returning budget uses original full stack HP" );
            battle.arena->getAttackingForce().syncOriginalArmy();
            check( battle.attackers.GetCountMonsters( Monster::PHOENIX ) == 1, "combat Returning and post-battle recovery are exclusive" );
        }
        setup( phoenixRules );
        {
            Duel battle( Monster::PHOENIX, 9 ); battle.hurt( *battle.attacker, 125 );
            check( !battle.attacker->hasReturned() && battle.attacker->GetCount() == 8, "surviving stack has unused Returning" );
            battle.arena->getAttackingForce().syncOriginalArmy();
            check( battle.attackers.GetCountMonsters( Monster::PHOENIX ) == 9, "post-battle recovery can restore a partial Phoenix" );
            battle.arena->getAttackingForce().syncOriginalArmy();
            check( battle.attackers.GetCountMonsters( Monster::PHOENIX ) == 9, "settlement remains idempotent and capped at starting size" );
        }
        setup( phoenixRules );
        {
            Duel battle( Monster::PHOENIX, 2 ); battle.hurt( *battle.attacker, 240 );
            check( battle.attacker->GetHitPoints() == 10 && battle.attacker->getBattleSettlementCount() == 1, "recovery heals existing wounds before raising extra creatures" );
        }
        setup( fixture + "    returning: 10\n    abilities:\n      regeneration: true\n" );
        {
            Duel battle( Monster::PEASANT, 1 ); battle.hurt( *battle.attacker, 1000 );
            check( battle.attacker->GetCount() == 1 && battle.attacker->GetHitPoints() == 100, "Returning is modular, not Phoenix-specific" );
        }
        // A fresh battle resets the one-use flag, including for existing adventure stacks.
        setup( phoenixRules );
        { Duel battle( Monster::PHOENIX, 1 ); battle.hurt( *battle.attacker, 125 ); check( battle.attacker->hasReturned(), "new battle gets a fresh Returning use" ); }
        setup( phoenixRules + "  peasant:\n    attack: 255\n    damage_min: 150\n    damage_max: 150\n    abilities:\n      double_melee_attack: true\n" );
        {
            Duel battle( Monster::PEASANT, 1, Monster::PHOENIX, 1 ); battle.attack();
            check( battle.defender->hasReturned() && !battle.defender->isValid(), "a second strike can kill a stack after its one Returning use" );
        }
    }

    void alliedSpellcasting()
    {
        const auto cast = []( Duel & battle, Battle::Unit & target ) {
            Battle::Command command( Battle::Command::UNIT_SPELLCAST, battle.attacker->GetUID(), target.GetUID() );
            battle.arena->ApplyAction( command );
        };
        const auto clearBoard = [] { for ( auto & cell : *Battle::Arena::GetBoard() ) cell.SetObject( 0 ); };
        setup( "version: 1\nunits:\n  veteran_pikeman:\n    spellcasting:\n      spell: protect\n" );
        {
            Duel battle( Monster::VETERAN_PIKEMAN, 10 );
            check( battle.arena->getUnitSpellcastTarget( *battle.attacker, battle.attacker->GetHeadIndex() ) == battle.attacker, "self-targeting finds allied spellcast" );
            check( !battle.arena->canUnitSpellcast( *battle.attacker, *battle.defender ), "cannot buff an enemy" );
            cast( battle, *battle.attacker );
            check( battle.attacker->Modes( Battle::SP_SHIELD | Battle::SP_STONESKIN ) && battle.attacker->GetAffectedDuration( Battle::SP_SHIELD ) == 3
                   && battle.attacker->GetAffectedDuration( Battle::SP_STONESKIN ) == 3, "Protect grants both three-round buffs" );
            check( battle.attacker->Modes( Battle::TR_MOVED ) && battle.attacker->getSpellcastsUsed() == 1, "casting consumes action and use" );
            for ( int i = 0; i < 3; ++i ) battle.attacker->NewTurn();
            check( !battle.attacker->Modes( Battle::SP_SHIELD | Battle::SP_STONESKIN ) && !battle.arena->canUnitSpellcast( *battle.attacker, *battle.attacker ), "duration expires and default single cast stays exhausted" );
            cast( battle, *battle.attacker ); check( battle.attacker->getSpellcastsUsed() == 1, "invalid repeated command does not consume another use" );
        }
        {
            Duel battle( Monster::VETERAN_PIKEMAN, 10, Monster::ORC, 10, Monster::ARCHER ); clearBoard();
            auto * ally = battle.arena->getAttackingForce().at( 1 ); ally->SetPosition( 50 );
            const auto allyHP = ally->GetHitPoints(); const auto enemyHP = battle.defender->GetHitPoints();
            check( battle.arena->canUnitSpellcast( *battle.attacker, *ally ), "Protect can reach allied target" );
            const auto destination = battle.arena->getUnitSpellcastPosition( *battle.attacker, *ally );
            check( destination != battle.attacker->GetHeadIndex(), "Protect requires an adjacent destination" );
            cast( battle, *ally );
            check( Battle::Board::GetDistance( battle.attacker->GetPosition(), ally->GetPosition() ) == 1, "Protect walks adjacent to the ally" );
            check( ally->Modes( Battle::SP_SHIELD ) && ally->Modes( Battle::SP_STONESKIN )
                   && battle.attacker->Modes( Battle::SP_SHIELD ) && battle.attacker->Modes( Battle::SP_STONESKIN ), "Protect buffs both stacks" );
            check( ally->GetHitPoints() == allyHP && battle.defender->GetHitPoints() == enemyHP, "Protect never deals attack damage or triggers retaliation" );
        }
        {
            Duel battle( Monster::VETERAN_PIKEMAN, 10, Monster::ORC, 10, Monster::ARCHER ); clearBoard();
            auto * ally = battle.arena->getAttackingForce().at( 1 ); ally->SetPosition( 54 );
            check( !battle.arena->canUnitSpellcast( *battle.attacker, *ally ), "Protect rejects an ally beyond movement range" );
            cast( battle, *ally );
            check( !battle.attacker->Modes( Battle::TR_MOVED ) && battle.attacker->getSpellcastsUsed() == 0, "unreachable target spends no action or use" );
        }
        for ( const auto side : { Battle::CellDirection::TOP_LEFT, Battle::CellDirection::TOP_RIGHT, Battle::CellDirection::RIGHT,
                                  Battle::CellDirection::BOTTOM_RIGHT, Battle::CellDirection::BOTTOM_LEFT, Battle::CellDirection::LEFT } ) {
            Duel battle( Monster::VETERAN_PIKEMAN, 10, Monster::ORC, 10, Monster::ARCHER ); clearBoard();
            battle.defender->SetPosition( 54 ); battle.attacker->SetPosition( 47 );
            auto * ally = battle.arena->getAttackingForce().at( 1 ); ally->SetPosition( 48 );
            const auto destination = Battle::Board::GetIndexDirection( ally->GetHeadIndex(), side );
            check( battle.arena->getUnitSpellcastPosition( *battle.attacker, *ally, destination ) == destination,
                   "explicit Protect can choose any reachable adjacent side, even when already adjacent" );
            Battle::Command command( Battle::Command::UNIT_SPELLCAST, battle.attacker->GetUID(), ally->GetUID(), destination );
            battle.arena->ApplyAction( command );
            check( battle.attacker->GetHeadIndex() == destination && ally->Modes( Battle::SP_SHIELD ), "Protect executes selected hex instead of nearest one" );
        }
        {
            Duel battle( Monster::VETERAN_PIKEMAN, 10, Monster::ORC, 10, Monster::ARCHER ); clearBoard();
            battle.defender->SetPosition( 54 ); auto * ally = battle.arena->getAttackingForce().at( 1 ); ally->SetPosition( 48 );
            Battle::Board::GetCell( 49 )->SetObject( 1 );
            for ( const int destination : { 49, 45, 54, 70, -2, 1000 } ) {
                Battle::Command command( Battle::Command::UNIT_SPELLCAST, battle.attacker->GetUID(), ally->GetUID(), destination );
                battle.arena->ApplyAction( command );
                check( battle.attacker->GetHeadIndex() == 46 && battle.attacker->getSpellcastsUsed() == 0 && !battle.attacker->Modes( Battle::TR_MOVED ),
                       "invalid explicit Protect destination never falls back to a different hex or consumes action" );
            }
        }
        setup( "version: 1\nunits:\n  peasant:\n    spellcasting:\n      spell: bloodlust\n      casts: 3\n      duration: 5\n" );
        {
            Duel battle( Monster::PEASANT, 10, Monster::ORC, 10, Monster::ARCHER );
            auto * ally = battle.arena->getAttackingForce().at( 1 ); ally->SetPosition( 54 );
            for ( int i = 0; i < 3; ++i ) {
                const auto position = battle.attacker->GetHeadIndex(); cast( battle, *ally );
                check( ally->GetAffectedDuration( Battle::SP_BLOODLUST ) == 5 && battle.attacker->GetHeadIndex() == position, "ranged buff uses configured duration independently of power" );
                battle.attacker->NewTurn(); ally->removeAffection( Battle::IS_MAGIC );
            }
            check( !battle.arena->canUnitSpellcast( *battle.attacker, *ally ), "three-cast allowance is exhausted" );
        }
        setup( "version: 1\nunits:\n  peasant:\n    spellcasting:\n      spell: haste\n      casts: 0\n      duration: 1\n" );
        {
            Duel battle( Monster::PEASANT, 10 );
            for ( int i = 0; i < 8; ++i ) { cast( battle, *battle.attacker ); battle.attacker->NewTurn(); }
            check( battle.attacker->getSpellcastsUsed() == 8 && battle.arena->canUnitSpellcast( *battle.attacker, *battle.attacker ), "zero cast limit means unlimited, once per action" );
        }
        setup( "version: 1\nunits:\n  unicorn:\n    spellcasting:\n      spell: antimagic\n      self_only: true\n" );
        {
            Duel battle( Monster::UNICORN, 10, Monster::ORC, 10, Monster::ARCHER );
            check( !battle.arena->canUnitSpellcast( *battle.attacker, *battle.arena->getAttackingForce().at( 1 ) ), "self-only spells cannot be lent to an ally" );
            cast( battle, *battle.attacker ); check( battle.attacker->Modes( Battle::SP_ANTIMAGIC ), "self Anti-Magic works" );
        }
        setup( "version: 1\nunits:\n  archmage:\n    spellcasting:\n      spell: dispel\n      casts: 3\n" );
        {
            Duel battle( Monster::ARCHMAGE, 10, Monster::ORC, 10, Monster::ARCHER );
            auto * ally = battle.arena->getAttackingForce().at( 1 ); Battle::TargetInfo info( ally );
            ally->ApplySpell( Spell::CURSE, nullptr, info ); ally->ApplySpell( Spell::SHIELD, nullptr, info );
            cast( battle, *ally );
            check( !ally->Modes( Battle::IS_MAGIC ), "allied Dispel removes magic using normal Dispel semantics" );
            check( !battle.arena->canUnitSpellcast( *battle.attacker, *battle.defender ), "Dispel is restricted to allies" );
        }
        setup( "version: 1\nunits:\n  water_element:\n    spellcasting:\n      spell: cure\n      casts: 3\n      creatures_per_power: 5\n      max_power: 10\n" );
        for ( const uint32_t count : { 1U, 9U, 10U, 50U, 100U } ) {
            Duel battle( Monster::WATER_ELEMENT, count, Monster::ORC, 10, Monster::UNICORN );
            auto * ally = battle.arena->getAttackingForce().at( 1 ); battle.hurt( *ally, 39 );
            const auto hp = ally->GetHitPoints(); const auto power = std::min( 10U, std::max( 1U, count / 5 ) );
            check( battle.attacker->getActiveSpellPower() == power, "power uses current stack size, minimum one, maximum ten" );
            cast( battle, *ally );
            check( ally->GetHitPoints() == hp + std::min( 39U, Spell( Spell::CURE ).Restore() * power ), "Cure heals at stack-scaled spell power" );
        }
        setup( "version: 1\nunits:\n  power_lich:\n    spellcasting:\n      spell: animate_dead\n      creatures_per_power: 5\n      max_power: 10\n" );
        {
            Duel battle( Monster::POWER_LICH, 10, Monster::ORC, 10, Monster::ZOMBIE ); clearBoard();
            auto * ally = battle.arena->getAttackingForce().at( 1 ); ally->SetPosition( 50 );
            battle.hurt( *ally, ally->GetHitPoints() );
            check( !ally->isValid() && battle.arena->getUnitSpellcastTarget( *battle.attacker, 50 ) == ally, "Animate Dead can select allied corpse" );
            cast( battle, *ally );
            check( ally->isValid() && Battle::Arena::GetBoard()->at( 50 ).GetUnit() == ally, "Animate Dead restores corpse to board" );
            battle.arena->getAttackingForce().syncOriginalArmy();
            check( battle.attackers.GetCountMonsters( Monster::ZOMBIE ) == ally->GetCount(), "Animate Dead is permanent after battle" );
        }
        {
            Duel battle( Monster::POWER_LICH, 10, Monster::ORC, 10, Monster::ZOMBIE ); clearBoard();
            auto * ally = battle.arena->getAttackingForce().at( 1 ); ally->SetPosition( 50 ); battle.hurt( *ally, ally->GetHitPoints() );
            battle.defender->SetPosition( 50 );
            check( !battle.arena->canUnitSpellcast( *battle.attacker, *ally ), "occupied corpse cannot be resurrected" );
            cast( battle, *ally ); check( !ally->isValid() && battle.attacker->getSpellcastsUsed() == 0, "invalid resurrection does not spend a cast" );
        }
        setup( "version: 1\nunits:\n  minotaur:\n    minimum_morale: 1\n  minotaur_king:\n    minimum_morale: 1\n  halfling:\n    minimum_luck: 1\n  orc:\n    morale_penalty: 3\n" );
        for ( const int id : { Monster::MINOTAUR, Monster::MINOTAUR_KING, Monster::HALFLING } ) {
            Duel battle( id, 10 );
            if ( id == Monster::HALFLING ) check( battle.attacker->GetLuck() >= 1, "Halfling luck floor" );
            else check( battle.attacker->GetMorale() >= 1, "Minotaur morale floor survives enemy fear" );
        }
        setup( "version: 1\nunits:\n  peasant:\n    spellcasting:\n      spell: bless\n" );
        {
            Duel battle( Monster::PEASANT, 10 );
            battle.attacker->SetModes( Battle::SP_BLIND );
            cast( battle, *battle.attacker );
            check( battle.attacker->getSpellcastsUsed() == 0, "disabled creatures cannot cast" );
            battle.attacker->ResetModes( Battle::SP_BLIND );
            battle.attacker->SetModes( Battle::SP_HYPNOTIZE );
            check( battle.arena->canUnitSpellcast( *battle.attacker, *battle.defender ), "hypnotized caster can buff its current allies" );
            cast( battle, *battle.defender );
            check( battle.defender->Modes( Battle::SP_BLESS ) && battle.attacker->getSpellcastsUsed() == 1, "controlled caster uses current allegiance" );
        }
        setup( "version: 1\nunits:\n  iron_golem:\n    spellcasting:\n      spell: stoneskin\n      casts: 3\n" );
        {
            Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
            for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) Players::Get( color )->SetControl( CONTROL_AI );
            Duel battle( Monster::IRON_GOLEM, 10, Monster::ORC, 100, Monster::ARCHER, 100 ); clearBoard();
            battle.defender->SetPosition( 54 ); battle.arena->getAttackingForce().at( 1 )->SetPosition( 44 );
            battle.arena->Turns();
            check( battle.attacker->getSpellcastsUsed() == 1 && battle.arena->getAttackingForce().at( 1 )->Modes( Battle::SP_STONESKIN ), "AI buffs an ally ready to engage during a real turn" );
        }
        { Duel battle( Monster::IRON_GOLEM, 10 ); check( battle.attacker->getSpellcastsUsed() == 0, "cast uses reset for each new battle" ); }
        std::string error;
        for ( const std::string fragment : { "spell: fireball", "spell: curse", "spell: town_gate", "spell: mass_bless", "duration: 3", "spell: bless\n      duration: 0", "spell: bless\n      casts: -1" } ) {
            check( !Rules::loadYaml( "version: 1\nunits:\n  peasant:\n    spellcasting:\n      " + fragment + "\n", error ), "invalid active spellcasting rules reject" );
        }
    }

    void aiSpellDecisions()
    {
        const auto prepare = []( const std::string & yaml ) {
            setup( yaml );
            Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
            for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) Players::Get( color )->SetControl( CONTROL_AI );
        };
        const auto clearBoard = [] { for ( auto & cell : *Battle::Arena::GetBoard() ) cell.SetObject( 0 ); };
        const std::string protect = "version: 1\nunits:\n  veteran_pikeman:\n    spellcasting:\n      spell: protect\n    abilities:\n      elemental: true\n  swordsman:\n    speed: 1\n";
        prepare( protect );
        {
            Duel battle( Monster::VETERAN_PIKEMAN, 10, Monster::PEASANT, 1000 ); clearBoard(); battle.defender->SetPosition( 54 );
            battle.arena->Turns();
            check( battle.attacker->getSpellcastsUsed() == 0 && battle.attacker->GetHeadIndex() != 46, "solo AI protector advances instead of self-buffing" );
        }
        prepare( protect );
        {
            Duel battle( Monster::VETERAN_PIKEMAN, 10, Monster::PEASANT, 2000, Monster::SWORDSMAN, 100 ); clearBoard(); battle.defender->SetPosition( 54 );
            auto * ally = battle.arena->getAttackingForce().at( 1 ); ally->SetPosition( 50 );
            Battle::TargetInfo info( ally ); ally->ApplySpell( Spell::HASTE, nullptr, info );
            battle.arena->Turns();
            check( battle.attacker->getSpellcastsUsed() == 1 && ally->Modes( Battle::SP_SHIELD ) && ally->Modes( Battle::SP_STONESKIN ), "AI protects an ally along its advance" );
            check( battle.attacker->GetHeadIndex() != 46, "AI Protect advances with its explicit destination" );
        }
        prepare( protect );
        {
            Duel battle( Monster::VETERAN_PIKEMAN, 10, Monster::PEASANT, 1000, Monster::SWORDSMAN ); clearBoard(); battle.defender->SetPosition( 54 );
            battle.arena->getAttackingForce().at( 1 )->SetPosition( 44 );
            battle.arena->Turns();
            check( battle.attacker->getSpellcastsUsed() == 0 && battle.attacker->GetHeadIndex() != 46, "AI does not turn back to buff an ally behind the advance" );
        }
        prepare( protect );
        {
            Duel battle( Monster::VETERAN_PIKEMAN, 10, Monster::ORC, 50, Monster::ARCHER, 50, Monster::PEASANT, 1000 ); clearBoard(); battle.defender->SetPosition( 54 );
            battle.arena->getDefendingForce().at( 1 )->SetPosition( 76 );
            auto * archer = battle.arena->getAttackingForce().at( 1 ); archer->SetPosition( 45 );
            battle.arena->Turns();
            check( battle.attacker->getSpellcastsUsed() == 1 && archer->Modes( Battle::SP_SHIELD ) && archer->Modes( Battle::SP_STONESKIN ), "defensive AI protects its archer instead of only itself" );
        }
        prepare( protect );
        {
            Duel battle( Monster::VETERAN_PIKEMAN, 10, Monster::ORC, 50, Monster::ARCHER, 50, Monster::PEASANT, 1000 ); clearBoard(); battle.defender->SetPosition( 54 );
            battle.arena->getDefendingForce().at( 1 )->SetPosition( 76 );
            auto * archer = battle.arena->getAttackingForce().at( 1 ); archer->SetPosition( 45 );
            Battle::TargetInfo info( archer ); archer->ApplySpell( Spell::SHIELD, nullptr, info ); archer->ApplySpell( Spell::STONESKIN, nullptr, info );
            battle.arena->Turns();
            check( battle.attacker->getSpellcastsUsed() == 0, "AI Protect does not merely refresh an archer's existing defenses" );
        }
        prepare( protect );
        {
            Duel battle( Monster::VETERAN_PIKEMAN, 10, Monster::PEASANT, 1000, Monster::ARCHER, 1 ); clearBoard();
            battle.arena->getAttackingForce().at( 1 )->SetPosition( 44 );
            const auto hp = battle.defender->GetHitPoints();
            battle.arena->Turns();
            check( battle.attacker->getSpellcastsUsed() == 0 && battle.defender->GetHitPoints() < hp, "AI preserves its planned attack instead of casting Protect" );
        }
        for ( const auto & [unitName, id, spell, mode] : {
                  std::make_tuple( "iron_golem", Monster::IRON_GOLEM, "stoneskin", Battle::SP_STONESKIN ),
                  std::make_tuple( "steel_golem", Monster::STEEL_GOLEM, "steelskin", Battle::SP_STEELSKIN ) } ) {
            prepare( "version: 1\nunits:\n  " + std::string( unitName ) + ":\n    spellcasting:\n      spell: " + spell + "\n      casts: 3\n" );
            Duel battle( id, 10, Monster::ORC, 1 ); clearBoard(); battle.defender->SetPosition( 54 );
            Battle::TargetInfo info( battle.attacker ); battle.attacker->ApplySpell( Spell( spell == std::string( "stoneskin" ) ? Spell::STONESKIN : Spell::STEELSKIN ), nullptr, info );
            battle.arena->Turns();
            check( battle.attacker->getSpellcastsUsed() == 0 && battle.attacker->Modes( mode ) && battle.attacker->GetHeadIndex() != 46,
                   "AI advances while buff is active instead of refreshing duration" );
        }
        prepare( "version: 1\nunits:\n  iron_golem:\n    spellcasting:\n      spell: stoneskin\n      casts: 3\n" );
        {
            Duel battle( Monster::IRON_GOLEM, 10, Monster::ORC, 1 ); clearBoard(); battle.defender->SetPosition( 54 );
            Battle::TargetInfo info( battle.attacker ); battle.attacker->ApplySpell( Spell::STEELSKIN, nullptr, info );
            battle.arena->Turns();
            check( battle.attacker->getSpellcastsUsed() == 0 && battle.attacker->Modes( Battle::SP_STEELSKIN ) && !battle.attacker->Modes( Battle::SP_STONESKIN ), "AI will not downgrade Steelskin to Stoneskin" );
        }
    }

    void conditionalSpellcasting()
    {
        const auto prepare = []( const std::string & yaml ) {
            setup( yaml ); Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
            for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) Players::Get( color )->SetControl( CONTROL_AI );
        };
        const auto clearBoard = [] { for ( auto & cell : *Battle::Arena::GetBoard() ) cell.SetObject( 0 ); };
        for ( const auto & [name, id, spell] : { std::make_tuple( "iron_golem", Monster::IRON_GOLEM, "stoneskin" ),
                  std::make_tuple( "steel_golem", Monster::STEEL_GOLEM, "steelskin" ), std::make_tuple( "fire_element", Monster::FIRE_ELEMENT, "bloodlust" ) } ) {
            prepare( "version: 1\nunits:\n  " + std::string( name ) + ":\n    spellcasting:\n      spell: " + spell + "\n      casts: 3\n" );
            Duel battle( id, 10, Monster::PEASANT, 1000 ); clearBoard(); battle.defender->SetPosition( 54 );
            battle.arena->Turns();
            check( battle.attacker->getSpellcastsUsed() == 0 && battle.attacker->GetHeadIndex() != 46, "combat buffs wait while a lone walker advances out of attack range" );
        }
        prepare( "version: 1\nunits:\n  fire_element:\n    spellcasting:\n      spell: bloodlust\n  archer:\n    attack: 30\n" );
        {
            Duel battle( Monster::FIRE_ELEMENT, 10, Monster::PEASANT, 1000, Monster::ARCHER, 10 ); clearBoard(); battle.defender->SetPosition( 54 );
            battle.arena->getAttackingForce().at( 1 )->SetPosition( 0 ); battle.arena->Turns();
            check( battle.attacker->getSpellcastsUsed() == 0, "Bloodlust has no value when the ally's attack bonus is already capped" );
        }
        prepare( "version: 1\nunits:\n  air_element:\n    spellcasting:\n      spell: haste\n" );
        {
            Duel battle( Monster::AIR_ELEMENT, 10, Monster::PEASANT, 1000 ); clearBoard(); battle.defender->SetPosition( 54 ); battle.arena->Turns();
            check( battle.attacker->getSpellcastsUsed() == 0, "Air Elemental does not self-cast Haste" );
        }
        prepare( "version: 1\nunits:\n  water_element:\n    speed: 9\n    spellcasting:\n      spell: cure\n      casts: 3\n      creatures_per_power: 5\n" );
        for ( const bool critical : { false, true } ) {
            Duel battle( Monster::WATER_ELEMENT, 10, Monster::PEASANT, 1, Monster::PHOENIX, 1 ); clearBoard(); battle.defender->SetPosition( 54 );
            auto * ally = battle.arena->getAttackingForce().at( 1 ); ally->SetPosition( 1 ); battle.hurt( *ally, critical ? 95 : 1 );
            battle.arena->Turns();
            check( battle.attacker->getSpellcastsUsed() == ( critical ? 1U : 0U ), "Cure reserves pure healing for critical damage instead of minor wounds" );
        }
        prepare( "version: 1\nunits:\n  air_element:\n    spellcasting:\n      spell: haste\n  swordsman:\n    speed: 1\n" );
        {
            Duel battle( Monster::AIR_ELEMENT, 1, Monster::PEASANT, 1000, Monster::SWORDSMAN, 100 ); clearBoard(); battle.defender->SetPosition( 54 );
            auto * ally = battle.arena->getAttackingForce().at( 1 ); ally->SetPosition( 0 ); battle.arena->Turns();
            check( battle.attacker->getSpellcastsUsed() == 1 && ally->Modes( Battle::SP_HASTE ) && !battle.attacker->Modes( Battle::SP_HASTE ), "Air Elemental gives useful Haste to an advancing ally" );
        }
        for ( const bool capped : { false, true } ) {
            prepare( "version: 1\nunits:\n  fire_element:\n    spellcasting:\n      spell: bloodlust\n  archer:\n    attack: " + std::string( capped ? "30" : "5" ) + "\n" );
            Duel battle( Monster::FIRE_ELEMENT, 1, Monster::PEASANT, 1000, Monster::ARCHER, 50 ); clearBoard(); battle.defender->SetPosition( 54 );
            battle.arena->getAttackingForce().at( 1 )->SetPosition( 0 ); battle.arena->Turns();
            check( battle.attacker->getSpellcastsUsed() == ( capped ? 0U : 1U ), "Bloodlust buffs an archer only when it increases damage" );
        }
        prepare( "version: 1\nunits:\n  water_element:\n    speed: 9\n    spellcasting:\n      spell: cure\n      casts: 3\n" );
        {
            Army blue, red; blue.SetColor( PlayerColor::BLUE ); red.SetColor( PlayerColor::RED );
            blue.GetTroop( 0 )->Set( Monster::WATER_ELEMENT, 10 ); blue.GetTroop( 1 )->Set( Monster::SWORDSMAN, 2 ); blue.GetTroop( 2 )->Set( Monster::SWORDSMAN, 2 );
            red.GetTroop( 0 )->Set( Monster::PEASANT, 1 ); Rand::PCG32 random( 17 ); Battle::Arena arena( blue, red, 0, false, random ); clearBoard();
            auto * healer = arena.getAttackingForce().at( 0 ); auto * cursed = arena.getAttackingForce().at( 1 ); auto * controlled = arena.getAttackingForce().at( 2 );
            healer->SetPosition( 46 ); cursed->SetPosition( 0 ); controlled->SetPosition( 52 ); arena.getDefendingForce().at( 0 )->SetPosition( 54 );
            Battle::TargetInfo first( cursed ), second( controlled );
            check( cursed->ApplySpell( Spell::CURSE, nullptr, first ) && controlled->ApplySpell( Spell::HYPNOTIZE, nullptr, second ), "apply two different-level harmful effects" );
            arena.Turns();
            check( healer->getSpellcastsUsed() == 1 && !controlled->Modes( Battle::SP_HYPNOTIZE ) && cursed->Modes( Battle::SP_CURSE ), "Cure favors higher-level effects and frees an originally allied hypnotized stack" );
        }
        for ( const int id : { Monster::CYCLOPS, Monster::UNICORN } ) {
            const std::string name = id == Monster::CYCLOPS ? "cyclops" : "unicorn";
            const std::string rules = "version: 1\nunits:\n  " + name + ":\n    spellcasting:\n      spell: antimagic\n      self_only: true\n";
            for ( const auto & [mana, finishing] : { std::make_pair( 0U, false ), std::make_pair( 1U, false ), std::make_pair( 1U, true ) } ) {
                prepare( rules ); Players::Get( PlayerColor::RED )->SetControl( CONTROL_HUMAN );
                Heroes enemy( Heroes::ALAMAR, Race::WRLK ); enemy.SetColor( PlayerColor::RED ); enemy.SpellBookDeactivate(); enemy.SetSpellPoints( mana );
                enemy.GetArmy().Reset(); enemy.GetArmy().GetTroop( 0 )->Set( Monster::PEASANT, finishing ? 1 : 1000 );
                Army blue; blue.SetColor( PlayerColor::BLUE ); blue.GetTroop( 0 )->Set( id, 2 ); Rand::PCG32 random( 17 );
                Battle::Arena arena( blue, enemy.GetArmy(), 0, false, random ); clearBoard();
                auto * caster = arena.getAttackingForce().at( 0 ); caster->SetPosition( 46 ); arena.getDefendingForce().at( 0 )->SetPosition( finishing ? 47 : 54 );
                arena.Turns();
                check( caster->getSpellcastsUsed() == ( mana && !finishing ? 1U : 0U ), "Anti-Magic requires a magic threat and a battle likely to continue" );
            }
            prepare( rules );
            {
                Duel battle( id, 2, Monster::PEASANT, 1000 ); clearBoard(); battle.defender->SetPosition( 54 );
                Battle::TargetInfo info( battle.attacker ); battle.attacker->ApplySpell( Spell::CURSE, nullptr, info ); battle.arena->Turns();
                check( battle.attacker->getSpellcastsUsed() == 1 && !battle.attacker->Modes( Battle::SP_CURSE ), "Anti-Magic can clear a debuff without an enemy hero" );
            }
        }
        prepare( "version: 1\nunits:\n  cyclops:\n    spellcasting:\n      spell: antimagic\n      self_only: true\n  titan:\n    speed: 9\nspell_overrides:\n  arrow:\n    power_multiplier: 100\n" );
        {
            Players::Get( PlayerColor::RED )->SetControl( CONTROL_HUMAN ); Settings::Get().setBattleAutoSpellcast( true );
            Heroes enemy( Heroes::ALAMAR, Race::WRLK ); enemy.SetColor( PlayerColor::RED ); enemy.SpellBookDeactivate(); enemy.SpellBookActivate(); enemy.AppendSpellToBook( Spell::ARROW, true );
            enemy.SetSpellPoints( Spell( Spell::ARROW ).spellPoints( &enemy ) ); enemy.GetArmy().Reset(); enemy.GetArmy().GetTroop( 0 )->Set( Monster::TITAN, 1 );
            Army blue; blue.SetColor( PlayerColor::BLUE ); blue.GetTroop( 0 )->Set( Monster::CYCLOPS, 10 ); Rand::PCG32 random( 17 );
            Battle::Arena arena( blue, enemy.GetArmy(), 0, false, random ); clearBoard();
            auto * cyclops = arena.getAttackingForce().at( 0 ); cyclops->SetPosition( 46 ); arena.getDefendingForce().at( 0 )->SetPosition( 54 ); arena.Turns();
            check( enemy.GetSpellPoints() == 0 && arena.hasUsedDangerousMagic( PlayerColor::RED ) && !arena.hasUsedDangerousMagic( PlayerColor::BLUE ), "dangerous magic is remembered for the side that cast it" );
            check( cyclops->getSpellcastsUsed() == 1, "proven dangerous enemy magic can justify Anti-Magic after the enemy spends its last mana" );
        }
        prepare( fixture + "    on_hit_spells:\n      bloodlust:\n        chance: 100\n" );
        {
            Duel battle( Monster::PEASANT, 10 ); battle.attack();
            check( battle.attacker->Modes( Battle::SP_BLOODLUST ) && battle.attacker->GetAffectedDuration( Battle::SP_BLOODLUST ) == 3,
                   "a friendly Bloodlust attack proc buffs the attacker" );
        }
    }

    void preAttackBloodlust()
    {
        const std::string rules = fixture + "  ogre_lord:\n    attack: 5\n    damage_min: 10\n    damage_max: 10\n    hit_points: 1000\n    on_hit_spells:\n      bloodlust:\n";
        setup( rules + "        chance: 100\n" );
        {
            Duel battle( Monster::OGRE_LORD, 10 );
            const auto hp = battle.defender->GetHitPoints(); battle.attack();
            check( hp - battle.defender->GetHitPoints() == 170 && battle.attacker->Modes( Battle::SP_BLOODLUST ), "first successful Ogre Bloodlust proc boosts the triggering strike" );
            check( battle.attacker->GetAffectedDuration( Battle::SP_BLOODLUST ) == 3, "first Bloodlust proc gets its full duration" );
            battle.attacker->NewTurn();
            check( battle.attacker->GetAffectedDuration( Battle::SP_BLOODLUST ) == 2, "Bloodlust duration ticks down" );
            const auto secondHP = battle.defender->GetHitPoints(); battle.attack();
            check( secondHP - battle.defender->GetHitPoints() == 170 && battle.attacker->GetAffectedDuration( Battle::SP_BLOODLUST ) == 3, "repeated proc refreshes duration without stacking attack bonuses" );
        }
        {
            Duel battle( Monster::ORC, 1, Monster::OGRE_LORD, 10 ); battle.defender->ResetModes( Battle::TR_RETALIATED );
            const auto hp = battle.attacker->GetHitPoints(); battle.attack();
            check( hp - battle.attacker->GetHitPoints() == 170 && battle.defender->Modes( Battle::SP_BLOODLUST ), "Bloodlust also boosts the retaliation that triggers it" );
        }
        setup( rules + "        chance: 0\n" );
        {
            Duel battle( Monster::OGRE_LORD, 10 ); const auto hp = battle.defender->GetHitPoints(); battle.attack();
            check( hp - battle.defender->GetHitPoints() == 140 && !battle.attacker->Modes( Battle::SP_BLOODLUST ), "failed proc leaves normal attack damage" );
            Battle::TargetInfo info( battle.attacker ); battle.attacker->ApplySpell( Spell::BLOODLUST, nullptr, info ); battle.attacker->NewTurn(); battle.attack();
            check( battle.attacker->GetAffectedDuration( Battle::SP_BLOODLUST ) == 2, "failed proc does not refresh existing Bloodlust" );
        }
        // Self-buff timing belongs to the modular proc, not to the Ogre's creature ID.
        setup( fixture + "    on_hit_spells:\n      bloodlust:\n        chance: 100\n" );
        {
            Duel battle( Monster::PEASANT, 10 ); const auto hp = battle.defender->GetHitPoints(); battle.attack();
            check( hp - battle.defender->GetHitPoints() == 13, "a Peasant's first Bloodlust proc also boosts its triggering attack" );
        }
        setup( rules + "        chance: 50\n    evil_eye:\n      chance: 50\n      creatures_per_kill: 5\n" );
        bool sawBloodlust = false, sawEye = false;
        for ( int seed = 0; seed < 32; ++seed ) {
            Duel battle( Monster::OGRE_LORD, 10 ); battle.random = Rand::PCG32( seed ); battle.attack();
            const bool bloodlust = battle.attacker->Modes( Battle::SP_BLOODLUST );
            const bool eye = battle.defender->GetCount() < 100;
            check( bloodlust != eye, "pre-attack Bloodlust and post-attack Evil Eye remain mutually exclusive on one roll" );
            sawBloodlust = sawBloodlust || bloodlust; sawEye = sawEye || eye;
        }
        check( sawBloodlust && sawEye, "both exclusive outcomes were exercised" );
    }

    void earlyBlessChoices()
    {
        const std::string rules = "version: 1\nunits:\n  greater_druid:\n    spellcasting:\n      spell: bless\n      casts: 3\n      duration: 3\n";
        const auto prepare = [&]( const std::string & extra = "" ) {
            setup( rules + extra ); Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
            for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) Players::Get( color )->SetControl( CONTROL_AI );
        };
        const auto clearBoard = [] { for ( auto & cell : *Battle::Arena::GetBoard() ) cell.SetObject( 0 ); };
        prepare();
        {
            Duel battle( Monster::GREATER_DRUID, 10, Monster::PEASANT, 1000 ); clearBoard(); battle.defender->SetPosition( 54 );
            battle.arena->Turns();
            check( battle.attacker->getSpellcastsUsed() == 1 && battle.attacker->Modes( Battle::SP_BLESS ), "Greater Druids prepare self-Bless on the opening turn while melee enemies are distant" );
            battle.arena->Turns();
            check( battle.attacker->getSpellcastsUsed() == 1, "early Bless is not refreshed while still active" );
        }
        prepare();
        {
            Duel battle( Monster::GREATER_DRUID, 10, Monster::PEASANT, 1000, Monster::ARCHER, 40 ); clearBoard(); battle.defender->SetPosition( 54 );
            auto * ally = battle.arena->getAttackingForce().at( 1 ); ally->SetPosition( 0 ); battle.arena->Turns();
            check( battle.attacker->getSpellcastsUsed() == 1 && ally->Modes( Battle::SP_BLESS ) && !battle.attacker->Modes( Battle::SP_BLESS ), "opening Bless favors an allied shooter with a larger damage gain" );
        }
        prepare( "    damage_min: 8\n    damage_max: 8\n" );
        {
            Duel battle( Monster::GREATER_DRUID, 10, Monster::PEASANT, 1000 ); clearBoard(); battle.defender->SetPosition( 54 ); battle.arena->Turns();
            check( battle.attacker->getSpellcastsUsed() == 0, "fixed-damage shooters do not cast pointless preparation Bless" );
        }
        prepare();
        {
            Duel battle( Monster::GREATER_DRUID, 10, Monster::PEASANT, 1 ); clearBoard(); battle.defender->SetPosition( 54 ); battle.arena->Turns();
            check( battle.attacker->getSpellcastsUsed() == 0 && !battle.defender->isValid(), "a finishing shot takes priority over early Bless" );
        }
        prepare();
        {
            Duel battle( Monster::GREATER_DRUID, 10, Monster::ORC, 1, Monster::UNKNOWN, 10, Monster::PEASANT, 1000 ); clearBoard(); battle.defender->SetPosition( 54 );
            battle.arena->getDefendingForce().at( 1 )->SetPosition( 76 ); battle.arena->Turns();
            check( battle.attacker->getSpellcastsUsed() == 0, "preparation preference does not displace an available kill shot in a larger battle" );
        }
        prepare();
        {
            Duel battle( Monster::GREATER_DRUID, 10, Monster::PEASANT, 1000 ); clearBoard(); battle.defender->SetPosition( 49 ); battle.arena->Turns();
            check( battle.attacker->getSpellcastsUsed() == 0, "imminent melee does not receive the opening Bless preference" );
        }
    }

    void aiRestorationChoices()
    {
        const std::string yaml = "version: 1\nunits:\n  power_lich:\n    spellcasting:\n      spell: animate_dead\n      creatures_per_power: 5\n      max_power: 10\n  archmage:\n    defense: 10\n";
        const auto prepare = [&yaml] {
            setup( yaml );
            Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
            for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) Players::Get( color )->SetControl( CONTROL_AI );
        };
        const auto clearBoard = [] { for ( auto & cell : *Battle::Arena::GetBoard() ) cell.SetObject( 0 ); };
        prepare();
        {
            Duel battle( Monster::POWER_LICH, 10, Monster::ARCHMAGE, 10, Monster::SKELETON, 100 ); clearBoard();
            battle.defender->SetPosition( 54 ); battle.defender->SetModes( Battle::SP_PARALYZE );
            auto * skeletons = battle.arena->getAttackingForce().at( 1 ); skeletons->SetPosition( 0 ); battle.hurt( *skeletons, 100 );
            check( skeletons->GetCount() == 75 && battle.attacker->getActiveSpellPower() == 2, "fixture offers exactly 25 restored skeletons" );
            const auto enemyHP = battle.defender->GetHitPoints();
            battle.arena->Turns();
            check( battle.attacker->getSpellcastsUsed() == 0 && battle.defender->GetHitPoints() < enemyHP,
                   "ten Power Liches shoot Archmagi with +2 defense instead of raising distant skeletons" );
        }
        for ( const bool slowed : { false, true } ) {
            prepare();
            Army blue, red; blue.SetColor( PlayerColor::BLUE ); red.SetColor( PlayerColor::RED );
            blue.GetTroop( 0 )->Set( Monster::POWER_LICH, 10 ); blue.GetTroop( 1 )->Set( Monster::SKELETON, 100 ); blue.GetTroop( 2 )->Set( Monster::SKELETON, 100 );
            red.GetTroop( 0 )->Set( Monster::PEASANT, 1 ); Rand::PCG32 random( 17 ); Battle::Arena arena( blue, red, 0, false, random ); clearBoard();
            auto * liches = arena.getAttackingForce().at( 0 ); auto * delayed = arena.getAttackingForce().at( 1 ); auto * ready = arena.getAttackingForce().at( 2 );
            liches->SetPosition( 46 ); delayed->SetPosition( slowed ? 50 : 0 ); ready->SetPosition( slowed ? 51 : 53 );
            auto * enemy = arena.getDefendingForce().at( 0 ); enemy->SetPosition( 54 ); enemy->SetModes( Battle::SP_PARALYZE );
            uint32_t killed = 0; delayed->ApplyDamage( *enemy, 100, killed, nullptr ); ready->ApplyDamage( *enemy, 100, killed, nullptr );
            if ( slowed ) { Battle::TargetInfo info( delayed ); delayed->ApplySpell( Spell::SLOW, nullptr, info ); }
            arena.Turns();
            check( liches->getSpellcastsUsed() == 1 && delayed->GetCount() == 75 && ready->GetCount() == 100,
                   "Animate Dead favors an equal-value stack that can contribute sooner, including mobility penalties" );
        }
        for ( const bool blocked : { false, true } ) {
            prepare();
            Duel battle( Monster::POWER_LICH, 10, Monster::ARCHMAGE, 1, Monster::LICH, 10 ); clearBoard();
            battle.defender->SetPosition( blocked ? 51 : 54 ); battle.defender->SetModes( Battle::SP_PARALYZE );
            auto * corpse = battle.arena->getAttackingForce().at( 1 ); corpse->SetPosition( 50 ); battle.hurt( *corpse, corpse->GetHitPoints() );
            check( !corpse->isValid() && corpse->isArchers(), "crash fixture is a dead ranged stack" );
            battle.arena->Turns();
            check( battle.attacker->getSpellcastsUsed() == 1 && corpse->isValid(), "AI safely evaluates and resurrects a dead shooter, blocked or unblocked" );
        }
        prepare();
        {
            Duel battle( Monster::POWER_LICH, 10, Monster::ARCHMAGE, 1, Monster::BONE_DRAGON, 1 ); clearBoard();
            battle.defender->SetPosition( 54 ); battle.defender->SetModes( Battle::SP_PARALYZE );
            auto * dragon = battle.arena->getAttackingForce().at( 1 ); dragon->SetPosition( 52 ); battle.hurt( *dragon, dragon->GetHitPoints() );
            battle.arena->Turns();
            check( battle.attacker->getSpellcastsUsed() == 1 && dragon->isValid(), "Power Liches still favor meaningful resurrection of a valuable frontline creature" );
        }
    }

    void battleSpellCostReduction()
    {
        setup( fheroes2ex::resolveRulesYamlFile( FHEROES2EX_SOURCE_DIR "/rulesets/exRebalance.yaml" ) );
        const Spell fireball( Spell::FIREBALL );
        const Spell magicArrow( Spell::ARROW );
        const Spell scry( Spell::SCRY );

        const std::pair<int, int> startingStacks[] = { { Monster::MAGE, Monster::UNKNOWN }, { Monster::ARCHMAGE, Monster::UNKNOWN },
                                                       { Monster::ARCHMAGE, Monster::MAGE }, { Monster::MAGE, Monster::MAGE } };
        for ( const auto & [unit, ally] : startingStacks ) {
            Heroes caster( Heroes::SIRGALLANTH, Race::KNGT );
            Heroes enemy( Heroes::ALAMAR, Race::WRLK );
            caster.SetColor( PlayerColor::BLUE );
            enemy.SetColor( PlayerColor::RED );
            caster.GetArmy().Reset();
            caster.GetArmy().GetTroop( 0 )->Set( unit, 5 );
            caster.GetArmy().GetTroop( 1 )->Set( Monster::PEASANT, 5 );
            if ( ally != Monster::UNKNOWN ) {
                caster.GetArmy().GetTroop( 2 )->Set( ally, 5 );
            }
            enemy.GetArmy().Reset();
            enemy.GetArmy().GetTroop( 0 )->Set( Monster::ORC, 10 );

            check( fireball.spellPoints( &caster ) == fireball.spellPoints(), "The army reduction is battle-only" );
            Rand::PCG32 random( 19 );
            Battle::Arena arena( caster.GetArmy(), enemy.GetArmy(), 0, false, random );
            check( fireball.spellPoints( &caster ) == fireball.spellPoints() - 2, "Both types provide the same 2 MP discount, without stacking" );
            check( fireball.spellPoints( &enemy ) == fireball.spellPoints() && scry.spellPoints( &caster ) == scry.spellPoints(),
                   "The discount only applies to the commanding hero's combat spells" );

            auto & force = arena.getAttackingForce();
            for ( Battle::Unit * stack : force ) {
                if ( stack->isMonster( Monster::MAGE ) || stack->isMonster( Monster::ARCHMAGE ) ) {
                    uint32_t killed = 0;
                    stack->ApplyDamage( *arena.getDefendingForce().at( 0 ), stack->GetHitPoints(), killed, nullptr );
                    check( !stack->isValid(), "The supporting stack is dead" );
                }
            }
            check( fireball.spellPoints( &caster ) == fireball.spellPoints() - 2, "The discount survives the loss of every supporting stack" );
            caster.SetSpellPoints( 1 );
            check( magicArrow.spellPoints( &caster ) == 1 && caster.HaveSpellPoints( magicArrow ), "Low-cost spells can be paid at 1 MP" );
            caster.SpellCasted( magicArrow );
            check( caster.GetSpellPoints() == 0, "Casting spends the discounted mana cost" );
        }
    }

    void openingCharges()
    {
        const auto checkCharge = []( const Battle::Unit & unit, const uint32_t duration ) {
            for ( const auto mode : { Battle::SP_HASTE, Battle::SP_BLOODLUST, Battle::SP_STONESKIN } ) {
                check( unit.GetAffectedDuration( mode ) == duration, "Charge grants all three buffs for exactly the requested rounds" );
            }
        };
        const auto prepare = []() { setup( fheroes2ex::resolveRulesYamlFile( FHEROES2EX_SOURCE_DIR "/rulesets/exRebalance.yaml" ) ); };
        {
            prepare();
            Heroes hero( Heroes::SIRGALLANTH, Race::KNGT );
            hero.SetColor( PlayerColor::BLUE );
            hero.SetSpellPoints( 0 );
            hero.GetBagArtifacts().PushArtifact( Artifact::ENCHANTED_HOURGLASS );
            hero.GetBagArtifacts().PushArtifact( Artifact::WIZARD_HAT );
            hero.GetArmy().Reset();
            hero.GetArmy().GetTroop( 0 )->Set( Monster::CAVALRY, 10 );
            hero.GetArmy().GetTroop( 1 )->Set( Monster::CHAMPION, 10 );
            hero.GetArmy().GetTroop( 2 )->Set( Monster::NOMAD, 10 );
            hero.GetArmy().GetTroop( 3 )->Set( Monster::ARCHER, 10 );
            Army enemy;
            enemy.SetColor( PlayerColor::RED );
            enemy.GetTroop( 0 )->Set( Monster::CHAMPION, 10 );
            Rand::PCG32 random( 19 );
            Battle::Arena arena( hero.GetArmy(), enemy, 0, false, random );
            auto & army = arena.getAttackingForce();
            const auto attack = army.at( 0 )->GetAttack(), defense = army.at( 0 )->GetDefense();
            const auto speed = army.at( 0 )->GetSpeed( true, false );
            army.NewTurn();
            arena.getDefendingForce().NewTurn();
            arena.applyOpeningUnitBuffs();
            checkCharge( *army.at( 0 ), 1 );
            checkCharge( *army.at( 1 ), 1 );
            checkCharge( *army.at( 2 ), 0 );
            checkCharge( *army.at( 3 ), 0 );
            checkCharge( *arena.getDefendingForce().at( 0 ), 0 );
            check( army.at( 0 )->GetAttack() == attack + 3 && army.at( 0 )->GetDefense() == defense + 3
                       && army.at( 0 )->GetSpeed( true, false ) == speed + 2, "Charge changes actual combat stats before initiative" );
            check( hero.GetSpellPoints() == 0 && !army.at( 0 )->Modes( Battle::MORALE_GOOD ), "Charge consumes no mana and does not grant an actual morale action" );
            army.at( 0 )->removeAffection( Battle::IS_MAGIC );
            arena.applyOpeningUnitBuffs();
            checkCharge( *army.at( 0 ), 0 );
            check( army.at( 0 )->GetAttack() == attack && army.at( 0 )->GetDefense() == defense, "Charge buffs can be dispelled and do not retrigger" );
            army.NewTurn();
            arena.applyOpeningUnitBuffs();
            for ( const auto * unit : army ) checkCharge( *unit, 0 );
        }
        for ( const bool defendingHero : { false, true } ) {
            prepare();
            Heroes hero( Heroes::SIRGALLANTH, Race::KNGT );
            hero.SetColor( PlayerColor::BLUE );
            hero.GetArmy().Reset();
            hero.GetArmy().GetTroop( 0 )->Set( Monster::CAVALRY, 10 );
            hero.GetArmy().GetTroop( 1 )->Set( Monster::CHAMPION, 10 );
            hero.GetArmy().GetTroop( 2 )->Set( Monster::NOMAD, 10 );
            Army neutral;
            neutral.SetColor( PlayerColor::RED );
            neutral.GetTroop( 0 )->Set( Monster::CAVALRY, 10 );
            neutral.GetTroop( 1 )->Set( Monster::CHAMPION, 10 );
            Army other;
            other.SetColor( PlayerColor::BLUE );
            other.GetTroop( 0 )->Set( Monster::ORC, 10 );
            Rand::PCG32 random( 19 );
            // Neither an attacking neutral army nor a defending hero meets the activation condition.
            Battle::Arena arena( neutral, defendingHero ? hero.GetArmy() : other, 0, false, random );
            arena.applyOpeningUnitBuffs();
            for ( const auto * unit : arena.getAttackingForce() ) checkCharge( *unit, 0 );
            for ( const auto * unit : arena.getDefendingForce() ) checkCharge( *unit, 0 );
        }
        prepare();
        {
            Heroes hero( Heroes::SIRGALLANTH, Race::KNGT ); hero.SetColor( PlayerColor::BLUE );
            hero.GetBagArtifacts().PushArtifact( Artifact::SIEGE_MASTERS_ARSENAL );
            hero.GetArmy().Reset(); hero.GetArmy().GetTroop( 0 )->Set( Monster::CAVALRY, 10 );
            Army enemy; enemy.GetTroop( 0 )->Set( Monster::ORC, 10 );
            Rand::PCG32 random( 17 ); Battle::Arena arena( hero.GetArmy(), enemy, 0, false, random );
            auto * unit = arena.getAttackingForce().at( 0 );
            unit->NewTurn(); unit->applyArtifactBattleBonuses(); arena.applyOpeningUnitBuffs();
            check( unit->GetAffectedDuration( Battle::SP_STONESKIN ) == 10, "Charge does not shorten Arsenal's ten-round Stoneskin" );
            unit->NewTurn();
            check( !unit->Modes( Battle::SP_HASTE | Battle::SP_BLOODLUST ) && unit->GetAffectedDuration( Battle::SP_STONESKIN ) == 9,
                   "only the one-round effects expire on round two" );
        }
        setup( "version: 1\nbans:\n  spells: [haste, bloodlust, stoneskin]\nunits:\n  peasant:\n    opening_buff:\n      name: War Cry\n"
               "      spells: [haste, bloodlust, stoneskin]\n      targets: [orc]\n      duration: 2\n      attacking_hero_only: false\n" );
        {
            Duel battle( Monster::PEASANT, 10, Monster::ORC, 10, Monster::ORC );
            battle.arena->applyOpeningUnitBuffs();
            checkCharge( *battle.arena->getAttackingForce().at( 1 ), 2 );
            checkCharge( *battle.attacker, 0 ); checkCharge( *battle.defender, 0 );
            check( battle.attacker->getSpellcastsUsed() == 0, "opening effects are modular, respect ally target lists, and bypass hero spell bans" );
        }
        prepare();
        RWStreamBuf snapshot; fheroes2ex::saveScenarioRules( snapshot ); Rules::reset(); fheroes2ex::loadScenarioRules( snapshot );
        const auto * champion = Rules::get().unitOverride( Monster::CHAMPION );
        check( !snapshot.fail() && champion && champion->openingBuff && champion->openingBuff->name == "Charge"
                   && champion->openingBuff->selfOnly && champion->openingBuff->spells.size() == 3,
               "Charge configuration survives saved rules" );
        const std::string before = Rules::get().yaml();
        for ( const std::string fragment : { "spells: []", "spells: [fireball]", "spells: [mass_haste]", "spells: [haste, haste]",
                                             "spells: [haste]\n      duration: 0", "spells: [haste]\n      targets: []",
                                             "spells: [haste]\n      targets: [not_a_unit]", "spells: [haste]\n      unknown_field: true" } ) {
            std::string error;
            check( !Rules::loadYaml( "version: 1\nunits:\n  cavalry:\n    opening_buff:\n      " + fragment + '\n', error )
                       && !error.empty() && Rules::get().yaml() == before, "invalid opening abilities reject transactionally" );
        }
        Rules::reset();
        check( !Rules::get().unitOverride( Monster::CAVALRY ) && !Rules::get().unitOverride( Monster::CHAMPION ), "Charge is absent from original rules" );
    }

    void alternateActions()
    {
        const std::string yaml = "version: 1\nbattle:\n  alternate_actions: true\nunits:\n"
            "  archer:\n    attack: 1\n    defense: 1\n    damage_min: 10\n    damage_max: 10\n    hit_points: 1000\n    shots: 2\n    speed: 9\n"
            "  lich:\n    attack: 1\n    defense: 1\n    damage_min: 10\n    damage_max: 10\n    hit_points: 1000\n"
            "  cavalry:\n    defense: 1\n    hit_points: 1000\n"
            "  orc:\n    attack: 1\n    defense: 1\n    damage_min: 1\n    damage_max: 1\n    hit_points: 1000\n"
            "  giant:\n    shots: 2\n";
        setup( yaml );
        {
            Duel battle( Monster::ARCHER, 10 );
            for ( auto & cell : *Battle::Arena::GetBoard() ) cell.SetObject( 0 );
            battle.attacker->SetPosition( 44 ); battle.defender->SetPosition( 48 );
            battle.defender->ResetModes( Battle::TR_RETALIATED );
            const auto ownHP = battle.attacker->GetHitPoints(), enemyHP = battle.defender->GetHitPoints();
            check( battle.attacker->CalculateMinDamage( *battle.defender, Battle::AttackType::MELEE ) == 50
                       && battle.attacker->CalculateMinDamage( *battle.defender, Battle::AttackType::RANGED ) == 100,
                   "alternate melee preview applies shooter penalty before moving" );
            Battle::Command attack( Battle::Command::ATTACK, battle.attacker->GetUID(), battle.defender->GetUID(), 47, 48,
                                    static_cast<int>( Battle::CellDirection::RIGHT ) );
            battle.arena->ApplyAction( attack );
            check( battle.attacker->GetHeadIndex() == 47 && enemyHP - battle.defender->GetHitPoints() == 50
                       && ownHP - battle.attacker->GetHitPoints() == 50 && battle.attacker->GetShots() == 2 && battle.attacker->Modes( Battle::TR_MOVED ),
                   "unblocked shooter can approach, strike in melee, take retaliation, and retain ammunition" );
        }
        {
            Duel battle( Monster::ARCHER, 10 );
            battle.attacker->SetPosition( 44 ); battle.defender->SetPosition( 50 );
            battle.defender->ResetModes( Battle::TR_RETALIATED );
            const auto ownHP = battle.attacker->GetHitPoints(), enemyHP = battle.defender->GetHitPoints();
            Battle::Command attack( Battle::Command::ATTACK, battle.attacker->GetUID(), battle.defender->GetUID(), -1, 50, 0 );
            battle.arena->ApplyAction( attack );
            check( enemyHP - battle.defender->GetHitPoints() == 100 && battle.attacker->GetHitPoints() == ownHP && battle.attacker->GetShots() == 1,
                   "ordinary shot retains full damage, consumes ammunition, and prevents retaliation" );
        }
        {
            Duel battle( Monster::LICH, 10, Monster::CAVALRY, 100, Monster::ORC, 100, Monster::ORC, 100 );
            for ( auto & cell : *Battle::Arena::GetBoard() ) cell.SetObject( 0 );
            battle.attacker->SetPosition( 44 ); battle.defender->SetPosition( 37 );
            auto * ally = battle.arena->getAttackingForce().at( 1 ); ally->SetPosition( 47 );
            auto * other = battle.arena->getDefendingForce().at( 1 ); other->SetPosition( 49 );
            check( battle.defender->GetTailIndex() == 38 && battle.arena->canShootAtCell( *battle.attacker, 48 ), "cloud fixture covers both halves of wide enemy" );
            check( !battle.arena->canShootAtCell( *battle.attacker, 37 ) && !battle.arena->canShootAtCell( *battle.attacker, -1 )
                       && !battle.arena->canShootAtCell( *ally, 48 ), "ground aim rejects occupied/invalid cells and ordinary shooters" );
            const auto hp = battle.defender->GetHitPoints(), allyHP = ally->GetHitPoints(), otherHP = other->GetHitPoints();
            const auto shots = battle.attacker->GetShots();
            Battle::Command cloud( Battle::Command::AREA_SHOT, battle.attacker->GetUID(), 48 );
            const auto seed = cloud.updatePCG32Stream( 1 );
            check( seed != 1 && seed == cloud.updatePCG32Stream( 1 ), "area shot command contributes deterministically to battle random stream" );
            battle.arena->ApplyAction( cloud );
            check( hp - battle.defender->GetHitPoints() == 100 && allyHP - ally->GetHitPoints() == 100 && otherHP - other->GetHitPoints() == 100
                       && battle.attacker->GetShots() == shots - 1 && battle.attacker->GetHeadIndex() == 44,
                   "ground cloud damages neighboring enemies and allies, wide stacks once, without moving" );
            check( !battle.arena->canShootAtCell( *battle.attacker, 48 ), "ground shot spends the unit's action" );
            battle.attacker->NewTurn(); other->SetPosition( 45 );
            check( !battle.arena->canShootAtCell( *battle.attacker, 48 ), "blocked Liches cannot fire at empty cells" );
        }
        {
            Duel battle( Monster::GIANT, 1 );
            battle.attacker->SetPosition( 44 ); battle.defender->SetPosition( 50 );
            check( battle.attacker->isArchers() && battle.attacker->GetShots() == 2, "Giant has two ranged shots" );
            for ( int shot = 0; shot < 2; ++shot ) {
                Battle::Command attack( Battle::Command::ATTACK, battle.attacker->GetUID(), battle.defender->GetUID(), -1, 50, 0 );
                battle.arena->ApplyAction( attack ); battle.attacker->NewTurn();
            }
            check( battle.attacker->GetShots() == 0 && !battle.attacker->isArchers(), "Giant becomes melee-only after using both shots" );
        }
        RWStreamBuf saved; fheroes2ex::saveScenarioRules( saved ); Rules::reset(); fheroes2ex::loadScenarioRules( saved );
        check( !saved.fail() && Rules::get().alternateBattleActions() && Monster( Monster::GIANT ).GetShots() == 2, "alternate actions and Giant ammo survive saved rules" );
        const auto before = Rules::get().yaml();
        for ( const std::string field : { "alternate_actions: 1", "unknown: true" } ) {
            std::string error;
            check( !Rules::loadYaml( "version: 1\nbattle:\n  " + field, error ) && !error.empty() && Rules::get().yaml() == before,
                   "invalid battle configuration rejects transactionally" );
        }
        Rules::reset();
        check( !Rules::get().alternateBattleActions() && Monster( Monster::GIANT ).GetShots() == 0, "original rules restore melee Giants and native controls" );
    }

    void constructsAndUnstoppable()
    {
        setup( fheroes2ex::resolveRulesYamlFile( FHEROES2EX_SOURCE_DIR "/rulesets/exRebalance.yaml" ) );
        for ( const int id : { Monster::GIANT, Monster::TITAN, Monster::IRON_GOLEM, Monster::STEEL_GOLEM, Monster::GARGOYLE } ) {
            const Monster unit( id );
            check( unit.isConstruct() && !unit.isUndead() && !unit.isAffectedByMorale(), "preset assigns living, morale-free Constructs" );
            check( !unit.isAbilityPresent( fheroes2::MonsterAbilityType::MIND_SPELL_IMMUNITY ), "Construct replaces the separate mind immunity flag" );
            for ( const int spell : { Spell::BLIND, Spell::PARALYZE, Spell::BERSERKER, Spell::HYPNOTIZE } ) {
                check( fheroes2::getSpellResistance( id, spell, true, false, true ) == 100,
                       "Construct mind immunity survives Disjunction and legacy bypass flags" );
            }
            check( fheroes2::getSpellResistance( id, Spell::RESURRECTTRUE ) == 0 && fheroes2::getSpellResistance( id, Spell::ANIMATEDEAD ) == 100,
                   "Constructs use Resurrection rather than Animate Dead" );
            const auto descriptions = fheroes2::getMonsterPropertiesDescription( id );
            check( std::count( descriptions.begin(), descriptions.end(), "Construct." ) == 1
                       && std::count( descriptions.begin(), descriptions.end(), "No Morale." ) == 0, "Construct has one compact category description" );
        }
        for ( const int id : { Monster::CRUSADER, Monster::CYCLOPS } ) {
            check( Monster( id ).isAbilityPresent( fheroes2::MonsterAbilityType::UNSTOPPABLE ), "preset enables Unstoppable" );
            for ( const int spell : { Spell::BLIND, Spell::SLOW } ) {
                check( fheroes2::getSpellResistance( id, spell, true, false, true ) == 100, "Unstoppable survives Disjunction and bypass flags" );
            }
            for ( const int spell : { Spell::MASSSLOW, Spell::PARALYZE, Spell::PETRIFY, Spell::BERSERKER, Spell::HYPNOTIZE } ) {
                check( fheroes2::getSpellResistance( id, spell, false, false, true ) == 0, "higher-level disablers can affect Unstoppable creatures" );
            }
            const auto & abilities = fheroes2::getMonsterData( id ).battleStats.abilities;
            check( std::none_of( abilities.begin(), abilities.end(), []( const auto & ability ) {
                return ability.type == fheroes2::MonsterAbilityType::IMMUNE_TO_CERTAIN_SPELL
                       && ( ability.value == Spell::BLIND || ability.value == Spell::SLOW || ability.value == Spell::MASSSLOW );
            } ), "Unstoppable replaces the old individual spell immunities" );
        }
        RWStreamBuf saved;
        fheroes2ex::saveScenarioRules( saved );
        Rules::reset();
        check( !Monster( Monster::GIANT ).isConstruct() && Monster( Monster::GIANT ).isAffectedByMorale()
                   && !Monster( Monster::CYCLOPS ).isAbilityPresent( fheroes2::MonsterAbilityType::UNSTOPPABLE ), "original rules retain original categories" );
        fheroes2ex::loadScenarioRules( saved );
        check( !saved.fail() && Monster( Monster::GIANT ).isConstruct() && Monster( Monster::CYCLOPS ).isAbilityPresent( fheroes2::MonsterAbilityType::UNSTOPPABLE ),
               "new traits survive embedded rules snapshots" );

        setup( "version: 1\nunits:\n  peasant:\n    minimum_morale: 3\n    abilities:\n      construct: true\n  pikeman:\n    abilities:\n      unstoppable: true\n" );
        Army mixed;
        mixed.GetTroop( 0 )->Set( Monster::PEASANT, 10 );
        mixed.GetTroop( 1 )->Set( Monster::PIKEMAN, 10 );
        check( mixed.GetMoraleModificator( nullptr ) == 1 && mixed.GetTroop( 0 )->GetMorale() == 0 && mixed.GetTroop( 1 )->GetMorale() == 1,
               "modular Constructs ignore morale and impose no undead penalty on living allies" );
        check( Monster( Monster::PEASANT ).isConstruct() && fheroes2::getSpellResistance( Monster::PIKEMAN, Spell::BLIND ) == 100,
               "Construct and Unstoppable work on arbitrary creatures" );

        // Recruited Elementals leave targetable corpses, just like Golems and Giants.
        for ( const int id : { Monster::IRON_GOLEM, Monster::GIANT, Monster::EARTH_ELEMENT, Monster::AIR_ELEMENT, Monster::FIRE_ELEMENT, Monster::WATER_ELEMENT } ) {
            setup( fheroes2ex::resolveRulesYamlFile( FHEROES2EX_SOURCE_DIR "/rulesets/exRebalance.yaml" ) );
            Heroes hero( Heroes::MYRA, Race::WZRD );
            hero.SetColor( PlayerColor::BLUE );
            hero.GetArmy().Clean();
            hero.GetArmy().GetTroop( 0 )->Set( id, 10 );
            hero.GetArmy().GetTroop( 1 )->Set( Monster::ARCHER, 10 );
            Army enemy;
            enemy.SetColor( PlayerColor::RED );
            enemy.GetTroop( 0 )->Set( Monster::ORC, 100 );
            Rand::PCG32 random( 77 );
            Battle::Arena arena( hero.GetArmy(), enemy, 0, false, random );
            auto & construct = *arena.getAttackingForce().at( 0 );
            if ( Monster( id ).isElemental() ) {
                check( !construct.isConstruct() && !construct.isAffectedByMorale() && construct.GetMagicResist( Spell::BLIND, nullptr ) == 100,
                       "Elementals keep mind immunity and morale behavior under their own trait" );
            }
            Battle::SpellTestAccess::beginTurn( arena, *arena.getAttackingForce().at( 1 ) );
            const int cell = construct.GetHeadIndex();
            uint32_t killed = 0;
            construct.ApplyDamage( *arena.getDefendingForce().at( 0 ), construct.GetHitPoints(), killed, nullptr );
            Battle::Arena::GetBoard()->removeDeadUnits();
            const auto targets = arena.GetTargetsForSpell( &hero, Spell::RESURRECTTRUE, cell );
            check( !construct.isValid() && targets.size() == 1 && targets.front().defender == &construct,
                   "fully defeated Constructs remain selectable for Resurrection" );
            check( arena.GetTargetsForSpell( &hero, Spell::ANIMATEDEAD, cell ).empty(), "Animate Dead rejects Construct corpses" );
            Battle::TargetInfo impact( &construct );
            check( construct.ApplySpell( Spell::RESURRECTTRUE, &hero, impact, nullptr, 10 ) && construct.isValid(), "Resurrection revives a defeated Construct" );
        }
    }

    void multipleOnHitSpells()
    {
        const std::string effects = "    on_hit_spells:\n      paralyze:\n        chance: 15\n      petrify:\n        chance: 15\n"
                                    "    evil_eye:\n      chance: 10\n      creatures_per_kill: 5\n";
        setup( fixture + effects );
        {
            const auto description = fheroes2::getMonsterPropertiesDescription( Monster::PEASANT );
            check( std::count( description.begin(), description.end(), "On hit (40%): Paralysis, Petrify, or Evil Eye." ) == 1,
                   "the exclusive on-hit roll displays one combined line" );
            Duel battle( Monster::PEASANT, 1 );
            bool paralysis = false, petrify = false, eye = false;
            for ( int turn = 0; turn < 300; ++turn ) {
                battle.attacker->NewTurn(); battle.defender->NewTurn();
                battle.defender->SetModes( Battle::TR_RETALIATED );
                battle.defender->removeAffection( Battle::IS_BAD_MAGIC );
                const auto before = battle.defender->GetCount();
                battle.attack();
                const bool paralyzed = battle.defender->Modes( Battle::SP_PARALYZE );
                const bool petrified = battle.defender->Modes( Battle::SP_STONE );
                const bool killed = battle.defender->GetCount() < before;
                check( static_cast<int>( paralyzed ) + static_cast<int>( petrified ) + static_cast<int>( killed ) <= 1, "one attack cannot trigger two on-hit effects" );
                paralysis |= paralyzed; petrify |= petrified; eye |= killed;
            }
            check( paralysis && petrify && eye, "actual attacks can select either spell or Evil Eye" );
        }
        setup( fixture + effects + "  titan:\n    abilities:\n      construct: true\n      mind_spell_immunity: false\n" );
        {
            Duel battle( Monster::PEASANT, 1, Monster::TITAN, 1000 );
            bool petrify = false;
            for ( int turn = 0; turn < 100; ++turn ) {
                battle.attacker->NewTurn(); battle.defender->NewTurn();
                battle.defender->SetModes( Battle::TR_RETALIATED );
                battle.defender->removeAffection( Battle::IS_BAD_MAGIC );
                battle.attack();
                check( !battle.defender->Modes( Battle::SP_PARALYZE ), "Construct prevents the paralysis branch" );
                petrify |= battle.defender->Modes( Battle::SP_STONE );
            }
            check( petrify, "petrification branch can disable a Construct" );
        }
        setup( fixture + "    on_hit_spells:\n      bloodlust:\n        chance: 50\n        power: 2\n      curse:\n        chance: 50\n        power: 7\n" );
        {
            Duel battle( Monster::PEASANT, 10 );
            check( battle.attacker->getOnHitSpellPower( Spell::BLOODLUST ) == 2 && battle.attacker->getOnHitSpellPower( Spell::CURSE ) == 7,
                   "each on-hit spell uses its own configured power" );
            bool bloodlust = false, curse = false;
            for ( int turn = 0; turn < 100; ++turn ) {
                battle.attacker->NewTurn(); battle.defender->NewTurn();
                battle.attacker->removeAffection( Battle::IS_MAGIC );
                battle.defender->removeAffection( Battle::IS_MAGIC );
                battle.defender->SetModes( Battle::TR_RETALIATED );
                const auto hp = battle.defender->GetHitPoints();
                battle.attack();
                const bool boosted = battle.attacker->Modes( Battle::SP_BLOODLUST );
                const bool cursed = battle.defender->Modes( Battle::SP_CURSE );
                check( boosted != cursed && hp - battle.defender->GetHitPoints() == ( boosted ? 13 : 10 ),
                       "mixed self Bloodlust procs before damage while other spells proc afterward" );
                bloodlust |= boosted; curse |= cursed;
            }
            check( bloodlust && curse, "both mixed timing branches were exercised" );
        }
        RWStreamBuf saved;
        fheroes2ex::saveScenarioRules( saved ); Rules::reset(); fheroes2ex::loadScenarioRules( saved );
        check( !saved.fail() && Rules::get().unitOverride( Monster::PEASANT )->onHitSpells->size() == 2, "multiple on-hit spells survive saves" );
        const auto before = Rules::get().yaml();
        for ( const std::string & invalid : std::vector<std::string>{
              "    on_hit_spells:\n      paralyze:\n        chance: 60\n      petrify:\n        chance: 50\n",
              "    on_hit_spells:\n      scry:\n        chance: 10\n",
              "    on_hit_spells:\n      paralyze:\n        power: 0\n",
              effects + "    on_hit_spell: curse\n",
              "    on_hit_spells:\n      paralyze:\n        chance: 40\n      petrify:\n        chance: 40\n    evil_eye:\n      chance: 30\n      creatures_per_kill: 5\n" } ) {
            std::string error;
            check( !Rules::loadYaml( fixture + invalid, error ) && !error.empty() && Rules::get().yaml() == before,
                   "invalid multi-spell configuration rejects transactionally" );
        }
    }

    void defaultsAndValidation()
    {
        setup( fheroes2ex::resolveRulesYamlFile( FHEROES2EX_SOURCE_DIR "/rulesets/exCasters.yaml" ) );
        check( !Rules::get().extendedArtifactCombinations(), "exCasters disables new artifact recipes" );
        check( Rules::get().alternateBattleActions() && Monster( Monster::GIANT ).GetShots() == 2, "exCasters inherits alternate actions and ranged Giants" );
        for ( const auto unit : { Monster::IRON_GOLEM, Monster::STEEL_GOLEM, Monster::AIR_ELEMENT, Monster::EARTH_ELEMENT, Monster::FIRE_ELEMENT, Monster::WATER_ELEMENT } ) {
            for ( const auto spell : { Spell::BLIND, Spell::PARALYZE, Spell::BERSERKER, Spell::HYPNOTIZE } )
                check( fheroes2::getSpellResistance( unit, spell ) == 100, "Golems and elementals resist mind spells" );
            check( fheroes2::getSpellResistance( unit, Spell::SLOW ) == 0, "mind immunity does not block Slow" );
        }
        check( Monster( Monster::PHOENIX ).isRegenerating() && Rules::get().unitOverride( Monster::PHOENIX )->returning == 10, "preset enables regeneration and Returning 10%" );
        const std::pair<int, uint32_t> casters[] = {
            { Monster::VETERAN_PIKEMAN, 1 }, { Monster::IRON_GOLEM, 3 }, { Monster::STEEL_GOLEM, 3 }, { Monster::ARCHMAGE, 3 },
            { Monster::AIR_ELEMENT, 1 }, { Monster::FIRE_ELEMENT, 3 }, { Monster::WATER_ELEMENT, 3 },
            { Monster::CYCLOPS, 1 }, { Monster::POWER_LICH, 1 }, { Monster::GREATER_DRUID, 3 }, { Monster::UNICORN, 1 }
        };
        for ( const auto & [id, casts] : casters ) {
            const auto * patch = Rules::get().unitOverride( id );
            check( patch && patch->spellcasting && patch->spellcasting->casts == casts && patch->spellcasting->duration == 3, "preset enables requested spellcasters and allowances" );
        }
        const auto * boneDragon = Rules::get().unitOverride( Monster::BONE_DRAGON );
        check( boneDragon && boneDragon->doomChance == 25 && !Monster( Monster::BONE_DRAGON ).isAbilityPresent( fheroes2::MonsterAbilityType::WASTING ),
               "Bone Dragons proc Doom at 25% and lose Wasting" );
        const auto * mutant = Rules::get().unitOverride( Monster::MUTANT_ZOMBIE );
        check( mutant && mutant->wasting && mutant->wasting->chance == 40 && mutant->wasting->attackReduction == 2 && mutant->wasting->defenseReduction == 2,
               "Mutant Zombie Wasting applies two points of Attack and Defense reduction" );
        const auto * ogre = Rules::get().unitOverride( Monster::OGRE_LORD );
        check( ogre && !ogre->spellcasting && ogre->onHitSpells && ogre->onHitSpells->count( Spell::BLOODLUST ) && ogre->onHitSpells->at( Spell::BLOODLUST ).chance == 30, "Ogre Lords have a 30% Bloodlust proc instead of an active cast" );
        RWStreamBuf saved; fheroes2ex::saveScenarioRules( saved ); Rules::reset(); fheroes2ex::loadScenarioRules( saved );
        check( !saved.fail() && Monster( Monster::PHOENIX ).isRegenerating(), "new traits survive saved rules" );
        check( Rules::get().unitOverride( Monster::VETERAN_PIKEMAN )->spellcasting->protect
               && Rules::get().unitOverride( Monster::POWER_LICH )->spellcasting->creaturesPerPower == 5, "spellcasting survives saved rules" );
        const auto before = Rules::get().yaml();
        const std::string invalid[] = {
            fixture + "    abilities:\n      flying: true\n", fixture + "    abilities:\n      two_cell_melee_attack: true\n",
            fixture + "    abilities:\n      double_shooting: true\n", fixture + "    shots: 1\n", fixture + "    returning: 101\n", fixture + "    doom_chance: 101\n",
            fixture + "    on_hit_spells:\n      view_resources:\n        chance: 100\n", fixture + "    on_hit_spells:\n      curse:\n        power: 0\n"
        };
        for ( const auto & yaml : invalid ) {
            std::string error; check( !Rules::loadYaml( yaml, error ) && !error.empty() && Rules::get().yaml() == before, "invalid context or animation-bound role change rejects transactionally" );
        }
        Rules::reset();
        check( fheroes2::getSpellResistance( Monster::IRON_GOLEM, Spell::BLIND ) == 0
                   && fheroes2::getSpellResistance( Monster::STEEL_GOLEM, Spell::BLIND ) == 0
                   && fheroes2::getSpellResistance( Monster::EARTH_ELEMENT, Spell::BLIND ) == 100,
               "original rules retain native Golem vulnerabilities and elemental mind immunity" );
        check( !Monster( Monster::PHOENIX ).isRegenerating() && !Monster( Monster::PHOENIX ).isAbilityPresent( fheroes2::MonsterAbilityType::RETURNING ), "original rules restore original Phoenix" );
    }
}

int main()
{
    try { nonNativeTraits(); doomOnHit(); phantomDodge(); suspensionBlocksSplash(); spellProcs(); returningAndRecovery(); alliedSpellcasting(); aiSpellDecisions(); conditionalSpellcasting(); preAttackBloodlust(); earlyBlessChoices(); aiRestorationChoices(); battleSpellCostReduction(); openingCharges(); alternateActions(); constructsAndUnstoppable(); multipleOnHitSpells(); defaultsAndValidation(); std::cout << "Modular ability regressions passed\n"; return 0; }
    catch ( const std::exception & error ) { std::cerr << error.what() << '\n'; return 1; }
}
