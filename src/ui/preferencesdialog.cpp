#include "ui/preferencesdialog.h"

#include "core/appsettings.h"
#include "core/toolchain.h"
#include "ui/uiutil.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QStandardPaths>
#include <QVBoxLayout>

namespace {

constexpr int kMaxParallelChoice = 4;

bool isRunnable(const QString& path)
{
    const QFileInfo info(path);
    return info.isFile() && info.isExecutable();
}

} // namespace

PreferencesDialog::PreferencesDialog(const AppContext& context, QWidget* parent)
    : QDialog(parent)
    , m_context(context)
{
    setWindowTitle(tr("Preferences"));
    const AppSettings* settings = m_context.settings;

    // --- FFmpeg ---
    auto* toolsGroup = new QGroupBox(tr("FFmpeg"), this);

    m_ffmpegEdit = new QLineEdit(settings->ffmpegPath(), toolsGroup);
    m_ffmpegEdit->setObjectName(QStringLiteral("ffmpegPathEdit"));
    m_ffmpegEdit->setClearButtonEnabled(true);
    m_ffmpegEdit->setToolTip(tr("Location of the ffmpeg program. Leave empty to find it automatically."));
    auto* ffmpegLabel = new QLabel(tr("ff&mpeg:"), toolsGroup);
    ffmpegLabel->setBuddy(m_ffmpegEdit);
    auto* ffmpegBrowse = new QPushButton(tr("Browse…"), toolsGroup);
    ffmpegBrowse->setObjectName(QStringLiteral("ffmpegBrowseButton"));
    ffmpegBrowse->setIcon(UiUtil::themeIcon({QStringLiteral("document-open")}, QStyle::SP_DialogOpenButton));
    ffmpegBrowse->setToolTip(tr("Choose the ffmpeg program"));
    ffmpegBrowse->setAutoDefault(false);
    connect(ffmpegBrowse, &QPushButton::clicked, this, [this] { browse(m_ffmpegEdit, QStringLiteral("ffmpeg")); });

    m_ffprobeEdit = new QLineEdit(settings->ffprobePath(), toolsGroup);
    m_ffprobeEdit->setObjectName(QStringLiteral("ffprobePathEdit"));
    m_ffprobeEdit->setClearButtonEnabled(true);
    m_ffprobeEdit->setToolTip(tr("Location of the ffprobe program, which reads the details of media files. "
                                 "Leave empty to find it automatically."));
    auto* ffprobeLabel = new QLabel(tr("ff&probe:"), toolsGroup);
    ffprobeLabel->setBuddy(m_ffprobeEdit);
    auto* ffprobeBrowse = new QPushButton(tr("Browse…"), toolsGroup);
    ffprobeBrowse->setObjectName(QStringLiteral("ffprobeBrowseButton"));
    ffprobeBrowse->setIcon(UiUtil::themeIcon({QStringLiteral("document-open")}, QStyle::SP_DialogOpenButton));
    ffprobeBrowse->setToolTip(tr("Choose the ffprobe program"));
    ffprobeBrowse->setAutoDefault(false);
    connect(ffprobeBrowse, &QPushButton::clicked, this,
            [this] { browse(m_ffprobeEdit, QStringLiteral("ffprobe")); });

    // ffprobe is looked for next to a hand-picked ffmpeg first.
    connect(m_ffmpegEdit, &QLineEdit::textChanged, this, &PreferencesDialog::updatePlaceholders);

    m_toolStatusIcon = new QLabel(toolsGroup);
    m_toolStatus = new QLabel(toolsGroup);
    m_toolStatus->setObjectName(QStringLiteral("toolStatusLabel"));
    m_toolStatus->setWordWrap(true);
    m_toolStatus->setTextFormat(Qt::PlainText);
    m_toolStatus->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto* statusRow = new QHBoxLayout;
    statusRow->setContentsMargins(0, 0, 0, 0);
    statusRow->addWidget(m_toolStatusIcon, 0, Qt::AlignTop);
    statusRow->addWidget(m_toolStatus, 1);

    auto* toolsGrid = new QGridLayout;
    toolsGrid->addWidget(ffmpegLabel, 0, 0);
    toolsGrid->addWidget(m_ffmpegEdit, 0, 1);
    toolsGrid->addWidget(ffmpegBrowse, 0, 2);
    toolsGrid->addWidget(ffprobeLabel, 1, 0);
    toolsGrid->addWidget(m_ffprobeEdit, 1, 1);
    toolsGrid->addWidget(ffprobeBrowse, 1, 2);
    toolsGrid->setColumnStretch(1, 1);

    // Below the grid rather than in it: a wrapped label inside a grid cell does not get its full height.
    auto* toolsLayout = new QVBoxLayout(toolsGroup);
    toolsLayout->addLayout(toolsGrid);
    toolsLayout->addLayout(statusRow);
    toolsLayout->addWidget(UiUtil::hintLabel(tr("Leave a field empty to find the program automatically. "
                                                "Changes take effect when you press OK."), toolsGroup));

    // --- Queue ---
    auto* queueGroup = new QGroupBox(tr("Queue"), this);

    m_parallelSpin = new QSpinBox(queueGroup);
    m_parallelSpin->setObjectName(QStringLiteral("parallelSpin"));
    m_parallelSpin->setRange(1, kMaxParallelChoice);
    m_parallelSpin->setValue(settings->maxParallelJobs());
    m_parallelSpin->setToolTip(tr("How many jobs from the queue run side by side"));
    auto* parallelLabel = new QLabel(tr("&Jobs at the same time:"), queueGroup);
    parallelLabel->setBuddy(m_parallelSpin);
    auto* parallelRow = new QHBoxLayout;
    parallelRow->setContentsMargins(0, 0, 0, 0);
    parallelRow->addWidget(parallelLabel);
    parallelRow->addWidget(m_parallelSpin);
    parallelRow->addStretch(1);

    m_lowPriorityCheck = new QCheckBox(tr("Run FFmpeg at &low priority"), queueGroup);
    m_lowPriorityCheck->setObjectName(QStringLiteral("lowPriorityCheck"));
    m_lowPriorityCheck->setChecked(settings->lowPriority());
    m_lowPriorityCheck->setToolTip(tr("Keeps the computer responsive during encoding"));
#ifndef Q_OS_UNIX
    m_lowPriorityCheck->setEnabled(false);
#endif

    auto* queueLayout = new QVBoxLayout(queueGroup);
    queueLayout->addLayout(parallelRow);
    queueLayout->addWidget(UiUtil::hintLabel(
        tr("FFmpeg already uses every CPU core for a single job, so more than one mainly helps "
           "with hardware encoders or many small files."), queueGroup));
    queueLayout->addWidget(m_lowPriorityCheck);

    // --- Existing files ---
    auto* existingGroup = new QGroupBox(tr("Existing files"), this);

    m_existingCombo = new QComboBox(existingGroup);
    m_existingCombo->setObjectName(QStringLiteral("existingCombo"));
    m_existingCombo->addItem(tr("Keep both (add a number to the new name)"), false);
    m_existingCombo->addItem(tr("Replace the existing file"), true);
    m_existingCombo->setCurrentIndex(m_existingCombo->findData(settings->overwriteExisting()));
    auto* existingLabel = new QLabel(tr("When a batch result already &exists:"), existingGroup);
    existingLabel->setBuddy(m_existingCombo);
    auto* existingRow = new QHBoxLayout;
    existingRow->setContentsMargins(0, 0, 0, 0);
    existingRow->addWidget(existingLabel);
    existingRow->addWidget(m_existingCombo, 1);

    auto* existingLayout = new QVBoxLayout(existingGroup);
    existingLayout->addLayout(existingRow);
    existingLayout->addWidget(UiUtil::hintLabel(
        tr("Applies to Convert and Extract Audio. Tools that make a single file always ask before replacing it."),
        existingGroup));

    // --- Hardware encoders ---
    auto* hardwareGroup = new QGroupBox(tr("Hardware encoders"), this);

    m_hardwareLabel = new QLabel(hardwareGroup);
    m_hardwareLabel->setObjectName(QStringLiteral("hardwareLabel"));
    m_hardwareLabel->setTextFormat(Qt::PlainText);
    m_hardwareLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_hardwareLabel->setToolTip(tr("Encoders that use the graphics card. Each one was tried with a short "
                                   "test encode, so only those that really work are listed."));
    m_testButton = new QPushButton(tr("&Test again"), hardwareGroup);
    m_testButton->setObjectName(QStringLiteral("testHardwareButton"));
    m_testButton->setIcon(UiUtil::themeIcon({QStringLiteral("view-refresh")}, QStyle::SP_BrowserReload));
    m_testButton->setToolTip(tr("Look for FFmpeg and try the hardware encoders again"));
    m_testButton->setAutoDefault(false);
    connect(m_testButton, &QPushButton::clicked, this, [this] { m_context.toolchain->detect(); });

    auto* hardwareLayout = new QHBoxLayout(hardwareGroup);
    hardwareLayout->addWidget(m_hardwareLabel, 1, Qt::AlignTop);
    hardwareLayout->addWidget(m_testButton, 0, Qt::AlignTop);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->setObjectName(QStringLiteral("buttonBox"));
    connect(buttons, &QDialogButtonBox::accepted, this, &PreferencesDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(toolsGroup);
    layout->addWidget(queueGroup);
    layout->addWidget(existingGroup);
    layout->addWidget(hardwareGroup);
    layout->addStretch(1);
    layout->addWidget(buttons);

    setTabOrder(m_ffmpegEdit, ffmpegBrowse);
    setTabOrder(ffmpegBrowse, m_ffprobeEdit);
    setTabOrder(m_ffprobeEdit, ffprobeBrowse);
    setTabOrder(ffprobeBrowse, m_parallelSpin);
    setTabOrder(m_parallelSpin, m_lowPriorityCheck);
    setTabOrder(m_lowPriorityCheck, m_existingCombo);
    setTabOrder(m_existingCombo, m_testButton);
    setTabOrder(m_testButton, buttons);

    connect(m_context.toolchain, &Toolchain::changed, this, &PreferencesDialog::refreshToolStatus);
    updatePlaceholders();
    refreshToolStatus();

    // Wide enough that the explanations wrap into two lines rather than five.
    // Only the starting size: an explicit minimum width would replace the
    // layout's own, which is wider with large fonts.
    const int width = qMax(540, minimumSizeHint().width());
    resize(width, qMax(sizeHint().height(), layout->totalHeightForWidth(width)));
}

void PreferencesDialog::updatePlaceholders()
{
    const auto describe = [](const QString& found) {
        return found.isEmpty() ? tr("Not found automatically")
                               : tr("Automatic: %1").arg(QDir::toNativeSeparators(found));
    };
    m_ffmpegEdit->setPlaceholderText(describe(Toolchain::findTool(QStringLiteral("ffmpeg"))));

    // Same rule as the engine: an ffprobe beside a hand-picked ffmpeg wins over PATH.
    QString ffprobe;
    const QString customFfmpeg = m_ffmpegEdit->text().trimmed();
    if (!customFfmpeg.isEmpty() && isRunnable(customFfmpeg)) {
        ffprobe = QStandardPaths::findExecutable(QStringLiteral("ffprobe"),
                                                 {QFileInfo(customFfmpeg).absolutePath()});
    }
    if (ffprobe.isEmpty())
        ffprobe = Toolchain::findTool(QStringLiteral("ffprobe"));
    m_ffprobeEdit->setPlaceholderText(describe(ffprobe));
}

void PreferencesDialog::refreshToolStatus()
{
    const Toolchain* toolchain = m_context.toolchain;
    const bool available = toolchain->available();
    // Two arguments in one call: the path is not searched for the version's placeholder.
    m_toolStatus->setText(available
        ? tr("FFmpeg %1 at %2").arg(toolchain->version(), QDir::toNativeSeparators(toolchain->ffmpeg()))
        : toolchain->problem());

    const QIcon icon = available
        ? UiUtil::themeIcon({QStringLiteral("dialog-ok-apply"), QStringLiteral("emblem-ok-symbolic")},
                            QStyle::SP_DialogApplyButton)
        : UiUtil::themeIcon({QStringLiteral("dialog-warning")}, QStyle::SP_MessageBoxWarning);
    const int size = style()->pixelMetric(QStyle::PM_SmallIconSize, nullptr, this);
    m_toolStatusIcon->setPixmap(icon.pixmap(size, size));

    m_hardwareLabel->setText(toolchain->hardwareSummary());
    // A second test while one is running would only restart it.
    m_testButton->setEnabled(toolchain->hardwareProbeFinished());
}

void PreferencesDialog::browse(QLineEdit* edit, const QString& program)
{
    QString start = edit->text().trimmed();
    if (start.isEmpty())
        start = QStandardPaths::findExecutable(program);
    if (start.isEmpty())
        start = QDir::homePath();
    const QString file = QFileDialog::getOpenFileName(this, tr("Choose the %1 program").arg(program), start);
    if (!file.isEmpty())
        edit->setText(QDir::toNativeSeparators(file));
}

bool PreferencesDialog::checkProgram(QLineEdit* edit)
{
    const QString path = edit->text().trimmed();
    if (path.isEmpty() || isRunnable(path))
        return true;
    QMessageBox::warning(this, tr("Preferences"),
                         tr("\"%1\" is not a program that can be run.\n\n"
                            "Choose the right file, or leave the field empty to find it automatically.")
                             .arg(QDir::toNativeSeparators(path)));
    edit->setFocus();
    edit->selectAll();
    return false;
}

void PreferencesDialog::accept()
{
    if (!checkProgram(m_ffmpegEdit) || !checkProgram(m_ffprobeEdit))
        return;

    AppSettings* settings = m_context.settings;
    settings->setFfmpegPath(m_ffmpegEdit->text().trimmed());
    settings->setFfprobePath(m_ffprobeEdit->text().trimmed());
    settings->setMaxParallelJobs(m_parallelSpin->value());
    settings->setLowPriority(m_lowPriorityCheck->isChecked());
    settings->setOverwriteExisting(m_existingCombo->currentData().toBool());
    QDialog::accept();
}
