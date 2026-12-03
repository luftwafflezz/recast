#pragma once

#include <QList>
#include <QPair>
#include <QString>

// What a text subtitle file is written in. FFmpeg reads UTF-8 and files with a
// UTF-8 or UTF-16 byte order mark unaided; anything else needs its encoding
// named (SubtitleOptions::charset).
namespace SubtitleText {

// True for valid UTF-8 or a UTF-8/UTF-16 byte order mark. A file that can't be
// read counts as readable, so that the job reports the real problem.
bool readableAsIs(const QString& path);

// iconv name and label of the common older encodings, Western first.
const QList<QPair<QString, QString>>& legacyEncodings();

} // namespace SubtitleText
