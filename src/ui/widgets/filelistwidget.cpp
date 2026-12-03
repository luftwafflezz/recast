#include "ui/widgets/filelistwidget.h"

#include "core/appsettings.h"
#include "core/prober.h"
#include "core/timefmt.h"
#include "ui/uiutil.h"

#include <QContextMenuEvent>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QToolButton>

#include <algorithm>

namespace {

const QString kDash = QStringLiteral("–");

QString pathOf(const QTreeWidgetItem* item)
{
    return item->data(FileListWidget::NameColumn, Qt::UserRole).toString();
}

// The list is narrow, so the Audio column leaves out the sample rate (the
// tooltip has the full description) and the file name keeps its room.
QString shortAudioSummary(const MediaInfo& info)
{
    QStringList parts = info.audioSummary().split(QStringLiteral(" · "), Qt::SkipEmptyParts);
    parts.removeIf([](const QString& part) { return part.endsWith(QLatin1String("kHz")); });
    return parts.join(QStringLiteral(" · "));
}

} // namespace

FileListWidget::FileListWidget(Prober* prober, QWidget* parent)
    : QTreeWidget(parent)
    , m_prober(prober)
{
    setColumnCount(ColumnCount);
    setHeaderLabels({tr("Name"), tr("Length"), tr("Video"), tr("Audio"), tr("Size"), QString()});
    setRootIsDecorated(false);
    setUniformRowHeights(true);
    setAlternatingRowColors(true);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setAllColumnsShowFocus(true);
    setSortingEnabled(false);
    setTextElideMode(Qt::ElideMiddle);

    header()->setSectionsMovable(false);
    header()->setSectionsClickable(false);
    header()->setStretchLastSection(false);
    header()->setSectionResizeMode(NameColumn, QHeaderView::Stretch);
    header()->setMinimumSectionSize(60);
    setColumnHidden(StatusColumn, true);

    // ResizeToContents would measure every row on every change, which stalls
    // the window while a large folder is read. Fit the columns once changes settle.
    m_resizeTimer.setSingleShot(true);
    m_resizeTimer.setInterval(100);
    connect(&m_resizeTimer, &QTimer::timeout, this, [this] {
        for (int column = LengthColumn; column < ColumnCount; ++column) {
            if (!isColumnHidden(column))
                resizeColumnToContents(column);
        }
    });

    // QAbstractItemView swallows drags unless the viewport accepts them too.
    setAcceptDrops(true);
    viewport()->setAcceptDrops(true);
    setDragDropMode(QAbstractItemView::DropOnly);

    connect(m_prober, &Prober::probed, this, &FileListWidget::onProbed);
    connect(m_prober, &Prober::toolchainBecameAvailable, this, &FileListWidget::reprobeFailed);
    connect(this, &QTreeWidget::currentItemChanged, this, [this] { emit currentMediaChanged(); });
}

QWidget* FileListWidget::createToolbar(ToolbarButtons buttons, AppSettings* settings, QWidget* parent)
{
    auto* bar = new QWidget(parent);
    auto* layout = new QHBoxLayout(bar);
    layout->setContentsMargins(0, 0, 0, 0);

    QToolButton* lastButton = nullptr;
    auto addButton = [&](const QString& name, const QString& text, const QStringList& icons,
                         QStyle::StandardPixmap fallback) {
        auto* button = new QToolButton(bar);
        lastButton = button;
        button->setObjectName(name);
        button->setText(text);
        button->setIcon(UiUtil::themeIcon(icons, fallback));
        button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        layout->addWidget(button);
        return button;
    };

    QToolButton* removeButton = nullptr;
    QToolButton* upButton = nullptr;
    QToolButton* downButton = nullptr;
    QToolButton* clearButton = nullptr;

    if (buttons.testFlag(AddFilesButton)) {
        auto* button = addButton(QStringLiteral("addFilesButton"), tr("Add files…"),
                                 {QStringLiteral("list-add"), QStringLiteral("document-open")},
                                 QStyle::SP_DialogOpenButton);
        connect(button, &QToolButton::clicked, this, [this, settings] {
            const QStringList files = QFileDialog::getOpenFileNames(
                window(), tr("Add files"), settings->lastInputFolder(), UiUtil::mediaFilter());
            if (files.isEmpty())
                return;
            settings->setLastInputFolder(QFileInfo(files.first()).absolutePath());
            addPaths(files);
        });
    }
    if (buttons.testFlag(AddFolderButton)) {
        auto* button = addButton(QStringLiteral("addFolderButton"), tr("Add folder…"),
                                 {QStringLiteral("folder-open")}, QStyle::SP_DirOpenIcon);
        button->setToolTip(tr("Add every media file in a folder and its subfolders"));
        connect(button, &QToolButton::clicked, this, [this, settings] {
            const QString folder = QFileDialog::getExistingDirectory(window(), tr("Add folder"),
                                                                     settings->lastInputFolder());
            if (folder.isEmpty())
                return;
            settings->setLastInputFolder(folder);
            addPaths({folder});
        });
    }
    if (buttons.testFlag(RemoveButton)) {
        removeButton = addButton(QStringLiteral("removeButton"), tr("Remove"),
                                 {QStringLiteral("list-remove")}, QStyle::SP_DialogDiscardButton);
        connect(removeButton, &QToolButton::clicked, this, &FileListWidget::removeSelected);
    }
    if (buttons.testFlag(MoveUpButton)) {
        upButton = addButton(QStringLiteral("moveUpButton"), tr("Move up"), {QStringLiteral("go-up")},
                             QStyle::SP_ArrowUp);
        connect(upButton, &QToolButton::clicked, this, [this] { moveSelected(-1); });
    }
    if (buttons.testFlag(MoveDownButton)) {
        downButton = addButton(QStringLiteral("moveDownButton"), tr("Move down"), {QStringLiteral("go-down")},
                               QStyle::SP_ArrowDown);
        connect(downButton, &QToolButton::clicked, this, [this] { moveSelected(1); });
    }
    if (buttons.testFlag(ClearButton)) {
        clearButton = addButton(QStringLiteral("clearButton"), tr("Clear"),
                                {QStringLiteral("edit-clear-all")}, QStyle::SP_DialogResetButton);
        connect(clearButton, &QToolButton::clicked, this, &FileListWidget::clearFiles);
    }
    layout->addStretch(1);
    // The buttons sit above the list, so Tab reaches them first.
    if (lastButton && bar->window() == window())
        setTabOrder(lastButton, this);

    auto refresh = [this, removeButton, upButton, downButton, clearButton] {
        if (removeButton)
            removeButton->setEnabled(hasSelection());
        if (upButton)
            upButton->setEnabled(canMove(-1));
        if (downButton)
            downButton->setEnabled(canMove(1));
        if (clearButton)
            clearButton->setEnabled(fileCount() > 0);
    };
    connect(this, &QTreeWidget::itemSelectionChanged, bar, refresh);
    connect(this, &FileListWidget::filesChanged, bar, refresh);
    refresh();
    return bar;
}

void FileListWidget::setEmptyHint(const QString& text)
{
    m_emptyHint = text;
    viewport()->update();
}

void FileListWidget::setStatusColumnTitle(const QString& title)
{
    headerItem()->setText(StatusColumn, title);
    setColumnHidden(StatusColumn, title.isEmpty());
    scheduleColumnResize();
}

void FileListWidget::scheduleColumnResize()
{
    if (!m_resizeTimer.isActive())
        m_resizeTimer.start();
}

void FileListWidget::setAllowDuplicates(bool allow)
{
    m_allowDuplicates = allow;
}

int FileListWidget::fileCount() const
{
    return topLevelItemCount();
}

QStringList FileListWidget::paths() const
{
    QStringList result;
    for (int row = 0; row < topLevelItemCount(); ++row)
        result << pathOf(topLevelItem(row));
    return result;
}

QList<MediaInfo> FileListWidget::readyMedia() const
{
    QList<MediaInfo> result;
    for (int row = 0; row < topLevelItemCount(); ++row) {
        const auto it = m_media.constFind(pathOf(topLevelItem(row)));
        if (it != m_media.constEnd() && it->valid)
            result << *it;
    }
    return result;
}

MediaInfo FileListWidget::media(const QString& path) const
{
    return m_media.value(path);
}

MediaInfo FileListWidget::currentMedia() const
{
    if (const QTreeWidgetItem* item = currentItem()) {
        const MediaInfo info = media(pathOf(item));
        if (info.valid)
            return info;
    }
    const QList<MediaInfo> ready = readyMedia();
    return ready.isEmpty() ? MediaInfo() : ready.first();
}

bool FileListWidget::isProbing() const
{
    return !m_pending.isEmpty();
}

bool FileListWidget::hasSelection() const
{
    return !selectedItems().isEmpty();
}

void FileListWidget::addPaths(const QStringList& paths)
{
    QSet<QString> listed;
    if (!m_allowDuplicates) {
        const QStringList current = this->paths();
        listed = QSet<QString>(current.begin(), current.end());
    }

    QTreeWidgetItem* firstNew = nullptr;
    for (const QString& candidate : UiUtil::expandFolders(paths)) {
        const QFileInfo info(candidate);
        if (!info.isFile())
            continue;
        const QString path = info.absoluteFilePath();
        if (!m_allowDuplicates && listed.contains(path))
            continue;
        listed.insert(path);

        auto* item = new QTreeWidgetItem(this);
        m_items[path].append(item);
        item->setData(NameColumn, Qt::UserRole, path);
        item->setText(NameColumn, info.fileName());
        item->setToolTip(NameColumn, QDir::toNativeSeparators(path));
        if (!firstNew)
            firstNew = item;
        if (!m_media.contains(path) && !m_pending.contains(path)) {
            m_pending.insert(path);
            m_prober->probe(path);
        }
        updateRow(item);
    }
    if (!firstNew)
        return;
    if (!currentItem())
        setCurrentItem(firstNew);
    scheduleColumnResize();
    emit filesChanged();
}

void FileListWidget::onProbed(const QString& path, const MediaInfo& info)
{
    // Results also arrive for other widgets' files and for rows removed meanwhile.
    if (!m_pending.remove(path))
        return;
    m_media.insert(path, info);
    for (QTreeWidgetItem* item : m_items.value(path))
        updateRow(item);
    scheduleColumnResize();
    emit filesChanged();
    emit currentMediaChanged();
}

void FileListWidget::reprobeFailed()
{
    QSet<QString> retry;
    for (auto it = m_media.cbegin(); it != m_media.cend(); ++it) {
        if (!it->valid)
            retry.insert(it.key());
    }
    if (retry.isEmpty())
        return;
    for (const QString& path : std::as_const(retry)) {
        m_media.remove(path);
        m_pending.insert(path);
        m_prober->probe(path);
    }
    for (const QString& path : std::as_const(retry)) {
        for (QTreeWidgetItem* item : m_items.value(path))
            updateRow(item);
    }
    emit filesChanged();
}

void FileListWidget::updateRow(QTreeWidgetItem* item)
{
    const auto it = m_media.constFind(pathOf(item));
    const bool pending = it == m_media.constEnd();
    const bool failed = !pending && !it->valid;

    if (pending) {
        item->setText(LengthColumn, tr("Reading…"));
        item->setText(VideoColumn, QString());
        item->setText(AudioColumn, QString());
        item->setText(SizeColumn, QString());
    } else if (failed) {
        item->setText(LengthColumn, kDash);
        item->setText(VideoColumn, it->error);
        item->setText(AudioColumn, QString());
        item->setText(SizeColumn, QString());
    } else {
        const QString video = it->videoSummary();
        const QString audio = shortAudioSummary(*it);
        item->setText(LengthColumn, it->duration > 0 ? TimeFmt::clock(it->duration) : kDash);
        item->setText(VideoColumn, video.isEmpty() ? kDash : video);
        item->setText(AudioColumn, audio.isEmpty() ? kDash : audio);
        item->setText(SizeColumn, TimeFmt::fileSize(it->size));
    }

    for (int column = NameColumn; column < StatusColumn; ++column) {
        // Files that cannot be used are shown muted, in a colour taken from the theme.
        item->setData(column, Qt::ForegroundRole,
                      failed ? QVariant(UiUtil::hintColor(palette(), QPalette::Active, QPalette::Base)) : QVariant());
        if (column != NameColumn)
            item->setToolTip(column, failed ? it->error : QString());
    }
    if (!pending && !failed)
        item->setToolTip(AudioColumn, it->audioSummary());
}

void FileListWidget::removeItems(const QList<QTreeWidgetItem*>& items)
{
    if (items.isEmpty())
        return;
    qDeleteAll(items);

    // Forget details of files that are no longer listed.
    m_items.clear();
    for (int row = 0; row < topLevelItemCount(); ++row)
        m_items[pathOf(topLevelItem(row))].append(topLevelItem(row));
    m_media.removeIf([this](const std::pair<const QString&, MediaInfo&> entry) { return !m_items.contains(entry.first); });
    m_pending.removeIf([this](const QString& path) { return !m_items.contains(path); });
    scheduleColumnResize();

    emit filesChanged();
    emit currentMediaChanged();
}

void FileListWidget::removeSelected()
{
    removeItems(selectedItems());
}

void FileListWidget::removePaths(const QStringList& paths)
{
    const QSet<QString> doomed(paths.begin(), paths.end());
    QList<QTreeWidgetItem*> items;
    for (int row = 0; row < topLevelItemCount(); ++row) {
        if (doomed.contains(pathOf(topLevelItem(row))))
            items << topLevelItem(row);
    }
    removeItems(items);
}

void FileListWidget::clearFiles()
{
    QList<QTreeWidgetItem*> items;
    for (int row = 0; row < topLevelItemCount(); ++row)
        items << topLevelItem(row);
    removeItems(items);
}

bool FileListWidget::canMove(int delta) const
{
    const QList<QTreeWidgetItem*> selected = selectedItems();
    if (selected.isEmpty() || delta == 0)
        return false;
    for (const QTreeWidgetItem* item : selected) {
        const int row = indexOfTopLevelItem(const_cast<QTreeWidgetItem*>(item));
        if ((delta < 0 && row == 0) || (delta > 0 && row == topLevelItemCount() - 1))
            return false;
    }
    return true;
}

void FileListWidget::moveSelected(int delta)
{
    if (!canMove(delta))
        return;
    QList<QTreeWidgetItem*> selected = selectedItems();
    std::sort(selected.begin(), selected.end(), [this](QTreeWidgetItem* a, QTreeWidgetItem* b) {
        return indexOfTopLevelItem(a) < indexOfTopLevelItem(b);
    });
    QTreeWidgetItem* current = currentItem();
    // Move the block one step, starting from the end that leads the movement.
    if (delta > 0)
        std::reverse(selected.begin(), selected.end());
    for (QTreeWidgetItem* item : std::as_const(selected)) {
        const int row = indexOfTopLevelItem(item);
        takeTopLevelItem(row);
        insertTopLevelItem(row + (delta < 0 ? -1 : 1), item);
    }
    clearSelection();
    if (current)
        setCurrentItem(current, NameColumn, QItemSelectionModel::NoUpdate);
    for (QTreeWidgetItem* item : std::as_const(selected))
        item->setSelected(true);
    emit filesChanged();
}

void FileListWidget::setStatus(const QString& path, const QString& text, bool warning)
{
    static const QIcon warningIcon =
        UiUtil::themeIcon({QStringLiteral("dialog-warning")}, QStyle::SP_MessageBoxWarning);
    const auto found = m_items.constFind(path);
    if (found == m_items.constEnd())
        return;
    const QString toolTip = warning ? text : QString();
    for (QTreeWidgetItem* item : *found) {
        if (item->text(StatusColumn) == text && item->toolTip(StatusColumn) == toolTip
            && item->icon(StatusColumn).isNull() == !warning)
            continue;
        item->setText(StatusColumn, text);
        item->setIcon(StatusColumn, warning ? warningIcon : QIcon());
        item->setToolTip(StatusColumn, toolTip);
        scheduleColumnResize();
    }
}

void FileListWidget::paintEvent(QPaintEvent* event)
{
    QTreeWidget::paintEvent(event);
    if (topLevelItemCount() > 0 || m_emptyHint.isEmpty())
        return;
    QPainter painter(viewport());
    painter.setPen(UiUtil::hintColor(palette(), isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::Base));
    painter.drawText(viewport()->rect().adjusted(16, 16, -16, -16), Qt::AlignCenter | Qt::TextWordWrap,
                     m_emptyHint);
}

void FileListWidget::keyPressEvent(QKeyEvent* event)
{
    if ((event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace) && hasSelection()) {
        removeSelected();
        event->accept();
        return;
    }
    QTreeWidget::keyPressEvent(event);
}

void FileListWidget::contextMenuEvent(QContextMenuEvent* event)
{
    if (fileCount() == 0)
        return;
    QMenu menu(this);
    const QList<QTreeWidgetItem*> selected = selectedItems();
    if (!selected.isEmpty()) {
        menu.addAction(UiUtil::themeIcon({QStringLiteral("list-remove")}, QStyle::SP_DialogDiscardButton),
                       tr("Remove"), this, &FileListWidget::removeSelected);
    }
    if (selected.size() == 1) {
        const QString path = pathOf(selected.first());
        menu.addAction(UiUtil::themeIcon({QStringLiteral("folder-open")}, QStyle::SP_DirOpenIcon),
                       tr("Show in folder"), this, [path] { UiUtil::showInFolder(path); });
    }
    menu.addSeparator();
    menu.addAction(UiUtil::themeIcon({QStringLiteral("edit-clear-all")}, QStyle::SP_DialogResetButton),
                   tr("Clear list"), this, &FileListWidget::clearFiles);
    menu.exec(event->globalPos());
}

void FileListWidget::dragEnterEvent(QDragEnterEvent* event)
{
    if (UiUtil::hasLocalFiles(event->mimeData()))
        event->acceptProposedAction();
    else
        event->ignore();
}

void FileListWidget::dragMoveEvent(QDragMoveEvent* event)
{
    if (UiUtil::hasLocalFiles(event->mimeData()))
        event->acceptProposedAction();
    else
        event->ignore();
}

void FileListWidget::dropEvent(QDropEvent* event)
{
    const QStringList dropped = UiUtil::droppedPaths(event->mimeData());
    if (dropped.isEmpty()) {
        event->ignore();
        return;
    }
    event->acceptProposedAction();
    addPaths(dropped);
}

void FileListWidget::changeEvent(QEvent* event)
{
    QTreeWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange) {
        for (int row = 0; row < topLevelItemCount(); ++row)
            updateRow(topLevelItem(row));
    }
}
