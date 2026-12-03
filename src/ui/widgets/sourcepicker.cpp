#include "ui/widgets/sourcepicker.h"

#include "core/appsettings.h"
#include "core/prober.h"
#include "ui/toolpage.h"
#include "ui/uiutil.h"

#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMimeData>
#include <QPushButton>
#include <QVBoxLayout>

SourcePicker::SourcePicker(const AppContext& context, QWidget* parent)
    : QWidget(parent)
    , m_context(context)
{
    setAcceptDrops(true);

    m_pathEdit = new QLineEdit(this);
    m_pathEdit->setObjectName(QStringLiteral("sourcePathEdit"));
    m_pathEdit->setReadOnly(true);
    m_pathEdit->setPlaceholderText(tr("Drop a file here or click Browse…"));

    m_browseButton = new QPushButton(tr("&Browse…"), this);
    m_browseButton->setObjectName(QStringLiteral("sourceBrowseButton"));
    m_browseButton->setIcon(UiUtil::themeIcon({QStringLiteral("document-open")}, QStyle::SP_DialogOpenButton));
    connect(m_browseButton, &QPushButton::clicked, this, &SourcePicker::browse);

    m_summary = new QLabel(this);
    m_summary->setObjectName(QStringLiteral("sourceSummary"));
    m_summary->setWordWrap(true);   // a long summary wraps instead of widening the window
    UiUtil::styleAsHint(m_summary);

    auto* row = new QHBoxLayout;
    row->setContentsMargins(0, 0, 0, 0);
    row->addWidget(m_pathEdit, 1);
    row->addWidget(m_browseButton);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);
    layout->addLayout(row);
    layout->addWidget(m_summary);

    connect(m_context.prober, &Prober::probed, this, &SourcePicker::onProbed);
    connect(m_context.prober, &Prober::toolchainBecameAvailable, this, [this] {
        if (!m_path.isEmpty() && !m_loading && !m_media.valid)
            setPath(m_path);
    });
    updateSummary();
}

void SourcePicker::setPath(const QString& path)
{
    if (path.isEmpty()) {
        clear();
        return;
    }
    m_path = QFileInfo(path).absoluteFilePath();
    m_media = MediaInfo();
    m_loading = true;
    m_pathEdit->setText(QDir::toNativeSeparators(m_path));
    m_pathEdit->setToolTip(QDir::toNativeSeparators(m_path));
    updateSummary();
    emit mediaChanged();
    m_context.prober->probe(m_path);
}

void SourcePicker::clear()
{
    m_path.clear();
    m_media = MediaInfo();
    m_loading = false;
    m_pathEdit->clear();
    m_pathEdit->setToolTip(QString());
    updateSummary();
    emit mediaChanged();
}

void SourcePicker::browse()
{
    const QString file = QFileDialog::getOpenFileName(window(), tr("Choose a file"),
                                                      m_context.settings->lastInputFolder(),
                                                      UiUtil::mediaFilter());
    if (file.isEmpty())
        return;
    m_context.settings->setLastInputFolder(QFileInfo(file).absolutePath());
    setPath(file);
}

void SourcePicker::onProbed(const QString& path, const MediaInfo& info)
{
    // The answer for a file the user has already moved on from is ignored.
    if (!m_loading || path != m_path)
        return;
    m_loading = false;
    m_media = info;
    updateSummary();
    emit mediaChanged();
}

void SourcePicker::updateSummary()
{
    if (m_path.isEmpty())
        m_summary->setText(QString());
    else if (m_loading)
        m_summary->setText(tr("Reading…"));
    else if (m_media.valid)
        m_summary->setText(m_media.summary());
    else
        m_summary->setText(m_media.error.isEmpty() ? tr("This file could not be read") : m_media.error);
}

void SourcePicker::dragEnterEvent(QDragEnterEvent* event)
{
    if (UiUtil::hasLocalFiles(event->mimeData()))
        event->acceptProposedAction();
}

void SourcePicker::dropEvent(QDropEvent* event)
{
    const QStringList dropped = UiUtil::droppedPaths(event->mimeData());
    if (dropped.isEmpty())
        return;
    event->acceptProposedAction();
    // The page decides what each file is for: on Subtitles, a subtitle file
    // dropped here is the subtitle file, not a new video.
    for (QWidget* widget = parentWidget(); widget; widget = widget->parentWidget()) {
        if (auto* page = qobject_cast<ToolPage*>(widget)) {
            page->addFiles(dropped);
            return;
        }
    }
    setPath(dropped.first());
}
