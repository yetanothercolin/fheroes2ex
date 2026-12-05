// fheroes2ex: navigable save groups. GPL-2.0-or-later.
#include "save_browser.h"

#include <algorithm>
#include <cctype>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <map>
#include <sstream>
#include <utility>

#include "campaign_scenariodata.h"
#include "dir.h"
#include "game_io.h"
#include "serialize.h"
#include "system.h"
#include "tools.h"
#include "translations.h"

namespace
{
    constexpr uint32_t groupingCacheVersion = 0x53424701;
    struct CachedGrouping
    {
        uint64_t size{ 0 }, modified{ 0 };
        Maps::SaveGrouping grouping;
    };
    using GroupingCache = std::map<std::string, CachedGrouping>;

    uint64_t read64( IStreamBase & stream )
    {
        uint32_t high = 0, low = 0;
        stream >> high >> low;
        return ( static_cast<uint64_t>( high ) << 32 ) | low;
    }

    void write64( OStreamBase & stream, const uint64_t value )
    {
        stream << static_cast<uint32_t>( value >> 32 ) << static_cast<uint32_t>( value );
    }

    GroupingCache readGroupingCache( const std::string & path )
    {
        std::error_code error;
        if ( !std::filesystem::is_regular_file( std::filesystem::u8path( path ), error ) ) return {};
        StreamFile input;
        input.setBigendian( true );
        if ( !input.open( path, "rb" ) || input.size() > 32 * 1024 * 1024 ) return {};
        uint32_t version = 0, count = 0;
        input >> version >> count;
        if ( version != groupingCacheVersion || count > 100000 ) return {};
        GroupingCache result;
        for ( uint32_t i = 0; i < count; ++i ) {
            std::string name;
            CachedGrouping entry;
            input >> name;
            entry.size = read64( input );
            entry.modified = read64( input );
            input >> entry.grouping.hasSeed >> entry.grouping.seed;
            entry.grouping.campaignRun = read64( input );
            input >> entry.grouping.campaign >> entry.grouping.chapter;
            if ( input.fail() ) return {};
            result.emplace( std::move( name ), std::move( entry ) );
        }
        return result;
    }

    void writeGroupingCache( const std::string & path, const GroupingCache & cache )
    {
        StreamFile output;
        output.setBigendian( true );
        const auto temporary = path + ".tmp";
        if ( !output.open( temporary, "wb" ) ) return;
        output << groupingCacheVersion << static_cast<uint32_t>( cache.size() );
        for ( const auto & [name, entry] : cache ) {
            output << name;
            write64( output, entry.size );
            write64( output, entry.modified );
            output << entry.grouping.hasSeed << entry.grouping.seed;
            write64( output, entry.grouping.campaignRun );
            output << entry.grouping.campaign << entry.grouping.chapter;
        }
        const bool failed = output.fail();
        output.close();
        std::error_code error;
        if ( !failed ) std::filesystem::rename( std::filesystem::u8path( temporary ), std::filesystem::u8path( path ), error );
        if ( failed || error ) std::filesystem::remove( std::filesystem::u8path( temporary ), error );
    }

    std::string lower( std::string value )
    {
        std::transform( value.begin(), value.end(), value.begin(), []( const unsigned char c ) { return static_cast<char>( std::tolower( c ) ); } );
        return value;
    }

    std::string formatRunId( const uint64_t id )
    {
        std::ostringstream value;
        value << std::hex << std::uppercase << std::setw( 16 ) << std::setfill( '0' ) << id;
        std::string text = _( "Run ID: %{id}" );
        StringReplace( text, "%{id}", value.str() );
        return text;
    }

    std::string saveCount( const uint32_t count )
    {
        std::string text = _n( "%{count} save", "%{count} saves", count );
        StringReplace( text, "%{count}", count );
        return text;
    }

    std::string scenarioRunKey( const Maps::FileInfo & file )
    {
        const auto & meta = file.saveGrouping;
        const std::string mapFile = System::GetFileName( meta.scenarioFile );
        const std::string mapKey = lower( mapFile.empty() ? file.name + ':' + std::to_string( file.width ) + 'x' + std::to_string( file.height ) : mapFile );
        return "scenario:" + mapKey + ( meta.hasSeed ? ":seed:" + std::to_string( meta.seed ) : ":earlier" );
    }

    void updateDates( fheroes2ex::SaveBrowser::Entry & entry, const uint32_t timestamp )
    {
        entry.modified = std::max( entry.modified, timestamp );
        if ( timestamp && ( !entry.started || timestamp < entry.started ) ) entry.started = timestamp;
    }
}

namespace fheroes2ex
{
    std::string formatSaveBrowserDate( const uint32_t timestamp, const bool includeTime )
    {
        if ( timestamp == 0 ) return _( "Unknown date" );
        const auto date = System::GetTM( timestamp );
        char month[32]{};
        std::strftime( month, sizeof( month ), "%b", &date );
        std::string result = std::string( month ) + ' ' + std::to_string( date.tm_mday ) + ' ' + std::to_string( date.tm_year + 1900 );
        if ( includeTime ) {
            const int hour = date.tm_hour % 12;
            result += ' ' + std::to_string( hour ? hour : 12 ) + ':' + ( date.tm_min < 10 ? "0" : "" ) + std::to_string( date.tm_min )
                      + ( date.tm_hour < 12 ? "am" : "pm" );
        }
        return result;
    }

    MapsFileInfoList readSaveBrowserFiles( const std::string & directory, const std::string & extension )
    {
        ListFiles paths;
        paths.ReadDir( directory, extension );
        const auto cachePath = System::concatPath( directory, ".save-browser" + extension + ".index" );
        const auto cache = readGroupingCache( cachePath );
        GroupingCache updated;
        bool changed = false;
        MapsFileInfoList files;
        for ( const auto & path : paths ) {
            Maps::FileInfo info;
            if ( !Game::LoadSAV2FileInfo( path, info ) ) continue;
            // Current saves already carry all grouping information in their small header.
            if ( !info.saveGrouping.hasSeed ) {
                std::error_code error;
                const auto filePath = std::filesystem::u8path( path );
                CachedGrouping entry;
                entry.size = std::filesystem::file_size( filePath, error );
                bool cacheable = !error;
                const auto modified = std::filesystem::last_write_time( filePath, error );
                cacheable = cacheable && !error;
                entry.modified = static_cast<uint64_t>( modified.time_since_epoch().count() );
                const auto name = System::GetFileName( path );
                const auto cached = cache.find( name );
                if ( cacheable && cached != cache.end() && cached->second.size == entry.size && cached->second.modified == entry.modified ) {
                    const auto & grouping = cached->second.grouping;
                    info.saveGrouping.hasSeed = grouping.hasSeed;
                    info.saveGrouping.seed = grouping.seed;
                    info.saveGrouping.campaignRun = grouping.campaignRun;
                    info.saveGrouping.campaign = grouping.campaign;
                    info.saveGrouping.chapter = grouping.chapter;
                }
                else {
                    if ( !Game::LoadSAV2FileInfo( path, info, true ) ) continue;
                    changed = true;
                }
                if ( cacheable ) {
                    entry.grouping = info.saveGrouping;
                    updated.emplace( name, std::move( entry ) );
                }
            }
            files.push_back( std::move( info ) );
        }
        if ( changed || cache.size() != updated.size() ) writeGroupingCache( cachePath, updated );
        return files;
    }

    SaveBrowser::SaveBrowser( MapsFileInfoList files )
        : _files( std::move( files ) )
    {
        rebuild();
    }

    bool SaveBrowser::isAutosave( const std::string & filename )
    {
        return lower( System::GetStem( filename ) ) == "autosave";
    }

    size_t SaveBrowser::group( const size_t parent, const Kind kind, std::string key, std::string name )
    {
        for ( const size_t child : _entries[parent].children ) {
            if ( _entries[child].kind == kind && _entries[child].key == key ) return child;
        }
        const size_t id = _entries.size();
        Entry entry;
        entry.kind = kind;
        entry.parent = parent;
        entry.key = std::move( key );
        entry.name = std::move( name );
        _entries.push_back( std::move( entry ) );
        _entries[parent].children.push_back( id );
        return id;
    }

    void SaveBrowser::rebuild()
    {
        _entries.clear();
        _autosaves.clear();
        _current = 0;
        _entries.emplace_back();
        _entries[0].name = _( "Saved Games" );
        for ( const auto & file : _files ) {
            const auto & meta = file.saveGrouping;
            size_t parent = 0;
            if ( meta.isCampaign ) {
                const bool known = meta.campaign >= 0 && meta.campaign <= Campaign::VOYAGE_HOME_CAMPAIGN;
                parent = group( 0, Kind::Campaign, "campaign:" + std::to_string( meta.campaign ), known ? Campaign::getCampaignName( meta.campaign ) : _( "Campaign" ) );
                parent = group( parent, Kind::Run, std::to_string( meta.campaignRun ), _( "Earlier runs" ) );
                if ( meta.campaignRun && _entries[parent].runId.empty() ) {
                    _entries[parent].runId = formatRunId( meta.campaignRun );
                }
                const std::string chapterKey = meta.chapter >= 0 ? std::to_string( meta.chapter ) : lower( meta.scenarioFile + file.name );
                const std::string title = ( meta.chapter >= 0 ? std::to_string( meta.chapter + 1 ) + ". " : "" ) + file.name;
                parent = group( parent, Kind::Chapter, chapterKey, title );
                _entries[parent].chapter = meta.chapter;
            }
            else {
                const std::string mapFile = System::GetFileName( meta.scenarioFile );
                parent = group( 0, Kind::Run, scenarioRunKey( file ), file.name.empty() ? System::GetStem( mapFile ) : file.name );
                if ( meta.hasSeed ) _entries[parent].seed = meta.seed;
            }
            Entry save;
            save.kind = Kind::Save;
            save.parent = parent;
            save.key = file.filename;
            save.name = isAutosave( file.filename ) ? _( "Autosave" ) : System::GetStem( file.filename );
            save.modified = file.timestamp;
            save.count = 1;
            save.file = file;
            const size_t id = _entries.size();
            _entries.push_back( std::move( save ) );
            if ( isAutosave( file.filename ) ) _autosaves.push_back( id );
            else _entries[parent].children.push_back( id );
            for ( size_t ancestor = parent;; ancestor = _entries[ancestor].parent ) {
                ++_entries[ancestor].count;
                updateDates( _entries[ancestor], file.timestamp );
                if ( ancestor == 0 ) break;
            }
        }
        for ( auto & entry : _entries ) {
            if ( !entry.isGroup() ) continue;
            if ( entry.kind == Kind::Run && entry.parent == 0 ) {
                entry.detail = entry.seed ? _( "(first save %{date}, seed %{seed})" ) : _( "(first save %{date}, unknown seed)" );
                StringReplace( entry.detail, "%{date}", formatSaveBrowserDate( entry.started, false ) );
                if ( entry.seed ) {
                    StringReplace( entry.detail, "%{seed}", *entry.seed );
                }
                continue;
            }
            if ( entry.kind == Kind::Run && !entry.runId.empty() ) {
                entry.name = _( "Run - first save %{date}" );
                StringReplace( entry.name, "%{date}", formatSaveBrowserDate( entry.started ) );
            }
            if ( !entry.detail.empty() ) entry.detail += " - ";
            entry.detail += saveCount( entry.count );
            if ( entry.kind == Kind::Campaign ) {
                std::string runs = _n( "%{count} run", "%{count} runs", entry.children.size() );
                StringReplace( runs, "%{count}", entry.children.size() );
                entry.detail += ", " + runs;
            }
        }
    }

    std::vector<size_t> SaveBrowser::visible() const
    {
        auto rows = _entries[_current].children;
        std::sort( rows.begin(), rows.end(), [&]( const size_t lhs, const size_t rhs ) {
            const auto & a = _entries[lhs];
            const auto & b = _entries[rhs];
            if ( a.kind == Kind::Chapter && b.kind == Kind::Chapter && a.chapter != b.chapter ) return a.chapter < b.chapter;
            if ( a.modified != b.modified ) return a.modified > b.modified;
            const auto an = lower( a.name ), bn = lower( b.name );
            return an != bn ? an < bn : a.key < b.key;
        } );
        auto pinned = _autosaves;
        std::sort( pinned.begin(), pinned.end(), [&]( const size_t a, const size_t b ) {
            return _entries[a].modified != _entries[b].modified ? _entries[a].modified > _entries[b].modified : _entries[a].key < _entries[b].key;
        } );
        rows.insert( rows.begin(), pinned.begin(), pinned.end() );
        return rows;
    }

    bool SaveBrowser::open( const size_t id )
    {
        if ( id >= _entries.size() || !_entries[id].isGroup() || _entries[id].parent != _current || id == 0 ) return false;
        _current = id;
        return true;
    }

    bool SaveBrowser::back()
    {
        if ( !canBack() ) return false;
        _current = _entries[_current].parent;
        return true;
    }

    bool SaveBrowser::openForScenario( const Maps::FileInfo & scenario )
    {
        _current = 0;
        if ( !scenario.saveGrouping.hasSeed ) return false;
        if ( !scenario.saveGrouping.isCampaign ) {
            const auto key = scenarioRunKey( scenario );
            for ( const size_t id : _entries[0].children ) {
                if ( _entries[id].kind == Kind::Run && _entries[id].key == key ) {
                    _current = id;
                    return true;
                }
            }
            return false;
        }
        size_t legacyChapter = 0;
        for ( const auto & entry : _entries ) {
            if ( !entry.file || entry.parent == 0 ) continue;
            const auto & meta = entry.file->saveGrouping;
            if ( !meta.isCampaign || !meta.hasSeed || meta.seed != scenario.saveGrouping.seed
                 || lower( System::GetFileName( meta.scenarioFile ) ) != lower( System::GetFileName( scenario.saveGrouping.scenarioFile ) )
                 || meta.campaign != scenario.saveGrouping.campaign || meta.chapter != scenario.saveGrouping.chapter ) continue;
            if ( meta.campaignRun == scenario.saveGrouping.campaignRun ) {
                _current = entry.parent;
                return true;
            }
            if ( meta.campaignRun == 0 ) legacyChapter = entry.parent;
        }
        _current = legacyChapter;
        return canBack();
    }

    bool SaveBrowser::erase( const std::string & filename )
    {
        std::vector<std::string> path;
        for ( size_t id = _current; id != 0; id = _entries[id].parent ) path.push_back( _entries[id].key );
        const auto oldSize = _files.size();
        _files.erase( std::remove_if( _files.begin(), _files.end(), [&]( const auto & file ) { return file.filename == filename; } ), _files.end() );
        if ( oldSize == _files.size() ) return false;
        rebuild();
        for ( auto key = path.rbegin(); key != path.rend(); ++key ) {
            const auto & children = _entries[_current].children;
            const auto child = std::find_if( children.begin(), children.end(), [&]( const size_t id ) { return _entries[id].key == *key; } );
            if ( child == children.end() ) break;
            _current = *child;
        }
        return true;
    }

    std::string SaveBrowser::path() const
    {
        std::vector<std::string> names;
        for ( size_t id = _current; id != 0; id = _entries[id].parent ) names.push_back( _entries[id].name );
        std::string result = _entries[0].name;
        for ( auto name = names.rbegin(); name != names.rend(); ++name ) result += " / " + *name;
        return result;
    }

    size_t SaveBrowser::findFile( const std::string & filename ) const
    {
        for ( size_t id = 1; id < _entries.size(); ++id ) {
            if ( _entries[id].file && _entries[id].file->filename == filename ) return id;
        }
        return 0;
    }
}
