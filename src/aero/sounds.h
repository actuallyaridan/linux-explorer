#pragma once

// The Windows 7 sounds a program makes itself

#include <QString>

#include <functional>

namespace Aero {

// Plays a named sound, and a missing file is silence
void playSound(const QString &name);

// Turns a sound's name into the file to play, or into nothing for silence.
// Without one the names are files of the Windows 7 sound theme
void setSoundResolver(std::function<QString(const QString &name)> resolver);

} // namespace Aero
