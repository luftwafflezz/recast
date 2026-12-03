#pragma once

#include <QObject>
#include <QString>
#include <QTimer>

class AppSettings;
class JobQueue;
class PresetStore;
class Prober;
class Toolchain;

// The long-lived engine objects every part of the interface works with.
struct AppContext {
    AppSettings* settings = nullptr;
    Toolchain* toolchain = nullptr;
    Prober* prober = nullptr;
    JobQueue* queue = nullptr;
    PresetStore* presets = nullptr;
};

// Creates the engine objects and keeps them in step with the preferences:
// whenever AppSettings changes, the queue limits are updated and ffmpeg is
// looked up again if its configured location changed.
class AppServices : public QObject {
    Q_OBJECT
public:
    explicit AppServices(QObject* parent = nullptr);

    const AppContext& context() const { return m_context; }

    // Finds ffmpeg and applies all preferences. Call once at startup.
    void start();

private:
    void applySettings();

    AppContext m_context;
    QTimer m_applyTimer;
    QString m_appliedFfmpeg;
    QString m_appliedFfprobe;
    bool m_started = false;
};
