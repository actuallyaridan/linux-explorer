#pragma once

// Win7's list with columns as Programs and Features shows it: a header with
// dividers, a blue column that the list is sorted by, and faint lines between
// the columns all the way down. Measured on Windows

#include <QHeaderView>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QTreeView>

namespace ControlPanel {

namespace ListTable {

// Win7's lists are a shade off white
inline constexpr QRgb Background = 0xFFFCFCFC;
inline constexpr QRgb ColumnLine = 0xFFE8F1FB;

class Header : public QHeaderView {
public:
    explicit Header(QWidget *parent = nullptr);

protected:
    void paintEvent(QPaintEvent *event) override;
    void paintSection(QPainter *painter, const QRect &rect, int section) const override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    int m_hovered = -1;
    int m_pressed = -1;
};

// The rows, 19 high with the icon close to the name, and text to the right in
// the columns whose items are aligned that way
class CellDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &option,
                   const QModelIndex &index) const override;
    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override;
};

// Gives a tree this look. Call it once it has its model and columns
void setUp(QTreeView *tree);

// The tree itself, for the lines between the columns. Base is QTreeView or
// QTreeWidget
template <typename Base>
class Tree : public Base {
public:
    using Base::Base;

protected:
    void paintEvent(QPaintEvent *event) override
    {
        // Under the rows, so a selected one covers them
        {
            QPainter painter(this->viewport());
            painter.setPen(QColor::fromRgba(ColumnLine));
            const QHeaderView *header = this->header();
            for (int i = 0; i < header->count(); ++i) {
                if (header->isSectionHidden(i))
                    continue;
                const int x = header->sectionViewportPosition(i)
                              + header->sectionSize(i) - 1;
                painter.drawLine(x, 1, x, this->viewport()->height());
            }
        }
        Base::paintEvent(event);
    }
};

} // namespace ListTable

} // namespace ControlPanel
