#include "ui/jobspanel.h"

#include "core/commands.h"
#include "core/jobqueue.h"
#include "ui/joblogdialog.h"
#include "ui/uiutil.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QTableView>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

namespace {

constexpr int kProgressColumnWidth = 180;
constexpr int kProgressSteps = 1000;

Job::State stateOf(const QModelIndex& index)
{
    return Job::State(index.data(JobQueue::StateRole).toInt());
}

// Paints the Progress column: a progress bar while the job runs, otherwise
// the state as text with a small icon.
class ProgressDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        if (stateOf(index) != Job::State::Running) {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }

        QStyleOptionViewItem item = option;
        initStyleOption(&item, index);
        const QWidget* widget = item.widget;
        QStyle* style = widget ? widget->style() : QApplication::style();

        // The ordinary cell first, without its text, so that the selection and
        // the alternating row colour still show around the bar.
        const QString text = item.text;
        item.text.clear();
        style->drawControl(QStyle::CE_ItemViewItem, &item, painter, widget);

        const double progress = index.data(JobQueue::ProgressRole).toDouble();
        QStyleOptionProgressBar bar;
        bar.rect = item.rect.adjusted(4, 3, -4, -3);
        bar.direction = item.direction;
        bar.fontMetrics = item.fontMetrics;
        bar.palette = item.palette;
        bar.state = QStyle::State_Horizontal;
        if (item.state & QStyle::State_Enabled)
            bar.state |= QStyle::State_Enabled;
        if (item.state & QStyle::State_Active)
            bar.state |= QStyle::State_Active;
        if (item.state & QStyle::State_Selected) {
            // Styles that put the text beside the bar draw it straight onto the selection colour.
            const QPalette::ColorGroup group = !(item.state & QStyle::State_Enabled) ? QPalette::Disabled
                : (item.state & QStyle::State_Active) ? QPalette::Active : QPalette::Inactive;
            bar.palette.setColor(QPalette::WindowText, item.palette.color(group, QPalette::HighlightedText));
        }
        if (progress < 0) {
            bar.minimum = 0;   // minimum == maximum is how Qt spells "busy"
            bar.maximum = 0;
            bar.progress = 0;
        } else {
            bar.minimum = 0;
            bar.maximum = kProgressSteps;
            bar.progress = qBound(0, qRound(progress * kProgressSteps), kProgressSteps);
        }
        bar.text = text;
        bar.textVisible = true;
        bar.textAlignment = Qt::AlignCenter;

        painter->save();
        painter->setClipRect(item.rect);
        style->drawControl(QStyle::CE_ProgressBar, &bar, painter, widget);
        painter->restore();
    }

protected:
    void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override
    {
        QStyledItemDelegate::initStyleOption(option, index);
        const QIcon icon = stateIcon(stateOf(index));
        if (icon.isNull())
            return;
        const QWidget* widget = option->widget;
        const QStyle* style = widget ? widget->style() : QApplication::style();
        const int size = style->pixelMetric(QStyle::PM_SmallIconSize, option, widget);
        option->icon = icon;
        option->decorationSize = QSize(size, size);
        option->features |= QStyleOptionViewItem::HasDecoration;
    }

private:
    QIcon stateIcon(Job::State state) const
    {
        // Looked up once per icon theme rather than once per painted cell.
        if (m_theme != QIcon::themeName() || m_done.isNull()) {
            m_theme = QIcon::themeName();
            m_done = UiUtil::themeIcon({QStringLiteral("dialog-ok-apply"), QStringLiteral("emblem-ok-symbolic")},
                                       QStyle::SP_DialogApplyButton);
            m_failed = UiUtil::themeIcon({QStringLiteral("dialog-error"), QStringLiteral("emblem-error")},
                                         QStyle::SP_MessageBoxCritical);
            m_cancelled = UiUtil::themeIcon({QStringLiteral("dialog-cancel"), QStringLiteral("process-stop")},
                                            QStyle::SP_DialogCancelButton);
        }
        switch (state) {
        case Job::State::Done: return m_done;
        case Job::State::Failed: return m_failed;
        case Job::State::Cancelled: return m_cancelled;
        case Job::State::Queued:
        case Job::State::Running: break;
        }
        return QIcon();
    }

    mutable QString m_theme;
    mutable QIcon m_done;
    mutable QIcon m_failed;
    mutable QIcon m_cancelled;
};

QToolButton* actionButton(QAction* action, const QString& objectName, QWidget* parent)
{
    auto* button = new QToolButton(parent);
    button->setObjectName(objectName);
    button->setDefaultAction(action);
    button->setAutoRaise(true);
    return button;
}

QFrame* separator(QWidget* parent)
{
    auto* line = new QFrame(parent);
    line->setFrameShape(QFrame::VLine);
    line->setFrameShadow(QFrame::Sunken);
    return line;
}

} // namespace

JobsPanel::JobsPanel(const AppContext& context, QWidget* parent)
    : QWidget(parent)
    , m_context(context)
{
    JobQueue* queue = m_context.queue;

    auto* title = new QLabel(tr("Queue"), this);
    QFont bold = title->font();
    bold.setBold(true);
    title->setFont(bold);

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setObjectName(QStringLiteral("queueSummaryLabel"));
    UiUtil::styleAsHint(m_summaryLabel);

    m_view = new QTableView(this);
    m_view->setObjectName(QStringLiteral("jobsView"));
    m_view->setModel(queue);
    m_view->setItemDelegateForColumn(JobQueue::ProgressColumn, new ProgressDelegate(m_view));
    m_view->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_view->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_view->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_view->setShowGrid(false);
    m_view->setAlternatingRowColors(true);
    m_view->setWordWrap(false);
    m_view->setTextElideMode(Qt::ElideRight);
    m_view->setTabKeyNavigation(false);
    m_view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_view->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_view->setContextMenuPolicy(Qt::CustomContextMenu);
    m_view->verticalHeader()->hide();
    // Compact rows: the panel is often only a few rows tall.
    m_view->verticalHeader()->setDefaultSectionSize(m_view->fontMetrics().height() + 10);

    QHeaderView* header = m_view->horizontalHeader();
    header->setHighlightSections(false);
    header->setSectionsClickable(false);
    header->setMinimumSectionSize(60);
    header->setSectionResizeMode(JobQueue::TitleColumn, QHeaderView::Stretch);
    header->setSectionResizeMode(JobQueue::ToolColumn, QHeaderView::ResizeToContents);
    header->setSectionResizeMode(JobQueue::ProgressColumn, QHeaderView::Fixed);
    header->setSectionResizeMode(JobQueue::DetailsColumn, QHeaderView::Stretch);
    header->resizeSection(JobQueue::ProgressColumn, kProgressColumnWidth);

    m_emptyHint = new QLabel(tr("Jobs you start appear here."), m_view->viewport());
    m_emptyHint->setObjectName(QStringLiteral("emptyQueueHint"));
    m_emptyHint->setAlignment(Qt::AlignCenter);
    m_emptyHint->setWordWrap(true);
    m_emptyHint->setAttribute(Qt::WA_TransparentForMouseEvents);
    UiUtil::useHintColor(m_emptyHint, QPalette::Base);
    m_view->viewport()->installEventFilter(this);

    buildActions();

    auto* headerRow = new QHBoxLayout;
    headerRow->setContentsMargins(0, 0, 0, 0);
    headerRow->setSpacing(2);
    headerRow->addWidget(title);
    headerRow->addSpacing(8);
    headerRow->addWidget(m_summaryLabel);
    headerRow->addStretch(1);
    // Named where the icons alone are too alike in some themes: Cancel and
    // Cancel all, and Remove, which can be a bare dash that reads as a separator.
    const auto namedButton = [this](QAction* action, const QString& objectName) {
        QToolButton* button = actionButton(action, objectName, this);
        button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        return button;
    };
    headerRow->addWidget(namedButton(m_pauseAction, QStringLiteral("pauseButton")));
    headerRow->addWidget(separator(this));
    headerRow->addWidget(namedButton(m_cancelAction, QStringLiteral("cancelButton")));
    headerRow->addWidget(actionButton(m_retryAction, QStringLiteral("retryButton"), this));
    headerRow->addWidget(namedButton(m_removeAction, QStringLiteral("removeButton")));
    headerRow->addWidget(separator(this));
    headerRow->addWidget(actionButton(m_openFolderAction, QStringLiteral("openFolderButton"), this));
    headerRow->addWidget(actionButton(m_logAction, QStringLiteral("showLogButton"), this));
    headerRow->addWidget(separator(this));
    headerRow->addWidget(namedButton(m_cancelAllAction, QStringLiteral("cancelAllButton")));
    headerRow->addWidget(actionButton(m_clearFinishedAction, QStringLiteral("clearFinishedButton"), this));

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);
    layout->addLayout(headerRow);
    layout->addWidget(m_view, 1);

    connect(m_view->selectionModel(), &QItemSelectionModel::selectionChanged, this, &JobsPanel::updateActions);
    connect(m_view, &QTableView::doubleClicked, this,
            [this](const QModelIndex& index) { showLog(m_context.queue->idAt(index.row())); });
    connect(m_view, &QTableView::customContextMenuRequested, this, &JobsPanel::showContextMenu);

    connect(queue, &JobQueue::jobChanged, this, &JobsPanel::onJobChanged);
    connect(queue, &JobQueue::activityChanged, this, &JobsPanel::refresh);
    connect(queue, &QAbstractItemModel::rowsInserted, this, &JobsPanel::refresh);
    connect(queue, &QAbstractItemModel::rowsRemoved, this, &JobsPanel::refresh);
    connect(queue, &QAbstractItemModel::modelReset, this, &JobsPanel::refresh);

    refresh();
}

void JobsPanel::buildActions()
{
    const auto make = [this](const QString& objectName, const QIcon& icon, const QString& text,
                             const QString& toolTip) {
        auto* action = new QAction(icon, text, this);
        action->setObjectName(objectName);
        action->setToolTip(toolTip);
        return action;
    };

    m_pauseAction = make(QStringLiteral("pauseAction"),
                         UiUtil::themeIcon({QStringLiteral("media-playback-pause")}, QStyle::SP_MediaPause),
                         tr("&Pause queue"),
                         tr("Pause the queue: jobs that are running finish, waiting jobs do not start"));
    m_pauseAction->setIconText(tr("Pause"));
    m_pauseAction->setCheckable(true);

    m_cancelAction = make(QStringLiteral("cancelAction"),
                          UiUtil::themeIcon({QStringLiteral("dialog-cancel"), QStringLiteral("process-stop")},
                                            QStyle::SP_DialogCancelButton),
                          tr("&Cancel"), tr("Cancel the selected jobs"));
    m_cancelAllAction = make(QStringLiteral("cancelAllAction"),
                             UiUtil::themeIcon({QStringLiteral("process-stop")}, QStyle::SP_BrowserStop),
                             tr("Cancel &all"), tr("Cancel every job that is waiting or running"));
    m_retryAction = make(QStringLiteral("retryAction"),
                         UiUtil::themeIcon({QStringLiteral("view-refresh")}, QStyle::SP_BrowserReload),
                         tr("&Retry"), tr("Run the selected failed or cancelled jobs again"));
    m_removeAction = make(QStringLiteral("removeAction"),
                          UiUtil::themeIcon({QStringLiteral("list-remove"), QStringLiteral("edit-delete")},
                                            QStyle::SP_TrashIcon),
                          tr("Re&move"),
                          tr("Remove the selected jobs from the queue (a running job is cancelled first)"));
    m_clearFinishedAction = make(QStringLiteral("clearFinishedAction"),
                                 UiUtil::themeIcon({QStringLiteral("edit-clear-all")}, QStyle::SP_DialogResetButton),
                                 tr("Clear &finished"),
                                 tr("Remove every job that is done, failed or cancelled from the queue"));
    m_openFolderAction = make(QStringLiteral("openFolderAction"),
                              UiUtil::themeIcon({QStringLiteral("folder-open")}, QStyle::SP_DirOpenIcon),
                              tr("Open fol&der"), tr("Open the folder that contains the result"));
    m_logAction = make(QStringLiteral("showLogAction"),
                       UiUtil::themeIcon({QStringLiteral("text-x-log")}, QStyle::SP_FileDialogDetailedView),
                       tr("Show &log"), tr("Show the command and FFmpeg's log for this job"));
    m_copyCommandAction = make(QStringLiteral("copyCommandAction"),
                               UiUtil::themeIcon({QStringLiteral("edit-copy")}, QStyle::SP_FileDialogDetailedView),
                               tr("Cop&y command"), tr("Copy this job's FFmpeg command to the clipboard"));
    m_openFileAction = make(QStringLiteral("openFileAction"),
                            UiUtil::themeIcon({QStringLiteral("document-open")}, QStyle::SP_DialogOpenButton),
                            tr("&Open file"), tr("Open the result in its default application"));

    // Keyboard access while the table has the focus.
    m_removeAction->setShortcut(QKeySequence::Delete);
    m_logAction->setShortcut(Qt::Key_Return);
    for (QAction* action : {m_removeAction, m_logAction}) {
        action->setShortcutContext(Qt::WidgetShortcut);
        m_view->addAction(action);
    }

    connect(m_pauseAction, &QAction::toggled, this, [this](bool paused) {
        m_context.queue->setPaused(paused);
        // "Queue is paused" in the Details column changes without a dataChanged.
        m_view->viewport()->update();
    });
    connect(m_cancelAction, &QAction::triggered, this, [this] {
        for (int id : selectedIds())
            m_context.queue->cancel(id);
    });
    connect(m_cancelAllAction, &QAction::triggered, this, [this] { m_context.queue->cancelAll(); });
    connect(m_retryAction, &QAction::triggered, this, [this] {
        for (int id : selectedIds())
            m_context.queue->retry(id);
    });
    connect(m_removeAction, &QAction::triggered, this, [this] {
        for (int id : selectedIds())
            m_context.queue->remove(id);
    });
    connect(m_clearFinishedAction, &QAction::triggered, this, [this] { m_context.queue->clearFinished(); });
    connect(m_openFolderAction, &QAction::triggered, this, [this] {
        const QList<int> ids = selectedIds();
        if (ids.size() != 1)
            return;
        if (const Job* job = m_context.queue->job(ids.first()))
            UiUtil::showInFolder(job->outputPath);
    });
    connect(m_logAction, &QAction::triggered, this, [this] {
        const QList<int> ids = selectedIds();
        if (ids.size() == 1)
            showLog(ids.first());
    });
    connect(m_copyCommandAction, &QAction::triggered, this, [this] {
        const QList<int> ids = selectedIds();
        if (ids.size() == 1)
            copyCommand(ids.first());
    });
    connect(m_openFileAction, &QAction::triggered, this, [this] {
        const QList<int> ids = selectedIds();
        if (ids.size() != 1)
            return;
        const Job* job = m_context.queue->job(ids.first());
        if (job && job->state == Job::State::Done)
            QDesktopServices::openUrl(QUrl::fromLocalFile(job->outputPath));
    });
}

QString JobsPanel::summary() const
{
    const JobQueue* queue = m_context.queue;
    const int running = queue->count(Job::State::Running);
    const int waiting = queue->count(Job::State::Queued);
    const int done = queue->count(Job::State::Done);
    const int failed = queue->count(Job::State::Failed);

    QStringList parts;
    if (running > 0)
        parts << tr("%1 running").arg(running);
    if (waiting > 0)
        parts << tr("%1 waiting").arg(waiting);
    if (done > 0)
        parts << tr("%1 done").arg(done);
    if (failed > 0)
        parts << tr("%1 failed").arg(failed);

    QString text = parts.join(QStringLiteral(" · "));
    if (queue->isPaused() && waiting > 0)
        text += tr(" (paused)");
    return text;
}

QList<int> JobsPanel::selectedIds() const
{
    QList<int> ids;
    const QModelIndexList rows = m_view->selectionModel()->selectedRows();
    for (const QModelIndex& index : rows) {
        const int id = m_context.queue->idAt(index.row());
        if (id > 0)
            ids.append(id);
    }
    return ids;
}

void JobsPanel::refresh()
{
    syncPauseAction();
    m_summaryLabel->setText(summary());
    m_emptyHint->setVisible(m_context.queue->jobCount() == 0);
    updateActions();
}

void JobsPanel::syncPauseAction()
{
    const bool paused = m_context.queue->isPaused();
    if (m_pauseAction->isChecked() != paused)
        m_pauseAction->setChecked(paused);
}

void JobsPanel::updateActions()
{
    const JobQueue* queue = m_context.queue;
    const QList<int> ids = selectedIds();

    bool anyActive = false;
    bool anyRetryable = false;
    for (int id : ids) {
        const Job* job = queue->job(id);
        if (!job)
            continue;
        anyActive = anyActive || job->isActive();
        anyRetryable = anyRetryable || job->state == Job::State::Failed || job->state == Job::State::Cancelled;
    }
    const Job* single = ids.size() == 1 ? queue->job(ids.first()) : nullptr;
    const int active = queue->count(Job::State::Queued) + queue->count(Job::State::Running);

    m_cancelAction->setEnabled(anyActive);
    m_cancelAllAction->setEnabled(active > 0);
    m_retryAction->setEnabled(anyRetryable);
    m_removeAction->setEnabled(!ids.isEmpty());
    m_clearFinishedAction->setEnabled(queue->jobCount() > active);
    m_openFolderAction->setEnabled(single && !single->outputPath.isEmpty());
    m_logAction->setEnabled(single != nullptr);
    m_copyCommandAction->setEnabled(single != nullptr);
    m_openFileAction->setEnabled(single && single->state == Job::State::Done);
}

void JobsPanel::onJobChanged(int jobId)
{
    const Job* job = m_context.queue->job(jobId);
    if (job && job->state == Job::State::Running) {
        if (!m_running.contains(jobId)) {
            m_running.insert(jobId);
            // Follow the work, but never pull the view away from rows the user picked.
            if (!m_view->selectionModel()->hasSelection())
                m_view->scrollTo(m_context.queue->index(m_context.queue->rowOf(jobId), 0));
        }
    } else {
        m_running.remove(jobId);
    }
    refresh();
}

void JobsPanel::showContextMenu(const QPoint& position)
{
    // Not exec(): the queue keeps changing while the menu is open, and the
    // actions must stay live.
    auto* menu = new QMenu(m_view);
    menu->setObjectName(QStringLiteral("jobsContextMenu"));
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addAction(m_logAction);
    menu->addAction(m_copyCommandAction);
    menu->addSeparator();
    menu->addAction(m_openFileAction);
    menu->addAction(m_openFolderAction);
    menu->addSeparator();
    menu->addAction(m_cancelAction);
    menu->addAction(m_retryAction);
    menu->addAction(m_removeAction);
    menu->addSeparator();
    menu->addAction(m_pauseAction);
    menu->addAction(m_cancelAllAction);
    menu->addAction(m_clearFinishedAction);
    menu->popup(m_view->viewport()->mapToGlobal(position));
}

void JobsPanel::showLog(int jobId)
{
    if (!m_context.queue->job(jobId))
        return;
    // Closed log windows delete themselves and leave null pointers behind.
    m_logWindows.removeIf([](const auto& entry) { return entry.value().isNull(); });

    QWidget* window = m_logWindows.value(jobId);
    if (!window) {
        window = new JobLogDialog(m_context, jobId, this);
        m_logWindows.insert(jobId, window);
    }
    window->show();
    window->raise();
    window->activateWindow();
}

void JobsPanel::copyCommand(int jobId)
{
    const Job* job = m_context.queue->job(jobId);
    if (!job)
        return;
    QGuiApplication::clipboard()->setText(
        Commands::displayCommand(QStringLiteral("ffmpeg"), job->args, job->outputPath));
    emit statusMessage(tr("Command copied to the clipboard"));
}

bool JobsPanel::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_view->viewport() && event->type() == QEvent::Resize)
        m_emptyHint->setGeometry(m_view->viewport()->rect());
    return QWidget::eventFilter(watched, event);
}
