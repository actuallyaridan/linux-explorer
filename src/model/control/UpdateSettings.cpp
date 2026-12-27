#include "model/control/UpdateSettings.h"

#include <KConfig>
#include <KConfigGroup>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QStringList>

namespace ControlPanel {

namespace {

// Read by the root timer as well, so it lives with the system's settings
const QString SystemConf = QStringLiteral("/etc/linux-explorer/update.conf");

// pacman skips a hook when /etc/pacman.d/hooks has one of the same name, and
// a link to /dev/null is the usual way to turn one off
const QString CachyHookOverride =
    QStringLiteral("/etc/pacman.d/hooks/cachyos-reboot-required.hook");
const QString CachyHook =
    QStringLiteral("/usr/share/libalpm/hooks/cachyos-reboot-required.hook");

// The tray applet starts from this autostart entry. A copy in the user's own
// autostart folder with Hidden=true turns it off for that user only
const QString CachyTrayEntry = QStringLiteral("arch-update-tray.desktop");

const QString HelperDir = QStringLiteral("/usr/lib/linux-explorer/");

UpdateSettings::Mode modeFromName(const QString &name)
{
    if (name == QLatin1String("install"))
        return UpdateSettings::Mode::Install;
    if (name == QLatin1String("download"))
        return UpdateSettings::Mode::Download;
    if (name == QLatin1String("never"))
        return UpdateSettings::Mode::Never;
    return UpdateSettings::Mode::Check;
}

QString userTrayOverride()
{
    const QString config =
        QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    return config + QStringLiteral("/autostart/") + CachyTrayEntry;
}

} // namespace

QString UpdateSettings::modeName(Mode mode)
{
    switch (mode) {
    case Mode::Install:
        return QStringLiteral("install");
    case Mode::Download:
        return QStringLiteral("download");
    case Mode::Check:
        return QStringLiteral("check");
    case Mode::Never:
        return QStringLiteral("never");
    }
    return QStringLiteral("check");
}

UpdateSettings UpdateSettings::load()
{
    UpdateSettings settings;

    QSettings system(SystemConf, QSettings::IniFormat);
    system.beginGroup(QStringLiteral("Updates"));
    settings.mode = modeFromName(system.value(QStringLiteral("Mode")).toString());
    settings.day = qBound(0, system.value(QStringLiteral("Day"), 0).toInt(), 7);
    settings.hour = qBound(0, system.value(QStringLiteral("Hour"), 3).toInt(), 23);
    settings.flatpak = system.value(QStringLiteral("Flatpak"), true).toBool();
    // Saved here as well as in polkit's rule, as only root and polkit can
    // read polkit's rules folder
    settings.allUsers = system.value(QStringLiteral("AllUsers"), false).toBool();
    system.endGroup();

    // Read from the file itself, which is what really decides, even if
    // someone changed it by hand
    const QFileInfo override(CachyHookOverride);
    settings.cachyRebootHook = !(override.isSymLink()
                                 && override.symLinkTarget() == QLatin1String("/dev/null"));

    QSettings user;
    user.beginGroup(QStringLiteral("LinuxUpdate"));
    settings.aur = user.value(QStringLiteral("aur"), true).toBool();
    settings.notify = user.value(QStringLiteral("notify"), true).toBool();
    user.endGroup();

    QSettings tray(userTrayOverride(), QSettings::IniFormat);
    const bool trayHidden =
        tray.value(QStringLiteral("Desktop Entry/Hidden"), false).toBool();
    // An uninstalled notifier counts as off, or the checkbox would never
    // show as ticked, and OK would turn CachyOS's restart message back on
    settings.cachyNotifier = hasCachyNotifier() && !trayHidden;

    return settings;
}

bool UpdateSettings::systemDiffers(const UpdateSettings &other) const
{
    return systemArguments() != other.systemArguments();
}

QStringList UpdateSettings::systemArguments() const
{
    auto onOff = [](bool on) {
        return on ? QStringLiteral("on") : QStringLiteral("off");
    };
    return {
        modeName(mode),
        QString::number(day),
        QString::number(hour),
        onOff(flatpak),
        onOff(allUsers),
        onOff(cachyRebootHook),
    };
}

void UpdateSettings::saveUser() const
{
    QSettings user;
    user.beginGroup(QStringLiteral("LinuxUpdate"));
    user.setValue(QStringLiteral("aur"), aur);
    user.setValue(QStringLiteral("notify"), notify);
    user.endGroup();

    if (!hasCachyNotifier())
        return;

    const QString overridePath = userTrayOverride();
    // Read the way load() does. The user can have a file of their own there.
    // What changes in it is written when this goes out of scope
    KConfig override(overridePath, KConfig::SimpleConfig);
    KConfigGroup entry = override.group(QStringLiteral("Desktop Entry"));
    const bool wasHidden = entry.readEntry("Hidden", false);
    // The one written below starts nothing, so it has no command
    const bool usersOwn = entry.hasKey("Exec");
    if (cachyNotifier == !wasHidden)
        return;

    if (!cachyNotifier) {
        QDir().mkpath(QFileInfo(overridePath).absolutePath());
        QFile file(overridePath);
        if (usersOwn) {
            entry.writeEntry("Hidden", true);
        } else if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            file.write("[Desktop Entry]\n"
                       "# Written by Linux Update, which shows its own update notifications\n"
                       "Type=Application\n"
                       "Name=Cachy-Update Systray Applet\n"
                       "Hidden=true\n");
        }
        // The daily check and the tray applet that is running right now
        QProcess::startDetached(QStringLiteral("systemctl"),
            {QStringLiteral("--user"), QStringLiteral("disable"), QStringLiteral("--now"),
             QStringLiteral("arch-update.timer")});
        QProcess::startDetached(QStringLiteral("systemctl"),
            {QStringLiteral("--user"), QStringLiteral("stop"),
             QStringLiteral("app-arch\\x2dupdate\\x2dtray@autostart.service")});
        return;
    }

    if (usersOwn) {
        entry.deleteEntry("Hidden");
    } else {
        QFile::remove(overridePath);
    }
    QProcess::startDetached(QStringLiteral("systemctl"),
        {QStringLiteral("--user"), QStringLiteral("enable"), QStringLiteral("--now"),
         QStringLiteral("arch-update.timer")});
    // The applet comes back by itself at the next login. Started now as well,
    // the same way its autostart entry does
    QProcess::startDetached(QStringLiteral("arch-update"), {QStringLiteral("--tray")});
}

QString UpdateSettings::settingsHelper()
{
    return HelperDir + QStringLiteral("update-settings");
}

QString UpdateSettings::installHelper()
{
    return HelperDir + QStringLiteral("update-install");
}

bool UpdateSettings::hasCachyNotifier()
{
    return !QStandardPaths::findExecutable(QStringLiteral("arch-update")).isEmpty();
}

bool UpdateSettings::isCachyOs()
{
    return QFile::exists(CachyHook)
        || !QStandardPaths::findExecutable(QStringLiteral("arch-update")).isEmpty();
}

bool UpdateSettings::hasFlatpak()
{
    return !QStandardPaths::findExecutable(QStringLiteral("flatpak")).isEmpty();
}

bool UpdateSettings::hasYay()
{
    return !QStandardPaths::findExecutable(QStringLiteral("yay")).isEmpty();
}

} // namespace ControlPanel
