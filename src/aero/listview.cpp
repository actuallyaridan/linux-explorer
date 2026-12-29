#include "listview.h"

#include "palette.h"
#include "text.h"

#include <QAbstractItemView>
#include <QFontMetrics>
#include <QFrame>
#include <QHeaderView>
#include <QMouseEvent>
#include <QObject>
#include <QTreeView>

namespace Aero {

namespace {

// Watches the mouse for deselectOnEmptyClick(), and never takes a click away
// from the widget it was meant for
class EmptyClickFilter : public QObject {
public:
    EmptyClickFilter(QWidget *watched, const QList<QAbstractItemView *> &views)
        : QObject(watched)
        , m_views(views)
    {
        watched->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::MouseButtonPress)
            pressed(watched, static_cast<QMouseEvent *>(event));
        return QObject::eventFilter(watched, event);
    }

private:
    void pressed(QObject *watched, QMouseEvent *event)
    {
        // Held down to add to a selection, so a near miss must not lose it
        if (event->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier))
            return;

        for (QAbstractItemView *view : std::as_const(m_views)) {
            const bool onItem = watched == view->viewport()
                && view->indexAt(event->position().toPoint()).isValid();
            if (!onItem)
                view->clearSelection();
        }
    }

    QList<QAbstractItemView *> m_views;
};

} // namespace

void configureListTree(QTreeView *tree)
{
    tree->setRootIsDecorated(false);
    tree->setItemsExpandable(false);
    tree->setIndentation(0);
    tree->setUniformRowHeights(true);
    tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    tree->setSelectionBehavior(QAbstractItemView::SelectRows);
    // Qt's default would turn a double click into an inline rename instead of
    // opening the item, and renaming is left to the application on F2
    tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tree->setAlternatingRowColors(false);
    tree->setFrameShape(QFrame::NoFrame);
    // Before sorting is enabled, which immediately re sorts by the indicator,
    // and the indicator starts out descending
    tree->header()->setSortIndicator(0, Qt::AscendingOrder);
    tree->setSortingEnabled(true);
    tree->header()->setDefaultAlignment(Qt::AlignLeft);
    tree->header()->setStretchLastSection(true);
    setPointSize(tree->header(), 9);
    // Win7 headers have no dividers and no rule beneath
    tree->header()->setStyleSheet(
        QStringLiteral("QHeaderView::section {"
                       "  background: %1;"
                       "  border: none;"
                       "  padding: 4px;"
                       "  font-size: 9pt;"
                       "}").arg(QLatin1String(Palette::Surface)));
    // Pinned rather than left to the size hint, which is cached before the app
    // wide stylesheet polishes the widget and comes out twice as tall
    const QFontMetrics metrics(tree->header()->font());
    const int padding = 4;
    tree->header()->setFixedHeight(metrics.height() + 2 * padding + 1);
}

void deselectOnEmptyClick(QAbstractItemView *view)
{
    new EmptyClickFilter(view->viewport(), { view });
}

void deselectOnEmptyClick(QWidget *page, const QList<QAbstractItemView *> &views)
{
    for (QAbstractItemView *view : views)
        deselectOnEmptyClick(view);
    new EmptyClickFilter(page, views);
}

} // namespace Aero
