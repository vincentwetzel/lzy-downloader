# LzyDownloader File Manifest

Use this page to locate code. Use [`SPEC.md`](SPEC.md) for behavior,
[`ARCHITECTURE.md`](ARCHITECTURE.md) for ownership/data flow, and
[`API_SURFACE.md`](API_SURFACE.md) for public interfaces. `AGENTS.md` routes
tasks to the smallest useful reference.

## Root and operational files

| Path | Responsibility |
|---|---|
| `main.cpp` | Startup, modes, and single-instance wiring |
| `CMakeLists.txt` | Build graph, targets, Qt modules, deployment hooks, and test-only aggregate |
| `CMakePresets.json` | Supported local configure/build presets |
| `build_release.py` | Native release build, packaging, and version checks |
| `tools/release_packaging.py` | Linux AppImage staging and Qt runtime deployment |
| `triplets/*.cmake` | Optional release-only vcpkg dependency triplets for local/source builds |
| `LzyDownloader.nsi` | Windows installer and silent relaunch |
| `cmake/deploy_openssl_runtime.cmake` | Locked vcpkg Qt/OpenSSL/plugin deployment |
| `cmake/deploy_qt_runtime.cmake` | Direct-Qt `windeployqt` deployment and explicit Qt DLL/plugin fallback |
| `tools/` | Extractor refresh, shared parsing, and checksum helpers |
| `tools/configure_debug.ps1` | Debug configure recovery in `build-debug` |
| `.github/workflows/tests.yml` | Reusable full headless test workflow for PRs and releases |
| `.github/workflows/release.yml` | Release CI matrix, artifact collection, and gated publication |
| `tests/run_headless_tests.py` | Configure/build-before-CTest runner, focused `--test` builds, direct failed-test diagnostics, and `--suspects` cache |
| `extractors_yt-dlp.json`, `extractors_gallery-dl.json` | Bundled extractor data |

Public/project guidance is in `README.md`, `CONTRIBUTING.md`, `SECURITY.md`,
`AGENTS.md`, `CHANGELOG.md`, `TODO.md`, and `UPDATE_AND_RELEASE.md`.

## Documentation

| Path | Responsibility |
|---|---|
| `docs/SPEC.md` | Stable functional/runtime/UI requirements |
| `docs/ARCHITECTURE.md` | System flow and component ownership |
| `docs/STATE_FLOW.md` | Download item lifecycle and transition map |
| `docs/SETTINGS.md` | `QSettings` keys, defaults, and validation |
| `docs/API_SURFACE.md` | Public methods, signals, and API boundaries |
| `docs/CODING_STANDARDS.md` | C++/Qt, security, and test conventions |
| `docs/LANGUAGES.md` | Translation status and targets |
| `docs/CHANGELOG_ARCHIVE.md` | Historical entries; do not rewrite |

## Source layout

- `src/core/`: queue, archive, configuration, workers, finalization, binary
  resolution, diagnostics, API, and platform behavior.
- `src/integration/BrowserNativeMessagingHost.cpp`: Chrome native-messaging
  bridge for the local desktop API; built as `LzyDownloaderBrowserHost`.
- `src/integration/BrowserNativeHostRegistration.*`: Cross-platform
  Chrome/Chromium native-host registration and Linux AppImage wrapper setup.
- `src/integration/BrowserCookieFile.h/cpp`: validates browser cookie bundles
  and owns short-lived Netscape-format cookie files.
- `src/integration/LocalApiEndpoint.h`: shared default/validation and atomic
  app-local discovery-file helpers for the configurable Local API port.
- `src/core/download_pipeline/`: FFmpeg pipeline helpers.
- `src/ui/`: Qt Widgets, tabs, dialogs, and presentation builders.
- `src/utils/`: logging, discovery, parsing, URL extraction, and platform helpers.
- `tests/`: Qt tests, fixtures, and test-only helpers.

## High-value source entry points

| Area | Paths |
|---|---|
| Queue/archive/persistence | `src/core/DownloadManager.*`, `src/core/DownloadManagerPivot.cpp`, `src/core/DownloadQueueManager*.cpp`, `src/core/DownloadQueueState.*`, `src/core/ArchiveManager.*` |
| Cross-process worker admission | `src/core/GlobalDownloadLimiter.*` |
| Shared live rate limiting | `src/core/DynamicRateLimitProxy.*`, `src/core/DownloadManager.*` |
| Runtime coordination | `src/core/RuntimeCoordinator.*`, `main.cpp` |
| Temp/finalization | `src/core/GalleryFiles.*`, `src/core/DownloadFinalizer.*`, `src/core/FileReplacement.*`, `src/core/DownloadTempCleanup.*`, `src/core/DownloadQueueManagerCleanup.cpp` |
| yt-dlp/gallery pipeline | `src/core/DiagnosticTail.h`, `src/core/YtDlpDiagnostics.h`, `src/core/YtDlpWorker.*`, `src/core/YtDlpWorkerProcess.cpp`, `src/core/YtDlpWorkerProcessOutput.cpp`, `src/core/YtDlpWorkerInfoJson.cpp`, `src/core/YtDlpWorkerProcessHelpers.h`, `src/core/YtDlpWorkerDiagnostics.cpp`, `src/core/YtDlpWorkerFfmpegDiagnostics.cpp`, `src/core/YtDlpWorkerTransfers.cpp`, `src/core/GalleryDlWorker.*` |
| Probe/arguments/live state | `src/core/PlaylistExpansionWorker.*`, `src/core/PlaylistExpansionParser.*`, `src/core/YtDlpArgsBuilder.*`, `src/core/YtDlpLiveStatus.h` |
| Metadata/FFmpeg | `src/core/ArtworkNormalizer.*`, `src/core/MetadataEmbedder.*`, `src/core/YtDlpWorkerFfmpegDiagnostics.cpp`, `src/core/download_pipeline/FfmpegMuxer.*` |
| Tools/processes | `src/core/ProcessDiagnostics.*`, `src/core/ProcessUtils.*`, `src/core/SmartBinaryResolver.*`, `src/core/BaseBinaryUpdater.*`, `src/core/SystemPackageUpdateChecker.*`, `src/core/LinuxFfmpegBuildVersion.h`, `src/core/StartupWorker.*` |
| API/update/power/logging | `src/core/LocalApiServer.*`, `src/core/AppUpdater.*`, `src/core/PowerInhibitor.*`, `src/utils/LogManager.*` |
| Main UI | `src/ui/MainWindow.*`, `src/ui/MainWindowConnections.cpp`, `src/ui/MainWindowDownloadConnections.cpp`, `src/ui/MainWindowDownloadRequestConnections.cpp`, `src/ui/MainWindowStartupConnections.cpp`, `src/ui/MainWindowUiBuilder.*`, `src/ui/CoordinatorWindowActivation.*`, `src/ui/StartTab.*`, `src/ui/ActiveDownloadsTab.*`, `src/ui/DownloadItemWidget.cpp`, `src/ui/DownloadItemWidgetProgress.cpp`, `src/ui/DownloadItemWidgetIcons.h`, `src/ui/DownloadHistoryTab.*`, `src/ui/DownloadHistoryList.*`, `src/ui/DownloadHistoryStorage.*`, `src/ui/DownloadHistoryThumbnailPath.h`, `src/ui/DownloadThumbnailCache.h` |
| Settings UI | `src/ui/advanced_settings/*`, `src/ui/MissingBinariesDialog.*` |

## Regression-test index

Tests are registered with `lzy_add_test(...)` and should use isolated temp
paths/headless Qt. Main focused files are:

| Concern | Test |
|---|---|
| Manager/probe/gallery/playlist | `TestDownloadManager.cpp`, `TestDownloadManagerPivot.cpp`, `TestPlaylistRetry.cpp`, `FakeYtDlp.cpp`, `TestGalleryDlArgsBuilder.cpp`, `TestPlaylistExpansionParser.cpp` |
| UI/startup responsiveness, history thumbnails and scroll bounds | `TestUIWidgets.cpp`, `TestDownloadItemWidgetPivot.cpp`, `TestDownloadHistoryThumbnails.cpp`, `TestCoordinatorWindowActivation.cpp`, `TestStartupWorker.cpp` |
| Linux binary package and FFmpeg build updates | `TestLinuxBinaryUpdates.cpp` |
| Audio artwork normalization and edge-region regression coverage (JPEG fixture) | `TestArtworkNormalizer.cpp` |
| Queue/archive/temp/replacement | `TestDownloadQueueManager.cpp`, `TestDownloadQueueState.cpp`, `TestDownloadTempCleanup.cpp`, `TestFileReplacement.cpp` |
| Cross-process worker admission and writable-state fallback | `TestGlobalDownloadLimiter.cpp` |
| Live shared rate cap, preset parsing, upstream error delivery, and retry behavior | `TestDynamicRateLimitProxy.cpp`, `TestYtDlpWorker.cpp`, `TestYtDlpArgsBuilder.cpp`, `TestGalleryDlArgsBuilder.cpp` |
| Single queue coordination | `TestRuntimeCoordinator.cpp` |
| Coordinator window activation | `TestCoordinatorWindowActivation.cpp` |
| URL validation with fake yt-dlp | `TestUrlValidator.cpp`, `FakeYtDlp.cpp` |
| Worker/process diagnostics, browser-cookie and EJS classification, telemetry/power | `TestYtDlpArgsBuilder.cpp`, `TestYtDlpWorker.cpp`, `TestProcessUtils.cpp`, `TestPowerInhibitor.cpp` |
| UI | `TestUIWidgets.cpp`, `TestDownloadManager.cpp` (completion-save responsiveness) |
| Browser companion | `TestBrowserCookieFile.cpp`, `TestLocalApiServer.cpp` |
| Shared URL extraction and Local API enqueue | `TestLocalApiServer.cpp` |

When adding or moving a major file, update this manifest and
`docs/ARCHITECTURE.md` together. Keep generated/build paths out of this index.
