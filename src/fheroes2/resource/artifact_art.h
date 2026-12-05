// fheroes2ex artifact artwork. GPL-2.0-or-later.
#pragma once

namespace fheroes2
{
    class Sprite;
}

namespace fheroes2ex
{
    enum class SpellIndicator { FREEZE, PETRIFY, IMPLOSION, DISJUNCTION, REGENERATION, DOOM, BANISH, RESIST_FIRE, RESIST_WATER, RESIST_AIR, RESIST_EARTH };
    // The game's palette must be initialized before loading embedded RGBA artwork.
    bool loadArtifactPortrait( int artifact, fheroes2::Sprite & image );
    bool loadArtifactMapSprite( int artifact, fheroes2::Sprite & image );
    bool loadSpellIcon( int spell, fheroes2::Sprite & image );
    bool loadSpellIndicator( SpellIndicator indicator, fheroes2::Sprite & image );
    bool loadSkillIcon( int skill, bool compact, fheroes2::Sprite & image );
}
