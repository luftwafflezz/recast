// Tests of the individual widgets, the queue panel and the dialogs: each is
// driven directly (mouse, keyboard, values) and checked through its public
// interface and signals. Runs headless with QT_QPA_PLATFORM=offscreen.
//
// Set RECAST_SCREENSHOT_DIR to a folder to also save pictures of the queue
// panel in its different states and of the two dialogs.

#include "core/appsettings.h"
#include "core/commands.h"
#include "core/jobqueue.h"
#include "core/prober.h"
#include "core/toolchain.h"
#include "ui/appcontext.h"
#include "ui/joblogdialog.h"
#include "ui/jobspanel.h"
#include "ui/pages/convertpage.h"
#include "ui/pages/extractaudiopage.h"
#include "ui/pages/gifpage.h"
#include "ui/pages/mergepage.h"
#include "ui/pages/subtitlepage.h"
#include "ui/pages/trimpage.h"
#include "ui/preferencesdialog.h"
#include "ui/uiutil.h"
#include "ui/widgets/cliprangewidget.h"
#include "ui/widgets/commandpreview.h"
#include "ui/widgets/filelistwidget.h"
#include "ui/widgets/framepreview.h"
#include "ui/widgets/outputpicker.h"
#include "ui/widgets/rangeslider.h"
#include "ui/widgets/sourcepicker.h"

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QProcess>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalSpy>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTableView>
#include <QTextBlock>
#include <QTextLayout>
#include <QTemporaryDir>
#include <QTimeEdit>
#include <QTimer>
#include <QToolButton>
#include <QtTest>

#include <algorithm>
#include <cmath>

// Drag events take the position as QPointF from Qt 6.12; older Qt has only
// QPoint (deprecated from 6.16).
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
using DragPos = QPointF;
#else
using DragPos = QPoint;
#endif

namespace {

constexpr int kProbeTimeoutMs = 30000;
constexpr int kJobTimeoutMs = 120000;

// The slider is tested at a width where one unit of a 0..100 range is 4 px:
// the groove starts 6 px in (half a handle) and is 400 px long.
constexpr int kSliderWidth = 412;
double sliderX(double value) { return 6.0 + 4.0 * value; }

void sendMouse(QWidget* widget, QEvent::Type type, double x, Qt::MouseButton button, Qt::MouseButtons buttons)
{
    const QPointF position(x, widget->height() / 2.0);
    QMouseEvent event(type, position, widget->mapToGlobal(position), button, buttons, Qt::NoModifier);
    QApplication::sendEvent(widget, &event);
}

// Texts that share an Alt+letter, as "o: &Open file, Open f&older"; empty when there is no clash.
QStringList mnemonicClashes(const QStringList& texts)
{
    QMap<QChar, QStringList> owners;
    for (const QString& text : texts) {
        const QKeySequence key = QKeySequence::mnemonic(text);
        if (!key.isEmpty())
            owners[QChar(int(key[0].key())).toLower()] << text;
    }
    QStringList clashes;
    for (auto it = owners.cbegin(); it != owners.cend(); ++it) {
        if (it.value().size() > 1)
            clashes << it.key() + QStringLiteral(": ") + it.value().join(QStringLiteral(", "));
    }
    return clashes;
}

// The mnemonic texts of a dialog's visible labels (with a buddy) and buttons.
QStringList mnemonicTexts(QWidget* dialog)
{
    QStringList texts;
    const QList<QWidget*> widgets = dialog->findChildren<QWidget*>();
    for (QWidget* widget : widgets) {
        if (!widget->isVisibleTo(dialog))
            continue;
        if (auto* label = qobject_cast<QLabel*>(widget); label && label->buddy())
            texts << label->text();
        else if (auto* button = qobject_cast<QAbstractButton*>(widget))
            texts << button->text();
    }
    return texts;
}

void drag(QWidget* widget, double fromX, double toX)
{
    sendMouse(widget, QEvent::MouseButtonPress, fromX, Qt::LeftButton, Qt::LeftButton);
    sendMouse(widget, QEvent::MouseMove, (fromX + toX) / 2.0, Qt::NoButton, Qt::LeftButton);
    sendMouse(widget, QEvent::MouseMove, toX, Qt::NoButton, Qt::LeftButton);
    sendMouse(widget, QEvent::MouseButtonRelease, toX, Qt::LeftButton, Qt::NoButton);
}

} // namespace

class TestWidgets : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();

    void fileListAddsAndReadsFiles();
    void fileListDuplicates();
    void fileListRemoveAndMove();
    void fileListStatusAndToolbar();
    void sourcePickerReportsEachStep();
    void failedProbesRecoverWhenToolchainAppears();
    void outputPickerNeverProposesATakenName();
    void outputPickerTakesAFolder();
    void outputFolderPickerRemembersItsChoice();
    void droppedFilesAreTaken();

    void rangeSliderClampsAndSignalsOnce();
    void rangeSliderMouse();
    void rangeSliderKeyboard();
    void framePreviewShowsFramesAndFailures();
    void clipRangeKeepsEverythingInStep();

    void jobsPanelFollowsTheQueue();
    void jobLogDialogFollowsItsJob();
    void preferencesDialogReadsAndWrites();
    void preferencesDialogFitsItsContents();
    void dialogMnemonicsDoNotClash();
    void queueButtonsAreTellable();
    void commandBoxesShowWholeLines();
    void hintTextIsReadable();
    void toolIconsWithoutAThemeAreTheirOwn();
    void screenshots();

private:
    AppContext ctx() const { return m_services->context(); }
    bool ffmpeg(const QStringList& args) const;
    MediaInfo probe(const QString& path) const;
    Job quickJob(const QString& name) const;   // finishes in well under a second
    Job slowJob(const QString& name) const;    // keeps running until cancelled
    Job failingJob(const QString& name) const;
    QString file(const QString& name) const { return m_dir.filePath(name); }

    QTemporaryDir m_dir;
    QString m_video;
    QString m_video2;
    QString m_audio;
    QString m_text;
    QString m_folder;
    AppServices* m_services = nullptr;
};

bool TestWidgets::ffmpeg(const QStringList& args) const
{
    QProcess process;
    process.start(ctx().toolchain->ffmpeg(), QStringList{"-hide_banner", "-loglevel", "error", "-y"} + args);
    if (!process.waitForFinished(120000)) {
        process.kill();
        process.waitForFinished(2000);
        return false;
    }
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
}

MediaInfo TestWidgets::probe(const QString& path) const
{
    return Prober::probeBlocking(ctx().toolchain->ffprobe(), path);
}

Job TestWidgets::quickJob(const QString& name) const
{
    Job job;
    job.tool = QStringLiteral("Convert");
    job.title = name;
    job.inputs = {m_video};
    job.outputPath = file(name);
    job.args = {"-i", m_video, "-c:v", "libx264", "-preset", "ultrafast", "-an"};
    job.duration = 2;
    return job;
}

Job TestWidgets::slowJob(const QString& name) const
{
    Job job;
    job.tool = QStringLiteral("Convert");
    job.title = name;
    job.inputs = {QStringLiteral("long recording.mkv")};
    job.outputPath = file(name);
    job.args = {"-f", "lavfi", "-i", "testsrc2=s=1920x1080:r=30:d=30", "-c:v", "libx264", "-preset", "veryslow"};
    job.duration = 30;
    return job;
}

Job TestWidgets::failingJob(const QString& name) const
{
    Job job = quickJob(name);
    job.inputs = {file(QStringLiteral("no such file.mkv"))};
    job.args = {"-i", job.inputs.first(), "-c:v", "libx264"};
    return job;
}

void TestWidgets::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("RecastTest"));
    QCoreApplication::setApplicationName(QStringLiteral("recast-widget-test"));
    QSettings().clear();
    if (QIcon::themeName().isEmpty() || QIcon::themeName() == QLatin1String("hicolor"))
        QIcon::setThemeName(QStringLiteral("breeze"));

    m_services = new AppServices(this);
    m_services->start();
    if (!ctx().toolchain->available())
        QSKIP("ffmpeg was not found; the widget tests need it");

    QVERIFY(m_dir.isValid());
    m_video = file(QStringLiteral("first clip.mkv"));
    m_video2 = file(QStringLiteral("second clip.mkv"));
    m_audio = file(QStringLiteral("song.flac"));
    m_text = file(QStringLiteral("notes.txt"));
    m_folder = file(QStringLiteral("album"));

    QVERIFY(ffmpeg({"-f", "lavfi", "-i", "testsrc2=s=320x240:r=30:d=2", "-f", "lavfi", "-i", "sine=f=440:d=2",
                    "-c:v", "libx264", "-preset", "ultrafast", "-pix_fmt", "yuv420p", "-c:a", "aac", m_video}));
    QVERIFY(ffmpeg({"-f", "lavfi", "-i", "smptebars=s=320x240:r=30:d=3", "-f", "lavfi", "-i", "sine=f=660:d=3",
                    "-c:v", "libx264", "-preset", "ultrafast", "-pix_fmt", "yuv420p", "-c:a", "aac", m_video2}));
    QVERIFY(ffmpeg({"-f", "lavfi", "-i", "sine=f=523:d=2", "-c:a", "flac", m_audio}));

    QFile text(m_text);
    QVERIFY(text.open(QIODevice::WriteOnly));
    text.write("not a media file\n");
    text.close();

    // A folder holding two media files and one file that is not media.
    QVERIFY(QDir().mkpath(m_folder));
    QVERIFY(QFile::copy(m_video, QDir(m_folder).filePath(QStringLiteral("b track.mkv"))));
    QVERIFY(QFile::copy(m_audio, QDir(m_folder).filePath(QStringLiteral("a track.flac"))));
    QVERIFY(QFile::copy(m_text, QDir(m_folder).filePath(QStringLiteral("cover notes.txt"))));
}

void TestWidgets::fileListAddsAndReadsFiles()
{
    FileListWidget list(ctx().prober);
    QSignalSpy changed(&list, &FileListWidget::filesChanged);
    QVERIFY(list.currentMedia().path.isEmpty());

    // A missing file is skipped; a file that is not media is listed and explained.
    list.addPaths({m_video, file(QStringLiteral("missing.mkv")), m_text});
    QCOMPARE(list.fileCount(), 2);
    QCOMPARE(changed.count(), 1);
    QVERIFY(list.isProbing());
    QVERIFY(!list.media(m_video).valid);   // not read yet
    QCOMPARE(list.topLevelItem(0)->text(FileListWidget::NameColumn), QStringLiteral("first clip.mkv"));

    QTRY_VERIFY_WITH_TIMEOUT(!list.isProbing(), kProbeTimeoutMs);
    QCOMPARE(list.readyMedia().size(), 1);
    QVERIFY(list.media(m_video).valid);
    QVERIFY(!list.media(m_text).valid);
    QCOMPARE(list.currentMedia().path, m_video);

    const QTreeWidgetItem* good = list.topLevelItem(0);
    QCOMPARE(good->text(FileListWidget::LengthColumn), QStringLiteral("00:02"));
    QVERIFY(good->text(FileListWidget::VideoColumn).contains(QStringLiteral("320×240")));
    QVERIFY(good->text(FileListWidget::AudioColumn).contains(QStringLiteral("AAC")));
    QVERIFY(!good->text(FileListWidget::SizeColumn).isEmpty());
    const QTreeWidgetItem* bad = list.topLevelItem(1);
    QVERIFY(!bad->text(FileListWidget::VideoColumn).isEmpty());   // the reason it cannot be used

    // With the unusable row current, the first usable one still answers currentMedia().
    list.setCurrentItem(list.topLevelItem(1));
    QCOMPARE(list.currentMedia().path, m_video);

    // A folder contributes the media files inside it, sorted, and nothing else.
    list.addPaths({m_folder});
    QCOMPARE(list.fileCount(), 4);
    QCOMPARE(list.topLevelItem(2)->text(FileListWidget::NameColumn), QStringLiteral("a track.flac"));
    QCOMPARE(list.topLevelItem(3)->text(FileListWidget::NameColumn), QStringLiteral("b track.mkv"));
    QTRY_VERIFY_WITH_TIMEOUT(!list.isProbing(), kProbeTimeoutMs);
    QCOMPARE(list.readyMedia().size(), 3);
}

void TestWidgets::fileListDuplicates()
{
    FileListWidget unique(ctx().prober);
    unique.addPaths({m_video, m_video});
    QCOMPARE(unique.fileCount(), 1);
    unique.addPaths({m_video});
    QCOMPARE(unique.fileCount(), 1);

    // Merge lists may repeat a clip; each row then counts.
    FileListWidget repeating(ctx().prober);
    repeating.setAllowDuplicates(true);
    repeating.addPaths({m_video, m_video2, m_video});
    QCOMPARE(repeating.fileCount(), 3);
    QTRY_VERIFY_WITH_TIMEOUT(!repeating.isProbing(), kProbeTimeoutMs);
    const QList<MediaInfo> ready = repeating.readyMedia();
    QCOMPARE(ready.size(), 3);
    QCOMPARE(ready.at(0).path, m_video);
    QCOMPARE(ready.at(1).path, m_video2);
    QCOMPARE(ready.at(2).path, m_video);
}

void TestWidgets::fileListRemoveAndMove()
{
    FileListWidget list(ctx().prober);
    const QStringList original{m_video, m_video2, m_audio, m_text};
    list.addPaths(original);
    QTRY_VERIFY_WITH_TIMEOUT(!list.isProbing(), kProbeTimeoutMs);
    QSignalSpy changed(&list, &FileListWidget::filesChanged);

    auto select = [&list](std::initializer_list<int> rows) {
        list.clearSelection();
        for (int row : rows)
            list.topLevelItem(row)->setSelected(true);
    };

    // A block of two rows moves as one and stays selected.
    select({1, 2});
    list.moveSelected(-1);
    QCOMPARE(list.paths(), (QStringList{m_video2, m_audio, m_video, m_text}));
    QCOMPARE(list.selectedItems().size(), 2);
    QCOMPARE(changed.count(), 1);
    list.moveSelected(-1);   // already at the top
    QCOMPARE(list.paths(), (QStringList{m_video2, m_audio, m_video, m_text}));
    QCOMPARE(changed.count(), 1);
    list.moveSelected(1);
    QCOMPARE(list.paths(), original);
    select({3});
    list.moveSelected(1);    // already at the bottom
    QCOMPARE(list.paths(), original);

    // The Delete key removes the selection, and removed files are forgotten.
    select({0});
    QTest::keyClick(&list, Qt::Key_Delete);
    QCOMPARE(list.paths(), (QStringList{m_video2, m_audio, m_text}));
    QVERIFY(!list.media(m_video).valid);

    list.removePaths({m_audio, file(QStringLiteral("never listed.mkv"))});
    QCOMPARE(list.paths(), (QStringList{m_video2, m_text}));

    list.clearFiles();
    QCOMPARE(list.fileCount(), 0);
    QVERIFY(!list.isProbing());
    QVERIFY(!list.currentMedia().valid);
}

void TestWidgets::fileListStatusAndToolbar()
{
    FileListWidget list(ctx().prober);
    QWidget* toolbar = list.createToolbar(FileListWidget::AddFilesButton | FileListWidget::AddFolderButton
                                              | FileListWidget::RemoveButton | FileListWidget::MoveUpButton
                                              | FileListWidget::MoveDownButton | FileListWidget::ClearButton,
                                          ctx().settings);
    QScopedPointer<QWidget> owner(toolbar);
    auto* removeButton = toolbar->findChild<QToolButton*>(QStringLiteral("removeButton"));
    auto* upButton = toolbar->findChild<QToolButton*>(QStringLiteral("moveUpButton"));
    auto* downButton = toolbar->findChild<QToolButton*>(QStringLiteral("moveDownButton"));
    auto* clearButton = toolbar->findChild<QToolButton*>(QStringLiteral("clearButton"));
    QVERIFY(toolbar->findChild<QToolButton*>(QStringLiteral("addFilesButton")));
    QVERIFY(toolbar->findChild<QToolButton*>(QStringLiteral("addFolderButton")));
    QVERIFY(removeButton && upButton && downButton && clearButton);

    // Nothing listed: nothing to remove, move or clear.
    QVERIFY(!removeButton->isEnabled());
    QVERIFY(!upButton->isEnabled());
    QVERIFY(!downButton->isEnabled());
    QVERIFY(!clearButton->isEnabled());

    list.addPaths({m_video, m_video2});
    list.clearSelection();
    QVERIFY(clearButton->isEnabled());
    QVERIFY(!removeButton->isEnabled());

    list.topLevelItem(0)->setSelected(true);
    QVERIFY(removeButton->isEnabled());
    QVERIFY(!upButton->isEnabled());      // the first row cannot go higher
    QVERIFY(downButton->isEnabled());
    downButton->click();
    QCOMPARE(list.paths(), (QStringList{m_video2, m_video}));
    QVERIFY(upButton->isEnabled());
    QVERIFY(!downButton->isEnabled());
    clearButton->click();
    QCOMPARE(list.fileCount(), 0);
    QVERIFY(!clearButton->isEnabled());

    // The status column appears once it has a title, and setting a status is quiet.
    QVERIFY(list.isColumnHidden(FileListWidget::StatusColumn));
    list.setStatusColumnTitle(QStringLiteral("Output"));
    QVERIFY(!list.isColumnHidden(FileListWidget::StatusColumn));
    list.addPaths({m_video});
    QSignalSpy changed(&list, &FileListWidget::filesChanged);
    list.setStatus(m_video, QStringLiteral("first clip.mp4"));
    QCOMPARE(list.topLevelItem(0)->text(FileListWidget::StatusColumn), QStringLiteral("first clip.mp4"));
    QVERIFY(list.topLevelItem(0)->icon(FileListWidget::StatusColumn).isNull());
    list.setStatus(m_video, QStringLiteral("Cannot be converted"), true);
    QVERIFY(!list.topLevelItem(0)->icon(FileListWidget::StatusColumn).isNull());
    QCOMPARE(list.topLevelItem(0)->toolTip(FileListWidget::StatusColumn), QStringLiteral("Cannot be converted"));
    QTest::qWait(50);
    // Only the probe result may have announced itself; statuses never do.
    QVERIFY(changed.count() <= 1);
}

void TestWidgets::sourcePickerReportsEachStep()
{
    SourcePicker picker(ctx());
    auto* summary = picker.findChild<QLabel*>(QStringLiteral("sourceSummary"));
    QVERIFY(summary);
    QSignalSpy spy(&picker, &SourcePicker::mediaChanged);

    // A good file: one signal for "loading", one for "ready".
    picker.setPath(m_video);
    QCOMPARE(spy.count(), 1);
    QVERIFY(picker.isLoading());
    QVERIFY(!picker.hasMedia());
    QTRY_VERIFY_WITH_TIMEOUT(picker.hasMedia(), kProbeTimeoutMs);
    QCOMPARE(spy.count(), 2);
    QVERIFY(!picker.isLoading());
    QCOMPARE(picker.path(), m_video);
    QVERIFY(summary->text().contains(QStringLiteral("H.264")));

    // A file that is not media ends loading without media, and says why.
    picker.setPath(m_text);
    QTRY_VERIFY_WITH_TIMEOUT(!picker.isLoading(), kProbeTimeoutMs);
    QVERIFY(!picker.hasMedia());
    QVERIFY(!summary->text().isEmpty());

    // Changing one's mind quickly: the answer for the first file must be ignored.
    picker.setPath(m_video2);
    picker.setPath(m_audio);
    QTRY_VERIFY_WITH_TIMEOUT(picker.hasMedia(), kProbeTimeoutMs);
    QCOMPARE(picker.media().path, m_audio);
    QTest::qWait(400);
    QCOMPARE(picker.media().path, m_audio);
    QVERIFY(!picker.media().hasVideo());

    spy.clear();
    picker.clear();
    QCOMPARE(spy.count(), 1);
    QVERIFY(picker.path().isEmpty());
    QVERIFY(!picker.hasMedia());
}

void TestWidgets::failedProbesRecoverWhenToolchainAppears()
{
    // ffmpeg is missing at first (a stale path in Preferences, say).
    Toolchain toolchain;
    toolchain.setCustomPaths(QStringLiteral("/nonexistent/ffmpeg"), QString());
    toolchain.detect();
    QVERIFY(!toolchain.available());
    Prober prober(&toolchain);
    AppContext context = ctx();
    context.toolchain = &toolchain;
    context.prober = &prober;

    FileListWidget list(&prober);
    FileListWidget repeating(&prober);
    repeating.setAllowDuplicates(true);
    SourcePicker picker(context);
    list.addPaths({m_video, m_text});
    repeating.addPaths({m_video});
    picker.setPath(m_video);
    QTRY_VERIFY_WITH_TIMEOUT(!list.isProbing() && !repeating.isProbing() && !picker.isLoading(), kProbeTimeoutMs);
    QVERIFY(list.readyMedia().isEmpty());
    QVERIFY(repeating.readyMedia().isEmpty());
    QVERIFY(!picker.hasMedia());

    // Once it is found, every file is read again without being added again.
    toolchain.setCustomPaths(QString(), QString());
    toolchain.detect();
    QVERIFY(toolchain.available());
    QTRY_COMPARE_WITH_TIMEOUT(list.readyMedia().size(), 1, kProbeTimeoutMs);
    QTRY_COMPARE_WITH_TIMEOUT(repeating.readyMedia().size(), 1, kProbeTimeoutMs);
    QTRY_VERIFY_WITH_TIMEOUT(picker.hasMedia(), kProbeTimeoutMs);
    QTRY_VERIFY_WITH_TIMEOUT(!list.isProbing(), kProbeTimeoutMs);
    QCOMPARE(list.fileCount(), 2);
    QCOMPARE(repeating.fileCount(), 1);
    QVERIFY(list.topLevelItem(0)->text(FileListWidget::VideoColumn).contains(QStringLiteral("320×240")));
    // A file that is not media is read again too, and still explained.
    QVERIFY(!list.media(m_text).valid);
    QVERIFY(!list.topLevelItem(1)->text(FileListWidget::VideoColumn).contains(QStringLiteral("not available")));

    // Later detection phases (hardware tests) do not read anything again.
    QSignalSpy changed(&list, &FileListWidget::filesChanged);
    emit toolchain.changed();
    QTest::qWait(50);
    QCOMPARE(changed.count(), 0);
}

void TestWidgets::outputPickerNeverProposesATakenName()
{
    OutputPicker picker(ctx());
    QSignalSpy spy(&picker, &OutputPicker::pathChanged);

    picker.suggest(file(QStringLiteral("fresh.mp4")));
    QCOMPARE(picker.path(), file(QStringLiteral("fresh.mp4")));
    QCOMPARE(spy.count(), 1);

    // A file that exists is stepped around...
    QVERIFY(QFile::copy(m_text, file(QStringLiteral("taken.mp4"))));
    picker.suggest(file(QStringLiteral("taken.mp4")));
    QCOMPARE(picker.path(), file(QStringLiteral("taken (1).mp4")));

    // ...and so is a name already promised to a job that has not run yet.
    JobQueue* queue = ctx().queue;
    queue->setPaused(true);
    const int id = queue->add(quickJob(QStringLiteral("queued.mp4")));
    picker.suggest(file(QStringLiteral("queued.mp4")));
    QCOMPARE(picker.path(), file(QStringLiteral("queued (1).mp4")));
    queue->remove(id);
    queue->setPaused(false);

    // Only the extension changes, and it is one change.
    picker.setPath(file(QStringLiteral("my.clip.mkv")));
    spy.clear();
    picker.setExtension(QStringLiteral("mp4"));
    QCOMPARE(picker.path(), file(QStringLiteral("my.clip.mp4")));
    QCOMPARE(spy.count(), 1);

    // A bare name lands in the folder used last.
    ctx().settings->setLastOutputFolder(m_dir.path());
    picker.setPath(QStringLiteral("bare name.mp4"));
    QCOMPARE(picker.path(), file(QStringLiteral("bare name.mp4")));

    // Typing counts as a change too.
    auto* edit = picker.findChild<QLineEdit*>(QStringLiteral("outputPathEdit"));
    QVERIFY(edit);
    spy.clear();
    edit->setText(file(QStringLiteral("typed.mp4")));
    QCOMPARE(spy.count(), 1);
    QCOMPARE(picker.path(), file(QStringLiteral("typed.mp4")));

    picker.clear();
    QVERIFY(picker.path().isEmpty());
    picker.setExtension(QStringLiteral("mp4"));   // nothing to rename: stays empty
    QVERIFY(picker.path().isEmpty());
}

void TestWidgets::outputPickerTakesAFolder()
{
    OutputPicker picker(ctx());
    const QString folder = file(QStringLiteral("Videos"));
    QVERIFY(QDir().mkpath(folder));
    picker.suggest(file(QStringLiteral("clip-trim.mkv")));

    // A folder means "save into it", under the proposed name.
    picker.setPath(folder);
    QCOMPARE(picker.path(), QDir(folder).filePath(QStringLiteral("clip-trim.mkv")));
    picker.setPath(folder + QLatin1Char('/'));
    QCOMPARE(picker.path(), QDir(folder).filePath(QStringLiteral("clip-trim.mkv")));
    const QString planned = file(QStringLiteral("not made yet"));
    picker.setPath(planned + QDir::separator());
    QCOMPARE(picker.path(), QDir(planned).filePath(QStringLiteral("clip-trim.mkv")));

    // A new extension follows the proposal without renaming the folder.
    picker.setPath(folder);
    picker.setExtension(QStringLiteral("mp4"));
    QCOMPARE(QDir::fromNativeSeparators(picker.findChild<QLineEdit*>(QStringLiteral("outputPathEdit"))->text()), folder);
    QCOMPARE(picker.path(), QDir(folder).filePath(QStringLiteral("clip-trim.mp4")));

    // With no proposed name there is nothing to save.
    picker.clear();
    picker.setPath(folder);
    QVERIFY(picker.path().isEmpty());
}

void TestWidgets::outputFolderPickerRemembersItsChoice()
{
    const QString key = QStringLiteral("test/folderPicker");
    {
        OutputFolderPicker picker(ctx(), key);
        QVERIFY(picker.folder().isEmpty());   // next to each source by default
        QSignalSpy spy(&picker, &OutputFolderPicker::folderChanged);
        picker.setFolder(m_folder);
        QCOMPARE(picker.folder(), m_folder);
        QCOMPARE(spy.count(), 1);
    }
    {
        OutputFolderPicker picker(ctx(), key);
        QCOMPARE(picker.folder(), m_folder);
        picker.setFolder(QString());
        QVERIFY(picker.folder().isEmpty());
    }
    {
        // "Same folder as the source" is remembered as well, although a folder is still on record.
        OutputFolderPicker picker(ctx(), key);
        QVERIFY(picker.folder().isEmpty());
        auto* combo = picker.findChild<QComboBox*>(QStringLiteral("outputFolderCombo"));
        QVERIFY(combo);
        QCOMPARE(combo->count(), 2);
        QVERIFY(combo->itemText(1).contains(QStringLiteral("album")));
    }
    {
        // A remembered folder that has vanished is not offered as if it existed.
        ctx().settings->setValue(key + QStringLiteral("/folder"), file(QStringLiteral("deleted folder")));
        ctx().settings->setValue(key + QStringLiteral("/mode"), 1);
        OutputFolderPicker picker(ctx(), key);
        QVERIFY(picker.folder().isEmpty());
    }
}

void TestWidgets::droppedFilesAreTaken()
{
    QMimeData files;
    files.setUrls({QUrl::fromLocalFile(m_video), QUrl::fromLocalFile(m_folder)});
    QMimeData words;
    words.setText(QStringLiteral("just some text"));

    // The list takes files and the contents of folders...
    FileListWidget list(ctx().prober);
    list.resize(500, 200);
    QDragEnterEvent enter(DragPos(20, 20), Qt::CopyAction, &files, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(list.viewport(), &enter);
    QVERIFY(enter.isAccepted());
    QDragMoveEvent move(DragPos(30, 30), Qt::CopyAction, &files, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(list.viewport(), &move);
    QVERIFY(move.isAccepted());
    QDropEvent drop(QPointF(30, 30), Qt::CopyAction, &files, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(list.viewport(), &drop);
    QVERIFY(drop.isAccepted());
    QCOMPARE(list.paths().size(), 3);   // the clip, and the two media files in the folder
    QCOMPARE(list.paths().first(), m_video);

    // ...and turns away anything that is not a file.
    QDragEnterEvent refused(DragPos(20, 20), Qt::CopyAction, &words, Qt::LeftButton, Qt::NoModifier);
    refused.ignore();
    QApplication::sendEvent(list.viewport(), &refused);
    QVERIFY(!refused.isAccepted());
    QDropEvent ignored(QPointF(30, 30), Qt::CopyAction, &words, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(list.viewport(), &ignored);
    QCOMPARE(list.paths().size(), 3);

    // The one-file picker takes the first file dropped on it.
    SourcePicker picker(ctx());
    QDragEnterEvent pickerEnter(DragPos(5, 5), Qt::CopyAction, &files, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&picker, &pickerEnter);
    QVERIFY(pickerEnter.isAccepted());
    QDropEvent pickerDrop(QPointF(5, 5), Qt::CopyAction, &files, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&picker, &pickerDrop);
    QCOMPARE(picker.path(), m_video);
    QTRY_VERIFY_WITH_TIMEOUT(picker.hasMedia(), kProbeTimeoutMs);
}

void TestWidgets::rangeSliderClampsAndSignalsOnce()
{
    RangeSlider slider;
    slider.setMaximum(100);
    QSignalSpy spy(&slider, &RangeSlider::rangeChanged);

    slider.setRange(20, 60);
    QCOMPARE(slider.lower(), 20.0);
    QCOMPARE(slider.upper(), 60.0);
    QCOMPARE(spy.count(), 1);
    slider.setRange(20, 60);   // nothing changed, nothing said
    QCOMPARE(spy.count(), 1);

    slider.setRange(-5, 500);
    QCOMPARE(slider.lower(), 0.0);
    QCOMPARE(slider.upper(), 100.0);
    slider.setRange(70, 30);   // given backwards
    QCOMPARE(slider.lower(), 30.0);
    QCOMPARE(slider.upper(), 70.0);

    slider.setMinimumSpan(10);
    slider.setRange(50, 52);
    QCOMPARE(slider.lower(), 50.0);
    QCOMPARE(slider.upper(), 60.0);
    slider.setRange(98, 99);   // no room for the span at the end: the lower handle gives way
    QCOMPARE(slider.lower(), 90.0);
    QCOMPARE(slider.upper(), 100.0);

    // A shorter file pulls the selection in with it.
    slider.setRange(40, 90);
    spy.clear();
    slider.setMaximum(50);
    QCOMPARE(slider.lower(), 40.0);
    QCOMPARE(slider.upper(), 50.0);
    QCOMPARE(spy.count(), 1);
    slider.setMaximum(5);      // shorter than the minimum span: the whole file
    QCOMPARE(slider.lower(), 0.0);
    QCOMPARE(slider.upper(), 5.0);

    // No length at all: an inert slider that ignores input.
    slider.setMaximum(0);
    spy.clear();
    slider.resize(kSliderWidth, slider.sizeHint().height());
    drag(&slider, sliderX(0), sliderX(50));
    QTest::keyClick(&slider, Qt::Key_Right);
    QCOMPARE(spy.count(), 0);
    QCOMPARE(slider.upper(), 0.0);
}

void TestWidgets::rangeSliderMouse()
{
    RangeSlider slider;
    slider.resize(kSliderWidth, slider.sizeHint().height());
    slider.setMaximum(100);
    slider.setRange(20, 60);
    QSignalSpy spy(&slider, &RangeSlider::rangeChanged);

    // Each handle follows the pointer.
    drag(&slider, sliderX(20), sliderX(30));
    QVERIFY2(qAbs(slider.lower() - 30.0) < 0.5, qPrintable(QString::number(slider.lower())));
    QCOMPARE(slider.upper(), 60.0);
    QVERIFY(spy.count() >= 1);
    drag(&slider, sliderX(60), sliderX(80));
    QVERIFY2(qAbs(slider.upper() - 80.0) < 0.5, qPrintable(QString::number(slider.upper())));
    QVERIFY(qAbs(slider.lower() - 30.0) < 0.5);

    // A handle cannot be dragged through the other one.
    slider.setMinimumSpan(10);
    drag(&slider, sliderX(slider.lower()), sliderX(95));
    QVERIFY2(qAbs(slider.lower() - 70.0) < 0.5, qPrintable(QString::number(slider.lower())));
    QVERIFY(qAbs(slider.upper() - 80.0) < 0.5);
    slider.setMinimumSpan(0);

    // A click on the groove brings the nearer handle.
    slider.setRange(20, 60);
    sendMouse(&slider, QEvent::MouseButtonPress, sliderX(90), Qt::LeftButton, Qt::LeftButton);
    sendMouse(&slider, QEvent::MouseButtonRelease, sliderX(90), Qt::LeftButton, Qt::NoButton);
    QCOMPARE(slider.lower(), 20.0);
    QVERIFY(qAbs(slider.upper() - 90.0) < 0.5);
    sendMouse(&slider, QEvent::MouseButtonPress, sliderX(5), Qt::LeftButton, Qt::LeftButton);
    sendMouse(&slider, QEvent::MouseButtonRelease, sliderX(5), Qt::LeftButton, Qt::NoButton);
    QVERIFY(qAbs(slider.lower() - 5.0) < 0.5);

    // Both handles on one spot: the direction of the drag decides which one moves.
    slider.setRange(50, 50);
    drag(&slider, sliderX(50), sliderX(70));
    QCOMPARE(slider.lower(), 50.0);
    QVERIFY(qAbs(slider.upper() - 70.0) < 0.5);
    slider.setRange(50, 50);
    drag(&slider, sliderX(50), sliderX(30));
    QVERIFY(qAbs(slider.lower() - 30.0) < 0.5);
    QCOMPARE(slider.upper(), 50.0);

    // The wheel is ignored: an accidental scroll must not change a cut.
    slider.setRange(20, 60);
    spy.clear();
    QWheelEvent wheel(QPointF(sliderX(40), 15), slider.mapToGlobal(QPointF(sliderX(40), 15)), QPoint(), QPoint(0, 120),
                      Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(&slider, &wheel);
    QCOMPARE(spy.count(), 0);
}

void TestWidgets::rangeSliderKeyboard()
{
    RangeSlider slider;
    slider.setMaximum(100);
    slider.setSingleStep(1);
    slider.setRange(20, 60);

    // The lower handle is active first.
    QTest::keyClick(&slider, Qt::Key_Right);
    QCOMPARE(slider.lower(), 21.0);
    QTest::keyClick(&slider, Qt::Key_Left, Qt::ShiftModifier);
    QCOMPARE(slider.lower(), 11.0);
    QTest::keyClick(&slider, Qt::Key_Home);
    QCOMPARE(slider.lower(), 0.0);
    QTest::keyClick(&slider, Qt::Key_End);       // as far as the other handle allows
    QCOMPARE(slider.lower(), 60.0);
    QCOMPARE(slider.upper(), 60.0);

    // Space hands the keyboard to the other handle.
    QTest::keyClick(&slider, Qt::Key_Space);
    QTest::keyClick(&slider, Qt::Key_Up);
    QCOMPARE(slider.upper(), 61.0);
    QCOMPARE(slider.lower(), 60.0);
    QTest::keyClick(&slider, Qt::Key_End);
    QCOMPARE(slider.upper(), 100.0);
    QTest::keyClick(&slider, Qt::Key_Home);
    QCOMPARE(slider.upper(), 60.0);
}

void TestWidgets::framePreviewShowsFramesAndFailures()
{
    FramePreview preview(ctx().toolchain);
    preview.resize(320, 180);
    QSignalSpy shown(&preview, &FramePreview::frameShown);
    QVERIFY(!preview.hasFrame());

    preview.showFrame({m_video, 0.5, 320, 0, QString(), false});
    QVERIFY(preview.isLoading());
    QVERIFY(shown.wait(kProbeTimeoutMs));
    QCOMPARE(shown.last().at(0).toBool(), true);
    QVERIFY(preview.hasFrame());
    QVERIFY(!preview.isLoading());

    // The picture really is painted (the test pattern is anything but black in the middle).
    QImage painted(preview.size(), QImage::Format_ARGB32);
    preview.render(&painted);
    QVERIFY(painted.pixelColor(160, 90) != QColor(Qt::black));

    // The old frame stays while the next is on its way.
    preview.showFrame({m_video, 1.0, 320, 0, QString(), false});
    QVERIFY(preview.hasFrame());
    QVERIFY(shown.wait(kProbeTimeoutMs));
    QVERIFY(preview.hasFrame());

    // Past the end there is nothing to show, and a stale picture must not stay.
    preview.showFrame({m_video, 99.0, 320, 0, QString(), false});
    QVERIFY(shown.wait(kProbeTimeoutMs));
    QCOMPARE(shown.last().at(0).toBool(), false);
    QVERIFY(!preview.hasFrame());

    preview.showFrame({m_video, 0.5, 320, 0, QString(), false});
    preview.showMessage(QStringLiteral("Audio only"));   // cancels the request
    QVERIFY(!preview.isLoading());
    shown.clear();
    QTest::qWait(1200);
    QCOMPARE(shown.count(), 0);
    QVERIFY(!preview.hasFrame());
}

void TestWidgets::clipRangeKeepsEverythingInStep()
{
    ClipRangeWidget clip(ctx().toolchain);
    clip.resize(800, 300);
    auto* startEdit = clip.findChild<QTimeEdit*>(QStringLiteral("startTimeEdit"));
    auto* endEdit = clip.findChild<QTimeEdit*>(QStringLiteral("endTimeEdit"));
    auto* lengthLabel = clip.findChild<QLabel*>(QStringLiteral("lengthLabel"));
    auto* slider = clip.findChild<RangeSlider*>(QStringLiteral("rangeSlider"));
    const QList<FramePreview*> previews = clip.findChildren<FramePreview*>();
    QVERIFY(startEdit && endEdit && lengthLabel && slider);
    QCOMPARE(previews.size(), 2);

    // Nothing loaded: disabled, zero, and deaf to setRange.
    QVERIFY(!clip.hasMedia());
    QVERIFY(!slider->isEnabled());
    clip.setRange(1, 2);
    QCOMPARE(clip.start(), 0.0);
    QCOMPARE(clip.end(), 0.0);

    const MediaInfo video = probe(m_video2);   // 3 seconds
    QVERIFY(video.valid);
    QSignalSpy spy(&clip, &ClipRangeWidget::rangeChanged);
    clip.setMedia(video);
    QVERIFY(clip.hasMedia());
    QCOMPARE(spy.count(), 1);
    QCOMPARE(clip.start(), 0.0);
    QCOMPARE(clip.end(), video.duration);
    QVERIFY(slider->isEnabled());
    QCOMPARE(slider->maximum(), video.duration);
    for (FramePreview* preview : previews)
        QTRY_VERIFY_WITH_TIMEOUT(preview->hasFrame() && !preview->isLoading(), kProbeTimeoutMs);

    // From code: the fields and the length follow.
    spy.clear();
    clip.setRange(0.5, 1.5);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(clip.start(), 0.5);
    QCOMPARE(clip.end(), 1.5);
    QCOMPARE(startEdit->time(), QTime(0, 0, 0, 500));
    QCOMPARE(endEdit->time(), QTime(0, 0, 1, 500));
    QVERIFY2(lengthLabel->text().contains(QStringLiteral("00:00:01.000")), qPrintable(lengthLabel->text()));

    // From a time field: the slider follows, and it is announced once.
    spy.clear();
    startEdit->setTime(QTime(0, 0, 1, 0));
    QCOMPARE(spy.count(), 1);
    QCOMPARE(clip.start(), 1.0);
    QCOMPARE(slider->lower(), 1.0);
    endEdit->setTime(QTime(0, 0, 2, 250));
    QCOMPARE(clip.end(), 2.25);

    // The start cannot pass the end: it stops a tenth of a second short and the field shows that.
    startEdit->setTime(QTime(0, 0, 2, 900));
    QVERIFY2(qAbs(clip.start() - 2.15) < 0.001, qPrintable(QString::number(clip.start())));
    QCOMPARE(startEdit->time(), QTime(0, 0, 2, 150));
    QCOMPARE(clip.end(), 2.25);

    // From the slider.
    spy.clear();
    slider->setRange(0.25, 2.0);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(startEdit->time(), QTime(0, 0, 0, 250));
    QCOMPARE(endEdit->time(), QTime(0, 0, 2, 0));

    // Make GIF starts with a short selection rather than the whole file.
    ClipRangeWidget shortFirst(ctx().toolchain);
    shortFirst.setDefaultLength(1.0);
    shortFirst.setMedia(video);
    QCOMPARE(shortFirst.start(), 0.0);
    QCOMPARE(shortFirst.end(), 1.0);
    shortFirst.setDefaultLength(60.0);   // longer than the file: the whole file
    shortFirst.setMedia(video);
    QCOMPARE(shortFirst.end(), video.duration);

    // Audio only: the range still works, the previews just say so.
    const MediaInfo audio = probe(m_audio);
    clip.setMedia(audio);
    QVERIFY(clip.hasMedia());
    QCOMPARE(clip.end(), audio.duration);
    for (FramePreview* preview : previews)
        QVERIFY(!preview->hasFrame());
    clip.setRange(0.5, 1.0);
    QCOMPARE(clip.start(), 0.5);

    // An unreadable file behaves like no file.
    spy.clear();
    clip.setMedia(MediaInfo());
    QVERIFY(!clip.hasMedia());
    QVERIFY(!slider->isEnabled());
    QCOMPARE(clip.end(), 0.0);
    QCOMPARE(spy.count(), 1);
}

void TestWidgets::jobsPanelFollowsTheQueue()
{
    AppContext context = ctx();
    JobQueue queue(context.toolchain);   // a private queue, so other tests' jobs do not interfere
    context.queue = &queue;
    JobsPanel panel(context);
    panel.resize(1100, 200);
    panel.show();
    QVERIFY(QTest::qWaitForWindowExposed(&panel));

    auto action = [&panel](const char* name) { return panel.findChild<QAction*>(QLatin1String(name)); };
    QAction* cancel = action("cancelAction");
    QAction* retry = action("retryAction");
    QAction* remove = action("removeAction");
    QAction* openFolder = action("openFolderAction");
    QAction* showLog = action("showLogAction");
    QAction* copyCommand = action("copyCommandAction");
    QAction* openFile = action("openFileAction");
    QVERIFY(cancel && retry && remove && openFolder && showLog && copyCommand && openFile);
    auto* emptyHint = panel.findChild<QLabel*>(QStringLiteral("emptyQueueHint"));
    QVERIFY(emptyHint);

    // Empty: a hint, no summary, nothing to do.
    QVERIFY(panel.summary().isEmpty());
    QVERIFY(emptyHint->isVisible());
    for (QAction* each : {cancel, retry, remove, openFolder, showLog, copyCommand, openFile,
                          panel.cancelAllAction(), panel.clearFinishedAction()})
        QVERIFY2(!each->isEnabled(), qPrintable(each->objectName()));

    // Paused from outside the panel: its switch follows.
    queue.setPaused(true);
    QVERIFY(panel.pauseAction()->isChecked());
    const int first = queue.add(quickJob(QStringLiteral("panel-1.mp4")));
    QCOMPARE(panel.summary(), QStringLiteral("1 waiting (paused)"));
    QVERIFY(!emptyHint->isVisible());
    QVERIFY(panel.cancelAllAction()->isEnabled());
    QVERIFY(!panel.clearFinishedAction()->isEnabled());
    QVERIFY(!cancel->isEnabled());   // nothing selected yet

    panel.view()->selectRow(0);
    QVERIFY(cancel->isEnabled());
    QVERIFY(remove->isEnabled());
    QVERIFY(showLog->isEnabled());
    QVERIFY(copyCommand->isEnabled());
    QVERIFY(openFolder->isEnabled());
    QVERIFY(!retry->isEnabled());
    QVERIFY(!openFile->isEnabled());   // not made yet

    // The command can be copied before the job has even started.
    QSignalSpy messages(&panel, &JobsPanel::statusMessage);
    copyCommand->trigger();
    QCOMPARE(messages.count(), 1);

    // Resuming from the panel starts the job.
    panel.pauseAction()->trigger();
    QVERIFY(!queue.isPaused());
    QTRY_VERIFY_WITH_TIMEOUT(queue.job(first)->state == Job::State::Done, kJobTimeoutMs);
    QCOMPARE(panel.summary(), QStringLiteral("1 done"));
    QVERIFY(!cancel->isEnabled());
    QVERIFY(openFile->isEnabled());
    QVERIFY(panel.clearFinishedAction()->isEnabled());
    QVERIFY(!panel.cancelAllAction()->isEnabled());

    // A failed job can be retried from the panel (and fails again: its input is still missing).
    const int failing = queue.add(failingJob(QStringLiteral("panel-failing.mp4")));
    QTRY_VERIFY_WITH_TIMEOUT(queue.job(failing)->state == Job::State::Failed, kJobTimeoutMs);
    QCOMPARE(panel.summary(), QStringLiteral("1 done · 1 failed"));
    panel.view()->selectRow(1);
    QVERIFY(retry->isEnabled());
    QVERIFY(!openFile->isEnabled());
    QSignalSpy finished(&queue, &JobQueue::jobFinished);
    retry->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(finished.count() >= 1 && queue.job(failing)->state == Job::State::Failed, kJobTimeoutMs);

    // A running job shows a progress bar; painting it must not upset the style.
    const int running = queue.add(slowJob(QStringLiteral("panel-slow.mp4")));
    const int waiting = queue.add(quickJob(QStringLiteral("panel-2.mp4")));
    QTRY_VERIFY_WITH_TIMEOUT(queue.job(running)->progress > 0, 60000);
    QCOMPARE(panel.summary(), QStringLiteral("1 running · 1 waiting · 1 done · 1 failed"));
    QImage painted(panel.size(), QImage::Format_ARGB32);
    panel.render(&painted);
    QVERIFY(!painted.isNull());

    // Cancel the selected running job; the waiting one then gets its turn.
    panel.view()->selectRow(queue.rowOf(running));
    QVERIFY(cancel->isEnabled());
    cancel->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(queue.job(running)->state == Job::State::Cancelled, 15000);
    QTRY_VERIFY_WITH_TIMEOUT(queue.job(waiting)->state == Job::State::Done, kJobTimeoutMs);
    QVERIFY(retry->isEnabled());   // a cancelled job can be run again

    // Cancel all stops waiting and running jobs alike.
    queue.setPaused(true);
    const int parked = queue.add(quickJob(QStringLiteral("panel-3.mp4")));
    panel.cancelAllAction()->trigger();
    QCOMPARE(queue.job(parked)->state, Job::State::Cancelled);
    queue.setPaused(false);

    // Remove takes the selected rows out; Clear finished takes the rest.
    const int rowsBefore = queue.jobCount();
    panel.view()->selectRow(queue.rowOf(first));
    remove->trigger();
    QCOMPARE(queue.jobCount(), rowsBefore - 1);
    QVERIFY(!queue.job(first));
    panel.clearFinishedAction()->trigger();
    QCOMPARE(queue.jobCount(), 0);
    QVERIFY(panel.summary().isEmpty());
    QVERIFY(emptyHint->isVisible());
}

void TestWidgets::jobLogDialogFollowsItsJob()
{
    AppContext context = ctx();
    JobQueue queue(context.toolchain);
    context.queue = &queue;
    JobsPanel panel(context);
    panel.resize(900, 200);
    panel.show();
    QVERIFY(QTest::qWaitForWindowExposed(&panel));

    // Open the log of a job that has not started: the command is there, the log is empty.
    queue.setPaused(true);
    const int id = queue.add(quickJob(QStringLiteral("logged.mp4")));
    panel.view()->selectRow(0);
    panel.findChild<QAction*>(QStringLiteral("showLogAction"))->trigger();
    auto* dialog = panel.findChild<JobLogDialog*>();
    QVERIFY(dialog);
    QVERIFY(dialog->isVisible());
    QVERIFY(dialog->windowTitle().contains(QStringLiteral("logged.mp4")));
    auto* command = dialog->findChild<QPlainTextEdit*>(QStringLiteral("commandText"));
    auto* log = dialog->findChild<QPlainTextEdit*>(QStringLiteral("logText"));
    auto* status = dialog->findChild<QLabel*>(QStringLiteral("statusLabel"));
    QVERIFY(command && log && status);
    QVERIFY(command->toPlainText().startsWith(QStringLiteral("ffmpeg ")));
    QVERIFY(command->toPlainText().contains(QStringLiteral("logged.mp4")));
    QVERIFY(log->toPlainText().isEmpty());
    QVERIFY2(status->text().contains(QStringLiteral("paused")), qPrintable(status->text()));

    // Asking again for the same job reuses the window.
    panel.findChild<QAction*>(QStringLiteral("showLogAction"))->trigger();
    QCOMPARE(panel.findChildren<JobLogDialog*>().size(), 1);

    // While the job runs, ffmpeg's output arrives in the open window.
    queue.setPaused(false);
    QTRY_VERIFY_WITH_TIMEOUT(queue.job(id)->state == Job::State::Done, kJobTimeoutMs);
    QVERIFY2(log->toPlainText().contains(QStringLiteral("Input #0")), qPrintable(log->toPlainText().left(300)));
    QCOMPARE(log->toPlainText(), queue.job(id)->log);
    QVERIFY2(status->text().startsWith(QStringLiteral("Done")), qPrintable(status->text()));

    // The job disappears from the queue while its log is open: the window says so and stays usable.
    const QString kept = log->toPlainText();
    queue.remove(id);
    QVERIFY2(status->text().contains(QStringLiteral("removed")), qPrintable(status->text()));
    QCOMPARE(log->toPlainText(), kept);
    queue.add(quickJob(QStringLiteral("another.mp4")));   // activity elsewhere must not disturb it
    QTRY_VERIFY_WITH_TIMEOUT(!queue.hasActiveJobs(), kJobTimeoutMs);
    QCOMPARE(log->toPlainText(), kept);
    dialog->close();
}

void TestWidgets::preferencesDialogReadsAndWrites()
{
    AppSettings* settings = ctx().settings;
    settings->setMaxParallelJobs(2);
    settings->setLowPriority(false);
    settings->setOverwriteExisting(true);

    auto widgets = [](PreferencesDialog& dialog, QSpinBox*& spin, QCheckBox*& check, QComboBox*& combo) {
        spin = dialog.findChild<QSpinBox*>(QStringLiteral("parallelSpin"));
        check = dialog.findChild<QCheckBox*>(QStringLiteral("lowPriorityCheck"));
        combo = dialog.findChild<QComboBox*>(QStringLiteral("existingCombo"));
    };
    QSpinBox* spin = nullptr;
    QCheckBox* check = nullptr;
    QComboBox* combo = nullptr;

    {
        // Shows what is stored; Cancel throws changes away.
        PreferencesDialog dialog(ctx());
        widgets(dialog, spin, check, combo);
        QVERIFY(spin && check && combo);
        QCOMPARE(spin->value(), 2);
        QVERIFY(!check->isChecked());
        QCOMPARE(combo->currentData().toBool(), true);
        auto* status = dialog.findChild<QLabel*>(QStringLiteral("toolStatusLabel"));
        QVERIFY(status && status->text().contains(ctx().toolchain->version()));
        QVERIFY(dialog.findChild<QLineEdit*>(QStringLiteral("ffmpegPathEdit"))->placeholderText().contains(QStringLiteral("ffmpeg")));

        spin->setValue(4);
        check->setChecked(true);
        combo->setCurrentIndex(combo->findData(false));
        dialog.reject();
        QCOMPARE(settings->maxParallelJobs(), 2);
        QCOMPARE(settings->lowPriority(), false);
        QCOMPARE(settings->overwriteExisting(), true);
    }
    {
        // OK stores them.
        PreferencesDialog dialog(ctx());
        widgets(dialog, spin, check, combo);
        spin->setValue(3);
        check->setChecked(true);
        combo->setCurrentIndex(combo->findData(false));
        dialog.accept();
        QCOMPARE(dialog.result(), int(QDialog::Accepted));
        QCOMPARE(settings->maxParallelJobs(), 3);
        QCOMPARE(settings->lowPriority(), true);
        QCOMPARE(settings->overwriteExisting(), false);
    }
    {
        // A location that is not a program is refused, with an explanation, and nothing is stored.
        PreferencesDialog dialog(ctx());
        widgets(dialog, spin, check, combo);
        dialog.findChild<QLineEdit*>(QStringLiteral("ffmpegPathEdit"))->setText(QStringLiteral("/nonexistent/ffmpeg"));
        spin->setValue(1);
        bool warned = false;
        QTimer closer;
        connect(&closer, &QTimer::timeout, &dialog, [&warned] {
            if (QWidget* box = QApplication::activeModalWidget()) {
                warned = true;
                box->close();
            }
        });
        closer.start(50);
        dialog.accept();
        closer.stop();
        QVERIFY(warned);
        QVERIFY(dialog.result() != int(QDialog::Accepted));
        QVERIFY(settings->ffmpegPath().isEmpty());
        QCOMPARE(settings->maxParallelJobs(), 3);
        QVERIFY(ctx().toolchain->available());
    }

    settings->setMaxParallelJobs(1);
    settings->setLowPriority(true);
}

void TestWidgets::preferencesDialogFitsItsContents()
{
    // A desktop font larger than Qt's default (KDE uses Noto Sans 10) makes
    // the contents wider than the width the dialog would like to have.
    const QFont oldFont = QApplication::font();
    const auto restoreFont = qScopeGuard([&oldFont] { QApplication::setFont(oldFont); });
    QFont font = oldFont;
    font.setPointSizeF(font.pointSizeF() * 1.4);
    QApplication::setFont(font);

    PreferencesDialog dialog(ctx());
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    QCoreApplication::processEvents();

    QVERIFY2(dialog.width() >= dialog.minimumSizeHint().width(),
             qPrintable(QStringLiteral("%1 < %2").arg(dialog.width()).arg(dialog.minimumSizeHint().width())));
    QVERIFY(dialog.height() >= dialog.minimumSizeHint().height());
    const QList<QWidget*> children = dialog.findChildren<QWidget*>();
    for (QWidget* child : children) {
        // Parts of a widget that the widget itself places (qt_spinbox_lineedit, ...) are not laid out.
        if (!child->isVisible() || child->objectName().startsWith(QLatin1String("qt_"))
            || child->inherits("QLineEditIconButton"))
            continue;
        const QString name = child->objectName().isEmpty() ? QString::fromLatin1(child->metaObject()->className())
                                                           : child->objectName();
        QVERIFY2(child->width() >= child->minimumSizeHint().width(), qPrintable(name));
        if (auto* label = qobject_cast<QLabel*>(child); label && label->wordWrap())
            QVERIFY2(label->height() >= label->heightForWidth(label->width()), qPrintable(label->text()));
        else
            QVERIFY2(child->height() >= child->minimumSizeHint().height(), qPrintable(name));
    }
}

void TestWidgets::dialogMnemonicsDoNotClash()
{
    AppContext context = ctx();
    JobQueue queue(context.toolchain);
    context.queue = &queue;
    JobsPanel panel(context);
    panel.resize(900, 200);
    panel.show();
    QVERIFY(QTest::qWaitForWindowExposed(&panel));
    queue.setPaused(true);
    queue.add(quickJob(QStringLiteral("letters.mp4")));
    panel.view()->selectRow(0);

    emit panel.view()->customContextMenuRequested(QPoint(10, 10));
    auto* menu = panel.findChild<QMenu*>(QStringLiteral("jobsContextMenu"));
    QVERIFY(menu);
    QStringList menuTexts;
    for (QAction* action : menu->actions())
        menuTexts << action->text();
    menu->close();
    QVERIFY2(mnemonicClashes(menuTexts).isEmpty(), qPrintable(mnemonicClashes(menuTexts).join(QLatin1Char('\n'))));

    panel.findChild<QAction*>(QStringLiteral("showLogAction"))->trigger();
    auto* log = panel.findChild<JobLogDialog*>();
    QVERIFY(log);
    QVERIFY(QTest::qWaitForWindowExposed(log));
    const QStringList logClashes = mnemonicClashes(mnemonicTexts(log));
    QVERIFY2(logClashes.isEmpty(), qPrintable(logClashes.join(QLatin1Char('\n'))));
    log->close();

    PreferencesDialog preferences(ctx());
    preferences.show();
    QVERIFY(QTest::qWaitForWindowExposed(&preferences));
    const QStringList preferenceClashes = mnemonicClashes(mnemonicTexts(&preferences));
    QVERIFY2(preferenceClashes.isEmpty(), qPrintable(preferenceClashes.join(QLatin1Char('\n'))));

    queue.setPaused(false);
    queue.cancelAll();
    QTRY_VERIFY_WITH_TIMEOUT(!queue.hasActiveJobs(), 20000);
}

void TestWidgets::queueButtonsAreTellable()
{
    JobsPanel panel(ctx());
    panel.resize(900, 200);
    panel.show();
    QVERIFY(QTest::qWaitForWindowExposed(&panel));
    // Icons alone are too alike in some themes (Cancel and Cancel all; a bare dash for Remove).
    for (const char* name : {"pauseButton", "cancelButton", "removeButton", "cancelAllButton"}) {
        auto* button = panel.findChild<QToolButton*>(QLatin1String(name));
        QVERIFY2(button, name);
        QCOMPARE(button->toolButtonStyle(), Qt::ToolButtonTextBesideIcon);
        QVERIFY2(!button->text().isEmpty(), name);
    }
    QStringList texts;
    for (const QToolButton* button : panel.findChildren<QToolButton*>()) {
        if (button->toolButtonStyle() != Qt::ToolButtonIconOnly)
            texts << button->text();
    }
    QCOMPARE(QSet<QString>(texts.begin(), texts.end()).size(), texts.size());
}

// Fails unless the box shows exactly `lines` whole lines of its text and no part of the next one.
static void checkWholeLines(QPlainTextEdit* edit, int lines, const char* where)
{
    QCoreApplication::processEvents();
    const QTextBlock block = edit->document()->firstBlock();
    QVERIFY2(block.layout() && block.layout()->lineCount() > lines + 1, where);   // long enough to scroll
    const qreal lineHeight = block.layout()->lineAt(0).height();
    const qreal shown = edit->viewport()->height() - edit->document()->documentMargin();
    const QString detail = QStringLiteral("%1: %2 px for lines of %3 px").arg(QLatin1String(where)).arg(shown).arg(lineHeight);
    QVERIFY2(shown >= lines * lineHeight, qPrintable(detail));
    QVERIFY2(shown < lines * lineHeight + 1, qPrintable(detail));
}

void TestWidgets::commandBoxesShowWholeLines()
{
    QStringList args;
    for (int i = 0; i < 40; ++i)
        args << QStringLiteral("-metadata") << QStringLiteral("comment=part %1 of a long command").arg(i);

    CommandPreview preview;
    preview.resize(600, 200);
    preview.setCommand(QStringLiteral("ffmpeg ") + args.join(QLatin1Char(' ')));
    preview.show();
    QVERIFY(QTest::qWaitForWindowExposed(&preview));
    auto* text = preview.findChild<QPlainTextEdit*>(QStringLiteral("commandText"));
    QVERIFY(text);
    checkWholeLines(text, 4, "preview");
    // Still true after a change of font or of frame.
    QFont bigger = text->font();
    bigger.setPointSizeF(bigger.pointSizeF() * 1.7);
    text->setFont(bigger);
    checkWholeLines(text, 4, "preview, larger font");
    text->setStyleSheet(QStringLiteral("QPlainTextEdit { border: 7px solid palette(mid); }"));
    checkWholeLines(text, 4, "preview, wider frame");

    AppContext context = ctx();
    JobQueue queue(context.toolchain);
    context.queue = &queue;
    queue.setPaused(true);
    Job job = quickJob(QStringLiteral("whole lines.mp4"));
    job.args += args;
    const int id = queue.add(job);
    auto* dialog = new JobLogDialog(context, id);
    dialog->show();
    QVERIFY(QTest::qWaitForWindowExposed(dialog));
    auto* command = dialog->findChild<QPlainTextEdit*>(QStringLiteral("commandText"));
    QVERIFY(command);
    checkWholeLines(command, 3, "job log");
    dialog->close();
}

// WCAG 2 contrast ratio of two opaque colours.
static double contrast(const QColor& a, const QColor& b)
{
    const auto luminance = [](const QColor& color) {
        const auto channel = [](double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); };
        return 0.2126 * channel(color.redF()) + 0.7152 * channel(color.greenF()) + 0.0722 * channel(color.blueF());
    };
    const double la = luminance(a);
    const double lb = luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

// A theme whose placeholder colour is faint, as many are (Kvantum MacTahoeDark: #818181 on #242424).
static QPalette themePalette(bool dark)
{
    QPalette palette;
    const QColor window = dark ? QColor(0x24, 0x24, 0x24) : QColor(0xef, 0xf0, 0xf1);
    const QColor base = dark ? QColor(0x1c, 0x1c, 0x1c) : QColor(0xff, 0xff, 0xff);
    const QColor text = dark ? QColor(0xde, 0xde, 0xde) : QColor(0x23, 0x26, 0x29);
    for (const QPalette::ColorGroup group : {QPalette::Active, QPalette::Inactive}) {
        palette.setColor(group, QPalette::Window, window);
        palette.setColor(group, QPalette::Base, base);
        palette.setColor(group, QPalette::WindowText, text);
        palette.setColor(group, QPalette::Text, text);
        palette.setColor(group, QPalette::PlaceholderText, dark ? QColor(0x81, 0x81, 0x81) : QColor(0xa0, 0xa0, 0xa0));
    }
    return palette;
}

void TestWidgets::hintTextIsReadable()
{
    QWidget parent;
    auto* hint = UiUtil::hintLabel(QStringLiteral("Leave a field empty to find the program automatically."), &parent);
    CommandPreview preview(&parent);   // its "FFmpeg command" caption is a hint too
    auto* caption = preview.findChildren<QLabel*>().value(0);
    QVERIFY(caption);
    JobsPanel panel(ctx(), &parent);
    auto* emptyHint = panel.findChild<QLabel*>(QStringLiteral("emptyQueueHint"));
    QVERIFY(emptyHint);

    // The parent's palette changes as it does when the desktop switches between light and dark.
    for (const bool dark : {true, false, true}) {
        const QPalette palette = themePalette(dark);
        parent.setPalette(palette);
        const QString theme = dark ? QStringLiteral("dark") : QStringLiteral("light");
        const QColor window = palette.color(QPalette::Window);
        for (QLabel* label : {hint, caption}) {
            const QColor color = label->palette().color(QPalette::Active, label->foregroundRole());
            const double ratio = contrast(color, window);
            QVERIFY2(ratio >= 4.5, qPrintable(theme + QStringLiteral(": %1 on %2 is %3:1")
                                                          .arg(color.name(), window.name()).arg(ratio)));
            // Still set apart from ordinary text.
            QVERIFY2(ratio < contrast(palette.color(QPalette::WindowText), window) * 0.8, qPrintable(theme));
        }
        const QColor base = palette.color(QPalette::Base);
        const QColor empty = emptyHint->palette().color(QPalette::Active, emptyHint->foregroundRole());
        QVERIFY2(contrast(empty, base) >= 4.5, qPrintable(theme + QStringLiteral(": empty queue hint")));
    }
}

void TestWidgets::toolIconsWithoutAThemeAreTheirOwn()
{
    // As on Windows, macOS or a bare Linux desktop: no icon theme at all.
    const QString theme = QIcon::themeName();
    const QString fallback = QIcon::fallbackThemeName();
    const auto restore = qScopeGuard([&theme, &fallback] {
        QIcon::setThemeName(theme);
        QIcon::setFallbackThemeName(fallback);
    });
    QIcon::setThemeName(QStringLiteral("recast-no-such-theme"));
    QIcon::setFallbackThemeName(QStringLiteral("recast-no-such-theme"));

    const QSize size(22, 22);
    const auto image = [&size](const QIcon& icon) { return icon.pixmap(size).toImage().convertToFormat(QImage::Format_ARGB32); };
    // The style's own pictures (a trash can, a blank page, a play button...) would mislead.
    QList<QImage> borrowed;
    for (int sp = QStyle::SP_TitleBarMenuButton; sp <= int(QStyle::SP_LineEditClearButton); ++sp) {
        const QIcon icon = QApplication::style()->standardIcon(QStyle::StandardPixmap(sp));
        if (!icon.isNull())
            borrowed << image(icon);
    }

    const AppContext context = ctx();
    const QList<ToolPage*> pages = {new ConvertPage(context), new TrimPage(context), new GifPage(context),
                                    new ExtractAudioPage(context), new MergePage(context), new SubtitlePage(context)};
    const auto cleanup = qScopeGuard([&pages] { qDeleteAll(pages); });
    QList<QImage> seen;
    for (ToolPage* page : pages) {
        const QImage picture = image(page->icon());
        QVERIFY2(!picture.isNull(), qPrintable(page->title()));
        int inked = 0;
        for (int y = 0; y < picture.height(); ++y) {
            for (int x = 0; x < picture.width(); ++x)
                inked += qAlpha(picture.pixel(x, y)) > 128;
        }
        QVERIFY2(inked > 20, qPrintable(page->title()));
        QVERIFY2(!borrowed.contains(picture), qPrintable(page->title()));
        QVERIFY2(!seen.contains(picture), qPrintable(page->title()));
        seen << picture;
    }
}

void TestWidgets::screenshots()
{
    const QString folder = qEnvironmentVariable("RECAST_SCREENSHOT_DIR");
    if (folder.isEmpty())
        QSKIP("Set RECAST_SCREENSHOT_DIR to save pictures of the queue panel and the dialogs");
    QVERIFY(QDir().mkpath(folder));
    auto save = [&folder](QWidget* widget, const QString& name) {
        QCoreApplication::processEvents();
        QVERIFY(widget->grab().save(QDir(folder).filePath(name)));
    };

    AppContext context = ctx();
    JobQueue queue(context.toolchain);
    context.queue = &queue;
    JobsPanel panel(context);
    panel.resize(1100, 210);
    panel.show();
    QVERIFY(QTest::qWaitForWindowExposed(&panel));
    save(&panel, QStringLiteral("12-queue-empty.png"));

    // One of each: done, failed, cancelled, running and waiting.
    const int done = queue.add(quickJob(QStringLiteral("holiday clip.mp4")));
    QTRY_VERIFY_WITH_TIMEOUT(!queue.job(done)->isActive(), kJobTimeoutMs);
    const int failed = queue.add(failingJob(QStringLiteral("birthday.mp4")));
    QTRY_VERIFY_WITH_TIMEOUT(!queue.job(failed)->isActive(), kJobTimeoutMs);
    const int running = queue.add(slowJob(QStringLiteral("long recording.mp4")));
    const int cancelled = queue.add(quickJob(QStringLiteral("old draft.mp4")));
    queue.cancel(cancelled);
    queue.add(quickJob(QStringLiteral("second part.mp4")));
    QTRY_VERIFY_WITH_TIMEOUT(queue.job(running)->progress > 0.3, 90000);
    save(&panel, QStringLiteral("13-queue-busy.png"));
    panel.resize(1100, 120);
    save(&panel, QStringLiteral("14-queue-short.png"));
    panel.resize(1100, 210);

    panel.view()->selectRow(queue.rowOf(failed));
    panel.findChild<QAction*>(QStringLiteral("showLogAction"))->trigger();
    auto* log = panel.findChild<JobLogDialog*>();
    QVERIFY(log);
    QVERIFY(QTest::qWaitForWindowExposed(log));
    save(log, QStringLiteral("15-job-log.png"));
    log->close();

    QVERIFY(QTest::qWaitFor([this] { return ctx().toolchain->hardwareProbeFinished(); }, 120000));
    PreferencesDialog preferences(ctx());
    preferences.show();
    QVERIFY(QTest::qWaitForWindowExposed(&preferences));
    save(&preferences, QStringLiteral("16-preferences.png"));

    queue.cancelAll();
    QTRY_VERIFY_WITH_TIMEOUT(!queue.hasActiveJobs(), 20000);
}

QTEST_MAIN(TestWidgets)
#include "tst_widgets.moc"
