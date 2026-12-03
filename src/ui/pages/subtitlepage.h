#pragma once

#include "core/commands.h"
#include "core/framegrabber.h"
#include "ui/toolpage.h"

#include <optional>

class FramePreview;
class OutputPicker;
class QCheckBox;
class QComboBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QSlider;
class SourcePicker;

// Three subtitle jobs for one video: burn subtitles into the picture, add a
// subtitle file as a selectable track (no re-encoding), or extract an
// existing track to a file.
class SubtitlePage : public ToolPage {
    Q_OBJECT
public:
    explicit SubtitlePage(const AppContext& context, QWidget* parent = nullptr);

    QString title() const override;
    QString description() const override;
    QIcon icon() const override;
    // A video becomes the source; a subtitle file (.srt .ass .ssa .vtt, or .sup .idx,
    // which are refused) becomes the subtitle file.
    void addFiles(const QStringList& paths) override;
    void saveState() override;
    void restoreState() override;

    SubtitleOptions options() const;
    void setOptions(const SubtitleOptions& options);
    QString outputPath() const;
    void setOutputPath(const QString& path);

protected:
    void updateState() override;

private:
    void onSourceChanged();
    void onSubtitleFileChanged();
    void browseSubtitleFile();
    void refreshRows();
    void fillTracks();
    void suggestOutput();
    // True when the subtitle file is neither UTF-8 nor marked with a byte order mark.
    bool needsCharset(const QString& subtitleFile) const;
    void updatePreview(const SubtitleOptions& options, bool usable);
    void queueJob();

    SourcePicker* m_source = nullptr;
    QComboBox* m_action = nullptr;
    QLabel* m_actionHint = nullptr;
    QFormLayout* m_form = nullptr;
    QComboBox* m_origin = nullptr;
    QWidget* m_fileRow = nullptr;
    QLineEdit* m_fileEdit = nullptr;
    QComboBox* m_charset = nullptr;
    QComboBox* m_trackCombo = nullptr;
    QComboBox* m_size = nullptr;
    QComboBox* m_position = nullptr;
    QComboBox* m_quality = nullptr;
    QLineEdit* m_language = nullptr;
    QCheckBox* m_makeDefault = nullptr;
    QWidget* m_previewBox = nullptr;
    FramePreview* m_preview = nullptr;
    QSlider* m_previewSlider = nullptr;
    QLabel* m_previewTime = nullptr;
    OutputPicker* m_output = nullptr;

    int m_track = 0;            // wanted track; applied once the video's tracks are known
    bool m_updating = false;
    QString m_suggestedFor;
    mutable QString m_charsetCheckedFor;   // file, size and time the check below was made for
    mutable bool m_needsCharset = false;
    std::optional<FrameGrabber::Request> m_lastPreview;
};
