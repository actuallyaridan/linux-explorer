#include "model/control/UpdateNotification.h"

#include "data/control/Branding.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QSettings>
#include <QStandardPaths>
#include <QVariantMap>

namespace ControlPanel {

namespace {

const QString Service = QStringLiteral("org.freedesktop.Notifications");
const QString Path = QStringLiteral("/org/freedesktop/Notifications");
const QString IconName = QStringLiteral("system-software-update");

// The reason D-Bus gives when a notification only timed out
const uint ReasonExpired = 1;

// Remembers the last notification of each kind until the user logs out
QString rememberedPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation)
        + QStringLiteral("/explorer-update-notifications.ini");
}

QDBusMessage call(const QString &method)
{
    return QDBusMessage::createMethodCall(Service, Path, Service, method);
}

} // namespace

UpdateNotification::UpdateNotification(const QString &kind, QObject *parent)
    : QObject(parent)
    , m_kind(kind)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(Service, Path, Service, QStringLiteral("ActionInvoked"),
                this, SLOT(onActionInvoked(uint,QString)));
    bus.connect(Service, Path, Service, QStringLiteral("NotificationClosed"),
                this, SLOT(onNotificationClosed(uint,uint)));
}

bool UpdateNotification::show(const QString &title, const QString &text)
{
    QDBusConnection bus = QDBusConnection::sessionBus();

    // Plasma counts from 1 again when it restarts, and an old number could
    // then be another program's. Its address on the bus tells the runs apart
    const QString owner = bus.interface()->serviceOwner(Service).value();
    QSettings remembered(rememberedPath(), QSettings::IniFormat);
    const uint previous = remembered.value(m_kind + "/id").toUInt();
    const bool sameRun = remembered.value(m_kind + "/owner").toString() == owner;
    if (previous != 0 && sameRun && !owner.isEmpty()) {
        QDBusMessage close = call(QStringLiteral("CloseNotification"));
        close << previous;
        bus.call(close);
    }

    const QString name = Branding::brand("Linux Update");
    const QStringList actions = {QStringLiteral("default"), "Open " + name};
    QVariantMap hints;
    hints[QStringLiteral("desktop-entry")] = QStringLiteral("linux-explorer-update");
    // The .desktop file always says Linux Update, whatever names the user chose
    hints[QStringLiteral("x-kde-display-appname")] = name;

    QDBusMessage notify = call(QStringLiteral("Notify"));
    notify << name << uint(0) << IconName << title << text << actions << hints << int(-1);
    const QDBusReply<uint> reply = bus.call(notify);
    if (!reply.isValid())
        return false;

    m_id = reply.value();
    remembered.setValue(m_kind + "/id", m_id);
    remembered.setValue(m_kind + "/owner", bus.interface()->serviceOwner(Service).value());
    return true;
}

void UpdateNotification::onActionInvoked(uint id, const QString &)
{
    if (id == m_id && m_id != 0)
        emit clicked();
}

void UpdateNotification::onNotificationClosed(uint id, uint reason)
{
    if (id != m_id || m_id == 0 || reason == ReasonExpired)
        return;
    m_id = 0;
    emit closed();
}

} // namespace ControlPanel
