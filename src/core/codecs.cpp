#include "core/codecs.h"

namespace {

using Options = QList<QPair<QString, QString>>;

VideoEncoderDef makeVideo(const QString& id, const QString& label, const QString& codec,
                          EncoderKind kind, int qMin, int qMax, int qDefault,
                          const QString& qualityName, const QString& optionTitle,
                          const Options& options, const QString& optionDefault, bool tenBit)
{
    VideoEncoderDef def;
    def.id = id;
    def.label = label;
    def.codec = codec;
    def.kind = kind;
    def.qMin = qMin;
    def.qMax = qMax;
    def.qDefault = qDefault;
    def.qualityName = qualityName;
    def.optionTitle = optionTitle;
    def.options = options;
    def.optionDefault = optionDefault;
    def.tenBit = tenBit;
    return def;
}

bool usesQIndex(EncoderKind kind, const QString& codec)
{
    if (codec == QLatin1String("av1"))
        return kind == EncoderKind::Vaapi || kind == EncoderKind::Vulkan || kind == EncoderKind::Amf;
    return codec == QLatin1String("vp9") && kind == EncoderKind::Vaapi;
}

QList<VideoEncoderDef> buildVideoEncoders()
{
    const Options x26xSpeeds = {
        {"ultrafast", "Ultrafast (largest files)"},
        {"superfast", "Superfast"},
        {"veryfast", "Very fast"},
        {"faster", "Faster"},
        {"fast", "Fast"},
        {"medium", "Medium"},
        {"slow", "Slow"},
        {"slower", "Slower"},
        {"veryslow", "Very slow (smallest files)"},
    };
    const Options svtSpeeds = {
        {"4", "Slow (smallest files)"}, {"6", "Medium"}, {"8", "Fast"},
        {"10", "Faster"}, {"12", "Fastest (largest files)"},
    };
    const Options vp9Speeds = {
        {"0", "Slowest (smallest files)"}, {"1", "Slow"}, {"2", "Medium"},
        {"3", "Fast"}, {"4", "Faster"}, {"5", "Fastest (largest files)"},
    };
    const Options proresProfiles = {
        {"0", "422 Proxy"}, {"1", "422 LT"}, {"2", "422"}, {"3", "422 HQ"}, {"4", "4444"},
    };
    const Options nvencSpeeds = {
        {"p1", "Fastest"}, {"p2", "Faster"}, {"p3", "Fast"}, {"p4", "Medium"},
        {"p5", "Slow"}, {"p6", "Slower"}, {"p7", "Slowest (best quality)"},
    };
    const Options qsvSpeeds = {
        {"veryfast", "Very fast"}, {"faster", "Faster"}, {"fast", "Fast"}, {"medium", "Medium"},
        {"slow", "Slow"}, {"slower", "Slower"}, {"veryslow", "Very slow"},
    };
    const Options amfSpeeds = {
        {"speed", "Speed"}, {"balanced", "Balanced"}, {"quality", "Quality"},
    };

    QList<VideoEncoderDef> list;
    const auto software = EncoderKind::Software;

    list << makeVideo("libx264", "H.264 (x264)", "h264", software, 0, 51, 23, "CRF",
                      "Speed", x26xSpeeds, "medium", true);
    list << makeVideo("libx265", "H.265 / HEVC (x265)", "hevc", software, 0, 51, 26, "CRF",
                      "Speed", x26xSpeeds, "medium", true);
    list << makeVideo("libsvtav1", "AV1 (SVT-AV1)", "av1", software, 1, 63, 32, "CRF",
                      "Speed", svtSpeeds, "8", true);
    list << makeVideo("libvpx-vp9", "VP9 (libvpx)", "vp9", software, 0, 63, 32, "CRF",
                      "Speed", vp9Speeds, "3", true);

    VideoEncoderDef prores = makeVideo("prores_ks", "ProRes (editing)", "prores", software, 0, 0, 0,
                                       QString(), "Profile", proresProfiles, "2", true);
    prores.hasBitrateMode = false;
    list << prores;

    // Hardware encoders. Each is only offered after a test encode succeeds on
    // this machine (see Toolchain), so listing one here is always safe.
    struct Family {
        EncoderKind kind;
        const char* suffix;
        const char* name;
        const char* qualityName;
        Options options;
        const char* optionDefault;
        QStringList codecs;
    };
    const QList<Family> families = {
        {EncoderKind::Vaapi, "vaapi", "VAAPI hardware", "QP", {}, "", {"h264", "hevc", "av1", "vp9"}},
        {EncoderKind::Vulkan, "vulkan", "Vulkan hardware", "QP", {}, "", {"h264", "hevc", "av1"}},
        {EncoderKind::Nvenc, "nvenc", "NVIDIA NVENC", "CQ", nvencSpeeds, "p5", {"h264", "hevc", "av1"}},
        {EncoderKind::Qsv, "qsv", "Intel Quick Sync", "Quality", qsvSpeeds, "medium", {"h264", "hevc", "av1", "vp9"}},
        {EncoderKind::Amf, "amf", "AMD AMF", "QP", amfSpeeds, "balanced", {"h264", "hevc", "av1"}},
    };
    for (const Family& family : families) {
        for (const QString& codec : family.codecs) {
            const QString id = codec + QLatin1Char('_') + QLatin1String(family.suffix);
            const QString label = QStringLiteral("%1 (%2)").arg(Codecs::friendlyName(codec),
                                                               QLatin1String(family.name));
            const bool tenBit = codec != QLatin1String("h264");
            // H.264 and HEVC use a 0-51 QP. These AV1 and VP9 encoders take a
            // 0-255 q-index instead, where 24 would be close to lossless, and
            // NVENC's AV1 scale runs to 63. Quick Sync keeps 1-51 for every codec.
            int qMax = 51;
            int qDefault = 24;
            if (usesQIndex(family.kind, codec)) {
                qMax = 255;
                qDefault = 120;
            } else if (family.kind == EncoderKind::Nvenc && codec == QLatin1String("av1")) {
                qMax = 63;
                qDefault = 32;
            }
            list << makeVideo(id, label, codec, family.kind, 1, qMax, qDefault,
                              QLatin1String(family.qualityName),
                              family.options.isEmpty() ? QString() : QStringLiteral("Speed"),
                              family.options, QLatin1String(family.optionDefault), tenBit);
        }
    }
    return list;
}

AudioEncoderDef makeAudio(const QString& id, const QString& label, const QString& codec,
                          const QList<int>& bitrates, int defaultBitrate)
{
    AudioEncoderDef def;
    def.id = id;
    def.label = label;
    def.codec = codec;
    def.lossless = bitrates.isEmpty();
    def.bitrates = bitrates;
    def.defaultBitrate = defaultBitrate;
    return def;
}

QList<AudioEncoderDef> buildAudioEncoders()
{
    return {
        makeAudio("aac", "AAC", "aac", {64, 96, 128, 160, 192, 256, 320}, 160),
        makeAudio("libopus", "Opus", "opus", {32, 48, 64, 96, 128, 160, 192, 256}, 128),
        makeAudio("libmp3lame", "MP3", "mp3", {96, 128, 160, 192, 256, 320}, 192),
        makeAudio("libvorbis", "Vorbis", "vorbis", {96, 128, 160, 192, 256, 320}, 160),
        makeAudio("ac3", "AC-3 (Dolby Digital)", "ac3", {192, 224, 384, 448, 640}, 384),
        makeAudio("flac", "FLAC (lossless)", "flac", {}, 0),
        makeAudio("alac", "ALAC (Apple lossless)", "alac", {}, 0),
        makeAudio("pcm_s16le", "PCM 16-bit (uncompressed)", "pcm_s16le", {}, 0),
        makeAudio("pcm_s24le", "PCM 24-bit (uncompressed)", "pcm_s24le", {}, 0),
        makeAudio("pcm_s32le", "PCM 32-bit (uncompressed)", "pcm_s32le", {}, 0),
        makeAudio("pcm_f32le", "PCM 32-bit float (uncompressed)", "pcm_f32le", {}, 0),
    };
}

ContainerDef makeContainer(const QString& id, const QString& label, bool audioOnly,
                           const QStringList& videoCodecs, const QStringList& audioCodecs,
                           const QString& defaultVideo, const QString& defaultAudio)
{
    ContainerDef def;
    def.id = id;
    def.label = label;
    def.audioOnly = audioOnly;
    def.videoCodecs = videoCodecs;
    def.audioCodecs = audioCodecs;
    def.defaultVideoEncoder = defaultVideo;
    def.defaultAudioEncoder = defaultAudio;
    return def;
}

QList<ContainerDef> buildContainers()
{
    // The codec lists below were checked against FFmpeg's muxers: for example
    // MOV rejects VP9, AV1, Opus and FLAC, and WebM only takes VP8/VP9/AV1
    // with Vorbis or Opus.
    return {
        makeContainer("mp4", "MP4", false,
                      {"h264", "hevc", "av1", "vp9", "mpeg4"},
                      {"aac", "mp3", "ac3", "eac3", "opus", "flac", "alac"},
                      "libx264", "aac"),
        makeContainer("mkv", "MKV (Matroska)", false, {"*"}, {"*"}, "libx264", "aac"),
        makeContainer("webm", "WebM", false, {"vp8", "vp9", "av1"}, {"opus", "vorbis"},
                      "libvpx-vp9", "libopus"),
        makeContainer("mov", "MOV (QuickTime)", false,
                      {"h264", "hevc", "prores", "mpeg4", "mjpeg", "dnxhd"},
                      {"aac", "alac", "mp3", "ac3", "pcm_s16le", "pcm_s24le"},
                      "libx264", "aac"),
        makeContainer("mp3", "MP3", true, {}, {"mp3"}, QString(), "libmp3lame"),
        makeContainer("m4a", "M4A (AAC)", true, {}, {"aac", "alac"}, QString(), "aac"),
        makeContainer("opus", "Opus", true, {}, {"opus"}, QString(), "libopus"),
        makeContainer("ogg", "OGG (Vorbis)", true, {}, {"vorbis", "opus", "flac"}, QString(), "libvorbis"),
        makeContainer("flac", "FLAC", true, {}, {"flac"}, QString(), "flac"),
        makeContainer("wav", "WAV", true, {}, {"pcm_s16le", "pcm_s24le", "pcm_s32le", "pcm_f32le", "pcm_f64le"},
                      QString(), "pcm_s16le"),
    };
}

} // namespace

bool VideoEncoderDef::hasOption(const QString& value) const
{
    for (const auto& option : options) {
        if (option.first == value)
            return true;
    }
    return false;
}

namespace Codecs {

const QList<VideoEncoderDef>& videoEncoders()
{
    static const QList<VideoEncoderDef> list = buildVideoEncoders();
    return list;
}

const QList<AudioEncoderDef>& audioEncoders()
{
    static const QList<AudioEncoderDef> list = buildAudioEncoders();
    return list;
}

const QList<ContainerDef>& containers()
{
    static const QList<ContainerDef> list = buildContainers();
    return list;
}

const VideoEncoderDef* videoEncoder(const QString& id)
{
    for (const VideoEncoderDef& def : videoEncoders()) {
        if (def.id == id)
            return &def;
    }
    return nullptr;
}

const AudioEncoderDef* audioEncoder(const QString& id)
{
    for (const AudioEncoderDef& def : audioEncoders()) {
        if (def.id == id)
            return &def;
    }
    return nullptr;
}

const ContainerDef* container(const QString& id)
{
    for (const ContainerDef& def : containers()) {
        if (def.id == id)
            return &def;
    }
    return nullptr;
}

const ContainerDef* containerForExtension(const QString& extension)
{
    const QString ext = extension.toLower();
    if (ext == QLatin1String("m4v"))
        return container(QStringLiteral("mp4"));
    if (ext == QLatin1String("oga"))
        return container(QStringLiteral("ogg"));
    return container(ext);
}

// RealMedia codecs: FFmpeg's Matroska muxer reads them but refuses to write them.
static bool matroskaRefuses(const ContainerDef& container, const QString& codec)
{
    static const QStringList refused = {"rv10", "rv20", "rv30", "cook", "ra_288", "sipr", "atrac3"};
    return container.id == QLatin1String("mkv") && refused.contains(codec);
}

bool containerAcceptsVideo(const ContainerDef& container, const QString& codec)
{
    if (matroskaRefuses(container, codec))
        return false;
    return container.videoCodecs.contains(QStringLiteral("*")) || container.videoCodecs.contains(codec);
}

bool containerAcceptsAudio(const ContainerDef& container, const QString& codec)
{
    if (matroskaRefuses(container, codec))
        return false;
    return container.audioCodecs.contains(QStringLiteral("*")) || container.audioCodecs.contains(codec);
}

QStringList globalArgs(const VideoEncoderDef& def, const QString& hwDevice)
{
    switch (def.kind) {
    case EncoderKind::Vaapi:
        return {"-vaapi_device", hwDevice.isEmpty() ? QStringLiteral("/dev/dri/renderD128") : hwDevice};
    case EncoderKind::Vulkan:
        return {"-init_hw_device",
                hwDevice.isEmpty() ? QStringLiteral("vulkan=vk") : QStringLiteral("vulkan=vk:") + hwDevice,
                "-filter_hw_device", "vk"};
    default:
        return {};
    }
}

QString filterTail(const VideoEncoderDef& def, const VideoEncodeParams& params)
{
    if (def.kind != EncoderKind::Vaapi && def.kind != EncoderKind::Vulkan)
        return QString();
    const bool tenBit = params.bitDepth == 10 && def.tenBit;
    return tenBit ? QStringLiteral("format=p010,hwupload") : QStringLiteral("format=nv12,hwupload");
}

QStringList encodeArgs(const VideoEncoderDef& def, const VideoEncodeParams& params,
                       const QString& containerId)
{
    QStringList args{"-c:v", def.id};
    const QString quality = QString::number(qBound(def.qMin, params.quality, def.qMax));
    const QString rate = QStringLiteral("%1k").arg(qMax(50, params.bitrateKbps));
    const bool constantQuality = params.constantQuality || !def.hasBitrateMode;
    const bool tenBit = params.bitDepth == 10 && def.tenBit;
    const QString option = def.hasOption(params.option) ? params.option : def.optionDefault;

    switch (def.kind) {
    case EncoderKind::Software:
        if (def.id == QLatin1String("prores_ks")) {
            args << "-profile:v" << option << "-vendor" << "apl0" << "-pix_fmt"
                 << (option == QLatin1String("4") ? "yuv444p10le" : "yuv422p10le");
            break;
        }
        if (def.id == QLatin1String("libvpx-vp9")) {
            if (constantQuality)
                args << "-crf" << quality << "-b:v" << "0";
            else
                args << "-b:v" << rate;
            args << "-deadline" << "good" << "-cpu-used" << option << "-row-mt" << "1";
        } else {
            // x264, x265 and SVT-AV1 share the same argument shape.
            args << "-preset" << option;
            if (constantQuality)
                args << "-crf" << quality;
            else
                args << "-b:v" << rate;
        }
        if (tenBit)
            args << "-pix_fmt" << "yuv420p10le";
        else if (params.bitDepth != 0)
            args << "-pix_fmt" << "yuv420p";
        break;
    case EncoderKind::Vaapi:
        // av1_vaapi and vp9_vaapi have no -qp option: FFmpeg would only warn and
        // encode at their built-in default.
        if (constantQuality && (def.codec == QLatin1String("av1") || def.codec == QLatin1String("vp9")))
            args << "-rc_mode" << "CQP" << "-global_quality" << quality;
        else if (constantQuality)
            args << "-rc_mode" << "CQP" << "-qp" << quality;
        else
            args << "-b:v" << rate;
        break;
    case EncoderKind::Vulkan:
        if (constantQuality)
            args << "-qp" << quality;
        else
            args << "-b:v" << rate;
        break;
    case EncoderKind::Nvenc:
        args << "-preset" << option << "-rc" << "vbr";
        if (constantQuality)
            args << "-cq" << quality << "-b:v" << "0";
        else
            args << "-b:v" << rate;
        args << "-pix_fmt" << (tenBit ? "p010le" : "yuv420p");
        break;
    case EncoderKind::Qsv:
        args << "-preset" << option;
        if (constantQuality)
            args << "-global_quality" << quality;
        else
            args << "-b:v" << rate;
        args << "-pix_fmt" << (tenBit ? "p010le" : "nv12");
        break;
    case EncoderKind::Amf:
        args << "-quality" << option;
        if (constantQuality) {
            args << "-rc" << "cqp" << "-qp_i" << quality << "-qp_p" << quality;
            // hevc_amf has no B-frame setting; the others would use their own default there.
            if (def.codec != QLatin1String("hevc"))
                args << "-qp_b" << quality;
        } else
            args << "-rc" << "vbr_peak" << "-b:v" << rate;
        args << "-pix_fmt" << (tenBit ? "p010le" : "nv12");
        break;
    }

    // Apple players only recognise HEVC in MP4/MOV with the hvc1 tag.
    if (def.codec == QLatin1String("hevc")
        && (containerId == QLatin1String("mp4") || containerId == QLatin1String("mov"))) {
        args << "-tag:v" << "hvc1";
        // With hvc1, players decode with the parameter sets in the file header
        // only. hevc_vaapi fills that header with values its frames don't use
        // (verified with Mesa 26 on AMD: other QP and transform settings), so
        // every frame decodes as green blocks. extract_extradata rebuilds the
        // header from the parameter sets in the stream itself.
        if (def.kind == EncoderKind::Vaapi)
            args << "-bsf:v" << "extract_extradata";
    }
    return args;
}

int qualityForLevel(const VideoEncoderDef& def, int level)
{
    if (!def.hasQuality())
        return def.qDefault;
    // A step of 5 suits the usual scales up to 63; a 0-255 q-index needs more to change anything.
    const int range = def.qMax - def.qMin;
    const int step = range > 63 ? qRound(range / 10.0) : 5;
    const int offset = level <= 0 ? -step : (level == 1 ? 0 : step);
    return qBound(def.qMin, def.qDefault + offset, def.qMax);
}

QString friendlyName(const QString& codec)
{
    static const QHash<QString, QString> names = {
        {"h264", "H.264"}, {"hevc", "H.265"}, {"av1", "AV1"}, {"vp9", "VP9"}, {"vp8", "VP8"},
        {"mpeg4", "MPEG-4"}, {"mpeg2video", "MPEG-2"}, {"mpeg1video", "MPEG-1"},
        {"prores", "ProRes"}, {"dnxhd", "DNxHD"}, {"mjpeg", "MJPEG"}, {"theora", "Theora"},
        {"wmv3", "WMV"}, {"vc1", "VC-1"}, {"gif", "GIF"}, {"png", "PNG"}, {"ffv1", "FFV1"},
        {"aac", "AAC"}, {"mp3", "MP3"}, {"mp2", "MP2"}, {"opus", "Opus"}, {"vorbis", "Vorbis"},
        {"flac", "FLAC"}, {"alac", "ALAC"}, {"ac3", "AC-3"}, {"eac3", "E-AC-3"}, {"dts", "DTS"},
        {"truehd", "TrueHD"}, {"wmav2", "WMA"}, {"pcm_s16le", "PCM 16-bit"},
        {"pcm_s24le", "PCM 24-bit"}, {"pcm_s32le", "PCM 32-bit"}, {"pcm_f32le", "PCM float"},
        {"subrip", "SRT"}, {"ass", "ASS"}, {"ssa", "SSA"}, {"mov_text", "MP4 text"},
        {"webvtt", "WebVTT"}, {"hdmv_pgs_subtitle", "PGS"}, {"dvd_subtitle", "VobSub"},
        {"dvb_subtitle", "DVB"},
    };
    const auto it = names.constFind(codec);
    if (it != names.constEnd())
        return it.value();
    return codec.isEmpty() ? QStringLiteral("Unknown") : codec.toUpper();
}

bool isTextSubtitle(const QString& codec)
{
    static const QStringList codecs = {"subrip", "srt", "ass", "ssa", "mov_text", "webvtt", "text"};
    return codecs.contains(codec);
}

bool isBitmapSubtitle(const QString& codec)
{
    static const QStringList codecs = {"hdmv_pgs_subtitle", "dvd_subtitle", "dvb_subtitle", "xsub"};
    return codecs.contains(codec);
}

QString audioExtensionForCodec(const QString& codec)
{
    static const QHash<QString, QString> extensions = {
        {"aac", "m4a"}, {"alac", "m4a"}, {"mp3", "mp3"}, {"mp2", "mp2"}, {"opus", "opus"},
        {"vorbis", "ogg"}, {"flac", "flac"}, {"ac3", "ac3"}, {"eac3", "eac3"},
        {"pcm_s16le", "wav"}, {"pcm_s24le", "wav"}, {"pcm_s32le", "wav"}, {"pcm_f32le", "wav"},
        {"pcm_u8", "wav"}, {"pcm_bluray", "flac"}, {"pcm_dvd", "flac"}, {"ape", "flac"}, {"tak", "flac"},
    };
    // Matroska audio holds everything else (DTS, TrueHD, WMA, ...).
    return extensions.value(codec, QStringLiteral("mka"));
}

bool needsLosslessForMatroska(const QString& codec)
{
    return codec == QLatin1String("pcm_bluray") || codec == QLatin1String("pcm_dvd")
        || codec == QLatin1String("ape") || codec == QLatin1String("tak");
}

} // namespace Codecs
