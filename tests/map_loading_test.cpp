// fheroes2ex: serialized adventure-object compatibility and real-map loading. GPL-2.0-or-later.
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "artifact.h"
#include "artifact_info.h"
#include "castle.h"
#include "game.h"
#include "ground.h"
#include "heroes.h"
#include "map_format_info.h"
#include "map_object_info.h"
#include "maps_fileinfo.h"
#include "maps_tiles.h"
#include "maps_tiles_helper.h"
#include "players.h"
#include "race.h"
#include "skill.h"
#include "serialize.h"
#include "scenario_rules.h"
#include "settings.h"
#include "spell.h"
#include "world.h"

namespace
{
    void check( const bool condition, const std::string & message )
    {
        if ( !condition ) {
            throw std::runtime_error( message );
        }
    }

    void loadShippedMaps()
    {
        Settings & settings = Settings::Get();
        settings.SetProgramPath( FHEROES2EX_SOURCE_DIR "/fheroes2ex" );
        settings.SetGameType( Game::TYPE_STANDARD );
        settings.EnablePriceOfLoyaltySupport( true );
        std::vector<std::filesystem::path> maps;
        for ( const auto & entry : std::filesystem::directory_iterator( FHEROES2EX_SOURCE_DIR "/maps" ) ) {
            if ( entry.path().extension() == ".fh2m" ) {
                maps.push_back( entry.path() );
            }
        }
        std::sort( maps.begin(), maps.end() );
        check( !maps.empty(), "no shipped maps found" );
        for ( const std::string ruleset : { "original", "exRebalance.yaml", "exCasters.yaml", "exUnlimited.yaml" } ) {
            for ( const auto & map : maps ) {
                std::cout << "Loading " << map.filename() << " with " << ruleset << std::endl;
                Maps::FileInfo info;
                check( info.readResurrectionMap( map.string(), false, fheroes2::SupportedLanguage::English ), "read map header: " + map.string() );
                settings.setCurrentMapInfo( std::move( info ) );
                for ( const auto color :
                      PlayerColorsVector( settings.getCurrentMapInfo().colorsAvailableForHumans | settings.getCurrentMapInfo().colorsAvailableForComp ) ) {
                    Players::Get( color )->SetControl( CONTROL_AI );
                }
                settings.GetPlayers().SetStartGame();
                settings.setScenarioRuleset( map.string(), ruleset );
                check( world.loadResurrectionMap( map.string() ), "load map: " + map.string() );
                for ( size_t i = 0; i < world.getSize(); ++i ) {
                    const auto & tile = world.getTile( static_cast<int32_t>( i ) );
                    if ( tile.getMainObjectType( false ) == MP2::OBJ_ARTIFACT ) {
                        const Artifact artifact = Maps::getArtifactFromTile( tile );
                        check( artifact.isValid() && !artifact.isExtendedCombination(), "existing ground artifacts decode without creating combination artifacts" );
                    }
                }
            }
        }
    }

    void loadNativeMapWithTravelRules()
    {
        const char * dataRoot = std::getenv( "FHEROES2_DATA" );
        if ( dataRoot == nullptr ) {
            return;
        }
        const auto map = std::filesystem::path( dataRoot ) / "maps" / "BROKENA.MP2";
        if ( !std::filesystem::exists( map ) ) {
            return;
        }

        auto & settings = Settings::Get();
        Maps::FileInfo info;
        check( info.readMP2Map( map.string(), false ), "read Broken Alliance header" );
        settings.setCurrentMapInfo( std::move( info ) );
        for ( const auto color : PlayerColorsVector( settings.getCurrentMapInfo().colorsAvailableForHumans | settings.getCurrentMapInfo().colorsAvailableForComp ) ) {
            Players::Get( color )->SetControl( CONTROL_AI );
        }
        settings.GetPlayers().SetStartGame();
        settings.setScenarioRuleset( map.string(), "exUnlimited.yaml" );
        check( world.LoadMapMP2( map.string(), true ) && fheroes2ex::ScenarioRules::get().adaptToTerrain(),
               "original map loading supports travel-aware presets" );
        check( world.GetHeroes( Heroes::GEM ) != nullptr, "the complete roster is available after staged MP2 loading" );
    }

    void objectTableCompatibility()
    {
        fheroes2ex::ScenarioRules::reset();
        const auto & objects = Maps::getObjectsByGroup( Maps::ObjectGroup::ADVENTURE_ARTIFACTS );
        const size_t nativeCount = Artifact::MAGIC_BOOK - Artifact::ARCANE_NECKLACE + 1 + Artifact::SPADE_NECROMANCY - Artifact::SPELL_SCROLL + 1;
        check( objects.size() == nativeCount + 5 + Artifact::ARTIFACT_COUNT - Artifact::BLACK_COWL, "new artifact definitions append to the native object table" );
        const MP2::MapObjectType randomTypes[] = { MP2::OBJ_RANDOM_ARTIFACT, MP2::OBJ_RANDOM_ARTIFACT_TREASURE, MP2::OBJ_RANDOM_ARTIFACT_MINOR,
                                                   MP2::OBJ_RANDOM_ARTIFACT_MAJOR, MP2::OBJ_RANDOM_ULTIMATE_ARTIFACT };
        for ( size_t i = 0; i < 5; ++i ) {
            check( objects[nativeCount + i].objectType == randomTypes[i], "random artifact object indices must remain stable" );
        }
        for ( size_t i = 0; i < nativeCount + 5; ++i ) {
            check( !Artifact( static_cast<int>( objects[i].metadata[0] ) ).isExtendedCombination(), "native object indices never become combination artifacts" );
        }
        for ( int id = Artifact::BLACK_COWL; id < Artifact::ARTIFACT_COUNT; ++id ) {
            const auto & object = objects[nativeCount + 5 + id - Artifact::BLACK_COWL];
            check( object.metadata[0] == static_cast<uint32_t>( id ) && object.objectType == MP2::OBJ_ARTIFACT,
                   "editor definitions identify each manually placeable combination artifact" );
            check( object.groundLevelParts.front().icnIndex == Artifact( id ).IndexSpriteMap()
                       && Artifact::getArtifactFromMapSpriteIndex( Artifact( id ).IndexSpriteMap() ).GetID() == id,
                   "new map sprite indices round-trip and do not collide with the Magic Book" );
            check( Artifact( id ).Level() == Artifact::ART_NORANDOM, "map placement does not add combinations to random treasure pools" );
        }
    }
    void placedArtifactPersistence()
    {
        world.generateUninitializedMap( 20 );
        world.setUniformTerrain( Maps::Ground::GRASS );
        for ( size_t i = 0; i < world.getSize(); ++i ) {
            world.getTile( static_cast<int32_t>( i ) ).setIndex( static_cast<int32_t>( i ) );
        }
        for ( int id = Artifact::BLACK_COWL; id < Artifact::ARTIFACT_COUNT; ++id ) {
            auto & tile = world.getTile( 41 + id - Artifact::BLACK_COWL );
            tile.setMainObjectType( MP2::OBJ_ARTIFACT );
            tile.getMainObjectPart()
                = Maps::ObjectPart( Maps::OBJECT_LAYER, 1000 + id, MP2::OBJ_ICN_TYPE_OBJNARTI, static_cast<uint8_t>( Artifact( id ).IndexSpriteMap() ) );
            Maps::setInitialObjectInfo( tile );
            check( Maps::getArtifactFromTile( tile ).GetID() == id, "placed combination artwork resolves to the correct pickup" );
        }
        RWStreamBuf snapshot;
        snapshot << world;
        snapshot >> world;
        check( !snapshot.fail(), "world with new artifact frames survives serialization" );
        for ( int id = Artifact::BLACK_COWL; id < Artifact::ARTIFACT_COUNT; ++id ) {
            const auto & tile = world.getTile( 41 + id - Artifact::BLACK_COWL );
            check( tile.getMainObjectPart().icnIndex == Artifact( id ).IndexSpriteMap() && Maps::getArtifactFromTile( tile ).GetID() == id,
                   "save restores new map art and artifact identity together" );
        }
    }

    void placedScrollSpellPersistence()
    {
        Maps::Map_Format::MapFormat map;
        check( Maps::Map_Format::loadMap( FHEROES2EX_SOURCE_DIR "/maps/7_deserts.fh2m", map ), "load editor scroll fixture template" );
        const auto & artifacts = Maps::getObjectsByGroup( Maps::ObjectGroup::ADVENTURE_ARTIFACTS );
        const auto scrollObject = std::find_if( artifacts.begin(), artifacts.end(), []( const auto & object ) {
            return object.objectType == MP2::OBJ_ARTIFACT && object.metadata[0] == Artifact::SPELL_SCROLL;
        } );
        check( scrollObject != artifacts.end(), "editor has a spell scroll object definition" );
        const uint32_t scrollIndex = static_cast<uint32_t>( std::distance( artifacts.begin(), scrollObject ) );
        uint32_t uid = 0;
        for ( const auto & tile : map.tiles ) {
            for ( const auto & object : tile.objects ) uid = std::max( uid, object.id );
        }
        // Match editor placement: store an object-table index and the selected full spell ID in artifact metadata.
        std::vector<std::pair<int32_t, int>> placed;
        int32_t cell = map.width * 3 + 3;
        std::vector<int> spells{ Spell::FIREBALL, Spell::SETWGUARDIAN, Spell::DISJUNCTION, Spell::REGENERATION, Spell::DOOM,
                                 Spell::MASSRESISTELEMENTS, Spell::MASSRESISTFIRE, Spell::PHANTOMARCHER, Spell::PHANTOMARCHERS, Spell::BANISH };
        for ( int spell = Spell::PETRIFY; spell < Spell::DISJUNCTION; ++spell ) spells.push_back( spell );
        for ( const int spell : spells ) {
            for ( ; cell < static_cast<int32_t>( map.tiles.size() ) - map.width; ++cell ) {
                const int x = cell % map.width;
                if ( x < 3 || x >= map.width - 3 ) continue;
                bool clear = true;
                for ( const int offset : { -map.width - 1, -map.width, -map.width + 1, -1, 0, 1, map.width - 1, map.width, map.width + 1 } ) {
                    clear = clear && map.tiles[cell + offset].objects.empty();
                }
                if ( clear ) break;
            }
            check( cell < static_cast<int32_t>( map.tiles.size() ) - map.width, "find clear tiles for editor scrolls" );
            ++uid;
            map.tiles[cell].objects.push_back( { uid, Maps::ObjectGroup::ADVENTURE_ARTIFACTS, scrollIndex } );
            map.artifactMetadata[uid].selected = { spell };
            placed.emplace_back( cell, spell );
            ++cell;
        }
        const auto filename = std::filesystem::temp_directory_path()
                              / ( "fheroes2ex-scroll-spells-" + std::to_string( std::chrono::steady_clock::now().time_since_epoch().count() ) + ".fh2m" );
        check( Maps::Map_Format::saveMap( filename.string(), map ), "save editor-authored scroll map" );
        Settings & settings = Settings::Get();
        for ( const std::string ruleset : { "original", "exRebalance.yaml" } ) {
            Maps::FileInfo info;
            check( info.readResurrectionMap( filename.string(), false, fheroes2::SupportedLanguage::English ), "read saved scroll map header" );
            settings.setCurrentMapInfo( std::move( info ) );
            for ( const auto color : PlayerColorsVector( settings.getCurrentMapInfo().colorsAvailableForHumans
                                                        | settings.getCurrentMapInfo().colorsAvailableForComp ) ) {
                Players::Get( color )->SetControl( CONTROL_AI );
            }
            settings.GetPlayers().SetStartGame();
            settings.setScenarioRuleset( filename.string(), ruleset );
            check( world.loadResurrectionMap( filename.string() ), "load editor scroll map as a playable scenario" );
            const auto verifyScrolls = [&]() {
                for ( const auto & [tileIndex, spell] : placed ) {
                    const Artifact scroll = Maps::getArtifactFromTile( world.getTile( tileIndex ) );
                    check( scroll.GetID() == Artifact::SPELL_SCROLL && scroll.getSpellId() == spell,
                           "placed " + std::string( Spell( spell ).GetName() ) + " scroll retains its spell in game (" + ruleset + ")" );
                }
            };
            verifyScrolls();
            RWStreamBuf savedGame;
            savedGame << world;
            savedGame >> world;
            check( !savedGame.fail(), "save and restore a world with extension spell scrolls" );
            verifyScrolls();
        }
        std::filesystem::remove( filename );
    }

    void placedSourceOverrides()
    {
        Maps::Map_Format::MapFormat map;
        check( Maps::Map_Format::loadMap( FHEROES2EX_SOURCE_DIR "/maps/7_deserts.fh2m", map ), "load authored sources template" );
        const auto & miscellaneousObjects = Maps::getObjectsByGroup( Maps::ObjectGroup::ADVENTURE_MISCELLANEOUS );
        for ( auto & tile : map.tiles ) {
            tile.terrainIndex = Maps::Ground::GRASS_START_IMAGE_INDEX + 38;
            // Keep the roster's default skills available for assertions. Authored hero metadata can overwrite
            // the skills of a randomly chosen roster member.
            tile.objects.erase( std::remove_if( tile.objects.begin(), tile.objects.end(), [&]( const auto & object ) {
                                    return object.group == Maps::ObjectGroup::KINGDOM_HEROES
                                           || ( object.group == Maps::ObjectGroup::ADVENTURE_MISCELLANEOUS
                                                && miscellaneousObjects.at( object.index ).objectType == MP2::OBJ_JAIL );
                                } ),
                                tile.objects.end() );
        }
        map.heroMetadata.clear();
        uint32_t uid = 0;
        for ( const auto & tile : map.tiles ) for ( const auto & object : tile.objects ) uid = std::max( uid, object.id );
        int32_t cell = map.width * 3 + 3;
        const auto place = [&]( const Maps::ObjectGroup group, const MP2::MapObjectType type, const std::vector<int32_t> & choices,
                                const int artifact = Artifact::UNKNOWN ) {
            const auto & objects = Maps::getObjectsByGroup( group );
            const auto found = std::find_if( objects.begin(), objects.end(), [&]( const auto & object ) {
                return object.objectType == type && ( artifact == Artifact::UNKNOWN || object.metadata[0] == static_cast<uint32_t>( artifact ) );
            } );
            check( found != objects.end(), "editor offers the requested source object" );
            for ( ; cell < static_cast<int32_t>( map.tiles.size() ) - map.width * 3; ++cell ) {
                const int x = cell % map.width;
                if ( x < 3 || x >= map.width - 3 ) continue;
                bool clear = true;
                for ( int y = -2; y <= 2; ++y ) for ( int dx = -2; dx <= 2; ++dx ) clear &= map.tiles[cell + y * map.width + dx].objects.empty();
                if ( clear ) break;
            }
            check( cell < static_cast<int32_t>( map.tiles.size() ) - map.width * 3, "find a clear source placement" );
            ++uid;
            map.tiles[cell].objects.push_back( { uid, group, static_cast<uint32_t>( std::distance( objects.begin(), found ) ) } );
            if ( group == Maps::ObjectGroup::ADVENTURE_ARTIFACTS ) {
                map.artifactMetadata[uid].selected = choices;
            }
            else if ( !choices.empty() ) {
                map.selectionObjectMetadata[uid].selectedItems = choices;
            }
            return cell++;
        };
        const int shrine = place( Maps::ObjectGroup::ADVENTURE_POWER_UPS, MP2::OBJ_SHRINE_FIRST_CIRCLE, { Spell::VIEWRESOURCES } );
        const int randomShrine = place( Maps::ObjectGroup::ADVENTURE_POWER_UPS, MP2::OBJ_SHRINE_FIRST_CIRCLE, { Spell::VIEWRESOURCES, Spell::ARROW } );
        const int emptyShrine = place( Maps::ObjectGroup::ADVENTURE_POWER_UPS, MP2::OBJ_SHRINE_FIRST_CIRCLE, { Spell::VIEWRESOURCES, Spell::VIEWMINES } );
        const int hut = place( Maps::ObjectGroup::ADVENTURE_MISCELLANEOUS, MP2::OBJ_WITCHS_HUT, { Skill::Secondary::DIPLOMACY } );
        const int randomHut = place( Maps::ObjectGroup::ADVENTURE_MISCELLANEOUS, MP2::OBJ_WITCHS_HUT,
                                     { Skill::Secondary::DIPLOMACY, Skill::Secondary::LOGISTICS } );
        const int forkShrine = place( Maps::ObjectGroup::ADVENTURE_POWER_UPS, MP2::OBJ_SHRINE_SECOND_CIRCLE, { Spell::SCRY } );
        const int mixedShrine = place( Maps::ObjectGroup::ADVENTURE_POWER_UPS, MP2::OBJ_SHRINE_SECOND_CIRCLE, { Spell::SCRY, Spell::BLIND } );
        const int forkHut = place( Maps::ObjectGroup::ADVENTURE_MISCELLANEOUS, MP2::OBJ_WITCHS_HUT, { Skill::Secondary::HEALING } );
        const int mixedHut = place( Maps::ObjectGroup::ADVENTURE_MISCELLANEOUS, MP2::OBJ_WITCHS_HUT, { Skill::Secondary::HEALING, Skill::Secondary::LOGISTICS } );
        const int cowl = place( Maps::ObjectGroup::ADVENTURE_ARTIFACTS, MP2::OBJ_ARTIFACT, {}, Artifact::BLACK_COWL );
        const int travelHut = place( Maps::ObjectGroup::ADVENTURE_MISCELLANEOUS, MP2::OBJ_WITCHS_HUT, { Skill::Secondary::NAVIGATION } );
        const int randomTravelHut = place( Maps::ObjectGroup::ADVENTURE_MISCELLANEOUS, MP2::OBJ_WITCHS_HUT,
                                           { Skill::Secondary::NAVIGATION, Skill::Secondary::PATHFINDING, Skill::Secondary::LOGISTICS } );
        const int fixedAstrolabe = place( Maps::ObjectGroup::ADVENTURE_ARTIFACTS, MP2::OBJ_ARTIFACT, {}, Artifact::SAILORS_ASTROLABE_MOBILITY );
        const int randomTravelArtifact = place( Maps::ObjectGroup::ADVENTURE_ARTIFACTS, MP2::OBJ_RANDOM_ARTIFACT,
                                                { Artifact::SAILORS_ASTROLABE_MOBILITY, Artifact::MASTHEAD, Artifact::TRUE_COMPASS_MOBILITY } );
        const int boat = place( Maps::ObjectGroup::ADVENTURE_WATER, MP2::OBJ_BOAT, {} );
        const auto boatObjects = map.tiles[boat].objects;
        map.tiles[boat].objects.clear();
        map.tiles[boat].terrainIndex = Maps::Ground::WATER_START_IMAGE_INDEX + 16;
        const auto filename = std::filesystem::temp_directory_path()
                              / ( "fheroes2ex-authored-sources-" + std::to_string( std::chrono::steady_clock::now().time_since_epoch().count() ) + ".fh2m" );
        auto & settings = Settings::Get();
        const auto reload = [&]( const char * ruleset ) {
            check( Maps::Map_Format::saveMap( filename.string(), map ), "save explicit and random source choices" );
            Maps::FileInfo info;
            check( info.readResurrectionMap( filename.string(), false, fheroes2::SupportedLanguage::English ), "read authored sources header" );
            settings.setCurrentMapInfo( std::move( info ) );
            for ( const auto color : PlayerColorsVector( settings.getCurrentMapInfo().colorsAvailableForHumans | settings.getCurrentMapInfo().colorsAvailableForComp ) ) {
                Players::Get( color )->SetControl( CONTROL_AI );
            }
            settings.GetPlayers().SetStartGame();
            settings.setScenarioRuleset( filename.string(), ruleset );
            check( world.loadResurrectionMap( filename.string() ), "load authored source and terrain fixture" );
        };
        const auto verifySkillAdvancement = []( const Skill::Secondary & skill ) {
            Heroes hero( Heroes::SIRGALLANTH, Race::KNGT );
            auto & skills = hero.GetSecondarySkills();
            skills.ToVector().clear();
            for ( const int trained : { Skill::Secondary::ARCHERY, Skill::Secondary::LEADERSHIP, Skill::Secondary::LOGISTICS, Skill::Secondary::WISDOM,
                                       Skill::Secondary::LUCK, Skill::Secondary::BALLISTICS, Skill::Secondary::ESTATES } ) {
                hero.LearnSkill( { trained, Skill::Level::EXPERT } );
            }
            hero.LearnSkill( skill );
            check( skills.Count() == Heroes::maxNumOfSecSkills && hero.GetLevelSkill( skill.Skill() ) == Skill::Level::BASIC,
                   "the authored skill is the hero's only unfinished skill" );
            for ( int rank = Skill::Level::ADVANCED; rank <= Skill::Level::EXPERT; ++rank ) {
                const auto [first, second] = skills.FindSkillsForLevelUp( Race::KNGT, 0, 1, hero.getHeroClass() );
                check( first.Skill() == skill.Skill() && first.Level() == rank && !second.isValid(),
                       "a previously learned restricted skill remains eligible for its next rank" );
                hero.IncreaseExperience( 1000, true );
                check( hero.GetLevelSkill( skill.Skill() ) == rank, "leveling up advances the restricted skill" );
            }
            const auto [first, second] = skills.FindSkillsForLevelUp( Race::KNGT, 0, 1, hero.getHeroClass() );
            check( !first.isValid() && !second.isValid(), "an Expert restricted skill is no longer offered" );
        };
        reload( "exRebalance.yaml" );
        verifySkillAdvancement( Maps::getSecondarySkillFromWitchsHut( world.getTile( hut ) ) );
        const auto verify = [&]() {
            check( Maps::getSpellFromTile( world.getTile( shrine ) ) == Spell::VIEWRESOURCES && world.getTile( shrine ).metadata()[1] == 2,
                   "a single authored shrine spell overrides the ban" );
            check( Maps::getSpellFromTile( world.getTile( randomShrine ) ) == Spell::ARROW, "random shrine choices exclude banned spells" );
            check( !Maps::getSpellFromTile( world.getTile( emptyShrine ) ).isValid(), "an entirely banned random shrine pool stays empty" );
            check( Maps::getSecondarySkillFromWitchsHut( world.getTile( hut ) ).Skill() == Skill::Secondary::DIPLOMACY
                       && world.getTile( hut ).metadata()[1] == 2, "a single authored hut skill overrides the ban" );
            check( Maps::getSecondarySkillFromWitchsHut( world.getTile( randomHut ) ).Skill() == Skill::Secondary::LOGISTICS,
                   "random hut choices still exclude banned skills" );
            check( !fheroes2ex::ScenarioRules::get().extendedArtifactCombinations(), "exRebalance combinations remain disabled" );
            const auto artifact = Maps::getArtifactFromTile( world.getTile( cowl ) );
            check( artifact.GetID() == Artifact::BLACK_COWL && artifact.isValid(), "a manually placed Black Cowl survives scenario loading" );
            Heroes hero( Heroes::SIRGALLANTH, Race::KNGT );
            hero.SetColor( PlayerColorsVector( settings.getCurrentMapInfo().colorsAvailableForHumans | settings.getCurrentMapInfo().colorsAvailableForComp ).front() );
            check( hero.PickupArtifact( artifact ) && Skill::GetNecromancyPercent( hero ) == 40 && hero.GetArmy().AllTroopsAreUndead(),
                   "placed Black Cowl works without enabling combinations" );
            hero.SpellBookActivate(); hero.AppendSpellToBook( Maps::getSpellFromTile( world.getTile( shrine ) ) );
            hero.LearnSkill( Maps::getSecondarySkillFromWitchsHut( world.getTile( hut ) ) );
            check( hero.HaveSpell( Spell::VIEWRESOURCES ) && hero.HasSecondarySkill( Skill::Secondary::DIPLOMACY ),
                   "explicit source grants can actually be learned" );
            check( !world.usesNavigation() && !world.usesPathfinding(), "decorative water and grass do not enable travel skills" );
            check( Maps::getSecondarySkillFromWitchsHut( world.getTile( travelHut ) ).Skill() == Skill::Secondary::NAVIGATION
                       && Maps::getSecondarySkillFromWitchsHut( world.getTile( randomTravelHut ) ).Skill() == Skill::Secondary::LOGISTICS,
                   "terrain filtering applies to random huts while preserving authored skills" );
            check( Maps::getArtifactFromTile( world.getTile( fixedAstrolabe ) ).GetID() == Artifact::SAILORS_ASTROLABE_MOBILITY
                       && Maps::getArtifactFromTile( world.getTile( randomTravelArtifact ) ).GetID() == Artifact::TRUE_COMPASS_MOBILITY,
                   "terrain filtering applies to random artifacts while preserving authored artifacts" );
            const auto & sorceress = *world.GetHeroForHire( Race::SORC );
            const auto & barbarian = *world.GetHeroForHire( Race::BARB );
            check( sorceress.GetLevelSkill( Skill::Secondary::ARCHERY ) == Skill::Level::BASIC && !sorceress.HasSecondarySkill( Skill::Secondary::NAVIGATION )
                       && barbarian.GetLevelSkill( Skill::Secondary::LOGISTICS ) == Skill::Level::BASIC && !barbarian.HasSecondarySkill( Skill::Secondary::PATHFINDING ),
                   "the hero roster starts with map-appropriate default skills" );
        };
        verify();
        RWStreamBuf saved; saved << world; saved >> world;
        check( !saved.fail(), "save and restore authored source provenance" );
        verify();

        reload( "exUnlimited.yaml" );
        verifySkillAdvancement( { Skill::Secondary::EAGLE_EYE, Skill::Level::BASIC } );
        const auto & battleMage = *world.GetHeroes( Heroes::ERGON );
        check( battleMage.GetLevelSkill( Skill::Secondary::HEALING ) == Skill::Level::BASIC && !battleMage.HasSecondarySkill( Skill::Secondary::PATHFINDING ),
               "a Battle Mage starts with Basic Healing when there is no rough terrain" );
        const Skill::SecSkills emptySkills;
        for ( uint32_t seed = 0; seed < 200; ++seed ) {
            const auto [first, second] = emptySkills.FindSkillsForLevelUp( Race::SORC, seed, seed + 1 );
            check( first.Skill() != Skill::Secondary::NAVIGATION && second.Skill() != Skill::Secondary::NAVIGATION
                       && first.Skill() != Skill::Secondary::PATHFINDING && second.Skill() != Skill::Secondary::PATHFINDING,
                   "terrain-dependent skills are absent from level-up offers" );
        }
        for ( int i = 0; i < 2 * Artifact::ARTIFACT_COUNT; ++i ) {
            const int rolled = Artifact::Rand( Artifact::ART_LEVEL_ALL_NORMAL );
            check( rolled != Artifact::SAILORS_ASTROLABE_MOBILITY && rolled != Artifact::MASTHEAD, "the generic artifact pool omits sailing artifacts" );
        }
        BagArtifacts landSet;
        for ( const int part : fheroes2::getArtifactSetComponents( Artifact::WINGED_SANDALS ) ) {
            if ( part != Artifact::SAILORS_ASTROLABE_MOBILITY ) {
                landSet.PushArtifact( part );
            }
        }
        BagArtifacts waterSet = landSet;
        check( landSet.assembleArtifactSetIfPossible().size() == 1, "the three land components assemble Winged Sandals" );

        reload( "original" );
        verifySkillAdvancement( Maps::getSecondarySkillFromWitchsHut( world.getTile( forkHut ) ) );
        check( world.usesNavigation() && world.usesPathfinding() && world.GetHeroes( Heroes::GEM )->HasSecondarySkill( Skill::Secondary::NAVIGATION )
                   && world.GetHeroes( Heroes::CRAGHACK )->HasSecondarySkill( Skill::Secondary::PATHFINDING ),
               "Original uses its native pools and hero defaults" );
        check( Maps::getSpellFromTile( world.getTile( forkShrine ) ) == Spell::SCRY && world.getTile( forkShrine ).metadata()[1] == 2
                   && Maps::getSecondarySkillFromWitchsHut( world.getTile( forkHut ) ).Skill() == Skill::Secondary::HEALING
                   && world.getTile( forkHut ).metadata()[1] == 2,
               "Original preserves explicitly assigned fork rewards when loading a map" );
        check( Maps::getSpellFromTile( world.getTile( mixedShrine ) ) == Spell::BLIND
                   && Maps::getSecondarySkillFromWitchsHut( world.getTile( mixedHut ) ).Skill() == Skill::Secondary::LOGISTICS,
               "Original excludes fork content from authored random choices" );
        check( Maps::getArtifactFromTile( world.getTile( cowl ) ).GetID() == Artifact::BLACK_COWL, "Original preserves explicitly placed fork artifacts" );

        int32_t portTile = -1;
        uint32_t portId = 0;
        for ( size_t i = 0; portTile < 0 && i + 2 * map.width < map.tiles.size(); ++i ) {
            for ( const auto & object : map.tiles[i].objects ) {
                if ( object.group != Maps::ObjectGroup::KINGDOM_TOWNS ) {
                    continue;
                }
                for ( int32_t dx = -1; dx <= 1; ++dx ) {
                    const int32_t x = static_cast<int32_t>( i ) % map.width + dx;
                    if ( x < 0 || x >= map.width ) {
                        continue;
                    }
                    const int32_t candidate = static_cast<int32_t>( i ) + 2 * map.width + dx;
                    const auto & tile = world.getTile( candidate );
                    if ( tile.getMainObjectPart().icnType == MP2::OBJ_ICN_TYPE_UNKNOWN || tile.isPassabilityTransparent() ) {
                        portTile = candidate;
                        portId = object.id;
                        break;
                    }
                }
                if ( portTile >= 0 ) {
                    break;
                }
            }
        }
        check( portTile >= 0, "find an unobstructed launch site by a castle" );
        auto & port = map.castleMetadata.at( portId );
        auto & banned = port.bannedBuildings;
        banned.erase( std::remove_if( banned.begin(), banned.end(), []( const uint32_t building ) { return building == BUILD_CASTLE || building == BUILD_SHIPYARD; } ),
                      banned.end() );
        map.tiles[portTile].terrainIndex = Maps::Ground::WATER_START_IMAGE_INDEX + 16;
        reload( "exUnlimited.yaml" );
        check( world.usesNavigation(), "a launch site by a town with an attainable shipyard enables sailing" );
        port.bannedBuildings.push_back( BUILD_SHIPYARD );
        reload( "exUnlimited.yaml" );
        check( !world.usesNavigation(), "a banned shipyard cannot make decorative water navigable" );

        map.tiles[boat].objects = boatObjects;
        map.tiles[0].terrainIndex = Maps::Ground::SNOW_START_IMAGE_INDEX + 38;
        reload( "exUnlimited.yaml" );
        check( world.usesNavigation() && world.usesPathfinding() && world.GetHeroes( Heroes::ERGON )->HasSecondarySkill( Skill::Secondary::PATHFINDING )
                   && world.GetHeroes( Heroes::GEM )->HasSecondarySkill( Skill::Secondary::NAVIGATION ),
               "a boat enables Navigation and penalized ground enables Pathfinding" );
        check( waterSet.assembleArtifactSetIfPossible().empty(), "navigable scenarios require all four components" );
        waterSet.PushArtifact( Artifact::SAILORS_ASTROLABE_MOBILITY );
        check( waterSet.assembleArtifactSetIfPossible().size() == 1, "the Astrolabe completes the sailing recipe" );
        std::filesystem::remove( filename );
    }
}

int main()
{
    try {
        loadShippedMaps();
        loadNativeMapWithTravelRules();
        objectTableCompatibility();
        placedArtifactPersistence();
        placedScrollSpellPersistence();
        placedSourceOverrides();
        std::cout << "Shipped map loading and serialized object compatibility passed\n";
        return 0;
    }
    catch ( const std::exception & error ) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
