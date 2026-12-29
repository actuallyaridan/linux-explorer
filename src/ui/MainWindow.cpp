#include "MainWindow.h"
#include "Assets.h"
#include "AccessDialogs.h"
#include "Branding.h"
#include "ComputerModel.h"
#include "ComputerView.h"
#include "MessageBoxes.h"
#include "ui/control/Commands.h"
#include "ui/control/ControlPanelView.h"
#include "ui/control/PageRegistry.h"
#include "MenuEntries.h"
#include "DetailsPane.h"
#include "DirectoryModel.h"
#include "DriveLabel.h"
#include "AboutDialog.h"
#include "Archives.h"
#include "FileOps.h"
#include "FileView.h"
#include "aero/crumbbutton.h"
#include "aero/glass.h"
#include "aero/icons.h"
#include "Locations.h"
#include "MapDriveDialog.h"
#include "MountDialog.h"
#include "OptionsDialog.h"
#include "NavigationPane.h"
#include "PreviewPane.h"
#include "SearchQuery.h"
#include "Settings.h"
#include "TypedAddress.h"
#include "aero/buttons.h"
#include "aero/strips.h"
#include "aero/text.h"
#include "aero/artwork.h"
#include "data/control/Branding.h"

#include <KDirModel>
#include <KFileItemActions>
#include <KFileItemListProperties>
#include <KFilePlacesModel>
#include <KIO/FileSystemFreeSpaceJob>
#include <KIO/FileUndoManager>
#include <KIO/Global>
#include <KNewFileMenu>
#include <KProtocolInfo>
#include <KWindowSystem>
#include <KMessageWidget>

#include <AeroQt/insetwindow.h>
#include <AeroQt/navbuttons.h>

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QCompleter>
#include <QCursor>
#include <QDir>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QFrame>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLayoutItem>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QProgressBar>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QWindow>

#include <cerrno>
#include <sys/stat.h>

#include <QtGui/qpa/qplatformwindow_p.h>

namespace {

// The gap Win7 leaves between the navigation pane and the file list
constexpr int kListLeftMargin = 8;

// The width of the search box
constexpr int kSearchBoxWidth = 240;

// Long enough that ordinary local folders never show the placeholder at all
constexpr int kLoadingPlaceholderDelay = 400;

// The address bar's fill runs on a timer rather than on the listing, most
// directories reporting no progress at all and the rest reporting it late, so
// it creeps to a ceiling, waits there, then runs out once the folder lands
constexpr int kProgressCeiling = 80;
constexpr int kProgressTickInterval = 200;
constexpr int kProgressTickStep = 1;          // so the ceiling is sixteen seconds off

// Two pixels is the glass texture's own frame
constexpr int kPathProgressInset = 2;

// Faded rather than solid, the crumbs having to stay readable across it
constexpr qreal kPathProgressOpacity = 0.5;

constexpr int kProgressFinishDuration = 180;

constexpr int kNotificationDelay = 1000;
constexpr int kNotificationSlideDuration = 180;

// Or a directory with thousands of subfolders builds a menu off the screen
constexpr int kMaxCrumbMenuEntries = 60;

constexpr int kMaxRecentEntries = 15;

// In creation order, and owning nothing, windows deleting themselves on close
QList<MainWindow *> g_windows;

// Messages about missing folders that have no window behind them
int g_missingReports = 0;

// Only a definite no counts. A folder inside one the user may not enter looks
// missing to QFileInfo, and that one should offer administrator access instead
bool isMissing(const QUrl &url)
{
    if (!url.isLocalFile())
        return false;

    struct stat info;
    const QByteArray path = QFile::encodeName(url.toLocalFile());
    if (::stat(path.constData(), &info) == 0)
        return false;
    return errno == ENOENT || errno == ENOTDIR;
}

// Where a window may go in the current mode: with the Control Panel alone every
// location is its home page, and with it turned off its pages are Computer
QUrl locationForMode(const QUrl &url)
{
    const Settings::AppMode mode = Settings::appMode();
    const bool controlPanel = Locations::isControlPanel(url);

    if (mode == Settings::AppMode::ControlPanelOnly && !controlPanel)
        return Locations::controlPanel();
    if (mode == Settings::AppMode::ExplorerOnly && controlPanel)
        return Locations::computer();
    return url;
}

bool isDevicesAndPrinters(const QUrl &url)
{
    if (!Locations::isControlPanel(url))
        return false;
    const QString page = ControlPanel::PageRegistry::pathFor(
        ControlPanel::PageId::DevicesPrinters);
    return Locations::controlPanelPage(url) == page;
}

// Win7's address bar takes "Control Panel" typed as if it were a path, with
// the page after it, so this gives the location for that text and an invalid
// one for anything else, which is then read as an ordinary path
QUrl controlPanelFromTyped(const QString &text)
{
    const QString name = QStringLiteral("Control Panel");
    if (!text.startsWith(name, Qt::CaseInsensitive))
        return {};

    QString page = text.mid(name.length());
    page.replace(QLatin1Char('\\'), QLatin1Char('/'));

    // "Control Panels" is a name of its own rather than a page under it
    if (!page.isEmpty() && !page.startsWith(QLatin1Char('/')))
        return {};

    while (page.startsWith(QLatin1Char('/')))
        page.remove(0, 1);
    while (page.endsWith(QLatin1Char('/')))
        page.chop(1);
    return Locations::controlPanel(ControlPanel::View::resolvePath(page));
}

} // namespace

int MainWindow::openWindowCount()
{
    return g_windows.size();
}

bool MainWindow::isReportingMissing()
{
    return g_missingReports > 0;
}

MainWindow *MainWindow::openWindow(const QUrl &folder, const QList<QUrl> &selection,
                                   const QString &startupId)
{
    QUrl target = folder;
    if (!target.isValid()) {
        // A plain launch, which with the Control Panel alone opens it directly
        // rather than being redirected there with a notice
        if (Settings::appMode() == Settings::AppMode::ControlPanelOnly)
            target = Locations::controlPanel();
        else
            target = Locations::computer();
    }

    // Decided here rather than left to the new window, so a window already on
    // the allowed location is the one reused
    const QUrl allowed = locationForMode(target);
    const bool redirected = !allowed.matches(target, QUrl::StripTrailingSlash);
    target = allowed;

    // Win7 puts up the message alone, with no window behind it. Later rather
    // than now, since another program may be waiting for this call to return
    if (isMissing(target)) {
        ++g_missingReports;
        QTimer::singleShot(0, qApp, [target, startupId] {
            if (!startupId.isEmpty())
                KWindowSystem::setCurrentXdgActivationToken(startupId);
            AccessDialogs::showLocationMissing(nullptr, displayPath(target));
            --g_missingReports;
        });
        return nullptr;
    }

    // Two reveal requests for the same folder should end up as one window with
    // both files showing
    MainWindow *window = nullptr;
    for (MainWindow *candidate : std::as_const(g_windows)) {
        if (candidate->currentUrl().matches(target, QUrl::StripTrailingSlash)) {
            window = candidate;
            break;
        }
    }
    if (!window) {
        window = new MainWindow(target);
        window->show();
    }

    if (!selection.isEmpty())
        window->selectOnArrival(selection);

    if (redirected)
        window->showModeNotice();

    // Without the caller's token the window is stacked on top but left
    // unfocused, covering what the user was doing and still refusing their keys
    if (!startupId.isEmpty())
        KWindowSystem::setCurrentXdgActivationToken(startupId);
    window->show();
    window->raise();
    if (QWindow *handle = window->windowHandle())
        KWindowSystem::activateWindow(handle);

    return window;
}

MainWindow::Crumb MainWindow::driveFor(const QString &path) const
{
    KFilePlacesModel *places = m_places->placesModel();
    QString label;
    QUrl mountUrl;
    int bestLength = -1;

    for (int row = 0; row < places->rowCount(); ++row) {
        const QModelIndex index = places->index(row, 0);
        const KFilePlacesModel::GroupType group = places->groupType(index);
        if (group != KFilePlacesModel::DevicesType
            && group != KFilePlacesModel::RemovableDevicesType) {
            continue;
        }

        const QUrl deviceUrl = places->url(index);
        if (!deviceUrl.isLocalFile())
            continue;

        // Only a mount the path is on, so /media/a must not claim /media/ab
        const QString mount = QDir::cleanPath(deviceUrl.toLocalFile());
        const bool isRoot = (mount == QLatin1String("/"));
        QString mountPrefix = mount;
        if (!isRoot)
            mountPrefix += QLatin1Char('/');
        if (path != mount && !path.startsWith(mountPrefix))
            continue;

        // The longest match wins, the nearer mount being the one it is on
        if (mount.length() > bestLength) {
            bestLength = mount.length();
            // Never substituted, friendly mode renaming directories and not
            // drives
            label = DriveLabel::forPlace(places, index);
            mountUrl = deviceUrl;
        }
    }

    if (bestLength < 0) {
        // Nothing in the places model claims this path, which happens before
        // the model has finished populating
        return {tr("Local Disk"), QUrl::fromLocalFile(QStringLiteral("/"))};
    }
    return {label, mountUrl};
}

QList<MainWindow::Crumb> MainWindow::crumbsFor(const QUrl &url) const
{
    QList<Crumb> crumbs;

    // Win7's Control Panel trail starts at the Control Panel itself rather
    // than at Computer, and each page is a crumb the way a folder is
    if (Locations::isControlPanel(url)) {
        crumbs.append({tr("Control Panel"), Locations::controlPanel()});

        const QStringList segments = Locations::controlPanelPage(url).split(
            QLatin1Char('/'), Qt::SkipEmptyParts);
        QString walk;
        for (const QString &segment : segments) {
            if (!walk.isEmpty())
                walk += QLatin1Char('/');
            walk += segment;
            crumbs.append({ControlPanel::View::displayName(walk),
                           Locations::controlPanel(walk)});
        }
        return crumbs;
    }

    crumbs.append({tr("Computer"), Locations::computer()});

    if (Locations::isComputer(url))
        return crumbs;

    // Search results hang off the folder that was searched
    if (Locations::isSearch(url)) {
        const QUrl folder = Locations::searchFolder(url);
        crumbs = crumbsFor(folder);
        QString where;
        if (!crumbs.isEmpty())
            where = crumbs.last().label;
        crumbs.append({tr("Search Results in %1").arg(where), url});
        return crumbs;
    }

    // An archive is browsed at the path of the archive file itself, so the
    // trail runs through the real folders and carries on into it
    if (Archives::isInsideArchive(url)) {
        const QUrl archiveFile = Archives::archiveFileFor(url);
        if (archiveFile.isValid()) {
            crumbs = crumbsFor(KIO::upUrl(archiveFile));
            QUrl walk = archiveFile;
            walk.setScheme(url.scheme());
            crumbs.append({archiveFile.fileName(), walk});

            // Whatever is left is the path inside the archive
            const QString inside = url.path().mid(archiveFile.path().length());
            const QStringList segments =
                inside.split(QLatin1Char('/'), Qt::SkipEmptyParts);
            for (const QString &segment : segments) {
                walk.setPath(walk.path() + QLatin1Char('/') + segment);
                crumbs.append({segment, walk});
            }
            return crumbs;
        }
    }

    // An elevated view is an ordinary path served by a different worker, so it
    // gets the ordinary trail, and the targets stay elevated since a crumb
    // dropping back would take the window's privileges away halfway along
    if (url.scheme() == QLatin1String("admin")) {
        QUrl local = url;
        local.setScheme(QStringLiteral("file"));
        crumbs = crumbsFor(local);
        for (Crumb &crumb : crumbs) {
            if (crumb.target.isLocalFile())
                crumb.target.setScheme(QStringLiteral("admin"));
        }
        return crumbs;
    }

    if (!url.isLocalFile()) {
        // Remote and virtual locations hang straight off Computer
        QString label = url.scheme();
        if (url.scheme() == QLatin1String("trash")) {
            label = tr("Recycle Bin");
        } else if (url.scheme() == QLatin1String("remote")) {
            label = tr("Network");
        } else if (url.scheme() == QLatin1String("recentlyused")) {
            // The places model's Win7 name for this section
            label = url.path() == QLatin1String("/files") ? tr("Recent Files")
                                                          : tr("Recent Places");
        }
        crumbs.append({label, url});
        return crumbs;
    }

    const QString path = QDir::cleanPath(url.toLocalFile());

    // Computer, then a drive, then folders, and home is walked through like
    // any other path rather than collapsed to a root of its own
    const Crumb drive = driveFor(path);
    crumbs.append(drive);

    // The rest of the path below the mount point, one folder at a time
    const QString mount = QDir::cleanPath(drive.target.toLocalFile());
    const bool mountIsRoot = (mount == QLatin1String("/"));
    QString walk;
    QString belowMount = path;
    if (!mountIsRoot) {
        walk = mount;
        belowMount = path.mid(mount.length());
    }

    const QStringList segments = belowMount.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString &segment : segments) {
        walk += QLatin1Char('/') + segment;
        // The label may be rewritten for friendly naming, the target never
        QString label = Branding::folderName(walk);
        if (label.isEmpty())
            label = segment;
        crumbs.append({label, QUrl::fromLocalFile(walk)});
    }
    return crumbs;
}

MainWindow::MainWindow(const QUrl &startUrl, QWidget *parent)
    : QMainWindow(parent)
    , m_model(new DirectoryModel(this))
    , m_places(new NavigationPane(this))
{
    // From the navigation pane's places model, so the two agree about which
    // drives exist
    m_computerModel = new ComputerModel(m_places->placesModel(), this);

    g_windows.append(this);

    setAttribute(Qt::WA_DeleteOnClose);
    setMinimumSize(700, 460);
    resize(940, 620);

    m_navSound.setSource(QUrl::fromLocalFile(
        "/usr/share/sounds/Windows 7/og/Windows Navigation Start.wav"));
    m_navSound.setVolume(1.0f);

    buildNavigationBar();

    auto *central = new QWidget;
    // ID scoped, a declaration only sheet matching everything and dragging
    // every descendant, scroll bars included, into the stylesheet engine
    central->setObjectName("explorerCentral");
    central->setStyleSheet(Aero::panelSheet(central->objectName(), Aero::Palette::Surface));

    auto *root = new QVBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Before the actions and the command bar, which both refer to the file view
    QWidget *body = buildBody();
    buildActions();
    // Not where the button is made, the Stop action not being there yet
    updateRefreshButton();

    m_commandBar = buildCommandBar();
    root->addWidget(m_commandBar);
    root->addWidget(buildSearchAgainBar());
    root->addWidget(buildNotificationBar());
    root->addWidget(body, 1);

    m_details = new DetailsPane;
    root->addWidget(m_details);

    setCentralWidget(central);
    statusBar()->hide();

    // Hidden until Alt is pressed, unless the setting says otherwise
    buildMenuBar();
    menuBar()->setVisible(Settings::alwaysShowMenus());

    // After the central widget is set, and the bar must not also be in that
    // layout, the inset call placing it in the frame's glass area itself
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    Aero::makeInsetWindow(this, central, m_navBar, nullptr);
    Aero::keepGlassClear(this);

    setupShortcuts();

    // The whole application, so the side buttons navigate wherever the pointer
    // is, the file list and navigation pane consuming presses themselves
    qApp->installEventFilter(this);

    connect(m_places, &NavigationPane::urlActivated, this, &MainWindow::navigateTo);
    connect(m_places, &NavigationPane::newWindowRequested,
            this, &MainWindow::openNewWindow);
    connect(m_places, &NavigationPane::emptyTrashRequested, this,
            [this] { FileOps::emptyTrash(this); });
    connect(m_places, &NavigationPane::connectDrivesRequested,
            this, &MainWindow::showMountDialog);
    connect(m_places, &NavigationPane::mapDriveRequested,
            this, &MainWindow::showMapDriveDialog);
    connect(m_places, &NavigationPane::dropped, this, &MainWindow::handleDrop);

    m_loadingTimer = new QTimer(this);
    m_loadingTimer->setSingleShot(true);
    m_loadingTimer->setInterval(kLoadingPlaceholderDelay);
    connect(m_loadingTimer, &QTimer::timeout, this, [this] {
        // The listing may have finished while the timer was running
        if (!m_loading)
            return;
        if (m_stack->currentWidget() == m_loadingPage)
            m_loadingLabel->show();
        // Same delay as the placeholder, and for the same reason
        layoutPathProgress();
        m_pathProgress->show();
        updateRefreshButton();
    });

    connect(m_model, &DirectoryModel::loadingStarted, this, [this] {
        m_loading = true;
        m_loadStopped = false;
        m_lastLoadFailed = false;
        invalidateSelection();
        // A rename finishing in some other folder has nothing to select here
        m_awaitingRenamed.clear();

        // The page swaps in at once and only the label waits, since leaving the
        // list up means watching the batches trickle in and only then being
        // replaced by a placeholder
        m_loadingLabel->hide();
        if (!isComputerView() && !isControlPanelView())
            m_stack->setCurrentWidget(m_loadingPage);
        m_loadingTimer->start();

        // Already creeping before the bar is shown, so it arrives part filled
        m_pathProgress->hide();
        m_pathProgress->setValue(0);
        m_pathProgressTimer->start();
        updateRefreshButton();
        updateListMessage();
    });
    connect(m_model, &DirectoryModel::loadingProgress, this, [this](int percent) {
        // Only forwards, the timer possibly having carried the bar past what
        // the lister reports
        m_pathProgress->setValue(qMax(m_pathProgress->value(), percent));
    });
    connect(m_model, &DirectoryModel::loadingFinished, this, [this] {
        m_loading = false;
        m_lastOpenedUrl = currentUrl();
        m_loadingTimer->stop();
        updateRefreshButton();
        invalidateSelection();
        // Runs out to full before hiding rather than cutting off partway
        finishPathProgress();
        if (m_stack->currentWidget() == m_loadingPage)
            m_stack->setCurrentWidget(m_listPage);
        // Last chance for a reveal naming something not in this folder
        applyPendingSelection(true);
        updateDetailsPane();
        updateListMessage();
    });

    // A folder created through the new menu goes into rename mode once listed,
    // creating one returning before the lister has seen it
    connect(m_model, &DirectoryModel::itemsAdded, this, [this] {
        invalidateSelection();
        applyPendingSelection(false);
    });

    // The places model populates asynchronously, so on a cold start the drives
    // land after Computer was summarised and the pane would report none
    connect(m_computerModel, &QAbstractItemModel::modelReset, this, [this] {
        if (isComputerView())
            updateDetailsPane();
        // Connecting a drive removes it from the hidden tally
        updateNotification();
    });

    // The same race, the first trail falling back to a generic drive label, and
    // never while the address bar is being typed into, rebuilding the trail
    // destroying the editor along with whatever was half typed in it
    const auto refreshTrail = [this] {
        if (!m_pathEdit)
            setCrumbTrail(currentUrl());
    };
    connect(m_places->placesModel(), &QAbstractItemModel::modelReset, this, refreshTrail);
    connect(m_places->placesModel(), &QAbstractItemModel::rowsInserted, this, refreshTrail);
    connect(m_places->placesModel(), &QAbstractItemModel::rowsRemoved, this, refreshTrail);
    connect(m_model, &DirectoryModel::errorOccurred, this,
            [this](int error, const QString &message, const QUrl &url) {
        // An unreadable directory never completes, so the placeholder has to
        // be torn down here too
        m_loading = false;
        m_lastLoadFailed = true;
        m_loadingTimer->stop();
        updateRefreshButton();
        stopPathProgress();
        if (m_stack->currentWidget() == m_loadingPage)
            m_stack->setCurrentWidget(m_listPage);
        updateDetailsPane();
        updateListMessage();

        // Once the lister is done with this error, since going back starts it
        // on another folder
        const QUrl failed = currentUrl();
        QTimer::singleShot(0, this, [this, error, message, url, failed] {
            // The user may already have gone somewhere else
            if (currentUrl() != failed)
                return;

            // A search that stopped partway keeps what it found
            const bool hasResults =
                Locations::isSearch(failed) && m_model->rowCount() > 0;
            if (!hasResults)
                leaveFailedLocation(failed);
            reportListingFailure(error, message, url);
        });
    });

    // Connecting, ejecting and disconnecting drives report here
    connect(m_places->placesModel(), &KFilePlacesModel::errorMessage, this,
            [this](const QString &message) {
        QTimer::singleShot(0, this, [this, message] {
            // On top of the drives dialog when that is what asked
            QWidget *parent = QApplication::activeModalWidget();
            if (!parent)
                parent = this;
            MessageBoxes::showError(parent, MessageBoxes::explorerTitle(), message);
        });
    });

    // Named after whatever it will reverse
    auto *undoManager = KIO::FileUndoManager::self();
    connect(undoManager, &KIO::FileUndoManager::undoAvailable, this,
            [this](bool available) { m_actUndo->setEnabled(available); });
    connect(undoManager, &KIO::FileUndoManager::undoTextChanged, this,
            [this](const QString &text) {
        if (text.isEmpty())
            m_actUndo->setText(tr("Undo"));
        else
            m_actUndo->setText(text);
    });
    connect(undoManager, &KIO::FileUndoManager::redoAvailable, this,
            [this](bool available) { m_actRedo->setEnabled(available); });
    connect(undoManager, &KIO::FileUndoManager::redoTextChanged, this,
            [this](const QString &text) {
        if (text.isEmpty())
            m_actRedo->setText(tr("Redo"));
        else
            m_actRedo->setText(text);
    });

    const QByteArray geometry = Settings::windowGeometry();
    if (!geometry.isEmpty())
        restoreGeometry(geometry);
    const QByteArray splitter = Settings::splitterState();
    if (!splitter.isEmpty())
        m_splitter->restoreState(splitter);
    m_fileView->setHeaderState(Settings::headerState());

    // Options the views hold rather than read, so a fresh window agrees with
    // the dialog
    m_fileView->setSingleClickToOpen(Settings::singleClickToOpen());

    // Not a navigation, opening a window not counting as one, though the mode
    // can still send it somewhere other than where it was asked to open
    const QUrl start = locationForMode(startUrl);
    m_pendingModeRedirect = !start.matches(startUrl, QUrl::StripTrailingSlash);
    pushHistory(start);
    showLocation(start);
}

namespace {

// Asks KWin to put a window that is shown again back where it was. Without
// it, Wayland gives every newly shown window a fresh place in the middle.
// It goes through Qt's private interface, whose layout may change between
// Qt versions, so it is only used on the version Explorer was built with
void keepPlaceWhenShownAgain(QWidget *window)
{
    const QString built = QStringLiteral(QT_VERSION_STR).section(QLatin1Char('.'), 0, 1);
    const QString running = QString::fromLatin1(qVersion()).section(QLatin1Char('.'), 0, 1);
    if (built != running)
        return;

    window->winId();
    QWindow *handle = window->windowHandle();
    if (!handle)
        return;
    auto *wayland = handle->nativeInterface<QNativeInterface::Private::QWaylandWindow>();
    if (!wayland)
        return;

    // Each window its own name, so KWin can tell them apart
    static int nextId = 0;
    QVariant id = window->property("_explorer_restore_id");
    if (!id.isValid()) {
        id = QString("window-%1").arg(++nextId);
        window->setProperty("_explorer_restore_id", id);
    }
    wayland->setSessionRestoreId(id.toString());
}

} // namespace

// The Control Panel shows as its own taskbar button, as in Win7, and the
// window class a decoration theme matches on is this same app id. The
// desktop file name gives it a matching .desktop file's name and icon
QString MainWindow::taskbarAppId() const
{
    if (m_controlPanelLayout)
        return QStringLiteral("linux-controlpanel");
    return QStringLiteral("linux-explorer");
}

// Qt reads the app id from the desktop file name as the toplevel is made,
// and that happens inside this call rather than at construction, so the
// name is swapped around it and put back for the dialogs
void MainWindow::setVisible(bool visible)
{
    if (!visible) {
        QMainWindow::setVisible(false);
        return;
    }

    keepPlaceWhenShownAgain(this);
    m_shownAppId = taskbarAppId();
    const QString dialogs = QGuiApplication::desktopFileName();
    QGuiApplication::setDesktopFileName(m_shownAppId);
    QMainWindow::setVisible(true);
    QGuiApplication::setDesktopFileName(dialogs);
}

// A window's app id can only be given as it is shown, so moving to the other
// taskbar button means hiding the window and showing it again. The restore
// id brings it back in the same place, at the same size and state
void MainWindow::switchTaskbarButton()
{
    // Not shown yet, which gives it the right one, or already there
    if (!isVisible() || m_shownAppId == taskbarAppId())
        return;
    hide();
    show();
    activateWindow();
}

MainWindow::~MainWindow()
{
    g_windows.removeOne(this);
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    Settings::setWindowGeometry(saveGeometry());

    // The Control Panel hides the panes, which would otherwise be remembered
    // as closed for every window opened after this one
    if (!m_controlPanelLayout)
        Settings::setSplitterState(m_splitter->saveState());
    Settings::setHeaderState(m_fileView->headerState());
    QMainWindow::closeEvent(event);
}

void MainWindow::buildActions()
{
    // Scoped to the file view rather than the window, a window wide Delete
    // firing with the navigation pane focused and trashing the list's selection
    const auto fileAction = [this](const QString &text, auto slot,
                                   const QKeySequence &key = {}) {
        auto *action = new QAction(text, m_fileView);
        if (!key.isEmpty()) {
            action->setShortcut(key);
            action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
            // Parenting only gives ownership, a shortcut being live only once
            // the action is in some widget's own list
            m_fileView->addAction(action);
        }
        connect(action, &QAction::triggered, this, slot);
        return action;
    };

    // About the window rather than the selection, so they work whatever has
    // the focus
    const auto windowAction = [this](const QString &text, auto slot,
                                     const QKeySequence &key = {}) {
        auto *action = new QAction(text, this);
        if (!key.isEmpty()) {
            action->setShortcut(key);
            addAction(action);
        }
        connect(action, &QAction::triggered, this, slot);
        return action;
    };

    m_actOpen = fileAction(tr("Open"), [this] { openItems(selectedItems()); });
    m_actOpenNewWindow = fileAction(tr("Open in new window"), [this] {
        openInNewWindow(selectedItems());
    });
    m_actOpenLocation = fileAction(tr("Open file location"), [this] {
        const QList<KFileItem> selection = selectedItems();
        if (selection.isEmpty())
            return;
        openFileLocation(selection.constFirst());
    });
    m_actOpenWith = fileAction(tr("Open with..."), [this] {
        FileOps::openWith(selectedItems(), this);
    });
    m_actCut = fileAction(tr("Cut"), [this] {
        FileOps::cutToClipboard(selectedItems());
    }, QKeySequence::Cut);
    m_actCopy = fileAction(tr("Copy"), [this] {
        FileOps::copyToClipboard(selectedItems());
    }, QKeySequence::Copy);
    m_actPaste = fileAction(tr("Paste"), [this] {
        if (!isComputerView())
            FileOps::pasteFromClipboard(operationFolder(), this);
    }, QKeySequence::Paste);
    m_actCopyPath = fileAction(tr("Copy as path"), [this] {
        FileOps::copyPathToClipboard(selectedItems());
    }, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C));
    m_actCreateLink = fileAction(tr("Create shortcut"), [this] {
        FileOps::createLink(selectedUrls(), operationFolder(), this);
    });
    m_actDelete = fileAction(tr("Delete"), [this] {
        FileOps::moveToTrash(selectedUrls(), this);
    }, QKeySequence(Qt::Key_Delete));
    m_actDeleteForever = fileAction(tr("Delete permanently"), [this] {
        FileOps::deletePermanently(selectedUrls(), this);
    }, QKeySequence(Qt::SHIFT | Qt::Key_Delete));
    m_actRename = fileAction(tr("Rename"), &MainWindow::renameSelection,
                             QKeySequence(Qt::Key_F2));
    m_actProperties = fileAction(tr("Properties"), [this] {
        const QList<KFileItem> selection = selectedItems();
        // With nothing selected Win7 reports on the current folder
        if (selection.isEmpty()) {
            if (!isComputerView())
                FileOps::showProperties({KFileItem(operationFolder())}, this);
        } else {
            FileOps::showProperties(selection, this);
        }
    }, QKeySequence(Qt::ALT | Qt::Key_Return));
    m_actRestore = fileAction(tr("Restore"), [this] {
        FileOps::restoreFromTrash(selectedUrls(), this);
    });
    m_actRestoreAll = windowAction(tr("Restore all items"), [this] {
        QList<QUrl> urls;
        QAbstractItemModel *listing = m_model->model();
        urls.reserve(listing->rowCount());
        for (int row = 0; row < listing->rowCount(); ++row) {
            const KFileItem item = m_model->itemForIndex(listing->index(row, 0));
            if (!item.isNull())
                urls.append(item.url());
        }
        FileOps::restoreFromTrash(urls, this);
    });
    m_actSelectAll = fileAction(tr("Select all"), [this] {
        m_fileView->selectAll();
    }, QKeySequence::SelectAll);
    m_actInvertSelection = fileAction(tr("Invert selection"), [this] {
        m_fileView->invertSelection();
    });

    m_actUndo = windowAction(tr("Undo"), [] { FileOps::undo(); }, QKeySequence::Undo);
    m_actUndo->setEnabled(FileOps::isUndoAvailable());
    // Windows' keys first, the menus showing the first one
    m_actRedo = windowAction(tr("Redo"), [] { FileOps::redo(); },
                             QKeySequence(Qt::CTRL | Qt::Key_Y));
    m_actRedo->setShortcuts({QKeySequence(Qt::CTRL | Qt::Key_Y),
                             QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Z)});
    m_actRedo->setEnabled(FileOps::isRedoAvailable());

    m_actStop = windowAction(tr("Stop"), [this] {
        // Escape belongs to the address bar first while that is being edited
        if (m_pathEdit)
            endPathEdit();
        else
            stopLoading();
    }, QKeySequence(Qt::Key_Escape));
    m_actStop->setEnabled(false);

    m_actRefresh = windowAction(tr("Refresh"), &MainWindow::refresh,
                                QKeySequence(Qt::Key_F5));
    m_actEmptyTrash = windowAction(tr("Empty Recycle Bin"), [this] {
        FileOps::emptyTrash(this);
    });
    m_actOpenTerminal = windowAction(tr("Open in Terminal"), [this] {
        FileOps::openTerminalAt(operationFolder(), this);
    }, QKeySequence(Qt::SHIFT | Qt::Key_F4));
    m_actNewWindow = windowAction(tr("New window"), [this] {
        openNewWindow(currentUrl());
    }, QKeySequence::New);
    m_actClose = windowAction(tr("Close"), [this] { close(); }, QKeySequence::Close);
    m_actUp = windowAction(tr("Up one level"), &MainWindow::goUp,
                           QKeySequence(Qt::ALT | Qt::Key_Up));
    m_actConnectDrives = windowAction(tr("Connect drives..."),
                                      &MainWindow::showMountDialog);
    m_actMapDrive = windowAction(tr("Map network drive..."),
                                 &MainWindow::showMapDriveDialog);
    m_actExtract = windowAction(tr("Extract All..."), &MainWindow::extractSelection);
    m_actOptions = windowAction(tr("Folder and search options"), [this] {
        showOptionsDialog(OptionsDialog::Tab::General);
    });
    m_actOpenAsAdmin = windowAction(tr("Run as Administrator"),
                                    &MainWindow::openAsAdministrator);

    m_actPreviewPane = windowAction(tr("Preview pane"), [this](bool on) {
        // Remembered but not shown on a Control Panel page, which has no files
        m_previewPane->setVisible(on && !isControlPanelView());
        if (on)
            m_previewPane->setItems(selectedItems());
    }, QKeySequence(Qt::ALT | Qt::Key_P));
    m_actPreviewPane->setCheckable(true);

    m_actShowHidden = windowAction(tr("Show hidden files"), [this](bool on) {
        m_model->setShowHiddenFiles(on);
    }, QKeySequence(Qt::CTRL | Qt::Key_H));
    m_actShowHidden->setCheckable(true);
    m_actShowHidden->setChecked(Settings::showHiddenFiles());

    m_actHideExtensions = windowAction(tr("Hide extensions for known file types"),
                                       [this](bool on) {
        Settings::setHideKnownExtensions(on);
        m_model->refreshDisplayNames();
    });
    m_actHideExtensions->setCheckable(true);
    m_actHideExtensions->setChecked(Settings::hideKnownExtensions());

    m_actUseCheckBoxes = windowAction(tr("Use check boxes to select items"),
                                      [this](bool on) {
        Settings::setUseCheckBoxes(on);
        m_fileView->setCheckBoxesVisible(on);
    });
    m_actUseCheckBoxes->setCheckable(true);
    m_actUseCheckBoxes->setChecked(Settings::useCheckBoxes());

    // In Win7's own order, on Win7's own shortcuts
    m_viewModeGroup = new QActionGroup(this);
    const std::pair<const char *, Settings::ViewMode> modes[] = {
        {QT_TR_NOOP("Extra large icons"), Settings::ViewMode::ExtraLargeIcons},
        {QT_TR_NOOP("Large icons"),       Settings::ViewMode::LargeIcons},
        {QT_TR_NOOP("Medium icons"),      Settings::ViewMode::MediumIcons},
        {QT_TR_NOOP("Small icons"),       Settings::ViewMode::SmallIcons},
        {QT_TR_NOOP("List"),              Settings::ViewMode::List},
        {QT_TR_NOOP("Details"),           Settings::ViewMode::Details},
        {QT_TR_NOOP("Tiles"),             Settings::ViewMode::Tiles},
        {QT_TR_NOOP("Content"),           Settings::ViewMode::Content},
    };
    int index = 0;
    for (const auto &[label, mode] : modes) {
        // Ctrl+Shift+1 for the first mode, Ctrl+Shift+2 for the next, and so on
        const Qt::Key digit = Qt::Key(Qt::Key_1 + index);

        auto *action = new QAction(tr(label), this);
        action->setCheckable(true);
        action->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | digit));
        action->setData(int(mode));
        connect(action, &QAction::triggered, this, [this, mode] { setViewMode(mode); });
        m_viewModeGroup->addAction(action);
        addAction(action);
        ++index;
    }

    m_sortGroup = new QActionGroup(this);
    const std::pair<const char *, int> sorts[] = {
        {QT_TR_NOOP("Name"),          DirectoryModel::Name},
        {QT_TR_NOOP("Date modified"), DirectoryModel::ModifiedTime},
        {QT_TR_NOOP("Type"),          DirectoryModel::Type},
        {QT_TR_NOOP("Size"),          DirectoryModel::Size},
    };
    for (const auto &[label, column] : sorts) {
        auto *action = new QAction(tr(label), this);
        action->setCheckable(true);
        action->setData(column);
        connect(action, &QAction::triggered, this, [this, column] {
            m_fileView->sortBy(column, m_model->sortOrder());
        });
        m_sortGroup->addAction(action);
    }

    // Separate from the sort actions, a listing being able to group by type
    // and sort by date at once
    m_groupGroup = new QActionGroup(this);
    const std::pair<const char *, int> groups[] = {
        {QT_TR_NOOP("(None)"),        -1},
        {QT_TR_NOOP("Name"),          DirectoryModel::Name},
        {QT_TR_NOOP("Date modified"), DirectoryModel::ModifiedTime},
        {QT_TR_NOOP("Type"),          DirectoryModel::Type},
        {QT_TR_NOOP("Size"),          DirectoryModel::Size},
    };
    for (const auto &[label, column] : groups) {
        auto *action = new QAction(tr(label), this);
        action->setCheckable(true);
        action->setChecked(column == -1);
        action->setData(column);
        connect(action, &QAction::triggered, this, [this, column] {
            m_fileView->setGroupColumn(column);
        });
        m_groupGroup->addAction(action);
    }

    auto *orderGroup = new QActionGroup(this);
    m_sortAscending = new QAction(tr("Ascending"), this);
    m_sortDescending = new QAction(tr("Descending"), this);
    for (QAction *action : {m_sortAscending, m_sortDescending}) {
        action->setCheckable(true);
        orderGroup->addAction(action);
    }
    connect(m_sortAscending, &QAction::triggered, this, [this] {
        m_fileView->sortBy(m_model->sortColumn(), Qt::AscendingOrder);
    });
    connect(m_sortDescending, &QAction::triggered, this, [this] {
        m_fileView->sortBy(m_model->sortColumn(), Qt::DescendingOrder);
    });

    // The desktop's own menu supplies the folder command, the templates and
    // the naming dialog that avoids collisions
    m_newFileMenu = new KNewFileMenu(this);
    m_newFileMenu->setParentWidget(this);
    m_newFileMenu->setText(tr("New"));
    const auto rememberCreated = [this](const QUrl &url) {
        // Selected and renamed once the lister sees it
        m_pendingSelection = {url};
        m_pendingRename = true;
    };
    connect(m_newFileMenu, &KNewFileMenu::directoryCreated, this, rememberCreated);
    connect(m_newFileMenu, &KNewFileMenu::fileCreated, this, rememberCreated);

    m_itemActions = new KFileItemActions(this);
    m_itemActions->setParentWidget(this);
}

void MainWindow::buildMenuBar()
{
    QMenuBar *bar = menuBar();

    QMenu *file = bar->addMenu(tr("&File"));
    file->addAction(m_newFileMenu);
    file->addSeparator();
    file->addAction(m_actOpen);
    file->addAction(m_actOpenNewWindow);
    file->addAction(m_actOpenWith);
    file->addSeparator();
    file->addAction(m_actCreateLink);
    file->addAction(m_actRename);
    file->addAction(m_actDelete);
    file->addSeparator();
    file->addAction(m_actProperties);
    file->addSeparator();
    file->addAction(m_actNewWindow);
    file->addAction(m_actClose);

    QMenu *edit = bar->addMenu(tr("&Edit"));
    edit->addAction(m_actUndo);
    edit->addAction(m_actRedo);
    edit->addSeparator();
    edit->addAction(m_actCut);
    edit->addAction(m_actCopy);
    edit->addAction(m_actPaste);
    edit->addAction(m_actCopyPath);
    edit->addSeparator();
    edit->addAction(m_actSelectAll);
    edit->addAction(m_actInvertSelection);

    QMenu *view = bar->addMenu(tr("&View"));
    for (QAction *action : m_viewModeGroup->actions())
        view->addAction(action);
    view->addSeparator();
    QMenu *sort = view->addMenu(tr("Sort by"));
    for (QAction *action : m_sortGroup->actions())
        sort->addAction(action);
    sort->addSeparator();
    sort->addAction(m_sortAscending);
    sort->addAction(m_sortDescending);

    QMenu *group = view->addMenu(tr("Group by"));
    for (QAction *action : m_groupGroup->actions())
        group->addAction(action);
    view->addSeparator();
    view->addAction(m_actShowHidden);
    view->addAction(m_actHideExtensions);
    view->addAction(m_actUseCheckBoxes);
    view->addSeparator();
    view->addAction(m_actRefresh);

    QMenu *tools = bar->addMenu(tr("&Tools"));
    tools->addAction(m_actConnectDrives);
    tools->addAction(m_actMapDrive);
    tools->addSeparator();
    tools->addAction(m_actOpenTerminal);
    tools->addAction(m_actOpenAsAdmin);
    tools->addSeparator();
    tools->addAction(m_actEmptyTrash);

    QMenu *go = bar->addMenu(tr("&Go"));
    go->addAction(m_actUp);
    go->addSeparator();
    go->addAction(tr("Computer"), this,
                  [this] { navigateTo(Locations::computer()); });
    m_actGoControlPanel = go->addAction(tr("Control Panel"), this,
                                        [this] { navigateTo(Locations::controlPanel()); });
    go->addAction(tr("Home"), this, [this] {
        navigateTo(QUrl::fromLocalFile(QDir::homePath()));
    });
    go->addAction(tr("Recycle Bin"), this, [this] {
        navigateTo(QUrl(QStringLiteral("trash:/")));
    });

    QMenu *help = bar->addMenu(tr("&Help"));
    help->addAction(tr("About Explorer"), this,
                    &MainWindow::showAboutDialog);
}

void MainWindow::setupShortcuts()
{
    // Shortcuts with no menu entry of their own, all of them window wide since
    // they are about where the keyboard goes rather than the selection
    const auto add = [this](const QList<QKeySequence> &keys, auto slot) {
        auto *action = new QAction(this);
        action->setShortcuts(keys);
        connect(action, &QAction::triggered, this, slot);
        addAction(action);
        return action;
    };

    // Backspace for back is added because Qt's standard sequence omits it here,
    // and a focused text field claims it first through an override, so binding
    // it window wide is safe
    add({QKeySequence(QKeySequence::Back), QKeySequence(Qt::Key_Backspace)},
        [this] { goBack(); });
    add({QKeySequence(QKeySequence::Forward)}, [this] { goForward(); });

    add({QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N)},
        &MainWindow::createNewFolder);

    // One of these also drops the history
    add({QKeySequence(Qt::CTRL | Qt::Key_L), QKeySequence(Qt::ALT | Qt::Key_D)},
        [this] { focusPathEdit(false); });
    add({QKeySequence(Qt::Key_F4)}, [this] { focusPathEdit(true); });

    add({QKeySequence(Qt::CTRL | Qt::Key_E), QKeySequence(Qt::CTRL | Qt::Key_F),
         QKeySequence(Qt::Key_F3)},
        &MainWindow::focusSearchBox);

    add({QKeySequence(Qt::Key_F6)}, [this] { cyclePanes(true); });
    add({QKeySequence(Qt::SHIFT | Qt::Key_F6)}, [this] { cyclePanes(false); });

    add({QKeySequence(Qt::Key_F11)}, [this] {
        // Going full screen takes the frame and its glass area with it, and Qt
        // reparents the inset content back so nothing has to be undone here
        if (isFullScreen())
            showNormal();
        else
            showFullScreen();
    });
}

void MainWindow::focusPathEdit(bool dropHistory)
{
    // Already editing, where Win7 selects again rather than doing nothing
    if (m_pathEdit) {
        m_pathEdit->setFocus();
        m_pathEdit->selectAll();
    } else {
        beginPathEdit();
    }

    if (dropHistory)
        showPathHistoryMenu();
}

void MainWindow::showPathHistoryMenu()
{
    const QStringList paths = Settings::recentPaths();
    if (paths.isEmpty() || !m_pathBox)
        return;

    QMenu menu(this);
    for (const QString &path : paths) {
        QAction *action = menu.addAction(path);
        connect(action, &QAction::triggered, this, [this, path] {
            openTyped(path);
        });
    }

    // Under the address box and the same width, the way Win7 drops it
    menu.setMinimumWidth(m_pathBox->width());
    // The editor keeps the keyboard, a menu taking focus for a reason the
    // event filter does not treat as clicking away
    menu.exec(m_pathBox->mapToGlobal(QPoint(0, m_pathBox->height())));
}

void MainWindow::focusSearchBox()
{
    if (!m_searchBox->isEnabled())
        return;   // Computer has no folder to search
    m_searchBox->setFocus();
    m_searchBox->selectAll();
}

void MainWindow::cyclePanes(bool forward)
{
    // In Win7's order, and the address bar is entered by starting an edit, the
    // only way it can hold the keyboard
    enum Pane { NavigationPaneStop, AddressStop, ListStop, SearchStop, StopCount };

    QWidget *focus = qApp->focusWidget();
    int current = ListStop;
    if (m_pathEdit && (focus == m_pathEdit || m_pathEdit->isAncestorOf(focus)))
        current = AddressStop;
    else if (focus == m_searchBox)
        current = SearchStop;
    else if (focus && m_places->isAncestorOf(focus))
        current = NavigationPaneStop;

    // Skips stops that cannot take the keyboard, so on the Computer page this
    // steps past the search box rather than appearing to do nothing
    for (int step = 1; step < StopCount; ++step) {
        // Going backwards by one is the same as going forwards by all but one,
        // which keeps the result from going negative before the wrap around
        const int offset = forward ? step : StopCount - step;
        const int next = (current + offset) % StopCount;
        switch (next) {
        case NavigationPaneStop:
            // Hidden on Control Panel pages, or by the user
            if (m_places->isHidden())
                continue;
            m_places->setFocus(Qt::TabFocusReason);
            return;
        case AddressStop:
            focusPathEdit(false);
            return;
        case ListStop:
            if (m_pathEdit)
                endPathEdit();
            if (isComputerView())
                m_computerView->focusView();
            else if (isControlPanelView())
                m_controlPanelView->setFocus(Qt::TabFocusReason);
            else
                m_fileView->focusView();
            return;
        case SearchStop:
            if (!m_searchBox->isEnabled())
                continue;
            if (m_pathEdit)
                endPathEdit();
            focusSearchBox();
            return;
        }
    }
}

void MainWindow::buildNavigationBar()
{
    m_navBar = new QWidget;
    m_navBar->setFixedHeight(34);
    auto *layout = new QHBoxLayout(m_navBar);
    layout->setContentsMargins(4, 3, 6, 3);
    layout->setSpacing(2);

    // No background at all, the inset call marking this bar transparent so the
    // theme paints its children against the window's glass
    auto *navBtns = new Aero::NavButtons(m_navBar);
    m_backBtn = navBtns->back();
    m_forwardBtn = navBtns->forward();
    m_backBtn->setEnabled(false);
    m_forwardBtn->setEnabled(false);
    connect(m_backBtn, &QPushButton::clicked, this, &MainWindow::goBack);
    connect(m_forwardBtn, &QPushButton::clicked, this, &MainWindow::goForward);
    layout->addWidget(navBtns);

    // The chrome reserves the slot and paints the arrow, and giving it a menu
    // is what makes the button appear, it being hidden until then
    auto *recentMenu = new QMenu(navBtns);
    connect(recentMenu, &QMenu::aboutToShow, this, [this, recentMenu] {
        recentMenu->clear();

        // Newest first, walking the history backwards
        const int oldestShown = qMax(0, int(m_history.size()) - kMaxRecentEntries);
        for (int i = m_history.size() - 1; i >= oldestShown; --i) {
            const QUrl url = m_history.at(i);
            const QList<Crumb> crumbs = crumbsFor(url);
            QString label = url.toString();
            if (!crumbs.isEmpty())
                label = crumbs.last().label;

            QAction *action = recentMenu->addAction(locationIcon(url), label);
            action->setCheckable(true);
            action->setChecked(i == m_historyIndex);
            connect(action, &QAction::triggered, this, [this, i] {
                // Moves within the history rather than pushing an entry, so
                // forward can still return
                if (i < 0 || i >= m_history.size())
                    return;
                m_historyIndex = i;
                m_navSound.play();
                showLocation(m_history.at(i));
                updateNavButtons();
            });
        }
    });
    // Taken by reference, so the menu has to be a named variable
    navBtns->setMenu(recentMenu);
    navBtns->menuButton()->setToolTip(tr("Recent locations"));

    // On the theme's glass texture so the box matches the search field, and
    // scoped by name so the child labels are unaffected
    m_pathBox = new QWidget;
    m_pathBox->setObjectName("addressBox");
    m_pathBox->setStyleSheet(
        "#addressBox { border-image: url(:/AeroQt/transpbg/entry/normal.png) 4 4 4 4 repeat; border-width: 4px; }"
        "#addressBox:hover { border-image: url(:/AeroQt/transpbg/entry/hover.png) 4 4 4 4 repeat; }"
    );
    m_pathBox->setFixedHeight(24);
    // Clicking the bar's empty space starts editing the path
    m_pathBox->setCursor(Qt::IBeamCursor);
    auto *pathBoxLayout = new QHBoxLayout(m_pathBox);
    pathBoxLayout->setContentsMargins(0, 2, 2, 2);
    pathBoxLayout->setSpacing(0);

    auto *crumbArea = new QWidget;
    m_pathLayout = new QHBoxLayout(crumbArea);
    m_pathLayout->setContentsMargins(4, 0, 4, 0);
    m_pathLayout->setSpacing(0);
    pathBoxLayout->addWidget(crumbArea, 1);

    // Inside the box rather than in the layout, positioned by hand and lowered
    // behind the crumbs, which have no background and read straight over it
    m_pathProgress = new QProgressBar(m_pathBox);
    m_pathProgress->setRange(0, 100);
    m_pathProgress->setTextVisible(false);
    // A child taking the click would leave a dead strip across the bar
    m_pathProgress->setAttribute(Qt::WA_TransparentForMouseEvents);
    // An effect rather than colours of its own, so the bar stays the real
    // style's rather than an imitation of it
    auto *fade = new QGraphicsOpacityEffect(m_pathProgress);
    fade->setOpacity(kPathProgressOpacity);
    m_pathProgress->setGraphicsEffect(fade);
    m_pathProgress->hide();
    m_pathProgress->lower();

    m_pathProgressTimer = new QTimer(this);
    m_pathProgressTimer->setInterval(kProgressTickInterval);
    connect(m_pathProgressTimer, &QTimer::timeout, this, [this] {
        const int value = m_pathProgress->value();
        if (value < kProgressCeiling) {
            const int next = qMin(value + kProgressTickStep, kProgressCeiling);
            m_pathProgress->setValue(next);
        }
    });

    // One animation rather than one per finish, so a folder abandoned partway
    // can stop the previous run instead of it writing into the next bar
    m_pathProgressFill = new QPropertyAnimation(m_pathProgress, "value", this);
    m_pathProgressFill->setDuration(kProgressFinishDuration);
    m_pathProgressFill->setEndValue(100);
    connect(m_pathProgressFill, &QPropertyAnimation::finished,
            this, &MainWindow::stopPathProgress);

    layout->addWidget(m_pathBox, 1);
    m_refreshButton = new QToolButton;
    m_refreshButton->setStyleSheet(
        QStringLiteral("QToolButton { border: none;"
                       " border-left: 1px solid rgba(121, 121, 121, 173);"
                       " background: transparent; border-image: none; }"));
    m_refreshButton->setFixedWidth(24);
    m_refreshButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    m_refreshButton->setCursor(Qt::ArrowCursor);
    pathBoxLayout->addWidget(m_refreshButton);
    connect(m_refreshButton, &QToolButton::clicked, this, [this] {
        if (m_actStop->isEnabled())
            stopLoading();
        else
            refresh();
    });
    layout->addSpacing(2);

    // The crumb bar is marked transparent by the inset call, so the theme gives
    // a plain text field a glass background that a border of our own would
    // override, and focus swaps to solid white since there is no glass for it
    m_searchBox = new QLineEdit;
    m_searchBox->setPlaceholderText(tr("Search"));
    m_searchBox->setFixedWidth(kSearchBoxWidth);
    m_searchBox->setFixedHeight(24);
    m_searchBox->setClearButtonEnabled(false);
    // The Win7 glyph comes first, with the standard name as the fallback
    m_searchBox->addAction(Aero::themeIcon({"gtk-search", "system-search"}),
                           QLineEdit::TrailingPosition);
    m_searchBox->setToolTip(tr("Filters this folder as you type. Press Enter to "
                               "search subfolders as well.\n\n"
                               "You can also narrow it down:\n"
                               "kind:picture\nsize:>10MB\n"
                               "datemodified:last week\next:txt"));

    // Italic only while the placeholder shows
    connect(m_searchBox, &QLineEdit::textChanged, m_searchBox,
            [this](const QString &text) {
        QFont font = m_searchBox->font();
        font.setItalic(text.isEmpty());
        m_searchBox->setFont(font);
    });
    QFont searchFont = m_searchBox->font();
    searchFont.setItalic(true);
    m_searchBox->setFont(searchFont);

    connect(qApp, &QApplication::focusChanged, m_searchBox,
            [this](QWidget *, QWidget *now) {
        if (now == m_searchBox) {
            m_searchBox->setStyleSheet(
                QStringLiteral("QLineEdit { border: 1px solid %1; border-radius: 2px;"
                               " background: %2; color: %3; }")
                    .arg(QLatin1String(Aero::Palette::FocusBorder),
                         QLatin1String(Aero::Palette::Surface),
                         QLatin1String(Aero::Palette::Text)));
        } else {
            m_searchBox->setStyleSheet(QString());   // back to AeroQt's glass
        }
    });

    connect(m_searchBox, &QLineEdit::textChanged, this, [this](const QString &text) {
        m_controlPanelView->search(text);
        m_model->setSearch(SearchQuery(text));
        updateDetailsPane();
        updateListMessage();
    });
    connect(m_searchBox, &QLineEdit::returnPressed, this, &MainWindow::startSearch);

    layout->addWidget(m_searchBox);
}

void MainWindow::updateRefreshButton()
{
    // Not in the first moments, or it would flicker on every folder opened
    const bool canStop = m_loading && !m_loadingTimer->isActive();
    m_actStop->setEnabled(canStop);

    if (canStop) {
        m_refreshButton->setIcon(Aero::themeIcon({"process-stop", "dialog-cancel"}));
        m_refreshButton->setToolTip(tr("Stop (Esc)"));
    } else {
        m_refreshButton->setIcon(Aero::themeIcon({"view-refresh", "reload"}));
        m_refreshButton->setToolTip(tr("Refresh (F5)"));
    }
}

void MainWindow::stopLoading()
{
    if (!m_loading)
        return;

    m_model->stop();
    m_fileView->setLoading(false);

    // The model says nothing of it, so everything a folder that finished
    // would have put away is put away here
    m_loading = false;
    m_loadStopped = true;
    m_lastOpenedUrl = currentUrl();
    m_loadingTimer->stop();
    invalidateSelection();
    stopPathProgress();
    updateRefreshButton();
    if (m_stack->currentWidget() == m_loadingPage)
        m_stack->setCurrentWidget(m_listPage);
    applyPendingSelection(true);
    updateDetailsPane();
    updateListMessage();
}

void MainWindow::finishPathProgress()
{
    // Never shown, the folder having listed inside the delay
    if (!m_pathProgress->isVisible()) {
        stopPathProgress();
        return;
    }
    m_pathProgressTimer->stop();
    m_pathProgressFill->setStartValue(m_pathProgress->value());
    m_pathProgressFill->start();
}

void MainWindow::stopPathProgress()
{
    m_pathProgressFill->stop();
    m_pathProgressTimer->stop();
    m_pathProgress->hide();
    // Emptied on the way out, or the next folder shows the last one's fill
    m_pathProgress->setValue(0);
}

void MainWindow::layoutPathProgress()
{
    if (!m_pathProgress)
        return;
    m_pathProgress->setGeometry(
        m_pathBox->rect().adjusted(kPathProgressInset, kPathProgressInset,
                                   -kPathProgressInset, -kPathProgressInset));
    m_pathProgress->lower();
}

QIcon MainWindow::locationIcon(const QUrl &url) const
{
    if (Locations::isComputer(url))
        return Aero::themeIcon({"computer", "computer-laptop"});
    if (Locations::isControlPanel(url))
        return ControlPanel::View::iconFor(Locations::controlPanelPage(url));
    if (Locations::isSearch(url))
        return Aero::themeIcon({"system-search", "folder-saved-search"});

    // Prefer the places entry so the glyphs match the pane's, and the lookup
    // matches ancestors too, hence checking the location itself
    KFilePlacesModel *places = m_places->placesModel();
    const QModelIndex index = places->closestItem(url);
    if (index.isValid() && places->url(index).matches(url, QUrl::StripTrailingSlash))
        return places->icon(index);

    return QIcon::fromTheme(KIO::iconNameForUrl(url), Aero::themeIcon({"folder"}));
}

void MainWindow::setControlPanelLayout(bool controlPanel)
{
    if (controlPanel == m_controlPanelLayout)
        return;
    m_controlPanelLayout = controlPanel;

    // Remembered on the way in, the Layout menu that changes them being on the
    // command bar, which cannot be reached while the Control Panel shows
    if (controlPanel) {
        m_navigationPaneWasShown = !m_places->isHidden();
        m_detailsPaneWasShown = !m_details->isHidden();
    }

    m_commandBar->setVisible(!controlPanel);
    m_places->setVisible(!controlPanel && m_navigationPaneWasShown);
    m_details->setVisible(!controlPanel && m_detailsPaneWasShown);
    m_previewPane->setVisible(!controlPanel && m_actPreviewPane->isChecked());

    // Explorer's application icon is the file manager's, so the Control Panel
    // sets its own, and the application's is set back by name rather than
    // with an empty icon, which the title bar reads as "use the application's"
    // but every dialog opened from this window inherits as no icon at all
    if (controlPanel)
        setWindowIcon(Aero::themeIcon({"preferences-system"}));
    else
        setWindowIcon(QApplication::windowIcon());

    // Once the new layout is in place, so it shows up already drawn
    QTimer::singleShot(0, this, &MainWindow::switchTaskbarButton);
}

void MainWindow::clearPathLayout()
{
    while (QLayoutItem *item = m_pathLayout->takeAt(0)) {
        if (QWidget *widget = item->widget()) {
            // Deleting waits until nothing is running, a message box included,
            // and until then it would show through the new trail
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }
    // Cleared before the deferred deletes run, so anything reacting to the
    // editor losing focus sees edit mode as already finished
    m_pathEdit = nullptr;
}

void MainWindow::beginPathEdit()
{
    if (m_pathEdit)
        return;

    const QUrl url = currentUrl();
    clearPathLayout();

    // An elevated location edits as the plain path it is, and what the user
    // types goes back through the same worker below
    const bool elevated = url.scheme() == QLatin1String("admin");
    QString editText = url.toString();
    if (url.isLocalFile() || elevated)
        editText = displayPath(url);

    // Spelled out as its trail, the way Win7 shows it and what the field
    // accepts back
    if (Locations::isControlPanel(url)) {
        editText = QStringLiteral("Control Panel");
        const QString page = Locations::controlPanelPage(url);
        if (!page.isEmpty())
            editText += QLatin1Char('/') + page;
    }
    m_pathEdit = new QLineEdit(editText);
    m_pathEdit->setFrame(false);
    Aero::setPointSize(m_pathEdit, 9);
    // Transparent, so the editor looks like the bar rather than sits inside it
    m_pathEdit->setStyleSheet(
        QStringLiteral("QLineEdit { background: transparent; border: none;"
                       " color: %1; }").arg(QLatin1String(Aero::Palette::Text)));
    m_pathLayout->addWidget(m_pathEdit);

    // A filesystem model rather than a completion object, the completer needing
    // a model to pop up from and this one reading a directory only when the
    // typed text reaches it
    auto *fsModel = new QFileSystemModel(m_pathEdit);
    fsModel->setRootPath(QStringLiteral("/"));

    auto fsModelFilter = QDir::Dirs | QDir::Drives | QDir::NoDotAndDotDot;

    if (m_model->showHiddenFiles())
        fsModelFilter |= QDir::Hidden;

    fsModel->setFilter(fsModelFilter);
    auto *completer = new QCompleter(fsModel, m_pathEdit);
    completer->setCompletionMode(QCompleter::PopupCompletion);
    completer->setCaseSensitivity(Qt::CaseInsensitive);
    m_pathEdit->setCompleter(completer);

    connect(m_pathEdit, &QLineEdit::returnPressed, this, [this] {
        openTyped(m_pathEdit->text().trimmed());
    });

    m_pathEdit->setFocus();
    m_pathEdit->selectAll();
}

void MainWindow::openTyped(const QString &typed)
{
    if (typed.isEmpty()) {
        endPathEdit();
        return;
    }

    // Neither is a path at all, but Win7 takes both in the same field
    QUrl place = controlPanelFromTyped(typed);
    if (typed.compare(QLatin1String("control"), Qt::CaseInsensitive) == 0)
        place = Locations::controlPanel();
    if (TypedAddress::isShellFolder(typed))
        place = TypedAddress::shellFolder(typed);
    if (place.isValid()) {
        Settings::addRecentPath(typed);
        // Navigating rebuilds the trail and destroys the editor, so when
        // there is nowhere to go the trail has to be put back by hand
        if (place.matches(currentUrl(), QUrl::StripTrailingSlash))
            endPathEdit();
        else
            navigateTo(place);
        return;
    }

    const auto sayNotFound = [this, typed] {
        const QString cannotFind = ControlPanel::Branding::brand(
            tr("Linux can't find '%1'. Check the spelling and try again."));
        MessageBoxes::showError(this, MessageBoxes::explorerTitle(),
                                cannotFind.arg(typed));
    };

    // Not one of the names there are, and no path either
    if (TypedAddress::isShellFolder(typed)) {
        endPathEdit();
        sayNotFound();
        return;
    }

    QString text = TypedAddress::expandVariables(typed);
    if (text.startsWith(QLatin1Char('~')))
        text.replace(0, 1, QDir::homePath());

    QUrl target = QUrl::fromUserInput(text, QDir::homePath(), QUrl::AssumeLocalFile);

    // Or a nonexistent path pushes a history entry and shows nothing at all
    if (target.isLocalFile()) {
        const QFileInfo info(target.toLocalFile());
        if (info.isFile()) {
            // A file rather than a folder, which Win7 opens and stays put
            endPathEdit();
            FileOps::openItem(KFileItem(target), this);
            return;
        }
        if (!info.isDir()) {
            endPathEdit();
            // A folder the user may not look into is not missing, and
            // navigating there offers administrator access
            if (!isMissing(target)) {
                navigateTo(target);
                return;
            }

            // Only now, so a folder is never passed over for a program that
            // happens to share its name
            if (!FileOps::runCommand(text, operationFolder(), this))
                sayNotFound();
            return;
        }
    }

    // Only paths that survived the checks, so the dropdown lists places
    // that exist, and recorded as typed since elevation is the window's
    if (target.isValid())
        Settings::addRecentPath(typed);

    // A path typed into an elevated window stays elevated, as its crumbs do
    if (target.isLocalFile() && currentUrl().scheme() == QLatin1String("admin"))
        target.setScheme(QStringLiteral("admin"));

    // Put back by hand here too when it declines to move
    const bool movesSomewhere = target.isValid()
        && !target.matches(currentUrl(), QUrl::StripTrailingSlash);
    if (movesSomewhere)
        navigateTo(target);
    else
        endPathEdit();
}

void MainWindow::endPathEdit()
{
    if (!m_pathEdit)
        return;
    setCrumbTrail(currentUrl());
}

void MainWindow::setCrumbTrail(const QUrl &url)
{
    clearPathLayout();

    const auto addCrumb = [this](const QString &name, const QUrl &folder) {
        auto *button = new Aero::CrumbButton(name);
        connect(button, &Aero::CrumbButton::menuRequested, this,
                [this, button, folder] { showCrumbMenu(button, folder); });
        m_pathLayout->addWidget(button);
        return button;
    };

    auto *icon = new QLabel;
    icon->setPixmap(locationIcon(url).pixmap(16, 16));
    m_pathLayout->addWidget(icon);
    m_pathLayout->addSpacing(3);
    addCrumb(QString(), QUrl());

    const QList<Crumb> crumbs = crumbsFor(url);
    for (int i = 0; i < crumbs.size(); ++i) {
        const QUrl target = crumbs.at(i).target;
        Aero::CrumbButton *button = addCrumb(crumbs.at(i).label, target);

        // The last one is the folder on show, which Win7 opens again
        const bool isLast = (i == crumbs.size() - 1);
        connect(button, &Aero::CrumbButton::clicked, this, [this, target, isLast] {
            if (isLast)
                refresh();
            else
                navigateTo(target);
        });
    }

    m_pathLayout->addStretch();
}

void MainWindow::showCrumbMenu(Aero::CrumbButton *crumb, const QUrl &parent)
{
    QMenu menu(this);

    if (!parent.isValid()) {
        // The leading arrow lists the places
        menu.addAction(Aero::themeIcon({"computer", "computer-laptop"}), tr("Computer"),
                       this, [this] { navigateTo(Locations::computer()); });
        if (Settings::appMode() != Settings::AppMode::ExplorerOnly) {
            menu.addAction(Aero::themeIcon({"preferences-system"}), tr("Control Panel"),
                           this, [this] { navigateTo(Locations::controlPanel()); });
        }
        menu.addSeparator();
        KFilePlacesModel *places = m_places->placesModel();
        for (int row = 0; row < places->rowCount(); ++row) {
            const QModelIndex index = places->index(row, 0);
            if (places->isHidden(index) || places->setupNeeded(index))
                continue;
            const QUrl url = places->url(index);
            menu.addAction(places->icon(index), DriveLabel::forPlace(places, index),
                           this, [this, url] { navigateTo(url); });
        }
    } else if (Locations::isComputer(parent)) {
        for (int row = 0; row < m_computerModel->rowCount(); ++row) {
            const QModelIndex index = m_computerModel->index(row, ComputerModel::Name);
            const QUrl url = index.data(ComputerModel::UrlRole).toUrl();
            if (!url.isValid())
                continue;
            menu.addAction(qvariant_cast<QIcon>(index.data(Qt::DecorationRole)),
                           index.data(Qt::DisplayRole).toString(), this,
                           [this, url] { navigateTo(url); });
        }
    } else if (Locations::isControlPanel(parent)) {
        // Only the home page lists what is under it, the categories, and the
        // one on show is ticked as a folder on the current path is
        if (Locations::controlPanelPage(parent).isEmpty()) {
            const QString here = Locations::controlPanelPage(currentUrl());
            for (const QString &category : ControlPanel::View::categories()) {
                const QUrl url = Locations::controlPanel(category);
                QAction *action = menu.addAction(
                    ControlPanel::View::displayName(category), this,
                    [this, url] { navigateTo(url); });

                const bool onCurrentPath = here == category
                    || here.startsWith(category + QLatin1Char('/'));
                action->setCheckable(true);
                action->setChecked(onCurrentPath);
            }
        }
    } else if (parent.isLocalFile()) {
        const bool showHidden = m_model->showHiddenFiles();
        QDir::Filters filters = QDir::Dirs | QDir::NoDotAndDotDot;
        if (showHidden)
            filters |= QDir::Hidden;

        QDir dir(parent.toLocalFile());
        dir.setFilter(filters);
        dir.setSorting(QDir::Name | QDir::LocaleAware | QDir::IgnoreCase);

        const QIcon folderIcon = Aero::themeIcon({"folder"});
        const QFileInfoList entries = dir.entryInfoList();
        const QString here = QDir::cleanPath(currentUrl().toLocalFile());
        int looked = 0;
        for (const QFileInfo &entry : entries) {
            if (looked >= kMaxCrumbMenuEntries)
                break;
            ++looked;

            const QString path = entry.absoluteFilePath();
            if (Branding::isSystemFolder(path) && !showHidden)
                continue;

            const QUrl url = QUrl::fromLocalFile(path);
            const QString label = Branding::displayName(url, entry.fileName());
            QAction *action = menu.addAction(folderIcon, label, this,
                                             [this, url] { navigateTo(url); });

            // Ticked when this is the folder on show or one of its ancestors,
            // a whole segment at a time, since a bare prefix would tick a
            // folder whenever you were anywhere under a longer name
            const QString candidate = QDir::cleanPath(path);
            const bool onCurrentPath = here == candidate
                || here.startsWith(candidate + QLatin1Char('/'));
            action->setCheckable(true);
            action->setChecked(onCurrentPath);
        }
    }

    if (menu.isEmpty()) {
        crumb->setMenuOpen(false);
        return;
    }

    // Choosing something rebuilds the trail, which deletes the crumb
    const QPointer<Aero::CrumbButton> guard(crumb);
    crumb->setMenuOpen(true);
    menu.exec(crumb->menuPosition());
    if (guard)
        guard->setMenuOpen(false);
}

QWidget *MainWindow::buildCommandBar()
{
    Aero::Strip *bar = Aero::commandBar(Explorer::Art::CommandBar);
    m_commandLayout = bar->row();

    auto *organize = new Aero::MenuButton(tr("Organize"));
    auto *menu = new QMenu(organize);
    menu->addAction(m_actCut);
    menu->addAction(m_actCopy);
    menu->addAction(m_actPaste);
    menu->addSeparator();
    menu->addAction(m_actUndo);
    menu->addAction(m_actRedo);
    menu->addSeparator();
    menu->addAction(m_actRename);
    menu->addAction(m_actDelete);
    menu->addAction(m_actEmptyTrash);
    menu->addSeparator();
    menu->addAction(m_actSelectAll);
    menu->addAction(m_actInvertSelection);
    menu->addSeparator();

    QMenu *layout = menu->addMenu(tr("Layout"));
    auto *menuBarAction = layout->addAction(tr("Menu bar"));
    menuBarAction->setCheckable(true);
    connect(menuBarAction, &QAction::toggled, this,
            [this](bool on) { menuBar()->setVisible(on); });
    layout->addAction(m_actPreviewPane);
    auto *navPaneAction = layout->addAction(tr("Navigation pane"));
    navPaneAction->setCheckable(true);
    navPaneAction->setChecked(true);
    connect(navPaneAction, &QAction::toggled, this,
            [this](bool on) { m_places->setVisible(on); });
    auto *detailsPaneAction = layout->addAction(tr("Details pane"));
    detailsPaneAction->setCheckable(true);
    detailsPaneAction->setChecked(true);
    connect(detailsPaneAction, &QAction::toggled, this,
            [this](bool on) { m_details->setVisible(on); });
    connect(layout, &QMenu::aboutToShow, this,
            [this, menuBarAction, navPaneAction, detailsPaneAction] {
        menuBarAction->setChecked(menuBar()->isVisible());
        navPaneAction->setChecked(m_places->isVisible());
        detailsPaneAction->setChecked(m_details->isVisible());
    });

    // A command rather than a submenu, some settings being radio choices, two
    // depending on each other, and none taking effect until the user says so
    menu->addAction(m_actOptions);

    menu->addSeparator();
    menu->addAction(m_actProperties);
    menu->addAction(m_actClose);
    organize->setMenu(menu);
    m_commandLayout->addWidget(organize);

    auto *newButton = new Aero::MenuButton(tr("New"));
    auto *newMenu = new QMenu(newButton);
    newMenu->addAction(m_newFileMenu);
    connect(newMenu, &QMenu::aboutToShow, this, [this] {
        m_newFileMenu->setWorkingDirectory(operationFolder());
        m_newFileMenu->checkUpToDate();
    });
    newButton->setMenu(newMenu);
    m_commandLayout->addWidget(newButton);
    m_newButton = newButton;

    // Win7 puts this on the bar itself rather than only inside the New menu
    auto *newFolder = new Aero::MenuButton(tr("New folder"));
    newFolder->setShowArrow(false);
    connect(newFolder, &QToolButton::clicked, this, &MainWindow::createNewFolder);
    m_commandLayout->addWidget(newFolder);
    m_newFolderButton = newFolder;

    m_commandLayout->addStretch(1);

    // Shares the view menu's actions, so the two cannot drift apart
    const QIcon viewIcon =
        Aero::themeIcon({"view-list-details", "view-list-text", "view-choose"});
    QToolButton *viewButton = Aero::commandBarButton(viewIcon, tr("Change your view"));
    viewButton->setPopupMode(QToolButton::InstantPopup);
    auto *viewMenu = new QMenu(viewButton);
    for (QAction *action : m_viewModeGroup->actions())
        viewMenu->addAction(action);
    viewButton->setMenu(viewMenu);
    m_commandLayout->addWidget(viewButton);

    const QIcon helpIcon =
        Aero::themeIcon({"help-contents", "help-browser", "system-help"});
    QToolButton *helpButton = Aero::commandBarButton(helpIcon, tr("Help"));
    helpButton->setShortcut(QKeySequence(Qt::Key_F1));
    connect(helpButton, &QToolButton::clicked, this, &MainWindow::showAboutDialog);
    m_commandLayout->addWidget(helpButton);

    return bar;
}

void MainWindow::rebuildContextualCommands()
{
    // Rebuilt rather than shown and hidden, which buttons belong here depending
    // on what is selected
    for (QWidget *widget : std::as_const(m_contextualCommands)) {
        // Removed at once, a deferred delete leaving the widget in the layout
        // so the insert position below would count buttons on their way out
        m_commandLayout->removeWidget(widget);
        widget->hide();
        widget->deleteLater();
    }
    m_contextualCommands.clear();

    if (!m_commandLayout)
        return;

    // Before the stretch, always third from last
    const int insertAt = m_commandLayout->count() - 3;
    const auto addButton = [this, insertAt](const QString &text, QMenu *menu,
                                            auto slot) {
        auto *button = new Aero::MenuButton(text);
        button->setShowArrow(menu != nullptr);
        if (menu) {
            button->setMenu(menu);
        } else {
            button->setPopupMode(QToolButton::DelayedPopup);
            connect(button, &QToolButton::clicked, this, slot);
        }
        m_commandLayout->insertWidget(insertAt + m_contextualCommands.size(), button);
        m_contextualCommands.append(button);
    };

    if (isComputerView()) {
        // Win7's own row, each opening the KDE app that does the same job
        addButton(tr("System properties"), nullptr, [this] {
            if (Settings::appMode() == Settings::AppMode::ExplorerOnly) {
                openSystemApplication({QStringLiteral("org.kde.kinfocenter")});
                return;
            }
            const QString page = ControlPanel::PageRegistry::pathFor(
                ControlPanel::PageId::System);
            navigateTo(Locations::controlPanel(page));
        });

        // Whichever software manager is installed, Discover first as the one
        // that ships with Plasma
        addButton(tr("Uninstall or change a program"), nullptr, [this] {
            if (Settings::appMode() == Settings::AppMode::ExplorerOnly) {
                              openSystemApplication({QStringLiteral("org.kde.discover"),
                                     QStringLiteral("org.manjaro.pamac.manager"),
                                     QStringLiteral("octopi")});
                return;
            }
            const QString page = ControlPanel::PageRegistry::pathFor(
                ControlPanel::PageId::ProgramsFeatures);
            navigateTo(Locations::controlPanel(page));
        });

        addButton(tr("Map network drive"), nullptr,
                  [this] { m_actMapDrive->trigger(); });
        addButton(tr("Mount drives"), nullptr,
                  [this] { m_actConnectDrives->trigger(); });

        addButton(tr("Open Control Panel"), nullptr, [this] {
            if (Settings::appMode() == Settings::AppMode::ExplorerOnly) {
                openSystemApplication({QStringLiteral("systemsettings")});
                return;
            }
            navigateTo(Locations::controlPanel());
        });
        return;
    }

    const QList<KFileItem> selection = selectedItems();
    if (isTrashView()) {
        if (!selection.isEmpty()) {
            QString restoreText = tr("Restore the selected items");
            if (selection.size() == 1)
                restoreText = tr("Restore this item");
            addButton(restoreText, nullptr, [this] { m_actRestore->trigger(); });
        } else if (m_model->rowCount() > 0) {
            addButton(tr("Restore all items"), nullptr,
                      [this] { m_actRestoreAll->trigger(); });
        }
        addButton(tr("Empty the Recycle Bin"), nullptr,
                  [this] { m_actEmptyTrash->trigger(); });
        return;
    }

    if (selection.isEmpty())
        return;

    addButton(tr("Open"), nullptr, [this] { m_actOpen->trigger(); });

    // Win7 puts the extract command right here when an archive is picked
    if (selection.size() == 1 && Archives::isBrowsable(selection.first())) {
        addButton(tr("Extract all files"), nullptr,
                  [this] { m_actExtract->trigger(); });
    }

    // Files only, a folder having exactly one thing that opens it
    const bool anyFiles = std::any_of(selection.cbegin(), selection.cend(),
                                      [](const KFileItem &item) { return !item.isDir(); });
    if (anyFiles) {
        auto *openWithMenu = new QMenu(this);
        connect(openWithMenu, &QMenu::aboutToShow, this, [this, openWithMenu] {
            openWithMenu->clear();
            const QList<KFileItem> items = selectedItems();
            if (items.isEmpty())
                return;
            m_itemActions->setItemListProperties(
                KFileItemListProperties(KFileItemList(items)));
            m_itemActions->insertOpenWithActionsTo(nullptr, openWithMenu, {});
        });
        addButton(tr("Open with"), openWithMenu, [] {});
    }

    addButton(tr("Share with"), nullptr, [this] {
        // The desktop's share plugins live in the item's service menu
        const QList<KFileItem> items = selectedItems();
        if (items.isEmpty())
            return;
        QMenu menu(this);
        m_itemActions->setItemListProperties(
            KFileItemListProperties(KFileItemList(items)));
        m_itemActions->addActionsTo(&menu);
        if (menu.isEmpty())
            MessageBoxes::showInformation(this, tr("File Sharing"),
                                          tr("No sharing services are installed."));
        else
            menu.exec(QCursor::pos());
    });
}

QWidget *MainWindow::buildSearchAgainBar()
{
    // The ways to widen a search, and without them a content search cannot be
    // reached at all, the search box having nowhere to express a scope
    m_searchAgainBar = new QWidget;
    m_searchAgainBar->setObjectName(QStringLiteral("searchAgainBar"));
    m_searchAgainBar->setStyleSheet(
        Aero::panelSheet(m_searchAgainBar->objectName(), Aero::Palette::StripSurface,
                         Qt::BottomEdge, Aero::Palette::StripRule));
    m_searchAgainBar->hide();

    auto *row = new QHBoxLayout(m_searchAgainBar);
    row->setContentsMargins(10, 4, 10, 4);
    row->setSpacing(12);

    row->addWidget(Aero::bodyLabel(tr("Search again in:")));

    const auto link = [this, row](const QString &text, bool contents,
                                  bool wholeMachine) {
        auto *label = qobject_cast<Aero::LinkLabel *>(Aero::bodyLabel(text, true));
        connect(label, &Aero::LinkLabel::clicked, this,
                [this, contents, wholeMachine] { searchAgain(contents, wholeMachine); });
        row->addWidget(label);
        return label;
    };

    link(tr("Computer"), false, true);
    link(tr("File Contents"), true, false);
    row->addStretch(1);

    return m_searchAgainBar;
}

void MainWindow::updateSearchAgainBar()
{
    const QUrl url = currentUrl();
    // Only the search worker can widen the scope
    m_searchAgainBar->setVisible(
        Locations::isSearch(url)
        && KProtocolInfo::isKnownProtocol(QStringLiteral("filenamesearch")));
}

void MainWindow::searchAgain(bool contents, bool wholeMachine)
{
    const QUrl url = currentUrl();
    if (!Locations::isSearch(url))
        return;

    const QString term = Locations::searchTerm(url);
    if (term.isEmpty())
        return;

    // Win7's computer scope is the whole machine, so the filesystem root
    const QUrl folder = wholeMachine ? QUrl::fromLocalFile(QStringLiteral("/"))
                                     : Locations::searchFolder(url);
    navigateTo(Locations::search(folder, term, contents));
}

QWidget *MainWindow::buildNotificationBar()
{
    m_notification = new KMessageWidget;
    m_notification->setPosition(KMessageWidget::Header);
    m_notification->hide();

    // The strip carries no policy, only reporting the click, and which dialog
    // that means is decided here
    connect(m_notification, &KMessageWidget::linkActivated, this,
            [this](const QString &link) {
        if (link == QLatin1String("admin-warning"))
            AccessDialogs::showAdministratorWarning(this);
        else if (link == QLatin1String("mount-dlg"))
            showMountDialog();
    });
    // A button rather than a link, which is how the strip offers a fix
    m_changeModeAction = new QAction(tr("Change setting..."), m_notification);
    connect(m_changeModeAction, &QAction::triggered, this, [this] {
        showOptionsDialog(OptionsDialog::Tab::General);
    });

    // Dismissing the drives notice hides it for the rest of the session, where
    // a mode notice only ever explained the one page anyway
    connect(m_notification, &KMessageWidget::hideAnimationFinished, this, [this] {
        if (m_notice == Notice::UnmountedDrives)
            m_notificationDismissed = true;
        m_modeRedirected = false;
    });

    return m_notification;
}

MainWindow::Notice MainWindow::pendingNotice() const
{
    // Only one strip, and the administrator warning outranks the drives notice
    if (currentUrl().scheme() == QLatin1String("admin"))
        return Notice::Administrator;

    // Only in the mode that turned the request away, since Apply may have
    // changed it since
    if (m_modeRedirected) {
        const Settings::AppMode mode = Settings::appMode();
        if (mode == Settings::AppMode::ControlPanelOnly)
            return Notice::ControlPanelOnly;
        if (mode == Settings::AppMode::ExplorerOnly)
            return Notice::ControlPanelOff;
    }

    if (isComputerView() && !m_notificationDismissed
        && Settings::notifyUnmountedDrives()
        && m_computerModel->unmountedCount() > 0) {
        return Notice::UnmountedDrives;
    }

    return Notice::None;
}

void MainWindow::updateNotification()
{
    if (!m_notification)
        return;

    m_notice = pendingNotice();

    // Only the mode notices have a button, and it is put back for them below
    m_notification->clearActions();

    if (m_notice == Notice::None) {
        // At once rather than animated, the end of the animation counting as
        // the user dismissing it
        m_notification->hide();
        return;
    }

    // The drives and mode notices can be waved away, where the administrator
    // one stays for as long as it is true
    if (m_notice == Notice::Administrator) {
        m_notification->setText(
            tr("You're navigating as an administrator, be careful. "
               "<a href=\"admin-warning\">Click for information...</a>"));
        m_notification->setCloseButtonVisible(false);
    } else if (m_notice == Notice::ControlPanelOnly) {
        m_notification->setText(
            tr("Control Panel only mode is on, so files and folders can't be "
               "opened."));
        m_notification->setCloseButtonVisible(true);
        m_notification->addAction(m_changeModeAction);
    } else if (m_notice == Notice::ControlPanelOff) {
        m_notification->setText(tr("The Control Panel is turned off."));
        m_notification->setCloseButtonVisible(true);
        m_notification->addAction(m_changeModeAction);
    } else {
        m_notification->setText(unmountedDrivesNotice(m_computerModel->unmountedCount()));
        m_notification->setCloseButtonVisible(true);
    }
    m_notification->animatedShow();
}

// Windows counts the drives it found rather than saying some
QString MainWindow::unmountedDrivesNotice(int hidden)
{
    if (hidden == 1) {
        return tr("A drive is connected to your computer but is not mounted. "
                  "<a href=\"mount-dlg\">Click to change...</a>");
    }
    return tr("%1 drives are connected to your computer but are not mounted. "
              "<a href=\"mount-dlg\">Click to change...</a>").arg(hidden);
}

QWidget *MainWindow::buildBody()
{
    m_splitter = new QSplitter(Qt::Horizontal);
    m_splitter->setChildrenCollapsible(false);
    m_splitter->setHandleWidth(1);

    m_splitter->addWidget(m_places);

    m_fileView = new FileView(m_model);
    connect(m_fileView, &FileView::activated, this, &MainWindow::activateIndex);
    connect(m_fileView, &FileView::middleClicked, this, [this](const QModelIndex &index) {
        const KFileItem item = m_model->itemForIndex(index);
        if (!item.isNull())
            openInNewWindow({item});
    });
    connect(m_fileView, &FileView::contextMenuRequested,
            this, &MainWindow::showContextMenu);
    connect(m_fileView, &FileView::selectionChanged, this, [this] {
        invalidateSelection();
        updateDetailsPane();
        updateActionStates();
        rebuildContextualCommands();
        if (m_previewPane->isVisible())
            m_previewPane->setItems(selectedItems());
    });
    connect(m_fileView, &FileView::renameRequested, this, &MainWindow::applyRename);
    connect(m_fileView, &FileView::dropped, this, &MainWindow::handleDrop);
    // Silent, the drag still being in progress and the navigation sound
    // belonging to something the user has finished doing
    connect(m_fileView, &FileView::springLoaded, this, [this](const QUrl &folder) {
        if (folder.isValid() && !folder.matches(currentUrl(), QUrl::StripTrailingSlash)) {
            pushHistory(folder);
            showLocation(folder);
        }
    });
    connect(m_fileView, &FileView::viewModeChanged, this,
            [this](Settings::ViewMode mode) {
        for (QAction *action : m_viewModeGroup->actions())
            action->setChecked(action->data().toInt() == int(mode));
    });
    connect(m_fileView, &FileView::groupColumnChanged, this, [this](int column) {
        // Also fires when picking an icon mode dropped the grouping, hence the
        // menu following the view rather than the other way round
        for (QAction *action : m_groupGroup->actions())
            action->setChecked(action->data().toInt() == column);
    });
    connect(m_model, &DirectoryModel::itemsRenamed,
            this, &MainWindow::selectRenamedIfListed);

    m_computerView = new ComputerView(m_computerModel);
    connect(m_computerView, &ComputerView::urlActivated, this, &MainWindow::navigateTo);
    connect(m_computerView, &ComputerView::selectionChanged,
            this, &MainWindow::updateDetailsPane);
    connect(m_computerView, &ComputerView::contextMenuRequested,
            this, &MainWindow::showComputerContextMenu);
    connect(m_computerView, &ComputerView::viewModeChanged, this,
            [this](Settings::ViewMode mode) {
        for (QAction *action : m_viewModeGroup->actions())
            action->setChecked(action->data().toInt() == int(mode));
    });

    m_controlPanelView = new ControlPanel::View;
    // The view only asks and the window decides, so going to a page records
    // history and plays the sound like any other navigation
    connect(m_controlPanelView, &ControlPanel::View::pathRequested, this,
            [this](const QString &page) {
        navigateTo(Locations::controlPanel(page));
    });
    connect(m_controlPanelView, &ControlPanel::View::backRequested,
            this, &MainWindow::goBack);
    connect(m_controlPanelView, &ControlPanel::View::folderOptionsRequested, this,
            [this](const QString &tab) {
        OptionsDialog::Tab which = OptionsDialog::Tab::General;
        if (tab == QLatin1String("view"))
            which = OptionsDialog::Tab::View;
        showOptionsDialog(which);
    });
    // A branding change renames pages, so the crumbs and title are redrawn too
    connect(m_controlPanelView, &ControlPanel::View::reloadRequested, this, [] {
        // The setting is the whole program's, folder names included
        for (MainWindow *window : std::as_const(g_windows))
            window->refreshBranding();
    });

    m_listPage = new QWidget;
    m_listPage->setObjectName(QStringLiteral("fileListPage"));
    m_listPage->setStyleSheet(Aero::panelSheet(m_listPage->objectName(), Aero::Palette::Surface));
    auto *listLayout = new QHBoxLayout(m_listPage);
    listLayout->setContentsMargins(kListLeftMargin, 0, 0, 0);
    listLayout->setSpacing(0);
    listLayout->addWidget(m_fileView);

    m_loadingPage = new QWidget;
    m_loadingPage->setObjectName(QStringLiteral("loadingPage"));
    m_loadingPage->setStyleSheet(Aero::panelSheet(m_loadingPage->objectName(), Aero::Palette::Surface));
    auto *loadingLayout = new QVBoxLayout(m_loadingPage);
    loadingLayout->setContentsMargins(0, 0, 0, 0);
    loadingLayout->addSpacing(20);
    m_loadingLabel = Aero::label(tr("Working on it..."), 9);
    loadingLayout->addWidget(m_loadingLabel, 0, Qt::AlignHCenter);
    loadingLayout->addStretch(1);

    m_stack = new QStackedWidget;
    m_stack->addWidget(m_listPage);
    m_stack->addWidget(m_computerView);
    m_stack->addWidget(m_loadingPage);
    m_stack->addWidget(m_controlPanelView);
    m_splitter->addWidget(m_stack);

    // In the splitter rather than floating over the list, so its edge resizes
    // the file list as the navigation pane's does
    m_previewPane = new PreviewPane;
    m_previewPane->hide();
    m_splitter->addWidget(m_previewPane);

    m_splitter->setStretchFactor(0, 0);
    m_splitter->setStretchFactor(1, 1);
    m_splitter->setStretchFactor(2, 0);
    m_splitter->setSizes({190, 750, 250});

    return m_splitter;
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    // Every window installs this filter on the application, so without the
    // check on which is active the first one opened answers for all of them
    if (event->type() == QEvent::MouseButtonPress && isActiveWindow()) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        // The back and forward buttons on the side of a mouse
        if (mouse->button() == Qt::XButton1) {
            goBack();
            return true;
        }
        if (mouse->button() == Qt::XButton2) {
            goForward();
            return true;
        }
    }

    // Here rather than in the views, both answering it and neither owning what
    // changing mode means
    if (event->type() == QEvent::Wheel && isActiveWindow()) {
        auto *wheel = static_cast<QWheelEvent *>(event);
        auto *widget = qobject_cast<QWidget *>(watched);

        QWidget *zoomable = m_fileView;
        if (isComputerView())
            zoomable = m_computerView;

        const bool ctrlHeld = wheel->modifiers().testFlag(Qt::ControlModifier);
        const bool overView = widget && zoomable
            && (widget == zoomable || zoomable->isAncestorOf(widget));
        if (ctrlHeld && overView) {
            zoomViewMode(wheel->angleDelta().y());
            return true;
        }
    }

    // Any other key pressed while it is held cancels this, so the combinations
    // are unaffected
    if (event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        m_altAlone = (key->key() == Qt::Key_Alt);
    } else if (event->type() == QEvent::KeyRelease) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Alt && m_altAlone && isActiveWindow()) {
            m_altAlone = false;
            menuBar()->setVisible(!menuBar()->isVisible());
            return true;
        }
        m_altAlone = false;
    }

    // The crumbs take their own clicks, so only the empty space and the leading
    // icon reach here
    if (watched == m_pathBox && event->type() == QEvent::MouseButtonPress) {
        beginPathEdit();
        return true;
    }

    // Not in the box's layout, so it has to be resized with it by hand
    if (watched == m_pathBox && event->type() == QEvent::Resize)
        layoutPathProgress();

    if (m_pathEdit && watched == m_pathEdit) {
        if (event->type() == QEvent::KeyPress) {
            auto *key = static_cast<QKeyEvent *>(event);
            if (key->key() == Qt::Key_Escape) {
                endPathEdit();
                return true;
            }
        }
        // Clicking away cancels, since committing on focus loss would navigate
        // somewhere the user never pressed Enter on, and the completion popup
        // counts as a focus change too, hence checking the reason
        if (event->type() == QEvent::FocusOut) {
            auto *focus = static_cast<QFocusEvent *>(event);
            if (focus->reason() != Qt::PopupFocusReason) {
                endPathEdit();
                return true;
            }
        }
    }

    // Plain labels for the same reason the crumbs are, Win7's blue task link
    // look not being something a real button can be talked into
    return QMainWindow::eventFilter(watched, event);
}

bool MainWindow::isComputerView() const
{
    return m_stack && m_stack->currentWidget() == m_computerView;
}

bool MainWindow::isControlPanelView() const
{
    return m_stack && m_stack->currentWidget() == m_controlPanelView;
}

bool MainWindow::isTrashView() const
{
    return currentUrl().scheme() == QLatin1String("trash");
}

QUrl MainWindow::operationFolder() const
{
    const QUrl current = currentUrl();
    // Nothing can be created in a search result, so those commands act on the
    // folder that was searched
    if (Locations::isSearch(current))
        return Locations::searchFolder(current);
    return current;
}

void MainWindow::showLocation(const QUrl &url)
{
    invalidateSelection();

    // Back, Forward and the rest show a location without a redirect, which
    // takes the last one's notice away with it
    m_modeRedirected = m_pendingModeRedirect;
    m_pendingModeRedirect = false;

    if (Locations::isComputer(url)) {
        // Never handed to KIO, there being no worker, and this page is built
        // in process and always ready so a pending placeholder is cancelled
        m_loading = false;
        m_loadingTimer->stop();
        stopPathProgress();
        updateRefreshButton();
        m_stack->setCurrentWidget(m_computerView);
        m_lastOpenedUrl = url;

        // Win7 opens this page in tiles, so it falls back to its own mode
        // rather than the global default
        Settings::ViewMode mode = Settings::ViewMode::Tiles;
        if (Settings::hasViewModeFor(url))
            mode = Settings::viewModeFor(url);
        m_computerView->setViewMode(mode);
    } else if (Locations::isControlPanel(url)) {
        // Built in process like the drives page, so nothing is loading either
        m_loading = false;
        m_loadingTimer->stop();
        stopPathProgress();
        updateRefreshButton();
        m_stack->setCurrentWidget(m_controlPanelView);
        m_controlPanelView->showPath(Locations::controlPanelPage(url));
        m_lastOpenedUrl = url;
    } else {
        m_stack->setCurrentWidget(m_listPage);
        m_model->setUrl(url);

        // Not through the path a user takes, which would write this folder's
        // mode back out as the default for every folder
        m_fileView->setViewMode(Settings::viewModeFor(url));
    }

    setControlPanelLayout(Locations::isControlPanel(url));
    m_places->setCurrentUrl(url);
    setCrumbTrail(url);

    m_fileView->setDestination(operationFolder());

    // A stale filter would narrow the new folder with no visible cause, and
    // search results keep their term, that being what produced them
    if (Locations::isSearch(url)) {
        QSignalBlocker blocker(m_searchBox);
        m_searchBox->setText(Locations::searchTerm(url));
        // The worker only knows names, so the filters are applied to what it
        // finds
        const SearchQuery typed(Locations::searchTerm(url));
        m_model->setSearch(typed.withoutText());
    } else {
        m_searchBox->clear();
    }
    // Neither has a folder to search, apart from the Control Panel's lists
    bool searchable = !Locations::isComputer(url);
    if (Locations::isControlPanel(url))
        searchable = m_controlPanelView->canSearch();
    m_searchBox->setEnabled(searchable);

    updateWindowTitle();
    updateDetailsPane();
    updateListMessage();
    updateNotification();
    updateSearchAgainBar();
    updateActionStates();
    rebuildContextualCommands();
}

void MainWindow::navigateTo(const QUrl &url)
{
    if (!url.isValid())
        return;

    // The mode can send the window somewhere other than where it was asked
    // to go, and only the allowed location goes into the history
    const QUrl target = locationForMode(url);
    const bool redirected = !target.matches(url, QUrl::StripTrailingSlash);

    if (target.matches(currentUrl(), QUrl::StripTrailingSlash)) {
        // Already there, but a request turned away still says why
        if (redirected)
            showModeNotice();
        return;   // no sound and no history entry for navigating nowhere
    }

    if (refuseMissing(target)) {
        // Whatever was going to be selected there
        m_pendingSelection.clear();
        return;
    }

    // Asked for on the way in, so the window stays on the page it is on
    if (isDevicesAndPrinters(target) && !ControlPanel::deviceManagerInstalled()) {
        MessageBoxes::showError(this, tr("Devices and Printers"),
                                ControlPanel::kDeviceManagerNeeded,
                                ControlPanel::kDeviceManagerHint);
        return;
    }

    m_navSound.play();
    m_pendingModeRedirect = redirected;
    pushHistory(target);
    showLocation(target);
}

void MainWindow::showModeNotice()
{
    m_modeRedirected = true;
    updateNotification();
}

void MainWindow::goBack()
{
    if (m_historyIndex <= 0)
        return;
    const QUrl target = m_history.at(m_historyIndex - 1);
    if (refuseMissing(target)) {
        forgetLocation(target);
        return;
    }
    m_navSound.play();
    --m_historyIndex;
    showLocation(m_history.at(m_historyIndex));
    updateNavButtons();
}

void MainWindow::goForward()
{
    if (m_historyIndex >= m_history.size() - 1)
        return;
    const QUrl target = m_history.at(m_historyIndex + 1);
    if (refuseMissing(target)) {
        forgetLocation(target);
        return;
    }
    m_navSound.play();
    ++m_historyIndex;
    showLocation(m_history.at(m_historyIndex));
    updateNavButtons();
}

void MainWindow::goUp()
{
    const QUrl current = currentUrl();
    if (Locations::isComputer(current))
        return;   // Computer is the top of the tree, with nowhere above it

    // The page above, the way the crumbs read, and the home page has nothing
    // above it as Computer has nothing
    if (Locations::isControlPanel(current)) {
        const QString page = Locations::controlPanelPage(current);
        if (page.isEmpty())
            return;

        QString parent;
        const int slash = page.lastIndexOf(QLatin1Char('/'));
        if (slash >= 0)
            parent = page.left(slash);
        navigateTo(Locations::controlPanel(ControlPanel::View::resolvePath(parent)));
        return;
    }

    // The folder that was searched is the only sensible parent for results
    if (Locations::isSearch(current)) {
        navigateTo(Locations::searchFolder(current));
        return;
    }

    // Up out of an archive's root lands in the folder the archive sits in, the
    // ordinary walk carrying on and producing a location nothing can list
    if (Archives::isInsideArchive(current)) {
        const QUrl archiveFile = Archives::archiveFileFor(current);
        if (archiveFile.isValid()
            && QDir::cleanPath(current.path())
                   == QDir::cleanPath(archiveFile.path())) {
            navigateTo(KIO::upUrl(archiveFile));
            return;
        }
    }

    // The ordinary walk stops at the filesystem root, where Win7 goes on to
    // Computer instead
    if (current.isLocalFile()
        && QDir::cleanPath(current.toLocalFile()) == QLatin1String("/")) {
        navigateTo(Locations::computer());
        return;
    }

    const QUrl parent = KIO::upUrl(current);
    if (parent.isValid() && !parent.matches(current, QUrl::StripTrailingSlash))
        navigateTo(parent);
}

void MainWindow::refresh()
{
    // Drawn again from what the system reports now, there being no listing to
    // read again
    if (isControlPanelView()) {
        m_controlPanelView->showPath(m_controlPanelView->currentPath());
        return;
    }

    if (isComputerView())
        m_computerModel->refresh();
    else
        m_model->refresh();
    m_places->refresh();
}

bool MainWindow::refuseMissing(const QUrl &url)
{
    if (!isMissing(url))
        return false;
    AccessDialogs::showLocationMissing(this, displayPath(url));
    return true;
}

void MainWindow::forgetLocation(const QUrl &url)
{
    QList<QUrl> kept;
    int index = -1;
    for (int i = 0; i < m_history.size(); ++i) {
        const QUrl entry = m_history.at(i);
        const bool forgotten = entry.matches(url, QUrl::StripTrailingSlash);
        // The entries either side can be the same folder, which would leave
        // Back a step that goes nowhere
        const bool repeated = !kept.isEmpty() && kept.last() == entry;
        if (!forgotten && !repeated)
            kept.append(entry);

        // The entry on show, or the one before it when that is forgotten
        if (i <= m_historyIndex)
            index = kept.size() - 1;
    }

    // Nothing before it, so the one after
    if (index < 0 && !kept.isEmpty())
        index = 0;

    m_history = kept;
    m_historyIndex = index;
    updateNavButtons();
}

void MainWindow::leaveFailedLocation(const QUrl &failed)
{
    m_pendingSelection.clear();
    forgetLocation(failed);

    // Going back to a folder that failed came from the entry after it
    const int next = m_historyIndex + 1;
    if (next < m_history.size() && m_history.at(next) == m_lastOpenedUrl
        && currentUrl() != m_lastOpenedUrl)
        m_historyIndex = next;

    // One message is enough when the folder before it is gone as well
    while (!m_history.isEmpty() && isMissing(currentUrl()))
        forgetLocation(currentUrl());

    // A window that opened on the failed folder has nothing to go back to
    if (m_history.isEmpty())
        pushHistory(locationForMode(Locations::computer()));

    showLocation(currentUrl());
    updateNavButtons();
}

void MainWindow::pushHistory(const QUrl &url)
{
    // Navigating to the current location again must not grow the history
    if (m_historyIndex >= 0 && m_history.at(m_historyIndex) == url)
        return;
    // Drop any forward entries before branching to a new location
    while (m_history.size() > m_historyIndex + 1)
        m_history.removeLast();
    m_history.append(url);
    m_historyIndex = m_history.size() - 1;
    updateNavButtons();
}

void MainWindow::updateNavButtons()
{
    if (m_backBtn)
        m_backBtn->setEnabled(m_historyIndex > 0);
    if (m_forwardBtn)
        m_forwardBtn->setEnabled(m_historyIndex < m_history.size() - 1);
}

void MainWindow::updateWindowTitle()
{
    // The last crumb, so the title agrees with the address bar
    const QList<Crumb> crumbs = crumbsFor(currentUrl());
    QString label = tr("Computer");
    if (!crumbs.isEmpty())
        label = crumbs.last().label;
    setWindowTitle(label);

    // Win7's search box names the folder it will search, and on nearly every
    // Control Panel page the Control Panel as a whole
    if (Locations::isControlPanel(currentUrl()) && !m_controlPanelView->canSearch())
        m_searchBox->setPlaceholderText(tr("Search Control Panel"));
    else
        m_searchBox->setPlaceholderText(tr("Search %1").arg(label));
}

void MainWindow::startSearch()
{
    const QString term = m_searchBox->text().trimmed();
    const QUrl folder = operationFolder();
    if (term.isEmpty() || isComputerView() || isControlPanelView()
        || !folder.isValid())
        return;

    // With subfolder search off, Enter does nothing beyond what typing did
    if (!Settings::searchSubfolders())
        return;

    // Without the search worker the navigation fails with a message that says
    // nothing about what to install, and the filter typing applied is still in
    // place so declining leaves the folder narrowed rather than empty
    if (!KProtocolInfo::isKnownProtocol(QStringLiteral("filenamesearch"))) {
        MessageBoxes::showWarning(this, tr("Search"),
                                  tr("Searching subfolders needs kio-extras."),
                                  tr("Showing matches in this folder only."));
        return;
    }

    navigateTo(Locations::search(folder, term, Settings::searchFileContents()));
}

void MainWindow::openNewWindow(const QUrl &url)
{
    QUrl target = url;
    if (!target.isValid())
        target = Locations::computer();

    if (refuseMissing(target))
        return;

    // The delete on close flag set in the constructor owns this
    auto *window = new MainWindow(target);
    window->show();
}

void MainWindow::showMountDialog()
{
    MountDialog dialog(m_places->placesModel(), this);
    dialog.exec();
}

void MainWindow::openSystemApplication(const QStringList &desktopNames)
{
    if (!FileOps::openApplication(desktopNames, this))
        MessageBoxes::showError(this, MessageBoxes::explorerTitle(),
                                tr("The program for this is not installed."));
}

void MainWindow::showAboutDialog()
{
    AboutDialog dialog(this);
    dialog.exec();
}

void MainWindow::showOptionsDialog(OptionsDialog::Tab tab)
{
    OptionsDialog dialog(this);
    dialog.showTab(tab);

    // Every window, these being application settings, and the start menu once
    // for all of them
    connect(&dialog, &OptionsDialog::applied, this, [] {
        MenuEntries::apply(Settings::appMode());
        for (MainWindow *window : std::as_const(g_windows))
            window->applyOptions();
    });

    connect(&dialog, &OptionsDialog::applyViewToAllFolders, this, [this] {
        // This folder's view becomes the default, and clearing the remembered
        // ones is what extends it to folders that already had a preference
        const Settings::ViewMode mode = currentViewMode();
        Settings::clearRememberedViewModes();
        Settings::setDefaultViewMode(mode);
        Settings::setViewModeFor(currentUrl(), mode);
    });

    connect(&dialog, &OptionsDialog::resetAllFolders, this, [this] {
        Settings::clearRememberedViewModes();
        for (MainWindow *window : std::as_const(g_windows))
            window->setViewMode(Settings::defaultViewMode());
    });

    dialog.exec();
}

void MainWindow::applyOptions()
{
    m_model->setShowHiddenFiles(Settings::showHiddenFiles());
    m_model->refreshDisplayNames();
    m_fileView->setCheckBoxesVisible(Settings::useCheckBoxes());
    m_fileView->setSingleClickToOpen(Settings::singleClickToOpen());

    // Only ever forces the bar on, hiding it snatching it from a user who had
    // just opened it themselves
    if (Settings::alwaysShowMenus())
        menuBar()->show();

    // The menu actions are a second view of the same settings
    m_actShowHidden->setChecked(Settings::showHiddenFiles());
    m_actHideExtensions->setChecked(Settings::hideKnownExtensions());
    m_actUseCheckBoxes->setChecked(Settings::useCheckBoxes());

    refreshBranding();
    updateActionStates();
    updateNotification();

    // A window left somewhere the new mode does not allow moves to where it
    // may be, and the strip says why
    const QUrl current = currentUrl();
    if (!locationForMode(current).matches(current, QUrl::StripTrailingSlash))
        navigateTo(current);
}

void MainWindow::showMapDriveDialog()
{
    MapDriveDialog dialog(m_places->placesModel(), this);
    if (dialog.exec() != QDialog::Accepted)
        return;

    // Also the only way to find out whether the share is reachable, nothing
    // having been contacted yet and the prompt coming with the first listing
    m_places->refresh();
    navigateTo(dialog.mappedUrl());
}

void MainWindow::setViewMode(Settings::ViewMode mode)
{
    // Pages rather than items, so there is no view mode to change, and saving
    // one would make the Control Panel the default for every folder
    if (isControlPanelView())
        return;

    if (isComputerView()) {
        // For this page alone, a mode picked for drives not following the user
        // into folders
        m_computerView->setViewMode(mode);
        Settings::setViewModeFor(currentUrl(), mode);
        return;
    }

    m_fileView->setViewMode(mode);
    // Also the default for folders with no preference of their own
    Settings::setViewModeFor(currentUrl(), mode);
    Settings::setDefaultViewMode(mode);
}

void MainWindow::zoomViewMode(int angleDelta)
{
    // One notch of an ordinary mouse wheel, as Qt reports it
    const int notch = 120;

    // Anything finer than a notch is carried over, so a touchpad still gets
    // there eventually
    m_zoomRemainder += angleDelta;
    const int steps = m_zoomRemainder / notch;
    if (steps == 0)
        return;
    m_zoomRemainder -= steps * notch;

    // The modes run largest first, so scrolling up walks the list backwards
    const Settings::ViewMode current = currentViewMode();
    const int first = int(Settings::ViewMode::ExtraLargeIcons);
    const int last = int(Settings::ViewMode::Content);
    const int next = qBound(first, int(current) - steps, last);
    if (next == int(current))
        return;

    setViewMode(Settings::ViewMode(next));
    // The menu ticks its own action group, where from the wheel there is none
    updateActionStates();
}

void MainWindow::refreshBranding()
{
    m_model->refreshDisplayNames();
    setCrumbTrail(currentUrl());
    m_places->refresh();
    updateWindowTitle();

    // The Control Panel's pages are drawn with the names in them
    if (isControlPanelView())
        m_controlPanelView->showPath(m_controlPanelView->currentPath());
}

void MainWindow::updateListMessage()
{
    // Nothing to say while the loading page is up, while the drives are
    // showing, or when the folder failed to open
    if (isComputerView() || m_loading || m_lastLoadFailed || m_model->rowCount() > 0) {
        m_fileView->setStatusMessage(QString());
        return;
    }

    // It may well have something in it
    if (m_loadStopped) {
        m_fileView->setStatusMessage(tr("Loading was stopped. Press F5 to try again."));
        return;
    }

    // An empty search result says something different from an empty folder
    const bool searching = Locations::isSearch(currentUrl())
                        || !m_searchBox->text().isEmpty();
    if (searching)
        m_fileView->setStatusMessage(tr("No items match your search."));
    else
        m_fileView->setStatusMessage(tr("This folder is empty."));
}

void MainWindow::updateDetailsPane()
{
    if (isComputerView()) {
        const QModelIndex selected = m_computerView->selectedIndex();
        if (selected.isValid())
            m_details->showDrive(selected);
        else
            m_details->showComputer();
        return;
    }

    const QList<KFileItem> selection = selectedItems();
    if (!selection.isEmpty()) {
        m_details->showSelection(selection);
        return;
    }

    // Before the pane is filled in, or a folder on another volume briefly
    // shows the previous figure
    updateFreeSpace();
    m_details->showFolderSummary(m_model->rowCount(), m_freeSpace);
}

void MainWindow::updateFreeSpace()
{
    const QUrl folder = currentUrl();

    // Only a real directory sits on a volume, anything else answering about
    // the wrong filesystem at best
    if (!folder.isLocalFile() || Locations::isSearch(folder)
        || Archives::isInsideArchive(folder)) {
        m_freeSpace.clear();
        return;
    }

    // Once per folder, the figure barely moving and the query not being free
    // on a network mount
    if (folder == m_freeSpaceUrl)
        return;
    m_freeSpaceUrl = folder;
    m_freeSpace.clear();

    if (m_freeSpaceJob)
        m_freeSpaceJob->kill();

    // Through a job rather than a direct query, which blocks on an unresponsive
    // mount and would freeze the window on every cleared selection
    KIO::FileSystemFreeSpaceJob *job = KIO::fileSystemFreeSpace(folder);
    m_freeSpaceJob = job;
    connect(job, &KJob::result, this, [this, job, folder] {
        if (job->error() || folder != m_freeSpaceUrl)
            return;   // navigated away while the job was running

        const QString available = KIO::convertSize(job->availableSize());
        const QString total = KIO::convertSize(job->size());
        m_freeSpace = tr("%1 free of %2").arg(available, total);
        // A selection made in the meantime owns the pane now
        if (selectedItems().isEmpty() && !isComputerView())
            m_details->showFolderSummary(m_model->rowCount(), m_freeSpace);
    });
}

bool MainWindow::isFolderWritable(const QUrl &folder) const
{
    if (!folder.isLocalFile())
        return true;   // not our question to answer, KIO reports what it finds

    // Cached per folder, this being called on every selection change, which
    // during a rubber band drag is every mouse move, and the check can stall
    if (folder != m_writableUrl) {
        m_writableUrl = folder;
        m_writable = QFileInfo(folder.toLocalFile()).isWritable();
    }
    return m_writable;
}

void MainWindow::updateActionStates()
{
    const QList<KFileItem> selection = selectedItems();
    const bool any = !selection.isEmpty();
    const bool one = selection.size() == 1;
    // The Control Panel has no files either, so the file commands stand down
    // as they do on the drives page
    const bool controlPanel = isControlPanelView();
    const bool computer = isComputerView() || controlPanel;
    const bool trash = isTrashView();
    const QUrl folder = operationFolder();

    // The archive workers are read only, so everything that would write has to
    // stand down
    const bool readOnly = Archives::isInsideArchive(folder);

    // Only what can be browsed, a file having no window of its own to open in
    const bool anyBrowsable = std::any_of(selection.cbegin(), selection.cend(),
                                          [](const KFileItem &item) {
        return item.isDir() || Archives::urlFor(item).isValid();
    });

    m_actOpen->setEnabled(any);
    m_actOpenNewWindow->setEnabled(anyBrowsable && !trash);
    m_actOpenWith->setEnabled(any && !trash);
    m_actCut->setEnabled(any && !trash);
    m_actCopy->setEnabled(any && !trash);
    m_actCopyPath->setEnabled(any);
    m_actCreateLink->setEnabled(any && !trash && folder.isLocalFile());
    m_actPaste->setEnabled(!computer && !trash && !readOnly && FileOps::canPaste());
    m_actDelete->setEnabled(any && !trash && !readOnly);
    m_actDeleteForever->setEnabled(any && !readOnly);
    // Win7 renames a whole selection at once, so this is not a single item
    m_actRename->setEnabled(any && !trash && !readOnly);
    m_newFileMenu->setEnabled(!computer && !trash && !readOnly);
    if (m_newButton)
        m_newButton->setVisible(!computer);
    if (m_newFolderButton) {
        m_newFolderButton->setVisible(!computer);
        m_newFolderButton->setEnabled(!trash && !readOnly);
    }
    m_actProperties->setEnabled(!computer);
    m_actRestore->setEnabled(any && trash);
    m_actRestore->setVisible(trash);
    m_actRestoreAll->setEnabled(trash && m_model->rowCount() > 0);
    m_actRestoreAll->setVisible(trash);
    m_actEmptyTrash->setEnabled(trash || !computer);
    m_actSelectAll->setEnabled(!computer);
    m_actInvertSelection->setEnabled(!computer);
    m_actOpenTerminal->setEnabled(folder.isLocalFile());
    // The Control Panel's home page is as far up as it goes, as Computer is
    const bool controlPanelHome = controlPanel
        && Locations::controlPanelPage(currentUrl()).isEmpty();
    m_actUp->setEnabled(!isComputerView() && !controlPanelHome);
    m_actUndo->setEnabled(FileOps::isUndoAvailable());
    m_actRedo->setEnabled(FileOps::isRedoAvailable());

    if (m_actGoControlPanel) {
        const bool turnedOff = Settings::appMode() == Settings::AppMode::ExplorerOnly;
        m_actGoControlPanel->setVisible(!turnedOff);
    }

    const bool archiveSelected = one && Archives::isBrowsable(selection.first());
    m_actExtract->setEnabled(archiveSelected || Archives::isInsideArchive(currentUrl()));

    // Only where the user cannot already write, or elevation becomes something
    // people click by reflex, and the admin worker is local only
    const bool alreadyAdmin = currentUrl().scheme() == QLatin1String("admin");
    m_actOpenAsAdmin->setEnabled(folder.isLocalFile() && !alreadyAdmin
                                 && !isFolderWritable(folder));

    // The modes apply to the drives page too, but not the ordering, this menu
    // being over the file list's columns while drives sort from their own
    const Settings::ViewMode mode = currentViewMode();
    for (QAction *action : m_viewModeGroup->actions()) {
        action->setEnabled(!controlPanel);
        action->setChecked(action->data().toInt() == int(mode));
    }
    for (QAction *action : m_sortGroup->actions()) {
        action->setEnabled(!computer);
        action->setChecked(action->data().toInt() == m_model->sortColumn());
    }
    m_sortAscending->setChecked(m_model->sortOrder() == Qt::AscendingOrder);
    m_sortDescending->setChecked(m_model->sortOrder() == Qt::DescendingOrder);
}

void MainWindow::activateIndex(const QModelIndex &index)
{
    const KFileItem item = m_model->itemForIndex(index);
    if (item.isNull())
        return;
    openItems({item});
}

void MainWindow::openInNewWindow(const QList<KFileItem> &items)
{
    // Only the things this application can browse, a file having no window of
    // its own to open in
    for (const KFileItem &item : items) {
        if (item.isDir()) {
            openNewWindow(item.url());
            continue;
        }
        const QUrl archive = Archives::urlFor(item);
        if (archive.isValid())
            openNewWindow(archive);
    }
}

void MainWindow::openItems(const QList<KFileItem> &items)
{
    // The setting that opens each folder in its own window, folders only
    const bool separateWindows = Settings::browseInNewWindow();

    for (const KFileItem &item : items) {
        if (item.isDir()) {
            if (separateWindows)
                openNewWindow(item.url());
            else
                navigateTo(item.url());
            continue;
        }

        // Anything with no archive worker goes to the desktop's handler
        const QUrl archive = Archives::urlFor(item);
        if (archive.isValid()) {
            if (separateWindows)
                openNewWindow(archive);
            else
                navigateTo(archive);
            continue;
        }

        FileOps::openItem(item, this);
    }
}

void MainWindow::extractSelection()
{
    // Either an archive picked in the list, or the one being browsed
    const QList<KFileItem> selection = selectedItems();
    QUrl archive;
    if (selection.size() == 1 && Archives::isBrowsable(selection.first()))
        archive = Archives::urlFor(selection.first());
    else if (Archives::isInsideArchive(currentUrl()))
        archive = currentUrl();

    if (!archive.isValid())
        return;

    const QUrl archiveFile = Archives::archiveFileFor(archive);
    if (!archiveFile.isValid())
        return;

    // Windows suggests a folder beside the archive, named after it
    QString folder = archiveFile.fileName();
    const int dot = folder.lastIndexOf(QLatin1Char('.'));
    if (dot > 0)
        folder.truncate(dot);   // drop the extension
    const QString besideArchive = KIO::upUrl(archiveFile).toLocalFile();
    const QString suggested = besideArchive + QLatin1Char('/') + folder;

    bool ok = false;
    const QString destination = QInputDialog::getText(
        this, tr("Extract Compressed (Zipped) Folders"),
        tr("Files will be extracted to this folder:"), QLineEdit::Normal,
        suggested, &ok);
    if (!ok || destination.isEmpty())
        return;

    FileOps::extractArchive(archive, QUrl::fromLocalFile(destination), this);
}

void MainWindow::openAsAdministrator()
{
    const QString failure = openFolderAsAdministrator(operationFolder());
    if (!failure.isEmpty())
        MessageBoxes::showError(this, tr("Administrator"), failure);
}

QString MainWindow::openFolderAsAdministrator(const QUrl &folder)
{
    if (!folder.isLocalFile())
        return tr("Only folders on this computer can be opened as "
                  "administrator.");

    // The admin worker is a separate package, and without this check its
    // absence surfaces as an unsupported protocol
    if (!KProtocolInfo::isKnownProtocol(QStringLiteral("admin")))
        return tr("Opening a folder as administrator needs kio-admin.");

    // A new window, since mixing an elevated view into the same history makes
    // it far too easy to lose track of which one is in front
    QUrl admin = folder;
    admin.setScheme(QStringLiteral("admin"));
    openNewWindow(admin);
    return {};
}

void MainWindow::reportListingFailure(int error, const QString &message,
                                      const QUrl &folder)
{
    // Turning down a password prompt is not a failure
    if (error == KIO::ERR_USER_CANCELED)
        return;

    // A search is named after the folder it was looking through
    QString path = displayPath(folder);
    if (Locations::isSearch(folder))
        path = displayPath(Locations::searchFolder(folder));

    if (error == KIO::ERR_DOES_NOT_EXIST) {
        AccessDialogs::showLocationMissing(this, path);
        return;
    }
    if (error == KIO::ERR_IS_FILE) {
        AccessDialogs::showLocationUnavailable(this, path,
                                               tr("The directory name is invalid."));
        return;
    }
    // Anything else is explained in KIO's own words
    if (!AccessDialogs::isPermissionError(error)) {
        AccessDialogs::showLocationUnavailable(this, path, message);
        return;
    }

    // Only where elevation could change the answer, an elevated view having
    // nothing above it and a server refusing on its own account, so both of
    // those get Windows' flat refusal instead
    const bool alreadyAdmin = folder.scheme() == QLatin1String("admin");
    if (alreadyAdmin || !folder.isLocalFile()) {
        AccessDialogs::showLocationUnavailable(this, path);
        return;
    }

    // Windows titles this one with the name of the folder that refused
    QString name = folder.fileName();
    if (name.isEmpty())
        name = path;
    // Windows ends the sequence with the same box whether the rights were
    // declined or simply not granted
    if (!AccessDialogs::askForAdminAccess(this, name)) {
        AccessDialogs::showLocationUnavailable(this, path);
        return;
    }

    // Aimed at the folder that refused rather than whatever this window ended
    // up showing
    const QString failure = openFolderAsAdministrator(folder);
    if (!failure.isEmpty())
        AccessDialogs::showLocationUnavailable(this, path, failure);
}

QString MainWindow::displayPath(const QUrl &url)
{
    // The worker's own location is plumbing, and nothing to put in a message
    QUrl local = url;
    if (local.scheme() == QLatin1String("admin"))
        local.setScheme(QStringLiteral("file"));
    return local.toDisplayString(QUrl::PreferLocalFile);
}

void MainWindow::handleDrop(QDropEvent *event, const QUrl &destination)
{
    if (!destination.isValid() || Locations::isComputer(destination))
        return;

    // The job puts up the copy, move and link menu, performs the transfer and
    // records it with the undo manager
    FileOps::dropOn(event, destination, this);
}

void MainWindow::showContextMenu(const QPoint &globalPos, bool onItem)
{
    const QList<KFileItem> selection = selectedItems();
    updateActionStates();

    QMenu menu(this);

    // The views clear the selection when a click misses, so an empty selection
    // means the same as a click on the background
    if (onItem && !selection.isEmpty())
        buildItemContextMenu(menu, selection);
    else
        buildFolderContextMenu(menu);

    menu.exec(globalPos);
}

void MainWindow::buildItemContextMenu(QMenu &menu,
                                      const QList<KFileItem> &selection)
{
    menu.addAction(m_actOpen);
    if (m_actOpenNewWindow->isEnabled() && !isTrashView())
        menu.addAction(m_actOpenNewWindow);

    // Only a search result lives somewhere other than the folder on screen
    if (Locations::isSearch(currentUrl()) && selection.size() == 1)
        menu.addAction(m_actOpenLocation);

    const bool anyFiles = std::any_of(selection.cbegin(), selection.cend(),
                                      [](const KFileItem &item) { return !item.isDir(); });
    if (anyFiles) {
        // Also where installed service menus come from
        m_itemActions->setItemListProperties(
            KFileItemListProperties(KFileItemList(selection)));
        m_itemActions->insertOpenWithActionsTo(nullptr, &menu, {});
    }
    menu.addSeparator();

    if (isTrashView()) {
        menu.addAction(m_actRestore);
        menu.addAction(m_actDeleteForever);
        menu.addSeparator();
        menu.addAction(m_actProperties);
        return;
    }

    // Right above cut, where Win7's archive menu puts it
    if (selection.size() == 1 && Archives::isBrowsable(selection.first())) {
        menu.addAction(m_actExtract);
        menu.addSeparator();
    }

    menu.addAction(m_actCut);
    menu.addAction(m_actCopy);
    menu.addAction(m_actCopyPath);
    menu.addAction(m_actCreateLink);
    buildSendToMenu(menu.addMenu(tr("Send to")));

    menu.addSeparator();
    menu.addAction(m_actRename);
    menu.addAction(m_actDelete);

    menu.addSeparator();
    menu.addAction(m_actProperties);

    // Service menus attach to the selection, which a folder menu has none of
    m_itemActions->setItemListProperties(
        KFileItemListProperties(KFileItemList(selection)));
    m_itemActions->addActionsTo(&menu);
}

void MainWindow::buildFolderContextMenu(QMenu &menu)
{
    // Win7's order, arrangement, then clipboard, then what can be created
    QMenu *view = menu.addMenu(tr("View"));
    for (QAction *action : m_viewModeGroup->actions())
        view->addAction(action);

    QMenu *sort = menu.addMenu(tr("Sort by"));
    for (QAction *action : m_sortGroup->actions())
        sort->addAction(action);
    sort->addSeparator();
    sort->addAction(m_sortAscending);
    sort->addAction(m_sortDescending);

    QMenu *group = menu.addMenu(tr("Group by"));
    for (QAction *action : m_groupGroup->actions())
        group->addAction(action);

    menu.addAction(m_actRefresh);

    menu.addSeparator();
    menu.addAction(m_actPaste);

    menu.addSeparator();
    m_newFileMenu->setWorkingDirectory(operationFolder());
    m_newFileMenu->checkUpToDate();
    menu.addAction(m_newFileMenu);

    menu.addSeparator();
    menu.addAction(m_actSelectAll);
    menu.addAction(m_actInvertSelection);

    // Extracting the archive being browsed, from inside it
    if (Archives::isInsideArchive(currentUrl())) {
        menu.addSeparator();
        menu.addAction(m_actExtract);
    }

    if (operationFolder().isLocalFile()) {
        menu.addSeparator();
        menu.addAction(m_actOpenTerminal);
        // Only where it would help, offering it on a writable folder teaching
        // the user to reach for elevation by reflex
        if (m_actOpenAsAdmin->isEnabled())
            menu.addAction(m_actOpenAsAdmin);
    }

    if (isTrashView()) {
        menu.addSeparator();
        menu.addAction(m_actRestoreAll);
        menu.addAction(m_actEmptyTrash);
    }

    menu.addSeparator();
    menu.addAction(m_actProperties);
}

void MainWindow::showComputerContextMenu(const QUrl &url, const QPoint &globalPos)
{
    QMenu menu(this);

    const bool mounted = url.isValid();
    if (mounted) {
        menu.addAction(tr("Open"), this, [this, url] { navigateTo(url); });
        menu.addAction(tr("Open in new window"), this,
                       [this, url] { openNewWindow(url); });
        menu.addSeparator();
    }

    // The same route the desktop's device notifier takes, the unmount, the
    // prompt and the reporting all belonging to the system beneath
    KFilePlacesModel *places = m_places->placesModel();
    const QModelIndex placeIndex = m_computerView->placeIndexFor(url);
    if (placeIndex.isValid()) {
        if (places->setupNeeded(placeIndex)) {
            menu.addAction(tr("Connect"), this,
                           [places, placeIndex] { places->requestSetup(placeIndex); });
        } else if (places->isDevice(placeIndex)) {
            // Never the drive the running system is on
            const QString mount = places->url(placeIndex).toLocalFile();
            if (QDir::cleanPath(mount) != QLatin1String("/")) {
                menu.addAction(tr("Eject"), this,
                               [places, placeIndex] { places->requestEject(placeIndex); });
                menu.addAction(tr("Disconnect"), this,
                               [places, placeIndex] { places->requestTeardown(placeIndex); });
            }
        }
        menu.addAction(tr("Rename..."), this, [this, places, placeIndex] {
            // The places model's label, the volume's own belonging to a
            // partition tool
            bool ok = false;
            const QString name = QInputDialog::getText(
                this, tr("Rename"), tr("Drive name:"), QLineEdit::Normal,
                places->text(placeIndex), &ok);
            if (ok && !name.isEmpty()) {
                places->editPlace(placeIndex, name, places->url(placeIndex),
                                  places->icon(placeIndex).name());
            }
        });
        menu.addSeparator();
    }

    menu.addAction(m_actConnectDrives);
    menu.addAction(m_actRefresh);

    QMenu *sort = menu.addMenu(tr("Sort by"));
    const std::pair<const char *, ComputerModel::SortKey> keys[] = {
        {QT_TR_NOOP("Name"),       ComputerModel::SortByName},
        {QT_TR_NOOP("Total size"), ComputerModel::SortBySize},
        {QT_TR_NOOP("Free space"), ComputerModel::SortByFree},
    };
    for (const auto &[label, key] : keys) {
        QAction *action = sort->addAction(tr(label));
        action->setCheckable(true);
        action->setChecked(m_computerModel->sortKey() == key);
        connect(action, &QAction::triggered, this,
                [this, key] { m_computerModel->setSortKey(key); });
    }

    if (mounted) {
        menu.addSeparator();
        menu.addAction(tr("Properties"), this, [this, url] {
            FileOps::showProperties({KFileItem(url)}, this);
        });
    }

    menu.exec(globalPos);
}

void MainWindow::buildSendToMenu(QMenu *menu)
{
    const QList<QUrl> urls = selectedUrls();
    if (urls.isEmpty()) {
        menu->setEnabled(false);
        return;
    }

    // Local files only, the archiver working on paths rather than locations
    const bool allLocal = std::all_of(urls.cbegin(), urls.cend(),
                                      [](const QUrl &url) { return url.isLocalFile(); });
    if (allLocal && FileOps::canCompress()) {
        menu->addAction(Aero::themeIcon({"application-zip", "package-x-generic"}),
                        tr("Compressed (zipped) folder"), this, [this, urls] {
            if (!FileOps::compress(urls, this))
                MessageBoxes::showError(this, tr("Compressed (zipped) Folders"),
                                        tr("Creating an archive needs Ark."),
                                        tr("Install it and try again."));
        });
        menu->addSeparator();
    }

    const QString desktop = QStandardPaths::writableLocation(
        QStandardPaths::DesktopLocation);
    if (!desktop.isEmpty()) {
        menu->addAction(Aero::themeIcon({"user-desktop"}), tr("Desktop (create shortcut)"),
                        this, [this, urls, desktop] {
            FileOps::createLink(urls, QUrl::fromLocalFile(desktop), this);
        });
    }

    const std::pair<QStandardPaths::StandardLocation, const char *> folders[] = {
        {QStandardPaths::DocumentsLocation, "folder-documents"},
        {QStandardPaths::PicturesLocation,  "folder-pictures"},
        {QStandardPaths::MusicLocation,     "folder-music"},
    };
    for (const auto &[location, iconName] : folders) {
        const QString path = QStandardPaths::writableLocation(location);
        if (path.isEmpty())
            continue;
        const QUrl target = QUrl::fromLocalFile(path);
        menu->addAction(Aero::themeIcon({iconName, "folder"}), QDir(path).dirName(),
                        this, [this, urls, target] {
            FileOps::copy(urls, target, this);
        });
    }

    // Removable drives only
    bool separatorAdded = false;
    for (int row = 0; row < m_computerModel->rowCount(); ++row) {
        const QModelIndex index = m_computerModel->index(row, ComputerModel::Name);
        if (!index.data(ComputerModel::RemovableRole).toBool())
            continue;
        const QUrl target = index.data(ComputerModel::UrlRole).toUrl();
        if (!target.isValid())
            continue;
        if (!separatorAdded) {
            menu->addSeparator();
            separatorAdded = true;
        }
        menu->addAction(qvariant_cast<QIcon>(index.data(Qt::DecorationRole)),
                        index.data(Qt::DisplayRole).toString(), this,
                        [this, urls, target] { FileOps::copy(urls, target, this); });
    }
}

void MainWindow::selectOnArrival(const QList<QUrl> &urls)
{
    m_pendingSelection = urls;
    m_pendingRename = false;
    // Tried straight away too, a reveal for the folder already on screen having
    // nothing to wait for
    applyPendingSelection(!m_loading);
}

void MainWindow::openFileLocation(const KFileItem &item)
{
    // The search worker's own url only means something to the search, and
    // the most local one is where the file really is
    const QUrl file = item.mostLocalUrl();
    const QUrl folder = file.adjusted(QUrl::RemoveFilename | QUrl::StripTrailingSlash);
    if (!folder.isValid() || folder.isEmpty())
        return;

    // Set before navigating rather than through selectOnArrival, which tries
    // straight away and would give up on the search still on screen
    m_pendingSelection = {file};
    m_pendingRename = false;
    navigateTo(folder);
}

void MainWindow::applyPendingSelection(bool listingFinished)
{
    if (m_pendingSelection.isEmpty() || isComputerView())
        return;

    if (m_pendingRename) {
        // The new menu's case, straight into the rename editor once listed
        const QUrl target = m_pendingSelection.constFirst();
        if (!m_fileView->selectUrl(target, true)) {
            if (listingFinished)
                m_pendingSelection.clear();
            return;
        }
        m_pendingSelection.clear();
        m_pendingRename = false;
        return;
    }

    m_pendingSelection = m_fileView->selectUrls(m_pendingSelection);

    // Dropped once the listing ends, found or not, or a request left pending
    // hijacks the user's next selection
    if (listingFinished)
        m_pendingSelection.clear();
}

void MainWindow::selectRenamed(const QList<QUrl> &urls)
{
    // The lister hears of each rename a moment after its job has ended, so the
    // last few can still be listed under their old names here, and they are
    // all selected in one go once they are not, since selecting a second
    // batch replaces the first rather than adding to it
    m_awaitingRenamed = urls;
    selectRenamedIfListed();
}

void MainWindow::selectRenamedIfListed()
{
    if (m_awaitingRenamed.isEmpty())
        return;

    for (const QUrl &url : std::as_const(m_awaitingRenamed)) {
        if (!m_model->indexForUrl(url).isValid())
            return;
    }

    m_fileView->selectUrls(m_awaitingRenamed);
    m_awaitingRenamed.clear();
}

void MainWindow::renameSelection()
{
    const QList<KFileItem> selection = selectedItems();
    if (selection.isEmpty())
        return;

    // A rename over several files opens one editor and applies what it commits
    // to all of them, and they are remembered now since opening the editor
    // moves the current index
    m_batchRename.clear();
    if (selection.size() > 1)
        m_batchRename = selection;

    // The editor reports the new name rather than writing to the model, so the
    // rename goes through KIO and lands in the undo history
    m_fileView->renameItem(selection.first().url());
}

void MainWindow::applyRename(const QUrl &url, const QString &newName)
{
    const QList<KFileItem> batch = m_batchRename;
    m_batchRename.clear();

    // Checked against what was actually committed, so a batch left over from an
    // abandoned rename cannot capture the next single one
    const bool sameBatch = std::any_of(batch.cbegin(), batch.cend(),
                                       [&url](const KFileItem &item) {
        return item.url() == url;
    });

    const auto finished = [this](const QList<QUrl> &urls) {
        selectRenamed(urls);
    };

    bool renamed = false;
    if (batch.size() > 1 && sameBatch)
        renamed = FileOps::renameBatch(batch, newName, this, finished);
    else
        renamed = FileOps::rename(url, newName, this, finished);

    if (!renamed)
        m_fileView->selectUrl(url);
}

void MainWindow::createNewFolder()
{
    if (isComputerView())
        return;   // Computer is not a directory, so nothing can be created in it

    m_newFileMenu->setWorkingDirectory(operationFolder());
    m_newFileMenu->createDirectory();
}

QList<KFileItem> MainWindow::selectedItems() const
{
    if (m_selectionValid)
        return m_selection;

    // The drives page has devices for rows, and its indices bear no relation to
    // the directory model's
    m_selection.clear();
    if (m_fileView && !isComputerView() && !isControlPanelView())
        m_selection = m_model->itemsForIndexes(m_fileView->selectedIndexes());
    m_selectionValid = true;
    return m_selection;
}

void MainWindow::invalidateSelection()
{
    m_selectionValid = false;
    m_selection.clear();
}

QList<QUrl> MainWindow::selectedUrls() const
{
    QList<QUrl> urls;
    const QList<KFileItem> items = selectedItems();
    urls.reserve(items.size());
    for (const KFileItem &item : items)
        urls.append(item.url());
    return urls;
}

QUrl MainWindow::currentUrl() const
{
    if (m_historyIndex < 0)
        return {};
    return m_history.at(m_historyIndex);
}

Settings::ViewMode MainWindow::currentViewMode() const
{
    if (isComputerView())
        return m_computerView->viewMode();
    return m_fileView->viewMode();
}
