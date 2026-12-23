#include "YtDlpArgsBuilder.h"

#include "core/ConfigManager.h"
#include "core/ProcessUtils.h"
#include "core/DownloadTempCleanup.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QUrl>
#include <QUrlQuery>

namespace {
QString sanitizeSectionFilenameLabel(QString label)
{
    label = label.trimmed();
    if (label.isEmpty()) {
        return QString();
    }

    label.replace(QLatin1Char(':'), QLatin1Char('-'));
    label.replace(QLatin1Char('/'), QLatin1Char('-'));
    label.replace(QLatin1Char('\\'), QLatin1Char('-'));
    label.replace(QLatin1Char(' '), QLatin1Char('_'));
    static const QRegularExpression illegalCharsRe(QStringLiteral(R"([<>:"/\\|?*])"));
    label.remove(illegalCharsRe);
    if (label.contains(QLatin1String("__"))) {
        static const QRegularExpression multipleUnderscoresRe(QStringLiteral(R"(_{2,})"));
        label.replace(multipleUnderscoresRe, QStringLiteral("_"));
    }
    if (label.contains(QLatin1String("--"))) {
        static const QRegularExpression multipleDashesRe(QStringLiteral(R"(-{2,})"));
        label.replace(multipleDashesRe, QStringLiteral("-"));
    }
    return label.left(90);
}

QString appendSectionLabelToTemplate(const QString &outputTemplate, const QString &sectionLabel)
{
    const QString cleanedLabel = sanitizeSectionFilenameLabel(sectionLabel);
    if (cleanedLabel.isEmpty()) {
        return outputTemplate;
    }

    const QString suffix = QStringLiteral(" [section %1]").arg(cleanedLabel);
    const QString extToken = QStringLiteral(".%(ext)s");
    const qsizetype extIndex = outputTemplate.lastIndexOf(extToken);
    if (extIndex >= 0) {
        return QStringLiteral("%1%2%3").arg(outputTemplate.left(extIndex), suffix, outputTemplate.mid(extIndex));
    }
    return QStringLiteral("%1%2").arg(outputTemplate, suffix);
}

QString canonicalizeCodecSetting(QString codecName)
{
    codecName = codecName.trimmed();
    if (codecName.compare(QStringLiteral("H.264"), Qt::CaseInsensitive) == 0) {
        return QStringLiteral("H.264 (AVC)");
    }
    if (codecName.compare(QStringLiteral("H.265"), Qt::CaseInsensitive) == 0) {
        return QStringLiteral("H.265 (HEVC)");
    }
    return codecName;
}

QString getGenericPlaylistIndexHint(const QString &url)
{
    const QUrl parsedUrl(url);
    if (!parsedUrl.isValid()) {
        return QString();
    }

    const QUrlQuery query(parsedUrl);
    static const QStringList indexKeys = {
        QStringLiteral("img_index"), QStringLiteral("slide"), QStringLiteral("item"), QStringLiteral("index"), QStringLiteral("playlist_index")
    };

    for (const QString &key : indexKeys) {
        if (query.hasQueryItem(key)) {
            const QString value = query.queryItemValue(key);
            bool ok = false;
            const int val = value.toInt(&ok);
            if (ok && val > 0) {
                return QString::number(val);
            }
        }
    }
    return QString();
}

QString ffmpegCutEncoderArgs(ConfigManager *configManager)
{
    const QString encoder = configManager->get(QStringLiteral("DownloadOptions"), QStringLiteral("ffmpeg_cut_encoder"), QStringLiteral("cpu")).toString();
    if (encoder == QStringLiteral("custom")) {
        return configManager->get(QStringLiteral("DownloadOptions"), QStringLiteral("ffmpeg_cut_custom_args"), QStringLiteral("")).toString().trimmed();
    }
    if (encoder == QStringLiteral("nvenc_h264")) {
        return QStringLiteral("-c:v h264_nvenc -preset p1 -cq 24 -multipass disabled");
    }
    if (encoder == QStringLiteral("qsv_h264")) {
        return QStringLiteral("-c:v h264_qsv -preset veryfast -global_quality 24");
    }
    if (encoder == QStringLiteral("amf_h264")) {
        return QStringLiteral("-c:v h264_amf -quality speed -qp_i 24 -qp_p 24");
    }
    if (encoder == QStringLiteral("videotoolbox_h264")) {
        return QStringLiteral("-c:v h264_videotoolbox -q:v 65");
    }
    return QString();
}

void appendForcedKeyframeCutArgs(QStringList &args, ConfigManager *configManager)
{
    args << QStringLiteral("--force-keyframes-at-cuts");

    QStringList ppaArgs;
    const QString encoder = configManager->get(QStringLiteral("DownloadOptions"), QStringLiteral("ffmpeg_cut_encoder"), QStringLiteral("cpu")).toString();
    const QString encoderArgs = ffmpegCutEncoderArgs(configManager);

    if (encoder == QStringLiteral("custom")) {
        // Keep the safe synchronization defaults first; an advanced user can
        // intentionally override them in the custom output arguments.
        ppaArgs << QStringLiteral("-c:a aac") << QStringLiteral("-b:a 192k")
                << QStringLiteral("-af aresample=async=1:first_pts=0")
                << QStringLiteral("-avoid_negative_ts make_zero")
                << QStringLiteral("-threads 2") << QStringLiteral("-filter_threads 1")
                << QStringLiteral("-max_muxing_queue_size 2048")
                << QStringLiteral("-progress pipe:2") << QStringLiteral("-stats_period 1");
        if (!encoderArgs.isEmpty()) ppaArgs << encoderArgs;
    } else {
        if (!encoderArgs.isEmpty()) ppaArgs << encoderArgs;
        // Accurate cuts rebuild the video timeline and concatenate retained
        // ranges. Copying the original audio packets here can retain offsets
        // from removed ranges and produce A/V drift in MP4. Re-encode audio
        // while normalizing its first PTS so both streams share the rebuilt
        // timeline. Keep the expensive cut pass bounded so several queued
        // downloads cannot saturate the entire desktop.
        ppaArgs << QStringLiteral("-c:a aac") << QStringLiteral("-b:a 192k")
                << QStringLiteral("-af aresample=async=1:first_pts=0")
                << QStringLiteral("-avoid_negative_ts make_zero")
                << QStringLiteral("-threads 2") << QStringLiteral("-filter_threads 1")
                << QStringLiteral("-max_muxing_queue_size 2048")
                << QStringLiteral("-progress pipe:2") << QStringLiteral("-stats_period 1");
    }

    if (!ppaArgs.isEmpty()) {
        QString joinedArgs = ppaArgs.join(QLatin1Char(' '));
        args << QStringLiteral("--ppa") << QStringLiteral("ModifyChapters+ffmpeg_o:%1").arg(joinedArgs);
        args << QStringLiteral("--ppa") << QStringLiteral("SponsorBlock+ffmpeg_o:%1").arg(joinedArgs);
    }
}

QString sanitizeTrackingParams(const QString &url) {
    QUrl parsedUrl(url);
    if (parsedUrl.hasQuery()) {
        QUrlQuery query(parsedUrl);
        QStringList keysToRemove;
        for (const auto &item : query.queryItems()) {
            const QString key = item.first.toLower();
            if (key.startsWith(QStringLiteral("utm_")) ||
                key.startsWith(QStringLiteral("enter_")) ||
                key == QStringLiteral("igshid") ||
                key == QStringLiteral("fbclid") ||
                key == QStringLiteral("si") ||
                key == QStringLiteral("ref") ||
                key == QStringLiteral("source")) {
                keysToRemove.append(item.first);
            }
        }
        if (!keysToRemove.isEmpty()) {
            for (const QString &key : keysToRemove) {
                query.removeQueryItem(key);
            }
            parsedUrl.setQuery(query);
            return parsedUrl.toString();
        }
    }
    return url;
}
}

YtDlpArgsBuilder::YtDlpArgsBuilder() {
}

QString YtDlpArgsBuilder::getCodecMapping(const QString& codecName) const {
    const QString canonicalCodec = canonicalizeCodecSetting(codecName);

    if (canonicalCodec == QLatin1String("H.264 (AVC)")) return QStringLiteral("(avc|avc1|h264)");
    if (canonicalCodec == QLatin1String("H.265 (HEVC)")) return QStringLiteral("(hevc|h265|hev1|hvc1)");
    if (canonicalCodec == QLatin1String("VP9")) return QStringLiteral("vp0?9");
    if (canonicalCodec == QLatin1String("AV1")) return QStringLiteral("(av0?1|av01)");
    if (codecName == QLatin1String("ProRes (Archive)")) return QStringLiteral("prores");
    if (codecName == QLatin1String("Theora")) return QStringLiteral("theora");

    // Audio codecs
    if (canonicalCodec == QLatin1String("AAC")) return QStringLiteral("(aac|mp4a)");
    if (canonicalCodec == QLatin1String("Opus")) return QStringLiteral("opus");
    if (canonicalCodec == QLatin1String("Vorbis")) return QStringLiteral("vorbis");
    if (canonicalCodec == QLatin1String("MP3")) return QStringLiteral("(mp3|mpga)");
    if (canonicalCodec == QLatin1String("FLAC")) return QStringLiteral("flac");
    if (canonicalCodec == QLatin1String("PCM")) return QStringLiteral("(pcm|lpcm|wav)");
    if (canonicalCodec == QLatin1String("WAV")) return QStringLiteral("(wav|pcm|lpcm)");
    if (canonicalCodec == QLatin1String("ALAC")) return QStringLiteral("alac");
    if (canonicalCodec == QLatin1String("AC3")) return QStringLiteral("ac-?3");
    if (canonicalCodec == QLatin1String("EAC3")) return QStringLiteral("(e-?ac-?3|ec-?3)");
    if (codecName == QLatin1String("DTS")) return QStringLiteral("dts");

    // Fallback for any unmapped or simple names
    return QRegularExpression::escape(canonicalCodec.toLower());
}

QStringList YtDlpArgsBuilder::buildValidationArgs(ConfigManager *configManager, const QString &url)
{
    if (!configManager) {
        qCritical() << "YtDlpArgsBuilder::buildValidationArgs called without a ConfigManager";
        return {};
    }
    QStringList args;
    args << QStringLiteral("--ignore-config");
    args << QStringLiteral("--proxy") << QString();
    args << QStringLiteral("--simulate");

    // --- Cookies ---
    // For validation, we should never use browser cookies to avoid interactive prompts or file locking.
    // This ensures validation probes are lightweight and non-blocking.

    args << sanitizeTrackingParams(url);
    return args;
}

QStringList YtDlpArgsBuilder::build(ConfigManager *configManager, const QString &url, const QVariantMap &options) {
    if (!configManager) {
        qCritical() << "YtDlpArgsBuilder::build called without a ConfigManager";
        return {};
    }
    QStringList rawArgs;
    const bool commandPreview = options.value(QStringLiteral("command_preview"), false).toBool();
    const auto findBinaryForArguments = [configManager, commandPreview](const QString &name) {
        if (!commandPreview) {
            return ProcessUtils::findBinary(name, configManager);
        }

        // Command previews run on the GUI thread. Use the last known path and
        // never trigger resolver version probes while rendering the preview.
        ProcessUtils::FoundBinary binary;
        binary.path = configManager->get(
            QStringLiteral("Binaries"), name + QStringLiteral("_path")).toString().trimmed();
        binary.source = binary.path.isEmpty() ? QStringLiteral("Not Found") : QStringLiteral("Configured");
        return binary;
    };
    const QString dynamicRateLimitProxy = options.value(QStringLiteral("rate_limit_proxy")).toString();

    // --- Basic arguments ---
    rawArgs << QStringLiteral("--ignore-config");
    rawArgs << QStringLiteral("--proxy") << dynamicRateLimitProxy;
    rawArgs << QStringLiteral("--verbose");
    rawArgs << QStringLiteral("--write-info-json");
    rawArgs << QStringLiteral("--encoding") << QStringLiteral("utf-8");
    if (configManager->get(QStringLiteral("General"), QStringLiteral("restrict_filenames"), false).toBool()) rawArgs << QStringLiteral("--restrict-filenames");
    else rawArgs << QStringLiteral("--no-restrict-filenames");
    rawArgs << QStringLiteral("--newline");
    rawArgs << QStringLiteral("--force-overwrites");
    rawArgs << QStringLiteral("--ignore-errors"); // Continue on non-fatal errors (like subtitle failures)

    QString downloadType = options.value(QStringLiteral("type")).toString();
    QString finalOutputExtension;
    bool forceKeyframesAtCuts = false;
    bool isPlaylistExpansion = options.value(QStringLiteral("is_playlist_expansion"), false).toBool();

    // --- Format Selection ---
    // Do not infer livestream behavior from URL words such as "/live/".  Those
    // paths are also used by ordinary archived media and can force the wrong
    // format, waiting, and post-processing settings before yt-dlp reports
    // authoritative metadata.  Explicit metadata/options remain supported.
    bool isLivestream = options.value(QStringLiteral("is_live"), false).toBool()
                        || options.value(QStringLiteral("wait_for_video"), false).toBool();
    const QString liveStatus = options.value(QStringLiteral("live_status")).toString();
    const bool isLiveReplay = liveStatus == QStringLiteral("was_live") || liveStatus == QStringLiteral("post_live");

    // Guard against falsely identified livestreams from parser fallbacks or raw yt-dlp is_live flags
    if (!liveStatus.isEmpty()) {
        if (liveStatus == QStringLiteral("was_live") || liveStatus == QStringLiteral("not_live") || liveStatus == QStringLiteral("post_live")) {
            isLivestream = false;
        }
    }

    if (isLivestream) {
        QString quality = configManager->get(QStringLiteral("Livestream"), QStringLiteral("quality"), QStringLiteral("best")).toString();
        QString qualityLower = quality.toLower();

        if (qualityLower == QLatin1String("best")) {
            // Live extractors may expose separate video/audio formats without
            // a pre-merged `best` format. Prefer the separate streams and keep
            // a combined-format fallback for extractors that only expose one.
            rawArgs << QStringLiteral("-f") << QStringLiteral("bestvideo+bestaudio/best");
        } else if (qualityLower == QLatin1String("worst")) {
            rawArgs << QStringLiteral("-f") << QStringLiteral("worstvideo+worstaudio/worst");
        } else {
            QString res = quality.split(QLatin1Char(' ')).first().remove(QLatin1Char('p'));
            rawArgs << QStringLiteral("-f") << QStringLiteral("bestvideo[height<=?%1]+bestaudio/best").arg(res);
        }

        QString downloadAs = configManager->get(QStringLiteral("Livestream"), QStringLiteral("download_as"), QStringLiteral("MPEG-TS")).toString();
        QString convertTo = configManager->get(QStringLiteral("Livestream"), QStringLiteral("convert_to"), QStringLiteral("None")).toString().toLower();

        if (convertTo != QLatin1String("none") && !convertTo.isEmpty()) {
            rawArgs << QStringLiteral("--remux-video") << convertTo;
            finalOutputExtension = convertTo;
        } else if (downloadAs == QLatin1String("MPEG-TS")) {
            // Replace --hls-use-mpegts with a post-download remux to avoid conflicts with m3u8:native
            rawArgs << QStringLiteral("--remux-video") << QStringLiteral("ts");
            finalOutputExtension = QStringLiteral("ts");
        } else {
            rawArgs << QStringLiteral("--remux-video") << QStringLiteral("mkv");
            finalOutputExtension = QStringLiteral("mkv");
        }

        if (!options.value(QStringLiteral("skip_dir_creation"), false).toBool()) {
            const QUrl parsedUrl(url);
            const QString host = parsedUrl.host().toLower();
            const bool isYouTube = host.contains(QStringLiteral("youtube.com")) || host.contains(QStringLiteral("youtu.be"));

            if (configManager->get(QStringLiteral("Livestream"), QStringLiteral("live_from_start"), false).toBool() && isYouTube) {
                rawArgs << QStringLiteral("--live-from-start");
            } else {
                rawArgs << QStringLiteral("--no-live-from-start");
            }

            if (configManager->get(QStringLiteral("Livestream"), QStringLiteral("wait_for_video"), true).toBool() || options.value(QStringLiteral("wait_for_video"), false).toBool()) {
                int minWait = options.value(QStringLiteral("livestream_wait_min"), configManager->get(QStringLiteral("Livestream"), QStringLiteral("wait_for_video_min"))).toInt();
                int maxWait = options.value(QStringLiteral("livestream_wait_max"), configManager->get(QStringLiteral("Livestream"), QStringLiteral("wait_for_video_max"))).toInt();

                // Guardrail to prevent IP bans if the UI or options bypass the ConfigManager limits
                if (minWait < 15) minWait = 15;
                if (maxWait <= minWait) maxWait = minWait + 45;

                rawArgs << QStringLiteral("--wait-for-video") << QStringLiteral("%1-%2").arg(minWait).arg(maxWait);
            } else {
                rawArgs << QStringLiteral("--no-wait-for-video");
            }
        }

        if (configManager->get(QStringLiteral("Livestream"), QStringLiteral("use_part"), true).toBool()) rawArgs << QStringLiteral("--part");
        else rawArgs << QStringLiteral("--no-part");

    } else if (downloadType == QLatin1String("video") && !isPlaylistExpansion) {
        QString videoQuality = options.contains(QStringLiteral("video_quality")) ? options.value(QStringLiteral("video_quality")).toString() : configManager->get(QStringLiteral("Video"), QStringLiteral("video_quality"), QStringLiteral("1080p (HD)")).toString();
        QString videoCodecSetting = options.contains(QStringLiteral("video_codec")) ? options.value(QStringLiteral("video_codec")).toString() : configManager->get(QStringLiteral("Video"), QStringLiteral("video_codec"), QStringLiteral("Default")).toString();
        QString audioCodecSetting = options.contains(QStringLiteral("video_audio_codec")) ? options.value(QStringLiteral("video_audio_codec")).toString() : configManager->get(QStringLiteral("Video"), QStringLiteral("video_audio_codec"), QStringLiteral("Default")).toString();
        QString requestedExtension = configManager->get(QStringLiteral("Video"), QStringLiteral("video_extension"), QStringLiteral("mp4")).toString();
        finalOutputExtension = requestedExtension;
        const QString directFormatOverride = options.value(QStringLiteral("format")).toString().trimmed();
        const QString runtimeVideoFormat = options.value(QStringLiteral("runtime_video_format")).toString().trimmed();
        const QString runtimeAudioFormat = options.value(QStringLiteral("runtime_audio_format")).toString().trimmed();

        if (videoQuality == QLatin1String("Select at Runtime")) videoQuality = QStringLiteral("best");
        videoCodecSetting = canonicalizeCodecSetting(videoCodecSetting);
        if (videoCodecSetting == QLatin1String("Select at Runtime")) videoCodecSetting = QStringLiteral("Default");
        audioCodecSetting = canonicalizeCodecSetting(audioCodecSetting);
        if (audioCodecSetting == QLatin1String("Select at Runtime")) audioCodecSetting = QStringLiteral("Default");

        QString vcodec = getCodecMapping(videoCodecSetting);
        QString acodec = getCodecMapping(audioCodecSetting);
        QString videoFormatSelector = QStringLiteral("bestvideo");
        QString videoQualityLower = videoQuality.toLower();

        if (videoQualityLower == QLatin1String("best") || videoQualityLower == QLatin1String("worst")) {
            videoFormatSelector = QStringLiteral("%1video").arg(videoQualityLower);
        } else {
            videoFormatSelector += QStringLiteral("[height<=?%1]").arg(videoQuality.split(QLatin1Char(' ')).first().remove(QLatin1Char('p')));
        }
        if (videoCodecSetting != QLatin1String("Default")) videoFormatSelector += QStringLiteral("[vcodec~='(?i)%1']").arg(vcodec);

        QString audioFormatSelector = QStringLiteral("bestaudio");
        if (audioCodecSetting != QLatin1String("Default")) audioFormatSelector += QStringLiteral("[acodec~='(?i)%1']").arg(acodec);

        if (!directFormatOverride.isEmpty()) {
            rawArgs << QStringLiteral("-f") << directFormatOverride;
            rawArgs << QStringLiteral("--merge-output-format") << requestedExtension;
        } else if (!runtimeVideoFormat.isEmpty() || !runtimeAudioFormat.isEmpty()) {
            const QString selectedVideoFormat = runtimeVideoFormat.isEmpty() ? videoFormatSelector : runtimeVideoFormat;
            const QString selectedAudioFormat = runtimeAudioFormat.isEmpty() ? audioFormatSelector : runtimeAudioFormat;
            rawArgs << QStringLiteral("-f") << QStringLiteral("%1+%2/%1+bestaudio/bestvideo+%2/bestvideo+bestaudio/%1/bestvideo/best").arg(selectedVideoFormat, selectedAudioFormat);
            rawArgs << QStringLiteral("--merge-output-format") << requestedExtension;
        } else {
            rawArgs << QStringLiteral("-f") << QStringLiteral("%1+%2/%1+bestaudio/bestvideo+%2/bestvideo+bestaudio/%1/bestvideo/best").arg(videoFormatSelector, audioFormatSelector);
            rawArgs << QStringLiteral("--merge-output-format") << requestedExtension;
        }

        // Make yt-dlp's merger emit machine-readable FFmpeg progress so long
        // mux/re-encode intervals remain distinguishable from a stalled job.
        rawArgs << QStringLiteral("--ppa")
                << QStringLiteral("Merger+ffmpeg_o:-progress pipe:2 -stats_period 1");

    } else if (downloadType == QLatin1String("audio") && !isPlaylistExpansion) {
        QString audioQuality = options.value(QStringLiteral("audio_quality"), configManager->get(QStringLiteral("Audio"), QStringLiteral("audio_quality"), QStringLiteral("Best"))).toString();
        QString audioCodecSetting = options.value(QStringLiteral("audio_codec"), configManager->get(QStringLiteral("Audio"), QStringLiteral("audio_codec"), QStringLiteral("Default"))).toString();
        finalOutputExtension = configManager->get(QStringLiteral("Audio"), QStringLiteral("audio_extension"), QStringLiteral("mp3")).toString();
        const QString directFormatOverride = options.value(QStringLiteral("format")).toString().trimmed();
        const QString runtimeAudioFormat = options.value(QStringLiteral("runtime_audio_format")).toString().trimmed();

        if (audioQuality == QLatin1String("Select at Runtime")) audioQuality = QStringLiteral("best");
        audioCodecSetting = canonicalizeCodecSetting(audioCodecSetting);
        if (audioCodecSetting == QLatin1String("Select at Runtime")) audioCodecSetting = QStringLiteral("Default");

        if (!directFormatOverride.isEmpty()) {
            rawArgs << QStringLiteral("-f") << directFormatOverride;
        } else if (!runtimeAudioFormat.isEmpty()) {
            rawArgs << QStringLiteral("-f") << runtimeAudioFormat;
        } else {
            QString acodec = getCodecMapping(audioCodecSetting);
            QString formatSelector = QStringLiteral("bestaudio");
            QString audioQualityLower = audioQuality.toLower();

            if (audioQualityLower == QLatin1String("best") || audioQualityLower == QLatin1String("worst")) {
                formatSelector = QStringLiteral("%1audio").arg(audioQualityLower);
            } else {
                // Strip any non-digit characters so "320K" or "128 kbps" safely becomes "320" / "128"
                static const QRegularExpression nonDigitRe(QStringLiteral("[a-zA-Z\\s]"));
                formatSelector += QStringLiteral("[abr<=?%1]").arg(QString(audioQuality).remove(nonDigitRe));
            }
            if (audioCodecSetting != QLatin1String("Default")) formatSelector += QStringLiteral("[acodec~='(?i)%1']").arg(acodec);

            rawArgs << QStringLiteral("-f") << QStringLiteral("%1/bestaudio/best").arg(formatSelector);
        }
        rawArgs << QStringLiteral("-x");
        if (audioCodecSetting != QLatin1String("Default")) rawArgs << QStringLiteral("--audio-format") << finalOutputExtension;
        rawArgs << QStringLiteral("--audio-quality") << QStringLiteral("0");
    }

    // --- Playlist Logic ---
    int optionPlaylistIndex = options.value(QStringLiteral("playlist_index"), -1).toInt();

    if (!isPlaylistExpansion) {
        if (optionPlaylistIndex > 0) {
            rawArgs << QStringLiteral("--playlist-items") << QString::number(optionPlaylistIndex);
        } else {
            const QString indexHint = getGenericPlaylistIndexHint(url);
            if (!indexHint.isEmpty()) {
                rawArgs << QStringLiteral("--playlist-items") << indexHint;
            } else {
                QString playlistLogic = options.value(QStringLiteral("playlist_logic"), QStringLiteral("Ask")).toString(); // "Ask" is fine, it's a UI string
                if (playlistLogic == QLatin1String("Download All (no prompt)")) rawArgs << QStringLiteral("--yes-playlist");
                else if (playlistLogic == QLatin1String("Download Single (ignore playlist)")) rawArgs << QStringLiteral("--no-playlist");
            }
        }
    }

    // --- Duplicate Check Override ---
    if (!isPlaylistExpansion && options.value(QStringLiteral("override_archive"), false).toBool()) {
        rawArgs << QStringLiteral("--force-download");
    }

    // --- General Options ---
    // Livestreams do not have SponsorBlock segments or chapters, so we completely bypass this to prevent FFmpeg crashes.
    if (configManager->get(QStringLiteral("General"), QStringLiteral("sponsorblock"), false).toBool() && !isLivestream && !isPlaylistExpansion) {
        rawArgs << QStringLiteral("--sponsorblock-remove") << QStringLiteral("all");
        if (downloadType == QStringLiteral("video")) {
            // Do not delay admission on a separate segment API request. The
            // accurate-cut path is required whenever yt-dlp finds segments,
            // and is harmless when it finds none.
            forceKeyframesAtCuts = true;
        }
    }
    const ProcessUtils::FoundBinary aria2Binary = findBinaryForArguments(QStringLiteral("aria2c"));
    if (!isLivestream && !isLiveReplay && !isPlaylistExpansion && configManager->get(QStringLiteral("Metadata"), QStringLiteral("use_aria2c"), false).toBool() && aria2Binary.source != QLatin1String("Not Found") && aria2Binary.source != QLatin1String("Invalid Custom")) {
        QString aria2cPath = aria2Binary.path;
        QStringList aria2Args;
        aria2Args << QStringLiteral("--summary-interval=1");
        // Keep transient remote-server failures inside aria2 for a short,
        // bounded window before YtDlpWorker falls back to its native downloader.
        aria2Args << QStringLiteral("--max-tries=6");
        aria2Args << QStringLiteral("--retry-wait=3");
        aria2Args << QStringLiteral("--max-connection-per-server=4");
        rawArgs << QStringLiteral("--external-downloader") << aria2cPath;

    // Add referer header for aria2c to prevent 403 errors on some sites
    QUrl parsedUrl(url);
    if (parsedUrl.isValid() && !parsedUrl.scheme().isEmpty() && !parsedUrl.host().isEmpty()) {
        QString origin = parsedUrl.scheme() + QLatin1String("://") + parsedUrl.host();
        aria2Args << QStringLiteral("--referer=%1").arg(origin);
    }
        rawArgs << QStringLiteral("--external-downloader-args") << QStringLiteral("aria2c:%1").arg(aria2Args.join(QLatin1Char(' ')));
        qInfo() << "YtDlpArgsBuilder: Using aria2c as external downloader (" << aria2cPath << ")";
    } else {
        qInfo() << "YtDlpArgsBuilder: Using native yt-dlp downloader";
    }
    
    QString geoProxy = configManager->get(QStringLiteral("DownloadOptions"), QStringLiteral("geo_verification_proxy"), QString()).toString();
    if (!geoProxy.isEmpty()) {
        rawArgs << QStringLiteral("--geo-verification-proxy") << geoProxy;
    }

    const bool isAudioPlaylist = (downloadType == QLatin1String("audio") && (options.value(QStringLiteral("playlist_index"), -1).toInt() > 0 || !options.value(QStringLiteral("playlist_title")).toString().isEmpty() || options.value(QStringLiteral("is_playlist")).toBool()));
    const bool embedMetadata = configManager->get(QStringLiteral("Metadata"), QStringLiteral("embed_metadata"), true).toBool();

    if (configManager->get(QStringLiteral("Metadata"), QStringLiteral("embed_chapters"), true).toBool() && !isLivestream && !isPlaylistExpansion) rawArgs << QStringLiteral("--embed-chapters");
    if (configManager->get(QStringLiteral("DownloadOptions"), QStringLiteral("split_chapters"), false).toBool() && !isPlaylistExpansion) rawArgs << QStringLiteral("--split-chapters");
    if (embedMetadata && !isLivestream && !isPlaylistExpansion) rawArgs << QStringLiteral("--embed-metadata");

    // yt-dlp can otherwise use playlist-level ownership when it derives the
    // audio artist tag.  Prefer track metadata, then item-level creator/channel
    // information, and deliberately exclude playlist_uploader/playlist_owner.
    // The expression is only applied to playlist audio items and remains
    // metadata-only safe because playlist expansion returns before this path.
    if (embedMetadata && isAudioPlaylist && optionPlaylistIndex > 0 && !isLivestream && !isPlaylistExpansion) {
        qInfo() << "YtDlpArgsBuilder: preserving item-level artist metadata for audio playlist item";
        rawArgs << QStringLiteral("--parse-metadata")
                << QStringLiteral("%(artist,artists,creator,channel,uploader)s:%(artist)s");

        // The playlist index is also the track number.  This must be applied
        // in yt-dlp's native metadata pass because the app-side FFmpeg
        // rewrite is intentionally skipped for containers such as Opus/Ogg.
        // Keep the filename prefix and embedded track tag sourced from the
        // same per-item value. The meta_ prefix is required: without it,
        // yt-dlp treats the destination as an ordinary extractor field and
        // its metadata fallback can replace the title instead of writing a
        // track tag.
        rawArgs << QStringLiteral("--parse-metadata")
                << QStringLiteral("%1:%(meta_track)s").arg(optionPlaylistIndex);
    }

    // Inject LzyDownloader's internal ID into yt-dlp's metadata engine.
    // This gives users a %(lzy_id)s token for their output templates, guaranteeing
    // unique filenames for independent URLs from "dumb" sites where autonumber fails.
    QString internalId = options.value(QStringLiteral("id")).toString();
    if (!internalId.isEmpty()) {
        rawArgs << QStringLiteral("--parse-metadata") << QStringLiteral("%1:%(lzy_id)s").arg(internalId);
    }

    bool forceSingleAlbum = (isAudioPlaylist && !isPlaylistExpansion && configManager->get(QStringLiteral("Metadata"), QStringLiteral("force_playlist_as_album"), false).toBool());
    if (forceSingleAlbum) {
        const QString playlistTitle = options.value(QStringLiteral("playlist_title")).toString().trimmed();
        if (!playlistTitle.isEmpty()) {
            rawArgs << QStringLiteral("--parse-metadata") << QStringLiteral("%1:%(album)s").arg(playlistTitle);
        } else {
            rawArgs << QStringLiteral("--parse-metadata") << QStringLiteral("playlist_title:%(album)s");
        }
        rawArgs << QStringLiteral("--parse-metadata") << QStringLiteral("Various Artists:%(album_artist)s");
    }

    // The app-side normalizer/remuxer supports these containers. Ogg
    // Opus/Vorbis, ADTS AAC, and WAV need yt-dlp's native thumbnail handling;
    // do not route those files through the fallback attached-picture remuxer.
    const QStringList supportedThumbnailExts = {QStringLiteral("mp3"), QStringLiteral("mkv"), QStringLiteral("mka"), QStringLiteral("flac"), QStringLiteral("m4a"), QStringLiteral("mp4"), QStringLiteral("m4v"), QStringLiteral("mov")};
    
    bool embedThumb = configManager->get(QStringLiteral("Metadata"), QStringLiteral("embed_thumbnail"), true).toBool();
    bool isFullPlaylistDownload = options.value(QStringLiteral("is_full_playlist_download"), false).toBool();
    bool genFolderJpg = (downloadType == QLatin1String("audio") && isFullPlaylistDownload && configManager->get(QStringLiteral("Metadata"), QStringLiteral("generate_folder_jpg"), false).toBool());

    const bool isAudioDownload = downloadType == QLatin1String("audio");
    const bool appCanEmbedThumbnail = supportedThumbnailExts.contains(finalOutputExtension, Qt::CaseInsensitive);
    // Audio containers outside the app-side list still need artwork. Let
    // yt-dlp perform its native embedding for those formats (notably Opus),
    // while supported containers retain the sidecar for normalization.
    const bool canEmbed = embedThumb && !isLivestream
        && (isAudioDownload || appCanEmbedThumbnail);
    // We want to write a thumbnail for the UI even if we can't embed it.
    bool shouldWrite = (downloadType == QLatin1String("video") || downloadType == QLatin1String("audio") || isLivestream || genFolderJpg);

    if (!isPlaylistExpansion) {
        if (canEmbed) {
            // Audio artwork is normalized by the app after yt-dlp has written
            // the sidecar. This lets us remove genuine pillarboxing without
            // center-cropping legitimate landscape artwork.
            if (isAudioDownload && appCanEmbedThumbnail) {
                rawArgs << QStringLiteral("--write-thumbnail");
                // Keep the sidecar available until MetadataEmbedder has had a
                // chance to normalize it. yt-dlp consumes/removes the sidecar
                // when it performs its own embedding, which bypasses the app's
                // artwork-border detection entirely.
            } else if (isAudioDownload) {
                rawArgs << QStringLiteral("--write-thumbnail");
                rawArgs << QStringLiteral("--embed-thumbnail");
                // These containers cannot use the app's attached-picture
                // remux, so preserve the historical yt-dlp native path.
            } else {
                rawArgs << QStringLiteral("--embed-thumbnail");
            }
        } else if (shouldWrite) {
            rawArgs << QStringLiteral("--write-thumbnail");
        }

        if (canEmbed || shouldWrite) {
            QStringList ppaArgs;
            if (configManager->get(QStringLiteral("Metadata"), QStringLiteral("high_quality_thumbnail"), false).toBool()) {
                ppaArgs << QStringLiteral("-q:v 0");
            }
            
            if (!ppaArgs.isEmpty()) {
                rawArgs << QStringLiteral("--ppa") << QStringLiteral("ThumbnailsConvertor+ffmpeg_o:%1").arg(ppaArgs.join(QLatin1Char(' ')));
            }

            QString convertThumb = configManager->get(QStringLiteral("Metadata"), QStringLiteral("convert_thumbnail_to"), QStringLiteral("jpg")).toString();
            if (convertThumb != QLatin1String("None")) {
                rawArgs << QStringLiteral("--convert-thumbnails") << convertThumb;
            } else if (genFolderJpg && !canEmbed) {
                // If we are only writing for folder.jpg, we must convert to jpg.
                rawArgs << QStringLiteral("--convert-thumbnails") << QStringLiteral("jpg");
            }
        }
    }

    QString tempPath = DownloadTempCleanup::resolveRoot(configManager);

    // Isolate the temporary directory per-download to prevent concurrent corruption
    // when multiple independent URLs evaluate to the exact same output filename.
    if (!internalId.isEmpty()) {
        tempPath = QDir(tempPath).filePath(internalId);
    }

    if (genFolderJpg) {
        rawArgs << QStringLiteral("--write-thumbnail");
        rawArgs << QStringLiteral("-o") << QStringLiteral("thumbnail:%1").arg(QDir(tempPath).filePath(QStringLiteral("%1_folder.%(ext)s").arg(options.value(QStringLiteral("id")).toString())));
    }

    // --- Subtitles ---
    bool configEmbedSubs = configManager->get(QStringLiteral("Subtitles"), QStringLiteral("embed_subtitles"), false).toBool();
    bool configWriteSubs = configManager->get(QStringLiteral("Subtitles"), QStringLiteral("write_subtitles"), false).toBool();
    bool embedSubs = configEmbedSubs && !isLivestream && !isPlaylistExpansion;
    bool writeSubs = (configWriteSubs || (configEmbedSubs && isLivestream)) && !isPlaylistExpansion;

    if (embedSubs || writeSubs) {
        QString subLangsRaw = configManager->get(QStringLiteral("Subtitles"), QStringLiteral("languages"), QStringLiteral("en")).toString();
        QStringList subLangsList = subLangsRaw.split(QLatin1Char(','), Qt::SkipEmptyParts);
        subLangsList.removeAll(QStringLiteral("runtime")); // Exclude 'runtime' from being passed to yt-dlp

        if (options.contains(QStringLiteral("runtime_subtitles"))) {
            subLangsList.append(options.value(QStringLiteral("runtime_subtitles")).toString().split(QLatin1Char(','), Qt::SkipEmptyParts));
            subLangsList.removeDuplicates();
        }

        // yt-dlp's live-chat downloader runs until the broadcast ends and
        // cannot run alongside the media transfer in the same process. The
        // all-subs switch could select live chat too, so active streams use
        // only explicitly selected subtitle languages.
        if (isLivestream) {
            subLangsList.removeAll(QStringLiteral("live_chat"));
            subLangsList.removeAll(QStringLiteral("all"));
        }

        if (!subLangsList.isEmpty()) {
            if (!isLivestream && subLangsList.contains(QStringLiteral("all"))) {
                rawArgs << QStringLiteral("--all-subs");
            } else {
                rawArgs << QStringLiteral("--sub-langs") << subLangsList.join(',');
            }
            // Pace subtitle requests separately from the main media transfer.
            // yt-dlp's download interval does not apply before subtitle files.
            rawArgs << QStringLiteral("--sleep-subtitles") << QStringLiteral("5");
            if (configManager->get(QStringLiteral("Subtitles"), QStringLiteral("write_auto_subtitles"), false).toBool()) rawArgs << QStringLiteral("--write-auto-subs");
            if (embedSubs) rawArgs << QStringLiteral("--embed-subs");
            if (writeSubs) {
                rawArgs << QStringLiteral("--write-subs");
                if (!isLivestream) {
                    rawArgs << QStringLiteral("--sub-format") << configManager->get(QStringLiteral("Subtitles"), QStringLiteral("format"), QStringLiteral("srt")).toString();
                }
            }
        }
    }

    // --- JS Runtime ---
    ProcessUtils::FoundBinary denoBinary = findBinaryForArguments(QStringLiteral("deno"));
    if (denoBinary.source != QLatin1String("Not Found")) {
        rawArgs << QStringLiteral("--js-runtimes") << QStringLiteral("deno:%1").arg(denoBinary.path);
    }

    // --- Filename restrictions ---
    rawArgs << QStringLiteral("--windows-filenames");

    // --- Cookies ---
    // Downloads use configured browser cookies only after an unauthenticated
    // attempt reports an explicit sign-in/verification requirement. Playlist
    // expansion is metadata-only, so it may use configured cookies up front.
    // A request-scoped cookie file is an explicit caller-provided credential
    // and remains attached to its request.
    const QString requestCookieFile = options.value(QStringLiteral("cookie_file")).toString().trimmed();
    if (!requestCookieFile.isEmpty()) {
        rawArgs << QStringLiteral("--cookies") << requestCookieFile;
    } else if (isPlaylistExpansion) {
        const QString cookiesBrowser = configManager->get(QStringLiteral("General"),
            QStringLiteral("cookies_from_browser"), QStringLiteral("None")).toString().trimmed();
        if (!cookiesBrowser.isEmpty() && cookiesBrowser.compare(QStringLiteral("None"), Qt::CaseInsensitive) != 0) {
            rawArgs << QStringLiteral("--cookies-from-browser") << cookiesBrowser.toLower();
        }
    }

    // --- Custom ffmpeg path ---
    // yt-dlp needs the directory containing ffmpeg and ffprobe
    QString ffmpegPath = findBinaryForArguments(QStringLiteral("ffmpeg")).path;
    if (ffmpegPath != QLatin1String("ffmpeg")) { // Only add if we found a specific path
        rawArgs << QStringLiteral("--ffmpeg-location") << QFileInfo(ffmpegPath).path();
    }

    // --- Download Sections ---
    QString downloadSections = options.value(QStringLiteral("download_sections")).toString();
    if (!downloadSections.isEmpty() && !isPlaylistExpansion) {
        rawArgs << QStringLiteral("--download-sections") << downloadSections;

        // Preserve the user's requested output container instead of forcing an
        // intermediate MKV remux, which can leave clipped MP4s with bogus
        // duration metadata in players like VLC.
        if (downloadType == QLatin1String("video") || isLivestream) {
            forceKeyframesAtCuts = true;
        }
    }

    if (forceKeyframesAtCuts && !isPlaylistExpansion) {
        appendForcedKeyframeCutArgs(rawArgs, configManager);
    }
    // --- Rate Limit ---
    QString rateLimit = options.value(QStringLiteral("rate_limit"), QStringLiteral("Unlimited")).toString(); // "Unlimited" is a UI string
    if (rateLimit == QLatin1String("Unlimited")) {
        rateLimit = configManager->get(QStringLiteral("General"), QStringLiteral("rate_limit"), QStringLiteral("Unlimited")).toString();
    }
    if (dynamicRateLimitProxy.isEmpty() && rateLimit != QLatin1String("Unlimited")) {
        rawArgs << QStringLiteral("--limit-rate") << rateLimit.replace(QLatin1String(" MB/s"), QLatin1String("M")).replace(QLatin1String(" KB/s"), QLatin1String("K")).replace(QLatin1Char(' '), QString());
    }

    // --- Output paths ---
    if (!options.value(QStringLiteral("skip_dir_creation"), false).toBool()) {
        QDir().mkpath(tempPath);
    }
    
    if (!isPlaylistExpansion) {
        QString outputTemplate;
        if (downloadType == QLatin1String("audio")) {
            outputTemplate = configManager->get(QStringLiteral("General"), QStringLiteral("output_template_audio")).toString();
        } else {
            outputTemplate = configManager->get(QStringLiteral("General"), QStringLiteral("output_template_video")).toString();
        }
        
        // Fallback to legacy combined setting if the specific ones aren't set yet
        if (outputTemplate.isEmpty()) {
            outputTemplate = configManager->get(QStringLiteral("General"), QStringLiteral("output_template")).toString();
        }

        if (outputTemplate.isEmpty()) outputTemplate = QStringLiteral("%(title)s [%(uploader)s][%(upload_date>%m-%d-%Y)s][%(id)s].%(ext)s");

        // Dynamically inject playlist metadata fallbacks so carousel slides and playlist items resolve gracefully
        outputTemplate.replace(QStringLiteral("%(uploader)s"), QStringLiteral("%(uploader,playlist_uploader,playlist_uploader_id,uploader_id,channel,playlist_owner|NA)s"));
        outputTemplate.replace(QStringLiteral("%(upload_date)s"), QStringLiteral("%(upload_date,playlist_upload_date|NA)s"));
        static const QRegularExpression dateRe(QStringLiteral(R"(%\(upload_date>([^)]+)\)s)"));
        outputTemplate.replace(dateRe, QStringLiteral(R"(%(upload_date>\1,playlist_upload_date>\1|NA)s)"));

        QString sectionFilenameLabel = options.value(QStringLiteral("download_sections_label")).toString();
        if (sectionFilenameLabel.isEmpty() && !downloadSections.isEmpty()) {
            sectionFilenameLabel = downloadSections;
        }
        outputTemplate = appendSectionLabelToTemplate(outputTemplate, sectionFilenameLabel);
        if (!sectionFilenameLabel.isEmpty()) {
            qDebug() << "YtDlpArgsBuilder: applied section filename suffix:" << sectionFilenameLabel;
        }

        rawArgs << QStringLiteral("-o") << QDir(tempPath).filePath(outputTemplate);

        // --- Print final filepath ---
        rawArgs << QStringLiteral("--print") << QStringLiteral("after_move:LZY_FINAL_PATH:%(filepath)s");
    }
    
    rawArgs << sanitizeTrackingParams(url);

    qDebug() << "YtDlpArgsBuilder::build final rawArgs:" << rawArgs; // Debug statement

    return rawArgs;
}
