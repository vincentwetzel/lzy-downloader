# LzyDownloader 1.2.66

- Subtitle downloads now wait five seconds between requests to reduce bursts that can trigger HTTP 429 responses.
- Rate-limit proxy diagnostics now include local client requests, CONNECT outcomes, upstream socket errors, and connection byte counts. Captured aria2 output and failure summaries redact URL credentials and query strings.
- Refreshed the yt-dlp and gallery-dl extractor catalogs.

The GitHub Actions release workflow will publish the Windows installer, Linux AppImage, Intel macOS DMG, Apple Silicon macOS DMG, and SHA-256 manifests after the test gate and platform builds pass.
