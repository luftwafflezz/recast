#include "ui/uiutil.h"

#include <QApplication>
#include <QDesktopServices>
#include <QDirIterator>
#include <QFileInfo>
#include <QFontDatabase>
#include <QLabel>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QtMath>
#include <QUrl>

#include <algorithm>
#include <cmath>

namespace {

const QStringList& videoExtensions()
{
    static const QStringList list = {
        "mp4", "m4v", "mkv", "mov", "webm", "avi", "wmv", "flv", "mpg", "mpeg", "m2v", "ts",
        "m2ts", "mts", "vob", "3gp", "3g2", "ogv", "mxf", "divx", "f4v", "asf", "gif",
    };
    return list;
}

const QStringList& audioExtensions()
{
    static const QStringList list = {
        "mp3", "m4a", "aac", "flac", "wav", "ogg", "oga", "opus", "wma", "ac3", "eac3", "dts",
        "mka", "aiff", "aif", "ape", "wv", "mp2", "amr",
    };
    return list;
}

class LineFitter : public QObject {
public:
    LineFitter(QPlainTextEdit* edit, int lines)
        : QObject(edit)
        , m_edit(edit)
        , m_lines(lines)
    {
        edit->installEventFilter(this);
        apply();
    }

    bool eventFilter(QObject* watched, QEvent* event) override
    {
        // A new style changes the frame after the filter has seen StyleChange
        // or Polish; the frame change itself arrives as ContentsRectChange.
        switch (event->type()) {
        case QEvent::FontChange:
        case QEvent::StyleChange:
        case QEvent::ContentsRectChange:
            apply();
            break;
        default:
            break;
        }
        return QObject::eventFilter(watched, event);
    }

private:
    void apply()
    {
        // Text lines are laid out at the font's line spacing rounded up, below
        // the document's top margin. The bottom margin is left out: the next
        // line would show through it.
        const int lineHeight = qCeil(QFontMetricsF(m_edit->font()).lineSpacing());
        const QMargins frame = m_edit->contentsMargins();
        m_edit->setFixedHeight(m_lines * lineHeight + qCeil(m_edit->document()->documentMargin()) + frame.top()
                               + frame.bottom());
    }

    QPlainTextEdit* m_edit;
    int m_lines;
};

// Keeps a widget's text colour at hintColor() of the palette it inherits.
class HintColorKeeper : public QObject {
public:
    HintColorKeeper(QWidget* widget, QPalette::ColorRole background)
        : QObject(widget)
        , m_widget(widget)
        , m_background(background)
    {
        widget->installEventFilter(this);
        apply();
    }

    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::PaletteChange)
            apply();   // our own setPalette() comes back here, and then changes nothing
        return QObject::eventFilter(watched, event);
    }

private:
    void apply()
    {
        // The inherited palette: the widget's own has the hint colour in it.
        const QWidget* parent = m_widget->parentWidget();
        const QPalette inherited = parent ? parent->palette() : QApplication::palette(m_widget);
        QPalette palette = m_widget->palette();
        bool changed = false;
        for (const QPalette::ColorGroup group : {QPalette::Active, QPalette::Inactive, QPalette::Disabled}) {
            QPalette source = inherited;
            source.setColor(group, m_background, palette.color(group, m_background));
            const QColor color = UiUtil::hintColor(source, group, m_background);
            if (palette.color(group, m_widget->foregroundRole()) != color) {
                palette.setColor(group, m_widget->foregroundRole(), color);
                changed = true;
            }
        }
        if (changed)
            m_widget->setPalette(palette);
    }

    QWidget* m_widget;
    QPalette::ColorRole m_background;
};

QString patterns(const QStringList& extensions)
{
    QStringList globs;
    for (const QString& extension : extensions)
        globs << QStringLiteral("*.") + extension;
    return globs.join(QLatin1Char(' '));
}

} // namespace

namespace UiUtil {

QIcon themeIcon(const QStringList& names, QStyle::StandardPixmap fallback)
{
    for (const QString& name : names) {
        if (QIcon::hasThemeIcon(name))
            return QIcon::fromTheme(name);
    }
    return QApplication::style()->standardIcon(fallback);
}

QIcon themeIcon(const QStringList& names, const QIcon& fallback)
{
    for (const QString& name : names) {
        if (QIcon::hasThemeIcon(name))
            return QIcon::fromTheme(name);
    }
    return fallback;
}

QString mediaFilter()
{
    return QObject::tr("Media files (%1 %2);;Video (%1);;Audio (%2);;All files (*)")
        .arg(patterns(videoExtensions()), patterns(audioExtensions()));
}

QString subtitleFilter()
{
    return QObject::tr("Subtitles (*.srt *.ass *.ssa *.vtt);;All files (*)");
}

bool looksLikeMedia(const QString& path)
{
    const QString extension = QFileInfo(path).suffix().toLower();
    return videoExtensions().contains(extension) || audioExtensions().contains(extension);
}

QStringList expandFolders(const QStringList& paths)
{
    QStringList result;
    for (const QString& path : paths) {
        const QFileInfo info(path);
        if (!info.isDir()) {
            result << info.absoluteFilePath();
            continue;
        }
        QStringList inside;
        QDirIterator it(info.absoluteFilePath(), QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString file = it.next();
            if (looksLikeMedia(file))
                inside << file;
        }
        std::sort(inside.begin(), inside.end(), [](const QString& a, const QString& b) {
            return a.localeAwareCompare(b) < 0;
        });
        result << inside;
    }
    return result;
}

bool hasLocalFiles(const QMimeData* mimeData)
{
    if (!mimeData || !mimeData->hasUrls())
        return false;
    const QList<QUrl> urls = mimeData->urls();
    return std::any_of(urls.begin(), urls.end(), [](const QUrl& url) { return url.isLocalFile(); });
}

QStringList droppedPaths(const QMimeData* mimeData)
{
    QStringList paths;
    if (!mimeData || !mimeData->hasUrls())
        return paths;
    for (const QUrl& url : mimeData->urls()) {
        if (url.isLocalFile())
            paths << url.toLocalFile();
    }
    return expandFolders(paths);
}

QFont monospaceFont()
{
    return QFontDatabase::systemFont(QFontDatabase::FixedFont);
}

void styleAsHint(QLabel* label)
{
    QFont font = label->font();
    if (font.pointSizeF() > 0)
        font.setPointSizeF(font.pointSizeF() * 0.92);
    label->setFont(font);
    useHintColor(label);
}

double contrastRatio(const QColor& a, const QColor& b)
{
    const auto luminance = [](const QColor& color) {
        const auto linear = [](float c) {
            return c <= 0.04045f ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
        };
        const QColor rgb = color.toRgb();
        return 0.2126 * linear(rgb.redF()) + 0.7152 * linear(rgb.greenF()) + 0.0722 * linear(rgb.blueF());
    };
    const double la = luminance(a);
    const double lb = luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

QColor hintColor(const QPalette& palette, QPalette::ColorGroup group, QPalette::ColorRole background)
{
    // Not the theme's PlaceholderText: themes make it deliberately faint
    // (about 4:1), too little for the small text hints are drawn in.
    const QColor back = palette.color(group, background);
    const QColor text = palette.color(group, background == QPalette::Base ? QPalette::Text : QPalette::WindowText);
    constexpr double kMinimumContrast = 4.5;
    // At most 40% of the way to the background; less where that would be too faint.
    for (int percent = 40; percent > 0; percent -= 2) {
        const double t = percent / 100.0;
        const QColor mixed = QColor::fromRgbF(float(text.redF() * (1 - t) + back.redF() * t),
                                              float(text.greenF() * (1 - t) + back.greenF() * t),
                                              float(text.blueF() * (1 - t) + back.blueF() * t));
        if (contrastRatio(mixed, back) >= kMinimumContrast)
            return mixed.toRgb();
    }
    return text;
}

void useHintColor(QWidget* widget, QPalette::ColorRole background)
{
    new HintColorKeeper(widget, background);
}

QLabel* hintLabel(const QString& text, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    label->setWordWrap(true);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    styleAsHint(label);
    return label;
}

void fitToLines(QPlainTextEdit* edit, int lines)
{
    new LineFitter(edit, lines);
}

void showInFolder(const QString& filePath)
{
    const QFileInfo info(filePath);
    const QString folder = info.isDir() ? info.absoluteFilePath() : info.absolutePath();
    QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
}

} // namespace UiUtil
