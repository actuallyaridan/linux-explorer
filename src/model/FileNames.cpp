#include "FileNames.h"

#include <QLocale>
#include <QMimeDatabase>
#include <QObject>
#include <QStringList>

#include <cmath>

namespace FileNames {

QString sizeText(quint64 bytes)
{
    if (bytes < 1024) {
        return QObject::tr("%1 bytes (%1 bytes)").arg(bytes);
    }

    double value = bytes;
    const QStringList units = {QObject::tr("KB"), QObject::tr("MB"), QObject::tr("GB"), QObject::tr("TB")};
    int unit = 0;
    value = value / 1024;
    // Anything past the last unit stays in it
    while (value >= 1024 && unit < units.size() - 1) {
        value = value / 1024;
        unit++;
    }

    int decimals = 0;
    if (value < 10) {
        decimals = 2;
    } else if (value < 100) {
        decimals = 1;
    } else {
        decimals = 0;
    }

    const double factor = std::pow(10, decimals);
    value = std::floor(value * factor) / factor;
    const QString number = QLocale::system().toString(value, 'f', decimals);
    const QString shortText = QObject::tr("%1 %2").arg(number).arg(units[unit]);

    const QString exact = QLocale::system().toString(qulonglong(bytes));
    return QObject::tr("%1 (%2 bytes)").arg(shortText, exact);
}

QString timestampText(const QDateTime &when)
{
    if (!when.isValid())
        return {};
    const QLocale locale = QLocale::system();
    return locale.toString(when.date(), QLocale::ShortFormat)
         + QLatin1Char(' ')
         + locale.toString(when.time(), QLocale::ShortFormat);
}

QString hiddenName(const QString &name, bool hidden)
{
    if (hidden) {
        return "." + name;
    } else {
        return name.mid(1);
    }
}

QString copyName(const QString &name, bool isFolder, int number)
{
    QString stem = name;
    QString ending;

    if (!isFolder) {
        // The desktop knows the endings made of two parts, such as .tar.gz,
        // and any other ending is what follows the last dot
        const QString known = QMimeDatabase().suffixForFileName(name);
        int dot = name.lastIndexOf(QLatin1Char('.'));
        if (!known.isEmpty())
            dot = name.length() - known.length() - 1;

        // A dot in front hides the file rather than starting an ending
        if (dot > 0) {
            stem = name.left(dot);
            ending = name.mid(dot);
        }
    }

    QString copy = QObject::tr("%1 - Copy").arg(stem);
    if (number > 1)
        copy = QObject::tr("%1 - Copy (%2)").arg(stem, QString::number(number));
    return copy + ending;
}

QString numberedName(const QString &name, bool isFolder, const QString &stem,
                     int number)
{
    const int dot = name.lastIndexOf(QLatin1Char('.'));
    const bool keepsExtension = dot > 0 && !isFolder;
    QString suffix;
    if (keepsExtension)
        suffix = name.mid(dot);

    return stem + QStringLiteral(" (%1)").arg(number) + suffix;
}

} // namespace FileNames
