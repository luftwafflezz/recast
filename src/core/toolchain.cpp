#include "core/toolchain.h"

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>

namespace {

// Runs a short command and returns its stdout, or a null array on failure.
QByteArray runQuick(const QString& program, const QStringList& args, int timeoutMs = 8000)
{
    QProcess process;
    process.setProcessChannelMode(QProcess::SeparateChannels);
    process.start(program, args, QIODevice::ReadOnly);
    if (!process.waitForStarted(timeoutMs))
        return QByteArray();
    if (!process.waitForFinished(timeoutMs)) {
        process.kill();
        process.waitForFinished(1000);
        return QByteArray();
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
        return QByteArray();
    const QByteArray output = process.readAllStandardOutput();
    return output.isNull() ? QByteArray("") : output;
}

QString resolveExecutable(const QString& custom, const QString& name, const QString& siblingOf = QString())
{
    if (!custom.isEmpty()) {
        const QFileInfo info(custom);
        return info.isFile() && info.isExecutable() ? info.absoluteFilePath() : QString();
    }
    // Prefer an ffprobe that sits next to a hand-picked ffmpeg.
    if (!siblingOf.isEmpty()) {
        const QString sibling = QStandardPaths::findExecutable(name, {QFileInfo(siblingOf).absolutePath()});
        if (!sibling.isEmpty())
            return sibling;
    }
    return Toolchain::findTool(name);
}

// Parses "ffmpeg -encoders": lines look like " V....D libx264   description".
QSet<QString> parseEncoders(const QByteArray& output)
{
    QSet<QString> names;
    static const QRegularExpression line(QStringLiteral("^\\s*[VAS][A-Z.]{5}\\s+(\\S+)"));
    bool inList = false;
    for (const QByteArray& raw : output.split('\n')) {
        const QString text = QString::fromUtf8(raw);
        if (!inList) {
            inList = text.trimmed().startsWith(QLatin1String("------"));
            continue;
        }
        const QRegularExpressionMatch match = line.match(text);
        if (match.hasMatch())
            names.insert(match.captured(1));
    }
    return names;
}

// Parses "ffmpeg -filters": lines look like " T.. scale   V->V   description".
QSet<QString> parseFilters(const QByteArray& output)
{
    QSet<QString> names;
    static const QRegularExpression line(QStringLiteral("^\\s*[A-Z.]{2,3}\\s+(\\S+)\\s+\\S+->\\S+"));
    for (const QByteArray& raw : output.split('\n')) {
        const QRegularExpressionMatch match = line.match(QString::fromUtf8(raw));
        if (match.hasMatch())
            names.insert(match.captured(1));
    }
    return names;
}

} // namespace

Toolchain::Toolchain(QObject* parent)
    : QObject(parent)
{
}

Toolchain::~Toolchain()
{
    if (m_probeProcess) {
        m_probeProcess->disconnect(this);
        m_probeProcess->kill();
        m_probeProcess->waitForFinished(1000);
    }
}

QStringList Toolchain::toolSearchFolders()
{
#ifdef Q_OS_MACOS
    return {QStringLiteral("/opt/homebrew/bin"), QStringLiteral("/usr/local/bin"), QStringLiteral("/opt/local/bin")};
#else
    return {};
#endif
}

QString Toolchain::findTool(const QString& name, const QStringList& fallbackFolders)
{
    const QString onPath = QStandardPaths::findExecutable(name);
    // An empty folder list would make findExecutable search PATH again.
    if (!onPath.isEmpty() || fallbackFolders.isEmpty())
        return onPath;
    return QStandardPaths::findExecutable(name, fallbackFolders);
}

void Toolchain::setCustomPaths(const QString& ffmpeg, const QString& ffprobe)
{
    m_customFfmpeg = ffmpeg.trimmed();
    m_customFfprobe = ffprobe.trimmed();
}

void Toolchain::detect()
{
    ++m_generation;
    if (m_probeProcess) {
        m_probeProcess->disconnect(this);
        m_probeProcess->kill();
        m_probeProcess->waitForFinished(1000);
        m_probeProcess->deleteLater();
        m_probeProcess = nullptr;
    }
    m_probeQueue.clear();
    m_available = false;
    m_hardwareDone = false;
    m_tenBitDone = false;
    m_problem.clear();
    m_version.clear();
    m_compiledEncoders.clear();
    m_filters.clear();
    m_workingHardware.clear();
    m_devices = HwDevices();

    m_ffmpeg = resolveExecutable(m_customFfmpeg, QStringLiteral("ffmpeg"));
    m_ffprobe = resolveExecutable(m_customFfprobe, QStringLiteral("ffprobe"),
                                  m_customFfmpeg.isEmpty() ? QString() : m_ffmpeg);

    if (m_ffmpeg.isEmpty()) {
        m_problem = m_customFfmpeg.isEmpty()
            ? tr("FFmpeg was not found. Install it, or set its location in Preferences.")
            : tr("The FFmpeg location set in Preferences is not a program that can be run.");
    } else if (m_ffprobe.isEmpty()) {
        m_problem = tr("ffprobe (part of FFmpeg) was not found. Set its location in Preferences.");
    } else {
        const QByteArray versionOutput = runQuick(m_ffmpeg, {"-hide_banner", "-version"});
        static const QRegularExpression versionPattern(QStringLiteral("ffmpeg version (\\S+)"));
        const QRegularExpressionMatch match = versionPattern.match(QString::fromUtf8(versionOutput));
        if (!match.hasMatch()) {
            m_problem = tr("\"%1\" did not respond like FFmpeg.").arg(m_ffmpeg);
        } else {
            m_version = match.captured(1);
            m_compiledEncoders = parseEncoders(runQuick(m_ffmpeg, {"-hide_banner", "-encoders"}));
            m_filters = parseFilters(runQuick(m_ffmpeg, {"-hide_banner", "-filters"}));
            // FFmpeg 7.1 and later list scale's inputs as "dynamic"; before, it had one.
            m_scaleReference = runQuick(m_ffmpeg, {"-hide_banner", "-h", "filter=scale"}).contains("dynamic");
            m_available = true;
        }
    }

    if (m_available)
        startHardwareProbe();
    else
        m_hardwareDone = m_tenBitDone = true;
    emit changed();
    if (m_hardwareDone)
        emit hardwareProbeDone();
}

bool Toolchain::hasEncoder(const QString& id) const
{
    if (!m_compiledEncoders.contains(id))
        return false;
    const VideoEncoderDef* def = Codecs::videoEncoder(id);
    if (def && def->isHardware())
        return m_workingHardware.contains(id);
    return true;
}

bool Toolchain::hasTenBit(const QString& id) const
{
    const VideoEncoderDef* def = Codecs::videoEncoder(id);
    return def && def->tenBit && (!def->isHardware() || m_devices.canDoTenBit(id));
}

bool Toolchain::hasFilter(const QString& name) const
{
    return m_filters.contains(name);
}

QString Toolchain::missingFor(const QStringList& args) const
{
    if (m_compiledEncoders.isEmpty() || m_filters.isEmpty())
        return QString();   // not detected yet: nothing to go on
    return missingFor(
        args, [this](const QString& id) { return hasEncoder(id); },
        [this](const QString& name) { return hasFilter(name); });
}

namespace {

// The filter names in a filtergraph such as "[0:v]scale=w=640:h=-1,fps=15[v]".
// Commas and semicolons inside quotes or after a backslash belong to an
// option value (a file name, an expression), not to the graph.
QStringList filterNames(const QString& graph)
{
    QStringList pieces;
    QString piece;
    bool quoted = false;
    for (int i = 0; i < graph.size(); ++i) {
        const QChar c = graph.at(i);
        if (c == QLatin1Char('\\') && i + 1 < graph.size()) {
            piece += c;
            piece += graph.at(++i);
        } else if (c == QLatin1Char('\'')) {
            quoted = !quoted;
            piece += c;
        } else if (!quoted && (c == QLatin1Char(',') || c == QLatin1Char(';'))) {
            pieces << piece;
            piece.clear();
        } else {
            piece += c;
        }
    }
    pieces << piece;

    static const QRegularExpression labels(QStringLiteral("^\\s*(\\[[^\\]]*\\]\\s*)*"));
    static const QRegularExpression name(QStringLiteral("^([A-Za-z0-9_]+)"));
    QStringList names;
    for (QString p : std::as_const(pieces)) {
        p.remove(labels);
        const QRegularExpressionMatch match = name.match(p);
        if (match.hasMatch())
            names << match.captured(1);
    }
    return names;
}

} // namespace

QString Toolchain::missingFor(const QStringList& args, const std::function<bool(const QString&)>& hasEncoder,
                              const std::function<bool(const QString&)>& hasFilter)
{
    static const QRegularExpression codecOption(QStringLiteral("^-(c|codec)(:[avs](:\\d+)?)?$"));
    static const QRegularExpression filterOption(QStringLiteral("^-(vf|af|filter_complex|filter(:[av](:\\d+)?)?)$"));
    for (int i = 0; i + 1 < args.size(); ++i) {
        const QString& option = args.at(i);
        const QString& value = args.at(i + 1);
        if (codecOption.match(option).hasMatch()) {
            if (value == QLatin1String("copy") || hasEncoder(value))
                continue;
            if (const AudioEncoderDef* audio = Codecs::audioEncoder(value))
                return tr("This FFmpeg was built without the %1 encoder (%2), so it can't make this file. "
                          "Choose another format, or install an FFmpeg that includes %2.")
                    .arg(audio->label, value);
            if (const VideoEncoderDef* video = Codecs::videoEncoder(value))
                return tr("This FFmpeg can't use the %1 encoder (%2). Choose another codec.").arg(video->label, value);
            return tr("This FFmpeg was built without the %1 encoder, which this needs.").arg(value);
        }
        if (filterOption.match(option).hasMatch()) {
            for (const QString& filter : filterNames(value)) {
                if (hasFilter(filter))
                    continue;
                if (filter == QLatin1String("subtitles") || filter == QLatin1String("ass"))
                    return tr("This FFmpeg can't draw text subtitles: it was built without libass. Adding them as "
                              "a track, extracting them and burning in picture subtitles still work. To burn in "
                              "text, install an FFmpeg that includes libass.");
                return tr("This FFmpeg was built without the %1 filter, which this needs.").arg(filter);
            }
        }
    }
    return QString();
}

QString Toolchain::hardwareSummary() const
{
    if (!m_hardwareDone)
        return tr("Testing…");
    QStringList parts;
    for (const VideoEncoderDef& def : Codecs::videoEncoders()) {
        if (!def.isHardware() || !m_workingHardware.contains(def.id))
            continue;
        const QString device = m_devices.device(def.id);
        parts << (device.isEmpty() ? def.label
                                   : QStringLiteral("%1 on %2").arg(def.label, QFileInfo(device).fileName()));
    }
    return parts.isEmpty() ? tr("None found") : parts.join(QStringLiteral("\n"));
}

QStringList Toolchain::probeArgs(const VideoEncoderDef& def, const QString& device, int bitDepth)
{
    VideoEncodeParams params;
    params.constantQuality = true;
    params.quality = def.qDefault;
    params.option = def.optionDefault;
    params.bitDepth = bitDepth;

    QStringList args{"-hide_banner", "-loglevel", "error", "-nostdin"};
    args << Codecs::globalArgs(def, device);
    args << "-f" << "lavfi" << "-i" << "color=c=black:s=320x240:r=30:d=0.2";
    const QString tail = Codecs::filterTail(def, params);
    if (!tail.isEmpty())
        args << "-vf" << tail;
    // Built by the same code as real jobs, so a pass here means jobs will start.
    args << Codecs::encodeArgs(def, params, QStringLiteral("mkv"));
    args << "-f" << "null" << "-";
    return args;
}

void Toolchain::startHardwareProbe()
{
    // VAAPI needs a render node, and on multi-GPU machines only some nodes can encode.
    QStringList renderNodes;
#ifdef Q_OS_LINUX
    const QDir dri(QStringLiteral("/dev/dri"));
    for (const QString& name : dri.entryList({QStringLiteral("renderD*")}, QDir::System | QDir::Files, QDir::Name))
        renderNodes << dri.filePath(name);
#endif

    for (const VideoEncoderDef& def : Codecs::videoEncoders()) {
        if (!def.isHardware() || !m_compiledEncoders.contains(def.id))
            continue;
        if (def.kind == EncoderKind::Vaapi) {
            for (const QString& node : renderNodes)
                m_probeQueue.append({def.id, node, 8});
        } else {
            m_probeQueue.append({def.id, QString(), 8});
        }
    }
    // Defer so detect() returns (and the window can appear) before probing starts.
    const int generation = m_generation;
    QTimer::singleShot(0, this, [this, generation] {
        if (generation == m_generation)
            runNextProbe();
    });
}

void Toolchain::runNextProbe()
{
    // Skip remaining devices for encoders that already passed.
    while (!m_probeQueue.isEmpty() && m_probeQueue.first().bitDepth == 8
           && m_workingHardware.contains(m_probeQueue.first().encoder))
        m_probeQueue.removeFirst();

    if (m_probeQueue.isEmpty() && !m_hardwareDone) {
        // The encoder list is ready: publish it now, 10-bit results follow.
        m_hardwareDone = true;
        queueTenBitProbes();
        m_tenBitDone = m_probeQueue.isEmpty();
        const int generation = m_generation;
        emit changed();
        emit hardwareProbeDone();
        if (generation != m_generation || m_tenBitDone)
            return;   // a listener started a new detection, or nothing is left to test
    }
    if (m_probeQueue.isEmpty()) {
        m_tenBitDone = true;
        emit changed();
        return;
    }

    const Probe probe = m_probeQueue.first();
    const VideoEncoderDef* def = Codecs::videoEncoder(probe.encoder);
    m_probeProcess = new QProcess(this);
    connect(m_probeProcess, &QProcess::finished, this,
            [this](int exitCode, QProcess::ExitStatus status) {
                finishProbe(status == QProcess::NormalExit && exitCode == 0);
            });
    connect(m_probeProcess, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finishProbe(false);
    });
    // A driver that hangs must not block the rest of the list.
    QTimer::singleShot(10000, m_probeProcess, [process = m_probeProcess] {
        if (process->state() != QProcess::NotRunning)
            process->kill();
    });
    m_probeProcess->start(m_ffmpeg, probeArgs(*def, probe.device, probe.bitDepth), QIODevice::ReadOnly);
}

void Toolchain::queueTenBitProbes()
{
    for (const VideoEncoderDef& def : Codecs::videoEncoders()) {
        if (def.isHardware() && def.tenBit && m_workingHardware.contains(def.id))
            m_probeQueue.append({def.id, m_devices.device(def.id), 10});
    }
}

void Toolchain::finishProbe(bool success)
{
    if (!m_probeProcess || m_probeQueue.isEmpty())
        return;
    m_probeProcess->disconnect(this);
    m_probeProcess->deleteLater();
    m_probeProcess = nullptr;

    const Probe probe = m_probeQueue.takeFirst();
    if (probe.bitDepth == 10) {
        if (!success)
            m_devices.noTenBit.insert(probe.encoder);
    } else if (success) {
        m_workingHardware.insert(probe.encoder);
        m_devices.byEncoder.insert(probe.encoder, probe.device);
    }
    runNextProbe();
}
