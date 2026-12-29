#pragma once

// The Windows 7 column list, a flat borderless tree used as a table

#include <QList>

class QAbstractItemView;
class QTreeView;
class QWidget;

namespace Aero {

// Styling is scoped to the header, so the body keeps the real Qt style
void configureListTree(QTreeView *tree);

// Clicking next to the items deselects, which Qt leaves out for lists where
// only one item can be selected
void deselectOnEmptyClick(QAbstractItemView *view);

// The same for a page around several lists, which are only as tall as their
// items, so that most of the empty space is the page's
void deselectOnEmptyClick(QWidget *page, const QList<QAbstractItemView *> &views);

} // namespace Aero
