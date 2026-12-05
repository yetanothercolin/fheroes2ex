// fheroes2ex: grouped load-game selection. GPL-2.0-or-later.
#pragma once
#include <string>
#include "maps_fileinfo.h"

namespace fheroes2ex
{
    std::string showSaveBrowser( MapsFileInfoList files, const std::string & lastFile = {}, const Maps::FileInfo * currentScenario = nullptr );
    std::string selectGroupedSaveFile( const std::string & lastFile );
}
