// fheroes2ex: navigable save groups. GPL-2.0-or-later.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "maps_fileinfo.h"

namespace fheroes2ex
{
    // Reads fresh headers and reuses legacy grouping metadata while a file's size and modification time match.
    MapsFileInfoList readSaveBrowserFiles( const std::string & directory, const std::string & extension );
    std::string formatSaveBrowserDate( uint32_t timestamp, bool includeTime = true );

    class SaveBrowser
    {
    public:
        enum class Kind { Root, Campaign, Run, Chapter, Save };
        struct Entry
        {
            Kind kind{ Kind::Root };
            size_t parent{ 0 };
            std::string key, name, detail;
            uint32_t modified{ 0 }, count{ 0 };
            uint32_t started{ 0 };
            std::optional<uint32_t> seed;
            std::string runId;
            int32_t chapter{ -1 };
            std::vector<size_t> children;
            std::optional<Maps::FileInfo> file;
            bool isGroup() const { return kind != Kind::Save; }
        };

        explicit SaveBrowser( MapsFileInfoList files );
        const Entry & entry( size_t id ) const { return _entries.at( id ); }
        size_t current() const { return _current; }
        bool canBack() const { return _current != 0; }
        bool open( size_t id );
        bool back();
        bool openForScenario( const Maps::FileInfo & scenario );
        bool erase( const std::string & filename );
        std::vector<size_t> visible() const;
        std::string path() const;
        size_t findFile( const std::string & filename ) const;
        static bool isAutosave( const std::string & filename );

    private:
        void rebuild();
        size_t group( size_t parent, Kind kind, std::string key, std::string name );
        MapsFileInfoList _files;
        std::vector<Entry> _entries;
        std::vector<size_t> _autosaves;
        size_t _current{ 0 };
    };
}
