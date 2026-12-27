#pragma once

#include "model/control/DesktopTheme.h"
#include "ui/control/PageId.h"

#include <QList>
#include <QWidget>

class QHBoxLayout;
class QLabel;
class QScrollArea;

namespace ControlPanel {

class ThemeList;

// The "Personalization" detail page (Appearance and Personalization), after
// Win7's. A theme there is the background, the window colour and the sounds
// together, and so it is here, see DesktopTheme. The row at the bottom shows
// each of them and opens the place to change just that one
class PersonalizationPage : public QWidget {
    Q_OBJECT

public:
    explicit PersonalizationPage(QScrollArea *sidebar, QWidget *parent = nullptr);
    ~PersonalizationPage() override;

    static QList<SidebarLink> sidebarLinks();
    static QList<SidebarLink> sidebarSeeAlso();

signals:
    // Opens the Sound window on its Sounds tab, and returns when it closes
    void soundsRequested();

protected:
    // Coming back from a settings window, whose changes show at once
    bool event(QEvent *event) override;

private:
    // One of the four at the bottom
    struct Setting {
        QLabel *icon = nullptr;
        QLabel *value = nullptr;
    };
    Setting addSetting(QHBoxLayout *row, const QString &name,
                       const std::function<void()> &open);

    // Reads the settings and rebuilds the list if they changed
    void refresh();
    void fillList();
    void showSettings();

    // Shows the busy cursor meanwhile
    void setApplying(bool applying);
    void chooseTheme(const DesktopTheme &theme);
    // From the user's own Windows 7 disc
    void getPictures();
    void saveTheme();
    void deleteTheme(const DesktopTheme &theme);

    ThemeList *m_list = nullptr;
    DesktopTheme m_current;
    bool m_loaded = false;
    bool m_applying = false;

    Setting m_background;
    Setting m_color;
    Setting m_sounds;
    Setting m_screenSaver;
};

} // namespace ControlPanel
