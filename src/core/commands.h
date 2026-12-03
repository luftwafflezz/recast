#pragma once

#include "core/codecs.h"
#include "core/convertsettings.h"
#include "core/mediainfo.h"

#include <QSize>
#include <QString>
#include <QStringList>

// The result of building an ffmpeg invocation for one job.
struct CommandResult {
    QStringList args;      // ffmpeg arguments, without the program and without the output path
    double duration = 0;   // expected output duration in seconds (0 = unknown)
    QString error;         // set when the job cannot be done; args is then empty
    QStringList notes;     // remarks worth showing to the user

    bool ok() const { return error.isEmpty(); }
};

struct TrimOptions {
    double start = 0;
    double end = 0;
    bool reencode = false;   // false = stream copy (fast, cuts on keyframes)
    int quality = 1;         // 0 high, 1 balanced, 2 small file (re-encode only)
};

struct GifOptions {
    double start = 0;
    double end = 0;
    int width = 480;     // 0 = keep the source width
    int fps = 15;
    bool loop = true;
    QString dither = QStringLiteral("sierra2_4a");   // or "bayer", "none"
};

struct ExtractAudioOptions {
    QString format = QStringLiteral("copy");   // "copy" or a container id: mp3, m4a, opus, ogg, flac, wav
    int bitrateKbps = 192;
    int track = 0;                             // audio track index, 0-based
};

struct MergeOptions {
    bool reencode = false;   // false = concat without re-encoding (inputs must match)
    int quality = 1;
};

struct MergeCheck {
    bool compatible = true;   // safe to join without re-encoding
    QString reason;           // why not, when incompatible
};

struct SubtitleOptions {
    enum class Action { BurnIn, AddTrack, Extract };
    Action action = Action::BurnIn;
    bool fromFile = true;      // subtitles come from subtitleFile, else from a track in the video
    QString subtitleFile;
    QString charset;           // iconv name of subtitleFile's encoding, e.g. "CP1251"; empty = UTF-8
    int track = 0;             // subtitle track index in the video, 0-based
    int fontSize = 0;          // 0 = keep the default / the file's own style
    bool top = false;          // place burned-in text at the top
    QString language = QStringLiteral("eng");
    bool makeDefault = true;
    int quality = 1;
    bool scaleByReference = true;   // Toolchain::scaleTakesReference(): false before FFmpeg 7.1
};

// Pure functions that turn options into ffmpeg arguments. Nothing here touches
// the disk or starts a process, which keeps it straightforward to unit test.
namespace Commands {

CommandResult convert(const MediaInfo& input, const ConvertSettings& settings, const HwDevices& hw = {});

CommandResult trim(const MediaInfo& input, const TrimOptions& options);
QString trimExtension(const MediaInfo& input, const TrimOptions& options);

CommandResult gif(const MediaInfo& input, const GifOptions& options);
// Output size the GIF will have, for display.
QSize gifSize(const MediaInfo& input, const GifOptions& options);

CommandResult extractAudio(const MediaInfo& input, const ExtractAudioOptions& options);
QString extractAudioExtension(const MediaInfo& input, const ExtractAudioOptions& options);

MergeCheck mergeCheck(const QList<MediaInfo>& inputs);
// listFile is the concat list used when not re-encoding (see concatList()).
CommandResult merge(const QList<MediaInfo>& inputs, const MergeOptions& options,
                    const QString& outputExtension, const QString& listFile);
QString mergeExtension(const QList<MediaInfo>& inputs, const MergeOptions& options);
QString concatList(const QStringList& paths);

CommandResult subtitles(const MediaInfo& video, const SubtitleOptions& options);
QString subtitleExtension(const MediaInfo& video, const SubtitleOptions& options);
// The "subtitles=..." filter for burning in text subtitles; also used for previews.
QString subtitleFilter(const MediaInfo& video, const SubtitleOptions& options);

// Arguments that write a single PNG frame to stdout. A `pictureSubtitleTrack`
// of 0 or more draws that picture (Blu-ray, DVD) subtitle track over the frame
// the way the burn-in job does; `preFilter` and `copyTimestamps` are then unused.
QStringList frameGrab(const QString& path, double time, int maxWidth, int videoIndex = 0,
                      const QString& preFilter = QString(), bool copyTimestamps = false,
                      int pictureSubtitleTrack = -1, bool scaleByReference = true);

// Fits a frame inside the box for a "1080p"-style limit; never upscales.
QSize scaledSize(const QSize& source, int maxHeight);

// Escapes a value for use inside a filter option within a filtergraph string.
QString escapeFilterValue(const QString& value);
QString shellQuote(const QString& argument);
// A copy-pasteable command line.
QString displayCommand(const QString& program, const QStringList& args, const QString& output);

} // namespace Commands
