#pragma once

#include "core/mediainfo.h"

#include <QWidget>

class FramePreview;
class QLabel;
class QTimeEdit;
class RangeSlider;
class Toolchain;

// Chooses a start and an end time inside a media file. Two frame previews
// (the first and the last frame of the selection) sit above a two-handled
// slider and a pair of time fields, all kept in step with each other.
// Used by Trim and Make GIF.
class ClipRangeWidget : public QWidget {
    Q_OBJECT
public:
    explicit ClipRangeWidget(Toolchain* toolchain, QWidget* parent = nullptr);

    // When greater than zero, a newly loaded file starts with the selection
    // [0, min(seconds, length)] instead of the whole file (Make GIF uses this).
    void setDefaultLength(double seconds);

    // Loads a file: slider, time fields and previews cover it. An invalid
    // MediaInfo, or one with unknown length, behaves like clear().
    void setMedia(const MediaInfo& media);
    void clear();

    void setRange(double start, double end);
    double start() const;
    double end() const;
    bool hasMedia() const { return m_media.valid; }

signals:
    void rangeChanged();

private:
    void onSliderChanged();
    void onEditChanged();
    void setControlsEnabled(bool enabled);
    void syncEdits();
    void updatePreviews();
    void updateLengthLabel();
    double frameDuration() const;

    MediaInfo m_media;
    double m_defaultLength = 0;
    bool m_updating = false;      // guards against the controls echoing each other
    double m_shownStart = -1;     // times the previews were last asked for
    double m_shownEnd = -1;
    bool m_endRetried = false;
    FramePreview* m_startPreview = nullptr;
    FramePreview* m_endPreview = nullptr;
    RangeSlider* m_slider = nullptr;
    QTimeEdit* m_startEdit = nullptr;
    QTimeEdit* m_endEdit = nullptr;
    QLabel* m_lengthLabel = nullptr;
};
