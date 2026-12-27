#pragma once

#include "model/control/SoundScheme.h"

#include <QWidget>

class QAudioOutput;
class QCheckBox;
class QComboBox;
class QMediaPlayer;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace ControlPanel {

// The Sound window's "Sounds" tab: which sound scheme is used and what each
// event plays. Nothing is written before apply()
class SoundsTab : public QWidget {
    Q_OBJECT

public:
    explicit SoundsTab(QWidget *parent = nullptr);

    void apply();

signals:
    void changed();

private:
    // Fills the scheme list and selects the one in use
    void fillSchemes();
    void chooseScheme(int index);
    void saveScheme();
    void deleteScheme();

    // The tree's icons, the sound list and the buttons, after any change
    void refresh();
    void refreshSoundList();
    void chooseSound(int index);
    void browse();
    void test();

    // The selected event's place in SoundScheme::events(), or -1
    int selectedEvent() const;

    SoundScheme m_scheme;
    // The saved scheme in use, empty while it is a theme
    QString m_savedName;

    QComboBox *m_schemes = nullptr;
    QPushButton *m_saveAs = nullptr;
    QPushButton *m_delete = nullptr;
    QTreeWidget *m_tree = nullptr;
    QList<QTreeWidgetItem *> m_items;
    QCheckBox *m_logonSound = nullptr;
    QComboBox *m_sounds = nullptr;
    QPushButton *m_test = nullptr;
    QPushButton *m_browse = nullptr;
    QMediaPlayer *m_player = nullptr;
};

} // namespace ControlPanel
