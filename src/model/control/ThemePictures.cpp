#include "model/control/ThemePictures.h"

#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QMap>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>

namespace ControlPanel {

namespace {

// The themes, and what Windows calls the folders of their pictures
struct PictureFolder {
    const char *theme;
    const char *folder;
};
const PictureFolder Folders[] = {
    { "Windows 7", "Windows" },
    { "Architecture", "Architecture" },
    { "Characters", "Characters" },
    { "Landscapes", "Landscapes" },
    { "Nature", "Nature" },
    { "Scenes", "Scenes" },
};

// 7-Zip goes by either name
QString sevenZip()
{
    for (const char *name : { "7z", "7zz" }) {
        const QString program = QStandardPaths::findExecutable(QString::fromLatin1(name));
        if (!program.isEmpty())
            return program;
    }
    return {};
}

QString targetFolder(const QString &theme)
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
        + QStringLiteral("/wallpapers/") + theme;
}

bool hasPictures(const QString &theme)
{
    const QStringList folders = QStandardPaths::locateAll(
        QStandardPaths::GenericDataLocation, QStringLiteral("wallpapers/") + theme,
        QStandardPaths::LocateDirectory);
    for (const QString &folder : folders) {
        if (!QDir(folder).entryList({ "*.jpg", "*.jpeg", "*.png", "*.webp", "*.jxl" },
                                    QDir::Files).isEmpty())
            return true;
    }
    return false;
}

// Slide shows go by plain alphabetical order, where img10 is before img7
QString sortableName(const QString &name)
{
    static const QRegularExpression oneDigit(QStringLiteral("^img(\\d\\.)"));
    QString sortable = name;
    return sortable.replace(oneDigit, QStringLiteral("img0\\1"));
}

} // namespace

ThemePictures::ThemePictures(QObject *parent)
    : QObject(parent)
{
}

ThemePictures::~ThemePictures()
{
    cancel();
}

bool ThemePictures::missing()
{
    for (const PictureFolder &folder : Folders) {
        if (!hasPictures(QString::fromLatin1(folder.theme)))
            return true;
    }
    return false;
}

bool ThemePictures::canImport()
{
    return !sevenZip().isEmpty();
}

void ThemePictures::import(const QString &file)
{
    cancel();

    // Not in /tmp, which is often in memory, and Windows' image is gigabytes
    const QString cache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    QDir().mkpath(cache);
    m_folder = std::make_unique<QTemporaryDir>(cache + QStringLiteral("/theme-pictures-XXXXXX"));
    if (!m_folder->isValid()) {
        fail(m_folder->errorString());
        return;
    }

    if (QFileInfo(file).suffix().compare(QLatin1String("iso"), Qt::CaseInsensitive) == 0)
        readDisc(file);
    else
        readImage(file);
}

void ThemePictures::cancel()
{
    if (m_process) {
        m_process->disconnect(this);
        m_process->kill();
        m_process->waitForFinished(2000);
        m_process->deleteLater();
        m_process = nullptr;
    }
    // Deletes the folder and all in it
    m_folder.reset();
}

void ThemePictures::readDisc(const QString &file)
{
    // Discs for both 32 and 64 bit have one in a folder for each
    list(file, { "install.wim", "install.esd" }, [this, file](const QStringList &paths) {
        if (paths.isEmpty()) {
            fail(QStringLiteral("This isn't a Windows disc."));
            return;
        }
        const QString image = paths.first();
        extract(file, { image }, 0, 80, [this, image]() {
            readImage(m_folder->filePath(image));
        });
    });
}

void ThemePictures::readImage(const QString &file)
{
    list(file, { "*.jpg" }, [this, file](const QStringList &paths) {
        // An image holds several editions of Windows, each in a numbered folder.
        // The simplest ones don't have all themes
        static const QRegularExpression pattern(
            QStringLiteral("^(.*)Windows/Web/Wallpaper/([^/]+)/[^/]+$"),
            QRegularExpression::CaseInsensitiveOption);
        QMap<QString, QMap<QString, QStringList>> found;
        for (const QString &path : paths) {
            const QRegularExpressionMatch match = pattern.match(path);
            if (match.hasMatch())
                found[match.captured(2).toLower()][match.captured(1)] << path;
        }

        QStringList wanted;
        bool isWindows7 = false;
        for (const PictureFolder &folder : Folders) {
            const auto editions = found.value(QString::fromLatin1(folder.folder).toLower());
            if (editions.isEmpty())
                continue;
            wanted << editions.first();
            // Later versions have a "Windows" folder too, with another picture
            if (qstrcmp(folder.folder, "Windows") != 0)
                isWindows7 = true;
        }
        if (!isWindows7) {
            fail(QStringLiteral("There are no Windows 7 themes in this file."));
            return;
        }
        extract(file, wanted, 80, 100, [this, wanted]() { copyPictures(wanted); });
    });
}

void ThemePictures::copyPictures(const QStringList &paths)
{
    for (const PictureFolder &folder : Folders) {
        // Pictures the user has stay as they are
        const QString theme = QString::fromLatin1(folder.theme);
        if (hasPictures(theme))
            continue;
        const QString target = targetFolder(theme);
        const QString part = QStringLiteral("/%1/").arg(QLatin1String(folder.folder));
        for (const QString &path : paths) {
            if (!path.contains(QLatin1String("Wallpaper") + part, Qt::CaseInsensitive))
                continue;
            const QFileInfo picture(m_folder->filePath(path));
            // Only real pictures, whatever the file claims to hold
            if (!picture.isFile() || picture.isSymLink()
                || !QImageReader(picture.filePath()).canRead())
                continue;
            // The default background is on its own, and known by its name
            const QString name = qstrcmp(folder.folder, "Windows") == 0
                ? picture.fileName()
                : sortableName(picture.fileName());
            const QString copy = target + QLatin1Char('/') + name;
            if (!QDir().mkpath(target)
                || (!QFileInfo::exists(copy) && !QFile::copy(picture.filePath(), copy))) {
                fail(QStringLiteral("The pictures couldn't be saved in %1.").arg(target));
                return;
            }
        }
    }
    m_folder.reset();
    emit progressChanged(100);
    emit finished(QString());
}

void ThemePictures::list(const QString &archive, const QStringList &patterns,
                         std::function<void(const QStringList &paths)> done)
{
    run(QStringList { "l", "-slt", "-r", "-ssc-", "-sccUTF-8", "--", archive } + patterns,
        -1, -1, [done](const QByteArray &output) {
        // The files come after a line of dashes, the archive's own path before
        const int start = output.indexOf("\n----------");
        QStringList paths;
        if (start >= 0) {
            for (const QByteArray &line : output.mid(start).split('\n')) {
                if (!line.startsWith("Path = "))
                    continue;
                const QString path = QString::fromUtf8(line.mid(7)).trimmed();
                if (!path.contains(QLatin1String("..")))
                    paths << path;
            }
        }
        done(paths);
    });
}

void ThemePictures::extract(const QString &archive, const QStringList &paths, int from,
                            int to, std::function<void()> done)
{
    run(QStringList { "x", "-y", "-bso0", "-bsp1", "-o" + m_folder->path(), "--", archive }
            + paths,
        from, to, [done](const QByteArray &) { done(); });
}

void ThemePictures::run(const QStringList &arguments, int from, int to,
                        std::function<void(const QByteArray &output)> done)
{
    m_process = new QProcess(this);
    // A file with a password would wait for it forever
    m_process->setStandardInputFile(QProcess::nullDevice());

    // Owned by the handlers below, so it lasts as long as the process
    const auto output = std::make_shared<QByteArray>();
    const auto highest = std::make_shared<int>(-1);
    connect(m_process, &QProcess::readyReadStandardOutput, this,
            [this, output, highest, from, to]() {
        const QByteArray text = m_process->readAllStandardOutput();
        if (from < 0) {
            *output += text;
            return;
        }
        static const QRegularExpression percent(QStringLiteral("(\\d+)%"));
        auto matches = percent.globalMatch(QString::fromLatin1(text));
        int last = -1;
        while (matches.hasNext())
            last = matches.next().captured(1).toInt();
        // A number can arrive cut in two, which must not move the bar back
        if (last > *highest) {
            *highest = last;
            emit progressChanged(from + (to - from) * qMin(last, 100) / 100);
        }
    });
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            fail(m_process->errorString());
    });
    connect(m_process, &QProcess::finished, this,
            [this, output, done](int code, QProcess::ExitStatus status) {
        const QString error = QString::fromUtf8(m_process->readAllStandardError());
        m_process->deleteLater();
        m_process = nullptr;
        // 1 is a warning, such as data after the end
        if (status != QProcess::NormalExit || code > 1) {
            if (error.contains(QLatin1String("No space left"), Qt::CaseInsensitive))
                fail(QStringLiteral("There isn't enough free space to unpack the disc."));
            else
                fail(QStringLiteral("The file couldn't be read. It may be damaged, "
                                    "or not a Windows disc."));
            return;
        }
        done(*output);
    });
    m_process->start(sevenZip(), arguments);
}

void ThemePictures::fail(const QString &error)
{
    cancel();
    emit finished(error);
}

} // namespace ControlPanel
