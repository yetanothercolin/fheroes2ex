# fheroes2ex scenario balance rules

fheroes2ex is a fork of fheroes2 with optional balance overrides for individual maps.
Rules apply equally to every human and AI player. Maps without a sidecar use your selected default ruleset.

## Choosing rules for a game

In **Main Menu → Settings**, use **Default ruleset** to choose the rules for new scenarios.
The factory default is **Original rules**. This preference is saved in `fheroes2.cfg` as `default ruleset`.

The **new scenario** screen has its own **Ruleset** dropdown. It starts with the scenario's prescribed rules when available,
otherwise your default ruleset. Choose another ruleset or **Original rules** to override that choice for this game.
Changing the scenario resets the selection to that scenario's prescription/default. Per-game choices do not change your saved default.

Reusable rulesets are `.yaml` or `.yml` files in a `rulesets/` directory beside the executable or under any of the game's data/configuration roots,
including `FHEROES2_DATA`. The dropdown discovers these files automatically; labels come from their filenames.
The build includes three cumulative presets:

| Ruleset | Included changes |
| --- | --- |
| [exRebalance](../rulesets/exRebalance.yaml) | Unit stats and costs, build paths, spell balance, spell source restrictions, Stone Lith loops, Dragon Cities, Charge, and passive unit features |
| [exCasters](../rulesets/exCasters.yaml) | exRebalance plus hero classes and traits, active allied-unit spellcasting, Divination, an expanded spell pool, and map-size movement bonuses |
| [exUnlimited](../rulesets/exUnlimited.yaml) | exCasters plus all eight extended combination artifact recipes, the ultimate swords and Frost Wyrms |

Ogre Lord Bloodlust procs, Phoenix Returning, Wasting, Evil Eye, and army skill bonuses are passive features in every preset.

exRebalance also discourages extreme voluntary AI army consolidation; exCasters and exUnlimited inherit this policy. Original retains the native AI.
The safeguard starts when a kingdom has at least two field armies each worth roughly twelve weeks of a fully developed town's recruitment.
The threshold uses current unit stats, growth and permitted upgrades, with Well and tier-one growth bonuses; hero bonuses and artifact fear multipliers do not inflate it.
Below that size, normal pooling remains unchanged. Tiny scouts and couriers do not count as competing field armies.

For large armies, the value of further troops falls exponentially above the threshold. Hero roles and natural stats still favor better commanders,
but donating another substantial army can be less useful than retaining it. The same calculation scores meetings and determines actual transfers.
Only voluntary incoming transfers are constrained: starting armies stay intact, no troops are deleted, and existing oversized heroes are not forced to shed units.
Large armies also skip the routine of parking their slower troops in a garrison solely for a movement bonus, preventing a route around the policy.
Ordinary castle reinforcement and pre-battle castle defense still gather troops normally.

A detected enemy hero at least 50% as strong as the stronger participating army relaxes the threshold toward a 150% combat advantage.
This uses the current AI kingdom's known enemy-army cache, not hidden heroes or another kingdom's private knowledge.
These percentages are planning targets, not hard caps on combat strength.

```yaml
ai:
  army_consolidation:
    enabled: true
    threshold_weeks: 12
    decay_percent: 100
    challenging_enemy_percent: 50
    desired_advantage_percent: 150
```

Higher `decay_percent` makes the exponential restraint steeper. The configuration is embedded in saves with the other rules.
Active casts such as Protect and Animate Dead require exCasters or exUnlimited. The original post-battle Eagle Eye behavior remains in exRebalance.
Add your own files to the same directory.
User data/configuration copies override bundled files with the same filename. Distinct files with the same label show their filenames to distinguish them.
Invalid rulesets report an error when selected; selecting or browsing rulesets never changes an existing game's active rules.
If a saved default no longer exists, new scenario setup shows **Original rules**. Deleting an explicitly selected file before starting produces an error.

### Battle Only

Battle Only uses the same saved default and has a **Ruleset** dropdown in the setup screen. Changing it immediately updates
the creature stats, abilities, spells and bans used for the battle while preserving your chosen armies and heroes.
The selected ruleset is remembered when replaying a setup. Changing the main-menu default takes effect the next time you enter
Battle Only, and **Reset** restores your default ruleset along with the initial battle setup.
Switching rulesets updates untouched hero starting profiles; customized hero stats, skills, books, artifacts and armies are preserved.

### Prescribing rules for a scenario

A scenario can prescribe a full rules file in the **same directory** as the map, with the same filename stem:

```text
maps/
  My Scenario.fh2m
  My Scenario.yaml
```

The dropdown offers **Scenario rules** for this file and selects it ahead of the global default. Matching uses the map's filename,
not its displayed/localized title. This also works with `.mx2`, `.fh2m` and campaign maps.
Only one sidecar may exist per map; having both `.yaml` and `.yml` is an error when using Scenario rules.
Choosing **Original rules** or a named reusable ruleset bypasses the sidecar. Each game uses one selected ruleset.
Campaign maps without a setup selector use the same scenario-prescription/default order.

Start with [balance-example.yaml](../examples/balance-example.yaml) or one of the reusable presets.
Files in `docs/` or `examples/` are not automatically available as reusable rulesets; put them in `rulesets/` to offer them in the dropdown.

Rules are read when starting a scenario. Editing files or changing your default during play does not rebalance an existing game.
Save files embed the resolved YAML, including imported values. Loading and restarting a saved game retain that snapshot, independent of the current default or rule files.

## Importing rulesets

A rules file can import other rulesets before adding its own overrides. This sidecar imports exCasters and changes Peasant HP.

```yaml
import: [exCasters]
version: 1
units:
  peasant:
    hit_points: 4
```

`exCasters.yaml` itself imports `exRebalance`; `exUnlimited.yaml` imports `exCasters`.
Imports are read in list order, followed by the current file. Later values take precedence. Mappings merge recursively, so changing a unit's
HP retains its inherited defense and costs. Lists **replace** inherited lists; for example, `spells.fireball: []` removes every inherited random source for Fireball.
To add a ban, repeat the inherited bans together with the new one. Explicit `false` and `0` values override inherited values wherever the field allows them.
Unit, spell, building, faction, resource and skill identifiers use the same normalization during merging as in ordinary overrides.

Each import must be a scalar in a list: `import: [exRebalance, local-tweaks.yml]`. Block lists also work.
The loader first checks beside the importing file. Without an extension it tries `.yaml` and `.yml`; if both exist, specify an extension.
Relative paths such as `../shared/base.yaml` are supported. A bare name that is absent locally is looked up in the discovered ruleset catalog,
so a map sidecar can import a bundled preset without copying its dependencies. Catalog names match filenames or stems without regard to case.
Imports with a path component are resolved as paths, rather than catalog entries.

Missing files, ambiguous names, cycles, unsupported versions and invalid effective rules produce an error and retain the previously active rules.
Import chains may contain at most 16 files in depth and 64 file loads in total. Each source file and the final resolved rules are limited to 64 KiB.
The resulting rules must have `version: 1`; a child may inherit that version. Saved games contain a self-contained snapshot with imports resolved,
so changing or removing source files does not affect a saved or restarted game.

## Armorer and Offense

exRebalance enables both skills, and exCasters and exUnlimited inherit them. Explicit grants work in every ruleset.
Each occupies a normal secondary-skill slot and has Basic, Advanced and Expert mastery.

| Skill | Basic | Advanced | Expert | Effect |
| --- | --- | --- | --- | --- |
| Armorer | 5% | 10% | 15% | Reduces attack damage, including castle towers |
| Offense | 10% | 20% | 30% | Increases melee damage, including retaliation and ranged creatures' melee attacks |

The percentages are independent multiplicative factors, outside the Attack/Defense caps. Expert Archery against Expert Armorer and Shield
therefore deals `1.50 × 0.85 × 0.50 = 63.75%` of base damage at equal Attack/Defense. Integer rounding and the physical minimum of one damage still apply.
Armorer reduces attack damage, including castle tower fire. Direct spell damage and fixed creature losses such as Genie halving and Evil Eye are outside its scope.
Damage previews, battle AI calculations and strategic army-strength estimates account for the skills.

These are the relative level-up weights for the two skills in exCasters and exUnlimited.

| Class | Armorer | Offense |
| --- | --- | --- |
| Knight | 6 | 3 |
| Cleric | 5 | 2 |
| Barbarian | 3 | 6 |
| Battle Mage | 2 | 5 |
| Sorceress | 2 | 2 |
| Warden | 3 | 3 |
| Warlock | 2 | 2 |
| Overlord | 3 | 6 |
| Wizard | 5 | 2 |
| Alchemist | 6 | 3 |
| Necromancer | 2 | 2 |
| Death Knight | 5 | 5 |

Enable them in custom rulesets with `skills.armorer.enabled: true` and `skills.offense.enabled: true`.
Class profiles accept `armorer` and `offense` in `starting_skills` and `skill_weights`; bans use those same identifiers.
Their supplied icons are embedded, so no loose artwork files are needed beside the executable.

## Healing

Healing improves Cure, Mass Cure, Animate Dead, Resurrect and Resurrect True cast by the hero.

| Mastery | HP restored by spells | Mana discount | Top creature HP cap |
| --- | --- | --- | --- |
| Basic | +10% | 0% | 100% |
| Advanced | +20% | 30% | 110% |
| Expert | +25% | 50% | 125% |

The mana discount applies after class pricing and before the flat army discount. Mana costs round down to whole points, with a minimum of 1 MP for spells that have a cost.
The HP bonus multiplies the result after resurrection artifacts.
Surplus healing fills the top creature up to the higher cap. For example, restoring 5 HP to a full 100 HP creature
brings it to 105 HP at Expert. The extra HP is spent first when the stack takes damage and lasts within the battle.

exRebalance and its descendants enable Healing. The level-up weight is 6 for Clerics, Battle Mages and Necromancers, 4 for Sorceresses and Wardens, and 2 for other classes.
Custom rulesets can enable it with `skills.healing.enabled: true` and set its weight with `skill_weights.healing` in class profiles.

## Hero classes

exCasters and exUnlimited include twelve hero classes. A class controls initial primary stats, primary growth, initial secondary skills,
secondary offer weights, the starting spellbook, and an innate trait. Native faction still controls starting troops, recruitment and town allegiance.
Right-click the class title in the hero screen to read its innate trait. Recruitment and battle dialogs also show the class name.

A/D/P/K below means Attack / Defense / Spell Power / Knowledge. Growth values are percentages, in that order.
Starting secondary skills are Basic unless marked Advanced. A missing starting spell means no initial spellbook.

| Class | Initial A/D/P/K | Growth levels 2-9 | Growth levels 10+ | Starting skills | Starting spell | Trait |
| --- | --- | --- | --- | --- | --- | --- |
| Knight | 2/2/1/1 | 35/45/10/10 | 25/25/25/25 | Leadership, Ballistics | None | +1 Defense to ground melee creatures |
| Cleric | 0/2/1/2 | 10/40/10/40 | 15/30/20/35 | Wisdom, Leadership | Cure | Cure 5 MP; Mass Cure 12 MP |
| Barbarian | 3/1/1/1 | 55/35/5/5 | 30/30/20/20 | Advanced Pathfinding | None | +1 Attack to ground melee creatures |
| Battle Mage | 1/0/3/1 | 25/10/45/20 | 30/15/30/25 | Wisdom, Pathfinding | Bloodlust | Bloodlust 2 MP; Mass Bloodlust 9 MP |
| Sorceress | 0/0/2/3 | 10/10/30/50 | 20/20/30/30 | Wisdom, Advanced Navigation | Bless | Bless 2 MP; Mass Bless 9 MP |
| Warden | 2/1/1/2 | 35/30/10/25 | 30/25/20/25 | Archery, Scouting | None | +1 Attack to ranged creatures |
| Warlock | 0/0/3/2 | 10/10/50/30 | 20/20/30/30 | Wisdom, Advanced Scouting | Curse | Level 1-2 damaging spells cost 1 MP less |
| Overlord | 3/1/1/1 | 45/30/15/10 | 30/30/20/20 | Leadership, Scouting | None | +1 Defense to flying creatures |
| Wizard | 0/1/2/2 | 10/10/40/40 | 20/20/30/30 | Advanced Wisdom | Stoneskin | Stoneskin/Shield 2 MP; Steelskin 4; Mass Shield 5; Mass Stoneskin 9 |
| Alchemist | 1/2/2/1 | 25/40/20/15 | 25/30/25/20 | Wisdom, Luck | Stoneskin | +1 Defense to ranged creatures |
| Necromancer | 1/0/2/2 | 15/15/35/35 | 25/25/25/25 | Wisdom, Necromancy | Haste | Haste 2 MP; Mass Haste 7 MP |
| Death Knight | 2/2/1/1 | 35/35/15/15 | 30/30/20/20 | Advanced Necromancy only | None | +1 Attack to Skeletons and Bone Dragons |

Army bonuses apply to qualifying allied creatures of any faction, including upgrades. A ranged creature retains its classification when out of ammunition.
These bonuses appear in creature stats and AI army-strength estimates. Spell costs use the same class discount for display, eligibility, AI selection and payment.

| Faction | Original class | Alternate class |
| --- | --- | --- |
| Knight | Sir Gallant, Ector, Ambrose, Ruby, Maximus | Cleric: Dimitry, Gwenneth, Lord Kilburn, Tyro |
| Barbarian | Jojosh, Crag Hack, Jezebel, Tsabu, Atlas | Battle Mage: Ergon, Jaclyn, Thundax, Fineous |
| Sorceress | Natasha, Rebecca, Gem, Carlawn, Luna | Warden: Ariel, Troyan, Vatawna, Astra |
| Warlock | Arie, Vesper, Barok, Agar, Falagar | Overlord: Alamar, Kastore, Wrathmont, Crodo |
| Wizard | Myra, Dawn, Halon, Sarakin, Kalindra | Alchemist: Mandigal, Flint, Wilfrey, Myrini |
| Necromancer | Zam, Ranloo, Roxana, Sandro, Celia | Death Knight: Rialdo, Zom, Darlana, Charity |

Unassigned campaign/expansion heroes use their faction's original class. Assignments follow stable hero identity, not custom names or portraits.
If a map changes a hero's native faction, an incompatible assignment falls back to the new faction's default class.
Map-authored custom stats, skills, spells and artifacts take precedence over class starting defaults. Class growth and traits still apply.
Existing saved games retain their embedded rules and do not acquire these classes when the preset is edited.

### Configuring classes

Classes are data in `hero_classes`, not fixed engine types. All twelve profiles, their complete skill weights, and roster assignments are in
[exCasters.yaml](../rulesets/exCasters.yaml). Original rules and exRebalance use the native classes and primary growth. Map assignments and terrain rules can still change starting skills.
A custom class can import a preset and override individual fields, or define an entirely new profile:

```yaml
version: 1
hero_classes:
  cleric:
    name: Cleric
    faction: knight
    magic: true
    heroes: [lord_kilburn, gwenneth, tyro, dimitry]
    starting_stats: [0, 2, 1, 2]
    growth_low: [10, 40, 10, 40]
    growth_high: [15, 30, 20, 35]
    growth_boundary: 10
    starting_spell: cure
    starting_skills:
      wisdom: 1
      leadership: 1
    skill_weights:
      wisdom: 5
      mysticism: 4
      leadership: 4
      diplomacy: 3
    spell_costs:
      cure: 5
      mass_cure: 12
```

`faction` is required and must be a single faction. Other fields inherit that faction's engine defaults when omitted.
`default: true` selects a fallback class for unassigned heroes of that faction; only one default per faction is allowed.
`heroes` is a list of stable hero identifiers, using the original English names with optional spaces, underscores or hyphens.
Each hero can appear in only one class assignment. Class IDs and skill/unit/spell identifiers use ordinary identifier normalization;
field names keep their exact spelling. `name` is a display label of 1-40 bytes, and `description` supplies the trait tooltip.

`starting_stats`, `growth_low` and `growth_high` are four-element A/D/P/K lists. Starting Attack/Defense allow 0-99;
Power/Knowledge allow 1-99. Growth entries allow 0-100 and must total 100. `growth_boundary` is 2-255, default 10;
levels below it use `growth_low`. `starting_spell: none` removes the starting spellbook.
`starting_skills` replaces the native initial skills and maps skill identifiers to levels 0-3 (zero omits that skill), with at most eight skills.
`skill_weights` overrides individual native weights (0-255); their total must remain positive. These are relative offer weights, rather than percentages.
`magic: true` enables the periodic Wisdom offer guarantee, independently of native faction and initial Wisdom.
Skill bans are applied separately when generating offers; Diplomacy remains represented in every complete preset profile.

`spell_costs` maps spell identifiers to maximum pre-artifact costs (1-255 MP). A lower scenario spell cost is preserved, and artifact reductions apply afterward.
`low_level_damage_discount` subtracts 0-255 MP from damaging spells of levels 1 and 2, after the class cost cap, with a minimum cost of 1 MP.
Army bonuses accept native role selectors `ground_melee`, `ranged`, `flying`, or any unit identifier, with `attack` and/or `defense` amounts of 0-255:

```yaml
hero_classes:
  custom_knight:
    faction: knight
    default: true
    army_bonuses:
      ranged:
        defense: 1
      peasant:
        attack: 2
```

Multiple matching selectors add together. This supports other unit groups and bonuses without hard-coded class or hero checks.

### New mass buffs

| Spell | Level | Base cost | Effect |
| --- | --- | --- | --- |
| Mass Stoneskin | 3 | 12 MP | +3 Defense to all eligible allies for normal Stoneskin duration |
| Mass Bloodlust | 3 | 12 MP | +3 Attack to all eligible allies for exactly 3 rounds |

Both use native mass-style icons and creature effect animations. Spell immunities and Anti-Magic apply normally.
Mass Stoneskin shares Stoneskin's effect and does not replace an existing Steelskin buff. The new spells are enabled by exCasters and inherited by exUnlimited:

```yaml
spells:
  mass_stoneskin: [guild_castle, guild_adventure_map, artifact]
  mass_bloodlust: [guild_castle, guild_adventure_map, artifact]
```

These two new spells default to no random sources in other rulesets. Original spells implicitly allow all four sources.
An empty source list affects generation, not explicit map assignments, existing spellbooks, artifact grants or creature abilities.

## Format

```yaml
version: 1
spells:
  dimension_door: []
  town_portal: []
bans:
  skills: [diplomacy]
  buildings:
    all: [mage_guild_5]
    warlock: [dwelling_upgrade_7]
units:
  peasant:
    attack: 2
    hit_points: 3
    cost:
      gold: 30
buildings:
  knight:
    dwelling_monster_2:
      cost:
        gold: 1200
```

`version: 1` is required after imports are resolved. All other sections and individual values are optional.
An omitted value retains its inherited value, or its original value when no import supplies it. Values are absolute replacements, not multipliers or deltas.
Names are independent of the game's language; case, spaces, underscores and hyphens are ignored **in identifiers**.
For example, `dimension_door`, `Dimension Door` and `DIMENSIONDOOR` identify the same spell.
Section and field names must use the spelling shown here.

### Bans

- Legacy `bans.spells` entries exclude spells from random generation; prefer an empty `spells.<spell>` source list in new files. Explicit map assignments override exclusions:
  a fixed shrine spell, a required town Mage Guild spell, a placed scroll, or a hero's authored spellbook remains usable. Known spells remain usable too.
  A shrine configured with several possible spells still selects randomly from the allowed subset; an empty subset teaches nothing.
- `bans.skills` prevents heroes from learning those skills through random level-up offers or random Witch's Huts. A hut configured with exactly one skill
  overrides the ban. A multi-skill pool still filters banned skills. Heroes who already know a banned or disabled skill can use and rank it up normally.
- `bans.buildings` prevents construction. Use `all` for every faction or a faction name for narrower bans.
  Existing buildings remain functional. Banning a prerequisite may also prevent construction of its dependent buildings.

Faction identifiers: `knight`, `barbarian`, `sorceress`, `warlock`, `wizard`, `necromancer`, and `all`.
An `all` ban cannot be undone by a faction entry.

### Alternate battle actions

exRebalance enables `battle.alternate_actions: true`; exCasters and exUnlimited inherit it. Hold **Shift** to use a ranged
unit's melee attack. The directional sword cursor selects its approach hex. Melee attacks use normal damage penalties and
retaliation, and spend no ammunition. Releasing the key restores normal shooting and movement. Rebind **hold for alternate
battle action** in Hotkeys; either Shift key works with a Shift binding.

For Liches and Power Liches, holding the key over an enemy selects melee; over an empty hex it aims a death cloud there.
The cloud consumes one shot and the stack's action, damages adjacent stacks on either side, and hits wide stacks once.
The usual area highlight previews its footprint. A Lich engaged in melee or out of shots cannot fire a cloud.

exRebalance also gives Giants **2 shots**. They launch the Titan projectile using their own attack motion, with the usual
shooter melee penalty while ammunition remains. After using their ammunition they fight in melee. Iron and Steel Golems gain mind spell immunity;
all four elementals already have it. These changes are inherited by the other presets. Original rules retain native behavior.

### Trading for buildings, boats, upgrades and recruitment

Buildings that meet their construction requirements and can be afforded through exchanges have blue backgrounds behind their names in the construction list.
Their purchase dialog offers **Trade**. The reconciliation window reserves the resources you already have for the building;
only the remaining surplus is available to exchange. This interface is available with any ruleset.

Select a shortage in the top row, then use the resource arrows to add or remove whole exchange lots.
An incomplete wood or ore lot for a premium resource adds a separate completion requirement to the top row.
Such a lot is offered only if its extra payment can be funded for no more than a direct purchase at the same rates, including mixed-resource funding.
Wood or ore already available for the lot is excluded from that comparison. Equal-cost completions remain allowed, and the same limit applies to manual funding and Auto.
Gold purchases share a funding requirement that can be filled by selling resource fragments. Excess gold remains in your treasury.
The text below each resource shows the exchange, such as `15 -> 3`. Click a resource frame to reserve it. The X disables its arrows, releases its allocations and excludes it from **Auto**.

**Auto** replaces the allocations with an efficient feasible payment, comparing resource spending by its gold resale value at the current rates.
It runs automatically when the trade window opens. Among equally efficient payments, it favors balanced remaining stocks, comparing resources
in gold resale equivalents and drawing from larger piles first. **A** runs Auto again. **Clear**, to its right, removes all assignments;
**C** is its shortcut. Both actions preserve reserved resources and the selected troop count. Clear and manual lot edits turn off Auto.
It does not confirm the purchase. Review the assignments and press **Build** to apply the exchanges and construction together.
Cancelling either window leaves your treasury unchanged.

At a shipyard, **Trade** appears when there is a free launch site and the available exchanges can cover the boat's price.
The boat launches when the trade is confirmed.

When you cannot afford a troop upgrade, its resource dialog offers **Trade** if you have marketplace access.
This opens the same reconciliation window for the entire stack's upgrade cost. Review the assignments and press **Upgrade** to exchange and upgrade together.
Auto only assigns resources; cancelling leaves both the stack and treasury unchanged.

Recruitment offers **Trade** between **Okay** and **Cancel** when you have marketplace access.
The trade window opens at the largest number affordable using your current resources and exchange rates, capped by dwelling stock.
**M** selects that maximum, or selects one creature if you are already at the maximum. It also toggles the quantity in standard recruitment and troop splitting.
Auto recalculates payment as the count changes. In manual mode, decreasing the count removes excess lots starting with the most recently assigned and releases dependent completion payments.
Press **Recruit** to confirm. Cancelling spends nothing, and a full army or stale quote cannot consume resources or dwelling stock.

All marketplaces use your best available rate: your city marketplace count, or three marketplaces while an owned hero stands on a Trading Post, whichever is greater.
The Trading Post screen itself also uses the better of its rate and your city rate. Rates remain capped at nine marketplaces.

### Adventure movement

Movement percentages scale the daily movement allowance on land and at sea for every player.
`movement.percent` sets the general allowance. Entries under `movement.by_map_size` override it for the indicated map sizes.
For example, exCasters and exUnlimited use 100% on Small and Medium maps, 125% on Large maps, and 150% on XL maps.

`movement.by_army_speed` sets base land movement points by the army's slowest stack. Logistics and other land movement bonuses apply
to the resulting allowance before the map-size multiplier.

| Slowest stack | Original | exRebalance and descendants |
| --- | ---: | ---: |
| Crawling or Very Slow | 1,000 | 1,200 |
| Slow | 1,100 | 1,200 |
| Average | 1,200 | 1,200 |
| Fast | 1,300 | 1,300 |
| Very Fast | 1,400 | 1,400 |
| Ultra Fast, Blazing or Instant | 1,500 | 1,500 |

Custom rules can set any tier with `crawling`, `very_slow`, `slow`, `average`, `fast`, `very_fast`, `ultra_fast`, `blazing` or `instant`.
Crawling defaults to the configured Very Slow allowance. Blazing and Instant default to the configured Ultra Fast allowance.
Base movement at sea is 1,500 points regardless of the army.

```yaml
movement:
  percent: 100
  by_map_size:
    large: 125
    xl: 150
  by_army_speed:
    very_slow: 1200
    slow: 1200
```

### Terrain-dependent skills and artifacts

exRebalance and its descendants enable `adventure_map.adapt_to_terrain`. When a scenario has no boat, hero afloat, or usable shipyard, its
random pools omit Navigation, the Sailor's Astrolabe and Masthead. Sorceresses replace starting Navigation with Basic Archery, and Winged Sandals
combine from Nomad Boots, Traveler's Boots of Mobility and True Compass.

When no off-road terrain imposes a movement penalty, random skill offers omit Pathfinding. Barbarians replace starting Pathfinding with Basic
Logistics, and Battle Mages replace it with Basic Healing. Explicitly placed artifacts and skills are still available.

### Unit overrides

`units` maps a unit identifier to any of these fields:

| Field | Values |
| --- | --- |
| `attack`, `defense` | 0–255 |
| `damage_min`, `damage_max` | 1–65535; resulting minimum must not exceed maximum |
| `hit_points` | 1–65535 |
| `speed` | 1–9: crawling, very slow, slow, average, fast, very fast, ultra fast, blazing, instant |
| `shots` | 0–255; ranged units must keep at least one shot, melee units must stay at zero except Giants, which support a ranged attack |
| `growth` | 0–255 |
| `ai_defense_only_recruitment` | Boolean; reserve castle stock for upgraded recruitment unless immediate defense requires it |
| `cost` | Resource mapping described below |

Stats and costs affect every instance of that unit, including neutral armies, recruitment, battle calculations and information dialogs.
The engine recalculates derived unit strength so AI estimates reflect the new stats.
Each upgraded unit has its own entry; overrides do not propagate to other units in its upgrade chain.
In exRebalance and its importing presets, Paladins deal a fixed 30 damage and Crusaders a fixed 35, with one strike each.
Bless, Mass Bless, Curse and Mass Curse have no effect on these fixed-damage units.
If overrides make an upgrade cheaper than its base unit, upgrade costs are clamped to zero per resource; upgrading never refunds resources.

exRebalance enables `economy.upgrade_cost_difference_only: true`, inherited by exCasters and exUnlimited:

```yaml
economy:
  upgrade_cost_difference_only: true
```

With this rule, each creature's upgrade costs the upgraded creature's recruitment price minus the base creature's recruitment price,
using the active ruleset's costs for every resource. Buying a base creature and then upgrading it costs the same as buying the upgraded form when costs increase.
Upgrading Cavalry to Champion costs 350 gold per creature. Upgrading Paladin to Crusader costs 900 gold and 1 crystal per creature.
The rule defaults to `false`, preserving the original formula of twice the difference. Negative differences remain zero under either formula.

The **Gilded Statue** is enabled by `economy.gilded_statue: true` in exRebalance and its descendants. It appears in the Statue slot after building the ordinary Statue.
It costs **2,000 gold and 5 ore** and raises Statue income from 250 to 1,000 gold per day. It requires the Thieves' Guild, Well, tier 1 growth structure,
Mage Guild I, unique city structure, and Marketplace. A Tavern is also required in every faction except Necromancer. The town scene shows the statue in gold after the purchase.

### AI recruitment reserves

With exRebalance and its imports, the AI recruits **Giants, Paladins, Ogres and Zombies** normally, using the cheaper upgrade formula to improve them later.
Under original rules, the AI leaves those units unhired, allowing their dwelling stocks to accumulate for upgraded recruitment.
Titans, Crusaders, Ogre Lords and Mutant Zombies are recruited normally. Already-owned troops can still be upgraded and used normally.

An exception applies when a known enemy hero can reach the castle on its next turn and its army is stronger than the castle's current combined defenders.
The AI upgrades existing troops and recruits other available units first. It only permits the deferred purchases if that defense shortfall remains.
The same purchasing policy applies when a hero visits a castle, when a new hero is recruited, and during the castle's defensive turn.
Routine recruitment and castle-visit value estimates exclude deferred purchases, while still valuing troops already in the garrison.

This is an engine AI preference and takes effect in existing saved games as well. Human recruitment is unrestricted.
The per-unit `ai_defense_only_recruitment` boolean overrides the preference for any creature:

```yaml
units:
  giant:
    ai_defense_only_recruitment: false
  peasant:
    ai_defense_only_recruitment: true
```

The four units above default to `true`; all other units default to `false`. exRebalance explicitly overrides the four preferences to `false`, inherited by exCasters and exUnlimited.
Upgrade pricing and recruitment preferences are separate settings, so custom rulesets can tune either independently.

### Building prerequisites

`buildings.<faction>.<building>.requires` is a list of building identifiers. It replaces that building's prerequisite list;
`[]` removes those prerequisites. Omission preserves the original requirements. Construction bans and the engine's other
construction restrictions still apply. Global (`all`) entries apply before faction entries. Self-references and dependency cycles are rejected.
Construction checks, AI construction and the building information dialog use the same effective requirements.

```yaml
buildings:
  knight:
    dwelling_upgrade2:
      requires: [dwelling_monster2, dwelling_monster3]
```

### Starting and wandering army counts

`units.<unit>.starting_army` and `units.<unit>.wandering_army` each accept a mapping with `min` and `max` (1–65535, inclusive).
Both endpoints are required, and `min` must not exceed `max`. Omission preserves the original range.

Starting-army ranges control the generated stacks in a hero's default recruitment army. Wandering-army ranges control generated
neutral monster stacks whose numbers were not fixed by the map author. These counts are independent of `growth`.
Town and neutral dwelling populations, weekly wandering-stack growth rates, explicit map/event armies, already existing stacks,
and the one-creature army used after retreat remain unchanged.

exRebalance matches Peasants to Goblins: **15–25** in generated hero armies and **25–50** in generated wandering stacks.
Peasant town growth remains **10**. Existing saves retain their embedded rules; start a new scenario to use the new abundance ranges.

```yaml
units:
  peasant:
    starting_army:
      min: 15
      max: 25
    wandering_army:
      min: 25
      max: 50
```

### Ultimate artifact capture

In exRebalance and its descendants, a victorious hero can capture ultimate artifacts from a defeated hero as normal loot, subject to available inventory slots.
Original rules make ultimate artifacts vanish when the victor reaches for them. A hero who retreats or surrenders keeps their artifacts under either rule.

```yaml
artifacts:
  ultimate_vanish_on_defeat: false
```

### Combination artifacts

Eight additional recipes are **enabled in exUnlimited** and disabled in exRebalance and exCasters. Original rules also leave them disabled. A custom ruleset can enable them explicitly with:

```yaml
artifacts:
  extended_combinations: true
```

They assemble automatically when a hero collects or trades for all pieces, using the existing Anduran assembly behavior. Disabling automatic combinations does not disable a manually placed completed artifact: Black Cowl, for example, remains usable on an exRebalance map without enabling combinations.
Each completed set occupies one artifact slot and can be traded or captured. Combat and travel sets preserve their constituents' effects with the exceptions below. Solmyr's Lamp replaces component damage boosts with a single bonus and removes the Hearts' damage penalties;
the two income sets replace the components' income with the total daily yields below.
In-game descriptions state the combined effects and totals directly; the component recipes are listed below.
They are assembled artifacts like Battle Garb of Anduran: they do not spawn as random treasure or as the buried obelisk ultimate artifact.
Omitting the setting or using `false` leaves original recipes unchanged. Existing saves retain their embedded rules.

| Artifact | Components | Additional effect |
| --- | --- | --- |
| Black Cowl | Evil Eye, Arm of the Martyr, Spade of Necromancy | Expert Necromancy while carried, plus the existing +1 bonus (+10 percentage points). All allied creatures count as undead, and Necromancy raises Ghosts instead of Skeletons. |
| Panoply of the Dragon Slayer | Spiked Helm, Spiked Shield, Dragon Sword of Dominion, Divine Breastplate | Dragon Slayer on all allied units for rounds 1–10. The hero's level 4 and 5 spells bypass enemy dragons' general magic resistance. |
| Solmyr's Lamp | Elemental Ring, Book of Elements, Lightning Rod, Evercold Icicle, Everhot Lava Rock, Heart of Fire, Heart of Ice | Doubles elemental spell damage (including Meteor Shower); halves fire/cold damage taken without Heart penalties. Grants the unique Summon Genie spell; retains doubled ordinary summoning and halved summoning costs. |
| Sphere of Suppression | Sphere of Negation, Fire Cloak, Ice Cloak, Pendant of Life, Pendant of Death | Replaces global negation with a block on the opposing hero's combat spells; retains cloak and pendant protections. |
| Winged Sandals | Nomad Boots, Traveler's Boots of Mobility, True Compass, Sailor's Astrolabe | Expert Logistics, Pathfinding and Navigation; slowest army unit counts as at least Very Fast (6) for adventure movement. |
| Siege Master's Arsenal | Defender Helm, Armored Gauntlets, Stealth Shield, Thunder Mace, Giant Flail, Power Axe, Ballista, Ammo Cart, Golden Bow | +7 Attack and +7 Defense total (components +4 each, assembly +3 each); unlimited ammunition, no obstacle shooting penalties, and an extra catapult shot per round. Expert Ballistics and Archery; ignores moat movement stops and Defense penalties. Stone Skin and Shield on all allied units for rounds 1–10. |
| Golden Down | Endless Sack of Gold, Endless Bag of Gold, Endless Purse of Gold | 3,000 gold per day in total; uses the supplied golden-feather artwork. Golden Goose is not a component. |
| Cornucopia | Endless Pouch of Sulfur, Endless Vial of Mercury, Endless Pouch of Gems, Endless Cord of Wood, Endless Cart of Ore, Endless Pouch of Crystal | Two each of wood, ore, mercury, sulfur, crystal and gems per day. |

Artifact skills use no learned skill slots and disappear when the artifact leaves the hero. Sandals do not change combat speed.
The Black Cowl changes morale eligibility, living/undead spell targeting and undead-specific damage, while retaining creature stats and abilities.
It grants Expert Necromancy without using a skill slot, retaining the +1 artifact bonus: 40% raising before shrine bonuses.
Removing the Cowl restores the hero's learned skill level. Ghost raising requires army room (or an existing Ghost stack). Ordinary Ghost battle growth remains governed by the Ghost rule.

The Lamp grants **Summon Genie** (`summongenie`), a level 5 spell costing **30 MP**, reduced to **15 MP** by the Lamp. The bundled rulesets give it no random sources.
It calls exactly one **Solmyr**, once per side per battle, independently of the ordinary summoned-creature type limit. He has 15 Attack/Defense,
300 HP, Very Fast speed, flight, elemental damage immunity, and Unstoppable. His normal Genie melee damage is 20–30 with a 20% halving chance.
Solmyr snapshots `20 + max(10, floor(hero Spell Power / 2))` power. His primary action casts the displayed spell. The alternate-action key
(Shift by default) selects melee. His first two casts are Lightning Bolt at Chain Lightning's damage per Power. His Lamp doubles the damage of all three spells.
His third cast is Chain Lightning that hits up to four enemies, never allies, at full damage on every jump. He then vanishes. He can cast
at most once per round; melee, movement and skipped turns do not advance the three-cast sequence. His next spell and power are visible in his
unit information, and his next spell is also shown in the combat status bar. Death leaves no corpse and never permits another summon.

Ordinary **Summon Genies** (`summongenies`) is a separate level 5 spell. The three ex presets generate it only in Pyramids. Explicit map assignments can provide it in any ruleset, and Divination can copy it from an enemy spellbook.
It costs 30 mana and summons one Genie per Spell Power before artifact bonuses. The Lamp does not grant it or Chain Lightning.
Its inherited Book of Elements still doubles ordinary summoned numbers, and its Elemental Ring still halves summoning costs.
The Lamp removes the Hearts' additional fire/cold damage vulnerabilities while keeping their 50% protections.
Its damage bonus multiplies fire, cold, lightning, Meteor Shower, Elemental Storm and Armageddon damage by 2. It replaces the components' three 50% offensive bonuses rather than multiplying with them.
Original unassembled Hearts and damage-boosting artifacts keep their native effects.

Opening buffs can be dispelled and expire at round 11. Creatures summoned during rounds 1–10 receive the remaining duration.
Panoply does not bypass Anti-Magic, spell-specific immunity, or undead restrictions. Suppression affects hero casting, not creature on-hit effects;
two opposing Suppression spheres block both heroes. Armageddon's Blade protects its bearer from both suppression and ordinary Sphere of Negation.
New map objects are appended after existing artifact/random-object entries, preserving old FH2M indices. Map authors can place the combinations explicitly;
they remain excluded from ordinary random treasure and the buried ultimate-artifact pool.

### Ultimate swords

exUnlimited adds Armageddon's Blade and the Sword of Frost to the buried ultimate-artifact pool:

```yaml
artifacts:
  ultimate_swords: true
```

The setting defaults to `false` in other rulesets. Neither sword enters ordinary random artifact pools or has a combination recipe.
Armageddon's Blade grants +4 Attack and Defense and +16 Spell Power and Knowledge.
The Sword of Frost grants +16 Attack and Defense and +4 Spell Power and Knowledge.
Their supplied portraits and map sprites are embedded alongside the combination artwork.

Armageddon's Blade grants Armageddon without requiring Wisdom, protects its hero's army from Armageddon, and allows its hero to cast through spell negation or suppression.
Armageddon costs half its normal mana and uses twice the hero's Spell Power unless the opposing hero carries the Sword of Frost.
An opposing Sword of Frost restores normal power and cost. Casting the granted spell requires a spellbook. Fixed artifact grants bypass random source restrictions.

The Sword of Frost freezes every opposing stack at battle start unless the opposing hero carries Armageddon's Blade.
It bypasses all spell and elemental immunities. The initial disable lasts 10 turns or until the stack takes damage.
For the rest of the battle, affected creatures retain the blue petrification tint, have 0 Defense, remain slowed, cannot retaliate, and cannot heal, regenerate or revive.
This includes Phoenix Returning and post-battle recovery. Cure may remove ordinary debuffs but cannot heal frostbitten creatures; Dispel, Anti-Magic and Haste do not remove the artifact's penalties.
The opening animation uses the full-screen Holy Shout effect with Mass Slow's sound. The effect costs no mana and cannot be extended by duration artifacts.
Either sword multiplies its hero's perceived army strength by 50 for strategic comparisons, battle AI decisions and neutral fear, without changing actual combat stats.
Holding both still gives a single 50× multiplier. Each sword also has exceptionally high AI artifact value.
When neutral creatures flee from a sword bearer, the pursuit dialog names that sword; carrying both chooses one of the two messages randomly.

### Stone Liths

```yaml
adventure_map:
  stone_liths:
    deterministic_loop: true
```

Enabled in exRebalance and inherited by exCasters and exUnlimited. Matching liths form a directed loop in ascending map tile order,
wrapping from the last lith to the first. Different lith appearances and land/water networks remain separate.
An occupied exit is skipped in loop order until a free exit is found. If every other exit is occupied, the hero stays at the entrance.
Human travel and AI pathfinding use the same destination. Omitting the rule or setting it to `false` preserves original random routing.

### Petrify

exCasters enables Petrify in its spell pool, making Medusa's effect available as a **level 4, 12 MP** hero spell.
It uses the supplied petrified-face icon and the existing petrification animation. It is an earth spell rather than a mind spell, so it affects undead,
Giants and Titans; Earth Elementals are immune. Ordinary dragon magic immunity and Anti-Magic still apply.
The victim cannot act or retaliate, takes half damage from a direct attack, and is released when attacked, as with Medusa's ability.

Hero-cast Petrify lasts **3 rounds**, regardless of Spell Power. Enchanted Hourglass adds **2** rounds and Wizard Hat adds **10**;
the bonuses stack. Creature on-hit Petrify retains its configured creature spell power. Explicit map assignments can grant the hero spell in any ruleset.

### Dragon Cities

```yaml
adventure_map:
  dragon_city:
    black_dragons: true
```

This rule, enabled in exRebalance, changes Dragon Cities to recruit Black Dragons at their current recruitment cost.
The original guardian army and capture battle remain unchanged. The first successful capture makes exactly **one** Black Dragon
available, regardless of how late the city is captured. Captured cities then add **one** Black Dragon each week; unrecruited stock accumulates.

Once captured, any visiting hero automatically upgrades every Red Dragon stack to Black Dragons for free, including immediately
after winning the capture battle. Upgrades preserve creature counts, require no free army slot, and consume none of the city's
recruitment stock. They work even when no dragons are available to recruit and when Black Tower construction is banned.
Green Dragons are not upgraded. Human and AI heroes receive the same benefits; an unlocked city remains accessible to every player.

Omitting this rule or setting `black_dragons: false` preserves the original two Red Dragons after capture, one per week, and no upgrades.
Saves retain their rules, capture state and recruitment stock.

### Frost Wyrms and the ultimate swords

Frost Wyrms are enabled only by the exUnlimited preset (`units.frost_wyrm.enabled: true`); they are disabled in Original, exRebalance and exCasters.
Their availability controls wandering pools, random-map selections, creature selectors and the Sword of Frost's raising effect.
Frost Wyrms are neutral undead dragons using dark blue Bone Dragon artwork. Their baseline is 20 Attack, 20 Defense, 70–80 damage,
1,000 HP and Average speed. They fly, have a 30% on-hit Freeze chance, are immune to Freeze, and take double Armageddon damage.
Freeze uses the Sword of Frost's 10-turn disable and battle-long penalties. Later successful Freeze hits reapply the full disable, including after damage or expiry;
the permanent penalties do not stack. Wandering groups start with 1–2 Wyrms and grow by 1% per week on average,
with fractional growth resolved probabilistically. They have no dwelling or weekly dwelling growth. Their stable rules identifier is `frost_wyrm`.

After a won battle, Armageddon's Blade can raise Phoenixes and the Sword of Frost can raise Frost Wyrms from 100% of the HP of creatures lost on both sides.
Only whole creatures are raised, using their current ruleset HP. Losses count original army members remaining dead after resurrection and Returning settlement;
summoned creatures and mirror images are excluded. A sword reward replaces normal necromancy when it succeeds.
If no whole creature can be made or there is no room, ordinary necromancy runs instead, including the Black Cowl's Ghost conversion.
With both swords, one eligible reward is picked randomly; if only one reward can fit, it is selected. No HP carries between battles.
Wandering Phoenixes and Frost Wyrms offer to join their matching sword bearer for free if the army can accept them.

### Creature traits

These optional fields also belong under `units.<unit>`:

| Field | Meaning |
| --- | --- |
| `enabled` | Availability in random pools, creature selectors and sword raising; defaults to `false` for Frost Wyrms and `true` for original creatures |
| `magic_resistance` | 0–100 percent; replaces generic resistance |
| `spell_immunities` | Mapping of spell identifiers to 0–100 percent; updates named entries, preserving other immunities; zero removes an explicit entry |
| `abilities` | Mapping of animation-independent ability identifiers to `true`/`false`; adds or removes traits on any creature |
| `on_hit_spells` | Mapping of combat spell identifiers to `{ chance: 0–100, power: 1–255 }` settings; defaults are 20% and 3 Power. Replaces all native on-hit spells |
| `halving_chance` | 0–100 percent; adds/removes the Genie's original halving attack on any creature |
| `morale_penalty` | 0–3 morale reduction for living enemy troops while the stack survives; largest penalty applies |
| `returning` | 0–100 percent of starting stack HP; one death-triggered return or unused post-battle recovery; zero disables it |
| `freeze_chance` | 0–100 percent; applies the Sword of Frost's freeze on hit; zero disables it; available on any creature |
| `doom_chance` | 0–100 percent. Applies Doomed on hit without the spell's direct damage. Zero disables it. |
| `wandering_growth_percent` | 0–100 percent per week for wandering stacks; fractional growth is probabilistic; omission preserves native growth (1% for Frost Wyrms, one seventh for others) |
| `on_hit_spell_bypass_magic_resistance` | `true` lets the unit's built-in on-hit spell bypass generic creature magic resistance, including dragon spell immunity; defaults to `false` |
| `wasting` | Mapping containing `chance` (0–100), `attack_reduction` and `defense_reduction` (1–255); chance zero disables it |
| `evil_eye` | Any creature: mapping containing `chance` (0–100) and `creatures_per_kill` (1–65535); chance zero disables it |
| `adventure_skill_bonus` | Mapping of `pathfinding` and/or `scouting` to 0–3 effective levels; zero disables that bonus |
| `opening_buff` | Named timed buffs at battle start, targeting self or listed allied creature types; see Opening unit buffs; `false` disables an imported ability |
| `battle_spell_cost_reduction` | Flat MP discount on combat spells. The strongest discount among stacks entering battle applies for the whole fight, even if those stacks die. Zero disables it. |
| `retain_battle_growth` | With `soul_eater`, `false` caps the army's final total of that creature at its starting total; `true` preserves permanent growth |

Safe ability identifiers are `undead`, `elemental`, `dragon`, `regeneration`, `double_melee_attack`, `double_shooting`,
`double_damage_to_undead`, `double_damage_to_dragons`, `unlimited_retaliation`, `no_melee_penalty`, `no_enemy_retaliation`,
`hp_drain`, `soul_eater`, `construct`, `unstoppable`, `mind_spell_immunity`, `elemental_spell_immunity`, `fire_spell_immunity`, `cold_spell_immunity`,
`freeze_immunity`, and `earth_creature`, `air_creature`, `fire_creature`, `water_creature`. Double shooting requires a native ranged unit.
Ranged/melee role, flight, footprint and attack-area animations (including two-hex attacks) remain native.

`construct` grants mind-spell immunity and prevents both positive and negative morale, without the army's undead presence penalty.
Constructs are non-undead and can be revived with Resurrection and Resurrection True. exRebalance assigns Construct to Giants, Titans,
Iron and Steel Golems, and Gargoyles. Elementals have mind-spell immunity and lack morale through their Elemental trait.
Recruited Elementals leave resurrectable corpses. Summoned creatures remain temporary.
The compact unit description is "Construct". Disjunction does not remove this category or its protections.

`unstoppable` protects against disabling spells of level 2 or lower: Slow and Blind. Mass Slow, Paralysis, Petrify, Berserk, and Hypnotize
are higher-level spells and remain valid, subject to other protections. Curse is not a disabling spell. Crusaders and Cyclopes receive
Unstoppable instead of their individual Blind/Slow immunities. The compact description is "Unstoppable". Disjunction does not remove it.
Both traits are modular booleans under `units.<creature>.abilities` and default to false under Original rules.

Multiple on-hit spells may be assigned to any creature. They share one probability roll with Evil Eye, and each has its own Power.
Selecting an inapplicable spell does not reroll another effect. Self Bloodlust still applies before attack damage; other spells apply afterward.
The creature card groups exclusive effects with their combined chance, for example "On hit (40%): Paralysis, Petrify, or Evil Eye."


On-hit spells run after damage without consuming mana or the hero's spellcasting turn, except self Bloodlust, which is
rolled and applied before attack damage so it boosts the triggering strike. They can trigger on retaliation. A repeated
self Bloodlust proc refreshes its three-round duration without replaying the animation, sound, or spell-cast message.
Single-target hostile spells choose one eligible surviving struck stack; friendly spells target the caster.
Mass, area and global spells use their normal scope, including friendly fire for Death Ripple and similar damage spells.
Teleport returns the caster toward its own side; Mirror Image duplicates it; summoning uses its configured power.
Earthquake requires a siege. Spells without a legal target or space do nothing. Adventure-map spells cannot be used as battle procs.
Full immunities, spell-specific protections and normal spell targeting rules remain in effect.

```yaml
units:
  peasant:
    evil_eye:
      chance: 100
      creatures_per_kill: 5
  goblin:
    on_hit_spells:
      death_ripple:
        chance: 100
        power: 3
```

Evil Eye and all configured on-hit spells use one mutually exclusive roll; their chances must total at most 100.
The exRebalance Cyclops has a **10%** chance of Evil Eye, **15%** paralysis, **15%** petrification, and **60%** no effect. Evil Eye kills
`ceil(attacking stack size / creatures_per_kill)` creatures in one randomly chosen surviving stack struck by the attack,
after normal damage and before retaliation, capped at the target's surviving count. With the preset's divisor of five,
1–5 Cyclopes kill one creature, 6–10 kill two, and so on.
Retaliation can also trigger it, using the surviving Cyclops count. The effect kills creatures regardless of spell or mind immunity,
Anti-Magic, or undead/elemental status; it is not a spell. It uses Holy Word/Shout's unit impact animation without the battlefield flash.

```yaml
units:
  cyclops:
    on_hit_spells:
      paralyze:
        chance: 15
      petrify:
        chance: 15
    evil_eye:
      chance: 10
      creatures_per_kill: 5
```

`on_hit_spell_bypass_magic_resistance` applies to that creature's on-hit spells, including retaliation. Anti-Magic, immunity artifacts,
explicit spell immunities, Unstoppable, and inherent mind immunity still apply. exRebalance enables this flag for both Cyclops spells,
allowing them to affect dragons. Constructs can be petrified and resist paralysis. Earth Elementals are immune to Petrify.

Wasting uses the Disrupting Ray animation. Each strike, including retaliation, rolls once after damage and before the next retaliation.
It affects one surviving eligible target, reducing both effective skills for the rest of battle. Reductions stack, have a floor of 1,
and survive Cure and Dispel. Full spell immunity and Anti-Magic block it; partial resistance does not add another roll. Undead are eligible.
Its reductions reset with the battle and never alter the underlying creature or hero stats.

Army skill bonuses require at least one creature in a valid stack. Take the largest bonus for each skill across the army;
counts and split stacks do not compound it. Add it to the learned level and cap at Expert. Learned skills, skill slots and level-up choices
remain independent. Scouting reveals the expanded area immediately on joining; removing the creatures reduces future range without hiding explored terrain.
Pathfinding applies to actual movement and human/AI route costs, including a route already selected.

The Ghost cap is calculated across the entire original army, including neutral armies, after combat. Temporary growth can replace losses
in other Ghost stacks, but cannot increase the army's final total. Counts below the starting total remain losses.
Necromancy raises Skeletons normally, or Ghosts while the hero carries the optional Black Cowl.

### Divination

exCasters and exUnlimited replace Eagle Eye in random skill offers with **Divination**.
Each class transfers its Eagle Eye weight to Divination. exRebalance retains original post-battle Eagle Eye.

```yaml
skills:
  eagle_eye:
    enabled: false
  divination:
    enabled: true
```

| Skill | Guaranteed picks before battle | Adventure spell costs |
| --- | --- | --- |
| Basic | One spell, level 3 or lower | Unchanged |
| Advanced | Two spells, capped at levels 3 and 4 respectively | Half |
| Expert | Three spells, capped at levels 3, 4 and 5 respectively | Half |

Each pick favors the highest available level within its cap, choosing randomly among ties.
If no eligible spell fits a cap, that pick is skipped. Spells cannot be learned twice, and picks never exceed their caps.
Wisdom also limits learning: no Wisdom permits levels 1–2, Basic permits level 3, Advanced level 4, and Expert level 5.

Any unknown combat spell permanently written in the opponent's book qualifies, including Pyramid-only and
explicitly assigned spells with no random generation sources. Artifact/scroll-only grants and the unique Solmyr
**Summon Genie** cannot be copied. Both heroes need a spellbook. The opponent retains its spells; learned spells
are permanent and available immediately, including if the learner later retreats.

At Advanced and Expert, the discount applies to View Mines, View Resources, View Artifacts, View Towns,
View Heroes, View All, Visions, Identify Hero, Scry and Clairvoyance. Costs round down, with a minimum of 1 MP.
Thus Scry costs 1 MP and Clairvoyance costs 3 MP in the ex rulesets. Expert Divination also gives Scry the full View All effect.

Successful learning shows a Divination dialog once: before the quick-combat result pane or at the start of a displayed battle.
Manual replay restores the original books and repeats the same seeded picks without another dialog.
Grouped elemental spells consume one pick and teach their full group; adventure spells such as Set Guardian are excluded.

### Opening unit buffs

In all three ex presets, Cavalry and Champions have **Charge**. Each stack starts round one with Haste, Bloodlust, and Stoneskin when its commanding hero initiates battle.
Charge requires an attacking hero.
The effects apply before first-round initiative, last exactly one round, consume no mana or actions, and can be dispelled. Hero Power and duration artifacts do not extend them.
Multiple sources do not stack or shorten existing longer buffs. All affected stacks receive the good-morale animation together, with its sound; this does not grant extra morale actions.

`opening_buff` can be assigned to any creature, with any eligible timed allied buff spells and a configurable allied target list:

```yaml
units:
  champion:
    opening_buff:
      name: Charge
      morale_animation: true
      spells: [haste, bloodlust, stoneskin]
      targets: self # A custom ability can list allied creature types instead.
      duration: 1
      attacking_hero_only: true
```

`duration` accepts 1–255 rounds; `attacking_hero_only: false` allows either army to trigger it without a hero.
These innate buffs work independently of hero spell bans, magic suppression, and spellbooks. Use `opening_buff: false` to disable an imported opening ability.
Supported spells are Bless, Bloodlust, Haste, Shield, Stoneskin, Steelskin, Dragon Slayer, Anti-Magic, and the four elemental resistances.
Opening spells display their spell animation over all affected stacks together. `morale_animation: true` substitutes the
good-morale animation and sound, as used by Charge. Artifact spells from
the Panoply and Arsenal also animate automatically at battle start, once per spell over all recipients, without mana or duration changes.
Mass Bloodlust uses the same simultaneous red tint on every target.

### Allied unit spellcasting

`spellcasting` grants an active ability to any creature. On the stack's turn, click an allied stack (or the caster itself)
to cast; the cursor shows the spell and the status bar shows remaining casts. Right-click still opens creature information.
Casting consumes the creature's action. These innate casts work without a hero, cost no hero mana or casting turn, and bypass spheres that suppress hero casting.
Active casts use the creature's attack animation, except for Protect.

```yaml
units:
  veteran_pikeman:
    spellcasting:
      spell: protect
  water_element:
    spellcasting:
      spell: cure
      casts: 3
      creatures_per_power: 5
      max_power: 10
  minotaur:
    minimum_morale: 1
  halfling:
    minimum_luck: 1
```

| Field | Default | Meaning |
| --- | --- | --- |
| `spell` | required | A supported allied spell, or `protect` |
| `casts` | `1` | Uses per stack per battle; `0` means unlimited |
| `duration` | `3` | Buff duration in rounds, independent of spell power (1–255) |
| `power` | `1` | Fixed spell power for healing/resurrection (1–255) |
| `creatures_per_power` | omitted | If present, power is current stack count divided by this number, rounded down, with minimum 1 |
| `max_power` | `10` | Upper limit for stack-scaled power (1–255) |
| `self_only` | `false` | Allow only the caster as target |

Supported spells are `bless`, `bloodlust`, `cure`, `haste`, `shield`, `stoneskin`, `steelskin`, `dragonslayer`, `antimagic`,
`dispel`, `animate_dead`, `resurrect`, and `resurrect_true`. Dispel uses normal Dispel semantics, clearing both beneficial
and harmful magic, but can only target allies. Spell immunities and Anti-Magic still apply. Resurrection can target an
allied corpse only when its cells are unoccupied. Ordinary allied casts have battlefield-wide reach.

Protect uses a shield cursor. Moving the cursor around the ally chooses a reachable adjacent hex using the same directional
positioning as a melee attack; the highlight previews the exact destination. The caster walks to that hex, then applies Shield and
Stoneskin to both stacks. Selecting itself applies both without moving. An unreachable ally cannot be selected.
Protect causes no attack, retaliation, spell animation, or on-hit effects. A buff with at least the configured duration remaining cannot be recast.

exCasters and exUnlimited grant these active abilities:

| Creature | Spell | Casts per battle |
| --- | --- | --- |
| Veteran Pikeman | Protect | 1 |
| Iron / Steel Golem | Stoneskin / Steelskin | 3 |
| Archmage | Dispel | 3 |
| Air Elemental | Haste | 1 |
| Fire Elemental | Bloodlust | 3 |
| Water Elemental | Cure | 3 |
| Cyclops / Unicorn | Anti-Magic, self only | 1 |
| Power Lich | Animate Dead | 1 |
| Greater Druid | Bless | 3 |

All buffs last three rounds. Water Elemental Cure and Power Lich Animate Dead use 1 power per 5 surviving casters,
minimum 1, maximum 10. Casts reset each battle. AI armies can use these abilities as an alternative to attacking.
AI casters compare the creature strength restored with the strength an available attack would remove, including damage limits
and Lich-cloud collateral damage. Resurrection is discounted when the recipient has already acted, needs more turns to reach
an enemy, or is disabled; a threatened front line retains priority. Permanent recovery still has some value for later rounds.
AI casters save their uses while the same buff is already active, and will not replace Steelskin with Stoneskin.
Deliberate buffs wait when available allied attacks look likely to finish the battle this round. Attack/defense buffs are valued
by their expected damage gained or prevented over up to three rounds, including the attack-versus-defense caps and overkill.
A Bloodlust bonus that cannot increase damage therefore has no value.

- Bloodlust and Stoneskin/Steelskin require a recipient in attack range; shooters and airborne fliers can qualify at range.
- Bless gets a preparation preference for an unblocked ranged caster and an allied shooter (including itself) before melee
  becomes imminent. It still requires positive damage gain and a continuing battle, and does not displace available kill shots,
  refresh an active buff, or receive this preference for durations shorter than three rounds.
- Haste targets another allied stack and must improve movement, initiative, or remove Slow.
- Cure heals only critical wounds (at most 25% of the surviving stack's full HP, or within an enemy's estimated lethal damage)
  or clears harmful magic. Among worthwhile casts it favors the highest-level harmful effect, then the value restored.
  Cure and Dispel can free an originally allied hypnotized stack.
- Anti-Magic requires an opposing hero with spell points, a hero observed casting damaging or hostile magic, or a harmful
  effect to clear. The history belongs to the actual casting side and lasts for the battle; creature procs do not count.
- Protect buffs an ally along the normal advance or an archer being covered, after engagement becomes possible and only
  when added defense can help. It sacrifices at most one hex of movement, preserves planned attacks, and does not self-cast.

Ogre Lords have **30% on-hit Bloodlust**, rather than an active spellcasting action. The effect applies to the attacker
before a strike's damage is calculated, lasts three rounds, and can trigger on retaliation. The first application plays its
animation; a repeated application only refreshes the duration. It uses the same modular `on_hit_spells` configuration
available to other creatures and does not consume a separate action.

`minimum_morale` and `minimum_luck` set configurable floors (0–3, zero removes the ability). Minotaurs and Minotaur Kings
have at least +1 morale in exRebalance, even against morale penalties; Halflings have at least +1 luck.
Undead, Constructs and Elementals are ineligible for morale. Higher morale and luck bonuses still apply to eligible creatures.

### Returning and regeneration

The exRebalance Phoenix has regeneration and **Returning 10%**:

```yaml
units:
  phoenix:
    abilities:
      regeneration: true
    returning: 10
```

Both abilities can be assigned to any creature. Returning uses the stack's full HP at the start of battle as its fixed budget.
After the first lethal strike or spell it revives with that percentage of HP, permanently as with Resurrection True.
A single Phoenix can return as one Phoenix with 12 HP out of 125; integer HP rounds down, with a minimum of one HP.
The return happens before a following double strike, and it cannot trigger again in the same battle. Mirrors do not inherit a free return.
Regeneration restores the top creature of a surviving stack at the start of each round, up to its Healing cap.
This applies to both innate regeneration and the **Regeneration** spell. The spell costs 15 MP at level 5,
affects one allied stack, and lasts for the caster's Spell Power in rounds. Dispel and Disjunction can remove it.
exCasters offers Regeneration in Mage Guilds and Pyramids.

If Returning never triggered and the stack survives, the same HP budget is added during battle settlement, healing wounds and
raising lost creatures up to its starting size. Partial creatures count: for example, nine Phoenixes that lost one with no other
wounds recover that Phoenix even though the recovery budget is only 0.9 Phoenix HP-equivalents. As with normal Resurrection True,
adventure armies retain creature counts and begin the next battle fully healed. Recovery neither repeats during settlement nor
stacks with an already-used combat return. Summoned creatures still disappear after battle; each new battle grants a fresh return.

### Doom

Doom is a level 4 death spell that costs 15 MP and deals 30 damage per Spell Power to one enemy stack. Undead are immune.
Doomed lasts for three rounds. At the start of each round, the top creature takes damage equal to 25% of its maximum HP,
rounded down with a minimum of 1 HP. A tick can kill the top creature. Excess damage stops there.
Doomed blocks healing, regeneration, and raising. Dispel and Anti-Magic remove it.
Bone Dragons have a 25% chance to apply Doomed on hit in exRebalance.

exCasters offers Doom in castle Mage Guilds and from placed scrolls with random contents. Necromancer Mage Guilds favor it at the same rate as Death Wave.

### Spell availability and overrides

Original rules draw only from the original spell and secondary skill catalogs for random generation.
Explicitly assigned extension spells and skills are available in Original rules. exRebalance and its
descendants define their own random sources for new spells and skills.

`spells.<spell>` is a list of permitted **random generation sources**:

```yaml
spells:
  fireball: [guild_castle, guild_adventure_map, pyramid, artifact]
  view_resources: []
  summon_genies:
    - pyramid
  implosion:
    - guild_castle
    - artifact
```

| Source | Controls |
| --- | --- |
| `guild_castle` | Random slots in town/castle Mage Guilds; the ordinary spell pool used by Eagle Eye |
| `guild_adventure_map` | Random spells in adventure-map shrines, including random choices from a map-defined pool |
| `pyramid` | Random Pyramid rewards |
| `artifact` | Random contents of a placed spell scroll, optionally restricted to a spell level |

Original spells with no entry allow all four sources. New spells with no entry allow none. `[]` permits no random sources.
Source lists replace inherited lists in full; they do not append. The source does not change a spell's level, so a first-circle shrine still offers only level 1 spells
and a Pyramid still offers level 5 spells. A hybrid group with at least one allowed source replaces its individual variants for generation.
If a group has no random sources, each variant follows its own source list or engine default. To exclude the entire group from generation in this case, clear the variant lists too.

Scroll artifacts remain excluded from the engine's random artifact pool. The `artifact` entry applies to scrolls that are already placed with random contents.
Fixed scrolls, artifact spell grants, and explicitly assigned shrine, guild, and Pyramid rewards bypass source restrictions. Heroes retain spells they already know.
If no spell is eligible for a placed random scroll, the reward is omitted. Random-any-level scrolls choose among levels with eligible spells.
The editor exposes the full catalog for placed scrolls, scroll rewards, hero spellbooks and Mage Guilds.

Mana, damage and other effects belong separately under `spell_overrides.<spell>`:

```yaml
spell_overrides:
  fireball:
    mana_cost: 12
    power_multiplier: 20
  dimension_door:
    max_casts_per_turn: 3
    max_casts_per_turn_by_map_size:
      large: 4
      xl: 5
```

| Field | Meaning |
| --- | --- |
| `mana_cost` | 1–255 spell points before class and artifact discounts |
| `power_multiplier` | 1–65535 damage/healing/resurrection/summoning points or Hypnotize HP per Spell Power; only supported for spells that scale with Power |
| `castle_defense_protection` | Shield/Mass Shield only: also halve damage from turrets and the central ballista |
| `max_casts_per_turn` | Default daily limit of 0–255 successful casts per hero. Only applies to Dimension Door. Omit for no hard cap. |
| `max_casts_per_turn_by_map_size` | Overrides the default daily limit for the listed map sizes (`small`, `medium`, `large`, `xl`). Only applies to Dimension Door. |


exRebalance replaces View Mines, View Resources, View Artifacts, Visions, Identify Hero, View Heroes, View Towns, and View All with **Scry** and **Clairvoyance**.
The eight replaced spells have empty random source lists; explicit assignments and existing knowledge still work. Scry is level 2, costs 3 MP, and uses the View All icon.
It displays locations of mines, resources, artifacts, heroes, and towns without uncovering unexplored terrain, resource types, or owners.
Explored areas retain their normal details. A Crystal Ball or Expert Divination gives Scry the full View All effect.
Clairvoyance is level 3, costs 6 MP, and uses the Identify Hero icon. It adds one sight range until the hero's next turn,
shows nearby neutral armies' exact counts and intentions, and identifies enemy heroes. These effects follow the hero as they move.
A Crystal Ball provides permanent Clairvoyance while carried; the sight bonus does not stack with the spell. Its existing nearby castle information remains available.

**Summon Elementals** is one level 5 Mage Guild spell teaching all four elemental summons. **Set Guardian** similarly occupies one level 4 slot
and teaches all four guardian spells. Each uses its Earth variant's icon in the guild. The spellbook contains the four individually castable variants,
with their existing costs and effects. While a group has random sources, its variants are omitted from the normal pools and individually assigned variants teach the group.
Divination treats Summon Elementals as one spell and teaches the full group for one pick. Set Guardian is an adventure spell.
Carrying a scroll for either group gives access to all four variants while the scroll is held. Original rules generate the individual spells and honor explicitly assigned group spells.

exCasters enables Resist Elements, Mass Resist Elements, Disjunction, Doom, Petrify, Implosion, Regeneration, Phantom Archer,
Phantom Archers, and Banish. exUnlimited inherits these sources.

**Resist Elements** is a level 2 group. Learning it teaches Resist Fire, Water, Air, and Earth; each costs **5 MP** and protects one allied stack
from **75%** of matching spell damage for Spell Power rounds. Fire covers Fireball/Fireblast, Water covers Cold Ray/Cold Ring,
Air covers Lightning Bolt/Chain Lightning, and Earth covers Meteor Shower/Implosion. **Armageddon and Elemental Storm are never reduced.**
Different protections can coexist; identical protection refreshes its duration without multiplying its strength. Normal duration artifacts apply.
Dispel/Mass Dispel remove protection, while Cure preserves it. Damage reductions multiply with creature and artifact defenses.
Each variant uses its supplied icon and a matching colored Anti-Magic animation with Shield's sound.
**Mass Resist Elements** is a level 3 group teaching four 12 MP variants. Each applies the same 75% protection to all allied stacks.
Divination treats each bundle as one learning opportunity.

**Phantom Archer** summons one stack for 10 MP at level 2. **Phantom Archers** summons up to three stacks for 20 MP at level 4.
Each stack starts with one Phantom Archer per Spell Power, with a cap of three active stacks per side. Summoning artifacts apply to both spells.
Phantom Archers are Very Fast Elementals with 0 Attack, 0 Defense, 1 HP, and eight arrows. A volley fires up to two Magic Arrows at one Spell Power
per surviving archer. An adjacent enemy blocks the volley. Phantoms have a 50% chance to dodge physical attacks, and a dodge prevents on-hit effects.
They vanish after their last shot and cannot retaliate, heal, be raised, or be copied by Mirror Image.

**Banish** is a level 4 spell costing 20 MP. It destroys a targeted combat summon, or suspends an enemy stack for three rounds.
Non-summoned Elementals lose whole creatures when they return, based on 100 damage per Spell Power. The losses are skipped if the battle ends
before the stack returns. Summoning artifacts modify the cost and losses. The spell plays the summoning sound, erasing combat summons
and fading other targets into a ghostly form. Suspended creatures cannot act and are immune to targeting and splash effects. Troops can pass through their hexes
during movement. Those hexes remain unavailable as destinations and block resurrection beneath the suspended unit.

**Implosion** is a level 5, single-target enemy damage spell costing 20 MP and dealing 75 damage per Spell Power, 50% more than Armageddon per target.
It is earth damage, receives Solmyr's Lamp's elemental bonus, and is reduced by Resist Earth. Undead are valid targets; native magic protections still apply.
Its animation is a brown, reversed Cold Ring closing on the target, followed by Death Ripple's unit impact, using Meteor Shower's sound.
Its supplied spellbook icon is embedded from `files/images/spells/book/implosion.png`.

**Disjunction** is a level 4, 15 MP spell enabled by exCasters and exUnlimited. It targets one allied or enemy stack with removable protections,
bypasses those protections, and removes general magic resistance (including 100% resistance) and spell damage reductions
from creatures and artifacts for the rest of battle. It also dispels Anti-Magic, Resist Elements, Stoneskin, Steelskin, Shield, and Regeneration, including buffs applied by mass spells.
These spells can be cast again and then dispelled by another Disjunction. Offensive buffs remain.
Innate and spell-specific immunities remain: undead protections, Construct mind immunity, Unstoppable, elemental immunities,
Freeze immunity, and artifact-granted spell immunities are preserved. Battlefield-wide spell suppression/negation and existing Frozen penalties remain.
Dispel, death, resurrection, and Mirror Image cannot restore stripped innate resistance or artifact damage reductions. Other stacks and their hero's artifacts are unchanged.
Disjunction cannot target a stack whose only protections are immunities it preserves.
Disjunction uses its supplied artwork, a Disrupting Ray projectile and a white Cold Ray impact. A status icon marks the affected stack for the rest of the battle.
The AI values dispelling defensive buffs directly; it values stripping innate resistance and damage reductions as setup for an affordable follow-up damage or disabling spell.

exRebalance gives Haunt `[artifact]`, Town Portal `[pyramid, artifact]`, and Summon Genies `[pyramid]`.
Town Portal and Summon Genies can be learned permanently from a Pyramid by an Expert Wisdom hero with a spellbook.
These lists are inherited by exCasters and exUnlimited; manually authored rewards remain exceptions.
Existing saves keep their embedded rules; edited preset files apply when starting a new game.

exRebalance and its descendants allow 3 Dimension Door casts per hero per day on small and medium maps, 4 on large maps, and 5 on extra-large maps.
The limit counts successful casts from both spellbooks and scrolls. The counter persists through saving and loading and resets on the next daily turn.
AI planning respects both the remaining cap and any lower difficulty allowance.

```yaml
spells:
  town_portal: [pyramid, artifact]
spell_overrides:
  hypnotize:
    power_multiplier: 60
  dimension_door:
    max_casts_per_turn: 3
    max_casts_per_turn_by_map_size:
      large: 4
      xl: 5
```

### Costs

Both `units.<unit>.cost` and `buildings.<faction>.<building>.cost` accept:

- `gold`: 0–65535
- `wood`, `ore`, `mercury`, `sulfur`, `crystal`, `gems`: 0–255

An explicit zero makes that resource free. Omitted resources retain their original cost.
Building cost overrides under `all` apply first, followed by faction-specific resource overrides.
An entry does not grant a faction a building it cannot normally construct.

### Identifiers

The tables below list the engine identifiers; insert underscores/spaces for readability if desired.
Names such as `spec` and `wel2` refer to the faction-specific special building and first-tier growth building respectively.
`dwelling_monster_1` through `dwelling_monster_6` refer to that faction's basic unit dwellings.
`dwelling_upgrade_2` through `dwelling_upgrade_6` refer to upgrades; `dwelling_upgrade_7` is the Black Dragon upgrade.

**Spells**

`fireball`, `fireblast`, `lightningbolt`, `chainlightning`, `teleport`, `cure`, `masscure`, `resurrect`, `resurrecttrue`,
`haste`, `masshaste`, `slow`, `massslow`, `blind`, `bless`, `massbless`, `stoneskin`, `steelskin`, `curse`, `masscurse`,
`holyword`, `holyshout`, `antimagic`, `dispel`, `massdispel`, `arrow`, `berserker`, `armageddon`, `elementalstorm`, `meteorshower`,
`paralyze`, `hypnotize`, `coldray`, `coldring`, `disruptingray`, `deathripple`, `deathwave`, `dragonslayer`, `bloodlust`,
`animatedead`, `mirrorimage`, `shield`, `massshield`, `summoneelement`, `summonaelement`, `summonfelement`, `summonwelement`, `earthquake`,
`viewmines`, `viewresources`, `viewartifacts`, `viewtowns`, `viewheroes`, `viewall`, `identifyhero`, `summonboat`, `dimensiondoor`,
`towngate`, `townportal`, `visions`, `haunt`, `seteguardian`, `setaguardian`, `setfguardian`, `setwguardian`.

`petrify`, `massstoneskin`, `massbloodlust`, `summongenies`, `summongenie`, `scry`, `clairvoyance`, `summonelementals`, `setguardian`,
`resistelements`, `resistfire`, `resistwater`, `resistair`, `resistearth`, `implosion`, `disjunction`, `regeneration`, `doom`,
`massresistelements`, `massresistfire`, `massresistwater`, `massresistair`, `massresistearth`, `phantomarcher`, `phantomarchers`, `banish`.

**Skills**

`pathfinding`, `archery`, `logistics`, `scouting`, `diplomacy`, `navigation`, `leadership`, `wisdom`, `mysticism`, `luck`, `ballistics`, `eagleeye`, `necromancy`, `estates`.

`armorer`, `offense`, `divination`, `healing`.

**Units**

`peasant`, `archer`, `ranger`, `pikeman`, `veteranpikeman`, `swordsman`, `masterswordsman`, `cavalry`, `champion`, `paladin`, `crusader`, `goblin`, `orc`, `orcchief`, `wolf`, `ogre`, `ogrelord`, `troll`, `wartroll`, `cyclops`, `sprite`, `dwarf`, `battledwarf`, `elf`, `grandelf`, `druid`, `greaterdruid`, `unicorn`, `phoenix`, `centaur`, `gargoyle`, `griffin`, `minotaur`, `minotaurking`, `hydra`, `greendragon`, `reddragon`, `blackdragon`, `halfling`, `boar`, `irongolem`, `steelgolem`, `roc`, `mage`, `archmage`, `giant`, `titan`, `skeleton`, `zombie`, `mutantzombie`, `mummy`, `royalmummy`, `vampire`, `vampirelord`, `lich`, `powerlich`, `bonedragon`, `rogue`, `nomad`, `ghost`, `genie`, `medusa`, `earthelement`, `airelement`, `fireelement`, `waterelement`.

`frostwyrm`, `solmyr`, `phantomarcher`. Solmyr and Phantom Archer are battle summons.

**Buildings**

`thievesguild`, `tavern`, `shipyard`, `well`, `statue`, `leftturret`, `rightturret`, `marketplace`, `wel2`, `moat`, `spec`, `castle`, `captain`, `shrine`, `mageguild1`, `mageguild2`, `mageguild3`, `mageguild4`, `mageguild5`, `dwellingmonster1`, `dwellingmonster2`, `dwellingmonster3`, `dwellingmonster4`, `dwellingmonster5`, `dwellingmonster6`, `dwellingupgrade2`, `dwellingupgrade3`, `dwellingupgrade4`, `dwellingupgrade5`, `dwellingupgrade6`, `dwellingupgrade7`.


### Supported YAML

The dependency-free reader supports the format above: indented block mappings, scalar lists written with `-` or `[ ... ]`,
plain/single-quoted/double-quoted scalars, `#` comments, and optional `---` / `...` document markers.
Use spaces for indentation and nonnegative decimal integers for values. Inside double quotes, escaped quotes and backslashes are supported;
inside single quotes, doubled single quotes are supported.

This is a deliberately restricted YAML format. Flow mappings (`{ ... }`), mapping/list items inside lists, aliases, anchors, tags,
multiline strings, multiple documents and tabs are rejected. Omit unused sections rather than supplying empty mappings.
Rule files are limited to 64 KiB. Unknown fields, unknown identifiers, duplicate entries, invalid shapes and out-of-range values
prevent the scenario from starting and produce a filename-specific error. A bad file never partially changes the active rules.

## Saved games

New saves use **fheroes2ex format 18** and preserve the game's resolved YAML snapshot and current Dimension Door usage.
Loading restores the saved world and rules without the original map or sidecar.
Supported upstream fheroes2 saves load under Original rules. Earlier fheroes2ex save formats are unsupported.
Upstream fheroes2 cannot open fork saves.

The fork stores saves and high scores in `files/save/fheroes2ex` under the fheroes2 data directory. On macOS, the location depends on the build.

- Standalone executable uses `~/.fheroes2/files/save/fheroes2ex`.
- App bundle uses `~/Library/Application Support/fheroes2/files/save/fheroes2ex`.

To import an upstream save, copy it into the fork's save folder.
The fork uses the upstream configuration directory for settings and hotkeys. Changes there can affect an upstream installation that uses the same directory.

### Saved game browser

Load Game lists each scenario run directly at the top level, newest save first. The main row shows the scenario name and latest
save's local date and time. Smaller text shows the run's earliest available save date and seed. The earliest save date estimates
when the run began. Autosave contributes to its run's dates and keeps that run
available even before a manual save exists. Campaign saves retain their campaign, playthrough, and chapter hierarchy. Autosave is listed first at every level.
Click a run or group or select it and press Open/Enter to enter;
Back, Left, Backspace, or Escape returns to its parent. Escape at the root or Cancel closes the browser.
Opening Load Game after playing lands directly in the current scenario's run, or the current campaign playthrough's chapter.
The match uses map identity and world seed, so it works after loading Autosave and does not depend on the last manual save's filename.
If that run has no saved files, the browser stays at the root. Back still provides access to other runs.
All save files and run groups are always newest first, in both Load Game and Save Game; older filename-sorting preferences are ignored.
Campaign chapters stay in chapter order. Delete applies only to individual
save files, with confirmation. Empty groups disappear after their last save is deleted. Grouping does not rename or move files.

The campaign ID survives chapter changes and save/load, while starting another campaign creates a new ID.
The browser can recover a supported upstream scenario save's seed without loading the world. Upstream campaign saves appear under
**Earlier runs** because they contain no playthrough ID. Loading one assigns an ID for subsequent saves and chapters.
Recovered legacy grouping is cached beside the saves in `.save-browser.sav.index` (and corresponding files for other save types). Subsequent
menu opens read only headers for unchanged files, including after restarting the game. Replaced saves are reindexed
when their size or modification time changes; deleted saves are removed from the index. These disposable indexes
can be deleted safely and will be recreated; save files themselves are never rewritten for indexing.

## Town pane navigation

In an unfortified town, the construction shortcut (**B** by default) opens the castle purchase dialog.
The population shortcut (**W**) works even before a Well is built. Left/Right and the population pane's arrows
switch towns while keeping the population pane open; the bottom bar identifies the current town.
Switching towns in the construction pane keeps that pane open even without a castle: other construction and
hero recruitment remain unavailable, and **Build Castle** replaces Captain's Quarters. The button uses the usual
purchase confirmation and resource trading. Switching into a town without a Mage Guild keeps the guild pane
open with every scroll closed.

## Hero reroll

The recruitment dialog has a small dice button. Right-click a recruitment portrait in the construction pane to open the hero preview,
which has a vertical **Reroll** button in the Dismiss slot. Click either reroll button or press **R** in either dialog to confirm a reroll.
Rerolling pays the normal hero recruitment cost, hires and dismisses the hero, and crossfades that portrait into the replacement offer
without closing the construction pane. The other offer and town garrison are preserved; the dismissed hero's army is lost.
Normal recruitment limits and funds apply. Scenario-protected heroes cannot be rerolled, and the hero must have enough movement
and a clear, unguarded adjacent land square to leave town. Reroll is available with every ruleset.

## Fork artwork

The [artifact](../files/images/artifacts/manifest.json), [spell](../files/images/spells/manifest.json), and [skill](../files/images/skills/manifest.json)
manifests list the PNGs supplied by [yetanothercolin](https://github.com/yetanothercolin) for this fork. The upstream project supplies the engine artwork in
[`resurrection.h2d`](../files/data/resurrection.h2d) under [CC BY-SA 4.0](../LICENSE-ART).

| Artwork | Production canvas | Rendering |
| --- | --- | --- |
| Artifact portraits | 64×64 | The pane adds the outer frame. Inventory icons resize the portrait to 32×32. |
| Artifact map sprites | 32×32 | Each artifact has an individual sprite. Preserve a transparent margin for the dark contour. Use translucent black only for the ground shadow. |
| Spellbook icons | 46×42 | Supply the subject with transparent padding. The engine draws the gold contour on a 48×44 canvas. |
| Targeting cursors and status icons | 32×32 | Preserve transparent padding for the engine-drawn gold contour. The game centers targeting hotspots and draws status countdowns separately. |
| Secondary skill foregrounds | 64×40 large, 32×32 compact | The engine adds the slot background, shadow, and text. |

Use non-interlaced 8-bit RGB or RGBA PNGs. For transparent assets, keep the subject within the padded canvas and use fully opaque colors.
The Phantom Archers spellbook icon uses layered copies of the Phantom Archer icon, following the standard Mass spell treatment.
The engine converts the embedded pixels to the game palette. Check artwork at native size and at 2× against the original game assets.

CMake regenerates the embedded header when production PNGs or manifests change and Python 3 is available.
Run `python3 script/assets/pack_artifact_art.py` to regenerate it manually, or add `--check` to validate the production files and verify the header.
The artwork ships inside the executable.

## Build and tests

Follow the [README](../README.md#build-and-play) to install build dependencies and run the game from a source checkout.
The engine includes its own YAML reader. To build with tests enabled:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

To include the graphical, animation, and original-map cases, point `FHEROES2_DATA` at your original game data directory when invoking CTest:

```sh
FHEROES2_DATA="/path/to/heroes2-data" ctest --test-dir build --output-on-failure
```

The graphical tests use SDL's dummy video driver. Tests that require original assets are skipped or run only their asset-independent cases
when the data is unavailable. The native map loading case also needs `maps/BROKENA.MP2` in that data directory.
