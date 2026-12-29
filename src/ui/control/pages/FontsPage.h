#pragma once

#include "model/control/FontList.h"
#include "ui/control/PageId.h"

#include <QList>
#include <QWidget>

class QAbstractItemView;
class QLabel;
class QMenu;
class QModelIndex;
class QScrollArea;
class QStackedWidget;
class QToolButton;
class QTreeView;

class SummaryPane;

namespace ControlPanel {

class FontItemDelegate;
class FontListView;
class FontModel;
class FontSortModel;

// Win7's Fonts folder: every installed font as a sheet of paper with its own
// letters on it. A font with several styles is a stack that opens like a
// folder, and this is the page inside it as well
class FontsPage : public QWidget {
    Q_OBJECT

public:
    // Every font, or with a family's name the styles of that one
    explicit FontsPage(QScrollArea *sidebar, const QString &family = {},
                       QWidget *parent = nullptr);

    static QList<SidebarLink> sidebarLinks();
    static QList<SidebarLink> sidebarSeeAlso();

    // Shows only the fonts with this in their name, for the search box
    void setFilter(const QString &text);

signals:
    // A stack was opened
    void familyOpened(const QString &family);

    // Organize, Folder and search options
    void folderOptionsRequested();

protected:
    // The keys that open and delete, on whichever list is shown
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    // In the order of the menu, and stored as this number
    enum class ViewMode {
        ExtraLargeIcons = 0,
        LargeIcons,
        MediumIcons,
        SmallIcons,
        Details,
    };

    QWidget *buildCommandBar();
    QWidget *buildList();
    void setViewMode(ViewMode mode);

    void load();
    void showFonts(const QList<FontFamily> &fonts);
    void selectionChanged();
    QList<int> selectedRows() const;
    QAbstractItemView *currentView() const;

    void open(const QModelIndex &index);
    void openSelected();
    void copySelected();
    void deleteSelected();
    void toggleHidden();
    void showProperties();
    // Says so and returns true when the desktop needs one of the selected
    bool refuseProtected(const QString &title, const QString &reason);
    void fillMenu(QMenu *menu);

    QString m_family;
    QString m_filter;
    QList<FontFamily> m_families;

    FontModel *m_model = nullptr;
    FontSortModel *m_sorted = nullptr;
    QStackedWidget *m_views = nullptr;
    FontListView *m_icons = nullptr;
    QTreeView *m_table = nullptr;
    FontItemDelegate *m_delegate = nullptr;
    // Over the list, while it is empty
    QLabel *m_message = nullptr;
    bool m_loading = false;

    QToolButton *m_viewButton = nullptr;
    QToolButton *m_openButton = nullptr;
    QToolButton *m_deleteButton = nullptr;
    QToolButton *m_hideButton = nullptr;
    SummaryPane *m_details = nullptr;
};

} // namespace ControlPanel
