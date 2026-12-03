#pragma once

#include <QString>
#include <QStringList>

// One ffmpeg run in the queue.
struct Job {
    enum class State { Queued, Running, Done, Failed, Cancelled };

    // --- Description: fixed once the job is queued ---
    QString tool;            // "Convert", "Trim", ...
    QString title;           // shown in the queue, usually the output file name
    QStringList inputs;
    QString outputPath;      // final destination; ffmpeg writes a temporary sibling first
    QStringList args;        // ffmpeg arguments, without the output path
    double duration = 0;     // expected output duration in seconds, 0 if unknown
    bool overwrite = false;  // replace outputPath if it exists (otherwise a number is added)
    QStringList tempFiles;   // helper files to delete once the job leaves the queue

    // --- Runtime state: maintained by JobQueue ---
    int id = 0;
    State state = State::Queued;
    double progress = 0;     // 0..1, or -1 while unknown
    double speed = 0;
    double etaSeconds = -1;
    double elapsedSeconds = 0;
    qint64 outputSize = 0;
    QString error;
    QString log;

    bool isActive() const { return state == State::Queued || state == State::Running; }
};
