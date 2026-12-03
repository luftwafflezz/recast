#include "core/jobqueue.h"

#include "core/outputnaming.h"
#include "core/timefmt.h"
#include "core/toolchain.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

namespace {
constexpr int kMaxLogChars = 400000;
}

JobQueue::JobQueue(Toolchain* toolchain, QObject* parent)
    : QAbstractTableModel(parent)
    , m_toolchain(toolchain)
{
}

JobQueue::~JobQueue()
{
    shutdown();
    for (const auto& entry : m_entries)
        deleteTempFiles(entry->job);
}

JobQueue::Entry* JobQueue::find(int id) const
{
    for (const auto& entry : m_entries) {
        if (entry->job.id == id)
            return entry.get();
    }
    return nullptr;
}

const Job* JobQueue::job(int id) const
{
    const Entry* entry = find(id);
    return entry ? &entry->job : nullptr;
}

int JobQueue::idAt(int row) const
{
    if (row < 0 || row >= int(m_entries.size()))
        return 0;
    return m_entries[size_t(row)]->job.id;
}

int JobQueue::rowOf(int id) const
{
    for (size_t i = 0; i < m_entries.size(); ++i) {
        if (m_entries[i]->job.id == id)
            return int(i);
    }
    return -1;
}

int JobQueue::count(Job::State state) const
{
    int total = 0;
    for (const auto& entry : m_entries)
        total += entry->job.state == state ? 1 : 0;
    return total;
}

bool JobQueue::hasActiveJobs() const
{
    for (const auto& entry : m_entries) {
        if (entry->job.isActive())
            return true;
    }
    return false;
}

double JobQueue::overallProgress() const
{
    double sum = 0;
    int counted = 0;
    for (const auto& entry : m_entries) {
        const Job& job = entry->job;
        if (job.state == Job::State::Cancelled)
            continue;
        ++counted;
        if (job.state == Job::State::Done || job.state == Job::State::Failed)
            sum += 1.0;
        else if (job.state == Job::State::Running)
            sum += qBound(0.0, job.progress, 1.0);
    }
    return counted > 0 ? sum / counted : 0.0;
}

QSet<QString> JobQueue::reservedOutputs() const
{
    QSet<QString> outputs;
    for (const auto& entry : m_entries) {
        if (entry->job.isActive())
            outputs.insert(entry->job.outputPath);
    }
    return outputs;
}

QSet<QString> JobQueue::busyFiles() const
{
    return filesOfOtherJobs(nullptr);
}

QSet<QString> JobQueue::filesOfOtherJobs(const Entry* self) const
{
    QSet<QString> files;
    for (const auto& entry : m_entries) {
        if (entry.get() == self || !entry->job.isActive())
            continue;
        for (const QString& id : entry->readIds)
            files.insert(id);
        files.insert(entry->outputId);
        if (!entry->tempId.isEmpty())
            files.insert(entry->tempId);
    }
    return files;
}

void JobQueue::rememberIdentities(Entry& entry)
{
    entry.readIds.clear();
    for (const QStringList& paths : {entry.job.inputs, entry.job.tempFiles}) {
        for (const QString& path : paths)
            entry.readIds << OutputNaming::fileIdentity(path);
    }
    entry.outputId = OutputNaming::fileIdentity(entry.job.outputPath);
}

// Two active jobs must not share a destination, and none may land on a file
// another job is still writing: whichever finished later would destroy it.
void JobQueue::moveOffOtherDestinations(Job& job, const Entry* self) const
{
    const QString identity = OutputNaming::fileIdentity(job.outputPath);
    bool clash = false;
    for (const auto& entry : m_entries) {
        if (entry.get() == self || !entry->job.isActive())
            continue;
        clash = entry->outputId == identity || entry->tempId == identity;
        if (clash)
            break;
    }
    if (!clash)
        return;
    const bool titledAfterFile = job.title == QFileInfo(job.outputPath).fileName();
    job.outputPath = OutputNaming::uniquePath(job.outputPath, filesOfOtherJobs(self));
    if (titledAfterFile)
        job.title = QFileInfo(job.outputPath).fileName();
}

int JobQueue::add(Job job)
{
    moveOffOtherDestinations(job, nullptr);
    job.id = m_nextId++;
    job.state = Job::State::Queued;
    job.progress = 0;
    const int id = job.id;

    const int row = int(m_entries.size());
    beginInsertRows(QModelIndex(), row, row);
    auto entry = std::make_unique<Entry>();
    entry->job = std::move(job);
    rememberIdentities(*entry);
    m_entries.push_back(std::move(entry));
    endInsertRows();

    m_runInProgress = true;
    emit activityChanged();
    startNext();
    return id;
}

void JobQueue::cancel(int id)
{
    Entry* entry = find(id);
    if (!entry)
        return;
    if (entry->job.state == Job::State::Queued) {
        entry->job.state = Job::State::Cancelled;
        notifyRow(id);
        emit jobFinished(id);
        emit activityChanged();
        notifyIfIdle();
    } else if (entry->job.state == Job::State::Running && entry->runner) {
        entry->runner->cancel();
    }
}

void JobQueue::cancelAll()
{
    QList<int> ids;
    for (const auto& entry : m_entries) {
        if (entry->job.isActive())
            ids.append(entry->job.id);
    }
    // Queued jobs first, so none of them starts when a running one stops.
    for (int id : ids) {
        if (const Job* j = job(id); j && j->state == Job::State::Queued)
            cancel(id);
    }
    for (int id : ids) {
        if (const Job* j = job(id); j && j->state == Job::State::Running)
            cancel(id);
    }
}

void JobQueue::retry(int id)
{
    Entry* entry = find(id);
    if (!entry || entry->job.isActive() || entry->job.state == Job::State::Done)
        return;
    Job& job = entry->job;
    moveOffOtherDestinations(job, entry);
    rememberIdentities(*entry);
    job.state = Job::State::Queued;
    job.progress = 0;
    job.speed = 0;
    job.etaSeconds = -1;
    job.elapsedSeconds = 0;
    job.outputSize = 0;
    job.error.clear();
    job.log.clear();
    m_runInProgress = true;
    notifyRow(id);
    emit activityChanged();
    startNext();
}

void JobQueue::remove(int id)
{
    Entry* entry = find(id);
    if (!entry)
        return;
    if (entry->job.state == Job::State::Running) {
        entry->removeWhenDone = true;
        cancel(id);
        return;
    }
    eraseRow(rowOf(id));
    emit activityChanged();
    notifyIfIdle();
}

void JobQueue::clearFinished()
{
    for (int row = int(m_entries.size()) - 1; row >= 0; --row) {
        if (!m_entries[size_t(row)]->job.isActive())
            eraseRow(row);
    }
    emit activityChanged();
}

void JobQueue::eraseRow(int row)
{
    if (row < 0 || row >= int(m_entries.size()))
        return;
    beginRemoveRows(QModelIndex(), row, row);
    deleteTempFiles(m_entries[size_t(row)]->job);
    m_entries.erase(m_entries.begin() + row);
    endRemoveRows();
}

void JobQueue::deleteTempFiles(const Job& job)
{
    for (const QString& path : job.tempFiles)
        QFile::remove(path);
}

void JobQueue::setPaused(bool paused)
{
    if (m_paused == paused)
        return;
    m_paused = paused;
    // Waiting rows say whether the queue is paused, so their text just changed.
    if (!m_entries.empty())
        emit dataChanged(index(0, DetailsColumn), index(int(m_entries.size()) - 1, DetailsColumn));
    emit activityChanged();
    startNext();
}

void JobQueue::setMaxParallel(int count)
{
    m_maxParallel = qBound(1, count, 8);
    startNext();
}

void JobQueue::shutdown()
{
    m_runInProgress = false;
    for (const auto& entry : m_entries) {
        if (entry->runner) {
            entry->runner->disconnect(this);
            delete entry->runner;   // kills the process and waits briefly
            entry->runner = nullptr;
            if (!entry->tempPath.isEmpty())
                QFile::remove(entry->tempPath);
            entry->job.state = Job::State::Cancelled;
        }
    }
}

void JobQueue::startNext()
{
    // Each pass turns one queued job into a running (or failed) one, so this ends.
    while (!m_paused && count(Job::State::Running) < m_maxParallel) {
        Entry* next = nullptr;
        for (const auto& entry : m_entries) {
            if (entry->job.state == Job::State::Queued) {
                next = entry.get();
                break;
            }
        }
        if (!next)
            break;
        start(*next);
    }
}

void JobQueue::fail(Entry& entry, const QString& error)
{
    entry.job.state = Job::State::Failed;
    entry.job.error = error;
    entry.job.log += error + QLatin1Char('\n');
    const int id = entry.job.id;
    notifyRow(id);
    emit logAppended(id, error + QLatin1Char('\n'));
    emit jobFinished(id);
    emit activityChanged();
    notifyIfIdle();
}

// One allFinished per run, however many code paths notice the queue went idle.
void JobQueue::notifyIfIdle()
{
    if (!m_runInProgress || hasActiveJobs())
        return;
    m_runInProgress = false;
    emit allFinished();
}

void JobQueue::start(Entry& entry)
{
    Job& job = entry.job;
    const int id = job.id;

    if (!m_toolchain->available()) {
        fail(entry, m_toolchain->problem().isEmpty() ? tr("FFmpeg is not available") : m_toolchain->problem());
        return;
    }
    for (const QString& input : job.inputs) {
        if (OutputNaming::sameFile(input, job.outputPath)) {
            fail(entry, tr("The output would overwrite its own source file. Choose a different name."));
            return;
        }
    }
    if (job.overwrite && QFileInfo::exists(job.outputPath)) {
        const QString identity = OutputNaming::fileIdentity(job.outputPath);
        for (const auto& other : m_entries) {
            if (other.get() == &entry || !other->job.isActive())
                continue;
            if (other->readIds.contains(identity)) {
                fail(entry, tr("\"%1\" was not replaced because another job in the queue still reads it. "
                               "Choose a different name.").arg(QFileInfo(job.outputPath).fileName()));
                return;
            }
        }
    }
    const QString directory = QFileInfo(job.outputPath).absolutePath();
    if (!QDir().mkpath(directory)) {
        fail(entry, tr("The folder \"%1\" could not be created").arg(directory));
        return;
    }

    entry.tempPath = OutputNaming::temporaryPath(job.outputPath, busyFiles());
    entry.tempId = OutputNaming::fileIdentity(entry.tempPath);
    entry.runner = new FfmpegRunner(this);
    entry.runner->setLowPriority(m_lowPriority);
    connect(entry.runner, &FfmpegRunner::progress, this,
            [this, id](const ProgressInfo& info) { onProgress(id, info); });
    connect(entry.runner, &FfmpegRunner::logText, this, [this, id](const QString& text) {
        Entry* e = find(id);
        if (!e)
            return;
        e->job.log += text;
        if (e->job.log.size() > kMaxLogChars)
            e->job.log.remove(0, e->job.log.size() - kMaxLogChars);
        emit logAppended(id, text);
    });
    connect(entry.runner, &FfmpegRunner::finished, this,
            [this, id](FfmpegRunner::Result result, const QString& error) { onFinished(id, result, error); });

    job.state = Job::State::Running;
    job.progress = job.duration > 0 ? 0.0 : -1.0;
    job.speed = 0;
    job.etaSeconds = -1;
    job.error.clear();
    entry.timer.start();
    notifyRow(id);
    emit activityChanged();

    QStringList args = job.args;
    args << entry.tempPath;
    entry.runner->start(m_toolchain->ffmpeg(), args);
}

void JobQueue::onProgress(int id, const ProgressInfo& info)
{
    Entry* entry = find(id);
    if (!entry || entry->job.state != Job::State::Running)
        return;
    Job& job = entry->job;
    job.elapsedSeconds = entry->timer.elapsed() / 1000.0;
    if (info.speed > 0)
        job.speed = info.speed;
    if (info.totalSize >= 0)
        job.outputSize = info.totalSize;
    if (job.duration > 0 && info.outTime >= 0) {
        // Never report 100% until ffmpeg has actually exited.
        job.progress = qBound(0.0, info.outTime / job.duration, 0.999);
        const double remaining = qMax(0.0, job.duration - info.outTime);
        job.etaSeconds = job.speed > 0 ? remaining / job.speed : -1;
    }
    notifyRow(id);
    emit activityChanged();
}

void JobQueue::onFinished(int id, FfmpegRunner::Result result, const QString& error)
{
    Entry* entry = find(id);
    if (!entry)
        return;
    Job& job = entry->job;
    job.elapsedSeconds = entry->timer.isValid() ? entry->timer.elapsed() / 1000.0 : 0;
    entry->runner->deleteLater();
    entry->runner = nullptr;

    const QString tempPath = entry->tempPath;
    entry->tempPath.clear();
    entry->tempId.clear();

    if (result == FfmpegRunner::Result::Success) {
        const QFileInfo temp(tempPath);
        if (!temp.exists() || temp.size() == 0) {
            QFile::remove(tempPath);
            job.state = Job::State::Failed;
            job.error = tr("FFmpeg finished without producing a file");
        } else {
            // Move the finished file into place. Only now is anything replaced.
            const QSet<QString> busy = filesOfOtherJobs(entry);
            QString finalPath = job.outputPath;
            // A job queued after this one started may read the file named as this output.
            const bool inUse = busy.contains(OutputNaming::fileIdentity(finalPath));
            if (inUse || (!job.overwrite && QFileInfo::exists(finalPath)))
                finalPath = OutputNaming::uniquePath(finalPath, busy);
            const bool replacing = job.overwrite && !inUse;
            if (replacing ? OutputNaming::replaceFile(tempPath, finalPath) : QFile::rename(tempPath, finalPath)) {
                if (inUse) {
                    const QString note = tr("\"%1\" is still needed by another job, so the result was saved as \"%2\"\n")
                                             .arg(QFileInfo(job.outputPath).fileName(), QFileInfo(finalPath).fileName());
                    job.log += note;
                    emit logAppended(id, note);
                }
                job.outputPath = finalPath;
                job.outputSize = QFileInfo(finalPath).size();
                job.progress = 1.0;
                job.state = Job::State::Done;
            } else {
                job.state = Job::State::Failed;
                job.error = tr("The finished file could not be moved to \"%1\"; it was left as \"%2\"")
                                .arg(finalPath, tempPath);
            }
        }
    } else {
        QFile::remove(tempPath);
        if (result == FfmpegRunner::Result::Cancelled) {
            job.state = Job::State::Cancelled;
        } else {
            job.state = Job::State::Failed;
            job.error = error;
        }
    }
    job.etaSeconds = -1;

    const bool removeNow = entry->removeWhenDone;
    notifyRow(id);
    emit jobFinished(id);
    if (removeNow)
        eraseRow(rowOf(id));
    emit activityChanged();

    startNext();
    notifyIfIdle();
}

void JobQueue::notifyRow(int id)
{
    const int row = rowOf(id);
    if (row < 0)
        return;
    emit dataChanged(index(row, 0), index(row, ColumnCount - 1));
    emit jobChanged(id);
}

int JobQueue::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : int(m_entries.size());
}

int JobQueue::columnCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant JobQueue::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return QVariant();
    switch (section) {
    case TitleColumn: return tr("Job");
    case ToolColumn: return tr("Tool");
    case ProgressColumn: return tr("Progress");
    case DetailsColumn: return tr("Details");
    default: return QVariant();
    }
}

QVariant JobQueue::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= int(m_entries.size()))
        return QVariant();
    const Job& job = m_entries[size_t(index.row())]->job;

    if (role == StateRole)
        return int(job.state);
    if (role == ProgressRole)
        return job.progress;
    if (role == JobIdRole)
        return job.id;

    if (role == Qt::ToolTipRole) {
        if (index.column() == DetailsColumn && job.state == Job::State::Failed)
            return job.error;
        QStringList lines;
        for (const QString& input : job.inputs)
            lines << QDir::toNativeSeparators(input);
        lines << QStringLiteral("→ ") + QDir::toNativeSeparators(job.outputPath);
        return lines.join(QLatin1Char('\n'));
    }

    if (role != Qt::DisplayRole)
        return QVariant();

    switch (index.column()) {
    case TitleColumn:
        return job.title;
    case ToolColumn:
        return job.tool;
    case ProgressColumn:
        switch (job.state) {
        case Job::State::Queued: return tr("Queued");
        case Job::State::Running:
            return job.progress < 0 ? tr("Working…") : QStringLiteral("%1%").arg(int(job.progress * 100));
        case Job::State::Done: return tr("Done");
        case Job::State::Failed: return tr("Failed");
        case Job::State::Cancelled: return tr("Cancelled");
        }
        return QVariant();
    case DetailsColumn:
        switch (job.state) {
        case Job::State::Queued:
            return m_paused ? tr("Queue is paused") : tr("Waiting for its turn");
        case Job::State::Running: {
            QStringList parts;
            if (job.speed > 0)
                parts << tr("%1× speed").arg(job.speed, 0, 'f', job.speed < 10 ? 1 : 0);
            if (job.etaSeconds >= 0)
                parts << tr("%1 left").arg(TimeFmt::approximate(job.etaSeconds));
            else if (job.elapsedSeconds > 0)
                parts << tr("%1 elapsed").arg(TimeFmt::approximate(job.elapsedSeconds));
            return parts.isEmpty() ? tr("Starting…") : parts.join(QStringLiteral(" · "));
        }
        case Job::State::Done:
            return tr("%1 · took %2").arg(TimeFmt::fileSize(job.outputSize),
                                          TimeFmt::approximate(job.elapsedSeconds));
        case Job::State::Failed:
            return job.error;
        case Job::State::Cancelled:
            return QString();
        }
        return QVariant();
    default:
        return QVariant();
    }
}
