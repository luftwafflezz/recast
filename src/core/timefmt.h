#pragma once

#include <QString>

// Formatting helpers for durations, sizes and bitrates.
namespace TimeFmt {

// "02:03" or "1:02:03"; with millis always "00:02:03.250".
QString clock(double seconds, bool millis = false);

// Seconds formatted for ffmpeg's -ss / -t arguments, e.g. "83.25".
QString ffmpegSeconds(double seconds);

// Rough human duration: "12 s", "3 min 05 s", "1 h 20 min".
QString approximate(double seconds);

QString fileSize(qint64 bytes);
QString bitrate(qint64 bitsPerSecond);

} // namespace TimeFmt
