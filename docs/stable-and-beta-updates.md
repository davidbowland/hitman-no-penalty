# Stable and beta updates in another mod

This page explains how NoPenalty publishes stable and beta releases, and what another mod with the same kind of updater needs to get the same behavior. NoPenalty's own files are the working example, and each section names the ones to copy.

## Version rules

- `X.Y.0` is a **stable** release. Only the "Release minor" workflow publishes one, and it's marked Latest.
- `X.Y.Z` with Z ≥ 1 is a **patch pre-release**. Every push to `main` publishes one.
- After a release, `main` says the next patch (`X.Y.(Z+1)`), unless something already bumped it further.
- To bump the major version, commit `X.0.0` to `main` by hand, then run "Release minor". Pushes never publish a `.0` version.

## Version script

`scripts/version.sh` reads the version from `CMakeLists.txt`. It needs these forms:

| Command | Prints or does |
|---|---|
| `version.sh` | the current version |
| `version.sh --next-patch` | `X.Y.(Z+1)` |
| `version.sh --next-minor` | `X.(Y+1).0` |
| `version.sh --set X.Y.Z` | rewrites the version line, and restores the file if it can't read the new value back |

## Release script

Both workflows run `scripts/release.sh --prerelease|--stable <sha>`. It runs in a full-history checkout of `<sha>`, with the four release files in `release/` and `GH_TOKEN` set. A re-run after a failure picks up where the last run stopped. Its steps, in order:

1. **Kind check.** A `--prerelease` run with a `.0` version, or a `--stable` run with a patch version, does nothing. The exception: a `.0` version that's already tagged gets steps 4 and 5, which finishes a "Release minor" run that failed partway.
2. **Already tagged.**
   - The tag is on this commit: add only the files the release is missing. Published files are never replaced: a rebuild isn't byte-identical, and the published `manifest.json` holds the published DLL's SHA-256.
   - The tag is on another commit: warn and publish nothing.
3. **Older than the newest tag.** Warn and publish nothing. Otherwise create the release:
   - a patch is a pre-release, not marked Latest, with notes from the previous tag;
   - a stable release is marked Latest, with notes from the previous `X.Y.0` tag.
4. **Beta channel.** Copy the newest tag's `manifest.json` to the `beta-channel` release, unless the two files are already identical. Then check again, because another run may have published something newer in the meantime.
5. **Bump.** If `main` still says this version, commit the next patch on top of `main` and push it, retrying when `main` has moved.

The push pipeline and "Release minor" don't share a concurrency group, because no step assumes it's the only one running.

## Workflows

- `.github/workflows/build.yaml` is the shared test, build and package job, called with `workflow_call`. It takes an optional `ref` to check out.
- `.github/workflows/pipeline.yaml` runs on every push and calls the build. On `main` it then runs `release.sh --prerelease`.
- `.github/workflows/release-minor.yaml` starts by hand (Actions → "Release minor" → "Run workflow"). It runs one at a time, in its own concurrency group, so a push can't cancel it.
  - `prepare` commits the next minor version to `main`. If `main` already says `X.Y.0`, it reuses that commit.
  - `build` builds that commit.
  - `release` runs `release.sh --stable`.

Only the jobs that push or publish get `contents: write`. Pushes made with the workflow's own token don't start another run, so a version-bump commit never triggers a release.

## The beta-channel release

`beta-channel` is a pre-release that's never marked Latest and whose tag never moves. `release.sh` creates it on its first run, so there's nothing to set up by hand. Its only file is `manifest.json`, which is a copy of the newest release's manifest, patch or stable. GitHub's `/releases/latest` skips pre-releases, so neither `beta-channel` nor the patches ever show up there.

## Updater

Each channel reads its manifest from a fixed URL:

| Channel | Manifest URL (under `https://github.com/<owner>/<repo>/releases`) |
|---|---|
| Stable | `/latest/download/manifest.json` |
| Beta | `/download/beta-channel/manifest.json` |

The DLL's URL is per version (`/download/v<version>/<dll>`), so both channels download from the numbered releases. If the player switches channel while a check is still downloading or reading the manifest, the check starts over on the new channel before it offers or installs anything. See `np::ManifestPath` in `src/nopenalty/Update.cpp` and `RunUpdateCheck` in `src/nopenalty/UpdateGlue.cpp`.

## Settings dropdown

- The setting is `update_channel = stable | beta` and defaults to `stable`. A missing key is written back as `stable`. An unknown value is logged and treated as `stable`. Case and surrounding spaces are ignored.
- The row sits between "Check for updates" and "Install updates automatically". It's indented under "Check for updates" and grayed out while that's off.
- The choice list is `np::SettingChoice` (`src/nopenalty/SettingChoice.h`), `np::kUpdateChannels` (`Update.h`) and `np::ChoiceIndex`. NoPenalty's settings rows gain a `choices` field, and `DrawSettingChoice` in `src/nopenalty/NoPenaltyUi.cpp` draws them.
- On the Steam Deck one tap reaches ImGui as two clicks a few milliseconds apart. The dropdown runs the overlay's tap debounce at three points:
  - **when the list opens**, so the tap's second click can't choose an item;
  - **when a choice is made**, and the list closes only on a press the debounce accepts;
  - **on the first frame after the list closes**, so the rest of that tap can't toggle the row underneath.

## Checking again after a channel change

When "Check for updates" is on, changing the channel acts on the updater's current state:

| Updater state | What happens |
|---|---|
| up to date, update available, needs a newer ZHMModSDK, check failed | checks the new channel now |
| checking | the running check switches to the new channel |
| downloading, installed (restart pending), install failed | nothing until the next check, so the restart prompt or error isn't replaced |

If "Install updates automatically" is on, a check started this way installs what it finds, just as the start-up check does.
