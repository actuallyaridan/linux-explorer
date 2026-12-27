#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace ControlPanel {

// One style of a font, such as Arial Bold
struct FontFace {
    QString style;
    // Usually one, more when the same font is installed twice
    QStringList files;
    int weight = 0;
    int slant = 0;
};

struct FontFamily {
    QString name;
    // Lightest first, upright before italic
    QList<FontFace> faces;

    // What its icon says: "Abg", or letters of the script it was made for
    QString sample;
    // The script it was made for, such as Latin or Hebrew
    QString designedFor;
    // Made for a script the user neither reads nor types, which Win7 shows
    // faded
    bool foreign = false;
    // The user hid it, so programs do not offer it
    bool hidden = false;

    // The most ordinary one, which stands for the family
    const FontFace &regular() const;
    QStringList files() const;
    // "Arial" for several styles and "Andalus Regular" for a single one, as
    // Win7 names them
    QString displayName() const;
};

// The installed fonts, from fontconfig, which every program here gets them from
namespace FontList {

// Reads every font's description, so it belongs on a worker thread
QList<FontFamily> gather();

// Hiding adds the font to a fontconfig file of our own in the user's settings,
// and showing takes it out again. The font itself is not touched. Programs
// that are already open notice when they are next started. False when the file
// could not be written
bool setHidden(const QStringList &families, bool hidden);

// Whether the desktop itself is drawn with this font, in which case it can be
// neither hidden nor deleted
bool isProtected(const QString &family);

} // namespace FontList

} // namespace ControlPanel
