/***************************************************************************
 *   fheroes2: https://github.com/ihhub/fheroes2                           *
 *   Copyright (C) 2019 - 2026                                             *
 *                                                                         *
 *   Free Heroes2 Engine: http://sourceforge.net/projects/fheroes2         *
 *   Copyright (C) 2009 by Andrey Afletdinov <fheroes2@gmail.com>          *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 *   This program is distributed in the hope that it will be useful,       *
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of        *
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the         *
 *   GNU General Public License for more details.                          *
 *                                                                         *
 *   You should have received a copy of the GNU General Public License     *
 *   along with this program; if not, write to the                         *
 *   Free Software Foundation, Inc.,                                       *
 *   59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.             *
 ***************************************************************************/

#include "game_io.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <ctime>
#include <functional>
#include <optional>
#include <ostream>
#include <utility>

#include "campaign_savedata.h"
#include "campaign_scenariodata.h"
#include "dialog.h"
#include "game.h"
#include "game_language.h"
#include "game_over.h"
#include "logging.h"
#include "maps_fileinfo.h"
#include "save_format_version.h"
#include "scenario_rules.h"
#include "serialize.h"
#include "settings.h"
#include "system.h"
#include "translations.h"
#include "ui_dialog.h"
#include "ui_font.h"
#include "ui_language.h"
#include "world.h"
#include "zzlib.h"

namespace
{
    const std::string autoSaveName{ "AUTOSAVE" };

    const std::string quickSaveName{ "QUICKSAVE" };

    const uint16_t saveFileMagicNumber{ 0xFF03 };

    uint16_t versionOfCurrentSaveFile = CURRENT_FORMAT_VERSION;

    std::string lastSaveName;

    bool isSupportedSaveFormat( const uint16_t version )
    {
        return version == CURRENT_FORMAT_VERSION || ( version >= LAST_SUPPORTED_FORMAT_VERSION && version <= FORMAT_VERSION_1180_RELEASE );
    }

    struct HeaderSAV final
    {
        enum
        {
            REQUIRES_POL_RESOURCES = 0x4000
        };

        HeaderSAV() = default;

        HeaderSAV( const Maps::FileInfo & fi, const int32_t type, const uint32_t worldDay, const uint32_t worldWeek, const uint32_t worldMonth )
            : info( fi )
            , gameType( type )
        {
            time_t rawtime;
            std::time( &rawtime );

            info.timestamp = static_cast<uint32_t>( rawtime );
            info.worldDay = worldDay;
            info.worldWeek = worldWeek;
            info.worldMonth = worldMonth;
            grouping.scenarioFile = fi.filename;
            grouping.seed = world.GetMapSeed();
            grouping.hasSeed = true;
            grouping.isCampaign = ( type & Game::TYPE_CAMPAIGN ) != 0;
            if ( grouping.isCampaign ) {
                auto & campaign = Campaign::CampaignSaveData::Get();
                campaign.ensurePlaythroughId( grouping.seed );
                grouping.campaignRun = campaign.getPlaythroughId();
                grouping.campaign = campaign.getCampaignID();
                grouping.chapter = campaign.getCurrentScenarioID();
            }

            if ( fi.version != GameVersion::SUCCESSION_WARS ) {
                requirements |= REQUIRES_POL_RESOURCES;
            }
        }

        uint16_t requirements{ 0 };
        Maps::FileInfo info;
        int32_t gameType{ 0 };
        Maps::SaveGrouping grouping;
    };

    OStreamBase & operator<<( OStreamBase & stream, const HeaderSAV & hdr )
    {
        stream << hdr.requirements << hdr.info << hdr.gameType;
        if ( Game::GetVersionOfCurrentSaveFile() == CURRENT_FORMAT_VERSION ) {
            stream << hdr.grouping.seed << static_cast<uint32_t>( hdr.grouping.campaignRun >> 32 ) << static_cast<uint32_t>( hdr.grouping.campaignRun )
                   << hdr.grouping.campaign << hdr.grouping.chapter;
        }
        return stream;
    }

    IStreamBase & operator>>( IStreamBase & stream, HeaderSAV & hdr )
    {
        stream >> hdr.requirements >> hdr.info >> hdr.gameType;
        hdr.grouping.scenarioFile = hdr.info.filename;
        hdr.grouping.isCampaign = ( hdr.gameType & Game::TYPE_CAMPAIGN ) != 0;
        if ( Game::GetVersionOfCurrentSaveFile() == CURRENT_FORMAT_VERSION ) {
            uint32_t high = 0, low = 0;
            stream >> hdr.grouping.seed >> high >> low >> hdr.grouping.campaign >> hdr.grouping.chapter;
            hdr.grouping.campaignRun = ( static_cast<uint64_t>( high ) << 32 ) | low;
            hdr.grouping.hasSeed = true;
        }
        return stream;
    }

    // Old headers omit the seed. Locate the duplicate map descriptor in Settings, then read only its
    // surrounding scalar fields. Never deserialize World, Settings or Players while listing saves.
    void readLegacyGrouping( StreamFile & file, HeaderSAV & header )
    {
        // Legacy saves use compressed-chunk format 0. Decompress into the final buffer instead of
        // copying the entire world through two additional streams just to inspect its metadata.
        const uint32_t rawSize = file.get32();
        const uint32_t zipSize = file.get32();
        const uint16_t compressionVersion = file.get16();
        file.skip( 2 );
        if ( file.fail() || compressionVersion != 0 || rawSize < 16 || zipSize == 0 || zipSize > file.size() ) return;
        const auto compressed = file.getRaw( zipSize );
        const auto bytes = Compression::unzipData( compressed.data(), compressed.size(), rawSize );
        if ( bytes.size() != rawSize ) return;
        if ( bytes[bytes.size() - 2] != 0xFF || bytes.back() != 0x03 ) return;
        RWStreamBuf signature;
        signature.setBigendian( true );
        signature << header.info.filename << header.info.name << header.info.description;
        if ( signature.size() < 12 ) return;
        const auto search = std::boyer_moore_horspool_searcher( signature.data(), signature.data() + signature.size() );
        auto match = std::search( bytes.begin(), bytes.end(), search );
        if ( match == bytes.end() ) return;
        const size_t offset = static_cast<size_t>( match - bytes.begin() );
        if ( std::search( match + 1, bytes.end(), search ) != bytes.end() ) return;

        const auto read32 = [&bytes]( const size_t pos ) {
            return ( uint32_t{ bytes[pos] } << 24 ) | ( uint32_t{ bytes[pos + 1] } << 16 ) | ( uint32_t{ bytes[pos + 2] } << 8 ) | bytes[pos + 3];
        };
        std::optional<uint32_t> seed;
        for ( size_t languageLength = 0; languageLength <= 32 && offset >= languageLength + 8; ++languageLength ) {
            const size_t languageStart = offset - languageLength - 4;
            if ( read32( languageStart ) != languageLength ) continue;
            const bool language = std::all_of( bytes.begin() + languageStart + 4, bytes.begin() + offset, []( const unsigned char c ) {
                return std::isalpha( c ) || c == '-' || c == '_';
            } );
            if ( !language ) continue;
            if ( seed ) return;
            seed = read32( languageStart - 4 );
        }
        if ( !seed ) return;
        ROStreamBuf tail( bytes );
        tail.setBigendian( true );
        tail.seek( offset );
        Maps::FileInfo info;
        int32_t difficulty = 0, type = 0;
        tail >> info >> difficulty >> type;
        if ( tail.fail() || type != header.gameType || info.filename != header.info.filename || info.name != header.info.name
             || info.width != header.info.width || info.height != header.info.height ) return;
        if ( Game::GetVersionOfCurrentSaveFile() < FORMAT_VERSION_PRE1_1101_RELEASE ) tail.skip( 4 );
        uint32_t colors = 0;
        if ( Game::GetVersionOfCurrentSaveFile() < FORMAT_VERSION_1109_RELEASE ) {
            colors = tail.get32();
            tail.skip( 4 );
        }
        else {
            PlayerColorsSet value = 0;
            PlayerColor current = PlayerColor::NONE;
            tail >> value >> current;
            colors = value;
        }
        if ( ( colors & ~static_cast<uint32_t>( Color::allPlayerColors() ) ) != 0 ) return;
        for ( const auto color : PlayerColorsVector( static_cast<PlayerColorsSet>( colors ) ) ) {
            (void)color;
            tail.skip( 4 ); // BitModes.
            if ( Game::GetVersionOfCurrentSaveFile() < FORMAT_VERSION_1009_RELEASE ) tail.skip( 4 );
            tail.skip( 4 ); // Control.
            tail.skip( Game::GetVersionOfCurrentSaveFile() < FORMAT_VERSION_1109_RELEASE ? 12 : 6 ); // Color, race and allies.
            std::string name;
            tail >> name;
            tail.skip( 8 + 4 + 1 ); // Focus, AI personality and handicap; no global player registration or hero lookup.
        }
        tail.skip( Game::GetVersionOfCurrentSaveFile() < FORMAT_VERSION_1109_RELEASE ? 8 : 5 ); // GameOver.
        if ( tail.fail() ) return;
        if ( header.grouping.isCampaign ) {
            int32_t campaign = -1, chapter = -1;
            tail >> campaign >> chapter;
            if ( tail.fail() || campaign < 0 || campaign > Campaign::VOYAGE_HOME_CAMPAIGN || chapter < 0 || chapter >= 32 ) return;
            header.grouping.campaign = campaign;
            header.grouping.chapter = chapter;
        }
        else if ( tail.size() != 2 ) return;
        header.grouping.seed = *seed;
        header.grouping.hasSeed = true;
    }
}

bool Game::AutoSave()
{
    return Game::Save( System::concatPath( GetSaveDir(), autoSaveName + GetSaveFileExtension() ), true );
}

bool Game::QuickSave()
{
    return Game::Save( System::concatPath( GetSaveDir(), quickSaveName + GetSaveFileExtension() ), false );
}

bool Game::Save( const std::string & filePath, const bool autoSave /* = false */ )
{
    DEBUG_LOG( DBG_GAME, DBG_INFO, filePath )

    StreamFile fileStream;
    fileStream.setBigendian( true );

    if ( !fileStream.open( filePath, "wb" ) ) {
        DEBUG_LOG( DBG_GAME, DBG_WARN, "Error opening the file " << filePath )
        return false;
    }

    // Always use the latest version of the file save format
    SetVersionOfCurrentSaveFile( CURRENT_FORMAT_VERSION );
    const uint16_t saveFileVersion = CURRENT_FORMAT_VERSION;

    // Header
    const Settings & conf = Settings::Get();

    fileStream << saveFileMagicNumber << std::to_string( saveFileVersion ) << saveFileVersion
               << HeaderSAV( conf.getCurrentMapInfo(), conf.GameType(), world.GetDay(), world.GetWeek(), world.GetMonth() );
    if ( fileStream.fail() ) {
        return false;
    }

    RWStreamBuf dataStream;
    dataStream.setBigendian( true );

    fheroes2ex::saveScenarioRules( dataStream );
    dataStream << World::Get() << conf << GameOver::Result::Get();
    if ( dataStream.fail() ) {
        return false;
    }

    if ( conf.isCampaignGameType() ) {
        dataStream << Campaign::CampaignSaveData::Get();
    }

    // End-of-data marker
    dataStream << saveFileMagicNumber;
    if ( dataStream.fail() || !Compression::zipStreamBuf( dataStream, fileStream ) ) {
        return false;
    }

    if ( !autoSave ) {
        Game::SetLastSaveName( filePath );
    }

    return true;
}

fheroes2::GameMode Game::Load( const std::string & filePath )
{
    DEBUG_LOG( DBG_GAME, DBG_INFO, filePath )

    const auto showGenericErrorMessage = []() { fheroes2::showStandardTextMessage( _( "Error" ), _( "The save file is corrupted." ), Dialog::OK ); };

    StreamFile fileStream;
    fileStream.setBigendian( true );

    if ( !fileStream.open( filePath, "rb" ) ) {
        DEBUG_LOG( DBG_GAME, DBG_WARN, "Error opening the file " << filePath )

        showGenericErrorMessage();

        return fheroes2::GameMode::CANCEL;
    }

    uint16_t magicNumber = 0;
    fileStream >> magicNumber;

    if ( magicNumber != saveFileMagicNumber ) {
        DEBUG_LOG( DBG_GAME, DBG_WARN, "Invalid file identifier in the file " << filePath )

        showGenericErrorMessage();

        return fheroes2::GameMode::CANCEL;
    }

    std::string saveFileVersionStr;
    uint16_t saveFileVersion = 0;

    fileStream >> saveFileVersionStr >> saveFileVersion;
    if ( fileStream.fail() ) {
        showGenericErrorMessage();
        return fheroes2::GameMode::CANCEL;
    }

    DEBUG_LOG( DBG_GAME, DBG_TRACE, "Version of the file " << filePath << ": " << saveFileVersion )

    if ( !isSupportedSaveFormat( saveFileVersion ) ) {
        std::string errorMessage( _( "Unsupported save format: " ) );
        errorMessage += std::to_string( saveFileVersion );
        errorMessage += ".\n";
        errorMessage += _( "Current game version: " );
        errorMessage += std::to_string( CURRENT_FORMAT_VERSION );
        errorMessage += ".\n";
        errorMessage += _( "Last supported version: " );
        errorMessage += std::to_string( LAST_SUPPORTED_FORMAT_VERSION );
        errorMessage += ".\n";

        fheroes2::showStandardTextMessage( _( "Error" ), errorMessage, Dialog::OK );

        return fheroes2::GameMode::CANCEL;
    }

    SetVersionOfCurrentSaveFile( saveFileVersion );

    HeaderSAV header;
    fileStream >> header;

    Settings & conf = Settings::Get();
    if ( ( conf.GameType() & header.gameType ) == 0 ) {
        fheroes2::showStandardTextMessage( _( "Error" ), _( "This file contains a save with an invalid game type." ), Dialog::OK );

        return fheroes2::GameMode::CANCEL;
    }

    RWStreamBuf dataStream;
    dataStream.setBigendian( true );

    if ( !Compression::unzipStream( fileStream, dataStream ) ) {
        showGenericErrorMessage();
        return fheroes2::GameMode::CANCEL;
    }

    if ( ( header.requirements & HeaderSAV::REQUIRES_POL_RESOURCES ) && !conf.isPriceOfLoyaltySupported() ) {
        fheroes2::showStandardTextMessage( _( "Error" ),
                                           _( "This save file requires \"The Price of Loyalty\" game assets, but they have not been provided to the engine." ),
                                           Dialog::OK );

        return fheroes2::GameMode::CANCEL;
    }

    if ( saveFileVersion == CURRENT_FORMAT_VERSION ) {
        fheroes2ex::loadScenarioRules( dataStream );
    }
    else {
        // Upstream saves always keep upstream balance, regardless of sidecars.
        fheroes2ex::ScenarioRules::reset();
    }
    if ( dataStream.fail() ) {
        showGenericErrorMessage();
        return fheroes2::GameMode::CANCEL;
    }
    dataStream >> World::Get() >> conf >> GameOver::Result::Get();
    if ( dataStream.fail() ) {
        showGenericErrorMessage();
        return fheroes2::GameMode::CANCEL;
    }

    fheroes2::GameMode returnValue = fheroes2::GameMode::START_GAME;

    if ( conf.isCampaignGameType() ) {
        Campaign::CampaignSaveData & saveData = Campaign::CampaignSaveData::Get();
        dataStream >> saveData;
        saveData.ensurePlaythroughId( world.GetMapSeed() );

        if ( !saveData.isStarting() && saveData.getCurrentScenarioInfoId() == saveData.getLastCompletedScenarioInfoID() ) {
            // This is the end of the current scenario. We should show next scenario selection.
            returnValue = fheroes2::GameMode::COMPLETE_CAMPAIGN_SCENARIO_FROM_LOAD_FILE;
        }
    }

    uint16_t endOfDataMarker = 0;
    dataStream >> endOfDataMarker;
    if ( dataStream.fail() || endOfDataMarker != saveFileMagicNumber ) {
        showGenericErrorMessage();
        return fheroes2::GameMode::CANCEL;
    }

    // Settings should contain the full path to the current map file, if this map is available
    conf.getCurrentMapInfo().filename = Settings::GetLastFile( "maps", System::GetFileName( conf.getCurrentMapInfo().filename ) );

    if ( !conf.loadedFileLanguage().empty() && conf.loadedFileLanguage() != "en" && conf.loadedFileLanguage() != conf.getGameLanguage() ) {
        std::string warningMessage( _( "This saved game is localized to '" ) );
        warningMessage.append( fheroes2::getLanguageName( fheroes2::getLanguageFromAbbreviation( conf.loadedFileLanguage() ) ) );
        warningMessage.append( _( "' language, but the current language of the game is '" ) );
        warningMessage.append( fheroes2::getLanguageName( fheroes2::getLanguageFromAbbreviation( conf.getGameLanguage() ) ) );
        warningMessage += "'.";

        fheroes2::showStandardTextMessage( _( "Warning" ), warningMessage, Dialog::OK );
    }

    conf.restoreScenarioRulesSnapshot( conf.getCurrentMapInfo().filename, fheroes2ex::ScenarioRules::get().yaml() );

    Game::SetLastSaveName( filePath );
    conf.SetGameType( conf.GameType() | Game::TYPE_LOADFILE );

    static_assert( LAST_SUPPORTED_FORMAT_VERSION < FORMAT_VERSION_1109_RELEASE, "Remove the logic below." );
    if ( Game::GetVersionOfCurrentSaveFile() < FORMAT_VERSION_1109_RELEASE && header.info.version != GameVersion::RESURRECTION
         && fheroes2::getCurrentLanguage() == fheroes2::SupportedLanguage::French && fheroes2::getResourceLanguage() == fheroes2::SupportedLanguage::French ) {
        // Text strings should not contain special ASCII characters. These characters can appear by 2 reasons:
        // - hacked maps
        // - using a French version of the original Editor
        // Therefore, we try to fix them here.

        fheroes2::fixFrenchCharactersForMP2Map( header.info.name );
        fheroes2::fixFrenchCharactersForMP2Map( header.info.description );

        world.fixFrenchCharactersInStrings();
    }

    return returnValue;
}

bool Game::LoadSAV2FileInfo( std::string filePath, Maps::FileInfo & fileInfo, const bool readGrouping )
{
    struct VersionRestorer
    {
        uint16_t previous = Game::GetVersionOfCurrentSaveFile();
        ~VersionRestorer() { Game::SetVersionOfCurrentSaveFile( previous ); }
    } versionRestorer;
    DEBUG_LOG( DBG_GAME, DBG_INFO, filePath )

    StreamFile fs;
    fs.setBigendian( true );

    if ( !fs.open( filePath, "rb" ) ) {
        DEBUG_LOG( DBG_GAME, DBG_WARN, "Error opening the file " << filePath )
        return false;
    }

    uint16_t magicNumber = 0;
    fs >> magicNumber;

    if ( magicNumber != saveFileMagicNumber ) {
        DEBUG_LOG( DBG_GAME, DBG_WARN, "Invalid file identifier in the file " << filePath )
        return false;
    }

    std::string saveFileVersionStr;
    uint16_t saveFileVersion = 0;

    fs >> saveFileVersionStr >> saveFileVersion;

    DEBUG_LOG( DBG_GAME, DBG_TRACE, "Version of the file " << filePath << ": " << saveFileVersion )

    if ( !isSupportedSaveFormat( saveFileVersion ) ) {
        return false;
    }

    SetVersionOfCurrentSaveFile( saveFileVersion );

    HeaderSAV header;
    fs >> header;

    if ( fs.fail() ) {
        return false;
    }

    if ( ( Settings::Get().GameType() & header.gameType ) == 0 ) {
        return false;
    }

    if ( readGrouping && saveFileVersion != CURRENT_FORMAT_VERSION ) readLegacyGrouping( fs, header );
    fileInfo = std::move( header.info );
    fileInfo.saveGrouping = std::move( header.grouping );
    fileInfo.filename = std::move( filePath );

    return true;
}

void Game::SetVersionOfCurrentSaveFile( const uint16_t version )
{
    versionOfCurrentSaveFile = version;
}

uint16_t Game::GetVersionOfCurrentSaveFile()
{
    return versionOfCurrentSaveFile;
}

const std::string & Game::GetLastSaveName()
{
    return lastSaveName;
}

void Game::SetLastSaveName( const std::string & name )
{
    lastSaveName = name;
}

std::string Game::GetSaveDir()
{
    return System::concatPath( System::concatPath( System::concatPath( System::GetDataDirectory( "fheroes2" ), "files" ), "save" ), "fheroes2ex" );
}

std::string Game::GetSaveFileBaseName()
{
    std::string baseName = Settings::Get().getCurrentMapInfo().name;

    // Replace all non-ASCII characters by exclamation marks
    std::replace_if(
        baseName.begin(), baseName.end(), []( const unsigned char c ) { return ( c > 127 ); }, '!' );
    // Remove all non-printable characters
    baseName.erase( std::remove_if( baseName.begin(), baseName.end(), []( const unsigned char c ) { return !std::isprint( c ); } ), baseName.end() );
    // Replace all remaining non-alphanumeric characters (excluding exclamation marks) by underscores
    std::replace_if(
        baseName.begin(), baseName.end(), []( const unsigned char c ) { return ( c != '!' && !std::isalnum( c ) ); }, '_' );
    // If in the end there are no characters left, set the base name to "newgame"
    if ( baseName.empty() ) {
        baseName = "newgame";
    }

    return baseName;
}

std::string Game::GetSaveFileExtension()
{
    return GetSaveFileExtension( Settings::Get().GameType() );
}

std::string Game::GetSaveFileExtension( const int gameType )
{
    if ( gameType & Game::TYPE_STANDARD )
        return ".sav";
    else if ( gameType & Game::TYPE_CAMPAIGN )
        return ".savc";
    else if ( gameType & Game::TYPE_HOTSEAT )
        return ".savh";

    return ".savm";
}

bool Game::SaveCompletedCampaignScenario()
{
    return Save( System::concatPath( GetSaveDir(), GetSaveFileBaseName() ) + "_Complete" + GetSaveFileExtension() );
}
