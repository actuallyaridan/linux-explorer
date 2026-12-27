#include "ui/control/dialogs/RestartReminder.h"

#include "aero/icons.h"
#include "aero/palette.h"
#include "aero/taskdialog.h"
#include "aero/text.h"
#include "data/control/Branding.h"

#include <QApplication>
#include <QComboBox>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QFile>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QTimer>
#include <QVBoxLayout>

namespace ControlPanel {

namespace {

const QString FlagFile = QStringLiteral("/run/reboot-required");

// Win7's "Remind me in" choices
struct Delay {
    const char *text;
    int minutes;
};
const Delay Delays[] = {
    {"10 minutes", 10},
    {"1 hour", 60},
    {"4 hours", 240},
};
const int DelayCount = int(sizeof(Delays) / sizeof(Delays[0]));

const int DialogWidth = 400;

// One dialog at a time, whether a reminder or a click on the tray icon opened it
bool dialogOpen = false;

// When the dialog comes back after Postpone
QTimer *nextReminder()
{
    static QTimer *timer = nullptr;
    if (!timer) {
        timer = new QTimer(qApp);
        timer->setSingleShot(true);
        QObject::connect(timer, &QTimer::timeout, qApp, &showRestartReminder);
    }
    return timer;
}

} // namespace

void showRestartReminder()
{
    if (dialogOpen)
        return;
    nextReminder()->stop();

    // Restarted some other way in the meantime, or the file was removed
    if (!restartRequired())
        return;

    Aero::TaskDialog dialog(nullptr, Branding::brand("Linux Update"));
    dialog.setWindowIcon(Aero::themeIcon({"system-software-update", "system-reboot"}));
    // Win7's has a close button only
    dialog.setWindowFlags(Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint
                          | Qt::WindowCloseButtonHint);
    // The band and the body bring their own margins
    dialog.setContentMargins(QMargins(0, 0, 0, 10));
    dialog.contentLayout()->setSpacing(0);

    // Win7's warning band: the shield and the main instruction on yellow
    auto *band = new QWidget;
    band->setObjectName(QStringLiteral("restartBand"));
    band->setStyleSheet(QStringLiteral(
        "#restartBand { background: qlineargradient(x1:0, y1:0, x2:1, y2:0,"
        " stop:0 #F2B52A, stop:1 #FAD45E); border-bottom: 1px solid #D9A41F; }"));
    auto *bandLayout = new QHBoxLayout(band);
    bandLayout->setContentsMargins(12, 8, 16, 8);
    bandLayout->setSpacing(10);
    auto *shield = new QLabel;
    shield->setStyleSheet(QStringLiteral("background: transparent;"));
    const QIcon shieldIcon =
        Aero::themeIcon({"security-medium", "dialog-warning", "emblem-important"});
    shield->setPixmap(shieldIcon.pixmap(32, 32));
    bandLayout->addWidget(shield, 0, Qt::AlignTop);
    QLabel *instruction = Aero::label(
        "Restart your computer to finish installing important updates", 12, "#1E1E1E");
    instruction->setWordWrap(true);
    instruction->setStyleSheet(instruction->styleSheet() + "background: transparent;");
    bandLayout->addWidget(instruction, 1);
    // Wrapped labels make Qt guess the dialog too tall, and the extra height
    // went into the band. Each label gets its height for the width it really
    // has, and the band keeps the height it needs
    const int instructionWidth = DialogWidth - 12 - 32 - 10 - 16;
    instruction->setFixedHeight(instruction->heightForWidth(instructionWidth));
    band->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    dialog.contentLayout()->addWidget(band);

    // The body lines up with the instruction's text, not the shield
    auto *body = new QWidget;
    auto *bodyLayout = new QVBoxLayout(body);
    bodyLayout->setContentsMargins(54, 12, 16, 0);
    bodyLayout->setSpacing(12);
    QLabel *explanation = Aero::bodyLabel(
        QString("%1 can't update important files and services while the "
                "system is using them. Make sure to save your files before "
                "restarting.").arg(Branding::os()));
    explanation->setWordWrap(true);
    const int explanationWidth = DialogWidth - 54 - 16;
    explanation->setFixedHeight(explanation->heightForWidth(explanationWidth));
    bodyLayout->addWidget(explanation);

    // "Remind me in" sits at the right of the body
    auto *remindLayout = new QHBoxLayout;
    remindLayout->setSpacing(8);
    remindLayout->addStretch(1);
    remindLayout->addWidget(new QLabel("Remind me in:"));
    auto *delayBox = new QComboBox;
    delayBox->setMinimumWidth(170);
    for (const Delay &delay : Delays)
        delayBox->addItem(delay.text);
    QSettings settings;
    const int savedDelay = settings.value("LinuxUpdate/remindDelay", 0).toInt();
    delayBox->setCurrentIndex(qBound(0, savedDelay, DelayCount - 1));
    remindLayout->addWidget(delayBox);
    bodyLayout->addLayout(remindLayout);
    dialog.contentLayout()->addWidget(body);

    QPushButton *restartButton = dialog.addButton("Restart now");
    // Win7 picks Postpone, so Enter never restarts by accident
    QPushButton *postponeButton = dialog.addButton("Postpone");
    postponeButton->setDefault(true);
    postponeButton->setFocus();
    QObject::connect(restartButton, &QPushButton::clicked, &dialog, &QDialog::accept);
    QObject::connect(postponeButton, &QPushButton::clicked, &dialog, &QDialog::reject);

    dialog.lockSize(DialogWidth);
    // A window whose smallest and largest size are the same can't be resized,
    // so KWin leaves out the maximize button too
    dialog.setFixedSize(dialog.size());
    dialogOpen = true;
    const bool restartNow = dialog.exec() == QDialog::Accepted;
    dialogOpen = false;

    const int delayIndex = delayBox->currentIndex();
    settings.setValue("LinuxUpdate/remindDelay", delayIndex);

    // This program stays until the session ends. If it quit now, systemd would
    // start it again at once and the popup would be back
    if (restartNow)
        restartComputer();

    // Postpone, or the window was closed, which Win7 treats the same way. After
    // Restart now it is for a restart that was cancelled
    const int minutes = Delays[qBound(0, delayIndex, DelayCount - 1)].minutes;
    nextReminder()->start(minutes * 60 * 1000);
}

bool restartRequired()
{
    return QFile::exists(FlagFile);
}

void restartComputer()
{
    // KDE asks every open program to save first, then restarts
    QDBusMessage kde = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.Shutdown"), QStringLiteral("/Shutdown"),
        QStringLiteral("org.kde.Shutdown"), QStringLiteral("logoutAndReboot"));
    const QDBusMessage kdeReply =
        QDBusConnection::sessionBus().call(kde, QDBus::Block, 5000);
    if (kdeReply.type() != QDBusMessage::ErrorMessage)
        return;

    // Other desktops. true lets logind ask for a password if it needs one
    QDBusMessage logind = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.login1"),
        QStringLiteral("/org/freedesktop/login1"),
        QStringLiteral("org.freedesktop.login1.Manager"), QStringLiteral("Reboot"));
    logind << true;
    QDBusConnection::systemBus().call(logind, QDBus::Block, 5000);
}

} // namespace ControlPanel
