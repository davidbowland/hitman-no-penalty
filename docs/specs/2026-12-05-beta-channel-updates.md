# Stable and beta update channels

## Problem

Every push to `main` publishes a full minor release (`v1.0.0` through `v1.5.0`), and every player with "Check for updates" on is told about each one, or gets it installed if "Install updates automatically" is on. Players who want only tested releases can't opt out of in-progress changes. Players who want fixes as soon as they're merged have no separate path.

## Goals

- Each push to `main` publishes a **patch pre-release** (`v1.5.1`, `v1.5.2`, …) and then commits the next patch version.
- A manually started workflow (Actions → "Release minor" → "Run workflow") publishes a **stable release** (`v1.6.0`) marked Latest. It then commits the first patch of that release (`1.6.1`).
- A fixed release, tagged `beta-channel`, holds the `manifest.json` of the newest published release, whether patch or stable.
- A new **Update channel** dropdown in the overlay, with the choices "Stable" (default) and "Beta". It sits under "Check for updates" and above "Install updates automatically". Stable checks only stable releases. Beta checks the newest release of either kind.
- `docs/stable-and-beta-updates.md` explains how to give another mod the same behavior.

## Non-goals

- Checking that a stable release's code matches the last patch. Beta players get the stable release as an update even when nothing changed. The user accepts this.
- Reproducible builds, caching, and pinning.
- More than two channels.
- A general-purpose settings system. The dropdown support covers what this setting needs: a fixed list of string choices.
- Making the beta manifest swap atomic. `gh release upload --clobber` deletes the old asset before uploading the new one, and a beta check in that gap fails (see Edge cases).

## Design

### Version rules

- `X.Y.0` versions are **stable** and only "Release minor" publishes them. Every other version (`X.Y.Z`, Z ≥ 1) is a **patch pre-release**, and only the push pipeline publishes it.
- After a release, `main` says its next patch (`X.Y.(Z+1)`). If `main` was already bumped past that version, it's left alone.
- A major bump is a manual commit that sets `CMakeLists.txt` to `X.0.0`. The push pipeline won't publish it (it's a `.0` version). "Release minor" then publishes it as is (see below).

### Versions (`scripts/version.sh`)

- Keep the no-argument form and `--next-minor`.
- Add `--next-patch`, which prints `major.minor.(patch+1)`.
- Add `--set <X.Y.Z>`. It rewrites the `project(NoPenalty VERSION …)` line in `CMakeLists.txt`.
  - A value not shaped `N.N.N` exits 1 with a usage message and leaves the file unchanged.
  - If the script then doesn't read back the new value, it restores the original file and exits 1.
  - This replaces the inline `sed` in `pipeline.yaml`.
- This branch sets `CMakeLists.txt` to **1.5.1** (it's 1.6.0 today, the minor bumped after v1.5.0). The merge of this branch then becomes pre-release v1.5.1, and the first stable release under the new scheme is v1.6.0.

### Publishing (`scripts/release.sh`, new)

One script that both workflows run, so the guards live in one place and a re-run after a failure picks up where it stopped.

`scripts/release.sh --prerelease|--stable <sha>` runs in a full-history checkout of `<sha>`, with the build's files in `release/` and `GH_TOKEN` set. Its steps, in order:

1. **Kind check.** `version="$(scripts/version.sh)"`. `--prerelease` with a `.0` version, or `--stable` with a non-`.0` version, prints a `::warning::` and exits 0. A push whose tree says `1.6.0` (made while "Release minor" is under way, or after a manual major bump) publishes nothing and doesn't bump: "Release minor" owns that version and its bump. The exception is a `--prerelease` run whose `.0` version is already tagged. "Release minor" published it but didn't finish, so the run warns and goes straight to steps 4–5.
2. **Already published.**
   - If tag `v${version}` exists and points at `<sha>`, this is a re-run. Upload only the files the release lacks (`gh release view --json assets`), never replacing a published one: a rebuild isn't byte-identical, and the published `manifest.json` holds the published DLL's SHA-256. Then go to step 4.
   - If it exists and points elsewhere, print a `::warning::` (another commit was already released under this version) and go to step 4.
3. **Stale.** If `v${version}` is lower (`sort -V`) than the newest `v[0-9]*` tag, print a `::warning::` and go to step 4. Otherwise create the release:

   ```
   gh release create "v${version}" --target "<sha>" --title "NoPenalty ${version}" --generate-notes \
       [--notes-start-tag <prev>] <the four files> \
       then --prerelease --latest=false, or --latest
   ```

   `<prev>` is the newest `v*` tag other than this one for `--prerelease`. For `--stable` it's the newest `v*.*.0` tag other than this one. The flag is left out when there's none.
4. **Beta channel.**
   - Create the `beta-channel` release if it's missing: `--target "<sha>" --title "NoPenalty beta channel" --prerelease --latest=false`. Its notes say it's the updater's pointer to the newest release, and that players should download from the numbered releases.
   - Sync it to the newest `v[0-9]*` tag (`sort -V`), not to this run's build. Download that release's `manifest.json`. Unless `beta-channel`'s copy is byte-for-byte the same file (an absent copy counts as different), upload it with `--clobber`. The whole file is compared, not just the version, so the SHA-256 always matches the newest release's DLL.
   - Then list the tags and read the manifest again, and repeat while they disagree, up to 3 times (then a `::warning::`).
   - Two runs at once (a patch and a stable release) both end with the newest manifest. Whichever uploads last re-lists after its own upload, so it sees every tag created before the other's upload.
5. **Bump.** `git fetch origin main`. If `origin/main`'s `CMakeLists.txt` says `${version}`, check out `origin/main` and run `scripts/version.sh --set "$(scripts/version.sh --next-patch)"`. Commit with the new version as the message and `git push origin HEAD:main`.
   - On a rejected push, fetch again and repeat the check, up to 3 tries.
   - If `main` says anything else, someone already bumped past it. Print a notice and skip.

   The git name and email are set before this, as today (`GIT_EMAIL` secret or the Actions bot).

The bump works on `main`'s tip, not on `<sha>`, so a push that landed during the build no longer makes the bump push fail.

### Reusable build (`.github/workflows/build.yaml`, new)

- The `build` job from `pipeline.yaml` moves here unchanged (tests, sanitizers, build, package, format check, artifact uploads), triggered by `on: workflow_call`.
- Input `ref` (string, default empty) is passed to `actions/checkout`. Empty means the caller's commit.
- Both workflows call it with `uses: ./.github/workflows/build.yaml`.

### Patch pre-release on every push (`.github/workflows/pipeline.yaml`)

- `on: push`, with the same per-ref concurrency as today.
- `build` job: calls `build.yaml`.
- `release` job (only on `main`, needs `build`, `contents: write`):
  1. Check out with `fetch-depth: 0`.
  2. Download the artifacts into `release/` (as today).
  3. Set the git name and email.
  4. `scripts/release.sh --prerelease "$GITHUB_SHA"`.

### Stable release (`.github/workflows/release-minor.yaml`, new)

- `name: Release minor`, `on: workflow_dispatch`, with no inputs.
- Workflow-level `concurrency: { group: release-minor, cancel-in-progress: false }`. It shares no group with the push pipeline: the script's guards and the bump's fetch-and-retry handle the overlap. A push can't cancel a pending "Release minor".
- `permissions: contents: read` at the top level. `contents: write` only on `prepare` and `release`.
- Jobs:
  1. **`prepare`**:
     - Fail with a message unless `github.ref == 'refs/heads/main'`.
     - Check out `main`. If it says `X.Y.0`, use that commit as is: it's a manual major bump, or a re-dispatch after a failed run.
     - Otherwise run `scripts/version.sh --set "$(scripts/version.sh --next-minor)"`, commit, and push to `main`, retrying up to 3 times on a rejected push (fetch, recompute from the new tip).
     - Output `sha`.
  2. **`build`**: calls `build.yaml` with `ref: ${{ needs.prepare.outputs.sha }}`.
  3. **`release`**: check out `prepare`'s sha with `fetch-depth: 0`, download the artifacts, set the git name and email, then run `scripts/release.sh --stable "<sha>"`.
- Recovery:
  - "Re-run failed jobs" retries with the same sha. `release.sh` skips what's already done.
  - Starting a new run also works: `main` still says `X.Y.0`, so `prepare` reuses its tip. If that tip is a later commit than the tagged one, step 2 warns that the tag points elsewhere, and steps 4–5 still sync the beta channel and bump `main`.

### Updater: channel (`src/nopenalty/Update.h`, `Update.cpp`)

These pure functions can be tested on the host:

```cpp
enum class UpdateChannel : uint8_t { Stable, Beta };

// The ini values and labels; UpdateChannel's value is the index.
inline constexpr std::array<SettingChoice, 2> kUpdateChannels {{{"stable", "Stable"}, {"beta", "Beta"}}};

// The release path (under .../releases) whose manifest.json a channel checks:
// Stable "/latest/download/manifest.json", Beta "/download/beta-channel/manifest.json". Any other value: Stable's.
std::string_view ManifestPath(UpdateChannel p_Channel);
```

`Update.h` includes `SettingChoice.h`. The comment at the top of `Update.h` ("The mod reads the newest release's manifest") is updated to name both channels.

### Settings: a dropdown row

- **`src/nopenalty/SettingChoice.h`** (new, host-testable), declarations only:

  ```cpp
  namespace np {
  struct SettingChoice {
      std::string_view value; // the ini value
      const char* label;      // shown in the overlay
  };
  // The index of p_Text among p_Choices' values (ASCII case-insensitive, surrounding spaces and tabs ignored), or
  // nullopt.
  std::optional<size_t> ChoiceIndex(std::span<const SettingChoice> p_Choices, std::string_view p_Text);
  }
  ```

  `ChoiceIndex` is defined in `Update.cpp`, which is already in the test build, using `np::ToLower` and `np::Trim`.
- **`np::Trim`** (new, `src/common/Text.h`/`Text.cpp`) removes leading spaces and tabs and trailing CR, spaces and tabs. It replaces the identical `TrimLine` (`PendingExit.cpp`) and `TrimText` (`Tools.cpp`).
- **`NpSetting`** (`NoPenalty.h`) gains two trailing fields with defaults, so the existing initializers don't change:
  - `std::span<const np::SettingChoice> choices {}`: when non-empty, the row is a dropdown. Its default is `choices[0]` and `def` is ignored.
  - `std::atomic<uint8_t> NoPenalty::* choice = nullptr`: the index the running mod uses.
  - A dropdown row has `value == nullptr` and no `topic`.
- **New members** (`NoPenalty.h`):
  - `std::atomic<uint8_t> m_UpdateChannel = 0;  // update_channel`, next to `m_AutoUpdate`.
  - `bool m_ComboOpen = false;` and `bool m_ComboWasOpen = false;`, next to `m_SettingsDebounce` (render thread only).
  - The settings list comment at `NoPenalty.h:55` adds `update_channel`.
- **New `kNpSettings` row**, between `check_for_updates` and `auto_update`. The array goes from 16 to 17 in both declarations (`NoPenalty.h` and `NoPenaltyUi.cpp`):
  - key `update_channel`, no group, label "Update channel"
  - help: "Stable: only full releases, which have had time to be tested. Beta: every change as soon as it's made, for fixes and features sooner, with a little more risk."
  - `live = true`, `section = NpSection::Updates`, `parent = "check_for_updates"`, `choices = np::kUpdateChannels`, `choice = &NoPenalty::m_UpdateChannel`
  - `read = 14`. `auto_update` moves to 15 and every `read` value ≥ 14 goes up by one, so `read` stays a permutation of 0–16 (the load loop needs that).
- **Loading** (`NoPenalty.cpp`). `s_ReadSettings` calls a new `size_t LoadChoice(std::string_view p_Key, std::span<const np::SettingChoice> p_Choices)` for dropdown rows, instead of `LoadBool`. It works the way `LoadBool` does:
  - An absent key is written back as `choices[0].value` and returns 0.
  - An unknown value logs `settings: update_channel = "x" is not one of stable, beta; using stable` and returns 0, without rewriting the file.
  - Otherwise it returns the index.

  The index is stored in `this->*choice` and logged as `settings: update_channel = beta`. Dropdown rows don't go into `m_SettingValues`, which holds bools only.
- **Drawing** (`DrawSettingRows`, which calls `DrawSettingChoice` for a dropdown row):
  - A dropdown row draws its label, then `ImGui::BeginCombo("##value", <current label>)` with one `ImGui::Selectable` per choice. The current choice is selected and gets `SetItemDefaultFocus`.
  - The combo is as wide as its widest label plus `2 * FramePadding.x + GetFrameHeight()`.
  - It keeps the parent indent and disabled state, the help mark, and the tooltip. The tooltip says "Default: Stable" (`choices[0].label`), not "Default: on/off".
- **Touch.** On the Steam Deck one tap reaches ImGui as two clicks a few milliseconds apart.
  - Once per frame in `OnDrawUI`, before any section draws: copy `m_ComboOpen` to `m_ComboWasOpen`. If `m_ComboOpen` is set and `!ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup)`, the popup closed since last frame. Call `m_SettingsDebounce.Accept(now)` so the rest of that tap can't toggle the row the list covered. Then clear `m_ComboOpen`.
  - Each frame `BeginCombo` returns true sets `m_ComboOpen`. On the frame it opens (`m_ComboWasOpen` is clear), it also calls `m_SettingsDebounce.Accept(now)`, so the opening tap's second click can't choose an item.
  - The items use `ImGuiSelectableFlags_NoAutoClosePopups`. A selection applies, and the list closes, only when `m_SettingsDebounce.Accept(now)` returns true.
- **On change**:
  - Write the ini with `SetSetting(kSettings, key, choices[i].value)` and store the index.
  - Log `settings: update_channel = beta (set in the overlay)  // always: settings`.
  - If `m_CheckForUpdates` is on, act per the table below.

### Updater: using the channel (`UpdateGlue.cpp`, `NoPenaltyUi.cpp`)

- `RunUpdateCheck` builds the URL from `kReleases` + `np::ManifestPath(static_cast<np::UpdateChannel>(m_UpdateChannel.load()))`. If the channel changed during the download, it downloads again from the new channel, until the channel it asked for matches `m_UpdateChannel` (or a stop is requested). `kManifestPath` and its comment are removed.
- The "couldn't check for updates" log line names the channel too.
- The "up to date", "is out" and "needs ZHMModSDK" log lines name the channel, for example `updates: up to date on the beta channel (the newest release is 1.5.3)`.
- `InitUpdates`' start-up line adds `, channel beta` (or stable).
- On a channel change, with `m_CheckForUpdates` on, by the current `UpdateStatus`:

  | Status | Action |
  |---|---|
  | `UpToDate`, `Available`, `NeedsSdk`, `CheckFailed` | `StartUpdateWork(false)` (the check, not the install). When it returns true, log `updates: update_channel changed; checking again`. When it returns false (still finishing), log `updates: update_channel changed; applies at the next check`. |
  | `Checking` | The running check fetches the manifest again from the new channel before it decides (`RunUpdateCheck` compares the channel it asked for with `m_UpdateChannel` after the download). Log `updates: update_channel changed; the running check switches to it`. |
  | `Downloading`, `Installed`, `InstallFailed` | Nothing, so the running work, the restart prompt or the failure message isn't replaced. Log `updates: update_channel changed; applies at the next check`. |
  | `Off` | Can't happen: the dropdown is disabled while "Check for updates" is off. |

- A check started this way installs when `auto_update` is on, exactly as the start-up check does (`RunUpdateCheck` decides that, not the argument).
- Every new `Log(` line ends with `// always: updates` or `// always: settings` (`tests/test_log_gates.cpp`).

### Documentation

- `README.md`, "Continuous integration": replace the release paragraph. Each push to `main` publishes a patch pre-release and updates the `beta-channel` manifest. "Release minor" in Actions publishes the stable release. Keep it short.
- `README.md`, the players' update line (line 38): add one sentence about the Stable and Beta channels.
- `docs/stable-and-beta-updates.md`, for another mod's author. Short sections, no history, pointing to this repo's files as the working example. It covers:
  - (a) the version rules
  - (b) the `version.sh` flags
  - (c) `release.sh` and its guards
  - (d) the reusable build and the two workflows
  - (e) the `beta-channel` release
  - (f) the two manifest URLs the updater picks between
  - (g) the settings dropdown, its default and the touch handling
  - (h) the re-check rules

## Edge cases and error handling

- **No earlier tag to start notes from.** `--notes-start-tag` is left out and GitHub picks.
- **A push merges during "Release minor".**
  - Its tree may say `1.5.3`, newer than every tag. It's published as a patch, its bump is skipped (`main` says `1.6.0`), and step 4 leaves `beta-channel` on the newest tag, which is v1.6.0 once that exists.
  - If its tree says `1.6.0`, it's skipped by the kind check. The change ships in the next patch.
- **A patch build finishes after a newer release is out.** The stale check skips it.
- **Two pushes close together.** The second run's tree says the version the first run released, so step 2 publishes nothing (the tag points elsewhere). Its changes ship in the next patch.
- **The bump push fails all 3 tries, or the job stops after tagging.** `main` still says the released version. The next run that reaches step 5 bumps it: any later push ("points elsewhere" for a patch, or the already-tagged `.0` exception in step 1), or a re-run.
- **GitHub cancels a pending pipeline run** (one pending run per group). This is harmless: a later run builds a tree that contains it.
- **`beta-channel` is missing.** Step 4 creates it.
- **The beta manifest is briefly absent** while `--clobber` swaps it. A beta check in that gap gets HTTP 404 and shows `CheckFailed` ("couldn't check"). The next game start checks again.
- **A beta player switches to Stable while on 1.5.3, and stable is 1.5.0.** `DecideUpdate` returns `UpToDate`. They update at 1.6.0.
- **The ini says `update_channel = Beta `.** It's accepted as Beta.
- **The ini has an unknown value.** Stable is used and a line is logged.
- **`test_current_version`** still sets the version the check compares against, on both channels.
- **An older DLL** (1.5.0 or earlier) only knows `/latest/`, so its players get stable releases. That matches the new default.

## Assumptions and open questions

- The workflow token can push to `main`, as today's pipeline does, and its pushes start no workflow run.
- The beta channel takes stable releases too, so a beta player never falls behind stable.
- Re-checking on a channel change, instead of waiting for the next game start, matches how turning on "Check for updates" behaves.
- No open questions.

## Acceptance criteria

1. `scripts/version.sh --next-patch` prints `1.5.2` when `CMakeLists.txt` says 1.5.1. `--set 1.6.0` rewrites the line, and `scripts/version.sh` then prints `1.6.0`. `--set 1.6` exits 1 and leaves the file unchanged.
2. `CMakeLists.txt` on this branch says `1.5.1`.
3. A push to `main` whose tree says `X.Y.Z` (Z ≥ 1, newer than every tag) publishes `vX.Y.Z` as a pre-release, not Latest, with the four files. It uploads `manifest.json` to `beta-channel`, creating the release if it's missing. Then it commits `X.Y.(Z+1)` on top of `main`.
4. A push whose tree says an `X.Y.0` version publishes nothing and doesn't bump. A push whose version is already tagged at a different commit, or is older than the newest tag, publishes no release and prints a warning. It still syncs `beta-channel`, bumps `main` if `main` says that version, and succeeds.
5. "Release minor" on `main` commits the next minor (or reuses an `X.Y.0` already on `main`), builds that commit, and publishes it as Latest, with notes from the previous `v*.*.0` tag. It uploads its manifest to `beta-channel` and commits `X.Y.1`. Re-running it after a failure finishes the steps that are left without publishing twice.
6. Pushes to branches other than `main` still test, build and upload artifacts, and publish nothing.
7. `np::ManifestPath(Stable)` is `/latest/download/manifest.json`, and `np::ManifestPath(Beta)` is `/download/beta-channel/manifest.json`.
8. `np::ChoiceIndex(kUpdateChannels, …)` returns 0 for `"stable"`, 1 for `" Beta\t"`, and nullopt for `""` and `"nightly"`. `np::Trim` trims as specified, and the pending-exit and tools parsers still pass their tests.
9. A first run with no `update_channel` key writes `update_channel = stable`. The Settings section shows the Update channel dropdown set to Stable, between "Check for updates" and "Install updates automatically", indented, and disabled while "Check for updates" is off.
10. Choosing Beta writes `update_channel = beta`. When the status is up to date, available, needs-SDK or check-failed, it checks `/download/beta-channel/manifest.json` at once, unless the previous check is still finishing (then the log says it applies at the next check).
11. One tap that opens the dropdown, or one that chooses a channel, doesn't toggle "Install updates automatically" or pick a second item.
12. The log's start-up updates line names the channel, and the check's result lines name it too.
13. `README.md` describes the patch and stable releases and the player-facing channel choice.
14. `docs/stable-and-beta-updates.md` covers items (a)–(h) of the Documentation section.
15. The unit tests (including `test_log_gates`), the sanitizer runs, the build and the format check pass.
