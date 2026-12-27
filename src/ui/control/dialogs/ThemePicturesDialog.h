#pragma once

#include "aero/taskdialog.h"

class QLabel;
class QProgressBar;
class QPushButton;
class QStackedLayout;

namespace ControlPanel {

class ThemePictures;

// Asks for a Windows 7 disc and copies the themes' pictures from it, see
// ThemePictures. Accepted once they are there
class ThemePicturesDialog : public Aero::TaskDialog {
public:
    explicit ThemePicturesDialog(QWidget *parent = nullptr);

private:
    void browse();
    // Swaps the link for the progress bar, or back
    void setCopying(bool copying);

    ThemePictures *m_pictures = nullptr;
    QStackedLayout *m_place = nullptr;
    QWidget *m_search = nullptr;
    QWidget *m_progress = nullptr;
    QProgressBar *m_bar = nullptr;
    QPushButton *m_browse = nullptr;
};

} // namespace ControlPanel
