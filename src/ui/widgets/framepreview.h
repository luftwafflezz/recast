#pragma once

#include "core/framegrabber.h"

#include <QImage>
#include <QPixmap>
#include <QString>
#include <QWidget>

class Toolchain;

// Shows one video frame fetched in the background with ffmpeg, letterboxed
// to fit. While a new frame is on its way the previous one stays visible, so
// dragging a slider does not flicker.
class FramePreview : public QWidget {
    Q_OBJECT
public:
    explicit FramePreview(Toolchain* toolchain, QWidget* parent = nullptr);

    // A short label drawn over a corner of the picture, e.g. "Start".
    void setCaption(const QString& caption);
    // Requests a frame. Safe to call on every slider movement.
    void showFrame(const FrameGrabber::Request& request);
    // Drops the picture and shows a centred message instead, e.g. "Audio only".
    void showMessage(const QString& message);

    bool hasFrame() const { return !m_image.isNull(); }
    QImage image() const { return m_image; }   // the frame as fetched, before letterboxing
    bool isLoading() const { return m_loading; }

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    // A requested frame arrived (or could not be produced). Mainly for tests.
    void frameShown(bool success);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    FrameGrabber* m_grabber = nullptr;
    QImage m_image;
    QPixmap m_scaled;   // m_image at the size it was last painted
    QString m_caption;
    QString m_message;
    bool m_loading = false;
};
