#pragma once

namespace ControlPanel {

// `explorer --update-tray`: Win7's Windows Update icon in the tray. Shown
// while important updates are waiting, download or install, where clicking it
// opens Linux Update, and while a restart is pending, where clicking it opens
// "Restart your computer". Started at login, by a check that finds updates,
// and by a systemd user path unit when an install writes its log or a restart
// becomes required. It ends once there is nothing to show. Runs the event
// loop itself
int runUpdateTray();

} // namespace ControlPanel
