#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDir>
#include <QEvent>
#include <QRegularExpression>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include "FileManagerService.h"
#include "MainWindow.h"
#include "Assets.h"
#include "aero/buttons.h"
#include "aero/glass.h"
#include "aero/icons.h"
#include "aero/sounds.h"
#include "Locations.h"
#include "MenuEntries.h"
#include "data/control/OldSettings.h"
#include "Settings.h"
#include "ui/control/UpdateTray.h"
#include "model/control/SoundScheme.h"
#include "model/control/UpdateNotifier.h"
#include <AeroQt/stylesheet.h>

// Native scroll bars rather than the theme's skinned ones
//
// They cannot be rescued one widget at a time, since while an application wide
// stylesheet is active Qt wraps even an explicitly restyled widget back into the
// stylesheet engine, so removing the rules is the only bypass
static QString withoutScrollBarRules(QString qss)
{
    // Comments first, so a brace inside one cannot derail the block scan
    static const QRegularExpression comment(
        QStringLiteral(R"(/\*.*?\*/)"),
        QRegularExpression::DotMatchesEverythingOption);
    qss.remove(comment);

    // A stylesheet has no nested braces, so walk the blocks and drop the
    // selectors naming a scroll bar
    QString out;
    out.reserve(qss.size());
    int pos = 0;
    while (pos < qss.size()) {
        const int open = qss.indexOf(QLatin1Char('{'), pos);
        int close = -1;
        if (open >= 0)
            close = qss.indexOf(QLatin1Char('}'), open);

        // No complete block left, so the rest is copied as it is
        if (close < 0) {
            out += QStringView(qss).mid(pos);
            break;
        }

        const QString selectorList = qss.mid(pos, open - pos);
        const QString body = qss.mid(open, close - open + 1);

        QStringList kept;
        const QStringList selectors = selectorList.split(QLatin1Char(','));
        for (const QString &selector : selectors) {
            if (!selector.contains(QLatin1String("QScrollBar")))
                kept << selector;
        }
        if (!kept.isEmpty())
            out += kept.join(QLatin1Char(',')) + body;

        pos = close + 1;
    }
    return out;
}

// The theme reapplies its sheet whenever the desktop changes, which arrives as
// a style change, and the strip is deferred since mutating the stylesheet
// during delivery would reenter the style engine
class ScrollBarUnstyler : public QObject {
public:
    explicit ScrollBarUnstyler(QApplication *app)
        : QObject(app)
        , m_app(app)
    {
        strip();
        app->installEventFilter(this);
    }

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        const bool styleChanged = event->type() == QEvent::StyleChange;
        const bool hasScrollBarRules =
            m_app->styleSheet().contains(QLatin1String("QScrollBar"));

        if (styleChanged && !m_pending && hasScrollBarRules) {
            m_pending = true;
            QTimer::singleShot(0, this, [this]() {
                m_pending = false;
                strip();
            });
        }
        return QObject::eventFilter(watched, event);
    }

private:
    void strip()
    {
        const QString qss = m_app->styleSheet();
        const QString filtered = withoutScrollBarRules(qss);
        if (filtered != qss)
            m_app->setStyleSheet(filtered);
    }

    QApplication *m_app;
    bool m_pending = false;
};

// Bare paths are accepted alongside locations, an argument from a shell being
// far more likely to be a relative path
static QList<QUrl> urlsFrom(const QStringList &arguments)
{
    QList<QUrl> urls;
    urls.reserve(arguments.size());
    for (const QString &argument : arguments) {
        // A quoted home shorthand arrives unexpanded and would otherwise be
        // read as a relative path of that name
        QString path = argument;
        if (path == QLatin1String("~"))
            path = QDir::homePath();
        else if (path.startsWith(QLatin1String("~/")))
            path.replace(0, 1, QDir::homePath());

        const QUrl url = QUrl::fromUserInput(path, QDir::currentPath(),
                                             QUrl::AssumeLocalFile);
        if (url.isValid())
            urls.append(url);
    }
    return urls;
}

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);
    app.setOrganizationName("explorer");
    app.setApplicationName("explorer");
    // Explorer's own sounds follow the Sound window's scheme
    Aero::setSoundResolver(ControlPanel::explorerSoundFile);
    app.setApplicationVersion(QStringLiteral("3.1.1"));

    // A decoration theme's exception list matches on the window class, which on
    // Wayland is the app id and is read from this as each window is created.
    // The browser windows claim linux-explorer for themselves, so everything
    // else lands here, dialogs raised by KIO and the desktop included, and an
    // exception written to strip a browser window's caption leaves them alone
    app.setDesktopFileName(QStringLiteral("explorer-dialog"));
    // No display name is set, Qt appending one to every title where Explorer's
    // is just the folder name
    app.setWindowIcon(Aero::themeIcon({"system-file-manager", "folder"}));

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("The Windows 7 Explorer, on Linux."));
    parser.addHelpOption();
    parser.addVersionOption();
    // Windows spells this select
    QCommandLineOption selectOption(
        QStringList{QStringLiteral("s"), QStringLiteral("select")},
        QStringLiteral("Open each argument's parent folder with the argument "
                       "selected, instead of opening it."));
    parser.addOption(selectOption);
    QCommandLineOption controlPanelOption(
        QStringLiteral("control-panel"),
        QStringLiteral("Open the Control Panel instead of a folder."));
    parser.addOption(controlPanelOption);
    // Started by a systemd user unit while updates install or a restart is pending
    QCommandLineOption updateTrayOption(
        QStringLiteral("update-tray"),
        QStringLiteral("Show Linux Update in the tray while updates install or a restart is pending."));
    parser.addOption(updateTrayOption);
    // Started once a day by a systemd user timer
    QCommandLineOption checkUpdatesOption(
        QStringLiteral("check-updates"),
        QStringLiteral("Check for updates, and show a notification when there are some."));
    parser.addOption(checkUpdatesOption);
    parser.addPositionalArgument(
        QStringLiteral("url"),
        QStringLiteral("Folders to open, or files to reveal with --select."),
        QStringLiteral("[url...]"));
    parser.process(app);

    // Before any window is built, as that is when its panels are marked
    Aero::keepPanelsOpaque(&app);

    // Its own small process: no window, no bus name, just the tray icon
    // and the restart popup
    if (parser.isSet(updateTrayOption)) {
        Aero::registerStylesheet(&app);
        return ControlPanel::runUpdateTray();
    }
    if (parser.isSet(checkUpdatesOption)) {
        app.setQuitOnLastWindowClosed(false);
        return ControlPanel::runUpdateCheck();
    }

    const bool reveal = parser.isSet(selectOption);
    QList<QUrl> urls = urlsFrom(parser.positionalArguments());

    // Just another location, so it takes the same route as a folder does and
    // a running Explorer opens it as one of its own windows
    if (parser.isSet(controlPanelOption))
        urls.prepend(Locations::controlPanel());

    // Normalised before anything else sees them, the handoff and the bus
    // interface both speaking locations, and this process's working directory
    // being the only place a relative path can correctly resolve
    //
    // FullyEncoded, since the receiving end re-parses these in StrictMode: a
    // plain toString() leaves spaces and other reserved characters literal,
    // which StrictMode then rejects, silently dropping the location
    QStringList uris;
    uris.reserve(urls.size());
    for (const QUrl &url : urls)
        uris.append(url.toString(QUrl::FullyEncoded));

    // One Explorer per session, so a second launch hands its arguments to the
    // one holding the bus name and gets out of the way
    auto *service = new FileManagerService(&app);
    if (!service->claim()) {
        if (FileManagerService::forward(uris, reveal))
            return 0;
        // The running instance did not answer, so open a window here
    }

    Aero::registerStylesheet(&app);
    new ScrollBarUnstyler(&app);

    // Once, the first time Explorer runs with the Control Panel inside it
    ControlPanel::importOldSettings();

    // Cheap when nothing is out of step, and puts the start menu right after
    // the setting was changed some other way than through Folder Options
    MenuEntries::apply(Settings::appMode());

    // The chrome has no opinion on what its icons degrade to
    Aero::setIconFallbacks({QStringLiteral("system-file-manager"),
                            QStringLiteral("folder")});

    // Likewise the pill, which the chrome draws and this application supplies
    Aero::MenuButton::setPillArt(QLatin1String(Explorer::Art::CommandHover),
                                 QLatin1String(Explorer::Art::CommandPress));

    const QString startupId = FileManagerService::startupId();
    if (reveal)
        service->ShowItems(uris, startupId);
    else
        service->ShowFolders(uris, startupId);

    // A reveal naming only files that no longer exist can get here with no
    // window, which would be a process the user cannot see or quit. A folder
    // that does not exist only gets its message, and closing that quits
    if (MainWindow::openWindowCount() == 0 && !MainWindow::isReportingMissing())
        MainWindow::openWindow(Locations::computer(), {}, startupId);

    return app.exec();
}
