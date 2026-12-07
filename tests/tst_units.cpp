// Unit tests for the engine. Nothing in here starts ffmpeg or ffprobe.

#include "core/appsettings.h"
#include "core/codecs.h"
#include "core/commands.h"
#include "core/convertsettings.h"
#include "core/ffmpegrunner.h"
#include "core/job.h"
#include "core/jobqueue.h"
#include "core/mediainfo.h"
#include "core/outputnaming.h"
#include "core/presets.h"
#include "core/prober.h"
#include "core/progressparser.h"
#include "core/subtitletext.h"
#include "core/timefmt.h"
#include "core/toolchain.h"

#include <QAbstractItemModelTester>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

namespace {

// Output of: ffprobe -v error -print_format json -show_format -show_streams a.mkv
// (FFmpeg 9.0.2; only the "filename" value was shortened).
const char kProbeFixture[] = R"json({
    "streams": [
        {
            "index": 0,
            "codec_name": "h264",
            "codec_long_name": "H.264 / AVC / MPEG-4 AVC / MPEG-4 part 10",
            "profile": "Constrained Baseline",
            "codec_type": "video",
            "codec_tag_string": "[0][0][0][0]",
            "codec_tag": "0x0000",
            "mime_codec_string": "avc1.42c01f",
            "width": 1280,
            "height": 720,
            "coded_width": 1280,
            "coded_height": 720,
            "has_b_frames": 0,
            "sample_aspect_ratio": "1:1",
            "display_aspect_ratio": "16:9",
            "pix_fmt": "yuv420p",
            "level": 31,
            "color_range": "tv",
            "chroma_location": "left",
            "field_order": "progressive",
            "is_avc": "true",
            "nal_length_size": "4",
            "r_frame_rate": "30/1",
            "avg_frame_rate": "30/1",
            "time_base": "1/1000",
            "start_pts": 0,
            "start_time": "0.000000",
            "bits_per_raw_sample": "8",
            "extradata_size": 38,
            "disposition": {
                "default": 0,
                "dub": 0,
                "original": 0,
                "comment": 0,
                "lyrics": 0,
                "karaoke": 0,
                "forced": 0,
                "hearing_impaired": 0,
                "visual_impaired": 0,
                "clean_effects": 0,
                "attached_pic": 0,
                "timed_thumbnails": 0,
                "non_diegetic": 0,
                "captions": 0,
                "descriptions": 0,
                "metadata": 0,
                "dependent": 0,
                "still_image": 0,
                "multilayer": 0
            },
            "tags": {
                "ENCODER": "Lavc63.1.102 libx264",
                "DURATION": "00:00:06.000000000"
            }
        },
        {
            "index": 1,
            "codec_name": "aac",
            "codec_long_name": "AAC (Advanced Audio Coding)",
            "profile": "LC",
            "codec_type": "audio",
            "codec_tag_string": "[0][0][0][0]",
            "codec_tag": "0x0000",
            "mime_codec_string": "mp4a.40.2",
            "sample_fmt": "fltp",
            "sample_rate": "44100",
            "channels": 1,
            "channel_layout": "mono",
            "bits_per_sample": 0,
            "initial_padding": 1024,
            "r_frame_rate": "0/0",
            "avg_frame_rate": "0/0",
            "time_base": "1/1000",
            "start_pts": 0,
            "start_time": "0.000000",
            "extradata_size": 5,
            "disposition": {
                "default": 1,
                "dub": 0,
                "original": 0,
                "comment": 0,
                "lyrics": 0,
                "karaoke": 0,
                "forced": 0,
                "hearing_impaired": 0,
                "visual_impaired": 0,
                "clean_effects": 0,
                "attached_pic": 0,
                "timed_thumbnails": 0,
                "non_diegetic": 0,
                "captions": 0,
                "descriptions": 0,
                "metadata": 0,
                "dependent": 0,
                "still_image": 0,
                "multilayer": 0
            },
            "tags": {
                "language": "eng",
                "ENCODER": "Lavc63.1.102 aac",
                "DURATION": "00:00:06.023000000"
            }
        },
        {
            "index": 2,
            "codec_name": "aac",
            "codec_long_name": "AAC (Advanced Audio Coding)",
            "profile": "LC",
            "codec_type": "audio",
            "codec_tag_string": "[0][0][0][0]",
            "codec_tag": "0x0000",
            "mime_codec_string": "mp4a.40.2",
            "sample_fmt": "fltp",
            "sample_rate": "44100",
            "channels": 1,
            "channel_layout": "mono",
            "bits_per_sample": 0,
            "initial_padding": 1024,
            "r_frame_rate": "0/0",
            "avg_frame_rate": "0/0",
            "time_base": "1/1000",
            "start_pts": 0,
            "start_time": "0.000000",
            "extradata_size": 5,
            "disposition": {
                "default": 0,
                "dub": 0,
                "original": 0,
                "comment": 0,
                "lyrics": 0,
                "karaoke": 0,
                "forced": 0,
                "hearing_impaired": 0,
                "visual_impaired": 0,
                "clean_effects": 0,
                "attached_pic": 0,
                "timed_thumbnails": 0,
                "non_diegetic": 0,
                "captions": 0,
                "descriptions": 0,
                "metadata": 0,
                "dependent": 0,
                "still_image": 0,
                "multilayer": 0
            },
            "tags": {
                "language": "fra",
                "ENCODER": "Lavc63.1.102 aac",
                "DURATION": "00:00:06.023000000"
            }
        },
        {
            "index": 3,
            "codec_name": "subrip",
            "codec_long_name": "SubRip subtitle",
            "codec_type": "subtitle",
            "codec_tag_string": "[0][0][0][0]",
            "codec_tag": "0x0000",
            "r_frame_rate": "0/0",
            "avg_frame_rate": "0/0",
            "time_base": "1/1000",
            "start_pts": 0,
            "start_time": "0.000000",
            "duration_ts": 6023,
            "duration": "6.023000",
            "disposition": {
                "default": 0,
                "dub": 0,
                "original": 0,
                "comment": 0,
                "lyrics": 0,
                "karaoke": 0,
                "forced": 0,
                "hearing_impaired": 0,
                "visual_impaired": 0,
                "clean_effects": 0,
                "attached_pic": 0,
                "timed_thumbnails": 0,
                "non_diegetic": 0,
                "captions": 0,
                "descriptions": 0,
                "metadata": 0,
                "dependent": 0,
                "still_image": 0,
                "multilayer": 0
            },
            "tags": {
                "language": "eng",
                "ENCODER": "Lavc63.1.102 srt",
                "DURATION": "00:00:05.500000000"
            }
        }
    ],
    "format": {
        "filename": "a.mkv",
        "nb_streams": 4,
        "nb_programs": 0,
        "nb_stream_groups": 0,
        "format_name": "matroska,webm",
        "format_long_name": "Matroska / WebM",
        "start_time": "0.000000",
        "duration": "6.023000",
        "size": "4270462",
        "bit_rate": "5672205",
        "probe_score": 100,
        "tags": {
            "title": "Test A",
            "ENCODER": "Lavf63.1.102"
        }
    }
})json";

// A phone-style file: cover art first, then a rotated video stream.
const char kCoverArtFixture[] = R"json({
    "streams": [
        {
            "index": 0, "codec_name": "mjpeg", "codec_type": "video", "width": 600, "height": 600,
            "pix_fmt": "yuvj420p", "r_frame_rate": "90000/1", "avg_frame_rate": "0/0",
            "disposition": { "default": 0, "attached_pic": 1 }
        },
        {
            "index": 1, "codec_name": "hevc", "codec_type": "video", "width": 1920, "height": 1080,
            "pix_fmt": "yuv420p10le", "r_frame_rate": "30000/1001", "avg_frame_rate": "30000/1001",
            "disposition": { "default": 1, "attached_pic": 0 },
            "side_data_list": [
                { "side_data_type": "Display Matrix", "displaymatrix": "...", "rotation": -90 }
            ]
        },
        {
            "index": 2, "codec_name": "aac", "codec_type": "audio", "sample_rate": "48000",
            "channels": 2, "channel_layout": "stereo", "duration": "12.500000",
            "disposition": { "default": 1, "attached_pic": 0 }
        }
    ],
    "format": { "filename": "phone.mp4", "format_name": "mov,mp4,m4a,3gp,3g2,mj2", "size": "1000" }
})json";

QStringList words(const char* text)
{
    return QString::fromUtf8(text).split(QLatin1Char(' '), Qt::SkipEmptyParts);
}

// True when `run` (space separated) occurs as consecutive arguments.
bool hasRun(const QStringList& args, const char* run)
{
    const QStringList wanted = words(run);
    for (qsizetype i = 0; i + wanted.size() <= args.size(); ++i) {
        if (args.mid(i, wanted.size()) == wanted)
            return true;
    }
    return false;
}

// The argument that follows the first occurrence of `flag`.
QString valueOf(const QStringList& args, const char* flag)
{
    const qsizetype at = args.indexOf(QLatin1String(flag));
    return at >= 0 && at + 1 < args.size() ? args.at(at + 1) : QString();
}

QStringList mapTargets(const QStringList& args)
{
    QStringList targets;
    for (qsizetype i = 0; i + 1 < args.size(); ++i) {
        if (args.at(i) == QLatin1String("-map"))
            targets << args.at(i + 1);
    }
    return targets;
}

bool hasFlagStartingWith(const QStringList& args, const char* prefix)
{
    for (const QString& argument : args) {
        if (argument.startsWith(QLatin1String(prefix)))
            return true;
    }
    return false;
}

QByteArray shown(const QStringList& args)
{
    return args.join(QLatin1Char(' ')).toUtf8();
}

#define VERIFY_RUN(args, run) QVERIFY2(hasRun((args), (run)), shown(args).constData())
#define VERIFY_NO_RUN(args, run) QVERIFY2(!hasRun((args), (run)), shown(args).constData())

StreamInfo audioStream(int typeIndex, const QString& codec, int channels = 2,
                       const QString& layout = QStringLiteral("stereo"))
{
    StreamInfo stream;
    stream.type = StreamInfo::Type::Audio;
    stream.typeIndex = typeIndex;
    stream.codec = codec;
    stream.sampleRate = 48000;
    stream.channels = channels;
    stream.channelLayout = layout;
    return stream;
}

StreamInfo subtitleStream(int typeIndex, const QString& codec)
{
    StreamInfo stream;
    stream.type = StreamInfo::Type::Subtitle;
    stream.typeIndex = typeIndex;
    stream.codec = codec;
    return stream;
}

// The placeholder (1920x1080 H.264 + stereo AAC, 60 s) under another name.
MediaInfo placeholderAt(const QString& path)
{
    MediaInfo info = MediaInfo::placeholder();
    info.path = path;
    return info;
}

MediaInfo withVideoSize(int width, int height)
{
    MediaInfo info = MediaInfo::placeholder();
    info.streams[0].width = width;
    info.streams[0].height = height;
    return info;
}

MediaInfo withoutVideo()
{
    MediaInfo info = MediaInfo::placeholder();
    info.streams.removeFirst();
    return info;
}

MediaInfo withoutAudio()
{
    MediaInfo info = MediaInfo::placeholder();
    info.streams.removeLast();
    return info;
}

MediaInfo withAudio(const QList<StreamInfo>& audio)
{
    MediaInfo info = withoutAudio();
    info.streams.append(audio);
    return info;
}

MediaInfo withSubtitles(const QStringList& codecs, const QString& path = QStringLiteral("input.mkv"))
{
    MediaInfo info = placeholderAt(path);
    for (int i = 0; i < codecs.size(); ++i)
        info.streams.append(subtitleStream(i, codecs.at(i)));
    return info;
}

bool touch(const QString& path, const QByteArray& content = "x")
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(content) == content.size();
}

} // namespace

// ---------------------------------------------------------------------------

class TimeFmtTest : public QObject {
    Q_OBJECT
private slots:
    void clock()
    {
        QCOMPARE(TimeFmt::clock(125), QStringLiteral("02:05"));
        QCOMPARE(TimeFmt::clock(3725), QStringLiteral("1:02:05"));
        QCOMPARE(TimeFmt::clock(83.25, true), QStringLiteral("00:01:23.250"));
        QCOMPARE(TimeFmt::clock(-1), QStringLiteral("00:00"));
        QCOMPARE(TimeFmt::clock(0), QStringLiteral("00:00"));
        QCOMPARE(TimeFmt::clock(3725.5, true), QStringLiteral("01:02:05.500"));
    }

    void ffmpegSeconds()
    {
        QCOMPARE(TimeFmt::ffmpegSeconds(83.25), QStringLiteral("83.25"));
        QCOMPARE(TimeFmt::ffmpegSeconds(5.0), QStringLiteral("5"));
        QCOMPARE(TimeFmt::ffmpegSeconds(0.1), QStringLiteral("0.1"));
        QCOMPARE(TimeFmt::ffmpegSeconds(0), QStringLiteral("0"));
        QCOMPARE(TimeFmt::ffmpegSeconds(90), QStringLiteral("90"));
        QCOMPARE(TimeFmt::ffmpegSeconds(100), QStringLiteral("100"));
        QCOMPARE(TimeFmt::ffmpegSeconds(1.2346), QStringLiteral("1.235"));   // millisecond precision
        QCOMPARE(TimeFmt::ffmpegSeconds(-3), QStringLiteral("0"));
    }

    void approximate()
    {
        QCOMPARE(TimeFmt::approximate(12), QStringLiteral("12 s"));
        QCOMPARE(TimeFmt::approximate(185), QStringLiteral("3 min 05 s"));
        QCOMPARE(TimeFmt::approximate(4800), QStringLiteral("1 h 20 min"));
        QCOMPARE(TimeFmt::approximate(-5), QStringLiteral("0 s"));
    }

    void sizesAndBitrates()
    {
        QCOMPARE(TimeFmt::bitrate(0), QString());
        QCOMPARE(TimeFmt::bitrate(128000), QStringLiteral("128 kb/s"));
        QCOMPARE(TimeFmt::bitrate(5672205), QStringLiteral("5.7 Mb/s"));
        QCOMPARE(TimeFmt::fileSize(500), QStringLiteral("500 bytes"));
        QCOMPARE(TimeFmt::fileSize(4270462), QStringLiteral("4.1 MB"));
        QCOMPARE(TimeFmt::fileSize(-1), TimeFmt::fileSize(0));
    }
};

// ---------------------------------------------------------------------------

class ProgressParserTest : public QObject {
    Q_OBJECT
private slots:
    void chunkedBlocks()
    {
        const QByteArray text =
            "frame=0\nfps=0.00\nstream_0_0_q=0.0\nbitrate=   0.2kbits/s\ntotal_size=48\n"
            "out_time_us=1787937\nout_time_ms=1787937\nout_time=00:00:01.787937\n"
            "dup_frames=0\ndrop_frames=0\nspeed=17.9x\nprogress=continue\n"
            "frame=180\nfps=0.00\nstream_0_0_q=-1.0\nbitrate=6715.5kbits/s\ntotal_size=5036613\n"
            "out_time_us=6000000\nout_time_ms=6000000\nout_time=00:00:06.000000\n"
            "dup_frames=0\ndrop_frames=0\nspeed=40.2x\nprogress=end\n";

        ProgressParser parser;
        QList<ProgressInfo> reports;
        for (qsizetype at = 0; at < text.size(); at += 7)
            reports += parser.feed(text.mid(at, 7));

        QCOMPARE(reports.size(), 2);
        QCOMPARE(reports.at(0).frame, qint64(0));
        QCOMPARE(reports.at(0).outTime, 1.787937);
        QCOMPARE(reports.at(0).speed, 17.9);
        QCOMPARE(reports.at(0).totalSize, qint64(48));
        QCOMPARE(reports.at(0).finished, false);
        QCOMPARE(reports.at(1).frame, qint64(180));
        QCOMPARE(reports.at(1).outTime, 6.0);
        QCOMPARE(reports.at(1).speed, 40.2);
        QCOMPARE(reports.at(1).totalSize, qint64(5036613));
        QCOMPARE(reports.at(1).finished, true);
    }

    void notAvailableValues()
    {
        ProgressParser parser;
        const QList<ProgressInfo> reports =
            parser.feed("out_time_us=N/A\nout_time_ms=N/A\nout_time=N/A\nspeed=N/A\ntotal_size=N/A\nprogress=continue\n");
        QCOMPARE(reports.size(), 1);
        QCOMPARE(reports.first().outTime, -1.0);
        QCOMPARE(reports.first().speed, 0.0);
        QCOMPARE(reports.first().totalSize, qint64(-1));
        QCOMPARE(reports.first().frame, qint64(-1));
        QCOMPARE(reports.first().finished, false);
    }

    void clockOnly()
    {
        ProgressParser parser;
        const QList<ProgressInfo> reports = parser.feed("out_time=00:01:02.500000\nprogress=continue\n");
        QCOMPARE(reports.size(), 1);
        QCOMPARE(reports.first().outTime, 62.5);
    }

    void microsecondsWinOverClock()
    {
        ProgressParser parser;
        const QList<ProgressInfo> reports =
            parser.feed("out_time_us=2000000\nout_time=00:00:09.000000\nprogress=continue\n");
        QCOMPARE(reports.size(), 1);
        QCOMPARE(reports.first().outTime, 2.0);
    }

    void stateDoesNotLeak()
    {
        ProgressParser parser;
        QList<ProgressInfo> reports =
            parser.feed("frame=10\nfps=25.0\ntotal_size=99\nout_time_us=500000\nspeed=2.0x\nprogress=continue\n");
        QCOMPARE(reports.size(), 1);
        QCOMPARE(reports.first().frame, qint64(10));
        QCOMPARE(reports.first().fps, 25.0);

        reports = parser.feed("progress=continue\n");
        QCOMPARE(reports.size(), 1);
        QCOMPARE(reports.first().frame, qint64(-1));
        QCOMPARE(reports.first().fps, 0.0);
        QCOMPARE(reports.first().speed, 0.0);
        QCOMPARE(reports.first().outTime, -1.0);
        QCOMPARE(reports.first().totalSize, qint64(-1));
        QCOMPARE(reports.first().finished, false);
    }

    void resetDiscardsPartialBlock()
    {
        ProgressParser parser;
        // A complete line, then half a line, are both pending when reset() is called.
        QVERIFY(parser.feed("frame=77\ntotal_size=1234\nout_time_us=30").isEmpty());
        parser.reset();
        const QList<ProgressInfo> reports = parser.feed("00000\nprogress=end\n");
        QCOMPARE(reports.size(), 1);
        QCOMPARE(reports.first().frame, qint64(-1));
        QCOMPARE(reports.first().totalSize, qint64(-1));
        QCOMPARE(reports.first().outTime, -1.0);
        QCOMPARE(reports.first().finished, true);
    }

    void toleratesNoise()
    {
        ProgressParser parser;
        const QList<ProgressInfo> reports =
            parser.feed("\r\nnot a pair\n=novalue\n  frame = 5 \r\nprogress=continue\r\n");
        QCOMPARE(reports.size(), 1);
        QCOMPARE(reports.first().frame, qint64(5));
    }
};

// ---------------------------------------------------------------------------

class MediaInfoTest : public QObject {
    Q_OBJECT
private slots:
    void realFile()
    {
        const MediaInfo info = MediaInfo::fromJson(kProbeFixture, QStringLiteral("/media/a.mkv"));
        QVERIFY2(info.valid, qPrintable(info.error));
        QVERIFY(info.error.isEmpty());
        QCOMPARE(info.path, QStringLiteral("/media/a.mkv"));
        QCOMPARE(info.fileName(), QStringLiteral("a.mkv"));
        QCOMPARE(info.formatName, QStringLiteral("matroska,webm"));
        QVERIFY(qAbs(info.duration - 6.023) < 0.001);
        QCOMPARE(info.size, qint64(4270462));
        QCOMPARE(info.bitRate, qint64(5672205));
        QCOMPARE(info.streams.size(), 4);

        QCOMPARE(info.videoStreams().size(), 1);
        const StreamInfo* video = info.primaryVideo();
        QVERIFY(video);
        QVERIFY(info.hasVideo());
        QCOMPARE(video->codec, QStringLiteral("h264"));
        QCOMPARE(video->width, 1280);
        QCOMPARE(video->height, 720);
        QCOMPARE(video->frameRate, 30.0);
        QCOMPARE(video->frameRateRational, QStringLiteral("30/1"));
        QCOMPARE(video->pixelFormat, QStringLiteral("yuv420p"));
        QCOMPARE(video->typeIndex, 0);
        QCOMPARE(video->index, 0);
        QCOMPARE(video->rotation, 0);
        QCOMPARE(video->displaySize(), QSize(1280, 720));
        QVERIFY(!video->isTenBit());
        QVERIFY(!video->attachedPicture);
        // Matroska keeps stream durations in a tag.
        QVERIFY(qAbs(video->duration - 6.0) < 0.001);

        const QList<StreamInfo> audio = info.audioStreams();
        QCOMPARE(audio.size(), 2);
        QVERIFY(info.hasAudio());
        QCOMPARE(audio.at(0).language, QStringLiteral("eng"));
        QCOMPARE(audio.at(1).language, QStringLiteral("fra"));
        QCOMPARE(audio.at(0).typeIndex, 0);
        QCOMPARE(audio.at(1).typeIndex, 1);
        QCOMPARE(audio.at(1).index, 2);
        QCOMPARE(audio.at(0).codec, QStringLiteral("aac"));
        QCOMPARE(audio.at(0).channels, 1);
        QCOMPARE(audio.at(0).channelLayout, QStringLiteral("mono"));
        QCOMPARE(audio.at(0).sampleRate, 44100);
        QVERIFY(audio.at(0).isDefault);
        QVERIFY(!audio.at(1).isDefault);
        QCOMPARE(info.primaryAudio()->index, 1);

        const QList<StreamInfo> subtitles = info.subtitleStreams();
        QCOMPARE(subtitles.size(), 1);
        QCOMPARE(subtitles.first().codec, QStringLiteral("subrip"));
        QCOMPARE(subtitles.first().typeIndex, 0);
        QCOMPARE(subtitles.first().language, QStringLiteral("eng"));
        QVERIFY(!info.hasAttachments());

        QCOMPARE(info.videoSummary(), QStringLiteral("H.264 · 1280×720 · 30 fps"));
        QCOMPARE(info.audioSummary(), QStringLiteral("AAC · mono · 44.1 kHz · 2 tracks"));
        QCOMPARE(audio.at(1).trackLabel(), QStringLiteral("Track 2: AAC · mono · 44.1 kHz (fra)"));
        QVERIFY(info.summary().contains(QStringLiteral("1 subtitle track")));
        QVERIFY(info.summary().startsWith(QStringLiteral("00:06")));
    }

    void coverArtAndRotation()
    {
        const MediaInfo info = MediaInfo::fromJson(kCoverArtFixture, QStringLiteral("phone.mp4"));
        QVERIFY2(info.valid, qPrintable(info.error));
        QCOMPARE(info.streams.size(), 3);
        QVERIFY(info.streams.at(0).attachedPicture);
        QCOMPARE(info.streams.at(0).typeIndex, 0);

        // Cover art is not video, but it still takes a slot in ffmpeg's "v" numbering.
        QCOMPARE(info.videoStreams().size(), 1);
        const StreamInfo* video = info.primaryVideo();
        QVERIFY(video);
        QCOMPARE(video->codec, QStringLiteral("hevc"));
        QCOMPARE(video->typeIndex, 1);
        QCOMPARE(video->width, 1920);
        QCOMPARE(video->height, 1080);
        QCOMPARE(video->rotation, -90);
        QCOMPARE(video->displaySize(), QSize(1080, 1920));
        QCOMPARE(video->frameRateRational, QStringLiteral("30000/1001"));
        QVERIFY(qAbs(video->frameRate - 29.97) < 0.001);
        QVERIFY(video->isTenBit());
        QCOMPARE(info.videoSummary(), QStringLiteral("H.265 · 1080×1920 · 29.97 fps"));
        QCOMPARE(info.audioSummary(), QStringLiteral("AAC · stereo · 48 kHz"));

        // No container duration: the longest stream is used.
        QCOMPARE(info.duration, 12.5);

        // The Convert tool must address the real video stream, not the cover.
        const CommandResult result = Commands::convert(info, ConvertSettings());
        QVERIFY2(result.ok(), qPrintable(result.error));
        VERIFY_RUN(result.args, "-map 0:v:1");
        QCOMPARE(valueOf(result.args, "-vf"), QString());
    }

    void coverArtOnly()
    {
        MediaInfo info = MediaInfo::placeholder();
        info.streams[0].attachedPicture = true;
        QVERIFY(info.videoStreams().isEmpty());
        QVERIFY(!info.primaryVideo());
        QVERIFY(!info.hasVideo());
        QVERIFY(info.hasAudio());
        QCOMPARE(info.videoSummary(), QString());
    }

    void rotation()
    {
        StreamInfo stream;
        stream.type = StreamInfo::Type::Video;
        stream.width = 1920;
        stream.height = 1080;
        QCOMPARE(stream.displaySize(), QSize(1920, 1080));
        stream.rotation = -90;
        QCOMPARE(stream.displaySize(), QSize(1080, 1920));
        stream.rotation = 90;
        QCOMPARE(stream.displaySize(), QSize(1080, 1920));
        stream.rotation = 180;
        QCOMPARE(stream.displaySize(), QSize(1920, 1080));
        stream.rotation = 270;
        QCOMPARE(stream.displaySize(), QSize(1080, 1920));
    }

    void bitDepth_data()
    {
        QTest::addColumn<QString>("pixelFormat");
        QTest::addColumn<bool>("tenBit");
        QTest::newRow("yuv420p") << "yuv420p" << false;
        QTest::newRow("yuvj420p") << "yuvj420p" << false;
        QTest::newRow("yuv420p10le") << "yuv420p10le" << true;
        QTest::newRow("yuv422p10le") << "yuv422p10le" << true;
        QTest::newRow("yuv444p12le") << "yuv444p12le" << true;
        QTest::newRow("p010le") << "p010le" << true;
        QTest::newRow("nv12") << "nv12" << false;
        QTest::newRow("yuv410p") << "yuv410p" << false;
        QTest::newRow("empty") << "" << false;
    }

    void bitDepth()
    {
        QFETCH(QString, pixelFormat);
        QFETCH(bool, tenBit);
        StreamInfo stream;
        stream.pixelFormat = pixelFormat;
        QCOMPARE(stream.isTenBit(), tenBit);
    }

    void bitrateFromTags()
    {
        // mkvmerge states a track's rate in a BPS tag, not in ffprobe's bit_rate.
        const QByteArray json = R"({"format": {"format_name": "matroska,webm", "duration": "10.0", "bit_rate": "6200000"},
            "streams": [
              {"index": 0, "codec_type": "video", "codec_name": "h264", "width": 1280, "height": 720,
               "tags": {"BPS": "5800000", "DURATION": "00:00:10.000000000"}},
              {"index": 1, "codec_type": "audio", "codec_name": "aac", "sample_rate": "48000", "channels": 2,
               "bit_rate": "192000", "tags": {"BPS": "1"}},
              {"index": 2, "codec_type": "audio", "codec_name": "opus", "sample_rate": "48000", "channels": 2}
            ]})";
        const MediaInfo info = MediaInfo::fromJson(json, QStringLiteral("/v/a.mkv"));
        QVERIFY2(info.valid, qPrintable(info.error));
        QCOMPARE(info.bitRate, 6'200'000);
        QCOMPARE(info.streams.at(0).bitRate, 5'800'000);
        QCOMPARE(info.streams.at(1).bitRate, 192'000);   // bit_rate wins when both are there
        QCOMPARE(info.streams.at(2).bitRate, 0);
    }

    void invalidInput_data()
    {
        QTest::addColumn<QByteArray>("json");
        QTest::newRow("garbage") << QByteArray("this is not json at all");
        QTest::newRow("empty") << QByteArray();
        QTest::newRow("empty object") << QByteArray("{}");
        QTest::newRow("no streams") << QByteArray(R"({"format": {"format_name": "matroska,webm", "duration": "6.0"}})");
        QTest::newRow("empty streams") << QByteArray(R"({"streams": [], "format": {"format_name": "mp3", "duration": "6.0"}})");
        QTest::newRow("truncated") << QByteArray(kProbeFixture).left(900);
    }

    void invalidInput()
    {
        QFETCH(QByteArray, json);
        const MediaInfo info = MediaInfo::fromJson(json, QStringLiteral("/x/broken.bin"));
        QVERIFY(!info.valid);
        QVERIFY(!info.error.isEmpty());
        QCOMPARE(info.path, QStringLiteral("/x/broken.bin"));
        QVERIFY(info.streams.isEmpty());
        QCOMPARE(info.summary(), info.error);
    }

    void failed()
    {
        const MediaInfo info = MediaInfo::failed(QStringLiteral("/x/y.mp4"), QStringLiteral("nope"));
        QVERIFY(!info.valid);
        QCOMPARE(info.error, QStringLiteral("nope"));
        QCOMPARE(info.path, QStringLiteral("/x/y.mp4"));
    }

    void placeholder()
    {
        const MediaInfo info = MediaInfo::placeholder();
        QVERIFY(info.valid);
        QCOMPARE(info.path, QStringLiteral("input.mkv"));
        QCOMPARE(info.duration, 60.0);
        QCOMPARE(info.streams.size(), 2);
        const StreamInfo* video = info.primaryVideo();
        QVERIFY(video);
        QCOMPARE(video->codec, QStringLiteral("h264"));
        QCOMPARE(video->displaySize(), QSize(1920, 1080));
        QCOMPARE(video->typeIndex, 0);
        const StreamInfo* audio = info.primaryAudio();
        QVERIFY(audio);
        QCOMPARE(audio->codec, QStringLiteral("aac"));
        QCOMPARE(audio->channels, 2);
        QCOMPARE(audio->typeIndex, 0);
        QVERIFY(info.subtitleStreams().isEmpty());
    }

    void proberArguments()
    {
        QCOMPARE(Prober::arguments(QStringLiteral("/v/my file %1.mkv")),
                 (QStringList{"-v", "error", "-print_format", "json", "-show_format", "-show_streams",
                              "/v/my file %1.mkv"}));
    }
};

// ---------------------------------------------------------------------------

class CodecsTest : public QObject {
    Q_OBJECT
private slots:
    void containerDefaults()
    {
        QVERIFY(Codecs::containers().size() >= 10);
        for (const ContainerDef& container : Codecs::containers()) {
            const QByteArray name = container.id.toUtf8();
            QVERIFY2(Codecs::container(container.id) == &container, name.constData());

            const AudioEncoderDef* audio = Codecs::audioEncoder(container.defaultAudioEncoder);
            QVERIFY2(audio, name.constData());
            QVERIFY2(Codecs::containerAcceptsAudio(container, audio->codec), name.constData());

            if (container.audioOnly) {
                QVERIFY2(container.videoCodecs.isEmpty(), name.constData());
                continue;
            }
            const VideoEncoderDef* video = Codecs::videoEncoder(container.defaultVideoEncoder);
            QVERIFY2(video, name.constData());
            QVERIFY2(Codecs::containerAcceptsVideo(container, video->codec), name.constData());
        }
    }

    void videoEncoderTable()
    {
        QSet<QString> seen;
        for (const VideoEncoderDef& def : Codecs::videoEncoders()) {
            const QByteArray name = def.id.toUtf8();
            QVERIFY2(!seen.contains(def.id), name.constData());
            seen.insert(def.id);
            QVERIFY2(Codecs::videoEncoder(def.id) == &def, name.constData());
            QVERIFY2(!def.label.isEmpty() && !def.codec.isEmpty(), name.constData());
            if (!def.options.isEmpty())
                QVERIFY2(def.hasOption(def.optionDefault), name.constData());
            if (def.hasQuality()) {
                QVERIFY2(def.qDefault >= def.qMin && def.qDefault <= def.qMax, name.constData());
                QVERIFY2(!def.qualityName.isEmpty(), name.constData());
            }
        }
        QVERIFY(seen.contains(QStringLiteral("libx264")));
        QVERIFY(seen.contains(QStringLiteral("h264_vaapi")));
        QVERIFY(seen.contains(QStringLiteral("hevc_vulkan")));
        QVERIFY(Codecs::videoEncoder(QStringLiteral("h264_vaapi"))->isHardware());
        QVERIFY(!Codecs::videoEncoder(QStringLiteral("libx264"))->isHardware());
        QVERIFY(!Codecs::videoEncoder(QStringLiteral("prores_ks"))->hasQuality());
        QVERIFY(!Codecs::videoEncoder(QStringLiteral("nope")));
        QVERIFY(!Codecs::audioEncoder(QStringLiteral("nope")));
        QVERIFY(!Codecs::container(QStringLiteral("nope")));
    }

    void audioEncoderTable()
    {
        for (const AudioEncoderDef& def : Codecs::audioEncoders()) {
            const QByteArray name = def.id.toUtf8();
            if (def.lossless)
                QVERIFY2(def.bitrates.isEmpty(), name.constData());
            else
                QVERIFY2(def.bitrates.contains(def.defaultBitrate), name.constData());
        }
    }

    void containerRules()
    {
        const ContainerDef* mov = Codecs::container(QStringLiteral("mov"));
        const ContainerDef* webm = Codecs::container(QStringLiteral("webm"));
        const ContainerDef* mkv = Codecs::container(QStringLiteral("mkv"));
        QVERIFY(mov && webm && mkv);
        for (const char* codec : {"vp9", "av1"})
            QVERIFY2(!Codecs::containerAcceptsVideo(*mov, QLatin1String(codec)), codec);
        for (const char* codec : {"opus", "flac"})
            QVERIFY2(!Codecs::containerAcceptsAudio(*mov, QLatin1String(codec)), codec);
        for (const char* codec : {"vp8", "vp9", "av1"})
            QVERIFY2(Codecs::containerAcceptsVideo(*webm, QLatin1String(codec)), codec);
        for (const char* codec : {"h264", "hevc"})
            QVERIFY2(!Codecs::containerAcceptsVideo(*webm, QLatin1String(codec)), codec);
        for (const char* codec : {"vorbis", "opus"})
            QVERIFY2(Codecs::containerAcceptsAudio(*webm, QLatin1String(codec)), codec);
        QVERIFY(!Codecs::containerAcceptsAudio(*webm, QStringLiteral("aac")));
        QVERIFY(Codecs::containerAcceptsVideo(*mkv, QStringLiteral("anything")));
        QVERIFY(Codecs::containerAcceptsAudio(*mkv, QStringLiteral("dts")));
    }

    void containerForExtension()
    {
        QVERIFY(Codecs::containerForExtension(QStringLiteral("m4v")));
        QCOMPARE(Codecs::containerForExtension(QStringLiteral("m4v"))->id, QStringLiteral("mp4"));
        QVERIFY(Codecs::containerForExtension(QStringLiteral("MKV")));
        QCOMPARE(Codecs::containerForExtension(QStringLiteral("MKV"))->id, QStringLiteral("mkv"));
        QVERIFY(Codecs::containerForExtension(QStringLiteral("avi")) == nullptr);
        QVERIFY(Codecs::containerForExtension(QString()) == nullptr);
    }

    void smallLookups()
    {
        QCOMPARE(Codecs::audioExtensionForCodec(QStringLiteral("aac")), QStringLiteral("m4a"));
        QCOMPARE(Codecs::audioExtensionForCodec(QStringLiteral("dts")), QStringLiteral("mka"));
        QCOMPARE(Codecs::audioExtensionForCodec(QStringLiteral("pcm_s16le")), QStringLiteral("wav"));

        QVERIFY(Codecs::isTextSubtitle(QStringLiteral("subrip")));
        QVERIFY(!Codecs::isBitmapSubtitle(QStringLiteral("subrip")));
        QVERIFY(Codecs::isBitmapSubtitle(QStringLiteral("hdmv_pgs_subtitle")));
        QVERIFY(!Codecs::isTextSubtitle(QStringLiteral("hdmv_pgs_subtitle")));
        QVERIFY(!Codecs::isTextSubtitle(QStringLiteral("eia_608")));
        QVERIFY(!Codecs::isBitmapSubtitle(QStringLiteral("eia_608")));

        QCOMPARE(Codecs::friendlyName(QStringLiteral("h264")), QStringLiteral("H.264"));
        QCOMPARE(Codecs::friendlyName(QStringLiteral("hevc")), QStringLiteral("H.265"));
        QCOMPARE(Codecs::friendlyName(QStringLiteral("dts")), QStringLiteral("DTS"));
        QCOMPARE(Codecs::friendlyName(QStringLiteral("zzz")), QStringLiteral("ZZZ"));
        QCOMPARE(Codecs::friendlyName(QString()), QStringLiteral("Unknown"));
    }

    void qualityForLevel()
    {
        const VideoEncoderDef* x264 = Codecs::videoEncoder(QStringLiteral("libx264"));
        QVERIFY(x264);
        QCOMPARE(Codecs::qualityForLevel(*x264, 0), 18);
        QCOMPARE(Codecs::qualityForLevel(*x264, 1), 23);
        QCOMPARE(Codecs::qualityForLevel(*x264, 2), 28);
        const VideoEncoderDef* prores = Codecs::videoEncoder(QStringLiteral("prores_ks"));
        QVERIFY(prores);
        QCOMPARE(Codecs::qualityForLevel(*prores, 0), prores->qDefault);
    }

    void encodeArgs()
    {
        VideoEncodeParams params;
        params.quality = 30;
        params.option = QStringLiteral("2");
        const VideoEncoderDef* vp9 = Codecs::videoEncoder(QStringLiteral("libvpx-vp9"));
        QCOMPARE(Codecs::encodeArgs(*vp9, params, QStringLiteral("webm")),
                 words("-c:v libvpx-vp9 -crf 30 -b:v 0 -deadline good -cpu-used 2 -row-mt 1 -pix_fmt yuv420p"));

        // Bitrate mode, 10-bit, and an option the encoder does not know.
        params.constantQuality = false;
        params.bitrateKbps = 2500;
        params.bitDepth = 10;
        params.option = QStringLiteral("warp speed");
        const VideoEncoderDef* x265 = Codecs::videoEncoder(QStringLiteral("libx265"));
        QCOMPARE(Codecs::encodeArgs(*x265, params, QStringLiteral("mov")),
                 words("-c:v libx265 -preset medium -b:v 2500k -pix_fmt yuv420p10le -tag:v hvc1"));

        // "Same as source" leaves the pixel format alone.
        params.bitDepth = 0;
        params.constantQuality = true;
        params.quality = 99;
        const VideoEncoderDef* x264 = Codecs::videoEncoder(QStringLiteral("libx264"));
        QCOMPARE(Codecs::encodeArgs(*x264, params, QStringLiteral("mkv")),
                 words("-c:v libx264 -preset medium -crf 51"));

        // ProRes has no rate control at all.
        params.option = QStringLiteral("4");
        const VideoEncoderDef* prores = Codecs::videoEncoder(QStringLiteral("prores_ks"));
        QCOMPARE(Codecs::encodeArgs(*prores, params, QStringLiteral("mov")),
                 words("-c:v prores_ks -profile:v 4 -vendor apl0 -pix_fmt yuv444p10le"));
    }

    void hardwareArgs()
    {
        const VideoEncoderDef* vaapi = Codecs::videoEncoder(QStringLiteral("hevc_vaapi"));
        const VideoEncoderDef* vulkan = Codecs::videoEncoder(QStringLiteral("h264_vulkan"));
        const VideoEncoderDef* x264 = Codecs::videoEncoder(QStringLiteral("libx264"));
        QVERIFY(vaapi && vulkan && x264);

        QCOMPARE(Codecs::globalArgs(*vaapi, QStringLiteral("/dev/dri/renderD129")),
                 words("-vaapi_device /dev/dri/renderD129"));
        QCOMPARE(Codecs::globalArgs(*vulkan, QString()), words("-init_hw_device vulkan=vk -filter_hw_device vk"));
        QVERIFY(Codecs::globalArgs(*x264, QStringLiteral("/dev/dri/renderD129")).isEmpty());

        VideoEncodeParams params;
        QCOMPARE(Codecs::filterTail(*x264, params), QString());
        QCOMPARE(Codecs::filterTail(*vaapi, params), QStringLiteral("format=nv12,hwupload"));
        params.bitDepth = 10;
        QCOMPARE(Codecs::filterTail(*vaapi, params), QStringLiteral("format=p010,hwupload"));
        // H.264 hardware encoders are 8-bit only.
        QCOMPARE(Codecs::filterTail(*vulkan, params), QStringLiteral("format=nv12,hwupload"));

        HwDevices devices;
        QCOMPARE(devices.device(QStringLiteral("h264_vaapi")), QString());
        devices.byEncoder.insert(QStringLiteral("h264_vaapi"), QStringLiteral("/dev/dri/renderD129"));
        QCOMPARE(devices.device(QStringLiteral("h264_vaapi")), QStringLiteral("/dev/dri/renderD129"));
    }
};

// ---------------------------------------------------------------------------

class ConvertSettingsTest : public QObject {
    Q_OBJECT
private slots:
    void jsonRoundTrip()
    {
        ConvertSettings s;
        s.container = QStringLiteral("mkv");
        s.videoEncoder = QStringLiteral("libx265");
        s.constantQuality = false;
        s.videoQuality = 30;
        s.videoBitrateKbps = 2500;
        s.videoOption = QStringLiteral("slow");
        s.maxHeight = 720;
        s.frameRate = QStringLiteral("30000/1001");
        s.bitDepth = 10;
        s.audioEncoder = QStringLiteral("libopus");
        s.audioBitrateKbps = 96;
        s.audioChannels = 2;
        s.audioSampleRate = 48000;
        s.allAudioTracks = true;
        s.keepSubtitles = true;
        s.trimStartEnabled = true;
        s.trimStart = 1.5;
        s.trimEndEnabled = true;
        s.trimEnd = 9.25;
        s.stripMetadata = true;
        s.extraArgs = QStringLiteral("-metadata title=\"100% %1\" -threads 2");

        // Every field must differ from its default, or the round trip proves nothing for it.
        const QJsonObject defaults = ConvertSettings().toJson();
        const QJsonObject json = s.toJson();
        QCOMPARE(json.size(), 21);
        for (auto it = json.begin(); it != json.end(); ++it)
            QVERIFY2(it.value() != defaults.value(it.key()), qPrintable(it.key()));

        const ConvertSettings back = ConvertSettings::fromJson(json);
        QVERIFY(back == s);
        QCOMPARE(back.toJson(), json);
    }

    void fromEmptyJsonGivesDefaults()
    {
        QVERIFY(ConvertSettings::fromJson(QJsonObject()) == ConvertSettings());
    }

    void defaultsAreStable()
    {
        ConvertSettings s;
        s.normalize();
        QVERIFY(s == ConvertSettings());
    }

    void normalizeWebm()
    {
        ConvertSettings s;
        s.container = QStringLiteral("webm");
        s.videoEncoder = QStringLiteral("libx264");
        s.audioEncoder = QStringLiteral("aac");
        s.normalize();
        QCOMPARE(s.container, QStringLiteral("webm"));
        QCOMPARE(s.videoEncoder, QStringLiteral("libvpx-vp9"));
        QCOMPARE(s.videoQuality, 32);
        QCOMPARE(s.videoOption, QStringLiteral("3"));
        QCOMPARE(s.audioEncoder, QStringLiteral("libopus"));
        QCOMPARE(s.audioBitrateKbps, 128);
    }

    void normalizeAudioOnly()
    {
        ConvertSettings s;
        s.container = QStringLiteral("mp3");
        s.audioEncoder = QStringLiteral("none");
        s.normalize();
        QCOMPARE(s.audioEncoder, QStringLiteral("libmp3lame"));
    }

    void normalizeUnknownContainer()
    {
        ConvertSettings s;
        s.container = QStringLiteral("xyz");
        s.normalize();
        QCOMPARE(s.container, QStringLiteral("mp4"));
        QCOMPARE(s.videoEncoder, QStringLiteral("libx264"));
        QCOMPARE(s.audioEncoder, QStringLiteral("aac"));
    }

    void normalizeBitDepth()
    {
        ConvertSettings s;
        s.videoEncoder = QStringLiteral("h264_vaapi");   // 8-bit only
        s.bitDepth = 10;
        s.normalize();
        QCOMPARE(s.videoEncoder, QStringLiteral("h264_vaapi"));
        QCOMPARE(s.bitDepth, 8);

        ConvertSettings t;
        t.videoEncoder = QStringLiteral("libx265");
        t.bitDepth = 10;
        t.normalize();
        QCOMPARE(t.bitDepth, 10);
    }

    void normalizeKeepsCopyAndClampsQuality()
    {
        ConvertSettings s;
        s.container = QStringLiteral("webm");
        s.videoEncoder = QStringLiteral("copy");
        s.audioEncoder = QStringLiteral("copy");
        s.normalize();
        QCOMPARE(s.videoEncoder, QStringLiteral("copy"));
        QCOMPARE(s.audioEncoder, QStringLiteral("copy"));

        ConvertSettings t;
        t.videoQuality = 400;
        t.videoOption = QStringLiteral("ludicrous");
        t.normalize();
        QCOMPARE(t.videoQuality, 51);
        QCOMPARE(t.videoOption, QStringLiteral("medium"));

        ConvertSettings p;
        p.container = QStringLiteral("mov");
        p.videoEncoder = QStringLiteral("prores_ks");
        p.videoOption = QStringLiteral("3");
        p.constantQuality = false;
        p.normalize();
        QCOMPARE(p.videoOption, QStringLiteral("3"));
        QVERIFY(p.constantQuality);
    }
};

// ---------------------------------------------------------------------------

class ConvertCommandTest : public QObject {
    Q_OBJECT
private slots:
    void scaledSize_data()
    {
        QTest::addColumn<QSize>("source");
        QTest::addColumn<int>("maxHeight");
        QTest::addColumn<QSize>("expected");
        QTest::newRow("1080p to 720p") << QSize(1920, 1080) << 720 << QSize(1280, 720);
        QTest::newRow("never upscale") << QSize(1280, 720) << 1080 << QSize(1280, 720);
        QTest::newRow("portrait") << QSize(1080, 1920) << 720 << QSize(720, 1280);
        QTest::newRow("wide") << QSize(1920, 800) << 720 << QSize(1280, 534);
        QTest::newRow("no limit") << QSize(3840, 2160) << 0 << QSize(3840, 2160);
        QTest::newRow("already 480p") << QSize(853, 480) << 480 << QSize(853, 480);
        QTest::newRow("4k to 1080p") << QSize(3840, 2160) << 1080 << QSize(1920, 1080);
    }

    void scaledSize()
    {
        QFETCH(QSize, source);
        QFETCH(int, maxHeight);
        QFETCH(QSize, expected);
        QCOMPARE(Commands::scaledSize(source, maxHeight), expected);
    }

    void defaults()
    {
        const CommandResult result = Commands::convert(MediaInfo::placeholder(), ConvertSettings());
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.args,
                 words("-i input.mkv -map 0:v:0 -map 0:a:0 -c:v libx264 -preset medium -crf 23 "
                       "-pix_fmt yuv420p -c:a aac -b:a 160k -movflags +faststart"));
        QCOMPARE(result.duration, 60.0);
        QVERIFY(result.notes.isEmpty());
    }

    void bitrateSameAsSource()
    {
        MediaInfo info = MediaInfo::placeholder();
        info.streams[0].bitRate = 8'400'000;
        info.streams[1].bitRate = 128'400;
        ConvertSettings s;
        s.constantQuality = false;
        s.videoBitrateKbps = 0;
        s.audioBitrateKbps = 0;
        CommandResult result = Commands::convert(info, s);
        QVERIFY2(result.ok(), qPrintable(result.error));
        VERIFY_RUN(result.args, "-c:v libx264 -preset medium -b:v 8400k");
        VERIFY_RUN(result.args, "-c:a aac -b:a:0 128k");
        QVERIFY2(result.notes.isEmpty(), qPrintable(result.notes.join(QLatin1Char('\n'))));

        // Quality mode has no bitrate to copy.
        s.constantQuality = true;
        result = Commands::convert(info, s);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(valueOf(result.args, "-b:v"), QString());
        s.constantQuality = false;

        // No rate of its own (Matroska made by FFmpeg): the file's, less the audio's.
        info.streams[0].bitRate = 0;
        info.bitRate = 8'600'000;
        result = Commands::convert(info, s);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(valueOf(result.args, "-b:v"), QStringLiteral("8472k"));
        QCOMPARE(result.notes.size(), 1);
        QVERIFY2(result.notes.first().contains(QLatin1String("estimated")), qPrintable(result.notes.first()));
        // ...or its size over its length...
        info.bitRate = 0;
        info.size = 60'000'000;
        result = Commands::convert(info, s);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(valueOf(result.args, "-b:v"), QStringLiteral("7872k"));
        // ...and with neither, nothing to go on.
        info.size = 0;
        result = Commands::convert(info, s);
        QVERIFY(!result.ok());
        QVERIFY2(result.error.contains(QLatin1String("same as source")), qPrintable(result.error));
        QVERIFY(result.args.isEmpty());
        info.streams[0].bitRate = 8'400'000;

        // Every track at its own rate, within what the encoder offers.
        StreamInfo lossless = info.streams[1];
        lossless.index = 2;
        lossless.typeIndex = 1;
        lossless.codec = QStringLiteral("flac");
        lossless.bitRate = 900'000;
        StreamInfo unknown = info.streams[1];
        unknown.index = 3;
        unknown.typeIndex = 2;
        unknown.bitRate = 0;
        info.streams << lossless << unknown;
        s.allAudioTracks = true;
        result = Commands::convert(info, s);
        QVERIFY2(result.ok(), qPrintable(result.error));
        VERIFY_RUN(result.args, "-map 0:a");
        VERIFY_RUN(result.args, "-c:a aac -b:a:0 128k -b:a:1 320k -b:a:2 160k");
        QCOMPARE(result.notes,
                 QStringList({QStringLiteral("Audio track 2 is 900 kb/s, outside what AAC offers, so it is encoded at 320 kb/s"),
                              QStringLiteral("Audio track 3 doesn't state its bitrate, so it is encoded at 160 kb/s")}));

        // Vorbis runs in quality mode, track by track too; lossless audio has no bitrate.
        s.container = QStringLiteral("mkv");
        s.audioEncoder = QStringLiteral("libvorbis");
        result = Commands::convert(info, s);
        QVERIFY2(result.ok(), qPrintable(result.error));
        VERIFY_RUN(result.args, "-c:a libvorbis -q:a:0");
        QVERIFY(!result.args.contains(QStringLiteral("-b:a:0")));
        s.audioEncoder = QStringLiteral("flac");
        result = Commands::convert(info, s);
        QVERIFY2(result.ok(), qPrintable(result.error));
        VERIFY_RUN(result.args, "-c:a flac");
        QVERIFY(!result.args.join(QLatin1Char(' ')).contains(QLatin1String("-b:a")));

        // Copying keeps the source's video as it is, rate and all.
        s.videoEncoder = QStringLiteral("copy");
        result = Commands::convert(info, s);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(valueOf(result.args, "-b:v"), QString());
    }

    void awkwardFileName()
    {
        const QString path = QStringLiteral("/v/100%1 %2 [x], it's; \"q\" \\ $HOME.mkv");
        const CommandResult result = Commands::convert(placeholderAt(path), ConvertSettings());
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.args.at(0), QStringLiteral("-i"));
        QCOMPARE(result.args.at(1), path);
        // Same shape as the default command: the name changes nothing else.
        QCOMPARE(result.args.size(), Commands::convert(MediaInfo::placeholder(), ConvertSettings()).args.size());
    }

    void scaling()
    {
        ConvertSettings s;
        s.maxHeight = 720;
        CommandResult result = Commands::convert(MediaInfo::placeholder(), s);
        QVERIFY2(result.ok(), qPrintable(result.error));
        VERIFY_RUN(result.args, "-vf scale=1280:720");
        QVERIFY(result.args.indexOf(QStringLiteral("-vf")) < result.args.indexOf(QStringLiteral("-c:v")));
        QVERIFY(result.args.indexOf(QStringLiteral("-vf")) > result.args.indexOf(QStringLiteral("-i")));

        s.frameRate = QStringLiteral("30000/1001");
        result = Commands::convert(MediaInfo::placeholder(), s);
        VERIFY_RUN(result.args, "-vf fps=30000/1001,scale=1280:720");

        // A source that already fits gets no filter at all.
        s = ConvertSettings();
        s.maxHeight = 1080;
        result = Commands::convert(MediaInfo::placeholder(), s);
        QVERIFY(!result.args.contains(QStringLiteral("-vf")));
    }

    void oddSizesAreMadeEven()
    {
        const CommandResult result = Commands::convert(withVideoSize(853, 481), ConvertSettings());
        QVERIFY2(result.ok(), qPrintable(result.error));
        VERIFY_RUN(result.args, "-vf scale=852:480");
    }

    void rotatedSourceScalesDisplaySize()
    {
        MediaInfo input = MediaInfo::placeholder();
        input.streams[0].rotation = -90;   // shown as 1080x1920
        ConvertSettings s;
        s.maxHeight = 720;
        const CommandResult result = Commands::convert(input, s);
        VERIFY_RUN(result.args, "-vf scale=720:1280");
    }

    void copyIntoWrongContainer()
    {
        ConvertSettings s;
        s.container = QStringLiteral("webm");
        s.videoEncoder = QStringLiteral("copy");
        s.audioEncoder = QStringLiteral("libopus");
        const CommandResult result = Commands::convert(MediaInfo::placeholder(), s);
        QVERIFY(!result.ok());
        QVERIFY2(result.error.contains(QStringLiteral("WebM")), qPrintable(result.error));
        QVERIFY2(result.error.contains(QStringLiteral("H.264")), qPrintable(result.error));
        QVERIFY(result.args.isEmpty());
    }

    void encoderIntoWrongContainer()
    {
        // Settings that were never normalized must not produce a doomed command.
        ConvertSettings s;
        s.container = QStringLiteral("webm");
        CommandResult result = Commands::convert(MediaInfo::placeholder(), s);
        QVERIFY(!result.ok());
        QVERIFY(result.args.isEmpty());

        s = ConvertSettings();
        s.videoEncoder = QStringLiteral("made_up");
        result = Commands::convert(MediaInfo::placeholder(), s);
        QVERIFY(!result.ok());
        QVERIFY2(result.error.contains(QStringLiteral("made_up")), qPrintable(result.error));

        s = ConvertSettings();
        s.container = QStringLiteral("nope");
        QVERIFY(!Commands::convert(MediaInfo::placeholder(), s).ok());
    }

    void copyBoth()
    {
        ConvertSettings s;
        s.videoEncoder = QStringLiteral("copy");
        s.audioEncoder = QStringLiteral("copy");
        s.maxHeight = 720;   // ignored: nothing is decoded
        const CommandResult result = Commands::convert(MediaInfo::placeholder(), s);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.args, words("-i input.mkv -map 0:v:0 -map 0:a:0 -c:v copy -c:a copy -movflags +faststart"));
    }

    void audioOnlyContainer()
    {
        ConvertSettings s;
        s.container = QStringLiteral("mp3");
        s.normalize();
        const CommandResult result = Commands::convert(MediaInfo::placeholder(), s);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.args, words("-i input.mkv -map 0:a:0 -c:a libmp3lame -b:a 192k"));
        QCOMPARE(result.duration, 60.0);

        s = ConvertSettings();
        s.container = QStringLiteral("flac");
        s.normalize();
        QCOMPARE(Commands::convert(MediaInfo::placeholder(), s).args, words("-i input.mkv -map 0:a:0 -c:a flac"));

        s = ConvertSettings();
        s.container = QStringLiteral("m4a");
        s.normalize();
        QCOMPARE(Commands::convert(MediaInfo::placeholder(), s).args,
                 words("-i input.mkv -map 0:a:0 -c:a aac -b:a 160k -movflags +faststart"));

        const CommandResult silent = Commands::convert(withoutAudio(), s);
        QVERIFY(!silent.ok());
        QVERIFY(silent.args.isEmpty());
    }

    void hevcTag()
    {
        ConvertSettings s;
        s.videoEncoder = QStringLiteral("libx265");
        CommandResult result = Commands::convert(MediaInfo::placeholder(), s);
        QVERIFY2(result.ok(), qPrintable(result.error));
        VERIFY_RUN(result.args, "-tag:v hvc1");
        QVERIFY(!result.args.contains(QStringLiteral("extract_extradata")));

        // hevc_vaapi's own header doesn't match its frames: it is rebuilt from the stream.
        s.videoEncoder = QStringLiteral("hevc_vaapi");
        result = Commands::convert(MediaInfo::placeholder(), s);
        QVERIFY2(result.ok(), qPrintable(result.error));
        VERIFY_RUN(result.args, "-tag:v hvc1 -bsf:v extract_extradata");
        s.videoEncoder = QStringLiteral("libx265");

        s.container = QStringLiteral("mkv");
        result = Commands::convert(MediaInfo::placeholder(), s);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QVERIFY(!result.args.contains(QStringLiteral("-tag:v")));
    }

    void hevcCopyIsTaggedForApplePlayers()
    {
        MediaInfo hevc = placeholderAt(QStringLiteral("/v/a.mkv"));
        hevc.streams[0].codec = QStringLiteral("hevc");
        ConvertSettings s;
        s.videoEncoder = QStringLiteral("copy");
        s.audioEncoder = QStringLiteral("copy");
        for (const char* container : {"mp4", "mov"}) {
            s.container = QLatin1String(container);
            const CommandResult result = Commands::convert(hevc, s);
            QVERIFY2(result.ok(), qPrintable(result.error));
            VERIFY_RUN(result.args, "-c:v copy -tag:v hvc1");
        }
        s.container = QStringLiteral("mkv");
        QVERIFY(!Commands::convert(hevc, s).args.contains(QStringLiteral("-tag:v")));
        s.container = QStringLiteral("mp4");
        QVERIFY(!Commands::convert(MediaInfo::placeholder(), s).args.contains(QStringLiteral("-tag:v")));

        // Fast Trim, fast Merge and Add Track map every video stream, so the tag
        // names the HEVC one: a cover picture beside it must not get it.
        MediaInfo mp4 = hevc;
        mp4.path = QStringLiteral("/v/a.mp4");
        StreamInfo cover;
        cover.type = StreamInfo::Type::Video;
        cover.typeIndex = 1;
        cover.codec = QStringLiteral("mjpeg");
        cover.attachedPicture = true;
        mp4.streams.append(cover);
        TrimOptions trim;
        trim.end = 10;
        CommandResult result = Commands::trim(mp4, trim);
        VERIFY_RUN(result.args, "-tag:v:0 hvc1");
        QVERIFY(!result.args.contains(QStringLiteral("-tag:v:1")));
        result = Commands::merge({mp4, mp4}, MergeOptions(), QStringLiteral("mp4"), QStringLiteral("list.txt"));
        VERIFY_RUN(result.args, "-tag:v:0 hvc1");
        QVERIFY(!Commands::merge({mp4, mp4}, MergeOptions(), QStringLiteral("mkv"), QStringLiteral("list.txt"))
                     .args.contains(QStringLiteral("-tag:v:0")));
        SubtitleOptions add;
        add.action = SubtitleOptions::Action::AddTrack;
        add.subtitleFile = QStringLiteral("/v/s.srt");
        result = Commands::subtitles(mp4, add);
        QVERIFY2(result.ok(), qPrintable(result.error));
        VERIFY_RUN(result.args, "-tag:v:0 hvc1");
    }

    void hardwareQualityScales_data()
    {
        QTest::addColumn<QString>("encoder");
        QTest::addColumn<int>("qMax");
        QTest::addColumn<int>("qDefault");
        QTest::addColumn<QString>("run");    // arguments for the default quality; %1 = value

        QTest::newRow("h264_vaapi") << "h264_vaapi" << 51 << 24 << "-rc_mode CQP -qp 24";
        QTest::newRow("hevc_vaapi") << "hevc_vaapi" << 51 << 24 << "-rc_mode CQP -qp 24";
        QTest::newRow("av1_vaapi") << "av1_vaapi" << 255 << 120 << "-rc_mode CQP -global_quality 120";
        QTest::newRow("vp9_vaapi") << "vp9_vaapi" << 255 << 120 << "-rc_mode CQP -global_quality 120";
        QTest::newRow("h264_vulkan") << "h264_vulkan" << 51 << 24 << "-qp 24";
        QTest::newRow("hevc_vulkan") << "hevc_vulkan" << 51 << 24 << "-qp 24";
        QTest::newRow("av1_vulkan") << "av1_vulkan" << 255 << 120 << "-qp 120";
        QTest::newRow("h264_amf") << "h264_amf" << 51 << 24 << "-rc cqp -qp_i 24 -qp_p 24 -qp_b 24";
        QTest::newRow("hevc_amf") << "hevc_amf" << 51 << 24 << "-rc cqp -qp_i 24 -qp_p 24";
        QTest::newRow("av1_amf") << "av1_amf" << 255 << 120 << "-rc cqp -qp_i 120 -qp_p 120 -qp_b 120";
        QTest::newRow("av1_nvenc") << "av1_nvenc" << 63 << 32 << "-cq 32 -b:v 0";
        QTest::newRow("h264_nvenc") << "h264_nvenc" << 51 << 24 << "-cq 24 -b:v 0";
        QTest::newRow("av1_qsv") << "av1_qsv" << 51 << 24 << "-global_quality 24";
    }

    void hardwareQualityScales()
    {
        QFETCH(QString, encoder);
        QFETCH(int, qMax);
        QFETCH(int, qDefault);
        QFETCH(QString, run);
        const VideoEncoderDef* def = Codecs::videoEncoder(encoder);
        QVERIFY(def);
        QCOMPARE(def->qMax, qMax);
        QCOMPARE(def->qDefault, qDefault);

        VideoEncodeParams params;
        params.quality = def->qDefault;
        params.option = def->optionDefault;
        const QStringList args = Codecs::encodeArgs(*def, params, QStringLiteral("mkv"));
        QVERIFY2(hasRun(args, run.toLatin1().constData()), shown(args).constData());

        // The coarse levels must move far enough to matter on this scale.
        const int high = Codecs::qualityForLevel(*def, 0);
        const int low = Codecs::qualityForLevel(*def, 2);
        const int expectedStep = qMax > 63 ? 25 : 5;
        QCOMPARE(def->qDefault - high, expectedStep);
        QCOMPARE(low - def->qDefault, expectedStep);
    }

    void qIndexEncodersHaveNoQpOption()
    {
        for (const char* id : {"av1_vaapi", "vp9_vaapi"}) {
            const VideoEncoderDef* def = Codecs::videoEncoder(QLatin1String(id));
            QVERIFY(def);
            VideoEncodeParams params;
            params.quality = 200;
            const QStringList args = Codecs::encodeArgs(*def, params, QStringLiteral("mkv"));
            QVERIFY2(!args.contains(QStringLiteral("-qp")), shown(args).constData());
            VERIFY_RUN(args, "-global_quality 200");
        }
    }

    void vaapi()
    {
        ConvertSettings s;
        s.videoEncoder = QStringLiteral("h264_vaapi");
        s.videoQuality = 24;
        HwDevices hw;
        hw.byEncoder.insert(QStringLiteral("h264_vaapi"), QStringLiteral("/dev/dri/renderD129"));

        CommandResult result = Commands::convert(MediaInfo::placeholder(), s, hw);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.args.mid(0, 4), words("-vaapi_device /dev/dri/renderD129 -i input.mkv"));
        QCOMPARE(valueOf(result.args, "-vf"), QStringLiteral("format=nv12,hwupload"));
        VERIFY_RUN(result.args, "-c:v h264_vaapi -rc_mode CQP -qp 24");
        QVERIFY(!result.args.contains(QStringLiteral("-pix_fmt")));

        // The upload always comes last in the chain.
        s.maxHeight = 720;
        s.frameRate = QStringLiteral("25");
        result = Commands::convert(MediaInfo::placeholder(), s, hw);
        QCOMPARE(valueOf(result.args, "-vf"), QStringLiteral("fps=25,scale=1280:720,format=nv12,hwupload"));

        // Trimming goes after the device setup and before the input.
        s.trimStartEnabled = true;
        s.trimStart = 3;
        result = Commands::convert(MediaInfo::placeholder(), s, hw);
        QCOMPARE(result.args.mid(0, 6), words("-vaapi_device /dev/dri/renderD129 -ss 3 -i input.mkv"));
    }

    void vaapiTenBitFromSource()
    {
        MediaInfo input = MediaInfo::placeholder();
        input.streams[0].pixelFormat = QStringLiteral("yuv420p10le");
        ConvertSettings s;
        s.videoEncoder = QStringLiteral("hevc_vaapi");
        s.bitDepth = 0;
        HwDevices hw;
        hw.byEncoder.insert(QStringLiteral("hevc_vaapi"), QStringLiteral("/dev/dri/renderD129"));

        CommandResult result = Commands::convert(input, s, hw);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QVERIFY2(valueOf(result.args, "-vf").endsWith(QStringLiteral("format=p010,hwupload")), shown(result.args));
        QVERIFY(!result.args.contains(QStringLiteral("-pix_fmt")));

        // An 8-bit source stays 8-bit.
        result = Commands::convert(MediaInfo::placeholder(), s, hw);
        QVERIFY2(valueOf(result.args, "-vf").endsWith(QStringLiteral("format=nv12,hwupload")), shown(result.args));
    }

    void tenBitFallsBackWhenTheTestEncodeFailed()
    {
        MediaInfo tenBitSource = MediaInfo::placeholder();
        tenBitSource.streams[0].pixelFormat = QStringLiteral("yuv420p10le");
        ConvertSettings s;
        s.videoEncoder = QStringLiteral("hevc_vaapi");
        s.bitDepth = 0;
        HwDevices hw;
        hw.byEncoder.insert(QStringLiteral("hevc_vaapi"), QStringLiteral("/dev/dri/renderD129"));
        QVERIFY(hw.canDoTenBit(QStringLiteral("hevc_vaapi")));   // nothing known: not ruled out

        CommandResult result = Commands::convert(tenBitSource, s, hw);
        QVERIFY2(valueOf(result.args, "-vf").endsWith(QStringLiteral("format=p010,hwupload")), shown(result.args));
        QVERIFY(result.notes.isEmpty());

        hw.noTenBit.insert(QStringLiteral("hevc_vaapi"));
        QVERIFY(!hw.canDoTenBit(QStringLiteral("hevc_vaapi")));
        result = Commands::convert(tenBitSource, s, hw);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QVERIFY2(valueOf(result.args, "-vf").endsWith(QStringLiteral("format=nv12,hwupload")), shown(result.args));
        QVERIFY2(result.notes.join(QLatin1Char(' ')).contains(QStringLiteral("8-bit")),
                 qPrintable(result.notes.join(QLatin1Char('|'))));

        // An explicit 10-bit choice left over from a saved setting falls back too.
        s.bitDepth = 10;
        result = Commands::convert(MediaInfo::placeholder(), s, hw);
        QVERIFY2(valueOf(result.args, "-vf").endsWith(QStringLiteral("format=nv12,hwupload")), shown(result.args));
        QVERIFY(result.notes.join(QLatin1Char(' ')).contains(QStringLiteral("8-bit")));

        // An 8-bit source has nothing to fall back from, so nothing is said.
        s.bitDepth = 0;
        result = Commands::convert(MediaInfo::placeholder(), s, hw);
        QVERIFY(result.notes.isEmpty());

        // Another encoder is not affected by this one's result.
        s.videoEncoder = QStringLiteral("hevc_vulkan");
        result = Commands::convert(tenBitSource, s, hw);
        QVERIFY2(valueOf(result.args, "-vf").endsWith(QStringLiteral("format=p010,hwupload")), shown(result.args));
    }

    void vulkan()
    {
        ConvertSettings s;
        s.videoEncoder = QStringLiteral("h264_vulkan");
        s.videoQuality = 26;
        const CommandResult result = Commands::convert(MediaInfo::placeholder(), s);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.args.mid(0, 4), words("-init_hw_device vulkan=vk -filter_hw_device vk"));
        VERIFY_RUN(result.args, "-qp 26");
        QCOMPARE(valueOf(result.args, "-vf"), QStringLiteral("format=nv12,hwupload"));
    }

    void softwareSameAsSourceBitDepth()
    {
        ConvertSettings s;
        s.bitDepth = 0;
        CommandResult result = Commands::convert(MediaInfo::placeholder(), s);
        QVERIFY(!result.args.contains(QStringLiteral("-pix_fmt")));
        s.bitDepth = 10;
        result = Commands::convert(MediaInfo::placeholder(), s);
        VERIFY_RUN(result.args, "-pix_fmt yuv420p10le");
    }

    void bitrateMode()
    {
        ConvertSettings s;
        s.constantQuality = false;
        s.videoBitrateKbps = 2500;
        const CommandResult result = Commands::convert(MediaInfo::placeholder(), s);
        VERIFY_RUN(result.args, "-c:v libx264 -preset medium -b:v 2500k");
        QVERIFY(!result.args.contains(QStringLiteral("-crf")));
    }

    void trimWindow()
    {
        ConvertSettings s;
        s.trimStartEnabled = true;
        s.trimStart = 10;
        s.trimEndEnabled = true;
        s.trimEnd = 25;
        CommandResult result = Commands::convert(MediaInfo::placeholder(), s);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.args.mid(0, 5), words("-ss 10 -t 15 -i"));
        QCOMPARE(result.duration, 15.0);

        // An end past the end of the file is no limit at all.
        s.trimEnd = 100;
        result = Commands::convert(MediaInfo::placeholder(), s);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.args.mid(0, 3), words("-ss 10 -i"));
        QVERIFY(!result.args.contains(QStringLiteral("-t")));
        QCOMPARE(result.duration, 50.0);

        // Only an end.
        s = ConvertSettings();
        s.trimEndEnabled = true;
        s.trimEnd = 12.5;
        result = Commands::convert(MediaInfo::placeholder(), s);
        QCOMPARE(result.args.mid(0, 3), words("-t 12.5 -i"));
        QCOMPARE(result.duration, 12.5);

        // Values are ignored while their switch is off.
        s = ConvertSettings();
        s.trimStart = 10;
        s.trimEnd = 25;
        result = Commands::convert(MediaInfo::placeholder(), s);
        QCOMPARE(result.args.first(), QStringLiteral("-i"));
        QCOMPARE(result.duration, 60.0);
    }

    void trimErrors()
    {
        ConvertSettings s;
        s.trimStartEnabled = true;
        s.trimStart = 70;
        CommandResult result = Commands::convert(MediaInfo::placeholder(), s);
        QVERIFY(!result.ok());
        QVERIFY(result.args.isEmpty());

        s.trimStart = 30;
        s.trimEndEnabled = true;
        s.trimEnd = 20;
        result = Commands::convert(MediaInfo::placeholder(), s);
        QVERIFY(!result.ok());
        QVERIFY(result.args.isEmpty());
    }

    void trimWithUnknownDuration()
    {
        MediaInfo input = MediaInfo::placeholder();
        input.duration = 0;
        ConvertSettings s;
        s.trimStartEnabled = true;
        s.trimStart = 10;
        s.trimEndEnabled = true;
        s.trimEnd = 25;
        const CommandResult result = Commands::convert(input, s);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.args.mid(0, 5), words("-ss 10 -t 15 -i"));
        QCOMPARE(result.duration, 15.0);

        QCOMPARE(Commands::convert(input, ConvertSettings()).duration, 0.0);
    }

    void subtitlesToMp4()
    {
        const MediaInfo input = withSubtitles({"subrip", "hdmv_pgs_subtitle", "mov_text"});
        ConvertSettings s;
        s.keepSubtitles = true;
        const CommandResult result = Commands::convert(input, s);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(mapTargets(result.args), words("0:v:0 0:a:0 0:s:0 0:s:2"));
        VERIFY_RUN(result.args, "-c:s:0 mov_text -c:s:1 copy");
        QCOMPARE(result.notes.size(), 1);
        QVERIFY2(result.notes.first().contains(QStringLiteral("PGS")), qPrintable(result.notes.first()));
        QVERIFY2(result.notes.first().contains(QStringLiteral("2")), qPrintable(result.notes.first()));
    }

    void subtitlesToMkv()
    {
        const MediaInfo input = withSubtitles({"subrip", "hdmv_pgs_subtitle", "mov_text"});
        ConvertSettings s;
        s.container = QStringLiteral("mkv");
        s.keepSubtitles = true;
        const CommandResult result = Commands::convert(input, s);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(mapTargets(result.args), words("0:v:0 0:a:0 0:s:0 0:s:1 0:s:2"));
        VERIFY_RUN(result.args, "-c:s:0 copy -c:s:1 copy -c:s:2 srt");
        QVERIFY(result.notes.isEmpty());
    }

    void subtitlesToWebm()
    {
        const MediaInfo input = withSubtitles({"subrip", "hdmv_pgs_subtitle", "mov_text"});
        ConvertSettings s;
        s.container = QStringLiteral("webm");
        s.videoEncoder = QStringLiteral("libvpx-vp9");
        s.audioEncoder = QStringLiteral("libopus");
        s.keepSubtitles = true;
        const CommandResult result = Commands::convert(input, s);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(mapTargets(result.args), words("0:v:0 0:a:0 0:s:0 0:s:2"));
        VERIFY_RUN(result.args, "-c:s:0 webvtt -c:s:1 webvtt");
        QCOMPARE(result.notes.size(), 1);
    }

    void subtitlesAreOptIn()
    {
        const MediaInfo input = withSubtitles({"subrip"});
        const CommandResult result = Commands::convert(input, ConvertSettings());
        QCOMPARE(mapTargets(result.args), words("0:v:0 0:a:0"));
        QVERIFY(!hasFlagStartingWith(result.args, "-c:s"));
        QVERIFY(result.notes.isEmpty());
    }

    void attachmentsFollowSubtitlesIntoMkv()
    {
        MediaInfo input = withSubtitles({"ass"});
        StreamInfo font;
        font.type = StreamInfo::Type::Attachment;
        font.typeIndex = 0;
        font.codec = QStringLiteral("ttf");
        input.streams.append(font);
        QVERIFY(input.hasAttachments());

        ConvertSettings s;
        s.container = QStringLiteral("mkv");
        s.keepSubtitles = true;
        CommandResult result = Commands::convert(input, s);
        QCOMPARE(mapTargets(result.args), words("0:v:0 0:a:0 0:s:0 0:t"));

        s.container = QStringLiteral("mp4");
        result = Commands::convert(input, s);
        QCOMPARE(mapTargets(result.args), words("0:v:0 0:a:0 0:s:0"));
    }

    void opusSurroundLayout()
    {
        const MediaInfo input = withAudio({audioStream(0, QStringLiteral("ac3"), 6, QStringLiteral("5.1(side)"))});
        ConvertSettings s;
        s.container = QStringLiteral("mkv");
        s.audioEncoder = QStringLiteral("libopus");
        s.audioBitrateKbps = 128;
        CommandResult result = Commands::convert(input, s);
        QVERIFY2(result.ok(), qPrintable(result.error));
        VERIFY_RUN(result.args, "-c:a libopus -b:a 128k -filter:a:0 aformat=channel_layouts=5.1");

        s.audioChannels = 2;
        result = Commands::convert(input, s);
        QVERIFY2(result.ok(), qPrintable(result.error));
        VERIFY_RUN(result.args, "-ac 2");
        QVERIFY(!hasFlagStartingWith(result.args, "-filter:a"));

        // Only the tracks that need it, numbered by output position.
        const MediaInfo two = withAudio({audioStream(0, QStringLiteral("aac")),
                                         audioStream(1, QStringLiteral("ac3"), 6, QStringLiteral("5.1(side)"))});
        s.audioChannels = 0;
        s.allAudioTracks = true;
        result = Commands::convert(two, s);
        VERIFY_RUN(result.args, "-filter:a:1 aformat=channel_layouts=5.1");
        QVERIFY(!result.args.contains(QStringLiteral("-filter:a:0")));

        // Other encoders take the layout as it is, and so does plain 5.1.
        s.audioEncoder = QStringLiteral("aac");
        QVERIFY(!hasFlagStartingWith(Commands::convert(two, s).args, "-filter:a"));
        s.audioEncoder = QStringLiteral("libopus");
        const MediaInfo plain = withAudio({audioStream(0, QStringLiteral("ac3"), 6, QStringLiteral("5.1"))});
        QVERIFY(!hasFlagStartingWith(Commands::convert(plain, s).args, "-filter:a"));
    }

    void opusLayoutFallback_data()
    {
        QTest::addColumn<QString>("layout");
        QTest::addColumn<int>("channels");
        QTest::addColumn<QString>("target");   // empty: stored as it is

        QTest::newRow("stereo") << "stereo" << 2 << "";
        QTest::newRow("3.0") << "3.0" << 3 << "";
        QTest::newRow("quad") << "quad" << 4 << "";
        QTest::newRow("5.0") << "5.0" << 5 << "";
        QTest::newRow("5.1") << "5.1" << 6 << "";
        QTest::newRow("6.1") << "6.1" << 7 << "";
        QTest::newRow("7.1") << "7.1" << 8 << "";
        // A low-frequency channel survives only in a layout that has one.
        QTest::newRow("2.1") << "2.1" << 3 << "5.1";
        QTest::newRow("3.1") << "3.1" << 4 << "5.1";
        QTest::newRow("4.1") << "4.1" << 5 << "5.1";
        QTest::newRow("4.0") << "4.0" << 4 << "quad";
        QTest::newRow("quad(side)") << "quad(side)" << 4 << "quad";
        QTest::newRow("5.0(side)") << "5.0(side)" << 5 << "5.0";
        QTest::newRow("5.1(side)") << "5.1(side)" << 6 << "5.1";
        QTest::newRow("6.0") << "6.0" << 6 << "5.1";
        QTest::newRow("hexagonal") << "hexagonal" << 6 << "5.1";
        QTest::newRow("7.0") << "7.0" << 7 << "6.1";
        QTest::newRow("6.1(front)") << "6.1(front)" << 7 << "6.1";
        QTest::newRow("7.1(wide)") << "7.1(wide)" << 8 << "7.1";
        QTest::newRow("7.1(wide-side)") << "7.1(wide-side)" << 8 << "7.1";
        QTest::newRow("octagonal") << "octagonal" << 8 << "7.1";
        QTest::newRow("unknown 4") << "" << 4 << "quad";
        QTest::newRow("16 channels") << "hexadecagonal" << 16 << "7.1";
    }

    void opusLayoutFallback()
    {
        QFETCH(QString, layout);
        QFETCH(int, channels);
        QFETCH(QString, target);
        const MediaInfo input = withAudio({audioStream(0, QStringLiteral("flac"), channels, layout)});

        ExtractAudioOptions extract;
        extract.format = QStringLiteral("opus");
        CommandResult result = Commands::extractAudio(input, extract);
        QVERIFY2(result.ok(), qPrintable(result.error));
        ConvertSettings s;
        s.container = QStringLiteral("mkv");
        s.audioEncoder = QStringLiteral("libopus");
        s.audioBitrateKbps = 128;
        const CommandResult converted = Commands::convert(input, s);
        QVERIFY2(converted.ok(), qPrintable(converted.error));
        if (target.isEmpty()) {
            QVERIFY(!hasFlagStartingWith(result.args, "-filter:a"));
            QVERIFY(!hasFlagStartingWith(converted.args, "-filter:a"));
            QVERIFY(result.notes.isEmpty());
        } else {
            const QByteArray run = "-filter:a:0 aformat=channel_layouts=" + target.toLatin1();
            QVERIFY2(hasRun(result.args, run.constData()), shown(result.args).constData());
            QVERIFY2(hasRun(converted.args, run.constData()), shown(converted.args).constData());
            QVERIFY2(!result.notes.isEmpty(), "a changed layout is mentioned");
        }
    }

    void vorbisUsesQualityMode()
    {
        const MediaInfo input = MediaInfo::placeholder();
        ExtractAudioOptions extract;
        extract.format = QStringLiteral("ogg");
        const QList<QPair<int, int>> levels{{96, 2}, {128, 4}, {160, 5}, {192, 6}, {256, 8}, {320, 9}};
        for (const auto& [kbps, quality] : levels) {
            extract.bitrateKbps = kbps;
            const CommandResult result = Commands::extractAudio(input, extract);
            QVERIFY2(result.ok(), qPrintable(result.error));
            QCOMPARE(valueOf(result.args, "-q:a"), QString::number(quality));
            QVERIFY(!result.args.contains(QStringLiteral("-b:a")));
        }
        ConvertSettings s;
        s.container = QStringLiteral("webm");
        s.videoEncoder = QStringLiteral("libvpx-vp9");
        s.audioEncoder = QStringLiteral("libvorbis");
        s.audioBitrateKbps = 160;
        const CommandResult converted = Commands::convert(input, s);
        QVERIFY2(converted.ok(), qPrintable(converted.error));
        VERIFY_RUN(converted.args, "-c:a libvorbis -q:a 5");
    }

    void blurayAndDvdAudioBecomeFlac()
    {
        for (const char* codec : {"pcm_bluray", "pcm_dvd"}) {
            const QString name = QLatin1String(codec);
            QCOMPARE(Codecs::audioExtensionForCodec(name), QStringLiteral("flac"));
            const MediaInfo input = withAudio({audioStream(0, name), audioStream(1, QStringLiteral("ac3"))});

            ExtractAudioOptions extract;
            QCOMPARE(Commands::extractAudioExtension(input, extract), QStringLiteral("flac"));
            CommandResult result = Commands::extractAudio(input, extract);
            QVERIFY2(result.ok(), qPrintable(result.error));
            VERIFY_RUN(result.args, "-c:a flac");
            QVERIFY(!hasRun(result.args, "-c:a copy"));
            QVERIFY(!result.notes.isEmpty());

            // Only the track that needs it is converted.
            ConvertSettings s;
            s.container = QStringLiteral("mkv");
            s.videoEncoder = QStringLiteral("copy");
            s.audioEncoder = QStringLiteral("copy");
            s.allAudioTracks = true;
            result = Commands::convert(input, s);
            QVERIFY2(result.ok(), qPrintable(result.error));
            VERIFY_RUN(result.args, "-c:a copy -c:a:0 flac");
            QVERIFY(!result.args.contains(QStringLiteral("-c:a:1")));
            QVERIFY(!result.notes.isEmpty());

            SubtitleOptions add;
            add.action = SubtitleOptions::Action::AddTrack;
            add.subtitleFile = QStringLiteral("/v/s.srt");
            result = Commands::subtitles(input, add);
            QVERIFY2(result.ok(), qPrintable(result.error));
            VERIFY_RUN(result.args, "-c:a:0 flac");

            SubtitleOptions burn;
            burn.subtitleFile = QStringLiteral("/v/s.srt");
            result = Commands::subtitles(input, burn);
            QVERIFY2(result.ok(), qPrintable(result.error));
            VERIFY_RUN(result.args, "-c:a:0 flac");
        }
    }

    void wavKeepsBitDepth_data()
    {
        QTest::addColumn<QString>("codec");
        QTest::addColumn<int>("bits");
        QTest::addColumn<QString>("expected");
        QTest::newRow("aac") << "aac" << 0 << "pcm_s16le";
        QTest::newRow("16-bit") << "pcm_s16le" << 16 << "pcm_s16le";
        QTest::newRow("24-bit") << "pcm_s24le" << 24 << "pcm_s24le";
        QTest::newRow("24-bit flac") << "flac" << 24 << "pcm_s24le";
        QTest::newRow("32-bit") << "pcm_s32le" << 32 << "pcm_s32le";
        QTest::newRow("float") << "pcm_f32le" << 32 << "pcm_f32le";
        // A lossy decoder's float output is not a float source.
        QTest::newRow("dts") << "dts" << 24 << "pcm_s24le";
    }

    void wavKeepsBitDepth()
    {
        QFETCH(QString, codec);
        QFETCH(int, bits);
        QFETCH(QString, expected);
        StreamInfo stream = audioStream(0, codec);
        stream.audioBits = bits;
        MediaInfo input = withoutVideo();
        input.path = QStringLiteral("/a/in.wav");
        input.streams = {stream};

        ExtractAudioOptions extract;
        extract.format = QStringLiteral("wav");
        CommandResult result = Commands::extractAudio(input, extract);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(valueOf(result.args, "-c:a"), expected);

        TrimOptions trim;
        trim.reencode = true;
        trim.start = 1;
        trim.end = 5;
        result = Commands::trim(input, trim);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(valueOf(result.args, "-c:a"), expected);

        MergeOptions merge;
        merge.reencode = true;
        result = Commands::merge({input, input}, merge, QStringLiteral("wav"), QString());
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(valueOf(result.args, "-c:a"), expected);
        // 32-bit whole numbers don't fit a 32-bit float on the way through the graph.
        QCOMPARE(valueOf(result.args, "-filter_complex").contains(QStringLiteral("sample_fmts=s32p")),
                 expected == QLatin1String("pcm_s32le"));
    }

    void cutBitDepthIsMentioned()
    {
        StreamInfo stream = audioStream(0, QStringLiteral("pcm_s24le"));
        stream.audioBits = 24;
        MediaInfo input = withoutVideo();
        input.path = QStringLiteral("/a/in.wav");
        input.streams = {stream};
        ConvertSettings s;
        s.container = QStringLiteral("wav");
        s.audioEncoder = QStringLiteral("pcm_s16le");
        CommandResult result = Commands::convert(input, s);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QVERIFY(result.args.contains(QStringLiteral("pcm_s16le")));
        QVERIFY2(!result.notes.isEmpty(), "an explicit lower depth is stated");
        s.audioEncoder = QStringLiteral("pcm_s24le");
        QVERIFY(Commands::convert(input, s).notes.isEmpty());

        stream.codec = QStringLiteral("pcm_f32le");
        stream.audioBits = 32;
        input.streams = {stream};
        ExtractAudioOptions extract;
        extract.format = QStringLiteral("flac");
        QVERIFY2(!Commands::extractAudio(input, extract).notes.isEmpty(), "FLAC can't hold floating point");
    }

    void sampleRate()
    {
        ConvertSettings s;
        s.container = QStringLiteral("mkv");
        s.audioEncoder = QStringLiteral("libopus");
        s.audioSampleRate = 44100;
        CommandResult result = Commands::convert(MediaInfo::placeholder(), s);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QVERIFY(!result.args.contains(QStringLiteral("-ar")));
        QCOMPARE(result.notes.size(), 1);

        s.audioSampleRate = 48000;
        result = Commands::convert(MediaInfo::placeholder(), s);
        VERIFY_RUN(result.args, "-ar 48000");
        QVERIFY(result.notes.isEmpty());

        s.audioEncoder = QStringLiteral("aac");
        s.audioSampleRate = 44100;
        result = Commands::convert(MediaInfo::placeholder(), s);
        VERIFY_RUN(result.args, "-ar 44100");
        QVERIFY(result.notes.isEmpty());
    }

    void allAudioTracks()
    {
        const MediaInfo two = withAudio({audioStream(0, QStringLiteral("aac")), audioStream(1, QStringLiteral("aac"))});
        ConvertSettings s;
        s.allAudioTracks = true;
        CommandResult result = Commands::convert(two, s);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(mapTargets(result.args), words("0:v:0 0:a"));

        result = Commands::convert(MediaInfo::placeholder(), s);
        QCOMPARE(mapTargets(result.args), words("0:v:0 0:a:0"));

        s.allAudioTracks = false;
        result = Commands::convert(two, s);
        QCOMPARE(mapTargets(result.args), words("0:v:0 0:a:0"));

        // An audio file holds one track.
        s.allAudioTracks = true;
        s.container = QStringLiteral("mp3");
        s.normalize();
        result = Commands::convert(two, s);
        QCOMPARE(mapTargets(result.args), words("0:a:0"));
    }

    void audioCopyIntoWrongContainer()
    {
        const MediaInfo input = withAudio({audioStream(0, QStringLiteral("dts"), 6, QStringLiteral("5.1(side)"))});
        ConvertSettings s;
        s.audioEncoder = QStringLiteral("copy");
        CommandResult result = Commands::convert(input, s);
        QVERIFY(!result.ok());
        QVERIFY2(result.error.contains(QStringLiteral("MP4")), qPrintable(result.error));
        QVERIFY2(result.error.contains(QStringLiteral("DTS")), qPrintable(result.error));
        QVERIFY(result.args.isEmpty());

        s.container = QStringLiteral("mkv");
        result = Commands::convert(input, s);
        QVERIFY2(result.ok(), qPrintable(result.error));
        VERIFY_RUN(result.args, "-c:a copy");

        // With every track mapped, a later track can be the one that does not fit.
        const MediaInfo mixed = withAudio({audioStream(0, QStringLiteral("aac")),
                                           audioStream(1, QStringLiteral("dts"), 6, QStringLiteral("5.1(side)"))});
        s.container = QStringLiteral("mp4");
        QVERIFY(Commands::convert(mixed, s).ok());
        s.allAudioTracks = true;
        QVERIFY(!Commands::convert(mixed, s).ok());
    }

    void extraArgs()
    {
        ConvertSettings s;
        s.extraArgs = QStringLiteral("-metadata title=\"My Movie\" -threads 4");
        const CommandResult result = Commands::convert(MediaInfo::placeholder(), s);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.args.mid(result.args.size() - 4),
                 (QStringList{"-metadata", "title=My Movie", "-threads", "4"}));
        // They come after everything the app generates.
        VERIFY_RUN(result.args, "-movflags +faststart -metadata");
    }

    void noAudio()
    {
        ConvertSettings s;
        s.audioEncoder = QStringLiteral("none");
        CommandResult result = Commands::convert(MediaInfo::placeholder(), s);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(mapTargets(result.args), words("0:v:0"));
        QVERIFY(!result.args.contains(QStringLiteral("-c:a")));
        QVERIFY(!result.args.contains(QStringLiteral("-b:a")));

        result = Commands::convert(withoutVideo(), s);
        QVERIFY(!result.ok());
        QVERIFY(result.args.isEmpty());
    }

    void sourceWithoutVideo()
    {
        const CommandResult result = Commands::convert(withoutVideo(), ConvertSettings());
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.args, words("-i input.mkv -map 0:a:0 -c:a aac -b:a 160k -movflags +faststart"));
    }

    void sourceWithoutAudio()
    {
        const CommandResult result = Commands::convert(withoutAudio(), ConvertSettings());
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(mapTargets(result.args), words("0:v:0"));
        QVERIFY(!result.args.contains(QStringLiteral("-c:a")));
    }

    void stripMetadata()
    {
        ConvertSettings s;
        s.stripMetadata = true;
        const CommandResult result = Commands::convert(MediaInfo::placeholder(), s);
        VERIFY_RUN(result.args, "-map_metadata -1");
        QVERIFY(!Commands::convert(MediaInfo::placeholder(), ConvertSettings()).args.contains(QStringLiteral("-map_metadata")));
    }

    void invalidInput()
    {
        CommandResult result = Commands::convert(MediaInfo(), ConvertSettings());
        QVERIFY(!result.ok());
        QVERIFY(result.args.isEmpty());

        result = Commands::convert(MediaInfo::failed(QStringLiteral("/x"), QStringLiteral("Broken file")), ConvertSettings());
        QCOMPARE(result.error, QStringLiteral("Broken file"));
    }
};

// ---------------------------------------------------------------------------

class ToolCommandTest : public QObject {
    Q_OBJECT
private slots:
    // --- Trim ---

    void trimFast()
    {
        const MediaInfo input = placeholderAt(QStringLiteral("clip.mp4"));
        TrimOptions options;
        options.start = 5;
        options.end = 15;
        CommandResult result = Commands::trim(input, options);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.args,
                 words("-ss 5 -t 10 -i clip.mp4 -map 0:v? -map 0:a? -c copy -movflags +faststart"));
        QCOMPARE(result.duration, 10.0);

        options.end = 60;
        result = Commands::trim(input, options);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QVERIFY(!result.args.contains(QStringLiteral("-t")));
        QCOMPARE(result.args.mid(0, 3), words("-ss 5 -i"));
        QCOMPARE(result.duration, 55.0);

        options.start = 0;
        options.end = 15;
        result = Commands::trim(input, options);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QVERIFY(!result.args.contains(QStringLiteral("-ss")));
        QCOMPARE(result.args.mid(0, 3), words("-t 15 -i"));
        QCOMPARE(result.duration, 15.0);

        // No -movflags outside the MP4 family.
        result = Commands::trim(placeholderAt(QStringLiteral("clip.mkv")), options);
        QCOMPARE(result.args, words("-t 15 -i clip.mkv -map 0:v? -map 0:a? -c copy"));
    }

    void trimErrors()
    {
        const MediaInfo input = placeholderAt(QStringLiteral("clip.mp4"));
        TrimOptions options;
        options.start = 15;
        options.end = 15;
        QVERIFY(!Commands::trim(input, options).ok());
        options.end = 5;
        CommandResult result = Commands::trim(input, options);
        QVERIFY(!result.ok());
        QVERIFY(result.args.isEmpty());

        options.start = 70;
        options.end = 80;
        QVERIFY(!Commands::trim(input, options).ok());

        options.start = 0;
        options.end = 10;
        QVERIFY(!Commands::trim(MediaInfo(), options).ok());
        options.reencode = true;
        QVERIFY(!Commands::trim(MediaInfo(), options).ok());
    }

    void trimExtension()
    {
        TrimOptions fast;
        TrimOptions precise;
        precise.reencode = true;
        QCOMPARE(Commands::trimExtension(placeholderAt(QStringLiteral("/v/a.avi")), fast), QStringLiteral("avi"));
        QCOMPARE(Commands::trimExtension(placeholderAt(QStringLiteral("/v/a.AVI")), fast), QStringLiteral("avi"));
        QCOMPARE(Commands::trimExtension(placeholderAt(QStringLiteral("/v/a.avi")), precise), QStringLiteral("mp4"));
        QCOMPARE(Commands::trimExtension(placeholderAt(QStringLiteral("/v/a.m4v")), precise), QStringLiteral("mp4"));
        QCOMPARE(Commands::trimExtension(placeholderAt(QStringLiteral("/v/a.mkv")), precise), QStringLiteral("mkv"));
        QCOMPARE(Commands::trimExtension(placeholderAt(QStringLiteral("/v/noextension")), fast), QStringLiteral("mkv"));

        MediaInfo wma = withoutVideo();
        wma.path = QStringLiteral("/music/song.wma");
        QCOMPARE(Commands::trimExtension(wma, precise), QStringLiteral("m4a"));
        QCOMPARE(Commands::trimExtension(wma, fast), QStringLiteral("wma"));
    }

    void fastCopyFallsBackToMatroska()
    {
        TrimOptions fast;
        fast.end = 10;
        MergeOptions fastMerge;
        for (const char* suffix : {"mod", "tod", "vro", "evo", "m2p", "dat", "divx", "qt", "ogm", "rmvb", "trp"}) {
            const MediaInfo video = placeholderAt(QStringLiteral("/v/a.") + QLatin1String(suffix));
            QCOMPARE(Commands::trimExtension(video, fast), QStringLiteral("mkv"));
            QCOMPARE(Commands::mergeExtension({video, video}, fastMerge), QStringLiteral("mkv"));
            const CommandResult result = Commands::trim(video, fast);
            QVERIFY2(result.ok(), qPrintable(result.error));
            QVERIFY2(!result.notes.isEmpty(), "the changed file type is mentioned");
        }
        MediaInfo audioOnly = withoutVideo();
        audioOnly.path = QStringLiteral("/a/song.ape");
        QCOMPARE(Commands::trimExtension(audioOnly, fast), QStringLiteral("mka"));
        QCOMPARE(Commands::mergeExtension({audioOnly, audioOnly}, fastMerge), QStringLiteral("mka"));

        // Names FFmpeg can write are kept.
        for (const char* suffix : {"mp4", "m4v", "mov", "mkv", "webm", "avi", "wmv", "flv", "mpg", "mpeg", "ts",
                                   "m2ts", "mts", "vob", "3gp", "ogv", "mxf"}) {
            const MediaInfo video = placeholderAt(QStringLiteral("/v/a.") + QLatin1String(suffix));
            QCOMPARE(Commands::trimExtension(video, fast), QLatin1String(suffix));
            QCOMPARE(Commands::mergeExtension({video, video}, fastMerge), QLatin1String(suffix));
            QVERIFY(Commands::trim(video, fast).notes.isEmpty());
        }
        for (const char* suffix : {"mp3", "m4a", "flac", "wav", "ogg", "opus", "wma", "ac3", "mka", "aac"}) {
            MediaInfo audio = withoutVideo();
            audio.path = QStringLiteral("/a/song.") + QLatin1String(suffix);
            QCOMPARE(Commands::trimExtension(audio, fast), QLatin1String(suffix));
        }
    }

    void ipodNamesTakeFewCodecs()
    {
        // FFmpeg writes .m4v/.m4a/.m4b with its ipod muxer, which refuses most codecs.
        TrimOptions fast;
        fast.end = 10;
        MergeOptions fastMerge;
        MediaInfo hevc = placeholderAt(QStringLiteral("/v/phone.m4v"));
        hevc.streams[0].codec = QStringLiteral("hevc");
        QCOMPARE(Commands::trimExtension(hevc, fast), QStringLiteral("mp4"));
        QCOMPARE(Commands::mergeExtension({hevc, hevc}, fastMerge), QStringLiteral("mp4"));
        const CommandResult trimmed = Commands::trim(hevc, fast);
        QVERIFY2(trimmed.notes.join(QLatin1Char(' ')).contains(QStringLiteral(".m4v")), qPrintable(trimmed.notes.join(' ')));
        const CommandResult merged = Commands::merge({hevc, hevc}, fastMerge, QStringLiteral("mp4"), QStringLiteral("l.txt"));
        QVERIFY2(merged.notes.join(QLatin1Char(' ')).contains(QStringLiteral(".m4v")), qPrintable(merged.notes.join(' ')));
        // FFmpeg can write .m4v; it is the tracks that don't fit, and the note says so.
        QVERIFY2(trimmed.notes.join(QLatin1Char(' ')).contains(QStringLiteral("can't hold these tracks")),
                 qPrintable(trimmed.notes.join(' ')));
        QVERIFY2(!trimmed.notes.join(QLatin1Char(' ')).contains(QStringLiteral("can't write")),
                 qPrintable(trimmed.notes.join(' ')));
        const CommandResult camcorder = Commands::trim(placeholderAt(QStringLiteral("/v/clip.mod")), fast);
        QVERIFY2(camcorder.notes.join(QLatin1Char(' ')).contains(QStringLiteral("FFmpeg can't write .mod files")),
                 qPrintable(camcorder.notes.join(' ')));

        for (const char* codec : {"flac", "opus", "mp3"}) {
            MediaInfo audio = withAudio({audioStream(0, QLatin1String(codec))});
            audio.streams.removeFirst();
            for (const char* suffix : {"m4a", "m4b"}) {
                audio.path = QStringLiteral("/a/song.") + QLatin1String(suffix);
                QCOMPARE(Commands::trimExtension(audio, fast), QStringLiteral("mp4"));
                QCOMPARE(Commands::mergeExtension({audio, audio}, fastMerge), QStringLiteral("mp4"));
            }
        }

        // Codecs the ipod muxer takes keep the name, a cover picture included.
        QCOMPARE(Commands::trimExtension(placeholderAt(QStringLiteral("/v/a.m4v")), fast), QStringLiteral("m4v"));
        for (const char* codec : {"aac", "alac", "ac3", "eac3"}) {
            MediaInfo audio = withAudio({audioStream(0, QLatin1String(codec))});
            audio.streams.removeFirst();
            StreamInfo cover;
            cover.type = StreamInfo::Type::Video;
            cover.codec = QStringLiteral("png");
            cover.attachedPicture = true;
            audio.streams.append(cover);
            audio.path = QStringLiteral("/a/song.m4a");
            QCOMPARE(Commands::trimExtension(audio, fast), QStringLiteral("m4a"));
            QVERIFY(Commands::merge({audio, audio}, fastMerge, QStringLiteral("m4a"), QStringLiteral("l.txt")).notes.isEmpty());
        }
    }

    void matroskaCopyHelpers()
    {
        // MPEG-PS and AVI can leave B-frames without timestamps, which Matroska refuses.
        MediaInfo mod = placeholderAt(QStringLiteral("/v/a.mod"));
        mod.formatName = QStringLiteral("mpeg");
        TrimOptions fast;
        fast.end = 10;
        VERIFY_RUN(Commands::trim(mod, fast).args, "-fflags +genpts");
        const CommandResult merged = Commands::merge({mod, mod}, MergeOptions(), QStringLiteral("mkv"), QStringLiteral("l.txt"));
        VERIFY_RUN(merged.args, "-fflags +genpts -f concat");
        ConvertSettings s;
        s.container = QStringLiteral("mkv");
        s.videoEncoder = QStringLiteral("copy");
        s.audioEncoder = QStringLiteral("copy");
        VERIFY_RUN(Commands::convert(mod, s).args, "-fflags +genpts");
        QVERIFY(!Commands::convert(MediaInfo::placeholder(), s).args.contains(QStringLiteral("-fflags")));
        MediaInfo mp4 = placeholderAt(QStringLiteral("/v/a.mp4"));
        mp4.formatName = QStringLiteral("mov,mp4,m4a,3gp,3g2,mj2");
        QVERIFY(!Commands::trim(mp4, fast).args.contains(QStringLiteral("-fflags")));

        // LPCM in a fallback MKV is stored as FLAC.
        MediaInfo lpcm = withAudio({audioStream(0, QStringLiteral("pcm_dvd"))});
        lpcm.path = QStringLiteral("/v/a.vro");
        lpcm.formatName = QStringLiteral("mpeg");
        VERIFY_RUN(Commands::trim(lpcm, fast).args, "-c copy -c:a:0 flac");
        VERIFY_RUN(Commands::merge({lpcm, lpcm}, MergeOptions(), QStringLiteral("mkv"), QStringLiteral("l.txt")).args,
                   "-c:a:0 flac");

        // RealMedia codecs that Matroska can't hold are refused with a clear reason.
        MediaInfo real = placeholderAt(QStringLiteral("/v/a.rmvb"));
        real.streams[0].codec = QStringLiteral("rv30");
        QVERIFY(!Commands::trim(real, fast).ok());
        QVERIFY(!Commands::merge({real, real}, MergeOptions(), QStringLiteral("mkv"), QStringLiteral("l.txt")).ok());
        QVERIFY(!Commands::convert(real, s).ok());
        real.path = QStringLiteral("/v/a.rm");
        QVERIFY(Commands::trim(real, fast).ok());   // staying in RealMedia is fine
    }

    void trimPrecise()
    {
        const MediaInfo input = placeholderAt(QStringLiteral("clip.mp4"));
        TrimOptions options;
        options.start = 5;
        options.end = 15;
        options.reencode = true;
        options.quality = 0;
        const CommandResult result = Commands::trim(input, options);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.args.mid(0, 6), words("-ss 5 -t 10 -i clip.mp4"));
        VERIFY_RUN(result.args, "-c:v libx264");
        VERIFY_RUN(result.args, "-crf 18");
        VERIFY_RUN(result.args, "-c:a aac -b:a 160k");
        QCOMPARE(result.duration, 10.0);

        // An audio file is cut with its own format's encoder.
        MediaInfo song = withoutVideo();
        song.path = QStringLiteral("song.mp3");
        options.quality = 1;
        const CommandResult audio = Commands::trim(song, options);
        QVERIFY2(audio.ok(), qPrintable(audio.error));
        QCOMPARE(audio.args, words("-ss 5 -t 10 -i song.mp3 -map 0:a:0 -c:a libmp3lame -b:a 192k"));
    }

    // --- GIF ---

    void gifDefaults()
    {
        GifOptions options;
        options.start = 2;
        options.end = 5;
        const CommandResult result = Commands::gif(MediaInfo::placeholder(), options);
        QVERIFY2(result.ok(), qPrintable(result.error));
        const QString graph = QStringLiteral(
            "[0:v:0]fps=15,scale=480:-1:flags=lanczos,split[a][b];[a]palettegen=stats_mode=diff[p];"
            "[b][p]paletteuse=dither=sierra2_4a");
        QCOMPARE(result.args,
                 (QStringList{"-ss", "2", "-t", "3", "-i", "input.mkv", "-filter_complex", graph, "-loop", "0"}));
        QCOMPARE(result.duration, 3.0);
    }

    void gifOptions()
    {
        GifOptions options;
        options.start = 2;
        options.end = 5;

        // Never upscale.
        CommandResult result = Commands::gif(withVideoSize(320, 240), options);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QVERIFY2(!valueOf(result.args, "-filter_complex").contains(QStringLiteral("scale")), shown(result.args));
        QVERIFY(valueOf(result.args, "-filter_complex").startsWith(QStringLiteral("[0:v:0]fps=15,split[a][b];")));

        options.width = 0;
        result = Commands::gif(MediaInfo::placeholder(), options);
        QVERIFY(!valueOf(result.args, "-filter_complex").contains(QStringLiteral("scale")));
        options.width = 480;

        options.loop = false;
        result = Commands::gif(MediaInfo::placeholder(), options);
        QCOMPARE(result.args.mid(result.args.size() - 2), words("-loop -1"));
        options.loop = true;

        options.dither = QStringLiteral("bayer");
        result = Commands::gif(MediaInfo::placeholder(), options);
        QVERIFY(valueOf(result.args, "-filter_complex").endsWith(QStringLiteral("[b][p]paletteuse=dither=bayer:bayer_scale=3")));
        options.dither = QStringLiteral("none");
        result = Commands::gif(MediaInfo::placeholder(), options);
        QVERIFY(valueOf(result.args, "-filter_complex").endsWith(QStringLiteral("[b][p]paletteuse=dither=none")));
        options.dither = QStringLiteral("sierra2_4a");

        options.fps = 24;
        result = Commands::gif(MediaInfo::placeholder(), options);
        QVERIFY(valueOf(result.args, "-filter_complex").startsWith(QStringLiteral("[0:v:0]fps=24,")));

        // To the end of the file: no -t.
        options.end = 60;
        result = Commands::gif(MediaInfo::placeholder(), options);
        QVERIFY(!result.args.contains(QStringLiteral("-t")));
        QCOMPARE(result.duration, 58.0);
    }

    void gifErrors()
    {
        GifOptions options;
        options.start = 2;
        options.end = 5;
        CommandResult result = Commands::gif(withoutVideo(), options);
        QVERIFY(!result.ok());
        QVERIFY(result.args.isEmpty());
        QVERIFY(!Commands::gif(MediaInfo(), options).ok());

        options.end = 2;
        QVERIFY(!Commands::gif(MediaInfo::placeholder(), options).ok());
        options.start = 61;
        options.end = 65;
        QVERIFY(!Commands::gif(MediaInfo::placeholder(), options).ok());
    }

    void gifSize()
    {
        GifOptions options;
        options.width = 480;
        QCOMPARE(Commands::gifSize(MediaInfo::placeholder(), options), QSize(480, 270));
        QCOMPARE(Commands::gifSize(withVideoSize(320, 240), options), QSize(320, 240));
        options.width = 0;
        QCOMPARE(Commands::gifSize(MediaInfo::placeholder(), options), QSize(1920, 1080));
        QVERIFY(!Commands::gifSize(withoutVideo(), options).isValid());
    }

    void gifMakesPixelsSquare()
    {
        // GIF viewers ignore the pixel shape, so an anamorphic 16:9 frame is unsqueezed.
        MediaInfo anamorphic = withVideoSize(720, 576);
        anamorphic.streams[0].sarNum = 64;
        anamorphic.streams[0].sarDen = 45;
        GifOptions options;
        options.start = 0;
        options.end = 2;
        options.width = 480;
        QCOMPARE(Commands::gifSize(anamorphic, options), QSize(480, 270));
        QString graph = valueOf(Commands::gif(anamorphic, options).args, "-filter_complex");
        QVERIFY2(graph.contains(QStringLiteral("setsar=1,fps=15,scale=480:-1")), qPrintable(graph));

        // Wider than the stored 720 once made square, so the width limit still applies.
        options.width = 800;
        QCOMPARE(Commands::gifSize(anamorphic, options), QSize(800, 450));
        graph = valueOf(Commands::gif(anamorphic, options).args, "-filter_complex");
        QVERIFY2(graph.contains(QStringLiteral("scale=800:-1")), qPrintable(graph));

        options.width = 0;
        QCOMPARE(Commands::gifSize(anamorphic, options), QSize(1024, 576));
        graph = valueOf(Commands::gif(anamorphic, options).args, "-filter_complex");
        QVERIFY2(graph.contains(QStringLiteral("setsar=1,fps=15,split")), qPrintable(graph));

        // Square pixels need no extra step.
        graph = valueOf(Commands::gif(MediaInfo::placeholder(), options).args, "-filter_complex");
        QVERIFY2(!graph.contains(QStringLiteral("setsar")), qPrintable(graph));
    }

    // --- Extract audio ---

    void extractAudioCopy()
    {
        MediaInfo input = withAudio({audioStream(0, QStringLiteral("aac")), audioStream(1, QStringLiteral("aac"))});
        input.path = QStringLiteral("/v/two tracks.mkv");
        ExtractAudioOptions options;
        options.track = 1;
        QCOMPARE(options.format, QStringLiteral("copy"));
        const CommandResult result = Commands::extractAudio(input, options);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.args,
                 (QStringList{"-i", "/v/two tracks.mkv", "-map", "0:a:1", "-c:a", "copy", "-movflags", "+faststart"}));
        QCOMPARE(Commands::extractAudioExtension(input, options), QStringLiteral("m4a"));
        QCOMPARE(result.duration, 60.0);
    }

    void extractAudioEncode()
    {
        ExtractAudioOptions options;
        options.format = QStringLiteral("mp3");
        options.bitrateKbps = 192;
        CommandResult result = Commands::extractAudio(MediaInfo::placeholder(), options);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.args, words("-i input.mkv -map 0:a:0 -c:a libmp3lame -b:a 192k"));
        QVERIFY(!result.args.contains(QStringLiteral("-movflags")));
        QCOMPARE(Commands::extractAudioExtension(MediaInfo::placeholder(), options), QStringLiteral("mp3"));

        options.format = QStringLiteral("flac");
        result = Commands::extractAudio(MediaInfo::placeholder(), options);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QVERIFY(!result.args.contains(QStringLiteral("-b:a")));
        VERIFY_RUN(result.args, "-c:a flac");

        options.format = QStringLiteral("m4a");
        options.bitrateKbps = 128;
        result = Commands::extractAudio(MediaInfo::placeholder(), options);
        QCOMPARE(result.args, words("-i input.mkv -map 0:a:0 -c:a aac -b:a 128k -movflags +faststart"));

        // Opus needs the layout fix here as well.
        options.format = QStringLiteral("opus");
        const MediaInfo surround = withAudio({audioStream(0, QStringLiteral("ac3"), 6, QStringLiteral("5.1(side)"))});
        result = Commands::extractAudio(surround, options);
        QCOMPARE(result.args, words("-i input.mkv -map 0:a:0 -c:a libopus -b:a 128k -filter:a:0 aformat=channel_layouts=5.1"));

        options.format = QStringLiteral("mp4");   // not an audio format
        QVERIFY(!Commands::extractAudio(MediaInfo::placeholder(), options).ok());
    }

    void extractAudioEdgeCases()
    {
        const MediaInfo dts = withAudio({audioStream(0, QStringLiteral("dts"), 6, QStringLiteral("5.1(side)"))});
        ExtractAudioOptions options;
        QCOMPARE(Commands::extractAudioExtension(dts, options), QStringLiteral("mka"));
        const CommandResult copy = Commands::extractAudio(dts, options);
        QCOMPARE(copy.args, words("-i input.mkv -map 0:a:0 -c:a copy"));

        options.track = 1;
        CommandResult result = Commands::extractAudio(MediaInfo::placeholder(), options);
        QVERIFY(!result.ok());
        QVERIFY(result.args.isEmpty());
        options.track = -1;
        QVERIFY(!Commands::extractAudio(MediaInfo::placeholder(), options).ok());

        options.track = 0;
        result = Commands::extractAudio(withoutAudio(), options);
        QVERIFY(!result.ok());
        QVERIFY(result.args.isEmpty());
        QVERIFY(!Commands::extractAudio(MediaInfo(), options).ok());
    }

    // --- Merge ---

    void mergeCheck()
    {
        const MediaInfo a = placeholderAt(QStringLiteral("/m/a.mp4"));
        const MediaInfo b = placeholderAt(QStringLiteral("/m/b.mp4"));
        MergeCheck check = Commands::mergeCheck({a, b});
        QVERIFY(check.compatible);
        QVERIFY(check.reason.isEmpty());
        QVERIFY(Commands::mergeCheck({a}).compatible);
        QVERIFY(Commands::mergeCheck({}).compatible);

        MediaInfo small = b;
        small.streams[0].width = 1280;
        small.streams[0].height = 720;
        check = Commands::mergeCheck({a, small});
        QVERIFY(!check.compatible);
        QVERIFY2(check.reason.contains(QStringLiteral("Resolution")), qPrintable(check.reason));
        QVERIFY2(check.reason.contains(QStringLiteral("1920×1080")), qPrintable(check.reason));
        QVERIFY2(check.reason.contains(QStringLiteral("1280×720")), qPrintable(check.reason));
        // The odd one out is found wherever it is in the list.
        QVERIFY(!Commands::mergeCheck({a, b, small}).compatible);

        MediaInfo silent = b;
        silent.streams.removeLast();
        check = Commands::mergeCheck({a, silent});
        QVERIFY(!check.compatible);
        QVERIFY(!check.reason.isEmpty());
        QVERIFY(!Commands::mergeCheck({silent, a}).compatible);

        MediaInfo other = b;
        other.streams[0].codec = QStringLiteral("hevc");
        QVERIFY(!Commands::mergeCheck({a, other}).compatible);
        other = b;
        other.streams[0].frameRate = 25;
        QVERIFY(!Commands::mergeCheck({a, other}).compatible);
        other = b;
        other.streams[1].sampleRate = 44100;
        QVERIFY(!Commands::mergeCheck({a, other}).compatible);
        other = b;
        other.streams[1].channels = 1;
        QVERIFY(!Commands::mergeCheck({a, other}).compatible);
    }

    void mergeCheckComparesTrackLayout()
    {
        const MediaInfo a = placeholderAt(QStringLiteral("/m/a.mp4"));
        auto verifyMismatch = [&a](const MediaInfo& other) {
            const MergeCheck forward = Commands::mergeCheck({a, other});
            const MergeCheck backward = Commands::mergeCheck({other, a});
            return !forward.compatible && !forward.reason.isEmpty()
                && !backward.compatible && !backward.reason.isEmpty();
        };

        MediaInfo swapped = placeholderAt(QStringLiteral("/m/b.mp4"));
        swapped.streams.swapItemsAt(0, 1);
        QVERIFY(verifyMismatch(swapped));

        // A subtitle track ahead of the audio shifts the audio to another position.
        MediaInfo subtitleFirst = placeholderAt(QStringLiteral("/m/b.mkv"));
        subtitleFirst.streams.insert(1, subtitleStream(0, QStringLiteral("subrip")));
        QVERIFY(verifyMismatch(subtitleFirst));

        // A second audio track in another codec or shape can't share one output track.
        MediaInfo twoAac = a;
        twoAac.streams.append(audioStream(1, QStringLiteral("aac")));
        MediaInfo aacOpus = a;
        aacOpus.streams.append(audioStream(1, QStringLiteral("opus")));
        QVERIFY(!Commands::mergeCheck({twoAac, aacOpus}).compatible);
        MediaInfo aacSurround = a;
        aacSurround.streams.append(audioStream(1, QStringLiteral("aac"), 6, QStringLiteral("5.1")));
        QVERIFY(!Commands::mergeCheck({twoAac, aacSurround}).compatible);

        // Extra streams after the shared ones are harmless, in either order.
        MediaInfo trailingSubtitle = a;
        trailingSubtitle.streams.append(subtitleStream(0, QStringLiteral("subrip")));
        QVERIFY(Commands::mergeCheck({a, trailingSubtitle}).compatible);
        QVERIFY(Commands::mergeCheck({trailingSubtitle, a}).compatible);
        MediaInfo trailingCover = a;
        StreamInfo cover;
        cover.type = StreamInfo::Type::Video;
        cover.typeIndex = 1;
        cover.codec = QStringLiteral("mjpeg");
        cover.attachedPicture = true;
        trailingCover.streams.append(cover);
        QVERIFY(Commands::mergeCheck({a, trailingCover}).compatible);
        QVERIFY(Commands::mergeCheck({trailingCover, a}).compatible);

        // Covers in different picture formats: a stream copy keeps the first one.
        MediaInfo pngSong = withAudio({audioStream(0, QStringLiteral("mp3"))});
        pngSong.streams.removeFirst();
        pngSong.path = QStringLiteral("/a/one.mp3");
        cover.typeIndex = 0;
        cover.codec = QStringLiteral("png");
        pngSong.streams.append(cover);
        MediaInfo jpegSong = pngSong;
        jpegSong.path = QStringLiteral("/a/two.mp3");
        jpegSong.streams[1].codec = QStringLiteral("mjpeg");
        QVERIFY(Commands::mergeCheck({pngSong, jpegSong}).compatible);
        QVERIFY(Commands::mergeCheck({jpegSong, pngSong}).compatible);
        // A cover never lines up with a real video track.
        MediaInfo realVideo = jpegSong;
        realVideo.streams[1].attachedPicture = false;
        QVERIFY(!Commands::mergeCheck({pngSong, realVideo}).compatible);
    }

    void mergeCheckComparesRotationAndPixelShape()
    {
        const MediaInfo a = placeholderAt(QStringLiteral("/m/a.mp4"));
        MediaInfo rotated = a;
        rotated.streams[0].rotation = 90;
        MergeCheck check = Commands::mergeCheck({a, rotated});
        QVERIFY(!check.compatible);
        QVERIFY2(check.reason.contains(QStringLiteral("Rotation")), qPrintable(check.reason));
        QVERIFY(!Commands::mergeCheck({rotated, a}).compatible);

        // The same turn written differently is the same turn.
        MediaInfo r180 = a, rMinus180 = a, r270 = a, rMinus90 = a;
        r180.streams[0].rotation = 180;
        rMinus180.streams[0].rotation = -180;
        r270.streams[0].rotation = 270;
        rMinus90.streams[0].rotation = -90;
        QVERIFY(Commands::mergeCheck({r180, rMinus180}).compatible);
        QVERIFY(Commands::mergeCheck({r270, rMinus90}).compatible);

        MediaInfo anamorphic = a;
        anamorphic.streams[0].sarNum = 4;
        anamorphic.streams[0].sarDen = 3;
        check = Commands::mergeCheck({a, anamorphic});
        QVERIFY(!check.compatible);
        QVERIFY2(check.reason.contains(QStringLiteral("aspect")), qPrintable(check.reason));
        QVERIFY(!Commands::mergeCheck({anamorphic, a}).compatible);
        QVERIFY(Commands::mergeCheck({anamorphic, anamorphic}).compatible);
    }

    void sampleAspectIsParsed()
    {
        auto parsed = [](const char* sar) {
            QByteArray json = "{\"format\":{\"format_name\":\"mov\",\"duration\":\"1\"},\"streams\":[{"
                              "\"index\":0,\"codec_type\":\"video\",\"codec_name\":\"h264\","
                              "\"width\":720,\"height\":576";
            if (sar)
                json += QByteArray(",\"sample_aspect_ratio\":\"") + sar + '"';
            json += "}]}";
            return *MediaInfo::fromJson(json, QStringLiteral("x.mp4")).primaryVideo();
        };
        QCOMPARE(parsed("64:45").sarNum, 64);
        QCOMPARE(parsed("64:45").sarDen, 45);
        QCOMPARE(parsed("64:45").squarePixelSize(), QSize(1024, 576));
        for (const char* unset : {"N/A", "0:1", "", "1:0"}) {
            QVERIFY2(parsed(unset).squarePixels(), unset);
            QCOMPARE(parsed(unset).squarePixelSize(), QSize(720, 576));
        }
        QVERIFY(parsed(nullptr).squarePixels());

        // Narrow pixels stretch the height instead, so no detail is thrown away.
        StreamInfo ntsc = parsed("8:9");
        ntsc.width = 720;
        ntsc.height = 480;
        QCOMPARE(ntsc.squarePixelSize(), QSize(720, 540));

        // Rounded to an even size, as the square-pixel filter rounds it:
        // 720 × 40/33 = 872.7 becomes 872, not 873.
        StreamInfo wide = parsed("40:33");
        wide.width = 720;
        wide.height = 480;
        QCOMPARE(wide.squarePixelSize(), QSize(872, 480));
        StreamInfo narrow = parsed("33:40");
        narrow.width = 720;
        narrow.height = 481;
        QCOMPARE(narrow.squarePixelSize(), QSize(720, 584));   // 481 × 40/33 = 583.0

        // A quarter turn swaps which side the pixel shape applies to.
        StreamInfo turned = parsed("64:45");
        turned.rotation = 90;
        QCOMPARE(turned.squarePixelSize(), QSize(576, 1024));
    }

    void mergeReencodeUsesDisplayShape()
    {
        MediaInfo anamorphic = placeholderAt(QStringLiteral("/m/dvd.mkv"));
        anamorphic.streams[0].width = 720;
        anamorphic.streams[0].height = 576;
        anamorphic.streams[0].sarNum = 64;
        anamorphic.streams[0].sarDen = 45;
        const MediaInfo plain = placeholderAt(QStringLiteral("/m/b.mkv"));
        MergeOptions options;
        options.reencode = true;

        // The first clip's shape sets the frame, and non-square clips are made square first.
        CommandResult result = Commands::merge({anamorphic, plain}, options, QStringLiteral("mkv"), QString());
        QVERIFY2(result.ok(), qPrintable(result.error));
        QString graph = valueOf(result.args, "-filter_complex");
        QVERIFY2(graph.contains(QStringLiteral("scale=1024:576:force_original_aspect_ratio=decrease")), qPrintable(graph));
        QVERIFY2(graph.contains(QStringLiteral("[0:v:0]scale='if(gte(sar,1),round(iw*sar/2)*2,iw)'")), qPrintable(graph));
        QVERIFY2(!graph.contains(QStringLiteral("[1:v:0]scale='if")), qPrintable(graph));

        result = Commands::merge({plain, anamorphic}, options, QStringLiteral("mkv"), QString());
        graph = valueOf(result.args, "-filter_complex");
        QVERIFY2(graph.contains(QStringLiteral("scale=1920:1080:force_original_aspect_ratio=decrease")), qPrintable(graph));
        QVERIFY2(graph.contains(QStringLiteral("[1:v:0]scale='if(gte(sar,1)")), qPrintable(graph));
    }

    void concatList()
    {
        QCOMPARE(Commands::concatList({QStringLiteral("/a/it's.mp4")}),
                 QStringLiteral("ffconcat version 1.0\nfile '/a/it'\\''s.mp4'\n"));
        QCOMPARE(Commands::concatList({QStringLiteral("/a/one.mp4"), QStringLiteral("/b/100%1 two [x].mp4")}),
                 QStringLiteral("ffconcat version 1.0\nfile '/a/one.mp4'\nfile '/b/100%1 two [x].mp4'\n"));
        QCOMPARE(Commands::concatList({}), QStringLiteral("ffconcat version 1.0\n"));
    }

    void mergeFast()
    {
        const QList<MediaInfo> inputs = {placeholderAt(QStringLiteral("/m/a.mp4")), placeholderAt(QStringLiteral("/m/b.mp4"))};
        CommandResult result = Commands::merge(inputs, MergeOptions(), QStringLiteral("mp4"), QStringLiteral("/tmp/list.txt"));
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.args, words("-f concat -safe 0 -i /tmp/list.txt -map 0:v? -map 0:a? -c copy -movflags +faststart"));
        QCOMPARE(result.duration, 120.0);

        result = Commands::merge(inputs, MergeOptions(), QStringLiteral("mkv"), QStringLiteral("/tmp/my list %1.txt"));
        QCOMPARE(result.args,
                 (QStringList{"-f", "concat", "-safe", "0", "-i", "/tmp/my list %1.txt", "-map", "0:v?", "-map", "0:a?",
                              "-c", "copy"}));
    }

    void mergeReencode()
    {
        MediaInfo first = placeholderAt(QStringLiteral("/m/one.mp4"));
        first.streams[0].width = 1280;
        first.streams[0].height = 720;
        first.streams[0].frameRateRational = QStringLiteral("30/1");
        MediaInfo second = placeholderAt(QStringLiteral("/m/two %1.mp4"));
        second.streams[0].width = 640;
        second.streams[0].height = 480;
        second.streams.removeLast();
        second.duration = 4;
        QVERIFY(first.hasAudio() && !second.hasAudio());

        MergeOptions options;
        options.reencode = true;
        options.quality = 1;
        const CommandResult result = Commands::merge({first, second}, options, QStringLiteral("mp4"), QString());
        QVERIFY2(result.ok(), qPrintable(result.error));

        const QString graph = QStringLiteral(
            "[0:v:0]scale=1280:720:force_original_aspect_ratio=decrease,pad=1280:720:(ow-iw)/2:(oh-ih)/2,"
            "setsar=1,fps=30/1,format=yuv420p[v0];"
            "[0:a:0]aformat=sample_fmts=fltp:sample_rates=48000:channel_layouts=stereo[a0];"
            "[1:v:0]scale=1280:720:force_original_aspect_ratio=decrease,pad=1280:720:(ow-iw)/2:(oh-ih)/2,"
            "setsar=1,fps=30/1,format=yuv420p[v1];"
            "anullsrc=r=48000:cl=stereo,atrim=duration=4[a1];"
            "[v0][a0][v1][a1]concat=n=2:v=1:a=1[v][a]");
        QCOMPARE(valueOf(result.args, "-filter_complex"), graph);
        QCOMPARE(result.args.mid(0, 5), (QStringList{"-i", "/m/one.mp4", "-i", "/m/two %1.mp4", "-filter_complex"}));
        VERIFY_RUN(result.args, "-map [v]");
        VERIFY_RUN(result.args, "-map [a]");
        VERIFY_RUN(result.args, "-c:v libx264");
        VERIFY_RUN(result.args, "-crf 23");
        VERIFY_RUN(result.args, "-c:a aac");
        QCOMPARE(result.args.mid(result.args.size() - 2), words("-movflags +faststart"));
        QCOMPARE(result.duration, 64.0);
    }

    void mergeReencodeVariants()
    {
        MergeOptions options;
        options.reencode = true;

        // No sound anywhere: a video-only concat.
        MediaInfo a = withoutAudio();
        a.path = QStringLiteral("a.mkv");
        MediaInfo b = withoutAudio();
        b.path = QStringLiteral("b.mkv");
        CommandResult result = Commands::merge({a, b}, options, QStringLiteral("mkv"), QString());
        QVERIFY2(result.ok(), qPrintable(result.error));
        QVERIFY(valueOf(result.args, "-filter_complex").endsWith(QStringLiteral("[v0][v1]concat=n=2:v=1:a=0[v]")));
        QCOMPARE(mapTargets(result.args), words("[v]"));
        QVERIFY(!result.args.contains(QStringLiteral("-c:a")));

        // Audio files into an audio format.
        MediaInfo s1 = withoutVideo();
        s1.path = QStringLiteral("1.mp3");
        MediaInfo s2 = withoutVideo();
        s2.path = QStringLiteral("2.mp3");
        result = Commands::merge({s1, s2}, options, QStringLiteral("mp3"), QString());
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.args,
                 (QStringList{"-i", "1.mp3", "-i", "2.mp3", "-filter_complex",
                              "[0:a:0]aformat=sample_fmts=fltp:sample_rates=48000:channel_layouts=stereo[a0];"
                              "[1:a:0]aformat=sample_fmts=fltp:sample_rates=48000:channel_layouts=stereo[a1];"
                              "[a0][a1]concat=n=2:v=0:a=1[a]",
                              "-map", "[a]", "-c:a", "libmp3lame", "-b:a", "192k"}));

        // Silence can only be generated for a known length.
        MediaInfo unknown = withoutAudio();
        unknown.duration = 0;
        QVERIFY(!Commands::merge({MediaInfo::placeholder(), unknown}, options, QStringLiteral("mp4"), QString()).ok());

        QVERIFY(!Commands::merge({a, b}, options, QStringLiteral("avi"), QString()).ok());
    }

    void mergeErrors()
    {
        const MediaInfo video = placeholderAt(QStringLiteral("/m/a.mp4"));
        MediaInfo audioOnly = withoutVideo();
        audioOnly.path = QStringLiteral("/m/b.m4a");
        MergeOptions fast;
        MergeOptions reencode;
        reencode.reencode = true;

        CommandResult result = Commands::merge({video}, fast, QStringLiteral("mp4"), QStringLiteral("/tmp/list.txt"));
        QVERIFY(!result.ok());
        QVERIFY(result.args.isEmpty());
        QVERIFY(!Commands::merge({video}, reencode, QStringLiteral("mp4"), QString()).ok());
        QVERIFY(!Commands::merge({}, fast, QStringLiteral("mp4"), QStringLiteral("/tmp/list.txt")).ok());

        result = Commands::merge({video, audioOnly}, reencode, QStringLiteral("mp4"), QString());
        QVERIFY(!result.ok());
        QVERIFY(result.args.isEmpty());

        QVERIFY(!Commands::merge({video, MediaInfo()}, fast, QStringLiteral("mp4"), QStringLiteral("/tmp/list.txt")).ok());
    }

    void mergeExtension()
    {
        MergeOptions fast;
        MergeOptions reencode;
        reencode.reencode = true;
        const QList<MediaInfo> avi = {placeholderAt(QStringLiteral("/m/a.avi")), placeholderAt(QStringLiteral("/m/b.mp4"))};
        QCOMPARE(Commands::mergeExtension(avi, fast), QStringLiteral("avi"));
        QCOMPARE(Commands::mergeExtension(avi, reencode), QStringLiteral("mp4"));
        const QList<MediaInfo> mkv = {placeholderAt(QStringLiteral("/m/a.mkv")), placeholderAt(QStringLiteral("/m/b.mp4"))};
        QCOMPARE(Commands::mergeExtension(mkv, fast), QStringLiteral("mkv"));
        QCOMPARE(Commands::mergeExtension(mkv, reencode), QStringLiteral("mkv"));
        QCOMPARE(Commands::mergeExtension({}, fast), QStringLiteral("mp4"));
    }
};

// ---------------------------------------------------------------------------

// FLAC keeps its length in a header that stream copying does not update.
class FlacLengthTest : public QObject {
    Q_OBJECT

    static MediaInfo flacFile()
    {
        MediaInfo info = MediaInfo::placeholder();
        info.path = QStringLiteral("/music/song.flac");
        info.streams.removeFirst();   // sound only
        info.streams.first().index = 0;
        info.streams.first().codec = QStringLiteral("flac");
        return info;
    }

private slots:
    void fastTrimEncodesFlacAgain()
    {
        TrimOptions options;
        options.start = 5;
        options.end = 15;
        const CommandResult result = Commands::trim(flacFile(), options);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.args, (QStringList{"-ss", "5", "-t", "10", "-i", "/music/song.flac", "-map", "0:v?",
                                           "-map", "0:a?", "-c", "copy", "-c:a", "flac"}));
        QCOMPARE(result.notes.size(), 1);
    }

    void fastMergeEncodesFlacAgain()
    {
        const CommandResult result = Commands::merge({flacFile(), flacFile()}, MergeOptions(),
                                                     QStringLiteral("flac"), QStringLiteral("/tmp/list.txt"));
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.args.mid(result.args.size() - 4), (QStringList{"-c", "copy", "-c:a", "flac"}));
        // Other formats are still copied untouched.
        const CommandResult mkv = Commands::merge({MediaInfo::placeholder(), MediaInfo::placeholder()},
                                                  MergeOptions(), QStringLiteral("mkv"), QStringLiteral("/tmp/list.txt"));
        QCOMPARE(mkv.args.mid(mkv.args.size() - 2), (QStringList{"-c", "copy"}));
        QVERIFY(mkv.notes.isEmpty());
    }

    void convertCopiesFlacUnlessItIsTrimmed()
    {
        ConvertSettings settings;
        settings.container = QStringLiteral("flac");
        settings.audioEncoder = QStringLiteral("copy");
        CommandResult result = Commands::convert(flacFile(), settings);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.args.mid(result.args.size() - 2), (QStringList{"-c:a", "copy"}));

        settings.trimEndEnabled = true;
        settings.trimEnd = 20;
        result = Commands::convert(flacFile(), settings);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.args.mid(result.args.size() - 2), (QStringList{"-c:a", "flac"}));
        QCOMPARE(result.notes.size(), 1);
    }
};

class SubtitleCommandTest : public QObject {
    Q_OBJECT
private slots:
    void escapeFilterValue()
    {
        const QString raw = QString::fromUtf8(R"(/tmp/we'ird [dir], x=1; 50%/su:b's [1], \ok.srt)");
        const QString escaped = QString::fromUtf8(R"(/tmp/we\\\'ird \[dir\]\, x=1\; 50%/su\\:b\\\'s \[1\]\, \\\\ok.srt)");
        QCOMPARE(Commands::escapeFilterValue(raw), escaped);
        QCOMPARE(Commands::escapeFilterValue(QStringLiteral("/plain/path %1.srt")), QStringLiteral("/plain/path %1.srt"));
        QCOMPARE(Commands::escapeFilterValue(QString()), QString());
    }

    void subtitleFilter()
    {
        const MediaInfo video = placeholderAt(QStringLiteral("/v/a.mkv"));
        SubtitleOptions options;
        options.subtitleFile = QStringLiteral("/x/y.srt");
        QCOMPARE(Commands::subtitleFilter(video, options), QStringLiteral("subtitles=filename=/x/y.srt"));

        options.fontSize = 28;
        options.top = true;
        QCOMPARE(Commands::subtitleFilter(video, options),
                 QString::fromUtf8(R"(subtitles=filename=/x/y.srt:force_style=FontSize=28\,Alignment=6)"));

        options.top = false;
        QCOMPARE(Commands::subtitleFilter(video, options),
                 QStringLiteral("subtitles=filename=/x/y.srt:force_style=FontSize=28"));

        options = SubtitleOptions();
        options.fromFile = false;
        options.track = 1;
        QCOMPARE(Commands::subtitleFilter(video, options), QStringLiteral("subtitles=filename=/v/a.mkv:si=1"));

        options = SubtitleOptions();
        options.subtitleFile = QString::fromUtf8(R"(/s/it's: 100%1 [final].srt)");
        QCOMPARE(Commands::subtitleFilter(video, options),
                 QString::fromUtf8(R"(subtitles=filename=/s/it\\\'s\\: 100%1 \[final\].srt)"));
    }

    void addTrack()
    {
        const MediaInfo video = withSubtitles({"mov_text"}, QStringLiteral("/v/a.mp4"));
        SubtitleOptions options;
        options.action = SubtitleOptions::Action::AddTrack;
        options.subtitleFile = QStringLiteral("/s/b.srt");
        options.language = QStringLiteral("eng");
        options.makeDefault = true;
        CommandResult result = Commands::subtitles(video, options);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.args,
                 words("-i /v/a.mp4 -i /s/b.srt -map 0:v? -map 0:a? -map 0:s:0 -map 1:0 -c copy -c:s:1 mov_text "
                       "-metadata:s:s:1 language=eng -disposition:s 0 -disposition:s:1 default -movflags +faststart"));
        QCOMPARE(result.duration, 60.0);

        options.makeDefault = false;
        options.language = QStringLiteral("  ");
        result = Commands::subtitles(video, options);
        QCOMPARE(result.args,
                 words("-i /v/a.mp4 -i /s/b.srt -map 0:v? -map 0:a? -map 0:s:0 -map 1:0 -c copy -c:s:1 mov_text "
                       "-movflags +faststart"));
    }

    void addTrackCodec_data()
    {
        QTest::addColumn<QString>("video");
        QTest::addColumn<QString>("file");
        QTest::addColumn<QString>("codec");
        QTest::newRow("mkv + ass") << "/v/a.mkv" << "/s/b.ass" << "ass";
        QTest::newRow("mkv + ssa") << "/v/a.mkv" << "/s/b.SSA" << "ass";
        QTest::newRow("mkv + srt") << "/v/a.mkv" << "/s/b.srt" << "srt";
        QTest::newRow("webm + srt") << "/v/a.webm" << "/s/b.srt" << "webvtt";
        QTest::newRow("mp4 + ass") << "/v/a.mp4" << "/s/b.ass" << "mov_text";
        QTest::newRow("mov + srt") << "/v/a.mov" << "/s/b.srt" << "mov_text";
        QTest::newRow("avi + srt (saved as mkv)") << "/v/a.avi" << "/s/b.srt" << "srt";
    }

    void addTrackCodec()
    {
        QFETCH(QString, video);
        QFETCH(QString, file);
        QFETCH(QString, codec);
        SubtitleOptions options;
        options.action = SubtitleOptions::Action::AddTrack;
        options.subtitleFile = file;
        const CommandResult result = Commands::subtitles(placeholderAt(video), options);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(valueOf(result.args, "-c:s:0"), codec);
        VERIFY_RUN(result.args, "-map 1:0 -c copy -c:s:0");
        VERIFY_RUN(result.args, "-metadata:s:s:0 language=eng -disposition:s 0 -disposition:s:0 default");
    }

    void addTrackConvertsExistingTracks()
    {
        // MP4 text and Blu-ray subtitles going into Matroska, next to a new file.
        const MediaInfo video = withSubtitles({"mov_text", "hdmv_pgs_subtitle"}, QStringLiteral("/v/a.mkv"));
        SubtitleOptions options;
        options.action = SubtitleOptions::Action::AddTrack;
        options.subtitleFile = QStringLiteral("/s/b.srt");
        const CommandResult result = Commands::subtitles(video, options);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(mapTargets(result.args), words("0:v? 0:a? 0:s:0 0:s:1 1:0"));
        VERIFY_RUN(result.args, "-c copy -c:s:0 srt -c:s:2 srt");
        QVERIFY(!result.args.contains(QStringLiteral("-movflags")));
    }

    void extract()
    {
        SubtitleOptions options;
        options.action = SubtitleOptions::Action::Extract;
        options.track = 0;

        MediaInfo video = withSubtitles({"subrip"}, QStringLiteral("/v/my film.mkv"));
        CommandResult result = Commands::subtitles(video, options);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.args, (QStringList{"-i", "/v/my film.mkv", "-map", "0:s:0"}));
        QCOMPARE(Commands::subtitleExtension(video, options), QStringLiteral("srt"));

        video = withSubtitles({"subrip", "ass", "hdmv_pgs_subtitle", "dvd_subtitle", "webvtt", "mov_text"});
        options.track = 1;
        result = Commands::subtitles(video, options);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.args, words("-i input.mkv -map 0:s:1"));
        QCOMPARE(Commands::subtitleExtension(video, options), QStringLiteral("ass"));

        options.track = 2;
        result = Commands::subtitles(video, options);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.args, words("-i input.mkv -map 0:s:2 -c:s copy"));
        QCOMPARE(Commands::subtitleExtension(video, options), QStringLiteral("sup"));

        options.track = 3;
        result = Commands::subtitles(video, options);
        QVERIFY(!result.ok());
        QVERIFY(result.args.isEmpty());

        options.track = 4;
        QCOMPARE(Commands::subtitleExtension(video, options), QStringLiteral("vtt"));
        options.track = 5;
        QCOMPARE(Commands::subtitleExtension(video, options), QStringLiteral("srt"));
        QVERIFY(Commands::subtitles(video, options).ok());

        options.track = 6;
        QVERIFY(!Commands::subtitles(video, options).ok());
        options.track = 0;
        QVERIFY(!Commands::subtitles(MediaInfo::placeholder(), options).ok());
    }

    void burnInErrors()
    {
        SubtitleOptions options;
        options.action = SubtitleOptions::Action::BurnIn;
        options.fromFile = true;
        CommandResult result = Commands::subtitles(MediaInfo::placeholder(), options);
        QVERIFY(!result.ok());
        QVERIFY(result.args.isEmpty());

        options.fromFile = false;
        result = Commands::subtitles(MediaInfo::placeholder(), options);
        QVERIFY(!result.ok());
        QVERIFY(result.args.isEmpty());

        options.track = 3;
        QVERIFY(!Commands::subtitles(withSubtitles({"subrip"}), options).ok());

        options.fromFile = true;
        options.subtitleFile = QStringLiteral("/s/b.srt");
        QVERIFY(!Commands::subtitles(withoutVideo(), options).ok());
        QVERIFY(!Commands::subtitles(MediaInfo(), options).ok());
    }

    void burnInFromFile()
    {
        SubtitleOptions options;
        options.subtitleFile = QStringLiteral("/s/b.srt");
        const CommandResult result = Commands::subtitles(MediaInfo::placeholder(), options);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.args,
                 words("-i input.mkv -map 0:v:0 -vf subtitles=filename=/s/b.srt -c:v libx264 -preset medium -crf 23 "
                       "-pix_fmt yuv420p -map 0:a -c:a copy"));
        QCOMPARE(result.duration, 60.0);

        // Audio the output container cannot hold is re-encoded.
        MediaInfo dts = withAudio({audioStream(0, QStringLiteral("dts"), 6, QStringLiteral("5.1(side)"))});
        dts.path = QStringLiteral("film.mp4");
        options.quality = 0;
        const CommandResult encoded = Commands::subtitles(dts, options);
        QCOMPARE(encoded.args,
                 words("-i film.mp4 -map 0:v:0 -vf subtitles=filename=/s/b.srt -c:v libx264 -preset medium -crf 18 "
                       "-pix_fmt yuv420p -map 0:a -c:a aac -b:a 160k -movflags +faststart"));
    }

    void burnInFromTrack()
    {
        SubtitleOptions options;
        options.fromFile = false;
        options.track = 1;
        options.fontSize = 30;
        const MediaInfo video = withSubtitles({"hdmv_pgs_subtitle", "subrip", "eia_608"}, QStringLiteral("/v/a b.mkv"));
        CommandResult result = Commands::subtitles(video, options);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(valueOf(result.args, "-vf"), QStringLiteral("subtitles=filename=/v/a b.mkv:si=1:force_style=FontSize=30"));
        VERIFY_RUN(result.args, "-map 0:v:0 -vf");

        // Picture subtitles are overlaid instead.
        options.track = 0;
        result = Commands::subtitles(video, options);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QVERIFY(!result.args.contains(QStringLiteral("-vf")));
        VERIFY_RUN(result.args, "-filter_complex [0:v:0]split[main][ref];[0:s:0][ref]scale=rw:rh[subs];"
                                "[main][subs]overlay=eof_action=pass[v] -map [v] -c:v libx264");

        options.track = 2;
        QVERIFY(!Commands::subtitles(video, options).ok());
    }

    void burnInOddSize()
    {
        SubtitleOptions options;
        options.subtitleFile = QStringLiteral("/s/b.srt");
        const CommandResult result = Commands::subtitles(withVideoSize(853, 481), options);
        QCOMPARE(valueOf(result.args, "-vf"), QStringLiteral("subtitles=filename=/s/b.srt,scale=852:480"));
    }

    void subtitleCharset()
    {
        SubtitleOptions add;
        add.action = SubtitleOptions::Action::AddTrack;
        add.subtitleFile = QStringLiteral("/v/s.srt");
        CommandResult result = Commands::subtitles(placeholderAt(QStringLiteral("/v/a.mkv")), add);
        QVERIFY(!result.args.contains(QStringLiteral("-sub_charenc")));

        add.charset = QStringLiteral("CP1251");
        result = Commands::subtitles(placeholderAt(QStringLiteral("/v/a.mkv")), add);
        QVERIFY2(result.ok(), qPrintable(result.error));
        VERIFY_RUN(result.args, "-i /v/a.mkv -sub_charenc CP1251 -i /v/s.srt");

        SubtitleOptions burn;
        burn.subtitleFile = QStringLiteral("/v/s.srt");
        const MediaInfo video = placeholderAt(QStringLiteral("/v/a.mkv"));
        QVERIFY(!Commands::subtitleFilter(video, burn).contains(QStringLiteral("charenc")));
        burn.charset = QStringLiteral("CP1251");
        QVERIFY2(Commands::subtitleFilter(video, burn).contains(QStringLiteral(":charenc=CP1251")),
                 qPrintable(Commands::subtitleFilter(video, burn)));
        burn.fontSize = 28;
        QVERIFY2(Commands::subtitleFilter(video, burn).contains(QStringLiteral(":charenc=CP1251:force_style=")),
                 qPrintable(Commands::subtitleFilter(video, burn)));

        // The encoding describes the outside file, never a track inside the video.
        burn.fromFile = false;
        QVERIFY(!Commands::subtitleFilter(video, burn).contains(QStringLiteral("charenc")));
    }

    void subtitleTextDetection()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto readable = [&dir](const QByteArray& content) {
            const QString path = dir.filePath(QStringLiteral("s.srt"));
            QFile file(path);
            if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
                return false;
            file.write(content);
            file.close();
            return SubtitleText::readableAsIs(path);
        };
        QVERIFY(readable("1\n00:00:00,000 --> 00:00:01,000\nplain ascii\n"));
        QVERIFY(readable("caf\xC3\xA9 \xD0\x9F\xD1\x80"));
        QVERIFY(readable("\xEF\xBB\xBF" "caf\xC3\xA9"));
        QVERIFY(readable(QByteArray("\xFF\xFE" "c\0a\0f\0", 8)));
        QVERIFY(readable(QByteArray("\xFE\xFF" "\0c\0a\0f", 8)));
        QVERIFY(!readable("caf\xE9 cr\xE8me"));
        QVERIFY(!readable("\xCF\xF0\xE8\xE2\xE5\xF2"));
        QVERIFY(!readable("ends mid-character \xC3"));
        QVERIFY(SubtitleText::readableAsIs(dir.filePath(QStringLiteral("missing.srt"))));

        const auto& encodings = SubtitleText::legacyEncodings();
        QCOMPARE(encodings.size(), 13);
        QCOMPARE(encodings.first().first, QStringLiteral("CP1252"));
        QVERIFY(encodings.first().second.contains(QStringLiteral("Western")));
        QCOMPARE(encodings.at(2).first, QStringLiteral("CP1251"));
        QCOMPARE(encodings.last().first, QStringLiteral("EUC-KR"));
    }

    void subtitleExtension()
    {
        SubtitleOptions burn;
        burn.action = SubtitleOptions::Action::BurnIn;
        SubtitleOptions add;
        add.action = SubtitleOptions::Action::AddTrack;
        for (const char* extension : {"mp4", "mkv", "mov", "webm"}) {
            const MediaInfo video = placeholderAt(QStringLiteral("/v/a.") + QLatin1String(extension));
            QCOMPARE(Commands::subtitleExtension(video, burn), QLatin1String(extension));
            QCOMPARE(Commands::subtitleExtension(video, add), QLatin1String(extension));
        }
        const MediaInfo avi = placeholderAt(QStringLiteral("/v/a.avi"));
        QCOMPARE(Commands::subtitleExtension(avi, burn), QStringLiteral("mp4"));
        QCOMPARE(Commands::subtitleExtension(avi, add), QStringLiteral("mkv"));
        const MediaInfo m4v = placeholderAt(QStringLiteral("/v/a.M4V"));
        QCOMPARE(Commands::subtitleExtension(m4v, burn), QStringLiteral("mp4"));
    }

    void shellQuote()
    {
        QCOMPARE(Commands::shellQuote(QStringLiteral("abc")), QStringLiteral("abc"));
        QCOMPARE(Commands::shellQuote(QStringLiteral("a b")), QStringLiteral("'a b'"));
        QCOMPARE(Commands::shellQuote(QStringLiteral("it's")), QStringLiteral("'it'\\''s'"));
        QCOMPARE(Commands::shellQuote(QString()), QStringLiteral("''"));
        QCOMPARE(Commands::shellQuote(QStringLiteral("/usr/bin/ffmpeg")), QStringLiteral("/usr/bin/ffmpeg"));
        QCOMPARE(Commands::shellQuote(QStringLiteral("[v]")), QStringLiteral("'[v]'"));
        QCOMPARE(Commands::shellQuote(QStringLiteral("$HOME")), QStringLiteral("'$HOME'"));
        QCOMPARE(Commands::shellQuote(QStringLiteral("0:v?")), QStringLiteral("'0:v?'"));
    }

    void displayCommand()
    {
        QCOMPARE(Commands::displayCommand(QStringLiteral("ffmpeg"), {"-i", "my file.mkv"}, QStringLiteral("out.mp4")),
                 QStringLiteral("ffmpeg -i 'my file.mkv' out.mp4"));
        QCOMPARE(Commands::displayCommand(QStringLiteral("ffmpeg"), {"-i", "a.mkv"}, QString()),
                 QStringLiteral("ffmpeg -i a.mkv"));
    }

    void frameGrab()
    {
        QCOMPARE(Commands::frameGrab(QStringLiteral("/v/a.mkv"), 2.5, 640),
                 words("-hide_banner -loglevel error -nostdin -ss 2.5 -i /v/a.mkv -map 0:v:0 -frames:v 1 "
                       "-vf scale=w='min(640,iw)':h=-2 -f image2pipe -c:v png pipe:1"));

        const QStringList args = Commands::frameGrab(QStringLiteral("/v/a.mkv"), 2.5, 640, 1, QStringLiteral("X"), true);
        VERIFY_RUN(args, "-ss 2.5 -copyts -i /v/a.mkv -map 0:v:1");
        QCOMPARE(valueOf(args, "-vf"), QStringLiteral("X,scale=w='min(640,iw)':h=-2"));

        const QStringList atStart = Commands::frameGrab(QStringLiteral("/v/a.mkv"), 0, 320);
        QVERIFY(!atStart.contains(QStringLiteral("-ss")));
        QVERIFY(!atStart.contains(QStringLiteral("-copyts")));
        VERIFY_RUN(atStart, "-nostdin -i /v/a.mkv");

        // Picture subtitles: the burn-in overlay, fed from a second input that starts
        // 10 s earlier (so that a cue already showing is known) and stops 1 s later.
        const QStringList pictures = Commands::frameGrab(QStringLiteral("/v/a.mkv"), 25, 640, 1, QString(), false, 2);
        VERIFY_RUN(pictures, "-copyts -ss 25 -i /v/a.mkv -ss 15 -to 26 -i /v/a.mkv -filter_complex");
        QCOMPARE(valueOf(pictures, "-filter_complex"),
                 QStringLiteral("[0:v:1]split[main][ref];[1:s:2][ref]scale=rw:rh[subs];[main][subs]overlay,"
                                "scale=w='min(640,iw)':h=-2[v]"));
        VERIFY_RUN(pictures, "-map [v] -frames:v 1 -f image2pipe -c:v png pipe:1");
        QVERIFY(!pictures.contains(QStringLiteral("-vf")));
        // Before FFmpeg 7.1 scale has no reference input: scale2ref does the same.
        const QStringList older = Commands::frameGrab(QStringLiteral("/v/a.mkv"), 25, 640, 1, QString(), false, 2, false);
        QCOMPARE(valueOf(older, "-filter_complex"),
                 QStringLiteral("[1:s:2][0:v:1]scale2ref=w=iw:h=ih[subs][main];[main][subs]overlay,"
                                "scale=w='min(640,iw)':h=-2[v]"));
        const QStringList early = Commands::frameGrab(QStringLiteral("/v/a.mkv"), 4, 640, 0, QString(), false, 0);
        VERIFY_RUN(early, "-copyts -ss 4 -i /v/a.mkv -to 5 -i /v/a.mkv");
        const QStringList first = Commands::frameGrab(QStringLiteral("/v/a.mkv"), 0, 640, 0, QString(), false, 0);
        VERIFY_RUN(first, "-copyts -i /v/a.mkv -to 1 -i /v/a.mkv");
    }
};

// ---------------------------------------------------------------------------

class OutputNamingTest : public QObject {
    Q_OBJECT
private slots:
    void buildPath()
    {
        QCOMPARE(OutputNaming::buildPath(QStringLiteral("/a/b/clip.mkv"), QString(), QString(), QStringLiteral("mp4")),
                 QStringLiteral("/a/b/clip.mp4"));
        QCOMPARE(OutputNaming::buildPath(QStringLiteral("/a/b/clip.mkv"), QStringLiteral("/out"),
                                         QStringLiteral("-small"), QStringLiteral("mp4")),
                 QStringLiteral("/out/clip-small.mp4"));
        QCOMPARE(OutputNaming::buildPath(QStringLiteral("/a/b/my.holiday %1.mkv"), QString(), QStringLiteral(" %2"),
                                         QStringLiteral("gif")),
                 QStringLiteral("/a/b/my.holiday %1 %2.gif"));
        QCOMPARE(OutputNaming::buildPath(QStringLiteral("/a/b/clip.mkv"), QString(), QString(), QString()),
                 QStringLiteral("/a/b/clip"));
    }

    void uniquePath()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("x.mp4"));
        QCOMPARE(OutputNaming::uniquePath(path), path);

        QVERIFY(touch(path));
        const QString first = dir.filePath(QStringLiteral("x (1).mp4"));
        QCOMPARE(OutputNaming::uniquePath(path), first);

        QVERIFY(touch(first));
        const QString second = dir.filePath(QStringLiteral("x (2).mp4"));
        QCOMPARE(OutputNaming::uniquePath(path), second);

        // Promised to a queued job, but not on disk yet.
        const QString third = dir.filePath(QStringLiteral("x (3).mp4"));
        QCOMPARE(OutputNaming::uniquePath(path, {second}), third);
        const QString free = dir.filePath(QStringLiteral("free.mp4"));
        QCOMPARE(OutputNaming::uniquePath(free, {free}), dir.filePath(QStringLiteral("free (1).mp4")));
        QCOMPARE(OutputNaming::uniquePath(free, {second}), free);
    }

    void uniquePathAwkwardNames()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString percent = dir.filePath(QStringLiteral("clip %1 and %2.mp4"));
        QVERIFY(touch(percent));
        QCOMPARE(OutputNaming::uniquePath(percent), dir.filePath(QStringLiteral("clip %1 and %2 (1).mp4")));

        const QString dotted = dir.filePath(QStringLiteral("a.b.c.mkv"));
        QVERIFY(touch(dotted));
        QCOMPARE(OutputNaming::uniquePath(dotted), dir.filePath(QStringLiteral("a.b.c (1).mkv")));

        const QString bare = dir.filePath(QStringLiteral("noextension"));
        QVERIFY(touch(bare));
        QCOMPARE(OutputNaming::uniquePath(bare), dir.filePath(QStringLiteral("noextension (1)")));
    }

    void temporaryPath()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString final = dir.filePath(QStringLiteral("clip.mp4"));
        const QString temp = dir.filePath(QStringLiteral("clip.part.mp4"));
        QCOMPARE(OutputNaming::temporaryPath(final), temp);

        QVERIFY(touch(temp));
        const QString other = OutputNaming::temporaryPath(final);
        QVERIFY(other != temp);
        QVERIFY(other != final);
        QVERIFY(!QFileInfo::exists(other));
        QCOMPARE(QFileInfo(other).suffix(), QStringLiteral("mp4"));
        QCOMPARE(QFileInfo(other).absolutePath(), QFileInfo(final).absolutePath());

        QCOMPARE(OutputNaming::temporaryPath(dir.filePath(QStringLiteral("a %1.b.mkv"))),
                 dir.filePath(QStringLiteral("a %1.b.part.mkv")));
    }

    void temporaryPathAvoidsReservedNames()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString final = dir.filePath(QStringLiteral("clip.mp4"));
        const QString first = dir.filePath(QStringLiteral("clip.part.mp4"));
        const QString second = dir.filePath(QStringLiteral("clip.part1.mp4"));
        QCOMPARE(OutputNaming::temporaryPath(final, {first}), second);
        QCOMPARE(OutputNaming::temporaryPath(final, {OutputNaming::fileIdentity(first),
                                                     OutputNaming::fileIdentity(second)}),
                 dir.filePath(QStringLiteral("clip.part2.mp4")));

        // Reached through a linked folder, the reserved name is still the same file.
        const QString linked = dir.filePath(QStringLiteral("linked"));
        QVERIFY(QFile::link(dir.path(), linked));
        QCOMPARE(OutputNaming::temporaryPath(QDir(linked).filePath(QStringLiteral("clip.mp4")),
                                             {OutputNaming::fileIdentity(first)}),
                 QDir(linked).filePath(QStringLiteral("clip.part1.mp4")));

        // A dangling link still occupies its name: ffmpeg would write through it.
        QVERIFY(QFile::link(dir.filePath(QStringLiteral("gone")), first));
        QCOMPARE(OutputNaming::temporaryPath(final), second);
    }

    void fileIdentity()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString file = dir.filePath(QStringLiteral("real.mkv"));
        QVERIFY(touch(file));
        const QString linked = dir.filePath(QStringLiteral("linked"));
        QVERIFY(QFile::link(dir.path(), linked));
        const QString alias = dir.filePath(QStringLiteral("alias.mkv"));
        QVERIFY(QFile::link(file, alias));

        const QString identity = OutputNaming::fileIdentity(file);
        QCOMPARE(OutputNaming::fileIdentity(alias), identity);
        QCOMPARE(OutputNaming::fileIdentity(linked + QStringLiteral("/real.mkv")), identity);
        QCOMPARE(OutputNaming::fileIdentity(dir.path() + QStringLiteral("/./real.mkv")), identity);

        // Files that do not exist yet: their folders are still resolved.
        QCOMPARE(OutputNaming::fileIdentity(linked + QStringLiteral("/new/deep.mkv")),
                 OutputNaming::fileIdentity(dir.filePath(QStringLiteral("new/deep.mkv"))));
        QVERIFY(OutputNaming::sameFile(linked + QStringLiteral("/new.mkv"), dir.filePath(QStringLiteral("new.mkv"))));
        QCOMPARE(OutputNaming::fileIdentity(QStringLiteral("/no/such/folder/x.mkv")),
                 QStringLiteral("/no/such/folder/x.mkv"));
        QCOMPARE(OutputNaming::fileIdentity(QString()), QString());
    }

    void replaceFileIsAllOrNothing()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto write = [](const QString& path, const QByteArray& data) {
            QFile file(path);
            return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
        };
        const auto read = [](const QString& path) {
            QFile file(path);
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        };
        const QString from = dir.filePath(QStringLiteral("new %1.mkv"));
        const QString to = dir.filePath(QStringLiteral("old.mkv"));
        QVERIFY(write(to, "old"));

        // Nothing to move: the old file must survive the failure.
        QVERIFY(!OutputNaming::replaceFile(from, to));
        QCOMPARE(read(to), QByteArray("old"));

        // A target that can't be replaced: both files stay.
        const QString folder = dir.filePath(QStringLiteral("folder"));
        QVERIFY(QDir().mkpath(folder + QStringLiteral("/inside")));
        QVERIFY(write(from, "new"));
        QVERIFY(!OutputNaming::replaceFile(from, folder));
        QCOMPARE(read(from), QByteArray("new"));
        QVERIFY(QFileInfo(folder + QStringLiteral("/inside")).isDir());

        QVERIFY(OutputNaming::replaceFile(from, to));
        QCOMPARE(read(to), QByteArray("new"));
        QVERIFY(!QFileInfo::exists(from));
    }

    void withExtension()
    {
        QCOMPARE(OutputNaming::withExtension(QStringLiteral("/a/b.c.mkv"), QStringLiteral("mp4")),
                 QStringLiteral("/a/b.c.mp4"));
        QCOMPARE(OutputNaming::withExtension(QStringLiteral("/a/clip"), QStringLiteral("mp4")),
                 QStringLiteral("/a/clip.mp4"));
        QCOMPARE(OutputNaming::withExtension(QStringLiteral("/a/100%1.avi"), QStringLiteral("mkv")),
                 QStringLiteral("/a/100%1.mkv"));
    }

    void sameFile()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString file = dir.filePath(QStringLiteral("real.mkv"));
        const QString other = dir.filePath(QStringLiteral("other.mkv"));
        const QString link = dir.filePath(QStringLiteral("link.mkv"));
        QVERIFY(touch(file));
        QVERIFY(touch(other));
        QVERIFY(QFile::link(file, link));
        QVERIFY(OutputNaming::sameFile(file, link));
        QVERIFY(!OutputNaming::sameFile(link, other));
        QVERIFY(OutputNaming::sameFile(file, file));
        QVERIFY(OutputNaming::sameFile(file, dir.path() + QStringLiteral("/./real.mkv")));
        QVERIFY(!OutputNaming::sameFile(file, other));

        QVERIFY(OutputNaming::sameFile(QStringLiteral("/x/./y"), QStringLiteral("/x/y")));
        QVERIFY(!OutputNaming::sameFile(QStringLiteral("/x/y"), QStringLiteral("/x/z")));
        // One exists, the other does not.
        QVERIFY(!OutputNaming::sameFile(file, dir.filePath(QStringLiteral("missing.mkv"))));
    }

    void letterCaseMatters()
    {
        // Linux file systems tell Clip.mkv and clip.MKV apart.
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString existing = dir.filePath(QStringLiteral("Clip.mkv"));
        QVERIFY(touch(existing));
        const QString upper = dir.filePath(QStringLiteral("NEW.mp4"));
        const QString lower = dir.filePath(QStringLiteral("new.mp4"));
        QVERIFY(!OutputNaming::sameFile(upper, lower));
        QVERIFY(!OutputNaming::sameFile(existing, dir.filePath(QStringLiteral("clip.MKV"))));
        QCOMPARE(OutputNaming::uniquePath(lower, {OutputNaming::fileIdentity(upper)}), lower);
    }
};

// ---------------------------------------------------------------------------

class PresetStoreTest : public QObject {
    Q_OBJECT
private slots:
    void builtIns()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const PresetStore store(dir.filePath(QStringLiteral("presets.json")));
        const QList<Preset> presets = store.presets();
        QVERIFY(presets.size() >= 10);
        QCOMPARE(presets.first().name, PresetStore::defaultPresetName());

        QSet<QString> names;
        for (const Preset& preset : presets) {
            const QByteArray name = preset.name.toUtf8();
            QVERIFY2(preset.builtIn, name.constData());
            QVERIFY2(store.isBuiltIn(preset.name), name.constData());
            QVERIFY2(!names.contains(preset.name), name.constData());
            names.insert(preset.name);

            // Built-ins must already be in the shape normalize() would give them.
            ConvertSettings normalized = preset.settings;
            normalized.normalize();
            QVERIFY2(normalized == preset.settings, name.constData());

            const CommandResult result = Commands::convert(MediaInfo::placeholder(), preset.settings);
            QVERIFY2(result.ok(), (name + ": " + result.error.toUtf8()).constData());
            QVERIFY2(!result.args.isEmpty(), name.constData());
            QVERIFY2(result.notes.isEmpty(), name.constData());
        }
        QVERIFY(store.find(PresetStore::defaultPresetName()).has_value());
        QVERIFY(!store.find(QStringLiteral("No such preset")).has_value());
        // Nothing is written until the user saves something.
        QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("presets.json"))));
    }

    void userPresets()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        // The folder does not exist yet: the store has to create it.
        const QString file = dir.filePath(QStringLiteral("sub folder/presets.json"));

        ConvertSettings settings;
        settings.container = QStringLiteral("mkv");
        settings.videoEncoder = QStringLiteral("libx265");
        settings.videoQuality = 20;
        settings.videoOption = QStringLiteral("slow");
        settings.maxHeight = 1080;
        settings.audioEncoder = QStringLiteral("libopus");
        settings.audioBitrateKbps = 96;
        settings.keepSubtitles = true;
        settings.extraArgs = QStringLiteral("-metadata comment=\"100% %1\"");

        PresetStore store(file);
        const int builtIn = int(store.presets().size());
        QSignalSpy changed(&store, &PresetStore::changed);

        QVERIFY(store.save(QStringLiteral("Mine"), settings));
        QCOMPARE(changed.size(), 1);
        std::optional<Preset> found = store.find(QStringLiteral("Mine"));
        QVERIFY(found.has_value());
        QCOMPARE(found->name, QStringLiteral("Mine"));
        QVERIFY(!found->builtIn);
        QVERIFY(found->settings == settings);
        QVERIFY(!store.isBuiltIn(QStringLiteral("Mine")));
        QCOMPARE(int(store.presets().size()), builtIn + 1);
        QCOMPARE(store.presets().last().name, QStringLiteral("Mine"));

        {
            const PresetStore reopened(file);
            found = reopened.find(QStringLiteral("Mine"));
            QVERIFY(found.has_value());
            QVERIFY(!found->builtIn);
            QVERIFY(found->settings == settings);
            QCOMPARE(int(reopened.presets().size()), builtIn + 1);
        }

        QVERIFY(!store.save(PresetStore::defaultPresetName(), settings));
        QVERIFY(!store.save(QString(), settings));
        QVERIFY(!store.save(QStringLiteral("   "), settings));
        QCOMPARE(changed.size(), 1);
        QCOMPARE(int(store.presets().size()), builtIn + 1);

        // Saving under the same name replaces; user presets are listed by name.
        ConvertSettings other = settings;
        other.videoQuality = 28;
        QVERIFY(store.save(QStringLiteral(" Mine "), other));
        QVERIFY(store.save(QStringLiteral("A first"), settings));
        QCOMPARE(changed.size(), 3);
        QCOMPARE(int(store.presets().size()), builtIn + 2);
        QCOMPARE(store.presets().at(builtIn).name, QStringLiteral("A first"));
        QCOMPARE(store.find(QStringLiteral("Mine"))->settings.videoQuality, 28);

        store.remove(QStringLiteral("Mine"));
        QCOMPARE(changed.size(), 4);
        QVERIFY(!store.find(QStringLiteral("Mine")).has_value());
        store.remove(QStringLiteral("Mine"));
        store.remove(PresetStore::defaultPresetName());
        QCOMPARE(changed.size(), 4);
        QCOMPARE(int(store.presets().size()), builtIn + 1);

        const PresetStore reopened(file);
        QVERIFY(!reopened.find(QStringLiteral("Mine")).has_value());
        QVERIFY(reopened.find(QStringLiteral("A first")).has_value());
    }

    void damagedFile()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString file = dir.filePath(QStringLiteral("presets.json"));
        QVERIFY(touch(file, "{ this is not json"));
        PresetStore store(file);
        QVERIFY(store.presets().size() >= 10);
        QVERIFY(store.save(QStringLiteral("Mine"), ConvertSettings()));
        QVERIFY(PresetStore(file).find(QStringLiteral("Mine")).has_value());
    }
};

// ---------------------------------------------------------------------------

class RunnerTest : public QObject {
    Q_OBJECT
private slots:
    void summarizeErrorFindsTheSubtitleEncoding()
    {
        // ffmpeg prints the stream dump and generic lines after the useful one.
        QStringList log{"[srt @ 0x5] Invalid UTF-8 in decoded subtitles text; maybe missing -sub_charenc option"};
        for (int i = 0; i < 20; ++i)
            log << QStringLiteral("  Stream #0:%1: Video: h264, yuv420p").arg(i);
        log << "Error submitting a packet to the muxer" << "Conversion failed!";
        QVERIFY2(FfmpegRunner::summarizeError(log, 234).contains(QStringLiteral("sub_charenc")),
                 qPrintable(FfmpegRunner::summarizeError(log, 234)));
    }

    void summarizeError()
    {
        const QStringList muxer = {
            "[matroska @ 0x562713931840] Subtitle codec mov_text (94213) is not supported.",
            "[out#0/matroska @ 0x562713843c40] Could not write header (incorrect codec parameters ?): Function not implemented",
            "Conversion failed!",
        };
        QCOMPARE(FfmpegRunner::summarizeError(muxer, 1),
                 QStringLiteral("Subtitle codec mov_text (94213) is not supported."));

        const QStringList encoder = {
            "[libopus @ 0x558233ddad00] Invalid channel layout 5.1(side) for specified mapping family -1.",
            "[aost#0:0/libopus @ 0x558233dda9c0] [enc:libopus @ 0x558233ddac80] Error while opening encoder - maybe "
            "incorrect parameters such as bit_rate, rate, width or height.",
        };
        QCOMPARE(FfmpegRunner::summarizeError(encoder, 1),
                 QStringLiteral("Invalid channel layout 5.1(side) for specified mapping family -1."));

        QCOMPARE(FfmpegRunner::summarizeError({}, 1), QStringLiteral("FFmpeg exited with code 1"));
        QCOMPARE(FfmpegRunner::summarizeError({QString(), QStringLiteral("   ")}, 234),
                 QStringLiteral("FFmpeg exited with code 234"));
    }

    void summarizeErrorFallbacks()
    {
        // Only generic lines: the first of them is better than nothing.
        QCOMPARE(FfmpegRunner::summarizeError({"Stream mapping:", "[out#0/mp4 @ 0x1] Could not write header", "Conversion failed!"}, 1),
                 QStringLiteral("Could not write header"));
        // Nothing that looks like an error: the last line.
        QCOMPARE(FfmpegRunner::summarizeError({"Input #0, matroska", "  Duration: 00:00:06.02", "Exiting normally"}, 1),
                 QStringLiteral("Exiting normally"));
        // File names with % and brackets pass through untouched.
        QCOMPARE(FfmpegRunner::summarizeError({"[in#0 @ 0x55] Error opening input: No such file or directory",
                                               "Error opening input file /v/100%1 [x].mkv."}, 254),
                 QStringLiteral("Error opening input: No such file or directory"));
    }

    void idle()
    {
        FfmpegRunner runner;
        QVERIFY(!runner.isRunning());
        runner.cancel();   // nothing to cancel: must be harmless
        QVERIFY(!runner.isRunning());
    }
};

// ---------------------------------------------------------------------------

class JobQueueTest : public QObject {
    Q_OBJECT

    static Job makeJob(const QTemporaryDir& dir, const QString& name)
    {
        Job job;
        job.tool = QStringLiteral("Convert");
        job.title = name;
        job.inputs = QStringList{dir.filePath(QStringLiteral("input.mkv"))};
        job.outputPath = dir.filePath(name);
        job.args = QStringList{"-i", dir.filePath(QStringLiteral("input.mkv")), "-c", "copy"};
        job.duration = 60;
        return job;
    }

private slots:
    void failsWithoutFfmpeg()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Toolchain toolchain;   // detect() never called
        QVERIFY(!toolchain.available());
        QVERIFY(!toolchain.hasEncoder(QStringLiteral("libx264")));
        QVERIFY(!toolchain.hasFilter(QStringLiteral("subtitles")));

        JobQueue queue(&toolchain);
        QAbstractItemModelTester tester(&queue, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QSignalSpy finishedSpy(&queue, &JobQueue::jobFinished);
        QSignalSpy allFinishedSpy(&queue, &JobQueue::allFinished);
        QSignalSpy logSpy(&queue, &JobQueue::logAppended);

        QCOMPARE(queue.rowCount(), 0);
        QCOMPARE(queue.columnCount(), int(JobQueue::ColumnCount));
        QVERIFY(!queue.hasActiveJobs());
        QCOMPARE(queue.overallProgress(), 0.0);

        const int id = queue.add(makeJob(dir, QStringLiteral("clip %1.mp4")));
        QVERIFY(id > 0);

        const Job* job = queue.job(id);
        QVERIFY(job);
        QCOMPARE(job->id, id);
        QVERIFY(job->state == Job::State::Failed);
        QVERIFY(!job->error.isEmpty());
        QVERIFY(job->log.contains(job->error));
        QVERIFY(!job->isActive());

        QCOMPARE(queue.rowCount(), 1);
        QCOMPARE(queue.jobCount(), 1);
        QCOMPARE(queue.columnCount(), int(JobQueue::ColumnCount));
        QCOMPARE(queue.rowOf(id), 0);
        QCOMPARE(queue.idAt(0), id);
        QCOMPARE(queue.idAt(1), 0);
        QCOMPARE(queue.idAt(-1), 0);
        QCOMPARE(queue.rowOf(id + 100), -1);
        QVERIFY(!queue.job(id + 100));

        const QModelIndex title = queue.index(0, JobQueue::TitleColumn);
        QCOMPARE(queue.data(title).toString(), QStringLiteral("clip %1.mp4"));
        QCOMPARE(queue.data(title, JobQueue::StateRole).toInt(), int(Job::State::Failed));
        QCOMPARE(queue.data(title, JobQueue::JobIdRole).toInt(), id);
        QCOMPARE(queue.data(queue.index(0, JobQueue::ToolColumn)).toString(), QStringLiteral("Convert"));
        QCOMPARE(queue.data(queue.index(0, JobQueue::ProgressColumn)).toString(), QStringLiteral("Failed"));
        QCOMPARE(queue.data(queue.index(0, JobQueue::DetailsColumn)).toString(), job->error);
        QCOMPARE(queue.data(queue.index(0, JobQueue::DetailsColumn), Qt::ToolTipRole).toString(), job->error);
        QVERIFY(queue.data(title, Qt::ToolTipRole).toString().contains(QStringLiteral("clip %1.mp4")));
        QVERIFY(!queue.data(QModelIndex()).isValid());
        for (int column = 0; column < JobQueue::ColumnCount; ++column)
            QVERIFY(!queue.headerData(column, Qt::Horizontal).toString().isEmpty());

        QCOMPARE(queue.count(Job::State::Failed), 1);
        QCOMPARE(queue.count(Job::State::Queued), 0);
        QCOMPARE(queue.count(Job::State::Running), 0);
        QCOMPARE(queue.count(Job::State::Done), 0);
        QCOMPARE(queue.count(Job::State::Cancelled), 0);
        QVERIFY(!queue.hasActiveJobs());
        QVERIFY(queue.reservedOutputs().isEmpty());
        QCOMPARE(queue.overallProgress(), 1.0);

        QCOMPARE(finishedSpy.size(), 1);
        QCOMPARE(finishedSpy.first().first().toInt(), id);
        QCOMPARE(allFinishedSpy.size(), 1);
        QCOMPARE(logSpy.size(), 1);
        // Nothing was started, so nothing may have been written.
        QVERIFY(QDir(dir.path()).isEmpty());

        // Cancelling or retrying a failed job without ffmpeg just fails again.
        queue.cancel(id);
        QVERIFY(queue.job(id)->state == Job::State::Failed);
        queue.retry(id);
        QVERIFY(queue.job(id)->state == Job::State::Failed);
        QVERIFY(!queue.job(id)->error.isEmpty());
        QCOMPARE(finishedSpy.size(), 2);

        queue.remove(id);
        QCOMPARE(queue.rowCount(), 0);
        QCOMPARE(queue.jobCount(), 0);
        QVERIFY(!queue.job(id));
        QCOMPARE(queue.rowOf(id), -1);
        queue.remove(id);   // unknown id: ignored
        QCOMPARE(queue.rowCount(), 0);
    }

    void idsAndClearFinished()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Toolchain toolchain;
        JobQueue queue(&toolchain);
        QAbstractItemModelTester tester(&queue, QAbstractItemModelTester::FailureReportingMode::QtTest);

        const int a = queue.add(makeJob(dir, QStringLiteral("a.mp4")));
        const int b = queue.add(makeJob(dir, QStringLiteral("b.mp4")));
        queue.setPaused(true);
        QVERIFY(queue.isPaused());
        const int c = queue.add(makeJob(dir, QStringLiteral("c.mp4")));
        QVERIFY(a != b && b != c && a != c);

        QCOMPARE(queue.rowCount(), 3);
        QCOMPARE(queue.idAt(0), a);
        QCOMPARE(queue.idAt(1), b);
        QCOMPARE(queue.idAt(2), c);
        QCOMPARE(queue.rowOf(c), 2);
        QCOMPARE(queue.count(Job::State::Failed), 2);
        QCOMPARE(queue.count(Job::State::Queued), 1);
        QVERIFY(queue.hasActiveJobs());
        QCOMPARE(queue.data(queue.index(2, JobQueue::TitleColumn)).toString(), QStringLiteral("c.mp4"));
        QCOMPARE(queue.data(queue.index(2, JobQueue::ProgressColumn)).toString(), QStringLiteral("Queued"));

        queue.clearFinished();
        QCOMPARE(queue.rowCount(), 1);
        QCOMPARE(queue.idAt(0), c);
        QCOMPARE(queue.rowOf(c), 0);
        QVERIFY(!queue.job(a));
        QVERIFY(!queue.job(b));
        QVERIFY(queue.job(c));
        QVERIFY(queue.hasActiveJobs());

        // Removing the last active job reports that the queue went idle.
        QSignalSpy allFinishedSpy(&queue, &JobQueue::allFinished);
        queue.remove(c);
        QCOMPARE(queue.rowCount(), 0);
        QVERIFY(!queue.hasActiveJobs());
        QCOMPARE(allFinishedSpy.size(), 1);

        queue.clearFinished();
        QCOMPARE(queue.rowCount(), 0);
    }

    void pausedQueue()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Toolchain toolchain;
        JobQueue queue(&toolchain);
        QAbstractItemModelTester tester(&queue, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QSignalSpy finishedSpy(&queue, &JobQueue::jobFinished);
        QSignalSpy allFinishedSpy(&queue, &JobQueue::allFinished);

        queue.setPaused(true);
        const Job description = makeJob(dir, QStringLiteral("out.mp4"));
        const int id = queue.add(description);
        const Job* job = queue.job(id);
        QVERIFY(job);
        QVERIFY(job->state == Job::State::Queued);
        QVERIFY(job->isActive());
        QVERIFY(job->error.isEmpty());
        QCOMPARE(job->args, description.args);
        QCOMPARE(job->inputs, description.inputs);
        QCOMPARE(queue.count(Job::State::Queued), 1);
        QVERIFY(queue.hasActiveJobs());
        QCOMPARE(queue.reservedOutputs(), QSet<QString>{description.outputPath});
        QCOMPARE(queue.data(queue.index(0, 0), JobQueue::StateRole).toInt(), int(Job::State::Queued));
        QCOMPARE(queue.overallProgress(), 0.0);
        QCOMPARE(finishedSpy.size(), 0);

        queue.cancel(id);
        QVERIFY(queue.job(id)->state == Job::State::Cancelled);
        QVERIFY(!queue.hasActiveJobs());
        QVERIFY(queue.reservedOutputs().isEmpty());
        QCOMPARE(queue.count(Job::State::Cancelled), 1);
        QCOMPARE(queue.data(queue.index(0, 0), JobQueue::StateRole).toInt(), int(Job::State::Cancelled));
        QCOMPARE(finishedSpy.size(), 1);
        QCOMPARE(allFinishedSpy.size(), 1);
        queue.cancel(id);   // already cancelled: no second report
        QCOMPARE(finishedSpy.size(), 1);

        queue.retry(id);
        QVERIFY(queue.job(id)->state == Job::State::Queued);
        QVERIFY(queue.hasActiveJobs());
        QCOMPARE(queue.reservedOutputs(), QSet<QString>{description.outputPath});
        QCOMPARE(queue.rowCount(), 1);
        queue.retry(id);   // already queued: nothing to do
        QVERIFY(queue.job(id)->state == Job::State::Queued);

        // A second job, then everything is cancelled at once.
        const int second = queue.add(makeJob(dir, QStringLiteral("second.mp4")));
        QCOMPARE(queue.reservedOutputs().size(), 2);
        queue.cancelAll();
        QVERIFY(queue.job(id)->state == Job::State::Cancelled);
        QVERIFY(queue.job(second)->state == Job::State::Cancelled);
        QVERIFY(!queue.hasActiveJobs());
        QCOMPARE(queue.overallProgress(), 0.0);

        // Resuming starts whatever is queued (and here fails: there is no ffmpeg).
        queue.retry(id);
        QVERIFY(queue.job(id)->state == Job::State::Queued);
        queue.setPaused(false);
        QVERIFY(!queue.isPaused());
        QVERIFY(queue.job(id)->state == Job::State::Failed);
        QVERIFY(queue.job(second)->state == Job::State::Cancelled);
        QVERIFY(QDir(dir.path()).isEmpty());
    }

    void helperFilesAreDeleted()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString listA = dir.filePath(QStringLiteral("list a.txt"));
        const QString listB = dir.filePath(QStringLiteral("list b.txt"));
        const QString listC = dir.filePath(QStringLiteral("list c.txt"));
        QVERIFY(touch(listA) && touch(listB) && touch(listC));

        Toolchain toolchain;
        {
            JobQueue queue(&toolchain);
            QAbstractItemModelTester tester(&queue, QAbstractItemModelTester::FailureReportingMode::QtTest);
            Job job = makeJob(dir, QStringLiteral("a.mp4"));
            job.tempFiles = QStringList{listA};
            const int a = queue.add(job);
            job.tempFiles = QStringList{listB};
            queue.add(job);
            job.tempFiles = QStringList{listC};
            queue.setPaused(true);
            queue.add(job);

            // Still there while the job can be retried.
            QVERIFY(QFileInfo::exists(listA));
            queue.remove(a);
            QVERIFY(!QFileInfo::exists(listA));
            QVERIFY(QFileInfo::exists(listB));
            queue.clearFinished();
            QVERIFY(!QFileInfo::exists(listB));
            QVERIFY(QFileInfo::exists(listC));
        }
        // The queue takes the rest with it.
        QVERIFY(!QFileInfo::exists(listC));
    }
};

// ---------------------------------------------------------------------------

class ToolSearchTest : public QObject {
    Q_OBJECT

private slots:
    void toolsAreFoundOnPath()
    {
        QTemporaryDir onPath;
        QVERIFY(onPath.isValid());
        const QString name = QStringLiteral("recast-test-tool");
        const QByteArray savedPath = qgetenv("PATH");
        const auto restore = qScopeGuard([&savedPath] { qputenv("PATH", savedPath); });
        qputenv("PATH", onPath.path().toUtf8());
        QVERIFY(Toolchain::findTool(name).isEmpty());

        const QString path = onPath.filePath(name);
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("#!/bin/sh\n");
        file.close();
        QVERIFY(file.setPermissions(file.permissions() | QFile::ExeOwner));
        QCOMPARE(Toolchain::findTool(name), path);
    }

    void missingPartsAreNamed()
    {
        // As an ffmpeg built without libass (so no subtitles filter) and libvorbis.
        const auto hasEncoder = [](const QString& id) { return id != QLatin1String("libvorbis"); };
        const auto hasFilter = [](const QString& name) {
            return name != QLatin1String("subtitles") && name != QLatin1String("ass");
        };
        const auto missing = [&](const QStringList& args) { return Toolchain::missingFor(args, hasEncoder, hasFilter); };

        QVERIFY(missing({"-i", "in.mkv", "-c:v", "libx264", "-c:a", "copy"}).isEmpty());
        QVERIFY(missing({"-c", "copy"}).isEmpty());
        QVERIFY2(missing({"-i", "in.mkv", "-c:a", "libvorbis"}).contains(QStringLiteral("libvorbis")),
                 qPrintable(missing({"-c:a", "libvorbis"})));
        QVERIFY(!missing({"-c:a:1", "libvorbis"}).isEmpty());
        QVERIFY(!missing({"-codec:a", "libvorbis"}).isEmpty());

        // Text subtitles need libass; the message says what still works.
        SubtitleOptions burn;
        burn.subtitleFile = QStringLiteral("/v/it's, odd; [1].srt");
        burn.charset = QStringLiteral("CP1252");
        const MediaInfo video = placeholderAt(QStringLiteral("/v/a.mkv"));
        const CommandResult burned = Commands::subtitles(video, burn);
        QVERIFY2(burned.ok(), qPrintable(burned.error));
        QVERIFY2(missing(burned.args).contains(QStringLiteral("libass")), qPrintable(missing(burned.args)));
        // Adding the same file as a track needs no filter.
        burn.action = SubtitleOptions::Action::AddTrack;
        QVERIFY2(missing(Commands::subtitles(video, burn).args).isEmpty(),
                 qPrintable(missing(Commands::subtitles(video, burn).args)));

        // Commas inside quotes and escapes are option values, not filters: with
        // exactly the filters a GIF of anamorphic video uses, nothing is missing.
        const QSet<QString> gifFilters{"scale", "setsar", "fps", "split", "palettegen", "paletteuse"};
        const auto onlyGif = [&](const QString& name) { return gifFilters.contains(name); };
        const QString graph = QStringLiteral("[0:v:0]scale='if(gte(sar,1),round(iw*sar/2)*2,iw)':'if(gte(sar,1),ih,"
                                             "round(ih/sar/2)*2)',setsar=1,fps=15,scale=480:-1:flags=lanczos,"
                                             "split[a][b];[a]palettegen=stats_mode=diff[p];[b][p]paletteuse");
        QVERIFY2(Toolchain::missingFor({"-filter_complex", graph}, hasEncoder, onlyGif).isEmpty(),
                 qPrintable(Toolchain::missingFor({"-filter_complex", graph}, hasEncoder, onlyGif)));
        QVERIFY(Toolchain::missingFor({"-vf", QStringLiteral("drawtext=text='a\\,b'")}, hasEncoder, onlyGif)
                    .contains(QStringLiteral("drawtext")));

        // Every tool's own default command passes against a full ffmpeg.
        const auto all = [](const QString&) { return true; };
        GifOptions gif;
        gif.end = 2;
        QVERIFY(Toolchain::missingFor(Commands::gif(video, gif).args, all, all).isEmpty());

        // A real toolchain that has not looked at ffmpeg yet knows nothing, so blocks nothing.
        Toolchain undetected;
        QVERIFY(undetected.missingFor({"-c:a", "libvorbis", "-vf", "subtitles=x.srt"}).isEmpty());
    }
};

// ---------------------------------------------------------------------------

class AppSettingsTest : public QObject {
    Q_OBJECT
private slots:
    void defaultsAndRoundTrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        {
            AppSettings settings;
            QCOMPARE(settings.ffmpegPath(), QString());
            QCOMPARE(settings.ffprobePath(), QString());
            QCOMPARE(settings.maxParallelJobs(), 1);
            QCOMPARE(settings.lowPriority(), true);
            QCOMPARE(settings.overwriteExisting(), false);
            QVERIFY(!settings.lastInputFolder().isEmpty());
            QCOMPARE(settings.lastOutputFolder(), settings.lastInputFolder());
            QCOMPARE(settings.value(QStringLiteral("pages/none"), 7).toInt(), 7);

            QSignalSpy changed(&settings, &AppSettings::changed);
            settings.setFfmpegPath(QStringLiteral("  /opt/ffmpeg/bin/ffmpeg "));
            settings.setFfprobePath(QStringLiteral("/opt/ffmpeg/bin/ffprobe"));
            settings.setMaxParallelJobs(99);
            settings.setLowPriority(false);
            settings.setOverwriteExisting(true);
            QCOMPARE(changed.size(), 5);
            settings.setLastOutputFolder(dir.path());
            settings.setLastInputFolder(QStringLiteral("/definitely/not/a/folder"));
            settings.setValue(QStringLiteral("pages/gif/width"), 320);
        }
        AppSettings settings;
        QCOMPARE(settings.ffmpegPath(), QStringLiteral("/opt/ffmpeg/bin/ffmpeg"));
        QCOMPARE(settings.ffprobePath(), QStringLiteral("/opt/ffmpeg/bin/ffprobe"));
        QCOMPARE(settings.maxParallelJobs(), 8);
        QCOMPARE(settings.lowPriority(), false);
        QCOMPARE(settings.overwriteExisting(), true);
        QCOMPARE(settings.lastOutputFolder(), dir.path());
        // A remembered folder that has gone away falls back to a real one.
        QVERIFY(settings.lastInputFolder() != QStringLiteral("/definitely/not/a/folder"));
        QCOMPARE(settings.value(QStringLiteral("pages/gif/width")).toInt(), 320);
        settings.setMaxParallelJobs(0);
        QCOMPARE(settings.maxParallelJobs(), 1);
    }
};

// ---------------------------------------------------------------------------

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("RecastTest"));
    QCoreApplication::setApplicationName(QStringLiteral("RecastTest"));
    QLocale::setDefault(QLocale::c());

    // QSettings does not follow QStandardPaths' test mode, so point it at a
    // throwaway folder: nothing here may touch the user's real configuration.
    QTemporaryDir settingsDir;
    if (!settingsDir.isValid())
        return 1;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, settingsDir.path());

    int status = 0;
    const auto run = [&status, argc, argv](QObject&& test) { status |= QTest::qExec(&test, argc, argv); };
    run(TimeFmtTest());
    run(ProgressParserTest());
    run(MediaInfoTest());
    run(CodecsTest());
    run(ConvertSettingsTest());
    run(ConvertCommandTest());
    run(ToolCommandTest());
    run(FlacLengthTest());
    run(SubtitleCommandTest());
    run(OutputNamingTest());
    run(PresetStoreTest());
    run(RunnerTest());
    run(JobQueueTest());
    run(ToolSearchTest());
    run(AppSettingsTest());
    return status;
}

#include "tst_units.moc"
