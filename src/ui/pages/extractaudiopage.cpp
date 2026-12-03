#include "ui/pages/extractaudiopage.h"

#include "core/appsettings.h"
#include "core/codecs.h"
#include "core/toolchain.h"
#include "ui/toolicons.h"
#include "ui/uiutil.h"
#include "ui/widgets/commandpreview.h"
#include "ui/widgets/filelistwidget.h"
#include "ui/widgets/outputpicker.h"

#include <QComboBox>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QVBoxLayout>

namespace {

// The encoder behind a format choice, or nullptr for "keep the original".
const AudioEncoderDef* encoderFor(const QString& format)
{
    const ContainerDef* container = Codecs::container(format);
    return container ? Codecs::audioEncoder(container->defaultAudioEncoder) : nullptr;
}

} // namespace

ExtractAudioPage::ExtractAudioPage(const AppContext& context, QWidget* parent)
    : ToolPage(context, parent)
{
    m_folder = new OutputFolderPicker(context, QStringLiteral("extractAudio/output"));
    QVBoxLayout* content = buildPage(m_folder);

    m_files = new FileListWidget(context.prober, this);
    m_files->setObjectName(QStringLiteral("fileList"));
    m_files->setStatusColumnTitle(tr("Output"));
    m_files->setEmptyHint(tr("Drop files here, or click Add files…\nThe audio of each one is saved as its own file."));
    QWidget* toolbar = m_files->createToolbar(FileListWidget::AddFilesButton | FileListWidget::AddFolderButton
                                                  | FileListWidget::RemoveButton | FileListWidget::ClearButton,
                                              context.settings, this);

    m_format = new QComboBox(this);
    m_format->setObjectName(QStringLiteral("formatCombo"));
    m_format->addItem(tr("Keep the original audio (no re-encoding)"), QStringLiteral("copy"));
    m_format->addItem(tr("MP3"), QStringLiteral("mp3"));
    m_format->addItem(tr("AAC (M4A)"), QStringLiteral("m4a"));
    m_format->addItem(tr("Opus"), QStringLiteral("opus"));
    m_format->addItem(tr("OGG Vorbis"), QStringLiteral("ogg"));
    m_format->addItem(tr("FLAC (lossless)"), QStringLiteral("flac"));
    m_format->addItem(tr("WAV (uncompressed)"), QStringLiteral("wav"));
    m_format->setToolTip(tr("Keeping the original is instant and loses nothing; the file type then "
                            "depends on what the source contains."));

    m_bitrate = new QComboBox(this);
    m_bitrate->setObjectName(QStringLiteral("bitrateCombo"));
    m_bitrate->setToolTip(tr("Bitrate: higher sounds better and makes a bigger file"));

    m_track = new QSpinBox(this);
    m_track->setObjectName(QStringLiteral("trackSpin"));
    m_track->setRange(1, 16);
    m_track->setPrefix(tr("Track "));
    m_track->setToolTip(tr("Which audio track to save, for files that have several (languages, commentary…)"));

    auto* formatLabel = new QLabel(tr("F&ormat:"), this);
    formatLabel->setBuddy(m_format);

    auto* optionsRow = new QHBoxLayout;
    optionsRow->setContentsMargins(0, 0, 0, 0);
    optionsRow->addWidget(formatLabel);
    optionsRow->addWidget(m_format);
    optionsRow->addWidget(m_bitrate);
    optionsRow->addWidget(m_track);
    optionsRow->addStretch(1);

    content->addWidget(toolbar);
    content->addWidget(m_files, 1);
    content->addLayout(optionsRow);

    fillBitrates(0);

    connect(m_files, &FileListWidget::filesChanged, this, &ExtractAudioPage::scheduleUpdate);
    connect(m_files, &FileListWidget::currentMediaChanged, this, &ExtractAudioPage::scheduleUpdate);
    connect(m_format, &QComboBox::currentIndexChanged, this, [this] {
        fillBitrates(m_bitrate->currentData().toInt());
        updateState();
    });
    connect(m_bitrate, &QComboBox::currentIndexChanged, this, &ExtractAudioPage::updateState);
    connect(m_track, &QSpinBox::valueChanged, this, &ExtractAudioPage::updateState);
    connect(m_folder, &OutputFolderPicker::folderChanged, this, &ExtractAudioPage::updateState);
    connect(primaryButton(), &QPushButton::clicked, this, &ExtractAudioPage::queueJobs);

    updateState();
}

QString ExtractAudioPage::title() const
{
    return tr("Extract Audio");
}

QString ExtractAudioPage::description() const
{
    return tr("Save the sound of videos (or other audio files) as separate audio files.");
}

QIcon ExtractAudioPage::icon() const
{
    return UiUtil::themeIcon({QStringLiteral("audio-x-generic"), QStringLiteral("folder-music")},
                             ToolIcons::icon(ToolIcons::Tool::ExtractAudio));
}

void ExtractAudioPage::addFiles(const QStringList& paths)
{
    m_files->addPaths(paths);
}

void ExtractAudioPage::saveState()
{
    AppSettings* settings = ctx().settings;
    settings->setValue(QStringLiteral("extractAudio/format"), m_format->currentData());
    settings->setValue(QStringLiteral("extractAudio/bitrate"), m_bitrate->currentData());
}

void ExtractAudioPage::restoreState()
{
    const AppSettings* settings = ctx().settings;
    ExtractAudioOptions restored;
    restored.format = settings->value(QStringLiteral("extractAudio/format"), restored.format).toString();
    restored.bitrateKbps = settings->value(QStringLiteral("extractAudio/bitrate"), restored.bitrateKbps).toInt();
    setOptions(restored);
}

void ExtractAudioPage::fillBitrates(int wantedKbps)
{
    const QSignalBlocker blocker(m_bitrate);
    m_bitrate->clear();
    const AudioEncoderDef* encoder = encoderFor(m_format->currentData().toString());
    if (!encoder || encoder->lossless) {
        // Nothing to choose: the audio is copied, or stored without loss.
        // Hidden rather than disabled: an empty box with no label means nothing.
        m_bitrate->setVisible(false);
        return;
    }
    m_bitrate->setVisible(true);
    for (const int kbps : encoder->bitrates)
        m_bitrate->addItem((encoder->approximateBitrate() ? tr("About %1 kb/s") : tr("%1 kb/s")).arg(kbps), kbps);
    int index = m_bitrate->findData(wantedKbps);
    if (index < 0)
        index = m_bitrate->findData(encoder->defaultBitrate);
    m_bitrate->setCurrentIndex(qMax(0, index));
}

ExtractAudioOptions ExtractAudioPage::options() const
{
    ExtractAudioOptions options;
    options.format = m_format->currentData().toString();
    options.bitrateKbps = m_bitrate->currentData().toInt();
    options.track = m_track->value() - 1;
    return options;
}

void ExtractAudioPage::setOptions(const ExtractAudioOptions& options)
{
    {
        const QSignalBlocker formatBlocker(m_format);
        const QSignalBlocker trackBlocker(m_track);
        m_format->setCurrentIndex(qMax(0, m_format->findData(options.format)));
        m_track->setValue(options.track + 1);
    }
    fillBitrates(options.bitrateKbps);
    updateState();
}

void ExtractAudioPage::setOutputFolder(const QString& folder)
{
    m_folder->setFolder(folder);
}

void ExtractAudioPage::updateState()
{
    // A format this ffmpeg can't make stays in the list, greyed out, with the reason.
    if (auto* model = qobject_cast<QStandardItemModel*>(m_format->model())) {
        for (int i = 0; i < m_format->count(); ++i) {
            const AudioEncoderDef* def = encoderFor(m_format->itemData(i).toString());
            const QString missing = def ? ctx().toolchain->missingFor({QStringLiteral("-c:a"), def->id}) : QString();
            if (QStandardItem* item = model->item(i)) {
                item->setEnabled(missing.isEmpty());
                item->setToolTip(missing);
            }
        }
    }

    const ExtractAudioOptions current = options();
    const QString folder = m_folder->folder();
    int ready = 0;
    m_results.clear();
    m_outputs.clear();
    const QStringList paths = m_files->paths();
    QSet<QString> taken = protectedFiles(paths);
    for (const QString& path : paths) {
        const MediaInfo info = m_files->media(path);
        if (!info.valid) {
            m_files->setStatus(path, QString());   // still reading, or the list already shows why not
            continue;
        }
        const CommandResult result = checkedByFfmpeg(Commands::extractAudio(info, current));
        m_results.insert(path, result);
        if (result.ok()) {
            const QString output = planBatchOutput(path, folder, Commands::extractAudioExtension(info, current), taken);
            m_outputs.insert(path, output);
            m_files->setStatus(path, QFileInfo(output).fileName());
            ++ready;
        } else {
            m_files->setStatus(path, result.error, true);
        }
    }

    const MediaInfo shown = m_files->currentMedia();
    if (shown.valid)
        commandPreview()->showResult(m_results.value(shown.path), m_outputs.value(shown.path));
    else if (paths.isEmpty())
        commandPreview()->setPlaceholder(tr("Add files to extract their audio."));
    else
        commandPreview()->setPlaceholder(tr("Reading the files…"));

    primaryButton()->setText(ready > 1 ? tr("Extract from %1 files").arg(ready) : tr("Extract audio"));
    primaryButton()->setEnabled(engineReady() && ready > 0 && !m_files->isProbing());
}

void ExtractAudioPage::queueJobs()
{
    updateState();   // make sure the plan matches what is on screen
    if (!primaryButton()->isEnabled())
        return;   // files were added since the button was last updated
    QStringList queued;
    for (const QString& path : m_files->paths()) {
        const CommandResult result = m_results.value(path);
        const QString output = m_outputs.value(path);
        if (output.isEmpty() || !result.ok())
            continue;
        Job job = makeJob(result, {path}, output);
        job.overwrite = ctx().settings->overwriteExisting();
        submit(job);
        queued << path;
    }
    if (queued.size() > 1)
        emit statusMessage(tr("Added %1 jobs to the queue").arg(queued.size()));
    m_files->removePaths(queued);   // they now live in the queue below
}
