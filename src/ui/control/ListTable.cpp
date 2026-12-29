#include "ui/control/ListTable.h"

#include "aero/listview.h"
#include "aero/text.h"

#include <QApplication>
#include <QLinearGradient>
#include <QMouseEvent>

namespace ControlPanel {

namespace ListTable {

namespace {

constexpr int HeaderHeight = 23;
// The upper part of the header is one colour, and the rest a gradient
constexpr int HeaderShine = 9;
constexpr int RowHeight = 19;
constexpr int TextIndent = 6;
constexpr int IconIndent = 8;
constexpr int IconSize = 16;
constexpr int IconGap = 2;

struct Colors {
    QRgb shine;
    QRgb top;
    QRgb bottom;
    // Around a column that is lit up, and below and beside the others
    QRgb border;
    QRgb divider;
};

constexpr Colors kPlain   = { 0xFFFFFFFF, 0xFFF7F8FA, 0xFFF1F2F4, 0xFFD5D5D5, 0xFFEFEFEF };
constexpr Colors kSorted  = { 0xFFF2F9FC, 0xFFE1F1F9, 0xFFD8ECF6, 0xFF96D9F9, 0xFF96D9F9 };
constexpr Colors kHovered = { 0xFFE3F7FF, 0xFFBDEDFF, 0xFFB7E7FB, 0xFF93C9E3, 0xFF93C9E3 };
constexpr Colors kPressed = { 0xFFBCE4F9, 0xFF8DD6F7, 0xFF8AD1F5, 0xFF7A9EB1, 0xFF7A9EB1 };

void fill(QPainter *painter, const QRect &rect, const Colors &colors)
{
    painter->fillRect(rect.x(), rect.y(), rect.width(), HeaderShine,
                      QColor::fromRgba(colors.shine));
    const QRect lower(rect.x(), rect.y() + HeaderShine, rect.width(),
                      rect.height() - HeaderShine - 1);
    QLinearGradient shade(lower.topLeft(), lower.bottomLeft());
    shade.setColorAt(0, QColor::fromRgba(colors.top));
    shade.setColorAt(1, QColor::fromRgba(colors.bottom));
    painter->fillRect(lower, shade);
    painter->fillRect(rect.x(), rect.bottom(), rect.width(), 1,
                      QColor::fromRgba(colors.border));
}

} // namespace

Header::Header(QWidget *parent)
    : QHeaderView(Qt::Horizontal, parent)
{
    setMouseTracking(true);
    setSectionsClickable(true);
    setHighlightSections(false);
}

void Header::paintEvent(QPaintEvent *event)
{
    QHeaderView::paintEvent(event);

    // What is left to the right of the last column
    const int end = length() - offset();
    if (end < viewport()->width()) {
        QPainter painter(viewport());
        fill(&painter, QRect(end, 0, viewport()->width() - end, height()), kPlain);
    }
}

void Header::paintSection(QPainter *painter, const QRect &rect, int section) const
{
    if (!rect.isValid())
        return;
    const bool sorted = isSortIndicatorShown() && sortIndicatorSection() == section;
    Colors colors = kPlain;
    if (section == m_pressed)
        colors = kPressed;
    else if (section == m_hovered)
        colors = kHovered;
    else if (sorted)
        colors = kSorted;

    painter->save();
    fill(painter, rect, colors);
    painter->fillRect(rect.right(), rect.y(), 1, rect.height() - 1,
                      QColor::fromRgba(colors.divider));
    if (colors.divider != kPlain.divider) {
        painter->fillRect(rect.x(), rect.y(), 1, rect.height() - 1,
                          QColor::fromRgba(colors.divider));
    }

    if (sorted) {
        // The small arrow at the top edge, lighter towards the bottom, and
        // upside down for descending
        constexpr QRgb rows[] = { 0xFF406274, 0xFF569BC0, 0xFF86C8EB, 0xFFB5DDF2 };
        const int middle = rect.x() + rect.width() / 2;
        for (int i = 0; i < 4; ++i) {
            int half = i;
            if (sortIndicatorOrder() == Qt::DescendingOrder)
                half = 3 - i;
            painter->fillRect(middle - half, rect.y() + 1 + i, 2 * half + 1, 1,
                              QColor::fromRgba(rows[i]));
        }
    }

    painter->setFont(font());
    painter->setPen(Qt::black);
    const QRect text = rect.adjusted(TextIndent, 2, -TextIndent, 0);
    const QString title = model()->headerData(section, Qt::Horizontal).toString();
    painter->drawText(text, Qt::AlignLeft | Qt::AlignVCenter,
                      painter->fontMetrics().elidedText(title, Qt::ElideRight,
                                                        text.width()));
    painter->restore();
}

void Header::mouseMoveEvent(QMouseEvent *event)
{
    QHeaderView::mouseMoveEvent(event);
    int hovered = -1;
    if (sectionsClickable())
        hovered = logicalIndexAt(event->position().toPoint());
    if (hovered != m_hovered) {
        m_hovered = hovered;
        viewport()->update();
    }
}

void Header::mousePressEvent(QMouseEvent *event)
{
    QHeaderView::mousePressEvent(event);
    // Not while a column's width is being dragged
    if (event->button() == Qt::LeftButton && sectionsClickable()
        && viewport()->cursor().shape() != Qt::SplitHCursor
        && cursor().shape() != Qt::SplitHCursor) {
        m_pressed = logicalIndexAt(event->position().toPoint());
        viewport()->update();
    }
}

void Header::mouseReleaseEvent(QMouseEvent *event)
{
    QHeaderView::mouseReleaseEvent(event);
    m_pressed = -1;
    viewport()->update();
}

void Header::leaveEvent(QEvent *event)
{
    QHeaderView::leaveEvent(event);
    m_hovered = -1;
    viewport()->update();
}

QSize CellDelegate::sizeHint(const QStyleOptionViewItem &option,
                             const QModelIndex &index) const
{
    const QSize size = QStyledItemDelegate::sizeHint(option, index);
    return QSize(size.width(), qMax(RowHeight, option.fontMetrics.height()));
}

void CellDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                         const QModelIndex &index) const
{
    QStyleOptionViewItem item = option;
    initStyleOption(&item, index);

    // The selection is the style's, and the content is placed here
    const QString text = item.text;
    const QIcon icon = item.icon;
    item.text.clear();
    item.icon = QIcon();
    item.features &= ~QStyleOptionViewItem::HasDecoration;
    QStyle *style = QApplication::style();
    if (item.widget)
        style = item.widget->style();
    style->drawControl(QStyle::CE_ItemViewItem, &item, painter, item.widget);

    QRect rect = option.rect;
    int left = rect.x() + TextIndent;
    if (!icon.isNull()) {
        left = rect.x() + IconIndent;
        const QRect picture(left, rect.y() + (rect.height() - IconSize) / 2,
                            IconSize, IconSize);
        icon.paint(painter, picture);
        left += IconSize + IconGap;
    }
    rect.setLeft(left);
    // The line between the columns is the last pixel
    rect.setRight(rect.right() - TextIndent - 1);

    painter->save();
    painter->setFont(item.font);
    painter->setPen(item.palette.color(QPalette::Text));
    const Qt::Alignment side = item.displayAlignment & Qt::AlignHorizontal_Mask;
    painter->drawText(rect, side | Qt::AlignVCenter,
                      item.fontMetrics.elidedText(text, Qt::ElideRight, rect.width()));
    painter->restore();
}

void setUp(QTreeView *tree)
{
    tree->setHeader(new Header(tree));
    Aero::configureListTree(tree);
    Aero::deselectOnEmptyClick(tree);
    // This header draws itself, which a stylesheet would only get in the way of
    tree->header()->setStyleSheet(QString());
    tree->header()->setFixedHeight(HeaderHeight);
    // The last column has its own width, with nothing after it
    tree->header()->setStretchLastSection(false);
    tree->setItemDelegate(new CellDelegate(tree));
    Aero::setPointSize(tree, 9);

    QPalette palette = tree->palette();
    palette.setColor(QPalette::Base, QColor::fromRgba(Background));
    palette.setColor(QPalette::Window, QColor::fromRgba(Background));
    tree->setPalette(palette);
}

} // namespace ListTable

} // namespace ControlPanel
