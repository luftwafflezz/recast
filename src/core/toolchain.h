#pragma once

#include "core/codecs.h"

#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>

#include <functional>

class QProcess;

// Finds the ffmpeg and ffprobe executables and works out what they can do:
// which encoders and filters are compiled in, and which hardware encoders
// actually work on this machine (and on which device).
class Toolchain : public QObject {
    Q_OBJECT
public:
    explicit Toolchain(QObject* parent = nullptr);
    ~Toolchain() override;

    // Empty paths mean "look on PATH", then in toolSearchFolders().
    void setCustomPaths(const QString& ffmpeg, const QString& ffprobe);

    // Queries ffmpeg (a few quick blocking calls), then tests hardware
    // encoders in the background: first in 8-bit, which decides what is
    // offered, then in 10-bit. changed() is emitted after each phase.
    void detect();

    bool available() const { return m_available; }
    QString problem() const { return m_problem; }   // why it is unavailable
    QString ffmpeg() const { return m_ffmpeg; }
    QString ffprobe() const { return m_ffprobe; }
    QString version() const { return m_version; }

    // True when the encoder can be used: compiled in and, for hardware
    // encoders, proven to work by a test encode.
    bool hasEncoder(const QString& id) const;
    // True when the encoder can write 10-bit. A hardware encoder counts until
    // its 10-bit test encode has failed.
    bool hasTenBit(const QString& id) const;
    bool hasFilter(const QString& name) const;
    // True when the scale filter takes a reference input (scale=rw:rh), which
    // FFmpeg 7.1 added; older versions need scale2ref instead.
    bool scaleTakesReference() const { return m_scaleReference; }
    // Why this ffmpeg can't run these arguments: an encoder or filter they use
    // that it was built without (Homebrew's ffmpeg has no libass or libvorbis,
    // for example). Empty when it can, and while nothing is known yet.
    QString missingFor(const QStringList& args) const;
    // The same, given what is available; used by missingFor() and by tests.
    static QString missingFor(const QStringList& args, const std::function<bool(const QString&)>& hasEncoder,
                              const std::function<bool(const QString&)>& hasFilter);
    bool hardwareProbeFinished() const { return m_hardwareDone; }
    bool tenBitProbeFinished() const { return m_tenBitDone; }
    HwDevices hwDevices() const { return m_devices; }
    // Human-readable list of working hardware encoders.
    QString hardwareSummary() const;

    // Where ffmpeg may live when it is not on PATH: an app started from the
    // macOS Finder or Dock does not get the shell's PATH. Empty elsewhere.
    static QStringList toolSearchFolders();
    // Looks on PATH first, then in `fallbackFolders`.
    static QString findTool(const QString& name, const QStringList& fallbackFolders = toolSearchFolders());

signals:
    void changed();
    void hardwareProbeDone();

private:
    struct Probe {
        QString encoder;
        QString device;
        int bitDepth = 8;
    };

    void startHardwareProbe();
    void runNextProbe();
    void finishProbe(bool success);
    void queueTenBitProbes();
    static QStringList probeArgs(const VideoEncoderDef& def, const QString& device, int bitDepth);

    QString m_customFfmpeg;
    QString m_customFfprobe;
    QString m_ffmpeg;
    QString m_ffprobe;
    QString m_version;
    QString m_problem;
    bool m_available = false;
    bool m_hardwareDone = false;
    bool m_tenBitDone = false;
    bool m_scaleReference = true;
    QSet<QString> m_compiledEncoders;
    QSet<QString> m_filters;
    QSet<QString> m_workingHardware;
    HwDevices m_devices;

    QList<Probe> m_probeQueue;
    QProcess* m_probeProcess = nullptr;
    int m_generation = 0;
};
