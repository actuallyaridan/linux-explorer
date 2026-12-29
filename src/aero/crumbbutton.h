#pragma once

#include <QString>
#include <QWidget>

class QPainter;

namespace Aero {

// One folder in Win7's address bar: its name, and the arrow after it that drops
// what is inside. The two light up together but are clicked separately
//
// Painted by hand, as AeroQt gives every real button on the glass a look of its
// own, which isn't this one
class CrumbButton : public QWidget {
    Q_OBJECT

public:
    // Without a name it is only an arrow, like the one after the leading icon
    explicit CrumbButton(const QString &name = QString(), QWidget *parent = nullptr);

    // Keeps it lit with the arrow pointing down while its menu is open
    void setMenuOpen(bool open);

    // Where the menu goes, the bottom left corner of the arrow's half
    QPoint menuPosition() const;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

Q_SIGNALS:
    void clicked();
    void menuRequested();

protected:
    void paintEvent(QPaintEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    enum Part {
        NoPart,
        NamePart,
        ArrowPart,
    };

    Part partAt(const QPoint &position) const;
    // Each with a line on its left and right, sharing the one between them
    QRect nameRect() const;
    QRect arrowRect() const;

    QString m_name;
    Part m_pressed = NoPart;
    bool m_hovered = false;
    bool m_menuOpen = false;
};

} // namespace Aero
