#pragma once

#include <QWidget>
#include <QVector>
#include <QString>

#include "ui/control/DeviceItem.h"
#include "model/control/DeviceData.h"      // DeviceCategory
#include "model/control/PrinterScanner.h"  // Printer

class QListWidget;
class QListWidgetItem;
class QLabel;
class QVBoxLayout;

class SummaryPane;

namespace ControlPanel {

namespace Win7 {
class ClickableWidget;
}

// The Windows-7 "Devices and Printers" shell folder, recreated as a Control
// Panel page. Unlike the other detail pages it has no left navigation pane,
// it mirrors Explorer's special-folder chrome: a command bar (Add a device /
// Add a printer), a grouped icon view (Devices, Printers and Faxes), and a
// details pane pinned to the bottom
//
// All data is real: hardware comes from sysfs and print queues from CUPS. The
// scan runs on a worker thread so navigating to the page never blocks the UI.
// Drivers and everything else about a device belong to Linux Device Manager,
// which has to be installed for this page to open
class DevicesAndPrintersPage : public QWidget {
    Q_OBJECT
public:
    explicit DevicesAndPrintersPage(QWidget *parent = nullptr);

private:
    struct ScanResult {
        QString                 hostName;
        QVector<DeviceCategory> categories;
        QVector<Printer>        printers;
    };
    static ScanResult runScan();

    // A heading that folds the tiles below it
    struct Group {
        Win7::ClickableWidget *heading = nullptr;
        QLabel                *title   = nullptr;
        QListWidget           *list    = nullptr;
    };
    static Group addGroup(QVBoxLayout *layout);
    static void fillGroup(const Group &group, const QString &title,
                          const QVector<ShellDevice> &items, bool printers);

    void populate(const ScanResult &result);
    void updateDetails(const ShellDevice *dev);

    // The device a tile stands for, or null for a tile out of step with the
    // lists after a rescan
    const ShellDevice *shellDeviceFor(QListWidgetItem *item) const;
    void onSelection(QListWidget *active, QListWidget *other);
    void launchAddPrinter();
    void launchAddDevice();

    Group   m_deviceGroup;
    Group   m_printerGroup;
    // Stands in for the groups until the scan is done
    QLabel *m_statusLabel = nullptr;

    // Bottom details pane
    SummaryPane *m_details = nullptr;

    QVector<ShellDevice> m_devices;
    QVector<ShellDevice> m_printers;
};

} // namespace ControlPanel
