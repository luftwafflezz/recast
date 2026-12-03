#pragma once

#include <QByteArray>
#include <QList>

// One status report from ffmpeg's "-progress" output.
struct ProgressInfo {
    qint64 frame = -1;
    double fps = 0;
    double speed = 0;        // 2.0 means twice real time
    double outTime = -1;     // seconds of output written so far, -1 if unknown
    qint64 totalSize = -1;   // bytes written so far, -1 if unknown
    bool finished = false;
};

// Incremental parser for the key=value blocks ffmpeg writes with "-progress pipe:1".
class ProgressParser {
public:
    // Feed raw stdout data; returns one entry per completed block.
    QList<ProgressInfo> feed(const QByteArray& data);
    void reset();

private:
    QByteArray m_buffer;
    ProgressInfo m_current;
};
