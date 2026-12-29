#pragma once

#include <QFile>
#include <QLibraryInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QString>
#include <QStringList>
#include <QWidget>

#include "MessageBoxes.h"

namespace ControlPanel {

// External launchers shared by MainWindow's task links and the detail pages'
// sidebar links. Task and sidebar links with no dedicated page in this app hand
// off to the real KDE module, the way the Windows Control Panel opens an applet

// Command for opening a KDE System Settings module, e.g. kcm("kcm_kscreen")
inline QStringList kcm(const char *module)
{
    return { QStringLiteral("kcmshell6"), QString::fromLatin1(module) };
}

// Desktop Gadgets links hook into KDE Plasma's real widget panels. The
// "Desktop Gadgets" heading and "Add gadgets to the desktop" link toggle
// Plasma's widget explorer (the "Add or Manage widgets" panel) over D-Bus;
// "Get more gadgets online" opens the Get-New-Widgets download dialog
inline const QStringList kWidgetExplorerCmd = {
    QStringLiteral("qdbus6"), QStringLiteral("org.kde.plasmashell"),
    QStringLiteral("/PlasmaShell"),
    QStringLiteral("org.kde.PlasmaShell.toggleWidgetExplorer")
};
inline const QStringList kGetWidgetsCmd = {
    QStringLiteral("knewstuff-dialog6"),
    QStringLiteral("/usr/share/knsrcfiles/plasmoids.knsrc")
};

// "Device Manager" links launch the standalone devmgmt program
inline const QStringList kDeviceManagerCmd = {
    QStringLiteral("devmgmt")
};

// Devices and Printers leaves the details of a device to that program, so the
// page needs it, though Explorer itself does not
inline bool deviceManagerInstalled()
{
    return !QStandardPaths::findExecutable(kDeviceManagerCmd.first()).isEmpty();
}
inline const QString kDeviceManagerNeeded =
    QStringLiteral("Devices and Printers needs Linux Device Manager.");
inline const QString kDeviceManagerHint =
    QStringLiteral("Install linux-devmgmt and try again.");

// Whether what a command opens is installed: its program, or for a KDE module
// the module, as kcmshell6 itself says nothing about a missing one
inline bool canLaunch(const QStringList &cmd)
{
    if (cmd.isEmpty() || QStandardPaths::findExecutable(cmd.first()).isEmpty())
        return false;
    if (cmd.first() != QLatin1String("kcmshell6") || cmd.size() < 2
        || !cmd[1].startsWith(QLatin1String("kcm_")))
        return true;
    if (!QStandardPaths::locate(QStandardPaths::ApplicationsLocation,
                                cmd[1] + QStringLiteral(".desktop")).isEmpty())
        return true;
    // Those of the Info Center have no entry of their own
    for (const char *folder : { "systemsettings", "systemsettings_qwidgets",
                                "kinfocenter" }) {
        const QString plugin = QStringLiteral("%1/plasma/kcms/%2/%3.so")
            .arg(QLibraryInfo::path(QLibraryInfo::PluginsPath),
                 QLatin1String(folder), cmd[1]);
        if (QFile::exists(plugin))
            return true;
    }
    return false;
}

// The package that a missing module or program comes in, which for most
// programs has the program's own name
inline QString packageFor(const QStringList &cmd)
{
    if (cmd.first() != QLatin1String("kcmshell6") || cmd.size() < 2)
        return cmd.first();
    if (cmd[1] == QLatin1String("kcm_firewall"))
        return QStringLiteral("plasma-firewall");
    if (cmd[1] == QLatin1String("kcm_kup"))
        return QStringLiteral("kup");
    if (cmd[1] == QLatin1String("kcm_cron"))
        return QStringLiteral("kcron");
    if (cmd[1] == QLatin1String("kcm_samba"))
        return QStringLiteral("kinfocenter");
    return cmd[1];
}

// Launch an external helper (a kcmshell6 module, kfontview, a settings applet…)
// detached. If it isn't installed, tell the user rather than failing silently
inline void launchDetached(QWidget *parent, const QStringList &cmd)
{
    if (cmd.isEmpty())
        return;
    if (!canLaunch(cmd)) {
        const QString package = packageFor(cmd);
        MessageBoxes::showError(parent, QStringLiteral("Control Panel"),
            QStringLiteral("\"%1\" is not installed.").arg(package),
            QStringLiteral("Install it and try again."));
        return;
    }
    if (!QProcess::startDetached(cmd.first(), cmd.mid(1))) {
        MessageBoxes::showError(parent, QStringLiteral("Control Panel"),
            QStringLiteral("\"%1\" could not be started.").arg(cmd.first()));
    }
}

// Win7's Remote settings, KDE's page for letting others use this computer from
// afar. Desktop Sharing is its older program for the same
inline void openRemoteSettings(QWidget *parent)
{
    if (canLaunch(kcm("kcm_krdpserver"))) {
        launchDetached(parent, kcm("kcm_krdpserver"));
        return;
    }
    if (!QStandardPaths::findExecutable(QStringLiteral("krfb")).isEmpty()) {
        launchDetached(parent, { QStringLiteral("krfb") });
        return;
    }
    MessageBoxes::showError(parent, QStringLiteral("Remote settings"),
        QStringLiteral("Remote Desktop is not installed."),
        QStringLiteral("Install krdp and try again."));
}

// Win7's System protection, whose restore points are snapshots here
inline void openSystemProtection(QWidget *parent)
{
    for (const char *name : { "btrfs-assistant", "timeshift-launcher" }) {
        const QString program = QString::fromLatin1(name);
        if (QStandardPaths::findExecutable(program).isEmpty())
            continue;
        launchDetached(parent, { program });
        return;
    }
    MessageBoxes::showError(parent, QStringLiteral("System protection"),
        QStringLiteral("There is no program for system snapshots."),
        QStringLiteral("Install btrfs-assistant or timeshift and try again."));
}

} // namespace ControlPanel
