#include "core/presets.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>

namespace {

Preset video(const QString& name, const QString& container, const QString& encoder, int quality,
             const QString& option, const QString& audioEncoder, int audioBitrate, int maxHeight = 0)
{
    Preset preset;
    preset.name = name;
    preset.builtIn = true;
    ConvertSettings& s = preset.settings;
    s.container = container;
    s.videoEncoder = encoder;
    s.videoQuality = quality;
    s.videoOption = option;
    s.audioEncoder = audioEncoder;
    s.audioBitrateKbps = audioBitrate;
    s.maxHeight = maxHeight;
    return preset;
}

Preset audio(const QString& name, const QString& container, const QString& encoder, int bitrate)
{
    Preset preset;
    preset.name = name;
    preset.builtIn = true;
    ConvertSettings& s = preset.settings;
    s.container = container;
    s.audioEncoder = encoder;
    s.audioBitrateKbps = bitrate;
    return preset;
}

Preset remux(const QString& name, const QString& container, bool everything)
{
    Preset preset;
    preset.name = name;
    preset.builtIn = true;
    ConvertSettings& s = preset.settings;
    s.container = container;
    s.videoEncoder = QStringLiteral("copy");
    s.audioEncoder = QStringLiteral("copy");
    s.allAudioTracks = everything;
    s.keepSubtitles = everything;
    return preset;
}

QList<Preset> builtInPresets()
{
    return {
        video("MP4 · H.264 · Balanced", "mp4", "libx264", 22, "medium", "aac", 160),
        video("MP4 · H.264 · High quality", "mp4", "libx264", 18, "slow", "aac", 192),
        video("MP4 · H.264 · 1080p", "mp4", "libx264", 22, "medium", "aac", 160, 1080),
        video("MP4 · H.264 · 720p (small)", "mp4", "libx264", 25, "medium", "aac", 128, 720),
        video("MP4 · H.265 · Smaller files", "mp4", "libx265", 26, "medium", "aac", 160),
        video("MKV · AV1 · Smallest files", "mkv", "libsvtav1", 32, "8", "libopus", 128),
        video("WebM · VP9", "webm", "libvpx-vp9", 32, "3", "libopus", 128),
        video("MOV · ProRes 422 (editing)", "mov", "prores_ks", 0, "2", "pcm_s16le", 0),
        remux("MP4 · Remux (no re-encoding)", "mp4", false),
        remux("MKV · Remux (no re-encoding)", "mkv", true),
        audio("Audio · MP3 192 kb/s", "mp3", "libmp3lame", 192),
        audio("Audio · AAC (M4A) 192 kb/s", "m4a", "aac", 192),
        audio("Audio · Opus 128 kb/s", "opus", "libopus", 128),
        audio("Audio · FLAC (lossless)", "flac", "flac", 0),
        audio("Audio · WAV (uncompressed)", "wav", "pcm_s16le", 0),
    };
}

} // namespace

PresetStore::PresetStore(const QString& filePath, QObject* parent)
    : QObject(parent)
    , m_filePath(filePath)
    , m_builtIn(builtInPresets())
{
    if (m_filePath.isEmpty()) {
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
        m_filePath = QDir(dir).filePath(QStringLiteral("presets.json"));
    }
    for (Preset& preset : m_builtIn)
        preset.settings.normalize();
    load();
}

QString PresetStore::defaultPresetName()
{
    return QStringLiteral("MP4 · H.264 · Balanced");
}

QList<Preset> PresetStore::presets() const
{
    return m_builtIn + m_user;
}

std::optional<Preset> PresetStore::find(const QString& name) const
{
    for (const Preset& preset : m_builtIn) {
        if (preset.name == name)
            return preset;
    }
    for (const Preset& preset : m_user) {
        if (preset.name == name)
            return preset;
    }
    return std::nullopt;
}

bool PresetStore::isBuiltIn(const QString& name) const
{
    return std::any_of(m_builtIn.begin(), m_builtIn.end(),
                       [&name](const Preset& preset) { return preset.name == name; });
}

bool PresetStore::save(const QString& name, const ConvertSettings& settings)
{
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || isBuiltIn(trimmed))
        return false;

    Preset preset;
    preset.name = trimmed;
    preset.settings = settings;
    preset.builtIn = false;

    auto it = std::find_if(m_user.begin(), m_user.end(),
                           [&trimmed](const Preset& p) { return p.name == trimmed; });
    if (it != m_user.end())
        *it = preset;
    else
        m_user.append(preset);
    std::sort(m_user.begin(), m_user.end(), [](const Preset& a, const Preset& b) {
        return a.name.localeAwareCompare(b.name) < 0;
    });
    store();
    emit changed();
    return true;
}

void PresetStore::remove(const QString& name)
{
    const auto before = m_user.size();
    m_user.removeIf([&name](const Preset& preset) { return preset.name == name; });
    if (m_user.size() != before) {
        store();
        emit changed();
    }
}

void PresetStore::load()
{
    m_user.clear();
    QFile file(m_filePath);
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonArray array = QJsonDocument::fromJson(file.readAll()).array();
    for (const QJsonValue& value : array) {
        const QJsonObject object = value.toObject();
        Preset preset;
        preset.name = object.value("name").toString().trimmed();
        if (preset.name.isEmpty() || isBuiltIn(preset.name))
            continue;
        preset.settings = ConvertSettings::fromJson(object.value("settings").toObject());
        m_user.append(preset);
    }
    std::sort(m_user.begin(), m_user.end(), [](const Preset& a, const Preset& b) {
        return a.name.localeAwareCompare(b.name) < 0;
    });
}

void PresetStore::store() const
{
    QJsonArray array;
    for (const Preset& preset : m_user) {
        QJsonObject object;
        object["name"] = preset.name;
        object["settings"] = preset.settings.toJson();
        array.append(object);
    }
    QDir().mkpath(QFileInfo(m_filePath).absolutePath());
    QSaveFile file(m_filePath);
    if (!file.open(QIODevice::WriteOnly))
        return;
    file.write(QJsonDocument(array).toJson());
    file.commit();
}
