#pragma once

#include <QDialog>
#include <QString>
#include <QStringList>
#include <QList>
#include <QHash>

#include "ui/control/LevelMeter.h"

class QButtonGroup;
class QTabWidget;
class QVBoxLayout;
class QScrollArea;
class QPushButton;
class QToolButton;
class QProcess;

namespace ControlPanel {

class SoundsTab;

// A clone of the Windows 7 "Sound" dialog (Playback / Recording / Sounds /
// Communications tabs), backed directly by the system, no KDE modules
//
//   * Playback and Recording list the real PulseAudio/PipeWire sinks and
//     sources (`pactl list …`), mark the default, and "Set Default" writes
//     `pactl set-default-sink/-source`, what the volume applets do, no
//     privileges needed.
//   * Sounds is KDE's sound theme and event sounds, see SoundsTab.
//   * Communications (call-ducking) has no direct Linux equivalent, so that
//     tab mirrors the UI and persists its choice locally
class SoundDialog : public QDialog {
    Q_OBJECT

public:
    explicit SoundDialog(QWidget *parent = nullptr);
    ~SoundDialog() override;

    enum Tab { TabPlayback = 0, TabRecording = 1,
               TabSounds = 2, TabCommunications = 3 };
    void showTab(Tab tab);

protected:
    // Row clicks select a device in the Playback/Recording lists
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    struct Device {
        // Pactl node name (the id used to set the default)
        QString name;
        // What it is, e.g. "Speakers", or a monitor's name
        QString title;
        // Which one it is, e.g. "High Definition Audio Device"
        QString description;
        bool    pluggedIn = true;
        int     volumePercent = 0;
        bool    muted = false;
    };

    // Everything backing one device list (Playback = sinks, Recording = sources)
    struct DeviceList {
        bool                  sinks = true;
        // Holds the row widgets
        QVBoxLayout          *box = nullptr;
        QList<Device>         devices;
        QString               defaultName;
        int                   selected = -1;
        QList<QWidget *>      rows;
        QHash<QObject *, int> rowToIndex;
        QToolButton          *setDefaultBtn = nullptr;
        QPushButton          *configureBtn = nullptr;
        QPushButton          *propertiesBtn = nullptr;
        // One for each device
        QList<LevelMeter *>   meters;
        // The live parec captures behind them
        QList<QProcess *>     captures;
    };

    QList<Device> gatherDevices(bool sinks) const;
    QString       defaultDevice(bool sinks) const;

    QWidget *buildDeviceTab(DeviceList &dl, bool sinks, const QString &prompt);
    QWidget *buildCommunicationsTab();

    void rebuildRows(DeviceList &dl);
    void selectRow(DeviceList &dl, int index);
    void applyDefault(DeviceList &dl);

    // Live level metering via parec on the devices' monitors or the source
    void startMonitor(DeviceList &dl);
    void startCapture(DeviceList &dl, int index);
    void stopMonitor(DeviceList &dl);
    // Start/stop to match the visible tab
    void updateMonitors();

    QTabWidget *m_tabs = nullptr;
    QPushButton *m_apply = nullptr;
    SoundsTab  *m_sounds = nullptr;
    QButtonGroup *m_communications = nullptr;

    // Writes the Sounds and Communications tabs' choices
    void applyChanges();

    DeviceList  m_playback;
    DeviceList  m_recording;
};

} // namespace ControlPanel
