#pragma once

#include <QStringList>

namespace ControlPanel {

// Linux Update's "Change settings". Some of it is the computer's, kept in
// /etc and written as root through the update-settings helper, and some of
// it is each user's own, kept in Explorer's settings file
struct UpdateSettings {
    // Win7's four "Important updates" choices
    enum class Mode {
        Install,
        Download,
        Check,
        Never,
    };

    // The computer's

    // Off by default: Arch updates are best looked at before they go in
    Mode mode = Mode::Check;
    // 0 is every day, 1 to 7 are Sunday to Saturday
    int day = 0;
    // The hour automatic installs start, Win7's default 3:00
    int hour = 3;
    // Flatpak apps are the recommended updates
    bool flatpak = true;
    // Lets every local user install repository updates without a password
    bool allUsers = false;
    // CachyOS's own "Reboot recommended!" hook, which Linux Update replaces
    bool cachyRebootHook = true;

    // This user's

    // AUR packages are the optional updates. Never installed automatically
    bool aur = true;
    bool notify = true;
    // CachyOS's update checker in the tray and its daily check
    bool cachyNotifier = true;

    static UpdateSettings load();

    // Whether anything changed that only root can write
    bool systemDiffers(const UpdateSettings &other) const;

    // Arguments for the update-settings helper, in the order it reads them
    QStringList systemArguments() const;

    // The user's own part, written straight away. Turning CachyOS's notifier
    // off or on happens here too, as it lives in the user's session
    void saveUser() const;

    // Where the root helpers are installed. Absent in a development build
    static QString settingsHelper();
    static QString installHelper();

    // CachyOS ships its own update notifications, which the page offers to
    // turn off. Other distributions don't show that checkbox
    static bool isCachyOs();
    // cachy-update, CachyOS's update notifier, which can be uninstalled
    static bool hasCachyNotifier();
    static bool hasFlatpak();
    static bool hasYay();

    static QString modeName(Mode mode);
};

} // namespace ControlPanel
