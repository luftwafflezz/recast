#include "ui/pages/mergepage.h"

#include "core/appsettings.h"
#include "core/outputnaming.h"
#include "core/timefmt.h"
#include "ui/toolicons.h"
#include "ui/uiutil.h"
#include "ui/widgets/commandpreview.h"
#include "ui/widgets/filelistwidget.h"
#include "ui/widgets/outputpicker.h"

#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QTemporaryFile>
#include <QVBoxLayout>

MergePage::MergePage(const AppContext& context, QWidget* parent)
    : ToolPage(context, parent)
{
    m_output = new OutputPicker(context);
    QVBoxLayout* content = buildPage(m_output);

    m_files = new FileListWidget(context.prober, this);
    m_files->setObjectName(QStringLiteral("fileList"));
    m_files->setAllowDuplicates(true);   // the same clip may be wanted twice
    m_files->setEmptyHint(tr("Drop two or more files here, or click Add files…\nThey are joined in the order listed."));
    QWidget* toolbar = m_files->createToolbar(FileListWidget::AddFilesButton | FileListWidget::RemoveButton
                                                  | FileListWidget::MoveUpButton | FileListWidget::MoveDownButton
                                                  | FileListWidget::ClearButton,
                                              context.settings, this);

    m_fastMode = new QRadioButton(tr("Fast: &no re-encoding"), this);
    m_fastMode->setObjectName(QStringLiteral("fastModeRadio"));
    m_fastMode->setToolTip(tr("Instant and lossless, but only works when every file has the same "
                              "format, size and frame rate."));
    m_fastMode->setChecked(true);
    m_reencodeMode = new QRadioButton(tr("&Re-encode: works with any mix"), this);
    m_reencodeMode->setObjectName(QStringLiteral("reencodeModeRadio"));
    m_reencodeMode->setToolTip(tr("Every clip is fitted to the first file's frame size and frame rate, "
                                  "and the sound is brought to one format. Takes longer."));

    m_quality = new QComboBox(this);
    m_quality->setObjectName(QStringLiteral("qualityCombo"));
    m_quality->addItem(tr("High quality"), 0);
    m_quality->addItem(tr("Balanced"), 1);
    m_quality->addItem(tr("Small file"), 2);
    m_quality->setCurrentIndex(1);

    m_checkIcon = new QLabel(this);
    m_checkText = new QLabel(this);
    m_checkText->setObjectName(QStringLiteral("compatibilityLabel"));
    m_checkText->setWordWrap(true);

    auto* modeRow = new QHBoxLayout;
    modeRow->setContentsMargins(0, 0, 0, 0);
    modeRow->addWidget(m_fastMode);
    modeRow->addWidget(m_reencodeMode);
    modeRow->addSpacing(12);
    modeRow->addWidget(m_quality);
    modeRow->addStretch(1);

    auto* checkRow = new QHBoxLayout;
    checkRow->setContentsMargins(0, 0, 0, 0);
    checkRow->addWidget(m_checkIcon, 0, Qt::AlignTop);
    checkRow->addWidget(m_checkText, 1);

    content->addWidget(toolbar);
    content->addWidget(m_files, 1);
    content->addLayout(modeRow);
    content->addLayout(checkRow);

    connect(m_files, &FileListWidget::filesChanged, this, &MergePage::onFilesChanged);
    connect(m_fastMode, &QRadioButton::toggled, this, [this] {
        suggestOutput();
        updateState();
    });
    connect(m_quality, &QComboBox::currentIndexChanged, this, &MergePage::updateState);
    connect(m_output, &OutputPicker::pathChanged, this, &MergePage::updateState);
    connect(primaryButton(), &QPushButton::clicked, this, &MergePage::queueJob);

    updateState();
}

QString MergePage::title() const
{
    return tr("Merge");
}

QString MergePage::description() const
{
    return tr("Join several files end to end into one.");
}

QIcon MergePage::icon() const
{
    return UiUtil::themeIcon({QStringLiteral("merge"), QStringLiteral("list-add")}, ToolIcons::icon(ToolIcons::Tool::Merge));
}

void MergePage::addFiles(const QStringList& paths)
{
    m_files->addPaths(paths);
}

void MergePage::saveState()
{
    ctx().settings->setValue(QStringLiteral("merge/quality"), m_quality->currentData().toInt());
}

void MergePage::restoreState()
{
    const int index = m_quality->findData(ctx().settings->value(QStringLiteral("merge/quality"), 1).toInt());
    m_quality->setCurrentIndex(index >= 0 ? index : 1);
}

MergeOptions MergePage::options() const
{
    MergeOptions options;
    options.reencode = m_reencodeMode->isChecked();
    options.quality = m_quality->currentData().toInt();
    return options;
}

void MergePage::setOptions(const MergeOptions& options)
{
    m_reencodeMode->setChecked(options.reencode);
    m_fastMode->setChecked(!options.reencode);
    const int index = m_quality->findData(options.quality);
    m_quality->setCurrentIndex(index >= 0 ? index : 1);
    updateState();
}

QString MergePage::outputPath() const
{
    return m_output->path();
}

void MergePage::setOutputPath(const QString& path)
{
    m_output->setPath(path);
}

void MergePage::onFilesChanged()
{
    const QList<MediaInfo> media = m_files->readyMedia();
    if (!m_files->isProbing() && media.size() >= 2 && media.size() == m_files->fileCount()) {
        // Follow the files: select the mode that will work for this list.
        // The user can still choose the other one afterwards.
        const bool compatible = Commands::mergeCheck(media).compatible;
        (compatible ? m_fastMode : m_reencodeMode)->setChecked(true);
    }
    suggestOutput();
    updateState();
}

void MergePage::suggestOutput()
{
    const QList<MediaInfo> media = m_files->readyMedia();
    if (media.isEmpty()) {
        if (m_files->fileCount() == 0) {
            m_output->clear();
            m_suggestedFor.clear();
        }
        return;
    }
    const QString extension = Commands::mergeExtension(media, options());
    const QString key = media.first().path + QLatin1Char('|') + extension;
    if (key == m_suggestedFor)
        return;
    m_suggestedFor = key;
    // A name the user typed stays; only a proposed one follows the list.
    m_output->propose(OutputNaming::buildPath(media.first().path, QString(), QStringLiteral("-merged"), extension));
}

void MergePage::updateState()
{
    m_quality->setEnabled(m_reencodeMode->isChecked());

    const QList<MediaInfo> media = m_files->readyMedia();
    const int count = m_files->fileCount();
    const bool allReady = !m_files->isProbing() && media.size() == count;

    // One line that says whether the fast way is possible, and why not if not.
    QString checkText;
    bool warning = false;
    if (allReady && media.size() >= 2) {
        double total = 0;
        for (const MediaInfo& info : media)
            total += info.duration;
        const MergeCheck check = Commands::mergeCheck(media);
        if (check.compatible) {
            checkText = tr("These files match, so they can be joined without re-encoding. Total length %1.")
                            .arg(TimeFmt::clock(total));
        } else if (m_reencodeMode->isChecked()) {
            checkText = tr("%1, so the files are re-encoded to match the first one. Total length %2.")
                            .arg(check.reason, TimeFmt::clock(total));
        } else {
            checkText = tr("%1. Joined without re-encoding, the result will probably not play correctly: "
                           "choose Re-encode.").arg(check.reason);
            warning = true;
        }
    }
    m_checkText->setText(checkText);
    m_checkText->setVisible(!checkText.isEmpty());
    m_checkIcon->setVisible(!checkText.isEmpty());
    if (!checkText.isEmpty()) {
        const QIcon icon = warning
            ? UiUtil::themeIcon({QStringLiteral("dialog-warning")}, QStyle::SP_MessageBoxWarning)
            : UiUtil::themeIcon({QStringLiteral("dialog-information")}, QStyle::SP_MessageBoxInformation);
        const int size = style()->pixelMetric(QStyle::PM_SmallIconSize, nullptr, this);
        m_checkIcon->setPixmap(icon.pixmap(size, size));
    }

    primaryButton()->setText(count >= 2 ? tr("Merge %1 files").arg(count) : tr("Merge"));
    primaryButton()->setEnabled(false);

    if (count < 2) {
        commandPreview()->setPlaceholder(tr("Add two or more files to join."));
        return;
    }
    if (!allReady) {
        if (m_files->isProbing())
            commandPreview()->setPlaceholder(tr("Reading the files…"));
        else
            commandPreview()->setProblem(tr("One of the files can't be read. Remove it to continue."));
        return;
    }

    const MergeOptions current = options();
    CommandResult result = checkedByFfmpeg(Commands::merge(media, current, Commands::mergeExtension(media, current),
                                                           QStringLiteral("files.txt")));
    if (result.ok() && !current.reencode)
        result.notes << tr("files.txt stands for a list of the %1 files, written when the job is queued.").arg(count);
    commandPreview()->showResult(result, outputPath());
    primaryButton()->setEnabled(engineReady() && result.ok() && !outputPath().isEmpty());
}

void MergePage::queueJob()
{
    const QList<MediaInfo> media = m_files->readyMedia();
    if (media.size() < 2 || media.size() != m_files->fileCount())
        return;
    const MergeOptions current = options();
    QStringList paths;
    for (const MediaInfo& info : media)
        paths << info.path;

    // Joining without re-encoding reads its inputs from a list file, which
    // the queue deletes again once the job leaves it.
    QString listPath;
    if (!current.reencode) {
        QTemporaryFile list(QDir::temp().filePath(QStringLiteral("recast-merge-XXXXXX.txt")));
        list.setAutoRemove(false);
        if (!list.open()) {
            QMessageBox::warning(this, title(), tr("The list of files could not be written to the temporary folder."));
            return;
        }
        list.write(Commands::concatList(paths).toUtf8());
        list.close();
        listPath = list.fileName();
    }

    const CommandResult result =
        checkedByFfmpeg(Commands::merge(media, current, Commands::mergeExtension(media, current), listPath));
    Job job = makeJob(result, paths, outputPath());
    if (!listPath.isEmpty())
        job.tempFiles << listPath;
    if (!result.ok() || !confirmOutput(job)) {
        if (!listPath.isEmpty())
            QFile::remove(listPath);
        return;
    }
    submit(job);
    m_files->clearFiles();   // the work now lives in the queue below
}
