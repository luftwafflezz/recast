#include "core/prober.h"

#include "core/toolchain.h"

#include <QDateTime>
#include <QFileInfo>
#include <QProcess>
#include <QTimer>

namespace {
constexpr int kMaxConcurrent = 4;
}

Prober::Prober(Toolchain* toolchain, QObject* parent)
    : QObject(parent)
    , m_toolchain(toolchain)
{
    qRegisterMetaType<MediaInfo>();
    if (m_toolchain->available())
        m_usableFfprobe = m_toolchain->ffprobe();
    // Toolchain::changed fires after each detection phase; only a change of
    // the usable ffprobe matters here.
    connect(m_toolchain, &Toolchain::changed, this, [this] {
        const QString ffprobe = m_toolchain->available() ? m_toolchain->ffprobe() : QString();
        if (ffprobe == m_usableFfprobe)
            return;
        m_usableFfprobe = ffprobe;
        if (!ffprobe.isEmpty())
            emit toolchainBecameAvailable();
    });
}

Prober::~Prober()
{
    for (auto it = m_running.begin(); it != m_running.end(); ++it) {
        it.key()->disconnect(this);
        it.key()->kill();
        it.key()->waitForFinished(500);
    }
}

QStringList Prober::arguments(const QString& path)
{
    return {"-v", "error", "-print_format", "json", "-show_format", "-show_streams", path};
}

QString Prober::cacheKey(const QString& path)
{
    const QFileInfo info(path);
    return info.absoluteFilePath() + QLatin1Char('|') + QString::number(info.size()) + QLatin1Char('|')
        + QString::number(info.lastModified().toMSecsSinceEpoch());
}

void Prober::probe(const QString& path)
{
    const auto cached = m_cache.constFind(cacheKey(path));
    if (cached != m_cache.constEnd()) {
        const MediaInfo info = cached.value();
        QTimer::singleShot(0, this, [this, path, info] { emit probed(path, info); });
        return;
    }
    if (!m_pending.contains(path) && !m_running.values().contains(path))
        m_pending.append(path);
    startNext();
}

void Prober::startNext()
{
    while (m_running.size() < kMaxConcurrent && !m_pending.isEmpty()) {
        const QString path = m_pending.takeFirst();

        if (!m_toolchain->available()) {
            const MediaInfo info = MediaInfo::failed(path, tr("FFmpeg is not available"));
            QTimer::singleShot(0, this, [this, path, info] { emit probed(path, info); });
            continue;
        }

        auto* process = new QProcess(this);
        m_running.insert(process, path);

        auto finish = [this, process](bool ok) {
            const QString path = m_running.take(process);
            if (path.isNull())
                return;   // already handled
            MediaInfo info;
            if (ok) {
                info = MediaInfo::fromJson(process->readAllStandardOutput(), path);
            } else {
                // ffprobe prints "<path>: <reason>"; keep just the reason.
                QString reason = QString::fromUtf8(process->readAllStandardError()).trimmed();
                const int lastLine = reason.lastIndexOf(QLatin1Char('\n'));
                if (lastLine >= 0)
                    reason = reason.mid(lastLine + 1);
                if (reason.startsWith(path + QLatin1String(": ")))
                    reason = reason.mid(path.size() + 2);
                info = MediaInfo::failed(path, reason.isEmpty() ? tr("Not a media file FFmpeg can read") : reason);
            }
            if (info.valid)
                m_cache.insert(cacheKey(path), info);
            process->deleteLater();
            emit probed(path, info);
            startNext();
        };

        connect(process, &QProcess::finished, this, [finish](int exitCode, QProcess::ExitStatus status) {
            finish(status == QProcess::NormalExit && exitCode == 0);
        });
        connect(process, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart)
                finish(false);
        });
        // Give up on files that make ffprobe hang (stalled network mounts, for instance).
        QTimer::singleShot(30000, process, [process] {
            if (process->state() != QProcess::NotRunning)
                process->kill();
        });
        process->start(m_toolchain->ffprobe(), arguments(path), QIODevice::ReadOnly);
    }
}

MediaInfo Prober::probeBlocking(const QString& ffprobe, const QString& path, int timeoutMs)
{
    QProcess process;
    process.start(ffprobe, arguments(path), QIODevice::ReadOnly);
    if (!process.waitForStarted(timeoutMs))
        return MediaInfo::failed(path, QStringLiteral("ffprobe could not be started"));
    if (!process.waitForFinished(timeoutMs)) {
        process.kill();
        process.waitForFinished(1000);
        return MediaInfo::failed(path, QStringLiteral("ffprobe timed out"));
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
        return MediaInfo::failed(path, QString::fromUtf8(process.readAllStandardError()).trimmed());
    return MediaInfo::fromJson(process.readAllStandardOutput(), path);
}
