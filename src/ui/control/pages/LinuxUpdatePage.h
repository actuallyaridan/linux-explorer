#pragma once

#include <QWidget>
#include <QStringList>
#include "ui/control/PageId.h"
#include <QSet>
#include <QHash>
#include <QDateTime>
#include "aero/palette.h"
#include "model/control/UpdateBackend.h"

class QScrollArea;
class QLabel;
class QProgressBar;
class QPushButton;
class QFrame;
class QWidget;
class QVBoxLayout;
class QStackedWidget;
class QTreeWidget;

namespace ControlPanel {

class LinuxUpdatePage : public QWidget {
    Q_OBJECT

public:
    explicit LinuxUpdatePage(QScrollArea *sidebar, QWidget *parent = nullptr);

    static QList<SidebarLink> sidebarLinks();
    static QList<SidebarLink> sidebarSeeAlso();

public slots:
    void checkForUpdates();

    // Switch between the update-status view and the in-window
    // "Select updates to install" view (driven by MainWindow navigation)
    void showStatusView();
    void showSelectView();
    void showSettingsView();

signals:
    void navigateHomeRequested();
    // Emitted when the user clicks an "updates available" hyperlink; MainWindow
    // navigates to the in-window select-updates page in response
    void selectUpdatesRequested();
    // Emitted by the select-updates page's OK/Cancel; MainWindow navigates back
    void selectViewClosed();
    // Emitted by the Change settings view's OK/Cancel; MainWindow navigates back
    void settingsViewClosed();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void onCheckFinished(const QList<UpdateInfo> &updates);
    void onCheckFailed(const QString &details);
    void openUpdateList();
    void installUpdates();
    void onInstallStarted();
    void onInstallProgress(UpdateBackend::Phase phase, int done, int total,
                           const QString &packageName);
    void onInstallFinished(bool ok, bool cancelled, const QString &details);

private:
    struct PkgInfo { QString name, oldVer, newVer; bool aur = false; };

    void setIdleState();
    void setCheckingState();
    void setNoUpdatesState();
    void setCheckFailedState();
    void setRestartRequiredState();
    // Replaces m_pkgs with the backend's list
    void takeUpdates(const QList<UpdateInfo> &updates);
    // Selects every update, unless the user's selection should stay
    void setUpdatesAvailableState(bool keepSelection = false);
    void setDownloadingState();
    void setDoneState(bool ok);
    // Hide every optional status-box widget
    void resetStatusWidgets();
    void applyStatusBorder(const QString &leftColor,
                           const QString &bg = Aero::Palette::Surface);
    void updateInfoRows();
    // Restore last-check / last-install stamps from QSettings
    void loadState();
    // Persist last-check / last-install stamps to QSettings
    void saveState();
    static QString formatStamp(const QDateTime &dt);
    void fetchPackageSizes();
    void setLinkLabel(QLabel *label, const QString &text, bool underline);

    // Select-updates page
    // Rebuilds the page from the current m_pkgs
    QWidget *buildSelectView();
    // Fills the table for the active filter
    void     populateSelectTable();
    // Refreshes the footer "Total selected" text
    void     updateSelectCount();
    void     setSelectFilter(int filter);
    // Pushes the checked set back to the status view
    void     applySelection();
    void     showSelection();

    // Status box
    QFrame       *m_statusBox      = nullptr;
    QLabel       *m_iconLabel      = nullptr;
    QLabel       *m_titleLabel     = nullptr;
    // Hyperlink in updates-available state
    QLabel       *m_subLabel       = nullptr;
    // Second hyperlink line (optional updates)
    QLabel       *m_subLabel2      = nullptr;
    QProgressBar *m_progressBar    = nullptr;
    QLabel       *m_progressText   = nullptr;

    // Right column (only visible when updates available)
    QWidget      *m_rightWidget    = nullptr;
    QLabel       *m_selectedLabel  = nullptr;
    QPushButton  *m_installBtn     = nullptr;
    // Takes the install button's place while a restart is pending
    QPushButton  *m_restartBtn     = nullptr;

    // Subtitle row widget (hidden entirely in states with no subtitle)
    QWidget      *m_subRowWidget   = nullptr;

    // Subtitle row separator (visible only in updates-available state)
    QFrame       *m_subSep         = nullptr;

    // Info rows
    QLabel       *m_lastCheckVal   = nullptr;
    QLabel       *m_lastInstallVal = nullptr;

    // Top-level stack: index 0 = status view, index 1 = select-updates view
    QStackedWidget *m_stack        = nullptr;
    QWidget        *m_selectView   = nullptr;
    QWidget        *m_settingsView = nullptr;

    // Select-updates page widgets (valid only while that view exists)
    QTreeWidget  *m_selTree        = nullptr;
    QLabel       *m_selGroupLabel  = nullptr;
    QLabel       *m_selCountLabel  = nullptr;
    QLabel       *m_selDetailTitle = nullptr;
    QLabel       *m_selDetailBody  = nullptr;
    QLabel       *m_selDetailNote  = nullptr;
    // "Important (N)" sidebar entry
    QPushButton  *m_selImpItem     = nullptr;
    // "Optional (N)" sidebar entry
    QPushButton  *m_selOptItem     = nullptr;

    // Sorted important-first for the select view
    QList<PkgInfo>  m_selPkgs;
    // Names currently ticked in the select view
    QSet<QString>   m_selChecked;
    // 0 = Important, 1 = Optional
    int             m_selFilter      = 0;
    // Guards itemChanged during refills
    bool            m_selUpdating    = false;
    // Package name -> human download size
    QHash<QString, QString> m_pkgSizes;
    // The same as a number, to add up
    QHash<QString, double> m_pkgKiB;

    QList<PkgInfo>  m_pkgs;
    QStringList     m_selectedAurPkgs;
    QStringList     m_selectedPkgNames;
    int             m_selectedCount        = 0;
    UpdateBackend  *m_backend      = nullptr;
    QDateTime       m_lastCheck;
    QDateTime       m_lastInstall;
    bool            m_everInstalled  = false;
    bool            m_lastInstallOk  = false;
    bool            m_yayAvailable   = false;
};

} // namespace ControlPanel
