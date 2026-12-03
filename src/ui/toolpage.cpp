#include "ui/toolpage.h"

#include "core/appsettings.h"
#include "core/commands.h"
#include "core/jobqueue.h"
#include "core/outputnaming.h"
#include "core/toolchain.h"
#include "ui/uiutil.h"
#include "ui/widgets/commandpreview.h"

#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

ToolPage::ToolPage(const AppContext& context, QWidget* parent)
    : QWidget(parent)
    , m_context(context)
{
    // Queued, so a page is never updated half-way through the toolchain's own work.
    connect(m_context.toolchain, &Toolchain::changed, this, [this] {
        if (m_built)
            updateState();
    }, Qt::QueuedConnection);

    // Planned output names depend on the "replace existing files" preference.
    // Saving Preferences changes several settings in a row: refresh once.
    auto* settingsRefresh = new QTimer(this);
    settingsRefresh->setSingleShot(true);
    settingsRefresh->setInterval(0);
    connect(settingsRefresh, &QTimer::timeout, this, [this] {
        if (m_built)
            updateState();
    });
    connect(m_context.settings, &AppSettings::changed, settingsRefresh, qOverload<>(&QTimer::start));

    m_updateTimer = new QTimer(this);
    m_updateTimer->setSingleShot(true);
    m_updateTimer->setInterval(50);
    connect(m_updateTimer, &QTimer::timeout, this, [this] {
        if (m_built)
            updateState();
    });
}

void ToolPage::scheduleUpdate()
{
    // The plan on screen is out of date until updateState() runs.
    if (m_primaryButton)
        m_primaryButton->setEnabled(false);
    // Not restarted by later calls, so the page keeps up while results stream in.
    if (!m_updateTimer->isActive())
        m_updateTimer->start();
}

bool ToolPage::engineReady() const
{
    return m_context.toolchain->available();
}

QVBoxLayout* ToolPage::buildPage(QWidget* footerWidget)
{
    Q_ASSERT(!m_built);

    auto* heading = new QLabel(title(), this);
    QFont headingFont = heading->font();
    headingFont.setBold(true);
    if (headingFont.pointSizeF() > 0)
        headingFont.setPointSizeF(headingFont.pointSizeF() * 1.3);
    heading->setFont(headingFont);

    QLabel* subtitle = UiUtil::hintLabel(description(), this);

    auto* content = new QVBoxLayout;
    content->setContentsMargins(0, 0, 0, 0);

    m_commandPreview = new CommandPreview(this);

    m_primaryButton = new QPushButton(this);
    m_primaryButton->setObjectName(QStringLiteral("primaryButton"));
    m_primaryButton->setIcon(UiUtil::themeIcon({QStringLiteral("media-playback-start")}, QStyle::SP_MediaPlay));
    m_primaryButton->setMinimumWidth(170);
    m_primaryButton->setEnabled(false);

    auto* footer = new QHBoxLayout;
    footer->setContentsMargins(0, 0, 0, 0);
    m_footerWidget = footerWidget;
    if (footerWidget) {
        footerWidget->setParent(this);
        footer->addWidget(footerWidget, 1);
    } else {
        footer->addStretch(1);
    }
    footer->addWidget(m_primaryButton, 0, Qt::AlignBottom);

    auto* outer = new QVBoxLayout(this);
    outer->addWidget(heading);
    outer->addWidget(subtitle);
    outer->addSpacing(4);
    outer->addLayout(content, 1);
    outer->addWidget(m_commandPreview);
    outer->addLayout(footer);

    m_built = true;
    return content;
}

void ToolPage::showEvent(QShowEvent* event)
{
    // The first show comes after the subclass constructor has added its controls.
    if (m_built && !m_tabOrderDone) {
        m_tabOrderDone = true;
        moveFooterToEndOfTabOrder();
    }
    QWidget::showEvent(event);
}

void ToolPage::moveFooterToEndOfTabOrder()
{
    // The frame is built before the page's own controls, so Tab would reach
    // the command and the primary button before any input. Footer parts in
    // the order they appear: the command, the output row, the button.
    const auto footerPart = [this](QWidget* widget) {
        if (m_commandPreview->isAncestorOf(widget))
            return 1;
        if (m_footerWidget && m_footerWidget->isAncestorOf(widget))
            return 2;
        return widget == m_primaryButton ? 3 : 0;
    };
    QList<QWidget*> footer;
    QWidget* last = nullptr;
    for (QWidget* widget = nextInFocusChain(); widget != this; widget = widget->nextInFocusChain()) {
        if (!isAncestorOf(widget) || !(widget->focusPolicy() & Qt::TabFocus) || widget->focusProxy())
            continue;
        if (footerPart(widget) > 0)
            footer << widget;
        else
            last = widget;
    }
    std::stable_sort(footer.begin(), footer.end(),
                     [&footerPart](QWidget* a, QWidget* b) { return footerPart(a) < footerPart(b); });
    for (QWidget* widget : std::as_const(footer)) {
        if (last)
            setTabOrder(last, widget);
        last = widget;
    }
}

CommandResult ToolPage::checkedByFfmpeg(CommandResult result) const
{
    if (result.ok()) {
        const QString missing = m_context.toolchain->missingFor(result.args);
        if (!missing.isEmpty()) {
            result.error = missing;
            result.args.clear();
        }
    }
    return result;
}

Job ToolPage::makeJob(const CommandResult& result, const QStringList& inputs, const QString& outputPath) const
{
    Job job;
    job.tool = title();
    job.title = QFileInfo(outputPath).fileName();
    job.inputs = inputs;
    job.outputPath = outputPath;
    job.args = result.args;
    job.duration = result.duration;
    return job;
}

int ToolPage::submit(Job job)
{
    if (job.tool.isEmpty())
        job.tool = title();
    const QString name = job.title;
    const int id = m_context.queue->add(std::move(job));
    emit statusMessage(tr("Added to the queue: %1").arg(name));
    return id;
}

bool ToolPage::confirmOutput(Job& job)
{
    job.overwrite = false;
    if (job.outputPath.isEmpty()) {
        QMessageBox::information(this, title(), tr("Choose where to save the result first."));
        return false;
    }
    for (const QString& input : job.inputs) {
        if (OutputNaming::sameFile(input, job.outputPath)) {
            QMessageBox::warning(this, title(),
                                 tr("The result can't be saved over its own source file. Choose a different name."));
            return false;
        }
    }

    const QSet<QString> busy = m_context.queue->busyFiles();
    const bool inUse = busy.contains(OutputNaming::fileIdentity(job.outputPath));
    if (!QFileInfo::exists(job.outputPath)) {
        // Free on disk; only step aside for a job that is already queued for this name.
        if (inUse) {
            job.outputPath = OutputNaming::uniquePath(job.outputPath, busy);
            job.title = QFileInfo(job.outputPath).fileName();
        }
        return true;
    }

    QMessageBox box(QMessageBox::Question, title(),
                    tr("\"%1\" already exists.").arg(QFileInfo(job.outputPath).fileName()),
                    QMessageBox::NoButton, this);
    box.setInformativeText(inUse
        ? tr("A job in the queue is using this file, so it can't be replaced now. "
             "Keeping both adds a number to the new file's name.")
        : tr("Replace it, or keep both? Keeping both adds a number to the new file's name."));
    QPushButton* replaceButton = inUse ? nullptr : box.addButton(tr("Replace"), QMessageBox::DestructiveRole);
    QPushButton* keepButton = box.addButton(tr("Keep both"), QMessageBox::AcceptRole);
    box.addButton(QMessageBox::Cancel);
    box.setDefaultButton(keepButton);
    box.exec();

    if (replaceButton && box.clickedButton() == replaceButton) {
        job.overwrite = true;
        return true;
    }
    if (box.clickedButton() == keepButton) {
        job.outputPath = OutputNaming::uniquePath(job.outputPath, busy);
        job.title = QFileInfo(job.outputPath).fileName();
        return true;
    }
    return false;
}

QSet<QString> ToolPage::protectedFiles(const QStringList& batchInputs) const
{
    QSet<QString> files = m_context.queue->busyFiles();
    for (const QString& input : batchInputs)
        files.insert(OutputNaming::fileIdentity(input));
    return files;
}

QString ToolPage::planBatchOutput(const QString& inputPath, const QString& folder, const QString& extension,
                                  QSet<QString>& taken) const
{
    QString path = OutputNaming::buildPath(inputPath, folder, QString(), extension);
    const bool replaceExisting = m_context.settings->overwriteExisting();
    if (taken.contains(OutputNaming::fileIdentity(path)) || (!replaceExisting && QFileInfo::exists(path)))
        path = OutputNaming::uniquePath(path, taken);   // also skips files that exist on disk

    taken.insert(OutputNaming::fileIdentity(path));
    return path;
}
