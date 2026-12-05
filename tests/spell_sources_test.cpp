// fheroes2ex: independent spell generation sources and inherited tuning. GPL-2.0-or-later.
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

#include "artifact.h"
#include "game_static.h"
#include "heroes.h"
#include "mageguild.h"
#include "maps_tiles.h"
#include "maps_tiles_helper.h"
#include "mp2.h"
#include "race.h"
#include "scenario_rules.h"
#include "serialize.h"
#include "settings.h"
#include "spell.h"
#include "world.h"

namespace
{
    using Rules = fheroes2ex::ScenarioRules;
    using Source = Spell::Source;
    const std::pair<const char *, Source> sources[]{ { "guild_castle", Source::CastleGuild }, { "guild_adventure_map", Source::AdventureGuild },
                                                    { "pyramid", Source::Pyramid }, { "artifact", Source::Artifact } };
    void check( const bool condition, const char * message )
    {
        if ( !condition ) throw std::runtime_error( message );
    }
    void load( const std::string & yaml )
    {
        std::string error;
        check( Rules::loadYaml( yaml, error ), error.c_str() );
    }
    void defaults()
    {
        Rules::reset();
        check( ( Artifact( Artifact::SPELL_SCROLL ).Level() & Artifact::ART_LEVEL_ALL_NORMAL ) == 0,
               "scrolls remain excluded from the random artifact pool" );
        for ( int spell = Spell::NONE + 1; spell < Spell::PETRIFY; ++spell ) {
            if ( Spell( spell ).Level() < 1 ) continue;
            for ( const auto & [name, source] : sources ) check( Rules::get().isSpellAllowed( spell, source ), "original spells implicitly allow every source" );
        }
        for ( int spell = Spell::PETRIFY; spell < Spell::SPELL_COUNT; ++spell ) {
            for ( const auto & [name, source] : sources ) check( !Rules::get().isSpellAllowed( spell, source ), "new spells implicitly allow no random sources" );
        }
    }
    void originalExplicitGrants()
    {
        Rules::reset();
        Heroes hero( Heroes::LORDKILBURN, Race::KNGT );
        hero.SpellBookActivate();
        hero.SetSpellPoints( 50 );
        Artifact scroll( Artifact::SPELL_SCROLL );
        scroll.SetSpell( Spell::DOOM );
        check( hero.GetBagArtifacts().PushArtifact( scroll ), "give the hero an explicitly placed fork scroll" );
        hero.AppendSpellToBook( Spell::SCRY, true );
        check( hero.HaveSpell( Spell::SCRY, true ) && hero.getAllSpells().isPresentSpell( Spell::SCRY )
                   && hero.getAllSpells().isPresentSpell( Spell::DOOM ) && hero.CanCastSpell( Spell::DOOM ),
               "Original rules support explicitly taught fork spells and fixed scrolls" );

        hero.LearnSkill( { Skill::Secondary::HEALING, Skill::Level::EXPERT } );
        check( hero.GetLevelSkill( Skill::Secondary::HEALING ) == Skill::Level::EXPERT, "Original rules honor directly assigned fork skills" );
        for ( const int skill : { Skill::Secondary::ARMORER, Skill::Secondary::OFFENSE, Skill::Secondary::DIVINATION, Skill::Secondary::HEALING } ) {
            check( !GameStatic::isSecondarySkillAvailableForRandom( skill ), "fork skills stay out of Original's random pool" );
        }

        MageGuild guild;
        guild.initialize( Race::KNGT, false, { { 30, Spell::PETRIFY } }, {} );
        const SpellStorage guildSpells = guild.GetSpells( 4, false, 4 );
        check( guildSpells.isPresentSpell( Spell::PETRIFY ), "Original rules keep an explicitly assigned guild spell" );
        hero.LearnSkill( { Skill::Secondary::WISDOM, Skill::Level::ADVANCED } );
        hero.AppendSpellsToBook( guildSpells );
        check( hero.HaveSpell( Spell::PETRIFY, true ) && hero.CanCastSpell( Spell::PETRIFY ), "an assigned Petrify can be learned and cast in Original rules" );

        hero.LearnSkill( { Skill::Secondary::WISDOM, Skill::Level::EXPERT } );
        check( !hero.canLearnSpellFromPyramid( Spell::SUMMONGENIES ) && hero.learnSpellFromPyramid( Spell::SUMMONGENIES, true )
                   && hero.HaveSpell( Spell::SUMMONGENIES, true ),
               "an assigned Pyramid reward bypasses Original's random spell sources" );
    }
    void everySourceCombination()
    {
        world.generateUninitializedMap( 36 );
        for ( size_t i = 0; i < world.getSize(); ++i ) world.getTile( static_cast<int32_t>( i ) ).setIndex( static_cast<int32_t>( i ) );
        const std::string others = "  haste: []\n  slow: []\n  bless: []\n  curse: []\n  stoneskin: []\n  dispel: []\n  arrow: []\n"
                                   "  shield: []\n  bloodlust: []\n  view_resources: []\n  view_mines: []\n";
        for ( uint32_t mask = 0; mask < 16; ++mask ) {
            std::string yaml = "version: 1\nspells:\n" + others + "  cure:\n";
            if ( mask == 0 ) yaml = "version: 1\nspells:\n" + others + "  cure: []\n";
            else for ( size_t i = 0; i < 4; ++i ) if ( mask & ( 1U << i ) ) yaml += "    - " + std::string( sources[i].first ) + "\n";
            yaml += "spell_overrides:\n  cure:\n    mana_cost: 8\n    power_multiplier: 17\n";
            load( yaml );
            for ( size_t i = 0; i < 4; ++i ) {
                const bool allowed = ( mask & ( 1U << i ) ) != 0;
                check( Rules::get().isSpellAllowed( Spell::CURE, sources[i].second ) == allowed, "source list replaces implicit permissions" );
                const auto spell = Spell::getRandomSpell( 1, sources[i].second );
                check( spell == ( allowed ? Spell::CURE : Spell::NONE ), "each random generator uses its own independent source list" );
            }
            MageGuild guild; guild.initialize( Race::KNGT, false );
            check( guild.GetSpells( 1, false ).isPresentSpell( Spell::CURE ) == ( ( mask & 1 ) != 0 ), "castle guild uses guild_castle" );
            auto & shrine = world.getTile( 100 );
            shrine.metadata().fill( 0 ); shrine.setMainObjectType( MP2::OBJ_SHRINE_FIRST_CIRCLE );
            Maps::setInitialObjectInfo( shrine );
            check( Maps::getSpellFromTile( shrine ) == ( mask & 2 ? Spell::CURE : Spell::NONE ), "adventure shrines use guild_adventure_map" );
            Artifact scroll( Artifact::SPELL_SCROLL ); scroll.SetSpell( Spell::RANDOM1 );
            check( scroll.getSpellId() == ( mask & 8 ? Spell::CURE : Spell::NONE ), "random spell scrolls use artifact" );
            auto & placedScroll = world.getTile( 200 );
            placedScroll.metadata().fill( 0 );
            placedScroll.setMainObjectType( MP2::OBJ_ARTIFACT );
            placedScroll.getMainObjectPart() = Maps::ObjectPart( Maps::OBJECT_LAYER, 10000 + mask, MP2::OBJ_ICN_TYPE_OBJNARTI,
                                                                 static_cast<uint8_t>( Artifact( Artifact::SPELL_SCROLL ).IndexSpriteMap() ) );
            placedScroll.metadata()[0] = Spell::RANDOM1 - 1;
            Maps::setInitialObjectInfo( placedScroll );
            if ( mask & 8 ) {
                check( Maps::getArtifactFromTile( placedScroll ).getSpellId() == Spell::CURE, "placed random scroll resolves only to an allowed spell" );
                RWStreamBuf saved; saved << placedScroll;
                Maps::Tile restored; saved >> restored;
                check( !saved.fail() && Maps::getArtifactFromTile( restored ).getSpellId() == Spell::CURE,
                       "random scroll's resolved spell persists instead of rerolling" );
            }
            else check( placedScroll.getMainObjectType() != MP2::OBJ_ARTIFACT, "a placed random scroll with an empty pool is safely removed" );
            check( Spell( Spell::CURE ).spellPoints() == 8 && Spell( Spell::CURE ).Restore() == 17, "source configuration does not change numeric tuning" );
            Heroes hero( Heroes::SIRGALLANTH, Race::KNGT );
            hero.SpellBookActivate();
            Artifact fixed( Artifact::SPELL_SCROLL ); fixed.SetSpell( Spell::CURE ); hero.GetBagArtifacts().PushArtifact( fixed );
            check( hero.HaveSpell( Spell::CURE ) && hero.getAllSpells().isPresentSpell( Spell::CURE ),
                   "an explicitly assigned scroll remains usable and visible regardless of source permissions" );
            hero.GetBagArtifacts().RemoveArtifact( fixed );
            hero.AppendSpellToBook( Spell::CURE );
            check( hero.HaveSpell( Spell::CURE ), "explicitly granted spells remain usable even with no allowed random sources" );
        }
    }
    void groupsAndNewSpells()
    {
        load( "version: 1\nspells:\n  summon_elementals: [pyramid]\n  resist_elements: [artifact]\n  implosion: [artifact]\n" );
        check( Spell( Spell::SUMMONEELEMENT ).learningSpell() == Spell::SUMMONELEMENTALS, "configured groups collapse native variants" );
        for ( const auto variant : Spell( Spell::SUMMONELEMENTALS ).variants() ) {
            check( Rules::get().isSpellAllowed( variant.GetID(), Source::Pyramid ) && !Rules::get().isSpellAllowed( variant.GetID(), Source::CastleGuild ),
                   "all group variants inherit the group's source list" );
        }
        check( Rules::get().isSpellAllowed( Spell::RESISTAIR, Source::Artifact ) && !Rules::get().isSpellAllowed( Spell::RESISTAIR, Source::AdventureGuild ),
               "new spell variants inherit artifact-only availability" );
        const auto catalog = Spell::getAllSpellIdsSuitableForSpellBook( 5 );
        check( std::find( catalog.begin(), catalog.end(), Spell::IMPLOSION ) != catalog.end(), "artifact-only new spells remain candidates for their permitted generator" );
        load( "version: 1\nspells:\n  fireball: []\n  fireblast: []\n  lightningbolt: []\n  chainlightning: []\n  teleport: []\n  cure: []\n  masscure: []\n  resurrect: []\n  resurrecttrue: []\n  haste: []\n  masshaste: []\n  slow: []\n  massslow: []\n  blind: []\n  bless: []\n  massbless: []\n  stoneskin: []\n  steelskin: []\n  curse: []\n  masscurse: []\n  holyword: []\n  holyshout: []\n  antimagic: []\n  dispel: []\n  massdispel: []\n  arrow: []\n  berserker: []\n  armageddon: []\n  elementalstorm: []\n  meteorshower: []\n  paralyze: []\n  hypnotize: []\n  coldray: []\n  coldring: []\n  disruptingray: []\n  deathripple: []\n  deathwave: []\n  dragonslayer: []\n  bloodlust: []\n  animatedead: []\n  mirrorimage: []\n  shield: []\n  massshield: []\n  summon_elementals: []\n  summoneelement: []\n  summonaelement: []\n  summonfelement: []\n  summonwelement: []\n  earthquake: []\n  viewmines: []\n  viewresources: []\n  viewartifacts: []\n  viewtowns: []\n  viewheroes: []\n  viewall: []\n  identifyhero: []\n  summonboat: []\n  dimensiondoor: []\n  towngate: []\n  townportal: []\n  visions: []\n  haunt: []\n  set_guardian: []\n  seteguardian: []\n  setaguardian: []\n  setfguardian: []\n  setwguardian: []\n  implosion: [artifact]\n" );
        for ( int i = 0; i < 20; ++i ) {
            Artifact scroll( Artifact::SPELL_SCROLL ); scroll.SetSpell( Spell::RANDOM );
            check( scroll.getSpellId() == Spell::IMPLOSION, "any-level random scroll skips empty levels when only a level-5 spell is permitted" );
        }
        load( "version: 1\nspells:\n  summon_elementals: []\n" );
        for ( const auto variant : Spell( Spell::SUMMONELEMENTALS ).variants() ) {
            check( variant.learningSpell() == variant, "an empty new group leaves the original individual spell representation" );
            for ( const auto & [name, source] : sources ) check( Rules::get().isSpellAllowed( variant.GetID(), source ), "an explicitly empty new group matches its omitted default without changing original spell defaults" );
        }
        const auto before = Rules::get().yaml();
        for ( const char * invalid : { "[guild]", "[unknown]", "[artifact, artifact]", "guild_castle" } ) {
            std::string error;
            check( !Rules::loadYaml( std::string( "version: 1\nspells:\n  cure: " ) + invalid + "\n", error ) && !error.empty()
                       && Rules::get().yaml() == before, "invalid source lists fail transactionally" );
        }
    }
    void importsAndPersistence()
    {
        const auto directory = std::filesystem::temp_directory_path()
                               / ( "fheroes2ex-spell-sources-" + std::to_string( std::chrono::steady_clock::now().time_since_epoch().count() ) );
        std::filesystem::create_directories( directory );
        struct Cleanup { std::filesystem::path path; ~Cleanup() { std::filesystem::remove_all( path ); } } cleanup{ directory };
        { std::ofstream file( directory / "base.yaml" ); file << "version: 1\nspell_overrides:\n  cure:\n    mana_cost: 8\n    power_multiplier: 17\n"; }
        { std::ofstream file( directory / "child.yaml" ); file << "import: [base]\nspells:\n  Cure: [guild_adventure_map]\nspell_overrides:\n  CURE:\n    mana_cost: 9\n"; }
        std::string error;
        check( Rules::loadFile( ( directory / "child.yaml" ).string(), error ), error.c_str() );
        check( Spell( Spell::CURE ).spellPoints() == 9 && Spell( Spell::CURE ).Restore() == 17,
               "source lists preserve inherited tuning while local stat fields override" );
        check( Rules::get().isSpellAllowed( Spell::CURE, Source::AdventureGuild ) && !Rules::get().isSpellAllowed( Spell::CURE, Source::CastleGuild ),
               "imports normalize spell identities and independently merge availability and tuning" );
        RWStreamBuf saved; fheroes2ex::saveScenarioRules( saved ); Rules::reset(); fheroes2ex::loadScenarioRules( saved );
        check( !saved.fail() && Rules::get().isSpellAllowed( Spell::CURE, Source::AdventureGuild )
                   && !Rules::get().isSpellAllowed( Spell::CURE, Source::CastleGuild ) && Spell( Spell::CURE ).Restore() == 17,
               "saved rules retain exact source lists and tuning" );
    }
}
int main()
{
    try {
        Settings::Get().SetProgramPath( FHEROES2EX_SOURCE_DIR "/fheroes2ex" );
        Settings::Get().EnablePriceOfLoyaltySupport( true );
        defaults(); originalExplicitGrants(); everySourceCombination(); groupsAndNewSpells(); importsAndPersistence();
        std::cout << "Spell sources, defaults, groups, imports and persistence passed\n";
        return 0;
    }
    catch ( const std::exception & error ) { std::cerr << error.what() << '\n'; return 1; }
}
