# LzyDownloader C++ Architecture

Use this page for ownership and data flow. [`FILE_MANIFEST.md`](FILE_MANIFEST.md)
is the path index, [`SPEC.md`](SPEC.md) is the behavior contract,
[`SETTINGS.md`](SETTINGS.md) is the schema, and [`API_SURFACE.md`](API_SURFACE.md)
is the callable-interface index. Do not duplicate those contracts here.

## System design

`LzyAppLib` contains `src/core/`, `src/ui/`, and `src/utils/`; `main.cpp` owns
startup and the executable. The UI submits options and renders signals. Core
managers own queue state, workers, archive access, and finalization. Utilities
provide process, logging, path, URL extraction, and platform helpers.

```text
StartTab / LocalApiServer / CLI
        -> MainWindow -> DownloadManager -> QueueManager -> ArchiveManager
                               |                 |
                       PlaylistExpansionWorker  |
                               |                 |
                   YtDlpWorker / GalleryWorker  |
                               |                 |
                     DownloadFinalizer -> FFmpeg/metadata -> destination
                               |
                 ActiveDownloadsTab / webhook / history
```

All network, filesystem, database, and child-process work is asynchronous or
off the GUI thread. Download and metadata workers own their child processes in
dedicated thread event loops; finalization, thumbnail file operations, and
history/queue persistence use worker callbacks or coalescing writers. Workers
communicate through signals and queued calls, and the UI is touched only on the
GUI thread.

### Startup and modes

`main.cpp` uses a per-user `QLocalServer` coordinator. The owning process
contains the `DownloadManager`, queue backup, workers, and Local API. GUI,
`--server`, `--headless`, and `--background` launches attach to that one
owner: GUI activation reveals an existing headless owner, and background
activation asks an existing GUI owner to start its Local API. A server-mode
owner leaves its main window unmapped at startup, so a later GUI launch can
show that same window while its queue and workers continue running. This
activation preserves an explicit `--exit-after` request; the owner exits when
the shared queue becomes idle. On Windows, activation also restores the native
window and logs its native visibility for diagnosis.
During upgrades, `main.cpp` also claims the legacy GUI and server
single-instance keys used by older releases. If an older instance is still
active and cannot receive coordinator commands, the new process exits instead
of creating a second queue/database owner or competing for the Local API port.
`StartupWorker` emits its completion signal once after all tool and extractor
checks reach a terminal result, including probe failures.

Shutdown stops admission, prevents queued worker starts, stops downloader/helper
process trees, waits for owned worker threads and persistence writers, flushes
the latest resumable state, and releases power inhibition. Non-interactive exit
flushes terminal state before `QCoreApplication::quit()`.

### Queue and media flow

`DownloadManager` registers a row immediately, resolves request-versus-persisted
playlist policy, then expands a playlist or starts a dedicated worker thread.
Eligible no-video yt-dlp failures and unsupported gallery-dl extractor failures
can pivot once to the alternate worker when its bundled extractor data matches
the URL; the queue ID and active row are preserved.
Completion handling snapshots the item before emitting progress or invoking
post-processing, because those callbacks may synchronously remove or replace
the active row; the manager revalidates ownership before starting finalization.
`DownloadQueueManager` owns ordering, local concurrency, duplicate identity,
retry/resume snapshots, restored-item recovery, and the single coalescing
background writer for `downloads_backup.json`;
`GlobalDownloadLimiter` remains a defensive per-user worker-slot guard.
Non-interactive
validation, duplicate, binary, runtime, and terminal errors are emitted as
`nonInteractiveRequestFailed` for bridge/webhook consumers rather than shown in
modal dialogs. `ArchiveManager` owns normalized identity and the
schema-compatible SQLite completed-media archive; it is distinct from the
Download History display cache.
`DownloadFinalizer` verifies, sorts, embeds metadata, and moves/copies output.
`FileReplacement` protects an existing destination during intentional
replacement. Temp cleanup owns root resolution and guarded UUID-folder removal.
The item lifecycle and its pause/stop/retry/finalization branches are mapped in
[`STATE_FLOW.md`](STATE_FLOW.md); detailed behavioral contracts remain in
[`SPEC.md`](SPEC.md).

## Component ownership

| Component | Owns |
|---|---|
| `ConfigManager.*` | Validated Qt `QSettings`, defaults, reset, change signals |
| `ArchiveManager.*` | Schema-compatible SQLite completed-media archive and media identity; asynchronously backfills legacy identity columns and indexes |
| `DownloadQueueManager.*` | Ordering, concurrency, duplicate checks, retry/resume, and coalesced queue-backup writes |
| `GlobalDownloadLimiter.*` | Locked per-user process registry for cross-process worker-slot admission and stale-holder cleanup; probes directory write access and falls back from ACL-blocked app-local storage |
| `DynamicRateLimitProxy.*` | Loopback HTTP/CONNECT relay that applies one adjustable aggregate download cap, reports measured throughput, and flushes upstream error responses before closing clients |
| `RuntimeCoordinator.*` | Per-user local-socket ownership, GUI activation, API activation, and direct-URL forwarding |
| `DownloadQueueManagerRecovery.cpp` | Restored stopped/failed replacement recovery |
| `DownloadQueueState.*` | Atomic `downloads_backup.json` save/load/restore, including path-based worker saves |
| `DownloadQueueManagerCleanup.cpp`, `DownloadTempCleanup.*` | Async orphan reconciliation and guarded temp cleanup |
| `FileReplacement.*` | Verified destination replacement and rollback |
| `BaseBinaryUpdater.*`, `StartupWorker.*`, `SystemPackageUpdateChecker.*`, `LinuxFfmpegBuildVersion.h` | Binary release checks, distro package-candidate checks, and Linux FFmpeg build-version selection |
| `DownloadManager.*`, `DownloadManagerPivot.cpp`, `DownloadManagerWorkers.cpp` | Scheduling, one-time extractor-checked worker pivots, shutdown/worker-thread lifecycle, terminal classification, power, video quality warnings |
| `DownloadManagerPlaylist.cpp`, `PlaylistExpansionWorker.*`, `PlaylistExpansionParser.*` | Read-only probing, item selection, placeholders, thumbnails, playlist metadata, fallback |
| `YtDlpArgsBuilder.*` | Settings/options to yt-dlp/aria2c arguments and replay-safe live classification |
| `YtDlpDiagnostics.h` | Shared cookie-extraction, EJS challenge-component, and pip-source log classification |
| `GalleryDlArgsBuilder.*` | Settings/options to gallery-dl arguments, including the shared local rate-limit proxy |
| `src/utils/UrlUtils.*` | Generic extraction of HTTP(S) targets from plain text and Markdown links |
| `ArtworkNormalizer.*` | Worker-thread detection, complete-edge sampling, and atomic codec-buffer rewriting that removes high-confidence borders around square audio artwork |
| `DiagnosticTail.h`, `YtDlpWorker.*`, `YtDlpWorkerProcess.cpp`, `YtDlpWorkerProcessOutput.cpp`, `YtDlpWorkerInfoJson.cpp`, `YtDlpWorkerProcessHelpers.h` | Async yt-dlp process, bounded diagnostics, output/progress parsing, metadata loading, cookies, livestream wait, aria2c recovery |
| `YtDlpWorkerFfmpegDiagnostics.cpp` | FFmpeg merger/cut stage detection, bounded progress/timing logs, and worker-thread process-tree telemetry with identity-stable CPU, RSS, I/O, and system-resource rates |
| `YtDlpWorkerDiagnostics.cpp` | Fatal/incomplete-media, disk-full, and bounded recovery classification |
| `YtDlpWorkerTransfers.cpp` | Transfer-stage inference, including combined-source audio |
| `YtDlpLiveStatus.h` | Explicit premiere/upcoming diagnostic mapping |
| `GalleryFiles.*` | Gallery output copying, representative media selection, and scaled image or video previews |
| `GalleryDlWorker.*` | gallery-dl process and gallery output handling |
| `DownloadFinalizer.*` | Background verification, sorting, replacement, terminal cleanup, and worker-thread archive update |
| `MetadataEmbedder.*` | Worker-thread metadata/thumbnail rewrite, cancellation, tracked `attached_pic` remux, and bounded FFmpeg stage progress/timing; audio sidecar normalization is coordinated by the yt-dlp worker before native embedding |
| `download_pipeline/FfmpegMuxer.*` | Async FFmpeg muxing and progress |
| `ProcessDiagnostics.*` | Cross-platform worker-process-tree identity, image, CPU/RSS/I/O/priority snapshots plus system CPU/memory metrics, with unavailable fallbacks |
| `ProcessUtils.*`, `SmartBinaryResolver.*` | Process startup, environments, binary discovery, and ownership tracking |

### UI and integrations

| Component | Owns |
|---|---|
| `MainWindow.*`, `MainWindowConnections.cpp`, `MainWindowDownloadConnections.cpp`, `MainWindowDownloadRequestConnections.cpp`, `MainWindowStartupConnections.cpp`, `MainWindowUiBuilder.*` | Shell, tabs, footer, global actions, deferred startup checks and secondary-tab construction, external-tool update handoff, webhook wiring |
| `CoordinatorWindowActivation.*` | Cross-platform coordinator window reveal, including native Windows restore/foreground handling |
| `StartTab.*`, `StartTabUiBuilder.cpp`, `start_tab/*` | URL submission, clipboard, playlist/runtime selection, startup-safe command preview and saved cookie-warning state |
| `ActiveDownloadsTab.*`, `DownloadItemWidget.cpp`, `DownloadItemWidgetProgress.cpp`, `DownloadItemWidgetIcons.h` | Download rows, thumbnails, async owned-temp checks, compact layout, one focused progress bar, actions, and newest-row visibility |
| `DownloadHistoryTab.*`, `DownloadHistoryList.*`, `DownloadHistoryStorage.*`, `DownloadHistoryThumbnailPath.h` | Asynchronous `download_history.json` loading, viewport-only interactive rows, coalesced saves, reference-aware cache cleanup and bounded off-thread thumbnail decoding |
| `advanced_settings/*`, `MissingBinariesDialog.*` | Settings pages, templates, and consolidated binary setup/provisioning |
| `LocalApiServer.*`, `integration/LocalApiEndpoint.h` | Authenticated localhost enqueue/status/cancel, aggregate progress, tracked-job signals, and app-local port discovery |
| `integration/BrowserNativeMessagingHost.cpp`, `integration/BrowserNativeHostRegistration.*`, `integration/BrowserCookieFile.*` | Bounded cross-platform Chrome native-messaging bridge and registration, plus request-scoped cookie-file ownership; requests the coordinator's Local API and relays allowlisted operations |
| `AppUpdater.*`, `LzyDownloader.nsi` | Release lookup/handoff, Windows silent-install relaunch, and Linux AppImage in-place replacement through a detached helper |
| `PowerInhibitor.*` | Platform idle-sleep inhibition |
| `LogManager.*` | Per-run logs, five-file startup retention, and GUI event-loop delay heartbeat diagnostics |

### Tests and release support

`tests/` links `LzyAppLib`, registers tests with `lzy_add_test(...)`, and runs
with Qt's `minimal` platform plugin. `LzyHeadlessTests` aggregates test
executables without building the desktop app or browser host.
`tests/run_headless_tests.py` owns configure/build-before-CTest execution,
focused target builds, timestamped output, serial execution and direct-executable
diagnostics for failed targets, summaries, and the failed-test cache.
`TestLinuxBinaryUpdates` covers apt/DNF package-candidate states and Linux
FFmpeg release asset/version parsing with an injected package-command runner.
`CMakeLists.txt`
owns the build graph; `CMakePresets.json` owns supported local configure
presets;
`cmake/deploy_openssl_runtime.cmake` owns locked vcpkg Qt/OpenSSL runtime
deployment, while `cmake/deploy_qt_runtime.cmake` owns direct-Qt
`windeployqt` deployment and explicit fallback copies;
`build_release.py` owns native build/version checks, while
`tools/release_packaging.py` owns Linux AppImage packaging; and
`triplets/*.cmake` owns optional release-only settings for local vcpkg builds;
`.github/workflows/tests.yml` owns the reusable full-suite CI job, while
`.github/workflows/release.yml` owns release prerequisites, the platform matrix,
artifact collection, and publication gating.

## Concurrency and deployment

Use worker threads, asynchronous `QProcess`/network APIs, or queued callbacks
for long operations. Coalesce high-frequency progress before QWidget updates,
but keep backend/API progress delivery independent. Mutexes use RAII and are
not held while emitting signals.
External processes have bounded watchdogs, UTF-8 line buffering, bounded
diagnostics, and process-tree cleanup. FFmpeg stage telemetry runs with the
owning worker and never samples process resources from the GUI thread; it logs
process identity and tree changes and only derives CPU/I/O rates across stable
snapshots, while platforms without a supported resource API log an explicit
unavailable result. The GUI event-loop heartbeat records delayed timer callbacks
so a desktop stall can be distinguished from a long but responsive FFmpeg
stage. Qt SQL connections stay within their creating thread.
`GlobalDownloadLimiter` probes actual directory writes, uses a short-lived lock,
logs lock/persistence failures, and removes holders whose process is no longer
alive; manager shutdown releases the process's reservations. Queue and history
writes snapshot immutable state and coalesce while a writer is active; shutdown
waits for the writer before the final synchronous queue flush. GUI and
server/headless/background downloads inhibit idle sleep while active, without
preventing normal display power-off.

Headless `--exit-after` uses `DownloadManager::isQueueIdle()` after the
`queueFinished` signal and before requesting `QCoreApplication::quit()`; UI
counter labels are not lifecycle authority. Queue transitions and the
`aboutToQuit`/event-loop boundary are logged so coordinator ownership or a
stalled queue can be distinguished from a process that has already exited.

Windows keeps required Qt category plugins, SQLite, OpenSSL, Qt runtime, and MinGW
compiler runtime DLLs beside the executable. The deployment helper is also
used for test executables so headless runs do not depend on the developer shell.
Linux packaging selects qmake from the Qt SDK used for the release build,
deploys its dynamic Qt/SQLite runtime, and includes the browser host in the
AppImage. macOS packaging creates architecture-labelled bundles/DMGs and
places the browser host inside the app bundle before creating the DMG.
