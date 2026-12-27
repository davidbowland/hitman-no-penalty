# NoPenalty

![NoPenalty](banner/NoPenalty-banner.jpg)

A [ZHMModSDK](https://github.com/OrfeasZ/ZHMModSDK) mod for HITMAN World of Assassination's Freelancer mode.

Keep your merces and gear after failing, quitting, or restarting. Restart any mission directly from the pause menu or automatically restart the mission if 47 dies, both without penalty. One-click updater included, so you're always current.

## Features

Turn each feature on or off in the in-game menu. The menu marks a change that needs a game restart.

- Skip straight from the main menu to the safehouse
- Restart from the pause menu
- Go straight back to the safehouse from the pause menu
- Exit missions without losing merces or gear
- Keep tools and merces when aborting a campaign
- Keep tools when switching hardcore mode on or off
- Auto-restart when 47 dies
- Auto-restart when a hardcore prestige objective fails
- Showdown warning: dying or exiting early will fail the campaign

**Showdowns** are the exception: dying or exiting early will fail the campaign, and you can lose merces and gear as you would without NoPenalty. Restart from the pause menu still works.

**Alerted missions** carry a small risk when you exit. NoPenalty lifts the alert on your next safehouse visit, but in the rare case that it can't, you can still lose the campaign.

## Installation

1. Install [ZHMModSDK](https://github.com/OrfeasZ/ZHMModSDK).
2. Download `NoPenalty-<version>.zip` from the [latest release](../../releases/latest).
3. Close the game. Open the game's folder (in Steam: right-click the game, then **Manage** > **Browse local files**; on a Steam Deck, in Desktop Mode). Copy the zip's `Retail` folder into it. If asked, choose **Replace**.
4. Start the game and press `~` (the key under Esc). Turn on **NoPenalty** in the mod list, then restart the game.
5. Press `~` and click **NoPenalty** for the settings.

Works on Windows, and on Linux and the Steam Deck through Proton.

### Updating

NoPenalty checks for updates when the game starts. Install them with one click in its menu, or turn on automatic updates. Under **Update channel**, choose **Stable** for tested releases only, or **Beta** for every change as soon as it's made. Switching from Beta to Stable downloads and installs the newest stable release if your version is newer, and it runs from the next game start.

### Uninstalling

1. Turn off **Show Restart**, **Show Exit to Safehouse**, **Freelancer goes straight to the safehouse**, **Keep your tools when you switch**, and **Keep tools and merces when aborting**, then restart the game once. This removes the game packages NoPenalty adds. If you went back to a version without **Show Exit to Safehouse**, delete `Runtime/chunk0patch291.rpkg` yourself.
2. Turn NoPenalty off in the SDK's mod list, or delete `Retail/mods/NoPenalty.dll`.
3. To also remove its settings and logs, delete every file in `Retail/mods` whose name starts with `NoPenalty`, in upper or lower case.

## Troubleshooting

- **Logs**: `Retail/mods/NoPenalty.log`, and `NoPenalty.prev.log` for the session before.
- **Reporting a bug**: press `~`, open **NoPenalty** > **Advanced** > **Report a bug** and create a report file, then open the bug form and attach it. If the mod didn't load, [open an issue](../../issues/new?template=bug_report.yml) and attach both logs instead. Copy them before you start the game again: after two more launches, the session with the bug is gone. Logs can hold your profile data, so check them before you share them.
- **Advanced settings**: **Logs** only changes what goes in the log. Leave **Testing tools** off when you play; they can fill the log.
- **The mod does nothing**: restart the game after turning it on in the SDK's mod list.
- **Leftover files**: `nopenalty-pending-*.txt` and `NoPenalty.dll.old` clean themselves up. Leave them alone.

## Building from source

This part is for developers. Everything builds in Docker, so you don't need Windows. It works on x86_64 and arm64 hosts.

```sh
scripts/test.sh       # build and run the unit tests
scripts/build.sh      # build build/NoPenalty.dll and build/NoPenalty.pdb
scripts/format.sh     # format src/ and tests/ (--check: fail on a diff instead)
scripts/package.sh    # make the player zip and manifest.json in build/
```

- The first run builds the Docker image. It downloads the Windows SDK, which takes a while, and accepts Microsoft's license for it (`xwin --accept-license`).
- `test.sh` and `build.sh` fetch the ZHMModSDK DevPkg into `third_party/devpkg` when it's missing or out of date.
- `package.sh` runs outside Docker. It needs `zip`, and a DevPkg from an earlier `build.sh`.

### Options

- `scripts/test.sh -tc="exit guard*"`: extra arguments go to doctest.
- `NP_SANITIZE=address,undefined scripts/test.sh`: run the tests under ASan and UBSan.
- `NP_SANITIZE=thread scripts/test.sh`: run the tests under TSan.
- `NP_DWARF=OFF scripts/build.sh`: leave out DWARF debug info. It's on by default, for GDB under Proton. Release builds leave it out.
- `NP_IMAGE_PREBUILT=1`: skip building the `hitman-no-penalty-build` image and use the one already loaded (the scripts stop if there is none). CI sets it after building the image with Buildx.
- `DOCKER_CPUS=<n>`: CPUs for the container. The default is two-thirds of Docker's.

### The Docker lock

`test.sh`, `build.sh`, and `format.sh` share one machine-wide lock with other HITMAN mod checkouts, so only one runs at a time. To hold the lock across several commands, wrap them in `scripts/locked.sh`:

```sh
scripts/locked.sh bash -c 'scripts/format.sh && scripts/build.sh'
```

### Deploying to a test machine

These scripts copy files over ssh to a Linux machine running the game through Proton, such as a Steam Deck with ssh on. Copy `scripts/local.env.example` to `scripts/local.env` (it's gitignored) and set:

- `DECK_HOST`: the ssh target, for example `deck@steamdeck.local`
- `GAME_DIR` (optional): the game folder, if it isn't in the default Steam library

Environment variables override `local.env`.

- `scripts/deploy.sh`: copy `build/NoPenalty.dll` to `Retail/mods/` and enable it in `mods.ini`. Start the game once with the SDK first, so `mods.ini` exists.
- `scripts/fetch-log.sh`: copy both logs into `logs/`, with a timestamp in their names.
- `scripts/ini-set.sh <ini name> <section> key=value ...`: change settings in an ini file in the mods folder. For example, `scripts/ini-set.sh nopenalty.ini settings pause_restart=true`.

`deploy.sh` and `ini-set.sh` refuse to run while the game is running.

### Testing the updater

The updater offers a release newer than the build, so fake an older version: `scripts/ini-set.sh nopenalty.ini settings test_current_version=0.9.0`. The next check treats the build as 0.9.0 and offers the channel's release: click **Update** in the mod's menu, or with `auto_update` on, it installs at start-up.

- **Stable** checks the release marked Latest. **Beta** checks `beta-channel`, the newest release of either kind. Switch in the mod's menu, or with `scripts/ini-set.sh nopenalty.ini settings update_channel=beta`.
- To test going back to Stable, set `test_current_version=99.0.0`, start the game on **Beta**, then pick **Stable** in the mod's menu. The newest stable release installs, whatever `auto_update` says. Setting `update_channel=stable` in the ini doesn't go back. The `[settings]` key `go_back_to_stable` is `true` from the pick until that release is installed, a check finds it isn't older, or you pick **Beta** again.
- The log's `updates:` lines (`scripts/fetch-log.sh`) name the channel and the result.
- Clear the override afterward (with `0.9.0`, the next start offers or installs that release again; with `99.0.0`, no update is ever offered): `scripts/ini-set.sh nopenalty.ini settings test_current_version=`. Reset `update_channel` and `auto_update` too if you changed them.

### Continuous integration

GitHub Actions (`.github/workflows/pipeline.yaml`, which calls `build.yaml`) runs on every push. These jobs run in parallel:

- **Unit tests**, one job each for the plain run and the two sanitizer runs (address and undefined behavior; thread).
- **Build and package**, which:
  1. builds and packages the DLL;
  2. checks the formatting;
  3. uploads the DLL, PDB, zip, and `manifest.json` as build artifacts.

Each job builds the Docker image with Buildx from layers kept in the GitHub Actions cache, so the Windows SDK is downloaded only when the cache is cold or `docker/` changes. Only the build job writes the cache. The jobs set `NP_IMAGE_PREBUILT=1`, so the scripts use that image instead of building their own.

A newer push cancels an older run, except on `main`, where runs wait their turn.

A push to `main` also publishes the version `CMakeLists.txt` sets as a pre-release tagged `v<version>`, with all four files, and points the `beta-channel` release at the newest release's `manifest.json`. Then it commits the next patch version to `main`. **Release minor** in Actions publishes the next minor version as the stable release. Both run `scripts/release.sh`. The in-game updater reads `manifest.json` from the latest stable release, or from `beta-channel` on the Beta channel.

To choose the email its version commits use, set a `GIT_EMAIL` repository secret. The default is the GitHub Actions bot's.

## License

NoPenalty is free software under the GNU General Public License, version 3 (see [LICENSE](LICENSE)).

NoPenalty is fan-made and not affiliated with or endorsed by IO Interactive A/S; HITMAN is IO Interactive's trademark. You install and use it of your own free will and at your own risk, with no warranty of any kind.

NoPenalty includes code from other projects: `cmake/clang-cl.cmake` comes from [ZHMModSDK](https://github.com/OrfeasZ/ZHMModSDK) (GPL-3.0), and `tests/doctest.h` is [doctest](https://github.com/doctest/doctest) (MIT; see [tests/doctest.LICENSE.txt](tests/doctest.LICENSE.txt)).
