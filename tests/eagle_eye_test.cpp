// fheroes2ex: retired Eagle Eye rules and original battle-start behavior. GPL-2.0-or-later.
#include <iostream>
#include <stdexcept>
#include <string>

#include "battle.h"
#include "heroes.h"
#include "race.h"
#include "rand.h"
#include "scenario_rules.h"
#include "skill.h"
#include "spell.h"
#include "spell_storage.h"

int main()
{
    try {
        using fheroes2ex::ScenarioRules;
        std::string error;
        if ( ScenarioRules::loadYaml( "version: 1\nskills:\n  eagle_eye:\n    battle_start: true\n", error ) ) {
            throw std::runtime_error( "The retired Eagle Eye variant is unsupported." );
        }
        if ( !ScenarioRules::get().isSkillEnabled( Skill::Secondary::EAGLE_EYE ) ) {
            throw std::runtime_error( "Original Eagle Eye should still be available." );
        }

        Heroes learner( Heroes::SIRGALLANTH, Race::KNGT );
        learner.SetColor( PlayerColor::BLUE );
        learner.LearnSkill( { Skill::Secondary::EAGLE_EYE, Skill::Level::EXPERT } );
        learner.SpellBookActivate();

        Heroes opponent( Heroes::ALAMAR, Race::WRLK );
        opponent.SetColor( PlayerColor::RED );
        opponent.SpellBookActivate();
        opponent.AppendSpellToBook( Spell::FIREBALL, true );

        Rand::PCG32 random( 19 );
        if ( !Battle::learnSpellsAtBattleStart( learner, opponent, random ).empty() || learner.HaveSpell( Spell::FIREBALL, true ) ) {
            throw std::runtime_error( "Original Eagle Eye should only run after battle." );
        }

        std::cout << "Original Eagle Eye passed\n";
        return 0;
    }
    catch ( const std::exception & e ) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
