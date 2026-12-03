#include "core/subtitletext.h"

#include <QCoreApplication>
#include <QFile>
#include <QStringDecoder>

namespace SubtitleText {

bool readableAsIs(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return true;
    const QByteArray data = file.readAll();
    if (data.startsWith("\xEF\xBB\xBF") || data.startsWith("\xFF\xFE") || data.startsWith("\xFE\xFF"))
        return true;
    // Stateless: a multi-byte character cut off at the end of the file is an error too.
    QStringDecoder decoder(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    const QString text = decoder.decode(data);
    return !decoder.hasError();
}

const QList<QPair<QString, QString>>& legacyEncodings()
{
    static const QList<QPair<QString, QString>> list = {
        {"CP1252", QCoreApplication::translate("SubtitleText", "Western (Windows-1252)")},
        {"CP1250", QCoreApplication::translate("SubtitleText", "Central European (Windows-1250)")},
        {"CP1251", QCoreApplication::translate("SubtitleText", "Cyrillic (Windows-1251)")},
        {"CP1253", QCoreApplication::translate("SubtitleText", "Greek (Windows-1253)")},
        {"CP1254", QCoreApplication::translate("SubtitleText", "Turkish (Windows-1254)")},
        {"CP1255", QCoreApplication::translate("SubtitleText", "Hebrew (Windows-1255)")},
        {"CP1256", QCoreApplication::translate("SubtitleText", "Arabic (Windows-1256)")},
        {"CP1257", QCoreApplication::translate("SubtitleText", "Baltic (Windows-1257)")},
        {"CP1258", QCoreApplication::translate("SubtitleText", "Vietnamese (Windows-1258)")},
        {"SHIFT_JIS", QCoreApplication::translate("SubtitleText", "Japanese (Shift-JIS)")},
        {"GB18030", QCoreApplication::translate("SubtitleText", "Chinese (GB18030)")},
        {"BIG5", QCoreApplication::translate("SubtitleText", "Chinese (Big5)")},
        {"EUC-KR", QCoreApplication::translate("SubtitleText", "Korean (EUC-KR)")},
    };
    return list;
}

} // namespace SubtitleText
