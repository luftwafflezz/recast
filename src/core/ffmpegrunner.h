#pragma once

#include "core/progressparser.h"

#include <QObject>
#include <QStringList>

class QProcess;

// Runs one ffmpeg process, reporting progress and collecting its log.
class FfmpegRunner : public QObject {
    Q_OBJECT
public:
    enum class Result { Success, Failed, Cancelled };
    Q_ENUM(Result)

    explicit FfmpegRunner(QObject* parent = nullptr);
    ~FfmpegRunner() override;

    void setLowPriority(bool lowPriority) { m_lowPriority = lowPriority; }

    // args is the full argument list including the output path. Flags for
    // progress reporting are added here.
    void start(const QString& program, const QStringList& args);
    // Asks ffmpeg to stop cleanly, escalating to a kill if it does not.
    void cancel();
    bool isRunning() const;

    // Picks the most informative error line out of ffmpeg's log.
    static QString summarizeError(const QStringList& logLines, int exitCode);

signals:
    void progress(const ProgressInfo& info);
    void logText(const QString& text);
    void finished(FfmpegRunner::Result result, const QString& error);

private:
    void readProgress();
    void readLog();
    void finish(Result result, const QString& error);

    QProcess* m_process = nullptr;
    ProgressParser m_parser;
    QStringList m_tail;        // last lines of stderr, for error reporting
    QString m_partialLine;
    bool m_cancelRequested = false;
    bool m_lowPriority = false;
};
