#include "ui/widgets/framepreview.h"

#include <QPainter>

FramePreview::FramePreview(Toolchain* toolchain, QWidget* parent)
    : QWidget(parent)
    , m_grabber(new FrameGrabber(toolchain, this))
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setAttribute(Qt::WA_OpaquePaintEvent);

    connect(m_grabber, &FrameGrabber::frameReady, this, [this](const QImage& image) {
        m_image = image;
        m_scaled = QPixmap();
        m_message.clear();
        m_loading = false;
        update();
        emit frameShown(true);
    });
    connect(m_grabber, &FrameGrabber::failed, this, [this] {
        // A stale picture would misrepresent the position, so drop it.
        m_image = QImage();
        m_scaled = QPixmap();
        m_message = tr("No picture at this position");
        m_loading = false;
        update();
        emit frameShown(false);
    });
}

void FramePreview::setCaption(const QString& caption)
{
    m_caption = caption;
    update();
}

void FramePreview::showFrame(const FrameGrabber::Request& request)
{
    m_message.clear();
    m_loading = true;
    m_grabber->request(request);
    update();
}

void FramePreview::showMessage(const QString& message)
{
    m_grabber->cancel();
    m_image = QImage();
    m_scaled = QPixmap();
    m_message = message;
    m_loading = false;
    update();
}

QSize FramePreview::sizeHint() const
{
    return QSize(320, 180);
}

QSize FramePreview::minimumSizeHint() const
{
    return QSize(160, 90);
}

void FramePreview::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    // Black letterbox: the one place a fixed colour is right, as in any video player.
    painter.fillRect(rect(), Qt::black);

    if (!m_image.isNull()) {
        const QSize target = m_image.size().scaled(size(), Qt::KeepAspectRatio);
        const qreal ratio = devicePixelRatioF();
        const QSize pixels = target * ratio;
        if (m_scaled.isNull() || m_scaled.size() != pixels) {
            m_scaled = QPixmap::fromImage(m_image.scaled(pixels, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
            m_scaled.setDevicePixelRatio(ratio);
        }
        painter.drawPixmap(QPointF((width() - target.width()) / 2.0, (height() - target.height()) / 2.0), m_scaled);
    } else {
        painter.setPen(QColor(200, 200, 200));
        painter.drawText(rect().adjusted(8, 8, -8, -8), Qt::AlignCenter | Qt::TextWordWrap,
                         m_loading ? tr("Loading…") : m_message);
    }

    if (!m_caption.isEmpty()) {
        QFont captionFont = font();
        captionFont.setBold(true);
        painter.setFont(captionFont);
        const QFontMetrics metrics(captionFont);
        const QRect pill(8, 8, metrics.horizontalAdvance(m_caption) + 14, metrics.height() + 6);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0, 0, 0, 160));
        painter.drawRoundedRect(pill, 4, 4);
        painter.setPen(Qt::white);
        painter.drawText(pill, Qt::AlignCenter, m_caption);
    }
}
