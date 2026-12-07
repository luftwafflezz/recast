#include "core/mediainfo.h"

#include "core/codecs.h"
#include "core/timefmt.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <cmath>

namespace {

double parseRational(const QString& text)
{
    const QStringList parts = text.split(QLatin1Char('/'));
    if (parts.size() == 2) {
        const double denominator = parts.at(1).toDouble();
        return denominator != 0 ? parts.at(0).toDouble() / denominator : 0;
    }
    return text.toDouble();
}

// Matroska stores per-stream durations as a tag: "00:00:06.023000000".
double parseTagDuration(const QString& text)
{
    const QStringList parts = text.split(QLatin1Char(':'));
    if (parts.size() != 3)
        return 0;
    return parts.at(0).toDouble() * 3600 + parts.at(1).toDouble() * 60 + parts.at(2).toDouble();
}

QString tagValue(const QJsonObject& tags, const QString& key)
{
    for (auto it = tags.begin(); it != tags.end(); ++it) {
        if (it.key().compare(key, Qt::CaseInsensitive) == 0)
            return it.value().toString();
    }
    return QString();
}

QString channelText(int channels, const QString& layout)
{
    switch (channels) {
    case 1: return QStringLiteral("mono");
    case 2: return QStringLiteral("stereo");
    case 6: return QStringLiteral("5.1");
    case 8: return QStringLiteral("7.1");
    default: break;
    }
    if (!layout.isEmpty())
        return layout;
    return channels > 0 ? QStringLiteral("%1 ch").arg(channels) : QString();
}

QString trimmedNumber(double value, int decimals)
{
    QString text = QString::number(value, 'f', decimals);
    if (text.contains(QLatin1Char('.'))) {
        while (text.endsWith(QLatin1Char('0')))
            text.chop(1);
        if (text.endsWith(QLatin1Char('.')))
            text.chop(1);
    }
    return text;
}

} // namespace

QSize StreamInfo::displaySize() const
{
    const int quarterTurns = std::abs(rotation) / 90;
    if (quarterTurns % 2 == 1)
        return QSize(height, width);
    return QSize(width, height);
}

QSize StreamInfo::squarePixelSize() const
{
    QSize size = displaySize();
    if (squarePixels() || size.isEmpty())
        return size;
    double aspect = double(sarNum) / sarDen;
    if (std::abs(rotation) / 90 % 2 == 1)
        aspect = 1.0 / aspect;   // the picture's sides have swapped
    // Rounded to an even number, as the square-pixel filter in commands.cpp does.
    if (aspect >= 1.0)
        size.setWidth(2 * qRound(size.width() * aspect / 2));
    else
        size.setHeight(2 * qRound(size.height() / aspect / 2));
    return size;
}

bool StreamInfo::isTenBit() const
{
    // More than 8 bits per sample. The digits must be read in context: "nv12"
    // and "yuv410p" are 8-bit formats whose names merely contain 12 and 10.
    static const QRegularExpression highDepth(QStringLiteral(
        "(p|gray)(10|12|14|16)(le|be)?$"       // yuv420p10le, gbrp12le, gray10le
        "|^(p0|p2|p4|y2|y4)1[0246]"            // p010le, p210le, y210le
        "|^x2(rgb|bgr)10|^nv20|^v210|^v410|^xv3[06]"));
    return highDepth.match(pixelFormat).hasMatch();
}

QString StreamInfo::summary() const
{
    QStringList parts;
    parts << Codecs::friendlyName(codec);
    if (type == Type::Video) {
        const QSize size = displaySize();
        if (size.width() > 0 && size.height() > 0)
            parts << QStringLiteral("%1×%2").arg(size.width()).arg(size.height());
        if (frameRate > 0)
            parts << QStringLiteral("%1 fps").arg(trimmedNumber(frameRate, 2));
    } else if (type == Type::Audio) {
        const QString channelsText = channelText(channels, channelLayout);
        if (!channelsText.isEmpty())
            parts << channelsText;
        if (sampleRate > 0)
            parts << QStringLiteral("%1 kHz").arg(trimmedNumber(sampleRate / 1000.0, 1));
    }
    return parts.join(QStringLiteral(" · "));
}

QString StreamInfo::trackLabel() const
{
    QString text = QStringLiteral("Track %1: %2").arg(typeIndex + 1).arg(summary());
    QStringList extras;
    if (!language.isEmpty() && language != QLatin1String("und"))
        extras << language;
    if (!title.isEmpty())
        extras << title;
    if (!extras.isEmpty())
        text += QStringLiteral(" (%1)").arg(extras.join(QStringLiteral(", ")));
    return text;
}

QList<StreamInfo> MediaInfo::videoStreams() const
{
    QList<StreamInfo> result;
    for (const StreamInfo& stream : streams) {
        if (stream.type == StreamInfo::Type::Video && !stream.attachedPicture)
            result.append(stream);
    }
    return result;
}

QList<StreamInfo> MediaInfo::audioStreams() const
{
    QList<StreamInfo> result;
    for (const StreamInfo& stream : streams) {
        if (stream.type == StreamInfo::Type::Audio)
            result.append(stream);
    }
    return result;
}

QList<StreamInfo> MediaInfo::subtitleStreams() const
{
    QList<StreamInfo> result;
    for (const StreamInfo& stream : streams) {
        if (stream.type == StreamInfo::Type::Subtitle)
            result.append(stream);
    }
    return result;
}

bool MediaInfo::hasAttachments() const
{
    for (const StreamInfo& stream : streams) {
        if (stream.type == StreamInfo::Type::Attachment)
            return true;
    }
    return false;
}

const StreamInfo* MediaInfo::primaryVideo() const
{
    for (const StreamInfo& stream : streams) {
        if (stream.type == StreamInfo::Type::Video && !stream.attachedPicture)
            return &stream;
    }
    return nullptr;
}

const StreamInfo* MediaInfo::primaryAudio() const
{
    for (const StreamInfo& stream : streams) {
        if (stream.type == StreamInfo::Type::Audio)
            return &stream;
    }
    return nullptr;
}

QString MediaInfo::fileName() const
{
    return QFileInfo(path).fileName();
}

QString MediaInfo::videoSummary() const
{
    const StreamInfo* video = primaryVideo();
    return video ? video->summary() : QString();
}

QString MediaInfo::audioSummary() const
{
    const QList<StreamInfo> audio = audioStreams();
    if (audio.isEmpty())
        return QString();
    QString text = audio.first().summary();
    if (audio.size() > 1)
        text += QStringLiteral(" · %1 tracks").arg(audio.size());
    return text;
}

QString MediaInfo::summary() const
{
    if (!valid)
        return error;
    QStringList parts;
    if (duration > 0)
        parts << TimeFmt::clock(duration);
    const QString video = videoSummary();
    if (!video.isEmpty())
        parts << video;
    const QString audio = audioSummary();
    if (!audio.isEmpty())
        parts << audio;
    const int subtitles = subtitleStreams().size();
    if (subtitles > 0)
        parts << QStringLiteral("%1 subtitle %2").arg(subtitles).arg(subtitles == 1 ? "track" : "tracks");
    if (size > 0)
        parts << TimeFmt::fileSize(size);
    return parts.join(QStringLiteral("   |   "));
}

MediaInfo MediaInfo::failed(const QString& path, const QString& error)
{
    MediaInfo info;
    info.path = path;
    info.valid = false;
    info.error = error;
    return info;
}

MediaInfo MediaInfo::fromJson(const QByteArray& json, const QString& path)
{
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(json, &parseError);
    const QJsonObject root = document.object();
    const QJsonObject format = root.value(QLatin1String("format")).toObject();
    const QJsonArray streams = root.value(QLatin1String("streams")).toArray();
    if (parseError.error != QJsonParseError::NoError || format.isEmpty() || streams.isEmpty())
        return failed(path, QStringLiteral("Not a media file FFmpeg can read"));

    MediaInfo info;
    info.path = path;
    info.valid = true;
    info.formatName = format.value(QLatin1String("format_name")).toString();
    info.duration = format.value(QLatin1String("duration")).toString().toDouble();
    info.size = format.value(QLatin1String("size")).toString().toLongLong();
    info.bitRate = format.value(QLatin1String("bit_rate")).toString().toLongLong();

    int videoCount = 0;
    int audioCount = 0;
    int subtitleCount = 0;
    int attachmentCount = 0;
    double longestStream = 0;

    for (const QJsonValue& value : streams) {
        const QJsonObject object = value.toObject();
        const QJsonObject tags = object.value(QLatin1String("tags")).toObject();
        const QJsonObject disposition = object.value(QLatin1String("disposition")).toObject();

        StreamInfo stream;
        stream.index = object.value(QLatin1String("index")).toInt(-1);
        stream.codec = object.value(QLatin1String("codec_name")).toString();
        stream.profile = object.value(QLatin1String("profile")).toString();
        stream.language = tagValue(tags, QStringLiteral("language"));
        stream.title = tagValue(tags, QStringLiteral("title"));
        stream.isDefault = disposition.value(QLatin1String("default")).toInt() != 0;
        stream.attachedPicture = disposition.value(QLatin1String("attached_pic")).toInt() != 0;
        stream.bitRate = object.value(QLatin1String("bit_rate")).toString().toLongLong();
        if (stream.bitRate <= 0)   // Matroska files made by mkvmerge state it in a tag instead
            stream.bitRate = tagValue(tags, QStringLiteral("BPS")).toLongLong();
        stream.duration = object.value(QLatin1String("duration")).toString().toDouble();
        if (stream.duration <= 0)
            stream.duration = parseTagDuration(tagValue(tags, QStringLiteral("DURATION")));
        longestStream = qMax(longestStream, stream.duration);

        const QString type = object.value(QLatin1String("codec_type")).toString();
        if (type == QLatin1String("video")) {
            stream.type = StreamInfo::Type::Video;
            // Cover art still counts towards the "v" stream numbering in ffmpeg.
            stream.typeIndex = videoCount++;
            stream.width = object.value(QLatin1String("width")).toInt();
            stream.height = object.value(QLatin1String("height")).toInt();
            stream.pixelFormat = object.value(QLatin1String("pix_fmt")).toString();
            stream.frameRateRational = object.value(QLatin1String("avg_frame_rate")).toString();
            stream.frameRate = parseRational(stream.frameRateRational);
            if (stream.frameRate <= 0) {
                stream.frameRateRational = object.value(QLatin1String("r_frame_rate")).toString();
                stream.frameRate = parseRational(stream.frameRateRational);
            }
            // ffprobe reports an unset ratio as "N/A" or "0:1".
            const QStringList sar = object.value(QLatin1String("sample_aspect_ratio")).toString().split(QLatin1Char(':'));
            if (sar.size() == 2 && sar.at(0).toInt() > 0 && sar.at(1).toInt() > 0) {
                stream.sarNum = sar.at(0).toInt();
                stream.sarDen = sar.at(1).toInt();
            }
            const QJsonArray sideData = object.value(QLatin1String("side_data_list")).toArray();
            for (const QJsonValue& side : sideData) {
                const QJsonObject sideObject = side.toObject();
                if (sideObject.contains(QLatin1String("rotation")))
                    stream.rotation = qRound(sideObject.value(QLatin1String("rotation")).toDouble());
            }
        } else if (type == QLatin1String("audio")) {
            stream.type = StreamInfo::Type::Audio;
            stream.typeIndex = audioCount++;
            stream.sampleRate = object.value(QLatin1String("sample_rate")).toString().toInt();
            stream.channels = object.value(QLatin1String("channels")).toInt();
            stream.channelLayout = object.value(QLatin1String("channel_layout")).toString();
            stream.sampleFormat = object.value(QLatin1String("sample_fmt")).toString();
            stream.audioBits = qMax(object.value(QLatin1String("bits_per_sample")).toInt(),
                                    object.value(QLatin1String("bits_per_raw_sample")).toString().toInt());
        } else if (type == QLatin1String("subtitle")) {
            stream.type = StreamInfo::Type::Subtitle;
            stream.typeIndex = subtitleCount++;
        } else if (type == QLatin1String("attachment")) {
            stream.type = StreamInfo::Type::Attachment;
            stream.typeIndex = attachmentCount++;
        }
        info.streams.append(stream);
    }

    if (info.duration <= 0)
        info.duration = longestStream;
    return info;
}

MediaInfo MediaInfo::placeholder()
{
    MediaInfo info;
    info.path = QStringLiteral("input.mkv");
    info.valid = true;
    info.formatName = QStringLiteral("matroska,webm");
    info.duration = 60;

    StreamInfo video;
    video.type = StreamInfo::Type::Video;
    video.index = 0;
    video.typeIndex = 0;
    video.codec = QStringLiteral("h264");
    video.width = 1920;
    video.height = 1080;
    video.frameRate = 30;
    video.frameRateRational = QStringLiteral("30/1");
    video.pixelFormat = QStringLiteral("yuv420p");
    info.streams.append(video);

    StreamInfo audio;
    audio.type = StreamInfo::Type::Audio;
    audio.index = 1;
    audio.typeIndex = 0;
    audio.codec = QStringLiteral("aac");
    audio.sampleRate = 48000;
    audio.channels = 2;
    audio.channelLayout = QStringLiteral("stereo");
    info.streams.append(audio);
    return info;
}
