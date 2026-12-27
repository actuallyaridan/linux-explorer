#pragma once

#include "model/control/DesktopTheme.h"

#include <QHash>
#include <QImage>
#include <QScrollArea>

class QPainter;
class QVBoxLayout;

namespace ControlPanel {

class ThemeCell;

// Win7's rounded square of coloured glass, also used for "Window Color"
void paintGlassSquare(QPainter &painter, const QRectF &rect, const QColor &glass);

// Win7's list of themes on the Personalization page: groups under a heading,
// each theme as a picture of its background with its window colour on top
class ThemeList : public QScrollArea {
    Q_OBJECT

public:
    explicit ThemeList(QWidget *parent = nullptr);

    void clear();
    // links goes under the group's themes, at the right
    void addGroup(const QString &title, const QList<DesktopTheme> &themes,
                  QWidget *links = nullptr);
    // What themes that keep the background there is are shown with
    void setCurrentBackground(const QStringList &pictures);
    // After the last group. Loads the pictures, which appear when they are ready
    void finish();

    // One that was read already, or nothing
    QImage picture(const QString &path) const;

    void setCurrent(DesktopTheme::Kind kind, const QString &id);

signals:
    void themeClicked(const DesktopTheme &theme);
    void deleteRequested(const DesktopTheme &theme);
    void picturesReady();

private:
    QVBoxLayout *m_column = nullptr;
    QList<ThemeCell *> m_cells;
    // Kept while the page is open, as large pictures take a while to read
    QHash<QString, QImage> m_pictures;
};

} // namespace ControlPanel
