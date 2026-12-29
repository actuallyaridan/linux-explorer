#include "DetailsPane.h"
#include "ComputerInfo.h"
#include "ComputerModel.h"
#include "FileNames.h"
#include "aero/icons.h"

#include <KIO/Global>

#include <QLocale>
#include <QSysInfo>

DetailsPane::DetailsPane(QWidget *parent)
    : SummaryPane(parent)
{
}

void DetailsPane::showFolderSummary(int itemCount, const QString &freeSpace)
{
    QString count;
    if (itemCount == 1)
        count = tr("1 item");
    else
        count = tr("%1 items").arg(itemCount);

    showCount(Aero::themeIcon({"folder"}), count, { { QString(), freeSpace } });
}

void DetailsPane::showComputer()
{
    QList<Property> properties = {
        { tr("Workgroup"), ComputerInfo::workgroup() }
    };

    const QString processor = ComputerInfo::processor();
    if (!processor.isEmpty())
        properties << Property{ tr("Processor"), processor };

    const int memory = ComputerInfo::installedMemoryGiB();
    if (memory > 0) {
        // Three digits in all, as Win7 writes sizes, so 8,00 but 16,0
        int decimals = 2;
        if (memory >= 100)
            decimals = 0;
        else if (memory >= 10)
            decimals = 1;
        const QString size = QLocale().toString(double(memory), 'f', decimals);
        properties << Property{ tr("Memory"), tr("%1 GB").arg(size) };
    }

    // Win7 writes computer names in capitals
    showColumns(Aero::themeIcon({"computer", "computer-laptop"}),
                QSysInfo::machineHostName().toUpper(), properties);
}

void DetailsPane::showDrive(const QModelIndex &index)
{
    if (!index.isValid())
        return;

    const QIcon icon = qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
    const QString name = index.data(Qt::DisplayRole).toString();

    QString type;
    if (index.data(ComputerModel::RemovableRole).toBool())
        type = tr("Removable Disk");
    else
        type = tr("Local Disk");

    QList<Property> beside;
    QList<Property> below = { { QString(), type } };
    if (index.data(ComputerModel::SizeKnownRole).toBool()) {
        const auto total = index.data(ComputerModel::TotalSizeRole).toULongLong();
        const auto available = index.data(ComputerModel::AvailableSizeRole).toULongLong();
        // Both figures, as Win7 reports a drive
        beside << Property{ tr("Total size"), KIO::convertSize(total) };
        below << Property{ tr("Space free"), KIO::convertSize(available) };
    }

    showItem(icon, name, beside, below);
}

void DetailsPane::showSelection(const QList<KFileItem> &items)
{
    if (items.isEmpty())
        return;

    if (items.size() == 1) {
        const KFileItem &item = items.first();

        QList<Property> beside;
        const QString modified =
            FileNames::timestampText(item.time(KFileItem::ModificationTime));
        if (!modified.isEmpty())
            beside << Property{ tr("Date modified"), modified };

        // A directory's size on disk is not the size of what it contains, so
        // Win7 shows only the type
        QList<Property> below = { { QString(), item.mimeComment() } };
        if (!item.isDir())
            below << Property{ tr("Size"), KIO::convertSize(item.size()) };

        showItem(QIcon::fromTheme(item.iconName()), item.text(), beside, below);
        return;
    }

    KIO::filesize_t total = 0;
    bool anyDirs = false;
    for (const KFileItem &item : items) {
        if (item.isDir())
            anyDirs = true;
        else
            total += item.size();
    }

    // With a folder in the selection the total covers only the files
    QString size = KIO::convertSize(total);
    if (anyDirs)
        size = tr("%1 (files only)").arg(size);

    showItem(Aero::themeIcon({"edit-select-all", "folder"}),
             tr("%1 items selected").arg(items.size()), {},
             { { tr("Size"), size } });
}
