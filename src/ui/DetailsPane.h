#pragma once

#include "SummaryPane.h"

#include <QList>
#include <QModelIndex>

#include <KFileItem>

// Explorer's own use of the bar along the bottom, summarising the folder when
// nothing is selected and the selection when something is
class DetailsPane : public SummaryPane {
    Q_OBJECT

public:
    explicit DetailsPane(QWidget *parent = nullptr);

    // The free space line is empty for anything with no volume behind it
    void showFolderSummary(int itemCount, const QString &freeSpace = QString());
    void showSelection(const QList<KFileItem> &items);

    // This computer, for its own page with no drive selected
    void showComputer();

    // A drive model index, whose figures are model roles rather than anything
    // a file item reports
    void showDrive(const QModelIndex &index);
};
