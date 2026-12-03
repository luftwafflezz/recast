#include "core/progressparser.h"

namespace {

// "00:01:02.500000" -> 62.5
double parseClock(const QByteArray& value)
{
    const QList<QByteArray> parts = value.split(':');
    if (parts.size() != 3)
        return -1;
    bool okH = false, okM = false, okS = false;
    const double h = parts.at(0).toDouble(&okH);
    const double m = parts.at(1).toDouble(&okM);
    const double s = parts.at(2).toDouble(&okS);
    if (!okH || !okM || !okS || h < 0)
        return -1;
    return h * 3600 + m * 60 + s;
}

} // namespace

void ProgressParser::reset()
{
    m_buffer.clear();
    m_current = ProgressInfo();
}

QList<ProgressInfo> ProgressParser::feed(const QByteArray& data)
{
    QList<ProgressInfo> reports;
    m_buffer += data;

    int newline;
    while ((newline = m_buffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_buffer.left(newline).trimmed();
        m_buffer.remove(0, newline + 1);

        const int equals = line.indexOf('=');
        if (equals <= 0)
            continue;
        const QByteArray key = line.left(equals).trimmed();
        const QByteArray value = line.mid(equals + 1).trimmed();
        bool ok = false;

        if (key == "frame") {
            const qint64 frame = value.toLongLong(&ok);
            if (ok)
                m_current.frame = frame;
        } else if (key == "fps") {
            const double fps = value.toDouble(&ok);
            if (ok)
                m_current.fps = fps;
        } else if (key == "speed") {
            // "1.5x", or "N/A" before the first frame.
            QByteArray number = value;
            if (number.endsWith('x'))
                number.chop(1);
            const double speed = number.toDouble(&ok);
            if (ok && speed > 0)
                m_current.speed = speed;
        } else if (key == "out_time_us" || key == "out_time_ms") {
            // Despite its name, out_time_ms is also in microseconds.
            const qint64 micros = value.toLongLong(&ok);
            if (ok && micros >= 0)
                m_current.outTime = micros / 1e6;
        } else if (key == "out_time") {
            if (m_current.outTime < 0)
                m_current.outTime = parseClock(value);
        } else if (key == "total_size") {
            const qint64 size = value.toLongLong(&ok);
            if (ok && size >= 0)
                m_current.totalSize = size;
        } else if (key == "progress") {
            m_current.finished = (value == "end");
            reports.append(m_current);
            m_current = ProgressInfo();
        }
    }
    return reports;
}
