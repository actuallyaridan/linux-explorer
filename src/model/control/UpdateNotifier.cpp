#include "model/control/UpdateNotifier.h"

#include "Locations.h"
#include "data/control/Branding.h"
#include "model/control/UpdateBackend.h"
#include "model/control/UpdateNotification.h"
#include "model/control/UpdateSettings.h"

#include <QCoreApplication>
#include <QFile>
#include <QProcess>
#include <QSettings>
#include <QTimer>

namespace ControlPanel {

namespace {

// Written by the root auto-update script when it decided not to update now
const QString HeldBackFile = QStringLiteral("/run/linux-explorer/held-back");

// Long enough to be read and clicked, and then the process ends anyway
const int NotificationLifetimeMs = 10 * 60 * 1000;

// A computer that has just woken up has no network yet, so a failed check
// is tried again for half an hour
const int RetryDelayMs = 60 * 1000;
const int MaxRetries = 30;
int retries = 0;

// The process ends once the check is done and every notification it showed
// has been closed or clicked
int openNotifications = 0;
bool checkDone = false;

void quitWhenDone()
{
    if (checkDone && openNotifications == 0)
        qApp->quit();
}

QString countText(int count, const QString &noun)
{
    if (count == 1)
        return QString("1 %1 is available.").arg(noun);
    return QString("%1 %2s are available.").arg(count).arg(noun);
}

// The process stays until this is clicked or closed, or its time is up
void showNotification(const QString &kind, const QString &title, const QString &text)
{
    auto *notification = new UpdateNotification(kind, qApp);
    QObject::connect(notification, &UpdateNotification::clicked, qApp, &openLinuxUpdate);
    QObject::connect(notification, &UpdateNotification::closed, qApp, []() {
        --openNotifications;
        quitWhenDone();
    });
    if (notification->show(title, text))
        ++openNotifications;
}

QString heldBackReason()
{
    QFile file(HeldBackFile);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QString::fromUtf8(file.readAll()).trimmed();
}

// Automatic updates held back for a reason the user should know about. Shown
// once for each reason, not every day
void notifyHeldBack()
{
    const QString reason = heldBackReason();
    if (reason.isEmpty())
        return;

    QSettings settings;
    if (settings.value("LinuxUpdate/heldBackShown").toString() == reason)
        return;
    settings.setValue("LinuxUpdate/heldBackShown", reason);

    showNotification(QStringLiteral("heldBack"), "Automatic updates are waiting", reason + ".");
}

} // namespace

int runUpdateCheck()
{
    const UpdateSettings settings = UpdateSettings::load();
    if (settings.mode == UpdateSettings::Mode::Never)
        return 0;

    // Shown even without a check, as it explains why nothing was installed
    if (settings.notify)
        notifyHeldBack();

    UpdateBackend *backend = UpdateBackend::create(qApp);

    auto finish = []() {
        checkDone = true;
        // A notification nobody closes still lets the process end
        QTimer::singleShot(NotificationLifetimeMs, qApp, &QCoreApplication::quit);
        quitWhenDone();
    };

    QObject::connect(backend, &UpdateBackend::checkFailed, qApp, [backend, finish]() {
        if (retries >= MaxRetries) {
            finish();
            return;
        }
        ++retries;
        QTimer::singleShot(RetryDelayMs, backend, &UpdateBackend::checkForUpdates);
    });
    QObject::connect(backend, &UpdateBackend::checkFinished, qApp,
                     [settings, finish](const QList<UpdateInfo> &updates) {
        int important = 0;
        int optional = 0;
        for (const UpdateInfo &info : updates) {
            if (info.optional)
                ++optional;
            else
                ++important;
        }
        if (!settings.notify || important + optional == 0) {
            finish();
            return;
        }

        // Important updates may install by themselves, optional ones never do
        const QString automatic = automaticInstallTime();
        QStringList lines;
        if (important > 0 && !automatic.isEmpty()) {
            const QString noun = important == 1 ? "update" : "updates";
            lines << QString("%1 important %2 will be installed automatically %3.")
                         .arg(important).arg(noun, automatic);
        } else if (important > 0) {
            lines << countText(important, "important update");
        }
        if (optional > 0)
            lines << countText(optional, "optional update");
        if (optional > 0 || automatic.isEmpty())
            lines << "Click to install " + QString(important + optional == 1 ? "it." : "them.");

        showNotification(QStringLiteral("available"), "New updates are available",
                         lines.join('\n'));
        finish();
    });

    backend->checkForUpdates();
    return qApp->exec();
}

QString automaticInstallTime()
{
    // Held back last time, and the same reason most likely still stands
    const UpdateSettings settings = UpdateSettings::load();
    if (settings.mode != UpdateSettings::Mode::Install || !heldBackReason().isEmpty())
        return {};

    const QString time = QString("at %1:00").arg(settings.hour, 2, 10, QLatin1Char('0'));
    if (settings.day == 0)
        return time;
    const QStringList days = {"Sunday", "Monday", "Tuesday", "Wednesday",
                              "Thursday", "Friday", "Saturday"};
    return QString("on %1 %2").arg(days.at(settings.day - 1), time);
}

void openLinuxUpdate()
{
    const QUrl page = Locations::controlPanel(QStringLiteral("System and Security/Linux Update"));
    const QStringList command = {QCoreApplication::applicationFilePath(),
                                 page.toString(QUrl::FullyEncoded)};

    // The tray icon and the daily check are systemd units, and systemd ends
    // everything in a unit along with its main program. So Explorer gets a unit
    // of its own, which lasts as long as anything started from it
    QStringList arguments = {"--user", "--quiet", "--collect", "-p", "ExitType=cgroup"};
    // Lets the window come to the front, as it was a click that opened it
    if (qEnvironmentVariableIsSet("XDG_ACTIVATION_TOKEN"))
        arguments << "--setenv=XDG_ACTIVATION_TOKEN";
    arguments << "--" << command;
    if (QProcess::execute("systemd-run", arguments) != 0)
        QProcess::startDetached(command.first(), command.mid(1));
}

} // namespace ControlPanel
