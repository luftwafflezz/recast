#pragma once

#include "core/commands.h"
#include "ui/toolpage.h"

class ClipRangeWidget;
class OutputPicker;
class QComboBox;
class QLabel;
class QRadioButton;
class SourcePicker;

// Cuts one section out of a video or audio file: pick the file, choose the
// start and end on a two-handled slider with frame previews, and choose
// between a fast cut (no re-encoding) and a frame-accurate one.
class TrimPage : public ToolPage {
    Q_OBJECT
public:
    explicit TrimPage(const AppContext& context, QWidget* parent = nullptr);

    QString title() const override;
    QString description() const override;
    QIcon icon() const override;
    void addFiles(const QStringList& paths) override;   // uses the first file
    void saveState() override;
    void restoreState() override;

    TrimOptions options() const;
    void setOptions(const TrimOptions& options);
    QString outputPath() const;
    void setOutputPath(const QString& path);

protected:
    void updateState() override;

private:
    void onSourceChanged();
    void onModeChanged();
    void suggestOutput();
    void queueJob();

    SourcePicker* m_source = nullptr;
    ClipRangeWidget* m_range = nullptr;
    QRadioButton* m_fastMode = nullptr;
    QRadioButton* m_preciseMode = nullptr;
    QComboBox* m_quality = nullptr;
    QLabel* m_modeHint = nullptr;
    OutputPicker* m_output = nullptr;
};
