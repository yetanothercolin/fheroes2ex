# fheroes2ex

fheroes2ex is an unofficial, experimental fork of [fheroes2](https://github.com/ihhub/fheroes2), based on version 1.1.18 of the upstream Heroes of Might and Magic II engine.
You're welcome to build it from source and try it. Expect bugs and balance changes. Stability and save compatibility between fork builds are not guaranteed.

## Build and play

On macOS or Linux, install a C++17 compiler, CMake 3.24 or newer, Make, gettext, SDL2, SDL2_mixer, and zlib.
See the [upstream development guide](docs/DEVELOPMENT.md) for platform-specific dependencies.

From the checkout root, build the game and point it at your own Heroes II data directory. The directory should contain `data/HEROES2.AGG`.
Keep any original maps and the optional Price of Loyalty archive in the same layout as your existing installation.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build build --parallel
FHEROES2_DATA="/path/to/heroes2-data" ./fheroes2ex
```

On macOS, an existing installation often uses `~/Library/Application Support/fheroes2`. Use the repository-root executable for this setup so it can find the
included engine data and rulesets. The [upstream installation guide](docs/INSTALL.md#gathering-game-resources) explains how to obtain and lay out game resources.
Upstream downloads and package-manager builds install upstream fheroes2.

## Choose a ruleset

Pick a default in **Main Menu → Settings**, or choose a ruleset when starting a scenario or setting up a Battle Only match.

| Ruleset | What it adds |
| --- | --- |
| **Original rules** | The original balance and random content pools, with the fork's general interface improvements |
| **exRebalance** | Revised unit stats, building paths, spell balance, and passive abilities |
| **exCasters** | exRebalance plus alternate hero classes, active unit spells, Divination, and additional spells |
| **exUnlimited** | exCasters plus extended combination artifacts, the ultimate swords, and Frost Wyrms |

The [fork guide](docs/fheroes2ex.md) explains the presets, YAML overrides, saves, and tests. Start with the [example rules file](examples/balance-example.yaml)
if you want to customize a scenario.

## Feedback and credits

For a fork-specific bug, [open an issue here](https://github.com/yetanothercolin/fheroes2ex/issues) with the commit, platform, ruleset, and steps to reproduce.
See [Contributing](CONTRIBUTING.md) for the test commands and artwork locations.

Credit for the engine and the upstream assets goes to the [fheroes2 project](https://github.com/ihhub/fheroes2).
Its [website](https://ihhub.github.io/fheroes2/), [documentation](docs/README.md), and [funding links](https://github.com/ihhub/fheroes2#donation)
cover the upstream project. You'll need your own copy of the full game or demo resources to play.

The engine source is distributed under the [GNU General Public License](LICENSE), with terms stated in the source notices.
Upstream engine artwork is distributed under [CC BY-SA 4.0](LICENSE-ART). See the [artwork section](docs/fheroes2ex.md#fork-artwork) for the fork's asset sources.
