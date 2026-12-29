#pragma once

#include <QDateTime>
#include <QString>
#include <QtGlobal>

// The text work behind file names, sizes and dates, kept apart from the dialogs and
// jobs that use it so that the tests can reach it
namespace FileNames {

// Win7 writes a size as "10,1 MB (10 629 632 bytes)"
QString sizeText(quint64 bytes);

// KIO's own date column prefers a relative wording, which is useless in a
// column where the point is comparing rows, and the system locale is used
// rather than the default since the two disagree over how a date is written
QString timestampText(const QDateTime &when);

// On Linux a file is hidden when its name starts with a dot, so ticking
// Hidden turns "notes.txt" into ".notes.txt" and unticking it turns it back
QString hiddenName(const QString &name, bool hidden);

// The name Win7 gives a copy made beside the original, "notes - Copy.txt" for
// the first and "notes - Copy (2).txt" for the second
QString copyName(const QString &name, bool isFolder, int number);

// The names of a multiple rename, "Holiday (1).jpg" and so on
QString numberedName(const QString &name, bool isFolder, const QString &stem,
                     int number);

} // namespace FileNames
