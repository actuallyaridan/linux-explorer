#include "ui/control/UpdateTray.h"

#include "data/control/Branding.h"
#include "model/control/UpdateBackend.h"
#include "model/control/UpdateNotifier.h"
#include "model/control/UpdateSettings.h"
#include "ui/control/dialogs/RestartReminder.h"

#include <KStatusNotifierItem>

#include <QApplication>
#include <QLockFile>
#include <QMenu>
#include <QStandardPaths>
#include <QTimer>

namespace ControlPanel {

namespace {

const QString IconName = QStringLiteral("system-software-update");

// How often to look for an install that started while the icon was idle,
// and for a restart that happened some other way
const int PollIntervalMs = 10 * 1000;
// Long enough for the back-end to ask systemd whether an install is running
const int ResumeWaitMs = 2 * 1000;

class UpdateTray : public QObject
{
public:
    UpdateTray()
        : m_backend(UpdateBackend::create(this))
        , m_item(new KStatusNotifierItem(QStringLiteral("explorer-linux-update"), this))
        // The icon owns the menu once it is set, and deletes it
        , m_menu(new QMenu)
    {
        m_item->setCategory(KStatusNotifierItem::SystemServices);
        m_item->setTitle(Branding::brand("Linux Update"));
        m_item->setIconByName(IconName);
        m_item->setToolTipIconByName(IconName);
        m_item->setStatus(KStatusNotifierItem::Passive);
        // Win7's icon has no Quit: it goes away by itself
        m_item->setStandardActionsEnabled(false);

        m_openAction = m_menu->addAction("Open " + Branding::brand("Linux Update"),
                                         this, &openLinuxUpdate);
        m_restartAction = m_menu->addAction("Restart now", this, &restartComputer);
        m_item->setContextMenu(m_menu);

        connect(m_item, &KStatusNotifierItem::activateRequested, this,
                [this](bool, const QPoint &) { onClicked(); });

        connect(m_backend, &UpdateBackend::installStarted, this, [this]() {
            m_downloadText = "Preparing to install updates";
            refresh();
        });
        connect(m_backend, &UpdateBackend::installProgress, this,
                [this](UpdateBackend::Phase phase, int done, int total, const QString &) {
            onProgress(phase, done, total);
        });
        connect(m_backend, &UpdateBackend::installFinished, this,
                [this](bool, bool, const QString &) { refresh(); });

        m_pollTimer.setInterval(PollIntervalMs);
        connect(&m_pollTimer, &QTimer::timeout, this, &UpdateTray::poll);
        m_pollTimer.start();
        poll();
    }

private:
    enum class State { Idle, Available, Installing, RestartPending };

    void poll()
    {
        if (!m_backend->isInstalling())
            m_backend->resumeInstall();
        QTimer::singleShot(ResumeWaitMs, this, &UpdateTray::refresh);
    }

    // Only the important ones: optional updates can be left for weeks, and
    // the icon would never go away
    int importantWaiting()
    {
        if (UpdateSettings::load().mode == UpdateSettings::Mode::Never)
            return 0;
        m_backend->reloadUpdates();
        int count = 0;
        const QList<UpdateInfo> updates = m_backend->savedUpdates();
        for (const UpdateInfo &info : updates) {
            if (!info.optional)
                ++count;
        }
        return count;
    }

    void refresh()
    {
        State state = State::Idle;
        if (m_backend->isInstalling())
            state = State::Installing;
        else if (restartRequired())
            state = State::RestartPending;
        else if (importantWaiting() > 0)
            state = State::Available;

        if (state == State::Idle) {
            qApp->quit();
            return;
        }

        const State before = m_state;
        m_state = state;
        m_item->setStatus(KStatusNotifierItem::Active);
        m_restartAction->setVisible(state == State::RestartPending);

        if (state == State::Installing) {
            m_item->setToolTipTitle(Branding::brand("Linux Update"));
            m_item->setToolTipSubTitle(m_downloadText);
            return;
        }

        if (state == State::Available) {
            const int count = importantWaiting();
            const QString updates = count == 1 ? QString("1 important update")
                                               : QString("%1 important updates").arg(count);
            const QString automatic = automaticInstallTime();
            m_item->setToolTipTitle("New updates are available");
            if (automatic.isEmpty())
                m_item->setToolTipSubTitle(updates + ". Click here to install");
            else
                m_item->setToolTipSubTitle(updates + " will be installed " + automatic);
            return;
        }

        m_item->setToolTipTitle("Restart your computer to finish installing important updates");
        m_item->setToolTipSubTitle("Click here to restart");
        // Win7 asks straight away when the updates are done, and after that
        // only when reminded or clicked
        if (before != State::RestartPending)
            QTimer::singleShot(0, this, &showRestartReminder);
    }

    void onProgress(UpdateBackend::Phase phase, int done, int total)
    {
        if (phase == UpdateBackend::Phase::Downloading) {
            const int percent = total > 0 ? done * 100 / total : 0;
            m_downloadText = QString("Downloading updates (%1%)").arg(percent);
        } else {
            m_downloadText = QString("Installing update %1 of %2")
                                 .arg(qMin(done + 1, total))
                                 .arg(total);
        }
        if (m_state == State::Installing)
            m_item->setToolTipSubTitle(m_downloadText);
    }

    void onClicked()
    {
        if (m_state == State::RestartPending)
            showRestartReminder();
        else
            openLinuxUpdate();
    }

    UpdateBackend *m_backend;
    KStatusNotifierItem *m_item;
    QMenu *m_menu;
    QAction *m_openAction = nullptr;
    QAction *m_restartAction = nullptr;
    QTimer m_pollTimer;
    State m_state = State::Idle;
    QString m_downloadText;
};

} // namespace

int runUpdateTray()
{
    // One icon, however many times the path unit or anything else starts it
    const QString runtimeDir =
        QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    QLockFile lock(runtimeDir + "/explorer-update-tray.lock");
    if (!lock.tryLock(0))
        return 0;

    // Dialogs come and go, and the icon stays
    qApp->setQuitOnLastWindowClosed(false);
    // The restart popup's own taskbar button, named and drawn by this
    // .desktop file instead of grouped with Explorer
    QGuiApplication::setDesktopFileName(QStringLiteral("linux-explorer-update"));
    UpdateTray tray;
    return qApp->exec();
}

} // namespace ControlPanel
