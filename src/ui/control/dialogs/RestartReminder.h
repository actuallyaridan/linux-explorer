#pragma once

namespace ControlPanel {

// Linux Update's pacman hook leaves /run/reboot-required behind after an
// update that only takes effect after a restart. /run is emptied at every
// boot, so the file is gone again once the computer has restarted
bool restartRequired();

// Restarts through KDE, so open programs can ask to save their work first.
// Other desktops go through logind instead
void restartComputer();

// Win7's "Restart your computer to finish installing important updates"
// dialog. Postpone brings it back after the chosen delay, and Restart now
// restarts. Opening it again while it is up does nothing
void showRestartReminder();

} // namespace ControlPanel
