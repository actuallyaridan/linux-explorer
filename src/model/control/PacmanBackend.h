#pragma once

#include "model/control/UpdateBackend.h"

#include <QProcess>
#include <QSet>
#include <QTimer>

namespace ControlPanel {

// Arch Linux: checkupdates and pacman for the repositories, yay for the AUR.
// Installs run as systemd units, not as children of this object, so closing
// the page or the window never kills pacman halfway
class PacmanBackend : public UpdateBackend {
    Q_OBJECT

public:
    explicit PacmanBackend(QObject *parent = nullptr);

    void checkForUpdates() override;
    void installUpdates(bool important,
                        const QStringList &optionalNames) override;
    bool isInstalling() const override;
    void resumeInstall() override;
    QList<UpdateInfo> savedUpdates() const override;
    void reloadUpdates() override;
    QDateTime lastUpdateInstalled() const override;

private:
    // One systemd unit we started (or found running) and whose log we follow
    struct Job {
        QString unit;
        // true: the user's own systemd (yay). false: the system's (pacman)
        bool user = false;
        QString logPath;
        // systemd's ID for this run, so an old log is never mistaken for it
        QString invocationId;
        qint64 readOffset = 0;
        QString partialLine;
        bool sawStart = false;
        // The packages we count progress against
        QStringList names;
    };

    void runCheckupdates();
    void runAurCheck();
    // The last check's updates, kept in the settings so they outlive the page
    void saveFound() const;
    // AeroThemePlasma's compiled packages, listed as updates when Plasma is
    // being updated or was updated after they were built
    void addThemeRebuilds();
    // Drops the rebuilds the AUR has no recipe for, as yay can't build them
    void checkThemeRebuildsOnAur();
    void finishCheck();
    void loadFound();
    void parseUpdateList(const QByteArray &output, bool optional);

    void startRepoJob();
    void startAurJob();
    void launchUnit(const Job &job, const QString &program,
                    const QStringList &arguments);
    void followJob();
    void readLog();
    void handleLogLine(const QString &line);
    void checkUnitStillRunning();
    // finishInstall when no AUR job is running, instead of doing nothing
    void resumeAurIfRunning(bool finishIfNot = false);
    // After the repository step: start the AUR step, or follow the one
    // another Explorer process started
    void claimAurStep();
    void finishJob(int exitCode);
    void finishInstall(bool ok, bool cancelled, const QString &details);
    // Progress counts across both steps, so the AUR step goes on from where pacman stopped
    void emitProgress(Phase phase, int done, const QString &packageName);

    static QString repoLogPath();
    static QString aurLogPath();

    QProcess *m_checkProcess = nullptr;
    QList<UpdateInfo> m_found;
    // The theme packages addThemeRebuilds() added to m_found
    QStringList m_themeRebuilds;

    // Install state
    bool m_installing = false;
    Job m_job;
    QStringList m_pendingAur;
    QTimer m_followTimer;
    int m_ticksSinceUnitCheck = 0;
    // How many checks in a row found the unit gone
    int m_unitGoneChecks = 0;
    // Updates in this whole install, and how many came before the current step
    int m_progressTotal = 0;
    int m_progressOffset = 0;
    bool m_unitCheckRunning = false;
    bool m_inRetrieve = false;
    bool m_inInstallPhase = false;
    QSet<QString> m_seenDownloaded;
    QSet<QString> m_seenInstalled;
    // The last lines of output, shown when something fails
    QStringList m_tail;
};

} // namespace ControlPanel
