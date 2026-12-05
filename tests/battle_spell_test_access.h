// fheroes2ex: battle spell integration fixtures. GPL-2.0-or-later.
#pragma once

#include "battle_arena.h"
#include "battle_troop.h"

namespace Battle
{
    struct SpellTestAccess
    {
        static void beginTurn( Arena & arena, Unit & unit )
        {
            arena._currentUnit = &unit;
            arena._turnNumber = 1;
        }

        static Unit * mirror( Arena & arena, Unit & unit, const int cell )
        {
            Unit * image = arena.CreateMirrorImage( unit );
            image->SetPosition( cell );
            return image;
        }
    };
}
