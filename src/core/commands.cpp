#include "core/commands.h"

#include "core/timefmt.h"

#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>

namespace {

CommandResult fail(const QString& message)
{
    CommandResult result;
    result.error = message;
    return result;
}

int evenFloor(int value)
{
    return qMax(2, value & ~1);
}

int evenRound(double value)
{
    return qMax(2, int(std::lround(value / 2.0)) * 2);
}

QString suffixOf(const MediaInfo& info)
{
    return QFileInfo(info.path).suffix().toLower();
}

// MP4-family files play sooner over a network with the index at the front.
bool usesFastStart(const QString& extension)
{
    return extension == QLatin1String("mp4") || extension == QLatin1String("mov")
        || extension == QLatin1String("m4a");
}

// Codec to use when carrying a subtitle stream into a container.
// Returns an empty string when the container cannot hold it at all.
QString subtitleCodecFor(const QString& containerId, const QString& sourceCodec)
{
    const bool text = Codecs::isTextSubtitle(sourceCodec);
    const bool bitmap = Codecs::isBitmapSubtitle(sourceCodec);
    if (containerId == QLatin1String("mkv")) {
        if (sourceCodec == QLatin1String("mov_text"))
            return QStringLiteral("srt");   // Matroska has no MP4 timed text
        return (text || bitmap) ? QStringLiteral("copy") : QString();
    }
    if (!text)
        return QString();
    if (containerId == QLatin1String("mp4") || containerId == QLatin1String("mov"))
        return sourceCodec == QLatin1String("mov_text") ? QStringLiteral("copy") : QStringLiteral("mov_text");
    if (containerId == QLatin1String("webm"))
        return sourceCodec == QLatin1String("webvtt") ? QStringLiteral("copy") : QStringLiteral("webvtt");
    return QString();
}

// Apple players only recognise HEVC in MP4/MOV with the hvc1 tag, and a stream
// copy keeps whatever tag the source had (none, from Matroska). Tags are given
// per stream because the same map can also carry a cover picture.
bool wantsHvc1(const QString& extension)
{
    return extension == QLatin1String("mp4") || extension == QLatin1String("mov")
        || extension == QLatin1String("m4v");
}

QStringList hevcCopyTags(const MediaInfo& input, const QString& extension)
{
    QStringList args;
    if (!wantsHvc1(extension))
        return args;
    for (const StreamInfo& stream : input.streams) {
        if (stream.type == StreamInfo::Type::Video && stream.codec == QLatin1String("hevc"))
            args << QStringLiteral("-tag:v:%1").arg(stream.typeIndex) << QStringLiteral("hvc1");
    }
    return args;
}

// Blu-ray (.sup) and DVD (.idx) subtitle files hold pictures. The subtitles
// filter can't draw them, they can't be converted to a text track, and copying
// one in as a second input moves its cues (FFmpeg starts it at zero).
bool isPictureSubtitleFile(const QString& path)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    return suffix == QLatin1String("sup") || suffix == QLatin1String("idx");
}

// Draws picture subtitles (Blu-ray, DVD) over the video; the burn-in job and its
// preview share it. Verified with FFmpeg 9: their canvas need not match the
// video (a 1920x1080 Blu-ray track over a smaller encode); unscaled they land
// off-screen, so they are scaled to the video's own frame size, with the video
// as the reference. Ends with an unlabelled overlay, for the caller to finish.
// Before FFmpeg 7.1 scale takes no reference input, and scale2ref (deprecated
// since) does the same: it passes the video through as its second output, and
// its iw and ih are the video's size, not the subtitles'.
QString pictureSubtitleOverlay(const QString& videoInput, const QString& subtitleInput, bool scaleByReference)
{
    if (!scaleByReference)
        return QLatin1Char('[') + subtitleInput + QStringLiteral("][") + videoInput
            + QStringLiteral("]scale2ref=w=iw:h=ih[subs][main];[main][subs]overlay");
    return QLatin1Char('[') + videoInput + QStringLiteral("]split[main][ref];[") + subtitleInput
        + QStringLiteral("][ref]scale=rw:rh[subs];[main][subs]overlay");
}

// A FLAC file states its own length in a header, and stream copying carries
// the source's header over unchanged (verified with FFmpeg 9): a shortened or
// joined copy would claim the wrong duration. Re-encoding FLAC loses nothing,
// so wherever a .flac file would be copied with a different length, the audio
// is encoded again instead.
const char kFlacNote[] = "FLAC audio is encoded again (without any loss) so that the file reports its new length.";

// "-ss" / "-t" placed before "-i": fast, and frame-accurate when re-encoding.
QStringList seekArgs(double start, double length)
{
    QStringList args;
    if (start > 0)
        args << "-ss" << TimeFmt::ffmpegSeconds(start);
    if (length > 0)
        args << "-t" << TimeFmt::ffmpegSeconds(length);
    return args;
}

// The layout to convert a track to when the encoder can't store its own, or
// empty when it can. libopus takes only the layouts below, and a plain "-ac N"
// is not enough: it picks FFmpeg's default for N, which for 3 and 4 channels
// are 2.1 and 4.0, both refused. Layouts with a low-frequency channel go to one
// that has it too, because the conversion would otherwise drop it.
QString fittedChannelLayout(const AudioEncoderDef& def, const StreamInfo& stream)
{
    if (def.id == QLatin1String("aac") || def.id == QLatin1String("flac"))
        return stream.channels > 8 ? QStringLiteral("7.1") : QString();
    if (def.id != QLatin1String("libopus") || stream.channels <= 2)
        return QString();
    static const QStringList direct = {"3.0", "quad", "5.0", "5.1", "6.1", "7.1"};
    if (direct.contains(stream.channelLayout))
        return QString();
    const bool hasLfe = stream.channelLayout.contains(QLatin1String(".1"))
        || stream.channelLayout.contains(QLatin1String("LFE"));
    if (hasLfe && stream.channels < 6)
        return QStringLiteral("5.1");
    switch (stream.channels) {
    case 3: return QStringLiteral("3.0");
    case 4: return QStringLiteral("quad");
    case 5: return QStringLiteral("5.0");
    case 6: return QStringLiteral("5.1");
    case 7: return QStringLiteral("6.1");
    default: return QStringLiteral("7.1");
    }
}

// Per-track conversions for the tracks the encoder can't store as they are.
QStringList channelLayoutArgs(const AudioEncoderDef& def, const QList<StreamInfo>& mapped, QStringList& notes)
{
    QStringList args;
    for (int i = 0; i < mapped.size(); ++i) {
        const QString target = fittedChannelLayout(def, mapped.at(i));
        if (target.isEmpty())
            continue;
        args << QStringLiteral("-filter:a:%1").arg(i) << QStringLiteral("aformat=channel_layouts=") + target;
        const QString source = mapped.at(i).channelLayout.isEmpty()
            ? QStringLiteral("%1-channel").arg(mapped.at(i).channels) : mapped.at(i).channelLayout;
        notes << QStringLiteral("%1 can't store %2 audio, so it is converted to %3").arg(def.label, source, target);
    }
    return args;
}

bool isMatroska(const QString& extension)
{
    return extension == QLatin1String("mkv") || extension == QLatin1String("mka");
}

// Output names FFmpeg can pick a muxer from. Sources also come in names it can
// read but not write (.mod, .tod, .vro, .divx, .qt, .rmvb, .ape...).
bool writableByName(const QString& extension)
{
    static const QStringList names = {
        "mp4", "m4v", "mov", "mkv", "mka", "webm", "avi", "wmv", "asf", "wma", "flv", "f4v", "mpg", "mpeg",
        "m2v", "vob", "ts", "m2ts", "mts", "m2t", "3gp", "3g2", "ogv", "ogg", "oga", "opus", "spx", "mxf",
        "gif", "m4a", "m4b", "aac", "flac", "wav", "aiff", "aif", "wv", "mp2", "mp3", "ac3", "eac3", "dts",
        "thd", "mlp", "amr", "caf", "au", "nut", "rm", "ra", "tta", "dv",
    };
    return names.contains(extension);
}

// FFmpeg writes .m4v, .m4a and .m4b with its ipod muxer, which takes only
// these codecs (cover pictures aside).
bool ipodMuxerTakes(const MediaInfo& input)
{
    static const QStringList codecs = {"h264", "mpeg4", "aac", "alac", "ac3", "eac3"};
    for (const StreamInfo& stream : input.streams) {
        const bool kept = (stream.type == StreamInfo::Type::Video && !stream.attachedPicture)
            || stream.type == StreamInfo::Type::Audio;
        if (kept && !codecs.contains(stream.codec))
            return false;
    }
    return true;
}

// Fast Trim and fast Merge keep the source's file type when FFmpeg can write it.
QString copyExtension(const MediaInfo& input)
{
    const QString extension = suffixOf(input);
    static const QStringList ipodNames = {"m4v", "m4a", "m4b"};
    if (ipodNames.contains(extension) && !ipodMuxerTakes(input))
        return QStringLiteral("mp4");
    if (writableByName(extension))
        return extension;
    return input.hasVideo() ? QStringLiteral("mkv") : QStringLiteral("mka");
}

// Why a fast copy is saved under another file type than its source's.
QString copyExtensionNote(const MediaInfo& input, const QString& extension)
{
    const QString source = suffixOf(input);
    if (writableByName(source)) {
        return QStringLiteral("A .%1 file can't hold these tracks as they are, so the result is saved as .%2.")
            .arg(source, extension);
    }
    return QStringLiteral("FFmpeg can't write .%1 files, so the result is saved as .%2.").arg(source, extension);
}

// The first stream Matroska can't hold even by stream copy, as a readable name.
QString matroskaCopyProblem(const MediaInfo& input)
{
    const ContainerDef* mkv = Codecs::container(QStringLiteral("mkv"));
    for (const StreamInfo& stream : input.streams) {
        const bool held = stream.type == StreamInfo::Type::Video ? Codecs::containerAcceptsVideo(*mkv, stream.codec)
            : stream.type == StreamInfo::Type::Audio ? Codecs::containerAcceptsAudio(*mkv, stream.codec) : true;
        if (!held)
            return Codecs::friendlyName(stream.codec);
    }
    return QString();
}

// MPEG program streams, AVI and raw video can leave packets without a
// presentation time (B-frames), which Matroska refuses when they are copied.
QStringList matroskaCopyInputArgs(const MediaInfo& input, const QString& extension)
{
    if (!isMatroska(extension) || !input.hasVideo())
        return {};
    static const QStringList formats = {"mpeg", "mpegvideo", "avi", "h264", "hevc"};
    for (const QString& name : input.formatName.split(QLatin1Char(','))) {
        if (formats.contains(name))
            return {"-fflags", "+genpts"};
    }
    return {};
}

// Per-track overrides for a stream copy into Matroska, for tracks it can't hold.
QStringList matroskaAudioFixes(const QList<StreamInfo>& mapped, QStringList& notes)
{
    QStringList args;
    for (int i = 0; i < mapped.size(); ++i) {
        if (Codecs::needsLosslessForMatroska(mapped.at(i).codec))
            args << QStringLiteral("-c:a:%1").arg(i) << QStringLiteral("flac");
    }
    if (!args.isEmpty())
        notes << QStringLiteral("This audio can't be copied into Matroska, so it is stored as FLAC, which loses nothing.");
    return args;
}

bool isFloatAudio(const StreamInfo& stream)
{
    // Lossy decoders also output floats, so the format alone proves nothing.
    return stream.codec.startsWith(QLatin1String("pcm_f"))
        || (stream.codec == QLatin1String("wavpack") && stream.sampleFormat.startsWith(QLatin1String("flt")));
}

// The WAV encoder that keeps every source's bit depth. Lossy sources report no
// depth and take 16-bit, which is what their decoders are normally played at.
QString wavEncoderFor(const QList<StreamInfo>& sources)
{
    int bits = 0;
    for (const StreamInfo& stream : sources) {
        if (isFloatAudio(stream))
            return QStringLiteral("pcm_f32le");
        bits = qMax(bits, stream.audioBits);
    }
    if (bits > 24)
        return QStringLiteral("pcm_s32le");
    return bits > 16 ? QStringLiteral("pcm_s24le") : QStringLiteral("pcm_s16le");
}

// A remark when the chosen lossless encoder holds fewer bits than the source.
QString bitDepthNote(const AudioEncoderDef& def, const QList<StreamInfo>& sources)
{
    bool anyFloat = false;
    int bits = 0;
    for (const StreamInfo& stream : sources) {
        anyFloat = anyFloat || isFloatAudio(stream);
        bits = qMax(bits, stream.audioBits);
    }
    if ((def.id == QLatin1String("flac") || def.id == QLatin1String("alac")) && (anyFloat || bits > 24))
        return QStringLiteral("%1 holds at most 24-bit whole numbers, so the audio is stored as 24-bit").arg(def.label);
    if (def.id == QLatin1String("pcm_s16le") && (anyFloat || bits > 16))
        return QStringLiteral("The source has more than 16 bits per sample; this output keeps 16");
    if (def.id == QLatin1String("pcm_s24le") && (anyFloat || bits > 24))
        return QStringLiteral("The source has more than 24 bits per sample; this output keeps 24");
    return QString();
}

// Nominal Vorbis quality for a bitrate choice. libvorbis has no bitrate setup
// for many rate and channel combinations (96 kHz at any bitrate, mono at 256
// kb/s, 7.1 at 160), while quality mode works for all of them.
int vorbisQuality(int kbps)
{
    if (kbps <= 96)
        return 2;
    if (kbps <= 128)
        return 4;
    if (kbps <= 160)
        return 5;
    if (kbps <= 192)
        return 6;
    return kbps <= 256 ? 8 : 9;
}

QStringList audioEncodeArgs(const AudioEncoderDef& def, int bitrateKbps)
{
    QStringList args{"-c:a", def.id};
    const int kbps = bitrateKbps > 0 ? bitrateKbps : def.defaultBitrate;
    if (def.id == QLatin1String("libvorbis"))
        args << "-q:a" << QString::number(vorbisQuality(kbps));
    else if (!def.lossless)
        args << "-b:a" << QStringLiteral("%1k").arg(kbps);
    return args;
}

int kbpsOf(qint64 bitsPerSecond)
{
    return bitsPerSecond > 0 ? int((bitsPerSecond + 500) / 1000) : 0;
}

// The video's bitrate in kb/s, for "same as source". Matroska files made by
// FFmpeg don't store one per stream: it is then the whole file's rate less the
// audio tracks that state theirs, and `estimated` is set. 0 if nothing is known.
int sourceVideoKbps(const MediaInfo& input, const StreamInfo& video, bool* estimated)
{
    *estimated = false;
    if (video.bitRate > 0)
        return kbpsOf(video.bitRate);
    qint64 total = input.bitRate;
    if (total <= 0 && input.size > 0 && input.duration > 0)
        total = qint64(double(input.size) * 8 / input.duration);
    for (const StreamInfo& stream : input.streams) {
        if (stream.type == StreamInfo::Type::Audio)
            total -= stream.bitRate;
    }
    if (total <= 0)
        return 0;
    *estimated = true;
    return kbpsOf(total);
}

// Encodes each track at its own bitrate ("same as source"), kept within the
// bitrates the encoder offers: a lossless source is far above any of them.
QStringList sameAudioBitrateArgs(const AudioEncoderDef& def, const QList<StreamInfo>& tracks, QStringList& notes)
{
    QStringList args{"-c:a", def.id};
    if (def.bitrates.isEmpty())
        return args;
    const int lowest = *std::min_element(def.bitrates.begin(), def.bitrates.end());
    const int highest = *std::max_element(def.bitrates.begin(), def.bitrates.end());
    for (int i = 0; i < tracks.size(); ++i) {
        const QString which = tracks.size() > 1 ? QStringLiteral("Audio track %1").arg(i + 1)
                                                : QStringLiteral("The audio");
        const int source = kbpsOf(tracks.at(i).bitRate);
        int kbps = qBound(lowest, source, highest);
        if (source <= 0) {
            kbps = def.defaultBitrate;
            notes << QStringLiteral("%1 doesn't state its bitrate, so it is encoded at %2 kb/s").arg(which).arg(kbps);
        } else if (kbps != source) {
            notes << QStringLiteral("%1 is %2 kb/s, outside what %3 offers, so it is encoded at %4 kb/s")
                         .arg(which).arg(source).arg(def.label).arg(kbps);
        }
        const QString stream = QStringLiteral(":%1").arg(i);
        if (def.id == QLatin1String("libvorbis"))
            args << QStringLiteral("-q:a") + stream << QString::number(vorbisQuality(kbps));
        else
            args << QStringLiteral("-b:a") + stream << QStringLiteral("%1k").arg(kbps);
    }
    return args;
}

// Where the file's main stream of this type sits (cover art doesn't count), or -1.
int mainStreamPosition(const MediaInfo& info, StreamInfo::Type type)
{
    for (int i = 0; i < info.streams.size(); ++i) {
        if (info.streams.at(i).type == type && !info.streams.at(i).attachedPicture)
            return i;
    }
    return -1;
}

// The concat demuxer joins streams by position, so each stream the output
// keeps (video and audio) must be the same kind of stream at the same place in
// every file. Extra streams after the shared ones are simply ignored, but the
// main picture and sound must line up or part of the output loses them.
bool sameTracksByPosition(const MediaInfo& first, const MediaInfo& other)
{
    for (const StreamInfo::Type type : {StreamInfo::Type::Video, StreamInfo::Type::Audio}) {
        if (mainStreamPosition(first, type) != mainStreamPosition(other, type))
            return false;
    }
    const int shared = qMin(first.streams.size(), other.streams.size());
    for (int i = 0; i < shared; ++i) {
        const StreamInfo& a = first.streams.at(i);
        const StreamInfo& b = other.streams.at(i);
        if (a.type != StreamInfo::Type::Video && a.type != StreamInfo::Type::Audio)
            continue;
        if (a.type != b.type || a.attachedPicture != b.attachedPicture)
            return false;
        // The muxer keeps the first cover and ignores the others, whatever their format.
        if (a.attachedPicture)
            continue;
        if (a.codec != b.codec)
            return false;
        if (a.type == StreamInfo::Type::Audio && (a.sampleRate != b.sampleRate || a.channels != b.channels))
            return false;
        if (a.type == StreamInfo::Type::Video && !a.attachedPicture
            && (a.width != b.width || a.height != b.height || a.pixelFormat != b.pixelFormat))
            return false;
    }
    return true;
}

// Filters that make non-square pixels square by stretching one side, so no
// detail is lost; empty for square pixels. Ends with a comma.
QString squarePixelFilters(const StreamInfo& video)
{
    if (video.squarePixels())
        return QString();
    return QStringLiteral("scale='if(gte(sar,1),round(iw*sar/2)*2,iw)':"
                          "'if(gte(sar,1),ih,round(ih/sar/2)*2)',setsar=1,");
}

int normalizedRotation(int degrees)
{
    return ((degrees % 360) + 360) % 360;
}

// Ratios from different muxers can differ by a rounding error.
bool sameSampleAspect(const StreamInfo& a, const StreamInfo& b)
{
    const double ratioA = double(a.sarNum) / a.sarDen;
    const double ratioB = double(b.sarNum) / b.sarDen;
    return std::abs(ratioA - ratioB) <= 0.005 * ratioA;
}

VideoEncodeParams levelParams(const VideoEncoderDef& def, int level)
{
    VideoEncodeParams params;
    params.constantQuality = true;
    params.quality = Codecs::qualityForLevel(def, level);
    params.option = def.optionDefault;
    params.bitDepth = 8;
    return params;
}

} // namespace

namespace Commands {

QSize scaledSize(const QSize& source, int maxHeight)
{
    if (maxHeight <= 0 || source.width() <= 0 || source.height() <= 0)
        return source;
    // "1080p" means a 1920x1080 box, turned on its side for portrait video.
    const bool portrait = source.height() > source.width();
    const int boxLong = evenRound(maxHeight * 16.0 / 9.0);
    const int boxWidth = portrait ? maxHeight : boxLong;
    const int boxHeight = portrait ? boxLong : maxHeight;
    const double factor = qMin(double(boxWidth) / source.width(), double(boxHeight) / source.height());
    if (factor >= 1.0)
        return source;
    return QSize(evenRound(source.width() * factor), evenRound(source.height() * factor));
}

CommandResult convert(const MediaInfo& input, const ConvertSettings& settings, const HwDevices& hw)
{
    if (!input.valid)
        return fail(input.error.isEmpty() ? QStringLiteral("The file could not be read") : input.error);
    const ContainerDef* container = Codecs::container(settings.container);
    if (!container)
        return fail(QStringLiteral("Unknown output format"));

    const StreamInfo* video = input.primaryVideo();
    const QList<StreamInfo> audio = input.audioStreams();
    const bool wantVideo = !container->audioOnly && video;
    const bool wantAudio = !audio.isEmpty() && settings.audioEncoder != QLatin1String("none");
    if (!wantVideo && !wantAudio) {
        if (!audio.isEmpty())
            return fail(QStringLiteral("Audio is turned off and there is no video to convert"));
        return fail(container->audioOnly || !video ? QStringLiteral("This file has no audio track")
                                                   : QStringLiteral("This file has nothing to convert"));
    }

    // Trim window.
    const double start = settings.trimStartEnabled ? qMax(0.0, settings.trimStart) : 0.0;
    if (settings.trimStartEnabled && input.duration > 0 && start >= input.duration)
        return fail(QStringLiteral("The start time is past the end of the file"));
    double end = input.duration;
    bool limitEnd = false;
    if (settings.trimEndEnabled) {
        if (input.duration <= 0 || settings.trimEnd < input.duration - 0.01) {
            end = settings.trimEnd;
            limitEnd = true;
        }
        if (end - start < 0.05)
            return fail(QStringLiteral("The end time must be after the start time"));
    }

    CommandResult result;
    QStringList global;
    QStringList maps;
    QStringList videoArgs;
    QStringList audioArgs;
    QStringList subtitleArgs;

    if (wantVideo) {
        maps << "-map" << QStringLiteral("0:v:%1").arg(video->typeIndex);
        if (settings.videoEncoder == QLatin1String("copy")) {
            if (!Codecs::containerAcceptsVideo(*container, video->codec)) {
                return fail(QStringLiteral("%1 can't hold %2 video without re-encoding")
                                .arg(container->label, Codecs::friendlyName(video->codec)));
            }
            videoArgs << "-c:v" << "copy";
            if (video->codec == QLatin1String("hevc") && wantsHvc1(container->id))
                videoArgs << "-tag:v" << "hvc1";
        } else {
            const VideoEncoderDef* def = Codecs::videoEncoder(settings.videoEncoder);
            if (!def)
                return fail(QStringLiteral("Unknown video encoder \"%1\"").arg(settings.videoEncoder));
            if (!Codecs::containerAcceptsVideo(*container, def->codec)) {
                return fail(QStringLiteral("%1 can't hold %2 video")
                                .arg(container->label, Codecs::friendlyName(def->codec)));
            }

            VideoEncodeParams params;
            params.constantQuality = settings.constantQuality;
            params.quality = settings.videoQuality;
            params.bitrateKbps = settings.videoBitrateKbps;
            if (!settings.constantQuality && def->hasBitrateMode && settings.videoBitrateKbps <= 0) {
                bool estimated = false;
                params.bitrateKbps = sourceVideoKbps(input, *video, &estimated);
                if (params.bitrateKbps <= 0)
                    return fail(QStringLiteral("This file doesn't state its bitrate, so \"same as source\" can't be "
                                               "used. Choose a bitrate instead"));
                if (estimated)
                    result.notes << QStringLiteral("The video's bitrate isn't stored on its own, so %1 kb/s is "
                                                   "estimated from the whole file's")
                                        .arg(params.bitrateKbps);
            }
            params.option = settings.videoOption;
            params.bitDepth = settings.bitDepth;
            // Hardware uploads need an explicit format, so resolve "same as source".
            if (params.bitDepth == 0 && def->isHardware())
                params.bitDepth = video->isTenBit() ? 10 : 8;
            if (params.bitDepth == 10 && def->isHardware() && def->tenBit && !hw.canDoTenBit(def->id)) {
                params.bitDepth = 8;
                result.notes << QStringLiteral("%1 can't encode 10-bit on this computer, so the output will be 8-bit")
                                    .arg(def->label);
            }

            QStringList filters;
            if (!settings.frameRate.isEmpty())
                filters << QStringLiteral("fps=") + settings.frameRate;
            const QSize source = video->displaySize();
            const QSize target = scaledSize(source, settings.maxHeight);
            if (target != source) {
                filters << QStringLiteral("scale=%1:%2").arg(target.width()).arg(target.height());
            } else if (source.width() > 0 && (source.width() % 2 != 0 || source.height() % 2 != 0)) {
                // Most encoders need even dimensions (odd sizes are common in screen captures).
                filters << QStringLiteral("scale=%1:%2").arg(evenFloor(source.width())).arg(evenFloor(source.height()));
            }
            const QString tail = Codecs::filterTail(*def, params);
            if (!tail.isEmpty())
                filters << tail;

            global << Codecs::globalArgs(*def, hw.device(def->id));
            if (!filters.isEmpty())
                videoArgs << "-vf" << filters.join(QLatin1Char(','));
            videoArgs << Codecs::encodeArgs(*def, params, container->id);
        }
    }

    if (wantAudio) {
        const bool all = settings.allAudioTracks && !container->audioOnly && audio.size() > 1;
        const QList<StreamInfo> mapped = all ? audio : QList<StreamInfo>{audio.first()};
        maps << "-map" << (all ? "0:a" : "0:a:0");

        if (settings.audioEncoder == QLatin1String("copy")) {
            for (const StreamInfo& stream : mapped) {
                if (!Codecs::containerAcceptsAudio(*container, stream.codec)) {
                    return fail(QStringLiteral("%1 can't hold %2 audio without re-encoding")
                                    .arg(container->label, Codecs::friendlyName(stream.codec)));
                }
            }
            if (container->id == QLatin1String("flac") && (start > 0 || limitEnd)) {
                audioArgs << "-c:a" << "flac";
                result.notes << QLatin1String(kFlacNote);
            } else {
                audioArgs << "-c:a" << "copy";
                if (container->id == QLatin1String("mkv"))
                    audioArgs << matroskaAudioFixes(mapped, result.notes);
            }
        } else {
            const AudioEncoderDef* def = Codecs::audioEncoder(settings.audioEncoder);
            if (!def)
                return fail(QStringLiteral("Unknown audio encoder \"%1\"").arg(settings.audioEncoder));
            if (!Codecs::containerAcceptsAudio(*container, def->codec)) {
                return fail(QStringLiteral("%1 can't hold %2 audio")
                                .arg(container->label, Codecs::friendlyName(def->codec)));
            }
            if (settings.audioBitrateKbps <= 0 && !def->lossless)
                audioArgs << sameAudioBitrateArgs(*def, mapped, result.notes);
            else
                audioArgs << audioEncodeArgs(*def, settings.audioBitrateKbps);
            if (settings.audioChannels > 0)
                audioArgs << "-ac" << QString::number(settings.audioChannels);
            else
                audioArgs << channelLayoutArgs(*def, mapped, result.notes);
            const QString depthNote = bitDepthNote(*def, mapped);
            if (!depthNote.isEmpty())
                result.notes << depthNote;
            if (settings.audioSampleRate > 0) {
                if (def->id == QLatin1String("libopus") && settings.audioSampleRate != 48000)
                    result.notes << QStringLiteral("Opus always uses 48 kHz, so the sample rate setting is ignored");
                else
                    audioArgs << "-ar" << QString::number(settings.audioSampleRate);
            }
        }
    }

    // Verified with FFmpeg 9: a subtitle line that is on screen at the cut is
    // kept whole, which moves the start of the picture later and stretches the
    // file's length past the cut. Rather than produce that, leave subtitle
    // tracks out whenever the file is being trimmed.
    const bool trimming = start > 0 || limitEnd;
    const QList<StreamInfo> subtitleTracks = input.subtitleStreams();
    if (settings.keepSubtitles && wantVideo && trimming && !subtitleTracks.isEmpty()) {
        result.notes << QStringLiteral("Subtitle tracks are left out when a start or end time is set, because cut "
                                       "subtitles would shift the timing. The Subtitles tool can add them afterwards.");
    } else if (settings.keepSubtitles && wantVideo) {
        int outIndex = 0;
        for (const StreamInfo& stream : subtitleTracks) {
            const QString codec = subtitleCodecFor(container->id, stream.codec);
            if (codec.isEmpty()) {
                result.notes << QStringLiteral("Subtitle track %1 (%2) can't be stored in %3 and is left out")
                                    .arg(QString::number(stream.typeIndex + 1),
                                         Codecs::friendlyName(stream.codec), container->label);
                continue;
            }
            maps << "-map" << QStringLiteral("0:s:%1").arg(stream.typeIndex);
            subtitleArgs << QStringLiteral("-c:s:%1").arg(outIndex++) << codec;
        }
        // Fonts attached for styled subtitles travel with them.
        if (outIndex > 0 && container->id == QLatin1String("mkv") && input.hasAttachments())
            maps << "-map" << "0:t";
    }

    QStringList tail;
    if (usesFastStart(container->id))
        tail << "-movflags" << "+faststart";
    if (settings.stripMetadata)
        tail << "-map_metadata" << "-1";
    tail << QProcess::splitCommand(settings.extraArgs);

    result.args = global;
    if (wantVideo && settings.videoEncoder == QLatin1String("copy"))
        result.args << matroskaCopyInputArgs(input, container->id);
    result.args << seekArgs(start, limitEnd ? end - start : -1);
    result.args << "-i" << input.path;
    result.args << maps << videoArgs << audioArgs << subtitleArgs << tail;
    result.duration = end > start ? end - start : 0;
    return result;
}

QString trimExtension(const MediaInfo& input, const TrimOptions& options)
{
    if (!options.reencode)
        return copyExtension(input);
    if (const ContainerDef* container = Codecs::containerForExtension(suffixOf(input)))
        return container->id;
    return input.hasVideo() ? QStringLiteral("mp4") : QStringLiteral("m4a");
}

CommandResult trim(const MediaInfo& input, const TrimOptions& options)
{
    if (!input.valid)
        return fail(input.error.isEmpty() ? QStringLiteral("The file could not be read") : input.error);
    if (options.end - options.start < 0.05)
        return fail(QStringLiteral("The end time must be after the start time"));
    if (input.duration > 0 && options.start >= input.duration)
        return fail(QStringLiteral("The start time is past the end of the file"));

    const QString extension = trimExtension(input, options);

    if (options.reencode) {
        // A precise cut is a conversion with a trim window and the container's default encoders.
        const ContainerDef* container = Codecs::container(extension);
        ConvertSettings settings;
        settings.container = container->id;
        settings.videoEncoder = container->defaultVideoEncoder;
        settings.audioEncoder = container->id == QLatin1String("wav") ? wavEncoderFor(input.audioStreams())
                                                                      : container->defaultAudioEncoder;
        if (const VideoEncoderDef* def = Codecs::videoEncoder(settings.videoEncoder)) {
            settings.videoQuality = Codecs::qualityForLevel(*def, options.quality);
            settings.videoOption = def->optionDefault;
        }
        if (const AudioEncoderDef* def = Codecs::audioEncoder(settings.audioEncoder))
            settings.audioBitrateKbps = def->defaultBitrate;
        settings.allAudioTracks = true;
        settings.keepSubtitles = true;
        settings.trimStartEnabled = options.start > 0;
        settings.trimStart = options.start;
        settings.trimEndEnabled = true;
        settings.trimEnd = options.end;
        return convert(input, settings);
    }

    CommandResult result;
    const bool toEnd = input.duration > 0 && options.end >= input.duration - 0.01;
    const double end = input.duration > 0 ? qMin(options.end, input.duration) : options.end;
    if (isMatroska(extension)) {
        const QString problem = matroskaCopyProblem(input);
        if (!problem.isEmpty()) {
            return fail(QStringLiteral("%1 can't be copied into a new file of this type. Choose the precise mode.")
                            .arg(problem));
        }
        result.args << matroskaCopyInputArgs(input, extension);
    }
    result.args << seekArgs(options.start, toEnd ? -1 : end - options.start);
    // Subtitle tracks are not carried over: see the note in convert().
    result.args << "-i" << input.path << "-map" << "0:v?" << "-map" << "0:a?" << "-c" << "copy";
    result.args << hevcCopyTags(input, extension);
    if (isMatroska(extension))
        result.args << matroskaAudioFixes(input.audioStreams(), result.notes);
    if (extension != suffixOf(input) && !suffixOf(input).isEmpty()) {
        result.notes << copyExtensionNote(input, extension);
    }
    if (extension == QLatin1String("flac")) {
        result.args << "-c:a" << "flac";
        result.notes << QLatin1String(kFlacNote);
    }
    if (!input.subtitleStreams().isEmpty()) {
        result.notes << QStringLiteral("Subtitle tracks are left out, because cut subtitles would shift the timing. "
                                       "The Subtitles tool can add them afterwards.");
    }
    if (usesFastStart(extension))
        result.args << "-movflags" << "+faststart";
    result.duration = end - options.start;
    return result;
}

QSize gifSize(const MediaInfo& input, const GifOptions& options)
{
    const StreamInfo* video = input.primaryVideo();
    if (!video)
        return QSize();
    const QSize source = video->squarePixelSize();
    if (options.width <= 0 || source.width() <= options.width || source.width() <= 0)
        return source;
    return QSize(options.width, qMax(1, qRound(double(source.height()) * options.width / source.width())));
}

CommandResult gif(const MediaInfo& input, const GifOptions& options)
{
    const StreamInfo* video = input.primaryVideo();
    if (!input.valid || !video)
        return fail(QStringLiteral("This file has no video to turn into a GIF"));
    if (options.end - options.start < 0.05)
        return fail(QStringLiteral("The end time must be after the start time"));
    if (input.duration > 0 && options.start >= input.duration)
        return fail(QStringLiteral("The start time is past the end of the file"));

    const bool toEnd = input.duration > 0 && options.end >= input.duration - 0.01;
    const double end = input.duration > 0 ? qMin(options.end, input.duration) : options.end;

    QStringList chain;
    chain << QStringLiteral("fps=%1").arg(qBound(1, options.fps, 60));
    if (options.width > 0 && video->squarePixelSize().width() > options.width)
        chain << QStringLiteral("scale=%1:-1:flags=lanczos").arg(options.width);

    QString paletteUse = QStringLiteral("paletteuse=dither=sierra2_4a");
    if (options.dither == QLatin1String("bayer"))
        paletteUse = QStringLiteral("paletteuse=dither=bayer:bayer_scale=3");
    else if (options.dither == QLatin1String("none"))
        paletteUse = QStringLiteral("paletteuse=dither=none");

    // One pass: build an optimal 256-colour palette from the clip, then apply it.
    // Viewers ignore GIF's pixel-shape byte, so the pixels are made square.
    const QString graph = QStringLiteral("[0:v:%1]%2%3,split[a][b];[a]palettegen=stats_mode=diff[p];[b][p]%4")
                              .arg(QString::number(video->typeIndex), squarePixelFilters(*video),
                                   chain.join(QLatin1Char(',')), paletteUse);

    CommandResult result;
    result.args << seekArgs(options.start, toEnd ? -1 : end - options.start);
    result.args << "-i" << input.path << "-filter_complex" << graph
                << "-loop" << (options.loop ? "0" : "-1");
    result.duration = end - options.start;
    return result;
}

QString extractAudioExtension(const MediaInfo& input, const ExtractAudioOptions& options)
{
    if (options.format != QLatin1String("copy"))
        return options.format;
    const QList<StreamInfo> audio = input.audioStreams();
    if (options.track < 0 || options.track >= audio.size())
        return QStringLiteral("mka");
    return Codecs::audioExtensionForCodec(audio.at(options.track).codec);
}

CommandResult extractAudio(const MediaInfo& input, const ExtractAudioOptions& options)
{
    if (!input.valid)
        return fail(input.error.isEmpty() ? QStringLiteral("The file could not be read") : input.error);
    const QList<StreamInfo> audio = input.audioStreams();
    if (audio.isEmpty())
        return fail(QStringLiteral("This file has no audio track"));
    if (options.track < 0 || options.track >= audio.size())
        return fail(QStringLiteral("This file has no audio track %1").arg(options.track + 1));

    const StreamInfo& stream = audio.at(options.track);
    const QString extension = extractAudioExtension(input, options);

    CommandResult result;
    result.args << "-i" << input.path << "-map" << QStringLiteral("0:a:%1").arg(options.track);
    if (options.format == QLatin1String("copy")) {
        if (Codecs::needsLosslessForMatroska(stream.codec)) {
            result.args << "-c:a" << "flac";
            result.notes << QStringLiteral("This audio can't be copied as it is, so it is saved as FLAC, which loses nothing.");
        } else {
            result.args << "-c:a" << "copy";
        }
    } else {
        const ContainerDef* container = Codecs::container(options.format);
        const AudioEncoderDef* def = nullptr;
        if (container) {
            def = Codecs::audioEncoder(container->id == QLatin1String("wav") ? wavEncoderFor({stream})
                                                                             : container->defaultAudioEncoder);
        }
        if (!container || !container->audioOnly || !def)
            return fail(QStringLiteral("Unknown audio format"));
        result.args << audioEncodeArgs(*def, options.bitrateKbps);
        result.args << channelLayoutArgs(*def, {stream}, result.notes);
        const QString depthNote = bitDepthNote(*def, {stream});
        if (!depthNote.isEmpty())
            result.notes << depthNote;
    }
    if (usesFastStart(extension))
        result.args << "-movflags" << "+faststart";
    result.duration = input.duration;
    return result;
}

MergeCheck mergeCheck(const QList<MediaInfo>& inputs)
{
    MergeCheck check;
    if (inputs.size() < 2)
        return check;

    auto differs = [&check](const QString& what, const QString& a, const QString& b) {
        check.compatible = false;
        check.reason = QStringLiteral("%1 differs (%2 vs %3)").arg(what, a, b);
    };

    const StreamInfo* video0 = inputs.first().primaryVideo();
    const StreamInfo* audio0 = inputs.first().primaryAudio();
    for (int i = 1; i < inputs.size() && check.compatible; ++i) {
        const StreamInfo* video = inputs.at(i).primaryVideo();
        const StreamInfo* audio = inputs.at(i).primaryAudio();

        if ((video0 != nullptr) != (video != nullptr)) {
            check.compatible = false;
            check.reason = QStringLiteral("Some files have video and others don't");
        } else if (video0 && video) {
            if (video0->codec != video->codec)
                differs(QStringLiteral("Video codec"), Codecs::friendlyName(video0->codec), Codecs::friendlyName(video->codec));
            else if (video0->width != video->width || video0->height != video->height)
                differs(QStringLiteral("Resolution"),
                        QStringLiteral("%1×%2").arg(video0->width).arg(video0->height),
                        QStringLiteral("%1×%2").arg(video->width).arg(video->height));
            else if (normalizedRotation(video0->rotation) != normalizedRotation(video->rotation))
                differs(QStringLiteral("Rotation"), QStringLiteral("%1°").arg(normalizedRotation(video0->rotation)),
                        QStringLiteral("%1°").arg(normalizedRotation(video->rotation)));
            else if (!sameSampleAspect(*video0, *video))
                differs(QStringLiteral("Pixel aspect ratio"),
                        QStringLiteral("%1:%2").arg(video0->sarNum).arg(video0->sarDen),
                        QStringLiteral("%1:%2").arg(video->sarNum).arg(video->sarDen));
            else if (video0->pixelFormat != video->pixelFormat)
                differs(QStringLiteral("Pixel format"), video0->pixelFormat, video->pixelFormat);
            else if (std::abs(video0->frameRate - video->frameRate) > 0.01)
                differs(QStringLiteral("Frame rate"), QString::number(video0->frameRate, 'f', 2),
                        QString::number(video->frameRate, 'f', 2));
        }
        if (!check.compatible)
            break;

        if ((audio0 != nullptr) != (audio != nullptr)) {
            check.compatible = false;
            check.reason = QStringLiteral("Some files have audio and others don't");
        } else if (audio0 && audio) {
            if (audio0->codec != audio->codec)
                differs(QStringLiteral("Audio codec"), Codecs::friendlyName(audio0->codec), Codecs::friendlyName(audio->codec));
            else if (audio0->sampleRate != audio->sampleRate)
                differs(QStringLiteral("Audio sample rate"), QString::number(audio0->sampleRate), QString::number(audio->sampleRate));
            else if (audio0->channels != audio->channels)
                differs(QStringLiteral("Audio channel count"), QString::number(audio0->channels), QString::number(audio->channels));
        }
        if (check.compatible && !sameTracksByPosition(inputs.first(), inputs.at(i))) {
            check.compatible = false;
            check.reason = QStringLiteral("The tracks are in a different order or format");
        }
    }
    return check;
}

QString mergeExtension(const QList<MediaInfo>& inputs, const MergeOptions& options)
{
    if (inputs.isEmpty())
        return QStringLiteral("mp4");
    if (!options.reencode)
        return copyExtension(inputs.first());
    if (const ContainerDef* container = Codecs::containerForExtension(suffixOf(inputs.first())))
        return container->id;
    return inputs.first().hasVideo() ? QStringLiteral("mp4") : QStringLiteral("m4a");
}

QString concatList(const QStringList& paths)
{
    QString text = QStringLiteral("ffconcat version 1.0\n");
    for (const QString& path : paths) {
        QString escaped = path;
        escaped.replace(QLatin1Char('\''), QLatin1String("'\\''"));
        text += QStringLiteral("file '") + escaped + QStringLiteral("'\n");
    }
    return text;
}

CommandResult merge(const QList<MediaInfo>& inputs, const MergeOptions& options,
                    const QString& outputExtension, const QString& listFile)
{
    if (inputs.size() < 2)
        return fail(QStringLiteral("Add at least two files to merge"));
    double total = 0;
    int withVideo = 0;
    int withAudio = 0;
    for (const MediaInfo& input : inputs) {
        if (!input.valid)
            return fail(QStringLiteral("One of the files could not be read"));
        total += input.duration;
        withVideo += input.hasVideo() ? 1 : 0;
        withAudio += input.hasAudio() ? 1 : 0;
    }

    CommandResult result;
    result.duration = total;

    if (!options.reencode) {
        if (isMatroska(outputExtension)) {
            for (const MediaInfo& input : inputs) {
                const QString problem = matroskaCopyProblem(input);
                if (!problem.isEmpty()) {
                    return fail(QStringLiteral("%1 can't be copied into a new file of this type. Choose Re-encode.")
                                    .arg(problem));
                }
            }
            result.args << matroskaCopyInputArgs(inputs.first(), outputExtension);
        }
        result.args << "-f" << "concat" << "-safe" << "0" << "-i" << listFile
                    << "-map" << "0:v?" << "-map" << "0:a?" << "-c" << "copy";
        result.args << hevcCopyTags(inputs.first(), outputExtension);
        if (isMatroska(outputExtension))
            result.args << matroskaAudioFixes(inputs.first().audioStreams(), result.notes);
        const QString sourceSuffix = suffixOf(inputs.first());
        if (copyExtension(inputs.first()) != sourceSuffix && !sourceSuffix.isEmpty() && outputExtension != sourceSuffix) {
            result.notes << copyExtensionNote(inputs.first(), outputExtension);
        }
        if (outputExtension == QLatin1String("flac")) {
            result.args << "-c:a" << "flac";
            result.notes << QLatin1String(kFlacNote);
        }
        if (usesFastStart(outputExtension))
            result.args << "-movflags" << "+faststart";
        return result;
    }

    const ContainerDef* container = Codecs::container(outputExtension);
    if (!container)
        return fail(QStringLiteral("Re-encoding to .%1 isn't supported; save as MP4 or MKV instead").arg(outputExtension));
    if (withVideo != 0 && withVideo != inputs.size())
        return fail(QStringLiteral("Files with video can't be merged with audio-only files"));
    const bool video = withVideo > 0 && !container->audioOnly;
    const bool audio = withAudio > 0;
    if (!video && withAudio != inputs.size())
        return fail(QStringLiteral("Some files have no audio track"));

    // Every clip is fitted to the first clip's frame size and rate, and audio
    // is brought to a common format; clips without sound get silence.
    QSize size;
    QString frameRate = QStringLiteral("30");
    if (video) {
        // The display shape, not the stored one: anamorphic pixels are not square.
        const StreamInfo* first = inputs.first().primaryVideo();
        const QSize display = first->squarePixelSize();
        size = QSize(evenFloor(display.width()), evenFloor(display.height()));
        if (first->frameRate > 0 && !first->frameRateRational.isEmpty())
            frameRate = first->frameRateRational;
    }

    // WAV keeps the deepest source's bit depth. Clips are brought to one shape
    // below, which a lossless output should admit to.
    QList<StreamInfo> firstTracks;
    bool reshapesAudio = false;
    for (const MediaInfo& input : inputs) {
        if (const StreamInfo* stream = input.primaryAudio()) {
            firstTracks << *stream;
            reshapesAudio = reshapesAudio || stream->sampleRate != 48000 || stream->channels != 2;
        }
    }
    const QString wavEncoder = container->id == QLatin1String("wav") ? wavEncoderFor(firstTracks) : QString();
    if (audio && reshapesAudio && (container->id == QLatin1String("wav") || container->id == QLatin1String("flac")))
        result.notes << QStringLiteral("The audio is converted to 48 kHz stereo so the clips can be joined.");

    QStringList graph;
    QString concatInputs;
    for (int i = 0; i < inputs.size(); ++i) {
        const MediaInfo& input = inputs.at(i);
        result.args << "-i" << input.path;
        if (video) {
            // The fit below works on stored pixels, so non-square ones are made square first.
            const QString square = squarePixelFilters(*input.primaryVideo());
            graph << QStringLiteral("[%1:v:%2]%3scale=%4:%5:force_original_aspect_ratio=decrease,"
                                    "pad=%4:%5:(ow-iw)/2:(oh-ih)/2,setsar=1,fps=%6,format=yuv420p[v%1]")
                         .arg(QString::number(i), QString::number(input.primaryVideo()->typeIndex), square,
                              QString::number(size.width()), QString::number(size.height()), frameRate);
            concatInputs += QStringLiteral("[v%1]").arg(i);
        }
        if (audio) {
            if (input.hasAudio()) {
                graph << QStringLiteral("[%1:a:0]aformat=sample_fmts=%2:sample_rates=48000:channel_layouts=stereo[a%1]")
                             .arg(QString::number(i), wavEncoder == QLatin1String("pcm_s32le") ? "s32p" : "fltp");
            } else {
                if (input.duration <= 0)
                    return fail(QStringLiteral("A silent clip has an unknown length, so it can't be padded with silence"));
                graph << QStringLiteral("anullsrc=r=48000:cl=stereo,atrim=duration=%1[a%2]")
                             .arg(TimeFmt::ffmpegSeconds(input.duration), QString::number(i));
            }
            concatInputs += QStringLiteral("[a%1]").arg(i);
        }
    }
    graph << QStringLiteral("%1concat=n=%2:v=%3:a=%4%5%6")
                 .arg(concatInputs, QString::number(inputs.size()), video ? "1" : "0", audio ? "1" : "0",
                      video ? "[v]" : "", audio ? "[a]" : "");

    result.args << "-filter_complex" << graph.join(QLatin1Char(';'));
    if (video) {
        const VideoEncoderDef* def = Codecs::videoEncoder(container->defaultVideoEncoder);
        result.args << "-map" << "[v]" << Codecs::encodeArgs(*def, levelParams(*def, options.quality), container->id);
    }
    if (audio) {
        const AudioEncoderDef* def = Codecs::audioEncoder(wavEncoder.isEmpty() ? container->defaultAudioEncoder : wavEncoder);
        result.args << "-map" << "[a]" << audioEncodeArgs(*def, 0);
    }
    if (usesFastStart(container->id))
        result.args << "-movflags" << "+faststart";
    return result;
}

QString subtitleExtension(const MediaInfo& video, const SubtitleOptions& options)
{
    if (options.action == SubtitleOptions::Action::Extract) {
        const QList<StreamInfo> tracks = video.subtitleStreams();
        if (options.track < 0 || options.track >= tracks.size())
            return QStringLiteral("srt");
        const QString codec = tracks.at(options.track).codec;
        if (codec == QLatin1String("ass") || codec == QLatin1String("ssa"))
            return QStringLiteral("ass");
        if (codec == QLatin1String("webvtt"))
            return QStringLiteral("vtt");
        if (codec == QLatin1String("hdmv_pgs_subtitle"))
            return QStringLiteral("sup");
        return QStringLiteral("srt");
    }
    const ContainerDef* container = Codecs::containerForExtension(suffixOf(video));
    if (container && !container->audioOnly)
        return container->id;
    return options.action == SubtitleOptions::Action::AddTrack ? QStringLiteral("mkv") : QStringLiteral("mp4");
}

QString subtitleFilter(const MediaInfo& video, const SubtitleOptions& options)
{
    QString filter = QStringLiteral("subtitles=filename=")
        + escapeFilterValue(options.fromFile ? options.subtitleFile : video.path);
    if (!options.fromFile)
        filter += QStringLiteral(":si=") + QString::number(options.track);
    else if (!options.charset.isEmpty())
        filter += QStringLiteral(":charenc=") + escapeFilterValue(options.charset);
    QStringList style;
    if (options.fontSize > 0)
        style << QStringLiteral("FontSize=") + QString::number(options.fontSize);
    if (options.top)
        style << QStringLiteral("Alignment=6");   // legacy SSA numbering: 6 = top centre
    if (!style.isEmpty())
        filter += QStringLiteral(":force_style=") + escapeFilterValue(style.join(QLatin1Char(',')));
    return filter;
}

CommandResult subtitles(const MediaInfo& input, const SubtitleOptions& options)
{
    using Action = SubtitleOptions::Action;
    if (!input.valid)
        return fail(input.error.isEmpty() ? QStringLiteral("The file could not be read") : input.error);

    const QList<StreamInfo> tracks = input.subtitleStreams();
    const bool usesTrack = options.action == Action::Extract
        || (options.action == Action::BurnIn && !options.fromFile);
    if (usesTrack) {
        if (tracks.isEmpty())
            return fail(QStringLiteral("This video has no subtitle tracks"));
        if (options.track < 0 || options.track >= tracks.size())
            return fail(QStringLiteral("Choose a subtitle track"));
    } else if (options.subtitleFile.isEmpty()) {
        return fail(QStringLiteral("Choose a subtitle file"));
    } else if (isPictureSubtitleFile(options.subtitleFile)) {
        return fail(QStringLiteral("This subtitle file holds pictures (Blu-ray or DVD), so it can't be burned in "
                                   "or added as a track. Choose a text subtitle file."));
    }

    const QString extension = subtitleExtension(input, options);
    CommandResult result;
    result.duration = input.duration;

    if (options.action == Action::Extract) {
        const QString codec = tracks.at(options.track).codec;
        result.args << "-i" << input.path << "-map" << QStringLiteral("0:s:%1").arg(options.track);
        if (codec == QLatin1String("hdmv_pgs_subtitle"))
            result.args << "-c:s" << "copy";
        else if (!Codecs::isTextSubtitle(codec))
            return fail(QStringLiteral("%1 subtitles are images and can't be saved as text").arg(Codecs::friendlyName(codec)));
        return result;
    }

    if (options.action == Action::AddTrack) {
        const QString subtitleSuffix = QFileInfo(options.subtitleFile).suffix().toLower();
        QString newCodec = (subtitleSuffix == QLatin1String("ass") || subtitleSuffix == QLatin1String("ssa"))
            ? QStringLiteral("ass") : QStringLiteral("srt");
        if (extension == QLatin1String("mp4") || extension == QLatin1String("mov"))
            newCodec = QStringLiteral("mov_text");
        else if (extension == QLatin1String("webm"))
            newCodec = QStringLiteral("webvtt");

        result.args << matroskaCopyInputArgs(input, extension) << "-i" << input.path;
        if (!options.charset.isEmpty())
            result.args << "-sub_charenc" << options.charset;
        result.args << "-i" << options.subtitleFile << "-map" << "0:v?" << "-map" << "0:a?";
        // Existing subtitle tracks are kept, converted only where the container requires it.
        QStringList conversions;
        int outIndex = 0;
        for (const StreamInfo& stream : tracks) {
            const QString codec = subtitleCodecFor(extension, stream.codec);
            if (codec.isEmpty()) {
                // Picture tracks in an MP4 or MOV, for example: say so rather than drop them silently.
                const ContainerDef* container = Codecs::container(extension);
                result.notes << QStringLiteral("Subtitle track %1 (%2) can't be stored in %3 and is left out")
                                    .arg(QString::number(stream.typeIndex + 1), Codecs::friendlyName(stream.codec),
                                         container ? container->label : extension.toUpper());
                continue;
            }
            result.args << "-map" << QStringLiteral("0:s:%1").arg(stream.typeIndex);
            if (codec != QLatin1String("copy"))
                conversions << QStringLiteral("-c:s:%1").arg(outIndex) << codec;
            ++outIndex;
        }
        if (extension == QLatin1String("mkv") && input.hasAttachments())
            result.args << "-map" << "0:t";
        result.args << "-map" << "1:0" << "-c" << "copy" << hevcCopyTags(input, extension) << conversions
                    << QStringLiteral("-c:s:%1").arg(outIndex) << newCodec;
        if (extension == QLatin1String("mkv"))
            result.args << matroskaAudioFixes(input.audioStreams(), result.notes);
        const QString language = options.language.trimmed();
        if (!language.isEmpty())
            result.args << QStringLiteral("-metadata:s:s:%1").arg(outIndex) << QStringLiteral("language=") + language;
        if (options.makeDefault)
            result.args << "-disposition:s" << "0" << QStringLiteral("-disposition:s:%1").arg(outIndex) << "default";
        if (usesFastStart(extension))
            result.args << "-movflags" << "+faststart";
        return result;
    }

    // Burn in: the picture is re-encoded with the text drawn on it.
    const StreamInfo* video = input.primaryVideo();
    if (!video)
        return fail(QStringLiteral("This file has no video"));
    const ContainerDef* container = Codecs::container(extension);
    const VideoEncoderDef* videoDef = Codecs::videoEncoder(container->defaultVideoEncoder);

    const QSize source = video->displaySize();
    QString evenFix;
    if (source.width() > 0 && (source.width() % 2 != 0 || source.height() % 2 != 0))
        evenFix = QStringLiteral(",scale=%1:%2").arg(evenFloor(source.width())).arg(evenFloor(source.height()));

    result.args << "-i" << input.path;
    if (options.fromFile) {
        result.args << "-map" << QStringLiteral("0:v:%1").arg(video->typeIndex)
                    << "-vf" << subtitleFilter(input, options) + evenFix;
    } else {
        const QString codec = tracks.at(options.track).codec;
        if (Codecs::isBitmapSubtitle(codec)) {
            // Image subtitles (Blu-ray, DVD) are overlaid rather than rendered from text.
            // A Blu-ray track's last cue has no end time, and with overlay's default
            // eof_action the last video frame is repeated until then: a file 49 days
            // long (verified with FFmpeg 9). "pass" ends the output with the video.
            result.args << "-filter_complex"
                        << pictureSubtitleOverlay(QStringLiteral("0:v:%1").arg(video->typeIndex),
                                                  QStringLiteral("0:s:%1").arg(options.track),
                                                  options.scaleByReference)
                               + QStringLiteral("=eof_action=pass") + evenFix + QStringLiteral("[v]")
                        << "-map" << "[v]";
        } else if (Codecs::isTextSubtitle(codec)) {
            result.args << "-map" << QStringLiteral("0:v:%1").arg(video->typeIndex)
                        << "-vf" << subtitleFilter(input, options) + evenFix;
        } else {
            return fail(QStringLiteral("%1 subtitles can't be burned in").arg(Codecs::friendlyName(codec)));
        }
    }
    result.args << Codecs::encodeArgs(*videoDef, levelParams(*videoDef, options.quality), container->id);

    const QList<StreamInfo> audio = input.audioStreams();
    if (!audio.isEmpty()) {
        bool copyAudio = true;
        for (const StreamInfo& stream : audio)
            copyAudio = copyAudio && Codecs::containerAcceptsAudio(*container, stream.codec);
        result.args << "-map" << "0:a";
        if (copyAudio) {
            result.args << "-c:a" << "copy";
            if (container->id == QLatin1String("mkv"))
                result.args << matroskaAudioFixes(audio, result.notes);
        } else {
            const AudioEncoderDef* audioDef = Codecs::audioEncoder(container->defaultAudioEncoder);
            result.args << audioEncodeArgs(*audioDef, 0) << channelLayoutArgs(*audioDef, audio, result.notes);
        }
    }
    if (usesFastStart(extension))
        result.args << "-movflags" << "+faststart";
    return result;
}

QStringList frameGrab(const QString& path, double time, int maxWidth, int videoIndex,
                      const QString& preFilter, bool copyTimestamps, int pictureSubtitleTrack,
                      bool scaleByReference)
{
    QStringList args{"-hide_banner", "-loglevel", "error", "-nostdin"};
    const QString scale = QStringLiteral("scale=w='min(%1,iw)':h=-2").arg(maxWidth);
    if (pictureSubtitleTrack >= 0) {
        // Verified with FFmpeg 9: after a seek, a picture subtitle cue that began
        // before the seek point is lost, and only the frames after it are known.
        // The subtitles are therefore read from a second copy of the input that
        // starts kLookBack seconds earlier; -copyts keeps both on the file's own
        // clock, so the overlay pairs the frame with the cue showing at that time.
        // That copy stops a second after the frame, so that a last cue with no end
        // time does not make FFmpeg read to the end of the file; overlay's default
        // eof_action then keeps showing it.
        constexpr double kLookBack = 10.0;
        args << "-copyts";
        if (time > 0)
            args << "-ss" << TimeFmt::ffmpegSeconds(time);
        args << "-i" << path;
        if (time > kLookBack)
            args << "-ss" << TimeFmt::ffmpegSeconds(time - kLookBack);
        args << "-to" << TimeFmt::ffmpegSeconds(time + 1.0) << "-i" << path
             << "-filter_complex"
             << pictureSubtitleOverlay(QStringLiteral("0:v:%1").arg(videoIndex),
                                       QStringLiteral("1:s:%1").arg(pictureSubtitleTrack), scaleByReference)
                    + QLatin1Char(',') + scale + QStringLiteral("[v]")
             << "-map" << "[v]" << "-frames:v" << "1" << "-f" << "image2pipe" << "-c:v" << "png" << "pipe:1";
        return args;
    }
    if (time > 0)
        args << "-ss" << TimeFmt::ffmpegSeconds(time);
    if (copyTimestamps)
        args << "-copyts";
    args << "-i" << path << "-map" << QStringLiteral("0:v:%1").arg(videoIndex) << "-frames:v" << "1";
    QStringList filters;
    if (!preFilter.isEmpty())
        filters << preFilter;
    filters << scale;
    args << "-vf" << filters.join(QLatin1Char(',')) << "-f" << "image2pipe" << "-c:v" << "png" << "pipe:1";
    return args;
}

QString escapeFilterValue(const QString& value)
{
    // First level: the value of one filter option (\ ' and : are special).
    QString optionLevel;
    for (const QChar ch : value) {
        if (ch == QLatin1Char('\\') || ch == QLatin1Char('\'') || ch == QLatin1Char(':'))
            optionLevel += QLatin1Char('\\');
        optionLevel += ch;
    }
    // Second level: the filtergraph description (\ ' [ ] , ; are special).
    QString graphLevel;
    for (const QChar ch : optionLevel) {
        if (ch == QLatin1Char('\\') || ch == QLatin1Char('\'') || ch == QLatin1Char('[')
            || ch == QLatin1Char(']') || ch == QLatin1Char(',') || ch == QLatin1Char(';'))
            graphLevel += QLatin1Char('\\');
        graphLevel += ch;
    }
    return graphLevel;
}

QString shellQuote(const QString& argument)
{
    static const QRegularExpression safe(QStringLiteral("^[A-Za-z0-9_@%+=:,./-]+$"));
    if (safe.match(argument).hasMatch())
        return argument;
    QString quoted = argument;
    quoted.replace(QLatin1Char('\''), QLatin1String("'\\''"));
    return QLatin1Char('\'') + quoted + QLatin1Char('\'');
}

QString displayCommand(const QString& program, const QStringList& args, const QString& output)
{
    QStringList parts{shellQuote(program)};
    for (const QString& argument : args)
        parts << shellQuote(argument);
    if (!output.isEmpty())
        parts << shellQuote(output);
    return parts.join(QLatin1Char(' '));
}

} // namespace Commands
