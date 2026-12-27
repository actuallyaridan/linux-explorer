#include "ui/control/FontIcon.h"

#include <QFontMetricsF>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>

#include <cmath>

namespace ControlPanel {

namespace {

constexpr qreal Fold = 16;
// From the top of the front sheet, whatever its height
constexpr qreal Baseline = 55;
constexpr int LetterSize = 25;

QPainterPath sheetShape(const QRectF &sheet)
{
    QPainterPath shape;
    shape.moveTo(sheet.topLeft());
    // Round where the fold begins and ends, and straight between
    shape.lineTo(sheet.right() - Fold - 1, sheet.top());
    shape.quadTo(sheet.right() - Fold + 1, sheet.top(),
                 sheet.right() - 12, sheet.top() + 3.5);
    shape.lineTo(sheet.right() - 3.5, sheet.top() + 12);
    shape.quadTo(sheet.right(), sheet.top() + Fold,
                 sheet.right(), sheet.top() + Fold + 4);
    shape.lineTo(sheet.bottomRight());
    shape.lineTo(sheet.bottomLeft());
    shape.closeSubpath();
    return shape;
}

void drawSheet(QPainter *painter, const QRectF &sheet)
{
    const QPainterPath shape = sheetShape(sheet);

    // Darker underneath, which is all the shadow it has
    painter->setBrush(Qt::NoBrush);
    painter->setPen(QPen(QColor(0, 0, 0, 0x18), 1));
    painter->drawPath(shape.translated(0, 1));

    // Lit from above
    QLinearGradient paper(sheet.topLeft(), sheet.bottomLeft());
    paper.setColorAt(0.00, QColor(0xFE, 0xFE, 0xFE));
    paper.setColorAt(0.23, QColor(0xF9, 0xF9, 0xF9));
    paper.setColorAt(0.59, QColor(0xEC, 0xEC, 0xEC));
    paper.setColorAt(0.90, QColor(0xE5, 0xE5, 0xE5));
    paper.setColorAt(1.00, QColor(0xE4, 0xE4, 0xE4));
    QLinearGradient edge(sheet.topLeft(), sheet.bottomLeft());
    edge.setColorAt(0, QColor(0xC7, 0xC7, 0xC7));
    edge.setColorAt(1, QColor(0xA4, 0xA4, 0xA4));
    painter->setBrush(paper);
    painter->setPen(QPen(QBrush(edge), 1));
    painter->drawPath(shape);

    // A little lighter towards the right
    QLinearGradient light(sheet.topLeft(), sheet.topRight());
    light.setColorAt(0.45, QColor(255, 255, 255, 0));
    light.setColorAt(1.00, QColor(255, 255, 255, 0x60));
    painter->fillPath(shape, light);

    // The corner, folded towards the reader, and the shadow it throws
    const QPointF corner(sheet.right() - Fold + 0.5, sheet.top() + Fold - 0.5);
    QRadialGradient shadow(corner, 11);
    shadow.setColorAt(0, QColor(0, 0, 0, 0x12));
    shadow.setColorAt(1, QColor(0, 0, 0, 0));
    painter->fillPath(shape, shadow);

    QPainterPath flap;
    flap.moveTo(corner.x(), sheet.top() + 2);
    flap.lineTo(corner);
    flap.lineTo(sheet.right() - 2, corner.y());
    // Bent inwards, as paper is
    flap.quadTo(sheet.right() - 10, sheet.top() + 9.5, corner.x(), sheet.top() + 2);
    painter->setBrush(QColor(0xFC, 0xFC, 0xFC));
    painter->setPen(QPen(QColor(0xA8, 0xA8, 0xA8), 1));
    painter->drawPath(flap);
}

} // namespace

QPixmap FontIcon::pixmap(int size, qreal ratio) const
{
    QPixmap result(qRound(size * ratio), qRound(size * ratio));
    result.setDevicePixelRatio(ratio);
    result.fill(Qt::transparent);

    QPainter painter(&result);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(size / qreal(LargeSize), size / qreal(LargeSize));
    if (faded)
        painter.setOpacity(0.25);

    // Win7's sheets are 78 high in a square of 96, with the empty part shared
    // by the top and the bottom
    const qreal top = 9.5;
    QRectF front(0.5, top, 94, 77);
    if (stack) {
        drawSheet(&painter, QRectF(0.5, top + 13, 84, 64));
        drawSheet(&painter, QRectF(5.5, top + 6, 84, 65));
        front = QRectF(9.5, top, 84, 64);
    }
    drawSheet(&painter, front);

    // From this font only, never another one that has the letters
    QFont letters = font;
    letters.setPixelSize(LetterSize);
    letters.setStyleStrategy(QFont::StyleStrategy(QFont::PreferAntialias
                                                  | QFont::NoFontMerging));
    letters.setHintingPreference(QFont::PreferNoHinting);
    qreal width = QFontMetricsF(letters).horizontalAdvance(sample);
    const qreal room = front.width() - 6;
    if (width > room) {
        letters.setPixelSize(qMax(1, int(std::floor(LetterSize * room / width))));
        width = QFontMetricsF(letters).horizontalAdvance(sample);
    }
    painter.setClipRect(front);
    painter.setFont(letters);
    painter.setPen(Qt::black);
    painter.drawText(QPointF(front.center().x() - width / 2, front.top() + Baseline),
                     sample);
    return result;
}

} // namespace ControlPanel
