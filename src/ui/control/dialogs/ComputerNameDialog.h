#pragma once

#include "aero/taskdialog.h"

class QLineEdit;
class QPushButton;

namespace ControlPanel {

// Win7's "Computer Name" window, for the name and the description. Accepted
// once they are changed
class ComputerNameDialog : public Aero::TaskDialog {
public:
    explicit ComputerNameDialog(QWidget *parent = nullptr);

    // Stays open while the password is asked for
    void reject() override;

private:
    void updateOk();
    void apply();
    void setWaiting(bool waiting);

    QString m_oldName;
    QString m_oldDescription;
    QLineEdit *m_name = nullptr;
    QLineEdit *m_description = nullptr;
    QPushButton *m_ok = nullptr;
    QPushButton *m_cancel = nullptr;
    bool m_waiting = false;
};

} // namespace ControlPanel
