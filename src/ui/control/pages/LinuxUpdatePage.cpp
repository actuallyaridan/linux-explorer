#include "ui/control/pages/LinuxUpdatePage.h"
#include "model/control/PageProcess.h"
#include "MessageBoxes.h"
#include "ui/control/IconHelper.h"
#include "ui/control/Win7Ui.h"
#include "data/control/Branding.h"
#include "ui/control/dialogs/RestartReminder.h"
#include "ui/control/pages/UpdateSettingsView.h"

#include <QScrollArea>
#include <QLabel>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QFrame>
#include <QIcon>
#include <QFont>
#include <QEvent>
#include <QPropertyAnimation>
#include <QGraphicsOpacityEffect>
#include <QTimer>
#include <QProgressBar>
#include <QPushButton>
#include <QStackedWidget>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QHeaderView>
#include <QProcess>
#include <QDateTime>
#include <QLocale>
#include <QSettings>
#include <QStandardPaths>
#include <QDir>
#include <QRegularExpression>
#include "aero/palette.h"
#include "aero/artwork.h"

namespace ControlPanel {

namespace {

// "1 important update" or "3 important updates"
QString countOf(int count, const QString &noun)
{
    if (count == 1)
        return QString("1 %1").arg(noun);
    return QString("%1 %2s").arg(count).arg(noun);
}

// "1.5 MB" or "300 KB"
QString sizeText(double kib)
{
    if (kib >= 1024.0)
        return QString("%1 MB").arg(kib / 1024.0, 0, 'f', 1);
    return QString("%1 KB").arg(qRound(kib));
}

// "1 important update is available" or "3 important updates are available"
QString availableText(int count, const QString &noun)
{
    if (count == 1)
        return countOf(count, noun) + " is available";
    return countOf(count, noun) + " are available";
}

} // namespace

QList<SidebarLink> LinuxUpdatePage::sidebarLinks()
{
    // "Check for updates" is handled specially by MainWindow (it triggers this
    // page's own refresh rather than navigating away), so it carries no target
    return {
        Nav::plain("Check for updates"),
        Nav::to("Change settings", PageId::UpdateSettings),
        Nav::plain("View update history"),
        Nav::plain("Restore hidden updates"),
        Nav::plain("Updates: frequently asked questions"),
    };
}

QList<SidebarLink> LinuxUpdatePage::sidebarSeeAlso()
{
    return { Nav::to("Installed Updates", PageId::InstalledUpdates) };
}

LinuxUpdatePage::LinuxUpdatePage(QScrollArea *sidebar, QWidget *parent)
    : QWidget(parent)
{
    // ID-scoped backgrounds throughout: a declaration-only stylesheet acts as
    // `* { ... }`, matching every descendant and forcing them (scroll bars
    // included) into stylesheet rendering instead of the platform style
    setObjectName("luPage");
    setStyleSheet(
        Aero::panelSheet(QStringLiteral("luPage"),
                         Aero::Palette::Surface));
    auto *root = new QHBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // The page hosts two views in a stack: the update status view (index 0,
    // built below) and an on-demand "Select updates to install" view
    m_stack = new QStackedWidget;
    root->addWidget(m_stack);

    auto *statusView = new QWidget;
    statusView->setObjectName("luStatusView");
    statusView->setStyleSheet(
        Aero::panelSheet(QStringLiteral("luStatusView"),
                         Aero::Palette::Surface));
    auto *statusRoot = new QHBoxLayout(statusView);
    statusRoot->setContentsMargins(0, 0, 0, 0);
    statusRoot->setSpacing(0);
    statusRoot->addWidget(sidebar);

    auto *contentWrap = new QWidget;
    contentWrap->setObjectName("luContentWrap");
    contentWrap->setStyleSheet(
        Aero::panelSheet(QStringLiteral("luContentWrap"),
                         Aero::Palette::Surface));
    auto *contentV = new QVBoxLayout(contentWrap);
    contentV->setContentsMargins(28, 20, 28, 20);
    contentV->setSpacing(0);

    // Page title
    auto *pageTitle = new QLabel(Branding::brand("Linux Update"));
    Aero::setPointSize(pageTitle, 11);
    pageTitle->setStyleSheet(QStringLiteral("color: %1;")
        .arg(QLatin1String(Aero::Palette::CrumbHover)));
    contentV->addWidget(pageTitle);
    contentV->addSpacing(16);

    // Status box
    m_statusBox = new QFrame;
    m_statusBox->setObjectName("statusBox");
    m_statusBox->setMaximumWidth(620);

    auto *statusH = new QHBoxLayout(m_statusBox);
    statusH->setContentsMargins(12, 12, 12, 12);
    statusH->setSpacing(12);

    m_iconLabel = new QLabel;
    m_iconLabel->setFixedSize(48, 48);
    m_iconLabel->setStyleSheet("background: transparent; border: none;");
    statusH->addWidget(m_iconLabel, 0, Qt::AlignTop);

    // Centre text column
    auto *textCol = new QVBoxLayout;
    textCol->setContentsMargins(0, 0, 0, 0);
    textCol->setSpacing(4);

    m_titleLabel = new QLabel;
    Aero::setPointSize(m_titleLabel, 11);
    m_titleLabel->setWordWrap(true);
    m_titleLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_titleLabel->setStyleSheet(
        QStringLiteral("color: %1; background: transparent; border: none;")
            .arg(QLatin1String(Aero::Palette::Text)));
    textCol->addWidget(m_titleLabel);

    // Subtitle row: link text (50%) | separator | selected count (50%)
    m_subRowWidget = new QWidget;
    m_subRowWidget->setStyleSheet("background: transparent;");
    auto *subRow = new QHBoxLayout(m_subRowWidget);
    // A small top margin leaves just a little space above the subtitle; the
    // progress bar sits directly above it when an install/download is running
    subRow->setContentsMargins(0, 2, 0, 0);
    subRow->setSpacing(14);

    // Hyperlink lines reuse the same styling and signal wiring. linkHovered
    // toggles the underline so links are plain until the pointer is over them
    auto makeLinkLabel = [this]() {
        auto *lbl = new QLabel;
        Aero::setPointSize(lbl, 9);
        lbl->setWordWrap(true);
        lbl->setTextFormat(Qt::RichText);
        lbl->setOpenExternalLinks(false);
        lbl->setStyleSheet("color: #444444; background: transparent; border: none;");
        connect(lbl, &QLabel::linkActivated, this, &LinuxUpdatePage::openUpdateList);
        connect(lbl, &QLabel::linkHovered, this, [this, lbl](const QString &link) {
            setLinkLabel(lbl, lbl->property("linkText").toString(), !link.isEmpty());
        });
        return lbl;
    };

    m_subLabel  = makeLinkLabel();
    m_subLabel2 = makeLinkLabel();
    m_subLabel2->hide();

    // Stack the two hyperlink lines vertically, tightly (near single-spacing)
    // to match the reference layout
    auto *linksCol = new QVBoxLayout;
    linksCol->setContentsMargins(0, 0, 0, 0);
    linksCol->setSpacing(2);
    linksCol->addWidget(m_subLabel);
    linksCol->addWidget(m_subLabel2);
    subRow->addLayout(linksCol, 1);

    m_subSep = new QFrame;
    m_subSep->setFixedWidth(1);
    m_subSep->setFixedHeight(34);
    m_subSep->setStyleSheet("QFrame { background: #C0C0C0; border: none; }");
    m_subSep->hide();
    subRow->addWidget(m_subSep, 0, Qt::AlignVCenter);

    m_selectedLabel = new QLabel;
    Aero::setPointSize(m_selectedLabel, 9);
    m_selectedLabel->setWordWrap(true);
    m_selectedLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_selectedLabel->setStyleSheet("color: #333333; background: transparent;"
                                   " border: none; font-weight: bold;");
    m_selectedLabel->hide();
    subRow->addWidget(m_selectedLabel, 1);

    textCol->addWidget(m_subRowWidget);

    m_progressBar = new QProgressBar;
    m_progressBar->setRange(0, 0);
    m_progressBar->setTextVisible(false);
    m_progressBar->setFixedHeight(18);
    m_progressBar->setMaximumWidth(160);
    m_progressBar->setStyleSheet("QProgressBar::chunk { width: 80px; }");
    m_progressBar->hide();
    // Sit the bar between the title (index 0) and the subtitle row (index 1)
    textCol->insertWidget(1, m_progressBar);

    m_progressText = new QLabel;
    Aero::setPointSize(m_progressText, 8);
    m_progressText->setStyleSheet(
        "color: #555555; background: transparent; border: none;");
    m_progressText->hide();
    textCol->addWidget(m_progressText);

    // Install button row, sits below the subtitle inside textCol, right-aligned.
    // Showing it naturally expands the status box height
    //
    // No stylesheet on the row or the buttons: either one would stop the theme
    // drawing them the way it draws the buttons in every dialog. The theme leaves
    // hardly any room beside the text, so like there they get a minimum width
    const auto makeRoomy = [](QPushButton *button) {
        const int text = button->fontMetrics().horizontalAdvance(button->text());
        button->setMinimumWidth(qMax(75, text + 24));
    };
    m_rightWidget = new QWidget;
    auto *btnRow = new QHBoxLayout(m_rightWidget);
    btnRow->setContentsMargins(0, 6, 0, 0);
    btnRow->setSpacing(0);
    btnRow->addStretch(1);

    m_installBtn = new QPushButton("Install updates");
    makeRoomy(m_installBtn);
    connect(m_installBtn, &QPushButton::clicked, this, &LinuxUpdatePage::installUpdates);
    btnRow->addWidget(m_installBtn);

    m_restartBtn = new QPushButton("Restart now");
    makeRoomy(m_restartBtn);
    connect(m_restartBtn, &QPushButton::clicked, this, []() { restartComputer(); });
    m_restartBtn->hide();
    btnRow->addWidget(m_restartBtn);

    m_rightWidget->hide();
    textCol->addWidget(m_rightWidget);

    statusH->addLayout(textCol, 1);

    contentV->addWidget(m_statusBox);
    contentV->addSpacing(20);

    // Info rows
    auto makeInfoRow = [&](const QString &key, QLabel **out) {
        auto *row = new QHBoxLayout;
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(0);

        auto *left = new QLabel(key);
        Aero::setPointSize(left, 9);
        left->setFixedWidth(215);
        left->setStyleSheet("color: #444444;");
        row->addWidget(left);

        auto *right = new QLabel;
        Aero::setPointSize(right, 9);
        right->setTextFormat(Qt::RichText);
        right->setStyleSheet(QStringLiteral("color: %1;")
            .arg(QLatin1String(Aero::Palette::Text)));
        row->addWidget(right);
        row->addStretch(1);
        contentV->addLayout(row);
        contentV->addSpacing(3);
        if (out)
            *out = right;
    };

    makeInfoRow("Most recent check for updates:", &m_lastCheckVal);
    makeInfoRow("Updates were installed:", &m_lastInstallVal);

    QLabel *recvRight = nullptr;
    makeInfoRow("You receive updates:", &recvRight);
    recvRight->setText(
        Branding::brand("For Linux and other products from pacman and the AUR"));

    contentV->addSpacing(16);

    // FOSS hint box
    auto *fossBox = new QFrame;
    fossBox->setFrameShape(QFrame::StyledPanel);
    fossBox->setStyleSheet("QFrame { background: #F8F8FF; border: 1px solid #C8C8E0; }");
    fossBox->setMaximumWidth(620);
    {
        auto *row = new QHBoxLayout(fossBox);
        row->setContentsMargins(8, 10, 8, 10);
        auto *lbl = new QLabel(
            "Find out more about free software from the AUR.  "
            "<a href='#' style='color:#1F4E99;'>Click here for details.</a>");
        lbl->setTextFormat(Qt::RichText);
        lbl->setStyleSheet("border: none; background: transparent;");
        Aero::setPointSize(lbl, 9);
        row->addWidget(lbl);
    }
    contentV->addWidget(fossBox);
    contentV->addStretch(1);

    statusRoot->addWidget(Win7::contentScroll(contentWrap), 1);
    m_stack->addWidget(statusView);

    // Fade in
    auto *fadeEffect = new QGraphicsOpacityEffect(contentWrap);
    contentWrap->setGraphicsEffect(fadeEffect);
    fadeEffect->setOpacity(0.0);
    auto *anim = new QPropertyAnimation(fadeEffect, "opacity", this);
    anim->setStartValue(0.0);
    anim->setEndValue(1.0);
    anim->setDuration(260);
    anim->setEasingCurve(QEasingCurve::OutCubic);
    QTimer::singleShot(0, this, [anim]() { anim->start(); });

    // The backend does the checking and installing; the page only shows it
    m_backend = UpdateBackend::create(this);

    loadState();
    updateInfoRows();
    setIdleState();

    connect(m_backend, &UpdateBackend::checkFinished, this, &LinuxUpdatePage::onCheckFinished);
    connect(m_backend, &UpdateBackend::checkFailed, this, &LinuxUpdatePage::onCheckFailed);
    connect(m_backend, &UpdateBackend::installStarted, this, &LinuxUpdatePage::onInstallStarted);
    connect(m_backend, &UpdateBackend::installProgress, this, &LinuxUpdatePage::onInstallProgress);
    connect(m_backend, &UpdateBackend::installFinished, this, &LinuxUpdatePage::onInstallFinished);

    // The size lookup asks yay when it's there
    m_yayAvailable = !QStandardPaths::findExecutable(QStringLiteral("yay")).isEmpty();

    // The page is rebuilt every time it opens, so the last check's updates come back from the backend
    takeUpdates(m_backend->savedUpdates());
    if (restartRequired())
        setRestartRequiredState();
    else if (!m_pkgs.isEmpty())
        setUpdatesAvailableState();

    // An install started earlier may still be running, even if the window was closed
    m_backend->resumeInstall();
    // No auto-check, user must click "Check for updates" in the sidebar
}

// Status box appearance
// Restyle the status box. An empty leftColor gives the plain white box shown
// while a check or download is running; otherwise a 20px stripe in the given
// colour marks the state (yellow for action needed, green for OK, red for error)
void LinuxUpdatePage::applyStatusBorder(const QString &leftColor, const QString &bg)
{
    QString accent;
    if (!leftColor.isEmpty())
        accent = QString("  border-left: 20px solid %1;").arg(leftColor);
    m_statusBox->setStyleSheet(QString(
        "QFrame#statusBox {"
        "  background: %1;"
        "  border: 1px solid #CCCCCC;"
        "%2"
        "}"
        "QFrame#statusBox QLabel { background: transparent; border: none; }"
    ).arg(bg, accent));
}

// State setters
// Baseline for the status box: the subtitle row with a single hyperlink line
// visible and every optional widget hidden. Each state setter calls this first,
// then re-shows only the pieces it needs
void LinuxUpdatePage::resetStatusWidgets()
{
    m_subRowWidget->setMaximumHeight(QWIDGETSIZE_MAX);
    m_subRowWidget->show();
    m_subLabel->show();
    m_subLabel2->hide();
    m_subSep->hide();
    m_selectedLabel->hide();
    m_progressBar->hide();
    m_progressText->hide();
    m_rightWidget->hide();
}

void LinuxUpdatePage::setIdleState()
{
    applyStatusBorder("#D4A800");
    resetStatusWidgets();
    const QIcon icon = Aero::themeIcon({"security-medium", "view-refresh"});
    m_iconLabel->setPixmap(icon.pixmap(48, 48));
    m_titleLabel->setText("There may be updates available");
    m_subLabel->setText("Click “Check for updates” in the sidebar to search for "
                        "available updates.");
}

void LinuxUpdatePage::setCheckingState()
{
    applyStatusBorder("");
    resetStatusWidgets();
    m_iconLabel->setPixmap(Aero::themeIcon({"system-software-update"}).pixmap(48, 48));
    m_titleLabel->setText("Checking for updates...");
    m_subRowWidget->setMaximumHeight(0);
    m_subRowWidget->hide();
    m_progressBar->setRange(0, 0);
    m_progressBar->show();
}

void LinuxUpdatePage::setNoUpdatesState()
{
    applyStatusBorder("#1DA51D");
    resetStatusWidgets();
    const QIcon icon =
        Aero::themeIcon({"security-high", "emblem-default", "dialog-ok-apply"});
    m_iconLabel->setPixmap(icon.pixmap(48, 48));
    m_titleLabel->setText(Branding::brand("Linux is up to date"));
    m_subLabel->setText("There are no available updates for your computer.");
}


void LinuxUpdatePage::setRestartRequiredState()
{
    applyStatusBorder("#D4A800");
    resetStatusWidgets();
    // The same yellow shield as "Install updates for your computer"
    const QIcon icon =
        Aero::themeIcon({"security-medium", "dialog-warning", "emblem-important"});
    m_iconLabel->setPixmap(icon.pixmap(48, 48));
    m_titleLabel->setText("Restart your computer to finish installing important updates");
    m_subLabel->setText(QString("%1 can't update important files and services while the "
                                "system is using them. Make sure to save your files "
                                "before restarting.").arg(Branding::os()));
    m_subLabel->setWordWrap(true);
    m_installBtn->hide();
    m_restartBtn->show();
    m_rightWidget->show();
}

void LinuxUpdatePage::setCheckFailedState()
{
    applyStatusBorder("#CC3300");
    resetStatusWidgets();
    const QIcon icon = Aero::themeIcon({"dialog-error", "security-low"});
    m_iconLabel->setPixmap(icon.pixmap(48, 48));
    m_titleLabel->setText("Linux Update couldn't check for updates");
    m_subLabel->setText("Check your internet connection and try again.");
}

void LinuxUpdatePage::setUpdatesAvailableState(bool keepSelection)
{
    applyStatusBorder("#D4A800");
    resetStatusWidgets();
    const QIcon icon =
        Aero::themeIcon({"security-medium", "dialog-warning", "emblem-important"});
    m_iconLabel->setPixmap(icon.pixmap(48, 48));

    // The AUR's are the optional updates and the repositories' the important
    int importantCount = 0;
    int optionalCount = 0;
    for (const auto &p : m_pkgs) {
        if (p.aur)
            optionalCount++;
        else
            importantCount++;
    }
    m_titleLabel->setText("Install updates for your computer");

    // Subtitle: important and optional updates as separate hyperlinks on their
    // own lines. Each link opens the select-updates page
    if (importantCount > 0) {
        setLinkLabel(m_subLabel, availableText(importantCount, "important update"),
                     false);
        m_subLabel->show();
    } else {
        m_subLabel->hide();
    }
    if (optionalCount > 0) {
        setLinkLabel(m_subLabel2, availableText(optionalCount, "optional update"),
                     false);
        m_subLabel2->show();
    }

    m_selectedLabel->show();
    m_subSep->show();
    m_rightWidget->show();
    m_restartBtn->hide();
    m_installBtn->show();
    m_installBtn->setEnabled(true);

    // Everything is selected by default; the select-updates page can narrow it
    if (!keepSelection) {
        m_selectedAurPkgs.clear();
        m_selectedPkgNames.clear();
        for (const auto &p : m_pkgs) {
            m_selectedPkgNames << p.name;
            if (p.aur)
                m_selectedAurPkgs << p.name;
        }
    }
    showSelection();

    fetchPackageSizes();
}

void LinuxUpdatePage::setDownloadingState()
{
    applyStatusBorder("");
    resetStatusWidgets();
    const QIcon icon = Aero::themeIcon({"system-software-update", "view-refresh"});
    m_iconLabel->setPixmap(icon.pixmap(48, 48));
    m_titleLabel->setText("Downloading updates...");
    // Package sizes are not reliably available, so progress is reported as the
    // share of selected updates whose download has started, not as a byte total
    m_subLabel->setText(QString("Downloading %1 (0% complete)")
                            .arg(countOf(m_selectedCount, "update")));
    m_progressBar->setRange(0, 0);
    m_progressBar->show();
}

void LinuxUpdatePage::setDoneState(bool ok)
{
    if (!ok) {
        applyStatusBorder("#CC3300");
        resetStatusWidgets();
        const QIcon icon = Aero::themeIcon({"dialog-error", "security-low"});
        m_iconLabel->setPixmap(icon.pixmap(48, 48));
        m_titleLabel->setText("Some updates failed to install.");
        m_subLabel->setText("Check your internet connection and try again, or run "
                            "pacman -Syu in a terminal.");
        return;
    }

    applyStatusBorder("#1DA51D");
    resetStatusWidgets();
    const QIcon icon = Aero::themeIcon({"security-high", "dialog-ok-apply"});
    m_iconLabel->setPixmap(icon.pixmap(48, 48));
    m_titleLabel->setText("The updates were installed successfully.");

    // Anything that was available but not part of this selection is still
    // outstanding, repository and AUR updates alike
    int remaining = 0;
    for (const auto &p : m_pkgs) {
        if (!m_selectedPkgNames.contains(p.name))
            remaining++;
    }
    if (remaining > 0)
        m_subLabel->setText("There are still updates available for your computer.");
    else
        m_subLabel->setText("Your system is up to date.");
}


// Info rows
QString LinuxUpdatePage::formatStamp(const QDateTime &dt)
{
    if (!dt.isValid())
        return "Never";
    const QLocale loc = QLocale::system();
    const QString time = loc.toString(dt.time(), QLocale::ShortFormat);
    if (dt.date() == QDate::currentDate())
        return QString("Today at %1").arg(time);
    if (dt.date() == QDate::currentDate().addDays(-1))
        return QString("Yesterday at %1").arg(time);
    return QString("%1 at %2").arg(loc.toString(dt.date(), QLocale::ShortFormat), time);
}

void LinuxUpdatePage::updateInfoRows()
{
    m_lastCheckVal->setText(formatStamp(m_lastCheck));

    if (m_everInstalled) {
        QString suffix;
        if (m_lastInstallOk)
            suffix = "";
        else
            suffix = " (Failed).";
        m_lastInstallVal->setText(
            QString("%1%2  <a href='#' style='color:#1F4E99;'>View update history</a>")
            .arg(formatStamp(m_lastInstall), suffix));
    } else {
        m_lastInstallVal->setText("Never");
    }

    // Persist whenever the displayed stamps change so they survive navigating
    // away (the page is destroyed/recreated) and app restarts
    saveState();
}

void LinuxUpdatePage::loadState()
{
    QSettings settings;
    settings.beginGroup("LinuxUpdate");
    m_lastCheck     = settings.value("lastCheck").toDateTime();
    m_lastInstall   = settings.value("lastInstall").toDateTime();
    m_everInstalled = settings.value("everInstalled", false).toBool();
    m_lastInstallOk = settings.value("lastInstallOk", false).toBool();
    settings.endGroup();

    // The saved time only knows about installs this page followed, failed ones
    // too. Anything installed after that, at night for example, counts instead
    const QDateTime installed = m_backend->lastUpdateInstalled();
    if (installed.isValid() && (!m_lastInstall.isValid() || installed > m_lastInstall)) {
        m_lastInstall = installed;
        m_everInstalled = true;
        m_lastInstallOk = true;
    }
}

void LinuxUpdatePage::saveState()
{
    QSettings settings;
    settings.beginGroup("LinuxUpdate");
    // The back-end saves lastCheck itself, so an open page can't put an older
    // time back after a check in the background
    settings.setValue("lastInstall",   m_lastInstall);
    settings.setValue("everInstalled", m_everInstalled);
    settings.setValue("lastInstallOk", m_lastInstallOk);
    settings.endGroup();
}

// Update list dialog
void LinuxUpdatePage::setLinkLabel(QLabel *label, const QString &text, bool underline)
{
    label->setProperty("linkText", text);

    QString decoration = "none";
    if (underline)
        decoration = "underline";
    label->setText(
        QString("<a href='list' style='color:#1F4E99; text-decoration:%1;'>%2</a>")
            .arg(decoration, text));
}

void LinuxUpdatePage::openUpdateList()
{
    // The update-selection UI is now an in-window page. Ask MainWindow to
    // navigate to it; it calls showSelectView() on this same instance so the
    // checked-update state lives here and survives the view switch
    emit selectUpdatesRequested();
}

// Select-updates page
void LinuxUpdatePage::showStatusView()
{
    if (m_stack)
        m_stack->setCurrentIndex(0);
}

void LinuxUpdatePage::showSettingsView()
{
    // Built fresh each time, so it shows what is in effect right now
    if (m_settingsView) {
        m_stack->removeWidget(m_settingsView);
        m_settingsView->deleteLater();
        m_settingsView = nullptr;
    }
    auto *view = new UpdateSettingsView;
    connect(view, &UpdateSettingsView::closed, this, &LinuxUpdatePage::settingsViewClosed);
    // Taller than the other views, which would otherwise get its height too and
    // scroll along with their sidebar
    m_settingsView = Win7::contentScroll(view);
    m_stack->addWidget(m_settingsView);
    m_stack->setCurrentWidget(m_settingsView);
}

void LinuxUpdatePage::showSelectView()
{
    // Rebuild the select page from the current package list each time it opens
    // so it reflects the latest check
    if (m_selectView) {
        m_stack->removeWidget(m_selectView);
        m_selectView->deleteLater();
        m_selectView = nullptr;
    }
    m_selectView = buildSelectView();
    m_stack->addWidget(m_selectView);
    m_stack->setCurrentWidget(m_selectView);

    // The tree header can still cache a too-tall size hint that it computed
    // before its section stylesheet was polished on first show. Clicking a
    // category used to fix this by accident (rebuilding the table reset the
    // header). Re-polish the header once, now that the view is visible, so it
    // settles at the correct height on its own
    if (m_selTree) {
        QHeaderView *hdr = m_selTree->header();
        QMetaObject::invokeMethod(hdr, [hdr]() {
            hdr->setStyleSheet(hdr->styleSheet());
        }, Qt::QueuedConnection);
    }
}

QWidget *LinuxUpdatePage::buildSelectView()
{
    // Sort important (pacman) first, optional (AUR) last
    m_selPkgs.clear();
    for (const auto &p : m_pkgs)
        if (!p.aur)
            m_selPkgs << p;
    for (const auto &p : m_pkgs)
        if ( p.aur)
            m_selPkgs << p;

    // Seed the checked set from the status view's current selection
    m_selChecked = QSet<QString>(m_selectedPkgNames.begin(), m_selectedPkgNames.end());
    if (m_selChecked.isEmpty())
        for (const auto &p : m_selPkgs)
            m_selChecked.insert(p.name);

    int importantCount = 0;
    int optionalCount = 0;
    for (const auto &p : m_selPkgs) {
        if (p.aur)
            optionalCount++;
        else
            importantCount++;
    }
    if (importantCount > 0)
        m_selFilter = 0;
    else
        m_selFilter = 1;

    auto *view = new QWidget;
    view->setObjectName("luSelectView");
    view->setStyleSheet(
        Aero::panelSheet(QStringLiteral("luSelectView"),
                         Aero::Palette::Surface));
    auto *root = new QVBoxLayout(view);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Header
    auto *headerBar = new QWidget;
    headerBar->setObjectName("luSelectHeader");
    headerBar->setStyleSheet(
        Aero::panelSheet(QStringLiteral("luSelectHeader"),
                         Aero::Palette::Surface));
    auto *hh = new QHBoxLayout(headerBar);
    hh->setContentsMargins(28, 18, 28, 12);
    auto *hdr = new QLabel("Select the updates you want to install");
    Aero::setPointSize(hdr, 12);
    hdr->setStyleSheet(QStringLiteral("color: %1;")
        .arg(QLatin1String(Aero::Palette::CrumbHover)));
    hh->addWidget(hdr);
    hh->addStretch();
    root->addWidget(headerBar);

    auto *topSep = new QFrame;
    topSep->setFrameShape(QFrame::HLine);
    topSep->setStyleSheet(QStringLiteral("color: %1;")
        .arg(QLatin1String(Aero::Palette::PaneRule)));
    root->addWidget(topSep);

    // Body: category sidebar | table | details
    auto *body = new QWidget;
    body->setObjectName("luSelectBody");
    body->setStyleSheet(
        Aero::panelSheet(QStringLiteral("luSelectBody"),
                         Aero::Palette::Surface));
    auto *bodyH = new QHBoxLayout(body);
    bodyH->setContentsMargins(0, 0, 0, 0);
    bodyH->setSpacing(0);

    // Category sidebar (Important / Optional)
    auto *catBar = new QFrame;
    catBar->setObjectName("catBar");
    catBar->setFixedWidth(150);
    catBar->setStyleSheet(
        "#catBar { background: #F1F4F9; border-right: 1px solid #DCE0E8; }");
    auto *catV = new QVBoxLayout(catBar);
    catV->setContentsMargins(8, 14, 8, 10);
    catV->setSpacing(2);

    auto makeCat = [this](const QString &text) {
        auto *button = new QPushButton(text);
        button->setFlat(true);
        button->setCursor(Qt::PointingHandCursor);
        Aero::setPointSize(button, 9);
        return button;
    };
    m_selImpItem = makeCat(QString("Important (%1)").arg(importantCount));
    m_selOptItem = makeCat(QString("Optional (%1)").arg(optionalCount));
    connect(m_selImpItem, &QPushButton::clicked, this, [this]() { setSelectFilter(0); });
    connect(m_selOptItem, &QPushButton::clicked, this, [this]() { setSelectFilter(1); });
    catV->addWidget(m_selImpItem);
    catV->addWidget(m_selOptItem);
    catV->addStretch(1);
    bodyH->addWidget(catBar);

    // Update tree: a "Linux (N)" group node with one update per child row.
    // QTreeWidget gives us the native header and a collapsible group whose
    // auto-tristate checkbox drives the whole group (no manual master logic)
    m_selTree = new QTreeWidget;
    m_selTree->setColumnCount(2);
    m_selTree->setHeaderLabels({ "Name", "Size" });
    Win7::configureListTree(m_selTree);
    // Unlike the flat ribbon lists, this tree keeps its expandable group node
    m_selTree->setRootIsDecorated(true);
    m_selTree->setIndentation(20);
    m_selTree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_selTree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);

    connect(m_selTree, &QTreeWidget::itemChanged, this,
        [this](QTreeWidgetItem *it, int col) {
            if (m_selUpdating || col != 0)
                return;
            const QString name = it->data(0, Qt::UserRole).toString();
            if (name.isEmpty()) {
                // Group node: auto-tristate has cascaded to the children, so
                // mirror their states into the checked set
                for (int i = 0; i < it->childCount(); ++i) {
                    auto *child = it->child(i);
                    const QString childName = child->data(0, Qt::UserRole).toString();
                    if (child->checkState(0) == Qt::Checked)
                        m_selChecked.insert(childName);
                    else
                        m_selChecked.remove(childName);
                }
            } else {
                if (it->checkState(0) == Qt::Checked)
                    m_selChecked.insert(name);
                else
                    m_selChecked.remove(name);
            }
            updateSelectCount();
        });

    connect(m_selTree, &QTreeWidget::currentItemChanged, this,
        [this](QTreeWidgetItem *cur, QTreeWidgetItem *) {
            if (!cur)
                return;
            const QString name = cur->data(0, Qt::UserRole).toString();
            // Group node
            if (name.isEmpty())
                return;
            const PkgInfo *pkg = nullptr;
            for (const auto &p : m_selPkgs) {
                if (p.name == name) {
                    pkg = &p;
                    break;
                }
            }
            if (!pkg)
                return;
            m_selDetailTitle->setText(pkg->name);
            m_selDetailBody->setText(
                QString("<b>Update:</b> %1 → %2<br><br>"
                        "For more information run:<br>"
                        "<tt>pacman -Si %3</tt>")
                .arg(pkg->oldVer, pkg->newVer, pkg->name));
            m_selDetailNote->show();
        });

    bodyH->addWidget(m_selTree, 1);

    // Details panel
    auto *detail = new QWidget;
    detail->setObjectName("luSelectDetail");
    detail->setFixedWidth(300);
    detail->setStyleSheet(
        QStringLiteral("#luSelectDetail { background: %1;"
                       " border-left: 1px solid #E0E0E0; }")
            .arg(QLatin1String(Aero::Palette::Surface)));
    auto *detV = new QVBoxLayout(detail);
    detV->setContentsMargins(12, 12, 12, 12);
    detV->setSpacing(8);

    m_selDetailTitle = new QLabel;
    {
        Aero::setPointSize(m_selDetailTitle, 9);
        Win7::setBold(m_selDetailTitle, true);
    }
    m_selDetailTitle->setWordWrap(true);
    m_selDetailTitle->setStyleSheet(QStringLiteral("color: %1; border: none;")
        .arg(QLatin1String(Aero::Palette::Text)));
    detV->addWidget(m_selDetailTitle);

    m_selDetailBody = new QLabel("Select a package from the list to see details.");
    Aero::setPointSize(m_selDetailBody, 9);
    m_selDetailBody->setWordWrap(true);
    m_selDetailBody->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_selDetailBody->setStyleSheet("color: #333333; border: none;");
    detV->addWidget(m_selDetailBody, 1);

    m_selDetailNote = new QLabel("\xe2\x9a\xa0 You may need to restart your computer "
                                 "after installing this update.");
    Aero::setPointSize(m_selDetailNote, 8);
    m_selDetailNote->setWordWrap(true);
    m_selDetailNote->setStyleSheet("color: #555555; border: none;");
    m_selDetailNote->hide();
    detV->addWidget(m_selDetailNote);

    bodyH->addWidget(detail);
    root->addWidget(body, 1);

    // Footer: selected-count summary + OK / Cancel
    auto *botSep = new QFrame;
    botSep->setFrameShape(QFrame::HLine);
    botSep->setStyleSheet(QStringLiteral("color: %1;")
        .arg(QLatin1String(Aero::Palette::PaneRule)));
    root->addWidget(botSep);

    auto *footer = new QWidget;
    footer->setObjectName("luSelectFooter");
    footer->setStyleSheet("#luSelectFooter { background: #F4F4F4; }");
    auto *fh = new QHBoxLayout(footer);
    fh->setContentsMargins(14, 8, 14, 8);
    fh->setSpacing(8);

    m_selCountLabel = new QLabel;
    Aero::setPointSize(m_selCountLabel, 9);
    m_selCountLabel->setStyleSheet("color: #333333; border: none;");
    fh->addWidget(m_selCountLabel, 1);

    auto *okBtn     = new QPushButton("OK");
    auto *cancelBtn = new QPushButton("Cancel");
    okBtn->setDefault(true);
    okBtn->setMinimumWidth(80);
    cancelBtn->setMinimumWidth(80);
    fh->addWidget(okBtn);
    fh->addWidget(cancelBtn);
    root->addWidget(footer);

    connect(okBtn, &QPushButton::clicked, this, [this]() {
        applySelection();
        emit selectViewClosed();
    });
    connect(cancelBtn, &QPushButton::clicked, this, [this]() {
        emit selectViewClosed();
    });

    // Highlights the active category + fills table
    setSelectFilter(m_selFilter);
    return view;
}

void LinuxUpdatePage::setSelectFilter(int filter)
{
    m_selFilter = filter;

    const QString base =
        QStringLiteral("QPushButton { text-align: left; border: 1px solid transparent;"
        " padding: 4px 6px; background: transparent; color: %1; }"
        "QPushButton:hover { color: %2; }")
            .arg(QLatin1String(Aero::Palette::Text),
                 QLatin1String(Aero::Palette::LinkHover));
    const QString sel =
        QStringLiteral("QPushButton { text-align: left; border: 1px solid #B8CDEA;"
        " padding: 4px 6px; background: #D6E4F5; color: %1; }")
            .arg(QLatin1String(Aero::Palette::Text));
    if (m_selImpItem)
        m_selImpItem->setStyleSheet(filter == 0 ? sel : base);
    if (m_selOptItem)
        m_selOptItem->setStyleSheet(filter == 1 ? sel : base);

    populateSelectTable();
    updateSelectCount();
}

void LinuxUpdatePage::populateSelectTable()
{
    if (!m_selTree)
        return;
    m_selUpdating = true;
    m_selTree->clear();

    QList<PkgInfo> filtered;
    for (const auto &p : m_selPkgs) {
        bool inFilter;
        if (m_selFilter == 0)
            inFilter = !p.aur;
        else
            inFilter = p.aur;
        if (inFilter)
            filtered << p;
    }

    // Group node. An empty UserRole marks it as the group (vs. a package row).
    // ItemIsAutoTristate makes its checkbox reflect and drive the children
    auto *group = new QTreeWidgetItem(m_selTree);
    group->setText(0, QStringLiteral("%1 (%2)")
                          .arg(Branding::os())
                          .arg(filtered.size()));
    {
        QFont font = group->font(0);
        font.setBold(true);
        group->setFont(0, font);
    }
    group->setData(0, Qt::UserRole, QString());
    group->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled
                    | Qt::ItemIsAutoTristate);
    group->setBackground(0, QColor("#E8EBF0"));
    group->setBackground(1, QColor("#E8EBF0"));

    for (const auto &pkg : filtered) {
        auto *child = new QTreeWidgetItem(group);
        child->setText(0, pkg.name);
        child->setText(1, m_pkgSizes.value(pkg.name, QStringLiteral("-")));
        child->setForeground(1, QColor("#555555"));
        child->setData(0, Qt::UserRole, pkg.name);
        // Important updates come as one set, so only the group checkbox changes them.
        // Optional (AUR) updates can still be picked one by one
        Qt::ItemFlags flags = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
        if (pkg.aur)
            flags |= Qt::ItemIsUserCheckable;
        child->setFlags(flags);
        child->setCheckState(0, m_selChecked.contains(pkg.name)
                             ? Qt::Checked : Qt::Unchecked);
    }

    group->setExpanded(true);
    m_selUpdating = false;
}

void LinuxUpdatePage::updateSelectCount()
{
    if (!m_selCountLabel)
        return;
    int importantSelected = 0;
    int optionalSelected = 0;
    for (const auto &p : m_selPkgs) {
        if (!m_selChecked.contains(p.name))
            continue;
        if (p.aur)
            ++optionalSelected;
        else
            ++importantSelected;
    }

    QStringList parts;
    if (importantSelected > 0)
        parts << countOf(importantSelected, "important update");
    if (optionalSelected > 0)
        parts << countOf(optionalSelected, "optional update");

    if (parts.isEmpty())
        m_selCountLabel->setText("Nothing selected");
    else
        m_selCountLabel->setText("Total selected: " + parts.join(", "));
}

void LinuxUpdatePage::applySelection()
{
    m_selectedAurPkgs.clear();
    m_selectedPkgNames.clear();
    for (const auto &p : m_selPkgs) {
        if (!m_selChecked.contains(p.name))
            continue;
        m_selectedPkgNames << p.name;
        if (p.aur)
            m_selectedAurPkgs << p.name;
    }
    showSelection();
}

// How many updates are selected, and how much there is to download for them
void LinuxUpdatePage::showSelection()
{
    const int optionalSelected = m_selectedAurPkgs.size();
    const int importantSelected = m_selectedPkgNames.size() - optionalSelected;
    m_selectedCount = m_selectedPkgNames.size();
    m_installBtn->setEnabled(m_selectedCount > 0);
    if (m_selectedCount == 0) {
        m_selectedLabel->setText("No updates selected");
        return;
    }

    QStringList parts;
    if (importantSelected > 0)
        parts << countOf(importantSelected, "important update");
    if (optionalSelected > 0)
        parts << countOf(optionalSelected, "optional update");
    QString text = parts.join(", ") + " selected";

    double totalKiB = 0.0;
    for (const QString &name : std::as_const(m_selectedPkgNames))
        totalKiB += m_pkgKiB.value(name);
    if (totalKiB > 0)
        text += ", " + sizeText(totalKiB);
    m_selectedLabel->setText(text);
}

// Package size fetch
void LinuxUpdatePage::fetchPackageSizes()
{
    if (m_pkgs.isEmpty())
        return;

    QStringList args = { "-Si" };
    for (const auto &pkg : m_pkgs)
        args << pkg.name;

    QString sizeCmd;
    if (m_yayAvailable)
        sizeCmd = QString("yay");
    else
        sizeCmd = QString("pacman");

    QProcess *proc = createPageProcess();
    proc->setProcessChannelMode(QProcess::MergedChannels);

    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this, proc](int, QProcess::ExitStatus) {
        const QString out = QString::fromUtf8(proc->readAll());

        // Parse each package block to capture per-package download sizes and a
        // running total. Blocks are separated by a blank line in pacman -Si
        static const QRegularExpression nameRe(R"(Name\s*:\s*(\S+))");
        static const QRegularExpression sizeRe(
            R"(Download Size\s*:\s*([\d.]+)\s*(B|KiB|MiB|GiB))");
        auto toKiB = [](double value, const QString &unit) {
            if (unit == "GiB")
                return value * 1024.0 * 1024.0;
            if (unit == "MiB")
                return value * 1024.0;
            if (unit == "B")
                return value / 1024.0;
            // KiB
            return value;
        };
        const QStringList blocks = out.split("\n\n", Qt::SkipEmptyParts);
        for (const QString &block : blocks) {
            auto sz = sizeRe.match(block);
            if (!sz.hasMatch())
                continue;
            const double kib = toKiB(sz.captured(1).toDouble(), sz.captured(2));
            auto nm = nameRe.match(block);
            if (nm.hasMatch()) {
                m_pkgKiB.insert(nm.captured(1), kib);
                m_pkgSizes.insert(nm.captured(1), sizeText(kib));
            }
        }

        // If the select view is open, refresh it so the Size column fills in
        if (m_selTree && m_stack && m_stack->currentWidget() == m_selectView)
            populateSelectTable();

        // An install that has started meanwhile hides the label
        showSelection();
    });

    proc->start(sizeCmd, args);
}

void LinuxUpdatePage::checkForUpdates()
{
    // The install works from the list that a check replaces
    if (m_backend->isInstalling())
        return;
    m_pkgs.clear();
    setCheckingState();
    m_backend->checkForUpdates();
}

void LinuxUpdatePage::onCheckFinished(const QList<UpdateInfo> &updates)
{
    m_lastCheck = QDateTime::currentDateTime();
    updateInfoRows();

    takeUpdates(updates);

    if (!m_pkgs.isEmpty())
        setUpdatesAvailableState();
    else if (restartRequired())
        setRestartRequiredState();
    else
        setNoUpdatesState();
}

void LinuxUpdatePage::takeUpdates(const QList<UpdateInfo> &updates)
{
    // The page keeps its own PkgInfo for now, so each update is copied over
    m_pkgs.clear();
    for (const UpdateInfo &info : updates)
        m_pkgs.append({ info.name, info.oldVersion, info.newVersion, info.optional });
}

void LinuxUpdatePage::onCheckFailed(const QString &details)
{
    setCheckFailedState();
    MessageBoxes::showError(this, "Update check failed",
        "Linux Update couldn't check for updates.", details);
}

// Install process
void LinuxUpdatePage::installUpdates()
{
    // Repository updates are all or nothing, so one ticked important update means all of them
    bool important = false;
    for (const auto &p : m_pkgs) {
        if (!p.aur && m_selectedPkgNames.contains(p.name))
            important = true;
    }

    m_backend->installUpdates(important, m_selectedAurPkgs);
}

void LinuxUpdatePage::onInstallStarted()
{
    setDownloadingState();
}

void LinuxUpdatePage::onInstallProgress(UpdateBackend::Phase phase, int done, int total,
                                        const QString &packageName)
{
    // An install picked up after a restart doesn't know its total yet, so the bar keeps moving
    if (total <= 0)
        return;

    m_progressBar->setRange(0, total);
    m_progressBar->setValue(done);

    if (phase == UpdateBackend::Phase::Downloading) {
        const int percent = done * 100 / total;
        m_titleLabel->setText("Downloading updates...");
        m_subLabel->setText(QString("Downloading %1 (%2% complete)")
                                .arg(countOf(total, "update"))
                                .arg(percent));
        m_subLabel2->hide();
        return;
    }

    const int current = qBound(1, done, total);
    m_titleLabel->setText("Installing updates...");
    m_subLabel->setText(QString("Installing update %1 of %2...").arg(current).arg(total));
    if (!packageName.isEmpty()) {
        m_subLabel2->setText(packageName.toHtmlEscaped());
        m_subLabel2->show();
    }
}

void LinuxUpdatePage::onInstallFinished(bool ok, bool cancelled, const QString &details)
{
    // Closing the password prompt isn't a failure, so the list comes back
    // with the same updates selected
    if (cancelled) {
        setUpdatesAvailableState(/*keepSelection=*/true);
        return;
    }

    m_lastInstall = QDateTime::currentDateTime();
    m_everInstalled = true;
    m_lastInstallOk = ok;
    updateInfoRows();

    // The backend took the installed updates off its list
    takeUpdates(m_backend->savedUpdates());

    // The pacman hook notes updates that only work after a restart
    if (ok && restartRequired())
        setRestartRequiredState();
    else
        setDoneState(ok);

    if (!ok && !details.isEmpty()) {
        MessageBoxes::showError(this, "Update failed",
            "Some updates couldn't be installed.", details);
    }
}

// Hover underline on link labels
bool LinuxUpdatePage::eventFilter(QObject *watched, QEvent *event)
{
    if (auto *label = qobject_cast<QLabel *>(watched)) {
        if (event->type() == QEvent::Enter || event->type() == QEvent::Leave) {
            QFont font = label->font();
            font.setUnderline(event->type() == QEvent::Enter);
            label->setFont(font);
        }
    }
    return QWidget::eventFilter(watched, event);
}

} // namespace ControlPanel
