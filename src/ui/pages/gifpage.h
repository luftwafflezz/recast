#pragma once

#include "core/commands.h"
#include "ui/toolpage.h"

class ClipRangeWidget;
class OutputPicker;
class QCheckBox;
class QComboBox;
class QLabel;
class SourcePicker;

// Turns a section of a video into an animated GIF: pick the file, choose the
// section (with frame previews), then width, frame rate, dithering and looping.
class GifPage : public ToolPage {
    Q_OBJECT
public:
    explicit GifPage(const AppContext& context, QWidget* parent = nullptr);

    QString title() const override;
    QString description() const override;
    QIcon icon() const override;
    void addFiles(const QStringList& paths) override;   // uses the first file
    void saveState() override;
    void restoreState() override;

    GifOptions options() const;
    void setOptions(const GifOptions& options);
    QString outputPath() const;
    void setOutputPath(const QString& path);

protected:
    void updateState() override;

private:
    void onSourceChanged();
    void suggestOutput();
    void queueJob();

    SourcePicker* m_source = nullptr;
    ClipRangeWidget* m_range = nullptr;
    QComboBox* m_width = nullptr;
    QComboBox* m_frameRate = nullptr;
    QComboBox* m_dither = nullptr;
    QCheckBox* m_loop = nullptr;
    QLabel* m_info = nullptr;
    OutputPicker* m_output = nullptr;
};
