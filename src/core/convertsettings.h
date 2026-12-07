#pragma once

#include <QJsonObject>
#include <QString>

// Everything the Convert page lets the user choose. Also the payload of a preset.
struct ConvertSettings {
    QString container = QStringLiteral("mp4");

    // Video
    QString videoEncoder = QStringLiteral("libx264");   // encoder id, or "copy"
    bool constantQuality = true;
    int videoQuality = 23;
    int videoBitrateKbps = 4000;                        // 0 = same as source
    QString videoOption = QStringLiteral("medium");     // speed preset / profile
    int maxHeight = 0;                                  // 0 = keep, else 2160, 1080, 720...
    QString frameRate;                                  // empty = keep, else "30" or "30000/1001"
    int bitDepth = 8;                                   // 8, 10, or 0 = same as source

    // Audio
    QString audioEncoder = QStringLiteral("aac");       // encoder id, "copy" or "none"
    int audioBitrateKbps = 160;                         // 0 = same as source (per track)
    int audioChannels = 0;                              // 0 = keep
    int audioSampleRate = 0;                            // 0 = keep
    bool allAudioTracks = false;

    // Subtitles and extras
    bool keepSubtitles = false;
    bool trimStartEnabled = false;
    double trimStart = 0;
    bool trimEndEnabled = false;
    double trimEnd = 0;
    bool stripMetadata = false;
    QString extraArgs;

    bool operator==(const ConvertSettings&) const = default;

    // Replaces encoder choices the container cannot hold with its defaults.
    void normalize();

    QJsonObject toJson() const;
    static ConvertSettings fromJson(const QJsonObject& object);
};
