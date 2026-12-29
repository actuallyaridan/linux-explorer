#include "ComputerInfo.h"

#include <QFile>

#include <cmath>

namespace ComputerInfo {

namespace {

// The value after the colon on the first line with that name
//
// These files in /proc report a size of 0, which reading line by line takes
// for an empty file, so everything is read at once and split here
QString procField(const QString &path, const QString &name)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return QString();

    const QString text = QString::fromUtf8(file.readAll());
    const QList<QStringView> lines = QStringView(text).split(u'\n');
    for (const QStringView &line : lines) {
        const int colon = line.indexOf(u':');
        if (colon < 0)
            continue;
        if (line.left(colon).trimmed() == name)
            return line.mid(colon + 1).trimmed().toString();
    }
    return QString();
}

} // namespace

QString processorField(const QString &name)
{
    return procField(QStringLiteral("/proc/cpuinfo"), name);
}

QString processor()
{
    // Asked for on every cleared selection, and it can't change while running
    static const QString model = processorField(QStringLiteral("model name"));
    return model;
}

double usableMemoryGiB()
{
    // Such as "32768000 kB"
    static const QString total = procField(QStringLiteral("/proc/meminfo"),
                                           QStringLiteral("MemTotal"));
    const double kib = total.section(QLatin1Char(' '), 0, 0).toDouble();
    return kib / 1024.0 / 1024.0;
}

int installedMemoryGiB()
{
    // Rounded up to the next even number, which gives back what is written on
    // the box, 15.5 being 16
    int installed = static_cast<int>(std::ceil(usableMemoryGiB()));
    if (installed % 2)
        ++installed;
    return installed;
}

QString workgroup()
{
    return QStringLiteral("WORKGROUP");
}

} // namespace ComputerInfo
