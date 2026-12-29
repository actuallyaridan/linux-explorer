#include "model/control/PacmanBackend.h"
#include "model/control/UpdateSettings.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QLockFile>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>

#include <memory>

namespace ControlPanel {

namespace {

// The marker lines our unit's shell writes around pacman's own output
const QString StartMarker = QStringLiteral("@@linux-update start ");
const QString ExitMarker = QStringLiteral("@@linux-update exit ");

const QString RepoUnit = QStringLiteral("linux-update");
const QString FinishedMaking = QStringLiteral("==> Finished making: ");
const QString AurUnit = QStringLiteral("linux-update-aur");

// How many lines of output we keep for the error message
const int TailLines = 40;
// Checks in a row that have to find an update gone before it counts as killed
const int UnitGoneLimit = 3;

// Package names and versions are checked before they can reach a privileged
// pacman or yay command, so a crafted "name old -> new" line can never
// smuggle extra arguments in
bool isValidPackageName(const QString &name)
{
    static const QRegularExpression re(R"(^[a-zA-Z0-9][a-zA-Z0-9@._+\-]*$)");
    return re.match(name).hasMatch();
}

bool isValidVersion(const QString &version)
{
    static const QRegularExpression re(R"(^[a-zA-Z0-9.:_+\-~]+$)");
    return re.match(version).hasMatch();
}

// Plasma's packages that AeroThemePlasma's compiled parts are built
// against. After one of them changes, those parts stop working until they
// are built again
const QStringList PlasmaPackages = {
    QStringLiteral("kwin"),
    QStringLiteral("kwin-x11"),
    QStringLiteral("libplasma"),
    QStringLiteral("plasma-workspace"),
    QStringLiteral("kdecoration"),
};

bool isThemePackage(const QString &name)
{
    return name.startsWith(QLatin1String("aeroshell-"))
        || name.startsWith(QLatin1String("aerothemeplasma-"));
}

struct LocalPackage {
    QString name;
    QString version;
    qint64 installDate = 0;
    // Has libraries or plugins of its own, so it needs rebuilding
    bool compiled = false;
    // The Plasma packages it is built against. None means it stands in for
    // part of Plasma itself, like aeroshell-libplasma, so all of them count
    QStringList plasmaDepends;
};

// The version without the package release: 6.8.4-3.1 is 6.8.4. A new release
// of the same version is only rebuilt by the distribution, which doesn't
// break what was built against it
QString upstreamVersion(const QString &version)
{
    const int dash = version.lastIndexOf(QLatin1Char('-'));
    return dash > 0 ? version.left(dash) : version;
}

// When each Plasma package last moved to another version, from pacman's log
QHash<QString, qint64> plasmaVersionChanges()
{
    static const QRegularExpression lineRe(QStringLiteral(
        R"(^\[([^\]]+)\] \[ALPM\] (?:upgraded|downgraded|installed) (\S+) \((\S+)(?: -> (\S+))?\)$)"));

    QHash<QString, qint64> changes;
    QFile log(QStringLiteral("/var/log/pacman.log"));
    if (!log.open(QIODevice::ReadOnly))
        return changes;

    while (!log.atEnd()) {
        const QString line = QString::fromUtf8(log.readLine()).trimmed();
        if (!line.contains(QLatin1String("[ALPM]")))
            continue;
        const QRegularExpressionMatch match = lineRe.match(line);
        if (!match.hasMatch() || !PlasmaPackages.contains(match.captured(2)))
            continue;

        // An install has one version, an upgrade old -> new
        const QString to = match.captured(4);
        if (!to.isEmpty() && upstreamVersion(match.captured(3)) == upstreamVersion(to))
            continue;
        const QDateTime when = QDateTime::fromString(match.captured(1), Qt::ISODate);
        if (when.isValid())
            changes[match.captured(2)] = when.toSecsSinceEpoch();
    }
    return changes;
}

// One field of a package in pacman's database, such as %NAME%
QString descField(const QStringList &lines, const QString &field)
{
    const int at = lines.indexOf(field);
    if (at < 0 || at + 1 >= lines.size())
        return {};
    return lines.at(at + 1);
}

// Plasma's and AeroThemePlasma's installed packages, read straight from
// pacman's own database, which records when each was installed
QList<LocalPackage> readLocalPackages()
{
    static const QRegularExpression libraryRe(QStringLiteral(R"(\.so(\.[0-9]+)*$)"));
    const QDir local(QStringLiteral("/var/lib/pacman/local"));

    QList<LocalPackage> packages;
    const QStringList entries = local.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &entry : entries) {
        // The folder is name-version-release, so a look at its start skips
        // everything else without opening it
        bool wanted = isThemePackage(entry);
        for (const QString &name : PlasmaPackages) {
            if (entry.startsWith(name + QLatin1Char('-')))
                wanted = true;
        }
        if (!wanted)
            continue;

        QFile desc(local.filePath(entry + QStringLiteral("/desc")));
        if (!desc.open(QIODevice::ReadOnly))
            continue;
        const QStringList lines = QString::fromUtf8(desc.readAll()).split(QLatin1Char('\n'));

        LocalPackage package;
        package.name = descField(lines, QStringLiteral("%NAME%"));
        package.version = descField(lines, QStringLiteral("%VERSION%"));
        package.installDate = descField(lines, QStringLiteral("%INSTALLDATE%")).toLongLong();
        // kwin-x11 also starts with "kwin-", so the real name decides
        if (!isThemePackage(package.name) && !PlasmaPackages.contains(package.name))
            continue;

        if (isThemePackage(package.name)) {
            // Dependencies may carry a version, as in kwin>=6.8
            const int from = lines.indexOf(QStringLiteral("%DEPENDS%"));
            for (int i = from + 1; from >= 0 && i < lines.size() && !lines.at(i).isEmpty(); ++i) {
                const QString depend = lines.at(i).section(QRegularExpression(QStringLiteral("[<>=]")), 0, 0);
                if (PlasmaPackages.contains(depend))
                    package.plasmaDepends << depend;
            }

            QFile files(local.filePath(entry + QStringLiteral("/files")));
            if (files.open(QIODevice::ReadOnly)) {
                const QStringList paths =
                    QString::fromUtf8(files.readAll()).split(QLatin1Char('\n'));
                for (const QString &path : paths) {
                    if (libraryRe.match(path).hasMatch()) {
                        package.compiled = true;
                        break;
                    }
                }
            }
        }
        packages << package;
    }
    return packages;
}

// The shell script every unit runs. It sends all output to the log file,
// then brackets the real command with our start and exit markers. "$@" is
// the command, passed as separate arguments so nothing is ever re-parsed
QString unitScript()
{
    return QStringLiteral(
        "exec > \"$RUNTIME_DIRECTORY/log\" 2>&1\n"
        "echo \"@@linux-update start $INVOCATION_ID\"\n"
        "\"$@\"\n"
        "echo \"@@linux-update exit $?\"\n");
}

// The systemd-run arguments both units share
QStringList unitArguments(const QString &unit, bool user)
{
    QStringList arguments;
    if (user)
        arguments << "--user";
    arguments << "--unit=" + unit;
    // Forget the unit once it ends, so the next run can reuse the name
    arguments << "--collect";
    arguments << "--quiet";
    // systemd creates /run/<unit> (or the user's runtime folder) for the log
    arguments << "-p" << "RuntimeDirectory=" + unit;
    arguments << "-p" << "RuntimeDirectoryPreserve=yes";
    // Nothing can ever wait for an answer on the keyboard
    arguments << "-p" << "StandardInput=null";
    // Our progress parser reads pacman's English messages
    arguments << "-E" << "LC_ALL=C";
    arguments << "/bin/sh" << "-c" << unitScript() << "sh";
    return arguments;
}

} // namespace

PacmanBackend::PacmanBackend(QObject *parent)
    : UpdateBackend(parent)
{
    m_followTimer.setInterval(300);
    connect(&m_followTimer, &QTimer::timeout, this, &PacmanBackend::readLog);

    // The page is rebuilt every time it opens, so the last check comes back from the settings
    loadFound();
}

QList<UpdateInfo> PacmanBackend::savedUpdates() const
{
    // Anything updated or removed some other way since the check, in a
    // terminal for example, isn't waiting any more. pacman keeps a folder
    // named after the version that is installed
    QList<UpdateInfo> waiting;
    for (const UpdateInfo &info : m_found) {
        const QString folder = "/var/lib/pacman/local/" + info.name + '-' + info.oldVersion;
        if (QFile::exists(folder))
            waiting << info;
    }
    return waiting;
}

void PacmanBackend::reloadUpdates()
{
    // A check or an install in this process keeps its own list
    if (m_checkProcess || m_installing)
        return;
    loadFound();
}

QDateTime PacmanBackend::lastUpdateInstalled() const
{
    // pacman's log has every upgrade, whichever program asked for it:
    // [2026-12-27T03:07:15+0100] [ALPM] upgraded linux (7.3.10-1 -> 7.3.11-2)
    QFile file(QStringLiteral("/var/log/pacman.log"));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QByteArray log = file.readAll();

    const qsizetype upgraded = log.lastIndexOf("] [ALPM] upgraded ");
    if (upgraded < 0)
        return {};
    const qsizetype lineStart = log.lastIndexOf('\n', upgraded) + 1;
    // Between the line's opening bracket and the closing one just found
    const QByteArray stamp = log.mid(lineStart + 1, upgraded - lineStart - 1);
    return QDateTime::fromString(QString::fromLatin1(stamp), Qt::ISODate).toLocalTime();
}

void PacmanBackend::saveFound() const
{
    QSettings settings;
    settings.remove("LinuxUpdate/found");
    settings.beginWriteArray("LinuxUpdate/found", m_found.size());
    for (int i = 0; i < m_found.size(); ++i) {
        settings.setArrayIndex(i);
        settings.setValue("name", m_found.at(i).name);
        settings.setValue("oldVersion", m_found.at(i).oldVersion);
        settings.setValue("newVersion", m_found.at(i).newVersion);
        settings.setValue("optional", m_found.at(i).optional);
    }
    settings.endArray();
}

void PacmanBackend::loadFound()
{
    m_found.clear();
    QSettings settings;
    const int count = settings.beginReadArray("LinuxUpdate/found");
    for (int i = 0; i < count; ++i) {
        settings.setArrayIndex(i);
        UpdateInfo info;
        info.name = settings.value("name").toString();
        info.oldVersion = settings.value("oldVersion").toString();
        info.newVersion = settings.value("newVersion").toString();
        info.optional = settings.value("optional").toBool();

        // The settings file can be edited by hand, and these names reach pacman
        if (!isValidPackageName(info.name))
            continue;
        m_found.append(info);
    }
    settings.endArray();
}

QString PacmanBackend::repoLogPath()
{
    return QStringLiteral("/run/") + RepoUnit + QStringLiteral("/log");
}

QString PacmanBackend::aurLogPath()
{
    const QString runtime =
        QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    return runtime + "/" + AurUnit + "/log";
}

// Checking
//
// These fill m_found and end by emitting checkFinished(m_found) or
// checkFailed(details)

void PacmanBackend::checkForUpdates()
{
    // A check is already running, and the page gets that one's answer
    if (m_checkProcess)
        return;

    m_found.clear();
    runCheckupdates();
}

void PacmanBackend::runCheckupdates()
{
    m_checkProcess = new QProcess(this);

    // One stream for normal output and errors, so error text ends up in the message box
    m_checkProcess->setProcessChannelMode(QProcess::MergedChannels);

    // checkupdates never asks anything, and this stops it from waiting for an answer
    m_checkProcess->setStandardInputFile(QProcess::nullDevice());

    // FailedToStart means the program isn't installed
    connect(m_checkProcess, &QProcess::errorOccurred, this,
            [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;

        m_checkProcess->deleteLater();
        m_checkProcess = nullptr;
        emit checkFailed(QStringLiteral("The checkupdates program is missing. "
                                        "Install the pacman-contrib package and try again."));
    });

    // checkupdates is done. 0 means updates found, 2 means none, anything else is an error
    connect(m_checkProcess, &QProcess::finished, this,
            [this](int exitCode, QProcess::ExitStatus status) {
        const QByteArray output = m_checkProcess->readAll();
        m_checkProcess->deleteLater();
        m_checkProcess = nullptr;

        const bool crashed = status != QProcess::NormalExit;
        const bool failed = exitCode != 0 && exitCode != 2;
        if (crashed || failed) {
            emit checkFailed(QString::fromUtf8(output).trimmed());
            return;
        }

        if (exitCode == 0)
            parseUpdateList(output, false);

        // Repository updates are done, now the AUR ones
        runAurCheck();
    });

    m_checkProcess->start(QStringLiteral("checkupdates"), {});
}

void PacmanBackend::parseUpdateList(const QByteArray &output, bool optional)
{
    // "name old-version -> new-version"
    static const QRegularExpression lineRe(QStringLiteral(R"(^(\S+)\s+(\S+)\s+->\s+(\S+))"));

    const QStringList lines = QString::fromUtf8(output).split(u'\n');
    for (const QString &rawLine : lines) {
        const QRegularExpressionMatch match = lineRe.match(rawLine.trimmed());
        if (!match.hasMatch())
            continue;

        UpdateInfo info;
        info.name = match.captured(1);
        info.oldVersion = match.captured(2);
        info.newVersion = match.captured(3);
        info.optional = optional;

        // Package names end up in pacman commands, so anything odd is skipped
        if (!isValidPackageName(info.name))
            continue;
        if (!isValidVersion(info.oldVersion) || !isValidVersion(info.newVersion))
            continue;

        m_found.append(info);
    }
}

void PacmanBackend::addThemeRebuilds()
{
    m_themeRebuilds.clear();
    const QList<LocalPackage> local = readLocalPackages();
    const QHash<QString, qint64> changes = plasmaVersionChanges();

    // Plasma packages this update moves to another version
    QStringList pending;
    for (const UpdateInfo &info : std::as_const(m_found)) {
        if (info.optional || !PlasmaPackages.contains(info.name))
            continue;
        if (upstreamVersion(info.oldVersion) != upstreamVersion(info.newVersion))
            pending << info.name;
    }

    for (const LocalPackage &package : local) {
        if (!package.compiled)
            continue;

        const QStringList relevant =
            package.plasmaDepends.isEmpty() ? PlasmaPackages : package.plasmaDepends;
        bool needsRebuild = false;
        for (const QString &plasma : relevant) {
            // Changing in this update
            if (pending.contains(plasma))
                needsRebuild = true;
            // Already changed since it was built: updated in a terminal, or
            // a rebuild that was left unticked
            if (changes.value(plasma) > package.installDate)
                needsRebuild = true;
        }
        if (!needsRebuild)
            continue;

        // Already updating, which builds it again anyway
        bool listed = false;
        for (const UpdateInfo &info : std::as_const(m_found)) {
            if (info.name == package.name)
                listed = true;
        }
        if (listed)
            continue;

        // yay builds it again from its AUR recipe, at the same version or newer
        UpdateInfo rebuild;
        rebuild.name = package.name;
        rebuild.oldVersion = package.version;
        rebuild.newVersion = package.version;
        rebuild.optional = true;
        m_found.append(rebuild);
        m_themeRebuilds << package.name;
    }
}

void PacmanBackend::checkThemeRebuildsOnAur()
{
    // Reusing m_checkProcess keeps the check busy until this is done too
    m_checkProcess = new QProcess(this);
    m_checkProcess->setStandardInputFile(QProcess::nullDevice());
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    m_checkProcess->setProcessEnvironment(environment);

    connect(m_checkProcess, &QProcess::finished, this, [this]() {
        const QString output = QString::fromUtf8(m_checkProcess->readAllStandardOutput());
        m_checkProcess->deleteLater();
        m_checkProcess = nullptr;

        // yay describes the ones it found, one "Name : ..." line each
        static const QRegularExpression nameRe(QStringLiteral(R"(^Name\s*:\s*(\S+)\s*$)"),
                                               QRegularExpression::MultilineOption);
        QStringList onAur;
        QRegularExpressionMatchIterator it = nameRe.globalMatch(output);
        while (it.hasNext())
            onAur << it.next().captured(1);

        // Installed some other way, or taken off the AUR since
        const QStringList rebuilds = m_themeRebuilds;
        m_found.removeIf([&rebuilds, &onAur](const UpdateInfo &info) {
            return info.optional && rebuilds.contains(info.name) && !onAur.contains(info.name);
        });
        finishCheck();
    });

    m_checkProcess->start(QStringLiteral("yay"),
                          QStringList{QStringLiteral("-Si"), QStringLiteral("--aur")} + m_themeRebuilds);
}

void PacmanBackend::finishCheck()
{
    // Saved here and not by the page, so the daily check in the background counts too
    QSettings().setValue("LinuxUpdate/lastCheck", QDateTime::currentDateTime());
    saveFound();

    // The tray icon shows that they are waiting, and leaves by itself when
    // there is nothing to show
    for (const UpdateInfo &info : std::as_const(m_found)) {
        if (info.optional)
            continue;
        QProcess::startDetached(QStringLiteral("systemctl"),
            {QStringLiteral("--user"), QStringLiteral("start"), QStringLiteral("--no-block"),
             QStringLiteral("linux-explorer-update-tray.service")});
        break;
    }
    emit checkFinished(m_found);
}

void PacmanBackend::runAurCheck()
{
    // No yay means no AUR updates to look for, and "Change settings" can
    // leave them out as well
    const bool noYay = QStandardPaths::findExecutable(QStringLiteral("yay")).isEmpty();
    if (noYay || !UpdateSettings::load().aur) {
        finishCheck();
        return;
    }

    // Reusing m_checkProcess keeps the guard in checkForUpdates() busy until the very end
    m_checkProcess = new QProcess(this);
    m_checkProcess->setStandardInputFile(QProcess::nullDevice());

    // yay -Qua exits with 1 when there's nothing, so the exit code is ignored.
    // Only standard output is read, so warnings can't look like updates
    connect(m_checkProcess, &QProcess::finished, this, [this]() {
        const QByteArray output = m_checkProcess->readAllStandardOutput();
        m_checkProcess->deleteLater();
        m_checkProcess = nullptr;

        parseUpdateList(output, true);
        addThemeRebuilds();
        if (m_themeRebuilds.isEmpty())
            finishCheck();
        else
            checkThemeRebuildsOnAur();
    });

    m_checkProcess->start(QStringLiteral("yay"), {QStringLiteral("-Qua")});
}

// Installing
bool PacmanBackend::isInstalling() const
{
    return m_installing;
}

void PacmanBackend::installUpdates(bool important,
                                   const QStringList &optionalNames)
{
    if (m_installing)
        return;

    m_pendingAur.clear();
    for (const QString &name : optionalNames) {
        if (isValidPackageName(name))
            m_pendingAur << name;
    }

    bool hasImportant = false;
    for (const UpdateInfo &info : m_found) {
        if (!info.optional)
            hasImportant = true;
    }

    // pacman upgrades every repository update, so all of them count
    int repoCount = 0;
    if (important) {
        for (const UpdateInfo &info : m_found) {
            if (!info.optional)
                ++repoCount;
        }
    }
    m_progressTotal = repoCount + m_pendingAur.size();
    m_progressOffset = 0;
    QSettings().setValue("LinuxUpdate/progressTotal", m_progressTotal);

    m_installing = true;
    emit installStarted();

    if (important && hasImportant) {
        startRepoJob();
        return;
    }
    if (!m_pendingAur.isEmpty()) {
        startAurJob();
        return;
    }
    finishInstall(true, false, QString());
}

void PacmanBackend::startRepoJob()
{
    // pacman refuses to start while another program holds this lock, and
    // says so in a way that is easy to miss. Tell the user ourselves
    if (QFile::exists("/var/lib/pacman/db.lck")) {
        finishInstall(false, false,
            "Another program is installing or removing software right now. "
            "Wait for it to finish, then try again.");
        return;
    }

    // Left over from an install that never finished. This one's are saved once
    // it has really started, in launchUnit()
    QSettings().remove("LinuxUpdate/pendingAur");

    Job job;
    job.unit = RepoUnit;
    job.user = false;
    job.logPath = repoLogPath();
    for (const UpdateInfo &info : m_found) {
        if (!info.optional)
            job.names << info.name;
    }

    // The installed package brings a helper that starts this same unit, with
    // its own polkit action. Its password is remembered for a few minutes,
    // and "Allow all users to install updates" can skip it altogether
    const QString helper = UpdateSettings::installHelper();
    if (QFile::exists(helper)) {
        launchUnit(job, "pkexec", {helper});
        return;
    }

    // A development build has no helper, so it starts the unit itself.
    // Always a full upgrade: installing only some repository updates would
    // leave a partial upgrade, which Arch does not support
    QStringList arguments = {"systemd-run"};
    arguments << unitArguments(RepoUnit, false);
    // Writing to a file, pacman would save its lines up and send them in
    // 4 KB lumps. stdbuf makes it send each line straight away
    arguments << "stdbuf" << "-oL";
    arguments << "pacman" << "--color" << "never" << "--noconfirm" << "-Syu";
    launchUnit(job, "pkexec", arguments);
}

void PacmanBackend::startAurJob()
{
    QSettings settings;
    settings.remove("LinuxUpdate/pendingAur");

    if (m_pendingAur.isEmpty()) {
        finishInstall(true, false, QString());
        return;
    }

    // Remove old build folders so git sources are cloned fresh
    const QString yayCache = QDir::homePath() + "/.cache/yay/";
    for (const QString &name : m_pendingAur)
        QDir(yayCache + name).removeRecursively();

    Job job;
    job.unit = AurUnit;
    job.user = true;
    job.logPath = aurLogPath();
    job.names = m_pendingAur;
    m_progressOffset = qMax(0, m_progressTotal - job.names.size());

    // A page opened while this runs needs the names for its progress
    settings.setValue("LinuxUpdate/aurJob", job.names);

    // yay must not run as root, so this one runs as the user, and yay asks
    // for the password through pkexec only when it installs what it built
    QStringList arguments = unitArguments(AurUnit, true);
    // The installed package gives yay its own sudo, whose password covers
    // all of yay's pacman calls. A development build uses plain pkexec
    QString sudo = QStringLiteral("pkexec");
    const QString aurSudo = QStringLiteral("/usr/lib/linux-explorer/aur-sudo");
    if (QFile::exists(aurSudo))
        sudo = aurSudo;

    // --batchinstall installs everything yay built with one pacman call
    arguments << "yay" << "-S" << "--noconfirm" << "--sudo" << sudo
              << "--cleanafter" << "--batchinstall";
    arguments << m_pendingAur;
    m_pendingAur.clear();
    launchUnit(job, "systemd-run", arguments);
}

void PacmanBackend::launchUnit(const Job &job, const QString &program,
                               const QStringList &arguments)
{
    m_job = job;
    m_inInstallPhase = false;
    m_inRetrieve = false;
    m_seenDownloaded.clear();
    m_seenInstalled.clear();
    m_tail.clear();
    emitProgress(Phase::Downloading, 0, QString());

    auto *launcher = new QProcess(this);
    launcher->setProcessChannelMode(QProcess::MergedChannels);
    launcher->setStandardInputFile(QProcess::nullDevice());

    connect(launcher, &QProcess::errorOccurred, this,
            [this, launcher, program](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        launcher->deleteLater();
        finishInstall(false, false,
            QString("The %1 program is missing, so updates can't be "
                    "installed.").arg(program));
    });

    connect(launcher, &QProcess::finished, this,
            [this, launcher](int exitCode, QProcess::ExitStatus) {
        const QString output = QString::fromUtf8(launcher->readAll()).trimmed();
        launcher->deleteLater();

        // pkexec: 126 means the password dialog was closed, 127 that the
        // user may not do this at all
        if (exitCode == 126) {
            finishInstall(false, true, QString());
            return;
        }
        if (exitCode == 127) {
            finishInstall(false, false,
                "You don't have permission to install updates.");
            return;
        }
        if (exitCode != 0) {
            finishInstall(false, false, output);
            return;
        }
        // The page may be gone by the time pacman finishes, so the AUR
        // packages that come next are kept where the next page can find them.
        // Not before the password was given, or closing its dialog would leave
        // them to be installed after some later upgrade
        if (!m_job.user) {
            QSettings settings;
            settings.setValue("LinuxUpdate/pendingAur", m_pendingAur);
            settings.sync();
        }
        followJob();
    });

    launcher->start(program, arguments);
}

// Ask systemd for the run's ID, then start reading its log
void PacmanBackend::followJob()
{
    QStringList arguments;
    if (m_job.user)
        arguments << "--user";
    arguments << "show" << "-p" << "InvocationID" << "--value" << m_job.unit;

    auto *query = new QProcess(this);
    connect(query, &QProcess::finished, this,
            [this, query](int, QProcess::ExitStatus) {
        // Empty when the unit has already ended. Then any start line is
        // ours, as nothing newer can have overwritten the log
        m_job.invocationId =
            QString::fromUtf8(query->readAllStandardOutput()).trimmed();
        query->deleteLater();
        m_ticksSinceUnitCheck = 0;
        m_unitGoneChecks = 0;
        m_followTimer.start();
        readLog();
    });
    query->start("systemctl", arguments);
}

void PacmanBackend::readLog()
{
    QFile file(m_job.logPath);
    if (!file.open(QIODevice::ReadOnly)) {
        checkUnitStillRunning();
        return;
    }

    // A new run truncates the file; start again from its beginning
    if (file.size() < m_job.readOffset) {
        m_job.readOffset = 0;
        m_job.partialLine.clear();
    }
    file.seek(m_job.readOffset);
    const QByteArray chunk = file.readAll();
    m_job.readOffset += chunk.size();
    file.close();

    // Only whole lines are handled; the rest waits for the next read
    QString text = m_job.partialLine + QString::fromUtf8(chunk);
    const int lastNewline = text.lastIndexOf('\n');
    m_job.partialLine = text.mid(lastNewline + 1);
    text.truncate(lastNewline + 1);

    const QStringList lines = text.split('\n', Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        handleLogLine(line);
        // finishJob may have moved on to the next unit or stopped following
        if (!m_followTimer.isActive())
            return;
    }

    checkUnitStillRunning();
}

void PacmanBackend::handleLogLine(const QString &line)
{
    if (line.startsWith(StartMarker)) {
        const QString id = line.mid(StartMarker.size()).trimmed();
        if (m_job.invocationId.isEmpty() || id == m_job.invocationId)
            m_job.sawStart = true;
        return;
    }
    // Lines from an older run still in the file
    if (!m_job.sawStart)
        return;

    if (line.startsWith(ExitMarker)) {
        finishJob(line.mid(ExitMarker.size()).trimmed().toInt());
        return;
    }

    m_tail << line;
    if (m_tail.size() > TailLines)
        m_tail.removeFirst();

    // pacman lists every package once before it asks to proceed, so only
    // file names after this line mean a download has started
    if (line.startsWith(":: Retrieving packages")) {
        m_inRetrieve = true;
        return;
    }

    if (line.startsWith(":: Processing package changes")) {
        m_inInstallPhase = true;
        emitProgress(Phase::Installing, 0, QString());
        return;
    }

    if (m_inInstallPhase) {
        // Without a terminal pacman prints "upgrading foo..." per package
        static const QRegularExpression stepRe(
            R"(^(?:installing|upgrading|reinstalling|removing|downgrading)\s+(\S+?)\.\.\.)");
        const QRegularExpressionMatch match = stepRe.match(line.trimmed());
        if (!match.hasMatch())
            return;
        const QString name = match.captured(1);
        if (m_job.names.contains(name))
            m_seenInstalled.insert(name);
        emitProgress(Phase::Installing, m_seenInstalled.size(), name);
        return;
    }

    // yay doesn't download like pacman: it builds each AUR package first.
    // A finished build counts as that package's download
    if (m_job.user && line.startsWith(FinishedMaking)) {
        const QString name = line.mid(FinishedMaking.size()).section(' ', 0, 0);
        if (m_job.names.contains(name) && !m_seenDownloaded.contains(name)) {
            m_seenDownloaded.insert(name);
            emitProgress(Phase::Downloading, m_seenDownloaded.size(), name);
        }
        return;
    }

    if (!m_inRetrieve)
        return;

    // While downloading, count a package once its "name-<version>" file
    // shows up. The digit check keeps "gcc" from matching "gcc-libs"
    for (const QString &name : m_job.names) {
        if (m_seenDownloaded.contains(name))
            continue;
        const QString needle = name + '-';
        int index = line.indexOf(needle);
        while (index >= 0) {
            const int after = index + needle.size();
            const bool versionFollows =
                after < line.size() && line.at(after).isDigit();
            if (versionFollows)
                break;
            index = line.indexOf(needle, index + 1);
        }
        if (index < 0)
            continue;
        m_seenDownloaded.insert(name);
        emitProgress(Phase::Downloading, m_seenDownloaded.size(), name);
    }
}

// If the unit is gone but never wrote its exit line, it was killed (by a
// reboot, a crash, or systemctl stop). Checked every few seconds only
//
// One "no" is not enough. Updating a package with systemd files of its own,
// Explorer included, restarts systemd in the middle of the update, and for a
// moment it can't tell what is running
void PacmanBackend::checkUnitStillRunning()
{
    ++m_ticksSinceUnitCheck;
    if (m_ticksSinceUnitCheck < 10 || m_unitCheckRunning)
        return;
    m_ticksSinceUnitCheck = 0;
    m_unitCheckRunning = true;

    QStringList arguments;
    if (m_job.user)
        arguments << "--user";
    arguments << "is-active" << "--quiet" << m_job.unit;

    auto *query = new QProcess(this);
    connect(query, &QProcess::finished, this,
            [this, query](int exitCode, QProcess::ExitStatus) {
        query->deleteLater();
        m_unitCheckRunning = false;
        if (!m_followTimer.isActive())
            return;
        if (exitCode == 0) {
            m_unitGoneChecks = 0;
            return;
        }
        ++m_unitGoneChecks;
        if (m_unitGoneChecks < UnitGoneLimit)
            return;
        // One last read, in case the exit line arrived meanwhile
        readLog();
        if (m_followTimer.isActive())
            finishJob(-1);
    });
    query->start("systemctl", arguments);
}

void PacmanBackend::finishJob(int exitCode)
{
    m_followTimer.stop();

    if (exitCode != 0) {
        // pacman and yay start the lines that matter with "error:", so show
        // just those. Otherwise the last few lines say what went wrong
        QStringList errorLines;
        for (const QString &line : m_tail) {
            const QString trimmed = line.trimmed();
            // yay retries and says the same thing several times
            if (errorLines.contains(trimmed))
                continue;
            if (trimmed.startsWith("error:") || trimmed.startsWith("==> ERROR")
                || trimmed.startsWith("aur-pacman:"))
                errorLines << trimmed;
        }
        if (errorLines.isEmpty())
            errorLines = m_tail.mid(qMax(0, m_tail.size() - 6));
        QString details = errorLines.join('\n');
        if (exitCode < 0)
            details = "The update was interrupted before it finished.\n\n"
                      + details;
        QSettings settings;
        settings.remove("LinuxUpdate/pendingAur");
        finishInstall(false, false, details);
        return;
    }

    // Installed updates leave the saved list. A repository upgrade is always
    // all of them, the AUR job only the packages it was given
    if (m_job.unit == RepoUnit) {
        m_found.removeIf([](const UpdateInfo &info) { return !info.optional; });
    } else {
        const QStringList installed = m_job.names;
        m_found.removeIf([&installed](const UpdateInfo &info) {
            return installed.contains(info.name);
        });
    }
    saveFound();

    if (m_job.unit == RepoUnit) {
        claimAurStep();
        return;
    }
    finishInstall(true, false, QString());
}

void PacmanBackend::emitProgress(Phase phase, int done, const QString &packageName)
{
    // Settings from before this count existed have no total, so the step's own count is used
    const int total = qMax(m_progressTotal, m_progressOffset + int(m_job.names.size()));
    emit installProgress(phase, m_progressOffset + done, total, packageName);
}

void PacmanBackend::finishInstall(bool ok, bool cancelled,
                                  const QString &details)
{
    m_followTimer.stop();
    m_installing = false;
    emit installFinished(ok, cancelled, details);
}

// A new page asks whether an install is still running
void PacmanBackend::resumeInstall()
{
    if (m_installing)
        return;

    auto *query = new QProcess(this);
    connect(query, &QProcess::finished, this,
            [this, query](int, QProcess::ExitStatus) {
        // One line per unit, in the order asked: "active" or not
        const QStringList states =
            QString::fromUtf8(query->readAllStandardOutput()).split('\n');
        query->deleteLater();

        const bool repoRunning = states.value(0).trimmed() == "active";
        if (repoRunning) {
            QSettings settings;
            m_pendingAur =
                settings.value("LinuxUpdate/pendingAur").toStringList();
            m_job = Job();
            m_job.unit = RepoUnit;
            m_job.logPath = repoLogPath();
            for (const UpdateInfo &info : m_found) {
                if (!info.optional)
                    m_job.names << info.name;
            }
            m_progressTotal = settings.value("LinuxUpdate/progressTotal").toInt();
            m_progressOffset = 0;
        } else {
            resumeAurIfRunning();
            return;
        }
        m_installing = true;
        emit installStarted();
        followJob();
    });
    query->start("systemctl", {"is-active", RepoUnit});
}

void PacmanBackend::claimAurStep()
{
    // Explorer and the tray icon can both be following the same upgrade, and
    // only one of them may start the AUR step. The one that gets the lock
    // starts it, and holds the lock until the step's unit is surely there
    const QString runtimeDir =
        QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    auto lock = std::make_shared<QLockFile>(runtimeDir + "/explorer-linux-update-aur.lock");
    const int followDelayMs = 3000;

    if (!lock->tryLock(0)) {
        // The other one is starting it right now
        QTimer::singleShot(followDelayMs, this, [this]() { resumeAurIfRunning(true); });
        return;
    }

    // Read again, as the other process may have started the step already
    QSettings settings;
    settings.sync();
    m_pendingAur = settings.value("LinuxUpdate/pendingAur").toStringList();
    if (m_pendingAur.isEmpty()) {
        lock->unlock();
        resumeAurIfRunning(true);
        return;
    }

    startAurJob();
    QTimer::singleShot(followDelayMs, this, [lock]() { lock->unlock(); });
}

void PacmanBackend::resumeAurIfRunning(bool finishIfNot)
{
    auto *query = new QProcess(this);
    connect(query, &QProcess::finished, this,
            [this, query, finishIfNot](int exitCode, QProcess::ExitStatus) {
        query->deleteLater();
        if (exitCode != 0) {
            if (finishIfNot)
                finishInstall(true, false, QString());
            return;
        }
        m_job = Job();
        m_job.unit = AurUnit;
        m_job.user = true;
        m_job.logPath = aurLogPath();
        QSettings settings;
        m_job.names = settings.value("LinuxUpdate/aurJob").toStringList();
        m_progressTotal = settings.value("LinuxUpdate/progressTotal").toInt();
        m_progressOffset = qMax(0, m_progressTotal - int(m_job.names.size()));
        m_installing = true;
        emit installStarted();
        followJob();
    });
    query->start("systemctl", {"--user", "is-active", "--quiet", AurUnit});
}

} // namespace ControlPanel
