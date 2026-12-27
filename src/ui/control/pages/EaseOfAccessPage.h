#pragma once

#include "ui/control/PageId.h"

#include <QList>
#include <QStringList>
#include <QWidget>

class QCheckBox;
class QProcess;
class QScrollArea;
class QTimer;
class QVBoxLayout;

namespace ControlPanel {

// Win7's Ease of Access Center. The four tools at the top are the desktop's own:
// KWin's zoom, the Orca screen reader, KWin's on-screen keyboard, and KDE's
// colours. The settings below them open the KDE module for the same thing
class EaseOfAccessPage : public QWidget {
    Q_OBJECT

public:
    explicit EaseOfAccessPage(QScrollArea *sidebar, QWidget *parent = nullptr);
    ~EaseOfAccessPage() override;

    static QList<SidebarLink> sidebarLinks();
    static QList<SidebarLink> sidebarSeeAlso();

protected:
    void showEvent(QShowEvent *event) override;

private:
    QWidget *buildQuickAccess();
    QWidget *buildHint();
    void addSetting(QVBoxLayout *into, const QPixmap &icon, const QString &text,
                    const QString &description);

    // Moves the highlight to the next tool, once what is being read is finished
    void step();
    // Says the text, unless something is still being said
    void speak(const QString &text);
    void stopSpeaking();
    void setReadAloud(bool on);

    QCheckBox *m_readAloud = nullptr;
    QCheckBox *m_scan = nullptr;
    QList<QWidget *> m_tools;
    // The highlighted tool, or -1 before the first
    int m_current = -1;

    // What is still to be read. The section is read once per visit
    QStringList m_toRead;
    bool m_toolsRead = false;
    QTimer *m_timer = nullptr;
    QProcess *m_speech = nullptr;
};

} // namespace ControlPanel
