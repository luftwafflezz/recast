#include "core/framegrabber.h"

#include "core/commands.h"
#include "core/toolchain.h"

#include <QProcess>

FrameGrabber::FrameGrabber(Toolchain* toolchain, QObject* parent)
    : QObject(parent)
    , m_toolchain(toolchain)
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(90);
    connect(&m_debounce, &QTimer::timeout, this, &FrameGrabber::launch);
}

FrameGrabber::~FrameGrabber()
{
    // Includes superseded processes that have not exited yet.
    const QList<QProcess*> processes = findChildren<QProcess*>();
    for (QProcess* process : processes) {
        process->disconnect();
        if (process->state() != QProcess::NotRunning) {
            process->kill();
            process->waitForFinished(500);
        }
    }
}

bool FrameGrabber::isBusy() const
{
    return m_hasPending || m_process != nullptr;
}

void FrameGrabber::request(const Request& request)
{
    m_pending = request;
    m_hasPending = true;
    if (!m_debounce.isActive())
        m_debounce.start();
}

void FrameGrabber::cancel()
{
    m_hasPending = false;
    m_debounce.stop();
    stopProcess();
}

void FrameGrabber::stopProcess()
{
    if (!m_process)
        return;
    // Detach the stale process: let it die on its own and clean itself up.
    QProcess* stale = m_process;
    m_process = nullptr;
    stale->disconnect(this);
    connect(stale, &QProcess::finished, stale, &QObject::deleteLater);
    connect(stale, &QProcess::errorOccurred, stale, [stale](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            stale->deleteLater();
    });
    if (stale->state() == QProcess::NotRunning)
        stale->deleteLater();
    else
        stale->kill();
}

void FrameGrabber::launch()
{
    if (!m_hasPending)
        return;
    m_hasPending = false;
    stopProcess();

    if (!m_toolchain->available() || m_pending.path.isEmpty()) {
        emit failed();
        return;
    }

    const Request request = m_pending;
    m_process = new QProcess(this);
    QProcess* process = m_process;

    connect(process, &QProcess::finished, this, [this, process](int, QProcess::ExitStatus) {
        if (process != m_process)
            return;
        const QByteArray data = process->readAllStandardOutput();
        m_process = nullptr;
        process->deleteLater();
        const QImage image = QImage::fromData(data, "PNG");
        if (image.isNull())
            emit failed();
        else
            emit frameReady(image);
    });
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (process != m_process || error != QProcess::FailedToStart)
            return;
        m_process = nullptr;
        process->deleteLater();
        emit failed();
    });

    process->start(m_toolchain->ffmpeg(),
                   Commands::frameGrab(request.path, request.time, request.maxWidth, request.videoIndex,
                                       request.preFilter, request.copyTimestamps, request.pictureSubtitleTrack,
                                       m_toolchain->scaleTakesReference()),
                   QIODevice::ReadOnly);
}
