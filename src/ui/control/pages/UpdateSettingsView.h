#pragma once

#include "model/control/UpdateSettings.h"

#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;

namespace ControlPanel {

// Win7's "Change settings" for Linux Update, shown in place of the update
// status the way "Select updates to install" is
class UpdateSettingsView : public QWidget {
    Q_OBJECT

public:
    explicit UpdateSettingsView(QWidget *parent = nullptr);

signals:
    // OK went through, or Cancel was clicked
    void closed();

private:
    // The settings as the controls show them right now
    UpdateSettings fromControls() const;
    void updateModeLook();
    void apply();
    void setBusy(bool busy);

    // What was in effect when the view opened, so OK knows what changed
    UpdateSettings m_loaded;

    QLabel *m_shield = nullptr;
    QComboBox *m_mode = nullptr;
    QLabel *m_scheduleLabel = nullptr;
    QComboBox *m_day = nullptr;
    QLabel *m_atLabel = nullptr;
    QComboBox *m_hour = nullptr;
    QCheckBox *m_flatpak = nullptr;
    QCheckBox *m_allUsers = nullptr;
    QCheckBox *m_aur = nullptr;
    QCheckBox *m_notify = nullptr;
    QCheckBox *m_cachy = nullptr;
    QPushButton *m_ok = nullptr;
    QPushButton *m_cancel = nullptr;
};

} // namespace ControlPanel
