#include "core/appsettings.h"

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

AppSettings::AppSettings(QObject* parent)
    : QObject(parent)
{
}

QString AppSettings::ffmpegPath() const
{
    return m_settings.value("tools/ffmpeg").toString();
}

void AppSettings::setFfmpegPath(const QString& path)
{
    m_settings.setValue("tools/ffmpeg", path.trimmed());
    emit changed();
}

QString AppSettings::ffprobePath() const
{
    return m_settings.value("tools/ffprobe").toString();
}

void AppSettings::setFfprobePath(const QString& path)
{
    m_settings.setValue("tools/ffprobe", path.trimmed());
    emit changed();
}

int AppSettings::maxParallelJobs() const
{
    return qBound(1, m_settings.value("queue/maxParallel", 1).toInt(), 8);
}

void AppSettings::setMaxParallelJobs(int count)
{
    m_settings.setValue("queue/maxParallel", qBound(1, count, 8));
    emit changed();
}

bool AppSettings::lowPriority() const
{
    return m_settings.value("queue/lowPriority", true).toBool();
}

void AppSettings::setLowPriority(bool lowPriority)
{
    m_settings.setValue("queue/lowPriority", lowPriority);
    emit changed();
}

bool AppSettings::overwriteExisting() const
{
    return m_settings.value("output/overwrite", false).toBool();
}

void AppSettings::setOverwriteExisting(bool overwrite)
{
    m_settings.setValue("output/overwrite", overwrite);
    emit changed();
}

QString AppSettings::lastInputFolder() const
{
    const QString folder = m_settings.value("folders/input").toString();
    if (!folder.isEmpty() && QFileInfo(folder).isDir())
        return folder;
    const QString videos = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    return videos.isEmpty() ? QDir::homePath() : videos;
}

void AppSettings::setLastInputFolder(const QString& folder)
{
    m_settings.setValue("folders/input", folder);
}

QString AppSettings::lastOutputFolder() const
{
    const QString folder = m_settings.value("folders/output").toString();
    if (!folder.isEmpty() && QFileInfo(folder).isDir())
        return folder;
    return lastInputFolder();
}

void AppSettings::setLastOutputFolder(const QString& folder)
{
    m_settings.setValue("folders/output", folder);
}

QVariant AppSettings::value(const QString& key, const QVariant& fallback) const
{
    return m_settings.value(key, fallback);
}

void AppSettings::setValue(const QString& key, const QVariant& value)
{
    m_settings.setValue(key, value);
}
