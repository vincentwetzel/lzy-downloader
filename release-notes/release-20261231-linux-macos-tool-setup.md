# LzyDownloader 1.2.74

- Linux users can install supported tools through apt with administrator
  authorization handled by PolicyKit when available. Ubuntu/Debian package
  options now include yt-dlp and gallery-dl.
- macOS tool discovery checks standard Homebrew and MacPorts locations when the
  app starts with a limited `PATH`. App-managed yt-dlp and Deno installation
  also works when wget is available and curl is not.
- AppImage and macOS DMG builds now include both extractor catalogs beside the
  application executable so Supported Sites can load them after installation.

Download the latest Windows, Linux, or macOS build from the assets attached to
this release.
