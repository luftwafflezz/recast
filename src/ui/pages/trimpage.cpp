#include "ui/pages/trimpage.h"

#include "core/appsettings.h"
#include "core/outputnaming.h"
#include "ui/toolicons.h"
#include "ui/uiutil.h"
#include "ui/widgets/cliprangewidget.h"
#include "ui/widgets/commandpreview.h"
#include "ui/widgets/outputpicker.h"
#include "ui/widgets/sourcepicker.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

TrimPage::TrimPage(const AppContext& context, QWidget* parent)
    : ToolPage(context, parent)
{
    m_output = new OutputPicker(context);
    QVBoxLayout* content = buildPage(m_output);

    m_source = new SourcePicker(context, this);
    m_range = new ClipRangeWidget(context.toolchain, this);

    m_fastMode = new QRadioButton(tr("Fast: &no re-encoding"), this);
    m_fastMode->setObjectName(QStringLiteral("fastModeRadio"));
    m_fastMode->setChecked(true);
    m_preciseMode = new QRadioButton(tr("&Precise: re-encode"), this);
    m_preciseMode->setObjectName(QStringLiteral("preciseModeRadio"));

    m_quality = new QComboBox(this);
    m_quality->setObjectName(QStringLiteral("qualityCombo"));
    m_quality->addItem(tr("High quality"), 0);
    m_quality->addItem(tr("Balanced"), 1);
    m_quality->addItem(tr("Small file"), 2);
    m_quality->setToolTip(tr("How strongly the re-encoded picture is compressed"));

    m_modeHint = UiUtil::hintLabel(QString(), this);

    auto* modeRow = new QHBoxLayout;
    modeRow->setContentsMargins(0, 0, 0, 0);
    modeRow->addWidget(m_fastMode);
    modeRow->addWidget(m_preciseMode);
    modeRow->addSpacing(12);
    modeRow->addWidget(m_quality);
    modeRow->addStretch(1);

    content->addWidget(m_source);
    content->addWidget(m_range, 1);
    content->addLayout(modeRow);
    content->addWidget(m_modeHint);

    primaryButton()->setText(tr("Trim"));

    connect(m_source, &SourcePicker::mediaChanged, this, &TrimPage::onSourceChanged);
    connect(m_range, &ClipRangeWidget::rangeChanged, this, &TrimPage::updateState);
    connect(m_fastMode, &QRadioButton::toggled, this, &TrimPage::onModeChanged);
    connect(m_quality, &QComboBox::currentIndexChanged, this, &TrimPage::updateState);
    connect(m_output, &OutputPicker::pathChanged, this, &TrimPage::updateState);
    connect(primaryButton(), &QPushButton::clicked, this, &TrimPage::queueJob);

    onModeChanged();
}

QString TrimPage::title() const
{
    return tr("Trim");
}

QString TrimPage::description() const
{
    return tr("Cut one section out of a video or audio file.");
}

QIcon TrimPage::icon() const
{
    return UiUtil::themeIcon({QStringLiteral("edit-cut")}, ToolIcons::icon(ToolIcons::Tool::Trim));
}

void TrimPage::addFiles(const QStringList& paths)
{
    if (!paths.isEmpty())
        m_source->setPath(paths.first());
}

void TrimPage::saveState()
{
    ctx().settings->setValue(QStringLiteral("trim/reencode"), m_preciseMode->isChecked());
    ctx().settings->setValue(QStringLiteral("trim/quality"), m_quality->currentData().toInt());
}

void TrimPage::restoreState()
{
    m_preciseMode->setChecked(ctx().settings->value(QStringLiteral("trim/reencode"), false).toBool());
    const int index = m_quality->findData(ctx().settings->value(QStringLiteral("trim/quality"), 0).toInt());
    m_quality->setCurrentIndex(qMax(0, index));
}

TrimOptions TrimPage::options() const
{
    TrimOptions options;
    options.start = m_range->start();
    options.end = m_range->end();
    options.reencode = m_preciseMode->isChecked();
    options.quality = m_quality->currentData().toInt();
    return options;
}

void TrimPage::setOptions(const TrimOptions& options)
{
    m_preciseMode->setChecked(options.reencode);
    m_fastMode->setChecked(!options.reencode);
    m_quality->setCurrentIndex(qMax(0, m_quality->findData(options.quality)));
    m_range->setRange(options.start, options.end);
    updateState();
}

QString TrimPage::outputPath() const
{
    return m_output->path();
}

void TrimPage::setOutputPath(const QString& path)
{
    m_output->setPath(path);
}

void TrimPage::onSourceChanged()
{
    m_range->setMedia(m_source->media());
    suggestOutput();
    updateState();
}

void TrimPage::onModeChanged()
{
    const bool precise = m_preciseMode->isChecked();
    m_quality->setEnabled(precise);
    m_modeHint->setText(precise
        ? tr("Cuts exactly at the chosen frames. The picture is compressed again, so it takes longer.")
        : tr("Instant and lossless. The cut begins on the nearest keyframe at or before the start "
             "time, so the result may start slightly early."));
    if (m_source->hasMedia())
        m_output->setExtension(Commands::trimExtension(m_source->media(), options()));
    updateState();
}

void TrimPage::suggestOutput()
{
    if (!m_source->hasMedia()) {
        m_output->clear();
        return;
    }
    const MediaInfo& media = m_source->media();
    m_output->suggest(OutputNaming::buildPath(media.path, QString(), QStringLiteral("-trimmed"),
                                              Commands::trimExtension(media, options())));
}

void TrimPage::updateState()
{
    if (!m_source->hasMedia()) {
        if (m_source->isLoading())
            commandPreview()->setPlaceholder(tr("Reading the file…"));
        else if (m_source->path().isEmpty())
            commandPreview()->setPlaceholder(tr("Choose a file to trim."));
        else
            commandPreview()->setProblem(tr("This file can't be used: %1").arg(m_source->media().error));
        primaryButton()->setEnabled(false);
        return;
    }
    const CommandResult result = checkedByFfmpeg(Commands::trim(m_source->media(), options()));
    commandPreview()->showResult(result, outputPath());
    primaryButton()->setEnabled(engineReady() && result.ok() && !outputPath().isEmpty());
}

void TrimPage::queueJob()
{
    if (!m_source->hasMedia())
        return;
    const CommandResult result = checkedByFfmpeg(Commands::trim(m_source->media(), options()));
    if (!result.ok())
        return;
    Job job = makeJob(result, {m_source->media().path}, outputPath());
    if (!confirmOutput(job))
        return;
    submit(job);
    suggestOutput();   // a fresh name, ready for another cut from the same file
}
