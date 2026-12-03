#include "core/ffmpegrunner.h"

#include <QProcess>
#include <QRegularExpression>
#include <QTimer>

#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

namespace {
constexpr int kTailLines = 40;
}

FfmpegRunner::FfmpegRunner(QObject* parent)
    : QObject(parent)
{
}

FfmpegRunner::~FfmpegRunner()
{
    if (m_process && m_process->state() != QProcess::NotRunning) {
        m_process->disconnect(this);
        m_process->kill();
        m_process->waitForFinished(2000);
    }
}

bool FfmpegRunner::isRunning() const
{
    return m_process && m_process->state() != QProcess::NotRunning;
}

void FfmpegRunner::start(const QString& program, const QStringList& args)
{
    Q_ASSERT(!m_process);
    m_cancelRequested = false;
    m_parser.reset();
    m_tail.clear();
    m_partialLine.clear();

    m_process = new QProcess(this);
#ifdef Q_OS_UNIX
    if (m_lowPriority) {
        // Keeps the desktop responsive while every core is encoding.
        m_process->setChildProcessModifier([] {
            if (::nice(10) == -1) {
                // Not fatal: the encode simply runs at normal priority.
            }
        });
    }
#endif
    connect(m_process, &QProcess::readyReadStandardOutput, this, &FfmpegRunner::readProgress);
    connect(m_process, &QProcess::readyReadStandardError, this, &FfmpegRunner::readLog);
    connect(m_process, &QProcess::finished, this, [this](int exitCode, QProcess::ExitStatus status) {
        readProgress();
        readLog();
        if (!m_partialLine.isEmpty()) {
            m_tail.append(m_partialLine);
            m_partialLine.clear();
        }
        if (m_cancelRequested)
            finish(Result::Cancelled, QString());
        else if (status == QProcess::NormalExit && exitCode == 0)
            finish(Result::Success, QString());
        else if (status == QProcess::CrashExit)
            finish(Result::Failed, tr("FFmpeg stopped unexpectedly"));
        else
            finish(Result::Failed, summarizeError(m_tail, exitCode));
    });
    connect(m_process, &QProcess::errorOccurred, this, [this, program](QProcess::ProcessError error) {
        // Only a failed start skips the finished() signal.
        if (error == QProcess::FailedToStart)
            finish(Result::Failed, tr("FFmpeg could not be started (%1)").arg(program));
    });

    // -progress gives machine-readable status on stdout; -nostats keeps the
    // human-readable status line out of the log. stdin stays open for "q".
    QStringList fullArgs{"-hide_banner", "-y", "-nostats", "-progress", "pipe:1", "-stats_period", "0.25"};
    fullArgs << args;
    m_process->start(program, fullArgs, QIODevice::ReadWrite);
}

void FfmpegRunner::cancel()
{
    if (!isRunning())
        return;
    m_cancelRequested = true;
    // "q" lets ffmpeg finish the file properly; fall back to signals if it is stuck.
    m_process->write("q\n");
    QTimer::singleShot(3000, m_process, [process = m_process] {
        if (process->state() != QProcess::NotRunning)
            process->terminate();
    });
    QTimer::singleShot(6000, m_process, [process = m_process] {
        if (process->state() != QProcess::NotRunning)
            process->kill();
    });
}

void FfmpegRunner::readProgress()
{
    if (!m_process)
        return;
    const QList<ProgressInfo> reports = m_parser.feed(m_process->readAllStandardOutput());
    for (const ProgressInfo& report : reports)
        emit progress(report);
}

void FfmpegRunner::readLog()
{
    if (!m_process)
        return;
    QString text = QString::fromUtf8(m_process->readAllStandardError());
    if (text.isEmpty())
        return;
    text.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    emit logText(text);

    // Keep the last complete lines for error reporting.
    m_partialLine += text;
    QStringList lines = m_partialLine.split(QLatin1Char('\n'));
    m_partialLine = lines.takeLast();
    for (const QString& line : lines) {
        if (!line.trimmed().isEmpty())
            m_tail.append(line);
    }
    while (m_tail.size() > kTailLines)
        m_tail.removeFirst();
}

void FfmpegRunner::finish(Result result, const QString& error)
{
    if (!m_process)
        return;
    m_process->disconnect(this);
    m_process->deleteLater();
    m_process = nullptr;
    emit finished(result, error);
}

QString FfmpegRunner::summarizeError(const QStringList& logLines, int exitCode)
{
    // ffmpeg ends a failed run with several generic lines; the useful one is
    // usually just above them, e.g. "Subtitle codec mov_text is not supported".
    static const QStringList generic = {
        "Conversion failed", "Error opening output file", "Error opening output files",
        "Terminating thread", "Task finished with error", "Error sending frames to consumers",
        "Could not open encoder before EOF", "Nothing was written into output file",
        "Error while filtering", "Error while opening encoder", "Could not write header",
        "Error initializing output stream", "Error submitting",
    };
    static const QStringList signs = {
        "error", "invalid", "not supported", "unsupported", "no such file", "does not",
        "unable", "cannot", "could not", "failed", "unrecognized", "unknown", "already exists",
        "permission denied", "no space left", "not found", "matches no streams", "not divisible",
    };
    static const QRegularExpression prefix(QStringLiteral("^(\\[[^\\]]*\\]\\s*)+"));

    auto clean = [](const QString& line) {
        QString text = line.trimmed();
        text.remove(prefix);
        return text;
    };

    // A subtitle file in the wrong encoding is named early, then buried under
    // the stream dump and the generic lines.
    for (const QString& line : logLines) {
        if (line.contains(QLatin1String("sub_charenc")))
            return clean(line);
    }

    const int first = qMax(0, int(logLines.size()) - 12);
    QString fallback;
    for (int i = first; i < logLines.size(); ++i) {
        const QString text = clean(logLines.at(i));
        if (text.isEmpty())
            continue;
        bool isGeneric = false;
        for (const QString& phrase : generic)
            isGeneric = isGeneric || text.contains(phrase, Qt::CaseInsensitive);
        bool looksLikeError = false;
        for (const QString& sign : signs)
            looksLikeError = looksLikeError || text.contains(sign, Qt::CaseInsensitive);
        if (looksLikeError && !isGeneric)
            return text;
        if (looksLikeError && fallback.isEmpty())
            fallback = text;
    }
    if (!fallback.isEmpty())
        return fallback;
    for (int i = logLines.size() - 1; i >= first; --i) {
        const QString text = clean(logLines.at(i));
        if (!text.isEmpty())
            return text;
    }
    return tr("FFmpeg exited with code %1").arg(exitCode);
}
