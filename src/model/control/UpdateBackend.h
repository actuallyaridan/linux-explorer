#pragma once

#include <QDateTime>
#include <QString>
#include <QObject>
#include <QList>
#include <QStringList>

namespace ControlPanel {

struct UpdateInfo{
    QString name;
    QString oldVersion;
    QString newVersion;
    // Optional updates (the AUR on Arch) can be picked one by one. Important
    // ones are always installed together, so the system never ends up
    // half-upgraded
    bool optional = false;

};

// What the update page talks to. Each distro gets its own subclass, so the
// page never runs pacman (or dnf, apt...) itself
class UpdateBackend : public QObject{
    Q_OBJECT

public: 

    enum class Phase {
        Downloading,
        Installing,
    };

    using QObject::QObject;

    // Gets the update backend
    static UpdateBackend *create(QObject *parent);

    virtual void checkForUpdates() = 0;
    // Installs every important update, plus the optional ones named here
    virtual void installUpdates (bool important,
                                const QStringList &optionalNames) = 0;

    virtual bool isInstalling() const = 0;
    // The install keeps running when the page closes. A new page calls this
    // to pick up its progress again
    virtual void resumeInstall() = 0;
    // The updates the last check found, minus any installed since
    virtual QList<UpdateInfo> savedUpdates() const = 0;
    // Reads them again, as another Explorer process may have checked since
    virtual void reloadUpdates() = 0;
    // When an update last went in, from the page, by itself at night or in a
    // terminal. Invalid when that isn't known
    virtual QDateTime lastUpdateInstalled() const = 0;

signals:
    void checkFinished(const QList<UpdateInfo> &updates);
    void checkFailed(const QString &details);
        
    void installStarted();
    void installProgress(Phase phase, int done, int total,
                        const QString &packageName);
    // ok is false on failure; cancelled is true when the user closed the
    // password prompt, which is not an error worth a message box
    void installFinished(bool ok, bool cancelled, const QString &details);

};

} //namespace ControlPanel