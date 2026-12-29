#pragma once

#include <QIcon>
#include <QList>
#include <QString>
#include <QWidget>

// The bar along the bottom of a Win7 window, the same one under Explorer's
// files and the Control Panel's lists: a 48 pixel icon, the name in larger
// text, and what there is to say about it
//
// It only draws what it is given. DetailsPane knows what to say about files
class SummaryPane : public QWidget {
public:
    // Written as "Label:  value", or only the value when there is no label
    struct Property {
        QString label;
        QString value;
    };

    explicit SummaryPane(QWidget *parent = nullptr);

    // Only a count, such as "134 items", and perhaps something below it
    void showCount(const QIcon &icon, const QString &count,
                   const QList<Property> &below = {});

    // A name with properties beside it and on the line below
    void showItem(const QIcon &icon, const QString &name,
                  const QList<Property> &beside, const QList<Property> &below);

    // A name with columns of two beside it, filled downwards, the labels of a
    // column lined up at their colons
    void showColumns(const QIcon &icon, const QString &name,
                     const QList<Property> &properties);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QIcon m_icon;
    QString m_name;
    QList<Property> m_beside;
    QList<Property> m_below;
    QList<Property> m_columns;

    void describe();
};
