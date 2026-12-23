# Contributing to LzyDownloader

Thank you for helping improve LzyDownloader, a Qt desktop video, audio,
playlist, and gallery downloader built around yt-dlp and gallery-dl.

## Before opening an issue

- Search existing issues to avoid duplicates.
- Include the application version, operating system, and whether the issue
  occurs in the GUI, Local API, or headless/server mode.
- For download failures, include the relevant sanitized diagnostic and the
  downloader/tool versions. Never include browser cookies, API tokens, or URLs
  containing credentials.
- Do not request hardcoded behavior for one website. Site support should come
  from upstream yt-dlp/gallery-dl, generic URL or metadata handling, or an
  explicit user setting.

## Building and testing

LzyDownloader uses C++20, Qt 6, CMake, and the vcpkg manifest. The README
contains the normal Windows installation and source-build commands.

For Windows debug configuration, use `cmake --preset debug` and the
`build-debug` tree. If compiler metadata is incomplete or the cache was
created with a non-Ninja generator, use `cmake --fresh --preset debug` or
`tools/configure_debug.ps1`; do not create a parallel debug build tree.

Before submitting a pull request, run the focused tests relevant to your
change with `--test NAME`, which builds and runs only those targets. Then run
the helper once without `--test` for the complete headless test suite; do not
follow it with separate build and CTest commands. The reusable GitHub Actions
workflow also runs the full suite on pull requests and the main branches:

```powershell
python tests/run_headless_tests.py --build-dir build --config Release
```

The helper builds once before starting CTest and stops on compilation failure.
For Visual Studio builds it derives vcpkg manifest/MSBuild properties from the
CMake cache, so direct-Qt and vcpkg-toolchain configurations use their
corresponding integration mode. Opaque test failures are diagnosed by running
the failed executables directly, without a second CTest pass. Use `--suspects`
to rerun only the tests recorded as failed by the preceding run.

When GitHub Actions reports a build or test failure, reproduce it locally
before editing a workflow. Prefer the closest native Windows toolchain; WSL is
also suitable for CMake/Qt test debugging when it has the required packages.
Use a separate build directory and rerun the cached suspects first:

```powershell
python .\tests\run_headless_tests.py `
  --build-dir build-windows-rerun `
  --config Release `
  --verbose `
  --suspects
```

In WSL/Linux, use the same command with `python3` and a separate build
directory such as `build-wsl-rerun`. The helper runs CTest serially. For opaque
failures it launches failed test executables directly with verbose QtTest
diagnostics, without repeating the CTest pass. After the focused run passes,
run the same command without `--suspects` and require `Result: PASS`. Native Windows
remains the decisive check for Windows-specific loader or heap failures; WSL
validates the portable C++/Qt behavior but cannot reproduce those failures.
Change workflow configuration only when the failure cannot be reproduced
locally and the evidence points to CI setup, runner state, or workflow
orchestration.

Tagged releases call the same workflow as a required gate before the
cross-platform packaging matrix and publish job.

The `TestDownloadManager` coverage includes a slow-probe smoke test. It takes
up to the 45-second playlist watchdog and verifies that ordinary URLs fall
back to the downloader while explicit playlist URLs fail without starting a
direct-download worker.

Keep the GUI responsive, preserve the temporary-download-to-final-file
lifecycle, and update the maintained documentation when behavior changes.
Queue and history persistence must snapshot on the GUI thread and write through
their coalescing background writers; only orderly shutdown may use the
synchronous queue-state flush. Regression tests should cover both responsiveness
and shutdown ordering when touching these paths.
Production code belongs under `src/`; tests and fixtures belong under `tests/`.
The browser companion boundary is split between `src/integration/` and the
separate browser-extension project: keep native-messaging protocol changes,
cookie validation, Local API scoping, and extension registration documentation
synchronized across both repositories.

## Pull requests

1. Create a focused branch from the default branch.
2. Make the smallest complete change that solves the problem.
3. Add or update regression coverage when behavior changes.
4. Update user-facing docs/changelog and the relevant active documentation.
5. Describe the user-visible behavior and validation performed in the pull
   request.

Please do not commit downloaded binaries, build directories, credentials, or
personal settings.
