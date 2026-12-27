#pragma once

#include <QFile>
#include <QString>

namespace ControlPanel {

inline QString readSysFile(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    return QString::fromUtf8(file.read(65536)).trimmed();
}

} // namespace ControlPanel
