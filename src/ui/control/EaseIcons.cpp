#include "ui/control/EaseIcons.h"

#include "aero/icons.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>

namespace ControlPanel {

namespace EaseIcons {

namespace {

// Draws on a grid of 32 by 32, whatever the size
template <typename Draw>
QPixmap paint(int size, qreal ratio, Draw draw)
{
    QPixmap picture(QSize(size, size) * ratio);
    picture.setDevicePixelRatio(ratio);
    picture.fill(Qt::transparent);
    QPainter painter(&picture);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.scale(size / 32.0, size / 32.0);
    draw(painter);
    return picture;
}

void drawIcon(QPainter &painter, const QRectF &rect, const QIcon &icon)
{
    // At twice the size, so it stays sharp on a scaled screen
    const QPixmap picture = icon.pixmap(QSize(64, 64));
    painter.drawPixmap(rect, picture, QRectF(picture.rect()));
}

} // namespace

QPixmap magnifier(int size, qreal ratio)
{
    return paint(size, ratio, [](QPainter &painter) {
        drawIcon(painter, QRectF(0, 1, 32, 32),
                 Aero::themeIcon({"application-x-executable", "exec"}));

        // The handle first, as the glass is over its end
        painter.setPen(QPen(QColor(0x8A, 0x56, 0x36), 4, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(QPointF(17.5, 24), QPointF(21.5, 29));
        QRadialGradient glass(QPointF(8, 14), 13);
        glass.setColorAt(0, QColor(0xF2, 0xFC, 0xFF, 235));
        glass.setColorAt(1, QColor(0x9F, 0xD0, 0xDC, 225));
        painter.setBrush(glass);
        painter.setPen(QPen(QColor(0x82, 0x97, 0xA1), 1.6));
        painter.drawEllipse(QPointF(11, 17), 9, 9);
    });
}

QPixmap contrast(int size, qreal ratio)
{
    return paint(size, ratio, [](QPainter &painter) {
        painter.setRenderHint(QPainter::Antialiasing, false);
        QLinearGradient dark(0, 0, 0, 21);
        dark.setColorAt(0, QColor(0x33, 0x33, 0x33));
        dark.setColorAt(1, QColor(0x55, 0x55, 0x55));
        painter.fillRect(QRectF(0, 0, 21, 21), dark);
        painter.fillRect(QRectF(10, 10, 22, 22), QColor(0xB4, 0xB4, 0xB4));
        painter.fillRect(QRectF(11.4, 11.4, 19.2, 19.2), Qt::white);
    });
}

QPixmap bulb(int size, qreal ratio)
{
    return paint(size, ratio, [](QPainter &painter) {
        QPainterPath glass;
        glass.moveTo(12, 24);
        glass.cubicTo(12, 18, 6, 17, 6, 10);
        glass.cubicTo(6, 3.5, 10.5, 0.8, 16, 0.8);
        glass.cubicTo(21.5, 0.8, 26, 3.5, 26, 10);
        glass.cubicTo(26, 17, 20, 18, 20, 24);
        glass.closeSubpath();
        QRadialGradient light(QPointF(12, 7), 18);
        light.setColorAt(0, QColor(0xFF, 0xFD, 0xF0));
        light.setColorAt(0.5, QColor(0xF8, 0xDC, 0x78));
        light.setColorAt(1, QColor(0xF2, 0xCF, 0x62));
        painter.setBrush(light);
        painter.setPen(QPen(QColor(0xB8, 0x97, 0x4A), 1.6));
        painter.drawPath(glass);

        // The metal it is screwed in with
        painter.setPen(Qt::NoPen);
        QLinearGradient metal(12, 0, 20, 0);
        metal.setColorAt(0, QColor(0x5B, 0x70, 0x7A));
        metal.setColorAt(0.4, QColor(0xB4, 0xC6, 0xCE));
        metal.setColorAt(1, QColor(0x62, 0x76, 0x80));
        painter.setBrush(metal);
        painter.drawRect(QRectF(12, 24, 8, 5.4));
        painter.setBrush(QColor(0x57, 0x6B, 0x75));
        painter.drawRect(QRectF(14, 29.4, 4, 2));
    });
}

QPixmap bubble(int size, qreal ratio)
{
    return paint(size, ratio, [](QPainter &painter) {
        QPainterPath oval;
        oval.addEllipse(QRectF(2, 4.5, 28.5, 18));
        QPainterPath tail;
        tail.moveTo(13, 20);
        tail.lineTo(19, 27);
        tail.lineTo(20, 20);
        tail.closeSubpath();
        const QPainterPath shape = oval.united(tail);

        QLinearGradient cream(QPointF(5, 5), QPointF(20, 25));
        cream.setColorAt(0, QColor(0xFF, 0xF8, 0xE8));
        cream.setColorAt(0.5, QColor(0xFF, 0xD9, 0x82));
        cream.setColorAt(1, QColor(0xFF, 0xF3, 0xA8));
        painter.setBrush(cream);
        painter.setPen(QPen(QColor(0xB5, 0xA8, 0x88), 1));
        painter.drawPath(shape);
    });
}

QPixmap speaker(int size, qreal ratio)
{
    return paint(size, ratio, [](QPainter &painter) {
        drawIcon(painter, QRectF(3, 0, 32, 32),
                 Aero::themeIcon({"user-info", "kuser", "user-identity"}));

        // The microphone in front of the mouth, and what is said into it
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QColor(0xC4, 0xCC, 0xD4), 1.3, Qt::SolidLine, Qt::RoundCap));
        QPainterPath arm;
        arm.moveTo(20, 9);
        arm.quadTo(18, 15, 11, 15);
        painter.drawPath(arm);
        painter.setBrush(QColor(0xE8, 0xEC, 0xF0));
        painter.setPen(QPen(QColor(0x8D, 0x99, 0xA5), 0.8));
        painter.drawEllipse(QPointF(20, 9), 2, 2.4);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QColor(0xF0, 0x8A, 0x3C), 1.2, Qt::SolidLine, Qt::RoundCap));
        for (const qreal radius : { 2.5, 5.0 }) {
            const QRectF circle(9 - radius, 15 - radius, 2 * radius, 2 * radius);
            painter.drawArc(circle, 140 * 16, 80 * 16);
        }
    });
}

QPixmap reader(int size, qreal ratio)
{
    return paint(size, ratio, [](QPainter &painter) {
        // The board stands behind, turned a little
        const QPolygonF board({ { 14, 1 }, { 31, 2.4 }, { 31, 22.5 }, { 14, 21 } });
        QLinearGradient green(QPointF(14, 2), QPointF(30, 22));
        green.setColorAt(0, QColor(0xB4, 0xF0, 0xA8));
        green.setColorAt(1, QColor(0x2E, 0x9E, 0x1C));
        painter.setBrush(green);
        painter.setPen(QPen(QColor(0x1D, 0x7A, 0x18), 1.2));
        painter.drawPolygon(board);
        drawIcon(painter, QRectF(-5, 0, 32, 32),
                 Aero::themeIcon({"user-info", "kuser", "user-identity"}));
    });
}

} // namespace EaseIcons

} // namespace ControlPanel
