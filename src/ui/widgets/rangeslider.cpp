#include "ui/widgets/rangeslider.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>

#include <cmath>

namespace {
constexpr double kHandleWidth = 12;
constexpr double kHandleHeight = 22;
constexpr double kGrooveHeight = 6;
constexpr int kHeight = 30;
}

RangeSlider::RangeSlider(QWidget* parent)
    : QWidget(parent)
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setFocusPolicy(Qt::StrongFocus);
}

QSize RangeSlider::sizeHint() const
{
    return QSize(240, kHeight);
}

QSize RangeSlider::minimumSizeHint() const
{
    return QSize(80, kHeight);
}

double RangeSlider::grooveLeft() const
{
    return kHandleWidth / 2.0;
}

double RangeSlider::grooveWidth() const
{
    return qMax(1.0, width() - kHandleWidth);
}

double RangeSlider::positionOf(double value) const
{
    if (isInert())
        return grooveLeft();
    return grooveLeft() + grooveWidth() * (value / m_maximum);
}

double RangeSlider::valueAt(double x) const
{
    if (isInert())
        return 0;
    return qBound(0.0, (x - grooveLeft()) / grooveWidth(), 1.0) * m_maximum;
}

void RangeSlider::setValues(double lower, double upper)
{
    const double span = qMin(m_minimumSpan, m_maximum);
    lower = qMax(0.0, qMin(lower, m_maximum - span));
    upper = qMin(m_maximum, qMax(upper, lower + span));
    if (lower == m_lower && upper == m_upper)
        return;
    m_lower = lower;
    m_upper = upper;
    update();
    emit rangeChanged(m_lower, m_upper);
}

void RangeSlider::setMaximum(double maximum)
{
    m_maximum = qMax(0.0, maximum);
    setValues(m_lower, m_upper);
    update();
}

void RangeSlider::setMinimumSpan(double span)
{
    m_minimumSpan = qMax(0.0, span);
    setValues(m_lower, m_upper);
}

void RangeSlider::setSingleStep(double step)
{
    m_singleStep = qMax(0.001, step);
}

void RangeSlider::setRange(double lower, double upper)
{
    if (upper < lower)
        std::swap(lower, upper);
    setValues(lower, upper);
}

void RangeSlider::moveHandle(Handle handle, double value)
{
    const double span = qMin(m_minimumSpan, m_maximum);
    if (handle == Handle::Lower)
        setValues(qMax(0.0, qMin(value, m_upper - span)), m_upper);
    else if (handle == Handle::Upper)
        setValues(m_lower, qMin(m_maximum, qMax(value, m_lower + span)));
}

void RangeSlider::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton || isInert()) {
        QWidget::mousePressEvent(event);
        return;
    }
    const double x = event->position().x();
    const double lowerX = positionOf(m_lower);
    const double upperX = positionOf(m_upper);
    const double toLower = std::abs(x - lowerX);
    const double toUpper = std::abs(x - upperX);
    m_pressX = x;

    if (std::abs(upperX - lowerX) < 1.0 && toLower <= kHandleWidth) {
        // Both handles under the pointer: the first movement picks one.
        m_dragging = Handle::Either;
        m_dragOffset = 0;
    } else if (toLower <= kHandleWidth && toLower <= toUpper) {
        m_dragging = Handle::Lower;
        m_dragOffset = x - lowerX;
    } else if (toUpper <= kHandleWidth) {
        m_dragging = Handle::Upper;
        m_dragOffset = x - upperX;
    } else {
        // A click on the groove brings the nearer handle there and keeps dragging it.
        m_dragging = toLower <= toUpper ? Handle::Lower : Handle::Upper;
        m_dragOffset = 0;
        moveHandle(m_dragging, valueAt(x));
    }
    if (m_dragging == Handle::Lower || m_dragging == Handle::Upper)
        m_active = m_dragging;
    update();
}

void RangeSlider::mouseMoveEvent(QMouseEvent* event)
{
    if (m_dragging == Handle::None)
        return;
    const double x = event->position().x();
    if (m_dragging == Handle::Either) {
        if (std::abs(x - m_pressX) < 2.0)
            return;
        m_dragging = x < m_pressX ? Handle::Lower : Handle::Upper;
        m_active = m_dragging;
        m_dragOffset = 0;
    }
    moveHandle(m_dragging, valueAt(x - m_dragOffset));
}

void RangeSlider::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        m_dragging = Handle::None;
        update();
    }
}

void RangeSlider::keyPressEvent(QKeyEvent* event)
{
    if (isInert()) {
        QWidget::keyPressEvent(event);
        return;
    }
    const Handle handle = m_active == Handle::Upper ? Handle::Upper : Handle::Lower;
    const double value = handle == Handle::Lower ? m_lower : m_upper;
    const double step = m_singleStep * (event->modifiers().testFlag(Qt::ShiftModifier) ? 10 : 1);

    switch (event->key()) {
    case Qt::Key_Left:
    case Qt::Key_Down:
        moveHandle(handle, value - step);
        break;
    case Qt::Key_Right:
    case Qt::Key_Up:
        moveHandle(handle, value + step);
        break;
    case Qt::Key_Home:
        moveHandle(handle, 0);
        break;
    case Qt::Key_End:
        moveHandle(handle, m_maximum);
        break;
    case Qt::Key_Space:
        // Tab must keep moving focus between widgets, so Space switches handles.
        m_active = handle == Handle::Lower ? Handle::Upper : Handle::Lower;
        update();
        break;
    default:
        QWidget::keyPressEvent(event);
        return;
    }
    event->accept();
}

void RangeSlider::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    const QPalette::ColorGroup group = isEnabled() ? QPalette::Active : QPalette::Disabled;
    // Derived from the text colour so the slider reads on light and dark themes alike.
    QColor grooveColor = palette().color(group, QPalette::WindowText);
    grooveColor.setAlphaF(0.22f);
    QColor outlineColor = palette().color(group, QPalette::WindowText);
    outlineColor.setAlphaF(0.55f);

    const double centre = height() / 2.0;
    const QRectF groove(grooveLeft(), centre - kGrooveHeight / 2.0, grooveWidth(), kGrooveHeight);
    painter.setPen(Qt::NoPen);
    painter.setBrush(grooveColor);
    painter.drawRoundedRect(groove, 3, 3);
    if (isInert())
        return;

    const double lowerX = positionOf(m_lower);
    const double upperX = positionOf(m_upper);
    if (isEnabled()) {
        painter.setBrush(palette().color(group, QPalette::Highlight));
        painter.drawRoundedRect(QRectF(lowerX, groove.top(), qMax(0.0, upperX - lowerX), groove.height()), 3, 3);
    }

    auto drawHandle = [&](double x, bool active) {
        const QRectF handle(x - kHandleWidth / 2.0 + 0.5, centre - kHandleHeight / 2.0 + 0.5,
                            kHandleWidth - 1, kHandleHeight - 1);
        const bool focused = active && hasFocus() && isEnabled();
        painter.setPen(focused ? QPen(palette().color(group, QPalette::Highlight), 2) : QPen(outlineColor, 1));
        painter.setBrush(palette().color(group, QPalette::Button));
        painter.drawRoundedRect(handle, 3, 3);
    };
    drawHandle(lowerX, m_active != Handle::Upper);
    drawHandle(upperX, m_active == Handle::Upper);
}
