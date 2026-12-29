#include "TypedAddress.h"
#include "Locations.h"

#include <QDir>
#include <QHash>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStandardPaths>

namespace TypedAddress {

namespace {

const QString kShellPrefix = QStringLiteral("shell:");

QString configFolder()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
}

QString dataFolder()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
}

// Empty when neither Windows nor this session has a variable of the name
QString variableValue(const QString &name)
{
    const QString wanted = name.toLower();
    if (wanted == QLatin1String("userprofile") || wanted == QLatin1String("homepath"))
        return QDir::homePath();
    if (wanted == QLatin1String("username"))
        return QDir(QDir::homePath()).dirName();
    if (wanted == QLatin1String("appdata"))
        return configFolder();
    if (wanted == QLatin1String("localappdata"))
        return dataFolder();
    if (wanted == QLatin1String("temp") || wanted == QLatin1String("tmp"))
        return QDir::tempPath();
    if (wanted == QLatin1String("systemdrive"))
        return QStringLiteral("/");
    // The folders that go by these names when system folders are shown under
    // their Windows ones
    if (wanted == QLatin1String("programfiles"))
        return QStringLiteral("/usr");
    if (wanted == QLatin1String("programdata"))
        return QStringLiteral("/var");
    if (wanted == QLatin1String("windir") || wanted == QLatin1String("systemroot"))
        return QStringLiteral("/etc");

    // Windows ignores the case of a variable's name
    const QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    const QStringList names = environment.keys();
    for (const QString &candidate : names) {
        if (candidate.compare(name, Qt::CaseInsensitive) == 0)
            return environment.value(candidate);
    }
    return {};
}

} // namespace

QString expandVariables(const QString &text)
{
    static const QRegularExpression variable(QStringLiteral("%([A-Za-z_][^%/\\\\]*)%"));

    QString expanded;
    bool foundAny = false;
    qsizetype position = 0;
    QRegularExpressionMatchIterator matches = variable.globalMatch(text);
    while (matches.hasNext()) {
        const QRegularExpressionMatch match = matches.next();
        const QString value = variableValue(match.captured(1));
        if (value.isEmpty())
            continue;

        expanded += text.mid(position, match.capturedStart() - position);
        expanded += value;
        position = match.capturedEnd();
        foundAny = true;
    }
    if (!foundAny)
        return text;

    // Only here, a backslash being an ordinary letter in a Linux file name
    expanded += text.mid(position);
    expanded.replace(QLatin1Char('\\'), QLatin1Char('/'));
    return QDir::cleanPath(expanded);
}

bool isShellFolder(const QString &text)
{
    return text.startsWith(kShellPrefix, Qt::CaseInsensitive);
}

QUrl shellFolder(const QString &text)
{
    if (!isShellFolder(text))
        return {};

    // Windows writes some with spaces, such as "shell:my music"
    QString name = text.mid(kShellPrefix.length()).toLower();
    name.remove(QLatin1Char(' '));

    static const QHash<QString, QUrl> locations = {
        {QStringLiteral("mycomputerfolder"), Locations::computer()},
        {QStringLiteral("controlpanelfolder"), Locations::controlPanel()},
        {QStringLiteral("recyclebinfolder"), QUrl(QStringLiteral("trash:/"))},
        {QStringLiteral("networkplacesfolder"), QUrl(QStringLiteral("remote:/"))},
        {QStringLiteral("recent"), QUrl(QStringLiteral("recentlyused:/files"))},
    };
    const auto location = locations.constFind(name);
    if (location != locations.constEnd())
        return location.value();

    static const QHash<QString, QStandardPaths::StandardLocation> standard = {
        {QStringLiteral("desktop"), QStandardPaths::DesktopLocation},
        {QStringLiteral("downloads"), QStandardPaths::DownloadLocation},
        {QStringLiteral("personal"), QStandardPaths::DocumentsLocation},
        {QStringLiteral("documents"), QStandardPaths::DocumentsLocation},
        {QStringLiteral("mymusic"), QStandardPaths::MusicLocation},
        {QStringLiteral("mypictures"), QStandardPaths::PicturesLocation},
        {QStringLiteral("myvideo"), QStandardPaths::MoviesLocation},
        {QStringLiteral("templates"), QStandardPaths::TemplatesLocation},
        {QStringLiteral("profile"), QStandardPaths::HomeLocation},
        {QStringLiteral("appdata"), QStandardPaths::GenericConfigLocation},
        {QStringLiteral("localappdata"), QStandardPaths::GenericDataLocation},
        {QStringLiteral("cache"), QStandardPaths::GenericCacheLocation},
    };

    QString path;
    const auto folder = standard.constFind(name);
    if (folder != standard.constEnd())
        path = QStandardPaths::writableLocation(folder.value());
    else if (name == QLatin1String("startup"))
        path = configFolder() + QStringLiteral("/autostart");
    else if (name == QLatin1String("programs"))
        path = dataFolder() + QStringLiteral("/applications");

    if (path.isEmpty())
        return {};
    return QUrl::fromLocalFile(path);
}

} // namespace TypedAddress
