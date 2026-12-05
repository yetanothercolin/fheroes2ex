// fheroes2ex: Divination learning, sources, Wisdom, costs, presets and replay. GPL-2.0-or-later.
#include <algorithm>
#include <array>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>

#include "army.h"
#include "artifact.h"
#include "battle.h"
#include "battle_arena.h"
#include "game_static.h"
#include "hero_class.h"
#include "heroes.h"
#include "players.h"
#include "race.h"
#include "rand.h"
#include "scenario_rules.h"
#include "serialize.h"
#include "settings.h"
#include "skill.h"
#include "spell.h"
#include "spell_storage.h"
#include "world.h"

namespace
{
    using Rules = fheroes2ex::ScenarioRules;
    constexpr int divination = Skill::Secondary::DIVINATION;
    void check( const bool condition, const char * message )
    {
        if ( !condition ) throw std::runtime_error( message );
    }
    void yaml( const std::string & text = "skills:\n  divination:\n    enabled: true\n" )
    {
        std::string error;
        check( Rules::loadYaml( "version: 1\n" + text, error ), error.c_str() );
    }
    void preset( const char * name )
    {
        std::string error;
        check( Rules::loadFile( std::string( FHEROES2EX_SOURCE_DIR ) + "/rulesets/" + name + ".yaml", error ), error.c_str() );
    }
    void prepare( Heroes & hero, const PlayerColor color, const int mastery = 3, const int wisdom = 3 )
    {
        hero.SetColor( color );
        hero.GetSecondarySkills().ToVector().clear();
        if ( mastery ) hero.LearnSkill( { divination, mastery } );
        if ( wisdom ) hero.LearnSkill( { Skill::Secondary::WISDOM, wisdom } );
        hero.GetBagArtifacts() = BagArtifacts();
        hero.SpellBookDeactivate(); hero.SpellBookActivate();
        hero.GetArmy().Reset(); hero.GetArmy().GetTroop( 0 )->Set( Monster::PEASANT, 10 );
    }
    void guaranteedPicks()
    {
        yaml();
        for ( int mastery = 1; mastery <= 3; ++mastery ) {
            for ( uint32_t seed = 0; seed < 100; ++seed ) {
                Heroes learner( Heroes::SIRGALLANTH, Race::KNGT ), source( Heroes::ALAMAR, Race::WRLK );
                prepare( learner, PlayerColor::BLUE, mastery ); prepare( source, PlayerColor::RED, 0 );
                for ( const int spell : { Spell::BLESS, Spell::LIGHTNINGBOLT, Spell::FIREBALL, Spell::METEORSHOWER, Spell::ARMAGEDDON } )
                    source.AppendSpellToBook( spell, true );
                Rand::PCG32 random( seed );
                const auto learned = Battle::learnSpellsAtBattleStart( learner, source, random );
                check( learned.size() == static_cast<size_t>( mastery ), "every eligible Divination opportunity is guaranteed" );
                for ( int slot = 0; slot < mastery; ++slot ) {
                    check( learned[slot].Level() == slot + 3, "each pick favors the highest eligible level within its cap" );
                    check( learner.HaveSpell( learned[slot], true ) && source.HaveSpell( learned[slot], true ), "copies are permanent and preserve the opponent book" );
                }
            }
        }
        for ( int mastery = 1; mastery <= 3; ++mastery ) {
            Heroes learner( Heroes::SIRGALLANTH, Race::KNGT ), source( Heroes::ALAMAR, Race::WRLK );
            prepare( learner, PlayerColor::BLUE, mastery ); prepare( source, PlayerColor::RED, 0 );
            source.AppendSpellToBook( Spell::ARMAGEDDON, true );
            Rand::PCG32 random( 5 );
            check( Battle::learnSpellsAtBattleStart( learner, source, random ).size() == static_cast<size_t>( mastery == 3 ),
                   "lower-cap picks cannot spill upward to level five" );
            prepare( source, PlayerColor::RED, 0 );
            for ( const int spell : { Spell::BLESS, Spell::CURE, Spell::SHIELD } ) source.AppendSpellToBook( spell, true );
            const auto learned = Battle::learnSpellsAtBattleStart( learner, source, random );
            check( learned.size() == static_cast<size_t>( mastery ), "empty higher levels fall back to eligible lower levels without duplicates" );
        }
        std::set<int> outcomes;
        for ( uint32_t seed = 0; seed < 60; ++seed ) {
            Heroes learner( Heroes::SIRGALLANTH, Race::KNGT ), source( Heroes::ALAMAR, Race::WRLK );
            prepare( learner, PlayerColor::BLUE, 1 ); prepare( source, PlayerColor::RED, 0 );
            for ( const int spell : { Spell::FIREBALL, Spell::COLDRING, Spell::DEATHWAVE } ) source.AppendSpellToBook( spell, true );
            Rand::PCG32 first( seed );
            const auto learned = Battle::learnSpellsAtBattleStart( learner, source, first );
            outcomes.insert( learned.front().GetID() );
            prepare( learner, PlayerColor::BLUE, 1 );
            source.SpellBookDeactivate(); source.SpellBookActivate();
            for ( const int spell : { Spell::DEATHWAVE, Spell::COLDRING, Spell::FIREBALL } ) source.AppendSpellToBook( spell, true );
            Rand::PCG32 replay( seed );
            check( Battle::learnSpellsAtBattleStart( learner, source, replay ) == learned, "ties replay deterministically regardless of source book ordering" );
        }
        check( outcomes.size() == 3, "equal-level spells are randomly chosen" );
    }
    void eligibility()
    {
        yaml();
        for ( int wisdom = 0; wisdom <= 3; ++wisdom ) {
            Heroes learner( Heroes::SIRGALLANTH, Race::KNGT ), source( Heroes::ALAMAR, Race::WRLK );
            prepare( learner, PlayerColor::BLUE, 3, wisdom ); prepare( source, PlayerColor::RED, 0 );
            for ( const int spell : { Spell::BLESS, Spell::LIGHTNINGBOLT, Spell::FIREBALL, Spell::METEORSHOWER, Spell::ARMAGEDDON, Spell::DIMENSIONDOOR } )
                source.AppendSpellToBook( spell, true );
            Rand::PCG32 random( 5 );
            const auto learned = Battle::learnSpellsAtBattleStart( learner, source, random );
            check( !learned.empty() && learned.front().Level() == std::min( 3, wisdom + 2 ), "Wisdom narrows the highest-level pick" );
            for ( const Spell & spell : learned ) check( spell.isCombat() && spell.Level() <= wisdom + 2, "all picks obey Wisdom and exclude adventure spells" );
        }
        // Generation availability does not constrain permanently learned spells.
        yaml( "skills:\n  divination:\n    enabled: true\nspells:\n  petrify: []\n  summon_genies: [pyramid]\n  meteor_shower: [artifact]\n" );
        Heroes learner( Heroes::SIRGALLANTH, Race::KNGT ), source( Heroes::ALAMAR, Race::WRLK );
        prepare( learner, PlayerColor::BLUE ); prepare( source, PlayerColor::RED, 0 );
        for ( const int spell : { Spell::PETRIFY, Spell::SUMMONGENIES, Spell::METEORSHOWER } ) source.AppendSpellToBook( spell, true );
        Rand::PCG32 random( 18 );
        const auto learned = Battle::learnSpellsAtBattleStart( learner, source, random );
        check( learned.size() == 2 && learner.HaveSpell( Spell::SUMMONGENIES, true )
                   && ( learner.HaveSpell( Spell::PETRIFY, true ) || learner.HaveSpell( Spell::METEORSHOWER, true ) ),
               "Pyramid-only, artifact-generation-only and explicitly banned permanent spells remain eligible within the caps" );
        prepare( learner, PlayerColor::BLUE ); prepare( source, PlayerColor::RED, 0 );
        source.AppendSpellToBook( Spell::PETRIFY, true );
        check( Battle::learnSpellsAtBattleStart( learner, source, random ).size() == 1 && learner.HaveSpell( Spell::PETRIFY, true ),
               "a permanently authored spell with no random sources can be copied" );
        prepare( learner, PlayerColor::BLUE ); prepare( source, PlayerColor::RED, 0 );
        Artifact scroll( Artifact::SPELL_SCROLL ); scroll.SetSpell( Spell::FIREBALL );
        source.GetBagArtifacts().PushArtifact( scroll ); source.GetBagArtifacts().PushArtifact( Artifact::SOLMYRS_LAMP );
        source.AppendSpellToBook( Spell::SUMMONGENIE, true );
        source.AppendSpellToBook( Spell::DIMENSIONDOOR, true );
        check( source.HaveSpell( Spell::FIREBALL ) && source.HaveSpell( Spell::SUMMONGENIE ), "artifact fixtures grant spells" );
        check( Battle::learnSpellsAtBattleStart( learner, source, random ).empty(), "artifact-only grants, unique Solmyr and adventure spells cannot be copied" );
        source.AppendSpellToBook( Spell::FIREBALL, true );
        learner.GetBagArtifacts().PushArtifact( scroll );
        check( Battle::learnSpellsAtBattleStart( learner, source, random ).size() == 1 && learner.HaveSpell( Spell::FIREBALL, true ),
               "permanent entries remain eligible when either side also holds a scroll for them" );
        check( Battle::learnSpellsAtBattleStart( learner, source, random ).empty(), "already-known permanent spells cannot be learned again" );
        prepare( learner, PlayerColor::BLUE, 0 );
        check( Battle::learnSpellsAtBattleStart( learner, source, random ).empty(), "Divination is required" );
        prepare( learner, PlayerColor::BLUE ); source.SpellBookDeactivate();
        check( Battle::learnSpellsAtBattleStart( learner, source, random ).empty(), "opponent needs a spellbook" );
        source.SpellBookActivate(); source.AppendSpellToBook( Spell::FIREBALL, true ); learner.SpellBookDeactivate();
        check( Battle::learnSpellsAtBattleStart( learner, source, random ).empty(), "learner needs a spellbook" );
    }
    void groupsAndReplay()
    {
        yaml( "skills:\n  divination:\n    enabled: true\nspells:\n  summon_elementals: [guild_castle]\n  set_guardian: [guild_castle]\n  resist_elements: [guild_castle]\n" );
        Heroes learner( Heroes::SIRGALLANTH, Race::KNGT ), source( Heroes::ALAMAR, Race::WRLK );
        prepare( learner, PlayerColor::BLUE ); prepare( source, PlayerColor::RED, 0 );
        source.AppendSpellToBook( Spell::SUMMONELEMENTALS, true );
        source.AppendSpellToBook( Spell::RESISTELEMENTS, true );
        source.AppendSpellToBook( Spell::SETGUARDIAN, true );
        // Simulate a hero with one previously learned variant when grouped rules are enabled.
        learner.AppendSpellToBook( Spell::SUMMONELEMENTALS, true );
        for ( const int spell : { Spell::SUMMONAELEMENT, Spell::SUMMONFELEMENT, Spell::SUMMONWELEMENT } ) learner.removeSpellFromBook( spell );
        const auto original = learner.getMagicBookSpells();
        SpellStorage first;
        {
            Rand::PCG32 random( 15 );
            Battle::Arena arena( learner.GetArmy(), source.GetArmy(), 0, false, random );
            first = learner.getMagicBookSpells();
            check( first.size() == 8 && learner.HaveSpell( Spell::SUMMONELEMENTALS, true ) && learner.HaveSpell( Spell::RESISTELEMENTS, true )
                       && !learner.HaveSpell( Spell::SETGUARDIAN, true ) && arena.GetTurnNumber() == 0,
                   "grouped combat spells teach all variants before turn one; adventure guardians are excluded" );
            arena.undoOpeningSpellLearning();
            check( learner.getMagicBookSpells() == original, "replay rollback preserves preexisting group variants" );
            arena.undoOpeningSpellLearning();
            check( learner.getMagicBookSpells() == original, "rollback is idempotent" );
        }
        {
            Rand::PCG32 random( 15 );
            Battle::Arena replay( learner.GetArmy(), source.GetArmy(), 0, false, random, false );
            check( learner.getMagicBookSpells() == first, "manual replay repeats learning without extra picks" );
        }
        prepare( learner, PlayerColor::BLUE ); prepare( source, PlayerColor::RED, 0 );
        Artifact scroll( Artifact::SPELL_SCROLL ); scroll.SetSpell( Spell::SUMMONELEMENTALS ); source.GetBagArtifacts().PushArtifact( scroll );
        Rand::PCG32 random( 0 );
        check( Battle::learnSpellsAtBattleStart( learner, source, random ).empty(), "group scroll grants are not permanent knowledge" );
    }
    void costs()
    {
        preset( "exCasters" );
        Heroes hero( Heroes::ALAMAR, Race::WRLK );
        const std::array<int, 10> discounted{ Spell::VIEWMINES, Spell::VIEWRESOURCES, Spell::VIEWARTIFACTS, Spell::VIEWTOWNS,
            Spell::VIEWHEROES, Spell::VIEWALL, Spell::VISIONS, Spell::IDENTIFYHERO, Spell::SCRY, Spell::CLAIRVOYANCE };
        prepare( hero, PlayerColor::BLUE, 0 );
        std::array<uint32_t, 10> ordinary;
        for ( size_t i = 0; i < discounted.size(); ++i ) ordinary[i] = Spell( discounted[i] ).spellPoints( &hero );
        const auto fireballCost = Spell( Spell::FIREBALL ).spellPoints( &hero );
        for ( int mastery = 1; mastery <= 3; ++mastery ) {
            hero.GetSecondarySkills().AddSkill( { divination, mastery } );
            for ( size_t i = 0; i < discounted.size(); ++i ) {
                const uint32_t expected = mastery < 2 ? ordinary[i] : std::max( 1U, ordinary[i] / 2 );
                check( Spell( discounted[i] ).spellPoints( &hero ) == expected, "only Advanced and Expert halve all ten information spell costs, rounding down with minimum one" );
                check( Spell( discounted[i] ).spellPoints() == ordinary[i], "skill discounts do not change global spell costs" );
            }
            check( Spell( Spell::FIREBALL ).spellPoints( &hero ) == fireballCost, "unrelated spells retain their class-adjusted cost" );
        }
        check( Spell( Spell::SCRY ).spellPoints( &hero ) == 1 && Spell( Spell::CLAIRVOYANCE ).spellPoints( &hero ) == 3, "ex preset costs are 1 and 3 MP" );
    }
    void availabilityAndPersistence()
    {
        for ( const char * name : { "exRebalance", "exCasters", "exUnlimited" } ) {
            preset( name );
            const bool casters = std::string( name ) != "exRebalance";
            check( Rules::get().isSkillBanned( divination ) != casters && Rules::get().isSkillBanned( Skill::Secondary::EAGLE_EYE ) == casters, "presets select original Eagle Eye or distinct Divination" );
            const auto huts = GameStatic::getSecondarySkillsForWitchsHut();
            check( ( std::find( huts.begin(), huts.end(), divination ) != huts.end() ) == casters
                       && ( std::find( huts.begin(), huts.end(), Skill::Secondary::EAGLE_EYE ) != huts.end() ) != casters,
                   "random witch hut skill pools obey preset switches" );
            if ( casters ) {
                for ( const auto & [id, profile] : Rules::get().heroClasses() )
                    check( profile.properties.weightsOfSecondarySkills.divination > 0 && profile.properties.weightsOfSecondarySkills.eagleeye == 0,
                           "all twelve classes transfer Eagle Eye offer weight to Divination" );
            }
            Skill::SecSkills empty;
            bool seen = false;
            for ( uint32_t seed = 0; seed < 400; ++seed ) {
                const auto offer = empty.FindSkillsForLevelUp( Race::KNGT, seed, seed + 1 );
                const int wanted = casters ? divination : Skill::Secondary::EAGLE_EYE;
                const int excluded = casters ? Skill::Secondary::EAGLE_EYE : divination;
                check( offer.first.Skill() != excluded && offer.second.Skill() != excluded, "level-up offers exclude the disabled skill" );
                seen |= offer.first.Skill() == wanted || offer.second.Skill() == wanted;
            }
            check( seen, "enabled skill can appear in ordinary level-up offers" );
        }
        Heroes hero( Heroes::SIRGALLANTH, Race::KNGT ); prepare( hero, PlayerColor::BLUE, 2 );
        RWStreamBuf rules, saved;
        fheroes2ex::saveScenarioRules( rules ); saved << hero;
        Rules::reset();
        check( Rules::get().isSkillBanned( divination ) && !Rules::get().isSkillBanned( Skill::Secondary::EAGLE_EYE ), "Standard retains original Eagle Eye" );
        Heroes explicitHero( Heroes::ALAMAR, Race::WRLK ); prepare( explicitHero, PlayerColor::RED, 1 );
        explicitHero.AppendSpellToBook( Spell::FIREBALL, true );
        Rand::PCG32 random( 0 );
        check( Battle::learnSpellsAtBattleStart( hero, explicitHero, random ).isPresentSpell( Spell::FIREBALL ),
               "explicitly assigned Divination works under Original rules" );
        fheroes2ex::loadScenarioRules( rules );
        Heroes restored; saved >> restored;
        check( !rules.fail() && !saved.fail() && restored.GetLevelSkill( divination ) == 2 && Rules::get().isSkillEnabled( divination )
                   && Rules::get().isSkillBanned( Skill::Secondary::EAGLE_EYE ), "hero mastery and skill switches survive save round trip" );
        check( std::string( Skill::Secondary( divination, 3 ).GetName() ) == "Expert Divination", "localized mastery name is available" );
        check( Skill::Secondary::EAGLE_EYE == 12 && Skill::Secondary::OFFENSE == 16 && divination == 17, "existing serialized skill IDs remain stable" );
    }
}

int main()
{
    try {
        Settings::Get().SetProgramPath( FHEROES2EX_SOURCE_DIR "/fheroes2ex" );
        world.generateBattleOnlyMap( Maps::Ground::GRASS );
        Settings::Get().GetPlayers().Init( Color::allPlayerColors() );
        for ( const auto color : PlayerColorsVector( Color::allPlayerColors() ) ) Players::Get( color )->SetControl( CONTROL_AI );
        guaranteedPicks(); eligibility(); groupsAndReplay(); costs(); availabilityAndPersistence();
        std::cout << "Divination learning, spell sources, Wisdom, costs, presets, replay and persistence passed\n";
        return 0;
    }
    catch ( const std::exception & error ) {
        std::cerr << error.what() << '\n'; return 1;
    }
}
