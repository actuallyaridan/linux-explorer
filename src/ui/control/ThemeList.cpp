#include "ui/control/ThemeList.h"

#include "aero/palette.h"
#include "aero/text.h"
#include "ui/control/Win7Ui.h"

#include <QContextMenuEvent>
#include <QImageReader>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTransform>
#include <QVBoxLayout>

#include <functional>

namespace ControlPanel {

namespace {

// Measured on Win7's page
const QSize CellSize(136, 126);
const QRectF PictureRect(34, 11, 92, 60);
const QRectF GlassRect(5.5, 38.5, 62, 61);

// Pictures are read at twice the size they are shown, for sharp screens
QImage readPicture(const QString &path)
{
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QSize wanted = PictureRect.size().toSize() * 2;
    const QSize full = reader.size();
    if (full.isValid())
        reader.setScaledSize(full.scaled(wanted, Qt::KeepAspectRatioByExpanding));

    const QImage image = reader.read();
    if (image.isNull())
        return image;
    // The middle, as the background is cut to the screen's shape too
    const QImage scaled = image.scaled(wanted, Qt::KeepAspectRatioByExpanding,
                                       Qt::SmoothTransformation);
    return scaled.copy((scaled.width() - wanted.width()) / 2,
                       (scaled.height() - wanted.height()) / 2,
                       wanted.width(), wanted.height());
}

void paintPicture(QPainter &painter, const QImage &image)
{
    // Grey until it is read, or where the background isn't a picture
    if (image.isNull())
        painter.fillRect(PictureRect, QColor(0xC8, 0xD0, 0xD8));
    else
        painter.drawImage(PictureRect, image);
    painter.setPen(QPen(QColor(0, 0, 0, 0x50), 1));
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(PictureRect.adjusted(0.5, 0.5, -0.5, -0.5));
}

// A slide show's pictures stand behind each other, turned a little away
void paintSlides(QPainter &painter, const QList<QImage> &images)
{
    const QPolygonF places[] = {
        QPolygonF({ { 50, 6.5 }, { 123, 11 }, { 123, 57.5 }, { 50, 49 } }),
        QPolygonF({ { 39, 16.5 }, { 111.5, 24.5 }, { 111.5, 70.5 }, { 39, 61 } }),
        QPolygonF({ { 28.5, 27.5 }, { 101, 37 }, { 101, 83.5 }, { 28.5, 74.5 } }),
    };
    const int count = qMin(3, int(images.size()));
    for (int i = 0; i < count; ++i) {
        // Win7 has the first picture at the back, then the third, and the
        // second in front
        const QImage &image = images[i == 0 ? 0 : count - i];
        const QPolygonF &place = places[3 - count + i];

        // A soft shadow to the right of each, fading out
        const QPointF reach(9, -5);
        QPainterPath shadow;
        shadow.addPolygon(QPolygonF({ place[2], place[1] + QPointF(0, 12),
                                      place[1] + reach + QPointF(0, 22),
                                      place[2] + reach }));
        QLinearGradient fade(place[2], place[2] + QPointF(reach.x(), 0));
        fade.setColorAt(0, QColor(0, 0, 0, 0x38));
        fade.setColorAt(1, QColor(0, 0, 0, 0));
        painter.fillPath(shadow, fade);

        if (!image.isNull()) {
            const QPolygonF corners(QRectF(image.rect()));
            QTransform turn;
            QTransform::quadToQuad(corners.mid(0, 4), place, turn);
            painter.save();
            painter.setTransform(turn, true);
            painter.drawImage(0, 0, image);
            painter.restore();
        }
        painter.setPen(QPen(QColor(0xB0, 0xB0, 0xB0), 1));
        painter.setBrush(Qt::NoBrush);
        painter.drawPolygon(place);
    }
}

} // namespace

void paintGlassSquare(QPainter &painter, const QRectF &rect, const QColor &glass)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);

    QPainterPath shape;
    shape.addRoundedRect(rect, 5, 5);

    // The colour is strongest a little above the bottom. Its own strength
    // counts, so a pale colour such as Frost stays pale
    QColor base = glass;
    auto withAlpha = [&base, &glass](double part) {
        base.setAlphaF(float(qBound(0.0, part * (0.3 + 0.6 * glass.alphaF()), 1.0)));
        return base;
    };
    painter.fillPath(shape, QColor(255, 255, 255, 0x80));
    QLinearGradient tint(rect.topLeft(), rect.bottomLeft());
    tint.setColorAt(0.00, withAlpha(0.25));
    tint.setColorAt(0.40, withAlpha(0.62));
    tint.setColorAt(0.75, withAlpha(0.95));
    tint.setColorAt(0.85, withAlpha(0.85));
    tint.setColorAt(1.00, withAlpha(0.45));
    painter.fillPath(shape, tint);

    // The reflection covers the corner up to a curve from the bottom left
    painter.setClipPath(shape);
    QPainterPath shine(rect.topLeft());
    shine.lineTo(rect.topRight());
    shine.lineTo(rect.right(), rect.top() + rect.height() * 0.15);
    shine.quadTo(rect.left() + rect.width() * 0.3, rect.top() + rect.height() * 0.2,
                 rect.left(), rect.top() + rect.height() * 0.95);
    shine.closeSubpath();
    QLinearGradient light(rect.topLeft(), rect.bottomLeft());
    light.setColorAt(0.0, QColor(255, 255, 255, 0x78));
    light.setColorAt(1.0, QColor(255, 255, 255, 0x18));
    painter.fillPath(shine, light);
    painter.setClipping(false);

    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QColor(255, 255, 255, 0xC8), 1));
    painter.drawRoundedRect(rect.adjusted(1, 1, -1, -1), 4, 4);
    painter.setPen(QPen(QColor(0x4A, 0x50, 0x58), 1));
    painter.drawRoundedRect(rect, 5, 5);
    painter.restore();
}

// One theme
class ThemeCell : public QWidget {
public:
    ThemeCell(const DesktopTheme &theme, QWidget *parent)
        : QWidget(parent)
        , m_theme(theme)
        , m_paths(theme.pictures())
    {
        setFixedSize(CellSize);
        setFocusPolicy(Qt::TabFocus);
        setAttribute(Qt::WA_Hover);
        setAccessibleName(theme.name);
    }

    const DesktopTheme &theme() const { return m_theme; }
    const QStringList &paths() const { return m_paths; }

    void setPictures(const QHash<QString, QImage> &pictures)
    {
        m_images.clear();
        for (const QString &path : m_paths)
            m_images << pictures.value(path);
        update();
    }

    void setPaths(const QStringList &paths) { m_paths = paths; }

    void setCurrent(bool current)
    {
        m_current = current;
        update();
    }

    std::function<void()> onClick;
    std::function<void()> onDelete;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);

        if (m_current || underMouse() || hasFocus())
            paintHighlight(painter);

        if (m_images.size() > 1)
            paintSlides(painter, m_images);
        else
            paintPicture(painter, m_images.value(0));

        if (m_theme.glass.isValid())
            paintGlassSquare(painter, GlassRect, m_theme.glass);
        else
            paintWindow(painter);

        const QRect text(3, 105, width() - 6, 18);
        painter.setPen(Aero::Palette::rgb(Aero::Palette::Text));
        painter.drawText(text, Qt::AlignCenter,
                         fontMetrics().elidedText(m_theme.name, Qt::ElideRight,
                                                  text.width()));
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        // Letting go somewhere else takes the click back
        if (event->button() == Qt::LeftButton && rect().contains(event->pos()))
            onClick();
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter
            || event->key() == Qt::Key_Space)
            onClick();
        else
            QWidget::keyPressEvent(event);
    }

    void contextMenuEvent(QContextMenuEvent *event) override
    {
        // As in Win7, the theme in use can't be deleted
        if (m_theme.kind != DesktopTheme::Kind::Mine || m_current)
            return;
        QMenu menu(this);
        QAction *remove = menu.addAction("Delete theme");
        if (menu.exec(event->globalPos()) == remove)
            onDelete();
    }

private:
    void paintHighlight(QPainter &painter)
    {
        const QRectF frame = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QLinearGradient fill(0, 0, 0, height());
        QColor border(0x84, 0xAC, 0xDD);
        if (m_current) {
            fill.setColorAt(0, QColor(0xED, 0xF5, 0xFF));
            fill.setColorAt(1, QColor(0xD0, 0xE6, 0xFF));
        } else {
            // Paler under the mouse than when chosen
            fill.setColorAt(0, QColor(0xFA, 0xFC, 0xFF));
            fill.setColorAt(1, QColor(0xEB, 0xF4, 0xFF));
            border = QColor(0xB8, 0xD6, 0xFB);
        }
        painter.setPen(QPen(border, 1));
        painter.setBrush(fill);
        painter.drawRoundedRect(frame, 3, 3);
        painter.setPen(QPen(QColor(255, 255, 255, 0x90), 1));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(frame.adjusted(1, 1, -1, -1), 2, 2);
    }

    // A small window in the theme's colours, for a look without glass
    void paintWindow(QPainter &painter)
    {
        QPainterPath frame;
        frame.addRoundedRect(GlassRect, 4, 4);
        painter.fillPath(frame, m_theme.title);
        painter.fillRect(QRectF(12, 61, 50, 32), m_theme.window);
        painter.fillRect(QRectF(17, 48, 36, 5), m_theme.titleText);
        painter.fillRect(QRectF(17, 67, 27, 5), m_theme.windowText);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QColor(255, 255, 255, 0x60), 1));
        painter.drawRoundedRect(GlassRect.adjusted(1, 1, -1, -1), 3, 3);
        painter.setPen(QPen(QColor(0x30, 0x34, 0x3A), 1));
        painter.drawRoundedRect(GlassRect, 4, 4);
    }

    DesktopTheme m_theme;
    QStringList m_paths;
    QList<QImage> m_images;
    bool m_current = false;
};

namespace {

// Puts the cells beside each other, as many as there is room for
class ThemeGrid : public QWidget {
public:
    void add(QWidget *cell) { m_cells << cell; }

protected:
    void resizeEvent(QResizeEvent *) override
    {
        const int columns = qMax(1, width() / CellSize.width());
        for (int i = 0; i < m_cells.size(); ++i) {
            m_cells[i]->move(i % columns * CellSize.width(),
                             i / columns * CellSize.height());
        }
        const int rows = (int(m_cells.size()) + columns - 1) / columns;
        setFixedHeight(rows * CellSize.height());
    }

private:
    QList<QWidget *> m_cells;
};

} // namespace

ThemeList::ThemeList(QWidget *parent)
    : QScrollArea(parent)
{
    setWidgetResizable(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setFrameShape(QFrame::NoFrame);
    clear();
}

void ThemeList::clear()
{
    m_cells.clear();
    auto *content = new QWidget;
    content->setObjectName(QStringLiteral("themeListContent"));
    content->setStyleSheet(Aero::panelSheet(QStringLiteral("themeListContent"),
                                            Aero::Palette::Surface));
    m_column = new QVBoxLayout(content);
    m_column->setContentsMargins(10, 4, 10, 8);
    m_column->setSpacing(0);
    // Deletes the old content
    setWidget(content);
}

void ThemeList::addGroup(const QString &title, const QList<DesktopTheme> &themes,
                         QWidget *links)
{
    m_column->addLayout(Win7::sectionHeading(
        QStringLiteral("%1 (%2)").arg(title).arg(themes.size()), nullptr, nullptr,
        Aero::Palette::HeadingText));
    m_column->addSpacing(9);

    if (!themes.isEmpty()) {
        auto *grid = new ThemeGrid;
        for (const DesktopTheme &theme : themes) {
            auto *cell = new ThemeCell(theme, grid);
            // Queued, as the answer may rebuild the list the cell is in
            cell->onClick = [this, theme]() {
                QMetaObject::invokeMethod(this, [this, theme]() {
                    emit themeClicked(theme);
                }, Qt::QueuedConnection);
            };
            cell->onDelete = [this, theme]() {
                QMetaObject::invokeMethod(this, [this, theme]() {
                    emit deleteRequested(theme);
                }, Qt::QueuedConnection);
            };
            grid->add(cell);
            m_cells << cell;
        }
        m_column->addWidget(grid);
        m_column->addSpacing(10);
    }
    if (links) {
        m_column->addSpacing(8);
        m_column->addWidget(links, 0, Qt::AlignRight);
        m_column->addSpacing(5);
    }
}

void ThemeList::setCurrentBackground(const QStringList &pictures)
{
    for (ThemeCell *cell : std::as_const(m_cells)) {
        if (cell->theme().wallpapers.isEmpty())
            cell->setPaths(pictures);
    }
}

void ThemeList::finish()
{
    m_column->addStretch(1);

    QStringList missing;
    for (ThemeCell *cell : std::as_const(m_cells)) {
        cell->setPictures(m_pictures);
        for (const QString &path : cell->paths()) {
            if (!m_pictures.contains(path) && !missing.contains(path))
                missing << path;
        }
    }
    if (missing.isEmpty())
        return;
    Win7::runAsync(this, [missing]() {
        QHash<QString, QImage> pictures;
        for (const QString &path : missing)
            pictures.insert(path, readPicture(path));
        return pictures;
    }, [this](const QHash<QString, QImage> &pictures) {
        m_pictures.insert(pictures);
        for (ThemeCell *cell : std::as_const(m_cells))
            cell->setPictures(m_pictures);
        emit picturesReady();
    });
}

QImage ThemeList::picture(const QString &path) const
{
    return m_pictures.value(path);
}

void ThemeList::setCurrent(DesktopTheme::Kind kind, const QString &id)
{
    for (ThemeCell *cell : std::as_const(m_cells))
        cell->setCurrent(cell->theme().kind == kind && cell->theme().id == id);
}

} // namespace ControlPanel
