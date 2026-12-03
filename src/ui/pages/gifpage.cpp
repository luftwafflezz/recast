#include "ui/pages/gifpage.h"

#include "core/appsettings.h"
#include "core/outputnaming.h"
#include "ui/toolicons.h"
#include "ui/uiutil.h"
#include "ui/widgets/cliprangewidget.h"
#include "ui/widgets/commandpreview.h"
#include "ui/widgets/outputpicker.h"
#include "ui/widgets/sourcepicker.h"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace {

void selectData(QComboBox* combo, const QVariant& value, int fallbackIndex)
{
    const int index = combo->findData(value);
    combo->setCurrentIndex(index >= 0 ? index : fallbackIndex);
}

} // namespace

GifPage::GifPage(const AppContext& context, QWidget* parent)
    : ToolPage(context, parent)
{
    m_output = new OutputPicker(context);
    QVBoxLayout* content = buildPage(m_output);

    m_source = new SourcePicker(context, this);
    m_range = new ClipRangeWidget(context.toolchain, this);
    m_range->setDefaultLength(5);   // GIFs grow quickly; start with a short section

    m_width = new QComboBox(this);
    m_width->setObjectName(QStringLiteral("widthCombo"));
    for (const int width : {320, 480, 640, 800})
        m_width->addItem(tr("%1 px wide").arg(width), width);
    m_width->addItem(tr("Original size"), 0);
    m_width->setCurrentIndex(1);
    m_width->setToolTip(tr("Smaller pictures make much smaller files. Never enlarges the video."));

    m_frameRate = new QComboBox(this);
    m_frameRate->setObjectName(QStringLiteral("frameRateCombo"));
    for (const int fps : {10, 12, 15, 20, 24, 30})
        m_frameRate->addItem(tr("%1 frames per second").arg(fps), fps);
    m_frameRate->setCurrentIndex(2);

    m_dither = new QComboBox(this);
    m_dither->setObjectName(QStringLiteral("ditherCombo"));
    m_dither->addItem(tr("Smooth colors"), QStringLiteral("sierra2_4a"));
    m_dither->addItem(tr("Patterned (smaller file)"), QStringLiteral("bayer"));
    m_dither->addItem(tr("No dithering"), QStringLiteral("none"));
    m_dither->setToolTip(tr("GIFs hold only 256 colors. Dithering mixes them to fake the rest."));

    m_loop = new QCheckBox(tr("&Loop forever"), this);
    m_loop->setObjectName(QStringLiteral("loopCheck"));
    m_loop->setChecked(true);

    m_info = UiUtil::hintLabel(QString(), this);

    auto* optionsRow = new QHBoxLayout;
    optionsRow->setContentsMargins(0, 0, 0, 0);
    optionsRow->addWidget(m_width);
    optionsRow->addWidget(m_frameRate);
    optionsRow->addWidget(m_dither);
    optionsRow->addWidget(m_loop);
    optionsRow->addStretch(1);

    content->addWidget(m_source);
    content->addWidget(m_range, 1);
    content->addLayout(optionsRow);
    content->addWidget(m_info);

    primaryButton()->setText(tr("Create GIF"));

    connect(m_source, &SourcePicker::mediaChanged, this, &GifPage::onSourceChanged);
    connect(m_range, &ClipRangeWidget::rangeChanged, this, &GifPage::updateState);
    for (QComboBox* combo : {m_width, m_frameRate, m_dither})
        connect(combo, &QComboBox::currentIndexChanged, this, &GifPage::updateState);
    connect(m_loop, &QCheckBox::toggled, this, &GifPage::updateState);
    connect(m_output, &OutputPicker::pathChanged, this, &GifPage::updateState);
    connect(primaryButton(), &QPushButton::clicked, this, &GifPage::queueJob);

    updateState();
}

QString GifPage::title() const
{
    return tr("Make GIF");
}

QString GifPage::description() const
{
    return tr("Turn a short section of a video into an animated GIF.");
}

QIcon GifPage::icon() const
{
    return UiUtil::themeIcon({QStringLiteral("image-gif"), QStringLiteral("image-x-generic")},
                             ToolIcons::icon(ToolIcons::Tool::Gif));
}

void GifPage::addFiles(const QStringList& paths)
{
    if (!paths.isEmpty())
        m_source->setPath(paths.first());
}

void GifPage::saveState()
{
    AppSettings* settings = ctx().settings;
    settings->setValue(QStringLiteral("gif/width"), m_width->currentData());
    settings->setValue(QStringLiteral("gif/fps"), m_frameRate->currentData());
    settings->setValue(QStringLiteral("gif/dither"), m_dither->currentData());
    settings->setValue(QStringLiteral("gif/loop"), m_loop->isChecked());
}

void GifPage::restoreState()
{
    const AppSettings* settings = ctx().settings;
    selectData(m_width, settings->value(QStringLiteral("gif/width"), 480), 1);
    selectData(m_frameRate, settings->value(QStringLiteral("gif/fps"), 15), 2);
    selectData(m_dither, settings->value(QStringLiteral("gif/dither"), QStringLiteral("sierra2_4a")), 0);
    m_loop->setChecked(settings->value(QStringLiteral("gif/loop"), true).toBool());
}

GifOptions GifPage::options() const
{
    GifOptions options;
    options.start = m_range->start();
    options.end = m_range->end();
    options.width = m_width->currentData().toInt();
    options.fps = m_frameRate->currentData().toInt();
    options.loop = m_loop->isChecked();
    options.dither = m_dither->currentData().toString();
    return options;
}

void GifPage::setOptions(const GifOptions& options)
{
    selectData(m_width, options.width, 1);
    selectData(m_frameRate, options.fps, 2);
    selectData(m_dither, options.dither, 0);
    m_loop->setChecked(options.loop);
    m_range->setRange(options.start, options.end);
    updateState();
}

QString GifPage::outputPath() const
{
    return m_output->path();
}

void GifPage::setOutputPath(const QString& path)
{
    m_output->setPath(path);
}

void GifPage::onSourceChanged()
{
    m_range->setMedia(m_source->media());
    suggestOutput();
    updateState();
}

void GifPage::suggestOutput()
{
    if (!m_source->hasMedia()) {
        m_output->clear();
        return;
    }
    m_output->suggest(OutputNaming::buildPath(m_source->media().path, QString(), QString(), QStringLiteral("gif")));
}

void GifPage::updateState()
{
    m_info->clear();
    if (!m_source->hasMedia()) {
        if (m_source->isLoading())
            commandPreview()->setPlaceholder(tr("Reading the file…"));
        else if (m_source->path().isEmpty())
            commandPreview()->setPlaceholder(tr("Choose a video to turn into a GIF."));
        else
            commandPreview()->setProblem(tr("This file can't be used: %1").arg(m_source->media().error));
        primaryButton()->setEnabled(false);
        return;
    }

    const GifOptions current = options();
    const CommandResult result = checkedByFfmpeg(Commands::gif(m_source->media(), current));
    commandPreview()->showResult(result, outputPath());
    primaryButton()->setEnabled(engineReady() && result.ok() && !outputPath().isEmpty());

    if (result.ok()) {
        const QSize size = Commands::gifSize(m_source->media(), current);
        const double seconds = current.end - current.start;
        const int frames = qMax(1, qRound(seconds * current.fps));
        QString text = tr("About %1 frames at %2×%3.").arg(frames).arg(size.width()).arg(size.height());
        if (frames > 450)
            text += QLatin1Char(' ') + tr("That is a long GIF and the file will be large: consider a shorter "
                                          "section, a smaller width or fewer frames per second.");
        m_info->setText(text);
    }
}

void GifPage::queueJob()
{
    if (!m_source->hasMedia())
        return;
    const CommandResult result = checkedByFfmpeg(Commands::gif(m_source->media(), options()));
    if (!result.ok())
        return;
    Job job = makeJob(result, {m_source->media().path}, outputPath());
    if (!confirmOutput(job))
        return;
    submit(job);
    suggestOutput();
}
