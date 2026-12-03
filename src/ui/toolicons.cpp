#include "ui/toolicons.h"

#include <QApplication>
#include <QFont>
#include <QIconEngine>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPixmap>

namespace {

using ToolIcons::Tool;

// Draws on a 24×24 grid.
void draw(QPainter& painter, Tool tool, const QColor& color)
{
    QPen pen(color, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);

    switch (tool) {
    case Tool::Convert: {
        // Two arrows going opposite ways.
        painter.drawLine(QPointF(4, 8), QPointF(19, 8));
        painter.drawPolyline(QPolygonF({{15, 4}, {19, 8}, {15, 12}}));
        painter.drawLine(QPointF(20, 16), QPointF(5, 16));
        painter.drawPolyline(QPolygonF({{9, 12}, {5, 16}, {9, 20}}));
        break;
    }
    case Tool::Trim: {
        // Scissors, handles down.
        painter.drawEllipse(QPointF(6.5, 17.5), 3, 3);
        painter.drawEllipse(QPointF(17.5, 17.5), 3, 3);
        painter.drawLine(QPointF(8.4, 15.1), QPointF(18, 3.5));
        painter.drawLine(QPointF(15.6, 15.1), QPointF(6, 3.5));
        break;
    }
    case Tool::Gif: {
        // A frame with "GIF" in it.
        painter.drawRoundedRect(QRectF(2, 5, 20, 14), 2.5, 2.5);
        QFont font = QApplication::font();
        font.setBold(true);
        font.setPixelSize(8);
        painter.setFont(font);
        painter.drawText(QRectF(2, 5, 20, 14), Qt::AlignCenter, QStringLiteral("GIF"));
        break;
    }
    case Tool::ExtractAudio: {
        // Two beamed notes.
        painter.setBrush(color);
        for (const QPointF& head : {QPointF(6.5, 18), QPointF(16.5, 16)}) {
            painter.save();
            painter.translate(head);
            painter.rotate(-20);
            painter.drawEllipse(QPointF(0, 0), 3, 2.2);
            painter.restore();
        }
        painter.setBrush(Qt::NoBrush);
        painter.drawLine(QPointF(9.3, 17.2), QPointF(9.3, 6));
        painter.drawLine(QPointF(19.3, 15.2), QPointF(19.3, 4));
        pen.setWidthF(3);
        pen.setCapStyle(Qt::FlatCap);
        painter.setPen(pen);
        painter.drawLine(QPointF(9.3, 6), QPointF(19.3, 4));
        break;
    }
    case Tool::Merge: {
        // Two lines joining into one arrow.
        QPainterPath path;
        path.moveTo(3, 5);
        path.cubicTo(9, 5, 9, 12, 13, 12);
        path.moveTo(3, 19);
        path.cubicTo(9, 19, 9, 12, 13, 12);
        path.lineTo(20.5, 12);
        painter.drawPath(path);
        painter.drawPolyline(QPolygonF({{17, 8.5}, {20.5, 12}, {17, 15.5}}));
        break;
    }
    case Tool::Subtitles: {
        // A screen with two lines of text at the bottom.
        painter.drawRoundedRect(QRectF(2, 4, 20, 16), 2.5, 2.5);
        painter.drawLine(QPointF(6, 12.5), QPointF(18, 12.5));
        painter.drawLine(QPointF(8.5, 16), QPointF(15.5, 16));
        break;
    }
    }
}

class DrawnIconEngine : public QIconEngine {
public:
    explicit DrawnIconEngine(Tool tool)
        : m_tool(tool)
    {
    }

    void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State) override
    {
        // No widget is known here, so the application palette decides.
        const QPalette palette = QApplication::palette();
        const QColor color = palette.color(mode == QIcon::Disabled ? QPalette::Disabled : QPalette::Active,
                                           mode == QIcon::Selected ? QPalette::HighlightedText
                                                                   : QPalette::WindowText);
        const qreal side = qMin(rect.width(), rect.height());
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->translate(rect.x() + (rect.width() - side) / 2.0, rect.y() + (rect.height() - side) / 2.0);
        painter->scale(side / 24.0, side / 24.0);
        draw(*painter, m_tool, color);
        painter->restore();
    }

    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override
    {
        return scaledPixmap(size, mode, state, 1.0);
    }

    QPixmap scaledPixmap(const QSize& size, QIcon::Mode mode, QIcon::State state, qreal scale) override
    {
        QPixmap pixmap(size * scale);
        pixmap.setDevicePixelRatio(scale);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        paint(&painter, QRect(QPoint(0, 0), size), mode, state);
        return pixmap;
    }

    QIconEngine* clone() const override { return new DrawnIconEngine(m_tool); }
    QString key() const override { return QStringLiteral("RecastToolIcon"); }

private:
    Tool m_tool;
};

} // namespace

namespace ToolIcons {

QIcon icon(Tool tool)
{
    return QIcon(new DrawnIconEngine(tool));
}

} // namespace ToolIcons
