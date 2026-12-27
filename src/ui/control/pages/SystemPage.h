#pragma once

#include <QWidget>
#include <QString>
#include <QStringList>
#include "ui/control/PageId.h"

class QScrollArea;
class QGridLayout;
class QLabel;
class QEvent;

namespace ControlPanel {

// The "System" detail page, a Linux-flavoured take on the Windows 7
// "View basic information about your computer" screen. All values are gathered
// live from the running machine (/etc/os-release, /proc, QSysInfo)
class SystemPage : public QWidget {
    Q_OBJECT

public:
    explicit SystemPage(QScrollArea *sidebar, QWidget *parent = nullptr);

    // Left-nav entries shown by MainWindow's subpage sidebar
    static QList<SidebarLink> sidebarLinks();
    static QList<SidebarLink> sidebarSeeAlso();

signals:
    // Emitted when the "Rating" row is clicked. MainWindow routes this to the
    // Performance Information and Tools (Linux Experience Index) page
    void performanceRequested();

    // Emitted after the "Linver configuration" dialog (opened from the
    // distributor logo) or the computer name dialog is accepted. MainWindow
    // re-navigates to this page so the new branding or name shows
    void reloadNeeded();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    // Live system facts, collected once in the constructor
    struct SysInfo {
        // Distro pretty name, e.g. "CachyOS"
        QString edition;
        // Distro NAME (no version), e.g. "CachyOS"
        QString editionShort;
        // Copyright holder / developer org, e.g. "Fedora Project"
        QString vendor;
        // Kernel name + release, e.g. "Linux 7.0.11"
        QString kernel;
        // Theme icon name for the distro logo
        QString logoIcon;
        // CPU model name
        QString processor;
        // Base/max clock, e.g. "3.60 GHz"
        QString clock;
        // Installed RAM, e.g. "16.0 GB"
        QString memory;
        // E.g. "64-bit Operating System"
        QString systemType;
        // Machine host name
        QString hostName;
        // What the user wrote about the computer, or nothing
        QString description;
        // This installation's own number, see productId()
        QString productId;
    };

    static SysInfo gatherInfo();

    // Adds a "Label:   value" row to a section. The row is at
    // least that high
    void addInfoRow(QGridLayout *grid, const QString &label, QWidget *value,
                    int height);

    // The badge and the link beside it, which both open the Experience Index
    QWidget *m_rating = nullptr;
    // Opens the Control Panel's settings, in Control Panel only mode
    QLabel *m_logoLabel = nullptr;
};

} // namespace ControlPanel
