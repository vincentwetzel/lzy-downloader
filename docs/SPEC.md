# LzyDownloader C++ Specification

This document is the canonical behavior reference. Use
`docs/ARCHITECTURE.md` for ownership/data flow, `docs/SETTINGS.md` for the
configuration schema, and `docs/API_SURFACE.md` for callable interfaces. Read
only the sections relevant to the change.

## 1. Project rules

- LzyDownloader is a Qt 6 Widgets/C++20 port using `yt-dlp`, `gallery-dl`,
  FFmpeg, and SQLite. Project-authored code/assets are GPL-3.0-or-later;
  third-party tools retain their own licenses.
- `CMakeLists.txt` and `vcpkg.json` keep synchronized description, homepage,
  and version metadata. Published artifacts include SHA-256 manifests from
  `tools/generate_release_checksums.py`; this helper is not a runtime
  dependency.
- Functional changes update affected maintained docs and user-facing release
  notes as appropriate. Do not rewrite `docs/CHANGELOG_ARCHIVE.md`.
- Keep every file below 500 lines and Markdown below 100 KB. Valid HTTP/HTTPS
  Download History URLs are escaped, keyboard-accessible links; incomplete or
  invalid values remain plain text.
- Behavior must be generic across extractors. No hostname-specific downloader,
  header, referer, format, retry, or livestream branches; use extractor
  metadata, documented tool behavior, user settings, or hostname-independent
  URL-shape hints.

## 2. Runtime and data contracts

### 2.1 Responsiveness and lifecycle

- GUI startup shows the main window without waiting for extractor metadata or
  binary version checks. Start-tab URL entry and command preview remain
  available during those checks; re-evaluate entered URLs when extractor
  metadata arrives. Interactive startup shows a non-modal indeterminate
  progress window while installed-tool checks run; it closes when those checks
  reach a terminal result and identifies any app-managed update started during
  the checks. The window reports tool-check state only; the application update
  check, prompt, or installer handoff can independently pause new download
  admission. Render command previews from saved binary paths without launching
  resolver probes on the GUI thread. Restored queue rows are emitted
  in bounded batches; queue start and orphan cleanup wait until every restored
  ID is protected.
- Network, filesystem scans, long database work, and external processes run
  asynchronously/off the GUI thread. All QWidget access stays on the GUI thread.
- yt-dlp/gallery-dl processes, metadata embedding, finalization, and thumbnail
  file I/O are owned by worker threads. High-frequency progress is reduced to
  the newest state at a bounded UI update rate; API/webhook progress remains
  independent of QWidget repaint work. Stale asynchronous thumbnail and file
  snapshots must not overwrite a newer row state.
- Download flow is: per-download temporary directory -> stable-file check ->
  completed destination. Terminal failure removes only the guarded owned UUID
  folder; stopped downloads retain partials for resume. Startup asynchronously
  removes only unprotected direct-child UUID folders after queue restoration;
  shared roots, symlinks, non-UUID folders, and stopped/failed IDs are kept.
- `downloads_backup.json` is written atomically. Progress, completion, pause,
  and cancellation events snapshot queue state on the manager thread and feed
  one coalescing background writer; the newest snapshot wins and concurrent
  atomic replacements are not started. Orderly shutdown waits for that writer,
  performs the final synchronous flush, and only then permits non-interactive
  `QCoreApplication::quit()`. Download History uses the same off-thread,
  coalesced write pattern for `download_history.json`. Non-interactive launches
  retain stable remote thumbnail or finalized gallery media references without
  rendering thumbnails or copying them from download destinations; rendering
  resumes if the coordinator opens its GUI.

### 2.2 Instances, settings, and archive

- One per-user coordinator owns the queue, workers, resumable state, and Local
  API. GUI and `--server`/`--headless`/`--background` launches attach to that
  coordinator rather than creating independent queues; a GUI launch reveals an
  existing headless coordinator and a background launch ensures its API runs.
  Revealing the GUI does not clear an explicit `--exit-after` request; the
  coordinator still quits after the shared queue becomes idle.
- Settings are Qt-native `QSettings` in the app-local `settings.ini`. Python
  `configparser` compatibility is not required. Invalid/legacy values are
  discarded and replaced with documented defaults; see `docs/SETTINGS.md`.
- `download_archive.db` remains schema-compatible with the Python version.
  SQLite connections are Qt thread-local. Queue, active, paused, retry, and
  archive checks use shared normalized media identity, not raw URL equality.
  Legacy identity backfill and index creation run off the GUI thread; archive
  reads and writes wait for that migration to finish.
- Startup concurrency is 4; users may increase it to 8 during a session. The
  coordinator owns one queue across GUI and server/headless/background entry
  points. Playlist audio filenames use zero-padded indices by default and can
  be disabled with `DownloadOptions/prefix_playlist_indices`.

### 2.3 Queue, retry, and replacement

See [`STATE_FLOW.md`](STATE_FLOW.md) for a lifecycle overview; this section
remains authoritative for the detailed behavior.

- Queue rows are emitted immediately. Video/audio rows start as
  `Checking for playlist...`; gallery rows start as `Queued`; single items
  become `Queued` and playlists replace the placeholder with entries in batches
  of at most eight per event-loop turn so large playlists do not block the GUI
  thread.
  Queue persistence is deferred, coalesced, and written off the GUI thread.
- Retry/resume compares the candidate with the current active snapshot before
  enqueueing. `override_archive=true` may replace only a matching restored
  stopped/failed entry; genuinely paused entries remain protected. Discord/API
  rejection paths preserve the caller job ID and terminal diagnostic. If an
  asynchronous metadata request is already pending, a non-interactive request
  is rejected with a terminal failure webhook rather than being reported as
  accepted and left for the caller to time out.
- When yt-dlp reports no video formats for a video/audio request and bundled
  gallery-dl extractor data matches the URL, pivot the same job to gallery-dl
  and suppress the yt-dlp no-video popup. Detect yt-dlp playlist metadata
  sidecars and remove them when the yt-dlp worker exits, before gallery-dl can
  finalize files from the shared job temp directory.
- UI enqueueing performs the archive duplicate prompt only for interactive
  requests. Configured or request-scoped `override_archive` values are carried
  into the queue manager, while non-interactive requests never open a dialog.
- Playlist handling uses the request's `playlist_logic` value when present and
  otherwise the persisted `General/playlist_logic` default. Valid values are
  `Ask`, `Download All (no prompt)`, and `Download Single (ignore playlist)`;
  invalid values fall back to `Ask`. Non-interactive requests force the
  all-items policy and never open a playlist prompt.
- Intentional re-download replacement is centralized in
  `FileReplacement::moveReplacing()`: retain the old destination until a
  verified new output moves/copies successfully, and restore it on failure.
- Power inhibition prevents idle sleep, not display power-off, while any GUI or
  server/headless/background download is active. Release it on completion,
  cancellation, and shutdown; unsupported platform services are best-effort.

## 3. User interface

- The Qt Widgets UI uses in-app tabs/buttons/sidebars, not a native top-level
  menu bar. The Start tab provides URL/type controls, Supported Sites, playlist
  handling, concurrency, a shared live rate limit, duplicate override, and
  runtime format selection through Advanced Settings. `playlist_logic=Ask`
  supports all, selected one-based ranges, first item, or cancel.
- Supported Sites explains that Image Gallery downloads require `gallery-dl`,
  FFmpeg, and FFprobe, lists missing tools, and links directly to External Tools.
- The Start tab shows the browser-cookie setup warning only when no browser is
  selected. Its initial visibility reflects the saved setting before the first
  UI refresh, so configured users do not see a transient warning at startup.
- Browser-cookie setup confirms that yt-dlp extracted cookies from the selected
  browser. A later sample-site extraction failure does not reject valid cookie
  access. Cookie error dialogs keep detailed diagnostics in the application log
  instead of expanding beyond the available screen. External-tool output
  windows fit within the current screen's available geometry and keep long
  output in a scrollable view. When yt-dlp reports a failed challenge
  together with skipped or unavailable remote EJS solver components, show a
  concise solver notice for any install source. Pip-specific advice is selected
  only when yt-dlp's version output identifies pip; otherwise direct users to
  the current install method. Do not infer cookie failure from a JavaScript
  challenge failure.
- Build Sorting Rules and Advanced Settings on first selection. Load Download
  History data asynchronously at startup. Opening the tab renders the visible
  rows.
- Clipboard auto-paste uses bundled downloader extractor URL patterns, with a
  domain fallback only when an extractor has no usable pattern. Unmatched
  clipboard URLs do not switch tabs or enqueue; users can still enter and
  submit those URLs manually.
- Active Downloads provides stop/resume/clear/folder actions and one row per ID.
  Stop keeps owned partial files for resume. Clearing inactive rows always
  requires confirmation that names the entries' removal from the saved queue;
  deleting stopped/failed temporary files is a separate opt-in. Clear logs
  include the source URL with credential-bearing URL components redacted.
  Terminal cancellation is the explicit destructive cleanup path. Rows shrink
  to the viewport, wrap long titles, keep actions visible, and disable
  horizontal scrolling. Newly queued rows are revealed when the request is
  interactive. Queued thumbnail URLs start bounded async requests immediately;
  playlist transitions preserve them. Remote and local thumbnail decoding and
  scaling happen off the GUI thread, with stale results ignored. Each row shows
  a compact, palette-aware video, audio, or gallery type icon beside its title.
  When a job pivots to another worker type, update that row's icon; completed
  gallery output can provide its active-row preview as well as its history
  cover. A per-job pivot does not change the Start tab's type for later jobs.
- Dialog-style popups, including message boxes and file dialogs, expose close
  and modal behavior without a minimize button.
- Download History keeps up to 500 completed entries, newest additions first.
  Adding an entry at capacity removes the oldest entry from the history cache.
  Rows display cached thumbnails when available. A thumbnail copied after the
  row is created updates that row and the persisted history
  record asynchronously; while a local copy is pending, retain the existing
  usable thumbnail URL/path instead of storing a transient download-temp path.
  Gallery previews use a downloaded image or, when available, a video frame
  from the finalized gallery output. Legacy entries can use their final media
  file as a preview source. Construct interactive rows only around the
  viewport. Wrapped row heights determine the scroll range through the last
  entry after resizing. Decode previews off-thread in a bounded pool.
  After committing history, delete superseded or evicted app-owned covers
  that have no retained or in-flight references. When a row is retired,
  remove all recognized legacy UUID-prefixed thumbnail variants for its ID,
  except files referenced by retained rows. Clear History follows the same
  rule. On startup, reconcile interrupted copies bearing the current cache
  naming format after successfully reading history.
- Every row has one detailed `ProgressLabelBar` for the active transfer or
  processing stage. Use default palette styling for queued/indeterminate,
  light blue for transfer, teal for processing, and green for completed. Paint
  centered percentage, sizes, speed, and ETA. Aggregate fields may remain for
  Discord but are not rendered as a second desktop bar.
- Status text comes from worker/finalizer stages, including extraction,
  segments, merging, verification, sorting, destination movement, embedding,
  and livestream wait countdowns. Controls and descriptive labels have
  tooltips; light/dark themes use palette-aware colors.
- The footer keeps links, counters, and current speed on its first row. Current
  Speed reports measured aggregate bytes delivered through the rate-limit
  relay, with worker progress as a fallback if the local listener cannot start.
  The live HTTP/HTTPS cap is shared across active download transfers and
  responds immediately to Start tab changes without restarting their processes.
  The relay binds only to loopback. If it cannot start, downloads use the
  launch-time per-process cap. Keep the exit-after-downloads control rightmost.
  Closing the window exits rather than hiding to the tray.

## 4. Download engine

### 4.1 Probing, arguments, and tools

- `yt-dlp` handles video/audio and `gallery-dl` handles galleries through
  asynchronous `QProcess`. Playlist JSON parsing and item conversion run off
  the GUI thread. Pending playlist placeholders are persisted and re-probed
  after restart or retry before they can start as ordinary downloads.
  Metadata-only playlist probes are read-only: they omit download forcing,
  temp-directory creation, and item limits. They may use configured browser
  cookies or a request-scoped cookie file so authenticated playlists can be
  expanded. `Ask` probes explicit playlist URLs with playlist expansion and
  presents the selection UI, `Download All (no prompt)` forces expansion and
  queues each entry, and `Download Single (ignore playlist)` expands a
  playlist-only URL to identify its first entry before queueing that one item.
  Playlist and search-shaped URLs use flat extraction so entries can become
  separate queue items without recursively resolving each media item during
  the probe. Expanded entries are queued in batches of at most eight per
  event-loop turn. A probe is bounded by a 45-second watchdog. Transient
  probe/JSON errors, including that timeout, fall back to the normal worker only
  for ordinary URLs; explicit playlist- or search-shaped URLs and missing yt-dlp
  remain terminal failures. An ordinary-URL fallback explicitly disables
  playlist expansion so one failed probe cannot turn one queue row into an
  unbounded extractor-level batch.
- Generic positive item-index hints (`img_index`, `slide`, `item`, `index`,
  `playlist_index`) are stripped for probing and applied as one-based
  `--playlist-items` only to the real download. Preserve thumbnails, playlist
  metadata, and `live_status` while replacing placeholders.
- Resolve binaries through the shared resolver: explicit overrides, selected
  app-managed/system preference, app/user paths, `PATH`, and platform package
  candidates. On macOS, include the standard Homebrew and MacPorts binary
  directories even when a GUI launch provides a limited `PATH`.
  App-managed binary installers stage downloaded files, run a version check,
  and replace the active executable only after validation succeeds. Automatic
  updates of app-managed tools use these installers; package managers retain
  ownership of package-managed updates. Linux apt installation uses PolicyKit
  elevation when available; macOS app-managed yt-dlp and Deno installs support
  either curl or wget.
  Pip-installed yt-dlp updates request the `default` extra so `yt-dlp-ejs` is
  updated with yt-dlp. Use the resolved script's interpreter when its launcher
  or adjacent environment identifies one; otherwise the updater falls back to
  Python on `PATH`, which may select another environment on multi-Python
  systems. Failed YouTube JavaScript challenge checks identify skipped or
  unavailable remote EJS components separately from cookie access.
  Video/audio downloads require `yt-dlp`, `ffmpeg`, `ffprobe`, and `deno`;
  gallery downloads require `gallery-dl`, `ffmpeg`, and `ffprobe`. `gallery-dl`
  is optional for users who do not download galleries, and `aria2c` is an
  optional transfer accelerator. Invalid/missing tools produce actionable
  terminal errors, not a stuck download.
- Build arguments from settings for formats/codecs, templates, subtitles,
  chapters, SponsorBlock, sections, metadata/thumbnails, cookies, rate limits,
  JS runtime, and archive behavior. Use logical binary names; only resolver
  code adds Windows `.exe`. Preserve explicit runtime format IDs and requested
  section containers/filename labels. Livestream `best` and `worst` quality
  selections prefer separate video/audio formats with a combined-format
  fallback. Active livestreams omit `live_chat` and `all` subtitle selections
  because yt-dlp's live-chat downloader runs until the broadcast ends; other
  explicit subtitle languages remain enabled. Wait five seconds before each
  subtitle file download with yt-dlp's generic `--sleep-subtitles` option.
- Aria2c is for ordinary non-livestream transfers. Use bounded retry/backoff,
  conservative per-server connections, and a referer only when the URL has a
  scheme and host. For exit codes 2, 5, 6, or 29, the specific combination of
  exit code 1 with `Got EOF from the server`, the Windows
  `Network problem has occurred` plus `unreachable network`
  diagnostic, or the narrowly classified expected-media `.part`
  file-not-found diagnostic, retry once with native yt-dlp after removing stale
  `.info.json` sidecars; preserve media partials. The EOF and
  unreachable-network classifications may come from combined stdout/stderr
  diagnostics. An aria2c exit code 22 with an unsuccessful HTTP 403 response
  first retries once with aria2c after refreshing media metadata; a repeated
  403 then retries once with native yt-dlp. Other code 22 failures remain
  terminal. If yt-dlp exhausts its retries with an explicit proxy-connection
  failure, retry once with the current downloader after removing stale metadata
  sidecars while preserving media partials. The app-managed rate-limit proxy
  must flush its HTTP error response before closing a failed upstream tunnel so
  clients receive a useful status instead of an empty disconnect.
- Before each yt-dlp process start, remove stale `.info.json` metadata sidecars
  and their temporary write files from that job's owned temporary folder;
  yt-dlp regenerates them, and media partials remain available for resume.
- SponsorBlock segment removal never delays download admission: video jobs begin
  with the accurate-cut arguments needed to preserve A/V sync, without a
  blocking SponsorBlock API preflight.
- Configured browser cookies are omitted from the initial video/audio attempt.
  Retry once with them only after explicit authentication-required wording in
  yt-dlp's diagnostic output, such as “Log in for access,” sign-in,
  age-verification, membership, CAPTCHA, or an empty media response that the
  extractor says may require a signed-in browser; process exit status alone
  does not identify an authentication failure. Cookie database errors on that
  retry are terminal and do not trigger a no-cookie retry. Explicit
  request-scoped cookie files remain attached to their request. Livestream-wait
  failures may use one fallback retry only with pre-wait evidence.
  Gallery downloads follow the same deferred-cookie policy: retry once with
  the configured browser after explicit login, authentication, 401, or cookie
  requirement diagnostics, unless files were already downloaded successfully.
  `live_status`/`is_live` select livestream behavior:
  `post_live`/`was_live`/`not_live` are completed replays and stay non-live.

### 4.2 Progress and diagnostics

- Parse native yt-dlp, HLS `(frag X/Y)`, `--progress-template`, aria2c, and
  livestream indeterminate output. Emit speed, ETA, downloaded/total sizes,
  status, and active-stream labels. Prefer format IDs, announced formats,
  `FILE:`/URL metadata, and matching `formats` sizes over ambiguous extensions.
  For an active livestream using separate video and audio formats, report both
  streams in the status label. For ordinary downloads using separate formats,
  report the stream currently transferring; video and audio are downloaded in
  sequential stages.
- If `info.json` lacks `requested_downloads`, recover the active stream total
  from matching formats. Progress bytes, speed, and ETA come from the native
  yt-dlp or aria2 output; never infer download completion from the logical size
  of a `.part` file, because segmented/random-access downloads can expose a
  full logical length before all ranges are complete. Do not invent totals for
  auxiliary files or unknown-size livestreams; auxiliary
  thumbnails/subtitles/metadata must not replace main-media progress.
- Buffer process bytes until complete UTF-8 lines and retain a bounded
  diagnostic tail. A final path is not proof of valid media. For live downloads,
  yt-dlp's skipped-fragment and empty-data-block diagnostics become completion
  warnings only when a non-empty final media file exists; retain and finalize it.
  Invalid headers/containers, invalid-input FFmpeg errors,
  critical unavailable/private/removed/policy diagnostics, `No space left on
  device`, errno/ENOSPC 28, and FFmpeg `-28` are terminal before metadata
  embedding. Recoverable non-zero exits retain a visible “Completed with
  warnings” state; optional impersonation warnings are recommendations.
  Generic unavailable errors explain that the response may be temporary or
  reflect restricted/removed content, recommend checking browser access and
  retrying, and retain the extractor diagnostic for details. Status-code
  failures include the same guidance in the failed queue row and non-interactive
  result.
- When a yt-dlp video/audio worker fails with `Unsupported URL`, `No video
  formats found`, or `no video in this post`, the manager may pivot once to
  gallery-dl if the bundled gallery-dl extractor data matches the URL. When
  gallery-dl fails with `No suitable extractor`, it may pivot once to yt-dlp if
  yt-dlp extractor data matches; the retry type is video. A pivot preserves the
  queue ID and item state, updates the existing row, and re-enters the normal
  queue. Missing extractor data, unsupported URLs, unmatched diagnostics, and
  failures after one pivot follow ordinary failure handling. Target binary
  availability remains the worker's responsibility; a missing optional tool
  produces its normal actionable terminal failure. No host-specific rules are
  used.
- `[RateLimit]` diagnostics log the configured shared preset, its effective cap
  in bytes per second (or `unlimited`), and whether the local proxy is active
  at startup and whenever that state changes. Unchanged settings are not logged
  again during later download admission.
- FFmpeg merger and cut stages emit bounded machine-readable progress, elapsed
  stage timing, and descendant-process resource snapshots from the owning worker;
  metadata rewrite stages emit bounded progress and timing. Resource sampling is
  off the GUI thread and uses a safe unavailable fallback on unsupported
  platforms. The application heartbeat records delayed GUI event-loop callbacks
  separately. Diagnostic records use `[YtDlpWorker][ffmpeg stage]`,
  `[YtDlpWorker][ffmpeg telemetry]`, `[MetadataEmbedder][ffmpeg stage]`, and
  `[Diagnostics][event_loop]` markers so long processing can be separated from
  process pressure or GUI-thread starvation.
- Low-quality warnings apply only to video jobs below 480p, include the title,
  and render a complete HTTP/HTTPS source URL as an escaped link. Audio jobs
  remain audio-oriented even when a combined transport reports `video/*` or
  retains `height` metadata.

## 5. Post-processing and metadata

- Preserve metadata, thumbnails, subtitles, chapters, and audio playlist tags.
  Track-level `artist` wins; fallback only to item `artists`, `creator`,
  `channel`, or `uploader`, never `playlist_uploader`/`playlist_owner`.
  Playlist audio prefixes indices by default and writes the one-based playlist
  index as the embedded track number when metadata embedding is enabled.
  Metadata-only playlist expansion does not write track tags. Playlist audio
  generates `folder.jpg` only for explicit full batches, not single or partial
  selections.
- Audio artwork keeps its source image unless a worker-thread image analysis
  finds substantial, symmetric low-variation borders around a centered square;
  complete candidate edge regions are sampled before removal. Genuine
  landscape artwork and ambiguous images remain intact.
- If yt-dlp leaves a tracked thumbnail sidecar, the existing FFmpeg rewrite
  adds it as a second input mapped as `attached_pic` before cleanup. The
  metadata worker validates that candidate off the GUI thread; if native
  yt-dlp post-processing already consumed it, the worker skips a redundant
  rewrite when no track tag, extra metadata, or container normalization is
  pending. Missing or unreadable sidecars do not block finalization. Audio
  sidecars are normalized before yt-dlp's native embedding consumes them;
  Ogg/Opus, ADTS AAC, and WAV then use that native embedding because the
  app-side attached-picture remux is not valid for those containers.
- Metadata embedding and final destination verification/replacement run off the
  GUI thread. A thumbnail path is a candidate until the worker validates it;
  missing or unreadable artwork does not block finalization. Stopping a job
  cancels its active post-processing worker without probing child QObjects from
  the GUI thread.
- SponsorBlock and section cuts normalize audio timestamps rather than copying
  packets from the pre-cut timeline. Bound FFmpeg resources and use background
  priority where supported. Verify stability before final move; use Qt file APIs,
  with copy/remove fallback across filesystem boundaries and short lock retries.
- Manual `Clear Temp` uses tracked candidates and literal stem matching for
  media, fragments, `.aria2`/`.ytdl`, metadata, thumbnails, subtitles, and
  other sidecars. The existence check runs off the GUI thread and is
  generation-checked before changing the row; hide the action when no owned
  temp files exist.

## 6. API, updates, and deployment

- The Local API binds only to `127.0.0.1:<local_api_port>` (default `8765`), requires a Bearer token, bounds
  payloads, validates Host/Origin, and grants CORS only to localhost/trusted
  extension origins. `POST /enqueue` accepts URL, type, optional ID, and
  explicit `override_archive`. Desktop and Local API URL inputs extract the
  HTTP(S) target from shared text or a Markdown link before validation;
  plain URLs pass through unchanged. `GET /status` returns snapshots;
  authenticated `POST /cancel` accepts `job_id` (or `id`) and routes through
  the manager.
  Direct/API requests and `--background`/`--server`/`--headless` launches are
  non-interactive. Validation, duplicate, missing-binary, runtime, and
  terminal failures emit the `nonInteractiveRequestFailed` signal for bridge
  consumers instead of opening modal dialogs. Webhooks use the main-thread
  network manager, bounded
  requests, sanitized status, queue positions, parent IDs, aggregate
  `overall_progress` when available, and observable terminal
  completion/cancellation states.
- GUI and `--server`/`--headless`/`--background` launches share one per-user
  coordinator and queue owner. A GUI launch activates an existing
  non-interactive owner; during upgrades, an active older release blocks a
  second owner when it cannot receive coordinator commands, preventing Local
  API port, SQLite, and queue-backup conflicts.
- Browser-companion messages use protocol `1` and bounded, length-prefixed
  native-messaging frames capped at 1 MiB. The host returns the same protocol
  version and request ID on every response; unsupported request versions use
  `UNSUPPORTED_PROTOCOL`. Browser-companion enqueue requests may carry a
  validated, request-scoped cookie-file path and client identity. The path is
  passed only to the worker as `--cookies`, is excluded from queue backups and
  API status payloads, and is removed on terminal/removal cleanup; status and
  cancellation are scoped to the client identity. Cookie bundles are capped
  at 500 entries/900 KiB, fields are bounded and control-character-free, each
  cookie must match the requested host and URL path boundary, secure cookies
  require HTTPS, and expiration values are bounded whole seconds.
- `AppUpdater` performs HTTPS release lookups and installer downloads on a
  dedicated network thread, keeping system proxy discovery off the GUI thread.
  It validates JSON/assets and compares numeric version components with missing
  components treated as zero. Three-part public release tags remain compatible
  with older four-part tags, and higher patch versions sort newer than those
  legacy tags.
  It matches OS and macOS CPU architecture, and opens macOS DMGs through
  Finder. Before install launch, save resumable state and terminate child
  processes. Silent Windows `/S` installs relaunch the installed
  `LzyDownloader.exe`.
- Runtime binaries are not required to be bundled: users may configure or
  install them through External Binaries. Mark **(Recommended)** only install
  options that write to the platform app-data `bin` folder; system/package
  manager alternatives remain explicit and are detected without relocation.
  App-managed copies can update by cadence. On Linux, distro-managed FFmpeg is
  compared with its apt, DNF, or Pacman candidate rather than an unrelated
  upstream release; users can update through their package manager or switch to
  a private app-managed build. The app-managed Linux FFmpeg path installs and
  validates the FFmpeg/FFprobe pair
  together from the current FFmpeg-Builds LGPL release on x86_64, when curl,
  Python 3, and tar are available. Version probes accept output on either
  stdout or stderr. Linux AppImage updates replace and relaunch the image at
  its original path through a detached helper after verifying that the target
  directory is writable; helper results are recorded in the app-local update
  log.
  WinGet paths use `winget upgrade`; standalone FFmpeg and aria2c are never
  silently replaced. Standalone yt-dlp, gallery-dl, and Deno use their own
  updater when supported. Startup consolidates missing-tool and available-update
  notices into one **Set Up Required Tools** checklist. It labels each row as a
  new installation or existing-binary upgrade and offers **Update All** for the
  supported automatic actions; manual-only updates remain visible and actionable
  in that same checklist. Binary install/update output windows are non-modal, so
  the checklist stays usable. The setup checklist retains its application-modal
  state until it closes; active output windows stay above it while their process
  runs. Checklist status refreshes reuse cached binary resolutions rather than
  synchronously probing executable versions on the GUI thread. Successful
  operations update their checklist row and close the output window after a
  short success message unless the user
  selects **Keep output window open when finished**; failed operations leave the
  output available for inspection. Startup completion must not depend on a successful
  binary version probe: bundled extractor metadata is initialized after every
  terminal updater result, including missing-tool and probe-failure results, so
  the checklist can be shown and the Start tab can recover from its waiting state.
  While the application update check, prompt, or installer handoff is active,
  clipboard auto-paste/enqueue is deferred and new GUI download admission is
  rejected; a deferred clipboard action is replayed after startup setup is
  complete when no application update is being installed.
  Windows FFmpeg/FFprobe replacements stage beside the destination and retry
  transient locks while preserving the old executable on failure.
- Windows deployment includes required Qt image plugins, SQLite, OpenSSL, and
  Qt runtime DLLs. MinGW builds also deploy the compiler runtime DLLs needed
  outside the developer shell. Vcpkg builds use the locked
  `deploy_openssl_runtime.cmake` helper; direct-Qt builds use
  `deploy_qt_runtime.cmake` around `windeployqt` with explicit DLL/plugin
  fallback copying. CMake presets and vcpkg keep builds
  reproducible; no new runtime dependency may be introduced without approval.

## 7. Release and test requirements

- `VERSION` is the checked-in `MAJOR.MINOR.PATCH` base. Local builds and
  releases use that value for the app, installer, platform packages, and public
  `v*` release tag. Release CI keeps the workflow run number only in Windows
  numeric file metadata. Release preparation increments PATCH by one for each
  new release and keeps the vcpkg `version-string` synchronized with this base.
  Change MAJOR or MINOR only when requested.
  `build_release.py --target auto|windows|linux|macos` is native-only. It
  refreshes extractor data, rejects reused generated versions, and packages
  the platform. CI release triggers use unique `release-*` tags and publish the
  generated `vMAJOR.MINOR.PATCH` tag; manual dispatch validates without
  publishing. Windows and Linux use the pinned prebuilt Qt 6.12.1 SDK and build
  only the application target in parallel. Linux selects qmake from that SDK,
  deploys dynamic Qt/SQLite with linuxdeploy, caches linuxdeploy under
  `build-release/tooling/`, and emits the AppImage under `build-release/`.
  AppImage and DMG bundles place both extractor catalogs beside the executable.
  macOS emits x86_64 and arm64 DMGs.
- Release CI no longer resolves or compiles Qt through vcpkg. Local/source
  builds may still use the pinned vcpkg manifest and optional triplets. CI
  validates with `python -m pip install --pre --upgrade yt-dlp`; these tools are
  not bundled runtime dependencies. Windows CI installs NSIS; child commands
  retain the invoking terminal. The final executable is `LzyDownloader.exe`.
- The reusable `.github/workflows/tests.yml` workflow runs the full headless
  suite on pull requests. Unique `release-*` trigger tags call that same
  workflow before the platform build matrix. A separate publish job creates
  the generated three-part `v*` tag and release only after every test and
  platform build job succeeds.
- Register tests with `lzy_add_test(...)`; keep them isolated from user files
  and use `QT_QPA_PLATFORM=minimal`. Required coverage includes argument
  builders, authenticated playlist probes, all Playlist Logic modes,
  pending-expansion persistence and retry, playlist/probe fallback, audio
  artwork normalization, progress and recovery boundaries,
  persistence/cleanup, archive identity, API/power/binary behavior, sorting,
  UI row layout, completion-save responsiveness, startup/shutdown lifecycle,
  and the end-to-end fixture.
- `tests/run_headless_tests.py` configures a missing build tree, builds before
  CTest, and stops on configuration or build failure unless `--no-build` is
  used with an existing configured tree. It timestamps output, runs Qt tests
  serially because they share plugin, settings, and helper-process state,
  reports pass/fail/not-run totals, and keeps CTest exit-code failures failed.
  Failed targets receive direct executable diagnostics only when output is
  opaque (or the target timed out/crashed), then are stored for
  `--suspects`. Repeated `--test NAME` options build and run only focused CTest
  targets; full runs build a test-target aggregate instead of the desktop app
  and browser host. The helper should be invoked once instead of chaining a
  separate build, CTest, and full-runner sequence. Visual Studio vcpkg-toolchain caches enable manifest mode;
  direct-Qt caches disable MSBuild integration. Windows test deployment
  includes `qminimal.dll` and the Qt runtime DLLs required by deployed test
  executables.

## 8. Logging and stack

- Each run creates a timestamped log in the user data directory and startup
  retains only the five newest files. Never log tokens, cookies, credentials,
  or credential-bearing URLs.
- Stack: C++20, Qt 6 Widgets/Core/Network/Sql (D-Bus on Linux for power
  inhibition), CMake, SQLite via Qt SQL, and asynchronous `QProcess`.
