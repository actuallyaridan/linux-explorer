#include "model/control/SoundScheme.h"

#include <KConfig>
#include <KConfigGroup>
#include <KSharedConfig>
#include <kconfig_version.h>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>

namespace ControlPanel {

namespace {

// KNotifications' own default, for a desktop where nobody chose a theme
const char *const DefaultTheme = "ocean";

QString systemFile(const QString &component)
{
    return QStringLiteral("knotifications6/%1.notifyrc").arg(component);
}

QString userFile(const QString &component)
{
    return QStringLiteral("%1.notifyrc").arg(component);
}

bool isInstalled(const QString &component)
{
    return !QStandardPaths::locate(QStandardPaths::GenericDataLocation,
                                   systemFile(component)).isEmpty();
}

// An event as its program ships it
KConfigGroup systemGroup(const QString &component, const QString &id)
{
    // Kept open, as these files are long, full of translations, and never
    // change while Explorer runs
    static QHash<QString, KSharedConfigPtr> opened;
    KSharedConfigPtr &config = opened[component];
    if (!config) {
        config = KSharedConfig::openConfig(systemFile(component), KConfig::NoGlobals,
                                           QStandardPaths::GenericDataLocation);
    }
    return KConfigGroup(config, QStringLiteral("Event/") + id);
}

// What the user changed about it
KConfigGroup userGroup(const QString &component, const QString &id)
{
    // Not kept open, so it is read afresh each time and changes made in
    // System Settings show up
    const auto config = KSharedConfig::openConfig(userFile(component),
                                                  KConfig::NoGlobals);
    return KConfigGroup(config, QStringLiteral("Event/") + id);
}

// The [Sounds] settings all KDE programs share, as they are right now
KConfigGroup soundsGroup()
{
    const auto config = KSharedConfig::openConfig(QStringLiteral("kdeglobals"));
    config->reparseConfiguration();
    return KConfigGroup(config, QStringLiteral("Sounds"));
}

// To disk at once, before anyone is told to read it again
void writeNow(KConfigGroup &group)
{
#if KCONFIG_VERSION >= QT_VERSION_CHECK(6, 33, 0)
    group.config()->syncNow();
#else
    group.config()->sync();
#endif
}

QStringList actionsOf(const KConfigGroup &group)
{
    return group.readEntry("Action", QString())
        .split(QLatin1Char('|'), Qt::SkipEmptyParts);
}

bool isOnByDefault(const SoundEvent &event)
{
    // Explorer's dialogs make these sounds whatever KDE does with them
    if (!event.explorerSound.isEmpty() || event.components.isEmpty())
        return true;
    return actionsOf(systemGroup(event.components.first(), event.id))
        .contains(QLatin1String("Sound"));
}

QString themeFolder(const QString &theme)
{
    return QStandardPaths::locate(QStandardPaths::GenericDataLocation,
                                  QStringLiteral("sounds/") + theme,
                                  QStandardPaths::LocateDirectory);
}

// Finds a sound by the rules every Linux program uses: in the theme, then in
// the themes it builds on, and "a-b-c" may fall back to "a-b"
QString findSound(const QString &theme, const QString &name)
{
    QStringList queue { theme, QStringLiteral("freedesktop") };
    QSet<QString> seen;
    while (!queue.isEmpty()) {
        const QString id = queue.takeFirst();
        const QString folder = themeFolder(id);
        if (folder.isEmpty() || seen.contains(id))
            continue;
        seen.insert(id);

        for (QString part = name; !part.isEmpty();) {
            for (const char *suffix : { "oga", "ogg", "wav" }) {
                const QFileInfo file(QStringLiteral("%1/stereo/%2.%3")
                                         .arg(folder, part, QLatin1String(suffix)));
                // Themes that only link to their files give the real one
                if (file.exists())
                    return file.canonicalFilePath();
            }
            part = part.left(qMax(0, part.lastIndexOf(QLatin1Char('-'))));
        }

        const KConfig index(folder + QStringLiteral("/index.theme"),
                            KConfig::SimpleConfig);
        const QStringList parents = KConfigGroup(&index, QStringLiteral("Sound Theme"))
                                        .readEntry("Inherits", QStringList());
        queue = parents + queue;
    }
    return {};
}

QString themeSound(const QString &theme, const SoundEvent &event)
{
    if (!event.soundName.isEmpty())
        return findSound(theme, event.soundName);

    // Not a sound other desktops have, so only the Windows themes bring it
    const QString file = QStringLiteral("%1/og/%2.wav")
                             .arg(themeFolder(theme), event.explorerSound);
    if (QFileInfo::exists(file))
        return file;
    return {};
}

SoundScheme::Choice currentChoice(const SoundEvent &event, const QString &theme)
{
    SoundScheme::Choice choice;
    choice.on = isOnByDefault(event);

    QString sound;
    if (event.components.isEmpty()) {
        QSettings settings;
        settings.beginGroup(QStringLiteral("sound/events/") + event.id);
        choice.on = settings.value(QStringLiteral("on"), choice.on).toBool();
        sound = settings.value(QStringLiteral("file")).toString();
    } else {
        const KConfigGroup group = userGroup(event.components.first(), event.id);
        if (group.hasKey("Action"))
            choice.on = actionsOf(group).contains(QLatin1String("Sound"));
        sound = group.readEntry("Sound", QString());
    }

    if (sound.isEmpty() || sound == event.soundName)
        return choice;

    // Stored as a path, as a file:// address or as another sound's name
    const QUrl url = QUrl::fromUserInput(sound, QStringLiteral("/"),
                                         QUrl::AssumeLocalFile);
    if (sound.contains(QLatin1Char('/')) && url.isLocalFile())
        choice.file = url.toLocalFile();
    else
        choice.file = findSound(theme, sound);

    // Another copy of the theme's own sound isn't a change. AeroThemePlasma's
    // installer leaves such copies behind
    const QString own = themeSound(theme, event);
    if (QFileInfo(own).fileName() == QFileInfo(choice.file).fileName())
        choice.file.clear();
    return choice;
}

void writeChoice(const SoundEvent &event, const SoundScheme::Choice &choice)
{
    if (event.components.isEmpty()) {
        QSettings settings;
        settings.beginGroup(QStringLiteral("sound/events/") + event.id);
        settings.setValue(QStringLiteral("on"), choice.on);
        settings.setValue(QStringLiteral("file"), choice.file);
        return;
    }

    for (const QString &component : event.components) {
        const KConfigGroup shipped = systemGroup(component, event.id);
        KConfigGroup group = userGroup(component, event.id);

        // Sound is one of several actions. The others, such as showing a
        // popup, stay as they are
        QStringList actions = actionsOf(shipped);
        if (group.hasKey("Action"))
            actions = actionsOf(group);
        actions.removeAll(QStringLiteral("Sound"));
        if (choice.on)
            actions << QStringLiteral("Sound");
        group.writeEntry("Action", actions.join(QLatin1Char('|')));

        if (!choice.file.isEmpty())
            group.writeEntry("Sound", choice.file);
        else if (shipped.readEntry("Sound", QString()) == event.soundName)
            group.deleteEntry("Sound");
        else
            group.writeEntry("Sound", event.soundName);
        writeNow(group);

        // Running programs read their settings again when told to
        QDBusMessage message = QDBusMessage::createSignal(
            QStringLiteral("/Config"), QStringLiteral("org.kde.knotification"),
            QStringLiteral("reparseConfiguration"));
        message << component;
        QDBusConnection::sessionBus().send(message);
    }
}

// A name can hold a slash, which would make a group of its own
QString savedGroup(const QString &name)
{
    return QStringLiteral("sound/schemes/")
        + QString::fromLatin1(QUrl::toPercentEncoding(name));
}

} // namespace

const QList<SoundEvent> &SoundScheme::events()
{
    static const QList<SoundEvent> known = [] {
        const QString plasma = QStringLiteral("plasma_workspace");
        const QString power = QStringLiteral("powerdevil");
        const QList<SoundEvent> all = {
            { "Asterisk", false, { plasma }, "messageInformation",
              "dialog-information", "Windows Ding" },
            // Win7 plays the logon sound for it, and so do its sound themes
            { "Change Theme", false, {}, "changeTheme", "desktop-login",
              "Change Theme" },
            { "Critical Battery Alarm", false, { power }, "criticalbattery",
              "battery-low", {} },
            { "Critical Stop", false, { plasma }, "messageCritical",
              "dialog-error-critical", "Windows Critical Stop" },
            { "Default Beep", false, { plasma }, "beep", "bell-window-system", {} },
            { "Device Connect", false, { plasma }, "deviceAdded", "device-added", {} },
            { "Device Disconnect", false, { plasma }, "deviceRemoved",
              "device-removed", {} },
            { "Device Failed to Connect", false, { "kded_bolt" }, "deviceAuthError",
              "device-error", {} },
            { "Exclamation", false, { plasma }, "messageWarning", "dialog-warning",
              "Windows Exclamation" },
            { "Low Battery Alarm", false, { power }, "lowbattery",
              "battery-caution", {} },
            { "Program Error", false, { plasma }, "fatalerror",
              "dialog-error-serious", {} },
            { "Question", false, { plasma }, "messageQuestion", "dialog-question", {} },
            { "Linux Logoff", false, { plasma }, "exitkde", "desktop-logout", {} },
            { "Linux Logon", false, { plasma }, "startkde", "desktop-login", {} },
            { "Linux User Account Control", false,
              { "uac-polkit-agent", "polkit-kde-authentication-agent-1" },
              "authenticate", "dialog-warning-auth", {} },
            { "Empty Recycle Bin", true, { plasma }, "Trash: emptied",
              "trash-empty", {} },
            { "Start Navigation", true, {}, "navigation", {},
              "Windows Navigation Start" },
        };

        // Only what is installed here, a laptop's battery program for example
        QList<SoundEvent> installed;
        for (SoundEvent event : all) {
            const bool ownSound = event.components.isEmpty();
            event.components.removeIf([](const QString &component) {
                return !isInstalled(component);
            });
            if (ownSound || !event.components.isEmpty())
                installed << event;
        }
        return installed;
    }();
    return known;
}

QList<SoundTheme> SoundScheme::themes()
{
    QList<SoundTheme> found;
    QSet<QString> seen;
    const QStringList folders = QStandardPaths::locateAll(
        QStandardPaths::GenericDataLocation, QStringLiteral("sounds"),
        QStandardPaths::LocateDirectory);
    for (const QString &folder : folders) {
        const QStringList ids = QDir(folder).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QString &id : ids) {
            const QString index = QStringLiteral("%1/%2/index.theme").arg(folder, id);
            if (seen.contains(id) || !QFileInfo::exists(index))
                continue;
            const KConfig config(index, KConfig::SimpleConfig);
            const KConfigGroup group(&config, QStringLiteral("Sound Theme"));
            // A theme that others build on, which isn't offered by itself
            if (group.readEntry("Hidden", false))
                continue;
            seen.insert(id);
            found.append({ id, group.readEntry("Name", id) });
        }
    }
    std::sort(found.begin(), found.end(), [](const SoundTheme &a, const SoundTheme &b) {
        return a.name.localeAwareCompare(b.name) < 0;
    });
    return found;
}

SoundScheme SoundScheme::current()
{
    const KConfigGroup sounds = soundsGroup();
    SoundScheme scheme;
    scheme.theme = sounds.readEntry("Theme", QString::fromLatin1(DefaultTheme));
    scheme.enabled = sounds.readEntry("Enable", true);
    for (const SoundEvent &event : events())
        scheme.choices << currentChoice(event, scheme.theme);
    return scheme;
}

void SoundScheme::apply() const
{
    const SoundScheme before = current();

    KConfigGroup sounds = soundsGroup();
    if (theme != before.theme)
        sounds.writeEntry("Theme", theme, KConfig::Notify);
    if (enabled != before.enabled)
        sounds.writeEntry("Enable", enabled, KConfig::Notify);
    writeNow(sounds);

    for (int i = 0; i < events().size(); ++i) {
        const SoundEvent &event = events()[i];
        bool changed = choices[i] != before.choices[i];
        // A copy of the old theme's sound would stay behind otherwise
        if (theme != before.theme && !event.components.isEmpty()
            && userGroup(event.components.first(), event.id).hasKey("Sound"))
            changed = true;
        if (changed)
            writeChoice(event, choices[i]);
    }
}

QStringList SoundScheme::savedNames()
{
    QSettings settings;
    settings.beginGroup(QStringLiteral("sound/schemes"));
    QStringList names;
    for (const QString &group : settings.childGroups())
        names << QUrl::fromPercentEncoding(group.toLatin1());
    names.sort(Qt::CaseInsensitive);
    return names;
}

SoundScheme SoundScheme::saved(const QString &name)
{
    QSettings settings;
    settings.beginGroup(savedGroup(name));
    return read(settings);
}

SoundScheme SoundScheme::read(QSettings &settings)
{
    SoundScheme scheme;
    scheme.enabled = settings.value(QStringLiteral("enabled"), true).toBool();
    scheme.theme = settings.value(QStringLiteral("theme"),
                                  QString::fromLatin1(DefaultTheme)).toString();
    for (const SoundEvent &event : events()) {
        const QString key = QString::fromLatin1(QUrl::toPercentEncoding(event.id));
        Choice choice;
        choice.on = settings.value(key + QStringLiteral("/on"),
                                   isOnByDefault(event)).toBool();
        choice.file = settings.value(key + QStringLiteral("/file")).toString();
        scheme.choices << choice;
    }
    return scheme;
}

void SoundScheme::save(const QString &name) const
{
    QSettings settings;
    settings.beginGroup(savedGroup(name));
    write(settings);
}

void SoundScheme::write(QSettings &settings) const
{
    settings.setValue(QStringLiteral("enabled"), enabled);
    settings.setValue(QStringLiteral("theme"), theme);
    for (int i = 0; i < events().size(); ++i) {
        const QString key =
            QString::fromLatin1(QUrl::toPercentEncoding(events()[i].id));
        settings.setValue(key + QStringLiteral("/on"), choices[i].on);
        settings.setValue(key + QStringLiteral("/file"), choices[i].file);
    }
}

void SoundScheme::removeSaved(const QString &name)
{
    QSettings().remove(savedGroup(name));
}

void SoundScheme::setTheme(const QString &id)
{
    theme = id;
    enabled = true;
    for (int i = 0; i < events().size(); ++i) {
        choices[i].file.clear();
        // One that KDE leaves silent but the user turned on stays on
        choices[i].on = choices[i].on || isOnByDefault(events()[i]);
    }
}

bool SoundScheme::isModified() const
{
    for (int i = 0; i < events().size(); ++i) {
        const bool silenced = !choices[i].on && isOnByDefault(events()[i]);
        if (silenced || !choices[i].file.isEmpty())
            return true;
    }
    return false;
}

QString SoundScheme::fileFor(int event) const
{
    if (!enabled || !choices[event].on)
        return {};
    if (!choices[event].file.isEmpty())
        return choices[event].file;
    return themeSound(theme, events()[event]);
}

void SoundScheme::setFile(int event, const QString &file)
{
    Choice &choice = choices[event];
    choice.on = !file.isEmpty();
    choice.file = file;
    if (file == themeSound(theme, events()[event]))
        choice.file.clear();
}

QStringList SoundScheme::themeFiles() const
{
    // The Windows themes keep every sound in "og", under Windows' own names,
    // and "stereo" only links to some of them
    QDir folder(themeFolder(theme) + QStringLiteral("/og"));
    if (!folder.exists())
        folder.setPath(themeFolder(theme) + QStringLiteral("/stereo"));

    QStringList files;
    const QFileInfoList entries = folder.entryInfoList(
        { QStringLiteral("*.wav"), QStringLiteral("*.oga"), QStringLiteral("*.ogg") },
        QDir::Files, QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo &entry : entries)
        files << entry.canonicalFilePath();
    files.removeDuplicates();
    return files;
}

QString explorerSoundFile(const QString &name)
{
    const KConfigGroup sounds = soundsGroup();
    if (!sounds.readEntry("Enable", true))
        return {};

    const QString theme = sounds.readEntry("Theme", QString::fromLatin1(DefaultTheme));
    for (const SoundEvent &event : SoundScheme::events()) {
        if (event.explorerSound != name)
            continue;
        const SoundScheme::Choice choice = currentChoice(event, theme);
        if (!choice.on)
            return {};
        if (!choice.file.isEmpty())
            return choice.file;
        return themeSound(theme, event);
    }
    return {};
}

} // namespace ControlPanel
