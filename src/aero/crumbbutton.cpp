#include "crumbbutton.h"

#include "arrows.h"
#include "palette.h"
#include "text.h"

#include <QCursor>
#include <QFontMetrics>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>

namespace Aero {

namespace {

// Measured on Win7
constexpr int NamePadding = 3;
constexpr int ArrowWidth = 13;
constexpr int ArrowLeft = 5;
constexpr int ArrowBase = 7;

// The colours of any Win7 button under the mouse, and of one held down
struct Look {
    QRgb line;
    QRgb top;
    QRgb aboveMiddle;
    QRgb belowMiddle;
    QRgb bottom;
};
constexpr Look Hot = { 0xFF3C7FB1, 0xFFEAF6FD, 0xFFD9F0FC, 0xFFBEE6FD, 0xFFA7D9F5 };
constexpr Look Pressed = { 0xFF2C628B, 0xFFE5F4FC, 0xFFC4E5F6, 0xFF98D1EF, 0xFF68B3DB };

// The lighter edge inside the lines
const QColor InnerEdge(255, 255, 255, 191);

void drawHalf(QPainter *painter, const QRect &rect, const Look &look, bool edge)
{
    // Only at the sides, the address box's own frame being right above and below
    const QColor line = QColor::fromRgba(look.line);
    painter->fillRect(rect.left(), rect.top(), 1, rect.height(), line);
    painter->fillRect(rect.right(), rect.top(), 1, rect.height(), line);

    const QRect inside = rect.adjusted(1, 0, -1, 0);
    // Two gradients meeting in the middle, which is the sharp step across it
    const int half = inside.height() / 2;
    const QRect upper(inside.left(), inside.top(), inside.width(), half);
    const QRect lower(inside.left(), inside.top() + half, inside.width(),
                      inside.height() - half);

    QLinearGradient above(0, upper.top(), 0, upper.top() + upper.height());
    above.setColorAt(0, QColor::fromRgba(look.top));
    above.setColorAt(1, QColor::fromRgba(look.aboveMiddle));
    painter->fillRect(upper, above);

    QLinearGradient below(0, lower.top(), 0, lower.top() + lower.height());
    below.setColorAt(0, QColor::fromRgba(look.belowMiddle));
    below.setColorAt(1, QColor::fromRgba(look.bottom));
    painter->fillRect(lower, below);

    if (edge) {
        painter->setPen(InnerEdge);
        painter->setBrush(Qt::NoBrush);
        painter->drawRect(inside.adjusted(0, 0, -1, -1));
    }
}

} // namespace

CrumbButton::CrumbButton(const QString &name, QWidget *parent)
    : QWidget(parent)
    , m_name(name)
{
    // The box around it has the text cursor, for typing an address
    setCursor(Qt::ArrowCursor);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    setAccessibleName(name);
    setPointSize(this, 9);
}

QSize CrumbButton::sizeHint() const
{
    // The arrow with a line on both sides
    int width = 1 + ArrowWidth + 1;
    if (!m_name.isEmpty())
        width += 1 + NamePadding + fontMetrics().horizontalAdvance(m_name) + NamePadding;
    return QSize(width, fontMetrics().height());
}

QSize CrumbButton::minimumSizeHint() const
{
    return sizeHint();
}

QRect CrumbButton::arrowRect() const
{
    const int width = 1 + ArrowWidth + 1;
    return QRect(this->width() - width, 0, width, height());
}

QRect CrumbButton::nameRect() const
{
    if (m_name.isEmpty())
        return QRect();
    return QRect(0, 0, arrowRect().left() + 1, height());
}

CrumbButton::Part CrumbButton::partAt(const QPoint &position) const
{
    if (!rect().contains(position))
        return NoPart;
    if (arrowRect().contains(position))
        return ArrowPart;
    return NamePart;
}

QPoint CrumbButton::menuPosition() const
{
    return mapToGlobal(QPoint(arrowRect().left(), height()));
}

void CrumbButton::setMenuOpen(bool open)
{
    m_menuOpen = open;
    m_pressed = NoPart;
    // The menu had the mouse while it was open, so nothing said it had left
    m_hovered = rect().contains(mapFromGlobal(QCursor::pos()));
    update();
}

void CrumbButton::paintEvent(QPaintEvent *)
{
    QPainter painter(this);

    const bool lit = m_hovered || m_pressed != NoPart || m_menuOpen;
    if (lit) {
        const bool nameDown = m_pressed == NamePart;
        const bool arrowDown = m_pressed == ArrowPart || m_menuOpen;

        if (!m_name.isEmpty())
            drawHalf(&painter, nameRect(), nameDown ? Pressed : Hot, !nameDown);
        drawHalf(&painter, arrowRect(), arrowDown ? Pressed : Hot, !arrowDown);
    }

    if (!m_name.isEmpty()) {
        painter.setPen(Palette::rgb(Palette::Text));
        const QRect text = nameRect().adjusted(1 + NamePadding, 0, -1, 0);
        painter.drawText(text, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
                         m_name);
    }

    Qt::ArrowType direction = Qt::RightArrow;
    if (m_menuOpen)
        direction = Qt::DownArrow;
    const QPixmap arrow =
        arrowPixmap(direction, Palette::rgb(Palette::CrumbArrow), ArrowBase);
    const QSize size = arrow.deviceIndependentSize().toSize();
    int x = arrowRect().left() + ArrowLeft;
    // Wider than it is tall when it points down, so centred instead
    if (m_menuOpen)
        x = arrowRect().left() + (arrowRect().width() - size.width()) / 2;
    painter.drawPixmap(x, (height() - size.height()) / 2, arrow);
}

void CrumbButton::enterEvent(QEnterEvent *event)
{
    m_hovered = true;
    update();
    QWidget::enterEvent(event);
}

void CrumbButton::leaveEvent(QEvent *event)
{
    m_hovered = false;
    update();
    QWidget::leaveEvent(event);
}

void CrumbButton::mousePressEvent(QMouseEvent *event)
{
    // Any other button goes on to the address box
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }

    m_pressed = partAt(event->position().toPoint());
    update();
    event->accept();

    // Menus drop when the button goes down, everything else waits for release
    if (m_pressed == ArrowPart)
        Q_EMIT menuRequested();
}

void CrumbButton::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        QWidget::mouseReleaseEvent(event);
        return;
    }

    const Part pressed = m_pressed;
    m_pressed = NoPart;
    update();
    event->accept();

    // Dragging off it is how Windows lets a click be taken back
    if (pressed == NamePart && partAt(event->position().toPoint()) == NamePart)
        Q_EMIT clicked();
}

} // namespace Aero
