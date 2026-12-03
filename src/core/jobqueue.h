#pragma once

#include "core/ffmpegrunner.h"
#include "core/job.h"

#include <QAbstractTableModel>
#include <QElapsedTimer>
#include <QSet>

#include <memory>
#include <vector>

class Toolchain;

// The list of jobs and the scheduler that runs them. It is also the table
// model behind the queue view.
class JobQueue : public QAbstractTableModel {
    Q_OBJECT
public:
    enum Column { TitleColumn, ToolColumn, ProgressColumn, DetailsColumn, ColumnCount };
    enum Role { StateRole = Qt::UserRole + 1, ProgressRole, JobIdRole };

    explicit JobQueue(Toolchain* toolchain, QObject* parent = nullptr);
    ~JobQueue() override;

    // Adds a job and starts it as soon as a slot is free. Returns its id.
    int add(Job job);
    void cancel(int id);
    void cancelAll();
    void retry(int id);
    void remove(int id);      // cancels first if it is running
    void clearFinished();

    void setPaused(bool paused);   // paused: running jobs continue, no new ones start
    bool isPaused() const { return m_paused; }
    void setMaxParallel(int count);
    void setLowPriority(bool lowPriority) { m_lowPriority = lowPriority; }

    const Job* job(int id) const;
    int idAt(int row) const;
    int rowOf(int id) const;
    int count(Job::State state) const;
    int jobCount() const { return int(m_entries.size()); }
    bool hasActiveJobs() const;       // anything queued or running
    double overallProgress() const;   // 0..1 across jobs that are not cancelled
    // Output paths promised to jobs that have not finished yet.
    QSet<QString> reservedOutputs() const;
    // OutputNaming::fileIdentity() of every file a queued or running job reads
    // or writes: its inputs, output, temporary file and helper files.
    QSet<QString> busyFiles() const;
    // Kills running jobs immediately; used when the application quits.
    void shutdown();

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

signals:
    void jobChanged(int id);
    void jobFinished(int id);
    void logAppended(int id, const QString& text);
    void activityChanged();   // counts or overall progress changed
    void allFinished();       // the last active job just ended

private:
    struct Entry {
        Job job;
        FfmpegRunner* runner = nullptr;
        QElapsedTimer timer;
        QString tempPath;
        bool removeWhenDone = false;
        // fileIdentity() of the job's files, kept because planning a large
        // batch compares against every active job.
        QStringList readIds;   // inputs and helper files
        QString outputId;
        QString tempId;
    };

    Entry* find(int id) const;
    void startNext();
    void start(Entry& entry);
    void onProgress(int id, const ProgressInfo& info);
    void onFinished(int id, FfmpegRunner::Result result, const QString& error);
    void fail(Entry& entry, const QString& error);
    void notifyIfIdle();
    QSet<QString> filesOfOtherJobs(const Entry* self) const;
    void moveOffOtherDestinations(Job& job, const Entry* self) const;
    static void rememberIdentities(Entry& entry);
    void notifyRow(int id);
    void eraseRow(int row);
    static void deleteTempFiles(const Job& job);

    Toolchain* m_toolchain;
    std::vector<std::unique_ptr<Entry>> m_entries;
    int m_nextId = 1;
    int m_maxParallel = 1;
    bool m_paused = false;
    bool m_lowPriority = false;
    bool m_runInProgress = false;   // allFinished is still owed for this run
};
