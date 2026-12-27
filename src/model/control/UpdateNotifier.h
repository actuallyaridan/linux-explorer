#pragma once

#include <QString>

namespace ControlPanel {

// `explorer --check-updates`, started once a day by a systemd user timer.
// Checks for updates the same way the Linux Update page does, so the page
// shows the result when it opens, and pops up a notification when there are
// updates. Clicking it opens Linux Update. Runs the event loop itself
int runUpdateCheck();

// When important updates install by themselves, as in "at 03:00" or "on Sunday
// at 03:00". Empty when they wait for the user
QString automaticInstallTime();

// Opens Linux Update in Explorer's Control Panel
void openLinuxUpdate();

} // namespace ControlPanel
