#pragma once

#include <QString>

#include <functional>

class QObject;

namespace ControlPanel {

// The computer's name and description, which systemd-hostnamed keeps. It asks
// for the password itself, so Explorer needs no rights of its own
namespace ComputerName {

QString name();
// Free text, or nothing
QString description();

// Letters, digits and hyphens, as names on a network have to be
bool isValid(const QString &name);

// Sets what is different. done gets what went wrong, or nothing, and whether
// the password was refused or the prompt was closed, which needs no message.
// It isn't called if context is gone by then
void change(const QString &name, const QString &description, QObject *context,
            std::function<void(const QString &error, bool refused)> done);

} // namespace ComputerName

} // namespace ControlPanel
