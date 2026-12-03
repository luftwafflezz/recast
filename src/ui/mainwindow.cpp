#include "ui/mainwindow.h"

#include "core/appsettings.h"
#include "core/jobqueue.h"
#include "core/toolchain.h"
#include "ui/jobspanel.h"
#include "ui/pages/convertpage.h"
#include "ui/pages/extractaudiopage.h"
#include "ui/pages/gifpage.h"
#include "ui/pages/mergepage.h"
#include "ui/pages/subtitlepage.h"
#include "ui/pages/trimpage.h"
#include "ui/preferencesdialog.h"
#include "ui/toolpage.h"
#include "ui/uiutil.h"

#include <QApplication>
#include <QCloseEvent>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QSplitter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QVBoxLayout>

#include <algorithm>

namespace {
const char kAppName[] = "Recast";
constexpr int kStatusMessageMs = 6000;
}

MainWindow::MainWindow(const AppContext& context, QWidget* parent)
    : QMainWindow(parent)
    , m_context(context)
{
    setWindowTitle(QLatin1String(kAppName));
    setAcceptDrops(true);
    resize(1260, 880);

    // Shown only while ffmpeg cannot be used; says why and offers the fix.
    m_banner = new QFrame(this);
    m_banner->setObjectName(QStringLiteral("engineBanner"));
    m_banner->setFrameShape(QFrame::StyledPanel);
    auto* bannerIcon = new QLabel(m_banner);
    const int iconSize = style()->pixelMetric(QStyle::PM_LargeIconSize, nullptr, this);
    bannerIcon->setPixmap(UiUtil::themeIcon({QStringLiteral("dialog-warning")}, QStyle::SP_MessageBoxWarning)
                              .pixmap(iconSize, iconSize));
    m_bannerText = new QLabel(m_banner);
    m_bannerText->setWordWrap(true);
    auto* bannerButton = new QPushButton(tr("Preferences…"), m_banner);
    connect(bannerButton, &QPushButton::clicked, this, &MainWindow::showPreferences);
    auto* bannerLayout = new QHBoxLayout(m_banner);
    bannerLayout->addWidget(bannerIcon);
    bannerLayout->addWidget(m_bannerText, 1);
    bannerLayout->addWidget(bannerButton);

    m_sidebar = new QListWidget(this);
    m_sidebar->setObjectName(QStringLiteral("sidebar"));
    m_sidebar->setIconSize(QSize(22, 22));
    m_sidebar->setSpacing(1);
    m_sidebar->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_stack = new QStackedWidget(this);

    addPage(new ConvertPage(m_context, this));
    addPage(new TrimPage(m_context, this));
    addPage(new GifPage(m_context, this));
    addPage(new ExtractAudioPage(m_context, this));
    addPage(new MergePage(m_context, this));
    addPage(new SubtitlePage(m_context, this));

    m_sidebar->setFixedWidth(m_sidebar->sizeHintForColumn(0) + 2 * m_sidebar->frameWidth() + 28);
    connect(m_sidebar, &QListWidget::currentRowChanged, m_stack, &QStackedWidget::setCurrentIndex);

    auto* top = new QWidget(this);
    auto* topLayout = new QHBoxLayout(top);
    topLayout->setContentsMargins(0, 0, 0, 0);
    topLayout->addWidget(m_sidebar);
    topLayout->addWidget(m_stack, 1);

    m_jobsPanel = new JobsPanel(m_context, this);
    connect(m_jobsPanel, &JobsPanel::statusMessage, this,
            [this](const QString& text) { statusBar()->showMessage(text, kStatusMessageMs); });

    m_splitter = new QSplitter(Qt::Vertical, this);
    m_splitter->setObjectName(QStringLiteral("mainSplitter"));
    m_splitter->addWidget(top);
    m_splitter->addWidget(m_jobsPanel);
    m_splitter->setStretchFactor(0, 3);
    m_splitter->setStretchFactor(1, 1);
    m_splitter->setChildrenCollapsible(false);
    m_splitter->setSizes({640, 200});

    auto* central = new QWidget(this);
    auto* centralLayout = new QVBoxLayout(central);
    centralLayout->addWidget(m_banner);
    centralLayout->addWidget(m_splitter, 1);
    setCentralWidget(central);

    m_queueStatus = new QLabel(this);
    m_engineStatus = new QLabel(this);
    statusBar()->addPermanentWidget(m_queueStatus);
    statusBar()->addPermanentWidget(m_engineStatus);

    buildMenus();

    connect(m_context.toolchain, &Toolchain::changed, this, &MainWindow::updateEngineStatus);
    connect(m_context.queue, &JobQueue::activityChanged, this, &MainWindow::updateQueueStatus);
    connect(m_context.queue, &JobQueue::jobFinished, this, [this](int id) {
        const Job* job = m_context.queue->job(id);
        m_batchEnded.insert(id, job && job->state == Job::State::Failed);
    });
    connect(m_context.queue, &JobQueue::allFinished, this, &MainWindow::onQueueFinished);

    restoreLayout();
    updateEngineStatus();
    updateQueueStatus();
}

void MainWindow::addPage(ToolPage* page)
{
    m_pages.append(page);
    m_stack->addWidget(page);
    auto* item = new QListWidgetItem(page->icon(), page->title(), m_sidebar);
    item->setToolTip(page->description());
    item->setSizeHint(QSize(item->sizeHint().width(), 38));
    connect(page, &ToolPage::statusMessage, this,
            [this](const QString& text) { statusBar()->showMessage(text, kStatusMessageMs); });
}

void MainWindow::buildMenus()
{
    QMenu* fileMenu = menuBar()->addMenu(tr("&File"));
    QAction* openAction = fileMenu->addAction(
        UiUtil::themeIcon({QStringLiteral("document-open")}, QStyle::SP_DialogOpenButton), tr("&Add Files…"));
    openAction->setShortcut(QKeySequence::Open);
    connect(openAction, &QAction::triggered, this, &MainWindow::openFiles);
    fileMenu->addSeparator();
    QAction* preferencesAction = fileMenu->addAction(
        UiUtil::themeIcon({QStringLiteral("configure"), QStringLiteral("preferences-system")},
                          QStyle::SP_FileDialogDetailedView),
        tr("&Preferences…"));
    preferencesAction->setShortcut(QKeySequence::Preferences);
    preferencesAction->setMenuRole(QAction::PreferencesRole);
    connect(preferencesAction, &QAction::triggered, this, &MainWindow::showPreferences);
    fileMenu->addSeparator();
    QAction* quitAction = fileMenu->addAction(
        UiUtil::themeIcon({QStringLiteral("application-exit")}, QStyle::SP_DialogCloseButton), tr("&Quit"));
    quitAction->setShortcut(QKeySequence::Quit);
    quitAction->setMenuRole(QAction::QuitRole);
    connect(quitAction, &QAction::triggered, this, &QWidget::close);

    QMenu* toolsMenu = menuBar()->addMenu(tr("&Tools"));
    for (int i = 0; i < m_pages.size(); ++i) {
        QAction* action = toolsMenu->addAction(m_pages.at(i)->icon(), m_pages.at(i)->title());
        if (i < 9)
            action->setShortcut(QKeySequence(Qt::CTRL | Qt::Key(Qt::Key_1 + i)));
        connect(action, &QAction::triggered, this, [this, i] { setCurrentPage(i); });
    }

    QMenu* queueMenu = menuBar()->addMenu(tr("&Queue"));
    queueMenu->addAction(m_jobsPanel->pauseAction());
    queueMenu->addAction(m_jobsPanel->cancelAllAction());
    queueMenu->addSeparator();
    queueMenu->addAction(m_jobsPanel->clearFinishedAction());

    QMenu* helpMenu = menuBar()->addMenu(tr("&Help"));
    QAction* aboutAction = helpMenu->addAction(tr("&About %1").arg(QLatin1String(kAppName)));
    aboutAction->setMenuRole(QAction::AboutRole);
    connect(aboutAction, &QAction::triggered, this, &MainWindow::showAbout);
    QAction* aboutQtAction = helpMenu->addAction(tr("About &Qt"));
    aboutQtAction->setMenuRole(QAction::AboutQtRole);
    connect(aboutQtAction, &QAction::triggered, qApp, &QApplication::aboutQt);
}

int MainWindow::currentPage() const
{
    return m_stack->currentIndex();
}

void MainWindow::setCurrentPage(int index)
{
    if (index < 0 || index >= m_pages.size())
        return;
    m_sidebar->setCurrentRow(index);   // the stack follows the sidebar
}

void MainWindow::addFiles(const QStringList& paths)
{
    if (paths.isEmpty())
        return;
    if (ToolPage* current = m_pages.value(currentPage()))
        current->addFiles(paths);
}

void MainWindow::openFiles()
{
    const QStringList files = QFileDialog::getOpenFileNames(
        this, tr("Add Files"), m_context.settings->lastInputFolder(), UiUtil::mediaFilter());
    if (files.isEmpty())
        return;
    m_context.settings->setLastInputFolder(QFileInfo(files.first()).absolutePath());
    addFiles(files);
}

void MainWindow::showPreferences()
{
    PreferencesDialog dialog(m_context, this);
    dialog.exec();
}

void MainWindow::showAbout()
{
    const Toolchain* toolchain = m_context.toolchain;
    const QString engine = toolchain->available()
        ? tr("FFmpeg %1<br>%2").arg(toolchain->version().toHtmlEscaped(),
                                    QDir::toNativeSeparators(toolchain->ffmpeg()).toHtmlEscaped())
        : toolchain->problem().toHtmlEscaped();
    QMessageBox::about(this, tr("About %1").arg(QLatin1String(kAppName)),
                       tr("<h3>%1 %2</h3><p>A Qt front end for FFmpeg: convert, trim, make GIFs, "
                          "extract audio, merge and subtitle.</p><p>%3</p><p>Built with Qt %4</p>")
                           .arg(QLatin1String(kAppName), QStringLiteral(RECAST_VERSION), engine,
                                QLatin1String(qVersion())));
}

void MainWindow::updateEngineStatus()
{
    const Toolchain* toolchain = m_context.toolchain;
    m_banner->setVisible(!toolchain->available());
    m_bannerText->setText(toolchain->problem());
    if (!toolchain->available()) {
        m_engineStatus->setText(tr("FFmpeg not found"));
        m_engineStatus->setToolTip(toolchain->problem());
        return;
    }
    m_engineStatus->setText(tr("FFmpeg %1").arg(toolchain->version()));
    m_engineStatus->setToolTip(tr("%1\n\nHardware encoders:\n%2")
                                   .arg(QDir::toNativeSeparators(toolchain->ffmpeg()), toolchain->hardwareSummary()));
}

void MainWindow::updateQueueStatus()
{
    m_queueStatus->setText(m_jobsPanel->summary());

    const JobQueue* queue = m_context.queue;
    if (!queue->hasActiveJobs()) {
        setWindowTitle(QLatin1String(kAppName));
        return;
    }
    // Ended jobs of this run count fully, running ones by their own progress.
    double running = 0;
    int active = 0;
    for (int row = 0; row < queue->jobCount(); ++row) {
        const Job* job = queue->job(queue->idAt(row));
        if (!job || !job->isActive())
            continue;
        m_batchEnded.remove(job->id);   // retried: it is part of the run again
        ++active;
        if (job->state == Job::State::Running)
            running += qBound(0.0, job->progress, 1.0);
    }
    const int ended = int(m_batchEnded.size());
    const int percent = qBound(0, int((ended + running) * 100.0 / (ended + active)), 100);
    setWindowTitle(tr("%1% — %2").arg(percent).arg(QLatin1String(kAppName)));
}

void MainWindow::onQueueFinished()
{
    if (!m_batchEnded.isEmpty()) {
        const int failed = int(std::count(m_batchEnded.cbegin(), m_batchEnded.cend(), true));
        const QString message = failed > 0
            ? tr("Queue finished: %1 of %2 jobs failed").arg(failed).arg(m_batchEnded.size())
            : tr("Queue finished");
        statusBar()->showMessage(message, kStatusMessageMs * 2);
        QApplication::alert(this);
    }
    m_batchEnded.clear();
    updateQueueStatus();
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    if (m_context.queue->hasActiveJobs()) {
        QMessageBox box(QMessageBox::Question, QLatin1String(kAppName), tr("Jobs are still in the queue."),
                        QMessageBox::NoButton, this);
        box.setInformativeText(tr("Quitting now stops them. Unfinished output files are removed."));
        QPushButton* quitButton = box.addButton(tr("Stop Jobs and Quit"), QMessageBox::DestructiveRole);
        QPushButton* stayButton = box.addButton(tr("Keep Working"), QMessageBox::RejectRole);
        box.setDefaultButton(stayButton);
        box.exec();
        if (box.clickedButton() != quitButton) {
            event->ignore();
            return;
        }
        m_context.queue->shutdown();
    }
    saveLayout();
    for (ToolPage* page : std::as_const(m_pages))
        page->saveState();
    event->accept();
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event)
{
    if (UiUtil::hasLocalFiles(event->mimeData()))
        event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent* event)
{
    const QStringList paths = UiUtil::droppedPaths(event->mimeData());
    if (paths.isEmpty())
        return;
    event->acceptProposedAction();
    addFiles(paths);
}

void MainWindow::saveLayout()
{
    AppSettings* settings = m_context.settings;
    settings->setValue(QStringLiteral("window/geometry"), saveGeometry());
    settings->setValue(QStringLiteral("window/splitter"), m_splitter->saveState());
    settings->setValue(QStringLiteral("window/page"), currentPage());
}

void MainWindow::restoreLayout()
{
    const AppSettings* settings = m_context.settings;
    const QByteArray geometry = settings->value(QStringLiteral("window/geometry")).toByteArray();
    if (!geometry.isEmpty())
        restoreGeometry(geometry);
    const QByteArray splitter = settings->value(QStringLiteral("window/splitter")).toByteArray();
    if (!splitter.isEmpty())
        m_splitter->restoreState(splitter);
    for (ToolPage* page : std::as_const(m_pages))
        page->restoreState();
    const int page = settings->value(QStringLiteral("window/page"), 0).toInt();
    setCurrentPage(page >= 0 && page < m_pages.size() ? page : 0);
}
