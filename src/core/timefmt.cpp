#include "core/timefmt.h"

#include <QLocale>

#include <cmath>

namespace TimeFmt {

QString clock(double seconds, bool millis)
{
    if (!std::isfinite(seconds) || seconds < 0)
        seconds = 0;

    const qint64 totalMs = millis ? qRound64(seconds * 1000.0) : qRound64(seconds) * 1000;
    const qint64 h = totalMs / 3600000;
    const int m = int((totalMs / 60000) % 60);
    const int s = int((totalMs / 1000) % 60);
    const int ms = int(totalMs % 1000);
    const QLatin1Char zero('0');

    if (millis) {
        return QStringLiteral("%1:%2:%3.%4")
            .arg(h, 2, 10, zero).arg(m, 2, 10, zero).arg(s, 2, 10, zero).arg(ms, 3, 10, zero);
    }
    if (h > 0)
        return QStringLiteral("%1:%2:%3").arg(h).arg(m, 2, 10, zero).arg(s, 2, 10, zero);
    return QStringLiteral("%1:%2").arg(m, 2, 10, zero).arg(s, 2, 10, zero);
}

QString ffmpegSeconds(double seconds)
{
    if (!std::isfinite(seconds) || seconds < 0)
        seconds = 0;
    QString text = QString::number(seconds, 'f', 3);
    while (text.endsWith(QLatin1Char('0')))
        text.chop(1);
    if (text.endsWith(QLatin1Char('.')))
        text.chop(1);
    return text;
}

QString approximate(double seconds)
{
    if (!std::isfinite(seconds) || seconds < 0)
        seconds = 0;
    const qint64 s = qRound64(seconds);
    const QLatin1Char zero('0');
    if (s < 60)
        return QStringLiteral("%1 s").arg(s);
    if (s < 3600)
        return QStringLiteral("%1 min %2 s").arg(s / 60).arg(s % 60, 2, 10, zero);
    return QStringLiteral("%1 h %2 min").arg(s / 3600).arg((s % 3600) / 60, 2, 10, zero);
}

QString fileSize(qint64 bytes)
{
    if (bytes < 0)
        bytes = 0;
    return QLocale().formattedDataSize(bytes, bytes < 1024 * 1024 ? 0 : 1,
                                       QLocale::DataSizeTraditionalFormat);
}

QString bitrate(qint64 bitsPerSecond)
{
    if (bitsPerSecond <= 0)
        return QString();
    if (bitsPerSecond >= 1000000)
        return QStringLiteral("%1 Mb/s").arg(bitsPerSecond / 1e6, 0, 'f', 1);
    return QStringLiteral("%1 kb/s").arg(qRound64(bitsPerSecond / 1000.0));
}

} // namespace TimeFmt
