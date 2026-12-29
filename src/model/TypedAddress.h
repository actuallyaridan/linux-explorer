#pragma once

#include <QString>
#include <QUrl>

// The things Win7's address bar takes besides a path
namespace TypedAddress {

// Swaps variables such as %userprofile% for what they stand for, with Windows'
// backslashes turned around. One that is unknown is left as typed, and so is
// text without any
QString expandVariables(const QString &text);

// Whether it is one of Win7's shell: names, known or not
bool isShellFolder(const QString &text);

// Where shell:downloads and the like lead, invalid for a name that is unknown
QUrl shellFolder(const QString &text);

} // namespace TypedAddress
