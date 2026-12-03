#include "ui/widgets/outputpicker.h"

#include "core/appsettings.h"
#include "core/codecs.h"
#include "core/jobqueue.h"
#include "core/outputnaming.h"
#include "ui/uiutil.h"

#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>

OutputPicker::OutputPicker(const AppContext& context, QWidget* parent)
    : QWidget(parent)
    , m_context(context)
{
    m_edit = new QLineEdit(this);
    m_edit->setObjectName(QStringLiteral("outputPathEdit"));
    m_edit->setPlaceholderText(tr("Where to save the result"));
    connect(m_edit, &QLineEdit::textChanged, this, &OutputPicker::pathChanged);

    auto* label = new QLabel(tr("Save &as:"), this);
    label->setBuddy(m_edit);

    m_browseButton = new QPushButton(tr("Browse…"), this);
    m_browseButton->setObjectName(QStringLiteral("outputBrowseButton"));
    m_browseButton->setIcon(UiUtil::themeIcon({QStringLiteral("document-save-as")}, QStyle::SP_DialogSaveButton));
    connect(m_browseButton, &QPushButton::clicked, this, &OutputPicker::browse);

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(label);
    layout->addWidget(m_edit, 1);
    layout->addWidget(m_browseButton);
}

void OutputPicker::suggest(const QString& path)
{
    if (path.isEmpty()) {
        clear();
        return;
    }
    m_extension = QFileInfo(path).suffix();
    const QString unique = OutputNaming::uniquePath(path, m_context.queue->reservedOutputs());
    m_proposedText = QDir::toNativeSeparators(unique);
    setPath(unique);
}

void OutputPicker::propose(const QString& path)
{
    if (hasUserPath() && !path.isEmpty())
        setExtension(QFileInfo(path).suffix());
    else
        suggest(path);
}

void OutputPicker::setPath(const QString& path)
{
    m_edit->setText(QDir::toNativeSeparators(path));   // emits pathChanged only if the text differs
}

void OutputPicker::setExtension(const QString& extension)
{
    m_extension = extension;
    const QString text = QDir::fromNativeSeparators(m_edit->text().trimmed());
    if (text.isEmpty() || namesFolder(text))
        return;
    const bool proposed = !hasUserPath();
    // A name with no real extension ("trip v1.2") keeps all of its text.
    const QString changed = hasKnownExtension(text) ? OutputNaming::withExtension(text, extension)
                                                    : text + QLatin1Char('.') + extension;
    if (proposed)
        m_proposedText = QDir::toNativeSeparators(changed);
    setPath(changed);
}

void OutputPicker::clear()
{
    m_proposedText.clear();
    m_extension.clear();
    m_edit->clear();
}

bool OutputPicker::hasUserPath() const
{
    const QString text = m_edit->text();
    return !text.trimmed().isEmpty() && text != m_proposedText;
}

bool OutputPicker::hasKnownExtension(const QString& path) const
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix.isEmpty())
        return false;
    static const QStringList subtitleExtensions{"srt", "ass", "ssa", "vtt", "sup"};
    return suffix == m_extension.toLower() || UiUtil::looksLikeMedia(path)
        || Codecs::containerForExtension(suffix) || subtitleExtensions.contains(suffix);
}

bool OutputPicker::namesFolder(const QString& text) const
{
    return text.endsWith(QLatin1Char('/')) || QFileInfo(absolute(text)).isDir();
}

QString OutputPicker::absolute(const QString& text) const
{
    return QDir::isRelativePath(text)
        ? QDir::cleanPath(QDir(m_context.settings->lastOutputFolder()).absoluteFilePath(text))
        : QDir::cleanPath(text);
}

QString OutputPicker::path() const
{
    const QString text = QDir::fromNativeSeparators(m_edit->text().trimmed());
    if (text.isEmpty())
        return QString();
    QString path = absolute(text);
    if (namesFolder(text)) {
        // "Save into this folder", under the proposed name.
        const QString proposed = QDir::fromNativeSeparators(m_proposedText);
        if (proposed.isEmpty())
            return QString();
        const QString name = m_extension.isEmpty() ? proposed : OutputNaming::withExtension(proposed, m_extension);
        return QDir(path).filePath(QFileInfo(name).fileName());
    }
    // Without an extension ffmpeg cannot tell which format to write.
    if (!m_extension.isEmpty() && !QFileInfo(path).fileName().isEmpty() && !hasKnownExtension(path))
        path += QLatin1Char('.') + m_extension;
    return path;
}

void OutputPicker::browse()
{
    const QString current = path();
    const QString start = current.isEmpty() ? m_context.settings->lastOutputFolder() : current;
    // The page asks about replacing an existing file when the job is queued.
    QString chosen = QFileDialog::getSaveFileName(window(), tr("Save as"), start, tr("All files (*)"), nullptr,
                                                  QFileDialog::DontConfirmOverwrite);
    if (chosen.isEmpty())
        return;
    const QString previousSuffix = QFileInfo(current).suffix();
    if (QFileInfo(chosen).suffix().isEmpty() && !previousSuffix.isEmpty())
        chosen += QLatin1Char('.') + previousSuffix;
    m_context.settings->setLastOutputFolder(QFileInfo(chosen).absolutePath());
    setPath(chosen);
}

OutputFolderPicker::OutputFolderPicker(const AppContext& context, const QString& settingsKey, QWidget* parent)
    : QWidget(parent)
    , m_context(context)
    , m_settingsKey(settingsKey)
{
    m_combo = new QComboBox(this);
    m_combo->setObjectName(QStringLiteral("outputFolderCombo"));
    m_combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_combo->setMinimumContentsLength(24);
    m_combo->addItem(tr("Same folder as each source file"));
    m_combo->addItem(tr("Choose a folder…"));

    auto* label = new QLabel(tr("Sa&ve to:"), this);
    label->setBuddy(m_combo);

    m_browseButton = new QPushButton(tr("Browse…"), this);
    m_browseButton->setObjectName(QStringLiteral("outputFolderBrowseButton"));
    m_browseButton->setIcon(UiUtil::themeIcon({QStringLiteral("folder-open")}, QStyle::SP_DirOpenIcon));
    connect(m_browseButton, &QPushButton::clicked, this, &OutputFolderPicker::browse);

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(label);
    layout->addWidget(m_combo, 1);
    layout->addWidget(m_browseButton);

    const QString stored = m_context.settings->value(m_settingsKey + QStringLiteral("/folder")).toString();
    if (!stored.isEmpty() && QFileInfo(stored).isDir()) {
        m_customFolder = stored;
        m_combo->setItemText(1, QDir::toNativeSeparators(stored));
        if (m_context.settings->value(m_settingsKey + QStringLiteral("/mode"), 0).toInt() == 1)
            m_combo->setCurrentIndex(1);
    }

    connect(m_combo, &QComboBox::activated, this, [this](int index) {
        if (index == 1 && m_customFolder.isEmpty()) {
            browse();
            return;
        }
        save();
        emit folderChanged();
    });
}

QString OutputFolderPicker::folder() const
{
    return m_combo->currentIndex() == 1 ? m_customFolder : QString();
}

void OutputFolderPicker::setFolder(const QString& folder)
{
    const QSignalBlocker blocker(m_combo);
    if (folder.isEmpty()) {
        m_combo->setCurrentIndex(0);
    } else {
        m_customFolder = folder;
        m_combo->setItemText(1, QDir::toNativeSeparators(folder));
        m_combo->setCurrentIndex(1);
    }
    save();
    emit folderChanged();
}

void OutputFolderPicker::browse()
{
    const QString start = m_customFolder.isEmpty() ? m_context.settings->lastOutputFolder() : m_customFolder;
    const QString chosen = QFileDialog::getExistingDirectory(window(), tr("Save to folder"), start);
    if (chosen.isEmpty()) {
        // Nothing chosen: do not leave "Choose a folder…" selected as if it were one.
        if (m_customFolder.isEmpty()) {
            const QSignalBlocker blocker(m_combo);
            m_combo->setCurrentIndex(0);
        }
        return;
    }
    m_context.settings->setLastOutputFolder(chosen);
    setFolder(chosen);
}

void OutputFolderPicker::save()
{
    m_context.settings->setValue(m_settingsKey + QStringLiteral("/mode"), m_combo->currentIndex());
    m_context.settings->setValue(m_settingsKey + QStringLiteral("/folder"), m_customFolder);
}
