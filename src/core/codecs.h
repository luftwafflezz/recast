#pragma once

#include <QHash>
#include <QList>
#include <QPair>
#include <QSet>
#include <QString>
#include <QStringList>

// Static knowledge about the encoders and containers the app offers.
// To add an encoder, add a row to the tables in codecs.cpp and, if it needs
// unusual arguments, a branch in Codecs::encodeArgs().

enum class EncoderKind { Software, Vaapi, Vulkan, Nvenc, Qsv, Amf };

struct VideoEncoderDef {
    QString id;        // ffmpeg encoder name, e.g. "libx264"
    QString label;     // shown to the user
    QString codec;     // codec family as ffprobe names it, e.g. "h264"
    EncoderKind kind = EncoderKind::Software;

    // Constant-quality scale; lower values mean better quality.
    int qMin = 0;
    int qMax = 0;      // qMax == qMin means the encoder has no quality scale
    int qDefault = 0;
    QString qualityName;   // "CRF", "QP", "CQ"

    // One extra choice: usually encoder speed, for ProRes the profile.
    QString optionTitle;
    QList<QPair<QString, QString>> options;   // value, label
    QString optionDefault;

    bool tenBit = false;
    bool hasBitrateMode = true;

    bool isHardware() const { return kind != EncoderKind::Software; }
    bool hasQuality() const { return qMax > qMin; }
    bool hasOption(const QString& value) const;
};

struct VideoEncodeParams {
    bool constantQuality = true;
    int quality = 23;
    int bitrateKbps = 4000;
    QString option;
    int bitDepth = 8;   // 8, 10, or 0 to leave the pixel format alone
};

struct AudioEncoderDef {
    QString id;
    QString label;
    QString codec;
    bool lossless = false;
    QList<int> bitrates;   // kb/s choices
    int defaultBitrate = 0;

    // Vorbis runs in quality mode, so its bitrate choices are only a guide.
    bool approximateBitrate() const { return id == QLatin1String("libvorbis"); }
};

struct ContainerDef {
    QString id;        // also the file extension
    QString label;
    bool audioOnly = false;
    QStringList videoCodecs;   // codec families it can hold; "*" means any
    QStringList audioCodecs;
    QString defaultVideoEncoder;
    QString defaultAudioEncoder;
};

// Which device each working hardware encoder should use, and which of them
// failed a 10-bit test encode (filled in by Toolchain). Empty means nothing is
// known, so no encoder is ruled out.
struct HwDevices {
    QHash<QString, QString> byEncoder;
    QSet<QString> noTenBit;
    QString device(const QString& encoder) const { return byEncoder.value(encoder); }
    bool canDoTenBit(const QString& encoder) const { return !noTenBit.contains(encoder); }
};

namespace Codecs {

const QList<VideoEncoderDef>& videoEncoders();
const QList<AudioEncoderDef>& audioEncoders();
const QList<ContainerDef>& containers();

const VideoEncoderDef* videoEncoder(const QString& id);
const AudioEncoderDef* audioEncoder(const QString& id);
const ContainerDef* container(const QString& id);
// Maps a file extension (without dot) to a known container, or nullptr.
const ContainerDef* containerForExtension(const QString& extension);

bool containerAcceptsVideo(const ContainerDef& container, const QString& codec);
bool containerAcceptsAudio(const ContainerDef& container, const QString& codec);

// Arguments that must come before "-i" (hardware device setup).
QStringList globalArgs(const VideoEncoderDef& def, const QString& hwDevice);
// Filters that must end the video filter chain (hardware upload), or empty.
QString filterTail(const VideoEncoderDef& def, const VideoEncodeParams& params);
// "-c:v ..." plus rate control, speed and pixel format arguments.
QStringList encodeArgs(const VideoEncoderDef& def, const VideoEncodeParams& params,
                       const QString& containerId);
// Quality value for a coarse level: 0 = high, 1 = balanced, 2 = small file.
int qualityForLevel(const VideoEncoderDef& def, int level);

QString friendlyName(const QString& codec);
bool isTextSubtitle(const QString& codec);
bool isBitmapSubtitle(const QString& codec);
// File extension that can hold this audio codec without re-encoding.
QString audioExtensionForCodec(const QString& codec);
// Lossless audio Matroska can't hold as it is (Blu-ray/DVD LPCM, APE, TAK); FLAC keeps it intact.
bool needsLosslessForMatroska(const QString& codec);

} // namespace Codecs
