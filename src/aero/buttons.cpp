#include "buttons.h"

#include "arrows.h"
#include "artwork.h"
#include "text.h"

#include <QPolygonF>
#include <QLinearGradient>
#include <QPainter>
#include <QPixmap>

namespace Aero {

namespace {

QString &hoverArt()
{
    static QString path;
    return path;
}

QString &pressedArt()
{
    static QString path;
    return path;
}

} // namespace

MenuButton::MenuButton(const QString &text, QWidget *parent)
    : QToolButton(parent)
{
    setText(text);
    setPopupMode(QToolButton::InstantPopup);
    setToolButtonStyle(Qt::ToolButtonTextOnly);
    setCursor(Qt::PointingHandCursor);
    setStyleSheet(QStringLiteral("QToolButton { border: none; background: transparent; }"));
    setPointSize(this, 9);
}

void MenuButton::setPillArt(const QString &hover, const QString &pressed)
{
    hoverArt() = hover;
    pressedArt() = pressed;
}

void MenuButton::setColor(const QColor &normal)
{
    m_normal = normal;
    update();
}

void MenuButton::setShowArrow(bool show)
{
    m_showArrow = show;
    updateGeometry();
    update();
}

QSize MenuButton::sizeHint() const
{
    const QFontMetrics metrics(font());
    const int arrowWidth = m_showArrow ? kSpacing + kArrowWidth : 0;
    const int width = kPadding + metrics.horizontalAdvance(text()) + arrowWidth + kPadding;
    // Never shorter than the hover pill, or the painter clips it
    const int height = qMax(metrics.height() + 4, kPillHeight);
    return QSize(width, height);
}

void MenuButton::enterEvent(QEnterEvent *e)
{
    update();
    QToolButton::enterEvent(e);
}

void MenuButton::leaveEvent(QEvent *e)
{
    update();
    QToolButton::leaveEvent(e);
}

void MenuButton::paintEvent(QPaintEvent *)
{
    QPainter p(this);

    // Painted rather than left to a stylesheet hover rule, this class never
    // chaining to the base paintEvent, and isDown stays true for as long as an
    // InstantPopup button's menu is open
    if (isDown() || underMouse()) {
        const QPixmap pill = art(isDown() ? pressedArt() : hoverArt());
        // At its own height and centred, since stretching softens the corners
        if (!pill.isNull()) {
            const QRect pillRect(0, (height() - pill.height()) / 2, width(), pill.height());
            drawStretchedBetweenCaps(&p, pillRect, pill, kPillCap);
        }
    }

    p.setFont(font());
    p.setPen(m_normal);
    const int textWidth = QFontMetrics(font()).horizontalAdvance(text());
    p.drawText(QRect(kPadding, 0, textWidth, height()),
               Qt::AlignLeft | Qt::AlignVCenter, text());

    if (!m_showArrow)
        return;

    // Navy beside the black text, as on Win7
    const QColor arrowColor(0x1E, 0x39, 0x5B);
    const QPixmap arrow = arrowPixmap(Qt::DownArrow, arrowColor, kArrowWidth);
    const QSizeF arrowSize = arrow.deviceIndependentSize();
    const qreal arrowX = kPadding + textWidth + kSpacing;
    const qreal arrowY = (height() - arrowSize.height()) / 2.0 + 1;
    p.drawPixmap(QPointF(arrowX, arrowY), arrow);
}

QToolButton *commandBarButton(const QIcon &icon, const QString &toolTip)
{
    auto *button = new QToolButton;
    button->setCursor(Qt::PointingHandCursor);
    // The indicator too, for a button that opens a menu
    button->setStyleSheet(
        QStringLiteral("QToolButton { border: none; background: transparent; }"
                       "QToolButton::menu-indicator { image: none; }"));
    button->setIcon(icon);
    button->setToolTip(toolTip);
    return button;
}

ChevronButton::ChevronButton(QWidget *parent)
    : QToolButton(parent)
{
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setFixedSize(20, 20);
    setFocusPolicy(Qt::NoFocus);
    setStyleSheet(
        QStringLiteral("QToolButton { border: 1px solid %1; border-radius: 10px;"
                       " background: qlineargradient(x1:0, y1:0, x2:0, y2:1,"
                       " stop:0 %2, stop:1 %3); }"
                       "QToolButton:hover { background: %4; }"
                       "QToolButton:pressed { background: %5; }")
            .arg(QLatin1String(Palette::GlassBorder),
                 QLatin1String(Palette::GlassTop),
                 QLatin1String(Palette::GlassBottom),
                 QLatin1String(Palette::GlassHover),
                 QLatin1String(Palette::GlassPressed)));
}

void ChevronButton::setGrey()
{
    m_grey = true;
    update();
}

void ChevronButton::paintGrey()
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    const QRectF circle = QRectF(rect()).adjusted(1, 1, -1, -1);
    p.setPen(QPen(QColor(0x84, 0x84, 0x84), 1));
    p.setBrush(Qt::white);
    p.drawEllipse(circle);

    // The white left around this makes the ring inside the outline
    const QRectF inner = circle.adjusted(1.5, 1.5, -1.5, -1.5);
    QLinearGradient shade(inner.topLeft(), inner.bottomLeft());
    shade.setColorAt(0.0, QColor(0xF6, 0xF6, 0xF6));
    shade.setColorAt(1.0, QColor(0xC6, 0xC6, 0xC6));
    p.setPen(Qt::NoPen);
    p.setBrush(shade);
    p.drawEllipse(inner);

    // The tip points down when closed and up when open
    double tip = 2.2;
    if (isChecked())
        tip = -2.2;
    const QPointF middle = circle.center();
    QPolygonF chevron;
    chevron << middle + QPointF(-3.7, -tip * 0.8)
            << middle + QPointF(0, tip)
            << middle + QPointF(3.7, -tip * 0.8);

    // White first, a little wider, which is the glow Win7 has around it
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(255, 255, 255, 200), 4, Qt::SolidLine, Qt::RoundCap, Qt::MiterJoin));
    p.drawPolyline(chevron);
    p.setPen(QPen(QColor(0x18, 0x18, 0x18), 2, Qt::SolidLine, Qt::RoundCap, Qt::MiterJoin));
    p.drawPolyline(chevron);
}

void ChevronButton::paintEvent(QPaintEvent *e)
{
    if (m_grey) {
        paintGrey();
        return;
    }

    QToolButton::paintEvent(e);   // the stylesheet's round bevel
    QPainter p(this);
    const QPixmap arrow = arrowPixmap(isChecked() ? Qt::UpArrow : Qt::DownArrow,
                                      Palette::rgb(Palette::LinkText));
    const QSizeF arrowSize = arrow.deviceIndependentSize();
    const qreal arrowX = (width() - arrowSize.width()) / 2.0;
    const qreal arrowY = (height() - arrowSize.height()) / 2.0;
    p.drawPixmap(QPointF(arrowX, arrowY), arrow);
}

} // namespace Aero
