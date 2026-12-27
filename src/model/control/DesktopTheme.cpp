#include "model/control/DesktopTheme.h"
#include "model/control/PageProcess.h"

#include <KConfig>
#include <KConfigGroup>
#include <KSharedConfig>
#include <kconfig_version.h>

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLibraryInfo>
#include <QProcess>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QtMath>

#include <algorithm>
#include <utility>

namespace ControlPanel {

namespace {

// AeroThemePlasma's global theme and the effect that draws its glass
const char *const AeroPackage = "authui7";
const char *const GlassEffect = "aeroglassblur";
const char *const GlassGroup = "Effect-aeroglassblur";

const char *const UnsavedId = "unsaved";

// Win7's sixteen colours, in the order AeroThemePlasma numbers them. The first
// two digits are the strength
struct GlassPreset {
    const char *name;
    const char *color;
};
const GlassPreset GlassPresets[] = {
    { "Sky", "#6b74b8fc" },      { "Twilight", "#a80046ad" },
    { "Sea", "#8032cdcd" },      { "Leaf", "#6614a600" },
    { "Lime", "#6697d937" },     { "Sun", "#54fadc0e" },
    { "Pumpkin", "#80ff9c00" },  { "Ruby", "#a8ce0f0f" },
    { "Fuchsia", "#66ff0099" },  { "Blush", "#70fcc7f8" },
    { "Violet", "#856e3ba1" },   { "Lavender", "#528d5a94" },
    { "Taupe", "#6698844c" },    { "Chocolate", "#a84f1b1b" },
    { "Slate", "#80555555" },    { "Frost", "#54fcfcfc" },
};

// The themes Windows 7 comes with, as in its own .theme files. The sounds are
// those of AeroThemePlasma
struct AeroTheme {
    const char *name;
    const char *color;
    const char *sounds;
};
const AeroTheme AeroThemes[] = {
    { "Windows 7", "Sky", "Windows 7" },
    { "Architecture", "Twilight", "Windows 7 Cityscape" },
    { "Characters", "Taupe", "Windows 7 Characters" },
    { "Landscapes", "Slate", "Windows 7 Landscape" },
    { "Nature", "Lavender", "Windows 7 Garden" },
    { "Scenes", "Violet", "Windows 7 Quirky" },
};

// The default background of Windows 7, which AeroThemePlasma's login screen
// brings along, though without the logo
const char *const DefaultPicture =
    "/usr/share/sddm/themes/win7-sddm-theme/Backgrounds/img0.jpg";

QString locateData(const QString &path)
{
    return QStandardPaths::locate(QStandardPaths::GenericDataLocation, path,
                                  QStandardPaths::LocateDirectory);
}

// The settings are read afresh, as other programs change them too
KSharedConfigPtr freshConfig(const QString &file)
{
    KSharedConfigPtr config = KSharedConfig::openConfig(file);
    config->reparseConfiguration();
    return config;
}

QString currentPackage()
{
    // AeroThemePlasma's session has its look before any theme is applied
    const bool aeroSession = qEnvironmentVariable("PLASMA_DEFAULT_SHELL")
        == QLatin1String("io.gitgud.wackyideas.desktop");
    return KConfigGroup(freshConfig(QStringLiteral("kdeglobals")),
                        QStringLiteral("KDE"))
        .readEntry("LookAndFeelPackage",
                   aeroSession ? QString::fromLatin1(AeroPackage)
                               : QStringLiteral("org.kde.breeze.desktop"));
}

bool hasGlass()
{
    return QFileInfo::exists(QLibraryInfo::path(QLibraryInfo::PluginsPath)
                             + QStringLiteral("/kwin/effects/plugins/aeroglassblur.so"));
}

QColor presetColor(const QString &name)
{
    for (const GlassPreset &preset : GlassPresets) {
        if (name == QLatin1String(preset.name))
            return QColor(QLatin1String(preset.color));
    }
    return {};
}

// The effect stores hue, saturation and brightness as whole numbers, so a
// colour that was stored comes back a little different
struct GlassValues {
    int hue = 0;
    int saturation = 0;
    int brightness = 0;
    int intensity = 0;

    bool operator==(const GlassValues &other) const
    {
        return qAbs(hue - other.hue) <= 1
            && qAbs(saturation - other.saturation) <= 1
            && qAbs(brightness - other.brightness) <= 1
            && qAbs(intensity - other.intensity) <= 1;
    }
};

GlassValues glassValues(const QColor &color)
{
    // Greys have no hue, which Qt says with -1
    return { qMax(0, color.hsvHue()), int(color.hsvSaturationF() * 100.0f),
             int(color.valueF() * 100.0f), color.alpha() };
}

// Rounded up, so that glassValues() gives the same numbers again
QColor glassColor(const GlassValues &values)
{
    return QColor::fromHsv(qBound(0, values.hue, 359),
                           qCeil(qBound(0, values.saturation, 100) * 2.55),
                           qCeil(qBound(0, values.brightness, 100) * 2.55),
                           qBound(0, values.intensity, 255));
}

QColor currentGlass()
{
    const KConfigGroup group(freshConfig(QStringLiteral("kwinrc")),
                             QLatin1String(GlassGroup));
    return glassColor({ group.readEntry("AeroHue", 0),
                        group.readEntry("AeroSaturation", 50),
                        group.readEntry("AeroBrightness", 50),
                        group.readEntry("AeroIntensity", 50) });
}

void applyGlass(const QColor &color)
{
    KConfigGroup group(freshConfig(QStringLiteral("kwinrc")),
                       QLatin1String(GlassGroup));
    const GlassValues values = glassValues(color);

    // The Window Color window remembers which of its squares is chosen. The
    // first one is the user's own colour
    int chosen = 0;
    int number = 1;
    for (const GlassPreset &preset : GlassPresets) {
        if (glassValues(QColor(QLatin1String(preset.color))) == values)
            chosen = number;
        ++number;
    }
    if (chosen == 0)
        group.writeEntry("CustomColor", color.name(QColor::HexArgb));
    group.writeEntry("AccentColorGroup", 0);
    group.writeEntry("AccentColorName", chosen);
    group.writeEntry("AeroHue", values.hue);
    group.writeEntry("AeroSaturation", values.saturation);
    group.writeEntry("AeroBrightness", values.brightness);
    group.writeEntry("AeroIntensity", values.intensity);
#if KCONFIG_VERSION >= QT_VERSION_CHECK(6, 33, 0)
    group.config()->syncNow();
#else
    group.config()->sync();
#endif

    QDBusMessage message = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.KWin"), QStringLiteral("/Effects"),
        QStringLiteral("org.kde.kwin.Effects"), QStringLiteral("reconfigureEffect"));
    message << QString::fromLatin1(GlassEffect);
    QDBusConnection::sessionBus().call(message, QDBus::NoBlock);
}

const char *const PicturePlugin = "org.kde.image";
const char *const SlidesPlugin = "org.kde.slideshow";

// All that Plasma says about a screen's background, or nothing without Plasma
QVariantMap plasmaWallpaper(int screen)
{
    QDBusMessage message = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.plasmashell"), QStringLiteral("/PlasmaShell"),
        QStringLiteral("org.kde.PlasmaShell"), QStringLiteral("wallpaper"));
    message.setAutoStartService(false);
    message << uint(screen);
    const QDBusMessage reply =
        QDBusConnection::sessionBus().call(message, QDBus::Block, 1000);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
        return {};
    return qdbus_cast<QVariantMap>(reply.arguments().first());
}

void setPlasmaWallpaper(int screen, const QString &plugin, const QVariantMap &settings)
{
    QDBusMessage message = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.plasmashell"), QStringLiteral("/PlasmaShell"),
        QStringLiteral("org.kde.PlasmaShell"), QStringLiteral("setWallpaper"));
    message << plugin << settings << uint(screen);
    QDBusConnection::sessionBus().call(message, QDBus::NoBlock);
}

// Asks Plasma for each screen's background, leaving out the defaults it adds
QVariantList currentWallpapers()
{
    QVariantList screens;
    const int count = qMax(1, int(QGuiApplication::screens().size()));
    for (int screen = 0; screen < count; ++screen) {
        const QVariantMap all = plasmaWallpaper(screen);
        if (all.isEmpty())
            break;

        QVariantMap wallpaper;
        // What a picture and a slide show are made of. Plasma keeps settings of
        // both, whichever is shown. Other wallpapers keep all of theirs
        static const QStringList pictureKeys = {
            "wallpaperPlugin", "Image", "FillMode", "Color", "Blur",
        };
        static const QStringList slideKeys = {
            "wallpaperPlugin", "FillMode", "Color", "Blur", "SlidePaths",
            "SlideInterval", "SlideshowMode", "SlideshowFoldersFirst",
            "UncheckedSlides",
        };
        const QString plugin = all.value(QStringLiteral("wallpaperPlugin")).toString();
        const bool picture = plugin == QLatin1String("org.kde.image");
        const bool slides = plugin == QLatin1String("org.kde.slideshow");
        for (auto it = all.constBegin(); it != all.constEnd(); ++it) {
            const bool isDefault = it.key().endsWith(QLatin1String("Default"));
            const bool wanted = picture ? pictureKeys.contains(it.key())
                : slides ? slideKeys.contains(it.key())
                : !isDefault;
            // Anything that isn't a plain value can't be stored and sent back
            const int type = it.value().typeId();
            const bool plain = type == QMetaType::QString || type == QMetaType::QStringList
                || type == QMetaType::Int || type == QMetaType::Bool
                || type == QMetaType::Double;
            if (wanted && plain)
                wallpaper.insert(it.key(), it.value());
        }
        if (!wallpaper.isEmpty())
            screens << wallpaper;
    }
    return screens;
}

// Plasma's number for a picture that fills the screen, cut where it has to be
const int CroppedFill = 2;

QVariantMap pictureWallpaper(const QString &path)
{
    return { { "wallpaperPlugin", "org.kde.image" },
             { "Image", QUrl::fromLocalFile(path).toString() },
             { "FillMode", CroppedFill } };
}

QVariantMap slideShow(const QString &folder)
{
    // As in Win7's themes: a new picture every half an hour, in order, each
    // filling the screen
    const int alphabetical = 1;
    return { { "wallpaperPlugin", "org.kde.slideshow" },
             { "SlidePaths", QStringList { folder } },
             { "SlideInterval", 1800 },
             { "SlideshowMode", alphabetical },
             { "FillMode", CroppedFill } };
}

const QStringList &pictureFilters()
{
    static const QStringList filters { "*.jpg", "*.jpeg", "*.png", "*.webp", "*.jxl" };
    return filters;
}

QStringList picturesIn(const QString &folder)
{
    QStringList files;
    const QFileInfoList entries = QDir(folder).entryInfoList(
        pictureFilters(), QDir::Files, QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo &entry : entries)
        files << entry.filePath();

    // The order Plasma's slide show has
    std::sort(files.begin(), files.end(), [](const QString &a, const QString &b) {
        return QString::localeAwareCompare(a, b) < 0;
    });
    return files;
}

// The picture a slide show with these settings starts with, as an address
QString firstPicture(const QVariantMap &settings)
{
    const QStringList folders =
        settings.value(QStringLiteral("SlidePaths")).toStringList();
    for (const QString &folder : folders) {
        const QUrl url = QUrl::fromUserInput(folder, QString(), QUrl::AssumeLocalFile);
        const QStringList files = picturesIn(url.toLocalFile());
        if (!files.isEmpty())
            return QUrl::fromLocalFile(files.first()).toString();
    }
    return {};
}

// Plasma's own wallpapers are folders with the picture in several sizes, of
// which the smallest will do for a preview
QString pictureOf(const QString &path)
{
    const QFileInfo info(path);
    if (info.isFile())
        return path;
    if (!info.isDir())
        return {};

    QString smallest;
    qint64 size = 0;
    for (const QString &file : picturesIn(path + QStringLiteral("/contents/images"))) {
        const qint64 bytes = QFileInfo(file).size();
        if (smallest.isEmpty() || bytes < size) {
            smallest = file;
            size = bytes;
        }
    }
    return smallest;
}

// A global theme names its wallpaper without saying where it is
QString findWallpaper(const QString &name)
{
    if (name.isEmpty())
        return {};
    const QString folder = locateData(QStringLiteral("wallpapers/") + name);
    if (!folder.isEmpty())
        return folder;

    const QStringList bases = QStandardPaths::locateAll(
        QStandardPaths::GenericDataLocation, QStringLiteral("wallpapers"),
        QStandardPaths::LocateDirectory);
    for (const QString &base : bases) {
        QDirIterator files(base, pictureFilters(), QDir::Files,
                           QDirIterator::Subdirectories);
        while (files.hasNext()) {
            const QFileInfo file(files.next());
            if (file.completeBaseName() == name)
                return file.filePath();
        }
    }
    return {};
}

QColor readColor(const KConfig &scheme, const char *group, const char *key,
                 const QColor &fallback)
{
    return KConfigGroup(&scheme, QLatin1String(group)).readEntry(key, fallback);
}

// The colours the preview's window is painted with
void readScheme(DesktopTheme &theme, const QString &colorScheme)
{
    const QString file = QStandardPaths::locate(
        QStandardPaths::GenericDataLocation,
        QStringLiteral("color-schemes/%1.colors").arg(colorScheme));
    const KConfig scheme(file, KConfig::SimpleConfig);
    theme.title = readColor(scheme, "WM", "activeBackground", QColor(0xB9, 0xD1, 0xEA));
    theme.titleText = readColor(scheme, "WM", "activeForeground", Qt::black);
    theme.window = readColor(scheme, "Colors:View", "BackgroundNormal", Qt::white);
    theme.windowText = readColor(scheme, "Colors:View", "ForegroundNormal", Qt::black);
}

// What a global theme sets, from its "defaults" file
QString packageDefault(const QString &package, const char *group, const char *subgroup,
                       const char *key)
{
    const QString folder =
        locateData(QStringLiteral("plasma/look-and-feel/") + package);
    const KConfig defaults(folder + QStringLiteral("/contents/defaults"),
                           KConfig::SimpleConfig);
    KConfigGroup entry(&defaults, QLatin1String(group));
    if (subgroup)
        entry = KConfigGroup(&entry, QLatin1String(subgroup));
    return entry.readEntry(key, QString());
}

SoundScheme themeSounds(const QString &wanted)
{
    const SoundScheme before = SoundScheme::current();
    SoundScheme sounds = before;
    if (!locateData(QStringLiteral("sounds/") + wanted).isEmpty())
        sounds.setTheme(wanted);

    // A new sound theme brings every sound back, but whoever silenced the one
    // for changing themes wants to change them in silence
    for (int i = 0; i < SoundScheme::events().size(); ++i) {
        if (SoundScheme::events()[i].id == QLatin1String("changeTheme"))
            sounds.choices[i].on = before.choices[i].on;
    }
    return sounds;
}

// How long Plasma's fade from one picture to the next takes, which follows the
// animation speed in System Settings
int fadeTime()
{
    const double speed = KConfigGroup(freshConfig(QStringLiteral("kdeglobals")),
                                      QStringLiteral("KDE"))
                             .readEntry("AnimationDurationFactor", 1.0);
    return qRound(1000 * qBound(0.0, speed, 10.0));
}

// For a large picture to be read before it shows
const int LoadTime = 500;

// Does the second half of a change of background when its time has come. Only
// the last one asked for counts. Closing Explorer doesn't leave it half done
void finishLater(int delay, const std::function<void()> &step)
{
    static std::function<void()> pending;
    static QTimer *timer = nullptr;
    if (!timer) {
        const auto finish = [] {
            timer->stop();
            if (const std::function<void()> last = std::exchange(pending, nullptr))
                last();
        };
        timer = new QTimer(qApp);
        timer->setSingleShot(true);
        QObject::connect(timer, &QTimer::timeout, qApp, finish);
        QObject::connect(qApp, &QCoreApplication::aboutToQuit, qApp, finish);
    }
    pending = step;
    timer->start(delay);
}

// Changes the background, and returns how long that takes to show.
//
// Plasma fades from picture to picture, and within a slide show, but cuts from
// one of the two to the other. So a slide show starts out as its first picture,
// and is put in its place once that has faded in. The other way around, the
// slide show first becomes the picture it is at, which then fades
int applyWallpapers(const QVariantList &wallpapers)
{
    if (wallpapers.isEmpty())
        return 0;

    int delay = 0;
    int duration = LoadTime + fadeTime();
    QList<std::function<void()>> later;
    const int count = qMax(1, int(QGuiApplication::screens().size()));
    for (int screen = 0; screen < count; ++screen) {
        // A theme from when there were fewer screens repeats its last one
        const int index = qMin(screen, int(wallpapers.size()) - 1);
        QVariantMap settings = wallpapers[index].toMap();
        const QString plugin =
            settings.take(QStringLiteral("wallpaperPlugin")).toString();
        const QVariantMap before = plasmaWallpaper(screen);
        const QString pluginBefore =
            before.value(QStringLiteral("wallpaperPlugin")).toString();
        const QVariant fill = settings.value(QStringLiteral("FillMode"), CroppedFill);

        QString first;
        if (plugin == QLatin1String(SlidesPlugin)) {
            first = firstPicture(settings);
            // Where the slide show starts
            if (!first.isEmpty())
                settings.insert(QStringLiteral("Image"), first);
        }

        if (!first.isEmpty() && pluginBefore == QLatin1String(PicturePlugin)) {
            setPlasmaWallpaper(screen, pluginBefore,
                               { { "Image", first }, { "FillMode", fill } });
            delay = LoadTime + fadeTime();
            // Until Plasma has the slide show, and can be asked about it
            duration = delay + 300;
        } else if (plugin == QLatin1String(PicturePlugin)
                   && pluginBefore == QLatin1String(SlidesPlugin)) {
            setPlasmaWallpaper(screen, plugin,
                               { { "Image", before.value(QStringLiteral("Image")) },
                                 { "FillMode", before.value(QStringLiteral("FillMode"),
                                                            CroppedFill) } });
            delay = LoadTime;
            duration = delay + LoadTime + fadeTime();
        } else {
            setPlasmaWallpaper(screen, plugin, settings);
            continue;
        }
        later << [screen, plugin, settings]() {
            setPlasmaWallpaper(screen, plugin, settings);
        };
    }
    // Also without a second half, as it replaces one that is still to come
    finishLater(delay, [later]() {
        for (const std::function<void()> &step : later)
            step();
    });
    return duration;
}

// Returns how long the change takes to show
int applySettings(const DesktopTheme &theme)
{
    const int duration = applyWallpapers(theme.wallpapers);
    if (theme.glass.isValid() && hasGlass())
        applyGlass(theme.glass);
    theme.sounds.apply();
    return duration;
}

} // namespace

QStringList DesktopTheme::pictures() const
{
    if (wallpapers.isEmpty())
        return {};
    const QVariantMap wallpaper = wallpapers.first().toMap();
    const QString plugin = wallpaper.value(QStringLiteral("wallpaperPlugin")).toString();
    if (plugin == QLatin1String("org.kde.slideshow")) {
        QStringList files;
        for (const QString &folder :
             wallpaper.value(QStringLiteral("SlidePaths")).toStringList())
            files << picturesIn(QUrl::fromUserInput(folder, QString(),
                                                    QUrl::AssumeLocalFile).toLocalFile());
        return files.mid(0, 3);
    }
    const QUrl image = QUrl::fromUserInput(
        wallpaper.value(QStringLiteral("Image")).toString(), QString(),
        QUrl::AssumeLocalFile);
    const QString file = pictureOf(image.toLocalFile());
    if (file.isEmpty())
        return {};
    return { file };
}

namespace DesktopThemes {

QString unsavedId()
{
    return QString::fromLatin1(UnsavedId);
}

bool hasAeroThemePlasma()
{
    return !locateData(QStringLiteral("plasma/look-and-feel/")
                       + QLatin1String(AeroPackage)).isEmpty();
}

DesktopTheme current()
{
    DesktopTheme theme;
    theme.kind = DesktopTheme::Kind::Mine;
    theme.id = unsavedId();
    theme.name = QStringLiteral("Unsaved Theme");
    theme.package = currentPackage();
    theme.wallpapers = currentWallpapers();
    theme.sounds = SoundScheme::current();
    // Other looks have no glass, even where the effect is installed
    if (theme.package == QLatin1String(AeroPackage) && hasGlass())
        theme.glass = currentGlass();
    readScheme(theme, KConfigGroup(freshConfig(QStringLiteral("kdeglobals")),
                                   QStringLiteral("General"))
                          .readEntry("ColorScheme", QString()));
    return theme;
}

QList<DesktopTheme> aero()
{
    // They are colours of the glass, so they need the look that has it
    if (!hasGlass() || currentPackage() != QLatin1String(AeroPackage))
        return {};

    QList<DesktopTheme> themes;
    for (const AeroTheme &known : AeroThemes) {
        DesktopTheme theme;
        theme.kind = DesktopTheme::Kind::Aero;
        theme.id = QString::fromLatin1(known.name);
        theme.name = theme.id;
        theme.package = QString::fromLatin1(AeroPackage);
        theme.glass = presetColor(QString::fromLatin1(known.color));
        theme.sounds = themeSounds(QString::fromLatin1(known.sounds));

        // Windows' pictures belong to Microsoft and can't come with Explorer.
        // Those the user has are found by the name of their folder. Without
        // them a theme has the default background, not the one there is
        const QString folder =
            locateData(QStringLiteral("wallpapers/") + theme.name);
        const QStringList files = picturesIn(folder);
        if (files.size() > 1)
            theme.wallpapers << slideShow(folder);
        else if (files.size() == 1)
            theme.wallpapers << pictureWallpaper(files.first());
        else if (QFileInfo::exists(QLatin1String(DefaultPicture)))
            theme.wallpapers << pictureWallpaper(QString::fromLatin1(DefaultPicture));
        themes << theme;
    }
    return themes;
}

QList<DesktopTheme> global()
{
    if (hasAeroThemePlasma())
        return {};

    QList<DesktopTheme> themes;
    QSet<QString> seen;
    const QStringList bases = QStandardPaths::locateAll(
        QStandardPaths::GenericDataLocation, QStringLiteral("plasma/look-and-feel"),
        QStandardPaths::LocateDirectory);
    for (const QString &base : bases) {
        const QStringList packages =
            QDir(base).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QString &package : packages) {
            const QString folder = base + QLatin1Char('/') + package;
            QFile metadata(folder + QStringLiteral("/metadata.json"));
            if (seen.contains(package) || !metadata.open(QIODevice::ReadOnly))
                continue;
            // One that is only a splash screen or a lock screen sets no colours
            const QString scheme =
                packageDefault(package, "kdeglobals", "General", "ColorScheme");
            if (scheme.isEmpty())
                continue;
            seen.insert(package);

            DesktopTheme theme;
            theme.kind = DesktopTheme::Kind::Global;
            theme.id = package;
            theme.package = package;
            theme.name = QJsonDocument::fromJson(metadata.readAll())
                             .object().value(QLatin1String("KPlugin")).toObject()
                             .value(QLatin1String("Name")).toString(package);
            const QString picture =
                findWallpaper(packageDefault(package, "Wallpaper", nullptr, "Image"));
            if (!picture.isEmpty())
                theme.wallpapers << pictureWallpaper(picture);
            QString sounds = packageDefault(package, "kdeglobals", "Sounds", "Theme");
            // KDE's own, which is what these are made for
            if (sounds.isEmpty())
                sounds = QStringLiteral("ocean");
            theme.sounds = themeSounds(sounds);
            readScheme(theme, scheme);
            themes << theme;
        }
    }
    std::sort(themes.begin(), themes.end(),
              [](const DesktopTheme &a, const DesktopTheme &b) {
        return a.name.localeAwareCompare(b.name) < 0;
    });
    return themes;
}

QList<DesktopTheme> mine()
{
    QSettings settings;
    settings.beginGroup(QStringLiteral("personalization/themes"));
    // Those for another look can't be applied next to AeroThemePlasma
    const bool keepLook = hasAeroThemePlasma();
    const QString look = currentPackage();
    QList<DesktopTheme> themes;
    for (const QString &id : settings.childGroups()) {
        settings.beginGroup(id);
        DesktopTheme theme;
        theme.kind = DesktopTheme::Kind::Mine;
        theme.id = id;
        theme.name = settings.value(QStringLiteral("name")).toString();
        theme.package = settings.value(QStringLiteral("package")).toString();
        theme.wallpapers = settings.value(QStringLiteral("wallpapers")).toList();
        const QStringList glass = settings.value(QStringLiteral("glass")).toStringList();
        if (glass.size() == 4) {
            theme.glass = glassColor({ glass[0].toInt(), glass[1].toInt(),
                                       glass[2].toInt(), glass[3].toInt() });
        }
        settings.beginGroup(QStringLiteral("sounds"));
        theme.sounds = SoundScheme::read(settings);
        settings.endGroup();
        settings.endGroup();
        if (keepLook && theme.package != look)
            continue;
        readScheme(theme, packageDefault(theme.package, "kdeglobals", "General",
                                         "ColorScheme"));
        themes << theme;
    }
    // The unsaved one first, as in Win7
    std::sort(themes.begin(), themes.end(),
              [](const DesktopTheme &a, const DesktopTheme &b) {
        const bool aUnsaved = a.id == unsavedId();
        const bool bUnsaved = b.id == unsavedId();
        if (aUnsaved != bUnsaved)
            return aUnsaved;
        return a.name.localeAwareCompare(b.name) < 0;
    });
    return themes;
}

bool sameSettings(const DesktopTheme &a, const DesktopTheme &b)
{
    if (a.package != b.package || a.sounds != b.sounds)
        return false;
    if (a.glass.isValid() != b.glass.isValid())
        return false;
    if (a.glass.isValid() && !(glassValues(a.glass) == glassValues(b.glass)))
        return false;
    // One that keeps the background there is goes with any
    return a.wallpapers.isEmpty() || b.wallpapers.isEmpty() || sameBackground(a, b);
}

bool sameBackground(const DesktopTheme &a, const DesktopTheme &b)
{
    if (a.wallpapers.isEmpty() || b.wallpapers.isEmpty())
        return false;

    // Only what says which pictures, as Plasma fills in the rest
    const QVariantMap first = a.wallpapers.first().toMap();
    const QVariantMap second = b.wallpapers.first().toMap();
    const QString plugin = first.value(QStringLiteral("wallpaperPlugin")).toString();
    if (plugin != second.value(QStringLiteral("wallpaperPlugin")).toString())
        return false;
    auto location = [](const QString &text) {
        const QUrl url = QUrl::fromUserInput(text, QString(), QUrl::AssumeLocalFile);
        return QDir::cleanPath(url.toLocalFile());
    };
    if (plugin == QLatin1String("org.kde.slideshow")) {
        const QStringList one = first.value(QStringLiteral("SlidePaths")).toStringList();
        const QStringList two = second.value(QStringLiteral("SlidePaths")).toStringList();
        return one.size() == two.size()
            && std::equal(one.begin(), one.end(), two.begin(),
                          [&](const QString &x, const QString &y) {
            return location(x) == location(y);
        });
    }
    return location(first.value(QStringLiteral("Image")).toString())
        == location(second.value(QStringLiteral("Image")).toString());
}

void save(const DesktopTheme &theme)
{
    QSettings settings;
    settings.beginGroup(QStringLiteral("personalization/themes/") + theme.id);
    settings.remove(QString());
    settings.setValue(QStringLiteral("name"), theme.name);
    settings.setValue(QStringLiteral("package"), theme.package);
    settings.setValue(QStringLiteral("wallpapers"), theme.wallpapers);
    if (theme.glass.isValid()) {
        // The effect's own numbers, as red, green and blue would round them
        const GlassValues glass = glassValues(theme.glass);
        settings.setValue(QStringLiteral("glass"),
                          QStringList { QString::number(glass.hue),
                                        QString::number(glass.saturation),
                                        QString::number(glass.brightness),
                                        QString::number(glass.intensity) });
    }
    settings.beginGroup(QStringLiteral("sounds"));
    theme.sounds.write(settings);
}

void remove(const QString &id)
{
    QSettings().remove(QStringLiteral("personalization/themes/") + id);
}

void apply(const DesktopTheme &theme, QObject *context,
           std::function<void()> started,
           std::function<void(const QString &error)> finished)
{
    const auto applyRest = [theme, started, finished](QObject *owner) {
        const int duration = applySettings(theme);
        started();
        QTimer::singleShot(duration, owner, [finished]() { finished(QString()); });
    };
    if (theme.package.isEmpty() || theme.package == currentPackage()) {
        applyRest(context);
        return;
    }

    // The page offers no such theme, but this is where it must never happen
    if (hasAeroThemePlasma()) {
        finished(QStringLiteral("This theme would replace AeroThemePlasma's look."));
        return;
    }

    // The look first, as it may bring settings that the rest replaces
    QProcess *process = createPageProcess();
    process->setProcessChannelMode(QProcess::MergedChannels);
    QObject::connect(process, &QProcess::errorOccurred, context,
                     [process, finished](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        finished(process->errorString());
    });
    QObject::connect(process, &QProcess::finished, context,
                     [process, context, applyRest, finished](int code,
                                                             QProcess::ExitStatus status) {
        if (code != 0 || status != QProcess::NormalExit) {
            finished(QString::fromUtf8(process->readAll()).trimmed());
            return;
        }
        applyRest(context);
    });
    process->start(QStringLiteral("plasma-apply-lookandfeel"),
                   { QStringLiteral("--apply"), theme.package });
}

QString wallpaperName(const DesktopTheme &theme)
{
    if (theme.wallpapers.isEmpty())
        return {};
    const QVariantMap wallpaper = theme.wallpapers.first().toMap();
    const QString plugin = wallpaper.value(QStringLiteral("wallpaperPlugin")).toString();
    if (plugin == QLatin1String("org.kde.slideshow"))
        return QStringLiteral("Slide Show");
    if (plugin == QLatin1String("org.kde.color"))
        return QStringLiteral("Solid Color");

    const QString path = QUrl::fromUserInput(
        wallpaper.value(QStringLiteral("Image")).toString(), QString(),
        QUrl::AssumeLocalFile).toLocalFile();
    // Win7's name for its default background, here or among the user's own
    if (path == QLatin1String(DefaultPicture)
        || path.endsWith(QLatin1String("/Windows 7/img0.jpg")))
        return QStringLiteral("Harmony");
    const QFileInfo file(QDir::cleanPath(path));
    if (file.isDir())
        return file.fileName();
    return file.completeBaseName();
}

QString colorName(const DesktopTheme &theme)
{
    if (!theme.glass.isValid()) {
        const QString scheme = KConfigGroup(freshConfig(QStringLiteral("kdeglobals")),
                                            QStringLiteral("General"))
                                   .readEntry("ColorScheme", QString());
        return scheme;
    }
    for (const GlassPreset &preset : GlassPresets) {
        if (glassValues(QColor(QLatin1String(preset.color))) == glassValues(theme.glass))
            return QString::fromLatin1(preset.name);
    }
    return QStringLiteral("Custom");
}

QString soundName(const DesktopTheme &theme)
{
    if (!theme.sounds.enabled)
        return QStringLiteral("No Sounds");
    QString name = theme.sounds.theme;
    for (const SoundTheme &known : SoundScheme::themes()) {
        if (known.id == theme.sounds.theme)
            name = known.name;
    }
    if (theme.sounds.isModified())
        name += QStringLiteral(" (modified)");
    return name;
}

} // namespace DesktopThemes

} // namespace ControlPanel
