#include "core/outputnaming.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <filesystem>
#include <system_error>

namespace {

// A symbolic link with a missing target still occupies its name.
bool occupied(const QString& path)
{
    const QFileInfo info(path);
    return info.exists() || info.isSymLink();
}

bool isReserved(const QSet<QString>& reserved, const QString& candidate)
{
    return !reserved.isEmpty()
        && (reserved.contains(candidate) || reserved.contains(OutputNaming::fileIdentity(candidate)));
}

std::filesystem::path nativePath(const QString& path)
{
#ifdef Q_OS_WIN
    return std::filesystem::path(QDir::toNativeSeparators(path).toStdWString());
#else
    return std::filesystem::path(QFile::encodeName(path).toStdString());
#endif
}

// Windows and macOS file systems ignore letter case by default, so "Clip.mp4"
// and "clip.mp4" are one file there. Folding case on a case-sensitive volume
// only costs an unneeded "(1)", never a lost file.
QString caseKey(const QString& path)
{
#if defined(Q_OS_WIN) || defined(Q_OS_DARWIN)
    return path.toCaseFolded();
#else
    return path;
#endif
}

} // namespace

namespace OutputNaming {

QString buildPath(const QString& inputPath, const QString& folder, const QString& suffix,
                  const QString& extension)
{
    const QFileInfo input(inputPath);
    const QString directory = folder.isEmpty() ? input.absolutePath() : folder;
    QString name = input.completeBaseName() + suffix;
    if (!extension.isEmpty())
        name += QLatin1Char('.') + extension;
    return QDir(directory).filePath(name);
}

QString uniquePath(const QString& path, const QSet<QString>& reserved)
{
    auto taken = [&reserved](const QString& candidate) {
        return isReserved(reserved, candidate) || occupied(candidate);
    };
    if (!taken(path))
        return path;

    const QFileInfo info(path);
    const QString directory = info.absolutePath();
    const QString base = info.completeBaseName();
    const QString extension = info.suffix();
    for (int n = 1; n < 100000; ++n) {
        // Built by concatenation: file names may themselves contain "%1".
        QString name = base + QStringLiteral(" (") + QString::number(n) + QLatin1Char(')');
        if (!extension.isEmpty())
            name += QLatin1Char('.') + extension;
        const QString candidate = QDir(directory).filePath(name);
        if (!taken(candidate))
            return candidate;
    }
    return path;
}

QString withExtension(const QString& path, const QString& extension)
{
    const QFileInfo info(path);
    QString name = info.completeBaseName();
    if (name.isEmpty())
        name = info.fileName();
    if (!extension.isEmpty())
        name += QLatin1Char('.') + extension;
    return QDir(info.path()).filePath(name);
}

QString temporaryPath(const QString& finalPath, const QSet<QString>& reserved)
{
    const QFileInfo info(finalPath);
    const QString directory = info.absolutePath();
    const QString base = info.completeBaseName();
    const QString extension = info.suffix();
    for (int n = 0; n < 100000; ++n) {
        QString name = base + QStringLiteral(".part");
        if (n > 0)
            name += QString::number(n);
        if (!extension.isEmpty())
            name += QLatin1Char('.') + extension;
        const QString candidate = QDir(directory).filePath(name);
        if (!occupied(candidate) && !isReserved(reserved, candidate))
            return candidate;
    }
    return finalPath + QStringLiteral(".part");
}

QString fileIdentity(const QString& path)
{
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath();
    if (!canonical.isEmpty())
        return caseKey(canonical);

    // Not on disk yet: resolve the deepest folder that exists.
    const QString absolute = QDir::cleanPath(info.absoluteFilePath());
    QString folder = QFileInfo(absolute).path();
    QString tail = QFileInfo(absolute).fileName();
    while (true) {
        const QFileInfo folderInfo(folder);
        const QString resolved = folderInfo.canonicalFilePath();
        if (!resolved.isEmpty())
            return caseKey(QDir(resolved).filePath(tail));
        const QString parent = folderInfo.path();
        if (parent == folder)
            return caseKey(absolute);
        tail = folderInfo.fileName() + QLatin1Char('/') + tail;
        folder = parent;
    }
}

bool sameFile(const QString& a, const QString& b)
{
    return fileIdentity(a) == fileIdentity(b);
}

bool replaceFile(const QString& from, const QString& to)
{
    std::error_code error;
    std::filesystem::rename(nativePath(from), nativePath(to), error);
    return !error;
}

} // namespace OutputNaming
