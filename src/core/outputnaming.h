#pragma once

#include <QSet>
#include <QString>

// Rules for where finished files go and how name clashes are avoided.
namespace OutputNaming {

// Builds "<folder>/<input name><suffix>.<extension>". An empty folder means
// "next to the input file".
QString buildPath(const QString& inputPath, const QString& folder, const QString& suffix,
                  const QString& extension);

// Returns the path unchanged if it is free, otherwise "name (1).ext",
// "name (2).ext"... A path is taken if it exists on disk or is in `reserved`
// (outputs already promised to queued jobs). Entries of `reserved` match as
// written or as a fileIdentity() key.
QString uniquePath(const QString& path, const QSet<QString>& reserved = {});

// Path with its extension replaced.
QString withExtension(const QString& path, const QString& extension);

// The temporary name ffmpeg writes to before the file is moved into place.
// Keeps the extension so ffmpeg still picks the right format. Never returns a
// name that exists on disk or is in `reserved` (matched like uniquePath does).
QString temporaryPath(const QString& finalPath, const QSet<QString>& reserved = {});

// A key that is equal for two paths naming the same file: symbolic links and
// "./" are resolved, also in the folders of a file that does not exist yet.
// On Windows and macOS letter case is ignored, as their file systems do by
// default. It is a key only: never use it as a path.
QString fileIdentity(const QString& path);

// True when both paths name the same file on disk.
bool sameFile(const QString& a, const QString& b);

// Moves `from` onto `to`, replacing any file there in one atomic step, so a
// failure leaves both as they were.
bool replaceFile(const QString& from, const QString& to);

} // namespace OutputNaming
