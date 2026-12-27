#pragma once

#include "model/control/SoundScheme.h"

#include <QColor>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <functional>

class QObject;

namespace ControlPanel {

// A theme as the Personalization page means it: the desktop's look, its
// background, the colour of the window glass and the sounds, all at once.
// Everything here is Plasma's own setting, so System Settings shows the same
struct DesktopTheme {
    enum class Kind {
        // Saved by the user, or the "Unsaved Theme" of the current settings
        Mine,
        // Win7's own, for AeroThemePlasma's look
        Aero,
        // KDE's other global themes
        Global,
    };

    Kind kind = Kind::Global;
    // Unique within its kind
    QString id;
    QString name;

    // The global theme, by its folder's name
    QString package;
    // The background, as Plasma describes it, for each screen. Empty for a
    // theme that keeps the one there is
    QVariantList wallpapers;
    // The colour of the glass with its strength as the alpha. Invalid for a
    // look without glass
    QColor glass;
    SoundScheme sounds;

    // For the little window in the preview of a theme without glass
    QColor title;
    QColor titleText;
    QColor window;
    QColor windowText;

    // The pictures of the background, one or the first few of a slide show
    QStringList pictures() const;
};

namespace DesktopThemes {

// Whether AeroThemePlasma is there. Its look is made of far more than a global
// theme sets: its own desktop, taskbar, window frames, Kvantum style and fonts.
// Another global theme replaces part of that, and going back doesn't undo all
// of it. So with it installed, Explorer never changes the global theme, and
// themes are the background, the glass colour and the sounds only
bool hasAeroThemePlasma();

// The settings as they are now
DesktopTheme current();

QList<DesktopTheme> mine();
QList<DesktopTheme> aero();
QList<DesktopTheme> global();

// Whether two themes have the same background. One that keeps the background
// there is has none to compare
bool sameBackground(const DesktopTheme &a, const DesktopTheme &b);

// Whether two themes set the same things
bool sameSettings(const DesktopTheme &a, const DesktopTheme &b);

// Keeps a theme under "My Themes", or replaces the one with the same id
void save(const DesktopTheme &theme);
void remove(const QString &id);

// The id "Unsaved Theme" is kept under, so switching away can be undone
QString unsavedId();

// Sets everything the theme has, see hasAeroThemePlasma() for what it won't.
// Once it is all set, started is called, while the background still fades to the
// new one. When that is over, finished gets what went wrong, or nothing. Neither
// is called if context is gone by then, but the change goes on
void apply(const DesktopTheme &theme, QObject *context,
           std::function<void()> started,
           std::function<void(const QString &error)> finished);

// What the page's bottom row says about the current settings
QString wallpaperName(const DesktopTheme &theme);
QString colorName(const DesktopTheme &theme);
QString soundName(const DesktopTheme &theme);

} // namespace DesktopThemes

} // namespace ControlPanel
