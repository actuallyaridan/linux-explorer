#include "ui/control/pages/FontsPage.h"

#include "ui/MessageBoxes.h"
#include "ui/PropertiesDialog.h"
#include "ui/control/Commands.h"
#include "ui/control/FontIcon.h"
#include "ui/control/ListTable.h"
#include "ui/control/SummaryPane.h"
#include "ui/control/Win7Ui.h"
#include "aero/taskdialog.h"

#include <KIO/CopyJob>
#include <KFileItem>

#include <QAbstractTableModel>
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QFileInfo>
#include <QFontDatabase>
#include <QKeyEvent>
#include <QListView>
#include <QMenu>
#include <QMimeData>
#include <QPixmapCache>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSortFilterProxyModel>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QTextLayout>
#include <QTreeView>
#include <QUrl>

namespace ControlPanel {

namespace {

const QString kViewKey = QStringLiteral("ControlPanel/Fonts/view");

QIcon fontsIcon()
{
    return Aero::themeIcon({"preferences-desktop-font", "folder"});
}

QString stylesOf(const FontFamily &family)
{
    QStringList styles;
    for (const FontFace &face : family.faces)
        styles << face.style;
    return styles.join(QStringLiteral("; "));
}

QString visibility(const FontFamily &family)
{
    if (family.hidden)
        return QStringLiteral("Hide");
    return QStringLiteral("Show");
}

} // namespace

// The fonts, or the styles of one font, each a row
class FontModel : public QAbstractTableModel {
public:
    enum Column { Name = 0, Styles, Visibility, DesignedFor, Files, ColumnCount };

    using QAbstractTableModel::QAbstractTableModel;

    struct Row {
        QString name;
        QString styles;
        FontFamily family;
        // The style itself inside a font, and its most ordinary one outside
        FontFace face;
        // Opens as a folder of styles
        bool stack = false;

        QStringList files() const
        {
            if (stack)
                return family.files();
            return face.files;
        }
    };

    void setRows(const QList<Row> &rows)
    {
        beginResetModel();
        m_rows = rows;
        endResetModel();
    }

    const Row &row(int index) const { return m_rows.at(index); }

    int rowCount(const QModelIndex &parent = {}) const override
    {
        if (parent.isValid())
            return 0;
        return m_rows.size();
    }

    int columnCount(const QModelIndex & = {}) const override { return ColumnCount; }

    QVariant headerData(int section, Qt::Orientation orientation, int role) const override
    {
        if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
            return {};
        switch (section) {
        case Name:        return QStringLiteral("Name");
        case Styles:      return QStringLiteral("Font style");
        case Visibility:  return QStringLiteral("Show/hide");
        case DesignedFor: return QStringLiteral("Designed for");
        case Files:       return QStringLiteral("Font file names");
        }
        return {};
    }

    QVariant data(const QModelIndex &index, int role) const override
    {
        const Row &row = m_rows.at(index.row());
        if (role == Qt::ForegroundRole && row.family.hidden)
            return QColor(0x80, 0x80, 0x80);
        if (role == Qt::ToolTipRole && index.column() == Name)
            return QStringLiteral("%1\nFont style: %2\nDesigned for: %3")
                .arg(row.name, row.styles, row.family.designedFor);
        if (role != Qt::DisplayRole)
            return {};
        switch (index.column()) {
        case Name:        return row.name;
        case Styles:      return row.styles;
        case Visibility:  return visibility(row.family);
        case DesignedFor: return row.family.designedFor;
        case Files: {
            QStringList names;
            const QStringList files = row.files();
            for (const QString &file : files)
                names << QFileInfo(file).fileName();
            names.removeDuplicates();
            return names.join(QStringLiteral("; "));
        }
        }
        return {};
    }

    static FontIcon icon(const Row &row)
    {
        QFont font(row.family.name);
        font.setStyleName(row.face.style);
        return { font, row.family.sample, row.stack,
                 row.family.hidden || row.family.foreign };
    }

    // Kept once drawn, as a font takes a moment to load
    static QPixmap picture(const Row &row, int size, qreal ratio)
    {
        const FontIcon drawn = icon(row);
        const QString key = QStringLiteral("font icon %1 %2 %3 %4 %5 %6")
            .arg(row.family.name, row.face.style)
            .arg(size).arg(ratio).arg(drawn.stack).arg(drawn.faded);
        QPixmap result;
        if (!QPixmapCache::find(key, &result)) {
            result = drawn.pixmap(size, ratio);
            QPixmapCache::insert(key, result);
        }
        return result;
    }

private:
    QList<Row> m_rows;
};

class FontSortModel : public QSortFilterProxyModel {
public:
    explicit FontSortModel(QObject *parent) : QSortFilterProxyModel(parent)
    {
        setSortCaseSensitivity(Qt::CaseInsensitive);
        setFilterCaseSensitivity(Qt::CaseInsensitive);
        setFilterKeyColumn(FontModel::Name);
    }

    // In Regular, Italic, Bold order within a font, rather than by name
    bool keepOrder = false;

protected:
    bool lessThan(const QModelIndex &left, const QModelIndex &right) const override
    {
        if (keepOrder && left.column() == FontModel::Name)
            return left.row() < right.row();
        return QSortFilterProxyModel::lessThan(left, right);
    }
};

// Draws a font in both lists, the table only having its icon added
class FontItemDelegate : public QStyledItemDelegate {
public:
    FontItemDelegate(const FontModel *model, const FontSortModel *sorted, QObject *parent)
        : QStyledItemDelegate(parent), m_model(model), m_sorted(sorted)
    {
    }

    int iconSize = FontIcon::LargeSize;
    // Beside the icon instead of under it
    bool textBeside = false;

    QSize sizeHint(const QStyleOptionViewItem &option,
                   const QModelIndex &index) const override
    {
        const QFontMetrics metrics(option.font);
        if (textBeside)
            return QSize(230, qMax(iconSize, metrics.height()) + 4);
        // As tall as its name, and a row is as tall as the tallest in it
        const int lines = wrapped(index.data().toString(), option.font).size();
        return QSize(cellWidth(), textTop() + lines * metrics.height() + kBottomGap);
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        QStyleOptionViewItem item = option;
        initStyleOption(&item, index);
        const QStyle *style = item.widget->style();
        style->drawPrimitive(QStyle::PE_PanelItemViewItem, &item, painter, item.widget);

        const QRect cell = option.rect;
        const FontModel::Row &row = m_model->row(m_sorted->mapToSource(index).row());
        const QPixmap picture = FontModel::picture(row, iconSize,
                                                   item.widget->devicePixelRatioF());
        painter->save();
        painter->setFont(item.font);
        painter->setPen(item.palette.color(QPalette::Text));
        if (row.family.hidden)
            painter->setPen(QColor(0x80, 0x80, 0x80));

        if (textBeside) {
            painter->drawPixmap(cell.left() + 3,
                                cell.top() + (cell.height() - iconSize) / 2, picture);
            const QRect text = cell.adjusted(iconSize + 8, 0, -4, 0);
            const QString name = item.fontMetrics.elidedText(index.data().toString(),
                                                             Qt::ElideRight, text.width());
            painter->drawText(text, Qt::AlignLeft | Qt::AlignVCenter, name);
        } else {
            // The top of the picture is empty, and may start above the cell
            painter->drawPixmap(cell.left() + (cell.width() - iconSize) / 2,
                                cell.top() + pictureTop(), picture);
            QRect line(cell.left(), cell.top() + textTop(), cell.width(),
                       item.fontMetrics.height());
            const QStringList lines = wrapped(index.data().toString(), item.font);
            for (const QString &text : lines) {
                painter->drawText(line, Qt::AlignCenter, text);
                line.translate(0, line.height());
            }
        }
        painter->restore();
    }

private:
    // Win7's, around its large icons
    static constexpr int kSideGap = 11;
    static constexpr int kBottomGap = 5;
    static constexpr int kMaxLines = 3;
    static constexpr int kSmallestText = 74;

    int textWidth() const { return qMax(iconSize, kSmallestText); }
    int cellWidth() const { return textWidth() + 2 * kSideGap; }
    // The picture's empty edges are part of the space around it
    int pictureTop() const { return qRound(4 - iconSize * 6.0 / FontIcon::LargeSize); }
    int textTop() const
    {
        return pictureTop() + qRound(iconSize * 87.0 / FontIcon::LargeSize) + 12;
    }

    QStringList wrapped(const QString &text, const QFont &font) const
    {
        QTextOption wrap;
        wrap.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        QTextLayout layout(text, font);
        layout.setTextOption(wrap);
        layout.beginLayout();
        QStringList lines;
        for (QTextLine line = layout.createLine(); line.isValid();
             line = layout.createLine()) {
            line.setLineWidth(textWidth());
            if (lines.size() == kMaxLines - 1) {
                lines << QFontMetrics(font).elidedText(text.mid(line.textStart()),
                                                       Qt::ElideRight, textWidth());
                break;
            }
            lines << text.mid(line.textStart(), line.textLength()).trimmed();
        }
        layout.endLayout();
        return lines;
    }

    const FontModel *m_model;
    const FontSortModel *m_sorted;
};

// The table's first column, a small picture before the name
class FontNameDelegate : public ListTable::CellDelegate {
public:
    FontNameDelegate(const FontModel *model, const FontSortModel *sorted, QObject *parent)
        : ListTable::CellDelegate(parent), m_model(model), m_sorted(sorted)
    {
    }

protected:
    void initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const override
    {
        QStyledItemDelegate::initStyleOption(option, index);
        const FontModel::Row &row = m_model->row(m_sorted->mapToSource(index).row());
        const qreal ratio = option->widget ? option->widget->devicePixelRatioF() : 1;
        option->features |= QStyleOptionViewItem::HasDecoration;
        option->decorationSize = QSize(16, 16);
        option->icon = QIcon(FontModel::picture(row, 16, ratio));
    }

private:
    const FontModel *m_model;
    const FontSortModel *m_sorted;
};

class FontListView : public QListView {
public:
    explicit FontListView(QWidget *parent = nullptr) : QListView(parent)
    {
        setFrameShape(QFrame::NoFrame);
        setMovement(QListView::Static);
        setFlow(QListView::LeftToRight);
        setWrapping(true);
        setResizeMode(QListView::Adjust);
        setSelectionMode(QAbstractItemView::ExtendedSelection);
        setSelectionRectVisible(true);
        setEditTriggers(QAbstractItemView::NoEditTriggers);
        setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setMouseTracking(true);
        setViewportMargins(7, 5, 0, 0);
        Aero::setPointSize(this, 9);
    }

    // After the delegate's sizes change, which the list cannot notice itself
    void layOutAgain() { scheduleDelayedItemsLayout(); }
};

// Sidebar
QList<SidebarLink> FontsPage::sidebarLinks()
{
    return {
        Nav::command("Font settings", kcm("kcm_fonts")),
        Nav::plain("Get more font information online"),
        Nav::command("Adjust ClearType text", kcm("kcm_fonts")),
        Nav::plain("Find a character"),
        Nav::plain("Change font size"),
    };
}

QList<SidebarLink> FontsPage::sidebarSeeAlso()
{
    return {
        Nav::plain("Text Services and Input Language"),
        Nav::to("Personalization", PageId::Personalization),
    };
}

// Page
FontsPage::FontsPage(QScrollArea *sidebar, const QString &family, QWidget *parent)
    : QWidget(parent)
    , m_family(family)
{
    // Programs and Features' frame, with the toolbar, the list and the details
    // pane reaching the edges and only the title set in
    auto *contentV = Win7::pageScaffold(this, sidebar, /*bottomMargin=*/0);
    contentV->setContentsMargins(0, 0, 0, 0);

    Win7::addListTitle(contentV,
        "Preview, delete, or show and hide the fonts installed on your computer");
    contentV->addWidget(buildCommandBar());
    contentV->addWidget(buildList(), 1);

    m_details = new SummaryPane;
    contentV->addWidget(m_details);

    int view = QSettings().value(kViewKey, int(ViewMode::LargeIcons)).toInt();
    if (view < int(ViewMode::ExtraLargeIcons) || view > int(ViewMode::Details))
        view = int(ViewMode::LargeIcons);
    setViewMode(ViewMode(view));
    load();
}

QWidget *FontsPage::buildCommandBar()
{
    QHBoxLayout *row = nullptr;
    QFrame *bar = Win7::commandBar(&row);
    new Win7::CommandBarRule(bar);

    auto *organize = new Aero::MenuButton("Organize");
    organize->setPopupMode(QToolButton::InstantPopup);
    auto *organizeMenu = new QMenu(organize);
    connect(organizeMenu, &QMenu::aboutToShow, this, [this, organizeMenu]() {
        organizeMenu->clear();
        fillMenu(organizeMenu);
        organizeMenu->addSeparator();
        organizeMenu->addAction("Select all", this, [this]() { currentView()->selectAll(); });
        organizeMenu->addAction("Folder and search options", this,
                                &FontsPage::folderOptionsRequested);
        organizeMenu->addSeparator();
        organizeMenu->addAction("Close", this, [this]() { window()->close(); });
    });
    organize->setMenu(organizeMenu);
    row->addWidget(organize);

    // Only there while something is selected
    const auto addCommand = [this, row](const QString &text, void (FontsPage::*slot)()) {
        auto *button = new Aero::MenuButton(text);
        button->setShowArrow(false);
        button->hide();
        connect(button, &QToolButton::clicked, this, slot);
        row->addWidget(button);
        return button;
    };
    m_openButton = addCommand("Preview", &FontsPage::openSelected);
    m_deleteButton = addCommand("Delete", &FontsPage::deleteSelected);
    m_hideButton = addCommand("Hide", &FontsPage::toggleHidden);
    row->addStretch(1);

    auto *viewMenu = new QMenu(bar);
    auto *modes = new QActionGroup(viewMenu);
    const std::pair<const char *, ViewMode> choices[] = {
        { "Extra large icons", ViewMode::ExtraLargeIcons },
        { "Large icons",       ViewMode::LargeIcons },
        { "Medium icons",      ViewMode::MediumIcons },
        { "Small icons",       ViewMode::SmallIcons },
        { "Details",           ViewMode::Details },
    };
    for (const auto &[text, mode] : choices) {
        QAction *action = viewMenu->addAction(text);
        action->setCheckable(true);
        action->setData(int(mode));
        modes->addAction(action);
        connect(action, &QAction::triggered, this, [this, mode]() {
            QSettings().setValue(kViewKey, int(mode));
            setViewMode(mode);
        });
    }
    connect(viewMenu, &QMenu::aboutToShow, this, [modes]() {
        const int current = QSettings().value(kViewKey, int(ViewMode::LargeIcons)).toInt();
        for (QAction *action : modes->actions())
            action->setChecked(action->data().toInt() == current);
    });
    m_viewButton = Win7::addViewButton(row, viewMenu, QIcon());
    Win7::addHelpButton(row, this);
    return bar;
}

QWidget *FontsPage::buildList()
{
    m_model = new FontModel(this);
    m_sorted = new FontSortModel(this);
    m_sorted->keepOrder = !m_family.isEmpty();
    m_sorted->setSourceModel(m_model);

    m_delegate = new FontItemDelegate(m_model, m_sorted, this);
    m_icons = new FontListView;
    m_icons->setModel(m_sorted);
    m_icons->setItemDelegate(m_delegate);

    m_table = new ListTable::Tree<QTreeView>;
    m_table->setModel(m_sorted);
    ListTable::setUp(m_table);
    m_table->setItemDelegateForColumn(FontModel::Name,
                                      new FontNameDelegate(m_model, m_sorted, this));
    m_table->setColumnWidth(FontModel::Name, 230);
    m_table->setColumnWidth(FontModel::Styles, 170);
    m_table->setColumnWidth(FontModel::Visibility, 80);
    m_table->setColumnWidth(FontModel::DesignedFor, 110);
    m_table->setColumnWidth(FontModel::Files, 260);
    // One selection, so it stays when the view changes
    m_table->setSelectionModel(m_icons->selectionModel());
    connect(m_icons->selectionModel(), &QItemSelectionModel::selectionChanged,
            this, &FontsPage::selectionChanged);

    m_views = new QStackedWidget;
    for (QAbstractItemView *view : { static_cast<QAbstractItemView *>(m_icons),
                                     static_cast<QAbstractItemView *>(m_table) }) {
        QPalette palette = view->palette();
        palette.setColor(QPalette::Base, QColor::fromRgba(ListTable::Background));
        palette.setColor(QPalette::Window, QColor::fromRgba(ListTable::Background));
        view->setPalette(palette);
        view->installEventFilter(this);
        view->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(view, &QAbstractItemView::doubleClicked, this, &FontsPage::open);
        connect(view, &QWidget::customContextMenuRequested, this,
                [this, view](const QPoint &position) {
            if (!view->indexAt(position).isValid())
                return;
            QMenu menu(this);
            fillMenu(&menu);
            menu.exec(view->viewport()->mapToGlobal(position));
        });
        m_views->addWidget(view);
    }

    m_message = Aero::label(QString(), 9, Aero::Palette::MutedText);
    m_message->setParent(m_views);
    m_message->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    m_message->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_views->installEventFilter(this);
    return m_views;
}

void FontsPage::setViewMode(ViewMode mode)
{
    if (mode == ViewMode::Details)
        m_viewButton->setIcon(Aero::themeIcon({"view-list-tree", "view-list-details"}));
    else
        m_viewButton->setIcon(Aero::themeIcon({"image-x-generic", "view-list-icons"}));

    if (mode == ViewMode::Details) {
        m_views->setCurrentWidget(m_table);
        m_message->raise();
        return;
    }

    m_delegate->textBeside = mode == ViewMode::SmallIcons;
    switch (mode) {
    case ViewMode::ExtraLargeIcons: m_delegate->iconSize = 256; break;
    case ViewMode::MediumIcons:     m_delegate->iconSize = 48; break;
    case ViewMode::SmallIcons:      m_delegate->iconSize = 16; break;
    default:                        m_delegate->iconSize = FontIcon::LargeSize; break;
    }
    m_views->setCurrentWidget(m_icons);
    m_message->raise();
    m_icons->layOutAgain();
}

QAbstractItemView *FontsPage::currentView() const
{
    return static_cast<QAbstractItemView *>(m_views->currentWidget());
}

// Loading
void FontsPage::load()
{
    m_loading = true;
    m_views->setCursor(Qt::BusyCursor);
    if (m_model->rowCount() == 0)
        m_message->setText("Searching for installed fonts...");
    selectionChanged();
    Win7::runAsync(this, &FontList::gather, [this](const QList<FontFamily> &fonts) {
        showFonts(fonts);
    });
}

void FontsPage::showFonts(const QList<FontFamily> &fonts)
{
    m_loading = false;
    m_views->unsetCursor();
    m_families = fonts;

    QList<FontModel::Row> rows;
    for (const FontFamily &family : fonts) {
        const bool inside = !m_family.isEmpty();
        if (inside && family.name.compare(m_family, Qt::CaseInsensitive) != 0)
            continue;

        // This program does not have a font that was hidden when it started
        if (family.hidden && !QFontDatabase::hasFamily(family.name)) {
            const QStringList files = family.files();
            for (const QString &file : files)
                QFontDatabase::addApplicationFont(file);
        }

        if (inside) {
            for (const FontFace &face : family.faces) {
                rows << FontModel::Row{ family.name + QLatin1Char(' ') + face.style,
                                        face.style, family, face, false };
            }
        } else {
            rows << FontModel::Row{ family.displayName(), stylesOf(family), family,
                                    family.regular(), family.faces.size() > 1 };
        }
    }

    // Where the user was, when this is not the first time
    const int position = currentView()->verticalScrollBar()->value();
    QStringList selected;
    const QList<int> before = selectedRows();
    for (int row : before)
        selected << m_model->row(row).name;
    m_model->setRows(rows);
    if (rows.isEmpty())
        m_message->setText("No fonts were found.");
    else
        setFilter(m_filter);
    QItemSelection selection;
    for (int i = 0; i < rows.size(); ++i) {
        const QModelIndex index = m_sorted->mapFromSource(m_model->index(i, 0));
        if (index.isValid() && selected.contains(rows.at(i).name))
            selection.select(index, index);
    }
    m_icons->selectionModel()->select(selection, QItemSelectionModel::Select
                                                     | QItemSelectionModel::Rows);
    if (position > 0) {
        m_icons->doItemsLayout();
        currentView()->verticalScrollBar()->setValue(position);
    }
    selectionChanged();
}

void FontsPage::setFilter(const QString &text)
{
    m_filter = text;
    m_sorted->setFilterFixedString(text.trimmed());
    if (m_loading)
        return;
    if (m_model->rowCount() > 0 && m_sorted->rowCount() == 0)
        m_message->setText("No items match your search.");
    else if (m_model->rowCount() > 0)
        m_message->clear();
    selectionChanged();
}

// Selection
QList<int> FontsPage::selectedRows() const
{
    QList<int> rows;
    const QModelIndexList indexes = m_icons->selectionModel()->selectedIndexes();
    for (const QModelIndex &index : indexes) {
        const int row = m_sorted->mapToSource(index).row();
        if (!rows.contains(row))
            rows << row;
    }
    return rows;
}

void FontsPage::selectionChanged()
{
    // Called once while the page is still being put together
    if (!m_details)
        return;

    const QList<int> rows = selectedRows();
    const bool one = rows.size() == 1;
    m_openButton->setVisible(one);
    m_deleteButton->setVisible(!rows.isEmpty());
    // The styles of a font are hidden together
    m_hideButton->setVisible(!rows.isEmpty());

    if (rows.isEmpty()) {
        const int count = m_sorted->rowCount();
        QString text = QStringLiteral("%1 items").arg(count);
        if (count == 1)
            text = QStringLiteral("1 item");
        if (m_loading && count == 0)
            text.clear();
        m_details->showCount(fontsIcon(), text);
        return;
    }

    const FontModel::Row &first = m_model->row(rows.first());
    if (first.stack)
        m_openButton->setText("Open");
    else
        m_openButton->setText("Preview");
    if (first.family.hidden)
        m_hideButton->setText("Show");
    else
        m_hideButton->setText("Hide");

    if (!one) {
        m_details->showCount(fontsIcon(),
                             QStringLiteral("%1 items selected").arg(rows.size()));
        return;
    }
    const QPixmap picture = FontModel::picture(first, 48, devicePixelRatioF());
    m_details->showItem(QIcon(picture), first.name, {},
        { { "Font style", m_details->fontMetrics().elidedText(first.styles,
                                                              Qt::ElideRight, 260) },
          { "Show/hide", visibility(first.family) },
          { "Designed for", first.family.designedFor } });
}

// Commands
void FontsPage::open(const QModelIndex &index)
{
    if (!index.isValid())
        return;
    const FontModel::Row &row = m_model->row(m_sorted->mapToSource(index).row());
    if (row.stack)
        emit familyOpened(row.family.name);
    else
        launchDetached(this, { "kfontview", row.face.files.first() });
}

void FontsPage::openSelected()
{
    const QList<int> rows = selectedRows();
    if (rows.size() == 1)
        open(m_sorted->mapFromSource(m_model->index(rows.first(), 0)));
}

void FontsPage::copySelected()
{
    QList<QUrl> urls;
    const QList<int> rows = selectedRows();
    for (int row : rows) {
        const QStringList files = m_model->row(row).files();
        for (const QString &file : files) {
            const QUrl url = QUrl::fromLocalFile(file);
            if (!urls.contains(url))
                urls << url;
        }
    }
    if (urls.isEmpty())
        return;
    auto *data = new QMimeData;
    data->setUrls(urls);
    QApplication::clipboard()->setMimeData(data);
}

bool FontsPage::refuseProtected(const QString &title, const QString &reason)
{
    const QList<int> rows = selectedRows();
    for (int row : rows) {
        const QString name = m_model->row(row).family.name;
        if (FontList::isProtected(name)) {
            MessageBoxes::showError(this, title, reason.arg(name),
                                    "Your desktop is using it.");
            return true;
        }
    }
    return false;
}

void FontsPage::deleteSelected()
{
    const QList<int> rows = selectedRows();
    if (rows.isEmpty())
        return;
    const QString title = QStringLiteral("Delete Font");
    if (refuseProtected(title, "The '%1' font is a protected system font and "
                               "cannot be deleted."))
        return;

    QStringList files;
    QStringList names;
    for (int row : rows) {
        names << m_model->row(row).name;
        files << m_model->row(row).files();
    }
    files.removeDuplicates();

    // Moving a file away takes write access to its folder
    for (const QString &file : std::as_const(files)) {
        if (QFileInfo(QFileInfo(file).path()).isWritable())
            continue;

        QProcess pacman;
        pacman.start("pacman", { "-Qoq", file });
        pacman.waitForFinished(5000);
        const QString package =
            QString::fromUtf8(pacman.readAllStandardOutput()).section('\n', 0, 0);
        if (!package.isEmpty()) {
            MessageBoxes::showError(this, title,
                QStringLiteral("This font was installed with the \"%1\" package.")
                    .arg(package),
                "To delete it, uninstall that package.");
            return;
        }
        // For all users, which KDE's font manager can ask for permission for
        MessageBoxes::showInformation(this, title,
            "This font is installed for everyone on this computer.",
            "Click OK to open the font manager, where you can delete it.");
        launchDetached(this, kcm("kcm_fontinst"));
        return;
    }

    // One file can hold several fonts, which then go together
    QStringList others;
    for (const FontFamily &family : std::as_const(m_families)) {
        for (const FontFace &face : family.faces) {
            for (const QString &file : face.files) {
                const QString name = family.name + QLatin1Char(' ') + face.style;
                if (files.contains(file) && !names.contains(name)
                    && !names.contains(family.name))
                    others << name;
            }
        }
    }
    others.removeDuplicates();
    for (const QString &other : std::as_const(others)) {
        for (const FontFamily &family : std::as_const(m_families)) {
            if (other.startsWith(family.name + QLatin1Char(' '))
                && FontList::isProtected(family.name)) {
                MessageBoxes::showError(this, title,
                    QStringLiteral("The '%1' font is in the same file and cannot be "
                                   "deleted.").arg(other),
                    "Your desktop is using it.");
                return;
            }
        }
    }

    Aero::TaskDialog dialog(this, title, Aero::themeIcon({"dialog-warning"}));
    QString question = QStringLiteral("Are you sure you want to move these %1 fonts to "
                                      "the Recycle Bin?").arg(rows.size());
    if (rows.size() == 1)
        question = QStringLiteral("Are you sure you want to move the '%1' font to the "
                                  "Recycle Bin?").arg(names.first());
    dialog.addLine(Aero::label(question, 9));
    if (!others.isEmpty()) {
        dialog.addLine(Aero::label(QStringLiteral("These are in the same files and go "
                                                  "with it: %1").arg(others.join(", ")), 9));
    }
    connect(dialog.addButton("Yes"), &QPushButton::clicked, &dialog, &QDialog::accept);
    connect(dialog.addButton("No"), &QPushButton::clicked, &dialog, &QDialog::reject);
    dialog.lockSize(420);
    if (dialog.exec() != QDialog::Accepted)
        return;

    QList<QUrl> urls;
    for (const QString &file : std::as_const(files))
        urls << QUrl::fromLocalFile(file);
    KIO::CopyJob *job = KIO::trash(urls, KIO::HideProgressInfo);
    connect(job, &KJob::result, this, [this, title](KJob *done) {
        if (done->error())
            MessageBoxes::showError(this, title, "The font could not be deleted.",
                                    done->errorString());
        load();
    });
}

void FontsPage::toggleHidden()
{
    const QList<int> rows = selectedRows();
    if (rows.isEmpty())
        return;
    const bool hide = !m_model->row(rows.first()).family.hidden;
    const QString title = QStringLiteral("Fonts");
    if (hide && refuseProtected(title, "The '%1' font is a protected system font and "
                                       "cannot be hidden."))
        return;

    QStringList families;
    for (int row : rows)
        families << m_model->row(row).family.name;
    families.removeDuplicates();
    if (!FontList::setHidden(families, hide)) {
        MessageBoxes::showError(this, title, "The font settings could not be saved.");
        return;
    }
    load();
}

void FontsPage::showProperties()
{
    const QList<int> rows = selectedRows();
    if (rows.size() != 1)
        return;
    const QUrl file = QUrl::fromLocalFile(m_model->row(rows.first()).face.files.first());
    PropertiesDialog dialog(KFileItem(file), this);
    dialog.exec();
}

void FontsPage::fillMenu(QMenu *menu)
{
    const QList<int> rows = selectedRows();
    const bool any = !rows.isEmpty();
    const bool one = rows.size() == 1;

    QAction *openAction = menu->addAction(m_openButton->text(), this,
                                          &FontsPage::openSelected);
    openAction->setEnabled(one);
    QFont bold = openAction->font();
    bold.setBold(true);
    openAction->setFont(bold);
    menu->addAction(m_hideButton->text(), this, &FontsPage::toggleHidden)->setEnabled(any);
    menu->addSeparator();
    menu->addAction("Copy", this, &FontsPage::copySelected)->setEnabled(any);
    menu->addAction("Delete", this, &FontsPage::deleteSelected)->setEnabled(any);
    menu->addSeparator();
    // A stack has several files, each with properties of its own
    menu->addAction("Properties", this, &FontsPage::showProperties)
        ->setEnabled(one && !m_model->row(rows.first()).stack);
}

bool FontsPage::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_views && event->type() == QEvent::Resize)
        m_message->setGeometry(0, 40, m_views->width(), 40);

    if (event->type() == QEvent::KeyPress && watched != m_views) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
            openSelected();
            return true;
        }
        if (key->key() == Qt::Key_Delete) {
            deleteSelected();
            return true;
        }
        if (key->matches(QKeySequence::Copy)) {
            copySelected();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

} // namespace ControlPanel
