#pragma once

#include "core/mediainfo.h"

#include <QHash>
#include <QObject>
#include <QStringList>

class QProcess;
class Toolchain;

// Reads media details with ffprobe without blocking the interface.
class Prober : public QObject {
    Q_OBJECT
public:
    explicit Prober(Toolchain* toolchain, QObject* parent = nullptr);
    ~Prober() override;

    // Results arrive through probed(); a file already seen (and unchanged) is
    // answered from the cache on the next event-loop turn.
    void probe(const QString& path);

    // For tests and one-off use.
    static MediaInfo probeBlocking(const QString& ffprobe, const QString& path, int timeoutMs = 20000);
    static QStringList arguments(const QString& path);

signals:
    void probed(const QString& path, const MediaInfo& info);
    // FFmpeg became usable (found, or a different ffprobe was chosen): files
    // that failed to be read before may now succeed.
    void toolchainBecameAvailable();

private:
    void startNext();
    static QString cacheKey(const QString& path);

    Toolchain* m_toolchain;
    QStringList m_pending;
    QHash<QProcess*, QString> m_running;
    QHash<QString, MediaInfo> m_cache;
    QString m_usableFfprobe;   // empty while ffmpeg is unavailable
};
