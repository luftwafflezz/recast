#include "ui/widgets/cliprangewidget.h"

#include "core/timefmt.h"
#include "ui/widgets/framepreview.h"
#include "ui/widgets/rangeslider.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QTimeEdit>
#include <QVBoxLayout>

namespace {

// QTimeEdit works in times of day, so it cannot show 24 hours or more.
constexpr int kMaxEditMs = 24 * 3600 * 1000 - 1;

QTime toTime(double seconds)
{
    return QTime::fromMSecsSinceStartOfDay(qBound(0, qRound(seconds * 1000.0), kMaxEditMs));
}

double toSeconds(const QTime& time)
{
    return time.msecsSinceStartOfDay() / 1000.0;
}

} // namespace

ClipRangeWidget::ClipRangeWidget(Toolchain* toolchain, QWidget* parent)
    : QWidget(parent)
{
    m_startPreview = new FramePreview(toolchain, this);
    m_startPreview->setCaption(tr("Start"));
    m_endPreview = new FramePreview(toolchain, this);
    m_endPreview->setCaption(tr("End"));

    m_slider = new RangeSlider(this);
    m_slider->setObjectName(QStringLiteral("rangeSlider"));
    m_slider->setToolTip(tr("Drag the handles to choose the part to keep.\n"
                            "Arrow keys move the highlighted handle; Space switches handles."));

    m_startEdit = new QTimeEdit(this);
    m_startEdit->setObjectName(QStringLiteral("startTimeEdit"));
    m_startEdit->setDisplayFormat(QStringLiteral("HH:mm:ss.zzz"));
    m_endEdit = new QTimeEdit(this);
    m_endEdit->setObjectName(QStringLiteral("endTimeEdit"));
    m_endEdit->setDisplayFormat(QStringLiteral("HH:mm:ss.zzz"));

    auto* startLabel = new QLabel(tr("&Start:"), this);
    startLabel->setBuddy(m_startEdit);
    auto* endLabel = new QLabel(tr("&End:"), this);
    endLabel->setBuddy(m_endEdit);
    m_lengthLabel = new QLabel(this);
    m_lengthLabel->setObjectName(QStringLiteral("lengthLabel"));

    auto* previews = new QHBoxLayout;
    previews->setContentsMargins(0, 0, 0, 0);
    previews->addWidget(m_startPreview, 1);
    previews->addWidget(m_endPreview, 1);

    auto* times = new QHBoxLayout;
    times->setContentsMargins(0, 0, 0, 0);
    times->addWidget(startLabel);
    times->addWidget(m_startEdit);
    times->addSpacing(12);
    times->addWidget(endLabel);
    times->addWidget(m_endEdit);
    times->addStretch(1);
    times->addWidget(m_lengthLabel);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addLayout(previews, 1);
    layout->addWidget(m_slider);
    layout->addLayout(times);

    connect(m_slider, &RangeSlider::rangeChanged, this, &ClipRangeWidget::onSliderChanged);
    connect(m_startEdit, &QTimeEdit::timeChanged, this, &ClipRangeWidget::onEditChanged);
    connect(m_endEdit, &QTimeEdit::timeChanged, this, &ClipRangeWidget::onEditChanged);
    connect(m_endPreview, &FramePreview::frameShown, this, [this](bool success) {
        // The picture often ends a little before the file does (the sound
        // runs longer). Look slightly earlier once before giving up.
        if (success || m_endRetried || !m_media.valid || m_shownEnd < 0.5)
            return;
        m_endRetried = true;
        if (const StreamInfo* video = m_media.primaryVideo())
            m_endPreview->showFrame({m_media.path, m_shownEnd - 0.5, 480, video->typeIndex, QString(), false});
    });

    clear();
}

void ClipRangeWidget::setDefaultLength(double seconds)
{
    m_defaultLength = qMax(0.0, seconds);
}

double ClipRangeWidget::frameDuration() const
{
    const StreamInfo* video = m_media.primaryVideo();
    return video && video->frameRate > 0 ? 1.0 / video->frameRate : 0.04;
}

void ClipRangeWidget::setControlsEnabled(bool enabled)
{
    m_slider->setEnabled(enabled);
    m_startEdit->setEnabled(enabled);
    m_endEdit->setEnabled(enabled);
}

void ClipRangeWidget::setMedia(const MediaInfo& media)
{
    if (!media.valid || media.duration <= 0) {
        clear();
        return;
    }
    m_media = media;
    setControlsEnabled(true);

    m_updating = true;
    m_slider->setMaximum(media.duration);
    m_slider->setMinimumSpan(qMin(0.1, media.duration));
    m_slider->setSingleStep(frameDuration());
    m_slider->setRange(0, m_defaultLength > 0 ? qMin(m_defaultLength, media.duration) : media.duration);
    m_startEdit->setTimeRange(toTime(0), toTime(media.duration));
    m_endEdit->setTimeRange(toTime(0), toTime(media.duration));
    m_updating = false;

    m_shownStart = -1;
    m_shownEnd = -1;
    syncEdits();
    updateLengthLabel();
    updatePreviews();
    emit rangeChanged();
}

void ClipRangeWidget::clear()
{
    m_media = MediaInfo();
    setControlsEnabled(false);
    m_updating = true;
    m_slider->setMaximum(0);
    m_startEdit->setTime(toTime(0));
    m_endEdit->setTime(toTime(0));
    m_updating = false;
    m_shownStart = -1;
    m_shownEnd = -1;
    m_lengthLabel->clear();
    m_startPreview->showMessage(tr("Choose a file to see it here"));
    m_endPreview->showMessage(tr("Choose a file to see it here"));
    emit rangeChanged();
}

void ClipRangeWidget::setRange(double start, double end)
{
    if (!m_media.valid)
        return;
    m_slider->setRange(start, end);   // clamps, and reports back through onSliderChanged()
}

double ClipRangeWidget::start() const
{
    return m_media.valid ? m_slider->lower() : 0.0;
}

double ClipRangeWidget::end() const
{
    return m_media.valid ? m_slider->upper() : 0.0;
}

void ClipRangeWidget::onSliderChanged()
{
    if (m_updating)
        return;
    syncEdits();
    updateLengthLabel();
    updatePreviews();
    emit rangeChanged();
}

void ClipRangeWidget::onEditChanged()
{
    if (m_updating || !m_media.valid)
        return;
    double start = toSeconds(m_startEdit->time());
    double end = toSeconds(m_endEdit->time());
    // The edits show milliseconds; keep the slider's exact value when the text still matches it.
    if (toTime(m_slider->lower()) == m_startEdit->time())
        start = m_slider->lower();
    if (toTime(m_slider->upper()) == m_endEdit->time())
        end = m_slider->upper();
    const double span = qMin(0.1, m_media.duration);
    if (sender() == m_startEdit)
        start = qMin(start, end - span);
    else
        end = qMax(end, start + span);
    m_slider->setRange(qMax(0.0, start), end);
    syncEdits();   // show the clamped values even if the slider did not move
}

void ClipRangeWidget::syncEdits()
{
    m_updating = true;
    m_startEdit->setTime(toTime(m_slider->lower()));
    m_endEdit->setTime(toTime(m_slider->upper()));
    m_updating = false;
}

void ClipRangeWidget::updateLengthLabel()
{
    m_lengthLabel->setText(tr("Length: %1").arg(TimeFmt::clock(m_slider->upper() - m_slider->lower(), true)));
}

void ClipRangeWidget::updatePreviews()
{
    const StreamInfo* video = m_media.primaryVideo();
    if (!video) {
        m_startPreview->showMessage(tr("No video (audio only)"));
        m_endPreview->showMessage(tr("No video (audio only)"));
        return;
    }
    const double start = m_slider->lower();
    // "End" shows the last frame inside the selection, and never looks past the end of the picture.
    const double pictureEnd = video->duration > 0 ? qMin(video->duration, m_media.duration) : m_media.duration;
    const double end = qMax(start, qMin(m_slider->upper(), pictureEnd) - frameDuration());

    if (start != m_shownStart) {
        m_shownStart = start;
        m_startPreview->showFrame({m_media.path, start, 480, video->typeIndex, QString(), false});
    }
    if (end != m_shownEnd) {
        m_shownEnd = end;
        m_endRetried = false;
        m_endPreview->showFrame({m_media.path, end, 480, video->typeIndex, QString(), false});
    }
}
