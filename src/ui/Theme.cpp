#include "Theme.h"

#include <QtWidgets>
#include <pxs/Theme.h>

void applyInterfacePalette(QApplication &app)
{
    // The palette and the style sheet of the checkable buttons, sections and captions come from pxs; this is MpOsc's own
    pxs::apply(app, pxs::graphite(), QStringLiteral(R"(
QToolButton#signalPin { background:@base; border:1px solid @border; border-radius:5px; padding:0; }
QToolButton#signalPin:hover, QToolButton#signalPin:focus { background:@light; border-color:@focus; }
QToolButton#signalPin:checked, QToolButton#signalPin:checked:hover,
QToolButton#signalPin:checked:focus, QToolButton#signalPin:checked:pressed { background:@fill; border-color:@text; }
QProgressBar#signalValue { background:@base; color:@text; border:1px solid @border; border-radius:4px; text-align:center; }
QProgressBar#signalValue::chunk { background:@fill; border-radius:3px; }
QProgressBar#signalValue:disabled { color:@muted; }
QProgressBar#signalValue::chunk:disabled { background:@alternate; }
)"));
}

QIcon signalPinIcon(bool pinned, const QColor &color)
{
    QPixmap icon(40, 40);
    icon.setDevicePixelRatio(2);
    icon.fill(Qt::transparent);
    QPainter painter(&icon);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(10, 10);
    painter.rotate(pinned ? 0 : 32);
    painter.setPen(QPen(color, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(pinned ? QBrush(color) : QBrush(Qt::NoBrush));
    QPainterPath head;
    head.moveTo(-4, -6);
    head.lineTo(4, -6);
    head.lineTo(3, -1);
    head.lineTo(5, 2);
    head.lineTo(-5, 2);
    head.lineTo(-3, -1);
    head.closeSubpath();
    painter.drawPath(head);
    painter.drawLine(QPointF(0, 2), QPointF(0, 7));
    painter.end();
    return QIcon(icon);
}
