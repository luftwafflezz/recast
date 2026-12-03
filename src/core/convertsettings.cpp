#include "core/convertsettings.h"

#include "core/codecs.h"

void ConvertSettings::normalize()
{
    const ContainerDef* def = Codecs::container(container);
    if (!def) {
        container = QStringLiteral("mp4");
        def = Codecs::container(container);
    }

    if (!def->audioOnly && videoEncoder != QLatin1String("copy")) {
        const VideoEncoderDef* video = Codecs::videoEncoder(videoEncoder);
        if (!video || !Codecs::containerAcceptsVideo(*def, video->codec)) {
            videoEncoder = def->defaultVideoEncoder;
            video = Codecs::videoEncoder(videoEncoder);
            if (video) {
                videoQuality = video->qDefault;
                videoOption = video->optionDefault;
            }
        }
        if (video) {
            if (video->hasQuality())
                videoQuality = qBound(video->qMin, videoQuality, video->qMax);
            if (!video->hasOption(videoOption))
                videoOption = video->optionDefault;
            if (!video->hasBitrateMode)
                constantQuality = true;
            if (bitDepth == 10 && !video->tenBit)
                bitDepth = 8;
        }
    }

    if (def->audioOnly && audioEncoder == QLatin1String("none"))
        audioEncoder = def->defaultAudioEncoder;
    if (audioEncoder != QLatin1String("copy") && audioEncoder != QLatin1String("none")) {
        const AudioEncoderDef* audio = Codecs::audioEncoder(audioEncoder);
        if (!audio || !Codecs::containerAcceptsAudio(*def, audio->codec)) {
            audioEncoder = def->defaultAudioEncoder;
            audio = Codecs::audioEncoder(audioEncoder);
            if (audio && !audio->lossless)
                audioBitrateKbps = audio->defaultBitrate;
        }
    }
}

QJsonObject ConvertSettings::toJson() const
{
    QJsonObject o;
    o["container"] = container;
    o["videoEncoder"] = videoEncoder;
    o["constantQuality"] = constantQuality;
    o["videoQuality"] = videoQuality;
    o["videoBitrateKbps"] = videoBitrateKbps;
    o["videoOption"] = videoOption;
    o["maxHeight"] = maxHeight;
    o["frameRate"] = frameRate;
    o["bitDepth"] = bitDepth;
    o["audioEncoder"] = audioEncoder;
    o["audioBitrateKbps"] = audioBitrateKbps;
    o["audioChannels"] = audioChannels;
    o["audioSampleRate"] = audioSampleRate;
    o["allAudioTracks"] = allAudioTracks;
    o["keepSubtitles"] = keepSubtitles;
    o["trimStartEnabled"] = trimStartEnabled;
    o["trimStart"] = trimStart;
    o["trimEndEnabled"] = trimEndEnabled;
    o["trimEnd"] = trimEnd;
    o["stripMetadata"] = stripMetadata;
    o["extraArgs"] = extraArgs;
    return o;
}

ConvertSettings ConvertSettings::fromJson(const QJsonObject& o)
{
    const ConvertSettings d;
    ConvertSettings s;
    s.container = o.value("container").toString(d.container);
    s.videoEncoder = o.value("videoEncoder").toString(d.videoEncoder);
    s.constantQuality = o.value("constantQuality").toBool(d.constantQuality);
    s.videoQuality = o.value("videoQuality").toInt(d.videoQuality);
    s.videoBitrateKbps = o.value("videoBitrateKbps").toInt(d.videoBitrateKbps);
    s.videoOption = o.value("videoOption").toString(d.videoOption);
    s.maxHeight = o.value("maxHeight").toInt(d.maxHeight);
    s.frameRate = o.value("frameRate").toString(d.frameRate);
    s.bitDepth = o.value("bitDepth").toInt(d.bitDepth);
    s.audioEncoder = o.value("audioEncoder").toString(d.audioEncoder);
    s.audioBitrateKbps = o.value("audioBitrateKbps").toInt(d.audioBitrateKbps);
    s.audioChannels = o.value("audioChannels").toInt(d.audioChannels);
    s.audioSampleRate = o.value("audioSampleRate").toInt(d.audioSampleRate);
    s.allAudioTracks = o.value("allAudioTracks").toBool(d.allAudioTracks);
    s.keepSubtitles = o.value("keepSubtitles").toBool(d.keepSubtitles);
    s.trimStartEnabled = o.value("trimStartEnabled").toBool(d.trimStartEnabled);
    s.trimStart = o.value("trimStart").toDouble(d.trimStart);
    s.trimEndEnabled = o.value("trimEndEnabled").toBool(d.trimEndEnabled);
    s.trimEnd = o.value("trimEnd").toDouble(d.trimEnd);
    s.stripMetadata = o.value("stripMetadata").toBool(d.stripMetadata);
    s.extraArgs = o.value("extraArgs").toString(d.extraArgs);
    s.normalize();
    return s;
}
