#pragma once

#include <QObject>
#include <QString>

namespace ControlPanel {

// One Linux Update notification, under its own name and icon in Plasma's list
// instead of Explorer's. Sent over D-Bus and not with KNotification, as that
// can't take back a notification an earlier process sent, and yesterday's
// would pile up next to today's
class UpdateNotification : public QObject {
    Q_OBJECT

public:
    // Showing a notification replaces the last one of the same kind
    explicit UpdateNotification(const QString &kind, QObject *parent = nullptr);

    // False when there is nothing to show it, so clicked and closed never come
    bool show(const QString &title, const QString &text);

signals:
    void clicked();
    // Closed by the user or replaced. One that only timed out stays in the
    // list, where it can still be clicked
    void closed();

private slots:
    void onActionInvoked(uint id, const QString &action);
    void onNotificationClosed(uint id, uint reason);

private:
    QString m_kind;
    uint m_id = 0;
};

} // namespace ControlPanel
