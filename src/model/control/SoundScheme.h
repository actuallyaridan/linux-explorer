#pragma once

#include <QList>
#include <QString>
#include <QStringList>

class QSettings;

namespace ControlPanel {

// Something that can make a sound, such as "Device Connect"
struct SoundEvent {
    QString label;
    // Listed under "Windows Explorer" instead of under Windows itself
    bool inExplorer = false;
    // The programs whose settings hold it and its name there. No programs
    // makes it one of Explorer's own, kept in Explorer's settings
    QStringList components;
    QString id;
    // What sound themes call its sound
    QString soundName;
    // The file Explorer itself plays for it, for sounds Explorer makes
    QString explorerSound;
};

struct SoundTheme {
    // Its folder's name, which is how KDE stores the choice
    QString id;
    QString name;
};

// The Sound window's "sound scheme": KDE's sound theme, and what the user
// changed for each event. It lives in KDE's own settings, so System Settings
// shows the same and every KDE program follows it
class SoundScheme {
public:
    struct Choice {
        bool on = false;
        // Empty for the theme's own sound
        QString file;

        bool operator==(const Choice &other) const
        {
            return on == other.on && file == other.file;
        }
        bool operator!=(const Choice &other) const { return !(*this == other); }
    };

    // The events this computer knows, in the order the window lists them
    static const QList<SoundEvent> &events();
    static QList<SoundTheme> themes();

    static SoundScheme current();
    // Writes what differs from the current settings and tells running programs
    void apply() const;

    // Schemes the user saved under a name of their own
    static QStringList savedNames();
    static SoundScheme saved(const QString &name);
    void save(const QString &name) const;
    static void removeSaved(const QString &name);

    // To and from the group a settings file is at
    static SoundScheme read(QSettings &settings);
    void write(QSettings &settings) const;

    // Another theme, with its sounds for every event
    void setTheme(const QString &id);
    // Whether any event differs from what the theme gives it
    bool isModified() const;

    // The file an event plays, empty for silence
    QString fileFor(int event) const;
    // Stores a file, or the theme's own sound when it is the same one
    void setFile(int event, const QString &file);
    // Every sound the theme brings, as full paths
    QStringList themeFiles() const;

    bool operator==(const SoundScheme &other) const
    {
        return theme == other.theme && enabled == other.enabled
            && choices == other.choices;
    }
    bool operator!=(const SoundScheme &other) const { return !(*this == other); }

    QString theme;
    // Off is the "No Sounds" scheme
    bool enabled = true;
    // One for each of events()
    QList<Choice> choices;
};

// The file for a sound Explorer plays itself, named after the Windows file.
// Empty when the user silenced it
QString explorerSoundFile(const QString &name);

} // namespace ControlPanel
