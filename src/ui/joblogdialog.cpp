#include "ui/joblogdialog.h"

#include "core/commands.h"
#include "core/jobqueue.h"
#include "ui/uiutil.h"

#include <QClipboard>
#include <QDialogButtonBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QTextCursor>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

constexpr int kMaxLogBlocks = 20000;

QLabel* sectionLabel(const QString& text, QWidget* buddy, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    label->setBuddy(buddy);
    return label;
}

} // namespace

JobLogDialog::JobLogDialog(const AppContext& context, int jobId, QWidget* parent)
    : QDialog(parent)
    , m_context(context)
    , m_jobId(jobId)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setModal(false);

    const JobQueue* queue = m_context.queue;
    const Job* job = queue->job(m_jobId);
    setWindowTitle(job ? tr("Job: %1").arg(job->title) : tr("Job"));
    if (job)
        m_outputPath = job->outputPath;

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("statusLabel"));
    m_statusLabel->setWordWrap(true);
    m_statusLabel->setTextFormat(Qt::PlainText);
    m_statusLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);

    m_commandEdit = new QPlainTextEdit(this);
    m_commandEdit->setObjectName(QStringLiteral("commandText"));
    m_commandEdit->setReadOnly(true);
    m_commandEdit->setFont(UiUtil::monospaceFont());
    m_commandEdit->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    m_commandEdit->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    m_commandEdit->setTabChangesFocus(true);
    // Three lines; a longer command scrolls.
    UiUtil::fitToLines(m_commandEdit, 3);
    if (job)
        m_commandEdit->setPlainText(Commands::displayCommand(QStringLiteral("ffmpeg"), job->args, job->outputPath));

    auto* copyCommand = new QToolButton(this);
    copyCommand->setObjectName(QStringLiteral("copyCommandButton"));
    copyCommand->setText(tr("Copy"));
    copyCommand->setIcon(UiUtil::themeIcon({QStringLiteral("edit-copy")}, QStyle::SP_FileDialogDetailedView));
    copyCommand->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    copyCommand->setAutoRaise(true);
    copyCommand->setToolTip(tr("Copy the command to the clipboard"));
    connect(copyCommand, &QToolButton::clicked, this,
            [this] { QGuiApplication::clipboard()->setText(m_commandEdit->toPlainText()); });

    m_logEdit = new QPlainTextEdit(this);
    m_logEdit->setObjectName(QStringLiteral("logText"));
    m_logEdit->setReadOnly(true);
    m_logEdit->setFont(UiUtil::monospaceFont());
    m_logEdit->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_logEdit->setMaximumBlockCount(kMaxLogBlocks);
    m_logEdit->setTabChangesFocus(true);
    m_logEdit->setPlaceholderText(tr("FFmpeg has not written anything yet."));
    if (job)
        m_logEdit->setPlainText(job->log);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    QPushButton* copyLog = buttons->addButton(tr("Copy &log"), QDialogButtonBox::ActionRole);
    copyLog->setObjectName(QStringLiteral("copyLogButton"));
    copyLog->setIcon(UiUtil::themeIcon({QStringLiteral("edit-copy")}, QStyle::SP_FileDialogDetailedView));
    copyLog->setToolTip(tr("Copy the whole log to the clipboard"));
    copyLog->setAutoDefault(false);
    connect(copyLog, &QPushButton::clicked, this,
            [this] { QGuiApplication::clipboard()->setText(m_logEdit->toPlainText()); });

    QPushButton* openFolder = buttons->addButton(tr("Open &folder"), QDialogButtonBox::ActionRole);
    openFolder->setObjectName(QStringLiteral("openFolderButton"));
    openFolder->setIcon(UiUtil::themeIcon({QStringLiteral("folder-open")}, QStyle::SP_DirOpenIcon));
    openFolder->setToolTip(tr("Open the folder that contains the result"));
    openFolder->setAutoDefault(false);
    openFolder->setEnabled(!m_outputPath.isEmpty());
    connect(openFolder, &QPushButton::clicked, this, [this] { UiUtil::showInFolder(m_outputPath); });

    QPushButton* close = buttons->button(QDialogButtonBox::Close);
    close->setObjectName(QStringLiteral("closeButton"));
    close->setDefault(true);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* commandHeader = new QHBoxLayout;
    commandHeader->setContentsMargins(0, 0, 0, 0);
    commandHeader->addWidget(sectionLabel(tr("Comma&nd"), m_commandEdit, this));
    commandHeader->addStretch(1);
    commandHeader->addWidget(copyCommand);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(m_statusLabel);
    layout->addSpacing(4);
    layout->addLayout(commandHeader);
    layout->addWidget(m_commandEdit);
    layout->addSpacing(4);
    layout->addWidget(sectionLabel(tr("L&og"), m_logEdit, this));
    layout->addWidget(m_logEdit, 1);
    layout->addWidget(buttons);

    resize(760, 520);

    if (job) {
        connect(queue, &JobQueue::jobChanged, this, [this](int id) {
            if (id == m_jobId)
                onJobChanged();
        });
        connect(queue, &JobQueue::logAppended, this, [this](int id, const QString& text) {
            if (id == m_jobId)
                appendLog(text);
        });
        // Pausing the queue changes a waiting job's Details text without a jobChanged.
        connect(queue, &JobQueue::activityChanged, this, &JobLogDialog::refreshStatus);
        connect(queue, &QAbstractItemModel::rowsRemoved, this, &JobLogDialog::onRowsRemoved);
        connect(queue, &QAbstractItemModel::modelReset, this, &JobLogDialog::onRowsRemoved);
    } else {
        m_removed = true;
    }
    refreshStatus();

    // Open at the newest output, like a terminal.
    m_logEdit->verticalScrollBar()->setValue(m_logEdit->verticalScrollBar()->maximum());
    close->setFocus();
}

void JobLogDialog::refreshStatus()
{
    const JobQueue* queue = m_context.queue;
    const Job* job = m_removed ? nullptr : queue->job(m_jobId);
    if (!job) {
        m_statusLabel->setText(tr("This job was removed from the queue. The log below is no longer updated."));
        return;
    }

    QString state;
    switch (job->state) {
    case Job::State::Queued: state = tr("Waiting"); break;
    case Job::State::Running:
        state = job->progress < 0 ? tr("Running") : tr("Running, %1%").arg(int(job->progress * 100));
        break;
    case Job::State::Done: state = tr("Done"); break;
    case Job::State::Failed: state = tr("Failed"); break;
    case Job::State::Cancelled: state = tr("Cancelled"); break;
    }
    const QString details =
        queue->index(queue->rowOf(m_jobId), JobQueue::DetailsColumn).data(Qt::DisplayRole).toString();
    // Concatenated, not arg(): the details can be an error message quoting a file name.
    const QString text = details.isEmpty() ? state : state + QStringLiteral(" — ") + details;
    if (text != m_statusLabel->text())
        m_statusLabel->setText(text);
}

void JobLogDialog::onJobChanged()
{
    const Job* job = m_removed ? nullptr : m_context.queue->job(m_jobId);
    if (!job)
        return;
    // A finished job may have been given a numbered name next to an existing file.
    m_outputPath = job->outputPath;
    // A retry starts over with an empty log.
    if (job->state == Job::State::Queued && job->log.isEmpty() && !m_logEdit->document()->isEmpty())
        m_logEdit->clear();
    refreshStatus();
}

void JobLogDialog::appendLog(const QString& text)
{
    if (m_removed || text.isEmpty())
        return;
    QScrollBar* bar = m_logEdit->verticalScrollBar();
    // Follow the output only if the reader is already at the end.
    const bool atEnd = bar->value() >= bar->maximum();

    // Not appendPlainText(): chunks arrive mid-line and must not each start a new paragraph.
    QTextCursor cursor(m_logEdit->document());
    cursor.movePosition(QTextCursor::End);
    cursor.insertText(text);

    if (atEnd)
        bar->setValue(bar->maximum());
}

void JobLogDialog::onRowsRemoved()
{
    if (m_removed || m_context.queue->job(m_jobId))
        return;
    m_removed = true;
    m_context.queue->disconnect(this);
    refreshStatus();
}
