#pragma once

#include <QList>
#include <QMetaType>
#include <QSize>
#include <QString>

// One stream of a media file, as reported by ffprobe.
struct StreamInfo {
    enum class Type { Video, Audio, Subtitle, Attachment, Other };

    Type type = Type::Other;
    int index = -1;       // index within the file
    int typeIndex = -1;   // index among streams of the same type (the N in "0:a:N")
    QString codec;
    QString profile;
    QString language;
    QString title;
    bool isDefault = false;
    bool attachedPicture = false;   // cover art rather than real video
    double duration = 0;
    qint64 bitRate = 0;             // bits per second; 0 when the file doesn't say

    // Video
    int width = 0;
    int height = 0;
    int rotation = 0;               // display rotation in degrees
    int sarNum = 1;                 // sample (pixel) aspect ratio; 1:1 when the file doesn't say
    int sarDen = 1;
    double frameRate = 0;
    QString frameRateRational;      // e.g. "30000/1001"
    QString pixelFormat;

    // Audio
    int sampleRate = 0;
    int channels = 0;
    QString channelLayout;
    QString sampleFormat;           // e.g. "s32", "fltp"
    int audioBits = 0;              // bits per sample when the codec states them; 0 for lossy audio

    // Size after display rotation has been applied (what filters see).
    QSize displaySize() const;
    bool squarePixels() const { return sarNum == sarDen; }
    // displaySize() with non-square pixels made square: the shape the picture
    // is meant to be seen at. One side is stretched, so no detail is lost.
    QSize squarePixelSize() const;
    bool isTenBit() const;
    // Short text such as "H.264 · 1280×720 · 30 fps" or "AAC · stereo · 48 kHz".
    QString summary() const;
    // Label for track pickers, e.g. "Track 2: AAC · stereo (fra)".
    QString trackLabel() const;
};

// Everything the app needs to know about an input file.
struct MediaInfo {
    QString path;
    bool valid = false;
    QString error;
    QString formatName;
    double duration = 0;   // seconds, 0 if unknown
    qint64 size = 0;
    qint64 bitRate = 0;
    QList<StreamInfo> streams;

    QList<StreamInfo> videoStreams() const;      // excludes cover art
    QList<StreamInfo> audioStreams() const;
    QList<StreamInfo> subtitleStreams() const;
    bool hasAttachments() const;
    const StreamInfo* primaryVideo() const;
    const StreamInfo* primaryAudio() const;
    bool hasVideo() const { return primaryVideo() != nullptr; }
    bool hasAudio() const { return primaryAudio() != nullptr; }

    QString fileName() const;
    QString videoSummary() const;
    QString audioSummary() const;
    QString summary() const;

    // Parses the output of: ffprobe -print_format json -show_format -show_streams
    static MediaInfo fromJson(const QByteArray& json, const QString& path);
    static MediaInfo failed(const QString& path, const QString& error);
    // A stand-in used to show an example command before any file is added.
    static MediaInfo placeholder();
};

Q_DECLARE_METATYPE(MediaInfo)
