# LzyDownloader C++ Update & Release Guide

The main-window footer keeps status counters and current speed on its first row;
the exit-after-downloads control remains the rightmost item.

The External Binaries install dialog keeps long package-manager and PowerShell
command previews wrapped inside a bounded text area so narrow windows do not
grow wider than the screen.

Startup missing-tool and outdated-binary notices are consolidated into the
theme-aware **Set Up Required Tools** checklist. It distinguishes new
app-managed installs from updates in existing locations and provides a single
**Update All** action for supported automatic operations.

Windows standalone FFmpeg/FFprobe updates stage both executables before bounded
replacement retries, then persist the local pair as explicit overrides so a
system-first preference cannot silently switch back to an older package copy.
WinGet-managed paths are updated through `winget upgrade`, except that a stale
WinGet Deno catalog falls back to the official stable app-managed installer.
Standalone yt-dlp, gallery-dl, and Deno use their own updater where supported;
standalone FFmpeg/FFprobe and aria2c remain manual-replacement cases.

The Discord bridge cancellation route is a runtime Local API feature and does not change release packaging or installer requirements.

Windows MinGW targets must ship `libgcc_s_seh-1.dll`, `libstdc++-6.dll`, and
`libwinpthread-1.dll` beside the executable. The CMake deployment helper copies
these from the active compiler directory for both Qt-SDK and vcpkg builds.

Active downloads use native OS sleep inhibition in the GUI and
headless/server/background builds. Linux builds link Qt D-Bus (enabled by
qtbase's Linux-only `dbus`
feature in the vcpkg manifest) for the logind/freedesktop inhibition services;
this is a runtime platform integration, not a newly bundled downloader
dependency.

The Local API cancellation endpoint, terminal webhook diagnostics, and
stopped/failed duplicate recovery are runtime contracts only. They require no
additional installer payloads, ports, or release-time configuration beyond the
existing localhost API/webhook integration.

This document describes how to build, package, and release the C++ version of LzyDownloader with auto-update support.

For coding-task documentation routing, start with `AGENTS.md`; load the
release details here only when changing build or packaging behavior.

Release smoke tests should also verify that a stale manually managed yt-dlp
executable produces an exact installed/latest update prompt.
The headless `TestDownloadManager` smoke test also runs a real slow probe
through the 45-second playlist watchdog: an ordinary URL must fall back to the
normal downloader, while an explicit playlist URL must remain terminal. Run it
with the normal headless suite before publishing a release.

## Public repository discoverability

The repository README is the primary public landing page. Keep its first
paragraph, release link, feature descriptions, platform support, and FAQ
accurate because they explain the project to both prospective users and search
engines. Repository settings should also use the following concise description:

> Free desktop video, audio, playlist, and gallery downloader powered by yt-dlp and gallery-dl.

Recommended GitHub topics are `video-downloader`, `audio-downloader`,
`playlist-downloader`, `gallery-downloader`, `yt-dlp`, `yt-dlp-gui`, `ffmpeg`,
`qt`, `cpp`, `windows`, `linux`, and `macos`. Apply these in the repository's
GitHub Settings; topics are repository metadata and cannot be set by a commit
in this checkout. Avoid keyword stuffing or claiming support that the current
yt-dlp/gallery-dl extractors do not provide.

Release titles and notes should state the user-visible value of each build and
link to the latest installer. Keep the Windows, Linux, and macOS asset names
descriptive and architecture-specific so search visitors can identify the
correct download quickly.

The approved branded preview is stored at `docs/assets/social-preview.png`.
Upload it manually in GitHub repository Settings -> Social preview; GitHub does
not automatically use an image merely because it exists in the repository.

## Prerequisites

1. **NSIS (Nullsoft Scriptable Install System)**
   - Download from: https://nsis.sourceforge.io/Download
   - Install to the standard Program Files (x86) location
   - Verify: `makensis /version` in PowerShell
   - GitHub Actions installs NSIS automatically on the Windows runner before invoking `build_release.py`.

2. **CMake & MSVC**
   - Required to build the C++ application. GitHub Actions uses the hosted Windows MSVC environment; local Windows builds should use an MSVC toolchain compatible with Qt 6.

3. **Qt 6**
   - Required for building the application. Release CI installs the pinned
     prebuilt Qt 6.12.1 desktop SDK with `jurplel/install-qt-action`, using
     `win64_msvc2022_64` on Windows, `linux_gcc_64` on Linux, and `clang_64` on macOS.
     CI pins the merged `aqtinstall` fix for Qt 6.11+'s flattened Windows
     repository layout until that fix is available in a PyPI release.
   - Qt setup runs before Python dependency setup because the Qt action manages
     its own interpreter internally. The workflow restores Python 3.11 and
     installs `yt-dlp` and `gallery-dl` with `python -m pip` afterward.
   - Local/source builds may use the vcpkg manifest; keep `vcpkg.json`
     synchronized with the app version before release and keep its
     `builtin-baseline` pinned for reproducible dependency resolution.

4. **Linux source-build packages (optional)**
   - The tag workflow uses the prebuilt Qt SDK and does not compile Qt or
     require the vcpkg Qt/XCB host packages. If vcpkg is used for a local
     Linux source build, install the compiler, Qt/XCB development, and archive
     packages required by that vcpkg revision.

5. **macOS Qt deployment (macOS release builds)**
   - GitHub Actions uses Qt 6's universal `clang_64` desktop package on both macOS runners. The archive contains x86_64 and arm64 support; each native runner produces its architecture-specific build and DMG.
   - `build_release.py` creates a native `.app` bundle, runs `macdeployqt`, embeds an ICNS icon, and packages a separate architecture-labelled DMG. If `hdiutil` reports `Resource busy`, DMG creation retries twice with short delays. These are unsigned unless a future signing/notarization workflow is configured.
   - The helper is native-only. Use `python build_release.py --target macos` inside the macOS VM to select the macOS path explicitly; `--target auto` remains the default and cross-OS targets are rejected.

6. **yt-dlp Nightly (release validation)**
   - Release automation installs the latest yt-dlp prerelease with `python -m pip install --pre --upgrade yt-dlp`; this keeps packaging validation aligned with current extractor/runtime changes. Verify low-quality warnings show title and source-link context in GUI smoke checks.
   - This is a build-validation dependency only. yt-dlp is not bundled by the release job; runtime executable provisioning remains governed by External Tools settings.

7. **Git & GitHub**
   - Repo: https://github.com/vincentwetzel/lzy-downloader
   - Must have access to create Releases

## Build Process

This project uses GitHub Actions as the normal release build environment. A
release-preparation task refreshes extractor lists, writes the changelog and
release notes, and prepares the commit and trigger-tag commands. Do not run
`build_release.py` locally as part of the normal release workflow; pushing a
unique `release-*` trigger tag starts the full-test gate and release matrix.
GitHub Actions publishes the three-part version in `VERSION` as the `v*` tag.
The workflow run number is retained only in Windows numeric file metadata.
Local builds and headless tests remain useful diagnostics, but they do not
replace the required release workflow checks.

Before preparing a release, review `CHANGELOG.md` and the maintained docs against the
implementation. Use `docs/SPEC.md` as the smoke-test contract, especially for
playlist fallback, cookie/aria2c recovery, media diagnostics, normalized
duplicate identity, replacement safety, audio-aware progress, thumbnail
remuxing, and compact one-bar rows. Also verify quiet native transfers recover
sizes from `formats`/`.part` data, Discord aggregate progress survives video/audio
handoff and stays below 100% until manager finalization, and queue/history snapshots remain responsive while the
latest state is flushed during shutdown.

### Step 0: Confirm the release checkout

Before running any release, extractor, Git, or packaging command, change into
the C++ application checkout. Do not run the workflow from the separate
Discord-bot or browser-extension checkout. Verify the repository using paths
and the origin URL that identify this checkout. The snippets in this guide use
runtime root discovery so they remain machine-independent. Before giving a
user release commands, inspect the active checkout with
`git rev-parse --show-toplevel`, verify the required files and origin, and put
that actual absolute root in every copy-pasteable command. Never pass
`<verified C++ repository root>` or another unresolved placeholder to the user.
Never send bare staging, commit, push, or tag commands.

```powershell
Set-Location (git rev-parse --show-toplevel)
$repoRoot = (git rev-parse --show-toplevel).Trim()
$origin = (git remote get-url origin).Trim()
if (-not (Test-Path .\CMakeLists.txt) -or
    -not (Test-Path .\.github\workflows\release.yml) -or
    $origin -notmatch '(?i)(^|[:/])vincentwetzel/lzy-downloader(?:\.git)?$') {
    throw "Wrong checkout for release preparation. Stop before running Git release commands."
}
Write-Host "Verified C++ release checkout: $repoRoot ($origin)"
```

Run this guard before refreshing extractors or running `git add`, `git commit`,
`git push`, or `git tag`. Include `Set-Location` and the guard in every
copy-pasteable release command block, including a tag block copied separately.
Guide examples discover the root at runtime; commands prepared for a user must
contain the verified literal root. Resolve other release-specific values such
as the patch version and trigger tag before handing over commands. Do not pass
the illustrative `release-YYYYMMDD-description` tag below literally; choose a
unique descriptive tag for the current release. If any repository check fails,
stop without running the following commands.

### Step 1: Update Extractor Lists

**IMPORTANT:** Before building a new release, you must refresh the extractor lists to ensure the application can handle the latest website changes.

Run the following from the verified C++ project root:

```powershell
Set-Location (git rev-parse --show-toplevel)
$repoRoot = (git rev-parse --show-toplevel).Trim()
$origin = (git remote get-url origin).Trim()
if ((Test-Path .\CMakeLists.txt) -and
    (Test-Path .\.github\workflows\release.yml) -and
    $origin -match '(?i)(^|[:/])vincentwetzel/lzy-downloader(?:\.git)?$') {
    Write-Host "Verified C++ release checkout: $repoRoot ($origin)"
    python ./tools/update_yt-dlp_extractors.py
    python ./tools/update_gallery-dl_extractors.py
} else {
    throw "Wrong checkout for release preparation. Stop before running release commands."
}
```
This will update `extractors_yt-dlp.json` and `extractors_gallery-dl.json`. Both scripts share `tools/extractor_utils.py` for domain parsing with precompiled regexes, are intentionally non-interactive, and should return directly to the shell when they finish.

### Step 2: Prepare Release Notes

For each new release, increment the PATCH component in `VERSION` by one before
preparing the release (for example, `1.2.56` becomes `1.2.57`). Change MAJOR
or MINOR only when the user requests it. Keep `vcpkg.json` `version-string`
synchronized with the new base. GitHub Actions uses the three-part version for
the app, installer, AppImage, DMGs, and published version tag. The workflow run
number stays in Windows numeric file metadata for traceability and does not
appear in the app or artifact names.

Keep `vcpkg.json` `version-string` aligned with the three-part `VERSION` base
and keep its `builtin-baseline` pinned to the intended vcpkg commit. Add the
release entry to `CHANGELOG.md` under `Unreleased` or the chosen dated heading.
Put the GitHub release body in `release-notes/<trigger-tag>.md` and title it
with the bumped three-part base; if absent, Actions creates a short generated
description.

The release builder rejects a public version that is not newer than the
newest numeric `v*` release tag. Manual `workflow_dispatch` validates without
publishing. Actions creates the matching version tag and release from the
commit referenced by the trigger tag.

**Release rule:** Do not manually rename the installer `.exe` to fix a version
mismatch. If an artifact version is wrong, fix the release inputs/scripts and
rebuild so the installer filename, Windows app version, and uninstall
`DisplayVersion` all match the generated release version.

### Step 3: GitHub Actions builds the release

Push the release commit and then a unique annotated `release-*` trigger tag as
described in [Release to GitHub](#release-to-github). The tag-triggered
workflow first runs the full reusable headless test suite, then invokes
`build_release.py` on GitHub-hosted Windows, Linux, Intel macOS, and Apple
Silicon macOS runners.

Windows and Linux release jobs install the same pinned prebuilt Qt 6.12.1 SDK
model used by macOS. This removes the source Qt build that previously consumed
most of the Windows job, avoids duplicate Debug dependency builds, and keeps
the release toolchain independent of vcpkg's removed `x-gha` cache backend.
Linux uses aqtinstall's explicit `linux_gcc_64` host architecture. This matches
the current Qt Linux repository metadata and avoids the obsolete `gcc_64` alias
being resolved as the unavailable `qt_base` package.

On each runner, the workflow:
- Deletes the existing `build-release/` directory to avoid stale DLL mismatches
- Refreshes both extractor JSON files
- Configures a Release build with CMake
- Builds the platform-native `LzyDownloader` executable and
  `LzyDownloaderBrowserHost` native-messaging host (and `LzyDownloader.app` on
  macOS)
- On Windows, runs `makensis` from `PATH` when available, otherwise the standard NSIS installation path, against `LzyDownloader.nsi` with `/DAPP_VERSION=<generated app version>` and `/DRELEASE_BUILD_DIR=build-release\Release`. If the repository variable `LZY_BROWSER_EXTENSION_ID` is configured with the final 32-character Store ID, the release builder passes it into the desktop build and installer for exact native-host registration; if unset, production registration remains disabled.
- The Windows installer finish page offers a checked-by-default option to launch `LzyDownloader.exe` after installation
- On Linux, stages a clean `build-release/AppDir` including both extractor
  catalogs beside the executable, caches linuxdeploy and its Qt plugin under
  `build-release/tooling/`, generates a linuxdeploy desktop file whose `Icon`
  matches the resized release PNG, and packages
  `build-release/LzyDownloader-<version>-x86_64.AppImage`
- On Linux, selects qmake from the Qt SDK that built the executable so
  linuxdeploy discovers the same Qt modules; the QtSql SQLite driver is
  included through the explicit QtSql module.
- On Linux, deploys the dynamic Qt libraries and SQLite plugin with
  linuxdeploy-plugin-qt; unused Qt SQL drivers are temporarily moved outside
  the scan so optional drivers cannot break the SQLite-only bundle.
  Platform-service libraries such as D-Bus are excluded from linuxdeploy's ELF
  scan.
- On macOS, places both extractor catalogs beside the app executable, runs
  `macdeployqt`, converts the release PNG into the bundle's ICNS icon, and emits
  `LzyDownloader-<version>-macos-x86_64.dmg` or
  `LzyDownloader-<version>-macos-arm64.dmg` according to the runner
  architecture. A transient `hdiutil` `Resource busy` error is retried twice
  before packaging fails.
- Linux packages the browser host into the AppImage; macOS places it inside the
  application bundle. When the installed application first launches, it
  registers Chrome/Chromium native messaging for the current user on that OS.
- The browser host is registered only when the production Chrome Web Store
  extension ID is supplied as release configuration. It must never be
  registered with a wildcard origin.
- Verify browser-companion protocol and registration changes against the
  separate browser-extension checkout before publishing. Local registration is
  for development only; the installer must receive the final 32-character
  extension ID through `LZY_BROWSER_EXTENSION_ID`.
- Qt SDK installation uses the action cache, and Linux release compilation uses
  a persistent ccache keyed by runner/toolchain inputs. Linux also selects Ninja
  when available to reduce build-graph overhead.

### Optional local validation

Local packaging is not required for a release. If a local build or test run is
specifically requested, use the repository tools below; local results do not
replace the tag-triggered GitHub Actions test gate and release build.

To run the Qt suite locally:

```powershell
python .\tests\run_headless_tests.py --build-dir build --config Release
```

The helper builds before CTest and stops on compilation failure, then runs
headless tests serially with Qt's `minimal` platform plugin, timestamped output,
and a final summary. Serial execution keeps Qt/plugin/process state isolated
between targets. Windows test targets receive the platform and Qt runtime DLLs
through the appropriate CMake deployment helper used by the application.
It stores failed names in `build/.lzy-test-suspects.json`; use `--suspects` to rerun
that cache before expanding to the full suite. For a GitHub Actions failure,
prefer native Windows for the Windows workflow, or use WSL/Linux with a
separate build directory; WSL cannot reproduce Windows-specific loader or heap
failures. Test locations and coverage are indexed in
`docs/FILE_MANIFEST.md` and `docs/SPEC.md`.

To package locally for troubleshooting only:

Use the canonical helper:
```powershell
python .\build_release.py
```

Do not manually rename generated installers. Manual CMake/NSIS commands are
only for diagnosing a packaging problem and are not the release procedure.

For Windows development builds, the checked-in `release` and `debug` presets
explicitly select the repository's expected Qt MinGW and Ninja locations.
Update those preset paths when using another Qt installation. Vcpkg builds
use `cmake/deploy_openssl_runtime.cmake` under a per-runtime-directory lock so
parallel builds do not partially overwrite the deployed Qt/OpenSSL plugin
tree. Direct-Qt builds use `cmake/deploy_qt_runtime.cmake`, which wraps
`windeployqt`, re-copies the configured Qt DLLs, and explicitly copies plugins
when the dependency scan is incomplete. Both paths deploy the OpenSSL runtime
DLLs (`libcrypto-3-x64.dll`, `libssl-3-x64.dll`) when available, and MinGW
builds copy the compiler runtime DLLs. Keep the deployed compression/runtime
dependencies that Qt ships with, including `zlib1.dll`, because
`Qt6Network.dll` depends on them on Windows. The
vcpkg manifest enables the specific Qt modules required by the application and
tests rather than Qt's default feature bundle. Keep the JPEG and PNG image
plugins enabled: Debug and deployed builds use them for Active Downloads and
Download History thumbnail decoding.

## Release to GitHub

GitHub Actions runs the full headless C++ test suite before building release
assets when a `release-*` tag is pushed. It uses the three-part version from
`VERSION` for the app and publishes the corresponding `vMAJOR.MINOR.PATCH`
tag. The workflow run number is retained in Windows file metadata. The
`.github/workflows/release.yml` workflow then runs `python build_release.py` on
`windows-2022`, `ubuntu-22.04`, `macos-15-intel` (Intel), and `macos-15`
(Apple Silicon). A final publish job uploads the Windows installer, Linux
AppImage, and both architecture-labelled macOS DMGs only when the test and all
platform build jobs succeed. If the matching release-notes file is absent, CI
creates a minimal fallback body before publication. Use `workflow_dispatch` to
run the test gate and matrix as a non-publishing validation.

### Repository directory guard (reference)

Run every release command from the C++ checkout, not the separate Discord-bot
checkout. Do not copy a local absolute path into this guide or into release
documentation. Before staging files, confirm the directory and repository
identity using repository-relative checks:

```powershell
git rev-parse --show-toplevel
Test-Path .\CMakeLists.txt
Test-Path .\.github\workflows\release.yml
```

The first command must print the current repository root, and both `Test-Path`
commands must return `True`. If `CMakeLists.txt` is missing, stop; do not run
`git add`, commit, or tag from that directory. The bot has its own Git history
and may already contain a tag with the same version number; tags must be
created in this C++ repository.

### Step 1: Commit Release Inputs

Before tagging, commit the synchronized release inputs:

```powershell
Set-Location (git rev-parse --show-toplevel)
$repoRoot = (git rev-parse --show-toplevel).Trim()
$origin = (git remote get-url origin).Trim()
if ((Test-Path .\CMakeLists.txt) -and
    (Test-Path .\.github\workflows\release.yml) -and
    $origin -match '(?i)(^|[:/])vincentwetzel/lzy-downloader(?:\.git)?$') {
    Write-Host "Verified C++ release checkout: $repoRoot ($origin)"
    git add VERSION CMakeLists.txt vcpkg.json CHANGELOG.md README.md UPDATE_AND_RELEASE.md docs/ AGENTS.md TODO.md .github/workflows/ build_release.py tools/ triplets/ LzyDownloader.nsi src/ui/LzyDownloader.desktop extractors_yt-dlp.json extractors_gallery-dl.json release-notes/
    git commit -m "Prepare release"
    git push origin HEAD
} else {
    throw "Wrong checkout for release preparation. Stop before running Git release commands."
}
```

The release-preparation handoff must include the verified checkout location
and guard in the same command block as the Git commands. Stop after presenting
the commands unless the user explicitly asks for repository mutation. Do not
create a tag before the synchronized release commit is available on the remote.

### Step 2: Create and Push a Git Tag

```powershell
Set-Location (git rev-parse --show-toplevel)
$repoRoot = (git rev-parse --show-toplevel).Trim()
$origin = (git remote get-url origin).Trim()
if ((Test-Path .\CMakeLists.txt) -and
    (Test-Path .\.github\workflows\release.yml) -and
    $origin -match '(?i)(^|[:/])vincentwetzel/lzy-downloader(?:\.git)?$') {
    Write-Host "Verified C++ release checkout: $repoRoot ($origin)"
    git tag -a release-YYYYMMDD-description -m "Start release build"
    git push origin release-YYYYMMDD-description
} else {
    throw "Wrong checkout for release preparation. Stop before running Git release commands."
}
```

Pushing the trigger tag starts the `Build and Release` workflow. Actions
publishes a version tag such as `v1.2.57`. Watch the full test
gate, all four platform build jobs, and the final publish job complete, then
verify the GitHub Release contains:

- `LzyDownloader-Setup-<version>.exe`
- `LzyDownloader-<version>-x86_64.AppImage`
- `LzyDownloader-<version>-macos-x86_64.dmg`
- `LzyDownloader-<version>-macos-arm64.dmg`
- `SHA256SUMS-<platform>-<architecture>.txt`

### Step 3: Manual GitHub Release Fallback

If all build jobs succeeded but the publish job did not, use that workflow
run's base version and run number to create the matching release manually at
https://github.com/vincentwetzel/lzy-downloader/releases:

1. Click "Create a new release"
2. **Tag version:** `v<MAJOR.MINOR.PATCH>`
3. **Release title:** `LzyDownloader <MAJOR.MINOR.PATCH>`
4. **Description:** Add release notes.
5. **Attach Assets:** Upload `LzyDownloader-Setup-<version>.exe`
   - Also attach `LzyDownloader-<version>-x86_64.AppImage` for Linux systems.
   - Attach the generated platform-specific `SHA256SUMS-*.txt` manifest and keep it alongside the matching release assets.
   - Also attach both architecture-labelled macOS DMGs.
6. Click "Publish release"

## Release Checklist

- [ ] Extractor lists updated (`extractors_yt-dlp.json`, `extractors_gallery-dl.json`)
- [ ] Extractor refresh scripts completed without prompts or manual keypresses
- [ ] `VERSION` PATCH is incremented by one for this release (unless a
      major/minor version change was requested)
- [ ] `vcpkg.json` `version-string` matches the `VERSION` base
- [ ] `vcpkg.json` `builtin-baseline` is pinned to the intended vcpkg commit
- [ ] `CHANGELOG.md` has the release notes under `[Unreleased]` or the chosen dated heading
- [ ] `release-notes/<trigger-tag>.md` contains the GitHub release description, if prepared
- [ ] SHA-256 manifest is attached for each release build job
- [ ] The release trigger tag is unique and uses the `release-*` prefix
- [ ] Active documentation matches the release behavior, including the README, API, architecture, settings, specification, manifest, coding standards, and release guides
- [ ] GitHub Actions generated one matching three-part app, installer, and release-tag version; Windows file metadata retains the workflow run number
- [ ] Tag-triggered GitHub Actions full headless test gate completed successfully
- [ ] Tag-triggered GitHub Actions release matrix and final publish job completed successfully
- [ ] Slow playlist-probe smoke test passed: ordinary URLs download through the fallback and explicit playlist URLs fail without a direct-download start
- [ ] NSIS installer tested (install/uninstall preserves `%LOCALAPPDATA%\LzyDownloader\settings.ini`, `download_archive.db`, `downloads_backup.json`, `download_history.json`, and log files)
- [ ] NSIS installer finish-page launch option starts `LzyDownloader.exe` when left checked and does not start it when cleared
- [ ] Clean Windows install tested for HTTPS update checks (Qt TLS backend loads with `libcrypto-3-x64.dll` and `libssl-3-x64.dll` beside `LzyDownloader.exe`)
- [ ] Windows MinGW packaging validation passes with `libgcc_s_seh-1.dll`, `libstdc++-6.dll`, and `libwinpthread-1.dll` beside `LzyDownloader.exe`; packaging fails when any required runtime is absent
- [ ] Windows active-download sleep inhibition verified through completion, cancellation, and shutdown; the system may stay awake while the display remains eligible for normal power-off
- [ ] Application update tested with active and queued downloads; queue/history state is saved and downloader/helper processes are stopped before installer launch
- [ ] Application update tested with clipboard auto-paste/enqueue enabled; hover or clipboard events are deferred during the update check/prompt/handoff and a cancelled update replays the latest deferred action after startup setup
- [ ] Silent application update verified to relaunch the freshly installed `LzyDownloader.exe` after NSIS completes
- [ ] Intel and Apple Silicon DMGs mount and launch with deployed Qt plugins and the SQLite driver
- [ ] Both macOS DMGs contain `extractors_yt-dlp.json` and `extractors_gallery-dl.json` beside `LzyDownloader` and Supported Sites loads the bundled catalogs
- [ ] Launch the macOS app from Finder and confirm External Tools detects Homebrew binaries in the standard Intel and Apple Silicon prefixes
- [ ] Ubuntu apt setup requests administrator authorization through PolicyKit when available and the installed tools appear after refresh
- [ ] macOS updater selects only the matching architecture DMG and opens it in Finder for installation
- [ ] Timestamped logging verified under each platform's application-local data root
- [ ] Log retention verified (startup cleanup keeps only the 5 most recent logs)
- [ ] Temporary-root reconciliation verified (orphan UUID folders are removed asynchronously while stopped/failed IDs, symlinks, non-UUID folders, and the shared root are preserved)
- [ ] aria2c recovery verified (transient exit codes or a missing expected temporary media output fall back once to native yt-dlp, stale `.info.json` sidecars are removed, and `.part` files remain)
- [ ] Livestream skipped-fragment warnings with a non-empty final media file still reach sorting/finalization; empty or invalid outputs remain failed, and Discord remains at “Finalizing” until the manager's terminal result
- [ ] GitHub release published with Windows installer, Linux AppImage, and both macOS DMG assets
- [ ] `release-*` trigger tag pushed and the `Build and Release` GitHub Actions workflow attached all platform assets to its generated `vMAJOR.MINOR.PATCH` release
- [ ] Browser companion registration verified with the exact production extension ID on Windows, Linux, and macOS; Linux AppImage registration uses a persistent wrapper
- [ ] Queue and Download History persistence verified on a slow filesystem: normal progress/completion remains responsive, writes coalesce to the newest snapshot, and orderly shutdown flushes the final queue state without a live worker thread

## Application Data Locations

The application stores user data below the platform-specific
`QStandardPaths::AppLocalDataLocation` root:

| Platform | Application-local data root |
|------|------|
| Windows | `%LOCALAPPDATA%\LzyDownloader` |
| Linux | `$XDG_DATA_HOME/LzyDownloader` or `~/.local/share/LzyDownloader` |
| macOS | `~/Library/Application Support/LzyDownloader` |

| File | Relative path below the root |
|------|------|
| Settings | `settings.ini` |
| Archive | `download_archive.db` |
| Queue Backup | `downloads_backup.json` |
| Download History cache | `download_history.json` |
| Local API token | `api_token.txt` |
| Logs | `LzyDownloader_YYYY-MM-dd_HH-mm-ss.log` |

The Local API also accepts `override_archive: true` on intentional automation re-downloads; verify the Discord bridge and C++ executable are updated together so this confirmation reaches the queue manager.

GUI and server/headless/background modes share the settings, archive, queue
backup, and Local API token under the application-local data root. A GUI launch
activates the existing coordinator and shows its current queue while downloads
continue. Server/headless/background logs are isolated under the root's
`Server/` subfolder. Each launch creates a fresh timestamped log; startup
cleanup keeps only the five most recent logs.

**Important:** The NSIS installer must NOT overwrite `settings.ini`,
`download_archive.db`, `downloads_backup.json`, `download_history.json`,
`api_token.txt`, or log files. These are stored in user data directories, not
the installation directory.
