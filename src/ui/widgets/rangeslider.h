#pragma once

#include <QWidget>

// A horizontal slider with two handles that select a span of time, used to
// pick the start and end of a clip. Values are seconds from 0 to maximum().
// Drawn with palette colours only, so it follows light and dark themes.
class RangeSlider : public QWidget {
    Q_OBJECT
public:
    explicit RangeSlider(QWidget* parent = nullptr);

    void setMaximum(double maximum);     // the range is 0..maximum
    double maximum() const { return m_maximum; }
    // The handles are never closer together than this.
    void setMinimumSpan(double span);
    // Keyboard step for the arrow keys (Shift multiplies it by ten).
    void setSingleStep(double step);

    // Clamps to the valid range and emits rangeChanged() if anything changed.
    void setRange(double lower, double upper);
    double lower() const { return m_lower; }
    double upper() const { return m_upper; }

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    // Emitted for every change, including each step of a drag.
    void rangeChanged(double lower, double upper);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    // Either: pressed where both handles sit on top of each other; the first
    // movement decides which one is dragged.
    enum class Handle { None, Lower, Upper, Either };

    bool isInert() const { return m_maximum <= 0; }
    double grooveLeft() const;
    double grooveWidth() const;
    double positionOf(double value) const;
    double valueAt(double x) const;
    void moveHandle(Handle handle, double value);
    void setValues(double lower, double upper);

    double m_maximum = 1.0;
    double m_lower = 0.0;
    double m_upper = 1.0;
    double m_minimumSpan = 0.0;
    double m_singleStep = 0.1;
    Handle m_dragging = Handle::None;
    Handle m_active = Handle::Lower;   // the handle the keyboard moves
    double m_pressX = 0;
    double m_dragOffset = 0;           // pointer position minus handle centre, kept during a drag
};
