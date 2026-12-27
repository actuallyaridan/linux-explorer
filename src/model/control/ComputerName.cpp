#include "model/control/ComputerName.h"

#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QHostInfo>
#include <QRegularExpression>
#include <QSysInfo>

namespace ControlPanel {

namespace ComputerName {

namespace {

QDBusMessage hostnamedCall(const QString &interface, const QString &method)
{
    return QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.hostname1"),
        QStringLiteral("/org/freedesktop/hostname1"), interface, method);
}

QString property(const QString &property)
{
    QDBusMessage message = hostnamedCall(
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    message << QStringLiteral("org.freedesktop.hostname1") << property;
    const QDBusMessage reply =
        QDBusConnection::systemBus().call(message, QDBus::Block, 1000);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
        return {};
    return reply.arguments().first().value<QDBusVariant>().variant().toString();
}

using Done = std::function<void(const QString &error, bool refused)>;

void set(const QString &method, const QString &value, QObject *context, Done done)
{
    QDBusMessage message =
        hostnamedCall(QStringLiteral("org.freedesktop.hostname1"), method);
    message << value << true;
    message.setInteractiveAuthorizationAllowed(true);
    // The answer comes after the password, which can take a while to type
    const int fiveMinutes = 5 * 60 * 1000;
    auto *watcher = new QDBusPendingCallWatcher(
        QDBusConnection::systemBus().asyncCall(message, fiveMinutes), context);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, context,
                     [watcher, done]() {
        const QDBusPendingReply<> reply = *watcher;
        watcher->deleteLater();
        if (!reply.isError()) {
            done(QString(), false);
            return;
        }
        const QDBusError error = reply.error();
        const bool refused = error.type() == QDBusError::AccessDenied
            || error.name() == QLatin1String(
                   "org.freedesktop.DBus.Error.InteractiveAuthorizationRequired");
        done(error.message(), refused);
    });
}

} // namespace

QString name()
{
    const QString kept = property(QStringLiteral("StaticHostname"));
    if (!kept.isEmpty())
        return kept;
    const QString current = QHostInfo::localHostName();
    if (!current.isEmpty())
        return current;
    return QSysInfo::machineHostName();
}

QString description()
{
    return property(QStringLiteral("PrettyHostname"));
}

bool isValid(const QString &name)
{
    // Parts of a name with dots each follow the same rule
    static const QRegularExpression rule(QStringLiteral(
        "\\A[A-Za-z0-9]([A-Za-z0-9-]*[A-Za-z0-9])?"
        "(\\.[A-Za-z0-9]([A-Za-z0-9-]*[A-Za-z0-9])?)*\\z"));
    // Linux allows no more
    return name.size() <= 64 && rule.match(name).hasMatch();
}

void change(const QString &newName, const QString &newDescription, QObject *context,
            Done done)
{
    const auto changeDescription = [newDescription, context, done]() {
        if (newDescription == description()) {
            done(QString(), false);
            return;
        }
        set(QStringLiteral("SetPrettyHostname"), newDescription, context, done);
    };

    if (newName == name()) {
        changeDescription();
        return;
    }
    // The name first, as its password covers the description too
    set(QStringLiteral("SetStaticHostname"), newName, context,
        [changeDescription, done](const QString &error, bool refused) {
        if (!error.isEmpty()) {
            done(error, refused);
            return;
        }
        changeDescription();
    });
}

} // namespace ComputerName

} // namespace ControlPanel
