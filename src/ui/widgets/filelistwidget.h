#pragma once

#include "core/mediainfo.h"

#include <QHash>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QTreeWidget>

class AppSettings;
class Prober;

// The list of source files used by the batch pages (Convert, Extract Audio,
// Merge). Files can be added from a dialog, by dropping files or folders on
// it, or from code; each one is examined with ffprobe in the background.
//
// Columns: Name, Length, Video, Audio, Size and, optionally, a status column
// the page fills in (for example the planned output name, or a warning).
class FileListWidget : public QTreeWidget {
    Q_OBJECT
public:
    enum Column { NameColumn, LengthColumn, VideoColumn, AudioColumn, SizeColumn, StatusColumn, ColumnCount };

    enum ToolbarButton {
        AddFilesButton = 0x01,
        AddFolderButton = 0x02,
        RemoveButton = 0x04,
        MoveUpButton = 0x08,
        MoveDownButton = 0x10,
        ClearButton = 0x20,
    };
    Q_DECLARE_FLAGS(ToolbarButtons, ToolbarButton)

    explicit FileListWidget(Prober* prober, QWidget* parent = nullptr);

    // A row of buttons wired to this list, so every batch page offers the
    // same controls. `settings` supplies and remembers the folder the file
    // dialogs open in. The caller places the returned widget above the list.
    QWidget* createToolbar(ToolbarButtons buttons, AppSettings* settings, QWidget* parent = nullptr);

    // Text shown in the middle of the list while it is empty.
    void setEmptyHint(const QString& text);
    // Title of the status column; an empty title (the default) hides the column.
    void setStatusColumnTitle(const QString& title);
    // Merge may list the same clip twice. Off by default: duplicates are ignored.
    void setAllowDuplicates(bool allow);

    // Adds files (folders are expanded to the media files inside) and starts probing them.
    void addPaths(const QStringList& paths);
    void removeSelected();
    // Removes every row whose path is in the list.
    void removePaths(const QStringList& paths);
    void clearFiles();
    // Moves the selected rows up (-1) or down (+1), keeping their order.
    void moveSelected(int delta);

    int fileCount() const;
    QStringList paths() const;               // every row, in order
    QList<MediaInfo> readyMedia() const;     // rows probed successfully, in order
    // Details for a path; an invalid MediaInfo while it is still being read or if reading failed.
    MediaInfo media(const QString& path) const;
    // The current row's media if it is ready, otherwise the first ready row, otherwise invalid.
    MediaInfo currentMedia() const;
    bool isProbing() const;                  // some rows are still being read
    bool hasSelection() const;

    // Sets the status column text for a path. A warning is shown with a warning icon.
    void setStatus(const QString& path, const QString& text, bool warning = false);

signals:
    // Rows were added, removed or reordered, or a file finished being read.
    void filesChanged();
    // The media returned by currentMedia() may have changed.
    void currentMediaChanged();

protected:
    void paintEvent(QPaintEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    void onProbed(const QString& path, const MediaInfo& info);
    void reprobeFailed();
    void updateRow(QTreeWidgetItem* item);
    void removeItems(const QList<QTreeWidgetItem*>& items);
    void scheduleColumnResize();
    bool canMove(int delta) const;

    Prober* m_prober;
    QString m_emptyHint;
    bool m_allowDuplicates = false;
    QHash<QString, MediaInfo> m_media;   // by path; absent while pending
    QSet<QString> m_pending;
    QHash<QString, QList<QTreeWidgetItem*>> m_items;   // rows by path (Merge may repeat one)
    QTimer m_resizeTimer;
};

Q_DECLARE_OPERATORS_FOR_FLAGS(FileListWidget::ToolbarButtons)
