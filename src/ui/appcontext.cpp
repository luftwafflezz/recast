#include "ui/appcontext.h"

#include "core/appsettings.h"
#include "core/jobqueue.h"
#include "core/presets.h"
#include "core/prober.h"
#include "core/toolchain.h"

AppServices::AppServices(QObject* parent)
    : QObject(parent)
{
    m_context.settings = new AppSettings(this);
    m_context.toolchain = new Toolchain(this);
    m_context.prober = new Prober(m_context.toolchain, this);
    m_context.queue = new JobQueue(m_context.toolchain, this);
    m_context.presets = new PresetStore(QString(), this);

    // Saving preferences touches several settings in a row; apply them once.
    m_applyTimer.setSingleShot(true);
    m_applyTimer.setInterval(0);
    connect(&m_applyTimer, &QTimer::timeout, this, &AppServices::applySettings);
    connect(m_context.settings, &AppSettings::changed, &m_applyTimer, qOverload<>(&QTimer::start));
}

void AppServices::start()
{
    m_started = false;
    applySettings();
}

void AppServices::applySettings()
{
    const AppSettings* settings = m_context.settings;
    m_context.queue->setMaxParallel(settings->maxParallelJobs());
    m_context.queue->setLowPriority(settings->lowPriority());

    const QString ffmpeg = settings->ffmpegPath();
    const QString ffprobe = settings->ffprobePath();
    if (!m_started || ffmpeg != m_appliedFfmpeg || ffprobe != m_appliedFfprobe) {
        m_started = true;
        m_appliedFfmpeg = ffmpeg;
        m_appliedFfprobe = ffprobe;
        m_context.toolchain->setCustomPaths(ffmpeg, ffprobe);
        m_context.toolchain->detect();
    }
}
