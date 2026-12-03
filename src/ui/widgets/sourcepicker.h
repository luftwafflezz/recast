#pragma once

#include "core/mediainfo.h"
#include "ui/appcontext.h"

#include <QWidget>

class QLabel;
class QLineEdit;
class QPushButton;

// Picks the single source file of a one-file tool (Trim, Make GIF, Subtitles).
// A row with the chosen path and a Browse button, and under it one line that
// summarises the file ("02:31 | H.264 · 1280×720 · 30 fps | AAC · stereo ...")
// or says why it cannot be used. Files can also be dropped onto it.
class SourcePicker : public QWidget {
    Q_OBJECT
public:
    explicit SourcePicker(const AppContext& context, QWidget* parent = nullptr);

    // Selects a file and starts reading it; mediaChanged() follows when done.
    void setPath(const QString& path);
    void clear();

    QString path() const { return m_path; }
    // Valid once the file has been read successfully.
    const MediaInfo& media() const { return m_media; }
    bool hasMedia() const { return m_media.valid; }
    bool isLoading() const { return m_loading; }

signals:
    // The file was cleared, or reading it finished (successfully or not).
    void mediaChanged();

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    // IMPLEMENTER: private members are yours to define.
    void browse();
    void onProbed(const QString& path, const MediaInfo& info);
    void updateSummary();

    AppContext m_context;
    QString m_path;
    MediaInfo m_media;
    bool m_loading = false;
    QLineEdit* m_pathEdit = nullptr;
    QPushButton* m_browseButton = nullptr;
    QLabel* m_summary = nullptr;
};
