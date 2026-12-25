# LzyDownloader 1.2.72

This release improves browser-cookie setup, app-managed tool updates, and
download type recovery.

## Highlights

- Browser-cookie checks can now succeed once yt-dlp confirms cookie
  extraction, even when a later sample-site request fails. Setup dialogs also
  explain missing Gallery tools and link to External Tools.
- App-managed binary installs and updates now stage and validate downloads
  before replacing active executables across supported platforms. Update
  checks keep the GUI responsive, and failure output remains available for
  review.
- Eligible video or audio failures can retry with gallery-dl when bundled
  extractor data matches the URL. Gallery extractor failures can retry once
  with yt-dlp while retaining the job ID and showing the corrected type and
  preview.
- GitHub Actions updates the Windows MSVC setup, Linux cache, and release
  artifact actions for Node.js 24 compatibility.

See the [full changelog](https://github.com/vincentwetzel/lzy-downloader/blob/v1.2.72/CHANGELOG.md)
for details.
