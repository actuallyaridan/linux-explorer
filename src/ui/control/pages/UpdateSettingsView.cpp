#include "ui/control/pages/UpdateSettingsView.h"
#include "model/control/PageProcess.h"

#include "MessageBoxes.h"
#include "aero/icons.h"
#include "aero/palette.h"
#include "aero/text.h"
#include "data/control/Branding.h"
#include "ui/control/Win7Ui.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QProcess>
#include <QPushButton>
#include <QVBoxLayout>

namespace ControlPanel {

namespace {

// Checkboxes and the schedule line up with the mode box, right of the shield
const int Indent = 44;

// The width Win7 keeps this page's text and boxes to
const int ColumnWidth = 580;

// The space above each section, and between its title and what it holds
const int SectionGap = 9;
const int TitleGap = 5;

// A blue title with a line trailing off to the right
void addSectionTitle(QVBoxLayout *column, const QString &text)
{
    column->addSpacing(SectionGap);
    column->addLayout(Win7::sectionHeading(text, nullptr, nullptr, Aero::Palette::HeadingText));
    column->addSpacing(TitleGap);
}

// A checkbox under a section title, lined up with the mode box
QCheckBox *addCheckSection(QVBoxLayout *column, const QString &title, const QString &text)
{
    addSectionTitle(column, title);

    auto *row = new QHBoxLayout;
    row->setContentsMargins(Indent, 0, 0, 0);
    auto *box = new QCheckBox(text);
    Aero::setPointSize(box, 9);
    row->addWidget(box);
    row->addStretch(1);
    column->addLayout(row);
    return box;
}

} // namespace

UpdateSettingsView::UpdateSettingsView(QWidget *parent)
    : QWidget(parent)
    , m_loaded(UpdateSettings::load())
{
    setObjectName(QStringLiteral("luSettingsView"));
    setStyleSheet(Aero::panelSheet(QStringLiteral("luSettingsView"), Aero::Palette::Surface));

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *columnWidget = new QWidget;
    columnWidget->setFixedWidth(ColumnWidth);
    auto *column = new QVBoxLayout(columnWidget);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    root->addSpacing(20);
    // Centered by the space on both sides and not by an alignment, which would
    // guess the height of the wrapped texts and squeeze the boxes
    auto *centered = new QHBoxLayout;
    centered->addStretch(1);
    centered->addWidget(columnWidget);
    centered->addStretch(1);
    root->addLayout(centered);
    root->addSpacing(20);
    root->addStretch(1);

    column->addWidget(Win7::pageTitle(
        QString("Choose how %1 can install updates").arg(Branding::os())));
    column->addSpacing(10);
    QString introduction =
        QString("When your computer is online, %1 can automatically check for "
                "important updates and install them using these settings.")
            .arg(Branding::os());
    if (UpdateSettings::hasYay()) {
        introduction += " AUR packages are never installed automatically, "
                        "because anyone can publish them.";
    }
    column->addWidget(Win7::wrappedLabel(introduction));

    // Important updates: the shield, the four modes, and the schedule
    column->addSpacing(10);
    addSectionTitle(column, "Important updates");
    column->addSpacing(4);

    auto *modeRow = new QHBoxLayout;
    modeRow->setSpacing(12);
    m_shield = new QLabel;
    m_shield->setFixedSize(32, 32);
    modeRow->addWidget(m_shield, 0, Qt::AlignTop);

    auto *modeColumn = new QVBoxLayout;
    modeColumn->setSpacing(20);
    m_mode = new QComboBox;
    m_mode->addItem("Install updates automatically (recommended)");
    m_mode->addItem("Download updates but let me choose whether to install them");
    m_mode->addItem("Check for updates but let me choose whether to download and install them");
    m_mode->addItem("Never check for updates (not recommended)");
    m_mode->setCurrentIndex(int(m_loaded.mode));
    m_mode->setMinimumWidth(420);
    modeColumn->addWidget(m_mode, 0, Qt::AlignLeft);

    auto *scheduleRow = new QHBoxLayout;
    scheduleRow->setSpacing(6);
    m_scheduleLabel = new QLabel("Install new updates:");
    scheduleRow->addWidget(m_scheduleLabel);
    m_day = new QComboBox;
    m_day->addItem("Every day");
    const QStringList days = {"Sunday", "Monday", "Tuesday", "Wednesday",
                              "Thursday", "Friday", "Saturday"};
    for (const QString &day : days)
        m_day->addItem("Every " + day);
    m_day->setCurrentIndex(m_loaded.day);
    scheduleRow->addWidget(m_day);
    m_atLabel = new QLabel("at");
    scheduleRow->addWidget(m_atLabel);
    m_hour = new QComboBox;
    for (int hour = 0; hour < 24; ++hour)
        m_hour->addItem(QString("%1:00").arg(hour, 2, 10, QLatin1Char('0')));
    m_hour->setCurrentIndex(m_loaded.hour);
    scheduleRow->addWidget(m_hour);
    scheduleRow->addStretch(1);
    modeColumn->addLayout(scheduleRow);

    modeRow->addLayout(modeColumn, 1);
    column->addLayout(modeRow);
    connect(m_mode, &QComboBox::currentIndexChanged, this, &UpdateSettingsView::updateModeLook);

    // Win7's recommended updates will be Flatpak apps, which come with the
    // PackageKit back-end. Until then the section stays hidden
    const bool flatpakSupported = false;
    if (flatpakSupported && UpdateSettings::hasFlatpak()) {
        m_flatpak = addCheckSection(column, "Recommended updates",
            "Give me Flatpak app updates the same way I receive important updates");
        m_flatpak->setChecked(m_loaded.flatpak);
    }

    // Which updates to get comes before who may install them, as in Win7
    if (UpdateSettings::hasYay()) {
        m_aur = addCheckSection(column, "AUR updates",
            "Give me updates for AUR packages when I update " + Branding::os());
        m_aur->setChecked(m_loaded.aur);
    }

    m_allUsers = addCheckSection(column, "Who can install updates",
        "Allow all users to install updates on this computer");
    m_allUsers->setChecked(m_loaded.allUsers);

    m_notify = addCheckSection(column, "Software notifications",
        "Show me a notification when new updates are available");
    m_notify->setChecked(m_loaded.notify);

    // Linux Update replaces CachyOS's own notifications, so it offers to turn them off
    if (UpdateSettings::isCachyOs()) {
        auto *row = new QHBoxLayout;
        row->setContentsMargins(Indent, 6, 0, 0);
        m_cachy = new QCheckBox("Turn off CachyOS's own update and restart notifications");
        Aero::setPointSize(m_cachy, 9);
        m_cachy->setChecked(!m_loaded.cachyRebootHook && !m_loaded.cachyNotifier);
        row->addWidget(m_cachy);
        row->addStretch(1);
        column->addLayout(row);
    }

    column->addSpacing(16);
    column->addWidget(Win7::wrappedLabel(
        "Note: Automatic updates wait while the computer runs on battery, and when "
        "the Arch Linux news has something to read first."));

    // Win7's strip along the bottom of the window, whose buttons end where
    // the text above them does
    auto *footer = new QFrame;
    footer->setObjectName(QStringLiteral("luSettingsFooter"));
    footer->setStyleSheet(Aero::panelSheet(QStringLiteral("luSettingsFooter"),
                                           Aero::Palette::FooterSurface,
                                           Qt::TopEdge,
                                           Aero::Palette::FooterRule));
    auto *footerLayout = new QHBoxLayout(footer);
    footerLayout->setContentsMargins(0, 10, 0, 10);
    auto *buttonColumn = new QWidget;
    buttonColumn->setFixedWidth(ColumnWidth);
    footerLayout->addWidget(buttonColumn, 0, Qt::AlignHCenter);
    root->addWidget(footer);

    // OK carries the shield: saving these needs an administrator
    auto *buttons = new QHBoxLayout(buttonColumn);
    buttons->setContentsMargins(0, 0, 0, 0);
    buttons->setSpacing(8);
    buttons->addStretch(1);
    m_ok = new QPushButton("OK");
    m_ok->setIcon(Win7::uacShieldIcon());
    m_ok->setMinimumWidth(80);
    m_ok->setDefault(true);
    m_cancel = new QPushButton("Cancel");
    m_cancel->setMinimumWidth(80);
    buttons->addWidget(m_ok);
    buttons->addWidget(m_cancel);

    connect(m_ok, &QPushButton::clicked, this, &UpdateSettingsView::apply);
    connect(m_cancel, &QPushButton::clicked, this, &UpdateSettingsView::closed);

    updateModeLook();
}

UpdateSettings UpdateSettingsView::fromControls() const
{
    UpdateSettings settings = m_loaded;
    settings.mode = UpdateSettings::Mode(m_mode->currentIndex());
    settings.day = m_day->currentIndex();
    settings.hour = m_hour->currentIndex();
    if (m_flatpak)
        settings.flatpak = m_flatpak->isChecked();
    settings.allUsers = m_allUsers->isChecked();
    if (m_aur)
        settings.aur = m_aur->isChecked();
    settings.notify = m_notify->isChecked();
    if (m_cachy) {
        settings.cachyRebootHook = !m_cachy->isChecked();
        settings.cachyNotifier = !m_cachy->isChecked();
    }
    return settings;
}

void UpdateSettingsView::updateModeLook()
{
    const auto mode = UpdateSettings::Mode(m_mode->currentIndex());

    // Win7's shield: green when updates install by themselves, yellow when
    // they wait for the user, red when nobody looks for them
    QIcon icon;
    if (mode == UpdateSettings::Mode::Install)
        icon = Aero::themeIcon({"security-high", "emblem-default"});
    else if (mode == UpdateSettings::Mode::Never)
        icon = Aero::themeIcon({"security-low", "dialog-error"});
    else
        icon = Aero::themeIcon({"security-medium", "dialog-warning"});
    m_shield->setPixmap(icon.pixmap(32, 32));

    // The schedule only means something when updates install by themselves
    const bool scheduled = mode == UpdateSettings::Mode::Install;
    m_scheduleLabel->setEnabled(scheduled);
    m_day->setEnabled(scheduled);
    m_atLabel->setEnabled(scheduled);
    m_hour->setEnabled(scheduled);
}

void UpdateSettingsView::setBusy(bool busy)
{
    m_ok->setEnabled(!busy);
    m_cancel->setEnabled(!busy);
}

void UpdateSettingsView::apply()
{
    const UpdateSettings chosen = fromControls();

    if (!chosen.systemDiffers(m_loaded)) {
        chosen.saveUser();
        emit closed();
        return;
    }

    const QString helper = UpdateSettings::settingsHelper();
    if (!QFile::exists(helper)) {
        MessageBoxes::showError(this, Branding::brand("Linux Update"),
            "These settings can't be saved, because Linux Update's helper isn't installed.",
            "Install Explorer from its package to change them.");
        return;
    }

    // One password for everything that only root can write
    setBusy(true);
    QProcess *process = createPageProcess();
    process->setProcessChannelMode(QProcess::MergedChannels);
    // The user's part goes in only once the computer's went through, so a
    // closed password dialog changes nothing at all. Not up to the page, which
    // may be gone by then
    connect(process, &QProcess::finished, process,
            [chosen](int exitCode, QProcess::ExitStatus status) {
        if (status == QProcess::NormalExit && exitCode == 0)
            chosen.saveUser();
    });
    connect(process, &QProcess::finished, this,
            [this, process, chosen](int exitCode, QProcess::ExitStatus) {
        const QString output = QString::fromUtf8(process->readAll()).trimmed();
        setBusy(false);

        // 126: the password dialog was closed, so the page stays open
        if (exitCode == 126)
            return;
        if (exitCode != 0) {
            MessageBoxes::showError(this, Branding::brand("Linux Update"),
                "Your update settings couldn't be saved.", output);
            return;
        }
        m_loaded = chosen;
        emit closed();
    });
    QStringList arguments = {helper};
    arguments << chosen.systemArguments();
    process->start(QStringLiteral("pkexec"), arguments);
}

} // namespace ControlPanel
