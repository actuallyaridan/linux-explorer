#pragma once

#include "aero/taskdialog.h"

class QLabel;
class QProgressBar;

namespace ControlPanel {

// Win7's window while the Experience Index is measured. Laid out as the copy
// dialog is, with the current step on a banner of its own, purple and with a
// beam of light across it
class AssessmentDialog : public Aero::TaskDialog {
public:
    explicit AssessmentDialog(QWidget *parent = nullptr);

    void setStep(const QString &step);
    void setPercent(int percent);

private:
    QLabel *m_step = nullptr;
    QProgressBar *m_bar = nullptr;
};

} // namespace ControlPanel
