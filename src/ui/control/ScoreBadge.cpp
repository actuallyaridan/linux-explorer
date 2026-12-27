#include "ui/control/ScoreBadge.h"

#include <QFont>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>

namespace ControlPanel {

namespace {

// Everything below is measured on Win7's badge, which is this size
const int Side = 78;
const int Corner = 12;

// Win7's small badge is the large one shrunk, with more blue on the right
const int SmallWidth = 32;
const int SmallHeight = 24;

// The four panes, cut off by the badge's left and bottom edges
QPainterPath windowPanes()
{
    QPainterPath panes;

    // Top left
    panes.moveTo(-1, 18.5);
    panes.cubicTo(9, 13.5, 21, 13.5, 33, 20.5);
    panes.lineTo(25, 50);
    panes.cubicTo(17, 45.5, 8, 44, -1, 45.5);
    panes.closeSubpath();

    // Top right
    panes.moveTo(37.5, 24);
    panes.cubicTo(47, 30.5, 58, 31, 71.5, 26);
    panes.lineTo(63, 56.5);
    panes.cubicTo(51, 61.5, 40, 60.5, 30, 54);
    panes.closeSubpath();

    // Bottom left
    panes.moveTo(-1, 50.5);
    panes.cubicTo(7, 48.5, 15, 50, 23, 55);
    panes.lineTo(17, Side + 1);
    panes.lineTo(-1, Side + 1);
    panes.closeSubpath();

    // Bottom right
    panes.moveTo(28, 59.5);
    panes.cubicTo(38, 66, 50, 66.5, 61.5, 61);
    panes.lineTo(56.5, Side + 1);
    panes.lineTo(22, Side + 1);
    panes.closeSubpath();

    return panes;
}

} // namespace

ScoreBadge::ScoreBadge(QWidget *parent, Size size)
    : QWidget(parent)
    , m_text(QStringLiteral("-"))
    , m_size(size)
{
    if (size == Size::Small)
        setFixedSize(SmallWidth, SmallHeight);
    else
        setFixedSize(Side, Side);
}

void ScoreBadge::setText(const QString &text)
{
    m_text = text;
    setAccessibleName(text);
    update();
}

void ScoreBadge::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    // Everything is drawn at the large badge's height, and scaled to this one's
    const bool small = m_size == Size::Small;
    const double scale = double(height()) / Side;
    const double wide = width() / scale;
    painter.scale(scale, scale);

    QPainterPath shape;
    shape.addRoundedRect(QRectF(0, 0, wide, Side), Corner, Corner);

    // The blue, dark at the top and glowing from the bottom
    QRadialGradient blue(QPointF(38, 84), 82);
    blue.setColorAt(0.00, QColor(0x55, 0xC0, 0xED));
    blue.setColorAt(0.25, QColor(0x68, 0xC0, 0xEC));
    blue.setColorAt(0.52, QColor(0x3E, 0x96, 0xCF));
    blue.setColorAt(0.76, QColor(0x07, 0x6D, 0xA8));
    blue.setColorAt(1.00, QColor(0x00, 0x4A, 0x7A));
    painter.fillPath(shape, blue);

    // The panes, pale blue and almost white over the glow
    painter.save();
    painter.setClipPath(shape);
    const QPainterPath panes = windowPanes();
    QLinearGradient paneBlue(0, 14, 0, Side);
    paneBlue.setColorAt(0.0, QColor(0x80, 0x9E, 0xC7));
    paneBlue.setColorAt(0.5, QColor(0x95, 0xB7, 0xDC));
    paneBlue.setColorAt(1.0, QColor(0xA8, 0xCE, 0xED));
    painter.fillPath(panes, paneBlue);
    QRadialGradient paneGlow(QPointF(40, 74), 32);
    paneGlow.setColorAt(0.0, QColor(0xC6, 0xEE, 0xFD, 0xF0));
    paneGlow.setColorAt(1.0, QColor(0xC6, 0xEE, 0xFD, 0x00));
    painter.fillPath(panes, paneGlow);

    // The gloss across the top, with a dark rim left around it
    QPainterPath gloss;
    gloss.addRoundedRect(QRectF(3.5, 3.5, wide - 7, 40), Corner - 3, Corner - 3);
    QPainterPath glossArea;
    glossArea.addRect(QRectF(0, 0, wide, 18.5));
    QLinearGradient shine(0, 3, 0, 18.5);
    shine.setColorAt(0.0, QColor(0x4A, 0x74, 0x9E, 0xF0));
    shine.setColorAt(0.6, QColor(0x3C, 0x6E, 0x9F, 0xE0));
    shine.setColorAt(1.0, QColor(0x20, 0x6C, 0xA4, 0x40));
    QPainterPath behindPanes = gloss.intersected(glossArea).subtracted(panes);
    painter.fillPath(behindPanes, shine);

    // A darker edge all around, strongest at the top
    QLinearGradient rim(0, 0, 0, Side);
    rim.setColorAt(0.0, QColor(0x00, 0x3E, 0x6C, 0xE0));
    rim.setColorAt(0.3, QColor(0x00, 0x4E, 0x82, 0x90));
    rim.setColorAt(1.0, QColor(0x10, 0x78, 0xB8, 0x48));
    // Half of the line is outside the badge and cut away
    painter.setPen(QPen(QBrush(rim), 5));
    painter.setBrush(Qt::NoBrush);
    painter.setOpacity(0.5);
    painter.drawPath(shape);
    painter.setPen(QPen(QBrush(rim), 2.5));
    painter.setOpacity(1.0);
    painter.drawPath(shape);
    painter.restore();

    // The digits as a shape, so their shadow and light edge follow it exactly
    QFont digits = font();
    digits.setBold(true);
    digits.setPixelSize(small ? 52 : 47);
    QPainterPath text;
    text.addText(0, 0, digits, m_text);
    // A long score like 10.0 gets narrower instead of running over the edge
    const QRectF bounds = text.boundingRect();
    const double fit = qMin(1.0, (wide - 10) / qMax(1.0, bounds.width()));
    const double middle = wide / 2.0;
    QTransform place;
    place.translate(middle - bounds.center().x() * fit, 57);
    place.scale(fit, 1.0);
    const QPainterPath placed = place.map(text);

    // One pixel of shadow on the small badge
    const QPointF shadow = small ? QPointF(3.6, 3.6) : QPointF(1.6, 1.9);
    painter.fillPath(placed.translated(shadow), QColor(0x3A, 0x3A, 0x3A, 0xE8));
    painter.fillPath(placed.translated(-0.5, -0.5), Qt::white);
    painter.fillPath(placed.translated(0.2, 0.2), QColor(0xE6, 0xE9, 0xF3));
}

} // namespace ControlPanel
