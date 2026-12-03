#pragma once

#include "ui/appcontext.h"

#include <QString>
#include <QWidget>

class QComboBox;
class QLineEdit;
class QPushButton;

// "Save as" row for tools that produce one file: an editable path and a
// Browse button. The page proposes a name; the user may change it.
class OutputPicker : public QWidget {
    Q_OBJECT
public:
    explicit OutputPicker(const AppContext& context, QWidget* parent = nullptr);

    // Proposes a path, replacing whatever is shown. The proposal is first made
    // unique against the disk and the queue, so accepting it never clobbers a file.
    void suggest(const QString& path);
    // Like suggest(), but a path the user typed or browsed to is kept: only
    // its extension follows the proposal.
    void propose(const QString& path);
    // Sets the path exactly as given (used by tests and when restoring state).
    void setPath(const QString& path);
    // Keeps the current folder and name but swaps the extension.
    void setExtension(const QString& extension);
    void clear();
    // True when the field holds a path the app did not propose.
    bool hasUserPath() const;

    // Absolute path, or empty. A bare file name is placed in the last output
    // folder. A name without a media extension gets the proposed one. A folder
    // gets the proposed file name inside it, or is empty with no proposal.
    QString path() const;

signals:
    void pathChanged();

private:
    // IMPLEMENTER: private members are yours to define.
    void browse();
    bool hasKnownExtension(const QString& path) const;
    // True when the typed text (with '/' separators) names a folder.
    bool namesFolder(const QString& text) const;
    QString absolute(const QString& text) const;

    AppContext m_context;
    QLineEdit* m_edit = nullptr;
    QPushButton* m_browseButton = nullptr;
    QString m_proposedText;   // the field's text as last proposed by the page
    QString m_extension;      // the page's current extension, without the dot
};

// Destination row for batch tools: either "next to each source file" or one
// chosen folder. The choice is remembered under `settingsKey`.
class OutputFolderPicker : public QWidget {
    Q_OBJECT
public:
    explicit OutputFolderPicker(const AppContext& context, const QString& settingsKey,
                                QWidget* parent = nullptr);

    // Empty means "the same folder as each source file".
    QString folder() const;
    // Empty selects "same folder as the source".
    void setFolder(const QString& folder);

signals:
    void folderChanged();

private:
    // IMPLEMENTER: private members are yours to define.
    void browse();
    void save();

    AppContext m_context;
    QString m_settingsKey;
    QString m_customFolder;
    QComboBox* m_combo = nullptr;
    QPushButton* m_browseButton = nullptr;
};
