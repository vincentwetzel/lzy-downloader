# Settings Reference Guide

This is the key/type reference for the Qt-native `QSettings` INI file
`settings.ini`. Invalid or legacy values are discarded and replaced with
documented defaults; Python `configparser` compatibility is not required.

Download identity, retry/recovery, disk-full handling, destination replacement,
power inhibition, progress classification, and footer layout are runtime/UI
policies, not settings. They are specified in `docs/SPEC.md`. The relevant
user-visible defaults here are `DownloadOptions/prefix_playlist_indices=true`
(zero-padded playlist audio filenames) and the settings tables below.

---

## Table of Contents

- [General](#general)
- [Paths](#paths)
- [Video](#video)
- [Audio](#audio)
- [Livestream](#livestream)
- [Metadata](#metadata)
- [Subtitles](#subtitles)
- [Binaries](#binaries)
- [DownloadOptions](#downloadoptions)
- [SortingRules](#sortingrules)
- [MainWindow / UI / Geometry](#mainwindow--ui--geometry)

---

## General

Application-wide settings that control theme, cookie handling, clipboard behavior, and other global options.

| Key | Type | Default | Description |
|-----|------|---------|-------------|
| `output_template` | String | `%(title)s [%(uploader)s][%(upload_date>%Y-%m-%d)s][%(id)s].%(ext)s` | Default filename template for yt-dlp downloads. Used as fallback when type-specific templates are not set. |
| `output_template_video` | String | *(empty; inherits `output_template`)* | Optional video-specific yt-dlp filename template. Validated asynchronously with `yt-dlp` before saving. |
| `output_template_audio` | String | *(empty; inherits `output_template`)* | Optional audio-specific yt-dlp filename template. Validated asynchronously with `yt-dlp` before saving. |
| `gallery_output_template` | String | `{category}/{id}_{filename}.{extension}` | Filename template for gallery-dl downloads. Uses gallery-dl's own template syntax. |
| `theme` | String | `System` | Application visual theme. Options: `System`, `Light`, `Dark`. |
| `cookies_from_browser` | String | `None` | Browser to use for authentication when needed for video/audio downloads and metadata-only playlist probes. Options: installed browser names (e.g., `Firefox`, `Chrome`) or `None`. Downloads start without browser cookies and retry once with them only after yt-dlp reports an explicit sign-in, age-verification, membership, CAPTCHA, or possibly authentication-related empty-media response. Playlist probes may use the configured browser cookies for authenticated metadata access and do not download media. |
| `gallery_cookies_from_browser` | String | `None` | Browser to use for gallery authentication when needed. Options: same as above or `None`. Gallery downloads start without browser cookies and retry once with them only after an explicit authentication diagnostic. |
| `sponsorblock` | Boolean | `false` | Enable SponsorBlock integration to skip sponsored segments in downloaded videos. Uses forced keyframes to preserve A/V sync. |
| `auto_paste_mode` | Integer | `0` | Clipboard auto-paste behavior. See [Auto-Paste Modes](#auto-paste-modes) below. |
| `single_line_preview` | Boolean | `false` | Display the command preview in single-line mode on the Start tab. |
| `restrict_filenames` | Boolean | `false` | Restrict downloaded filenames to ASCII characters only for maximum compatibility. |
| `max_threads` | String | `4` | Maximum number of concurrent downloads to start automatically across all LzyDownloader surfaces running for the user, including the GUI and Discord/server mode. Users may raise this during a session, but startup clamps persisted values back to `4` to avoid aggressive resume storms. |
| `playlist_logic` | String | `Ask` | Default playlist handling mode. Options: `Ask`, `Download All (no prompt)`, `Download Single (ignore playlist)`. A caller-supplied request-level `playlist_logic` value takes precedence over this default; invalid values become `Ask`. In `Ask` mode, detected multi-item playlists can be queued entirely, narrowed through the partial range/checkbox selector, reduced to the first item, or cancelled. `Download All` expands the playlist and queues each entry; `Download Single` selects one entry from a playlist-only URL. Non-interactive requests always use `Download All (no prompt)`. |
| `rate_limit` | String | `Unlimited` | Shared HTTP/HTTPS download rate cap shown on the Start tab. Options: `Unlimited`, `128 KB/s`, `256 KB/s`, `500 KB/s`, `1 MB/s`, `2 MB/s`, `5 MB/s`, `10 MB/s`. KB/MB rates use 1024-based units. One cap is shared across active downloads and can be changed while they run. If the local proxy cannot start, downloads fall back to the launch-time per-process cap. |
| `override_archive` | Boolean | `false` | Allow intentional re-downloads that would otherwise be blocked by archive/duplicate detection. A matching restored stopped/failed entry may be replaced; genuinely paused entries remain protected. |
| `exit_after` | Boolean | `false` | Exit the app automatically after the queue fully finishes. Always resets to `false` on application startup. The delayed shutdown re-checks queued and active counts before quitting. |
| `language` | String | `🇺🇸 English` | UI language selector value stored by the main window. |
| `enable_local_api` | Boolean | `false` | Enable the localhost API server for trusted local integrations like Discord bots. |
| `local_api_port` | Integer | `8765` | Localhost API port. Valid values are `1024` through `65535`; changing it restarts the server and updates local integration discovery. |
| `show_debug_console` | Boolean | `true` (Debug) / `false` (Release) | Show or hide the command prompt / debug console window while the application is running. |
| `warn_stable_yt_dlp` | Boolean | `true` | Controls whether the runtime popup warns when the detected `yt-dlp` build looks like a stable release instead of a nightly build. This preference is currently changed from the popup itself, not a dedicated settings page. |

### Auto-Paste Modes

| Index | Mode | Behavior |
|-------|------|----------|
| `0` | Disabled | No automatic pasting. |
| `1` | Auto-paste on app focus or hover | Pastes clipboard content when the application gains focus or the URL field is hovered. |
| `2` | Auto-paste on new URL in clipboard | Pastes when a new URL is detected in the clipboard. |
| `3` | Auto-paste & enqueue on app hover | Pastes and immediately adds to the download queue when the pointer enters the application window. It does not also enqueue on `WindowActivate`, preventing one focus transition from submitting the URL twice. |
| `4` | Auto-paste & enqueue on new URL in clipboard | Pastes and enqueues when a new URL is detected in the clipboard. |

Internally, clipboard-triggered auto-paste uses a short debounce window of roughly 500 ms plus queue-level duplicate detection, so rapid clipboard notifications do not enqueue the same URL multiple times while still allowing quick successive copies.
Clipboard auto-paste accepts URLs matched by the bundled downloader extractor data. It checks URL patterns for all bundled extractors when those patterns are compatible; domain matching is the fallback for entries without usable patterns. Manual URL entry remains available for other URLs.

While the application update check, update prompt, or installer handoff is active,
clipboard-triggered paste/enqueue is deferred so it cannot start work while the
application is preparing to close for an update. If the update is cancelled or
otherwise does not install, the latest deferred clipboard action is replayed after
startup setup completes.

---

## Paths

File system locations for download directories.

| Key | Type | Default | Description |
|-----|------|---------|-------------|
| `completed_downloads_directory` | String | *(user prompt on first launch)* | The directory where finished downloads are moved to after verification. |
| `temporary_downloads_directory` | String | *(derived from completed_downloads_directory)* | The directory used for active/in-progress downloads. Automatically set when `completed_downloads_directory` is updated. |

> **Note:** The `temporary_downloads_directory` is automatically derived from the `completed_downloads_directory` if not explicitly set. Runtime cleanup and download builders share one fallback resolver: configured temporary directory, `<completed_downloads_directory>/temp_downloads`, then `<OS temp>/LzyDownloader` when neither setting is available. After queue restoration, startup asynchronously removes only orphaned direct-child UUID folders; restored stopped/failed folders, non-UUID folders, symlinks, and the shared root are preserved. Downloads follow a lifecycle: download to temp dir -> verify file stability -> move to completed directory. Terminal finalization also removes the guarded UUID folder on missing output, missing gallery output, or destination-replacement failure; stopped downloads retain their partial files for resume.

---

## Video

Default settings for video downloads. These options are bypassed when "Select at Runtime" is chosen for quality.

| Key | Type | Default | Description |
|-----|------|---------|-------------|
| `video_quality` | String | `best` | Default video quality. Options: `Select at Runtime`, `best`, `2160p`, `1440p`, `1080p`, `720p`, `480p`, `360p`, `240p`, `144p`, `worst`. |
| `video_codec` | String | `H.264 (AVC)` | Default video codec. Options: `Default`, `H.264 (AVC)`, `H.265 (HEVC)`, `VP9`, `AV1`, `ProRes (Archive)`, `Theora`. |
| `video_extension` | String | `mp4` | Default video file extension. Options change dynamically based on selected codec. |
| `video_audio_codec` | String | `AAC` | Default audio codec embedded in video files. Options: `Default`, `AAC`, `Opus`, `Vorbis`, `MP3`, `FLAC`, `PCM`. |
| `video_multistreams` | String | `Default Stream` | Controls multi-stream selection behavior for video downloads. |

### Codec-Extension Compatibility

| Video Codec | Available Extensions | Available Audio Codecs |
|-------------|---------------------|------------------------|
| H.264 (AVC) | `mp4`, `mkv` | `Default`, `AAC`, `MP3`, `FLAC`, `PCM` |
| H.265 (HEVC) | `mp4`, `mkv` | `Default`, `AAC`, `MP3`, `FLAC`, `PCM` |
| VP9 | `webm`, `mkv` | `Default`, `Opus`, `Vorbis`, `AAC` |
| AV1 | `webm`, `mkv` | `Default`, `Opus`, `Vorbis`, `AAC` |
| ProRes (Archive) | `mov` | `Default`, `PCM`, `AAC` |
| Theora | `ogv` | `Default`, `Vorbis` |
| Default | `mp4`, `mkv`, `webm` | `Default`, `AAC`, `Opus`, `Vorbis`, `MP3`, `FLAC`, `PCM` |

---

## Audio

Default settings for audio-only downloads. These options are bypassed when "Select at Runtime" is chosen for quality.

| Key | Type | Default | Description |
|-----|------|---------|-------------|
| `audio_quality` | String | `best` | Default audio quality. Options: `Select at Runtime`, `best`, `320k`, `256k`, `192k`, `128k`, `96k`, `64k`, `32k`, `worst`. |
| `audio_codec` | String | `Opus` | Default audio codec. Options: `Default`, `Opus`, `AAC`, `Vorbis`, `MP3`, `FLAC`, `WAV`, `ALAC`, `AC3`, `EAC3`, `DTS`, `PCM`. |
| `audio_extension` | String | `opus` | Default audio file extension. Options change dynamically based on selected codec. |
| `audio_multistreams` | String | `Default Stream` | Controls multi-stream selection behavior for audio downloads. |

### Codec-Extension Compatibility (Audio)

| Audio Codec | Available Extensions |
|-------------|---------------------|
| Opus | `opus` |
| AAC | `m4a`, `aac` |
| Vorbis | `ogg` |
| MP3 | `mp3` |
| FLAC | `flac` |
| WAV / PCM | `wav` |
| ALAC | `m4a`, `alac` |
| AC3 / EAC3 / DTS | `ac3`, `eac3`, `dts` |
| Default | `mp3`, `m4a`, `opus`, `wav`, `flac` |

---

## Livestream

Settings specific to downloading live broadcasts.

| Key | Type | Default | Description |
|-----|------|---------|-------------|
| `live_from_start` | Boolean | `false` | Record the livestream from the beginning instead of the current live edge. |
| `wait_for_video` | Boolean | `true` | Wait for an upcoming livestream to start instead of failing immediately. |
| `wait_for_video_min` | Integer | `60` | Minimum seconds to wait between retries. Startup and argument construction clamp this to at least `15` seconds. |
| `wait_for_video_max` | Integer | `300` | Maximum seconds to wait between retries. Startup and argument construction ensure this is greater than `wait_for_video_min`; invalid values become `wait_for_video_min + 45`. |
| `download_as` | String | `MPEG-TS` | Format to download the livestream. Options: `MPEG-TS`, `MKV`. |
| `use_part` | Boolean | `true` | Use `.part` files during download. |
| `quality` | String | `best` | Quality of the livestream. Options: `best`, `1080p`, `720p`, etc. |
| `convert_to` | String | `None` | Convert the finished stream to another format via FFmpeg. Options: `None`, `mp4`, `mkv`, `flv`, `webm`, etc. |

---

## Metadata

Settings for embedding metadata, thumbnails, and chapter information into downloaded files.

Audio artwork is preserved by default. During audio finalization, the app
samples complete candidate border edges and automatically removes
high-confidence symmetric pillarbox/letterbox borders when the remaining
artwork is square; ambiguous images are left unchanged.
The former `crop_artwork_to_square` setting is retired and is no longer read.

| Key | Type | Default | Description |
|-----|------|---------|-------------|
| `use_aria2c` | Boolean | `false` | Use aria2c as an external downloader for segmented, concurrent non-livestream downloads. The generated aria2c options use bounded retry/backoff and a conservative per-server connection limit. Transient exit codes 2, 5, 6, and 29; exit code 1 with the recognized remote EOF or Windows unreachable-network diagnostic; or a missing expected media `.part` output may trigger one native yt-dlp fallback while preserving media `.part` files. Exit code 22 with an unsuccessful HTTP 403 response first retries once with aria2c after clearing stale metadata, then falls back once to native yt-dlp if the 403 repeats. Livestreams use yt-dlp's native downloader so wait/finish-now behavior remains reliable. |
| `embed_chapters` | Boolean | `true` | Embed chapter markers into video files when available. |
| `embed_metadata` | Boolean | `true` | Embed metadata (title, artist, description, etc.) into downloaded files. |
| `embed_thumbnail` | Boolean | `true` | Embed thumbnail images into downloaded files as cover art. Audio sidecars are normalized before embedding; containers supported by the app-side rewrite are then remuxed by the app, while formats such as Opus, Ogg/Vorbis, ADTS AAC, and WAV use yt-dlp's native embedding path. |
| `high_quality_thumbnail` | Boolean | `true` | Use a higher-quality thumbnail source when available. |
| `convert_thumbnail_to` | String | `jpg` | Convert embedded thumbnails to this format. Options: `None`, `jpg`, `png`. |
| `generate_folder_jpg` | Boolean | `true` | Generate a `folder.jpg` file for audio playlists. This setting strictly applies to explicit full playlist/multi-item batch downloads, bypassing single-item tracks and partial playlist selections. |
| `force_playlist_as_album` | Boolean | `false` | For audio playlist downloads, force the `album` tag to the playlist title and `album_artist` to `Various Artists`. Playlist detection uses playlist index, playlist title, or explicit playlist flags. Track-level `artist` preservation/fallback is applied independently when metadata embedding is enabled. |

---

## Subtitles

Configuration for subtitle downloading and embedding.

| Key | Type | Default | Description |
|-----|------|---------|-------------|
| `languages` | String | `en` | Comma-separated list of subtitle language codes to download (e.g., `en,es,fr`). Supports special values: `runtime`, `all`, `auto`, `live_chat`. |
| `embed_subtitles` | Boolean | `true` | Embed subtitles directly into the video file when available. |
| `write_subtitles` | Boolean | `false` | Write subtitles to separate files alongside the video. |
| `write_auto_subtitles` | Boolean | `true` | Include automatically-generated subtitles when downloading. |
| `format` | String | `srt` | Subtitle file format. Options: `srt`, `vtt`, `ass`. Disabled when `embed_subtitles` is enabled. |

Active livestreams omit `live_chat` and `all` from their subtitle selection
because yt-dlp's live-chat download runs until the broadcast ends and cannot
share the same process with the media transfer. Other explicitly selected
subtitle languages still download. Replays can still download live-chat
transcripts and all subtitles.

### Available Subtitle Languages

The subtitle language picker includes the following options:

**Special Values:**
- `runtime` — Select at Runtime
- `all` — All available languages
- `auto` — Auto-generated subtitles only
- `live_chat` — Live chat transcripts

**Language Codes:** `en` (English), `es` (Spanish), `fr` (French), `de` (German), `it` (Italian), `pt` (Portuguese), `ru` (Russian), `ja` (Japanese), `ko` (Korean), `zh-Hans` (Chinese Simplified), `zh-Hant` (Chinese Traditional), `ar` (Arabic), `hi` (Hindi), `bn` (Bengali), `pa` (Punjabi), `tr` (Turkish), `vi` (Vietnamese), `id` (Indonesian), `nl` (Dutch), `pl` (Polish), `sv` (Swedish), `fi` (Finnish), `no` (Norwegian), `da` (Danish), `el` (Greek), `cs` (Czech), `hu` (Hungarian), `ro` (Romanian), `uk` (Ukrainian), `th` (Thai).

---

## Binaries

Manual path overrides for external executables. If not set, the application auto-detects binaries from the app-local `bin` folder, system PATH, and user-local install locations. Startup stores companion `<binary>_auto_detected` flags so it can refresh stale automatic paths without replacing explicit user-selected paths.

| Key | Type | Default | Description |
|-----|------|---------|-------------|
| `yt-dlp_path` | String | *(auto-detected)* | Path to the `yt-dlp` executable. **Required.** |
| `ffmpeg_path` | String | *(auto-detected)* | Path to the `ffmpeg` executable. **Required.** |
| `ffprobe_path` | String | *(auto-detected)* | Path to the `ffprobe` executable. **Required.** |
| `deno_path` | String | *(auto-detected)* | Path to the `deno` executable. **Required** (for JS runtime support). |
| `gallery-dl_path` | String | *(auto-detected)* | Path to the `gallery-dl` executable. Required for gallery downloads; optional otherwise. |
| `aria2c_path` | String | *(auto-detected)* | Path to the `aria2c` executable. *Optional.* |
| `<binary>_auto_detected` | Boolean | `true` | Marks whether the saved `<binary>_path` came from automatic discovery. Startup may temporarily clear and refresh auto-detected paths, but must preserve Browse-selected and explicitly installed paths, including app-managed paths. |
| `<binary>_update_available` | Boolean | `false` | Runtime status flag used by the External Tools page to show an update warning for a detected tool. Cleared when overrides are changed. |
| `<binary>_latest_version` | String | *(empty)* | Runtime status value used with `<binary>_update_available` to display the newest detected version. Update-available checks persist it for all install sources; it is cleared when overrides are changed. |
| `setup_completed` | Boolean | `false` | Marks that the first interactive binary setup has been completed. Existing configurations with saved tool paths are migrated without showing the setup again. Invalid values reset to `false`. |
| `prefer_app_managed` | Boolean | `false` | When true, selects app-managed copies in the app-data `bin` folder ahead of auto-detected system copies. Explicit external overrides still win. Invalid values reset to `false`. |
| `automatic_update_frequency` | String | `daily` | Cadence for automatic updates of app-managed tools: `launch`, `daily`, or `weekly`. Invalid values are reset to `daily`. |
| `<binary>_last_automatic_update` | Integer | `0` | UTC epoch seconds of the latest automatic update attempt, used to enforce the selected update cadence. |

> **Binary Resolution Order:** Explicit external paths always win. Otherwise the selected preference chooses app-managed `bin` copies before system candidates, or system candidates before app-managed copies. The resolver then probes candidates in that preferred group with a short timeout and prefers the newest usable candidate.

On Linux, an auto-detected system FFmpeg/FFprobe pair is compared with the
installed package-manager candidate (apt, DNF, or Pacman), not with an upstream
release from another distributor. The External Tools update action can run the
system package update or install a private FFmpeg/FFprobe pair from the current
FFmpeg-Builds LGPL release. The app-managed installer is offered on x86_64 when
`curl`, `python3`, and `tar` are available. FFmpeg and FFprobe are updated as a
pair.

The External Tools page marks an installer as **(Recommended)** only when it writes a private app-managed copy to `<app data>/LzyDownloader/bin` (on Windows, `%LOCALAPPDATA%\\LzyDownloader\\bin`). Existing system tools and explicit Browse paths remain valid. Package-manager options remain available as explicit alternatives, but install to locations owned by WinGet, Scoop, Chocolatey, Homebrew, or the platform package manager rather than LzyDownloader's `bin` folder. On every supported OS, direct yt-dlp installs target the app-managed folder; Deno's direct installer also targets it without adding it to the user's `PATH`. Windows additionally provides direct app-managed FFmpeg/FFprobe and gallery-dl installers. Pip-based yt-dlp updates continue to allow prerelease/nightly builds and request the `default` extra, including the compatible `yt-dlp-ejs` challenge solver. The updater uses the resolved script's Python interpreter when it can identify one, otherwise it falls back to Python on `PATH`; that fallback may select another environment on systems with multiple Python installs. Pip updates other extra dependencies only when needed to satisfy yt-dlp's requirements. Non-modal output windows preserve command output while letting users continue in the app; **Hide** leaves the operation running. Successful operations show a completion message and close after a short delay unless **Keep output window open when finished** is selected. Failures retain their output for troubleshooting. Version checks are bounded by short watchdogs, install/update helpers close stdin so package aliases cannot hang waiting for input, and successful updates clear update-warning flags before refreshing binary status. Explicit Browse selections and completed local installs are stored as non-auto-detected overrides; Windows FFmpeg/FFprobe pair installs persist both `.exe` paths. Installation command previews use a bounded, horizontally scroll-free text area that wraps long tokens.

Startup presents one **Set Up Required Tools** checklist for missing tools and available updates. Missing rows display the recommended installer label and install an app-managed copy; detected rows display **Update** and retain the resolved path's ownership. **Update All** runs supported installs and upgrades sequentially, updates each row with its result, and keeps manual-only updates available in the same checklist.

Transfer progress recovery is automatic and is not a persisted setting: when yt-dlp omits `requested_downloads`, the worker uses matching format sizes. Progress bytes, speed, and ETA are taken from yt-dlp or aria2 output; the worker does not infer progress from temporary `.part` file length.

Active download rows display one detailed progress bar for the current transfer
or processing stage; there is no user setting for an aggregate secondary bar.

---

## DownloadOptions

Additional download behavior and UI preferences.

| Key | Type | Default | Description |
|-----|------|---------|-------------|
| `split_chapters` | Boolean | `false` | Split video chapters into separate files during download. |
| `download_sections_enabled` | Boolean | `false` | If enabled, a dialog will appear before downloading to let you specify time ranges or chapters to download. |
| `ffmpeg_cut_encoder` | String | `cpu` | Encoder mode used for yt-dlp's accurate FFmpeg cut pass. Options include `cpu`, `nvenc_h264`, `qsv_h264`, `amf_h264`, `videotoolbox_h264`, and `custom`; unavailable hardware options are hidden in the UI after probing FFmpeg and local GPUs. Built-in hardware presets favor speed for large SponsorBlock/section cuts. |
| `ffmpeg_cut_custom_args` | String | *(empty)* | Custom FFmpeg output arguments used only when `ffmpeg_cut_encoder` is set to `custom`. |
| `prefix_playlist_indices` | Boolean | `true` | Prefix playlist downloads with a padded index such as `01 - `. Users may explicitly disable playlist filename prefixes. Audio playlist items also receive the unpadded playlist index as the track number when metadata embedding is enabled. |
| `auto_clear_completed` | Boolean | `false` | Automatically clear completed downloads from the Active Downloads tab. |
| `geo_verification_proxy` | String | *(empty)* | Proxy URL for geo-restricted content (e.g., `http://proxy.server:port`). |

---

## SortingRules

User-defined rules for organizing downloaded files. Stored as numbered sections.

### Structure

Sorting rules are stored under the `[SortingRules]` section with a `count` key and indexed entries:

```ini
[SortingRules]
count=2
1={"condition":"type","target":"Movies/%(title)s","type":"video","value":"movie"}
2={"condition":"uploader","target":"Channels/%(uploader)s/%(title)s","value":"some_channel"}
```

### Rule Fields

| Field | Type | Description |
|-------|------|-------------|
| `type` | String | Download type filter: `video`, `audio`, `gallery`, or `any`. |
| `condition` | String | Matching condition. See [Conditions](#conditions) below. |
| `value` | String | The value(s) to match against (depends on condition). |
| `target` | String | The output path template if the rule matches. |

### Conditions

| Condition | Description | Value Format |
|-----------|-------------|--------------|
| `type` | Matches the download type. | `video`, `audio`, `gallery` |
| `uploader` | Matches the content uploader/channel. | Uploader name |
| `url_contains` | URL contains a specific string. | Substring to match |
| `is_one_of` | Value is one of a list. | Comma-separated list (sorted alphabetically on save) |
| `greater_than` | Numeric comparison (greater than). | Numeric threshold |
| `less_than` | Numeric comparison (less than). | Numeric threshold |

> **Priority:** Rules are evaluated in priority order (1 = highest). The first matching rule determines the output directory via the `SortingManager`.

---

## MainWindow / UI / Geometry

Internal settings for window state and UI layout. Qt manages these values;
avoid editing them manually.

| Key Group | Description |
|-----------|-------------|
| `MainWindow` | Main window geometry, position, and state (maximized, etc.). |
| `UI` | UI-related preferences such as splitter states and tab indices. |
| `Geometry` | Additional geometric configuration for dialogs and widgets. |

---

## Settings File Location

### Runtime behavior synchronization

Playlist probing and accurate-cut resource limits are runtime policies, not user settings. They apply consistently to GUI, CLI, API, server, headless, and background launches. The cut encoder and custom FFmpeg arguments remain the user-configurable controls; custom arguments are appended after the safe synchronization defaults and may intentionally override them.

The `settings.ini` file is stored in the application-local data directory used
by `QStandardPaths::AppLocalDataLocation`:
- **Windows:** `%LOCALAPPDATA%\LzyDownloader\settings.ini`
- **Linux:** `~/.local/share/LzyDownloader/settings.ini`
- **macOS:** `~/Library/Application Support/LzyDownloader/settings.ini`

This file is the single source of truth for user preferences in GUI and server/headless/background modes. Obsolete `Server/settings.ini` files are not used; if the main settings file is missing, the app may copy an old server settings file back to this shared location once.

## Queue Backup Location

Active, paused, and stopped downloads are automatically serialized to a JSON file so they can be resumed across application restarts:
- **Windows:** `%LOCALAPPDATA%\LzyDownloader\downloads_backup.json`
- **Linux:** `~/.local/share/LzyDownloader/downloads_backup.json`
- **macOS:** `~/Library/Application Support/LzyDownloader/downloads_backup.json`

All launch modes attach to one coordinator, so they use this same queue backup.
Opening the GUI while headless work is active reveals the coordinator's current
Active Downloads queue rather than restoring a separate copy.
On first use, a legacy `Server/downloads_backup.json` is moved here when this
shared file does not already exist.

Stopped and failed entries also retain the latest known temporary file paths needed for resume and cleanup workflows. This allows the Active Downloads tab's `Clear Temp` action to appear only when associated temporary files still exist and to remove tracked partial media, sidecar metadata, thumbnails, and downloader state files even after an app restart. Queue rows can begin a bounded asynchronous thumbnail request immediately when persisted or newly queued metadata contains a remote thumbnail URL; local thumbnail decoding, owned-temp checks, queue-backup writes, and history-cache copies are also performed off the GUI thread. Queue and history writes are coalesced so a slow filesystem cannot block progress or start concurrent atomic replacements; shutdown waits for the final queue snapshot.

The Download History tab stores `download_history.json` in the same
application-local data directory. The file is an ordered JSON array of entries
containing IDs, titles, source URLs, file paths, timestamps, sizes, durations,
and thumbnail references. Rows follow the array order, so its final object
corresponds to the bottom history row. The cache is included in update/installer
preservation checks. The separate `download_archive.db` tracks duplicates.
See [history retention and rendering](SPEC.md#3-user-interface) for behavior.

On restore, the queue loader validates that each `downloads_backup.json` array entry is an object. Malformed non-object entries are skipped and logged rather than being resumed.

## Local API Token Location

When `General/enable_local_api` is enabled in GUI mode, or when `--server`, `--headless`, or `--background` explicitly starts the API, the API token is stored as `api_token.txt` in the app-local data directory:
- **Windows:** `%LOCALAPPDATA%\LzyDownloader\api_token.txt`
- **Linux:** `~/.local/share/LzyDownloader/api_token.txt`
- **macOS:** `~/Library/Application Support/LzyDownloader/api_token.txt`

The active Local API port is published alongside the token as
`api_port.txt` in the same app-local data directory. It is a discovery file,
not an authentication secret.

All launch modes use this same token because they attach to the same Local API
owner.
On first use, a legacy `Server/api_token.txt` is moved here when this shared
token does not already exist.

The server binds only to `127.0.0.1:<local_api_port>`, defaulting to `8765`. Requests must include `Authorization: Bearer <token>`. Supported endpoints are `POST /enqueue` with a JSON `url` field plus optional `type` (`video`, `audio`, or `gallery`), optional caller-provided `id`, and optional boolean `override_archive` (also accepted under `options`) for intentional re-downloads; authenticated `POST /cancel` with `job_id` for tracked jobs; and `GET /status`. If `id` is omitted, LzyDownloader generates a UUID.

The active port is published as `api_port.txt` in the app-local data directory. The Discord bridge and browser native-messaging host read this file and fall back to `8765` when it is absent or invalid.

The browser companion adds a bounded `client_id` to scope status and
cancellation to that browser client. Its enqueue request may contain a JSON
cookie array; LzyDownloader validates each cookie's host, URL path boundary,
secure transport, expiration, field size, and control characters, writes a
temporary Netscape-format file, and passes only that file to yt-dlp.
Cookie paths are removed from queue backups and public status snapshots, then
deleted when the job reaches a terminal/removal path. Expired owned cookie files
are swept at startup. This request-scoped authentication does not change the
saved browser selection in `settings.ini`.

## Log File Location

Application logs are stored in the same application-local data directory:
- **Windows:** `%LOCALAPPDATA%\LzyDownloader\LzyDownloader_YYYY-MM-dd_HH-mm-ss.log`
- **Linux:** `~/.local/share/LzyDownloader/LzyDownloader_YYYY-MM-dd_HH-mm-ss.log`
- **macOS:** `~/Library/Application Support/LzyDownloader/LzyDownloader_YYYY-MM-dd_HH-mm-ss.log`

Server/headless/background logs are isolated under the `Server/` subfolder.

**Log Retention:** Each app launch creates a fresh timestamped log file, and startup cleanup keeps only the 5 most recent logs. Legacy size-rotated `LzyDownloader.log.*` files are also deleted if they are still present from older builds.

### Canonical Format

The C++ port rewrites `settings.ini` on save to ensure a canonical layout:
- Removes legacy sections like `[%General]`
- Removes deprecated duplicate keys
- Preserves all valid settings including `SortingRules`
- Uses Qt-native `QSettings` formatting; Python `configparser` compatibility is no longer required

### Reset to Defaults

When resetting to defaults via Advanced Settings, the following are **preserved**:
- **Path settings:** `completed_downloads_directory`, `temporary_downloads_directory`
- **Theme:** `theme`
- **Output templates:** `output_template`, `output_template_video`, `output_template_audio`, `gallery_output_template`
- **Binary paths:** All `Binaries/*` settings
- **Sorting rules:** Entire `[SortingRules]` group
- **Window state:** `MainWindow`, `UI`, `Geometry` groups

All other settings are reset to their default values.

---

## Quick Reference: Settings by UI Location

| UI Location | Setting Section | Key(s) |
|-------------|----------------|--------|
| **Advanced Settings → Essentials** | `Paths` | `completed_downloads_directory`, `temporary_downloads_directory` |
| **Advanced Settings → Essentials** | `General` | `theme`, `enable_local_api`, `local_api_port`, `show_debug_console`, `cookies_from_browser`, `gallery_cookies_from_browser` |
| **Advanced Settings → Files & Tags** | `General` | `output_template`, `output_template_video`, `output_template_audio`, `gallery_output_template` |
| **Advanced Settings → Download Flow** | `Metadata` | `use_aria2c` |
| **Advanced Settings → Download Flow** | `General` | `sponsorblock`, `auto_paste_mode`, `single_line_preview`, `restrict_filenames`, `embed_chapters` |
| **Advanced Settings → Download Flow** | `DownloadOptions` | `split_chapters`, `download_sections_enabled`, `ffmpeg_cut_encoder`, `ffmpeg_cut_custom_args`, `prefix_playlist_indices`, `auto_clear_completed`, `geo_verification_proxy` |
| **Advanced Settings → Files & Tags** | `Metadata` | `embed_metadata`, `embed_thumbnail`, `high_quality_thumbnail`, `convert_thumbnail_to`, `generate_folder_jpg`, `force_playlist_as_album` |
| **Advanced Settings → Files & Tags** | `Subtitles` | `languages`, `embed_subtitles`, `write_subtitles`, `write_auto_subtitles`, `format` |
| **Advanced Settings → External Tools** | *(N/A - runtime only)* | yt-dlp/gallery-dl version display and update buttons |
| **Advanced Settings → External Tools** | `Binaries` | `yt-dlp_path`, `ffmpeg_path`, `ffprobe_path`, `gallery-dl_path`, `aria2c_path`, `deno_path` |
| **Start Tab** | `Video` | `video_quality`, `video_codec`, `video_extension`, `video_audio_codec`, `video_multistreams` |
| **Start Tab** | `Audio` | `audio_quality`, `audio_codec`, `audio_extension`, `audio_multistreams` |
| **Sorting Tab** | `SortingRules` | `count`, `1`, `2`, ... |

---

## Troubleshooting

### Invalid Settings

If a setting loaded from `settings.ini` does not match the current application's expected format, it is automatically discarded and replaced with the default value. The application does not attempt to interpret legacy formats.

### Cookie Database Locked

If you see a "database is locked" error when selecting a browser for cookies, close the browser completely and try again. The browser must not be running to access its cookie database.

### Browser Cookie Download Failures

Video/audio and gallery downloads first run without configured browser cookies. If yt-dlp reports a clear sign-in, age-verification, membership, CAPTCHA, or possibly authentication-related empty-media response, or gallery-dl reports an explicit login, authentication, 401, or cookie requirement, LzyDownloader retries once with the configured browser cookies. Cookie database access errors on a retry are reported directly. Read-only URL validation skips browser cookies to avoid browser-profile locks. Metadata-only playlist-expansion probes may use configured browser cookies to identify authenticated playlists; they retrieve metadata only and do not download media.

### Missing Binaries

If a required binary (`yt-dlp`, `ffmpeg`, `ffprobe`, `deno`) is not found, LzyDownloader opens the **Set Up Required Tools** checklist during startup, enqueue, or format checks. The checklist keeps recommended install actions inline, distinguishes fresh installs from existing-binary upgrades, and offers **Update All** for supported automatic actions. The same install and browse actions are also available from Advanced Settings → External Tools.

---

*Last updated: August 26, 2026 - LzyDownloader C++ Port*
