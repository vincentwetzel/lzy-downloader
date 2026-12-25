# Coding Standards

Use this page for implementation, security, and test conventions. Behavioral
requirements live in [`SPEC.md`](SPEC.md), ownership in
[`ARCHITECTURE.md`](ARCHITECTURE.md), and settings in [`SETTINGS.md`](SETTINGS.md).
Read the relevant section only.

## Design and documentation

- Keep `src/ui/` presentation-only and `src/core/` responsible for behavior.
  Remove obsolete code instead of adding compatibility shims unless migration
  is requested.
- Keep production code under `src/`, tests/fixtures/helpers under `tests/`,
  and register Qt tests with `lzy_add_test(...)`.
- Keep every source file under 500 lines and Markdown under 100 KB. Update
  `CMakeLists.txt` for new source files, Qt modules, or dependencies; preserve
  existing build paths and use target-based CMake.
- Use Windows/MSVC-compatible code first. CI currently builds with Qt 6.12.1;
  retain Qt 6.2 source compatibility unless the project explicitly raises its
  minimum. Update affected documentation only; do not rewrite
  `docs/CHANGELOG_ARCHIVE.md`.

## C++ and Qt

- Use `PascalCase` classes, `camelCase` functions/locals, `UPPER_SNAKE_CASE`
  constants, and `m_` members. Prefer `const`, RAII, Qt parent ownership,
  smart pointers, `[[nodiscard]]`, `explicit`, and appropriate `noexcept`.
- Keep headers self-contained with `#pragma once`, forward declarations, and
  local -> Qt -> external -> standard-library includes. Use C++20 without
  sacrificing the supported Qt version.
- Use pointer-to-member `connect`, context-bound lambdas, and `deleteLater()`
  for event-driven QObjects. Guard external pointers and never emit while
  holding a mutex. Methods used with queued `invokeMethod` must be
  `Q_INVOKABLE`.
- Use `QStringLiteral`, `QString::arg()`/`std::format`, and `tr()` for UI text.
  Avoid magic values, C-style casts, old `SIGNAL()`/`SLOT()` macros, and
  blocking convenience APIs. Document public/complex APIs with Doxygen.
- Use palette-aware colors, flexible layouts, tooltips, accessible names, and
  descriptions. Do not add a native top-level `QMenuBar`, `QMenu`, or
  `QAction` navigation.

## Threads, processes, and data

- Never block the GUI thread with network, filesystem, database, or process
  work. Use signals/slots, worker threads, `QtConcurrent`, asynchronous
  `QProcess`, or queued calls; keep QWidget access on the GUI thread.
- Treat progress signals as an untrusted high-frequency input. Coalesce or
  throttle GUI rendering to a bounded rate, retain the newest state, and keep
  backend/API progress delivery separate from expensive QWidget repaint work.
- Keep high-volume child-process stdout/stderr parsing and progress aggregation
  off the GUI thread; create and own the QProcess in a dedicated worker thread,
  control it through queued calls, and bound delivery so stale progress work
  cannot accumulate. Never inspect or terminate a worker's child QObjects from
  the GUI thread.
- Keep FFmpeg/metadata post-processing, final file replacement, cleanup, and
  archive writes off the GUI thread. Avoid `BlockingQueuedConnection` from
  filesystem workers into the GUI; snapshot immutable settings or use an
  asynchronous callback so a slow drive or stalled event loop cannot deadlock
  completion.
- External FFmpeg stages must retain bounded machine-readable progress and
  elapsed timing. If process-resource telemetry is added, collect it from the
  owning worker thread with a platform-specific implementation and an explicit
  unavailable fallback; never enumerate or inspect child processes on the GUI
  thread. Keep diagnostic records free of credentials and unnecessary user paths.
- Queue-backup writes triggered by progress, completion, pause, or cancellation
  must snapshot state on the GUI thread and use one coalescing background
  writer; never start concurrent atomic replacements for the same backup.
  Synchronous persistence is reserved for an orderly shutdown flush.
- Never decode, scale, copy, or existence-check user media/thumbnail paths on
  the GUI thread. This includes mapped, removable, UNC, and slow local drives;
  perform the I/O in a worker and marshal only the finished image/state back to
  the GUI thread. A Windows Event 1002 is an application hang diagnostic, not
  proof of a native crash, so preserve enough logging and dump-capture support
  to distinguish event-loop starvation from an access violation.
- Shared `ConfigManager` instances may be read by worker threads, but all
  `QSettings` reads, writes, synchronization, and file-location queries must
  pass through the manager's serialized access boundary.
- Protect locks with RAII lockers and use `QPointer` for externally owned
  QObjects. Give child processes bounded watchdogs, UTF-8 byte-line parsing
  (including a final partial line), and process-tree cleanup.
- Start processes with `(program, QStringList)`, never a shell command string.
  Apply the managed Python UTF-8 environment. Build paths with `QDir`,
  `QFileInfo`, and `QStandardPaths`; use `QSaveFile` for critical state.
- Use prepared/bound SQLite queries and one Qt SQL connection per thread.
  Validate JSON types/keys, sanitize metadata before creating paths, and
  preserve resumable media partials during recovery.

## Security and external tools

- Validate external input, prevent traversal/injection, and never log tokens,
  cookies, credentials, or credential-bearing URLs. Keep user data on-device,
  use UUIDs for IDs, and protect `api_token.txt`.
- When logging external-downloader diagnostics, redact URL user information and
  query strings because media URLs may contain short-lived signed credentials.
- Keep Local API traffic bearer-authenticated, localhost/origin-checked,
  bounded, and routed through the manager. Use HTTPS and explicit network
  timeouts for remote traffic.
- Treat browser-companion cookie files as request-scoped credentials: validate
  URL/domain/path scope and size before writing Netscape format, accept only
  application-owned temporary paths, omit them from persistence/status, and
  remove them on terminal, rejection, and expiry paths. Native messaging must
  use bounded length-prefixed stdio and exact extension-origin allowlists.
- Preserve explicit binary overrides and resolver ownership tracking. Route
  package-managed updates through their manager; never silently replace a
  standalone external FFmpeg. Download app-managed binaries to unique staging
  paths, verify they can run before promotion, and remove failed staging files.
  Keep paired Windows FFmpeg/FFprobe `.exe` paths together.
- Keep Qt/OpenSSL/plugin deployment in the shared CMake helper. Release-only
  prerequisites must not become runtime settings or dependencies.

## Tests and handoff

- Add focused regression tests for changed logic using isolated temporary
  paths; never touch real user settings, archives, credentials, or package
  trees. Use `QT_QPA_PLATFORM=minimal` for headless Qt tests and ensure the
  required Qt platform/runtime DLLs are deployed with Windows test targets.
- `tests/run_headless_tests.py` configures a missing build tree, builds before
  CTest, and fails on configuration or build errors, timestamps output,
  summarizes pass/fail/not-run, runs CTest serially, invokes failed executables
  directly when CTest hides loader/runtime diagnostics, and supports
  `--suspects`. `--test NAME` builds only the focused test target.
  For Visual Studio, preserve the cache-selected vcpkg/MSBuild integration.
- Before app updates, save resumable state and stop child processes. Release
  packaging must preserve generated-version checks, publication only from
  `release-*` trigger tags, and matching SHA-256 manifests. Child commands
  inherit the invoking terminal.
