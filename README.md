# NoPenalty

![NoPenalty](banner/NoPenalty-banner.jpg)

A [ZHMModSDK](https://github.com/OrfeasZ/ZHMModSDK) mod for HITMAN World of Assassination's Freelancer mode.

This mod makes failures, quits, and restarts less punishing. Every feature is optional and configurable.

NoPenalty keeps itself current: by default it offers new versions as a one-click update in game, or it can update automatically.

## Installation

1. Install [ZHMModSDK](https://github.com/OrfeasZ/ZHMModSDK).
2. Download `NoPenalty-<version>.zip` from the [latest release](../../releases/latest).
3. Close the game. Open the game's folder (in Steam: right-click the game, then **Manage** > **Browse local files**) and copy the zip's `Retail` folder into it.
4. Start the game, press `~`, turn on **NoPenalty** in the mod list, and restart the game.
5. Press `~` and click **NoPenalty** for the settings.

Works on Windows, and on Linux and the Steam Deck through Proton.

### Updating

NoPenalty updates itself from the in-game menu, with one click or automatically.

## Features

Options this mod provides:

- go straight from the main menu to the safehouse, skipping the screens in between
- add Restart to the pause menu
- exit a mission from the pause menu without losing your merces or gear
- keep your tools and merces when you abort a campaign
- keep your tools when you switch to or from hardcore mode
- restart automatically when 47 dies
- restart automatically when the prestige objective fails in hardcore mode
- when a showdown starts, remind you that dying or exiting early loses the campaign
- check for new versions of the mod and install them with one click or automatically

Every option can be turned on or off in the in-game menu. Changes to the first two take effect after you restart the game.

**Showdowns.** In showdowns, dying or exiting early still loses the campaign, as it would without the mod. Restarting from the pause menu still works.

**Alerted missions.** The game ends your campaign when a location is both alerted and failed. After a penalty-free exit from an alerted mission, NoPenalty takes the location off alert on your next safehouse visit. If that doesn't work, the location stays alerted and failed, and your campaign can end.

## Troubleshooting

- **Logs**: `Retail/mods/NoPenalty.log`, and `NoPenalty.prev.log` for the session before. The switches in the window's **Logs** section only change what goes in them. Logs can include your profile data, so check them before posting them.
- **Reporting a bug**: attach both logs, and say what you did and roughly when.
- **Uninstalling**: if you used **Show Restart**, turn it off and restart the game once, so NoPenalty removes the game package it adds. Then turn NoPenalty off in the SDK's mod list.
- **`nopenalty-pending-exit.txt`** and **`nopenalty-pending-tools.txt`**: NoPenalty's own files in `Retail/mods`. They delete themselves; leave them alone.
- **`NoPenalty.dll.old`**: the version an update replaced. NoPenalty deletes it the next time the game starts.

## Building from source

This part is for developers. The build runs in Docker (clang-cl and the Windows SDK through xwin), so no Windows machine is needed. It works on x86_64 and arm64 hosts.

```sh
scripts/test.sh           # build the Docker image if needed, then build and run the host tests
scripts/build.sh          # cross-compile build/NoPenalty.dll and build/NoPenalty.pdb
scripts/format.sh         # format src/ and tests/ with clang-format (--check: change nothing, fail on a diff, as CI does)
scripts/package.sh        # pack build/NoPenalty.dll into build/NoPenalty-<version>.zip, the players' download
```

The first three scripts download and verify the ZHMModSDK DevPkg into `third_party/devpkg` when it's missing or out of date. The first run builds the Docker image, which downloads the Windows SDK and takes a while; building the image accepts Microsoft's license for the SDK and CRT (through `xwin --accept-license`).

Extra arguments to `scripts/test.sh` go to the doctest runner, e.g. `scripts/test.sh -tc="exit guard*"`. `NP_SANITIZE=address,undefined scripts/test.sh` or `NP_SANITIZE=thread scripts/test.sh` runs the tests under those sanitizers. `scripts/build.sh` also embeds DWARF debug info in the DLL, for debugging under Proton with GDB; `NP_DWARF=OFF scripts/build.sh` leaves it out, as the release build does.

The container gets two thirds of Docker's CPUs; set `DOCKER_CPUS` to change that. `scripts/build.sh`, `scripts/test.sh` and `scripts/format.sh` take a machine-wide lock, so builds from several checkouts or worktrees run one at a time. To hold it across several of them, wrap them in `scripts/locked.sh`, e.g. `scripts/locked.sh bash -c 'scripts/format.sh && scripts/build.sh'`.

### Deploying to a test machine

The deploy scripts copy files over ssh to a Linux machine running the game through Proton, such as a Steam Deck with ssh enabled. Copy `scripts/local.env.example` to `scripts/local.env` (it's gitignored) and set:

- `DECK_HOST`: the ssh target, e.g. `deck@steamdeck.local`;
- `GAME_DIR` (optional): the game folder, if it isn't in the default Steam library location.

Values already set in your environment win over `local.env`.

- `scripts/deploy.sh` copies `build/NoPenalty.dll` into the game's `Retail/mods/` folder and enables it in `mods.ini`. It refuses to run while the game is running, and needs the game to have been started once with the SDK installed (so `mods.ini` exists).
- `scripts/fetch-log.sh` copies `NoPenalty.log` and, if there is one, `NoPenalty.prev.log` into `logs/`, with a timestamp in their names.
- `scripts/ini-set.sh <ini name> <section> key=value ...` changes settings in an ini file in the mods folder (it also refuses while the game is running), e.g. `scripts/ini-set.sh nopenalty.ini settings pause_restart=true`.

### Continuous integration

GitHub Actions (`.github/workflows/pipeline.yaml`) runs the tests (plain, and under the sanitizers), builds the DLL and checks the formatting on every push, and uploads `NoPenalty.dll`, `NoPenalty.pdb` and the player package (`NoPenalty-<version>.zip`, made by `scripts/package.sh`) as build artifacts. A push to `main` also releases: it publishes the version `CMakeLists.txt` sets (`scripts/version.sh`) as a GitHub Release tagged `v<version>` with all three files, then commits the next minor version to `main`. The release job needs a `GIT_EMAIL` repository secret, the email its version commits are made with.

## License

NoPenalty is free software under the GNU General Public License, version 3 (see [LICENSE](LICENSE)).

NoPenalty is fan-made and not affiliated with or endorsed by IO Interactive A/S; HITMAN is IO Interactive's trademark. You install and use it of your own free will and at your own risk, with no warranty of any kind.

NoPenalty includes code from other projects: `cmake/clang-cl.cmake` comes from [ZHMModSDK](https://github.com/OrfeasZ/ZHMModSDK) (GPL-3.0), and `tests/doctest.h` is [doctest](https://github.com/doctest/doctest) (MIT; see [tests/doctest.LICENSE.txt](tests/doctest.LICENSE.txt)).
