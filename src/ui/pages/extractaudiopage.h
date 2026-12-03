#pragma once

#include "core/commands.h"
#include "ui/toolpage.h"

#include <QHash>

class FileListWidget;
class OutputFolderPicker;
class QComboBox;
class QSpinBox;

// Saves the audio of one or more files on its own: either the original
// stream untouched, or converted to MP3, AAC, Opus, Vorbis, FLAC or WAV.
class ExtractAudioPage : public ToolPage {
    Q_OBJECT
public:
    explicit ExtractAudioPage(const AppContext& context, QWidget* parent = nullptr);

    QString title() const override;
    QString description() const override;
    QIcon icon() const override;
    void addFiles(const QStringList& paths) override;
    void saveState() override;
    void restoreState() override;

    ExtractAudioOptions options() const;
    void setOptions(const ExtractAudioOptions& options);
    // Destination folder; empty means next to each source file.
    void setOutputFolder(const QString& folder);
    FileListWidget* fileList() const { return m_files; }

protected:
    void updateState() override;

private:
    void fillBitrates(int wantedKbps);
    void queueJobs();

    FileListWidget* m_files = nullptr;
    QComboBox* m_format = nullptr;
    QComboBox* m_bitrate = nullptr;
    QSpinBox* m_track = nullptr;
    OutputFolderPicker* m_folder = nullptr;
    QHash<QString, CommandResult> m_results;   // by source path, from the last updateState()
    QHash<QString, QString> m_outputs;
};
