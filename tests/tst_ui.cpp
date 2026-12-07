// End-to-end tests of the interface: each tool page is driven the way a user
// would (add a file, set options, press the button) and the resulting job is
// run by the real ffmpeg. Runs headless with QT_QPA_PLATFORM=offscreen.
//
// Set RECAST_SCREENSHOT_DIR to a folder to also save a picture of every page.

#include "core/appsettings.h"
#include "core/commands.h"
#include "core/jobqueue.h"
#include "core/outputnaming.h"
#include "core/prober.h"
#include "core/subtitletext.h"
#include "core/toolchain.h"
#include "ui/appcontext.h"
#include "ui/jobspanel.h"
#include "ui/mainwindow.h"
#include "ui/pages/convertpage.h"
#include "ui/pages/extractaudiopage.h"
#include "ui/pages/gifpage.h"
#include "ui/pages/mergepage.h"
#include "ui/pages/subtitlepage.h"
#include "ui/pages/trimpage.h"
#include "ui/widgets/commandpreview.h"
#include "ui/widgets/filelistwidget.h"
#include "ui/widgets/framepreview.h"
#include "ui/widgets/outputpicker.h"
#include "ui/widgets/sourcepicker.h"
#include "pgswriter.h"

#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QComboBox>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMimeData>
#include <QPalette>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QAbstractItemView>
#include <QGroupBox>
#include <QListWidget>
#include <QMenuBar>
#include <QScrollArea>
#include <QScrollBar>
#include <QTabBar>
#include <QRadioButton>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QSlider>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QStyleFactory>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

#include <functional>

// Drag events take the position as QPointF from Qt 6.12; older Qt has only
// QPoint (deprecated from 6.16).
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
using DragPos = QPointF;
#else
using DragPos = QPoint;
#endif

namespace {

constexpr int kProbeTimeoutMs = 30000;
constexpr int kJobTimeoutMs = 180000;

bool runFfmpeg(const QString& ffmpeg, const QStringList& args)
{
    QProcess process;
    process.start(ffmpeg, QStringList{"-hide_banner", "-loglevel", "error", "-y"} + args);
    if (!process.waitForFinished(120000)) {
        process.kill();
        process.waitForFinished(2000);
        return false;
    }
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}

// Presses the named button of the next message box that appears. Returns a
// flag that tells whether a box really came up.
QSharedPointer<bool> answerNextMessageBox(const QString& buttonText)
{
    QSharedPointer<bool> answered(new bool(false));
    auto* timer = new QTimer(qApp);
    timer->setInterval(40);
    QObject::connect(timer, &QTimer::timeout, timer, [timer, buttonText, answered] {
        auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        if (!box)
            return;
        timer->stop();
        timer->deleteLater();
        *answered = true;
        const QList<QAbstractButton*> buttons = box->buttons();
        for (QAbstractButton* button : buttons) {
            if (button->text().remove(QLatin1Char('&')) == buttonText) {
                button->click();
                return;
            }
        }
        box->reject();
    });
    timer->start();
    return answered;
}

QByteArray fileBytes(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// Picks an entry the way a click in the drop-down does.
void choose(QComboBox* combo, const QVariant& data)
{
    const int index = combo->findData(data);
    QVERIFY2(index >= 0, qPrintable(combo->objectName() + QStringLiteral(" has no entry ") + data.toString()));
    combo->setCurrentIndex(index);
    emit combo->activated(index);
}

QPalette darkPalette()
{
    QPalette palette;
    const QColor window(42, 46, 50);
    const QColor base(27, 30, 32);
    const QColor text(252, 252, 252);
    const QColor muted(161, 169, 177);
    palette.setColor(QPalette::Window, window);
    palette.setColor(QPalette::WindowText, text);
    palette.setColor(QPalette::Base, base);
    palette.setColor(QPalette::AlternateBase, QColor(35, 38, 41));
    palette.setColor(QPalette::ToolTipBase, window);
    palette.setColor(QPalette::ToolTipText, text);
    palette.setColor(QPalette::Text, text);
    palette.setColor(QPalette::PlaceholderText, muted);
    palette.setColor(QPalette::Button, QColor(49, 54, 59));
    palette.setColor(QPalette::ButtonText, text);
    palette.setColor(QPalette::BrightText, Qt::white);
    palette.setColor(QPalette::Link, QColor(41, 128, 185));
    palette.setColor(QPalette::Highlight, QColor(61, 174, 233));
    palette.setColor(QPalette::HighlightedText, Qt::white);
    for (const QPalette::ColorRole role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        palette.setColor(QPalette::Disabled, role, QColor(110, 116, 122));
    return palette;
}

} // namespace

class TestUi : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();

    void windowHasAllPages();
    void convertFile();
    void convertRejectsImpossibleCombination();
    void convertSettingsPanel();
    void convertBitrateSameAsSource();
    void trimFile();
    void makeGif();
    void extractAudio();
    void mergeFiles();
    void mergeKeepsATypedName();
    void typedNameWithoutExtension();
    void burnInSubtitles();
    void addSubtitleTrack();
    void extractSubtitles();
    void subtitleTextEncoding();
    void pictureSubtitlePreview();
    void existingOutputAsksFirst();
    void batchNeverReplacesAnotherSource();
    void batchKeepsSourcesOfQueuedJobs();
    void oneFileToolWontReplaceAFileInUse();
    void windowTitleFollowsTheQueue();
    void preferenceChangeRefreshesPlannedNames();
    void convertOffersTenBitOnlyIfItWorks();
    void missingLibrariesAreExplained();
    void filesDroppedOnTheWindow();
    void subtitleDroppedOnTheSourceField();
    void largeFolderStaysResponsive();
    void tabGoesTopToBottom();
    void convertSettingsTabOrder();
    void mnemonicsDoNotClash();
    void extractAudioShowsBitrateOnlyWhenItApplies();
    void screenshots();
    void settingsSurviveARestart();

private:
    template <typename Page>
    Page* showPage()
    {
        for (int i = 0; i < m_window->pageCount(); ++i) {
            if (auto* page = qobject_cast<Page*>(m_window->page(i))) {
                m_window->setCurrentPage(i);
                QCoreApplication::processEvents();
                return page;
            }
        }
        return nullptr;
    }

    JobQueue* queue() const { return m_services->context().queue; }
    int newestJobId() const { return queue()->idAt(queue()->jobCount() - 1); }
    // Waits for a job to end and returns a copy of it.
    Job waitForJob(int id);
    MediaInfo probe(const QString& path) const;
    QString out(const QString& name) const { return QDir(m_outDir).filePath(name); }
    void saveShot(const QString& name);
    // The widgets Tab visits on the page showing, starting from the sidebar.
    QList<QWidget*> tabStops();
    // Fails when two visible controls of the page, or one and the menu bar, share an Alt+letter.
    void checkMnemonics(ToolPage* page, const QString& state);
    void loadEveryPage();

    QTemporaryDir m_dir;
    QString m_outDir;
    QString m_main;      // 640x360, 4 s, H.264, two AAC tracks, one SubRip track
    QString m_second;    // same format, different picture
    QString m_small;     // 320x240 VP9/Opus: does not match the others
    QString m_srt;
    QString m_shotDir;
    AppServices* m_services = nullptr;
    MainWindow* m_window = nullptr;
};

Job TestUi::waitForJob(int id)
{
    const bool finished = QTest::qWaitFor([this, id] {
        const Job* job = queue()->job(id);
        return job && !job->isActive();
    }, kJobTimeoutMs);
    const Job* job = queue()->job(id);
    if (!finished || !job) {
        Job failed;
        failed.state = Job::State::Failed;
        failed.error = QStringLiteral("test: job did not finish in time");
        return failed;
    }
    return *job;
}

MediaInfo TestUi::probe(const QString& path) const
{
    return Prober::probeBlocking(m_services->context().toolchain->ffprobe(), path);
}

void TestUi::saveShot(const QString& name)
{
    if (m_shotDir.isEmpty())
        return;
    QCoreApplication::processEvents();
    QVERIFY(m_window->grab().save(QDir(m_shotDir).filePath(name)));
}

void TestUi::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("RecastTest"));
    QCoreApplication::setApplicationName(QStringLiteral("recast-ui-test"));
    QSettings().clear();

    // Headless runs have no desktop theme; pick the icons a KDE session would use.
    if (QIcon::themeName().isEmpty() || QIcon::themeName() == QLatin1String("hicolor"))
        QIcon::setThemeName(QStringLiteral("breeze"));

    m_shotDir = qEnvironmentVariable("RECAST_SCREENSHOT_DIR");
    if (!m_shotDir.isEmpty())
        QVERIFY(QDir().mkpath(m_shotDir));

    m_services = new AppServices(this);
    m_services->start();
    Toolchain* toolchain = m_services->context().toolchain;
    if (!toolchain->available())
        QSKIP("ffmpeg was not found; the interface tests need it");

    QVERIFY(m_dir.isValid());
    m_outDir = m_dir.filePath(QStringLiteral("out"));
    QVERIFY(QDir().mkpath(m_outDir));
    m_main = m_dir.filePath(QStringLiteral("holiday clip.mkv"));
    m_second = m_dir.filePath(QStringLiteral("second part.mkv"));
    m_small = m_dir.filePath(QStringLiteral("phone video.webm"));
    m_srt = m_dir.filePath(QStringLiteral("holiday clip.srt"));

    QFile srt(m_srt);
    QVERIFY(srt.open(QIODevice::WriteOnly));
    srt.write("1\n00:00:00,300 --> 00:00:01,800\nHello from the subtitle file\n\n"
              "2\n00:00:02,000 --> 00:00:03,700\nSecond line\n");
    srt.close();

    const QString ffmpeg = toolchain->ffmpeg();
    QVERIFY(runFfmpeg(ffmpeg, {"-f", "lavfi", "-i", "testsrc2=s=640x360:r=30:d=4",
                               "-f", "lavfi", "-i", "sine=f=440:d=4", "-f", "lavfi", "-i", "sine=f=880:d=4",
                               "-i", m_srt, "-map", "0:v", "-map", "1:a", "-map", "2:a", "-map", "3:s",
                               "-c:v", "libx264", "-preset", "ultrafast", "-pix_fmt", "yuv420p",
                               "-c:a", "aac", "-ac", "2", "-c:s", "srt",
                               "-metadata:s:a:0", "language=eng", "-metadata:s:a:1", "language=fra",
                               "-metadata:s:s:0", "language=eng", m_main}));
    QVERIFY(runFfmpeg(ffmpeg, {"-f", "lavfi", "-i", "smptebars=s=640x360:r=30:d=3",
                               "-f", "lavfi", "-i", "sine=f=660:d=3", "-f", "lavfi", "-i", "sine=f=990:d=3",
                               "-map", "0:v", "-map", "1:a", "-map", "2:a",
                               "-c:v", "libx264", "-preset", "ultrafast", "-pix_fmt", "yuv420p",
                               "-c:a", "aac", "-ac", "2", m_second}));
    QVERIFY(runFfmpeg(ffmpeg, {"-f", "lavfi", "-i", "testsrc=s=320x240:r=25:d=2",
                               "-f", "lavfi", "-i", "sine=f=300:d=2",
                               "-c:v", "libvpx-vp9", "-cpu-used", "8", "-deadline", "realtime",
                               "-c:a", "libopus", m_small}));

    m_window = new MainWindow(m_services->context());
    m_window->resize(1260, 880);
    m_window->show();
    QVERIFY(QTest::qWaitForWindowExposed(m_window));
}

void TestUi::cleanupTestCase()
{
    if (m_services)
        m_services->context().queue->shutdown();
    delete m_window;
    m_window = nullptr;
}

void TestUi::windowHasAllPages()
{
    QCOMPARE(m_window->pageCount(), 6);
    QStringList titles;
    for (int i = 0; i < m_window->pageCount(); ++i) {
        ToolPage* page = m_window->page(i);
        QVERIFY(page);
        QVERIFY(!page->title().isEmpty());
        QVERIFY(!page->description().isEmpty());
        QVERIFY(!page->icon().isNull());
        QVERIFY2(page->primaryButton(), qPrintable(page->title()));
        QVERIFY2(page->commandPreview(), qPrintable(page->title()));
        // Nothing to do yet, so nothing can be started.
        QVERIFY2(!page->primaryButton()->isEnabled(), qPrintable(page->title()));
        titles << page->title();
    }
    QCOMPARE(QSet<QString>(titles.begin(), titles.end()).size(), 6);
    QVERIFY(showPage<ConvertPage>());
    QVERIFY(showPage<TrimPage>());
    QVERIFY(showPage<GifPage>());
    QVERIFY(showPage<ExtractAudioPage>());
    QVERIFY(showPage<MergePage>());
    QVERIFY(showPage<SubtitlePage>());
}

void TestUi::convertFile()
{
    auto* page = showPage<ConvertPage>();
    QVERIFY(page);
    page->setSettings(ConvertSettings());
    page->setOutputFolder(m_outDir);
    page->addFiles({m_main});
    QTRY_VERIFY_WITH_TIMEOUT(page->primaryButton()->isEnabled(), kProbeTimeoutMs);
    QVERIFY(page->commandPreview()->command().contains(QStringLiteral("libx264")));

    const int before = queue()->jobCount();
    QTest::mouseClick(page->primaryButton(), Qt::LeftButton);
    QCOMPARE(queue()->jobCount(), before + 1);
    const Job job = waitForJob(newestJobId());
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    QCOMPARE(QFileInfo(job.outputPath).absolutePath(), QFileInfo(m_outDir).absoluteFilePath());
    QCOMPARE(QFileInfo(job.outputPath).suffix(), QStringLiteral("mp4"));

    const MediaInfo result = probe(job.outputPath);
    QVERIFY(result.valid);
    QCOMPARE(result.primaryVideo()->codec, QStringLiteral("h264"));
    QCOMPARE(result.primaryAudio()->codec, QStringLiteral("aac"));
    QVERIFY(qAbs(result.duration - 4.0) < 0.4);

    // Queued files leave the list.
    QCOMPARE(page->fileList()->fileCount(), 0);
    QVERIFY(!page->primaryButton()->isEnabled());
}

void TestUi::convertRejectsImpossibleCombination()
{
    auto* page = showPage<ConvertPage>();
    QVERIFY(page);
    // H.264 cannot be copied into WebM; the page must say so instead of queuing a doomed job.
    ConvertSettings settings;
    settings.container = QStringLiteral("webm");
    settings.videoEncoder = QStringLiteral("copy");
    settings.audioEncoder = QStringLiteral("libopus");
    page->setSettings(settings);
    page->addFiles({m_main});
    QTRY_COMPARE_WITH_TIMEOUT(page->fileList()->readyMedia().size(), 1, kProbeTimeoutMs);
    QTRY_VERIFY(!page->fileList()->isProbing());
    QCoreApplication::processEvents();
    QVERIFY(!page->primaryButton()->isEnabled());
    QVERIFY(page->commandPreview()->hasProblem());

    // Choosing a workable codec makes it available again.
    settings.videoEncoder = QStringLiteral("libvpx-vp9");
    page->setSettings(settings);
    QTRY_VERIFY(page->primaryButton()->isEnabled());

    page->fileList()->clearFiles();
    page->setSettings(ConvertSettings());
}

void TestUi::convertSettingsPanel()
{
    auto* page = showPage<ConvertPage>();
    QVERIFY(page);
    page->fileList()->clearFiles();
    auto* preset = page->findChild<QComboBox*>(QStringLiteral("presetCombo"));
    auto* container = page->findChild<QComboBox*>(QStringLiteral("containerCombo"));
    auto* video = page->findChild<QComboBox*>(QStringLiteral("videoEncoderCombo"));
    auto* audio = page->findChild<QComboBox*>(QStringLiteral("audioEncoderCombo"));
    auto* resolution = page->findChild<QComboBox*>(QStringLiteral("resolutionCombo"));
    auto* quality = page->findChild<QSlider*>(QStringLiteral("qualitySlider"));
    auto* qualityValue = page->findChild<QLabel*>(QStringLiteral("qualityValueLabel"));
    auto* bitrateMode = page->findChild<QRadioButton*>(QStringLiteral("bitrateModeRadio"));
    auto* bitrate = page->findChild<QSpinBox*>(QStringLiteral("bitrateSpin"));
    auto* tabs = page->findChild<QTabWidget*>(QStringLiteral("settingsTabs"));
    QVERIFY(preset && container && video && audio && resolution && quality && qualityValue && bitrateMode && bitrate && tabs);

    // A preset fills in everything.
    const QString presetName = QStringLiteral("MP4 · H.264 · High quality");
    choose(preset, presetName);
    QCOMPARE(page->settings().container, QStringLiteral("mp4"));
    QCOMPARE(page->settings().videoEncoder, QStringLiteral("libx264"));
    QCOMPARE(page->settings().videoQuality, 18);
    QCOMPARE(page->settings().videoOption, QStringLiteral("slow"));
    QCOMPARE(page->settings().audioBitrateKbps, 192);
    QCOMPARE(quality->value(), 18);
    QCOMPARE(qualityValue->text(), QStringLiteral("CRF 18"));
    // With no file listed, the command shown is an example of what the settings do.
    QVERIFY(page->commandPreview()->command().contains(QStringLiteral("-crf 18")));

    // Changing a value makes it Custom; setting it back finds the preset again.
    quality->setValue(21);
    QCOMPARE(page->settings().videoQuality, 21);
    QCOMPARE(preset->currentIndex(), 0);
    QCOMPARE(qualityValue->text(), QStringLiteral("CRF 21"));
    QVERIFY(page->commandPreview()->command().contains(QStringLiteral("-crf 21")));
    quality->setValue(18);
    QCOMPARE(preset->currentData().toString(), presetName);

    choose(resolution, 720);
    QCOMPARE(page->settings().maxHeight, 720);
    QVERIFY(page->commandPreview()->command().contains(QStringLiteral("scale=1280:720")));

    // A format that cannot hold the current codecs swaps in ones it can, and stops offering the others.
    choose(container, QStringLiteral("webm"));
    QCOMPARE(page->settings().container, QStringLiteral("webm"));
    QCOMPARE(page->settings().videoEncoder, QStringLiteral("libvpx-vp9"));
    QCOMPARE(page->settings().audioEncoder, QStringLiteral("libopus"));
    QVERIFY(video->findData(QStringLiteral("libx264")) < 0);
    QVERIFY(audio->findData(QStringLiteral("aac")) < 0);
    QCOMPARE(page->settings().maxHeight, 720);   // unrelated choices are kept

    // Another codec starts from its own default quality: the numbers are not comparable.
    choose(container, QStringLiteral("mkv"));
    choose(video, QStringLiteral("libx265"));
    QCOMPARE(page->settings().videoEncoder, QStringLiteral("libx265"));
    QCOMPARE(page->settings().videoQuality, 26);
    QCOMPARE(qualityValue->text(), QStringLiteral("CRF 26"));

    // Target bitrate instead of constant quality.
    bitrateMode->click();
    QVERIFY(!page->settings().constantQuality);
    QVERIFY(bitrate->isEnabled());
    QVERIFY(!quality->isEnabled());
    bitrate->setValue(2500);
    QCOMPARE(page->settings().videoBitrateKbps, 2500);
    QVERIFY(page->commandPreview()->command().contains(QStringLiteral("-b:v 2500k")));

    // Copying the picture leaves nothing to tune.
    choose(video, QStringLiteral("copy"));
    QVERIFY(!quality->isEnabled());
    QVERIFY(!bitrate->isEnabled());
    QVERIFY(!resolution->isEnabled());
    QVERIFY(page->commandPreview()->command().contains(QStringLiteral("-c:v copy")));

    // "No audio" is offered for video formats, and the audio choices grey out with it.
    choose(audio, QStringLiteral("none"));
    QCOMPARE(page->settings().audioEncoder, QStringLiteral("none"));
    // With no bitrate to choose, its row goes rather than showing an empty box.
    auto* audioBitrate = page->findChild<QComboBox*>(QStringLiteral("audioBitrateCombo"));
    QVERIFY(audioBitrate->isHidden());
    choose(audio, QStringLiteral("aac"));
    QVERIFY(!audioBitrate->isHidden() && audioBitrate->isEnabled() && audioBitrate->count() > 0);
    choose(audio, QStringLiteral("copy"));
    QVERIFY(audioBitrate->isHidden());
    choose(audio, QStringLiteral("none"));

    // An audio-only format has no use for the Video tab, and must have sound.
    choose(container, QStringLiteral("mp3"));
    QCOMPARE(page->settings().audioEncoder, QStringLiteral("libmp3lame"));
    QVERIFY(!tabs->isTabEnabled(0));
    QVERIFY(audio->findData(QStringLiteral("none")) < 0);
    choose(container, QStringLiteral("mp4"));
    QVERIFY(tabs->isTabEnabled(0));

    page->setSettings(ConvertSettings());
}

void TestUi::trimFile()
{
    auto* page = showPage<TrimPage>();
    QVERIFY(page);
    page->addFiles({m_main});
    QTRY_VERIFY_WITH_TIMEOUT(page->primaryButton()->isEnabled(), kProbeTimeoutMs);
    // A sensible default name is proposed next to the source.
    QVERIFY(!page->outputPath().isEmpty());
    QVERIFY(!OutputNaming::sameFile(page->outputPath(), m_main));

    TrimOptions options;
    options.start = 1.0;
    options.end = 2.5;
    options.reencode = true;
    page->setOptions(options);
    page->setOutputPath(out(QStringLiteral("trimmed.mkv")));
    QTRY_VERIFY(page->primaryButton()->isEnabled());
    QVERIFY(qAbs(page->options().start - 1.0) < 0.01);
    QVERIFY(qAbs(page->options().end - 2.5) < 0.01);

    QTest::mouseClick(page->primaryButton(), Qt::LeftButton);
    const Job job = waitForJob(newestJobId());
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    QCOMPARE(job.outputPath, out(QStringLiteral("trimmed.mkv")));
    const MediaInfo result = probe(job.outputPath);
    QVERIFY(result.valid);
    QVERIFY2(qAbs(result.duration - 1.5) < 0.2, qPrintable(QString::number(result.duration)));
}

void TestUi::makeGif()
{
    auto* page = showPage<GifPage>();
    QVERIFY(page);
    page->addFiles({m_main});
    QTRY_VERIFY_WITH_TIMEOUT(page->primaryButton()->isEnabled(), kProbeTimeoutMs);

    GifOptions options;
    options.start = 0.5;
    options.end = 1.5;
    options.width = 320;
    options.fps = 10;
    page->setOptions(options);
    page->setOutputPath(out(QStringLiteral("clip.gif")));
    QTRY_VERIFY(page->primaryButton()->isEnabled());
    QCOMPARE(page->options().width, 320);
    QCOMPARE(page->options().fps, 10);

    QTest::mouseClick(page->primaryButton(), Qt::LeftButton);
    const Job job = waitForJob(newestJobId());
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    const MediaInfo result = probe(job.outputPath);
    QVERIFY(result.valid);
    QCOMPARE(result.primaryVideo()->codec, QStringLiteral("gif"));
    QCOMPARE(result.primaryVideo()->width, 320);
}

void TestUi::extractAudio()
{
    auto* page = showPage<ExtractAudioPage>();
    QVERIFY(page);
    ExtractAudioOptions options;
    options.format = QStringLiteral("mp3");
    options.bitrateKbps = 192;
    page->setOptions(options);
    page->setOutputFolder(m_outDir);
    page->addFiles({m_main, m_second});
    QTRY_VERIFY_WITH_TIMEOUT(page->primaryButton()->isEnabled(), kProbeTimeoutMs);
    QTRY_COMPARE_WITH_TIMEOUT(page->fileList()->readyMedia().size(), 2, kProbeTimeoutMs);

    const int before = queue()->jobCount();
    QTest::mouseClick(page->primaryButton(), Qt::LeftButton);
    QCOMPARE(queue()->jobCount(), before + 2);
    for (int row = before; row < before + 2; ++row) {
        const Job job = waitForJob(queue()->idAt(row));
        QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
        const MediaInfo result = probe(job.outputPath);
        QVERIFY(result.valid);
        QVERIFY(!result.hasVideo());
        QCOMPARE(result.primaryAudio()->codec, QStringLiteral("mp3"));
    }
    QCOMPARE(page->fileList()->fileCount(), 0);
}

void TestUi::mergeFiles()
{
    auto* page = showPage<MergePage>();
    QVERIFY(page);
    // Same format: can be joined without re-encoding.
    page->addFiles({m_main, m_second});
    QTRY_VERIFY_WITH_TIMEOUT(page->primaryButton()->isEnabled(), kProbeTimeoutMs);
    QTRY_COMPARE_WITH_TIMEOUT(page->fileList()->readyMedia().size(), 2, kProbeTimeoutMs);
    MergeOptions options;
    options.reencode = false;
    page->setOptions(options);
    page->setOutputPath(out(QStringLiteral("joined.mkv")));
    QTRY_VERIFY(page->primaryButton()->isEnabled());
    QTest::mouseClick(page->primaryButton(), Qt::LeftButton);
    Job job = waitForJob(newestJobId());
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    MediaInfo result = probe(job.outputPath);
    QVERIFY(result.valid);
    QVERIFY2(qAbs(result.duration - 7.0) < 0.5, qPrintable(QString::number(result.duration)));

    // Different formats: needs re-encoding, and the page should steer there.
    page->fileList()->clearFiles();
    page->addFiles({m_main, m_small});
    QTRY_COMPARE_WITH_TIMEOUT(page->fileList()->readyMedia().size(), 2, kProbeTimeoutMs);
    QTRY_VERIFY(page->options().reencode);
    page->setOutputPath(out(QStringLiteral("mixed.mkv")));
    QTRY_VERIFY(page->primaryButton()->isEnabled());
    QTest::mouseClick(page->primaryButton(), Qt::LeftButton);
    job = waitForJob(newestJobId());
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    result = probe(job.outputPath);
    QVERIFY(result.valid);
    QCOMPARE(result.primaryVideo()->width, 640);
    QCOMPARE(result.primaryVideo()->height, 360);
    QVERIFY2(qAbs(result.duration - 6.0) < 0.5, qPrintable(QString::number(result.duration)));
}

// Types into the page's "Save as" field the way a user does.
static void typeOutputName(QWidget* page, const QString& text)
{
    auto* edit = page->findChild<QLineEdit*>(QStringLiteral("outputPathEdit"));
    QVERIFY(edit);
    edit->clear();
    QTest::keyClicks(edit, text);
}

void TestUi::mergeKeepsATypedName()
{
    auto* page = showPage<MergePage>();
    QVERIFY(page);
    FileListWidget* list = page->fileList();
    list->clearFiles();
    list->addPaths({m_main, m_second});
    QTRY_VERIFY_WITH_TIMEOUT(page->primaryButton()->isEnabled(), kProbeTimeoutMs);

    // A proposed name follows the first file.
    QCOMPARE(QFileInfo(page->outputPath()).fileName(), QStringLiteral("holiday clip-merged.mkv"));
    list->clearSelection();
    list->topLevelItem(1)->setSelected(true);
    list->moveSelected(-1);
    QTRY_COMPARE(QFileInfo(page->outputPath()).fileName(), QStringLiteral("second part-merged.mkv"));

    // A typed one stays when the files are reordered or removed, or the mode changes.
    const QString typed = out(QStringLiteral("holiday-final.mkv"));
    typeOutputName(page, typed);
    QCOMPARE(page->outputPath(), typed);
    list->moveSelected(1);
    QCOMPARE(page->outputPath(), typed);
    list->removePaths({m_main});
    list->addPaths({m_main});
    QTRY_VERIFY_WITH_TIMEOUT(page->primaryButton()->isEnabled(), kProbeTimeoutMs);
    QCOMPARE(page->outputPath(), typed);
    MergeOptions options;
    options.reencode = true;
    page->setOptions(options);
    QCOMPARE(page->outputPath(), typed);

    // Only its extension follows when the result's format changes.
    list->addPaths({m_small});
    QTRY_COMPARE_WITH_TIMEOUT(list->readyMedia().size(), 3, kProbeTimeoutMs);
    list->clearSelection();
    list->topLevelItem(2)->setSelected(true);
    list->moveSelected(-1);
    list->moveSelected(-1);
    QTRY_COMPARE(page->outputPath(), out(QStringLiteral("holiday-final.webm")));

    list->clearFiles();
    QVERIFY(page->outputPath().isEmpty());
}

void TestUi::typedNameWithoutExtension()
{
    // A name typed without an extension, or with a dot that is not one, gets the tool's extension.
    auto check = [this](ToolPage* page, const std::function<QString()>& outputPath, const QString& extension) {
        for (const QString& name : {QStringLiteral("holiday cut"), QStringLiteral("trip v1.2")}) {
            typeOutputName(page, out(name));
            QCOMPARE(outputPath(), out(name + QLatin1Char('.') + extension));
            QTRY_VERIFY(page->primaryButton()->isEnabled());
            QVERIFY(page->commandPreview()->command().contains(name + QLatin1Char('.') + extension));
        }
        typeOutputName(page, out(QStringLiteral("named.mov")));
        QCOMPARE(outputPath(), out(QStringLiteral("named.mov")));
        typeOutputName(page, out(QStringLiteral("NAMED.") + extension.toUpper()));
        QCOMPARE(outputPath(), out(QStringLiteral("NAMED.") + extension.toUpper()));
    };

    auto* trim = showPage<TrimPage>();
    QVERIFY(trim);
    trim->addFiles({m_main});
    QTRY_VERIFY_WITH_TIMEOUT(trim->primaryButton()->isEnabled(), kProbeTimeoutMs);
    TrimOptions trimOptions;
    trimOptions.start = 0.5;
    trimOptions.end = 1.5;
    trim->setOptions(trimOptions);
    check(trim, [trim] { return trim->outputPath(); }, QStringLiteral("mkv"));
    if (QTest::currentTestFailed())
        return;

    // A folder typed on its own: the proposed name goes into it, not beside it.
    const QString folder = out(QStringLiteral("Videos"));
    QVERIFY(QDir().mkpath(folder));
    typeOutputName(trim, folder);
    QTRY_VERIFY(trim->primaryButton()->isEnabled());
    const QFileInfo intoFolder(trim->outputPath());
    QCOMPARE(intoFolder.absolutePath(), folder);
    QCOMPARE(intoFolder.suffix(), QStringLiteral("mkv"));
    QVERIFY(intoFolder.completeBaseName().contains(QStringLiteral("holiday clip")));
    QVERIFY(trim->commandPreview()->command().contains(QStringLiteral("Videos/holiday clip")));

    // The job really runs.
    typeOutputName(trim, out(QStringLiteral("trip v1.2")));
    QTRY_VERIFY(trim->primaryButton()->isEnabled());
    QTest::mouseClick(trim->primaryButton(), Qt::LeftButton);
    const Job job = waitForJob(newestJobId());
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    QCOMPARE(job.outputPath, out(QStringLiteral("trip v1.2.mkv")));
    QVERIFY(probe(job.outputPath).valid);

    auto* gif = showPage<GifPage>();
    QVERIFY(gif);
    gif->addFiles({m_main});
    QTRY_VERIFY_WITH_TIMEOUT(gif->primaryButton()->isEnabled(), kProbeTimeoutMs);
    check(gif, [gif] { return gif->outputPath(); }, QStringLiteral("gif"));
    if (QTest::currentTestFailed())
        return;

    auto* merge = showPage<MergePage>();
    QVERIFY(merge);
    merge->fileList()->clearFiles();
    merge->addFiles({m_main, m_second});
    QTRY_VERIFY_WITH_TIMEOUT(merge->primaryButton()->isEnabled(), kProbeTimeoutMs);
    check(merge, [merge] { return merge->outputPath(); }, QStringLiteral("mkv"));
    merge->fileList()->clearFiles();
    if (QTest::currentTestFailed())
        return;

    auto* subtitles = showPage<SubtitlePage>();
    QVERIFY(subtitles);
    subtitles->addFiles({m_main});
    SubtitleOptions subtitleOptions;
    subtitleOptions.action = SubtitleOptions::Action::Extract;
    subtitles->setOptions(subtitleOptions);
    QTRY_VERIFY_WITH_TIMEOUT(subtitles->primaryButton()->isEnabled(), kProbeTimeoutMs);
    check(subtitles, [subtitles] { return subtitles->outputPath(); }, QStringLiteral("srt"));

    // Switching to another task on the same video keeps a typed name, with the new extension.
    typeOutputName(subtitles, out(QStringLiteral("my subs.srt")));
    subtitleOptions.action = SubtitleOptions::Action::AddTrack;
    subtitleOptions.subtitleFile = m_srt;
    subtitles->setOptions(subtitleOptions);
    QCOMPARE(subtitles->outputPath(), out(QStringLiteral("my subs.mkv")));
}

void TestUi::burnInSubtitles()
{
    auto* page = showPage<SubtitlePage>();
    QVERIFY(page);
    page->addFiles({m_main, m_srt});   // the page sorts out which is which

    SubtitleOptions options;
    options.action = SubtitleOptions::Action::BurnIn;
    options.fromFile = true;
    options.subtitleFile = m_srt;
    options.fontSize = 22;
    page->setOptions(options);
    if (!m_services->context().toolchain->hasFilter(QStringLiteral("subtitles"))) {
        // Without libass the page says so instead of offering a job that would fail.
        QTRY_VERIFY_WITH_TIMEOUT(page->commandPreview()->problem().contains(QStringLiteral("libass")), kProbeTimeoutMs);
        QVERIFY(!page->primaryButton()->isEnabled());
        QSKIP("This FFmpeg was built without libass, so text subtitles can't be burned in");
    }
    QTRY_VERIFY_WITH_TIMEOUT(page->primaryButton()->isEnabled(), kProbeTimeoutMs);
    QCOMPARE(page->options().subtitleFile, m_srt);
    page->setOutputPath(out(QStringLiteral("burned.mkv")));
    QTRY_VERIFY(page->primaryButton()->isEnabled());
    QVERIFY(page->commandPreview()->command().contains(QStringLiteral("subtitles=")));

    // The preview shows a frame with the text drawn on it.
    const QList<FramePreview*> previews = page->findChildren<FramePreview*>();
    QVERIFY(!previews.isEmpty());
    QTRY_VERIFY_WITH_TIMEOUT(previews.first()->hasFrame(), kProbeTimeoutMs);

    QTest::mouseClick(page->primaryButton(), Qt::LeftButton);
    const Job job = waitForJob(newestJobId());
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    const MediaInfo result = probe(job.outputPath);
    QVERIFY(result.valid);
    QVERIFY(result.hasVideo());
    QVERIFY(result.hasAudio());
}

void TestUi::addSubtitleTrack()
{
    auto* page = showPage<SubtitlePage>();
    QVERIFY(page);
    page->addFiles({m_second});   // has no subtitles of its own
    SubtitleOptions options;
    options.action = SubtitleOptions::Action::AddTrack;
    options.fromFile = true;
    options.subtitleFile = m_srt;
    options.language = QStringLiteral("eng");
    page->setOptions(options);
    QTRY_VERIFY_WITH_TIMEOUT(page->primaryButton()->isEnabled(), kProbeTimeoutMs);
    page->setOutputPath(out(QStringLiteral("with subs.mkv")));
    QTRY_VERIFY(page->primaryButton()->isEnabled());

    QTest::mouseClick(page->primaryButton(), Qt::LeftButton);
    const Job job = waitForJob(newestJobId());
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    const MediaInfo result = probe(job.outputPath);
    QVERIFY(result.valid);
    QCOMPARE(result.subtitleStreams().size(), 1);
    QCOMPARE(result.subtitleStreams().first().language, QStringLiteral("eng"));
    QCOMPARE(result.audioStreams().size(), 2);
}

void TestUi::subtitleTextEncoding()
{
    if (!m_services->context().toolchain->hasFilter(QStringLiteral("subtitles")))
        QSKIP("This FFmpeg was built without libass; the encoding choice is checked through the burn-in preview");
    auto* page = showPage<SubtitlePage>();
    QVERIFY(page);
    auto* encoding = page->findChild<QComboBox*>(QStringLiteral("charsetCombo"));
    QVERIFY(encoding);
    auto* preview = page->findChildren<FramePreview*>().value(0);
    QVERIFY(preview);

    // Every line has letters outside ASCII, written in Windows-1252 (not UTF-8).
    const QString latin1 = m_dir.filePath(QStringLiteral("old subtitles.srt"));
    QFile file(latin1);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(QStringLiteral("1\r\n00:00:00,000 --> 00:00:03,900\r\nCafé crème à la française\r\n\r\n"
                              "2\r\n00:00:01,000 --> 00:00:03,900\r\nÉté üñî\r\n").toLatin1());
    file.close();
    QVERIFY(!SubtitleText::readableAsIs(latin1));

    page->addFiles({m_second});
    SubtitleOptions options;
    options.action = SubtitleOptions::Action::BurnIn;
    options.fromFile = true;
    options.subtitleFile = m_srt;
    page->setOptions(options);
    QTRY_VERIFY_WITH_TIMEOUT(page->primaryButton()->isEnabled(), kProbeTimeoutMs);
    // UTF-8 needs no choice.
    QVERIFY(!encoding->isVisibleTo(page));
    QVERIFY(page->options().charset.isEmpty());

    // Anything else asks, offering the common older encodings, Western first.
    QSignalSpy frames(preview, &FramePreview::frameShown);
    options.subtitleFile = latin1;
    page->setOptions(options);
    QTRY_VERIFY(page->primaryButton()->isEnabled());
    QVERIFY(encoding->isVisibleTo(page));
    QCOMPARE(encoding->count(), SubtitleText::legacyEncodings().size());
    QCOMPARE(page->options().charset, QStringLiteral("CP1252"));
    QVERIFY(page->commandPreview()->command().contains(QStringLiteral("charenc=CP1252")));

    // The preview uses the choice, so the user can see which one is right.
    QTRY_VERIFY_WITH_TIMEOUT(!frames.isEmpty() && !preview->isLoading(), kProbeTimeoutMs);
    QVERIFY(frames.last().first().toBool());
    const QImage western = preview->grab().toImage();
    frames.clear();
    choose(encoding, QStringLiteral("CP1251"));
    QCOMPARE(page->options().charset, QStringLiteral("CP1251"));
    QTRY_VERIFY_WITH_TIMEOUT(!frames.isEmpty() && !preview->isLoading(), kProbeTimeoutMs);
    QVERIFY(frames.last().first().toBool());
    QVERIFY(preview->grab().toImage() != western);

    // options() and setOptions() carry the choice.
    SubtitleOptions round = page->options();
    round.charset = QStringLiteral("CP1250");
    page->setOptions(round);
    QCOMPARE(page->options().charset, QStringLiteral("CP1250"));
    round.charset = QStringLiteral("CP1252");
    page->setOptions(round);
    QCOMPARE(page->options().charset, QStringLiteral("CP1252"));

    // Added as a track, the text arrives intact.
    round.action = SubtitleOptions::Action::AddTrack;
    page->setOptions(round);
    QTRY_VERIFY(page->primaryButton()->isEnabled());
    QVERIFY(encoding->isVisibleTo(page));
    QCOMPARE(page->options().charset, QStringLiteral("CP1252"));
    page->setOutputPath(out(QStringLiteral("latin subs.mkv")));
    QTRY_VERIFY(page->primaryButton()->isEnabled());
    QTest::mouseClick(page->primaryButton(), Qt::LeftButton);
    const Job job = waitForJob(newestJobId());
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    const QString extracted = out(QStringLiteral("latin subs.srt"));
    QVERIFY(runFfmpeg(m_services->context().toolchain->ffmpeg(), {"-i", job.outputPath, "-map", "0:s:0", extracted}));
    const QString text = QString::fromUtf8(fileBytes(extracted));
    QVERIFY2(text.contains(QStringLiteral("Café crème à la française")), qPrintable(text));
    QVERIFY2(text.contains(QStringLiteral("Été üñî")), qPrintable(text));

    // Back to a UTF-8 file: the choice disappears and is not applied.
    round.subtitleFile = m_srt;
    page->setOptions(round);
    QVERIFY(!encoding->isVisibleTo(page));
    QVERIFY(page->options().charset.isEmpty());
    QVERIFY(!page->commandPreview()->command().contains(QStringLiteral("sub_charenc")));
}

void TestUi::pictureSubtitlePreview()
{
    // A Blu-ray subtitle track whose first cue starts well before the frame
    // previewed, and a DVD copy of it.
    const QString ffmpeg = m_services->context().toolchain->ffmpeg();
    const QString sup = m_dir.filePath(QStringLiteral("cues.sup"));
    QFile supFile(sup);
    QVERIFY(supFile.open(QIODevice::WriteOnly));
    const QRect box(220, 270, 200, 60);
    supFile.write(pgsFile(QSize(640, 360), {{0.5, 3.5, box}, {4.5, 5.0, box}}));
    supFile.close();
    const QString bluray = m_dir.filePath(QStringLiteral("disc clip.mkv"));
    const QString dvd = m_dir.filePath(QStringLiteral("dvd clip.mkv"));
    QVERIFY(runFfmpeg(ffmpeg, {"-copyts", "-f", "lavfi", "-i", "testsrc2=s=640x360:r=30:d=6", "-i", sup,
                               "-map", "0:v", "-map", "1:s", "-c:v", "libx264", "-preset", "ultrafast",
                               "-pix_fmt", "yuv420p", "-c:s", "copy", bluray}));
    QVERIFY(runFfmpeg(ffmpeg, {"-fix_sub_duration", "-i", bluray, "-map", "0", "-c:v", "copy", "-c:s", "dvdsub", dvd}));

    auto* page = showPage<SubtitlePage>();
    QVERIFY(page);
    auto* slider = page->findChild<QSlider*>(QStringLiteral("previewSlider"));
    auto* preview = page->findChildren<FramePreview*>().value(0);
    QVERIFY(slider && preview);
    QSignalSpy frames(preview, &FramePreview::frameShown);
    const QRect inside(226, 276, 188, 48);
    auto white = [&inside](const QImage& image) {
        int count = 0;
        for (int y = inside.top(); y <= inside.bottom(); ++y) {
            for (int x = inside.left(); x <= inside.right(); ++x) {
                const QColor c = image.pixelColor(x, y);
                count += c.red() > 200 && c.green() > 200 && c.blue() > 200;
            }
        }
        return count;
    };
    // The frame the page previews at `seconds`, as an image the size of the video.
    auto frameAt = [&](double seconds) {
        frames.clear();
        slider->setValue(qRound(seconds * 10));
        if (!QTest::qWaitFor([&] { return !frames.isEmpty() && !preview->isLoading(); }, kProbeTimeoutMs))
            return QImage();
        return frames.last().first().toBool() ? preview->image() : QImage();
    };

    for (const QString& source : {bluray, dvd}) {
        page->addFiles({source});
        SubtitleOptions options;
        options.action = SubtitleOptions::Action::BurnIn;
        options.fromFile = false;
        options.track = 0;
        page->setOptions(options);
        QTRY_VERIFY_WITH_TIMEOUT(page->primaryButton()->isEnabled(), kProbeTimeoutMs);
        QVERIFY(page->commandPreview()->command().contains(QStringLiteral("overlay")));

        // Seconds into a cue that began 2.5 s before, after it ends, and during the next one.
        for (const auto& [seconds, showing] : {qMakePair(3.0, true), qMakePair(4.0, false), qMakePair(4.7, true),
                                               qMakePair(1.0, true), qMakePair(0.2, false)}) {
            QElapsedTimer clock;
            clock.start();
            const QImage image = frameAt(seconds);
            const QByteArray what = QFileInfo(source).fileName().toUtf8() + " at " + QByteArray::number(seconds);
            QVERIFY2(!image.isNull(), what.constData());
            QCOMPARE(image.size(), QSize(640, 360));
            if (showing)
                QVERIFY2(white(image) > inside.width() * inside.height() * 9 / 10, what.constData());
            else
                QVERIFY2(white(image) < inside.width() * inside.height() / 2, what.constData());
            QVERIFY2(clock.elapsed() < 5000, qPrintable(QString::number(clock.elapsed())));
        }
    }
}

void TestUi::extractSubtitles()
{
    auto* page = showPage<SubtitlePage>();
    QVERIFY(page);
    page->addFiles({m_main});
    SubtitleOptions options;
    options.action = SubtitleOptions::Action::Extract;
    options.fromFile = false;
    options.track = 0;
    page->setOptions(options);
    QTRY_VERIFY_WITH_TIMEOUT(page->primaryButton()->isEnabled(), kProbeTimeoutMs);
    page->setOutputPath(out(QStringLiteral("extracted.srt")));
    QTRY_VERIFY(page->primaryButton()->isEnabled());

    QTest::mouseClick(page->primaryButton(), Qt::LeftButton);
    const Job job = waitForJob(newestJobId());
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    QFile file(job.outputPath);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QVERIFY(file.readAll().contains("Hello from the subtitle file"));
}

void TestUi::existingOutputAsksFirst()
{
    auto* page = showPage<TrimPage>();
    QVERIFY(page);
    page->addFiles({m_main});
    QTRY_VERIFY_WITH_TIMEOUT(page->primaryButton()->isEnabled(), kProbeTimeoutMs);
    TrimOptions options;
    options.start = 0.5;
    options.end = 1.5;
    options.reencode = true;
    page->setOptions(options);

    const QString target = out(QStringLiteral("already here.mkv"));
    QFile existing(target);
    QVERIFY(existing.open(QIODevice::WriteOnly));
    existing.write("an earlier result");
    existing.close();
    auto contents = [&target] {
        QFile file(target);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };

    // Cancel: nothing is queued and the file is untouched.
    page->setOutputPath(target);
    int before = queue()->jobCount();
    QSharedPointer<bool> asked = answerNextMessageBox(QStringLiteral("Cancel"));
    QTest::mouseClick(page->primaryButton(), Qt::LeftButton);
    QVERIFY(*asked);
    QCOMPARE(queue()->jobCount(), before);
    QCOMPARE(contents(), QByteArray("an earlier result"));

    // Keep both: the new file gets a number.
    asked = answerNextMessageBox(QStringLiteral("Keep both"));
    QTest::mouseClick(page->primaryButton(), Qt::LeftButton);
    QVERIFY(*asked);
    QCOMPARE(queue()->jobCount(), before + 1);
    Job job = waitForJob(newestJobId());
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    QCOMPARE(job.outputPath, out(QStringLiteral("already here (1).mkv")));
    QCOMPARE(contents(), QByteArray("an earlier result"));

    // Replace: only now is the old file given up.
    page->setOutputPath(target);
    asked = answerNextMessageBox(QStringLiteral("Replace"));
    QTest::mouseClick(page->primaryButton(), Qt::LeftButton);
    QVERIFY(*asked);
    job = waitForJob(newestJobId());
    QVERIFY2(job.state == Job::State::Done, qPrintable(job.error));
    QCOMPARE(job.outputPath, target);
    QVERIFY(probe(target).valid);

    // Saving over the source itself is refused, whatever the answer would be.
    const qint64 sourceSize = QFileInfo(m_main).size();
    page->setOutputPath(m_main);
    before = queue()->jobCount();
    asked = answerNextMessageBox(QStringLiteral("OK"));
    QTest::mouseClick(page->primaryButton(), Qt::LeftButton);
    QVERIFY(*asked);
    QCOMPARE(queue()->jobCount(), before);
    QCOMPARE(QFileInfo(m_main).size(), sourceSize);
}

void TestUi::batchNeverReplacesAnotherSource()
{
    AppSettings* settings = m_services->context().settings;
    settings->setOverwriteExisting(true);
    const auto restore = qScopeGuard([settings] { settings->setOverwriteExisting(false); });
    const QString ffmpeg = m_services->context().toolchain->ffmpeg();

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString mkv = dir.filePath(QStringLiteral("clip.mkv"));
    const QString mp4 = dir.filePath(QStringLiteral("clip.mp4"));
    const QStringList encode{"-c:v", "libx264", "-preset", "ultrafast", "-pix_fmt", "yuv420p"};
    QVERIFY(runFfmpeg(ffmpeg, QStringList{"-f", "lavfi", "-i", "testsrc2=s=640x360:r=30:d=2"} + encode + QStringList{mkv}));
    QVERIFY(runFfmpeg(ffmpeg, QStringList{"-f", "lavfi", "-i", "smptebars=s=320x240:r=30:d=1"} + encode + QStringList{mp4}));
    const QByteArray mkvBytes = fileBytes(mkv);
    const QByteArray mp4Bytes = fileBytes(mp4);

    // Next to the sources, and through a linked folder that hides the clash from a text compare.
    QStringList folders{QString()};
    const QString linkedFolder = dir.filePath(QStringLiteral("linked"));
    QVERIFY(QFile::link(dir.path(), linkedFolder));
    folders << linkedFolder;

    auto* page = showPage<ConvertPage>();
    QVERIFY(page);
    ConvertSettings s;
    s.videoEncoder = QStringLiteral("copy");
    s.audioEncoder = QStringLiteral("none");
    page->setSettings(s);
    for (const QString& folder : std::as_const(folders)) {
        page->setOutputFolder(folder);
        page->addFiles({mkv, mp4});
        QTRY_COMPARE_WITH_TIMEOUT(page->fileList()->readyMedia().size(), 2, kProbeTimeoutMs);
        QTRY_VERIFY_WITH_TIMEOUT(page->primaryButton()->isEnabled(), kProbeTimeoutMs);

        const int before = queue()->jobCount();
        QTest::mouseClick(page->primaryButton(), Qt::LeftButton);
        QCOMPARE(queue()->jobCount(), before + 2);
        const Job first = waitForJob(queue()->idAt(before));
        const Job second = waitForJob(queue()->idAt(before + 1));
        QVERIFY2(first.state == Job::State::Done, qPrintable(first.error));
        QVERIFY2(second.state == Job::State::Done, qPrintable(second.error));
        for (const Job& job : {first, second}) {
            QVERIFY2(!OutputNaming::sameFile(job.outputPath, mkv), qPrintable(job.outputPath));
            QVERIFY2(!OutputNaming::sameFile(job.outputPath, mp4), qPrintable(job.outputPath));
        }
        QCOMPARE(probe(first.outputPath).primaryVideo()->displaySize().width(), 640);
        QCOMPARE(probe(second.outputPath).primaryVideo()->displaySize().width(), 320);
        QVERIFY(fileBytes(mkv) == mkvBytes);
        QVERIFY(fileBytes(mp4) == mp4Bytes);
    }
    page->setOutputFolder(m_outDir);

    // Extract Audio plans its names the same way.
    const QString wav = dir.filePath(QStringLiteral("song.wav"));
    const QString flac = dir.filePath(QStringLiteral("song.flac"));
    QVERIFY(runFfmpeg(ffmpeg, {"-f", "lavfi", "-i", "sine=f=440:d=1", wav}));
    QVERIFY(runFfmpeg(ffmpeg, {"-f", "lavfi", "-i", "sine=f=880:d=2", flac}));
    const QByteArray flacBytes = fileBytes(flac);
    auto* audioPage = showPage<ExtractAudioPage>();
    QVERIFY(audioPage);
    ExtractAudioOptions audioOptions;
    audioOptions.format = QStringLiteral("flac");
    audioPage->setOptions(audioOptions);
    audioPage->setOutputFolder(QString());
    audioPage->addFiles({wav, flac});
    QTRY_COMPARE_WITH_TIMEOUT(audioPage->fileList()->readyMedia().size(), 2, kProbeTimeoutMs);
    QTRY_VERIFY_WITH_TIMEOUT(audioPage->primaryButton()->isEnabled(), kProbeTimeoutMs);
    const int before = queue()->jobCount();
    QTest::mouseClick(audioPage->primaryButton(), Qt::LeftButton);
    QCOMPARE(queue()->jobCount(), before + 2);
    const Job fromWav = waitForJob(queue()->idAt(before));
    const Job fromFlac = waitForJob(queue()->idAt(before + 1));
    QVERIFY2(fromWav.state == Job::State::Done, qPrintable(fromWav.error));
    QVERIFY2(fromFlac.state == Job::State::Done, qPrintable(fromFlac.error));
    QVERIFY(!OutputNaming::sameFile(fromWav.outputPath, flac));
    QVERIFY(fileBytes(flac) == flacBytes);
    QVERIFY(qAbs(probe(fromFlac.outputPath).duration - 2.0) < 0.2);
    audioPage->setOutputFolder(m_outDir);
}

void TestUi::batchKeepsSourcesOfQueuedJobs()
{
    AppSettings* settings = m_services->context().settings;
    settings->setOverwriteExisting(true);
    queue()->setPaused(true);
    const auto restore = qScopeGuard([this, settings] {
        queue()->setPaused(false);
        settings->setOverwriteExisting(false);
    });
    const QString ffmpeg = m_services->context().toolchain->ffmpeg();

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString mp4 = dir.filePath(QStringLiteral("a.mp4"));
    const QString mkv = dir.filePath(QStringLiteral("a.mkv"));
    const QStringList encode{"-c:v", "libx264", "-preset", "ultrafast", "-pix_fmt", "yuv420p"};
    QVERIFY(runFfmpeg(ffmpeg, QStringList{"-f", "lavfi", "-i", "smptebars=s=320x240:r=30:d=1"} + encode + QStringList{mp4}));
    QVERIFY(runFfmpeg(ffmpeg, QStringList{"-f", "lavfi", "-i", "testsrc2=s=640x360:r=30:d=2"} + encode + QStringList{mkv}));
    const QByteArray mkvBytes = fileBytes(mkv);

    auto* page = showPage<ConvertPage>();
    QVERIFY(page);
    ConvertSettings s;
    s.container = QStringLiteral("mkv");
    s.videoEncoder = QStringLiteral("copy");
    s.audioEncoder = QStringLiteral("none");
    page->setSettings(s);
    page->setOutputFolder(QString());

    // First the file whose source is queued, then a batch that would land on it.
    page->addFiles({mkv});
    QTRY_VERIFY_WITH_TIMEOUT(page->primaryButton()->isEnabled(), kProbeTimeoutMs);
    const int before = queue()->jobCount();
    QTest::mouseClick(page->primaryButton(), Qt::LeftButton);
    page->addFiles({mp4});
    QTRY_VERIFY_WITH_TIMEOUT(page->primaryButton()->isEnabled(), kProbeTimeoutMs);
    QTest::mouseClick(page->primaryButton(), Qt::LeftButton);
    QCOMPARE(queue()->jobCount(), before + 2);
    const int fromMkv = queue()->idAt(before);
    const int fromMp4 = queue()->idAt(before + 1);
    QVERIFY(!OutputNaming::sameFile(queue()->job(fromMp4)->outputPath, mkv));

    queue()->setPaused(false);
    const Job first = waitForJob(fromMkv);
    const Job second = waitForJob(fromMp4);
    QVERIFY2(first.state == Job::State::Done, qPrintable(first.error));
    QVERIFY2(second.state == Job::State::Done, qPrintable(second.error));
    QVERIFY(fileBytes(mkv) == mkvBytes);
    QCOMPARE(probe(first.outputPath).primaryVideo()->displaySize().width(), 640);
    QCOMPARE(probe(second.outputPath).primaryVideo()->displaySize().width(), 320);
    page->setOutputFolder(m_outDir);
}

void TestUi::oneFileToolWontReplaceAFileInUse()
{
    auto* page = showPage<TrimPage>();
    QVERIFY(page);
    page->addFiles({m_main});
    QTRY_VERIFY_WITH_TIMEOUT(page->primaryButton()->isEnabled(), kProbeTimeoutMs);
    TrimOptions options;
    options.start = 0.5;
    options.end = 1.5;
    options.reencode = true;
    page->setOptions(options);

    const QString busy = out(QStringLiteral("read by a queued job.mkv"));
    QVERIFY(QFile::copy(m_second, busy));
    const QByteArray before = fileBytes(busy);

    queue()->setPaused(true);
    const auto resume = qScopeGuard([this] { queue()->setPaused(false); });
    Job reader;
    reader.tool = QStringLiteral("Test");
    reader.title = QStringLiteral("reader");
    reader.inputs = {busy};
    reader.outputPath = out(QStringLiteral("reader result.mkv"));
    reader.args = {"-i", busy, "-c", "copy"};
    const int readerId = queue()->add(reader);

    // "Replace" is not on offer: the helper closes a box that lacks the button.
    page->setOutputPath(busy);
    const int count = queue()->jobCount();
    QSharedPointer<bool> asked = answerNextMessageBox(QStringLiteral("Replace"));
    QTest::mouseClick(page->primaryButton(), Qt::LeftButton);
    QVERIFY(*asked);
    QCOMPARE(queue()->jobCount(), count);

    asked = answerNextMessageBox(QStringLiteral("Keep both"));
    QTest::mouseClick(page->primaryButton(), Qt::LeftButton);
    QVERIFY(*asked);
    QCOMPARE(queue()->jobCount(), count + 1);
    const int trimId = newestJobId();
    QVERIFY(!OutputNaming::sameFile(queue()->job(trimId)->outputPath, busy));

    queue()->setPaused(false);
    QCOMPARE(waitForJob(readerId).state, Job::State::Done);
    QCOMPARE(waitForJob(trimId).state, Job::State::Done);
    QVERIFY(fileBytes(busy) == before);
}

void TestUi::windowTitleFollowsTheQueue()
{
    const auto percent = [this] {
        static const QRegularExpression pattern(QStringLiteral("^(\\d+)%"));
        const QRegularExpressionMatch match = pattern.match(m_window->windowTitle());
        return match.hasMatch() ? match.captured(1).toInt() : -1;
    };
    int serial = 0;
    const auto paced = [this, &serial] {
        Job job;
        job.tool = QStringLiteral("Test");
        job.outputPath = out(QStringLiteral("title %1.mkv").arg(++serial));
        job.title = QFileInfo(job.outputPath).fileName();
        job.args = {"-re", "-f", "lavfi", "-i", "testsrc2=s=160x120:r=30:d=3",
                    "-c:v", "libx264", "-preset", "ultrafast"};
        job.duration = 3;
        return job;
    };
    const auto waitForProgress = [this](int id, double wanted) {
        return QTest::qWaitFor([this, id, wanted] {
            const Job* job = queue()->job(id);
            return job && job->state == Job::State::Running && job->progress >= wanted;
        }, kJobTimeoutMs);
    };
    const auto waitForIdle = [this] {
        return QTest::qWaitFor([this] { return !queue()->hasActiveJobs(); }, kJobTimeoutMs);
    };
    QVERIFY(waitForIdle());

    // Retried from an idle queue.
    queue()->setPaused(true);
    const int retried = queue()->add(paced());
    queue()->cancel(retried);
    queue()->setPaused(false);
    queue()->retry(retried);
    QVERIFY(waitForProgress(retried, 0.5));
    QVERIFY2(percent() >= 40, qPrintable(m_window->windowTitle()));
    QVERIFY(waitForIdle());

    // A waiting job removed from the run no longer holds the total down.
    const int kept = queue()->add(paced());
    const int removed = queue()->add(paced());
    queue()->remove(removed);
    QVERIFY(waitForProgress(kept, 0.5));
    QVERIFY2(percent() >= 40, qPrintable(m_window->windowTitle()));
    QVERIFY(waitForIdle());

    // Retried during a run: counted once, so the title can't read 100% early.
    const int first = queue()->add(paced());
    const int second = queue()->add(paced());
    QVERIFY(QTest::qWaitFor([&] { return queue()->job(first)->state == Job::State::Running; }, kJobTimeoutMs));
    queue()->cancel(first);
    QVERIFY(QTest::qWaitFor([&] { return queue()->job(second)->state == Job::State::Running; }, kJobTimeoutMs));
    queue()->retry(first);
    QVERIFY(waitForProgress(first, 0.1));
    QVERIFY2(percent() < 100, qPrintable(m_window->windowTitle()));
    QVERIFY(waitForIdle());
    QCOMPARE(m_window->windowTitle(), QStringLiteral("Recast"));
}

void TestUi::preferenceChangeRefreshesPlannedNames()
{
    AppSettings* settings = m_services->context().settings;
    settings->setOverwriteExisting(false);
    const auto restore = qScopeGuard([settings] { settings->setOverwriteExisting(false); });
    const QString ffmpeg = m_services->context().toolchain->ffmpeg();

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = dir.filePath(QStringLiteral("song.wav"));
    QVERIFY(runFfmpeg(ffmpeg, {"-f", "lavfi", "-i", "sine=f=440:d=1", source}));

    const auto plannedName = [](FileListWidget* list) {
        const auto* tree = list->findChild<QAbstractItemView*>();
        const QAbstractItemModel* model = tree ? tree->model() : nullptr;
        return model ? model->index(0, FileListWidget::StatusColumn).data().toString() : QString();
    };

    auto* audioPage = showPage<ExtractAudioPage>();
    QVERIFY(audioPage);
    ExtractAudioOptions options;
    options.format = QStringLiteral("flac");
    audioPage->setOptions(options);
    audioPage->setOutputFolder(QString());
    QFile taken(dir.filePath(QStringLiteral("song.flac")));
    QVERIFY(taken.open(QIODevice::WriteOnly));
    taken.write("existing");
    taken.close();
    audioPage->addFiles({source});
    QTRY_VERIFY_WITH_TIMEOUT(audioPage->primaryButton()->isEnabled(), kProbeTimeoutMs);
    QTRY_COMPARE_WITH_TIMEOUT(plannedName(audioPage->fileList()), QStringLiteral("song (1).flac"), kProbeTimeoutMs);

    settings->setOverwriteExisting(true);
    QTRY_COMPARE_WITH_TIMEOUT(plannedName(audioPage->fileList()), QStringLiteral("song.flac"), 2000);
    settings->setOverwriteExisting(false);
    QTRY_COMPARE_WITH_TIMEOUT(plannedName(audioPage->fileList()), QStringLiteral("song (1).flac"), 2000);
    audioPage->fileList()->removePaths({source});
    audioPage->setOutputFolder(m_outDir);

    auto* convertPage = showPage<ConvertPage>();
    QVERIFY(convertPage);
    ConvertSettings s;
    s.container = QStringLiteral("mkv");
    convertPage->setSettings(s);
    convertPage->setOutputFolder(QString());
    QFile takenVideo(dir.filePath(QStringLiteral("clip.mkv")));
    QVERIFY(takenVideo.open(QIODevice::WriteOnly));
    takenVideo.write("existing");
    takenVideo.close();
    const QString video = dir.filePath(QStringLiteral("clip.webm"));
    QVERIFY(runFfmpeg(ffmpeg, {"-f", "lavfi", "-i", "testsrc2=s=160x120:r=10:d=1", "-c:v", "libvpx-vp9",
                               "-deadline", "realtime", "-cpu-used", "8", video}));
    convertPage->addFiles({video});
    QTRY_VERIFY_WITH_TIMEOUT(convertPage->primaryButton()->isEnabled(), kProbeTimeoutMs);
    QTRY_COMPARE_WITH_TIMEOUT(plannedName(convertPage->fileList()), QStringLiteral("clip (1).mkv"), kProbeTimeoutMs);
    settings->setOverwriteExisting(true);
    QTRY_COMPARE_WITH_TIMEOUT(plannedName(convertPage->fileList()), QStringLiteral("clip.mkv"), 2000);
    convertPage->fileList()->removePaths({video});
    convertPage->setOutputFolder(m_outDir);
}

void TestUi::convertBitrateSameAsSource()
{
    auto* page = showPage<ConvertPage>();
    QVERIFY(page);
    page->fileList()->clearFiles();
    page->setSettings(ConvertSettings());
    const auto restore = qScopeGuard([page] {
        page->fileList()->clearFiles();
        page->setSettings(ConvertSettings());
    });
    auto* bitrateMode = page->findChild<QRadioButton*>(QStringLiteral("bitrateModeRadio"));
    auto* bitrate = page->findChild<QSpinBox*>(QStringLiteral("bitrateSpin"));
    auto* same = page->findChild<QCheckBox*>(QStringLiteral("bitrateSourceCheck"));
    auto* audioBitrate = page->findChild<QComboBox*>(QStringLiteral("audioBitrateCombo"));
    auto* audio = page->findChild<QComboBox*>(QStringLiteral("audioEncoderCombo"));
    QVERIFY(bitrateMode && bitrate && same && audioBitrate && audio);

    // Only bitrate mode has a bitrate to copy.
    QVERIFY(!same->isEnabled());
    bitrateMode->setChecked(true);
    QVERIFY(same->isEnabled());
    QVERIFY(bitrate->isEnabled());
    bitrate->setValue(3000);
    QCOMPARE(page->settings().videoBitrateKbps, 3000);

    same->setChecked(true);
    QCOMPARE(page->settings().videoBitrateKbps, 0);
    QVERIFY(!bitrate->isEnabled());
    // Unticked, the bitrate typed before comes back.
    same->setChecked(false);
    QCOMPARE(page->settings().videoBitrateKbps, 3000);
    QVERIFY(bitrate->isEnabled());
    same->setChecked(true);

    // Audio offers it first, and keeps it when the codec changes.
    QCOMPARE(audioBitrate->itemText(0), QStringLiteral("Same as source"));
    choose(audioBitrate, 0);
    QCOMPARE(page->settings().audioBitrateKbps, 0);
    choose(audio, QStringLiteral("libmp3lame"));
    QCOMPARE(page->settings().audioBitrateKbps, 0);
    QCOMPARE(audioBitrate->currentData().toInt(), 0);

    // Saved and loaded again, as a preset would be.
    const ConvertSettings chosen = page->settings();
    page->setSettings(ConvertSettings());
    QVERIFY(!same->isChecked());
    page->setSettings(ConvertSettings::fromJson(chosen.toJson()));
    QVERIFY(same->isChecked());
    QCOMPARE(audioBitrate->currentData().toInt(), 0);

    // With a file listed, the command carries that file's rates.
    page->addFiles({m_main});
    QTRY_VERIFY_WITH_TIMEOUT(page->primaryButton()->isEnabled(), kProbeTimeoutMs);
    const QString command = page->commandPreview()->command();
    QVERIFY2(QRegularExpression(QStringLiteral("-b:v \\d+k")).match(command).hasMatch(), qPrintable(command));
    QVERIFY2(command.contains(QLatin1String("-c:a libmp3lame -b:a:0")), qPrintable(command));
}

void TestUi::convertOffersTenBitOnlyIfItWorks()
{
    AppSettings* settings = m_services->context().settings;
    Toolchain* toolchain = m_services->context().toolchain;
    const QString realFfmpeg = toolchain->ffmpeg();

    // Stands in for ffmpeg on a GPU whose HEVC encoder has no Main10 profile.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString fake = dir.filePath(QStringLiteral("ffmpeg"));
    QFile script(fake);
    QVERIFY(script.open(QIODevice::WriteOnly));
    script.write("#!/bin/sh\nreal='" + realFfmpeg.toUtf8() + "'\n"
                 "case \" $* \" in\n"
                 "*' -encoders '*) \"$real\" \"$@\"; echo ' V....D hevc_vulkan  fake'; exit 0;;\n"
                 "*color=c=black:s=320x240*)\n"
                 "  case \" $* \" in *' hevc_vulkan '*) ;; *) exit 1;; esac\n"
                 "  case \"$*\" in *p010*) exit 1;; esac\n"
                 "  exit 0;;\n"
                 "esac\n"
                 "exec \"$real\" \"$@\"\n");
    script.close();
    script.setPermissions(script.permissions() | QFile::ExeOwner);

    auto* page = showPage<ConvertPage>();
    QVERIFY(page);
    const auto restore = qScopeGuard([&] {
        settings->setFfmpegPath(QString());
        const bool restored = QTest::qWaitFor([&] {
            return toolchain->ffmpeg() == realFfmpeg && toolchain->tenBitProbeFinished();
        }, 30000);
        if (!restored)
            qWarning("the real ffmpeg did not come back in time");
        page->setSettings(ConvertSettings());
        page->fileList()->clearFiles();
        page->setOutputFolder(m_outDir);
    });
    settings->setFfmpegPath(fake);
    QTRY_VERIFY_WITH_TIMEOUT(toolchain->ffmpeg() == fake && toolchain->tenBitProbeFinished(), 30000);
    QVERIFY(toolchain->hasEncoder(QStringLiteral("hevc_vulkan")));
    QVERIFY(!toolchain->hasTenBit(QStringLiteral("hevc_vulkan")));

    // A 10-bit source with "Same as source".
    const QString source = dir.filePath(QStringLiteral("ten.mkv"));
    QVERIFY(runFfmpeg(realFfmpeg, {"-f", "lavfi", "-i", "testsrc2=s=320x240:r=10:d=1", "-vf", "format=yuv420p10le",
                                   "-c:v", "libx265", "-preset", "ultrafast", "-x265-params", "log-level=error", source}));
    ConvertSettings s;
    s.container = QStringLiteral("mkv");
    s.videoEncoder = QStringLiteral("hevc_vulkan");
    s.audioEncoder = QStringLiteral("none");
    s.bitDepth = 0;
    page->setSettings(s);
    page->setOutputFolder(dir.path());
    page->addFiles({source});
    QTRY_VERIFY_WITH_TIMEOUT(page->primaryButton()->isEnabled(), kProbeTimeoutMs);

    auto* depth = page->findChild<QComboBox*>(QStringLiteral("bitDepthCombo"));
    QVERIFY(depth);
    const auto* model = qobject_cast<QStandardItemModel*>(depth->model());
    QVERIFY(model);
    QVERIFY(!model->item(depth->findData(10))->isEnabled());
    QVERIFY2(page->commandPreview()->command().contains(QStringLiteral("format=nv12,hwupload")),
             qPrintable(page->commandPreview()->command()));
    QVERIFY(!page->commandPreview()->command().contains(QStringLiteral("p010")));

    // A software encoder keeps its 10-bit entry.
    s.videoEncoder = QStringLiteral("libx265");
    page->setSettings(s);
    QVERIFY(model->item(depth->findData(10))->isEnabled());

    // 10-bit chosen earlier, on an encoder now known not to manage it, drops to 8-bit.
    s.videoEncoder = QStringLiteral("hevc_vulkan");
    s.bitDepth = 10;
    page->setSettings(s);
    QCOMPARE(depth->currentData().toInt(), 8);
    QCOMPARE(page->settings().bitDepth, 8);
}

void TestUi::filesDroppedOnTheWindow()
{
    // A drop anywhere on the window goes to the page that is showing.
    auto* page = showPage<ExtractAudioPage>();
    QVERIFY(page);
    page->fileList()->clearFiles();
    QMimeData files;
    files.setUrls({QUrl::fromLocalFile(m_main), QUrl::fromLocalFile(m_second)});
    QDragEnterEvent enter(DragPos(5, 5), Qt::CopyAction, &files, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(m_window, &enter);
    QVERIFY(enter.isAccepted());
    QDropEvent drop(QPointF(5, 5), Qt::CopyAction, &files, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(m_window, &drop);
    QCOMPARE(page->fileList()->paths(), (QStringList{m_main, m_second}));
    page->fileList()->clearFiles();

    // On a one-file page the first file becomes the source.
    auto* trim = showPage<TrimPage>();
    QDropEvent second(QPointF(5, 5), Qt::CopyAction, &files, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(m_window, &second);
    QTRY_VERIFY_WITH_TIMEOUT(trim->primaryButton()->isEnabled(), kProbeTimeoutMs);
    QVERIFY(trim->commandPreview()->command().contains(QStringLiteral("holiday clip.mkv")));
}

void TestUi::subtitleDroppedOnTheSourceField()
{
    auto* page = showPage<SubtitlePage>();
    QVERIFY(page);
    auto* picker = page->findChild<SourcePicker*>();
    auto* subtitleFile = page->findChild<QLineEdit*>(QStringLiteral("subtitleFileEdit"));
    QVERIFY(picker && subtitleFile);
    page->addFiles({m_second});
    QTRY_VERIFY_WITH_TIMEOUT(picker->hasMedia(), kProbeTimeoutMs);
    subtitleFile->clear();

    auto dropOnPicker = [picker](const QStringList& paths) {
        QMimeData data;
        QList<QUrl> urls;
        for (const QString& path : paths)
            urls << QUrl::fromLocalFile(path);
        data.setUrls(urls);
        const QPointF centre(picker->width() / 2.0, picker->height() / 2.0);
        QDragEnterEvent enter(DragPos(centre.toPoint()), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(picker, &enter);
        QDropEvent drop(centre, Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(picker, &drop);
        return drop.isAccepted();
    };

    // A subtitle file dropped on the video's field becomes the subtitle file.
    QVERIFY(dropOnPicker({m_srt}));
    QCOMPARE(picker->path(), m_second);
    QCOMPARE(QDir::fromNativeSeparators(subtitleFile->text()), m_srt);

    // Dropped together, each goes to its own field, whatever the order.
    subtitleFile->clear();
    QVERIFY(dropOnPicker({m_srt, m_main}));
    QCOMPARE(picker->path(), m_main);
    QCOMPARE(QDir::fromNativeSeparators(subtitleFile->text()), m_srt);

    // A picture subtitle file is not a video either: it goes to the subtitle field, which refuses it.
    const QString sup = m_dir.filePath(QStringLiteral("disc subtitles.sup"));
    QFile supFile(sup);
    QVERIFY(supFile.open(QIODevice::WriteOnly));
    supFile.write("PG");
    supFile.close();
    QVERIFY(dropOnPicker({sup}));
    QCOMPARE(picker->path(), m_main);
    QCOMPARE(QDir::fromNativeSeparators(subtitleFile->text()), sup);
    QTRY_VERIFY_WITH_TIMEOUT(picker->hasMedia(), kProbeTimeoutMs);
    QVERIFY(page->commandPreview()->hasProblem());
    QVERIFY(!page->primaryButton()->isEnabled());
    subtitleFile->clear();
}

void TestUi::settingsSurviveARestart()
{
    QTRY_VERIFY_WITH_TIMEOUT(!queue()->hasActiveJobs(), 30000);

    ConvertSettings wanted;
    wanted.container = QStringLiteral("mkv");
    wanted.videoEncoder = QStringLiteral("libx265");
    wanted.videoQuality = 24;
    wanted.videoOption = QStringLiteral("slow");
    wanted.maxHeight = 720;
    wanted.audioEncoder = QStringLiteral("libopus");
    wanted.audioBitrateKbps = 96;
    wanted.keepSubtitles = true;
    wanted.trimStartEnabled = true;   // these two must NOT come back: see below
    wanted.trimStart = 5;
    wanted.extraArgs = QStringLiteral("-threads 2");
    wanted.normalize();
    showPage<ConvertPage>()->setSettings(wanted);

    GifOptions gif;
    gif.width = 640;
    gif.fps = 24;
    gif.loop = false;
    gif.dither = QStringLiteral("bayer");
    showPage<GifPage>()->setOptions(gif);

    ExtractAudioOptions audio;
    audio.format = QStringLiteral("opus");
    audio.bitrateKbps = 96;
    showPage<ExtractAudioPage>()->setOptions(audio);

    QVERIFY(showPage<MergePage>());
    const int mergeIndex = m_window->currentPage();

    // Close the window as the user would, and start again.
    QVERIFY(m_window->close());
    delete m_window;
    m_window = new MainWindow(m_services->context());
    m_window->show();
    QVERIFY(QTest::qWaitForWindowExposed(m_window));

    QCOMPARE(m_window->currentPage(), mergeIndex);
    ConvertSettings expected = wanted;
    // A cut or extra arguments silently carried into the next session would be a trap.
    expected.trimStartEnabled = false;
    expected.extraArgs.clear();
    const ConvertSettings restored = showPage<ConvertPage>()->settings();
    QCOMPARE(restored.container, expected.container);
    QCOMPARE(restored.videoEncoder, expected.videoEncoder);
    QCOMPARE(restored.videoQuality, expected.videoQuality);
    QCOMPARE(restored.extraArgs, QString());
    QVERIFY(!restored.trimStartEnabled);
    QVERIFY(restored == expected);

    const GifOptions restoredGif = showPage<GifPage>()->options();
    QCOMPARE(restoredGif.width, 640);
    QCOMPARE(restoredGif.fps, 24);
    QCOMPARE(restoredGif.loop, false);
    QCOMPARE(restoredGif.dither, QStringLiteral("bayer"));
    QCOMPARE(showPage<ExtractAudioPage>()->options().format, QStringLiteral("opus"));
    QCOMPARE(showPage<ExtractAudioPage>()->options().bitrateKbps, 96);
}

void TestUi::missingLibrariesAreExplained()
{
    // Stands in for an ffmpeg built without libass and libvorbis, as some are.
    AppSettings* settings = m_services->context().settings;
    Toolchain* toolchain = m_services->context().toolchain;
    const QString realFfmpeg = toolchain->ffmpeg();
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString fake = dir.filePath(QStringLiteral("ffmpeg"));
    QFile script(fake);
    QVERIFY(script.open(QIODevice::WriteOnly));
    script.write("#!/bin/sh\nreal='" + realFfmpeg.toUtf8() + "'\n"
                 "case \" $* \" in\n"
                 "*' -filters '*) \"$real\" \"$@\" | grep -v -E ' (subtitles|ass) '; exit 0;;\n"
                 "*' -encoders '*) \"$real\" \"$@\" | grep -v ' libvorbis '; exit 0;;\n"
                 "esac\n"
                 "exec \"$real\" \"$@\"\n");
    script.close();
    script.setPermissions(script.permissions() | QFile::ExeOwner);

    auto* subtitles = showPage<SubtitlePage>();
    QVERIFY(subtitles);
    auto* extract = m_window->findChild<ExtractAudioPage*>();
    QVERIFY(extract);
    const auto restore = qScopeGuard([&] {
        settings->setFfmpegPath(QString());
        if (!QTest::qWaitFor([&] { return toolchain->ffmpeg() == realFfmpeg && toolchain->tenBitProbeFinished(); }, 30000))
            qWarning("the real ffmpeg did not come back in time");
        extract->setOptions(ExtractAudioOptions());
        extract->fileList()->clearFiles();
    });
    settings->setFfmpegPath(fake);
    QTRY_VERIFY_WITH_TIMEOUT(toolchain->ffmpeg() == fake && toolchain->tenBitProbeFinished(), 30000);
    QVERIFY(!toolchain->hasFilter(QStringLiteral("subtitles")));
    QVERIFY(!toolchain->hasEncoder(QStringLiteral("libvorbis")));
    QVERIFY(toolchain->hasFilter(QStringLiteral("scale")));

    // Burning in a text file: refused with the reason, not queued to fail.
    subtitles->addFiles({m_main});
    SubtitleOptions options;
    options.action = SubtitleOptions::Action::BurnIn;
    options.fromFile = true;
    options.subtitleFile = m_srt;
    subtitles->setOptions(options);
    QTRY_VERIFY_WITH_TIMEOUT(subtitles->commandPreview()->problem().contains(QStringLiteral("libass")), kProbeTimeoutMs);
    QVERIFY(!subtitles->primaryButton()->isEnabled());
    // Adding the same file as a track needs no libass.
    options.action = SubtitleOptions::Action::AddTrack;
    subtitles->setOptions(options);
    QTRY_VERIFY_WITH_TIMEOUT(subtitles->primaryButton()->isEnabled(), kProbeTimeoutMs);
    QVERIFY(!subtitles->commandPreview()->hasProblem());

    // Extract Audio greys out OGG Vorbis and says why; the other formats stay.
    showPage<ExtractAudioPage>();
    extract->addFiles({m_main});
    auto* format = extract->findChild<QComboBox*>(QStringLiteral("formatCombo"));
    QVERIFY(format);
    QTRY_VERIFY_WITH_TIMEOUT(extract->primaryButton()->isEnabled(), kProbeTimeoutMs);
    auto* model = qobject_cast<QStandardItemModel*>(format->model());
    QVERIFY(model);
    const int ogg = format->findData(QStringLiteral("ogg"));
    const int mp3 = format->findData(QStringLiteral("mp3"));
    QVERIFY(ogg >= 0 && mp3 >= 0);
    QVERIFY(!model->item(ogg)->isEnabled());
    QVERIFY(model->item(ogg)->toolTip().contains(QStringLiteral("libvorbis")));
    QVERIFY(model->item(mp3)->isEnabled());
    // Chosen anyway (a remembered setting): the reason shows and nothing can be queued.
    ExtractAudioOptions vorbis;
    vorbis.format = QStringLiteral("ogg");
    extract->setOptions(vorbis);
    QTRY_VERIFY(extract->commandPreview()->problem().contains(QStringLiteral("libvorbis")));
    QVERIFY(!extract->primaryButton()->isEnabled());
}

void TestUi::largeFolderStaysResponsive()
{
    // Many small files, as in a folder of phone clips. RECAST_MANY_FILES sets
    // another count, for measuring.
    const int count = qEnvironmentVariableIsSet("RECAST_MANY_FILES") ? qEnvironmentVariableIntValue("RECAST_MANY_FILES")
                                                                     : 300;
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    const QString clip = m_dir.filePath(QStringLiteral("tiny.mkv"));
    QVERIFY(runFfmpeg(m_services->context().toolchain->ffmpeg(),
                      {"-f", "lavfi", "-i", "testsrc2=s=64x48:r=10:d=0.3", "-f", "lavfi", "-i", "sine=d=0.3",
                       "-c:v", "libx264", "-preset", "ultrafast", "-c:a", "aac", clip}));
    for (int i = 0; i < count; ++i) {
        const QString name = folder.filePath(QStringLiteral("clip %1.mkv").arg(i, 4, 10, QLatin1Char('0')));
        QVERIFY(QFile::link(clip, name));
    }

    auto measure = [&](ToolPage* page, FileListWidget* list, const QString& readyText) {
        list->clearFiles();
        QElapsedTimer clock;
        qint64 lastTick = 0;
        qint64 longestGap = 0;
        QTimer ticker;
        ticker.setInterval(5);
        connect(&ticker, &QTimer::timeout, &ticker, [&] {
            const qint64 now = clock.elapsed();
            longestGap = qMax(longestGap, now - lastTick);
            lastTick = now;
        });
        clock.start();
        ticker.start();
        page->addFiles({folder.path()});
        const qint64 added = clock.elapsed();
        const bool done = QTest::qWaitFor([&] {
            return page->primaryButton()->isEnabled() && page->primaryButton()->text() == readyText;
        }, 600000);
        ticker.stop();
        qInfo().noquote() << page->title() << count << "files: addFiles" << added << "ms, all read and planned after"
                          << clock.elapsed() << "ms, longest stall" << longestGap << "ms";
        QVERIFY2(done, qPrintable(page->primaryButton()->text()));
        QCOMPARE(list->fileCount(), count);
        for (int row = 0; row < count; ++row)
            QVERIFY(list->topLevelItem(row)->text(FileListWidget::StatusColumn).startsWith(QLatin1String("clip ")));
        // Generous: the window used to freeze for seconds at a time.
        QVERIFY2(longestGap < 1000, qPrintable(QString::number(longestGap)));
        list->clearFiles();
    };

    auto* convert = showPage<ConvertPage>();
    QVERIFY(convert);
    convert->setSettings(ConvertSettings());
    convert->setOutputFolder(m_outDir);
    measure(convert, convert->fileList(), QStringLiteral("Convert %1 files").arg(count));

    auto* extract = showPage<ExtractAudioPage>();
    QVERIFY(extract);
    extract->setOutputFolder(m_outDir);
    measure(extract, extract->fileList(), QStringLiteral("Extract from %1 files").arg(count));
}

QList<QWidget*> TestUi::tabStops()
{
    m_window->activateWindow();
    if (!QTest::qWaitForWindowActive(m_window))
        return {};
    ToolPage* page = m_window->page(m_window->currentPage());
    auto* sidebar = m_window->findChild<QListWidget*>(QStringLiteral("sidebar"));
    sidebar->setFocus(Qt::TabFocusReason);
    QList<QWidget*> stops;
    for (int i = 0; i < 100; ++i) {
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
        QWidget* widget = QApplication::focusWidget();
        if (!widget || !page->isAncestorOf(widget))
            break;
        stops << widget;
    }
    return stops;
}

static QString describeStops(const QList<QWidget*>& stops)
{
    QStringList names;
    for (QWidget* widget : stops)
        names << (widget->objectName().isEmpty() ? QString::fromLatin1(widget->metaObject()->className())
                                                 : widget->objectName());
    return names.join(QStringLiteral(" > "));
}

void TestUi::loadEveryPage()
{
    auto* convert = showPage<ConvertPage>();
    if (convert->fileList()->fileCount() == 0)
        convert->addFiles({m_main, m_second});
    QTRY_VERIFY_WITH_TIMEOUT(convert->primaryButton()->isEnabled(), kProbeTimeoutMs);
    auto* extract = showPage<ExtractAudioPage>();
    if (extract->fileList()->fileCount() == 0)
        extract->addFiles({m_main, m_second});
    QTRY_VERIFY_WITH_TIMEOUT(extract->primaryButton()->isEnabled(), kProbeTimeoutMs);
    auto* merge = showPage<MergePage>();
    merge->fileList()->clearFiles();
    merge->addFiles({m_main, m_second});
    QTRY_VERIFY_WITH_TIMEOUT(merge->primaryButton()->isEnabled(), kProbeTimeoutMs);
    for (ToolPage* page : std::initializer_list<ToolPage*>{showPage<TrimPage>(), showPage<GifPage>()}) {
        page->addFiles({m_main});
        QTRY_VERIFY_WITH_TIMEOUT(page->primaryButton()->isEnabled(), kProbeTimeoutMs);
    }
    auto* subtitle = showPage<SubtitlePage>();
    subtitle->addFiles({m_main});
    SubtitleOptions options;
    options.subtitleFile = m_srt;
    subtitle->setOptions(options);
    QTRY_VERIFY_WITH_TIMEOUT(subtitle->primaryButton()->isEnabled(), kProbeTimeoutMs);
}

void TestUi::tabGoesTopToBottom()
{
    loadEveryPage();
    for (int i = 0; i < m_window->pageCount(); ++i) {
        m_window->setCurrentPage(i);
        QCoreApplication::processEvents();
        ToolPage* page = m_window->page(i);
        const QList<QWidget*> stops = tabStops();
        const QString chain = page->title() + QStringLiteral(": ") + describeStops(stops);
        QVERIFY2(stops.size() > 4, qPrintable(chain));

        // The page's inputs, then the command, then the output row and the primary button last.
        QWidget* output = page->findChild<OutputPicker*>();
        if (!output)
            output = page->findChild<OutputFolderPicker*>();
        QVERIFY(output);
        const auto group = [page, output](QWidget* widget) {
            if (page->commandPreview()->isAncestorOf(widget))
                return 1;
            if (output->isAncestorOf(widget))
                return 2;
            if (widget == page->primaryButton())
                return 3;
            return 0;
        };
        QCOMPARE(group(stops.first()), 0);
        QVERIFY2(stops.last() == page->primaryButton(), qPrintable(chain));
        for (int s = 1; s < stops.size(); ++s)
            QVERIFY2(group(stops.at(s - 1)) <= group(stops.at(s)), qPrintable(chain));
        QVERIFY2(std::none_of(stops.begin(), stops.end(), [](QWidget* w) { return qobject_cast<QScrollArea*>(w); }),
                 qPrintable(chain));

        // A list's buttons sit above it.
        if (auto* add = page->findChild<QWidget*>(QStringLiteral("addFilesButton"))) {
            auto* list = page->findChild<FileListWidget*>();
            QVERIFY2(stops.indexOf(add) >= 0 && stops.indexOf(add) < stops.indexOf(list), qPrintable(chain));
        }
    }
}

void TestUi::convertSettingsTabOrder()
{
    loadEveryPage();
    auto* page = showPage<ConvertPage>();
    page->setSettings(ConvertSettings());
    auto* tabs = page->findChild<QTabWidget*>(QStringLiteral("settingsTabs"));
    auto* scroll = page->findChild<QScrollArea*>();
    QVERIFY(tabs && scroll);
    // The stops inside the settings panel, after the preset and format rows.
    const auto panelStops = [this, scroll] {
        QStringList names;
        for (QWidget* widget : tabStops()) {
            if (scroll->isAncestorOf(widget))
                names << widget->objectName();
        }
        const QString top = QStringLiteral("presetCombo presetMenuButton containerCombo qt_tabwidget_tabbar ");
        const QString all = names.join(QLatin1Char(' '));
        return all.startsWith(top) ? all.mid(top.size()) : all;
    };

    tabs->setCurrentIndex(0);
    QCOMPARE(panelStops(), QStringLiteral("videoEncoderCombo qualityModeRadio qualitySlider encoderOptionCombo "
                                          "resolutionCombo frameRateCombo bitDepthCombo"));
    page->findChild<QRadioButton*>(QStringLiteral("bitrateModeRadio"))->setChecked(true);
    // Tab enters a group of radio buttons once; which one Qt picks does not matter here.
    const QString bitrateStops = panelStops();
    QVERIFY2(QRegularExpression(QStringLiteral("^videoEncoderCombo (quality|bitrate)ModeRadio bitrateSpin bitrateSourceCheck "
                                               "encoderOptionCombo resolutionCombo frameRateCombo bitDepthCombo$"))
                 .match(bitrateStops).hasMatch(),
             qPrintable(bitrateStops));
    page->findChild<QRadioButton*>(QStringLiteral("qualityModeRadio"))->setChecked(true);
    tabs->setCurrentIndex(1);
    QCOMPARE(panelStops(), QStringLiteral("audioEncoderCombo audioBitrateCombo channelsCombo sampleRateCombo "
                                          "audioTracksCombo"));
    tabs->setCurrentIndex(3);
    QCOMPARE(panelStops(), QStringLiteral("trimStartCheck trimEndCheck stripMetadataCheck extraArgsEdit"));
    tabs->setCurrentIndex(0);

    // Focus that enters the panel from outside it lands on a control in view.
    const QSize oldSize = m_window->size();
    m_window->resize(m_window->minimumSizeHint());
    QCoreApplication::processEvents();
    m_window->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(m_window));
    QScrollBar* bar = scroll->verticalScrollBar();
    QVERIFY2(bar->maximum() > 0, "the panel must scroll at the smallest window size");
    auto* copy = page->findChild<QWidget*>(QStringLiteral("copyCommandButton"));
    QVERIFY(copy);
    bar->setValue(0);
    copy->setFocus(Qt::OtherFocusReason);
    QTest::keyClick(copy, Qt::Key_Backtab);
    QWidget* focused = QApplication::focusWidget();
    QVERIFY(focused && scroll->isAncestorOf(focused));
    QVERIFY2(!focused->visibleRegion().isEmpty(), qPrintable(focused->objectName()));

    // And forward, from above the panel, after it was scrolled to the bottom.
    bar->setValue(bar->maximum());
    auto* preset = page->findChild<QWidget*>(QStringLiteral("presetCombo"));
    QVERIFY(preset && scroll->isAncestorOf(preset));
    QWidget* before = preset->previousInFocusChain();
    while (before && !(before->focusPolicy() & Qt::TabFocus))
        before = before->previousInFocusChain();
    QVERIFY(before);
    before->setFocus(Qt::OtherFocusReason);
    QTest::keyClick(before, Qt::Key_Tab);
    QCOMPARE(QApplication::focusWidget(), preset);
    QVERIFY(!preset->visibleRegion().isEmpty());
    m_window->resize(oldSize);
}

void TestUi::checkMnemonics(ToolPage* page, const QString& state)
{
    QCoreApplication::processEvents();
    QMap<QChar, QStringList> owners;
    const auto add = [&owners](const QString& text) {
        const QKeySequence key = QKeySequence::mnemonic(text);
        if (!key.isEmpty())
            owners[QChar(int(key[0].key())).toLower()] << text;
    };
    const QList<QAction*> menus = m_window->menuBar()->actions();
    for (QAction* menu : menus)
        add(menu->text());
    const QList<QWidget*> widgets = page->findChildren<QWidget*>();
    for (QWidget* widget : widgets) {
        if (!widget->isVisibleTo(m_window))
            continue;
        if (auto* label = qobject_cast<QLabel*>(widget)) {
            if (label->buddy())
                add(label->text());
        } else if (auto* button = qobject_cast<QAbstractButton*>(widget)) {
            add(button->text());
        } else if (auto* box = qobject_cast<QGroupBox*>(widget)) {
            add(box->title());
        } else if (auto* bar = qobject_cast<QTabBar*>(widget)) {
            for (int i = 0; i < bar->count(); ++i)
                add(bar->tabText(i));
        }
    }
    for (auto it = owners.cbegin(); it != owners.cend(); ++it) {
        QVERIFY2(it.value().size() == 1, qPrintable(page->title() + QStringLiteral(" (") + state
                                                    + QStringLiteral("): ") + it.value().join(QStringLiteral(", "))));
    }
}

void TestUi::mnemonicsDoNotClash()
{
    loadEveryPage();
    for (int i = 0; i < m_window->pageCount(); ++i) {
        m_window->setCurrentPage(i);
        ToolPage* page = m_window->page(i);
        checkMnemonics(page, QStringLiteral("as loaded"));
        if (auto* tabs = page->findChild<QTabWidget*>(QStringLiteral("settingsTabs"))) {
            for (int t = 0; t < tabs->count(); ++t) {
                tabs->setCurrentIndex(t);
                checkMnemonics(page, tabs->tabText(t));
            }
            tabs->setCurrentIndex(0);
        }
    }

    auto* subtitle = showPage<SubtitlePage>();
    const SubtitleOptions original = subtitle->options();
    for (const auto action : {SubtitleOptions::Action::BurnIn, SubtitleOptions::Action::AddTrack,
                              SubtitleOptions::Action::Extract}) {
        for (const bool fromFile : {true, false}) {
            SubtitleOptions options = original;
            options.action = action;
            options.fromFile = fromFile;
            options.charset = QStringLiteral("CP1251");   // shows the encoding row too
            subtitle->setOptions(options);
            checkMnemonics(subtitle, QStringLiteral("action %1, from file %2").arg(int(action)).arg(fromFile));
        }
    }
    subtitle->setOptions(original);
}

void TestUi::extractAudioShowsBitrateOnlyWhenItApplies()
{
    auto* page = showPage<ExtractAudioPage>();
    auto* format = page->findChild<QComboBox*>(QStringLiteral("formatCombo"));
    auto* bitrate = page->findChild<QComboBox*>(QStringLiteral("bitrateCombo"));
    QVERIFY(format && bitrate);
    const QString original = format->currentData().toString();
    for (const QString& id : {QStringLiteral("copy"), QStringLiteral("flac"), QStringLiteral("wav")}) {
        choose(format, id);
        QVERIFY2(!bitrate->isVisible(), qPrintable(id));   // not an empty box
    }
    for (const QString& id : {QStringLiteral("mp3"), QStringLiteral("opus")}) {
        choose(format, id);
        QVERIFY2(bitrate->isVisible() && bitrate->isEnabled() && bitrate->count() > 0, qPrintable(id));
        QVERIFY(bitrate->currentText().contains(QStringLiteral("kb/s")));
    }
    choose(format, original);
}

void TestUi::screenshots()
{
    if (m_shotDir.isEmpty())
        QSKIP("Set RECAST_SCREENSHOT_DIR to save pictures of every page");

    auto waitForPreviews = [](QWidget* page) {
        const QList<FramePreview*> previews = page->findChildren<FramePreview*>();
        for (FramePreview* preview : previews) {
            if (preview->isVisibleTo(page))
                QVERIFY(QTest::qWaitFor([preview] { return preview->hasFrame() && !preview->isLoading(); }, 15000));
        }
    };

    // Convert: a few files waiting, and one long job running in the queue.
    auto* convert = showPage<ConvertPage>();
    convert->setSettings(ConvertSettings());
    convert->setOutputFolder(QString());
    {
        Job slow;
        slow.tool = QStringLiteral("Convert");
        slow.title = QStringLiteral("long recording.mp4");
        slow.inputs = {QStringLiteral("long recording.mkv")};
        slow.outputPath = out(QStringLiteral("long recording.mp4"));
        slow.args = {"-f", "lavfi", "-i", "testsrc2=s=1920x1080:r=30:d=40",
                     "-c:v", "libx264", "-preset", "veryslow"};
        slow.duration = 40;
        const int id = queue()->add(slow);
        QVERIFY(QTest::qWaitFor([this, id] {
            const Job* job = queue()->job(id);
            return job && (job->progress > 0.12 || !job->isActive());
        }, 60000));
    }
    convert->addFiles({m_main, m_second, m_small});
    QTRY_VERIFY_WITH_TIMEOUT(convert->primaryButton()->isEnabled(), kProbeTimeoutMs);
    convert->fileList()->setCurrentItem(convert->fileList()->topLevelItem(0));
    saveShot(QStringLiteral("1-convert.png"));

    auto* trim = showPage<TrimPage>();
    trim->addFiles({m_main});
    QTRY_VERIFY_WITH_TIMEOUT(trim->primaryButton()->isEnabled(), kProbeTimeoutMs);
    TrimOptions trimOptions;
    trimOptions.start = 0.8;
    trimOptions.end = 3.1;
    trim->setOptions(trimOptions);
    waitForPreviews(trim);
    saveShot(QStringLiteral("2-trim.png"));

    auto* gif = showPage<GifPage>();
    gif->addFiles({m_main});
    QTRY_VERIFY_WITH_TIMEOUT(gif->primaryButton()->isEnabled(), kProbeTimeoutMs);
    waitForPreviews(gif);
    saveShot(QStringLiteral("3-gif.png"));

    auto* extract = showPage<ExtractAudioPage>();
    extract->addFiles({m_main, m_second, m_small});
    QTRY_VERIFY_WITH_TIMEOUT(extract->primaryButton()->isEnabled(), kProbeTimeoutMs);
    saveShot(QStringLiteral("4-extract-audio.png"));

    auto* merge = showPage<MergePage>();
    merge->fileList()->clearFiles();
    merge->addFiles({m_main, m_small, m_second});
    QTRY_COMPARE_WITH_TIMEOUT(merge->fileList()->readyMedia().size(), 3, kProbeTimeoutMs);
    QTRY_VERIFY(merge->primaryButton()->isEnabled());
    saveShot(QStringLiteral("5-merge.png"));

    auto* subtitle = showPage<SubtitlePage>();
    subtitle->addFiles({m_main});
    SubtitleOptions subtitleOptions;
    subtitleOptions.action = SubtitleOptions::Action::BurnIn;
    subtitleOptions.fromFile = true;
    subtitleOptions.subtitleFile = m_srt;
    subtitle->setOptions(subtitleOptions);
    if (m_services->context().toolchain->hasFilter(QStringLiteral("subtitles")))
        QTRY_VERIFY_WITH_TIMEOUT(subtitle->primaryButton()->isEnabled(), kProbeTimeoutMs);
    else   // no libass: the page shows why instead
        QTRY_VERIFY_WITH_TIMEOUT(subtitle->commandPreview()->hasProblem(), kProbeTimeoutMs);
    waitForPreviews(subtitle);
    saveShot(QStringLiteral("6-subtitles.png"));

    // The same window in a dark theme: nothing may rely on light colours.
    const QPalette lightPalette = QApplication::palette();
    const QString lightIcons = QIcon::themeName();
    QApplication::setPalette(darkPalette());
    QIcon::setThemeName(QStringLiteral("breeze-dark"));
    QTest::qWait(300);
    showPage<ConvertPage>();
    saveShot(QStringLiteral("7-convert-dark.png"));
    showPage<TrimPage>();
    saveShot(QStringLiteral("8-trim-dark.png"));
    showPage<SubtitlePage>();
    saveShot(QStringLiteral("9-subtitles-dark.png"));
    QApplication::setPalette(lightPalette);
    QIcon::setThemeName(lightIcons);

    // A smaller window must stay usable.
    m_window->resize(1000, 680);
    QTest::qWait(200);
    showPage<ConvertPage>();
    saveShot(QStringLiteral("10-convert-small.png"));
    showPage<SubtitlePage>();
    saveShot(QStringLiteral("11-subtitles-small.png"));
    m_window->resize(1260, 880);

    queue()->cancelAll();
    QTRY_VERIFY_WITH_TIMEOUT(!queue()->hasActiveJobs(), 20000);
}

QTEST_MAIN(TestUi)
#include "tst_ui.moc"
