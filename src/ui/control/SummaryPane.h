#pragma once

#include <QIcon>
#include <QList>
#include <QString>
#include <QWidget>

namespace ControlPanel {

// Win7's details pane as it is under the Control Panel's lists: a 48 pixel
// icon, the name in larger text, and what there is to say about it
class SummaryPane : public QWidget {
public:
    // Written as "Label:  value", or only the value when there is no label
    struct Property {
        QString label;
        QString value;
    };

    explicit SummaryPane(QWidget *parent = nullptr);

    // Only a count, such as "134 items"
    void showCount(const QIcon &icon, const QString &count);

    // A name with properties beside it and on the line below
    void showItem(const QIcon &icon, const QString &name,
                  const QList<Property> &beside, const QList<Property> &below);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QIcon m_icon;
    QString m_name;
    QList<Property> m_beside;
    QList<Property> m_below;
};

} // namespace ControlPanel
