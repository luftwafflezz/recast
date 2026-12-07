#include "ui/pages/convertpage.h"

#include "core/appsettings.h"
#include "core/codecs.h"
#include "core/presets.h"
#include "core/toolchain.h"
#include "ui/toolicons.h"
#include "ui/uiutil.h"
#include "ui/widgets/commandpreview.h"
#include "ui/widgets/filelistwidget.h"
#include "ui/widgets/outputpicker.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QStandardItemModel>
#include <QTabWidget>
#include <QTimeEdit>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

const char kCopy[] = "copy";
const char kNone[] = "none";

void selectData(QComboBox* combo, const QVariant& value)
{
    const int index = combo->findData(value);
    combo->setCurrentIndex(index >= 0 ? index : 0);
}

QTime toTime(double seconds)
{
    return QTime::fromMSecsSinceStartOfDay(qBound(0, qRound(seconds * 1000.0), 24 * 3600 * 1000 - 1));
}

double toSeconds(const QTime& time)
{
    return time.msecsSinceStartOfDay() / 1000.0;
}

QWidget* row(std::initializer_list<QWidget*> widgets, QWidget* stretchWidget = nullptr)
{
    auto* holder = new QWidget;
    auto* layout = new QHBoxLayout(holder);
    layout->setContentsMargins(0, 0, 0, 0);
    for (QWidget* widget : widgets)
        layout->addWidget(widget, widget == stretchWidget ? 1 : 0);
    if (!stretchWidget)
        layout->addStretch(1);
    return holder;
}

} // namespace

ConvertPage::ConvertPage(const AppContext& context, QWidget* parent)
    : ToolPage(context, parent)
{
    m_folder = new OutputFolderPicker(context, QStringLiteral("convert/output"));
    QVBoxLayout* content = buildPage(m_folder);

    m_files = new FileListWidget(context.prober, this);
    m_files->setObjectName(QStringLiteral("fileList"));
    m_files->setStatusColumnTitle(tr("Output"));
    m_files->setEmptyHint(tr("Drop video or audio files here, or click Add files…"));
    QWidget* toolbar = m_files->createToolbar(FileListWidget::AddFilesButton | FileListWidget::AddFolderButton
                                                  | FileListWidget::RemoveButton | FileListWidget::ClearButton,
                                              context.settings, this);

    auto* left = new QWidget(this);
    auto* leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->addWidget(toolbar);
    leftLayout->addWidget(m_files, 1);

    // The settings scroll on their own, so a small window never hides the buttons below.
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFocusPolicy(Qt::NoFocus);   // draws no focus frame, so it would be an invisible Tab stop
    scroll->setWidget(buildSettingsPanel());
    // QScrollArea brings a control into view only when Tab moves within it, not
    // when focus arrives from outside (Shift+Tab from the footer, Tab from the list).
    connect(qApp, &QApplication::focusChanged, scroll, [scroll](QWidget*, QWidget* now) {
        if (now && scroll->widget() && scroll->widget()->isAncestorOf(now))
            scroll->ensureWidgetVisible(now);
    });
    scroll->setMinimumWidth(350);

    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setObjectName(QStringLiteral("convertSplitter"));
    splitter->addWidget(left);
    splitter->addWidget(scroll);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);
    splitter->setChildrenCollapsible(false);
    content->addWidget(splitter, 1);

    // Visual order: the list, then the settings from the top. The tab bar
    // was created after the pages it switches.
    const QList<QWidget*> tabOrder = {
        m_files, m_preset, m_presetButton, m_container, m_tabs, m_tabs->tabBar(),
        m_videoEncoder, m_qualityMode, m_quality, m_bitrateMode, m_bitrate, m_bitrateSource, m_option, m_resolution,
        m_frameRate,
        m_bitDepth,
        m_audioEncoder, m_audioBitrate, m_channels, m_sampleRate, m_tracks,
        m_keepSubtitles,
        m_trimStart, m_trimStartTime, m_trimEnd, m_trimEndTime, m_stripMetadata, m_extraArgs,
    };
    for (qsizetype i = 1; i < tabOrder.size(); ++i)
        setTabOrder(tabOrder.at(i - 1), tabOrder.at(i));

    connect(m_files, &FileListWidget::filesChanged, this, &ConvertPage::scheduleUpdate);
    connect(m_files, &FileListWidget::currentMediaChanged, this, &ConvertPage::scheduleUpdate);
    connect(m_folder, &OutputFolderPicker::folderChanged, this, &ConvertPage::updateState);
    connect(ctx().presets, &PresetStore::changed, this, [this] {
        rebuildPresetList();
        syncPresetSelection();
    });
    connect(primaryButton(), &QPushButton::clicked, this, &ConvertPage::queueJobs);

    rebuildPresetList();
    if (const auto preset = ctx().presets->find(PresetStore::defaultPresetName()))
        m_settings = preset->settings;
    m_settings.normalize();
    populate();
    syncPresetSelection();
    updateState();
}

QWidget* ConvertPage::buildSettingsPanel()
{
    auto* panel = new QWidget(this);

    m_preset = new QComboBox(panel);
    m_preset->setObjectName(QStringLiteral("presetCombo"));
    m_preset->setToolTip(tr("Ready-made settings. Changing anything below switches this to Custom."));
    m_presetButton = new QToolButton(panel);
    m_presetButton->setObjectName(QStringLiteral("presetMenuButton"));
    m_presetButton->setIcon(UiUtil::themeIcon({QStringLiteral("document-save-as")}, QStyle::SP_DialogSaveButton));
    m_presetButton->setToolTip(tr("Save or delete presets"));
    m_presetButton->setPopupMode(QToolButton::InstantPopup);
    auto* presetMenu = new QMenu(m_presetButton);
    presetMenu->addAction(tr("Save these settings as a preset…"), this, &ConvertPage::savePreset);
    m_deletePresetAction = presetMenu->addAction(tr("Delete this preset"), this, &ConvertPage::deletePreset);
    m_presetButton->setMenu(presetMenu);

    m_container = new QComboBox(panel);
    m_container->setObjectName(QStringLiteral("containerCombo"));
    bool separated = false;
    for (const ContainerDef& def : Codecs::containers()) {
        if (def.audioOnly && !separated) {
            m_container->insertSeparator(m_container->count());   // video formats above, audio-only below
            separated = true;
        }
        m_container->addItem(def.audioOnly ? tr("%1 (audio only)").arg(def.label) : def.label, def.id);
    }

    auto* top = new QFormLayout;
    top->setContentsMargins(0, 0, 0, 0);
    top->addRow(tr("&Preset:"), row({m_preset, m_presetButton}, m_preset));
    top->addRow(tr("F&ormat:"), m_container);

    // --- Video ---
    auto* videoTab = new QWidget(panel);
    m_videoForm = new QFormLayout(videoTab);
    m_videoEncoder = new QComboBox(videoTab);
    m_videoEncoder->setObjectName(QStringLiteral("videoEncoderCombo"));

    m_qualityMode = new QRadioButton(tr("Quality"), videoTab);
    m_qualityMode->setObjectName(QStringLiteral("qualityModeRadio"));
    m_qualityMode->setToolTip(tr("Constant quality: every part of the video looks equally good and the "
                                 "file size follows. Usually the best choice."));
    m_quality = new QSlider(Qt::Horizontal, videoTab);
    m_quality->setObjectName(QStringLiteral("qualitySlider"));
    // Encoders count downwards (a lower number is better), people expect "right is better".
    m_quality->setInvertedAppearance(true);
    m_quality->setInvertedControls(true);
    m_quality->setToolTip(tr("Further right looks better and makes a bigger file."));
    m_qualityValue = new QLabel(videoTab);
    m_qualityValue->setObjectName(QStringLiteral("qualityValueLabel"));
    m_qualityValue->setMinimumWidth(m_qualityValue->fontMetrics().horizontalAdvance(QStringLiteral("Quality 88")));
    m_qualityValue->setToolTip(tr("The value given to the encoder (CRF, QP or CQ). Lower is better quality."));

    m_bitrateMode = new QRadioButton(tr("Bitrate"), videoTab);
    m_bitrateMode->setObjectName(QStringLiteral("bitrateModeRadio"));
    m_bitrateMode->setToolTip(tr("Aim for a data rate, when the file size matters more than even quality."));
    m_bitrate = new QSpinBox(videoTab);
    m_bitrate->setObjectName(QStringLiteral("bitrateSpin"));
    m_bitrate->setRange(100, 200000);
    m_bitrate->setSingleStep(250);
    m_bitrate->setSuffix(tr(" kb/s"));
    m_bitrateSource = new QCheckBox(tr("Same as source"), videoTab);
    m_bitrateSource->setObjectName(QStringLiteral("bitrateSourceCheck"));
    m_bitrateSource->setToolTip(tr("Use each file's own video bitrate. A more efficient codec (H.264 to HEVC or AV1) "
                                   "needs less for the same quality, so this gives a bigger file than it needs."));

    m_option = new QComboBox(videoTab);
    m_option->setObjectName(QStringLiteral("encoderOptionCombo"));
    m_optionLabel = new QLabel(tr("Speed:"), videoTab);

    m_resolution = new QComboBox(videoTab);
    m_resolution->setObjectName(QStringLiteral("resolutionCombo"));
    m_resolution->addItem(tr("Same as source"), 0);
    m_resolution->addItem(tr("2160p (4K)"), 2160);
    m_resolution->addItem(tr("1440p"), 1440);
    m_resolution->addItem(tr("1080p"), 1080);
    m_resolution->addItem(tr("720p"), 720);
    m_resolution->addItem(tr("480p"), 480);
    m_resolution->addItem(tr("360p"), 360);
    m_resolution->setToolTip(tr("Shrinks larger videos to fit; never enlarges smaller ones."));

    m_frameRate = new QComboBox(videoTab);
    m_frameRate->setObjectName(QStringLiteral("frameRateCombo"));
    m_frameRate->addItem(tr("Same as source"), QString());
    m_frameRate->addItem(QStringLiteral("23.976"), QStringLiteral("24000/1001"));
    m_frameRate->addItem(QStringLiteral("24"), QStringLiteral("24"));
    m_frameRate->addItem(QStringLiteral("25"), QStringLiteral("25"));
    m_frameRate->addItem(QStringLiteral("29.97"), QStringLiteral("30000/1001"));
    m_frameRate->addItem(QStringLiteral("30"), QStringLiteral("30"));
    m_frameRate->addItem(QStringLiteral("50"), QStringLiteral("50"));
    m_frameRate->addItem(QStringLiteral("59.94"), QStringLiteral("60000/1001"));
    m_frameRate->addItem(QStringLiteral("60"), QStringLiteral("60"));

    m_bitDepth = new QComboBox(videoTab);
    m_bitDepth->setObjectName(QStringLiteral("bitDepthCombo"));
    m_bitDepth->addItem(tr("8-bit (plays everywhere)"), 8);
    m_bitDepth->addItem(tr("10-bit"), 10);
    m_bitDepth->addItem(tr("Same as source"), 0);

    m_videoForm->addRow(tr("&Codec:"), m_videoEncoder);
    m_videoForm->addRow(m_qualityMode, row({m_quality, m_qualityValue}, m_quality));
    m_videoForm->addRow(m_bitrateMode, row({m_bitrate, m_bitrateSource}));
    m_videoForm->addRow(m_optionLabel, m_option);
    m_videoForm->addRow(tr("&Resolution:"), m_resolution);
    m_videoForm->addRow(tr("Frame r&ate:"), m_frameRate);
    m_videoForm->addRow(tr("Color &depth:"), m_bitDepth);

    // --- Audio ---
    auto* audioTab = new QWidget(panel);
    m_audioForm = new QFormLayout(audioTab);
    m_audioEncoder = new QComboBox(audioTab);
    m_audioEncoder->setObjectName(QStringLiteral("audioEncoderCombo"));
    m_audioBitrate = new QComboBox(audioTab);
    m_audioBitrate->setObjectName(QStringLiteral("audioBitrateCombo"));
    m_channels = new QComboBox(audioTab);
    m_channels->setObjectName(QStringLiteral("channelsCombo"));
    m_channels->addItem(tr("Same as source"), 0);
    m_channels->addItem(tr("Mono"), 1);
    m_channels->addItem(tr("Stereo"), 2);
    m_channels->addItem(tr("5.1 surround"), 6);
    m_sampleRate = new QComboBox(audioTab);
    m_sampleRate->setObjectName(QStringLiteral("sampleRateCombo"));
    m_sampleRate->addItem(tr("Same as source"), 0);
    m_sampleRate->addItem(tr("44.1 kHz"), 44100);
    m_sampleRate->addItem(tr("48 kHz"), 48000);
    m_tracks = new QComboBox(audioTab);
    m_tracks->setObjectName(QStringLiteral("audioTracksCombo"));
    m_tracks->addItem(tr("First track only"));
    m_tracks->addItem(tr("All tracks"));
    m_tracks->setToolTip(tr("Files can carry several audio tracks, for example different languages."));
    m_audioForm->addRow(tr("&Codec:"), m_audioEncoder);
    m_audioForm->addRow(tr("&Bitrate:"), m_audioBitrate);
    m_audioForm->addRow(tr("Cha&nnels:"), m_channels);
    m_audioForm->addRow(tr("&Sample rate:"), m_sampleRate);
    m_audioForm->addRow(tr("Trac&ks:"), m_tracks);

    // --- Subtitles ---
    auto* subtitleTab = new QWidget(panel);
    auto* subtitleLayout = new QVBoxLayout(subtitleTab);
    m_keepSubtitles = new QCheckBox(tr("&Keep subtitle tracks"), subtitleTab);
    m_keepSubtitles->setObjectName(QStringLiteral("keepSubtitlesCheck"));
    subtitleLayout->addWidget(m_keepSubtitles);
    subtitleLayout->addWidget(UiUtil::hintLabel(
        tr("Text subtitles are converted to the kind the chosen format supports. Picture subtitles "
           "(Blu-ray, DVD) only fit in MKV. To burn subtitles into the picture, use the Subtitles tool."),
        subtitleTab));
    subtitleLayout->addStretch(1);

    // --- More ---
    auto* moreTab = new QWidget(panel);
    auto* moreForm = new QFormLayout(moreTab);
    m_trimStart = new QCheckBox(tr("Start at"), moreTab);
    m_trimStart->setObjectName(QStringLiteral("trimStartCheck"));
    m_trimStartTime = new QTimeEdit(moreTab);
    m_trimStartTime->setObjectName(QStringLiteral("trimStartEdit"));
    m_trimStartTime->setDisplayFormat(QStringLiteral("HH:mm:ss.zzz"));
    m_trimEnd = new QCheckBox(tr("End at"), moreTab);
    m_trimEnd->setObjectName(QStringLiteral("trimEndCheck"));
    m_trimEndTime = new QTimeEdit(moreTab);
    m_trimEndTime->setObjectName(QStringLiteral("trimEndEdit"));
    m_trimEndTime->setDisplayFormat(QStringLiteral("HH:mm:ss.zzz"));
    m_stripMetadata = new QCheckBox(tr("Remove title, tags and other metadata"), moreTab);
    m_stripMetadata->setObjectName(QStringLiteral("stripMetadataCheck"));
    m_extraArgs = new QLineEdit(moreTab);
    m_extraArgs->setObjectName(QStringLiteral("extraArgsEdit"));
    m_extraArgs->setPlaceholderText(QStringLiteral("-threads 4"));
    m_extraArgs->setToolTip(tr("For experts: added to the command just before the output file."));
    moreForm->addRow(m_trimStart, row({m_trimStartTime}));
    moreForm->addRow(m_trimEnd, row({m_trimEndTime}));
    moreForm->addRow(m_stripMetadata);
    moreForm->addRow(tr("E&xtra arguments:"), m_extraArgs);
    moreForm->addRow(UiUtil::hintLabel(tr("The same start and end apply to every file in the list. "
                                          "To cut one file with previews, use the Trim tool."), moreTab));

    m_tabs = new QTabWidget(panel);
    m_tabs->setObjectName(QStringLiteral("settingsTabs"));
    m_videoTabIndex = m_tabs->addTab(videoTab, tr("Video"));
    m_tabs->addTab(audioTab, tr("Audio"));
    m_tabs->addTab(subtitleTab, tr("Subtitles"));
    m_tabs->addTab(moreTab, tr("More"));

    auto* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addLayout(top);
    layout->addWidget(m_tabs, 1);

    // Selecting a preset replaces everything.
    connect(m_preset, &QComboBox::activated, this, [this](int index) {
        const auto preset = ctx().presets->find(m_preset->itemData(index).toString());
        if (preset)
            setSettings(preset->settings);
        else
            syncPresetSelection();
    });
    // Format and codecs decide which other choices exist.
    connect(m_container, &QComboBox::activated, this, &ConvertPage::onContainerChanged);
    connect(m_videoEncoder, &QComboBox::activated, this, &ConvertPage::onVideoEncoderChanged);
    connect(m_audioEncoder, &QComboBox::activated, this, &ConvertPage::onAudioEncoderChanged);
    // Everything else is a plain value.
    for (QComboBox* combo : {m_option, m_resolution, m_frameRate, m_bitDepth, m_audioBitrate, m_channels,
                             m_sampleRate, m_tracks})
        connect(combo, &QComboBox::activated, this, &ConvertPage::onSimpleEdited);
    for (QAbstractButton* button : std::initializer_list<QAbstractButton*>{
             m_qualityMode, m_bitrateMode, m_bitrateSource, m_keepSubtitles, m_trimStart, m_trimEnd, m_stripMetadata})
        connect(button, &QAbstractButton::toggled, this, &ConvertPage::onSimpleEdited);
    connect(m_quality, &QSlider::valueChanged, this, &ConvertPage::onSimpleEdited);
    connect(m_bitrate, &QSpinBox::valueChanged, this, &ConvertPage::onSimpleEdited);
    connect(m_trimStartTime, &QTimeEdit::timeChanged, this, &ConvertPage::onSimpleEdited);
    connect(m_trimEndTime, &QTimeEdit::timeChanged, this, &ConvertPage::onSimpleEdited);
    connect(m_extraArgs, &QLineEdit::textChanged, this, &ConvertPage::onSimpleEdited);
    return panel;
}

QString ConvertPage::title() const
{
    return tr("Convert");
}

QString ConvertPage::description() const
{
    return tr("Change the format, codec, size or quality of video and audio files, many at a time.");
}

QIcon ConvertPage::icon() const
{
    return UiUtil::themeIcon({QStringLiteral("video-x-generic")}, ToolIcons::icon(ToolIcons::Tool::Convert));
}

void ConvertPage::addFiles(const QStringList& paths)
{
    m_files->addPaths(paths);
}

void ConvertPage::saveState()
{
    ctx().settings->setValue(QStringLiteral("convert/settings"),
                             QString::fromUtf8(QJsonDocument(m_settings.toJson()).toJson(QJsonDocument::Compact)));
}

void ConvertPage::restoreState()
{
    const QByteArray json = ctx().settings->value(QStringLiteral("convert/settings")).toString().toUtf8();
    const QJsonDocument document = QJsonDocument::fromJson(json);
    if (!document.isObject())
        return;   // first run: keep the default preset
    ConvertSettings restored = ConvertSettings::fromJson(document.object());
    // A trim or extra arguments silently carried over from last time would be a nasty surprise.
    restored.trimStartEnabled = false;
    restored.trimEndEnabled = false;
    restored.extraArgs.clear();
    setSettings(restored);
}

void ConvertPage::setSettings(const ConvertSettings& settings)
{
    m_settings = settings;
    m_settings.normalize();
    populate();
    syncPresetSelection();
    updateState();
}

void ConvertPage::setOutputFolder(const QString& folder)
{
    m_folder->setFolder(folder);
}

void ConvertPage::rebuildPresetList()
{
    const QSignalBlocker blocker(m_preset);
    m_preset->clear();
    m_preset->addItem(tr("Custom"), QString());
    bool separated = false;
    for (const Preset& preset : ctx().presets->presets()) {
        if (!preset.builtIn && !separated) {
            m_preset->insertSeparator(m_preset->count());   // the user's own presets come last
            separated = true;
        }
        m_preset->addItem(preset.name, preset.name);
    }
}

void ConvertPage::syncPresetSelection()
{
    QString match;
    for (const Preset& preset : ctx().presets->presets()) {
        if (preset.settings == m_settings) {
            match = preset.name;
            break;
        }
    }
    const QSignalBlocker blocker(m_preset);
    m_preset->setCurrentIndex(qMax(0, m_preset->findData(match)));
    m_deletePresetAction->setEnabled(!match.isEmpty() && !ctx().presets->isBuiltIn(match));
}

void ConvertPage::savePreset()
{
    bool accepted = false;
    const QString name = QInputDialog::getText(this, tr("Save preset"), tr("Name for these settings:"),
                                               QLineEdit::Normal, QString(), &accepted).trimmed();
    if (!accepted || name.isEmpty())
        return;
    if (ctx().presets->isBuiltIn(name)) {
        QMessageBox::information(this, tr("Save preset"),
                                 tr("\"%1\" is a built-in preset. Choose a different name.").arg(name));
        return;
    }
    ConvertSettings stored = m_settings;
    stored.trimStartEnabled = false;   // a preset describes a format, not one file's cut
    stored.trimEndEnabled = false;
    ctx().presets->save(name, stored);
    syncPresetSelection();
    emit statusMessage(tr("Preset saved: %1").arg(name));
}

void ConvertPage::deletePreset()
{
    const QString name = m_preset->currentData().toString();
    if (name.isEmpty() || ctx().presets->isBuiltIn(name))
        return;
    if (QMessageBox::question(this, tr("Delete preset"), tr("Delete the preset \"%1\"?").arg(name))
        != QMessageBox::Yes)
        return;
    ctx().presets->remove(name);
}

QString ConvertPage::capabilitySignature() const
{
    const Toolchain* toolchain = ctx().toolchain;
    QStringList noTenBit = toolchain->hwDevices().noTenBit.values();
    noTenBit.sort();
    return toolchain->version() + QLatin1Char('|') + toolchain->hardwareSummary() + QLatin1Char('|')
        + noTenBit.join(QLatin1Char(','));
}

void ConvertPage::populate()
{
    m_loading = true;
    const ConvertSettings& s = m_settings;
    const ContainerDef* container = Codecs::container(s.container);
    const Toolchain* toolchain = ctx().toolchain;
    // Without ffmpeg nothing can be checked, so offer everything rather than nothing.
    const bool checkEncoders = toolchain->available();
    m_populatedFor = capabilitySignature();

    selectData(m_container, s.container);

    m_videoEncoder->clear();
    m_videoEncoder->addItem(tr("Copy (no re-encoding)"), QLatin1String(kCopy));
    for (const VideoEncoderDef& def : Codecs::videoEncoders()) {
        if (Codecs::containerAcceptsVideo(*container, def.codec) && (!checkEncoders || toolchain->hasEncoder(def.id)))
            m_videoEncoder->addItem(def.label, def.id);
    }
    if (m_videoEncoder->findData(s.videoEncoder) < 0) {
        const VideoEncoderDef* def = Codecs::videoEncoder(s.videoEncoder);
        m_videoEncoder->addItem(tr("%1 (not available)").arg(def ? def->label : s.videoEncoder), s.videoEncoder);
    }
    selectData(m_videoEncoder, s.videoEncoder);

    const VideoEncoderDef* video = Codecs::videoEncoder(s.videoEncoder);
    const bool hasOptions = video && !video->options.isEmpty();
    m_option->clear();
    if (hasOptions) {
        for (const auto& option : video->options)
            m_option->addItem(option.second, option.first);
        selectData(m_option, s.videoOption);
        m_optionLabel->setText(video->optionTitle + QLatin1Char(':'));
    }
    m_videoForm->setRowVisible(m_option, hasOptions);
    if (video && video->hasQuality()) {
        m_quality->setRange(video->qMin, video->qMax);
        m_quality->setValue(s.videoQuality);
    }
    // 0 means "same as source": the box keeps the last bitrate typed, for unticking.
    m_bitrateSource->setChecked(s.videoBitrateKbps <= 0);
    if (s.videoBitrateKbps > 0)
        m_bitrate->setValue(s.videoBitrateKbps);
    (s.constantQuality ? m_qualityMode : m_bitrateMode)->setChecked(true);
    selectData(m_resolution, s.maxHeight);
    selectData(m_frameRate, s.frameRate);
    selectData(m_bitDepth, s.bitDepth);

    m_audioEncoder->clear();
    m_audioEncoder->addItem(tr("Copy (no re-encoding)"), QLatin1String(kCopy));
    for (const AudioEncoderDef& def : Codecs::audioEncoders()) {
        if (Codecs::containerAcceptsAudio(*container, def.codec) && (!checkEncoders || toolchain->hasEncoder(def.id)))
            m_audioEncoder->addItem(def.label, def.id);
    }
    if (!container->audioOnly)
        m_audioEncoder->addItem(tr("No audio"), QLatin1String(kNone));
    if (m_audioEncoder->findData(s.audioEncoder) < 0) {
        const AudioEncoderDef* def = Codecs::audioEncoder(s.audioEncoder);
        m_audioEncoder->addItem(tr("%1 (not available)").arg(def ? def->label : s.audioEncoder), s.audioEncoder);
    }
    selectData(m_audioEncoder, s.audioEncoder);

    const AudioEncoderDef* audio = Codecs::audioEncoder(s.audioEncoder);
    m_audioBitrate->clear();
    if (audio && !audio->lossless) {
        m_audioBitrate->addItem(tr("Same as source"), 0);
        for (const int kbps : audio->bitrates)
            m_audioBitrate->addItem((audio->approximateBitrate() ? tr("About %1 kb/s") : tr("%1 kb/s")).arg(kbps), kbps);
        int index = m_audioBitrate->findData(s.audioBitrateKbps);
        if (index < 0) {
            index = qMax(0, m_audioBitrate->findData(audio->defaultBitrate));
            m_settings.audioBitrateKbps = m_audioBitrate->itemData(index).toInt();   // keep the truth in step
        }
        m_audioBitrate->setCurrentIndex(index);
    }
    selectData(m_channels, s.audioChannels);
    selectData(m_sampleRate, s.audioSampleRate);
    m_tracks->setCurrentIndex(s.allAudioTracks ? 1 : 0);

    m_keepSubtitles->setChecked(s.keepSubtitles);
    m_trimStart->setChecked(s.trimStartEnabled);
    m_trimStartTime->setTime(toTime(s.trimStart));
    m_trimEnd->setChecked(s.trimEndEnabled);
    m_trimEndTime->setTime(toTime(s.trimEnd));
    m_stripMetadata->setChecked(s.stripMetadata);
    if (m_extraArgs->text() != s.extraArgs)
        m_extraArgs->setText(s.extraArgs);

    m_loading = false;
    refreshDependents();
}

void ConvertPage::refreshDependents()
{
    const ConvertSettings& s = m_settings;
    const ContainerDef* container = Codecs::container(s.container);
    const VideoEncoderDef* video = Codecs::videoEncoder(s.videoEncoder);   // null when copying
    const AudioEncoderDef* audio = Codecs::audioEncoder(s.audioEncoder);   // null when copying or off
    const bool audioOnly = container->audioOnly;
    const bool encodingVideo = video && !audioOnly;
    const bool hasQuality = encodingVideo && video->hasQuality();
    const bool hasBitrate = encodingVideo && video->hasBitrateMode;

    m_tabs->setTabEnabled(m_videoTabIndex, !audioOnly);
    m_qualityMode->setEnabled(hasQuality);
    m_bitrateMode->setEnabled(hasBitrate);
    m_quality->setEnabled(hasQuality && s.constantQuality);
    m_qualityValue->setEnabled(hasQuality && s.constantQuality);
    m_qualityValue->setText(hasQuality ? video->qualityName + QLatin1Char(' ') + QString::number(s.videoQuality)
                                       : QStringLiteral("–"));
    m_bitrateSource->setEnabled(hasBitrate && !s.constantQuality);
    m_bitrate->setEnabled(hasBitrate && !s.constantQuality && s.videoBitrateKbps > 0);
    m_option->setEnabled(encodingVideo);
    m_resolution->setEnabled(encodingVideo);
    m_frameRate->setEnabled(encodingVideo);
    // ProRes always stores 10-bit; elsewhere offer 10-bit only where the encoder can do it.
    m_bitDepth->setEnabled(encodingVideo && video->id != QLatin1String("prores_ks"));
    const bool tenBitWorks = video && ctx().toolchain->hasTenBit(video->id);
    if (auto* model = qobject_cast<QStandardItemModel*>(m_bitDepth->model())) {
        if (QStandardItem* tenBit = model->item(m_bitDepth->findData(10)))
            tenBit->setEnabled(tenBitWorks);
    }
    // A hardware encoder's 10-bit test can fail after 10-bit was already chosen.
    if (video && !tenBitWorks && m_settings.bitDepth == 10) {
        m_settings.bitDepth = 8;
        const QSignalBlocker blocker(m_bitDepth);
        selectData(m_bitDepth, 8);
        syncPresetSelection();
    }

    // Hidden rather than disabled: with nothing to choose the box would be empty.
    m_audioForm->setRowVisible(m_audioBitrate, audio && !audio->lossless);
    m_channels->setEnabled(audio != nullptr);
    m_sampleRate->setEnabled(audio != nullptr);
    m_tracks->setEnabled(!audioOnly && s.audioEncoder != QLatin1String(kNone));
    m_keepSubtitles->setEnabled(!audioOnly);
    m_trimStartTime->setEnabled(s.trimStartEnabled);
    m_trimEndTime->setEnabled(s.trimEndEnabled);
}

void ConvertPage::readSimpleWidgets()
{
    ConvertSettings& s = m_settings;
    const VideoEncoderDef* video = Codecs::videoEncoder(s.videoEncoder);
    s.constantQuality = !m_bitrateMode->isChecked();
    if (video && video->hasQuality())
        s.videoQuality = m_quality->value();
    s.videoBitrateKbps = m_bitrateSource->isChecked() ? 0 : m_bitrate->value();
    if (m_option->count() > 0)
        s.videoOption = m_option->currentData().toString();
    s.maxHeight = m_resolution->currentData().toInt();
    s.frameRate = m_frameRate->currentData().toString();
    s.bitDepth = m_bitDepth->currentData().toInt();
    if (m_audioBitrate->count() > 0)
        s.audioBitrateKbps = m_audioBitrate->currentData().toInt();
    s.audioChannels = m_channels->currentData().toInt();
    s.audioSampleRate = m_sampleRate->currentData().toInt();
    s.allAudioTracks = m_tracks->currentIndex() == 1;
    s.keepSubtitles = m_keepSubtitles->isChecked();
    s.trimStartEnabled = m_trimStart->isChecked();
    s.trimStart = toSeconds(m_trimStartTime->time());
    s.trimEndEnabled = m_trimEnd->isChecked();
    s.trimEnd = toSeconds(m_trimEndTime->time());
    s.stripMetadata = m_stripMetadata->isChecked();
    s.extraArgs = m_extraArgs->text().trimmed();
}

void ConvertPage::onSimpleEdited()
{
    if (m_loading)
        return;
    readSimpleWidgets();
    const ConvertSettings before = m_settings;
    m_settings.normalize();
    if (m_settings == before)
        refreshDependents();   // the common case: nothing else needs rebuilding
    else
        populate();
    afterEdit();
}

void ConvertPage::onContainerChanged()
{
    if (m_loading)
        return;
    readSimpleWidgets();
    m_settings.container = m_container->currentData().toString();
    m_settings.normalize();   // swaps in the format's default codecs where the old ones do not fit
    populate();
    afterEdit();
}

void ConvertPage::onVideoEncoderChanged()
{
    if (m_loading)
        return;
    readSimpleWidgets();
    m_settings.videoEncoder = m_videoEncoder->currentData().toString();
    if (const VideoEncoderDef* def = Codecs::videoEncoder(m_settings.videoEncoder)) {
        // Quality numbers mean different things to different encoders: start from this one's default.
        m_settings.videoQuality = def->qDefault;
        m_settings.videoOption = def->optionDefault;
    }
    m_settings.normalize();
    populate();
    afterEdit();
}

void ConvertPage::onAudioEncoderChanged()
{
    if (m_loading)
        return;
    readSimpleWidgets();
    m_settings.audioEncoder = m_audioEncoder->currentData().toString();
    if (const AudioEncoderDef* def = Codecs::audioEncoder(m_settings.audioEncoder)) {
        if (!def->lossless && m_settings.audioBitrateKbps != 0 && !def->bitrates.contains(m_settings.audioBitrateKbps))
            m_settings.audioBitrateKbps = def->defaultBitrate;
    }
    m_settings.normalize();
    populate();
    afterEdit();
}

void ConvertPage::afterEdit()
{
    syncPresetSelection();
    updateState();
}

QString ConvertPage::encoderProblem() const
{
    const Toolchain* toolchain = ctx().toolchain;
    const ContainerDef* container = Codecs::container(m_settings.container);
    if (!toolchain->available() || !container)
        return QString();
    if (!container->audioOnly) {
        if (const VideoEncoderDef* def = Codecs::videoEncoder(m_settings.videoEncoder)) {
            if (!toolchain->hasEncoder(def->id)) {
                if (def->isHardware() && !toolchain->hardwareProbeFinished())
                    return tr("Checking which hardware encoders work on this computer…");
                return tr("%1 is not available on this computer").arg(def->label);
            }
        }
    }
    if (const AudioEncoderDef* def = Codecs::audioEncoder(m_settings.audioEncoder)) {
        if (!toolchain->hasEncoder(def->id))
            return tr("%1 is not available in this FFmpeg").arg(def->label);
    }
    return QString();
}

void ConvertPage::updateState()
{
    // New hardware encoders may have been found (or ffmpeg replaced) since the lists were built.
    if (!m_loading && capabilitySignature() != m_populatedFor)
        populate();

    const ConvertSettings& s = m_settings;
    const HwDevices devices = ctx().toolchain->hwDevices();
    const QString folder = m_folder->folder();
    const QString problem = encoderProblem();

    auto build = [&](const MediaInfo& info) {
        if (problem.isEmpty())
            return checkedByFfmpeg(Commands::convert(info, s, devices));
        CommandResult blocked;
        blocked.error = problem;
        return blocked;
    };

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
        const CommandResult result = build(info);
        m_results.insert(path, result);
        if (result.ok()) {
            const QString output = planBatchOutput(path, folder, s.container, taken);
            m_outputs.insert(path, output);
            m_files->setStatus(path, QFileInfo(output).fileName());
            ++ready;
        } else {
            m_files->setStatus(path, result.error, true);
        }
    }

    const MediaInfo shown = m_files->currentMedia();
    if (shown.valid) {
        commandPreview()->showResult(m_results.value(shown.path), m_outputs.value(shown.path));
    } else if (paths.isEmpty()) {
        // Nothing listed yet: show what the settings would do to a typical file.
        CommandResult example = build(MediaInfo::placeholder());
        if (example.ok())
            example.notes << tr("An example for a typical file. Add files to see the real command.");
        commandPreview()->showResult(example, QStringLiteral("output.") + s.container);
    } else {
        commandPreview()->setPlaceholder(tr("Reading the files…"));
    }

    primaryButton()->setText(ready > 1 ? tr("Convert %1 files").arg(ready)
                                       : (ready == 1 ? tr("Convert 1 file") : tr("Convert")));
    primaryButton()->setEnabled(engineReady() && ready > 0 && !m_files->isProbing());
}

void ConvertPage::queueJobs()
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
