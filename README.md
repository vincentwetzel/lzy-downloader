# LzyDownloader — Free Video Downloader and yt-dlp GUI

[![C++ Tests](https://github.com/vincentwetzel/lzy-downloader/actions/workflows/tests.yml/badge.svg)](https://github.com/vincentwetzel/lzy-downloader/actions/workflows/tests.yml)
[![Build and Release](https://github.com/vincentwetzel/lzy-downloader/actions/workflows/release.yml/badge.svg)](https://github.com/vincentwetzel/lzy-downloader/actions/workflows/release.yml)
[![Latest Release](https://img.shields.io/github/v/release/vincentwetzel/lzy-downloader?display_name=tag)](https://github.com/vincentwetzel/lzy-downloader/releases/latest)

LzyDownloader is a free desktop **video downloader, audio downloader, playlist
downloader, and gallery downloader** powered by [yt-dlp](https://github.com/yt-dlp/yt-dlp),
[gallery-dl](https://github.com/mikf/gallery-dl), and FFmpeg. It provides a native
Qt 6 GUI for downloading supported online media URLs, extracting audio, saving
playlists, embedding metadata and thumbnails, and managing concurrent downloads.

Windows, Linux, and macOS are first-class supported desktop targets, with
native release packaging for each. LzyDownloader is built in C++20 and is designed as a practical
yt-dlp GUI for people who want queue management, resumable downloads, quality
controls, and clear progress diagnostics without working at a command prompt.

**[Download the latest LzyDownloader release](https://github.com/vincentwetzel/lzy-downloader/releases/latest)** ·
[View the source code](https://github.com/vincentwetzel/lzy-downloader) ·
[Report a bug](https://github.com/vincentwetzel/lzy-downloader/issues/new/choose)

The current C++ release line is 1.2.x. See [CHANGELOG.md](CHANGELOG.md) for
recent changes and [UPDATE_AND_RELEASE.md](UPDATE_AND_RELEASE.md) for the
maintainer release workflow.

## What is LzyDownloader?

LzyDownloader is a native desktop alternative to command-line yt-dlp workflows.
Paste a supported media URL, choose video or audio options, and let the queue
handle extraction, downloading, FFmpeg post-processing, verification, and final
file organization. Because site support comes from yt-dlp and gallery-dl, the
application can work with the broad range of extractors maintained by those
projects instead of hardcoding behavior for individual websites.

Common uses include:

- Downloading online videos for offline viewing
- Extracting audio as MP3, M4A, Opus, or another configured format
- Downloading a complete playlist or a selected range of playlist items
- Saving supported image galleries through gallery-dl
- Organizing downloaded media into folders and embedding titles, artists, and artwork
- Running downloads through the optional localhost API or Discord bridge
- Sending the current browser tab through the optional Chrome browser companion

For remote Discord control, see the companion [LzyDownloader Discord
Bridge](https://github.com/vincentwetzel/lzy-downloader-discord-bot), a Python
bot that connects to the desktop app's authenticated local API.

![LzyDownloader social preview showing the cross-platform yt-dlp GUI](docs/assets/social-preview.png)

*LzyDownloader is a cross-platform video and audio downloader GUI for yt-dlp.*

![LzyDownloader Windows interface showing video downloads and sorting rules](docs/assets/screenshots/lzydownloader-interface.png)

*LzyDownloader's native Qt interface for starting downloads, configuring
playlist behavior, and organizing downloaded media.*

## Features

Thumbnail sidecars left by yt-dlp are remuxed as attached artwork by the
existing FFmpeg post-processing path before temporary cleanup when the selected
container supports attached pictures. If the sidecar is missing, unusable, or
the container cannot carry an attached picture (such as Ogg Opus), the normal
download remains valid without embedded artwork.

The downloader keeps actionable diagnostics through transfer and
post-processing. A printed yt-dlp final path is not treated as proof of valid
media: missing fragments, empty data blocks, invalid headers, and invalid
input are reported as incomplete-transfer failures before metadata embedding.

- 🎬 **Download Video & Audio** — Support for YouTube, TikTok, Instagram, and 1000+ other sites via yt-dlp
- 🎵 **Audio Extraction** — Extract audio as MP3, M4A, opus, or other formats
- 📋 **Playlist Support** - Download entire playlists, search results, only the first item, or a selected range of expanded playlist entries
- 🔢 **Playlist Filename Prefixes** - Audio playlist files use zero-padded index prefixes by default (for example, `01 - Title.opus`), with an explicit opt-out in Download Options
- 🖼️ **Gallery Support** — Download image galleries from supported sites (e.g., Instagram, Twitter) via `gallery-dl`; eligible video/audio and gallery requests can pivot once to the alternate supported extractor based on tool diagnostics
- 🎨 **Advanced Settings** — Quality selection, format filtering, SponsorBlock integration, metadata embedding
- 🎛️ **Runtime Format Selection** — Optionally prompt for specific video/audio qualities on every download, supporting multiple simultaneous format selections for the same media
- 🔄 **App Updates** — Checks validated GitHub Releases for newer installers, saves unfinished downloads, stops downloader processes, and automatically restarts the app after installation
- 🔌 **Local API** — Optional localhost API for trusted local integrations such as Discord bots and the browser companion
- 📊 **Concurrent Downloads** — Queue and manage multiple downloads simultaneously
- 🚦 **Live Shared Rate Limit** — Apply one HTTP/HTTPS transfer cap across active downloads and adjust it without restarting them
- 🌙 **Sleep Prevention** — Prevents system idle sleep while downloads, post-processing, or finalization are active in GUI and non-interactive server/headless/background modes; the display may still turn off normally
- 📌 **Compact Footer Status** — Download counters and current speed share the footer's first row, with the exit-after-downloads switch at the far right
- ⏸️ **Pause & Resume** — Stop downloads while preserving partial `.part` files for resume, with explicit cleanup actions for discarded temporary data
- 🧰 **External Binaries Manager** — Detect, version-check, install, and update `yt-dlp`, `gallery-dl`, `ffmpeg`, `ffprobe`, `aria2c`, and `deno` from inside the app, with version-aware local `bin` discovery, package-manager-aware commands, wrapped command previews, exact installed/latest update warnings, persistent prompts for manually managed tools, SHA-256 checks when available, and cancellable install/update logs. Fresh interactive installs use guided system-first/app-managed-first setup with optional-tool provisioning; a WinGet-managed Deno install can fall back to the official stable installer when the catalog lags upstream.
- 🛡️ **Recovery Diagnostics** — Distinguishes incomplete media and critical extractor failures from recoverable post-processing warnings, even when yt-dlp printed a final path
- 🎚️ **Media-Aware Quality Warnings** — Video-resolution warnings apply only to video downloads; audio extraction remains audio-labeled even when yt-dlp transfers a combined video/audio source
- 🔗 **Useful Quality Warnings** — Low-quality video warnings include the media title and a clickable source link when the URL is complete
- 🖼️ **Thumbnail Embedding** — Automatic thumbnail download, bounded preview loading, and embedding for videos and audio
- 🌐 **Browser Cookies** — Video, audio, and gallery downloads start without browser cookies and retry once with the selected browser's cookies only when the extractor reports an authentication requirement. Metadata-only playlist probes may use browser cookies to identify authenticated playlists.
- 🧩 **Cross-platform Chrome Browser Companion** — The optional extension can enqueue the active
  tab with request-scoped cookies, show only its own jobs, and request
  cancellation through the installed native-messaging host on Windows, Linux,
  and macOS.
- 📂 **Smart Sorting** — Automatically organize downloads into subfolders based on uploader, playlist, date, or custom patterns
- 🛡️ **Duplicate-safe retries** — Equivalent source URLs share a normalized media identity, preventing duplicate queue/retry jobs without adding site-specific downloader behavior
- 🔁 **Terminal retry recovery** — Explicit API re-downloads can replace matching restored stopped/failed jobs, while genuinely paused downloads remain protected
- 📈 **Transfer progress recovery** — Downloads recover stream sizes from yt-dlp format metadata and use native yt-dlp/aria2 progress output without trusting misleading logical `.part`-file lengths
- ⚡ **Responsive processing** — Downloader workers, metadata embedding, finalization, thumbnail loading, temporary-file checks, and history/queue-backup writes stay off the GUI thread; row rendering coalesces high-frequency progress updates
- 📊 **Single-bar progress display** — Active download rows keep progress focused on the current transfer or processing stage without a secondary aggregate bar
- 🤖 **Stable Discord progress** — The bridge uses backend aggregate progress for multi-stream jobs, shows finalization below 100%, and marks completion only after the manager finishes post-processing and moving the file
- 🧱 **Safe destination replacement** — Intentional re-downloads preserve the existing completed file until the verified replacement is in place; failed replacements leave the old file recoverable

## Installation

### Windows (Recommended)

Download the latest installer from [Releases](https://github.com/vincentwetzel/lzy-downloader/releases):

1. Download `LzyDownloader-Setup-X.X.X.exe`
2. Run the installer
3. On the final installer page, leave “Launch LzyDownloader” checked to start the app immediately, or launch it later from the Start Menu or desktop shortcut

Release assets include a platform-specific `SHA256SUMS-*.txt` file. Verify the
checksum for the installer or package before running it. On Windows, use
`Get-FileHash .\LzyDownloader-Setup-X.X.X.exe -Algorithm SHA256`; on Linux use
`sha256sum LzyDownloader-X.X.X-x86_64.AppImage`; and on macOS use
`shasum -a 256 LzyDownloader-X.X.X-macos-*.dmg`. Compare the result with the
matching release manifest.

### From Source

Requires CMake, a C++20 compatible compiler, Qt 6, and Ninja. The checked-in
presets provide OS-neutral build-type and generator settings; release builds
deploy the Qt platform/runtime and the platform's required runtime libraries.

The repository includes a `vcpkg.json` manifest for source builds with a pinned `builtin-baseline` for reproducible dependency resolution. The manifest enables only the Qt modules used by the application and tests (`concurrent`, `gui`, `network`, `sql-sqlite`, `testlib`, and `widgets`), the Qt JPEG/PNG image plugins used by thumbnails and history, plus Qt D-Bus on Linux for idle-sleep inhibition. The checked-in `CMakePresets.json` files are OS-neutral Ninja convenience presets; make Qt discoverable through the platform package manager or `CMAKE_PREFIX_PATH`, and provide `VCPKG_ROOT` plus `-DCMAKE_TOOLCHAIN_FILE` when using vcpkg.

```bash
# Clone the repo
git clone https://github.com/vincentwetzel/LzyDownloader.git
cd LzyDownloader

# Configure and build with the checked-in preset
cmake --preset release
cmake --build build --config Release
```

Example manual configure command:

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"
cmake --build build --config Release
```

For local debugging on a supported desktop OS, use the checked-in `debug`
preset. It writes to `build-debug` and uses Ninja; provide the platform's Qt
location through `CMAKE_PREFIX_PATH` and pass the vcpkg toolchain explicitly if
you use vcpkg.

The VS Code task `CMake: Configure Debug` runs
`tools/configure_debug.ps1`, which checks for incomplete compiler metadata and
automatically selects a fresh configure when recovery is needed, including
when the existing cache uses a generator other than Ninja.

```bash
cmake --preset debug
cmake --build --preset debug
```

If CMake reports a manifest-mode mismatch or `No known features for CXX
compiler`, the generated `build-debug` directory contains stale or incomplete
compiler metadata. Run `cmake --fresh --preset debug` once (or use the VS Code
task **CMake: Fresh Configure Debug**), then run the normal build command again.

Windows builds copy Qt runtime plugins into their Qt category directories and
copy runtime DLLs through a post-build
CMake deployment helper. Vcpkg builds use the locked plugin/OpenSSL helper;
direct-Qt builds wrap `windeployqt` and add explicit Qt DLL/plugin fallback
copies when its dependency scan is incomplete. This keeps local application
and test binaries self-contained. MinGW builds also expose the compiler's
sibling `bin` directory to compiler subprocesses, and Qt's optional
compiler-predefines probe is disabled
because it is not needed by this project and can fail when MinGW is launched
through libuv-based tooling.

### Testing

Qt test sources and fixtures live in the top-level `tests/` directory. CMake
registers each test executable with CTest. The suite covers argument building,
downloads, recovery, persistence, API behavior, sorting, UI, and end-to-end
flows.

For headless Windows and CI runs, the helper configures a missing build tree,
builds the test-target aggregate once, and runs CTest serially. It does not build
the desktop app or browser host as part of test setup. A build failure stops
before tests start. Opaque test failures receive direct-executable diagnostics
without rerunning CTest. Visual Studio builds use one MSBuild project worker to
avoid concurrent vcpkg writes. The runner selects Qt's `minimal` platform and
derives vcpkg integration from the CMake cache:

```bash
python tests/run_headless_tests.py --build-dir build --config Release
```

Run the helper once for a normal full validation; it performs the build and
CTest pass itself. To build and run one focused test without building every
test target, use:

```bash
python tests/run_headless_tests.py --build-dir build --config Release --test TestDownloadHistoryThumbnails
```

Repeat `--test NAME` for additional focused targets. `--suspects` reruns only
tests recorded as failing by the previous run, after building the test-target
aggregate. `--no-build` skips the build when the existing tree already contains
the required test executables. The default suspects cache is
`build/.lzy-test-suspects.json`.

For GitHub Actions failures, reproduce the failing target locally before
changing CI configuration. Use a separate Windows or WSL build directory,
run the target serially with verbose CTest output, and run the full suite after
the focused test passes. If CTest suppresses output, run the test executable
directly with `-v2` to expose native loader/runtime errors. Workflow edits are
reserved for failures shown to be specific to CI setup or orchestration.

Current coverage includes argument construction (including aria2c retry policy), audio artwork normalization, progress parsing and asynchronous size recovery, browser-cookie recovery, authenticated playlist probe/retry and Playlist Logic modes, queue-backup status/field persistence and malformed-entry filtering, coalesced completion saves, protected temporary-directory root fallback and ownership cleanup, negative aria2c recovery boundaries, archive normalization, configuration defaults/reset cleanup, Local API auth/enqueue behavior, process binary-resolution caching and explicit/WinGet discovery, URL validation, sorting sanitization, playlist range selection, the single-bar download widget and compact External Binaries scroll layout, and a local end-to-end download fixture.

### Release Checklist

Before building a release, keep all release metadata in sync:

First open PowerShell in the C++ checkout, not the separate Discord-bot or
browser-extension checkout, and verify the repository before running release
commands:

```powershell
git rev-parse --show-toplevel
Test-Path .\CMakeLists.txt
Test-Path .\.github\workflows\release.yml
```

The first command must identify the C++ repository root and both path checks
must return `True`.

- `VERSION` is the app's `MAJOR.MINOR.PATCH` base. Increment PATCH by one for
  each new release and keep `vcpkg.json`'s three-part base synchronized; change
  MAJOR or MINOR only when requested. `builtin-baseline` remains pinned to the
  intended vcpkg commit. Local builds and releases use the three-part base
  version. GitHub Actions keeps its workflow run number in Windows numeric file
  metadata for build traceability.
- To release, increment PATCH by one, then push a unique `release-*` trigger tag.
  GitHub Actions builds the full suite and platform packages, then publishes
  the `vMAJOR.MINOR.PATCH` version tag and release. The
  workflow runs `build_release.py` on Windows,
  Linux, Intel macOS, and Apple Silicon only after the full headless C++ test
  suite passes. Local `build_release.py` runs are optional diagnostics only.
- The release builder remains native-only: GitHub Actions selects the platform
  runner and packaging path for each artifact. Its `--target` options are for
  explicitly requested local diagnostics, not the normal release procedure.
- Windows GitHub Actions installs NSIS before packaging; local NSIS setup is
  only relevant to explicitly requested packaging diagnostics.
- Windows and Linux GitHub Actions install the pinned prebuilt Qt 6.12.1 SDK
  (`win64_msvc2022_64` and `linux_gcc_64`) instead of compiling Qt through vcpkg;
  macOS uses the matching `clang_64` SDK.
- Python dependencies are installed after Qt setup with the restored Python
  3.11 interpreter because `install-qt-action` manages an internal Python
  environment while installing the SDK.
- macOS CI builds separate Intel (`macos-15-intel`) and Apple Silicon (`macos-15`) app bundles from Qt's universal `clang_64` archive, deploys Qt with `macdeployqt`, and packages `LzyDownloader-<version>-macos-x86_64.dmg` plus `LzyDownloader-<version>-macos-arm64.dmg`.
- Release automation installs yt-dlp from its prerelease/nightly channel (`pip install --pre --upgrade yt-dlp`) so extractor/runtime changes are exercised before packaging.
- Linux AppImage packaging uses qmake from the same prebuilt Qt SDK that built
  the executable when invoking linuxdeploy, including QtSql's SQLite plugin
  discovery; unused Qt SQL drivers are moved outside the deployment scan.
- Linux release builds use a persistent ccache, and the pinned Qt SDK is cached
  by `install-qt-action` between compatible GitHub Actions runs; Ninja is used
  when available for the Linux compilation graph.
- If a trigger-tag-matched `release-notes/<tag>.md` file is absent, CI creates a minimal fallback release body so GitHub Release publication does not emit a missing-file warning.
- The workflow also supports `workflow_dispatch` validation runs; release assets are published only when the workflow was started by a `release-*` trigger tag and every test and platform build job passed.
- Each tag release includes a platform-specific `SHA256SUMS-*.txt` manifest beside the packaged installer, AppImage, or DMG.
- Local Linux source builds that choose vcpkg still need the development
  packages required by that vcpkg revision; they are not release-runtime
  dependencies.
- `LzyDownloader.nsi` must not contain stale hardcoded version examples or installer metadata; pass the generated release version with `makensis /DAPP_VERSION=<version> /DRELEASE_BUILD_DIR=build-release\Release LzyDownloader.nsi` when building manually.
- `CHANGELOG.md` release notes may remain under `[Unreleased]` until the generated version is known.
- The normal release workflow is release preparation followed by pushing the
  release commit and a unique `release-*` trigger tag. Pushing the tag starts
  `.github/workflows/release.yml`, which first runs the full headless C++ test
  suite, then builds the Windows installer, Linux AppImage, and
  Intel/Apple-Silicon macOS DMGs using the three-part version in `VERSION`. A
  final job creates the matching `vMAJOR.MINOR.PATCH` tag and attaches
  artifacts to that GitHub Release only after all builds pass; local packaging
  is optional diagnostics only.

## Usage

1. **Launch the app** (`LzyDownloader.exe`)
2. **Enter a URL** in the "Start Download" tab
3. **Configure options** (quality, format, playlist behavior, SponsorBlock, etc.)
4. **Click Download** to start
5. **Monitor progress** in the "Active Downloads" tab
6. **Find completed files** in your configured output folder

When playlist handling is set to `Ask`, detected playlists can be queued entirely, reduced to the first item, cancelled, or narrowed with **Download Part...**. The partial playlist dialog accepts ranges such as `1-5, 8, 11-13` and keeps the range text synchronized with individual item checkboxes.

## Configuration

All settings are saved to the application-local data directory and persist
between sessions: `%LOCALAPPDATA%\LzyDownloader` on Windows,
`$XDG_DATA_HOME/LzyDownloader` (or `~/.local/share/LzyDownloader`) on Linux,
and `~/Library/Application Support/LzyDownloader` on macOS. GUI and
`--server`/`--headless`/`--background` launches share this same preferences
file, so folders, binary paths, templates, cookies, codecs, and related
choices stay in sync. The app uses a Qt-native `QSettings` INI layout.
The archive database (`download_archive.db`) tracks duplicate-safe completed
media, while the Download History tab keeps the latest 500 entries in the
ordered `download_history.json` file, most recently added first. Routine
queue-backup and history-cache writes are atomic and coalesced in the background.
Orderly shutdown waits for the final queue snapshot before exit.

- **Output folder** — Where completed downloads are saved
- **Temporary folder** — Where downloads are cached during progress
- **Quality/Format** — Video/audio codec and quality preferences
- **Output templates** — Type-specific video/audio templates inherit the shared default when blank and are validated with `yt-dlp` before saving
- **Metadata** — Embed titles, artists, and thumbnails
- **SponsorBlock** — Automatically skip sponsored segments
- **Browser Cookies** - Select a browser for authentication retries; video/audio downloads use it after yt-dlp reports sign-in, age-verification, membership, CAPTCHA, or an authentication-related empty-media response. Gallery downloads use it after gallery-dl reports an explicit login, authentication, 401, or cookie requirement. Metadata-only playlist probes may use the selected browser cookies to identify authenticated playlists.
- **Livestream replays** - Completed livestreams are detected from yt-dlp `live_status` metadata and downloaded as archived media; active/upcoming streams keep native wait and Finish Now behavior
- **Download History links** - Valid HTTP/HTTPS source URLs are keyboard-accessible links; malformed or incomplete values remain plain text
- **Queue previews** - Queued rows begin loading supplied remote thumbnails immediately, newly queued interactive rows are revealed in Active Downloads, and long titles wrap within narrow windows so row actions remain reachable
- **Download controls** - Active rows use **Stop** to preserve partial files for resume; destructive temporary-file removal remains an explicit cleanup action
- **Single download coordinator** - GUI and server/headless/background launches share one queue, worker owner, and Active Downloads view; older active releases are blocked from creating a competing owner during upgrades
- **Playlist audio filenames** - Playlist audio downloads are prefixed with zero-padded indices by default; change `Download Options -> Prefix playlist indices` to disable this behavior
- **Local API** - Enable a localhost-only API server from Advanced Settings -> Configuration
- **Binary management** - Choose app-managed-first or system-first resolution and configure launch, daily, or weekly automatic updates for app-managed tools in Advanced Settings -> External Tools. Options marked **(Recommended)** install a private copy in the platform app-data `bin` folder; package-manager choices remain explicit alternatives and update through their manager. Explicit Browse selections and completed local installs remain selected regardless of preference. Windows FFmpeg updates install and retain both `ffmpeg.exe` and `ffprobe.exe` together. On Linux, system FFmpeg update checks follow apt, DNF, or Pacman package candidates; users can update the system package or switch to an app-managed FFmpeg/FFprobe pair. The app-managed Linux build is for x86_64 and requires `curl`, `python3`, and `tar`. Linux apt installs request administrator authorization through PolicyKit when available. macOS discovery checks standard Homebrew and MacPorts locations even when the app starts from Finder with a limited `PATH`. If startup finds missing or outdated tools, one **Set Up Required Tools** checklist distinguishes fresh installs from existing-binary upgrades and offers **Update All** for supported automatic actions.
- **Linux AppImage updates** - The in-app updater replaces the AppImage that was launched, in its current location, and relaunches it. The containing folder must be writable by the current user.

### Local API

When enabled in the GUI, or when launched with `--server`, `--headless`, or `--background`, LzyDownloader listens only on `127.0.0.1:<local_api_port>` (default `8765`). The port is configurable from Advanced Settings → Configuration and is published in the app-local `api_port.txt` discovery file. All launch modes attach to one coordinator and use its app-local `api_token.txt`. Requests must send the token as a Bearer token.
Opening the GUI while a Discord/headless download is active activates that
existing coordinator instead of starting a second queue owner. During an
upgrade, if the existing process is an older release without coordinator
handoff support, the new process exits rather than competing for the API port,
SQLite archive, or queue backup.

Equivalent URLs are deduplicated using normalized media identity across queued, active, paused, retried, and archived states. Disk-full diagnostics are terminal failures, and explicit replacement of an existing destination preserves the old file until the new verified output is in place.

- `POST /enqueue` with JSON body `{"url":"https://...","type":"video","id":"optional-stable-job-id","override_archive":true}` queues a download using non-interactive defaults. `type` is optional and may be `video`, `audio`, or `gallery`; omitted requests default to `video`. `id` is optional; when omitted, the app generates a UUID. `override_archive` is optional and may also be supplied under `options`; it must be explicitly true for an intentional re-download.
- `POST /cancel` with JSON body `{"job_id":"..."}` requests cancellation of a tracked queued or active job. The endpoint uses the same bearer token and returns `404` for an unknown job ID.
- `GET /status` returns current tracked jobs, including progress fields when available.
- Browser-companion requests use a stable local client ID for scoped status and
  cancellation. Optional browser-session cookies arrive through the native
  host as a short-lived local cookie file and are never stored in queue backups.
- Requests are bounded and validated; malformed request lines, oversized payloads, invalid Host headers, or untrusted browser origins are rejected.
- **Webhook Outbound**: The application automatically emits real-time HTTP POST JSON payloads to `http://127.0.0.1:8766/webhook` whenever download status, progress, speed, or ETA changes. Payloads are throttled to 1.5 seconds, sanitize long or multi-line status strings, preserve terminal completion/cancellation state for local bridge clients, include `parent_id` mapping to track playlist child items, carry `overall_progress` for multi-stream jobs when available, report non-interactive validation/duplicate/missing-binary/runtime/terminal failures with an `error` diagnostic—including rejection while another metadata request is pending—and clean up bounded network replies through the owning window context.

Automation can also launch the platform-native executable (`LzyDownloader.exe`
on Windows) with `--background <url>`, `--server <url>`, or `--headless <url>`
to enqueue a direct URL without showing blocking prompt dialogs.
GUI and server/headless/background launches share the coordinator's queue backup
and API token; user preferences remain in the main `settings.ini`.

The Chrome companion is a separate project. Local development requires
registering its native host with the companion project's cross-platform helper.
Release packages register the host on first launch only when the exact Chrome
Web Store extension ID is supplied to the release build; a wildcard origin is
never accepted. The host supports versioned `ping`, `enqueue`, `status`, and
`cancel` messages over Chrome's length-prefixed stdio protocol.

Extractor-list refresh scripts are non-interactive and live under `tools/`, so release automation can run `tools/update_yt-dlp_extractors.py` and `tools/update_gallery-dl_extractors.py` without waiting for a final keypress. They write the generated extractor JSON files to the repository root because those files are bundled runtime assets.

Temporary downloads are isolated in per-download UUID folders under the shared temporary-root resolver: the configured temporary directory, `<completed_downloads_directory>/temp_downloads`, or the operating-system temp directory under `LzyDownloader` when neither setting is available. Terminal finalization removes the guarded UUID folder on terminal output or final-destination failures, while stopped and failed downloads retain their partial data for resume or manual cleanup. After queue restoration, an asynchronous startup sweep removes only unprotected direct-child UUID folders; restored stopped/failed IDs, non-UUID folders, symlinks, and the shared root are preserved. Playlist expansion checks reuse the full yt-dlp command configuration without creating transfer-only UUID folders.

When aria2c is enabled for an ordinary non-livestream download, the app uses bounded retries and a conservative per-server connection limit. Transient exit codes 2, 5, 6, and 29; exit code 1 with the recognized remote EOF or Windows unreachable-network diagnostic; or a missing expected media `.part` file can trigger one delayed retry through yt-dlp's native downloader. An aria2c code 22 with an unsuccessful HTTP 403 response first retries once with aria2c after clearing stale `.info.json` metadata; if the 403 repeats, it falls back once to yt-dlp's native downloader. Recovery preserves media `.part` files and reports its stage in the queue row.

## Frequently Asked Questions

### Is LzyDownloader a YouTube downloader?

LzyDownloader is a general-purpose yt-dlp GUI. It accepts URLs supported by
yt-dlp rather than implementing a separate downloader for one website. YouTube
and many other extractors are supported according to the capabilities and
current compatibility of the installed yt-dlp version.

### Can LzyDownloader download audio?

Yes. Audio downloads can extract MP3, M4A, Opus, or another configured format.
The application can embed title, artist, album, and thumbnail metadata after
FFmpeg finishes processing the download. Audio artwork is preserved intact;
obvious symmetric borders around centered square artwork are removed
automatically when detected. Detection samples complete candidate border
edges and leaves ambiguous or genuinely landscape artwork unchanged.

### Can it download playlists?

Yes. Playlist and search-shaped URLs are expanded into separate queue items and
can include every item, the first item, or a selected range. If an ordinary URL
has a transient probe failure, its fallback remains a single-item download.
The Start tab's **Playlist Logic** setting controls whether the app asks what
to queue, adds every playlist entry without prompting, or selects one entry
from a playlist-only URL.
Audio playlist filenames can include zero-padded playlist indices so the result
remains ordered in music players and file browsers.

### Is LzyDownloader available for Windows, Linux, and macOS?

Yes. The release workflow produces a Windows installer, a Linux AppImage, and
architecture-labelled macOS DMGs when those platform builds are published.
Building from source requires CMake, Qt 6, Ninja, and a C++20 compiler.

### Does it require yt-dlp and FFmpeg?

Yes. Video/audio downloads need `yt-dlp`, FFmpeg, FFprobe, and Deno. Gallery
downloads need `gallery-dl`, FFmpeg, and FFprobe. `gallery-dl` is only needed
if you download image galleries; `aria2c` is an optional transfer accelerator.
The External Tools page can discover, configure, install, and update these
tools, and Supported Sites points out missing gallery tools before you start a
gallery download.

## Architecture

### Current download behavior

Playlist probing is asynchronous: search-shaped URLs use flat extraction and
become separate queue rows; ordinary URLs recover from transient probe failures
through a single-item fallback, while explicit playlist/search URLs and missing
tools fail visibly. Livestream state comes from extractor metadata or explicit
wait options, not URL/title words. Incomplete media is rejected before metadata
embedding, and accurate cuts re-encode audio with bounded post-processing.

See [docs/FILE_MANIFEST.md](docs/FILE_MANIFEST.md) for paths,
[docs/API_SURFACE.md](docs/API_SURFACE.md) for interfaces,
[docs/STATE_FLOW.md](docs/STATE_FLOW.md) for download lifecycle transitions,
[docs/SPEC.md](docs/SPEC.md) for requirements, and
[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for data flow.

Contributors should start with [`AGENTS.md`](AGENTS.md), which routes each task
to the smallest relevant reference instead of requiring all technical docs.

The application uses **C++20**, **Qt 6**, and the `LzyAppLib` static library.

```
LzyDownloader/
├── CMakeLists.txt              # Build System Configuration
├── main.cpp                    # Application Entry Point
├── tests/                      # Qt tests, fixtures, and test-only helpers
├── src/
│   ├── core/                   # Core Business Logic
│   │   ├── ConfigManager.h/cpp   # Settings persistence (INI)
│   │   ├── ArchiveManager.h/cpp  # Duplicate archive (SQLite)
│   │   ├── RuntimeCoordinator.h/cpp # One per-user owner for GUI/API launches
│   │   ├── DownloadQueueState.h/cpp # Atomic persistence of download queue state
│   │   ├── DownloadManager.h/cpp # Queue & Lifecycle Management
│   │   ├── LocalApiServer.h/cpp  # localhost API for local integrations
│   │   ├── DownloadFinalizer.h/cpp # File Verification & Moving
│   │   ├── YtDlpWorker.h/cpp     # Worker lifecycle and shared state
│   │   ├── YtDlpWorkerProcess.cpp # Process startup/termination
│   │   ├── YtDlpWorkerProcessOutput.cpp # Process output and progress input
│   │   ├── YtDlpWorkerInfoJson.cpp # Metadata sidecar loading
│   │   └── ...
│   ├── ui/                     # User Interface (Qt Widgets)
│   │   ├── MainWindow.h/cpp      # Main Window & Signal Hub
│   │   ├── MainWindowUiBuilder.h/cpp # Builds UI for MainWindow
│   │   ├── StartTab.h/cpp        # Input Tab (Orchestrates helper classes for URL handling, download actions, and command preview)
│   │   ├── StartTabUiBuilder.h/cpp # Builds UI for StartTab
│   │   ├── start_tab/
│   │   │   ├── StartTabDownloadActions.h/cpp # Handles download actions and format checking
│   │   │   ├── StartTabUrlHandler.h/cpp # Manages URL input and clipboard
│   │   │   └── StartTabCommandPreviewUpdater.h/cpp # Updates command preview
│   │   ├── ActiveDownloadsTab.h/cpp # Progress Tab
│   │   ├── DownloadHistoryTab.h/cpp # Download History persistence and cache ownership
│   │   ├── DownloadHistoryList.h/cpp # Viewport-only history row rendering
│   │   ├── DownloadItemWidget.cpp # Download row shell/actions
│   │   ├── DownloadItemWidgetProgress.cpp # Progress-bar rendering
│   │   ├── MainWindowConnections.cpp # Main-window signal wiring
│   │   ├── MainWindowDownloadConnections.cpp # Download signal wiring
│   │   ├── advanced_settings/
│   │   │   ├── MetadataPage.h/cpp    # Metadata & Thumbnail configuration
│   │   │   └── ...
│   │   └── ...
│   ├── integration/            # Browser companion and request-scoped cookie files
│   │   ├── BrowserCookieFile.h/cpp
│   │   ├── BrowserNativeHostRegistration.h/cpp
│   │   └── BrowserNativeMessagingHost.cpp
│   └── utils/                  # Helper Modules
│       └── ExtractorJsonParser.h/cpp # Extractor-domain cache loader
```

**Note:** External binaries (yt-dlp, ffmpeg, ffprobe, gallery-dl, aria2c, deno) are not bundled with the application. Users must install them separately or configure paths in Advanced Settings. Releases also package `LzyDownloaderBrowserHost`; when `LZY_BROWSER_EXTENSION_ID` supplies the exact production extension ID, the desktop app registers the host for the current user on its supported platform.

## Contributing

Contributions are welcome. See [CONTRIBUTING.md](CONTRIBUTING.md) for build,
testing, documentation, and pull-request guidance.

## License

LzyDownloader is licensed under the [GNU General Public License v3.0 or
later](LICENSE). Third-party components, including Qt, yt-dlp, gallery-dl, and
FFmpeg, remain under their respective licenses.
