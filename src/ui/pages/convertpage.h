#pragma once

#include "core/commands.h"
#include "core/convertsettings.h"
#include "ui/toolpage.h"

#include <QHash>

class FileListWidget;
class OutputFolderPicker;
class QAction;
class QCheckBox;
class QComboBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QRadioButton;
class QSlider;
class QSpinBox;
class QTabWidget;
class QTimeEdit;
class QToolButton;

// Batch conversion: a list of source files on the left, the output settings
// (preset, container, video, audio, subtitles, extras) on the right. Queuing
// creates one job per file and moves the files out of the list.
class ConvertPage : public ToolPage {
    Q_OBJECT
public:
    explicit ConvertPage(const AppContext& context, QWidget* parent = nullptr);

    QString title() const override;
    QString description() const override;
    QIcon icon() const override;
    void addFiles(const QStringList& paths) override;
    void saveState() override;
    void restoreState() override;

    // The settings currently shown in the panel.
    ConvertSettings settings() const { return m_settings; }
    void setSettings(const ConvertSettings& settings);
    // Destination folder; empty means next to each source file.
    void setOutputFolder(const QString& folder);
    FileListWidget* fileList() const { return m_files; }

protected:
    void updateState() override;

private:
    QWidget* buildSettingsPanel();
    void rebuildPresetList();
    void syncPresetSelection();
    void savePreset();
    void deletePreset();

    // m_settings is the truth; the widgets mirror it.
    void populate();            // settings -> every widget, rebuilding the dependent lists
    void refreshDependents();   // enabled states and labels that follow from the settings
    void readSimpleWidgets();   // every widget except format and codecs -> settings
    void onSimpleEdited();
    void onContainerChanged();
    void onVideoEncoderChanged();
    void onAudioEncoderChanged();
    void afterEdit();

    QString encoderProblem() const;
    QString capabilitySignature() const;
    void queueJobs();

    FileListWidget* m_files = nullptr;
    OutputFolderPicker* m_folder = nullptr;

    QComboBox* m_preset = nullptr;
    QToolButton* m_presetButton = nullptr;
    QAction* m_deletePresetAction = nullptr;
    QComboBox* m_container = nullptr;
    QTabWidget* m_tabs = nullptr;
    int m_videoTabIndex = 0;

    QFormLayout* m_videoForm = nullptr;
    QFormLayout* m_audioForm = nullptr;
    QComboBox* m_videoEncoder = nullptr;
    QRadioButton* m_qualityMode = nullptr;
    QRadioButton* m_bitrateMode = nullptr;
    QSlider* m_quality = nullptr;
    QLabel* m_qualityValue = nullptr;
    QSpinBox* m_bitrate = nullptr;
    QCheckBox* m_bitrateSource = nullptr;
    QLabel* m_optionLabel = nullptr;
    QComboBox* m_option = nullptr;
    QComboBox* m_resolution = nullptr;
    QComboBox* m_frameRate = nullptr;
    QComboBox* m_bitDepth = nullptr;

    QComboBox* m_audioEncoder = nullptr;
    QComboBox* m_audioBitrate = nullptr;
    QComboBox* m_channels = nullptr;
    QComboBox* m_sampleRate = nullptr;
    QComboBox* m_tracks = nullptr;

    QCheckBox* m_keepSubtitles = nullptr;
    QCheckBox* m_trimStart = nullptr;
    QTimeEdit* m_trimStartTime = nullptr;
    QCheckBox* m_trimEnd = nullptr;
    QTimeEdit* m_trimEndTime = nullptr;
    QCheckBox* m_stripMetadata = nullptr;
    QLineEdit* m_extraArgs = nullptr;

    ConvertSettings m_settings;
    bool m_loading = false;
    QString m_populatedFor;                    // capability signature the lists were built for
    QHash<QString, CommandResult> m_results;   // by source path, from the last updateState()
    QHash<QString, QString> m_outputs;
};
