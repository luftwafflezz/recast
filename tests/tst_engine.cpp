// Engine tests against the real ffmpeg: the promises about never damaging a
// file, the failure and cancel paths, and the encodes the interface tests do
// not reach (every preset, every working hardware encoder, awkward inputs).
// Skipped when ffmpeg is not installed.

#include "core/commands.h"
#include "core/framegrabber.h"
#include "core/jobqueue.h"
#include "core/outputnaming.h"
#include "core/presets.h"
#include "core/prober.h"
#include "core/subtitletext.h"
#include "core/toolchain.h"
#include "pgswriter.h"

#include <QAbstractItemModelTester>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QRect>
#include <QTest>

#include <cmath>
#include <functional>

namespace {

constexpr int kJobTimeoutMs = 180000;

QByteArray fileBytes(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// A deliberately slow encode, for tests that need a job to still be running.
Job slowJob(const QString& output)
{
    Job job;
    job.tool = QStringLiteral("Test");
    job.title = QFileInfo(output).fileName();
    job.outputPath = output;
    job.args = {"-f", "lavfi", "-i", "testsrc2=s=1920x1080:r=30:d=600", "-c:v", "libx264", "-preset", "veryslow"};
    job.duration = 600;
    return job;
}

// An encode of a lavfi source, with no input file. `realTime` paces it at 1x so
// that it is certain to still be running while a test does something else.
Job lavfiJob(const QString& output, const QString& source, bool realTime = false)
{
    Job job;
    job.tool = QStringLiteral("Test");
    job.title = QFileInfo(output).fileName();
    job.outputPath = output;
    if (realTime)
        job.args << "-re";
    job.args << "-f" << "lavfi" << "-i" << source << "-c:v" << "libx264" << "-preset" << "ultrafast"
             << "-pix_fmt" << "yuv420p";
    return job;
}

// The cues every picture subtitle fixture carries, on a 640x360 canvas.
const QRect kCueBox(220, 270, 200, 60);
const QList<QPair<double, double>> kCues{{0.5, 1.5}, {2.0, 2.5}};

// Cues on a canvas of the given size, the box scaled with it.
QByteArray fixtureSubtitles(const QSize& canvas, const QList<QPair<double, double>>& times = kCues)
{
    const double fx = canvas.width() / 640.0;
    const double fy = canvas.height() / 360.0;
    const QRect box(qRound(kCueBox.x() * fx), qRound(kCueBox.y() * fy),
                    qRound(kCueBox.width() * fx), qRound(kCueBox.height() * fy));
    QList<PgsCue> cues;
    for (const auto& [start, end] : times)
        cues.append({start, end, box});
    return pgsFile(canvas, cues);
}

// Pixels in an area whose colours differ clearly between two pictures.
int differingPixels(const QImage& a, const QImage& b, const QRect& area)
{
    int count = 0;
    for (int y = area.top(); y <= area.bottom(); ++y) {
        for (int x = area.left(); x <= area.right(); ++x) {
            const QColor p = a.pixelColor(x, y);
            const QColor q = b.pixelColor(x, y);
            if (qAbs(p.red() - q.red()) + qAbs(p.green() - q.green()) + qAbs(p.blue() - q.blue()) > 90)
                ++count;
        }
    }
    return count;
}

// Pixels in an area that are close to white.
int whitePixels(const QImage& image, const QRect& area)
{
    int count = 0;
    for (int y = area.top(); y <= area.bottom(); ++y) {
        for (int x = area.left(); x <= area.right(); ++x) {
            const QColor c = image.pixelColor(x, y);
            if (c.red() > 200 && c.green() > 200 && c.blue() > 200)
                ++count;
        }
    }
    return count;
}

} // namespace

class TestEngine : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();

    void toolchainReportsCapabilities();
    void hardwareEncodersReallyWork();
    void tenBitIsTestedSeparately();
    void proberIsAsynchronous();
    void everyPresetConverts_data();
    void everyPresetConverts();
    void hostileFileNames();
    void surroundToOpus();
    void oddDimensions();
    void trimmedFileHasExactLength();
    void convertOptions();
    void bitrateSameAsSource();
    void subtitlesFollowTheContainer();
    void audioOnlySources();
    void gifVariants_data();
    void gifVariants();
    void gifOfAnamorphicVideo();
    void extractAudioFormats_data();
    void extractAudioFormats();
    void vorbisAcceptsAwkwardSources_data();
    void vorbisAcceptsAwkwardSources();
    void opusAcceptsEveryLayout_data();
    void opusAcceptsEveryLayout();
    void blurayAndDvdAudioStaysLossless_data();
    void blurayAndDvdAudioStaysLossless();
    void wavKeepsSourceBitDepth();
    void copyIntoMkvFromFilesWithoutTimestamps();
    void fastToolsWriteUnwritableNames_data();
    void fastToolsWriteUnwritableNames();
    void mergeMixedFiles();
    void mergeRefusesFastPathForSwappedTracks();
    void mergeRotatedClips();
    void mergeAnamorphicClips();
    void hevcCopiesAreTaggedHvc1();
    void fastToolsAvoidTheIpodMuxer();
    void subtitleFilesInOlderEncodings_data();
    void subtitleFilesInOlderEncodings();
    void everyLegacyEncodingIsKnownToFfmpeg();
    void subtitleTracks();
    void burnedInTextIsInThePicture();
    void pictureSubtitleFixtures();
    void burnedInPictureSubtitles_data();
    void burnedInPictureSubtitles();
    void pictureSubtitlePreview_data();
    void pictureSubtitlePreview();
    void pictureSubtitlesOnAwkwardVideo_data();
    void pictureSubtitlesOnAwkwardVideo();
    void pictureSubtitleFilesAreRefused();
    void extractPictureSubtitles();
    void convertKeepsPictureSubtitles();
    void addTrackBesidePictureSubtitles();

    void existingFileIsNeverOverwritten();
    void overwriteReplacesWhenAsked();
    void outputOverSourceIsRefused();
    void missingInputFailsCleanly();
    void badArgumentFailsCleanly();
    void cancelLeavesNothingBehind();
    void twoJobsForOneNameBothSurvive();
    void sameDestinationJobsStaySeparate();
    void destinationOnATemporaryFile();
    void replacingAQueuedJobsInputFails();
    void allFinishedOnceWhenLastJobFailsAtStart();
    void queueControls();
    void parallelLimitIsRespected();
    void shutdownLeavesNothingBehind();
    void progressNeverGoesBackwards();
    void frameGrabberDeliversFrames();

private:
    bool ffmpeg(const QStringList& args) const;
    MediaInfo probe(const QString& path) const;
    Job makeJob(const CommandResult& result, const QString& input, const QString& output) const;
    Job run(Job job, JobQueue* queue = nullptr);
    QString out(const QString& name) const { return QDir(m_outDir).filePath(name); }
    QStringList leftovers(const QString& folder) const;   // temporary ".part" files
    QString probeValue(const QString& path, const QStringList& args) const;
    // How closely the video of `path` matches `reference`, frame by frame (PSNR,
    // in dB): about 40 or more for a good encode, under 15 for a broken one.
    double psnr(const QString& path, const QString& reference) const;
    QImage grabFrame(const QString& path, double time);
    void pictureSubtitleSources();   // columns and rows shared by the picture subtitle tests
    QStringList subtitleEvents(const QString& path) const;   // decoded "pts,end,rects" lines of s:0
    // Options as the Subtitles page makes them for this ffmpeg.
    SubtitleOptions subtitleOptions() const
    {
        SubtitleOptions options;
        options.scaleByReference = m_toolchain.scaleTakesReference();
        return options;
    }

    QTemporaryDir m_dir;
    QString m_outDir;
    QString m_main;      // 320x240 H.264, two AAC tracks, one SubRip track, 3 s
    QString m_srt;
    QString m_hostileVideo;
    QString m_hostileSrt;
    QString m_hd;        // 640x360 H.264 + stereo AAC, with a title tag, 2 s
    QString m_webm;      // 320x240 VP9 + Opus at 25 fps, 2 s
    QString m_silent;    // 320x240 H.264, no sound, 2 s
    QString m_tone;      // audio only, 2 s
    QString m_mp4;       // main.mkv's picture and sound in an MP4, no subtitles
    // Picture subtitles: 640x360 H.264 + mono AAC, 3 s, with one subtitle track
    // showing kCueBox during kCues (see pgsFile()).
    QString m_sup;       // the Blu-ray subtitle stream on its own, 640x360 canvas
    QString m_pgs;       // ...in Matroska
    // How much later every track starts in a Matroska file remuxed from one
    // with AAC audio: FFmpeg 6 adds the encoder's delay (1024 samples, 0.023 s
    // at 44.1 kHz) each time. Zero with FFmpeg 7 and later.
    double m_muxShift = 0;
    QString m_pgsBig;    // the same video with a 1920x1080 Blu-ray canvas
    QString m_dvd;       // the same video with a DVD (VobSub) track
    QString m_dvdBig;    // the same video with a DVD track made for 720x576
    QString m_dvdMp4;    // the DVD version in an MP4
    QString m_pictures;  // the video with both a Blu-ray and a DVD track
    Toolchain m_toolchain;
};

bool TestEngine::ffmpeg(const QStringList& args) const
{
    QProcess process;
    process.start(m_toolchain.ffmpeg(), QStringList{"-hide_banner", "-loglevel", "error", "-y"} + args);
    if (!process.waitForFinished(120000)) {
        process.kill();
        process.waitForFinished(2000);
        return false;
    }
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}

MediaInfo TestEngine::probe(const QString& path) const
{
    return Prober::probeBlocking(m_toolchain.ffprobe(), path);
}

Job TestEngine::makeJob(const CommandResult& result, const QString& input, const QString& output) const
{
    Job job;
    job.tool = QStringLiteral("Test");
    job.title = QFileInfo(output).fileName();
    job.inputs = {input};
    job.outputPath = output;
    job.args = result.args;
    job.duration = result.duration;
    return job;
}

Job TestEngine::run(Job job, JobQueue* queue)
{
    JobQueue local(&m_toolchain);
    JobQueue* target = queue ? queue : &local;
    const int id = target->add(std::move(job));
    const bool finished = QTest::qWaitFor([target, id] {
        const Job* current = target->job(id);
        return current && !current->isActive();
    }, kJobTimeoutMs);
    const Job* done = target->job(id);
    if (!finished || !done) {
        Job timedOut;
        timedOut.state = Job::State::Failed;
        timedOut.error = QStringLiteral("test: the job did not finish in time");
        return timedOut;
    }
    return *done;
}

QStringList TestEngine::leftovers(const QString& folder) const
{
    return QDir(folder).entryList({QStringLiteral("*.part*")}, QDir::Files);
}

void TestEngine::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("RecastTest"));
    QCoreApplication::setApplicationName(QStringLiteral("recast-engine-test"));

    m_toolchain.detect();
    if (!m_toolchain.available())
        QSKIP("ffmpeg was not found; the engine tests need it");

    QVERIFY(m_dir.isValid());
    m_outDir = m_dir.filePath(QStringLiteral("out"));
    QVERIFY(QDir().mkpath(m_outDir));

    m_srt = m_dir.filePath(QStringLiteral("main.srt"));
    QFile srt(m_srt);
    QVERIFY(srt.open(QIODevice::WriteOnly));
    srt.write("1\n00:00:00,200 --> 00:00:01,400\nFirst line\n\n2\n00:00:01,600 --> 00:00:02,800\nSecond line\n");
    srt.close();

    m_main = m_dir.filePath(QStringLiteral("main.mkv"));
    QVERIFY(ffmpeg({"-f", "lavfi", "-i", "testsrc2=s=320x240:r=30:d=3", "-f", "lavfi", "-i", "sine=f=440:d=3",
                    "-f", "lavfi", "-i", "sine=f=880:d=3", "-i", m_srt,
                    "-map", "0:v", "-map", "1:a", "-map", "2:a", "-map", "3:s",
                    "-c:v", "libx264", "-preset", "ultrafast", "-pix_fmt", "yuv420p", "-c:a", "aac", "-ac", "2",
                    "-c:s", "srt", "-metadata:s:a:0", "language=eng", "-metadata:s:a:1", "language=fra", m_main}));

    // Every character that means something to a shell, to QString::arg or to an ffmpeg filter.
    const QString hostileDir = m_dir.filePath(QStringLiteral("we'ird [dir], x=1; 50%"));
    QVERIFY(QDir().mkpath(hostileDir));
    m_hostileVideo = QDir(hostileDir).filePath(QStringLiteral("vi:d'eo [1], %1 \\ok.mkv"));
    m_hostileSrt = QDir(hostileDir).filePath(QStringLiteral("su:b's [1], \\ok.srt"));
    QVERIFY(QFile::copy(m_main, m_hostileVideo));
    QVERIFY(QFile::copy(m_srt, m_hostileSrt));

    m_hd = m_dir.filePath(QStringLiteral("hd.mkv"));
    m_webm = m_dir.filePath(QStringLiteral("other.webm"));
    m_silent = m_dir.filePath(QStringLiteral("silent.mp4"));
    m_tone = m_dir.filePath(QStringLiteral("tone.flac"));
    m_mp4 = m_dir.filePath(QStringLiteral("main.mp4"));
    QVERIFY(ffmpeg({"-f", "lavfi", "-i", "testsrc2=s=640x360:r=30:d=2", "-f", "lavfi", "-i", "sine=f=440:d=2",
                    "-c:v", "libx264", "-preset", "ultrafast", "-pix_fmt", "yuv420p", "-c:a", "aac", "-ac", "2",
                    "-metadata", "title=Holiday", m_hd}));
    QVERIFY(ffmpeg({"-f", "lavfi", "-i", "testsrc=s=320x240:r=25:d=2", "-f", "lavfi", "-i", "sine=f=300:d=2",
                    "-c:v", "libvpx-vp9", "-cpu-used", "8", "-deadline", "realtime", "-c:a", "libopus", m_webm}));
    QVERIFY(ffmpeg({"-f", "lavfi", "-i", "smptebars=s=320x240:r=30:d=2", "-c:v", "libx264", "-preset", "ultrafast",
                    "-pix_fmt", "yuv420p", m_silent}));
    QVERIFY(ffmpeg({"-f", "lavfi", "-i", "sine=f=523:d=2", "-c:a", "flac", m_tone}));
    QVERIFY(ffmpeg({"-i", m_main, "-map", "0:v", "-map", "0:a", "-c", "copy", m_mp4}));

    // Picture subtitles. -copyts keeps the .sup's own times: without it ffmpeg
    // would move them to start at zero, as the .sup is a separate input.
    m_sup = m_dir.filePath(QStringLiteral("pictures.sup"));
    const QString bigSup = m_dir.filePath(QStringLiteral("pictures-1080.sup"));
    const QString palSup = m_dir.filePath(QStringLiteral("pictures-576.sup"));
    for (const auto& [path, canvas] : {qMakePair(m_sup, QSize(640, 360)), qMakePair(bigSup, QSize(1920, 1080)),
                                       qMakePair(palSup, QSize(720, 576))}) {
        QFile sup(path);
        QVERIFY(sup.open(QIODevice::WriteOnly));
        QVERIFY(sup.write(fixtureSubtitles(canvas)) > 0);
    }
    m_pgs = m_dir.filePath(QStringLiteral("bluray.mkv"));
    m_pgsBig = m_dir.filePath(QStringLiteral("bluray-1080.mkv"));
    const QString palPgs = m_dir.filePath(QStringLiteral("bluray-576.mkv"));
    for (const auto& [sup, mkv] : {qMakePair(m_sup, m_pgs), qMakePair(bigSup, m_pgsBig), qMakePair(palSup, palPgs)}) {
        QVERIFY(ffmpeg({"-copyts", "-f", "lavfi", "-i", "testsrc2=s=640x360:r=30:d=3", "-f", "lavfi", "-i", "sine=f=440:d=3",
                        "-i", sup, "-map", "0:v", "-map", "1:a", "-map", "2:s", "-c:v", "libx264", "-preset", "ultrafast",
                        "-pix_fmt", "yuv420p", "-c:a", "aac", "-c:s", "copy", mkv}));
    }
    // FFmpeg converts picture subtitles to DVD ones; -fix_sub_duration gives
    // each one the end time that the Blu-ray stream marks with a clearing cue.
    m_dvd = m_dir.filePath(QStringLiteral("dvd.mkv"));
    m_dvdMp4 = m_dir.filePath(QStringLiteral("dvd.mp4"));
    m_pictures = m_dir.filePath(QStringLiteral("pictures.mkv"));
    m_dvdBig = m_dir.filePath(QStringLiteral("dvd-576.mkv"));
    QVERIFY(ffmpeg({"-fix_sub_duration", "-i", m_pgs, "-map", "0", "-c:v", "copy", "-c:a", "copy", "-c:s", "dvdsub", m_dvd}));
    const QStringList dvdEvents = subtitleEvents(m_dvd);
    QVERIFY(!dvdEvents.isEmpty());
    m_muxShift = dvdEvents.first().section(QLatin1Char(','), 0, 0).toDouble() - kCues.first().first;
    QVERIFY2(m_muxShift > -0.001 && m_muxShift < 0.05, qPrintable(dvdEvents.first()));
    QVERIFY(ffmpeg({"-fix_sub_duration", "-i", palPgs, "-map", "0", "-c:v", "copy", "-c:a", "copy", "-c:s", "dvdsub", m_dvdBig}));
    QVERIFY(ffmpeg({"-i", m_dvd, "-map", "0", "-c", "copy", m_dvdMp4}));
    QVERIFY(ffmpeg({"-i", m_pgs, "-i", m_dvd, "-map", "0:v", "-map", "0:a", "-map", "0:s", "-map", "1:s", "-c", "copy",
                    m_pictures}));
}

QString TestEngine::probeValue(const QString& path, const QStringList& args) const
{
    QProcess process;
    process.start(m_toolchain.ffprobe(), QStringList{"-v", "error"} + args + QStringList{"-of", "csv=p=0", path});
    process.waitForFinished(30000);
    return QString::fromUtf8(process.readAllStandardOutput()).trimmed();
}

double TestEngine::psnr(const QString& path, const QString& reference) const
{
    // Frames are paired by number: containers start their clocks differently.
    QProcess process;
    process.start(m_toolchain.ffmpeg(),
                  {"-hide_banner", "-nostdin", "-i", path, "-i", reference, "-lavfi",
                   "[0:v]settb=1/30,setpts=N[a];[1:v]settb=1/30,setpts=N[b];[a][b]psnr", "-f", "null", "-"});
    process.waitForFinished(120000);
    static const QRegularExpression average(QStringLiteral("PSNR .* average:([0-9.]+|inf)"));
    const QRegularExpressionMatch match = average.match(QString::fromUtf8(process.readAllStandardError()));
    if (!match.hasMatch())
        return 0;
    return match.captured(1) == QLatin1String("inf") ? 100 : match.captured(1).toDouble();
}

QImage TestEngine::grabFrame(const QString& path, double time)
{
    FrameGrabber grabber(&m_toolchain);
    QSignalSpy ready(&grabber, &FrameGrabber::frameReady);
    FrameGrabber::Request request;
    request.path = path;
    request.time = time;
    request.maxWidth = 320;
    grabber.request(request);
    if (!ready.wait(20000))
        return QImage();
    return ready.at(0).at(0).value<QImage>();
}

QStringList TestEngine::subtitleEvents(const QString& path) const
{
    // ffprobe decodes the subtitles, so this also proves the stream is readable.
    return probeValue(path, {"-select_streams", "s:0", "-show_frames",
                             "-show_entries", "subtitle=pts_time,end_display_time,num_rects"})
        .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
}

void TestEngine::toolchainReportsCapabilities()
{
    QVERIFY(!m_toolchain.version().isEmpty());
    QVERIFY(m_toolchain.hasEncoder(QStringLiteral("libx264")));
    QVERIFY(m_toolchain.hasFilter(QStringLiteral("scale")));
    QVERIFY(!m_toolchain.hasFilter(QStringLiteral("no_such_filter")));
    if (!m_toolchain.hasFilter(QStringLiteral("subtitles")))
        qInfo("This FFmpeg has no libass: tests that burn in text subtitles are skipped");
    if (!m_toolchain.hasEncoder(QStringLiteral("libvorbis")))
        qInfo("This FFmpeg has no libvorbis: Vorbis tests are skipped");
    QVERIFY(!m_toolchain.hasEncoder(QStringLiteral("no_such_encoder")));

    Toolchain broken;
    broken.setCustomPaths(QStringLiteral("/nonexistent/ffmpeg"), QString());
    broken.detect();
    QVERIFY(!broken.available());
    QVERIFY(!broken.problem().isEmpty());
    QVERIFY(broken.hardwareProbeFinished());
}

void TestEngine::hardwareEncodersReallyWork()
{
    QVERIFY(QTest::qWaitFor([this] { return m_toolchain.hardwareProbeFinished(); }, 120000));
    qInfo().noquote() << "Hardware encoders found:" << m_toolchain.hardwareSummary().replace(QLatin1Char('\n'), QLatin1String("; "));

    const MediaInfo info = probe(m_main);
    int tested = 0;
    for (const VideoEncoderDef& def : Codecs::videoEncoders()) {
        if (!def.isHardware() || !m_toolchain.hasEncoder(def.id))
            continue;
        // What the hardware test promised must hold for real jobs, in both rate modes and with
        // filters, in Matroska and in MP4 (where HEVC is tagged hvc1: see Codecs::encodeArgs).
        for (int variant = 0; variant < 5; ++variant) {
            ConvertSettings settings;
            settings.container = variant < 3 ? QStringLiteral("mkv") : QStringLiteral("mp4");
            settings.videoEncoder = def.id;
            settings.videoQuality = def.qDefault;
            settings.videoOption = def.optionDefault;
            settings.constantQuality = variant != 1 && variant != 4;
            settings.videoBitrateKbps = 1500;
            if (variant == 2) {
                settings.maxHeight = 360;      // source is smaller, so no scaling: exercises the plain upload path
                settings.frameRate = QStringLiteral("15");
            }
            settings.normalize();
            const CommandResult result = Commands::convert(info, settings, m_toolchain.hwDevices());
            QVERIFY2(result.ok(), qPrintable(result.error));
            const QString name = QStringLiteral("hw-%1-%2.%3").arg(def.id).arg(variant).arg(settings.container);
            const Job job = run(makeJob(result, m_main, out(name)));
            QVERIFY2(job.state == Job::State::Done, qPrintable(def.id + QStringLiteral(": ") + job.error));
            QCOMPARE(probe(job.outputPath).primaryVideo()->codec, def.codec);
            // The picture itself, not just the codec: a stream that decodes to
            // garbage still has the right codec name.
            if (variant != 2) {   // variant 2 halves the frame rate, so its frames don't pair up
                const double quality = psnr(job.outputPath, m_main);
                QVERIFY2(quality > 30, qPrintable(QStringLiteral("%1: PSNR %2 dB").arg(name).arg(quality)));
            }
            ++tested;
        }
    }
    if (tested == 0)
        QSKIP("No working hardware encoder on this machine");
}

void TestEngine::tenBitIsTestedSeparately()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    // Stands in for ffmpeg on a GPU whose HEVC encoder may lack Main10, whatever
    // this machine really has. Only the hardware test encodes are faked.
    const auto makeFake = [&](const QString& name, bool tenBitWorks) {
        const QString path = dir.filePath(name);
        QFile script(path);
        if (!script.open(QIODevice::WriteOnly))
            return QString();
        script.write("#!/bin/sh\nreal='" + m_toolchain.ffmpeg().toUtf8() + "'\n"
                     "case \" $* \" in\n"
                     "*' -encoders '*) \"$real\" \"$@\"; echo ' V....D hevc_vulkan  fake'; exit 0;;\n"
                     "*color=c=black:s=320x240*)\n"
                     "  case \" $* \" in *' hevc_vulkan '*) ;; *) exit 1;; esac\n"
                     "  case \"$*\" in *p010*) exit " + QByteArray(tenBitWorks ? "0" : "1") + ";; esac\n"
                     "  exit 0;;\n"
                     "esac\n"
                     "exec \"$real\" \"$@\"\n");
        script.close();
        script.setPermissions(script.permissions() | QFile::ExeOwner);
        return path;
    };

    Toolchain limited;
    limited.setCustomPaths(makeFake(QStringLiteral("ffmpeg-8bit"), false), m_toolchain.ffprobe());
    QSignalSpy doneSpy(&limited, &Toolchain::hardwareProbeDone);
    limited.detect();
    QVERIFY(limited.available());
    QVERIFY(QTest::qWaitFor([&] { return limited.tenBitProbeFinished(); }, 30000));
    QCOMPARE(doneSpy.size(), 1);
    QVERIFY(limited.hasEncoder(QStringLiteral("hevc_vulkan")));   // still offered, for 8-bit
    QVERIFY(!limited.hasTenBit(QStringLiteral("hevc_vulkan")));
    QVERIFY(limited.hwDevices().noTenBit.contains(QStringLiteral("hevc_vulkan")));
    QVERIFY(limited.hasTenBit(QStringLiteral("libx265")));
    QVERIFY(!limited.hasTenBit(QStringLiteral("h264_vulkan")));   // H.264 hardware is 8-bit only

    Toolchain capable;
    capable.setCustomPaths(makeFake(QStringLiteral("ffmpeg-10bit"), true), m_toolchain.ffprobe());
    capable.detect();
    QVERIFY(QTest::qWaitFor([&] { return capable.tenBitProbeFinished(); }, 30000));
    QVERIFY(capable.hasTenBit(QStringLiteral("hevc_vulkan")));
    QVERIFY(capable.hwDevices().noTenBit.isEmpty());

    // The answer comes after the 8-bit one, so it must not hold the encoder list back.
    capable.detect();
    QVERIFY(!capable.tenBitProbeFinished());
    QVERIFY(QTest::qWaitFor([&] { return capable.hardwareProbeFinished(); }, 30000));
    QVERIFY(QTest::qWaitFor([&] { return capable.tenBitProbeFinished(); }, 30000));
}

void TestEngine::proberIsAsynchronous()
{
    Prober prober(&m_toolchain);
    QSignalSpy spy(&prober, &Prober::probed);
    prober.probe(m_main);
    QCOMPARE(spy.count(), 0);   // never answers from inside the call
    QVERIFY(spy.wait(20000));
    MediaInfo info = spy.at(0).at(1).value<MediaInfo>();
    QVERIFY(info.valid);
    QCOMPARE(info.audioStreams().size(), 2);
    QCOMPARE(info.audioStreams().at(1).language, QStringLiteral("fra"));
    QCOMPARE(info.subtitleStreams().size(), 1);
    QVERIFY(qAbs(info.duration - 3.0) < 0.2);

    // The second request is answered from the cache, still not from inside the call.
    spy.clear();
    prober.probe(m_main);
    QCOMPARE(spy.count(), 0);
    QVERIFY(spy.wait(5000));

    spy.clear();
    prober.probe(m_srt.left(m_srt.size() - 4) + QStringLiteral(".missing"));
    QVERIFY(spy.wait(20000));
    info = spy.at(0).at(1).value<MediaInfo>();
    QVERIFY(!info.valid);
    QVERIFY(!info.error.isEmpty());
}

void TestEngine::everyPresetConverts_data()
{
    QTest::addColumn<ConvertSettings>("settings");
    const PresetStore store(m_dir.filePath(QStringLiteral("presets.json")));
    for (const Preset& preset : store.presets())
        QTest::newRow(qPrintable(preset.name)) << preset.settings;
}

void TestEngine::everyPresetConverts()
{
    QFETCH(ConvertSettings, settings);
    const MediaInfo info = probe(m_main);
    const CommandResult result = Commands::convert(info, settings, m_toolchain.hwDevices());
    QVERIFY2(result.ok(), qPrintable(result.error));
    const QString name = QString::fromLatin1(QTest::currentDataTag()).replace(QLatin1Char('/'), QLatin1Char('-'));
    const Job job = run(makeJob(result, m_main, out(name + QLatin1Char('.') + settings.container)));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    QCOMPARE(job.progress, 1.0);
    QCOMPARE(job.outputSize, QFileInfo(job.outputPath).size());

    const MediaInfo made = probe(job.outputPath);
    QVERIFY(made.valid);
    const ContainerDef* container = Codecs::container(settings.container);
    QCOMPARE(made.hasVideo(), !container->audioOnly);
    QVERIFY(made.hasAudio());
    if (const VideoEncoderDef* video = Codecs::videoEncoder(settings.videoEncoder); video && !container->audioOnly)
        QCOMPARE(made.primaryVideo()->codec, video->codec);
    if (const AudioEncoderDef* audio = Codecs::audioEncoder(settings.audioEncoder))
        QCOMPARE(made.primaryAudio()->codec, audio->codec);
    QVERIFY2(qAbs(made.duration - 3.0) < 0.4, qPrintable(QString::number(made.duration)));
    QVERIFY(leftovers(m_outDir).isEmpty());
}

void TestEngine::hostileFileNames()
{
    const MediaInfo info = probe(m_hostileVideo);
    QVERIFY2(info.valid, qPrintable(info.error));
    const QString folder = QFileInfo(m_hostileVideo).absolutePath();

    // Plain conversion, written next to the awkwardly named source.
    Job job = run(makeJob(Commands::convert(info, ConvertSettings()), m_hostileVideo,
                          QDir(folder).filePath(QStringLiteral("re'sult [2], %2.mp4"))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));

    // Subtitle burn-in: both paths travel inside an ffmpeg filter description.
    // Needs libass, which some builds leave out.
    CommandResult result;
    if (m_toolchain.hasFilter(QStringLiteral("subtitles"))) {
        SubtitleOptions options = subtitleOptions();
        options.action = SubtitleOptions::Action::BurnIn;
        options.subtitleFile = m_hostileSrt;
        options.fontSize = 28;
        options.top = true;
        result = Commands::subtitles(info, options);
        QVERIFY2(result.ok(), qPrintable(result.error));
        job = run(makeJob(result, m_hostileVideo, out(QStringLiteral("burned-file.mkv"))));
        QVERIFY2(job.state == Job::State::Done, qPrintable(job.error + QLatin1Char('\n') + job.log.right(600)));

        options.fromFile = false;   // the video's own track: the video path is the filter argument
        options.track = 0;
        result = Commands::subtitles(info, options);
        QVERIFY2(result.ok(), qPrintable(result.error));
        job = run(makeJob(result, m_hostileVideo, out(QStringLiteral("burned-track.mkv"))));
        QVERIFY2(job.state == Job::State::Done, qPrintable(job.error + QLatin1Char('\n') + job.log.right(600)));
    }

    // Joining without re-encoding: the paths go through the concat list file.
    const QString list = m_dir.filePath(QStringLiteral("list.txt"));
    QFile listFile(list);
    QVERIFY(listFile.open(QIODevice::WriteOnly));
    listFile.write(Commands::concatList({m_hostileVideo, m_main}).toUtf8());
    listFile.close();
    result = Commands::merge({info, probe(m_main)}, MergeOptions(), QStringLiteral("mkv"), list);
    QVERIFY2(result.ok(), qPrintable(result.error));
    {
        JobQueue queue(&m_toolchain);
        Job merge = makeJob(result, m_hostileVideo, out(QStringLiteral("joined.mkv")));
        merge.inputs << m_main;
        merge.tempFiles << list;
        const int id = queue.add(merge);
        QVERIFY(QTest::qWaitFor([&] { return !queue.job(id)->isActive(); }, kJobTimeoutMs));
        QVERIFY2(queue.job(id)->state == Job::State::Done, qPrintable(queue.job(id)->error));
        QVERIFY(qAbs(probe(queue.job(id)->outputPath).duration - 6.0) < 0.5);
        QVERIFY(QFileInfo::exists(list));   // kept while the job is listed, so Retry still works
        queue.remove(id);
        QVERIFY(!QFileInfo::exists(list));  // and cleaned up when it leaves
    }
}

void TestEngine::surroundToOpus()
{
    // libopus refuses this layout unless the channel count is given explicitly.
    const QString source = m_dir.filePath(QStringLiteral("side.ac3"));
    QVERIFY(ffmpeg({"-f", "lavfi", "-i", "sine=f=440:d=1", "-ac", "6", "-channel_layout", "5.1(side)",
                    "-c:a", "ac3", source}));
    const MediaInfo info = probe(source);
    QCOMPARE(info.primaryAudio()->channelLayout, QStringLiteral("5.1(side)"));

    ConvertSettings settings;
    settings.container = QStringLiteral("opus");
    settings.normalize();
    const Job job = run(makeJob(Commands::convert(info, settings), source, out(QStringLiteral("surround.opus"))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    QCOMPARE(probe(job.outputPath).primaryAudio()->channels, 6);
}

void TestEngine::oddDimensions()
{
    const QString source = m_dir.filePath(QStringLiteral("odd.mkv"));
    QVERIFY(ffmpeg({"-f", "lavfi", "-i", "testsrc2=s=321x241:r=30:d=1", "-c:v", "ffv1", source}));
    const Job job = run(makeJob(Commands::convert(probe(source), ConvertSettings()), source, out(QStringLiteral("odd.mp4"))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    const MediaInfo made = probe(job.outputPath);
    QCOMPARE(made.primaryVideo()->width, 320);
    QCOMPARE(made.primaryVideo()->height, 240);
}

void TestEngine::trimmedFileHasExactLength()
{
    // The source has a subtitle line on screen at the cut; it must not stretch the result.
    const MediaInfo info = probe(m_main);
    TrimOptions options;
    options.start = 1.0;
    options.end = 2.0;
    options.reencode = true;
    Job job = run(makeJob(Commands::trim(info, options), m_main, out(QStringLiteral("cut-precise.mkv"))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    QVERIFY2(qAbs(probe(job.outputPath).duration - 1.0) < 0.12, qPrintable(QString::number(probe(job.outputPath).duration)));

    options.reencode = false;
    job = run(makeJob(Commands::trim(info, options), m_main, out(QStringLiteral("cut-fast.mkv"))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    const MediaInfo fast = probe(job.outputPath);
    QCOMPARE(fast.primaryVideo()->codec, QStringLiteral("h264"));   // untouched stream
    QVERIFY(fast.duration >= 0.95 && fast.duration <= 2.2);          // may start early, on a keyframe
}

void TestEngine::existingFileIsNeverOverwritten()
{
    const QString target = out(QStringLiteral("precious.mp4"));
    QFile precious(target);
    QVERIFY(precious.open(QIODevice::WriteOnly));
    precious.write("do not lose me");
    precious.close();
    const QByteArray before = fileBytes(target);

    Job job = makeJob(Commands::convert(probe(m_main), ConvertSettings()), m_main, target);
    job.overwrite = false;
    job = run(job);
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    QCOMPARE(fileBytes(target), before);
    QCOMPARE(job.outputPath, out(QStringLiteral("precious (1).mp4")));   // the job reports where it really went
    QVERIFY(probe(job.outputPath).valid);
    QVERIFY(leftovers(m_outDir).isEmpty());
}

void TestEngine::overwriteReplacesWhenAsked()
{
    const QString target = out(QStringLiteral("replace-me.mp4"));
    QFile old(target);
    QVERIFY(old.open(QIODevice::WriteOnly));
    old.write("old contents");
    old.close();

    Job job = makeJob(Commands::convert(probe(m_main), ConvertSettings()), m_main, target);
    job.overwrite = true;
    job = run(job);
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    QCOMPARE(job.outputPath, target);
    QVERIFY(probe(target).valid);
}

void TestEngine::outputOverSourceIsRefused()
{
    const QString copy = m_dir.filePath(QStringLiteral("self.mkv"));
    QVERIFY(QFile::copy(m_main, copy));
    const QByteArray before = fileBytes(copy);

    ConvertSettings settings;
    settings.container = QStringLiteral("mkv");
    Job job = makeJob(Commands::convert(probe(copy), settings), copy, copy);
    job.overwrite = true;   // even when replacing is allowed
    job = run(job);
    QCOMPARE(job.state, Job::State::Failed);
    QVERIFY(!job.error.isEmpty());
    QCOMPARE(fileBytes(copy), before);

    // The same file reached through a symbolic link is still the same file.
    const QString link = m_dir.filePath(QStringLiteral("link.mkv"));
    QVERIFY(QFile::link(copy, link));
    job = makeJob(Commands::convert(probe(copy), settings), copy, link);
    job.overwrite = true;
    job = run(job);
    QCOMPARE(job.state, Job::State::Failed);
    QCOMPARE(fileBytes(copy), before);
}

void TestEngine::missingInputFailsCleanly()
{
    MediaInfo info = probe(m_main);
    info.path = m_dir.filePath(QStringLiteral("gone.mkv"));   // as if deleted after it was added
    const QString target = out(QStringLiteral("from-missing.mp4"));
    const Job job = run(makeJob(Commands::convert(info, ConvertSettings()), info.path, target));
    QCOMPARE(job.state, Job::State::Failed);
    QVERIFY2(job.error.contains(QStringLiteral("No such file")), qPrintable(job.error));
    QVERIFY(!QFileInfo::exists(target));
    QVERIFY(leftovers(m_outDir).isEmpty());
}

void TestEngine::badArgumentFailsCleanly()
{
    ConvertSettings settings;
    settings.extraArgs = QStringLiteral("-definitely_not_an_option 1");
    const QString target = out(QStringLiteral("bad-argument.mp4"));
    const Job job = run(makeJob(Commands::convert(probe(m_main), settings), m_main, target));
    QCOMPARE(job.state, Job::State::Failed);
    QVERIFY2(job.error.contains(QStringLiteral("definitely_not_an_option")), qPrintable(job.error));
    QVERIFY(!QFileInfo::exists(target));
    QVERIFY(leftovers(m_outDir).isEmpty());
}

void TestEngine::cancelLeavesNothingBehind()
{
    JobQueue queue(&m_toolchain);
    QAbstractItemModelTester tester(&queue, QAbstractItemModelTester::FailureReportingMode::QtTest);
    const QString target = out(QStringLiteral("cancelled.mp4"));
    const int id = queue.add(slowJob(target));
    QVERIFY(QTest::qWaitFor([&] { return queue.job(id)->progress > 0; }, 60000));
    QVERIFY(!leftovers(m_outDir).isEmpty());   // it really was writing

    queue.cancel(id);
    QVERIFY(QTest::qWaitFor([&] { return !queue.job(id)->isActive(); }, 10000));
    QCOMPARE(queue.job(id)->state, Job::State::Cancelled);
    QVERIFY(!QFileInfo::exists(target));
    QVERIFY(leftovers(m_outDir).isEmpty());
}

void TestEngine::twoJobsForOneNameBothSurvive()
{
    JobQueue queue(&m_toolchain);
    const QString target = out(QStringLiteral("twin.mp4"));
    const CommandResult result = Commands::convert(probe(m_main), ConvertSettings());
    const int first = queue.add(makeJob(result, m_main, target));
    const int second = queue.add(makeJob(result, m_main, target));
    QVERIFY(QTest::qWaitFor([&] { return !queue.hasActiveJobs(); }, kJobTimeoutMs));
    QCOMPARE(queue.job(first)->state, Job::State::Done);
    QCOMPARE(queue.job(second)->state, Job::State::Done);
    QVERIFY(queue.job(first)->outputPath != queue.job(second)->outputPath);
    QVERIFY(probe(queue.job(first)->outputPath).valid);
    QVERIFY(probe(queue.job(second)->outputPath).valid);
}

void TestEngine::sameDestinationJobsStaySeparate()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString target = dir.filePath(QStringLiteral("shared.mp4"));
    QFile old(target);
    QVERIFY(old.open(QIODevice::WriteOnly));
    old.write("an earlier result");
    old.close();

    JobQueue queue(&m_toolchain);
    queue.setPaused(true);
    queue.setMaxParallel(2);
    Job wide = lavfiJob(target, QStringLiteral("testsrc2=s=640x360:r=30:d=2"));
    Job small = lavfiJob(target, QStringLiteral("smptebars=s=320x240:r=30:d=1"));
    wide.overwrite = true;
    small.overwrite = true;
    const int wideId = queue.add(wide);
    const int smallId = queue.add(small);
    queue.setPaused(false);
    QVERIFY(QTest::qWaitFor([&] { return !queue.hasActiveJobs(); }, kJobTimeoutMs));

    QVERIFY2(queue.job(wideId)->state == Job::State::Done, qPrintable(queue.job(wideId)->error));
    QVERIFY2(queue.job(smallId)->state == Job::State::Done, qPrintable(queue.job(smallId)->error));
    QVERIFY(queue.job(wideId)->outputPath != queue.job(smallId)->outputPath);
    QCOMPARE(probe(queue.job(wideId)->outputPath).primaryVideo()->displaySize().width(), 640);
    QCOMPARE(probe(queue.job(smallId)->outputPath).primaryVideo()->displaySize().width(), 320);
    QVERIFY(leftovers(dir.path()).isEmpty());
}

void TestEngine::destinationOnATemporaryFile()
{
    // The destination is added while the other job is already writing that name.
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString target = dir.filePath(QStringLiteral("x.mp4"));
        const QString temp = dir.filePath(QStringLiteral("x.part.mp4"));

        JobQueue queue(&m_toolchain);
        queue.setMaxParallel(2);
        const int longId = queue.add(lavfiJob(target, QStringLiteral("testsrc2=s=640x360:r=30:d=3"), true));
        QVERIFY(QTest::qWaitFor([&] { return QFileInfo::exists(temp); }, kJobTimeoutMs));
        Job late = lavfiJob(temp, QStringLiteral("smptebars=s=320x240:r=30:d=1"));
        late.overwrite = true;
        const int lateId = queue.add(late);
        QVERIFY(QTest::qWaitFor([&] { return !queue.hasActiveJobs(); }, kJobTimeoutMs));

        QVERIFY2(queue.job(longId)->state == Job::State::Done, qPrintable(queue.job(longId)->error));
        QVERIFY2(queue.job(lateId)->state == Job::State::Done, qPrintable(queue.job(lateId)->error));
        QCOMPARE(queue.job(longId)->outputPath, target);
        QVERIFY(queue.job(lateId)->outputPath != target);
        QCOMPARE(probe(target).primaryVideo()->displaySize().width(), 640);
        QCOMPARE(probe(queue.job(lateId)->outputPath).primaryVideo()->displaySize().width(), 320);
    }
    // The other job's destination is already known when this one picks a temporary name.
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString target = dir.filePath(QStringLiteral("x.mp4"));
        const QString claimed = dir.filePath(QStringLiteral("x.part.mp4"));

        JobQueue queue(&m_toolchain);
        queue.setPaused(true);
        queue.setMaxParallel(2);
        Job first = lavfiJob(claimed, QStringLiteral("smptebars=s=320x240:r=30:d=1"));
        first.overwrite = true;
        const int firstId = queue.add(first);
        const int secondId = queue.add(lavfiJob(target, QStringLiteral("testsrc2=s=640x360:r=30:d=2"), true));
        queue.setPaused(false);
        QVERIFY(QTest::qWaitFor([&] { return !queue.hasActiveJobs(); }, kJobTimeoutMs));

        QVERIFY2(queue.job(firstId)->state == Job::State::Done, qPrintable(queue.job(firstId)->error));
        QVERIFY2(queue.job(secondId)->state == Job::State::Done, qPrintable(queue.job(secondId)->error));
        QCOMPARE(queue.job(firstId)->outputPath, claimed);
        QCOMPARE(queue.job(secondId)->outputPath, target);
        QCOMPARE(probe(claimed).primaryVideo()->displaySize().width(), 320);
        QCOMPARE(probe(target).primaryVideo()->displaySize().width(), 640);
    }
}

void TestEngine::replacingAQueuedJobsInputFails()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("source.mp4"));
    QVERIFY(QFile::copy(m_main, source));
    const QString alias = dir.filePath(QStringLiteral("alias.mp4"));
    const QString aliasName = QStringLiteral("alias.mp4");
    QVERIFY(QFile::link(source, alias));
    const QByteArray before = fileBytes(source);

    JobQueue queue(&m_toolchain);
    queue.setPaused(true);
    // Reached through a symbolic link, so the two paths differ as text.
    Job writer = lavfiJob(alias, QStringLiteral("smptebars=s=320x240:r=30:d=1"));
    writer.overwrite = true;
    const int writerId = queue.add(writer);
    const CommandResult read = Commands::convert(probe(source), ConvertSettings());
    const int readerId = queue.add(makeJob(read, source, dir.filePath(QStringLiteral("result.mp4"))));
    queue.setPaused(false);
    QVERIFY(QTest::qWaitFor([&] { return !queue.hasActiveJobs(); }, kJobTimeoutMs));

    QCOMPARE(queue.job(writerId)->state, Job::State::Failed);
    QVERIFY2(queue.job(writerId)->error.contains(aliasName), qPrintable(queue.job(writerId)->error));
    QVERIFY2(queue.job(readerId)->state == Job::State::Done, qPrintable(queue.job(readerId)->error));
    QCOMPARE(fileBytes(source), before);
    QVERIFY(QFileInfo(alias).isSymLink());
}

void TestEngine::allFinishedOnceWhenLastJobFailsAtStart()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    JobQueue queue(&m_toolchain);
    QSignalSpy spy(&queue, &JobQueue::allFinished);
    const int good = queue.add(lavfiJob(dir.filePath(QStringLiteral("a.mp4")),
                                        QStringLiteral("testsrc2=s=160x120:r=30:d=1")));
    const int bad = queue.add(lavfiJob(QStringLiteral("/proc/nope/b.mp4"),
                                       QStringLiteral("testsrc2=s=160x120:r=30:d=1")));
    QVERIFY(QTest::qWaitFor([&] { return !queue.hasActiveJobs(); }, kJobTimeoutMs));
    QTest::qWait(150);
    QCOMPARE(queue.job(good)->state, Job::State::Done);
    QCOMPARE(queue.job(bad)->state, Job::State::Failed);
    QCOMPARE(spy.size(), 1);
}

void TestEngine::queueControls()
{
    JobQueue queue(&m_toolchain);
    QAbstractItemModelTester tester(&queue, QAbstractItemModelTester::FailureReportingMode::QtTest);
    QSignalSpy allFinished(&queue, &JobQueue::allFinished);
    const CommandResult result = Commands::convert(probe(m_main), ConvertSettings());

    // A paused queue starts nothing.
    queue.setPaused(true);
    const int waiting = queue.add(makeJob(result, m_main, out(QStringLiteral("paused.mp4"))));
    QTest::qWait(400);
    QCOMPARE(queue.job(waiting)->state, Job::State::Queued);
    QVERIFY(queue.reservedOutputs().contains(out(QStringLiteral("paused.mp4"))));

    // Cancelling a job that never ran, then retrying it.
    queue.cancel(waiting);
    QCOMPARE(queue.job(waiting)->state, Job::State::Cancelled);
    queue.retry(waiting);
    QCOMPARE(queue.job(waiting)->state, Job::State::Queued);
    queue.setPaused(false);
    QVERIFY(QTest::qWaitFor([&] { return !queue.job(waiting)->isActive(); }, kJobTimeoutMs));
    QCOMPARE(queue.job(waiting)->state, Job::State::Done);

    // A failed job can be retried once its cause is gone.
    const QString late = m_dir.filePath(QStringLiteral("late.mkv"));
    MediaInfo info = probe(m_main);
    info.path = late;
    const int failing = queue.add(makeJob(Commands::convert(info, ConvertSettings()), late, out(QStringLiteral("late.mp4"))));
    QVERIFY(QTest::qWaitFor([&] { return !queue.job(failing)->isActive(); }, kJobTimeoutMs));
    QCOMPARE(queue.job(failing)->state, Job::State::Failed);
    QVERIFY(QFile::copy(m_main, late));
    queue.retry(failing);
    QVERIFY(QTest::qWaitFor([&] { return !queue.job(failing)->isActive(); }, kJobTimeoutMs));
    QCOMPARE(queue.job(failing)->state, Job::State::Done);

    // Removing a running job stops it and takes it off the list.
    const QString target = out(QStringLiteral("removed.mp4"));
    const int running = queue.add(slowJob(target));
    QVERIFY(QTest::qWaitFor([&] { return queue.job(running)->progress > 0; }, 60000));
    queue.remove(running);
    QVERIFY(QTest::qWaitFor([&] { return queue.job(running) == nullptr; }, 10000));
    QVERIFY(!QFileInfo::exists(target));
    QVERIFY(leftovers(m_outDir).isEmpty());

    QCOMPARE(queue.jobCount(), 2);
    queue.clearFinished();
    QCOMPARE(queue.jobCount(), 0);
    QVERIFY(allFinished.count() >= 1);
}

void TestEngine::parallelLimitIsRespected()
{
    JobQueue queue(&m_toolchain);
    queue.setMaxParallel(2);
    int mostAtOnce = 0;
    connect(&queue, &JobQueue::activityChanged, this,
            [&] { mostAtOnce = qMax(mostAtOnce, queue.count(Job::State::Running)); });
    QList<int> ids;
    for (int i = 0; i < 3; ++i)
        ids << queue.add(slowJob(out(QStringLiteral("parallel-%1.mp4").arg(i))));
    QVERIFY(QTest::qWaitFor([&] { return queue.count(Job::State::Running) == 2; }, 30000));
    QTest::qWait(800);
    QCOMPARE(queue.count(Job::State::Running), 2);
    QCOMPARE(queue.count(Job::State::Queued), 1);
    QCOMPARE(mostAtOnce, 2);

    queue.cancelAll();
    QVERIFY(QTest::qWaitFor([&] { return !queue.hasActiveJobs(); }, 15000));
    for (int id : ids)
        QCOMPARE(queue.job(id)->state, Job::State::Cancelled);   // the waiting one must not sneak in
    QVERIFY(leftovers(m_outDir).isEmpty());
}

void TestEngine::shutdownLeavesNothingBehind()
{
    const QString target = out(QStringLiteral("shutdown.mp4"));
    {
        JobQueue queue(&m_toolchain);
        const int id = queue.add(slowJob(target));
        QVERIFY(QTest::qWaitFor([&] { return queue.job(id)->progress > 0; }, 60000));
        queue.shutdown();
    }
    QVERIFY(!QFileInfo::exists(target));
    QVERIFY(leftovers(m_outDir).isEmpty());
}

void TestEngine::progressNeverGoesBackwards()
{
    JobQueue queue(&m_toolchain);
    Job job;
    job.tool = QStringLiteral("Test");
    job.title = QStringLiteral("progress.mp4");
    job.outputPath = out(QStringLiteral("progress.mp4"));
    job.args = {"-f", "lavfi", "-i", "testsrc2=s=1280x720:r=30:d=6", "-c:v", "libx264", "-preset", "slower"};
    job.duration = 6;

    QList<double> seen;
    QString runningDetails;
    int id = 0;
    connect(&queue, &JobQueue::jobChanged, this, [&](int changed) {
        const Job* current = queue.job(changed);
        if (!current || current->state != Job::State::Running)
            return;
        seen << current->progress;
        runningDetails = queue.data(queue.index(queue.rowOf(changed), JobQueue::DetailsColumn)).toString();
    });
    id = queue.add(job);
    QVERIFY(QTest::qWaitFor([&] { return !queue.job(id)->isActive(); }, kJobTimeoutMs));
    QVERIFY2(queue.job(id)->state == Job::State::Done, qPrintable(queue.job(id)->error));
    QCOMPARE(queue.job(id)->progress, 1.0);

    QVERIFY2(seen.size() >= 3, "expected several progress reports");
    for (int i = 0; i < seen.size(); ++i) {
        QVERIFY(seen.at(i) >= 0.0 && seen.at(i) < 1.0);   // 100% is reserved for "really finished"
        if (i > 0)
            QVERIFY(seen.at(i) >= seen.at(i - 1));
    }
    QVERIFY2(runningDetails.contains(QStringLiteral("speed")) || runningDetails.contains(QStringLiteral("left")),
             qPrintable(runningDetails));
    const QString doneDetails = queue.data(queue.index(queue.rowOf(id), JobQueue::DetailsColumn)).toString();
    QVERIFY2(doneDetails.contains(QStringLiteral("took")), qPrintable(doneDetails));
}

void TestEngine::frameGrabberDeliversFrames()
{
    FrameGrabber grabber(&m_toolchain);
    QSignalSpy ready(&grabber, &FrameGrabber::frameReady);
    QSignalSpy failed(&grabber, &FrameGrabber::failed);

    FrameGrabber::Request request;
    request.path = m_main;
    request.time = 1.0;
    request.maxWidth = 200;
    grabber.request(request);
    QVERIFY(ready.wait(20000));
    QImage plain = ready.at(0).at(0).value<QImage>();
    QCOMPARE(plain.width(), 200);

    // Requests in quick succession: only the newest one is answered.
    ready.clear();
    request.time = 0.5;
    grabber.request(request);
    request.time = 1.0;
    grabber.request(request);
    QVERIFY(ready.wait(20000));
    QTest::qWait(600);
    QCOMPARE(ready.count(), 1);
    plain = ready.at(0).at(0).value<QImage>();

    // With the subtitle filter the same frame carries text, so the pictures differ.
    if (m_toolchain.hasFilter(QStringLiteral("subtitles"))) {
        ready.clear();
        SubtitleOptions options = subtitleOptions();
        options.subtitleFile = m_hostileSrt;
        request.preFilter = Commands::subtitleFilter(probe(m_main), options);
        request.copyTimestamps = true;
        grabber.request(request);
        QVERIFY(ready.wait(20000));
        const QImage subtitled = ready.at(0).at(0).value<QImage>();
        QCOMPARE(subtitled.size(), plain.size());
        QVERIFY(subtitled != plain);
    }

    // Past the end of the file there is no frame, and that is reported rather than hanging.
    request.preFilter.clear();
    request.copyTimestamps = false;
    request.time = 60;
    grabber.request(request);
    QVERIFY(failed.wait(20000));
}

void TestEngine::convertOptions()
{
    const MediaInfo hd = probe(m_hd);
    const MediaInfo main = probe(m_main);
    int serial = 0;
    // Converts `source` with edited settings and returns what ffprobe says about the result.
    auto convert = [&](const MediaInfo& source, const std::function<void(ConvertSettings&)>& edit) {
        ConvertSettings settings;
        edit(settings);
        settings.normalize();
        const CommandResult result = Commands::convert(source, settings, m_toolchain.hwDevices());
        if (!result.ok()) {
            qWarning().noquote() << "could not build:" << result.error;
            return MediaInfo();
        }
        const Job job = run(makeJob(result, source.path,
                                    out(QStringLiteral("option-%1.%2").arg(++serial).arg(settings.container))));
        if (job.state != Job::State::Done) {
            qWarning().noquote() << "job failed:" << job.error;
            return MediaInfo();
        }
        return probe(job.outputPath);
    };

    // Resolution: fitted inside the 240p box, never stretched, even numbers.
    MediaInfo made = convert(hd, [](ConvertSettings& s) { s.maxHeight = 240; });
    QVERIFY(made.valid);
    QCOMPARE(made.primaryVideo()->width, 426);
    QCOMPARE(made.primaryVideo()->height, 240);
    made = convert(hd, [](ConvertSettings& s) { s.maxHeight = 1080; });   // already smaller: left alone
    QCOMPARE(made.primaryVideo()->width, 640);

    made = convert(hd, [](ConvertSettings& s) { s.frameRate = QStringLiteral("15"); });
    QVERIFY(made.valid);
    QVERIFY2(qAbs(made.primaryVideo()->frameRate - 15.0) < 0.1, qPrintable(QString::number(made.primaryVideo()->frameRate)));

    made = convert(hd, [](ConvertSettings& s) {
        s.constantQuality = false;
        s.videoBitrateKbps = 300;
    });
    QVERIFY(made.valid);
    const MediaInfo generous = convert(hd, [](ConvertSettings& s) {
        s.constantQuality = false;
        s.videoBitrateKbps = 3000;
    });
    QVERIFY2(generous.size > made.size, "a higher target bitrate must make a bigger file");

    made = convert(hd, [](ConvertSettings& s) {
        s.container = QStringLiteral("mkv");
        s.videoEncoder = QStringLiteral("libx265");
        s.videoOption = QStringLiteral("ultrafast");
        s.bitDepth = 10;
    });
    QVERIFY(made.valid);
    QCOMPARE(made.primaryVideo()->codec, QStringLiteral("hevc"));
    QVERIFY2(made.primaryVideo()->isTenBit(), qPrintable(made.primaryVideo()->pixelFormat));

    // Audio: one track by default, all on request, none, and a forced layout.
    QCOMPARE(convert(main, [](ConvertSettings&) {}).audioStreams().size(), 1);
    QCOMPARE(convert(main, [](ConvertSettings& s) { s.allAudioTracks = true; }).audioStreams().size(), 2);
    made = convert(main, [](ConvertSettings& s) { s.audioEncoder = QStringLiteral("none"); });
    QVERIFY(made.valid);
    QVERIFY(made.hasVideo());
    QVERIFY(!made.hasAudio());
    made = convert(hd, [](ConvertSettings& s) {
        s.audioChannels = 1;
        s.audioSampleRate = 48000;
    });
    QCOMPARE(made.primaryAudio()->channels, 1);
    QCOMPARE(made.primaryAudio()->sampleRate, 48000);

    // A trim window set in the converter.
    made = convert(hd, [](ConvertSettings& s) {
        s.trimStartEnabled = true;
        s.trimStart = 0.5;
        s.trimEndEnabled = true;
        s.trimEnd = 1.5;
    });
    QVERIFY2(qAbs(made.duration - 1.0) < 0.12, qPrintable(QString::number(made.duration)));

    // Metadata travels along unless it is stripped.
    made = convert(hd, [](ConvertSettings&) {});
    QCOMPARE(probeValue(made.path, {"-show_entries", "format_tags=title"}), QStringLiteral("Holiday"));
    made = convert(hd, [](ConvertSettings& s) { s.stripMetadata = true; });
    QVERIFY(made.valid);
    QVERIFY(probeValue(made.path, {"-show_entries", "format_tags=title"}).isEmpty());
}

void TestEngine::bitrateSameAsSource()
{
    // An MP4 states each track's rate: 1500 kb/s of video, 96 of audio.
    const QString source = m_dir.filePath(QStringLiteral("rated.mp4"));
    QVERIFY(ffmpeg({"-f", "lavfi", "-i", "testsrc2=s=640x360:r=30:d=6", "-f", "lavfi", "-i", "sine=f=440:d=6",
                    "-c:v", "libx264", "-preset", "veryfast", "-b:v", "1500k", "-c:a", "aac", "-b:a", "96k", source}));
    const MediaInfo info = probe(source);
    const int videoKbps = int((info.primaryVideo()->bitRate + 500) / 1000);
    const int audioKbps = int((info.primaryAudio()->bitRate + 500) / 1000);
    QVERIFY2(videoKbps > 1000 && audioKbps > 60, qPrintable(QStringLiteral("%1 / %2").arg(videoKbps).arg(audioKbps)));

    ConvertSettings settings;
    settings.container = QStringLiteral("mkv");
    settings.constantQuality = false;
    settings.videoBitrateKbps = 0;
    settings.audioBitrateKbps = 0;
    settings.videoOption = QStringLiteral("veryfast");
    const CommandResult result = Commands::convert(info, settings);
    QVERIFY2(result.ok(), qPrintable(result.error));
    const QString command = result.args.join(QLatin1Char(' '));
    QVERIFY2(command.contains(QStringLiteral("-b:v %1k").arg(videoKbps)), qPrintable(command));
    QVERIFY2(command.contains(QStringLiteral("-b:a:0 %1k").arg(audioKbps)), qPrintable(command));
    QVERIFY2(result.notes.isEmpty(), qPrintable(result.notes.join(QLatin1Char('\n'))));

    const Job job = run(makeJob(result, source, out(QStringLiteral("rated-same.mkv"))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    // The same rates make a file of about the same size.
    const double ratio = double(QFileInfo(job.outputPath).size()) / double(QFileInfo(source).size());
    QVERIFY2(ratio > 0.7 && ratio < 1.4, qPrintable(QString::number(ratio)));

    // FFmpeg's own Matroska files state no rate per track: it is estimated from the whole file.
    const MediaInfo mkv = probe(m_main);
    QCOMPARE(mkv.primaryVideo()->bitRate, 0);
    const CommandResult estimated = Commands::convert(mkv, settings);
    QVERIFY2(estimated.ok(), qPrintable(estimated.error));
    QVERIFY(estimated.notes.join(QLatin1Char(' ')).contains(QLatin1String("estimated")));
    const Job second = run(makeJob(estimated, m_main, out(QStringLiteral("main-same.mkv"))));
    QVERIFY2(second.state == Job::State::Done, qPrintable(second.error));
}

void TestEngine::subtitlesFollowTheContainer()
{
    const MediaInfo main = probe(m_main);
    QCOMPARE(main.subtitleStreams().first().codec, QStringLiteral("subrip"));
    QString mp4Result;

    const QList<QPair<QString, QString>> expectations = {
        {QStringLiteral("mp4"), QStringLiteral("mov_text")},
        {QStringLiteral("mkv"), QStringLiteral("subrip")},
        {QStringLiteral("webm"), QStringLiteral("webvtt")},
    };
    for (const auto& [container, codec] : expectations) {
        ConvertSettings settings;
        settings.container = container;
        settings.keepSubtitles = true;
        settings.normalize();
        const CommandResult result = Commands::convert(main, settings);
        QVERIFY2(result.ok(), qPrintable(result.error));
        const Job job = run(makeJob(result, m_main, out(QStringLiteral("subs.") + container)));
        QVERIFY2(job.state == Job::State::Done, qPrintable(container + QStringLiteral(": ") + job.error));
        const MediaInfo made = probe(job.outputPath);
        QCOMPARE(made.subtitleStreams().size(), 1);
        QCOMPARE(made.subtitleStreams().first().codec, codec);
        if (container == QLatin1String("mp4"))
            mp4Result = job.outputPath;
    }

    // And back: MP4's own subtitle format cannot live in Matroska, so it is converted, not copied.
    ConvertSettings settings;
    settings.container = QStringLiteral("mkv");
    settings.videoEncoder = QStringLiteral("copy");
    settings.audioEncoder = QStringLiteral("copy");
    settings.keepSubtitles = true;
    const Job job = run(makeJob(Commands::convert(probe(mp4Result), settings), mp4Result, out(QStringLiteral("subs-back.mkv"))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    QCOMPARE(probe(job.outputPath).subtitleStreams().first().codec, QStringLiteral("subrip"));
}

void TestEngine::audioOnlySources()
{
    // A video preset given a file with no picture still does the sensible thing.
    const MediaInfo tone = probe(m_tone);
    Job job = run(makeJob(Commands::convert(tone, ConvertSettings()), m_tone, out(QStringLiteral("tone.mp4"))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    MediaInfo made = probe(job.outputPath);
    QVERIFY(!made.hasVideo());
    QCOMPARE(made.primaryAudio()->codec, QStringLiteral("aac"));

    if (m_toolchain.hasEncoder(QStringLiteral("libvorbis"))) {
        ConvertSettings settings;
        settings.container = QStringLiteral("ogg");
        settings.normalize();
        job = run(makeJob(Commands::convert(probe(m_main), settings), m_main, out(QStringLiteral("main.ogg"))));
        QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
        made = probe(job.outputPath);
        QVERIFY(!made.hasVideo());
        QCOMPARE(made.primaryAudio()->codec, QStringLiteral("vorbis"));
    }

    // Trimming sound alone, both ways.
    TrimOptions options;
    options.start = 0.5;
    options.end = 1.5;
    for (const bool reencode : {false, true}) {
        options.reencode = reencode;
        job = run(makeJob(Commands::trim(tone, options), m_tone,
                          out(reencode ? QStringLiteral("tone-precise.flac") : QStringLiteral("tone-fast.flac"))));
        QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
        QVERIFY2(qAbs(probe(job.outputPath).duration - 1.0) < 0.15, qPrintable(QString::number(probe(job.outputPath).duration)));
    }
}

void TestEngine::gifVariants_data()
{
    QTest::addColumn<bool>("loop");
    QTest::addColumn<QString>("dither");
    QTest::newRow("smooth, looping") << true << QStringLiteral("sierra2_4a");
    QTest::newRow("patterned, once") << false << QStringLiteral("bayer");
    QTest::newRow("no dither") << true << QStringLiteral("none");
}

void TestEngine::gifVariants()
{
    QFETCH(bool, loop);
    QFETCH(QString, dither);
    GifOptions options;
    options.start = 0.2;
    options.end = 1.2;
    options.width = 320;
    options.fps = 10;
    options.loop = loop;
    options.dither = dither;
    const CommandResult result = Commands::gif(probe(m_hd), options);
    QVERIFY2(result.ok(), qPrintable(result.error));
    const Job job = run(makeJob(result, m_hd, out(QStringLiteral("clip-%1.gif").arg(dither))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    const MediaInfo made = probe(job.outputPath);
    QCOMPARE(made.primaryVideo()->codec, QStringLiteral("gif"));
    QCOMPARE(made.primaryVideo()->width, 320);
    QCOMPARE(made.primaryVideo()->height, 180);
    const int frames = probeValue(job.outputPath, {"-count_frames", "-select_streams", "v:0",
                                                   "-show_entries", "stream=nb_read_frames"}).toInt();
    QVERIFY2(frames >= 9 && frames <= 11, qPrintable(QString::number(frames)));
}

void TestEngine::gifOfAnamorphicVideo()
{
    const QString anamorphic = m_dir.filePath(QStringLiteral("gif-sar.mkv"));
    QVERIFY(ffmpeg({"-f", "lavfi", "-i", "testsrc2=s=720x576:r=25:d=1", "-vf", "setsar=64/45",
                    "-c:v", "libx264", "-preset", "ultrafast", "-pix_fmt", "yuv420p", anamorphic}));
    const MediaInfo info = probe(anamorphic);
    GifOptions options;
    options.start = 0;
    options.end = 0.5;
    options.fps = 5;
    for (const int width : {480, 0}) {
        options.width = width;
        const CommandResult result = Commands::gif(info, options);
        QVERIFY2(result.ok(), qPrintable(result.error));
        const Job job = run(makeJob(result, anamorphic, out(QStringLiteral("sar-%1.gif").arg(width))));
        QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
        const MediaInfo made = probe(job.outputPath);
        const QSize expected = width > 0 ? QSize(480, 270) : QSize(1024, 576);
        QCOMPARE(made.primaryVideo()->displaySize(), expected);
        QCOMPARE(Commands::gifSize(info, options), expected);
        QVERIFY(made.primaryVideo()->squarePixels());
    }
}

void TestEngine::extractAudioFormats_data()
{
    QTest::addColumn<QString>("format");
    QTest::addColumn<int>("track");
    QTest::addColumn<QString>("extension");
    QTest::addColumn<QString>("codec");
    QTest::newRow("original, second track") << "copy" << 1 << "m4a" << "aac";
    QTest::newRow("mp3") << "mp3" << 0 << "mp3" << "mp3";
    QTest::newRow("m4a") << "m4a" << 0 << "m4a" << "aac";
    QTest::newRow("opus") << "opus" << 0 << "opus" << "opus";
    QTest::newRow("ogg") << "ogg" << 0 << "ogg" << "vorbis";
    QTest::newRow("flac") << "flac" << 0 << "flac" << "flac";
    QTest::newRow("wav") << "wav" << 1 << "wav" << "pcm_s16le";
}

void TestEngine::extractAudioFormats()
{
    QFETCH(QString, format);
    QFETCH(int, track);
    QFETCH(QString, extension);
    QFETCH(QString, codec);
    const MediaInfo main = probe(m_main);
    ExtractAudioOptions options;
    options.format = format;
    options.track = track;
    QCOMPARE(Commands::extractAudioExtension(main, options), extension);
    const CommandResult result = Commands::extractAudio(main, options);
    QVERIFY2(result.ok(), qPrintable(result.error));
    if (const QString lacking = m_toolchain.missingFor(result.args); !lacking.isEmpty())
        QSKIP(qPrintable(lacking));
    const Job job = run(makeJob(result, m_main, out(QStringLiteral("sound-%1-%2.%3").arg(format).arg(track).arg(extension))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    const MediaInfo made = probe(job.outputPath);
    QVERIFY(!made.hasVideo());
    QCOMPARE(made.audioStreams().size(), 1);
    QCOMPARE(made.primaryAudio()->codec, codec);
    QVERIFY2(qAbs(made.duration - 3.0) < 0.3, qPrintable(QString::number(made.duration)));

    // Nothing to extract is caught before a job is ever made.
    QVERIFY(!Commands::extractAudio(probe(m_silent), options).ok());
    options.track = 5;
    QVERIFY(!Commands::extractAudio(main, options).ok());
}

void TestEngine::vorbisAcceptsAwkwardSources_data()
{
    QTest::addColumn<int>("rate");
    QTest::addColumn<QString>("layout");
    QTest::addColumn<int>("kbps");
    QTest::newRow("96 kHz stereo") << 96000 << "stereo" << 192;
    QTest::newRow("88.2 kHz stereo") << 88200 << "stereo" << 160;
    QTest::newRow("192 kHz 5.1") << 192000 << "5.1" << 192;
    QTest::newRow("8 kHz mono") << 8000 << "mono" << 160;
    QTest::newRow("11 kHz mono") << 11025 << "mono" << 96;
    QTest::newRow("48 kHz mono 320") << 48000 << "mono" << 320;
    QTest::newRow("48 kHz 7.1") << 48000 << "7.1" << 160;
}

void TestEngine::vorbisAcceptsAwkwardSources()
{
    if (!m_toolchain.hasEncoder(QStringLiteral("libvorbis")))
        QSKIP("This FFmpeg was built without libvorbis");
    QFETCH(int, rate);
    QFETCH(QString, layout);
    QFETCH(int, kbps);
    const QString tag = QString::fromLatin1(QTest::currentDataTag()).replace(QLatin1Char(' '), QLatin1Char('_'));
    const QString source = m_dir.filePath(QStringLiteral("vorbis-%1.wav").arg(tag));
    QVERIFY(ffmpeg({"-f", "lavfi", "-i", QStringLiteral("anullsrc=r=%1:cl=%2").arg(QString::number(rate), layout),
                    "-t", "0.3", "-c:a", "pcm_s16le", source}));
    const MediaInfo info = probe(source);
    ExtractAudioOptions options;
    options.format = QStringLiteral("ogg");
    options.bitrateKbps = kbps;
    const CommandResult result = Commands::extractAudio(info, options);
    QVERIFY2(result.ok(), qPrintable(result.error));
    const Job job = run(makeJob(result, source, out(QStringLiteral("vorbis-%1.ogg").arg(tag))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error + job.log.right(300)));
    const MediaInfo made = probe(job.outputPath);
    QCOMPARE(made.primaryAudio()->codec, QStringLiteral("vorbis"));
    QCOMPARE(made.primaryAudio()->channels, info.primaryAudio()->channels);
}

void TestEngine::opusAcceptsEveryLayout_data()
{
    QTest::addColumn<QString>("layout");
    QTest::addColumn<QString>("expected");
    for (const auto& [layout, expected] : QList<QPair<QString, QString>>{
             {"2.1", "5.1"}, {"4.0", "quad"}, {"quad(side)", "quad"}, {"5.0(side)", "5.0"}, {"5.1(side)", "5.1"},
             {"6.0", "5.1"}, {"hexagonal", "5.1"}, {"7.0", "6.1"}, {"6.1(front)", "6.1"}, {"7.1(wide)", "7.1"},
             {"7.1(wide-side)", "7.1"}, {"octagonal", "7.1"}, {"hexadecagonal", "7.1"}, {"quad", "quad"}, {"7.1", "7.1"}})
        QTest::newRow(layout.toLatin1().constData()) << layout << expected;
}

void TestEngine::opusAcceptsEveryLayout()
{
    QFETCH(QString, layout);
    QFETCH(QString, expected);
    const QString tag = QString(layout).replace(QLatin1Char('('), QLatin1Char('_')).remove(QLatin1Char(')'));
    const QString source = m_dir.filePath(QStringLiteral("layout-%1.wav").arg(tag));
    QVERIFY(ffmpeg({"-f", "lavfi", "-i", QStringLiteral("anullsrc=r=48000:cl=") + layout, "-t", "0.2",
                    "-c:a", "pcm_s16le", source}));
    const MediaInfo info = probe(source);
    ExtractAudioOptions options;
    options.format = QStringLiteral("opus");
    CommandResult result = Commands::extractAudio(info, options);
    QVERIFY2(result.ok(), qPrintable(result.error));
    Job job = run(makeJob(result, source, out(QStringLiteral("layout-%1.opus").arg(tag))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error + job.log.right(300)));
    QCOMPARE(probe(job.outputPath).primaryAudio()->channelLayout, expected);

    ConvertSettings settings;
    settings.container = QStringLiteral("opus");
    settings.normalize();
    result = Commands::convert(info, settings);
    QVERIFY2(result.ok(), qPrintable(result.error));
    job = run(makeJob(result, source, out(QStringLiteral("layout-convert-%1.opus").arg(tag))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error + job.log.right(300)));
    QCOMPARE(probe(job.outputPath).primaryAudio()->channelLayout, expected);
}

void TestEngine::blurayAndDvdAudioStaysLossless_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<QStringList>("encode");
    QTest::newRow("bluray") << "lpcm.m2ts" << QStringList{"-c:v", "libx264", "-preset", "ultrafast", "-pix_fmt", "yuv420p",
                                                          "-c:a", "pcm_bluray", "-sample_fmt", "s32"};
    QTest::newRow("dvd") << "lpcm.vob" << QStringList{"-c:v", "mpeg2video", "-c:a", "pcm_dvd", "-sample_fmt", "s32"};
}

void TestEngine::blurayAndDvdAudioStaysLossless()
{
    QFETCH(QString, name);
    QFETCH(QStringList, encode);
    const QString source = m_dir.filePath(name);
    QVERIFY(ffmpeg(QStringList{"-f", "lavfi", "-i", "testsrc2=s=320x240:r=25:d=1",
                               "-f", "lavfi", "-i", "sine=f=997:r=48000:d=1", "-ac", "2"} + encode + QStringList{source}));
    const MediaInfo info = probe(source);
    QVERIFY(Codecs::audioExtensionForCodec(info.primaryAudio()->codec) == QLatin1String("flac"));

    auto pcmHash = [this](const QString& path) {
        QProcess process;
        process.start(m_toolchain.ffmpeg(), {"-v", "error", "-i", path, "-map", "0:a:0", "-c:a", "pcm_s24le",
                                             "-f", "md5", "-"});
        process.waitForFinished(30000);
        return process.readAllStandardOutput().trimmed();
    };
    const QByteArray sourceHash = pcmHash(source);
    QVERIFY(!sourceHash.isEmpty());

    ExtractAudioOptions extract;
    QCOMPARE(Commands::extractAudioExtension(info, extract), QStringLiteral("flac"));
    CommandResult result = Commands::extractAudio(info, extract);
    QVERIFY2(result.ok(), qPrintable(result.error));
    Job job = run(makeJob(result, source, out(name + QStringLiteral(".flac"))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error + job.log.right(300)));
    QCOMPARE(probe(job.outputPath).primaryAudio()->codec, QStringLiteral("flac"));
    QCOMPARE(pcmHash(job.outputPath), sourceHash);

    // The MKV remux preset's settings: everything copied.
    ConvertSettings settings;
    settings.container = QStringLiteral("mkv");
    settings.videoEncoder = QStringLiteral("copy");
    settings.audioEncoder = QStringLiteral("copy");
    settings.allAudioTracks = true;
    settings.keepSubtitles = true;
    result = Commands::convert(info, settings);
    QVERIFY2(result.ok(), qPrintable(result.error));
    job = run(makeJob(result, source, out(name + QStringLiteral(".mkv"))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error + job.log.right(300)));
    QCOMPARE(probe(job.outputPath).primaryAudio()->codec, QStringLiteral("flac"));
    QCOMPARE(pcmHash(job.outputPath), sourceHash);

    // Add Track writes an MKV for these sources, with the same conversion.
    SubtitleOptions add = subtitleOptions();
    add.action = SubtitleOptions::Action::AddTrack;
    add.subtitleFile = m_srt;
    QCOMPARE(Commands::subtitleExtension(info, add), QStringLiteral("mkv"));
    result = Commands::subtitles(info, add);
    QVERIFY2(result.ok(), qPrintable(result.error));
    job = makeJob(result, source, out(name + QStringLiteral("-sub.mkv")));
    job.inputs << m_srt;
    job = run(job);
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error + job.log.right(300)));
    QCOMPARE(probe(job.outputPath).primaryAudio()->codec, QStringLiteral("flac"));
    QCOMPARE(pcmHash(job.outputPath), sourceHash);
}

void TestEngine::wavKeepsSourceBitDepth()
{
    const QString wav24 = m_dir.filePath(QStringLiteral("depth24.wav"));
    const QString flac24 = m_dir.filePath(QStringLiteral("depth24.flac"));
    const QString wavFloat = m_dir.filePath(QStringLiteral("depthf.wav"));
    QVERIFY(ffmpeg({"-f", "lavfi", "-i", "sine=f=997:r=96000:d=2", "-c:a", "pcm_s24le", wav24}));
    QVERIFY(ffmpeg({"-i", wav24, "-c:a", "flac", flac24}));
    QVERIFY(ffmpeg({"-i", wav24, "-c:a", "pcm_f32le", wavFloat}));

    auto codecOf = [this](const QString& path) { return probe(path).primaryAudio()->codec; };

    ExtractAudioOptions extract;
    extract.format = QStringLiteral("wav");
    for (const auto& [source, codec] : QList<QPair<QString, QString>>{{wav24, "pcm_s24le"}, {flac24, "pcm_s24le"},
                                                                      {wavFloat, "pcm_f32le"}, {m_main, "pcm_s16le"}}) {
        const CommandResult result = Commands::extractAudio(probe(source), extract);
        QVERIFY2(result.ok(), qPrintable(result.error));
        const Job job = run(makeJob(result, source, out(QFileInfo(source).completeBaseName() + QStringLiteral("-x.wav"))));
        QVERIFY2(job.state == Job::State::Done, qPrintable(job.error + job.log.right(300)));
        QCOMPARE(codecOf(job.outputPath), codec);
    }

    TrimOptions trim;
    trim.reencode = true;
    trim.start = 0.5;
    trim.end = 1.5;
    CommandResult result = Commands::trim(probe(wav24), trim);
    QVERIFY2(result.ok(), qPrintable(result.error));
    Job job = run(makeJob(result, wav24, out(QStringLiteral("depth-trim.wav"))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error + job.log.right(300)));
    QCOMPARE(codecOf(job.outputPath), QStringLiteral("pcm_s24le"));
    QCOMPARE(probe(job.outputPath).primaryAudio()->sampleRate, 96000);

    // Precise Trim to FLAC stays 24-bit too.
    result = Commands::trim(probe(flac24), trim);
    QVERIFY2(result.ok(), qPrintable(result.error));
    job = run(makeJob(result, flac24, out(QStringLiteral("depth-trim.flac"))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error + job.log.right(300)));
    QCOMPARE(probe(job.outputPath).primaryAudio()->audioBits, 24);

    MergeOptions merge;
    merge.reencode = true;
    const QList<MediaInfo> pair{probe(wav24), probe(wav24)};
    result = Commands::merge(pair, merge, QStringLiteral("wav"), QString());
    QVERIFY2(result.ok(), qPrintable(result.error));
    QVERIFY2(!result.notes.isEmpty(), "the change to 48 kHz stereo is mentioned");
    job = makeJob(result, wav24, out(QStringLiteral("depth-merge.wav")));
    job = run(job);
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error + job.log.right(300)));
    QCOMPARE(codecOf(job.outputPath), QStringLiteral("pcm_s24le"));

    // A re-encoded FLAC merge stays 24-bit as well.
    const QList<MediaInfo> flacPair{probe(flac24), probe(flac24)};
    result = Commands::merge(flacPair, merge, QStringLiteral("flac"), QString());
    QVERIFY2(result.ok(), qPrintable(result.error));
    job = run(makeJob(result, flac24, out(QStringLiteral("depth-merge.flac"))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error + job.log.right(300)));
    QCOMPARE(probe(job.outputPath).primaryAudio()->audioBits, 24);
}

void TestEngine::copyIntoMkvFromFilesWithoutTimestamps()
{
    // B-frames in AVI and MPEG-PS leave packets with no presentation time.
    const QString avi = m_dir.filePath(QStringLiteral("bframes.avi"));
    const QString ps = m_dir.filePath(QStringLiteral("bframes.mpg"));
    QVERIFY(ffmpeg({"-f", "lavfi", "-i", "testsrc2=s=320x240:r=25:d=2", "-f", "lavfi", "-i", "sine=f=440:d=2",
                    "-c:v", "mpeg4", "-bf", "2", "-c:a", "libmp3lame", avi}));
    QVERIFY(ffmpeg({"-f", "lavfi", "-i", "testsrc2=s=320x240:r=25:d=2", "-f", "lavfi", "-i", "sine=f=440:d=2",
                    "-c:v", "mpeg2video", "-c:a", "ac3", ps}));
    ConvertSettings settings;
    settings.container = QStringLiteral("mkv");
    settings.videoEncoder = QStringLiteral("copy");
    settings.audioEncoder = QStringLiteral("copy");
    for (const QString& source : {avi, ps}) {
        const CommandResult result = Commands::convert(probe(source), settings);
        QVERIFY2(result.ok(), qPrintable(result.error));
        const Job job = run(makeJob(result, source, out(QFileInfo(source).fileName() + QStringLiteral(".mkv"))));
        QVERIFY2(job.state == Job::State::Done, qPrintable(job.error + job.log.right(300)));
        QVERIFY2(qAbs(probe(job.outputPath).duration - 2.0) < 0.3, qPrintable(QString::number(probe(job.outputPath).duration)));
    }
}

void TestEngine::fastToolsWriteUnwritableNames_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<QString>("format");
    QTest::addColumn<QStringList>("encode");
    const QStringList mpeg2{"-c:v", "mpeg2video", "-c:a", "ac3"};
    const QStringList h264{"-c:v", "libx264", "-preset", "ultrafast", "-pix_fmt", "yuv420p", "-c:a", "aac"};
    QTest::newRow("mod") << "clip.mod" << "mpeg" << mpeg2;
    QTest::newRow("vro") << "clip.vro" << "mpeg" << QStringList{"-c:v", "mpeg2video", "-c:a", "pcm_dvd", "-sample_fmt", "s32"};
    QTest::newRow("m2p") << "clip.m2p" << "mpeg" << mpeg2;
    QTest::newRow("tod") << "clip.tod" << "mpegts" << h264;
    QTest::newRow("divx") << "clip.divx" << "avi" << QStringList{"-c:v", "mpeg4", "-bf", "2", "-c:a", "libmp3lame"};
    QTest::newRow("qt") << "clip.qt" << "mov" << h264;
}

void TestEngine::fastToolsWriteUnwritableNames()
{
    QFETCH(QString, name);
    QFETCH(QString, format);
    QFETCH(QStringList, encode);
    const QString source = m_dir.filePath(name);
    QVERIFY(ffmpeg(QStringList{"-f", "lavfi", "-i", "testsrc2=s=320x240:r=25:d=3", "-f", "lavfi", "-i", "sine=f=440:r=48000:d=3",
                               "-ac", "2"} + encode + QStringList{"-f", format, source}));
    const MediaInfo info = probe(source);
    TrimOptions trim;
    trim.start = 1;
    trim.end = 2.5;
    QCOMPARE(Commands::trimExtension(info, trim), QStringLiteral("mkv"));
    CommandResult result = Commands::trim(info, trim);
    QVERIFY2(result.ok(), qPrintable(result.error));
    Job job = run(makeJob(result, source, out(name + QStringLiteral("-trim.mkv"))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error + job.log.right(300)));
    QVERIFY(probe(job.outputPath).hasVideo());
    QVERIFY(probe(job.outputPath).hasAudio());

    const QList<MediaInfo> pair{info, info};
    QVERIFY(Commands::mergeCheck(pair).compatible);
    QCOMPARE(Commands::mergeExtension(pair, MergeOptions()), QStringLiteral("mkv"));
    const QString list = m_dir.filePath(name + QStringLiteral(".txt"));
    QFile listFile(list);
    QVERIFY(listFile.open(QIODevice::WriteOnly));
    listFile.write(Commands::concatList({source, source}).toUtf8());
    listFile.close();
    result = Commands::merge(pair, MergeOptions(), QStringLiteral("mkv"), list);
    QVERIFY2(result.ok(), qPrintable(result.error));
    job = run(makeJob(result, source, out(name + QStringLiteral("-merge.mkv"))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error + job.log.right(300)));
    const MediaInfo merged = probe(job.outputPath);
    QVERIFY(merged.hasVideo());
    QVERIFY2(qAbs(merged.duration - 6.0) < 0.5, qPrintable(QString::number(merged.duration)));
}

void TestEngine::mergeMixedFiles()
{
    // Three clips that differ in codec, size, frame rate and one of them has no sound.
    const QList<MediaInfo> clips{probe(m_main), probe(m_webm), probe(m_silent)};
    QVERIFY(!Commands::mergeCheck(clips).compatible);
    MergeOptions options;
    options.reencode = true;
    CommandResult result = Commands::merge(clips, options, QStringLiteral("mkv"), QString());
    QVERIFY2(result.ok(), qPrintable(result.error));
    Job job = makeJob(result, m_main, out(QStringLiteral("mixed.mkv")));
    job.inputs << m_webm << m_silent;
    job = run(job);
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error + QLatin1Char('\n') + job.log.right(600)));
    MediaInfo made = probe(job.outputPath);
    QCOMPARE(made.videoStreams().size(), 1);
    QCOMPARE(made.audioStreams().size(), 1);
    QCOMPARE(made.primaryVideo()->width, 320);    // the first clip sets the frame
    QCOMPARE(made.primaryVideo()->height, 240);
    QVERIFY2(qAbs(made.duration - 7.0) < 0.6, qPrintable(QString::number(made.duration)));

    // Sound files join as well, with and without re-encoding.
    const QList<MediaInfo> tones{probe(m_tone), probe(m_tone)};
    QVERIFY(Commands::mergeCheck(tones).compatible);
    result = Commands::merge(tones, options, Commands::mergeExtension(tones, options), QString());
    QVERIFY2(result.ok(), qPrintable(result.error));
    job = run(makeJob(result, m_tone, out(QStringLiteral("tones.flac"))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    made = probe(job.outputPath);
    QVERIFY(!made.hasVideo());
    QVERIFY2(qAbs(made.duration - 4.0) < 0.3, qPrintable(QString::number(made.duration)));

    options.reencode = false;
    const QString list = m_dir.filePath(QStringLiteral("tones.txt"));
    QFile listFile(list);
    QVERIFY(listFile.open(QIODevice::WriteOnly));
    listFile.write(Commands::concatList({m_tone, m_tone}).toUtf8());
    listFile.close();
    result = Commands::merge(tones, options, QStringLiteral("flac"), list);
    job = run(makeJob(result, m_tone, out(QStringLiteral("tones-fast.flac"))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    QVERIFY2(qAbs(probe(job.outputPath).duration - 4.0) < 0.3, qPrintable(QString::number(probe(job.outputPath).duration)));

    // A picture cannot be joined to a file without one.
    QVERIFY(!Commands::merge({probe(m_main), probe(m_tone)}, MergeOptions{true, 1}, QStringLiteral("mkv"), QString()).ok());
}

void TestEngine::mergeRefusesFastPathForSwappedTracks()
{
    const QString normal = m_dir.filePath(QStringLiteral("order-va.mp4"));
    const QString swapped = m_dir.filePath(QStringLiteral("order-av.mp4"));
    QVERIFY(ffmpeg({"-f", "lavfi", "-i", "testsrc2=s=320x240:r=30:d=2", "-f", "lavfi", "-i", "sine=f=440:d=2",
                    "-c:v", "libx264", "-preset", "ultrafast", "-pix_fmt", "yuv420p", "-c:a", "aac", "-ac", "2", normal}));
    QVERIFY(ffmpeg({"-i", normal, "-map", "0:a", "-map", "0:v", "-c", "copy", swapped}));
    const QList<MediaInfo> clips{probe(normal), probe(swapped)};
    QCOMPARE(clips.at(1).streams.first().type, StreamInfo::Type::Audio);
    const MergeCheck check = Commands::mergeCheck(clips);
    QVERIFY(!check.compatible);
    QVERIFY(!check.reason.isEmpty());

    MergeOptions options;
    options.reencode = true;
    const CommandResult result = Commands::merge(clips, options, QStringLiteral("mp4"), QString());
    QVERIFY2(result.ok(), qPrintable(result.error));
    const Job job = run(makeJob(result, normal, out(QStringLiteral("order.mp4"))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    const MediaInfo made = probe(job.outputPath);
    QCOMPARE(made.videoStreams().size(), 1);
    QCOMPARE(made.audioStreams().size(), 1);
    QVERIFY2(qAbs(made.duration - 4.0) < 0.3, qPrintable(QString::number(made.duration)));
}

void TestEngine::mergeRotatedClips()
{
    const QString landscape = m_dir.filePath(QStringLiteral("rot-land.mp4"));
    const QString portrait = m_dir.filePath(QStringLiteral("rot-port.mp4"));
    QVERIFY(ffmpeg({"-f", "lavfi", "-i", "color=white:s=640x360:r=30:d=1", "-f", "lavfi", "-i", "sine=f=440:d=1",
                    "-c:v", "libx264", "-preset", "ultrafast", "-pix_fmt", "yuv420p", "-c:a", "aac", "-ac", "2", landscape}));
    QVERIFY(ffmpeg({"-display_rotation", "90", "-i", landscape, "-c", "copy", portrait}));
    const QList<MediaInfo> clips{probe(portrait), probe(landscape)};
    QCOMPARE(qAbs(clips.first().primaryVideo()->rotation), 90);
    QVERIFY(!Commands::mergeCheck(clips).compatible);

    MergeOptions options;
    options.reencode = true;
    const CommandResult result = Commands::merge(clips, options, QStringLiteral("mp4"), QString());
    QVERIFY2(result.ok(), qPrintable(result.error));
    const Job job = run(makeJob(result, portrait, out(QStringLiteral("rot.mp4"))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    const MediaInfo made = probe(job.outputPath);
    QCOMPARE(made.primaryVideo()->displaySize(), QSize(360, 640));
    QCOMPARE(made.primaryVideo()->rotation, 0);

    // The landscape half is upright: bars above and below, picture in the middle.
    const QImage frame = grabFrame(job.outputPath, 1.5);
    QVERIFY(!frame.isNull());
    QCOMPARE(whitePixels(frame, QRect(100, 20, 160, 20)), 0);
    QVERIFY(whitePixels(frame, QRect(100, 300, 160, 40)) > 6000);
}

void TestEngine::mergeAnamorphicClips()
{
    const QString plain = m_dir.filePath(QStringLiteral("sar-plain.mkv"));
    const QString anamorphic = m_dir.filePath(QStringLiteral("sar-wide.mkv"));
    QVERIFY(ffmpeg({"-f", "lavfi", "-i", "color=white:s=640x360:r=30:d=1", "-f", "lavfi", "-i", "sine=f=440:d=1",
                    "-c:v", "libx264", "-preset", "ultrafast", "-pix_fmt", "yuv420p", "-c:a", "aac", "-ac", "2", plain}));
    QVERIFY(ffmpeg({"-f", "lavfi", "-i", "color=white:s=720x576:r=30:d=1", "-f", "lavfi", "-i", "sine=f=440:d=1",
                    "-vf", "setsar=64/45", "-c:v", "libx264", "-preset", "ultrafast", "-pix_fmt", "yuv420p",
                    "-c:a", "aac", "-ac", "2", anamorphic}));
    const MediaInfo plainInfo = probe(plain);
    const MediaInfo wideInfo = probe(anamorphic);
    QCOMPARE(wideInfo.primaryVideo()->sarNum, 64);
    QCOMPARE(wideInfo.primaryVideo()->sarDen, 45);
    QVERIFY(!Commands::mergeCheck({plainInfo, wideInfo}).compatible);

    MergeOptions options;
    options.reencode = true;

    // Ordinary clip first: the anamorphic half fills the 16:9 frame, with no bars at the sides.
    CommandResult result = Commands::merge({plainInfo, wideInfo}, options, QStringLiteral("mkv"), QString());
    QVERIFY2(result.ok(), qPrintable(result.error));
    Job job = makeJob(result, plain, out(QStringLiteral("sar-1.mkv")));
    job.inputs << anamorphic;
    job = run(job);
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    MediaInfo made = probe(job.outputPath);
    QCOMPARE(made.primaryVideo()->displaySize(), QSize(640, 360));
    QImage frame = grabFrame(job.outputPath, 1.5);
    QVERIFY(!frame.isNull());
    QVERIFY(whitePixels(frame, QRect(2, frame.height() / 2, 20, 20)) > 300);
    QVERIFY(whitePixels(frame, QRect(frame.width() - 22, frame.height() / 2, 20, 20)) > 300);

    // Anamorphic clip first: the frame takes its display shape, 16:9, and both halves fill it.
    result = Commands::merge({wideInfo, plainInfo}, options, QStringLiteral("mkv"), QString());
    QVERIFY2(result.ok(), qPrintable(result.error));
    job = makeJob(result, anamorphic, out(QStringLiteral("sar-2.mkv")));
    job.inputs << plain;
    job = run(job);
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    made = probe(job.outputPath);
    QCOMPARE(made.primaryVideo()->displaySize(), QSize(1024, 576));
    QVERIFY(made.primaryVideo()->squarePixels());
    for (const double time : {0.5, 1.5}) {
        frame = grabFrame(job.outputPath, time);
        QVERIFY(!frame.isNull());
        QVERIFY(whitePixels(frame, QRect(frame.width() / 2 - 10, 2, 20, 20)) > 300);
        QVERIFY(whitePixels(frame, QRect(2, frame.height() / 2, 20, 20)) > 300);
    }

    // Turned a quarter and anamorphic: the frame is the true 9:16 shape.
    const QString turned = m_dir.filePath(QStringLiteral("sar-turned.mp4"));
    QVERIFY(ffmpeg({"-display_rotation", "90", "-i", anamorphic, "-c", "copy", turned}));
    const MediaInfo turnedInfo = probe(turned);
    QCOMPARE(turnedInfo.primaryVideo()->squarePixelSize(), QSize(576, 1024));
    result = Commands::merge({turnedInfo, turnedInfo}, options, QStringLiteral("mkv"), QString());
    QVERIFY2(result.ok(), qPrintable(result.error));
    job = run(makeJob(result, turned, out(QStringLiteral("sar-3.mkv"))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    made = probe(job.outputPath);
    QCOMPARE(made.primaryVideo()->displaySize(), QSize(576, 1024));
    frame = grabFrame(job.outputPath, 0.5);
    QVERIFY(!frame.isNull());
    QVERIFY(whitePixels(frame, QRect(2, frame.height() / 2, 20, 20)) > 300);
    QVERIFY(whitePixels(frame, QRect(frame.width() / 2 - 10, 2, 20, 20)) > 300);
}

void TestEngine::hevcCopiesAreTaggedHvc1()
{
    const QString mkv = m_dir.filePath(QStringLiteral("hevc.mkv"));
    QVERIFY(ffmpeg({"-f", "lavfi", "-i", "testsrc2=s=320x240:r=30:d=2", "-f", "lavfi", "-i", "sine=f=440:d=2",
                    "-c:v", "libx265", "-preset", "ultrafast", "-x265-params", "log-level=error",
                    "-pix_fmt", "yuv420p", "-c:a", "aac", "-ac", "2", mkv}));
    const QString hev1 = m_dir.filePath(QStringLiteral("hevc-hev1.mp4"));
    QVERIFY(ffmpeg({"-i", mkv, "-c", "copy", "-tag:v", "hev1", hev1}));
    const QStringList tagQuery{"-select_streams", "v:0", "-show_entries", "stream=codec_tag_string"};
    QCOMPARE(probeValue(hev1, tagQuery).trimmed(), QStringLiteral("hev1"));

    // Convert with video copy, into MP4 and into MOV.
    ConvertSettings settings;
    settings.videoEncoder = QStringLiteral("copy");
    settings.audioEncoder = QStringLiteral("copy");
    for (const char* container : {"mp4", "mov"}) {
        settings.container = QLatin1String(container);
        const CommandResult result = Commands::convert(probe(mkv), settings);
        QVERIFY2(result.ok(), qPrintable(result.error));
        const Job job = run(makeJob(result, mkv, out(QStringLiteral("hvc.") + QLatin1String(container))));
        QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
        QCOMPARE(probeValue(job.outputPath, tagQuery).trimmed(), QStringLiteral("hvc1"));
    }

    // Fast Trim of an MP4 that was tagged hev1 elsewhere.
    TrimOptions trim;
    trim.end = 1;
    CommandResult result = Commands::trim(probe(hev1), trim);
    QVERIFY2(result.ok(), qPrintable(result.error));
    Job job = run(makeJob(result, hev1, out(QStringLiteral("hvc-trim.mp4"))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    QCOMPARE(probeValue(job.outputPath, tagQuery).trimmed(), QStringLiteral("hvc1"));

    // Fast Merge.
    const QList<MediaInfo> pair{probe(hev1), probe(hev1)};
    QVERIFY(Commands::mergeCheck(pair).compatible);
    const QString list = m_dir.filePath(QStringLiteral("hevc-list.txt"));
    QFile listFile(list);
    QVERIFY(listFile.open(QIODevice::WriteOnly));
    listFile.write(Commands::concatList({hev1, hev1}).toUtf8());
    listFile.close();
    result = Commands::merge(pair, MergeOptions(), QStringLiteral("mp4"), list);
    QVERIFY2(result.ok(), qPrintable(result.error));
    job = run(makeJob(result, hev1, out(QStringLiteral("hvc-merge.mp4"))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    QCOMPARE(probeValue(job.outputPath, tagQuery).trimmed(), QStringLiteral("hvc1"));

    // Add Track.
    SubtitleOptions add = subtitleOptions();
    add.action = SubtitleOptions::Action::AddTrack;
    add.subtitleFile = m_srt;
    result = Commands::subtitles(probe(hev1), add);
    QVERIFY2(result.ok(), qPrintable(result.error));
    job = run(makeJob(result, hev1, out(QStringLiteral("hvc-add.mp4"))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    QCOMPARE(probeValue(job.outputPath, tagQuery).trimmed(), QStringLiteral("hvc1"));

    // A cover picture beside the HEVC stream keeps its own tag, so the job still works.
    const QString cover = m_dir.filePath(QStringLiteral("cover.png"));
    QVERIFY(ffmpeg({"-f", "lavfi", "-i", "color=red:s=64x64:d=0.04", "-frames:v", "1", cover}));
    const QString withCover = m_dir.filePath(QStringLiteral("hevc-cover.mp4"));
    QVERIFY(ffmpeg({"-i", hev1, "-i", cover, "-map", "0", "-map", "1", "-c", "copy",
                    "-disposition:v:1", "attached_pic", withCover}));
    result = Commands::trim(probe(withCover), trim);
    QVERIFY2(result.ok(), qPrintable(result.error));
    job = run(makeJob(result, withCover, out(QStringLiteral("hvc-cover.mp4"))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error + job.log.right(400)));
    QCOMPARE(probeValue(job.outputPath, tagQuery).trimmed(), QStringLiteral("hvc1"));
}

void TestEngine::fastToolsAvoidTheIpodMuxer()
{
    // HandBrake and Apple write HEVC into .m4v, which FFmpeg's ipod muxer refuses.
    const QString m4v = m_dir.filePath(QStringLiteral("phone.m4v"));
    QVERIFY(ffmpeg({"-f", "lavfi", "-i", "testsrc2=s=320x240:r=30:d=2", "-f", "lavfi", "-i", "sine=f=440:d=2",
                    "-c:v", "libx265", "-preset", "ultrafast", "-x265-params", "log-level=error",
                    "-pix_fmt", "yuv420p", "-c:a", "aac", "-ac", "2", "-f", "mp4", m4v}));
    const QString flac = m_dir.filePath(QStringLiteral("lossless.m4a"));
    QVERIFY(ffmpeg({"-f", "lavfi", "-i", "sine=f=440:d=2", "-c:a", "flac", "-f", "mp4", flac}));

    for (const QString& source : {m4v, flac}) {
        const MediaInfo info = probe(source);
        TrimOptions trim;
        trim.end = 1;
        const QString extension = Commands::trimExtension(info, trim);
        QCOMPARE(extension, QStringLiteral("mp4"));
        CommandResult result = Commands::trim(info, trim);
        QVERIFY2(result.ok(), qPrintable(result.error));
        Job job = run(makeJob(result, source, out(QFileInfo(source).baseName() + QStringLiteral("-trim.mp4"))));
        QVERIFY2(job.state == Job::State::Done, qPrintable(job.error + job.log.right(300)));

        const QList<MediaInfo> pair{info, info};
        QCOMPARE(Commands::mergeExtension(pair, MergeOptions()), QStringLiteral("mp4"));
        const QString list = source + QStringLiteral(".txt");
        QFile listFile(list);
        QVERIFY(listFile.open(QIODevice::WriteOnly));
        listFile.write(Commands::concatList({source, source}).toUtf8());
        listFile.close();
        result = Commands::merge(pair, MergeOptions(), extension, list);
        QVERIFY2(result.ok(), qPrintable(result.error));
        job = run(makeJob(result, source, out(QFileInfo(source).baseName() + QStringLiteral("-merge.mp4"))));
        QVERIFY2(job.state == Job::State::Done, qPrintable(job.error + job.log.right(300)));
        QVERIFY2(qAbs(probe(job.outputPath).duration - 4.0) < 0.3, qPrintable(QString::number(probe(job.outputPath).duration)));
    }
}

void TestEngine::subtitleFilesInOlderEncodings_data()
{
    QTest::addColumn<QByteArray>("encoded");     // the accented cue, in the legacy encoding
    QTest::addColumn<QString>("decoded");
    QTest::addColumn<QString>("charset");
    QTest::addColumn<QString>("name");

    QTest::newRow("latin1") << QByteArray("Caf\xE9 cr\xE8me") << QStringLiteral(u"Café crème")
                            << QStringLiteral("CP1252") << QStringLiteral("plain.srt");
    QTest::newRow("cyrillic") << QByteArray("\xCF\xF0\xE8\xE2\xE5\xF2") << QStringLiteral(u"Привет")
                              << QStringLiteral("CP1251") << QStringLiteral("su:b's [1], 100%1 \\ok.srt");
}

void TestEngine::subtitleFilesInOlderEncodings()
{
    QFETCH(QByteArray, encoded);
    QFETCH(QString, decoded);
    QFETCH(QString, charset);
    QFETCH(QString, name);

    const QString folder = m_dir.filePath(QStringLiteral("charset-%1").arg(QString::fromLatin1(QTest::currentDataTag())));
    QVERIFY(QDir().mkpath(folder));
    const QString path = QDir(folder).filePath(name);
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    // One accented cue among plain ones: without the encoding FFmpeg drops that
    // cue and still reports success.
    file.write("1\n00:00:00,200 --> 00:00:00,600\nPlain one\n\n2\n00:00:00,800 --> 00:00:01,600\n");
    file.write(encoded);
    file.write("\n\n3\n00:00:01,800 --> 00:00:02,200\nPlain three\n\n4\n00:00:02,400 --> 00:00:02,800\nPlain four\n");
    file.close();
    QVERIFY(!SubtitleText::readableAsIs(path));

    SubtitleOptions options = subtitleOptions();
    options.action = SubtitleOptions::Action::AddTrack;
    options.subtitleFile = path;
    options.charset = charset;

    for (const QString& container : {QStringLiteral("mkv"), QStringLiteral("mp4")}) {
        const QString source = container == QLatin1String("mkv") ? m_main : m_mp4;
        const CommandResult result = Commands::subtitles(probe(source), options);
        QVERIFY2(result.ok(), qPrintable(result.error));
        Job job = makeJob(result, source, out(QStringLiteral("charset-%1.%2")
                                                  .arg(QString::fromLatin1(QTest::currentDataTag()), container)));
        job.inputs << path;
        job = run(job);
        QVERIFY2(job.state == Job::State::Done, qPrintable(job.error + job.log.right(400)));

        const int newTrack = probe(job.outputPath).subtitleStreams().size() - 1;
        QProcess extract;
        extract.start(m_toolchain.ffmpeg(), {"-v", "error", "-i", job.outputPath,
                                             "-map", QStringLiteral("0:s:%1").arg(newTrack), "-f", "srt", "-"});
        QVERIFY(extract.waitForFinished(30000));
        const QString text = QString::fromUtf8(extract.readAllStandardOutput());
        QVERIFY2(text.contains(decoded), qPrintable(text));
        QVERIFY2(text.contains(QStringLiteral("Plain four")), qPrintable(text));
        QCOMPARE(text.count(QStringLiteral(" --> ")), 4);
    }

    // Burned in: the frame during the accented cue differs from the clean picture.
    if (!m_toolchain.hasFilter(QStringLiteral("subtitles")))
        QSKIP("This FFmpeg was built without libass, so text subtitles can't be burned in");
    SubtitleOptions burn = subtitleOptions();
    burn.subtitleFile = path;
    burn.charset = charset;
    burn.fontSize = 36;
    const CommandResult result = Commands::subtitles(probe(m_hd), burn);
    QVERIFY2(result.ok(), qPrintable(result.error));
    Job job = makeJob(result, m_hd, out(QStringLiteral("charset-burn-%1.mkv").arg(QString::fromLatin1(QTest::currentDataTag()))));
    job.inputs << path;
    job = run(job);
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error + job.log.right(400)));
    const QImage clean = grabFrame(m_hd, 1.2);
    const QImage burned = grabFrame(job.outputPath, 1.2);
    QVERIFY(!clean.isNull() && !burned.isNull());
    QVERIFY(differingPixels(clean, burned, QRect(0, burned.height() * 2 / 3, burned.width(), burned.height() / 3)) > 50);
}

void TestEngine::everyLegacyEncodingIsKnownToFfmpeg()
{
    for (const auto& encoding : SubtitleText::legacyEncodings()) {
        SubtitleOptions options = subtitleOptions();
        options.action = SubtitleOptions::Action::AddTrack;
        options.subtitleFile = m_srt;
        options.charset = encoding.first;
        const CommandResult result = Commands::subtitles(probe(m_hd), options);
        QVERIFY2(result.ok(), qPrintable(result.error));
        const Job job = run(makeJob(result, m_hd, out(QStringLiteral("legacy-%1.mkv").arg(encoding.first))));
        QVERIFY2(job.state == Job::State::Done, qPrintable(encoding.first + QLatin1Char(' ') + job.error));
    }
}

void TestEngine::subtitleTracks()
{
    SubtitleOptions options = subtitleOptions();
    options.action = SubtitleOptions::Action::AddTrack;
    options.subtitleFile = m_srt;
    options.language = QStringLiteral("deu");
    options.makeDefault = true;

    // Into an MP4 that had none.
    const MediaInfo mp4 = probe(m_mp4);
    QCOMPARE(Commands::subtitleExtension(mp4, options), QStringLiteral("mp4"));
    Job job = makeJob(Commands::subtitles(mp4, options), m_mp4, out(QStringLiteral("with-subs.mp4")));
    job.inputs << m_srt;
    job = run(job);
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    MediaInfo made = probe(job.outputPath);
    QCOMPARE(made.subtitleStreams().size(), 1);
    QCOMPARE(made.subtitleStreams().first().codec, QStringLiteral("mov_text"));
    QCOMPARE(made.subtitleStreams().first().language, QStringLiteral("deu"));
    QVERIFY(made.subtitleStreams().first().isDefault);
    QCOMPARE(made.audioStreams().size(), 2);                               // nothing else was lost
    QCOMPARE(made.primaryVideo()->codec, QStringLiteral("h264"));

    // Into an MKV that already has a track: the old one stays, the new one becomes the default.
    const MediaInfo mkv = probe(m_main);
    job = makeJob(Commands::subtitles(mkv, options), m_main, out(QStringLiteral("with-subs.mkv")));
    job.inputs << m_srt;
    job = run(job);
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    made = probe(job.outputPath);
    QCOMPARE(made.subtitleStreams().size(), 2);
    QCOMPARE(made.subtitleStreams().at(1).codec, QStringLiteral("subrip"));
    QCOMPARE(made.subtitleStreams().at(1).language, QStringLiteral("deu"));
    QVERIFY(made.subtitleStreams().at(1).isDefault);
    QVERIFY(!made.subtitleStreams().at(0).isDefault);

    // A track saved to a file keeps its text and timing.
    options = subtitleOptions();
    options.action = SubtitleOptions::Action::Extract;
    options.fromFile = false;
    options.track = 0;
    QCOMPARE(Commands::subtitleExtension(mkv, options), QStringLiteral("srt"));
    job = run(makeJob(Commands::subtitles(mkv, options), m_main, out(QStringLiteral("extracted.srt"))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    const QByteArray text = fileBytes(job.outputPath);
    QVERIFY(text.contains("First line"));
    // To the millisecond with FFmpeg 7 and later; with FFmpeg 6 the cue may start 23 ms late (see m_muxShift).
    static const QRegularExpression cue(QStringLiteral("00:00:01,6\\d\\d --> 00:00:02,8\\d\\d"));
    QVERIFY2(QString::fromUtf8(text).contains(cue), text.constData());
}

void TestEngine::burnedInTextIsInThePicture()
{
    if (!m_toolchain.hasFilter(QStringLiteral("subtitles")))
        QSKIP("This FFmpeg was built without libass, so text subtitles can't be burned in");
    const MediaInfo main = probe(m_main);
    SubtitleOptions options = subtitleOptions();
    options.action = SubtitleOptions::Action::BurnIn;
    options.subtitleFile = m_srt;
    Job burned = makeJob(Commands::subtitles(main, options), m_main, out(QStringLiteral("burned.mkv")));
    burned = run(burned);
    QVERIFY2(burned.state == Job::State::Done, qPrintable(burned.error));
    const MediaInfo made = probe(burned.outputPath);
    QVERIFY(made.subtitleStreams().isEmpty());        // the text is in the picture now, not a track
    QCOMPARE(made.audioStreams().size(), 2);          // sound copied across untouched

    ConvertSettings plainSettings;
    plainSettings.container = QStringLiteral("mkv");
    const Job plain = run(makeJob(Commands::convert(main, plainSettings), m_main, out(QStringLiteral("plain.mkv"))));
    QVERIFY2(plain.state == Job::State::Done, qPrintable(plain.error));

    // While a line is showing (0.2 s to 1.4 s) the two encodes differ where the text sits...
    const QImage withText = grabFrame(burned.outputPath, 0.8);
    const QImage without = grabFrame(plain.outputPath, 0.8);
    QVERIFY(!withText.isNull() && !without.isNull());
    QCOMPARE(withText.size(), without.size());
    auto differingPixels = [](const QImage& a, const QImage& b, const QRect& area) {
        int count = 0;
        for (int y = area.top(); y <= area.bottom(); ++y) {
            for (int x = area.left(); x <= area.right(); ++x) {
                const QColor p = a.pixelColor(x, y);
                const QColor q = b.pixelColor(x, y);
                if (qAbs(p.red() - q.red()) + qAbs(p.green() - q.green()) + qAbs(p.blue() - q.blue()) > 90)
                    ++count;
            }
        }
        return count;
    };
    const QRect bottom(0, withText.height() * 2 / 3, withText.width(), withText.height() / 3 - 1);
    const QRect top(0, 0, withText.width(), withText.height() / 3);
    QVERIFY2(differingPixels(withText, without, bottom) > 40, "no subtitle text found in the lower third");
    // ...and nowhere else, so it is the text and not just encoder noise.
    QVERIFY2(differingPixels(withText, without, top) < 10, "the pictures differ where no text should be");
}

namespace {

// The decoded events of the Blu-ray fixtures: each cue, then the empty one that clears it.
// The decoded Blu-ray cues of kCues: each shown, then cleared. `shift` is m_muxShift
// for a file remuxed from m_pgs.
QStringList blurayEvents(double shift = 0)
{
    QStringList events;
    for (const auto& [start, end] : kCues) {
        events << QStringLiteral("%1,4294967295,1").arg(start + shift, 0, 'f', 6);
        events << QStringLiteral("%1,4294967295,0").arg(end + shift, 0, 'f', 6);
    }
    return events;
}

bool cueShowing(double time)
{
    for (const auto& [start, end] : kCues) {
        if (time > start && time < end)
            return true;
    }
    return false;
}

} // namespace

void TestEngine::pictureSubtitleFixtures()
{
    // The hand-written stream is a Blu-ray subtitle stream that FFmpeg decodes as intended...
    QCOMPARE(probeValue(m_sup, {"-show_entries", "stream=codec_name,width,height"}),
             QStringLiteral("hdmv_pgs_subtitle,640,360"));
    QCOMPARE(subtitleEvents(m_sup), blurayEvents());
    QCOMPARE(subtitleEvents(m_pgs), blurayEvents());
    QCOMPARE(subtitleEvents(m_pgsBig), blurayEvents());
    QCOMPARE(probeValue(m_pgsBig, {"-select_streams", "s:0", "-show_entries", "stream=codec_name,width,height"}),
             QStringLiteral("hdmv_pgs_subtitle,1920,1080"));

    // ...and draws the rectangle where it was put: overlaid on black, inside a cue and after it.
    const QString drawn = m_dir.filePath(QStringLiteral("drawn-%1.png"));
    for (const double time : {1.0, 1.75}) {
        const QString png = drawn.arg(time);
        QVERIFY(ffmpeg({"-copyts", "-i", m_sup, "-f", "lavfi", "-i", "color=black:s=640x360:r=30:d=3",
                        "-filter_complex", "[1:v][0:s]overlay=eof_action=pass,trim=start=" + QString::number(time),
                        "-frames:v", "1", png}));
        QImage image(png);
        QCOMPARE(image.size(), QSize(640, 360));
        const QRect inside = kCueBox.adjusted(6, 6, -6, -6);
        const int area = inside.width() * inside.height();
        QCOMPARE(whitePixels(image, inside), time < 1.5 ? area : 0);
        QCOMPARE(image.pixelColor(kCueBox.left() + 1, kCueBox.center().y()).value() < 40, true);   // the dark border
        QCOMPARE(whitePixels(image, QRect(0, 0, 640, 260)), 0);
    }

    // The DVD conversion keeps the cues, now with their end times (milliseconds).
    const QStringList dvd = subtitleEvents(m_dvd);
    QCOMPARE(probeValue(m_dvd, {"-select_streams", "s:0", "-show_entries", "stream=codec_name"}),
             QStringLiteral("dvd_subtitle"));
    QCOMPARE(dvd.size(), kCues.size());
    for (int i = 0; i < dvd.size(); ++i) {
        const QStringList fields = dvd.at(i).split(QLatin1Char(','));
        QCOMPARE(fields.size(), 3);
        QVERIFY2(qAbs(fields.at(0).toDouble() - m_muxShift - kCues.at(i).first) < 0.001, qPrintable(dvd.at(i)));
        const double shown = fields.at(1).toDouble() / 1000.0;
        QVERIFY2(qAbs(shown - (kCues.at(i).second - kCues.at(i).first)) < 0.05, qPrintable(dvd.at(i)));
        QCOMPARE(fields.at(2), QStringLiteral("1"));
    }
    QCOMPARE(probe(m_dvdMp4).subtitleStreams().first().codec, QStringLiteral("dvd_subtitle"));
}

void TestEngine::pictureSubtitleSources()
{
    QTest::addColumn<QString>("source");
    QTest::addColumn<int>("track");
    QTest::addColumn<bool>("scale2ref");
    QTest::newRow("Blu-ray") << m_pgs << 0 << false;
    QTest::newRow("DVD") << m_dvd << 0 << false;
    QTest::newRow("Blu-ray made for 1920x1080, over 640x360") << m_pgsBig << 0 << false;
    QTest::newRow("DVD made for 720x576, over 640x360") << m_dvdBig << 0 << false;
    QTest::newRow("the DVD track of a file with two") << m_pictures << 1 << false;
}

void TestEngine::burnedInPictureSubtitles_data()
{
    pictureSubtitleSources();
    // The form used before FFmpeg 7.1, tested wherever scale2ref is still there.
    QTest::newRow("Blu-ray made for 1920x1080, with scale2ref") << m_pgsBig << 0 << true;
    QTest::newRow("DVD made for 720x576, with scale2ref") << m_dvdBig << 0 << true;
}

void TestEngine::burnedInPictureSubtitles()
{
    QFETCH(QString, source);
    QFETCH(int, track);
    QFETCH(bool, scale2ref);
    if (scale2ref && !m_toolchain.hasFilter(QStringLiteral("scale2ref")))
        QSKIP("This FFmpeg no longer has scale2ref");
    const MediaInfo input = probe(source);
    QVERIFY(input.subtitleStreams().size() > track);
    QVERIFY(Codecs::isBitmapSubtitle(input.subtitleStreams().at(track).codec));

    SubtitleOptions options = subtitleOptions();
    if (scale2ref)
        options.scaleByReference = false;
    options.action = SubtitleOptions::Action::BurnIn;
    options.fromFile = false;
    options.track = track;
    // Text size and position mean nothing to a picture, so they must not reach the command.
    options.fontSize = 40;
    options.top = true;
    const CommandResult result = Commands::subtitles(input, options);
    QVERIFY2(result.ok(), qPrintable(result.error));
    const QString command = result.args.join(QLatin1Char(' '));
    QVERIFY2(command.contains(QLatin1String("overlay")), qPrintable(command));
    QCOMPARE(command.contains(QLatin1String("scale2ref")), !options.scaleByReference);
    QVERIFY2(!command.contains(QLatin1String("force_style")) && !command.contains(QLatin1String("subtitles=")),
             qPrintable(command));

    const Job job = run(makeJob(result, source, out(QFileInfo(source).completeBaseName() + QStringLiteral("-burned.mkv"))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error + QLatin1Char('\n') + job.log.right(600)));
    const MediaInfo made = probe(job.outputPath);
    QVERIFY(made.subtitleStreams().isEmpty());
    QCOMPARE(made.audioStreams().size(), 1);
    QCOMPARE(made.primaryVideo()->displaySize(), QSize(640, 360));
    // As long as the video: a Blu-ray track's last cue has no end time of its own.
    QVERIFY2(qAbs(made.duration - 3.0) < 0.2, qPrintable(QString::number(made.duration)));
    const int frames = probeValue(job.outputPath, {"-count_packets", "-select_streams", "v:0",
                                                   "-show_entries", "stream=nb_read_packets"}).toInt();
    QVERIFY2(frames >= 89 && frames <= 91, qPrintable(QString::number(frames)));

    // Grabbed frames are 320x180, so the cue's box is at (110,135), 100x30; look inside its border.
    const QRect box(113, 138, 94, 24);
    const QRect top(0, 0, 320, 120);
    // Each time is halfway between two frames (30 per second): FFmpeg 6 stores the
    // burned frames a few milliseconds later than the source's, which only changes
    // the frame found at a time on a frame boundary.
    for (const double time : {0.25, 1.05, 1.75, 2.25, 2.75}) {
        const QImage burned = grabFrame(job.outputPath, time);
        const QImage plain = grabFrame(source, time);
        QVERIFY(!burned.isNull() && !plain.isNull());
        QCOMPARE(burned.size(), QSize(320, 180));
        QCOMPARE(plain.size(), burned.size());
        const QByteArray at = QByteArray::number(time);
        if (cueShowing(time)) {
            QVERIFY2(whitePixels(burned, box) > box.width() * box.height() * 9 / 10,
                     ("no subtitle picture in its place at " + at).constData());
            QVERIFY2(whitePixels(plain, box) < box.width() * box.height() / 2, ("the source is already white at " + at).constData());
        } else {
            QVERIFY2(differingPixels(burned, plain, box) < box.width() * box.height() / 20,
                     ("a subtitle picture outside its time at " + at).constData());
        }
        // Nothing anywhere else (the subtitle was not moved to the top, nor drawn unscaled).
        QVERIFY2(differingPixels(burned, plain, top) < top.width() * top.height() / 100,
                 ("the pictures differ where no subtitle should be at " + at).constData());
    }
}

void TestEngine::pictureSubtitlePreview_data()
{
    pictureSubtitleSources();
}

void TestEngine::pictureSubtitlePreview()
{
    QFETCH(QString, source);
    QFETCH(int, track);
    const MediaInfo input = probe(source);

    FrameGrabber grabber(&m_toolchain);
    QSignalSpy ready(&grabber, &FrameGrabber::frameReady);
    FrameGrabber::Request request;
    request.path = source;
    request.maxWidth = 320;
    request.videoIndex = input.primaryVideo()->typeIndex;
    request.pictureSubtitleTrack = track;

    // As in burnedInPictureSubtitles: the cue's box, inside its border, in a 320x180 frame.
    const QRect box(113, 138, 94, 24);
    const QRect top(0, 0, 320, 120);
    // 1.0 and 1.4 are well into a cue that began at 0.5, before the point the preview seeks to.
    for (const double time : {0.25, 1.0, 1.4, 1.75, 2.25, 2.75}) {
        request.time = time;
        ready.clear();
        QElapsedTimer clock;
        clock.start();
        grabber.request(request);
        QVERIFY(ready.wait(20000));
        const QImage preview = ready.at(0).at(0).value<QImage>();
        const QImage plain = grabFrame(source, time);
        const QByteArray at = QByteArray::number(time);
        QCOMPARE(preview.size(), QSize(320, 180));
        QVERIFY2(clock.elapsed() < 5000, (at + ": " + QByteArray::number(clock.elapsed()) + " ms").constData());
        if (cueShowing(time))
            QVERIFY2(whitePixels(preview, box) > box.width() * box.height() * 9 / 10, ("no subtitle at " + at).constData());
        else
            QVERIFY2(differingPixels(preview, plain, box) < box.width() * box.height() / 20,
                     ("a subtitle outside its time at " + at).constData());
        QVERIFY2(differingPixels(preview, plain, top) < top.width() * top.height() / 100,
                 ("a difference where no subtitle should be at " + at).constData());
    }
}

void TestEngine::pictureSubtitlesOnAwkwardVideo_data()
{
    QTest::addColumn<QSize>("videoSize");
    QTest::addColumn<QString>("sampleAspect");   // empty = square pixels
    QTest::addColumn<QSize>("canvas");
    QTest::addColumn<double>("cueStart");
    QTest::addColumn<double>("cueEnd");
    QTest::addColumn<QSize>("outputSize");
    QTest::newRow("odd size") << QSize(641, 361) << QString() << QSize(1920, 1080) << 0.5 << 1.5 << QSize(640, 360);
    QTest::newRow("anamorphic DVD frame") << QSize(720, 480) << QStringLiteral("32/27") << QSize(720, 480)
                                          << 0.5 << 1.5 << QSize(720, 480);
    QTest::newRow("cropped film, full-height canvas") << QSize(960, 400) << QString() << QSize(1920, 1080)
                                                      << 0.5 << 1.5 << QSize(960, 400);
    QTest::newRow("cue still showing at the end") << QSize(640, 360) << QString() << QSize(640, 360)
                                                  << 2.0 << 9.0 << QSize(640, 360);
    QTest::newRow("only cue is after the end") << QSize(640, 360) << QString() << QSize(640, 360)
                                               << 10.0 << 11.0 << QSize(640, 360);
}

void TestEngine::pictureSubtitlesOnAwkwardVideo()
{
    QFETCH(QSize, videoSize);
    QFETCH(QString, sampleAspect);
    QFETCH(QSize, canvas);
    QFETCH(double, cueStart);
    QFETCH(double, cueEnd);
    QFETCH(QSize, outputSize);

    const QString name = QStringLiteral("awkward-%1").arg(QTest::currentDataTag()).replace(QRegularExpression("[^a-z-]"), "-");
    const QString supPath = m_dir.filePath(name + QStringLiteral(".sup"));
    QFile sup(supPath);
    QVERIFY(sup.open(QIODevice::WriteOnly));
    QVERIFY(sup.write(fixtureSubtitles(canvas, {{cueStart, cueEnd}})) > 0);
    sup.close();

    // A flat dark picture, so that anything white is the subtitle (4:4:4 allows the odd size).
    const QString source = m_dir.filePath(name + QStringLiteral(".mkv"));
    QStringList make{"-copyts", "-f", "lavfi", "-i",
                     QStringLiteral("color=c=0x203050:r=30:d=3:s=%1x%2").arg(videoSize.width()).arg(videoSize.height()),
                     "-i", supPath, "-map", "0:v", "-map", "1:s", "-c:v", "libx264", "-preset", "ultrafast",
                     "-pix_fmt", "yuv444p", "-c:s", "copy"};
    if (!sampleAspect.isEmpty())
        make << "-vf" << QStringLiteral("setsar=") + sampleAspect;
    QVERIFY(ffmpeg(make << source));

    SubtitleOptions options = subtitleOptions();
    options.action = SubtitleOptions::Action::BurnIn;
    options.fromFile = false;
    const CommandResult result = Commands::subtitles(probe(source), options);
    QVERIFY2(result.ok(), qPrintable(result.error));
    const Job job = run(makeJob(result, source, out(name + QStringLiteral("-burned.mkv"))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error + QLatin1Char('\n') + job.log.right(600)));

    const MediaInfo made = probe(job.outputPath);
    QCOMPARE(QSize(made.primaryVideo()->width, made.primaryVideo()->height), outputSize);
    const int frames = probeValue(job.outputPath, {"-count_packets", "-select_streams", "v:0",
                                                   "-show_entries", "stream=nb_read_packets"}).toInt();
    QVERIFY2(frames >= 89 && frames <= 91, qPrintable(QString::number(frames)));

    for (const double time : {1.0, 1.75, 2.75}) {
        const QImage frame = grabFrame(job.outputPath, time);
        QVERIFY(!frame.isNull());
        const int w = frame.width(), h = frame.height();
        // The middle of the cue's box, wherever the frame's proportions put it.
        const QRect inside(w * 232 / 640, h * 282 / 360, w * 176 / 640, h * 36 / 360);
        const QRect above(0, 0, w, h * 2 / 3);
        const QByteArray at = QByteArray::number(time);
        if (time > cueStart && time < cueEnd) {
            QVERIFY2(whitePixels(frame, inside) > inside.width() * inside.height() * 9 / 10,
                     ("no subtitle picture in its place at " + at).constData());
            QCOMPARE(whitePixels(frame, above), 0);
        } else {
            QVERIFY2(whitePixels(frame, frame.rect()) == 0, ("a subtitle picture outside its time at " + at).constData());
        }
    }
}

void TestEngine::pictureSubtitleFilesAreRefused()
{
    // Reachable through "All files" in the file dialog. Refused up front, since
    // ffmpeg can only fail on them, with a message that means nothing to the user.
    const MediaInfo video = probe(m_hd);
    for (const auto action : {SubtitleOptions::Action::BurnIn, SubtitleOptions::Action::AddTrack}) {
        for (const QString& file : {m_sup, QStringLiteral("/s/MOVIE.SUP"), QStringLiteral("/s/movie.idx")}) {
            SubtitleOptions options = subtitleOptions();
            options.action = action;
            options.subtitleFile = file;
            const CommandResult result = Commands::subtitles(video, options);
            QVERIFY2(!result.ok(), qPrintable(file));
            QVERIFY(result.args.isEmpty());
            QVERIFY2(result.error.contains(QLatin1String("pictures")), qPrintable(result.error));
        }
    }
}

void TestEngine::extractPictureSubtitles()
{
    SubtitleOptions options = subtitleOptions();
    options.action = SubtitleOptions::Action::Extract;
    options.fromFile = false;
    options.track = 0;

    // A Blu-ray track is saved as it is, as a .sup file.
    const MediaInfo pictures = probe(m_pictures);
    QCOMPARE(Commands::subtitleExtension(pictures, options), QStringLiteral("sup"));
    const CommandResult result = Commands::subtitles(pictures, options);
    QVERIFY2(result.ok(), qPrintable(result.error));
    const Job job = run(makeJob(result, m_pictures, out(QStringLiteral("extracted.sup"))));
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    QCOMPARE(probeValue(job.outputPath, {"-show_entries", "format=format_name:stream=codec_name,width,height"}),
             QStringLiteral("hdmv_pgs_subtitle,640,360\nsup"));
    QCOMPARE(subtitleEvents(job.outputPath), blurayEvents(m_muxShift));

    // A DVD track cannot be saved as text, and no job is made for it.
    options.track = 1;
    const CommandResult refused = Commands::subtitles(pictures, options);
    QVERIFY(!refused.ok());
    QVERIFY(refused.args.isEmpty());
    QVERIFY2(refused.error.contains(QLatin1String("VobSub")) && refused.error.contains(QLatin1String("images")),
             qPrintable(refused.error));
    options.track = 0;
    QVERIFY(!Commands::subtitles(probe(m_dvd), options).ok());
}

void TestEngine::convertKeepsPictureSubtitles()
{
    const MediaInfo input = probe(m_pictures);
    QCOMPARE(input.subtitleStreams().size(), 2);
    QCOMPARE(input.subtitleStreams().at(0).codec, QStringLiteral("hdmv_pgs_subtitle"));
    QCOMPARE(input.subtitleStreams().at(1).codec, QStringLiteral("dvd_subtitle"));

    for (const QString container : {"mkv", "mp4", "mov", "webm"}) {
        ConvertSettings settings;
        settings.container = container;
        settings.keepSubtitles = true;
        if (container == QLatin1String("webm")) {
            settings.normalize();
        } else {
            settings.videoEncoder = QStringLiteral("copy");
            settings.audioEncoder = QStringLiteral("copy");
        }
        const CommandResult result = Commands::convert(input, settings);
        QVERIFY2(result.ok(), qPrintable(container + QStringLiteral(": ") + result.error));
        const Job job = run(makeJob(result, m_pictures, out(QStringLiteral("pictures-kept.") + container)));
        QVERIFY2(job.state == Job::State::Done, qPrintable(container + QStringLiteral(": ") + job.error));
        const MediaInfo made = probe(job.outputPath);
        QVERIFY(made.hasVideo());
        QCOMPARE(made.audioStreams().size(), 1);

        if (container == QLatin1String("mkv")) {
            // Matroska takes both picture tracks as they are.
            QVERIFY2(result.notes.isEmpty(), qPrintable(result.notes.join(QLatin1Char('\n'))));
            QCOMPARE(made.subtitleStreams().size(), 2);
            QCOMPARE(made.subtitleStreams().at(0).codec, QStringLiteral("hdmv_pgs_subtitle"));
            QCOMPARE(made.subtitleStreams().at(1).codec, QStringLiteral("dvd_subtitle"));
            QCOMPARE(subtitleEvents(job.outputPath), blurayEvents(m_muxShift));
            continue;
        }
        // The others leave them out and say so, one note per track.
        QVERIFY(made.subtitleStreams().isEmpty());
        const QString label = Codecs::container(container)->label;
        QCOMPARE(result.notes.size(), 2);
        QCOMPARE(result.notes.at(0), QStringLiteral("Subtitle track 1 (PGS) can't be stored in %1 and is left out").arg(label));
        QCOMPARE(result.notes.at(1), QStringLiteral("Subtitle track 2 (VobSub) can't be stored in %1 and is left out").arg(label));
    }
}

void TestEngine::addTrackBesidePictureSubtitles()
{
    SubtitleOptions options = subtitleOptions();
    options.action = SubtitleOptions::Action::AddTrack;
    options.subtitleFile = m_srt;
    options.language = QStringLiteral("deu");
    options.makeDefault = true;

    // Matroska keeps the Blu-ray track next to the new text track.
    const MediaInfo mkv = probe(m_pgs);
    QCOMPARE(Commands::subtitleExtension(mkv, options), QStringLiteral("mkv"));
    CommandResult result = Commands::subtitles(mkv, options);
    QVERIFY2(result.ok(), qPrintable(result.error));
    QVERIFY(result.notes.isEmpty());
    Job job = makeJob(result, m_pgs, out(QStringLiteral("pictures-and-text.mkv")));
    job.inputs << m_srt;
    job = run(job);
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    MediaInfo made = probe(job.outputPath);
    QCOMPARE(made.subtitleStreams().size(), 2);
    QCOMPARE(made.subtitleStreams().at(0).codec, QStringLiteral("hdmv_pgs_subtitle"));
    QCOMPARE(made.subtitleStreams().at(1).codec, QStringLiteral("subrip"));
    QCOMPARE(made.subtitleStreams().at(1).language, QStringLiteral("deu"));
    QVERIFY(made.subtitleStreams().at(1).isDefault);
    QVERIFY(!made.subtitleStreams().at(0).isDefault);
    QCOMPARE(subtitleEvents(job.outputPath), blurayEvents(m_muxShift));

    // A Blu-ray track can't be in an MP4, so the tool meets one only in a file
    // misnamed .mp4 (really Matroska). The output is a true MP4 without that track.
    const QString misnamed = m_dir.filePath(QStringLiteral("bluray-misnamed.mp4"));
    QVERIFY(QFile::copy(m_pgs, misnamed));
    const MediaInfo misnamedInfo = probe(misnamed);
    QCOMPARE(misnamedInfo.subtitleStreams().first().codec, QStringLiteral("hdmv_pgs_subtitle"));
    QCOMPARE(Commands::subtitleExtension(misnamedInfo, options), QStringLiteral("mp4"));
    result = Commands::subtitles(misnamedInfo, options);
    QVERIFY2(result.ok(), qPrintable(result.error));
    QCOMPARE(result.notes, QStringList{QStringLiteral("Subtitle track 1 (PGS) can't be stored in %1 and is left out")
                                         .arg(Codecs::container(QStringLiteral("mp4"))->label)});
    job = makeJob(result, misnamed, out(QStringLiteral("bluray-and-text.mp4")));
    job.inputs << m_srt;
    job = run(job);
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    made = probe(job.outputPath);
    QCOMPARE(made.subtitleStreams().size(), 1);
    QCOMPARE(made.subtitleStreams().first().codec, QStringLiteral("mov_text"));

    // The tool keeps the video's container, and an MP4 can't take picture tracks
    // here (a Blu-ray one can't be in an MP4 at all), so a DVD track in an MP4 is
    // left out, and the user is told.
    const MediaInfo mp4 = probe(m_dvdMp4);
    QCOMPARE(Commands::subtitleExtension(mp4, options), QStringLiteral("mp4"));
    result = Commands::subtitles(mp4, options);
    QVERIFY2(result.ok(), qPrintable(result.error));
    QCOMPARE(result.notes, QStringList{QStringLiteral("Subtitle track 1 (VobSub) can't be stored in %1 and is left out")
                                         .arg(Codecs::container(QStringLiteral("mp4"))->label)});
    job = makeJob(result, m_dvdMp4, out(QStringLiteral("pictures-and-text.mp4")));
    job.inputs << m_srt;
    job = run(job);
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    made = probe(job.outputPath);
    QCOMPARE(made.subtitleStreams().size(), 1);
    QCOMPARE(made.subtitleStreams().first().codec, QStringLiteral("mov_text"));
    QCOMPARE(made.subtitleStreams().first().language, QStringLiteral("deu"));
    QCOMPARE(made.audioStreams().size(), 1);
    QCOMPARE(made.primaryVideo()->codec, QStringLiteral("h264"));
}

QTEST_GUILESS_MAIN(TestEngine)
#include "tst_engine.moc"
