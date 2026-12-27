#include "ui/control/TaskLinks.h"

#include "aero/text.h"
#include "model/control/DesktopTheme.h"
#include "ui/control/Commands.h"
#include "ui/control/ControlPanelView.h"
#include "ui/control/Win7Ui.h"

#include <KApplicationTrader>
#include <KService>

#include <QCoreApplication>
#include <QHash>
#include <QProcess>

#include <functional>

namespace ControlPanel {

namespace {

LinkTarget page(PageId id)
{
    LinkTarget target;
    target.kind = LinkTarget::Page;
    target.page = id;
    return target;
}

LinkTarget applet(const char *id)
{
    LinkTarget target;
    target.kind = LinkTarget::Applet;
    target.applet = QString::fromLatin1(id);
    return target;
}

LinkTarget command(const QStringList &command)
{
    LinkTarget target;
    target.kind = LinkTarget::Command;
    target.command = command;
    return target;
}

LinkTarget settings(const char *module)
{
    return command(kcm(module));
}

// For what is only an explanation, which KDE has no window for
LinkTarget web(const char *address)
{
    return command({ QStringLiteral("xdg-open"), QString::fromLatin1(address) });
}

// The first that is installed. When none is, the first, as that is the one to
// tell the user about
LinkTarget firstInstalled(const QList<QStringList> &commands)
{
    for (const QStringList &candidate : commands) {
        if (canLaunch(candidate))
            return command(candidate);
    }
    return command(commands.first());
}

// The settings window of a widget on the taskbar, which only Plasma can open.
// Both AeroThemePlasma's and Plasma's own widgets are looked for
LinkTarget widgetSettings(const QStringList &widgets)
{
    const QString script = QStringLiteral(
        "const wanted = ['%1'];"
        "const found = panels().flatMap(panel => panel.widgets())"
        ".find(widget => wanted.includes(widget.type));"
        "if (found) found.showConfigurationInterface();")
            .arg(widgets.join(QStringLiteral("','")));
    return command({ QStringLiteral("qdbus6"), QStringLiteral("org.kde.plasmashell"),
                     QStringLiteral("/PlasmaShell"),
                     QStringLiteral("org.kde.PlasmaShell.evaluateScript"), script });
}

LinkTarget startMenuSettings()
{
    return widgetSettings({ "io.gitgud.wackyideas.SevenStart", "org.kde.plasma.kickoff",
                            "org.kde.plasma.kicker", "org.kde.plasma.kickerdash" });
}

LinkTarget taskbarSettings()
{
    return widgetSettings({ "io.gitgud.wackyideas.seventasks",
                            "org.kde.plasma.icontasks", "org.kde.plasma.taskmanager" });
}

LinkTarget trayIconSettings()
{
    return widgetSettings({ "io.gitgud.wackyideas.systemtray",
                            "org.kde.plasma.systemtray" });
}

// A page of the settings of the user's own browser. Firefox and Chromium each
// have relatives that share their addresses, and any other browser just opens
LinkTarget browser(const char *firefoxPage, const char *chromiumPage)
{
    const KService::Ptr service =
        KApplicationTrader::preferredService(QStringLiteral("x-scheme-handler/https"));
    if (!service)
        return settings("kcm_componentchooser");

    // Without the places where an address would go
    QStringList program;
    const QStringList parts = QProcess::splitCommand(service->exec());
    for (const QString &part : parts) {
        if (!part.startsWith(QLatin1Char('%')) && !part.startsWith(QLatin1String("@@")))
            program << part;
    }
    if (program.isEmpty())
        return settings("kcm_componentchooser");

    const auto isOneOf = [&service](std::initializer_list<const char *> names) {
        for (const char *name : names) {
            if (service->exec().contains(QLatin1String(name), Qt::CaseInsensitive))
                return true;
        }
        return false;
    };
    if (isOneOf({ "firefox", "librewolf", "waterfox", "floorp", "zen-browser",
                  "cachy-browser" }))
        program << QString::fromLatin1(firefoxPage);
    else if (isOneOf({ "chrom", "brave", "vivaldi", "microsoft-edge", "opera" }))
        program << QString::fromLatin1(chromiumPage);
    return command(program);
}

LinkTarget backup()
{
    return firstInstalled({ kcm("kcm_kup"), { "deja-dup" }, { "pika-backup" },
                            { "backintime-qt" }, { "vorta" } });
}

LinkTarget diskPartitions()
{
    return firstInstalled({ { "partitionmanager" }, { "gparted" },
                            { "gnome-disks" } });
}

LinkTarget diskCleanup()
{
    return firstInstalled({ { "filelight" }, { "baobab" } });
}

// Without KDE's program for them, the system's log in a terminal
LinkTarget eventLogs()
{
    return firstInstalled({ { "ksystemlog" },
                            { "konsole", "-e", "journalctl", "--boot", "--pager-end" } });
}

// Made when it is clicked and not before, as some look for programs
using Maker = std::function<LinkTarget()>;

const QHash<QString, Maker> &targets()
{
    const auto to = [](PageId id) { return Maker([id]() { return page(id); }); };
    const auto dialog = [](const char *id) { return Maker([id]() { return applet(id); }); };
    const auto kde = [](const char *module) {
        return Maker([module]() { return settings(module); });
    };
    const auto online = [](const char *address) {
        return Maker([address]() { return web(address); });
    };
    const auto run = [](const QStringList &program) {
        return Maker([program]() { return command(program); });
    };
    const Maker glassColors = []() {
        return command(windowColorCommand(DesktopThemes::hasAeroThemePlasma()));
    };

    static const QHash<QString, Maker> all = {
        // Action Center
        { "Action Center",                               to(PageId::ActionCenter) },
        { "Review your computer's status",               to(PageId::ActionCenter) },
        { "Review your computer's status and resolve issues",
          to(PageId::ActionCenter) },
        { "Change Action Center settings",               kde("kcm_notifications") },
        { "Turn off messages about Backup",              kde("kcm_notifications") },
        { "View archived messages",                      eventLogs },
        { "Change User Account Control settings",        kde("kcm_users") },
        { "Find and fix problems",                       run({ "kinfocenter" }) },
        { "Troubleshoot common computer problems",       run({ "kinfocenter" }) },
        { "Troubleshooting",                             run({ "kinfocenter" }) },
        { "Recovery",                                    dialog("protection") },
        { "Restore your computer to an earlier time",    dialog("protection") },
        { "View installed antivirus programs",           to(PageId::ProgramsFeatures) },
        { "What is Network Access Protection?",
          online("https://en.wikipedia.org/wiki/Network_Access_Protection") },

        // Firewall
        { "Linux Firewall",                              to(PageId::Firewall) },
        { "Check firewall status",                       to(PageId::Firewall) },
        { "Allow a program through Linux Firewall",      kde("kcm_firewall") },
        { "Allow a program or feature through Linux Firewall",
          kde("kcm_firewall") },
        { "Change notification settings",                kde("kcm_notifications") },
        { "Turn Linux Firewall on or off",               kde("kcm_firewall") },
        { "Restore defaults",                            kde("kcm_firewall") },
        { "Advanced settings",                           kde("kcm_firewall") },
        { "How does a firewall help protect my computer?",
          online("https://en.wikipedia.org/wiki/Firewall_(computing)") },
        { "What are network locations?",
          online("https://en.wikipedia.org/wiki/Private_network") },

        // System
        { "System",                                      to(PageId::System) },
        { "View amount of RAM and processor speed",      to(PageId::System) },
        { "See the name of this computer",               to(PageId::System) },
        { "Check the Linux Experience Index",            to(PageId::Performance) },
        { "Allow remote access",                         dialog("remote") },
        { "Device Manager",                              run(kDeviceManagerCmd) },
        { "Adjust visual effects",                       kde("kcm_kwin_effects") },
        { "Adjust indexing options",                     kde("kcm_baloofile") },
        { "Adjust power settings",                       to(PageId::PowerOptions) },
        { "Open disk cleanup",                           diskCleanup },
        { "Advanced tools",                              run({ "plasma-systemmonitor" }) },
        { "What do these numbers mean?",
          online("https://en.wikipedia.org/wiki/Windows_System_Assessment_Tool") },
        { "Tips for improving your computer's performance.",
          online("https://wiki.archlinux.org/title/Improving_performance") },
        { "Learn more about scores and software online",
          online("https://wiki.archlinux.org/title/Benchmarking") },

        // Linux Update
        { "Linux Update",                                to(PageId::LinuxUpdate) },
        { "Check for updates",                           to(PageId::LinuxUpdate) },
        { "Turn automatic updating on or off",           to(PageId::UpdateSettings) },
        { "View installed updates",                      to(PageId::InstalledUpdates) },
        { "View update history",                         to(PageId::InstalledUpdates) },
        // Nothing can be hidden yet, so they are all in the list
        { "Restore hidden updates",                      to(PageId::SelectUpdates) },
        { "Updates: frequently asked questions",
          online("https://wiki.archlinux.org/title/System_maintenance") },

        // Power Options
        { "Power Options",                               to(PageId::PowerOptions) },
        { "Choose a power plan",                         to(PageId::PowerOptions) },
        { "Require a password when the computer wakes",  kde("kcm_screenlocker") },
        { "Change what the power buttons do",
          kde("kcm_powerdevilprofilesconfig") },
        { "Choose what the power buttons do",
          kde("kcm_powerdevilprofilesconfig") },
        { "Change when the computer sleeps",
          kde("kcm_powerdevilprofilesconfig") },
        { "Choose when to turn off the display",
          kde("kcm_powerdevilprofilesconfig") },
        { "Change power-saving settings",
          kde("kcm_powerdevilprofilesconfig") },
        { "Create a power plan",
          kde("kcm_powerdevilprofilesconfig") },
        { "Tell me more about power plans",
          online("https://wiki.archlinux.org/title/Power_management") },

        // Backup, disks and administration
        { "Backup and Restore",                          backup },
        { "Back up your computer",                       backup },
        { "Restore files from backup",                   backup },
        { "BitLocker Drive Encryption",                  diskPartitions },
        { "Protect your computer by encrypting data on your disk",
          diskPartitions },
        { "Manage BitLocker",                            diskPartitions },
        { "Administrative Tools",                        run({ "kinfocenter" }) },
        { "Free up disk space",                          diskCleanup },
        { "Defragment your hard drive",                  diskPartitions },
        { "Create and format hard disk partitions",      diskPartitions },
        { "View event logs",                             eventLogs },
        // Programs that start by themselves, for want of a clock
        { "Schedule tasks", []() {
            return firstInstalled({ kcm("kcm_cron"), kcm("kcm_autostart") });
        } },

        // Network and Internet
        { "Network and Sharing Center",                  to(PageId::NetworkSharing) },
        { "View network status and tasks",               to(PageId::NetworkSharing) },
        { "Connect to a network",                        kde("kcm_networkmanagement") },
        { "Set up a new connection or network",          kde("kcm_networkmanagement") },
        { "Troubleshoot my network",                     kde("kcm_networkmanagement") },
        // Explorer's own view of the network, in another window
        { "View network computers and devices",
          run({ QCoreApplication::applicationFilePath(), "remote:/" }) },
        { "Add a wireless device to the network",        kde("kcm_bluetooth") },
        { "HomeGroup",                                   kde("kcm_samba") },
        { "Choose homegroup and sharing options",        kde("kcm_samba") },
        { "Change advanced sharing settings",            kde("kcm_samba") },
        { "Internet Options",                            kde("kcm_proxy") },
        { "Change your homepage", []() {
            return browser("about:preferences#home", "chrome://settings/onStartup");
        } },
        { "Manage browser add-ons", []() {
            return browser("about:addons", "chrome://extensions");
        } },
        { "Delete browsing history and cookies", []() {
            return browser("about:preferences#privacy",
                           "chrome://settings/clearBrowserData");
        } },

        // Hardware and Sound
        { "Devices and Printers",                        to(PageId::DevicesPrinters) },
        { "View devices and printers",                   to(PageId::DevicesPrinters) },
        { "Add a device",                                to(PageId::DevicesPrinters) },
        { "Add a printer",                               to(PageId::DevicesPrinters) },
        { "Mouse",                                       kde("kcm_mouse") },
        { "AutoPlay",                                    kde("kcm_solid_actions") },
        { "Change default settings for media or devices", kde("kcm_solid_actions") },
        { "Play CDs or other media automatically",       kde("kcm_solid_actions") },
        { "Sound",                                       dialog("sound") },
        { "Adjust system volume",                        dialog("sound") },
        { "Manage audio devices",                        dialog("sound") },
        { "Change system sounds",                        dialog("sound:sounds") },
        { "Change sound effects",                        dialog("sound:sounds") },
        { "Display",                                     kde("kcm_kscreen") },
        { "Make text and other items larger or smaller", kde("kcm_kscreen") },
        { "Adjust screen resolution",                    kde("kcm_kscreen") },
        { "Connect to an external display",              kde("kcm_kscreen") },
        { "How to correct monitor flicker (refresh rate)", kde("kcm_kscreen") },

        // Programs
        { "Programs and Features",                       to(PageId::ProgramsFeatures) },
        { "Uninstall a program",                         to(PageId::ProgramsFeatures) },
        // The parts of KDE that can be turned on and off
        { "Turn Linux features on or off",               kde("kcm_kded") },
        // Programs made for X11, which came before Wayland
        { "Run programs made for previous versions of Linux",
          kde("kcm_kwinxwayland") },
        { "How to install a program",                    run({ "plasma-discover" }) },
        { "Default Programs",                            kde("kcm_componentchooser") },
        { "Set your default programs",                   kde("kcm_componentchooser") },
        { "Make a file type always open in a specific program",
          kde("kcm_filetypes") },
        { "Desktop Gadgets",                             run(kWidgetExplorerCmd) },
        { "Add gadgets to the desktop",                  run(kWidgetExplorerCmd) },
        { "Add the Clock gadget to the desktop",         run(kWidgetExplorerCmd) },
        { "Uninstall a gadget",                          run(kWidgetExplorerCmd) },
        { "Restore desktop gadgets installed with Linux", run(kWidgetExplorerCmd) },
        { "Get more gadgets online",                     run(kGetWidgetsCmd) },

        // User accounts
        { "User Accounts",                               to(PageId::UserAccounts) },
        { "Change your account picture",                 to(PageId::UserAccounts) },
        { "Add or remove user accounts",                 to(PageId::UserAccounts) },
        { "Change your Linux Password",                  to(PageId::UserAccounts) },
        { "Parental Controls",                           kde("kcm_users") },
        { "Set up parental controls for any user",       kde("kcm_users") },
        { "Credential Manager",                          kde("kcm_kwallet") },
        { "Manage Linux Credentials",                    kde("kcm_kwallet") },

        // Appearance and Personalization
        { "Personalization",                             to(PageId::Personalization) },
        { "Change the theme",                            to(PageId::Personalization) },
        { "Change desktop background",                   kde("kcm_wallpaper") },
        { "Change window glass colors",                  glassColors },
        { "Change screen saver",                         kde("kcm_screenlocker") },
        { "Taskbar and Start Menu",                      taskbarSettings },
        { "Customize the Start menu",                    startMenuSettings },
        { "Customize icons on the taskbar",              trayIconSettings },
        { "Change the picture on the Start menu",        kde("kcm_users") },
        { "Folder Options",                              dialog("folderoptions") },
        { "Specify single- or double-click to open",     dialog("folderoptions") },
        { "Show hidden files and folders",               dialog("folderoptions:view") },
        { "Fonts",                                       to(PageId::Fonts) },
        { "Preview, delete, or show and hide fonts",     to(PageId::Fonts) },
        { "Change Font Settings",                        kde("kcm_fonts") },
        { "Adjust ClearType text",                       kde("kcm_fonts") },
        { "Change font size",                            kde("kcm_fonts") },
        { "Get more font information online",
          online("https://wiki.archlinux.org/title/Fonts") },
        { "Find a character", []() {
            return firstInstalled({ { "kcharselect" }, { "gucharmap" },
                                    { "plasma-emojier" } });
        } },

        // Clock, Language, and Region
        { "Date and Time",                               dialog("datetime") },
        { "Set the time and date",                       dialog("datetime") },
        { "Change the time zone",                        dialog("datetime") },
        { "Add clocks for different time zones",         dialog("datetime:additional") },
        { "Region and Language",                         kde("kcm_regionandlang") },
        { "Install or uninstall display languages",      kde("kcm_regionandlang") },
        { "Change display language",                     kde("kcm_regionandlang") },
        { "Change location",                             kde("kcm_regionandlang") },
        { "Change the date, time, or number format",     kde("kcm_regionandlang") },
        { "Change keyboards or other input methods",     kde("kcm_keyboard") },
        { "Text Services and Input Language",            kde("kcm_keyboard") },

        // Ease of Access
        { "Ease of Access Center",                       to(PageId::EaseOfAccess) },
        { "Let Linux suggest settings",                  to(PageId::EaseOfAccess) },
        { "Optimize visual display",                     to(PageId::EaseOfAccess) },
        { "Accommodate low vision",                      to(PageId::EaseOfAccess) },
        { "Use screen reader",                           kde("kcm_access") },
        { "Turn on easy access keys",                    kde("kcm_access") },
        { "Turn High Contrast on or off",                kde("kcm_colors") },
        { "Replace sounds with visual cues",             kde("kcm_access") },
        { "Change how your mouse works",                 kde("kcm_mouse") },
        { "Change how your keyboard works",              kde("kcm_access") },
        { "Get recommendations to make your computer easier to use",
                                                         kde("kcm_access") },
        { "Use the computer without a display",          kde("kcm_access") },
        { "Make the computer easier to see",             kde("kcm_access") },
        { "Use the computer without a mouse or keyboard",
                                                         kde("kcm_virtualkeyboard") },
        { "Make the mouse easier to use",                kde("kcm_mouse") },
        { "Make the keyboard easier to use",             kde("kcm_access") },
        { "Use text or visual alternatives for sounds",  kde("kcm_access") },
        { "Make it easier to focus on tasks",            kde("kcm_notifications") },
        // Win7's are for the screen one logs on at
        { "Change administrative settings",              kde("kcm_sddm") },
        { "Speech Recognition",                          kde("kcm_access") },
        { "Start speech recognition",                    kde("kcm_access") },
        { "Set up a microphone",                         dialog("sound:recording") },
    };
    return all;
}

} // namespace

LinkTarget taskTarget(const QString &text)
{
    const auto maker = targets().constFind(text);
    if (maker == targets().constEnd())
        return {};
    return maker.value()();
}

void openTask(QWidget *from, const QString &text)
{
    for (QWidget *widget = from; widget; widget = widget->parentWidget()) {
        if (auto *view = qobject_cast<View *>(widget)) {
            view->openTarget(taskTarget(text));
            return;
        }
    }
}

Aero::LinkLabel *taskLink(const QString &text, const QString &task)
{
    Aero::LinkLabel *link = Win7::link(text);
    link->setWordWrap(true);
    link->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    const QString key = task.isEmpty() ? text : task;
    // Queued, as going to another page deletes the link
    QObject::connect(link, &Aero::LinkLabel::clicked, link,
                     [link, key]() { openTask(link, key); }, Qt::QueuedConnection);
    return link;
}

QStringList windowColorCommand(bool glass)
{
    if (!glass)
        return kcm("kcm_colors");
    // Opened the way AeroThemePlasma's own desktop settings do
    for (const char *loader : { "aeroshell-kcmloader", "aerothemeplasma-kcmloader" }) {
        const QString program = QString::fromLatin1(loader);
        if (!QStandardPaths::findExecutable(program).isEmpty()) {
            return { program,
                     QStringLiteral("kwin/effects/configs/kwin_aeroglassblur_config.so"),
                     QStringLiteral("preferences-desktop-theme-global") };
        }
    }
    return { QStringLiteral("kcmshell6"),
             QStringLiteral("kwin/effects/configs/kwin_aeroglassblur_config") };
}

} // namespace ControlPanel
