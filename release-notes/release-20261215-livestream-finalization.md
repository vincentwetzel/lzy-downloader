# LzyDownloader 1.2.70

Livestream downloads can now finish sorting and cleanup when yt-dlp reports
missing HLS fragments but still produces a non-empty media file. The fragment
loss is retained as a completion warning. Discord progress stays in a
finalizing state until the downloader confirms the final result when paired
with the corresponding Discord bridge update.

[Download the latest release](https://github.com/vincentwetzel/lzy-downloader/releases/latest).
