// fheroes2ex: save metadata, grouping, and legacy compatibility. GPL-2.0-or-later.
#include <algorithm>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <iostream>
#include <stdexcept>

#include "campaign_savedata.h"
#include "campaign_scenariodata.h"
#include "game.h"
#include "game_io.h"
#include "game_over.h"
#include "maps_fileinfo.h"
#include "players.h"
#include "save_browser.h"
#include "save_format_version.h"
#include "scenario_rules.h"
#include "serialize.h"
#include "settings.h"
#include "world.h"
#include "zzlib.h"

namespace
{
    using Browser = fheroes2ex::SaveBrowser;
    void check( const bool value, const char * message ) { if ( !value ) throw std::runtime_error( message ); }

    Maps::FileInfo scenario( std::string file, const std::string & name, const std::string & map, const uint32_t seed, const uint32_t date = 100 )
    {
        Maps::FileInfo info;
        info.filename = std::move( file ); info.name = name; info.timestamp = date;
        info.saveGrouping.scenarioFile = map; info.saveGrouping.seed = seed; info.saveGrouping.hasSeed = true;
        return info;
    }

    Maps::FileInfo campaign( std::string file, const int id, const uint64_t run, const int chapter, const uint32_t date )
    {
        auto info = scenario( std::move( file ), "Chapter " + std::to_string( chapter + 1 ), "chapter.mp2", 123, date );
        info.saveGrouping.isCampaign = true; info.saveGrouping.campaign = id; info.saveGrouping.campaignRun = run; info.saveGrouping.chapter = chapter;
        return info;
    }

    size_t child( const Browser & browser, const Browser::Kind kind, const std::string & name = {} )
    {
        for ( const size_t id : browser.visible() ) {
            const auto & entry = browser.entry( id );
            if ( entry.kind == kind && ( name.empty() || entry.name == name ) ) return id;
        }
        throw std::runtime_error( "expected browser entry not found" );
    }

    void hierarchy()
    {
        Browser browser( { scenario( "/tmp/AUTOSAVE.sav2", "Broken Alliance", "BROKENA.MP2", 0, 1 ),
                           scenario( "/tmp/a.sav2", "Broken Alliance", "BROKENA.MP2", 0, 200 ),
                           scenario( "/tmp/b.sav2", "Broken Alliance", "brokena.mp2", 0, 100 ),
                           scenario( "/tmp/c.sav2", "Broken Alliance", "BROKENA.MP2", 99, 300 ),
                           scenario( "/tmp/d.sav2", "Other Scenario", "other.mp2", 0, 1000 ),
                           campaign( "/tmp/c1.fsc", Campaign::PRICE_OF_LOYALTY_CAMPAIGN, 111, 0, 400 ),
                           campaign( "/tmp/c2.fsc", Campaign::PRICE_OF_LOYALTY_CAMPAIGN, 111, 1, 300 ),
                           campaign( "/tmp/c3.fsc", Campaign::PRICE_OF_LOYALTY_CAMPAIGN, 222, 0, 500 ),
                           campaign( "/tmp/old.fsc", Campaign::PRICE_OF_LOYALTY_CAMPAIGN, 0, 1, 50 ) } );
        const auto pinned = browser.findFile( "/tmp/AUTOSAVE.sav2" );
        check( pinned && browser.visible().front() == pinned, "Autosave stays first with either sort" );
        check( browser.entry( browser.visible()[1] ).name == "Other Scenario", "date sorting orders groups by their newest save" );
        const auto root = browser.visible();
        check( root.size() == 5 && browser.entry( root[1] ).name == "Other Scenario", "root runs stay newest first even with filename sorting selected" );
        const auto original = std::find_if( root.begin(), root.end(), [&]( const auto id ) { return browser.entry( id ).seed == std::optional<uint32_t>( 0 )
                                                                                                 && browser.entry( id ).name == "Broken Alliance"; } );
        check( original != root.end(), "seed zero is a valid top-level scenario run" );
        const auto runZero = *original;
        check( browser.entry( runZero ).count == 3 && browser.entry( runZero ).children.size() == 2
                   && browser.entry( runZero ).started == 1 && browser.entry( runZero ).modified == 200
                   && browser.entry( runZero ).detail.find( "seed 0" ) != std::string::npos,
               "top-level run has its scenario name, latest date, earliest known date including Autosave, and seed in minor text" );
        check( browser.open( runZero ) && browser.visible().front() == pinned, "one click opens the run's saves, with Autosave above them" );
        auto rows = browser.visible();
        check( rows.size() == 3 && browser.entry( rows[1] ).file->filename == "/tmp/a.sav2", "instance shows only its saves, newest first" );
        check( !browser.open( rows[1] ) && browser.path().find( "Broken Alliance" ) != std::string::npos, "save rows are leaves and path records parents" );
        check( browser.back() && !browser.back(), "Back returns directly from a scenario run to root" );
        check( browser.open( child( browser, Browser::Kind::Campaign ) ), "open campaign" );
        check( browser.entry( browser.current() ).children.size() == 3, "separate campaign runs and legacy saves are distinct" );
        const auto run = browser.entry( browser.current() ).children.front();
        check( browser.entry( run ).name.rfind( "Run - first save ", 0 ) == 0 && browser.entry( run ).runId.rfind( "Run ID: ", 0 ) == 0,
               "campaign runs display their first-save dates and retain the run ID in the details" );
        check( browser.open( run ), "open campaign run" );
        const auto chapters = browser.entry( browser.current() ).children;
        check( chapters.size() == 2 && browser.entry( chapters[0] ).chapter == 0 && browser.entry( chapters[1] ).chapter == 1,
               "campaign instance spans chapter seeds and preserves chapter structure" );
        check( browser.open( chapters[1] ) && browser.visible().size() == 2, "chapter contains its saves plus Autosave" );
        check( browser.erase( "/tmp/c2.fsc" ) && browser.entry( browser.current() ).kind == Browser::Kind::Run,
               "deleting the final chapter save prunes the empty chapter and returns to its parent" );
        check( browser.erase( "/tmp/AUTOSAVE.sav2" ) && !browser.entry( browser.visible().front() ).file, "deleting Autosave does not delete groups" );
        Browser empty( {} ); check( empty.visible().empty() && !empty.back(), "empty browser is valid" );

        Browser dates( { scenario( "/tmp/old.sav", "Alteris 2", "alteris2.mp2", 123, 100 ),
                         scenario( "/tmp/latest.sav", "Alteris 2", "alteris2.mp2", 123, 300 ),
                         scenario( "/tmp/other-run.sav", "Alteris 2", "alteris2.mp2", 456, 200 ) } );
        const auto latestRun = dates.visible().front();
        check( dates.entry( latestRun ).seed == std::optional<uint32_t>( 123 ) && dates.entry( latestRun ).started == 100
                   && dates.entry( latestRun ).modified == 300,
               "same-named runs sort by their newest save while retaining their distinct start dates and seeds" );
        dates.open( latestRun );
        check( dates.erase( "/tmp/latest.sav" ) && dates.entry( dates.current() ).modified == 100 && dates.entry( dates.current() ).started == 100,
               "removing the latest save updates the displayed run date" );
        check( dates.erase( "/tmp/old.sav" ) && !dates.canBack() && dates.visible().size() == 1, "removing a run's last save returns to the root" );

        Browser resume( { scenario( "/tmp/newest-elsewhere.sav", "Alteris 2", "alteris2.mp2", 456, 500 ),
                          scenario( "/tmp/aaa-old.sav", "Alteris 2", "alteris2.mp2", 123, 100 ),
                          scenario( "/tmp/zzz-new.sav", "Alteris 2", "alteris2.mp2", 123, 300 ) } );
        const auto playing = scenario( "", "Alteris 2", "/maps/ALTERIS2.MP2", 123 );
        check( resume.openForScenario( playing ) && resume.entry( resume.current() ).seed == std::optional<uint32_t>( 123 )
                   && resume.entry( resume.visible().front() ).file->filename == "/tmp/zzz-new.sav",
               "resume opens the actual scenario instance and shows its newest save before alphabetical names" );
        const auto unsaved = scenario( "", "Alteris 2", "alteris2.mp2", 999 );
        check( !resume.openForScenario( unsaved ) && !resume.canBack(), "an unsaved instance stays at root instead of entering another run" );
        Browser campaignResume( { campaign( "/tmp/other-run.savc", Campaign::PRICE_OF_LOYALTY_CAMPAIGN, 222, 1, 900 ),
                                  campaign( "/tmp/aaa-old.savc", Campaign::PRICE_OF_LOYALTY_CAMPAIGN, 111, 1, 200 ),
                                  campaign( "/tmp/zzz-new.savc", Campaign::PRICE_OF_LOYALTY_CAMPAIGN, 111, 1, 400 ) } );
        const auto currentChapter = campaign( "", Campaign::PRICE_OF_LOYALTY_CAMPAIGN, 111, 1, 0 );
        check( campaignResume.openForScenario( currentChapter ) && campaignResume.entry( campaignResume.current() ).kind == Browser::Kind::Chapter
                   && campaignResume.entry( campaignResume.visible().front() ).file->filename == "/tmp/zzz-new.savc",
               "campaign resume opens the right playthrough's current chapter, newest save first" );
        Browser legacyResume( { campaign( "/tmp/legacy.savc", Campaign::PRICE_OF_LOYALTY_CAMPAIGN, 0, 1, 100 ) } );
        check( legacyResume.openForScenario( currentChapter ), "legacy campaign chapters remain reachable after receiving a new run ID on load" );
        const auto autoOnly = scenario( "/tmp/AUTOSAVE.sav", "Only Autosave", "only.mp2", 77, 500 );
        Browser autoResume( { autoOnly } );
        check( autoResume.openForScenario( autoOnly ) && autoResume.visible().size() == 1
                   && autoResume.entry( autoResume.visible().front() ).file->filename == autoOnly.filename,
               "a scenario with only Autosave still has a directly accessible run page" );
        const auto campaignAuto = campaign( "/tmp/AUTOSAVE.savc", Campaign::PRICE_OF_LOYALTY_CAMPAIGN, 111, 1, 500 );
        Browser campaignAutoResume( { campaignAuto } );
        check( campaignAutoResume.openForScenario( currentChapter ) && campaignAutoResume.visible().size() == 1,
               "a new campaign chapter with only Autosave still opens in the current chapter" );

        std::tm date{};
        date.tm_year = 126; date.tm_mon = 10; date.tm_mday = 29; date.tm_hour = 13; date.tm_min = 56; date.tm_isdst = -1;
        const auto stamp = static_cast<uint32_t>( std::mktime( &date ) );
        check( fheroes2ex::formatSaveBrowserDate( stamp ) == "Nov 29 2026 1:56pm"
                   && fheroes2ex::formatSaveBrowserDate( stamp, false ) == "Nov 29 2026", "run dates use compact local dates and 12-hour times" );
    }

    struct TempDirectory
    {
        std::filesystem::path path = std::filesystem::temp_directory_path()
            / ( "fheroes2ex-save-browser-" + std::to_string( std::chrono::steady_clock::now().time_since_epoch().count() ) );
        TempDirectory() { std::filesystem::create_directories( path ); }
        ~TempDirectory() { std::filesystem::remove_all( path ); }
    };

    void writeLegacy( const std::filesystem::path & path, const uint16_t version )
    {
        Game::SetVersionOfCurrentSaveFile( version );
        auto header = Settings::Get().getCurrentMapInfo();
        header.timestamp = static_cast<uint32_t>( std::time( nullptr ) );
        header.worldDay = world.GetDay(); header.worldWeek = world.GetWeek(); header.worldMonth = world.GetMonth();
        StreamFile file;
        file.setBigendian( true ); check( file.open( path.string(), "wb" ), "create legacy fixture" );
        file << uint16_t{ 0xFF03 } << std::to_string( version ) << version << uint16_t{ 0x4000 } << header << int32_t{ Settings::Get().GameType() };
        RWStreamBuf payload; payload.setBigendian( true );
        payload << world << Settings::Get() << GameOver::Result::Get();
        if ( Settings::Get().isCampaignGameType() ) payload << Campaign::CampaignSaveData::Get();
        payload << uint16_t{ 0xFF03 };
        check( !payload.fail() && Compression::zipStreamBuf( payload, file ), "write old compressed save layout" );
        Game::SetVersionOfCurrentSaveFile( CURRENT_FORMAT_VERSION );
    }

    void saveMetadata()
    {
        TempDirectory directory;
        auto & settings = Settings::Get();
        settings.SetProgramPath( FHEROES2EX_SOURCE_DIR "/fheroes2ex" );
        settings.SetGameType( Game::TYPE_STANDARD ); settings.EnablePriceOfLoyaltySupport( true );
        const std::string map = FHEROES2EX_SOURCE_DIR "/maps/7_deserts.fh2m";
        Maps::FileInfo mapInfo;
        check( mapInfo.readResurrectionMap( map, false, fheroes2::SupportedLanguage::English ), "read map fixture" );
        settings.setCurrentMapInfo( mapInfo );
        for ( const auto color : PlayerColorsVector( mapInfo.colorsAvailableForHumans | mapInfo.colorsAvailableForComp ) ) Players::Get( color )->SetControl( CONTROL_AI );
        settings.GetPlayers().SetStartGame(); settings.setScenarioRuleset( map, "exRebalance.yaml" );
        check( world.loadResurrectionMap( map ), "load save fixture world" );
        const auto seed = world.GetMapSeed();
        const auto day = world.CountDay();
        const auto * player = Players::Get( PlayerColor::BLUE );
        const auto rules = fheroes2ex::ScenarioRules::get().yaml();
        const auto lastSave = Game::GetLastSaveName();
        const auto save = directory.path / "normal.sav2";
        check( Game::Save( save.string(), true ), "write new save metadata" );
        Maps::FileInfo info;
        check( Game::LoadSAV2FileInfo( save.string(), info, true ) && info.saveGrouping.hasSeed && info.saveGrouping.seed == seed
                   && !info.saveGrouping.isCampaign && info.saveGrouping.scenarioFile == "7_deserts.fh2m", "new save header exposes scenario and exact map seed" );
        for ( const auto version : { FORMAT_VERSION_1190_RELEASE, FORMAT_VERSION_1180_RELEASE, FORMAT_VERSION_1150_RELEASE } ) {
            const auto legacy = directory.path / ( "old-" + std::to_string( version ) + ".sav2" );
            writeLegacy( legacy, version );
            check( Game::LoadSAV2FileInfo( legacy.string(), info, true ) && info.saveGrouping.hasSeed && info.saveGrouping.seed == seed,
                   "legacy saves recover their seed without loading World" );
            check( world.GetMapSeed() == seed && world.CountDay() == day && Players::Get( PlayerColor::BLUE ) == player
                       && settings.getCurrentMapInfo().name == mapInfo.name && fheroes2ex::ScenarioRules::get().yaml() == rules
                       && Game::GetLastSaveName() == lastSave && Game::GetVersionOfCurrentSaveFile() == CURRENT_FORMAT_VERSION,
                   "browsing legacy saves leaves all active game state intact" );
        }
        const auto checkScenarioCatalog = [&]() {
            const auto files = fheroes2ex::readSaveBrowserFiles( directory.path.string(), ".sav2" );
            check( files.size() == 4, "catalog contains every supported save" );
            for ( const auto & file : files ) {
                check( file.saveGrouping.hasSeed && file.saveGrouping.seed == seed && file.saveGrouping.scenarioFile == "7_deserts.fh2m",
                       "cached and fresh metadata preserve exact scenario identity" );
            }
        };
        checkScenarioCatalog();
        const auto cachePath = directory.path / ".save-browser.sav2.index";
        check( std::filesystem::exists( cachePath ), "legacy metadata is cached on disk" );
        const auto cacheTime = std::filesystem::last_write_time( cachePath ) - std::chrono::hours( 24 );
        std::filesystem::last_write_time( cachePath, cacheTime );
        checkScenarioCatalog();
        check( std::filesystem::last_write_time( cachePath ) == cacheTime, "unchanged directory reuses the persisted cache without rewriting it" );
        {
            StreamFile brokenCache;
            check( brokenCache.open( cachePath.string(), "wb" ), "overwrite fixture cache" );
            brokenCache << uint32_t{ 0 };
        }
        checkScenarioCatalog();
        check( std::filesystem::file_size( cachePath ) > 4, "invalid cache is rebuilt without hiding saves" );
        const auto retired = directory.path / "previous-ex.sav2";
        writeLegacy( retired, 20016 );
        check( !Game::LoadSAV2FileInfo( retired.string(), info, true ), "previous fheroes2ex saves are rejected by the header reader" );
        check( Game::Load( ( directory.path / "old-10034.sav2" ).string() ) == fheroes2::GameMode::START_GAME && world.GetMapSeed() == seed,
               "standard fheroes2 saves still load fully" );
        check( Game::Load( ( directory.path / "old-10035.sav2" ).string() ) == fheroes2::GameMode::START_GAME && world.GetMapSeed() == seed,
               "upstream saves with the new map-event layout load fully" );
        check( Game::Load( save.string() ) == fheroes2::GameMode::START_GAME && world.GetMapSeed() == seed, "new header still loads a playable game" );

        auto & campaign = Campaign::CampaignSaveData::Get();
        campaign.reset(); campaign.setCurrentScenarioInfo( { Campaign::PRICE_OF_LOYALTY_CAMPAIGN, 0 } );
        const auto run = campaign.getPlaythroughId();
        settings.SetGameType( Game::TYPE_CAMPAIGN );
        const auto chapter1 = directory.path / "chapter1.fsc";
        check( Game::Save( chapter1.string(), true ) && Game::LoadSAV2FileInfo( chapter1.string(), info, true ), "read first campaign header" );
        check( info.saveGrouping.campaignRun == run && info.saveGrouping.campaign == Campaign::PRICE_OF_LOYALTY_CAMPAIGN
                   && info.saveGrouping.chapter == 0, "campaign metadata identifies run and chapter" );
        campaign.setCurrentScenarioInfo( { Campaign::PRICE_OF_LOYALTY_CAMPAIGN, 1 } );
        const auto chapter2 = directory.path / "chapter2.fsc";
        check( Game::Save( chapter2.string(), true ) && Game::LoadSAV2FileInfo( chapter2.string(), info, true )
                   && info.saveGrouping.campaignRun == run && info.saveGrouping.chapter == 1, "campaign run ID persists across chapters" );
        RWStreamBuf snapshot; snapshot << campaign;
        campaign.reset(); check( campaign.getPlaythroughId() != run, "starting another campaign creates another instance" );
        snapshot >> campaign; check( !snapshot.fail() && campaign.getPlaythroughId() == run, "campaign instance ID survives save/load" );
        check( Game::Load( chapter2.string() ) == fheroes2::GameMode::START_GAME && campaign.getPlaythroughId() == run && campaign.getCurrentScenarioID() == 1,
               "actual campaign game loading preserves the playthrough ID" );
        const auto legacyCampaign = directory.path / "old-campaign.fsc";
        writeLegacy( legacyCampaign, FORMAT_VERSION_1180_RELEASE );
        check( Game::LoadSAV2FileInfo( legacyCampaign.string(), info, true ) && info.saveGrouping.hasSeed && info.saveGrouping.campaign == Campaign::PRICE_OF_LOYALTY_CAMPAIGN
                   && info.saveGrouping.chapter == 1 && info.saveGrouping.campaignRun == 0, "old campaign chapter identity is recovered without inventing a run ID" );
        check( Game::Load( legacyCampaign.string() ) == fheroes2::GameMode::START_GAME && campaign.getPlaythroughId() != 0,
               "older campaigns load and acquire a persistent ID for future chapters" );
        auto campaignFiles = fheroes2ex::readSaveBrowserFiles( directory.path.string(), ".fsc" );
        check( campaignFiles.size() == 3, "campaign directory is indexed separately" );
        const auto oldTime = std::filesystem::last_write_time( legacyCampaign );
        campaign.setCurrentScenarioInfo( { Campaign::PRICE_OF_LOYALTY_CAMPAIGN, 2 } );
        writeLegacy( legacyCampaign, FORMAT_VERSION_1180_RELEASE );
        std::filesystem::last_write_time( legacyCampaign, oldTime + std::chrono::seconds( 1 ) );
        campaignFiles = fheroes2ex::readSaveBrowserFiles( directory.path.string(), ".fsc" );
        const auto changed = std::find_if( campaignFiles.begin(), campaignFiles.end(), [&]( const auto & file ) { return file.filename == legacyCampaign.string(); } );
        check( changed != campaignFiles.end() && changed->saveGrouping.chapter == 2 && changed->saveGrouping.isCampaign,
               "overwriting a legacy save invalidates its cached grouping" );
        std::filesystem::remove( legacyCampaign );
        campaignFiles = fheroes2ex::readSaveBrowserFiles( directory.path.string(), ".fsc" );
        check( campaignFiles.size() == 2 && std::filesystem::file_size( directory.path / ".save-browser.fsc.index" ) == 8,
               "deleted saves disappear and stale cache entries are pruned" );
        settings.SetGameType( Game::TYPE_STANDARD );
    }
}

int main( const int argc, const char * const argv[] )
{
    try {
        if ( argc >= 3 && std::string( argv[1] ) == "--benchmark-directory" ) {
            Settings::Get().SetGameType( Game::TYPE_STANDARD );
            const bool grouping = argc < 4 || std::string( argv[3] ) != "--headers-only";
            const bool catalog = argc >= 4 && std::string( argv[3] ) == "--catalog";
            for ( int pass = 0; pass < 2; ++pass ) {
                size_t count = 0, recovered = 0;
                const auto start = std::chrono::steady_clock::now();
                if ( catalog ) {
                    const auto files = fheroes2ex::readSaveBrowserFiles( argv[2], ".sav" );
                    count = files.size();
                    for ( const auto & file : files ) recovered += file.saveGrouping.hasSeed;
                }
                else {
                    for ( const auto & file : std::filesystem::directory_iterator( argv[2] ) ) {
                        if ( file.path().extension() != ".sav" ) continue;
                        Maps::FileInfo info;
                        if ( Game::LoadSAV2FileInfo( file.path().string(), info, grouping ) ) {
                            ++count;
                            recovered += info.saveGrouping.hasSeed;
                        }
                    }
                }
                const auto elapsed = std::chrono::duration<double>( std::chrono::steady_clock::now() - start ).count();
                std::cout << "Pass " << pass + 1 << ": " << count << " saves, " << recovered << " grouped, " << elapsed << " seconds" << std::endl;
            }
            return 0;
        }
        hierarchy(); saveMetadata(); std::cout << "Save browser and metadata regressions passed\n"; return 0;
    }
    catch ( const std::exception & error ) { std::cerr << error.what() << '\n'; return 1; }
}
