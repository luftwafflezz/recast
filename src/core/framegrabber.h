#pragma once

#include <QImage>
#include <QObject>
#include <QString>
#include <QTimer>

class QProcess;
class Toolchain;

// Fetches single video frames with ffmpeg for previews. Requests are
// debounced and only the newest one is ever delivered, so it is safe to call
// request() on every slider movement.
class FrameGrabber : public QObject {
    Q_OBJECT
public:
    struct Request {
        QString path;
        double time = 0;
        int maxWidth = 640;
        int videoIndex = 0;
        QString preFilter;             // filters applied before scaling, e.g. subtitles
        bool copyTimestamps = false;   // needed when preFilter depends on the real timestamp
        int pictureSubtitleTrack = -1; // draw this picture subtitle track over the frame, as burn-in does

        bool operator==(const Request&) const = default;
    };

    explicit FrameGrabber(Toolchain* toolchain, QObject* parent = nullptr);
    ~FrameGrabber() override;

    void request(const Request& request);
    void cancel();
    bool isBusy() const;

signals:
    void frameReady(const QImage& image);
    void failed();

private:
    void launch();
    void stopProcess();

    Toolchain* m_toolchain;
    QTimer m_debounce;
    QProcess* m_process = nullptr;
    Request m_pending;
    bool m_hasPending = false;
};
