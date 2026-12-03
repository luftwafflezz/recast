#pragma once

#include "core/commands.h"
#include "ui/toolpage.h"

class FileListWidget;
class OutputPicker;
class QComboBox;
class QLabel;
class QRadioButton;

// Joins several files end to end, in the order listed. Matching files can be
// joined without re-encoding; anything else is re-encoded to the first
// file's frame size and rate.
class MergePage : public ToolPage {
    Q_OBJECT
public:
    explicit MergePage(const AppContext& context, QWidget* parent = nullptr);

    QString title() const override;
    QString description() const override;
    QIcon icon() const override;
    void addFiles(const QStringList& paths) override;
    void saveState() override;
    void restoreState() override;

    MergeOptions options() const;
    void setOptions(const MergeOptions& options);
    QString outputPath() const;
    void setOutputPath(const QString& path);
    FileListWidget* fileList() const { return m_files; }

protected:
    void updateState() override;

private:
    void onFilesChanged();
    void suggestOutput();
    void queueJob();

    FileListWidget* m_files = nullptr;
    QRadioButton* m_fastMode = nullptr;
    QRadioButton* m_reencodeMode = nullptr;
    QComboBox* m_quality = nullptr;
    QLabel* m_checkIcon = nullptr;
    QLabel* m_checkText = nullptr;
    OutputPicker* m_output = nullptr;
    QString m_suggestedFor;   // first file + extension the current proposal was made for
};
