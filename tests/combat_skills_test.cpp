// fheroes2ex: combat skill multiplication, availability and persistence. GPL-2.0-or-later.
#include <algorithm>
#include <cmath>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>

#include "ai_battle.h"
#include "ai_planner.h"
#include "battle_arena.h"
#include "battle_army.h"
#include "battle_board.h"
#include "battle_command.h"
#include "battle_spell_test_access.h"
#include "battle_tower.h"
#include "battle_troop.h"
#include "castle.h"
#include "game_static.h"
#include "ground.h"
#include "hero_class.h"
#include "heroes.h"
#include "mageguild.h"
#include "players.h"
#include "race.h"
#include "rand.h"
#include "scenario_rules.h"
#include "serialize.h"
#include "settings.h"
#include "skill.h"
#include "spell.h"
#include "spell_info.h"
#include "speed.h"
#include "world.h"

namespace
{
    using Rules = fheroes2ex::ScenarioRules;
    constexpr int armorer = Skill::Secondary::ARMORER, offense = Skill::Secondary::OFFENSE, healing = Skill::Secondary::HEALING;
    void check( const bool condition, const char * message )
    {
        if ( !condition ) throw std::runtime_error( message );
    }
    void enable()
    {
        std::string error;
        check( Rules::loadYaml( "version: 1\nskills:\n  armorer:\n    enabled: true\n  offense:\n    enabled: true\n  healing:\n    enabled: true\n", error ), error.c_str() );
    }
    void skill( Heroes & hero, const int id, const int level )
    {
        if ( level == 0 ) {
            if ( auto * existing = hero.GetSecondarySkills().FindSkill( id ) ) existing->Reset();
        }
        else hero.GetSecondarySkills().AddSkill( { id, level } );
    }
    struct Fixture
    {
        Heroes attacker{ Heroes::SIRGALLANTH, Race::KNGT }, defender{ Heroes::LORDKILBURN, Race::KNGT };
        Rand::PCG32 random{ 43 };
        explicit Fixture( const int creature )
        {
            world.generateBattleOnlyMap( Maps::Ground::GRASS );
            Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
            for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) Players::Get( color )->SetControl( CONTROL_AI );
            enable();
            attacker.SetColor( PlayerColor::BLUE ); defender.SetColor( PlayerColor::RED );
            attacker.GetArmy().Clean(); defender.GetArmy().Clean();
            attacker.GetArmy().GetTroop( 0 )->Set( creature, 100 );
            defender.GetArmy().GetTroop( 0 )->Set( creature, 100 );
            const int difference = static_cast<int>( attacker.GetArmy().GetTroop( 0 )->GetAttack() )
                                   - static_cast<int>( defender.GetArmy().GetTroop( 0 )->GetDefense() );
            for ( int i = 0; i < std::abs( difference ); ++i ) {
                if ( difference > 0 ) defender.IncreasePrimarySkill( Skill::Primary::DEFENSE );
                else attacker.IncreasePrimarySkill( Skill::Primary::ATTACK );
            }
        }
    };
    void multiplication()
    {
        Fixture fixture( Monster::SWORDSMAN );
        Battle::Arena arena( fixture.attacker.GetArmy(), fixture.defender.GetArmy(), 0, false, fixture.random );
        auto & attacker = *arena.getAttackingForce().at( 0 );
        auto & defender = *arena.getDefendingForce().at( 0 );
        check( attacker.GetAttack() == defender.GetDefense(), "equal Attack and Defense fixture" );
        for ( int o = 0; o <= 3; ++o ) {
            for ( int a = 0; a <= 3; ++a ) {
                skill( fixture.attacker, offense, o ); skill( fixture.defender, armorer, a );
                const uint32_t expected = 10000 * ( 100 + o * 10 ) * ( 100 - a * 5 ) / 10000;
                check( attacker.CalculateDamageUnit( defender, 10000, Battle::AttackType::MELEE ) == expected,
                       "all Offense/Armorer levels multiply independently" );
                check( attacker.CalculateMinDamage( defender ) <= attacker.GetDamage( defender, fixture.random )
                           && attacker.GetDamage( defender, fixture.random ) <= attacker.CalculateMaxDamage( defender ),
                       "damage roll and preview use the same bounds" );
            }
        }
        skill( fixture.attacker, offense, 0 ); skill( fixture.defender, armorer, 0 );
        const uint32_t retaliation = defender.CalculateDamageUnit( attacker, 10000, Battle::AttackType::MELEE );
        skill( fixture.defender, offense, 3 );
        check( defender.CalculateDamageUnit( attacker, 10000, Battle::AttackType::MELEE ) == retaliation * 130 / 100,
               "retaliation receives the retaliating hero's Offense" );
        const auto estimatedRetaliation = defender.EstimateRetaliatoryDamage( 0, &attacker );
        skill( fixture.attacker, armorer, 3 );
        check( defender.EstimateRetaliatoryDamage( 0, &attacker ) == estimatedRetaliation * 85 / 100,
               "AI retaliation estimates include the attacked hero's Armorer" );
        for ( int i = 0; i < 30; ++i ) fixture.attacker.IncreasePrimarySkill( Skill::Primary::ATTACK );
        skill( fixture.attacker, offense, 3 );
        check( attacker.CalculateDamageUnit( defender, 10000 ) == 39000, "Offense remains effective beyond Attack's 3x cap" );
        skill( fixture.defender, armorer, 3 );
        check( attacker.CalculateDamageUnit( defender, 10000 ) == 33150, "Armorer multiplies after the capped Attack bonus" );
        check( attacker.CalculateDamageUnit( defender, 0 ) == 1, "physical damage retains its minimum of one" );
    }
    void rangedAndSpells()
    {
        Fixture fixture( Monster::ARCHER );
        Battle::Arena arena( fixture.attacker.GetArmy(), fixture.defender.GetArmy(), 0, false, fixture.random );
        auto & attacker = *arena.getAttackingForce().at( 0 );
        auto & defender = *arena.getDefendingForce().at( 0 );
        skill( fixture.attacker, Skill::Secondary::ARCHERY, 3 );
        skill( fixture.attacker, offense, 3 ); skill( fixture.defender, armorer, 3 );
        check( defender.applyOpeningBuff( Spell::SHIELD, 10 ), "apply Shield" );
        check( attacker.CalculateDamageUnit( defender, 10000, Battle::AttackType::RANGED ) == 6375,
               "Expert Archery versus Expert Armorer and Shield is exactly 63.75 percent" );
        check( attacker.CalculateDamageUnit( defender, 10000, Battle::AttackType::MELEE ) == 5525,
               "a shooter's alternate melee uses Offense and its melee penalty, without Archery or Shield" );

        skill( fixture.defender, armorer, 0 );
        const uint32_t spellBase = defender.CalculateSpellDamage( Spell::LIGHTNINGBOLT, 10, &fixture.attacker, 0, false );
        for ( int a = 1; a <= 3; ++a ) {
            skill( fixture.defender, armorer, a );
            check( defender.CalculateSpellDamage( Spell::LIGHTNINGBOLT, 10, &fixture.attacker, 0, false ) == spellBase,
                   "Armorer leaves direct spell damage alone at every mastery" );
        }
        check( defender.CalculateSpellDamage( Spell::LIGHTNINGBOLT, 10, &fixture.attacker, 0, true ) == spellBase,
               "ignoring the defending hero does not change unprotected spell damage" );
        Battle::TargetInfo target( &defender );
        check( defender.ApplySpell( Spell::RESISTAIR, &fixture.defender, target, nullptr, 10, 10 ), "apply Resist Air" );
        check( defender.CalculateSpellDamage( Spell::LIGHTNINGBOLT, 10, &fixture.attacker, 0, false ) == spellBase / 4,
               "elemental resistance still applies to direct spell damage" );
        check( defender.ApplySpell( Spell::DISJUNCTION, &fixture.attacker, target ), "Disjunction strips the spell defenses" );
        check( defender.CalculateSpellDamage( Spell::LIGHTNINGBOLT, 10, &fixture.attacker, 0, false ) == spellBase,
               "Disjunction restores full spell damage" );

        Castle castle( 2, 2, Race::KNGT );
        Battle::Tower tower( castle, Battle::TowerType::TWR_CENTER, 999 );
        tower.SetArmy( fixture.attacker.GetArmy() );
        skill( fixture.defender, armorer, 0 );
        const uint32_t towerBase = tower.CalculateDamageUnit( defender, 10000 );
        skill( fixture.defender, armorer, 3 );
        check( tower.CalculateDamageUnit( defender, 10000 ) == towerBase * 85 / 100, "Armorer reduces tower shots" );
        Rules::reset();
        check( attacker.CalculateDamageUnit( defender, 10000, Battle::AttackType::MELEE ) == 5525
                   && tower.CalculateDamageUnit( defender, 10000 ) == towerBase * 85 / 100,
               "explicitly assigned Offense and Armorer work under Original rules" );
    }
    void healingSpells()
    {
        Fixture fixture( Monster::GIANT );
        fixture.attacker.GetArmy().GetTroop( 1 )->Set( Monster::SKELETON, 100 );
        auto & hero = fixture.attacker;
        const uint32_t effectiveness[] = { 0, 10, 20, 25 };
        const uint32_t discount[] = { 0, 0, 30, 50 };
        constexpr uint32_t power = 4;

        for ( int level = Skill::Level::NONE; level <= Skill::Level::EXPERT; ++level ) {
            skill( hero, healing, level );
            for ( const int id : { Spell::CURE, Spell::MASSCURE, Spell::ANIMATEDEAD, Spell::RESURRECT, Spell::RESURRECTTRUE } ) {
                const Spell spell( id );
                Battle::Arena arena( hero.GetArmy(), fixture.defender.GetArmy(), 0, false, fixture.random );
                auto & unit = *arena.getAttackingForce().at( id == Spell::ANIMATEDEAD ? 1 : 0 );
                auto & enemy = *arena.getDefendingForce().at( 0 );
                const uint32_t baseHP = ( spell.isRestore() ? spell.Restore() : spell.Resurrect() ) * power;
                const uint32_t mana = spell.spellPoints() * ( 100 - discount[level] ) / 100;
                check( spell.spellPoints( &hero ) == mana, "Healing applies the mana discount only at Advanced and Expert" );
                hero.SetSpellPoints( 99 );
                hero.SpellCasted( spell );
                check( hero.GetSpellPoints() == 99 - mana, "casting spends the discounted mana" );

                uint32_t killed = 0;
                unit.ApplyDamage( enemy, spell.isRestore() ? 100 : 275, killed, nullptr );
                const uint32_t woundedHP = unit.GetHitPoints();
                Battle::TargetInfo target( &unit );
                check( unit.ApplySpell( spell, &hero, target, nullptr, power ), "hero can cast the healing or raising spell" );
                const uint32_t expectedHP = baseHP * ( 100 + effectiveness[level] ) / 100;
                const uint32_t restoredHP = unit.GetHitPoints() - woundedHP;
                if ( restoredHP != expectedHP ) {
                    throw std::runtime_error( std::string( spell.GetName() ) + " restored " + std::to_string( restoredHP ) + " HP instead of "
                                              + std::to_string( expectedHP ) + " at Healing mastery " + std::to_string( level ) );
                }
            }
        }

        check( fheroes2::getHPRestorePoints( Spell::CURE, power, nullptr ) == Spell( Spell::CURE ).Restore() * power,
               "unit-cast Cure uses its original effectiveness" );
        check( Spell( Spell::BLESS ).spellPoints( &hero ) == Spell( Spell::BLESS ).spellPoints(), "Healing leaves other spell costs alone" );
        hero.GetBagArtifacts().PushArtifact( Artifact::ANKH );
        check( fheroes2::getResurrectPoints( Spell::RESURRECTTRUE, power, &hero ) == Spell( Spell::RESURRECTTRUE ).Resurrect() * power * 250 / 100,
               "Expert Healing multiplies with the Ankh's resurrection bonus" );
    }

    void regenerationAndOverhealing()
    {
        Fixture fixture( Monster::GIANT );
        std::string error;
        check( Rules::loadYaml( "version: 1\nunits:\n  giant:\n    hit_points: 100\n  phoenix:\n    abilities:\n      regeneration: true\n"
                               "spell_overrides:\n  cure:\n    power_multiplier: 4\n", error ),
               error.c_str() );
        auto & hero = fixture.attacker;
        hero.GetArmy().GetTroop( 0 )->Set( Monster::GIANT, 2 );
        hero.GetArmy().GetTroop( 1 )->Set( Monster::PHOENIX, 1 );
        hero.GetArmy().GetTroop( 2 )->Set( Monster::TROLL, 1 );
        hero.GetBagArtifacts().PushArtifact( Artifact::WIZARD_HAT );
        const Spell regeneration( Spell::REGENERATION );
        check( regeneration.Level() == 5 && regeneration.spellPoints( &hero ) == 15 && regeneration.isSingleTarget() && regeneration.isApplyToFriends(),
               "Regeneration is a level 5 allied spell costing 15 mana" );

        Battle::Arena arena( hero.GetArmy(), fixture.defender.GetArmy(), 0, false, fixture.random );
        auto & giant = *arena.getAttackingForce().at( 0 );
        auto & phoenix = *arena.getAttackingForce().at( 1 );
        auto & troll = *arena.getAttackingForce().at( 2 );
        auto & enemy = *arena.getDefendingForce().at( 0 );
        Battle::TargetInfo giantTarget( &giant );
        check( !enemy.AllowApplySpell( regeneration, &hero ) && !phoenix.AllowApplySpell( regeneration, &hero ), "Regeneration requires an ally that can benefit" );

        skill( hero, healing, Skill::Level::ADVANCED );
        for ( int i = 0; i < 3; ++i ) {
            check( giant.ApplySpell( Spell::CURE, &hero, giantTarget, nullptr, 1 ), "Advanced Healing can overheal a full creature" );
        }
        check( giant.GetHitPointsLeft() == 110 && giant.GetHitPoints() == 210 && giant.GetCount() == 2
                   && !giant.AllowApplySpell( Spell::CURE, &hero ),
               "Advanced Healing caps overhealing at 10 percent of the top creature" );
        uint32_t killed = 0;
        giant.ApplyDamage( enemy, 10, killed, nullptr );

        skill( hero, healing, Skill::Level::EXPERT );
        check( giant.ApplySpell( Spell::CURE, &hero, giantTarget, nullptr, 1 ) && giant.GetHitPointsLeft() == 105,
               "exactly five points of healing bring a full 100-HP creature to 105 HP" );
        giant.ApplyDamage( enemy, 30, killed, nullptr );
        check( killed == 0 && giant.GetHitPointsLeft() == 75, "damage uses the overheal before normal HP" );
        check( giant.ApplySpell( regeneration, &hero, giantTarget, nullptr, 3 ) && giant.GetAffectedDuration( Battle::SP_REGENERATION ) == 3
                   && giant.GetHitPointsLeft() == 75, "Regeneration starts on the next round and lasts for Spell Power rounds" );
        giant.NewTurn();
        check( giant.GetHitPointsLeft() == 125 && giant.GetMissingHitPoints() == 0, "Regeneration restores the top creature up to the Expert cap" );
        check( giant.HowManyWillBeKilled( 100 ) == 0 && giant.getDamageForKills( 1 ) == 125, "damage previews and fixed-kill effects account for overhealing" );
        giant.ApplyDamage( enemy, giant.getDamageForKills( 1 ), killed, nullptr );
        giant.NewTurn();
        check( killed == 1 && giant.GetCount() == 1 && giant.GetHitPoints() == 125, "regeneration heals the new top creature without restoring lost creatures" );
        giant.NewTurn();
        giant.ApplyDamage( enemy, 35, killed, nullptr );
        giant.NewTurn();
        check( !giant.Modes( Battle::SP_REGENERATION ) && giant.GetHitPointsLeft() == 90, "the regeneration buff expires after its last round" );
        check( giant.ApplySpell( Spell::RESURRECTTRUE, &hero, giantTarget, nullptr, 3 ) && giant.GetCount() == 2 && giant.GetHitPointsLeft() == 125,
               "raising spells can use surplus healing to overheal once all creatures are restored" );
        check( giant.ApplySpell( regeneration, &hero, giantTarget ) && giant.ApplySpell( Spell::DISPEL, &hero, giantTarget )
                   && !giant.Modes( Battle::SP_REGENERATION ) && giant.GetHitPointsLeft() == 125, "Dispel removes the buff while restored HP is retained" );

        phoenix.NewTurn();
        troll.NewTurn();
        check( phoenix.GetHitPointsLeft() == 125 && troll.GetHitPointsLeft() == 50, "innate Phoenix and Troll regeneration receives Healing overheal" );
        troll.ApplyDamage( enemy, 20, killed, nullptr );
        troll.applySwordOfFrost( 1 );
        troll.NewTurn();
        check( troll.GetHitPoints() == 30, "Frozen creatures cannot regenerate or overheal" );
        Rules::reset();
    }

    void doom()
    {
        Fixture fixture( Monster::TROLL );
        std::string error;
        check( Rules::loadYaml( "version: 1\nunits:\n  troll:\n    hit_points: 100\n  phoenix:\n    hit_points: 100\n    returning: 10\n", error ),
               error.c_str() );
        auto & caster = fixture.attacker;
        auto & defender = fixture.defender;
        caster.GetBagArtifacts().PushArtifact( Artifact::WIZARD_HAT );
        defender.GetArmy().GetTroop( 0 )->Set( Monster::TROLL, 2 );
        defender.GetArmy().GetTroop( 1 )->Set( Monster::PHOENIX, 1 );
        defender.GetArmy().GetTroop( 2 )->Set( Monster::SKELETON, 1 );
        defender.GetArmy().GetTroop( 3 )->Set( Monster::PHOENIX, 2 );
        const Spell spell( Spell::DOOM );
        check( spell.Level() == 4 && spell.spellPoints( &caster ) == 15 && spell.Damage() == 30 && spell.isSingleTarget() && spell.isApplyToEnemies()
                   && !spell.isElementalSpell() && spell.weightForRace( Race::NECR ) > spell.weightForRace( Race::KNGT ),
               "Doom is a level-four single-target death spell with Necromancer weighting" );

        Battle::Arena arena( caster.GetArmy(), defender.GetArmy(), 0, false, fixture.random );
        auto & troll = *arena.getDefendingForce().at( 0 );
        auto & phoenix = *arena.getDefendingForce().at( 1 );
        auto & skeleton = *arena.getDefendingForce().at( 2 );
        auto & flock = *arena.getDefendingForce().at( 3 );
        check( arena.GetTargetsForSpell( &caster, spell, skeleton.GetHeadIndex() ).empty()
                   && arena.GetTargetsForSpell( &caster, spell, arena.getAttackingForce().at( 0 )->GetHeadIndex() ).empty(),
               "Doom cannot target undead or allied stacks" );

        auto targets = arena.GetTargetsForSpell( &caster, spell, troll.GetHeadIndex() );
        check( targets.size() == 1 && targets.front().defender == &troll, "Doom selects one living enemy stack" );
        auto & target = targets.front();
        check( troll.ApplySpell( spell, &caster, target, nullptr, 3 ) && target.damage == 90 && troll.GetHitPoints() == 110 && troll.getDoomedRounds() == 3,
               "Doom applies 30 damage per power and three rounds even with duration artifacts" );
        troll.NewTurn();
        check( troll.GetHitPoints() == 100 && troll.GetCount() == 1 && troll.getDoomedRounds() == 2,
               "a Doom tick can kill the top creature without spilling damage" );
        check( !troll.AllowApplySpell( Spell::CURE, &defender ) && !troll.AllowApplySpell( Spell::RESURRECTTRUE, &defender ),
               "Doom blocks cures and raising" );
        troll.NewTurn();
        check( troll.GetHitPoints() == 75 && troll.getDoomedRounds() == 1, "Doom blocks innate regeneration and deals a quarter of max HP" );
        troll.NewTurn();
        check( troll.GetHitPoints() == 50 && !troll.isDoomed(), "the third round ticks before healing becomes available again" );
        troll.NewTurn();
        check( troll.GetHitPoints() == 100, "regeneration resumes after Doom expires" );

        check( troll.ApplySpell( spell, &caster, target, nullptr, 1 ) && troll.ApplySpell( Spell::DISPEL, &defender, target ) && !troll.isDoomed(),
               "Dispel can remove the Doomed condition on its own" );
        check( troll.ApplySpell( spell, &caster, target, nullptr, 1 ) && troll.ApplySpell( Spell::ANTIMAGIC, &defender, target ) && !troll.isDoomed(),
               "Anti-Magic clears Doom when applied" );

        Battle::TargetInfo phoenixTarget( &phoenix );
        check( phoenix.ApplySpell( spell, &caster, phoenixTarget, nullptr, 1 ), "Doom lands on the Phoenix" );
        phoenix.NewTurn();
        phoenix.NewTurn();
        phoenix.NewTurn();
        check( !phoenix.isValid() && !phoenix.isDoomed() && phoenix.AllowApplySpell( Spell::RESURRECTTRUE, &defender ),
               "a lethal final tick blocks Returning and leaves a resurrectable corpse once Doom expires" );

        Battle::TargetInfo flockTarget( &flock );
        check( flock.ApplySpell( spell, &caster, flockTarget, nullptr, 4 ) && flock.GetCount() == 1 && flock.getBattleSettlementCount() == 1,
               "a surviving Doomed flock cannot recover casualties at battle settlement" );
        check( flock.ApplySpell( spell, &caster, flockTarget, nullptr, 3 ) && !flock.tryReturning() && !flock.AllowApplySpell( Spell::RESURRECTTRUE, &defender ),
               "a lethal opening hit applies Doom before Returning or resurrection can take effect" );
        Rules::reset();
    }

    void phantomArchers()
    {
        Fixture fixture( Monster::ORC );
        std::string error;
        check( Rules::loadFile( FHEROES2EX_SOURCE_DIR "/rulesets/exCasters.yaml", error ), error.c_str() );
        auto & hero = fixture.attacker;
        hero.IncreasePrimarySkill( Skill::Primary::POWER );
        hero.IncreasePrimarySkill( Skill::Primary::POWER );
        hero.SpellBookActivate();
        hero.LearnSkill( { Skill::Secondary::WISDOM, Skill::Level::ADVANCED } );
        hero.AppendSpellToBook( Spell::PHANTOMARCHER );
        hero.AppendSpellToBook( Spell::PHANTOMARCHERS );
        hero.SetSpellPoints( 40 );
        fixture.defender.GetArmy().GetTroop( 0 )->Set( Monster::ORC, 1000 );
        const Monster phantom( Monster::PHANTOM_ARCHER );
        check( phantom.GetAttack() == 0 && phantom.GetDefense() == 0 && phantom.GetHitPoints() == 1
                   && phantom.GetDamageMin() == 0 && phantom.GetDamageMax() == 0 && phantom.GetSpeed() == Speed::VERYFAST
                   && phantom.GetShots() == 8 && phantom.isElemental() && !phantom.isConstruct() && !phantom.isRandomPoolEligible(),
               "Phantom Archer has the requested stats and a summon-only roster slot" );
        const Spell single( Spell::PHANTOMARCHER ), mass( Spell::PHANTOMARCHERS );
        check( single.Level() == 2 && single.spellPoints() == 10 && mass.Level() == 4 && mass.spellPoints() == 20,
               "single and mass summons have distinct levels and prices" );
        const uint32_t summoned = hero.GetPower();
        check( fheroes2::getSummonMonsterCount( single, summoned, &hero ) == summoned, "base summon creates one per Spell Power" );
        hero.GetBagArtifacts().PushArtifact( Artifact::BOOK_ELEMENTS );
        hero.GetBagArtifacts().PushArtifact( Artifact::ELEMENTAL_RING );
        check( fheroes2::getSummonMonsterCount( mass, summoned, &hero ) == 2 * summoned && mass.spellPoints( &hero ) == 10,
               "summoning artifacts apply to every Phantom stack and to spell cost" );
        hero.GetBagArtifacts().RemoveArtifact( Artifact::BOOK_ELEMENTS );
        hero.GetBagArtifacts().RemoveArtifact( Artifact::ELEMENTAL_RING );
        hero.GetBagArtifacts().PushArtifact( Artifact::AMMO_CART );

        Battle::Arena arena( hero.GetArmy(), fixture.defender.GetArmy(), 0, false, fixture.random );
        for ( auto & cell : *Battle::Arena::GetBoard() ) cell.SetObject( 0 );
        auto & force = arena.getAttackingForce();
        auto & target = *arena.getDefendingForce().at( 0 );
        Battle::SpellTestAccess::beginTurn( arena, *force.at( 0 ) );
        Battle::Command cast( Battle::Command::SPELLCAST, Spell::PHANTOMARCHERS, -1 );
        arena.ApplyAction( cast );
        check( force.size() == 4 && hero.GetSpellPoints() == 20 && arena.getPhantomSummonCount( mass, hero.GetColor() ) == 0
                   && arena.summonCreatures( single, hero ) == nullptr,
               "mass cast pays once and enforces the three-stack cap" );
        for ( size_t i = 1; i < force.size(); ++i ) {
            check( force.at( i )->hasMagicArrows() && force.at( i )->GetCount() == summoned, "each summoned stack has full per-power size" );
        }

        auto & archer = *force.at( 1 );
        check( !archer.isRetaliationAllowed() && !archer.AllowApplySpell( Spell::MIRRORIMAGE, &hero ) && archer.getHealableHitPoints() == 0,
               "Phantoms cannot retaliate, be mirrored or heal" );
        const int32_t shotCell = target.GetHeadIndex();
        const uint32_t arrowDamage = Spell( Spell::ARROW ).Damage() * summoned;
        const uint32_t targetHp = target.GetHitPoints();
        for ( uint32_t volley = 1; volley <= 4; ++volley ) {
            Battle::Command attack( Battle::Command::ATTACK, archer.GetUID(), target.GetUID(), -1, shotCell, -1 );
            arena.ApplyAction( attack );
            check( target.GetHitPoints() == targetHp - 2 * volley * arrowDamage && archer.GetShots() == 8 - 2 * volley,
                   "each volley deals two separate Magic Arrows and spends two shots even with the Ammo Cart" );
            if ( volley < 4 ) {
                check( archer.isValid(), "Phantom survives until its last shot" );
                archer.NewTurn();
            }
        }
        check( !archer.isValid() && !archer.AllowApplySpell( Spell::RESURRECTTRUE, &hero ) && arena.getPhantomSummonCount( mass, hero.GetColor() ) == 1,
               "the eighth shot removes the stack and frees one slot" );

        auto * replacement = arena.summonCreatures( single, hero );
        check( replacement && replacement->GetCount() == summoned, "single summon can fill a released slot" );
        const uint32_t attackHp = replacement->GetHitPoints();
        Battle::TargetInfo spellTarget( replacement );
        check( replacement->ApplySpell( Spell::ARROW, &fixture.defender, spellTarget, nullptr, 1 ) && replacement->GetHitPoints() < attackHp,
               "Magic Arrow damage bypasses physical dodge" );
        Rules::reset();
    }

    void phantomArcherRetreatAgainstFlyer()
    {
        Fixture fixture( Monster::PHANTOM_ARCHER );
        fixture.defender.GetArmy().GetTroop( 0 )->Set( Monster::SPRITE, 1 );
        Battle::Arena arena( fixture.attacker.GetArmy(), fixture.defender.GetArmy(), 0, false, fixture.random );
        for ( auto & cell : *Battle::Arena::GetBoard() ) {
            cell.SetObject( 0 );
        }

        auto & archer = *arena.getAttackingForce().at( 0 );
        auto & flyer = *arena.getDefendingForce().at( 0 );
        archer.SetPosition( 44 );
        flyer.SetPosition( 45 );
        Battle::SpellTestAccess::beginTurn( arena, archer );
        auto & planner = AI::BattlePlanner::Get();
        planner.battleBegins();

        Battle::Actions actions;
        planner.BattleTurn( arena, archer, actions );
        check( actions.size() == 1 && actions.front().GetType() == Battle::CommandType::SKIP,
               "a Phantom Archer pinned by a mobile flier waits without trying a melee attack" );

        archer.NewTurn();
        Battle::TargetInfo target( &flyer );
        check( flyer.ApplySpell( Spell::BLIND, &fixture.attacker, target ), "immobilize the flier next to the Phantom Archer" );
        actions.clear();
        planner.BattleTurn( arena, archer, actions );
        check( actions.size() == 1 && actions.front().GetType() == Battle::CommandType::MOVE,
               "a Phantom Archer can move out of melee range of an immobile flier" );
    }

    void banish()
    {
        Fixture fixture( Monster::ORC );
        std::string error;
        check( Rules::loadFile( FHEROES2EX_SOURCE_DIR "/rulesets/exCasters.yaml", error ), error.c_str() );
        auto & hero = fixture.attacker;
        hero.GetArmy().GetTroop( 1 )->Set( Monster::PEASANT, 5 );
        auto & enemy = fixture.defender;
        enemy.GetArmy().GetTroop( 1 )->Set( Monster::WATER_ELEMENT, 100 );
        enemy.GetArmy().GetTroop( 2 )->Set( Monster::EARTH_ELEMENT, 1 );
        const Spell spell( Spell::BANISH );
        check( spell.Level() == 4 && spell.spellPoints() == 20 && spell.isSingleTarget() && spell.isApplyToEnemies(), "Banish is a level-four enemy spell" );

        Battle::Arena arena( hero.GetArmy(), enemy.GetArmy(), 0, false, fixture.random );
        auto & mover = *arena.getAttackingForce().at( 0 );
        auto & corpse = *arena.getAttackingForce().at( 1 );
        auto & obstacle = *arena.getDefendingForce().at( 0 );
        auto & elemental = *arena.getDefendingForce().at( 1 );
        auto & loneElemental = *arena.getDefendingForce().at( 2 );
        mover.SetPosition( 44 );
        corpse.SetPosition( 45 );
        uint32_t killed = 0;
        corpse.ApplyDamage( obstacle, corpse.GetHitPoints(), killed, nullptr );
        Battle::Arena::GetBoard()->removeDeadUnits();
        obstacle.SetPosition( 45 );
        elemental.SetPosition( 60 );
        for ( auto & cell : *Battle::Arena::GetBoard() ) {
            const auto index = cell.GetIndex();
            cell.SetObject( index == 44 || index == 45 || index == 46 ? 0 : 1 );
        }
        check( Battle::Position::GetReachable( mover, 46 ).isEmpty(), "an ordinary stack blocks the corridor" );

        Battle::TargetInfo banished( &obstacle );
        const uint32_t before = obstacle.GetHitPoints();
        check( obstacle.ApplySpell( spell, &hero, banished, nullptr, 2 ) && obstacle.GetHitPoints() == before
                   && obstacle.getSuspendedRounds() == 3 && obstacle.isImmovable() && !obstacle.isRetaliationAllowed(),
               "ordinary targets are suspended unharmed for three rounds" );
        check( !Battle::Board::CanAttackTargetFromPosition( mover, obstacle, mover.GetHeadIndex() )
                   && !obstacle.AllowApplySpell( Spell::DISPEL, &hero ) && !obstacle.AllowApplySpell( Spell::FIREBALL, &hero )
                   && !corpse.AllowApplySpell( Spell::RESURRECTTRUE, &hero ),
               "suspended stacks are outside all targeting and reserve their hex against raising" );
        check( Battle::Position::GetReachable( mover, 45 ).isEmpty() && !Battle::Position::GetReachable( mover, 46 ).isEmpty(),
               "a suspended hex is legal to cross and illegal to stop on" );
        mover.SetPosition( 45 ); // Intermediate animation step.
        check( Battle::Board::GetCell( 45 )->GetUnit() == &obstacle, "passing through does not overwrite the suspended occupant" );
        mover.SetPosition( 44 );
        Battle::Command move( Battle::Command::MOVE, mover.GetUID(), 46 );
        arena.ApplyAction( move );
        check( mover.GetHeadIndex() == 46 && Battle::Board::GetCell( 45 )->GetUnit() == &obstacle, "walking through preserves both positions" );
        obstacle.NewTurn();
        obstacle.NewTurn();
        obstacle.NewTurn();
        check( !obstacle.isSuspended() && Battle::Position::GetReachable( mover, 44 ).isEmpty(), "expiration restores blocking and invalidates movement cache" );

        hero.GetBagArtifacts().PushArtifact( Artifact::BOOK_ELEMENTS );
        hero.GetBagArtifacts().PushArtifact( Artifact::ELEMENTAL_RING );
        elemental.ApplyDamage( mover, 1, killed, nullptr );
        const uint32_t elementalHp = elemental.GetHitPoints();
        const uint32_t elementalCount = elemental.GetCount();
        const uint32_t losses = elemental.HowManyWillBeKilled( 400 );
        Battle::TargetInfo elementalTarget( &elemental );
        check( elemental.ApplySpell( spell, &hero, elementalTarget, nullptr, 2 ) && elementalTarget.damage == 0
                   && elemental.GetHitPoints() == elementalHp && elemental.getSuspendedRounds() == 3 && spell.spellPoints( &hero ) == 10,
               "summoning artifacts strengthen losses and reduce cost while suspension stays at three rounds" );

        for ( int round = 0; round < 2; ++round ) elemental.NewTurn();
        arena.getDefendingForce().syncOriginalArmy();
        check( elemental.isSuspended() && enemy.GetArmy().GetTroop( 1 )->GetCount() == elementalCount,
               "battle settlement before the return preserves the full Elemental stack" );
        elemental.NewTurn();
        check( !elemental.isSuspended() && elemental.GetDead() == losses && elemental.GetCount() == elementalCount - losses
                   && elemental.GetHitPoints() == elementalHp - losses * Monster( Monster::WATER_ELEMENT ).GetHitPoints(),
               "only whole creatures are lost on return and the survivors keep their previous wounds" );
        arena.getDefendingForce().syncOriginalArmy();
        check( enemy.GetArmy().GetTroop( 1 )->GetCount() == elementalCount - losses, "battle settlement records losses after the return" );

        const auto loneCell = loneElemental.GetHeadIndex();
        Battle::TargetInfo loneTarget( &loneElemental );
        check( loneElemental.ApplySpell( spell, &hero, loneTarget, nullptr, 1 ) && loneElemental.isValid(), "a lethal banishment still suspends a recruited Elemental" );
        for ( int round = 0; round < 3; ++round ) loneElemental.NewTurn();
        check( !loneElemental.isValid() && Battle::Board::GetCell( loneCell )->GetUnit() == nullptr, "a wholly lost stack vacates the board on return" );

        for ( auto & cell : *Battle::Arena::GetBoard() ) cell.SetObject( 0 );
        for ( const int summon : { Spell::PHANTOMARCHER, Spell::SUMMONGENIE, Spell::SUMMONFELEMENT } ) {
            auto * summoned = arena.summonCreatures( summon, enemy );
            check( summoned && summoned->isValid(), "set up a conjured target" );
            Battle::TargetInfo summonedTarget( summoned );
            check( summoned->ApplySpell( spell, &hero, summonedTarget, nullptr, 1 ) && !summoned->isValid() && !summoned->isSuspended(),
                   "Banish immediately destroys Phantom Archers, Solmyr and summoned Elementals" );
            Battle::Arena::GetBoard()->removeDeadUnits();
        }
        Rules::reset();
    }

    void aiMovementThroughSuspension()
    {
        Fixture fixture( Monster::PEASANT );
        fixture.attacker.GetArmy().GetTroop( 0 )->Set( Monster::PEASANT, 1000 );
        for ( size_t slot = 0; slot < 3; ++slot ) {
            fixture.defender.GetArmy().GetTroop( slot )->Set( Monster::PEASANT, 10 );
        }
        Battle::Arena arena( fixture.attacker.GetArmy(), fixture.defender.GetArmy(), 0, false, fixture.random );
        auto & mover = *arena.getAttackingForce().at( 0 );
        mover.SetPosition( 44 );
        auto & enemies = arena.getDefendingForce();
        enemies.at( 0 )->SetPosition( 49 );
        enemies.at( 1 )->SetPosition( 45 );
        enemies.at( 2 )->SetPosition( 60 );
        for ( auto & cell : *Battle::Arena::GetBoard() ) {
            const auto index = cell.GetIndex();
            cell.SetObject( index >= 44 && index <= 49 ? 0 : 1 );
        }
        Battle::SpellTestAccess::beginTurn( arena, mover );
        auto & planner = AI::BattlePlanner::Get();
        planner.battleBegins();

        Battle::TargetInfo first( enemies.at( 1 ) );
        check( first.defender->ApplySpell( Spell::BANISH, &fixture.attacker, first ), "suspend a stack on the AI's approach path" );
        Battle::Actions actions;
        planner.BattleTurn( arena, mover, actions );
        check( actions.size() == 1 && actions.front().GetType() == Battle::CommandType::MOVE, "cautious AI advances through a suspended stack" );
        arena.ApplyAction( actions.front() );
        check( mover.GetHeadIndex() == 46 && arena.GetTroopBoard( 45 ) == first.defender, "AI stops on a legal hex beyond the suspended stack" );

        mover.SetPosition( 44 );
        mover.NewTurn();
        enemies.at( 2 )->SetPosition( 46 );
        Battle::TargetInfo second( enemies.at( 2 ) );
        check( second.defender->ApplySpell( Spell::BANISH, &fixture.attacker, second ), "suspend both hexes within the AI's movement range" );
        actions.clear();
        planner.BattleTurn( arena, mover, actions );
        check( actions.size() == 1 && actions.front().GetType() == Battle::CommandType::SKIP, "AI waits when its path has no legal stop this turn" );

        Battle::TargetInfo berserker( &mover );
        check( mover.ApplySpell( Spell::BERSERKER, nullptr, berserker ), "prepare a forced pursuit through suspension" );
        actions.clear();
        planner.BattleTurn( arena, mover, actions );
        check( actions.size() == 1 && actions.front().GetType() == Battle::CommandType::SKIP, "Berserk pursuit also waits for a legal stop" );
        Rules::reset();
    }

    void availabilityAndPersistence()
    {
        for ( const char * name : { "exRebalance", "exCasters", "exUnlimited" } ) {
            std::string error;
            check( Rules::loadFile( std::string( FHEROES2EX_SOURCE_DIR ) + "/rulesets/" + name + ".yaml", error ), error.c_str() );
            check( !Rules::get().isSkillBanned( armorer ) && !Rules::get().isSkillBanned( offense ), "all ex rulesets enable both skills" );
            check( !Rules::get().isSkillBanned( healing ), "all ex rulesets enable Healing" );
            const bool casterPreset = std::string_view( name ) != "exRebalance";
            for ( const int spell : { Spell::RESISTELEMENTS, Spell::DISJUNCTION, Spell::DOOM, Spell::PETRIFY, Spell::IMPLOSION,
                                      Spell::REGENERATION, Spell::MASSRESISTELEMENTS, Spell::PHANTOMARCHER, Spell::PHANTOMARCHERS, Spell::BANISH } ) {
                check( Rules::get().isSpellAllowed( spell, Spell::Source::CastleGuild ) == casterPreset
                           && Rules::get().isSpellAllowed( spell, Spell::Source::AdventureGuild ) == ( casterPreset && Spell( spell ).Level() <= 3 )
                           && Rules::get().isSpellAllowed( spell, Spell::Source::Artifact ) == casterPreset,
                       "exCasters and exUnlimited opt into their expanded spell pool" );
            }
        }
        const auto * knight = Rules::get().heroClass( Heroes::SIRGALLANTH, Race::KNGT );
        const auto * barbarian = Rules::get().heroClass( Heroes::CRAGHACK, Race::BARB );
        check( knight && barbarian && knight->properties.weightsOfSecondarySkills.armorer > knight->properties.weightsOfSecondarySkills.offense
                   && barbarian->properties.weightsOfSecondarySkills.offense > barbarian->properties.weightsOfSecondarySkills.armorer,
               "class chances distinguish defensive and aggressive heroes" );
        const std::map<std::string, std::pair<int, int>> weights{
            { "Knight", { 6, 3 } }, { "Cleric", { 5, 2 } }, { "Barbarian", { 3, 6 } }, { "Battle Mage", { 2, 5 } },
            { "Sorceress", { 2, 2 } }, { "Warden", { 3, 3 } }, { "Warlock", { 2, 2 } }, { "Overlord", { 3, 6 } },
            { "Wizard", { 5, 2 } }, { "Alchemist", { 6, 3 } }, { "Necromancer", { 2, 2 } }, { "Death Knight", { 5, 5 } }
        };
        for ( const auto & [id, profile] : Rules::get().heroClasses() ) {
            const auto expected = weights.at( profile.name );
            check( profile.properties.weightsOfSecondarySkills.armorer == expected.first
                       && profile.properties.weightsOfSecondarySkills.offense == expected.second, "all twelve classes follow the requested skill-weight tiers" );
            const auto & name = profile.name;
            const int healingWeight = name == "Cleric" || name == "Battle Mage" || name == "Necromancer" ? 6
                                      : name == "Sorceress" || name == "Warden" ? 4 : 2;
            check( profile.properties.weightsOfSecondarySkills.healing == healingWeight, "all twelve classes follow the Healing weight tiers" );
        }
        Rules::reset();
        check( Rules::get().isSkillBanned( armorer ) && Rules::get().isSkillBanned( offense ), "Standard excludes the new skills" );
        const auto originalHutSkills = GameStatic::getSecondarySkillsForWitchsHut( false );
        check( std::find( originalHutSkills.begin(), originalHutSkills.end(), healing ) == originalHutSkills.end(), "Standard huts exclude Healing" );
        Skill::SecSkills empty;
        for ( uint32_t seed = 0; seed < 500; ++seed ) {
            const auto offer = empty.FindSkillsForLevelUp( Race::KNGT, seed, seed + 1 );
            check( offer.first.Skill() <= Skill::Secondary::ESTATES && offer.second.Skill() <= Skill::Secondary::ESTATES,
                   "Standard level-ups never offer new skills" );
        }
        enable();
        const auto exHutSkills = GameStatic::getSecondarySkillsForWitchsHut( false );
        check( std::find( exHutSkills.begin(), exHutSkills.end(), healing ) != exHutSkills.end(), "ex huts can offer Healing" );
        bool sawArmorer = false, sawOffense = false, sawHealing = false;
        for ( uint32_t seed = 0; seed < 500; ++seed ) {
            const auto offer = empty.FindSkillsForLevelUp( Race::KNGT, seed, seed + 1 );
            sawArmorer |= offer.first.Skill() == armorer || offer.second.Skill() == armorer;
            sawOffense |= offer.first.Skill() == offense || offer.second.Skill() == offense;
            sawHealing |= offer.first.Skill() == healing || offer.second.Skill() == healing;
        }
        check( sawArmorer && sawOffense && sawHealing, "new skills can be acquired through ordinary level-up offers" );
        Heroes hero( Heroes::SIRGALLANTH, Race::KNGT );
        hero.LearnSkill( { armorer, 3 } ); hero.LearnSkill( { offense, 2 } );
        hero.LearnSkill( { healing, Skill::Level::EXPERT } );
        RWStreamBuf rules, saved;
        fheroes2ex::saveScenarioRules( rules ); saved << hero;
        Rules::reset(); fheroes2ex::loadScenarioRules( rules );
        Heroes restored; saved >> restored;
        check( !saved.fail() && !rules.fail() && restored.GetSecondarySkillValue( armorer ) == 15 && restored.GetSecondarySkillValue( offense ) == 20,
               "save round trip retains mastery and enabled rules" );
        check( !Rules::get().isSkillBanned( healing ) && restored.GetSecondarySkillValue( healing ) == 25, "save round trip retains Healing" );
        const double strength = restored.GetArmy().GetStrength();
        skill( restored, armorer, 0 ); skill( restored, offense, 0 );
        check( strength > restored.GetArmy().GetStrength(), "strategic AI army strength accounts for the skills" );
        check( AI::Planner::pickSecondarySkill( hero, { offense, 3 }, {} ).Skill() == offense, "AI accepts a new skill offer" );
    }

    void fixedDamageSpellTargeting()
    {
        Fixture fixture( Monster::SWORDSMAN );
        std::string error;
        check( Rules::loadFile( FHEROES2EX_SOURCE_DIR "/rulesets/exCasters.yaml", error ), error.c_str() );
        fixture.attacker.GetArmy().GetTroop( 0 )->Set( Monster::PALADIN, 10 );
        fixture.defender.GetArmy().GetTroop( 0 )->Set( Monster::CRUSADER, 10 );
        {
            Battle::Arena arena( fixture.attacker.GetArmy(), fixture.defender.GetArmy(), 0, false, fixture.random );
            Battle::SpellTestAccess::beginTurn( arena, *arena.getAttackingForce().at( 0 ) );
            for ( const int id : { Spell::BLESS, Spell::MASSBLESS, Spell::CURSE, Spell::MASSCURSE } ) {
                std::string message;
                check( arena.isDisableCastSpell( id, &message ) && message == "That spell will have no effect!",
                       "a spell that changes the damage roll requires at least one eligible stack" );
            }
        }
        fixture.attacker.GetArmy().GetTroop( 1 )->Set( Monster::SWORDSMAN, 10 );
        fixture.defender.GetArmy().GetTroop( 1 )->Set( Monster::SWORDSMAN, 10 );
        {
            Battle::Arena arena( fixture.attacker.GetArmy(), fixture.defender.GetArmy(), 0, false, fixture.random );
            Battle::SpellTestAccess::beginTurn( arena, *arena.getAttackingForce().at( 0 ) );
            for ( const int id : { Spell::MASSBLESS, Spell::MASSCURSE } ) {
                check( !arena.isDisableCastSpell( id ), "mixed armies still allow mass Bless and Curse" );
                const auto targets = arena.GetTargetsForSpell( &fixture.attacker, id, -1 );
                check( targets.size() == 1 && targets.front().defender->GetID() == Monster::SWORDSMAN,
                       "mass Bless and Curse skip the fixed-damage stacks" );
            }
        }
    }

    void genieSpellSources()
    {
        for ( const char * name : { "original", "exRebalance", "exCasters", "exUnlimited" } ) {
            if ( std::string( name ) == "original" ) Rules::reset();
            else {
                std::string error;
                check( Rules::loadFile( std::string( FHEROES2EX_SOURCE_DIR ) + "/rulesets/" + name + ".yaml", error ), error.c_str() );
            }
            bool found = false;
            for ( int trial = 0; trial < 200; ++trial ) {
                check( Spell::getRandomSpell( 5, Spell::Source::Ordinary ) != Spell::SUMMONGENIES
                           && Spell::getRandomSpell( 5, Spell::Source::Artifact ) != Spell::SUMMONGENIES,
                       "Genies never appear in ordinary guild/shrine or random scroll generation" );
                found |= Spell::getRandomSpell( 5, Spell::Source::Pyramid ) == Spell::SUMMONGENIES;
            }
            check( found == ( std::string( name ) != "original" ), "Genies is opt-in for ex Pyramids and absent from Standard" );
            for ( const int race : { Race::KNGT, Race::BARB, Race::SORC, Race::WRLK, Race::WZRD, Race::NECR } ) {
                MageGuild guild; guild.initialize( race, race == Race::WZRD );
                check( !guild.GetSpells( 5, true ).isPresentSpell( Spell::SUMMONGENIES ), "random Mage Guild slots cannot generate Genies" );
            }
            Heroes hero( Heroes::SIRGALLANTH, Race::KNGT );
            hero.SpellBookActivate(); hero.LearnSkill( { Skill::Secondary::WISDOM, Skill::Level::EXPERT } );
            check( ( hero.learnSpellFromPyramid( Spell::SUMMONGENIES ) && hero.HaveSpell( Spell::SUMMONGENIES, true ) ) == ( std::string( name ) != "original" ),
                   "Pyramid-taught Genies becomes a usable permanent spell" );
        }
    }
}

int main()
{
    try {
        Settings::Get().SetProgramPath( FHEROES2EX_SOURCE_DIR "/fheroes2ex" );
        Rules::reset();
        multiplication(); rangedAndSpells(); healingSpells(); regenerationAndOverhealing(); doom(); phantomArchers(); phantomArcherRetreatAgainstFlyer();
        banish(); aiMovementThroughSuspension(); availabilityAndPersistence(); fixedDamageSpellTargeting(); genieSpellSources();
        std::cout << "Combat skill damage, availability, class weights, AI and persistence passed\n";
        return 0;
    }
    catch ( const std::exception & error ) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
