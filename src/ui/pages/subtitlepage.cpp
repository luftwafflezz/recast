#include "ui/pages/subtitlepage.h"

#include "core/appsettings.h"
#include "core/codecs.h"
#include "core/outputnaming.h"
#include "core/subtitletext.h"
#include "core/timefmt.h"
#include "core/toolchain.h"
#include "ui/toolicons.h"
#include "ui/uiutil.h"
#include "ui/widgets/commandpreview.h"
#include "ui/widgets/framepreview.h"
#include "ui/widgets/outputpicker.h"
#include "ui/widgets/sourcepicker.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSlider>
#include <QVBoxLayout>

#include <cmath>

namespace {

using Action = SubtitleOptions::Action;

bool isPictureSubtitleFile(const QString& path)
{
    static const QStringList suffixes = {"sup", "idx"};
    return suffixes.contains(QFileInfo(path).suffix().toLower());
}

// Picture subtitle files (.sup, .idx) are included so that they reach the
// subtitle field, which explains why they can't be used, instead of replacing the video.
bool isSubtitleFile(const QString& path)
{
    static const QStringList suffixes = {"srt", "ass", "ssa", "vtt"};
    return suffixes.contains(QFileInfo(path).suffix().toLower()) || isPictureSubtitleFile(path);
}

// When the first line of a subtitle file appears, so the preview can open on
// a frame that actually shows text. Returns -1 when it cannot tell.
double firstCueTime(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return -1;
    const QString text = QString::fromUtf8(file.read(64 * 1024));
    // SRT "00:00:01,500 -->", WebVTT "00:01.500 -->" or "00:00:01.500 -->".
    static const QRegularExpression arrow(QStringLiteral("(?:(\\d+):)?(\\d{1,2}):(\\d{2})[.,](\\d{1,3})\\s*-->"));
    // ASS "Dialogue: 0,0:00:01.50,..."
    static const QRegularExpression dialogue(QStringLiteral("Dialogue:[^,]*,(\\d+):(\\d{2}):(\\d{2})\\.(\\d{1,3})"));
    QRegularExpressionMatch match = arrow.match(text);
    if (!match.hasMatch())
        match = dialogue.match(text);
    if (!match.hasMatch())
        return -1;
    const QString fraction = match.captured(4);
    return match.captured(1).toInt() * 3600 + match.captured(2).toInt() * 60 + match.captured(3).toInt()
        + fraction.toInt() / std::pow(10.0, fraction.size());
}

} // namespace

SubtitlePage::SubtitlePage(const AppContext& context, QWidget* parent)
    : ToolPage(context, parent)
{
    m_output = new OutputPicker(context);
    QVBoxLayout* content = buildPage(m_output);

    m_source = new SourcePicker(context, this);

    m_action = new QComboBox(this);
    m_action->setObjectName(QStringLiteral("actionCombo"));
    m_action->addItem(tr("Burn into the picture"), int(Action::BurnIn));
    m_action->addItem(tr("Add as a selectable track"), int(Action::AddTrack));
    m_action->addItem(tr("Extract a track to a file"), int(Action::Extract));
    m_actionHint = UiUtil::hintLabel(QString(), this);

    m_origin = new QComboBox(this);
    m_origin->setObjectName(QStringLiteral("originCombo"));
    m_origin->addItem(tr("From a subtitle file"));
    m_origin->addItem(tr("From a track in the video"));

    m_fileEdit = new QLineEdit(this);
    m_fileEdit->setObjectName(QStringLiteral("subtitleFileEdit"));
    m_fileEdit->setPlaceholderText(tr("An .srt, .ass or .vtt file"));
    auto* fileBrowse = new QPushButton(tr("Browse…"), this);
    fileBrowse->setObjectName(QStringLiteral("subtitleBrowseButton"));
    m_fileRow = new QWidget(this);
    auto* fileLayout = new QHBoxLayout(m_fileRow);
    fileLayout->setContentsMargins(0, 0, 0, 0);
    fileLayout->addWidget(m_fileEdit, 1);
    fileLayout->addWidget(fileBrowse);

    m_charset = new QComboBox(this);
    m_charset->setObjectName(QStringLiteral("charsetCombo"));
    for (const auto& [name, label] : SubtitleText::legacyEncodings())
        m_charset->addItem(label, name);
    m_charset->setToolTip(tr("This subtitle file is not in UTF-8, so the language it was written for decides how "
                             "its letters are read. If accented or other letters look wrong in the preview, "
                             "try another one."));

    m_trackCombo = new QComboBox(this);
    m_trackCombo->setObjectName(QStringLiteral("trackCombo"));

    m_size = new QComboBox(this);
    m_size->setObjectName(QStringLiteral("sizeCombo"));
    m_size->addItem(tr("Default"), 0);
    m_size->addItem(tr("Small"), 12);
    m_size->addItem(tr("Medium"), 16);
    m_size->addItem(tr("Large"), 22);
    m_size->addItem(tr("Extra large"), 28);
    m_size->setToolTip(tr("Default keeps the size the subtitle file asks for."));

    m_position = new QComboBox(this);
    m_position->setObjectName(QStringLiteral("positionCombo"));
    m_position->addItem(tr("Bottom"));
    m_position->addItem(tr("Top"));

    m_quality = new QComboBox(this);
    m_quality->setObjectName(QStringLiteral("qualityCombo"));
    m_quality->addItem(tr("High quality"), 0);
    m_quality->addItem(tr("Balanced"), 1);
    m_quality->addItem(tr("Small file"), 2);
    m_quality->setCurrentIndex(1);
    m_quality->setToolTip(tr("Burning in re-encodes the picture; this sets how strongly it is compressed."));

    m_language = new QLineEdit(this);
    m_language->setObjectName(QStringLiteral("languageEdit"));
    m_language->setText(QStringLiteral("eng"));
    m_language->setMaxLength(8);
    m_language->setMaximumWidth(90);
    m_language->setToolTip(tr("Three-letter language code shown by players, such as eng, fra, deu or spa."));

    m_makeDefault = new QCheckBox(tr("Show these subtitles by default"), this);
    m_makeDefault->setObjectName(QStringLiteral("defaultCheck"));
    m_makeDefault->setChecked(true);

    m_form = new QFormLayout;
    m_form->setContentsMargins(0, 0, 0, 0);
    m_form->addRow(tr("&Subtitles:"), m_origin);
    m_form->addRow(tr("F&ile:"), m_fileRow);
    m_form->addRow(tr("Text &encoding:"), m_charset);
    m_form->addRow(tr("T&rack:"), m_trackCombo);
    m_form->addRow(tr("Text si&ze:"), m_size);
    m_form->addRow(tr("&Position:"), m_position);
    m_form->addRow(tr("Q&uality:"), m_quality);
    m_form->addRow(tr("&Language:"), m_language);
    m_form->addRow(QString(), m_makeDefault);

    m_preview = new FramePreview(context.toolchain, this);
    m_preview->setCaption(tr("Preview"));
    m_previewSlider = new QSlider(Qt::Horizontal, this);
    m_previewSlider->setObjectName(QStringLiteral("previewSlider"));
    m_previewSlider->setToolTip(tr("Move through the video to check how the subtitles look."));
    m_previewTime = new QLabel(this);
    m_previewBox = new QWidget(this);
    auto* sliderRow = new QHBoxLayout;
    sliderRow->setContentsMargins(0, 0, 0, 0);
    sliderRow->addWidget(m_previewSlider, 1);
    sliderRow->addWidget(m_previewTime);
    auto* previewLayout = new QVBoxLayout(m_previewBox);
    previewLayout->setContentsMargins(0, 0, 0, 0);
    previewLayout->addWidget(m_preview, 1);
    previewLayout->addLayout(sliderRow);

    auto* formHolder = new QVBoxLayout;
    formHolder->setContentsMargins(0, 0, 0, 0);
    formHolder->addLayout(m_form);
    formHolder->addStretch(1);

    auto* body = new QHBoxLayout;
    body->setContentsMargins(0, 0, 0, 0);
    body->addLayout(formHolder, 2);
    body->addWidget(m_previewBox, 3);

    auto* actionLabel = new QLabel(tr("A&ction:"), this);
    actionLabel->setBuddy(m_action);
    auto* actionRow = new QHBoxLayout;
    actionRow->setContentsMargins(0, 0, 0, 0);
    actionRow->addWidget(actionLabel);
    actionRow->addWidget(m_action);
    actionRow->addWidget(m_actionHint, 1);

    content->addWidget(m_source);
    content->addLayout(actionRow);
    content->addLayout(body, 1);

    connect(m_source, &SourcePicker::mediaChanged, this, &SubtitlePage::onSourceChanged);
    connect(m_action, &QComboBox::currentIndexChanged, this, [this] {
        if (m_updating)
            return;
        refreshRows();
        suggestOutput();
        updateState();
    });
    connect(m_origin, &QComboBox::currentIndexChanged, this, [this] {
        if (m_updating)
            return;
        refreshRows();
        updateState();
    });
    connect(m_fileEdit, &QLineEdit::textChanged, this, &SubtitlePage::onSubtitleFileChanged);
    connect(fileBrowse, &QPushButton::clicked, this, &SubtitlePage::browseSubtitleFile);
    connect(m_trackCombo, &QComboBox::currentIndexChanged, this, [this] {
        if (m_updating)
            return;
        m_track = qMax(0, m_trackCombo->currentData().toInt());
        suggestOutput();
        updateState();
    });
    for (QComboBox* combo : {m_charset, m_size, m_position, m_quality})
        connect(combo, &QComboBox::currentIndexChanged, this, [this] {
            if (!m_updating)
                updateState();
        });
    connect(m_language, &QLineEdit::textChanged, this, [this] {
        if (!m_updating)
            updateState();
    });
    connect(m_makeDefault, &QCheckBox::toggled, this, [this] {
        if (!m_updating)
            updateState();
    });
    connect(m_previewSlider, &QSlider::valueChanged, this, [this] {
        if (!m_updating)
            updateState();
    });
    connect(m_output, &OutputPicker::pathChanged, this, &SubtitlePage::updateState);
    connect(primaryButton(), &QPushButton::clicked, this, &SubtitlePage::queueJob);

    fillTracks();
    refreshRows();
    updateState();
}

QString SubtitlePage::title() const
{
    return tr("Subtitles");
}

QString SubtitlePage::description() const
{
    return tr("Burn subtitles into a video, add them as a track, or save a track to a file.");
}

QIcon SubtitlePage::icon() const
{
    return UiUtil::themeIcon({QStringLiteral("add-subtitle"), QStringLiteral("media-view-subtitles-symbolic")},
                             ToolIcons::icon(ToolIcons::Tool::Subtitles));
}

void SubtitlePage::addFiles(const QStringList& paths)
{
    QString video;
    QString subtitles;
    for (const QString& path : paths) {
        if (isSubtitleFile(path)) {
            if (subtitles.isEmpty())
                subtitles = path;
        } else if (video.isEmpty()) {
            video = path;
        }
    }
    if (!subtitles.isEmpty()) {
        // A subtitle file only makes sense for the two actions that use one.
        if (Action(m_action->currentData().toInt()) == Action::Extract)
            m_action->setCurrentIndex(m_action->findData(int(Action::BurnIn)));
        m_origin->setCurrentIndex(0);
        m_fileEdit->setText(QDir::toNativeSeparators(QFileInfo(subtitles).absoluteFilePath()));
    }
    if (!video.isEmpty())
        m_source->setPath(video);
}

void SubtitlePage::saveState()
{
    AppSettings* settings = ctx().settings;
    settings->setValue(QStringLiteral("subtitles/action"), m_action->currentData().toInt());
    settings->setValue(QStringLiteral("subtitles/size"), m_size->currentData().toInt());
    settings->setValue(QStringLiteral("subtitles/top"), m_position->currentIndex() == 1);
    settings->setValue(QStringLiteral("subtitles/quality"), m_quality->currentData().toInt());
    settings->setValue(QStringLiteral("subtitles/language"), m_language->text());
}

void SubtitlePage::restoreState()
{
    const AppSettings* settings = ctx().settings;
    SubtitleOptions restored = options();
    restored.action = Action(qBound(0, settings->value(QStringLiteral("subtitles/action"), 0).toInt(), 2));
    restored.fromFile = restored.action != Action::Extract;
    restored.fontSize = settings->value(QStringLiteral("subtitles/size"), 0).toInt();
    restored.top = settings->value(QStringLiteral("subtitles/top"), false).toBool();
    restored.quality = settings->value(QStringLiteral("subtitles/quality"), 1).toInt();
    restored.language = settings->value(QStringLiteral("subtitles/language"), QStringLiteral("eng")).toString();
    setOptions(restored);
}

SubtitleOptions SubtitlePage::options() const
{
    SubtitleOptions options;
    options.action = Action(m_action->currentData().toInt());
    if (options.action == Action::AddTrack)
        options.fromFile = true;
    else if (options.action == Action::Extract)
        options.fromFile = false;
    else
        options.fromFile = m_origin->currentIndex() == 0;

    const QString file = QDir::fromNativeSeparators(m_fileEdit->text().trimmed());
    options.subtitleFile = file.isEmpty() ? QString() : QFileInfo(file).absoluteFilePath();
    if (options.fromFile && needsCharset(options.subtitleFile))
        options.charset = m_charset->currentData().toString();
    options.track = m_track;
    options.fontSize = m_size->currentData().toInt();
    options.top = m_position->currentIndex() == 1;
    options.language = m_language->text().trimmed();
    options.makeDefault = m_makeDefault->isChecked();
    options.quality = m_quality->currentData().toInt();
    options.scaleByReference = ctx().toolchain->scaleTakesReference();
    return options;
}

void SubtitlePage::setOptions(const SubtitleOptions& options)
{
    m_updating = true;
    m_action->setCurrentIndex(qMax(0, m_action->findData(int(options.action))));
    m_origin->setCurrentIndex(options.fromFile ? 0 : 1);
    if (!options.subtitleFile.isEmpty())
        m_fileEdit->setText(QDir::toNativeSeparators(options.subtitleFile));
    if (!options.charset.isEmpty()) {
        int index = m_charset->findData(options.charset, Qt::UserRole, Qt::MatchFixedString);
        if (index < 0) {
            // An encoding outside the usual list, still one iconv knows.
            m_charset->addItem(options.charset, options.charset);
            index = m_charset->count() - 1;
        }
        m_charset->setCurrentIndex(index);
    }
    m_track = qMax(0, options.track);
    m_size->setCurrentIndex(qMax(0, m_size->findData(options.fontSize)));
    m_position->setCurrentIndex(options.top ? 1 : 0);
    const int quality = m_quality->findData(options.quality);
    m_quality->setCurrentIndex(quality >= 0 ? quality : 1);
    m_language->setText(options.language);
    m_makeDefault->setChecked(options.makeDefault);
    m_updating = false;

    fillTracks();
    refreshRows();
    onSubtitleFileChanged();   // also suggests an output and refreshes everything
}

QString SubtitlePage::outputPath() const
{
    return m_output->path();
}

void SubtitlePage::setOutputPath(const QString& path)
{
    m_output->setPath(path);
}

void SubtitlePage::browseSubtitleFile()
{
    const QString file = QFileDialog::getOpenFileName(window(), tr("Choose a subtitle file"),
                                                      ctx().settings->lastInputFolder(), UiUtil::subtitleFilter());
    if (!file.isEmpty())
        m_fileEdit->setText(QDir::toNativeSeparators(file));
}

void SubtitlePage::onSourceChanged()
{
    fillTracks();
    const MediaInfo& media = m_source->media();
    m_updating = true;
    m_previewSlider->setRange(0, media.valid ? qMax(0, int(media.duration * 10)) : 0);
    m_updating = false;
    m_lastPreview.reset();
    onSubtitleFileChanged();
}

void SubtitlePage::onSubtitleFileChanged()
{
    if (m_updating)
        return;
    // Open the preview on a frame where the first line is on screen.
    const SubtitleOptions current = options();
    if (current.fromFile && m_source->hasMedia()) {
        const double cue = firstCueTime(current.subtitleFile);
        if (cue >= 0) {
            m_updating = true;
            m_previewSlider->setValue(qBound(0, int((cue + 0.5) * 10), m_previewSlider->maximum()));
            m_updating = false;
        }
    }
    suggestOutput();
    updateState();
}

void SubtitlePage::fillTracks()
{
    m_updating = true;
    m_trackCombo->clear();
    const QList<StreamInfo> tracks = m_source->hasMedia() ? m_source->media().subtitleStreams() : QList<StreamInfo>();
    for (const StreamInfo& track : tracks)
        m_trackCombo->addItem(track.trackLabel(), track.typeIndex);
    if (tracks.isEmpty()) {
        m_trackCombo->addItem(m_source->hasMedia() ? tr("This video has no subtitle tracks") : tr("Choose a video first"), -1);
        m_trackCombo->setEnabled(false);
    } else {
        m_trackCombo->setEnabled(true);
        if (m_track >= tracks.size())
            m_track = 0;
        m_trackCombo->setCurrentIndex(m_track);
    }
    m_updating = false;
}

void SubtitlePage::refreshRows()
{
    const SubtitleOptions current = options();
    const bool burn = current.action == Action::BurnIn;
    const bool add = current.action == Action::AddTrack;
    const bool extract = current.action == Action::Extract;

    m_form->setRowVisible(m_origin, burn);
    m_form->setRowVisible(m_fileRow, add || (burn && current.fromFile));
    m_form->setRowVisible(m_charset, !current.charset.isEmpty());
    m_form->setRowVisible(m_trackCombo, extract || (burn && !current.fromFile));
    m_form->setRowVisible(m_size, burn);
    m_form->setRowVisible(m_position, burn);
    m_form->setRowVisible(m_quality, burn);
    m_form->setRowVisible(m_language, add);
    m_form->setRowVisible(m_makeDefault, add);
    m_previewBox->setVisible(burn);

    if (burn) {
        m_actionHint->setText(tr("The text becomes part of the picture: it shows everywhere and can't be "
                                 "turned off. The video is re-encoded."));
        primaryButton()->setText(tr("Burn in subtitles"));
    } else if (add) {
        m_actionHint->setText(tr("The subtitles are stored beside the picture and can be switched on or off "
                                 "in the player. Nothing is re-encoded, so it is quick and lossless."));
        primaryButton()->setText(tr("Add subtitle track"));
    } else {
        m_actionHint->setText(tr("Saves one of the video's own subtitle tracks as a separate file."));
        primaryButton()->setText(tr("Extract subtitles"));
    }
}

bool SubtitlePage::needsCharset(const QString& subtitleFile) const
{
    if (subtitleFile.isEmpty() || isPictureSubtitleFile(subtitleFile))
        return false;
    // Read again only when another file is chosen or the file changes on disk.
    // Text subtitles are small; anything large is not one, and is not read whole.
    const QFileInfo info(subtitleFile);
    if (info.size() > 20 * 1024 * 1024)
        return false;
    const QString key = info.absoluteFilePath() + QLatin1Char('|') + QString::number(info.size())
        + QLatin1Char('|') + QString::number(info.lastModified().toMSecsSinceEpoch());
    if (key != m_charsetCheckedFor) {
        m_charsetCheckedFor = key;
        m_needsCharset = info.isFile() && !SubtitleText::readableAsIs(subtitleFile);
    }
    return m_needsCharset;
}

void SubtitlePage::suggestOutput()
{
    if (!m_source->hasMedia()) {
        m_output->clear();
        m_suggestedFor.clear();
        return;
    }
    const MediaInfo& media = m_source->media();
    const SubtitleOptions current = options();
    const QString extension = Commands::subtitleExtension(media, current);

    QString suffix = QStringLiteral("-subtitled");
    if (current.action == Action::AddTrack) {
        suffix = QStringLiteral("-subs");
    } else if (current.action == Action::Extract) {
        // "film.eng.srt" is the naming players look for next to "film.mkv".
        const QList<StreamInfo> tracks = media.subtitleStreams();
        const QString language = current.track < tracks.size() ? tracks.at(current.track).language : QString();
        suffix = QLatin1Char('.') + (language.isEmpty() || language == QLatin1String("und")
                                         ? QStringLiteral("track%1").arg(current.track + 1) : language);
    }
    const QString key = media.path + QLatin1Char('|') + suffix + QLatin1Char('|') + extension;
    if (key == m_suggestedFor)
        return;
    const bool sameVideo = m_suggestedFor.startsWith(media.path + QLatin1Char('|'));
    m_suggestedFor = key;
    const QString proposal = OutputNaming::buildPath(media.path, QString(), suffix, extension);
    // A new video gets a new name; for the same one, a name the user typed stays.
    if (sameVideo)
        m_output->propose(proposal);
    else
        m_output->suggest(proposal);
}

void SubtitlePage::updateState()
{
    if (m_updating)
        return;
    refreshRows();
    m_previewTime->setText(TimeFmt::clock(m_previewSlider->value() / 10.0));

    if (!m_source->hasMedia()) {
        if (m_source->isLoading())
            commandPreview()->setPlaceholder(tr("Reading the file…"));
        else if (m_source->path().isEmpty())
            commandPreview()->setPlaceholder(tr("Choose a video."));
        else
            commandPreview()->setProblem(tr("This file can't be used: %1").arg(m_source->media().error));
        primaryButton()->setEnabled(false);
        m_preview->showMessage(tr("Choose a video to see it here"));
        m_lastPreview.reset();
        return;
    }

    const MediaInfo& media = m_source->media();
    const SubtitleOptions current = options();

    // Text size and position only apply to text subtitles; image tracks are drawn as they are.
    const QList<StreamInfo> tracks = media.subtitleStreams();
    const bool imageTrack = current.action == Action::BurnIn && !current.fromFile && current.track < tracks.size()
        && Codecs::isBitmapSubtitle(tracks.at(current.track).codec);
    m_size->setEnabled(!imageTrack);
    m_position->setEnabled(!imageTrack);

    CommandResult result;
    if (current.action != Action::Extract && current.fromFile && !current.subtitleFile.isEmpty()
        && !QFileInfo(current.subtitleFile).isFile())
        result.error = tr("The subtitle file was not found");
    else
        result = checkedByFfmpeg(Commands::subtitles(media, current));
    if (result.ok() && imageTrack)
        result.notes << tr("This track holds pictures of text (as on Blu-ray and DVD), so size and position can't be changed.");
    if (result.ok() && !current.charset.isEmpty())
        result.notes << tr("The subtitle file is not in UTF-8. It is read as %1; choose another text encoding "
                           "if letters come out wrong.").arg(m_charset->currentText());

    commandPreview()->showResult(result, outputPath());
    primaryButton()->setEnabled(engineReady() && result.ok() && !outputPath().isEmpty());
    updatePreview(current, result.ok());
}

void SubtitlePage::updatePreview(const SubtitleOptions& options, bool usable)
{
    if (options.action != Action::BurnIn)
        return;
    const MediaInfo& media = m_source->media();
    const StreamInfo* video = media.primaryVideo();
    if (!video) {
        m_preview->showMessage(tr("This file has no video"));
        m_lastPreview.reset();
        return;
    }

    FrameGrabber::Request request;
    request.path = media.path;
    request.time = m_previewSlider->value() / 10.0;
    request.maxWidth = 640;
    request.videoIndex = video->typeIndex;
    const QList<StreamInfo> tracks = media.subtitleStreams();
    const QString trackCodec = !options.fromFile && options.track < tracks.size() ? tracks.at(options.track).codec
                                                                                 : QString();
    if (usable && (options.fromFile || Codecs::isTextSubtitle(trackCodec))) {
        // The same filter the job will use, so the preview is what you get.
        request.preFilter = Commands::subtitleFilter(media, options);
        request.copyTimestamps = true;   // without it the filter would see time zero
    } else if (usable && Codecs::isBitmapSubtitle(trackCodec)) {
        request.pictureSubtitleTrack = options.track;   // overlaid as the job does
    }
    if (m_lastPreview && *m_lastPreview == request)
        return;
    m_lastPreview = request;
    m_preview->showFrame(request);
}

void SubtitlePage::queueJob()
{
    if (!m_source->hasMedia())
        return;
    const MediaInfo& media = m_source->media();
    const SubtitleOptions current = options();
    const CommandResult result = checkedByFfmpeg(Commands::subtitles(media, current));
    if (!result.ok())
        return;
    QStringList inputs{media.path};
    if (current.fromFile && current.action != Action::Extract)
        inputs << current.subtitleFile;
    Job job = makeJob(result, inputs, outputPath());
    if (!confirmOutput(job))
        return;
    submit(job);
    m_suggestedFor.clear();
    suggestOutput();   // a fresh name for the next job on the same video
}
