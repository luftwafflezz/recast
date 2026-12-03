#pragma once

#include <QObject>
#include <QSettings>
#include <QString>
#include <QVariant>

// Application preferences, stored with QSettings.
class AppSettings : public QObject {
    Q_OBJECT
public:
    explicit AppSettings(QObject* parent = nullptr);

    QString ffmpegPath() const;      // empty = find on PATH
    void setFfmpegPath(const QString& path);
    QString ffprobePath() const;
    void setFfprobePath(const QString& path);

    int maxParallelJobs() const;
    void setMaxParallelJobs(int count);
    bool lowPriority() const;
    void setLowPriority(bool lowPriority);
    // Batch tools: replace existing files instead of adding a number to the name.
    bool overwriteExisting() const;
    void setOverwriteExisting(bool overwrite);

    QString lastInputFolder() const;
    void setLastInputFolder(const QString& folder);
    QString lastOutputFolder() const;
    void setLastOutputFolder(const QString& folder);

    // Free-form storage for window layout and per-page options.
    QVariant value(const QString& key, const QVariant& fallback = QVariant()) const;
    void setValue(const QString& key, const QVariant& value);

signals:
    void changed();

private:
    QSettings m_settings;
};
