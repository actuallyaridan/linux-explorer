#include "ui/control/pages/DevicesAndPrintersPage.h"
#include "SummaryPane.h"
#include "ui/control/dialogs/DevicePropertiesDialog.h"
#include "ui/control/IconHelper.h"
#include "ui/control/Commands.h"
#include "ui/control/Win7Ui.h"

#include "model/control/SysfsScanner.h"
#include "model/control/DeviceUtils.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QFrame>
#include <QListWidget>
#include <QListWidgetItem>
#include <QApplication>
#include <QPainter>
#include <QScrollArea>
#include <QStyledItemDelegate>
#include <QTextLayout>
#include <QSysInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QDesktopServices>
#include <QUrl>
#include "Assets.h"
#include "aero/artwork.h"
#include "aero/buttons.h"
#include "aero/listview.h"
#include "aero/palette.h"
#include "aero/text.h"

namespace ControlPanel {

namespace {

// Win7 fixes this folder at large icons, two lines of name under each
constexpr int kTileIcon = 96;
constexpr int kTileWidth = 110;
constexpr int kTilePadding = 3;
constexpr int kTileTextGap = 2;
constexpr int kNameLines = 2;
// The green tick on the default printer
constexpr int kTickSize = 24;

// Index into m_devices/m_printers
constexpr int kRoleIndex   = Qt::UserRole;
// Bool: is this a printer tile?
constexpr int kRolePrinter = Qt::UserRole + 1;
// Bool: is this the default printer?
constexpr int kRoleDefault = Qt::UserRole + 2;

// Source scanner category -> {Win7 category label, icon}. The order here is the
// order tiles appear under "Devices". Only these categories surface in the
// Devices and Printers folder, internal parts (CPUs, controllers, disks…) do
// not, matching Windows
const QVector<QPair<QString, QPair<QString, QString>>> kDeviceCatOrder = {
    { "Monitors",                        { "Monitor",         "video-display" } },
    { "Mice and other pointing devices", { "Mouse",           "input-mouse" } },
    { "Keyboards",                       { "Keyboard",        "input-keyboard" } },
    { "Portable Devices",                { "Portable Device", "smartphone" } },
    { "Universal Serial Bus devices",    { "USB device",      "drive-removable-media-usb" } },
    { "Game controllers",                { "Game controller", "input-gaming" } },
};

QSize tileSize(const QFontMetrics &metrics) {
    const int textHeight = metrics.lineSpacing() * kNameLines;
    const int height =
        kTilePadding * 2 + kTileIcon + kTileTextGap + textHeight;
    return QSize(kTileWidth, height);
}

// A device's name centred under its icon, the last line cut short with an
// ellipsis when the name needs more lines than there are
void paintName(QPainter *painter, const QRect &area, const QString &name) {
    const QFontMetrics metrics = painter->fontMetrics();

    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    QTextLayout layout(name, painter->font());
    layout.setTextOption(option);
    layout.beginLayout();
    int y = area.top();
    for (int i = 0; i < kNameLines; ++i) {
        QTextLine line = layout.createLine();
        if (!line.isValid())
            break;
        line.setLineWidth(area.width());

        QString text;
        if (i == kNameLines - 1) {
            const QString rest = name.mid(line.textStart());
            text = metrics.elidedText(rest, Qt::ElideRight, area.width());
        } else {
            text = name.mid(line.textStart(), line.textLength()).trimmed();
        }

        const QRect lineRect(area.left(), y, area.width(), metrics.height());
        painter->drawText(lineRect, Qt::AlignHCenter | Qt::AlignTop, text);
        y += metrics.lineSpacing();
    }
    layout.endLayout();
}

// One device: a large icon with its name below. The style draws the highlight,
// so it matches the selection everywhere else in Explorer
class TileDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &option,
                   const QModelIndex &) const override {
        return tileSize(option.fontMetrics);
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override {
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        const QIcon icon = opt.icon;
        const QString name = opt.text;

        opt.text.clear();
        opt.icon = QIcon();
        opt.features &= ~QStyleOptionViewItem::HasDecoration;
        QStyle *style = QApplication::style();
        if (opt.widget)
            style = opt.widget->style();
        style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, opt.widget);

        const QRect body = option.rect.adjusted(kTilePadding, kTilePadding,
                                                -kTilePadding, -kTilePadding);
        const QRect iconRect(body.left() + (body.width() - kTileIcon) / 2,
                             body.top(), kTileIcon, kTileIcon);
        icon.paint(painter, iconRect);

        if (index.data(kRoleDefault).toBool()) {
            const QRect tickRect(iconRect.left(),
                                 iconRect.bottom() + 1 - kTickSize,
                                 kTickSize, kTickSize);
            resolveIcon("emblem-default").paint(painter, tickRect);
        }

        painter->save();
        painter->setFont(opt.font);
        painter->setPen(Aero::Palette::rgb(Aero::Palette::Text));
        const QRect nameRect =
            body.adjusted(0, kTileIcon + kTileTextGap, 0, 0);
        paintName(painter, nameRect, name);
        painter->restore();
    }
};

// One group's tiles. The page scrolls as a whole, so the list is always as tall
// as its rows need and never scrolls by itself
class TileList : public QListWidget {
public:
    TileList() {
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    }

    QSize sizeHint() const override {
        const QSize cell = gridSize();
        const int perRow = qMax(1, viewport()->width() / cell.width());
        // Rounded up, so a part filled last row still counts
        const int rows = (count() + perRow - 1) / perRow;
        return QSize(cell.width(), rows * cell.height());
    }

protected:
    void resizeEvent(QResizeEvent *event) override {
        QListWidget::resizeEvent(event);
        updateGeometry();
    }
};

// A plain command on the bar, with the pill behind it on hover
Aero::MenuButton *commandButton(const QString &text) {
    auto *button = new Aero::MenuButton(text);
    button->setShowArrow(false);
    button->setPopupMode(QToolButton::DelayedPopup);
    return button;
}

// The folder's own icon in the details pane, a camera in front of a printer
QIcon folderIcon() {
    constexpr int kSize = 128;
    constexpr int kCamera = 76;
    QPixmap pixmap(kSize, kSize);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    resolveIcon("printer").paint(&painter, QRect(0, 0, kSize, kSize));
    const int corner = kSize - kCamera;
    resolveIcon("camera-photo").paint(&painter,
                                      QRect(corner, corner, kCamera, kCamera));
    return QIcon(pixmap);
}

} // namespace

DevicesAndPrintersPage::ScanResult DevicesAndPrintersPage::runScan() {
    ScanResult r;
    r.hostName = QSysInfo::machineHostName().toUpper();
    if (r.hostName.isEmpty())
        r.hostName = QStringLiteral("LOCALHOST");
    r.categories = scanDevices();
    r.printers   = scanPrinters();
    return r;
}

DevicesAndPrintersPage::DevicesAndPrintersPage(QWidget *parent)
    : QWidget(parent) {
    // ID-scoped: a declaration-only sheet would act as `* { ... }` and drag
    // the icon lists' scroll bars into non-native stylesheet rendering
    setObjectName("dpPage");
    setStyleSheet(
        Aero::panelSheet(QStringLiteral("dpPage"),
                         Aero::Palette::Surface));

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Command bar (the shared ribbon strip)
    QHBoxLayout *cmdLayout = nullptr;
    auto *cmdBar = Win7::commandBar(&cmdLayout);
    cmdLayout->setContentsMargins(9, 0, 12, 0);
    cmdLayout->setSpacing(12);
    auto *addDevice = commandButton("Add a device");
    auto *addPrinter = commandButton("Add a printer");
    connect(addDevice, &QToolButton::clicked,
            this, &DevicesAndPrintersPage::launchAddDevice);
    connect(addPrinter, &QToolButton::clicked,
            this, &DevicesAndPrintersPage::launchAddPrinter);
    cmdLayout->addWidget(addDevice);
    cmdLayout->addWidget(addPrinter);
    cmdLayout->addStretch(1);
    Win7::addCommandBarIcons(cmdLayout);
    root->addWidget(cmdBar);

    // Grouped icon view, both groups in one scrolling page
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setObjectName("dpScroll");
    scroll->setStyleSheet(
        Aero::panelSheet(QStringLiteral("dpScroll"),
                         Aero::Palette::Surface));

    auto *content = new QWidget;
    content->setObjectName("dpContent");
    content->setStyleSheet(
        Aero::panelSheet(QStringLiteral("dpContent"),
                         Aero::Palette::Surface));
    auto *contentV = new QVBoxLayout(content);
    contentV->setContentsMargins(6, 8, 8, 8);
    contentV->setSpacing(4);

    m_statusLabel = new QLabel("Scanning for devices…");
    m_statusLabel->setStyleSheet("color: #666666; background: transparent;");
    m_statusLabel->setAlignment(Qt::AlignCenter);
    m_statusLabel->setWordWrap(true);
    contentV->addWidget(m_statusLabel);

    m_deviceGroup = addGroup(contentV);
    m_printerGroup = addGroup(contentV);
    contentV->addStretch(1);
    Aero::deselectOnEmptyClick(content, { m_deviceGroup.list, m_printerGroup.list });

    scroll->setWidget(content);
    root->addWidget(scroll, 1);

    // Details pane: Explorer's, as Win7 puts under this folder too
    m_details = new SummaryPane;
    root->addWidget(m_details);

    // Selection in one list clears the other, so there is a single global
    // selection driving one details pane
    QListWidget *devices = m_deviceGroup.list;
    QListWidget *printers = m_printerGroup.list;
    connect(devices, &QListWidget::itemSelectionChanged, this,
            [this, devices, printers] { onSelection(devices, printers); });
    connect(printers, &QListWidget::itemSelectionChanged, this,
            [this, devices, printers] { onSelection(printers, devices); });

    auto openFromItem = [this](QListWidgetItem *item) {
        const ShellDevice *device = shellDeviceFor(item);
        if (device) {
            DevicePropertiesDialog dlg(*device, this);
            dlg.exec();
        }
    };
    // Covers the double click as well as Enter
    connect(devices, &QListWidget::itemActivated, this, openFromItem);
    connect(printers, &QListWidget::itemActivated, this, openFromItem);

    updateDetails(nullptr);

    // The window asks for Device Manager before coming here, so this is only
    // reached by a page opened at startup or gone back to
    if (!deviceManagerInstalled()) {
        m_statusLabel->setText(kDeviceManagerNeeded + QLatin1Char(' ')
                               + kDeviceManagerHint);
        return;
    }

    // Kick off the background scan
    Win7::runAsync(this, &DevicesAndPrintersPage::runScan,
                   [this](const ScanResult &result) { populate(result); });
}

DevicesAndPrintersPage::Group DevicesAndPrintersPage::addGroup(QVBoxLayout *layout) {
    Group group;

    // The whole heading folds the group, as in Win7
    group.heading = new Win7::ClickableWidget;
    auto *row = new QHBoxLayout(group.heading);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(6);
    auto *arrow = new QLabel;
    arrow->setPixmap(QPixmap(QLatin1String(Explorer::Art::BranchOpen)));
    row->addWidget(arrow, 0, Qt::AlignVCenter);
    group.title = Aero::label(QString(), 11, Aero::Palette::CrumbHover);
    row->addWidget(group.title, 0, Qt::AlignVCenter);
    row->addWidget(Aero::hairline(), 1, Qt::AlignVCenter);
    layout->addWidget(group.heading);

    auto *list = new TileList;
    list->setViewMode(QListView::IconMode);
    list->setFlow(QListView::LeftToRight);
    list->setWrapping(true);
    list->setResizeMode(QListView::Adjust);
    list->setMovement(QListView::Static);
    list->setUniformItemSizes(true);
    list->setFrameShape(QFrame::NoFrame);
    list->setSelectionMode(QAbstractItemView::SingleSelection);
    list->setItemDelegate(new TileDelegate(list));
    Aero::setPointSize(list, 9);
    // White on a dark desktop too, like the page around it, and through the
    // palette since a stylesheet would replace the native highlight
    QPalette palette = list->palette();
    palette.setColor(QPalette::Base, Aero::Palette::rgb(Aero::Palette::Surface));
    list->setPalette(palette);
    list->setGridSize(tileSize(QFontMetrics(list->font())));
    group.list = list;

    // Indented past the heading's arrow
    auto *indent = new QHBoxLayout;
    indent->setContentsMargins(8, 0, 0, 0);
    indent->addWidget(list);
    layout->addLayout(indent);

    group.heading->onClick = [arrow, list] {
        const bool open = list->isHidden();
        list->setVisible(open);
        if (open)
            arrow->setPixmap(QPixmap(QLatin1String(Explorer::Art::BranchOpen)));
        else
            arrow->setPixmap(QPixmap(QLatin1String(Explorer::Art::BranchClosed)));
    };

    // Until the scan has found something to put in it
    group.heading->hide();
    group.list->hide();
    return group;
}

void DevicesAndPrintersPage::populate(const ScanResult &result) {
    // Curate hardware into the "Devices" group
    m_devices.clear();

    // The computer itself is always the first device
    ShellDevice pc;
    pc.name = result.hostName;
    pc.iconName = "computer";
    pc.category = "Computer";
    QString vendor = readSysFile("/sys/class/dmi/id/sys_vendor");
    if (vendor.isEmpty())
        vendor = readSysFile("/sys/class/dmi/id/bios_vendor");
    pc.manufacturer = vendor;
    pc.model = readSysFile("/sys/class/dmi/id/product_name");
    pc.modelNumber = readSysFile("/sys/class/dmi/id/product_version");
    pc.status = "This device is working properly.";
    pc.isComputer = true;
    m_devices.append(pc);

    for (const auto &entry : kDeviceCatOrder) {
        const QString &srcName = entry.first;
        const QString &label   = entry.second.first;
        const QString &icon    = entry.second.second;
        for (const DeviceCategory &cat : result.categories) {
            if (cat.name != srcName)
                continue;
            for (const Device &dev : cat.devices) {
                ShellDevice sd;
                sd.name = dev.name;
                if (dev.iconName.isEmpty())
                    sd.iconName = icon;
                else
                    sd.iconName = dev.iconName;
                sd.category = label;
                sd.manufacturer = dev.manufacturer;
                sd.model = dev.name;
                sd.status = "This device is working properly.";
                sd.location = dev.location;
                m_devices.append(sd);
            }
        }
    }

    // Printers and faxes
    m_printers.clear();
    for (const Printer &p : result.printers) {
        ShellDevice sd;
        if (p.info.isEmpty())
            sd.name = p.name;
        else
            sd.name = p.info;
        sd.iconName = "printer";
        if (p.isFax)
            sd.category = "Fax";
        else if (p.isClass)
            sd.category = "Printer class";
        else
            sd.category = "Printer";
        // The make-and-model string leads with the manufacturer, e.g.
        // "HP LaserJet 4000 Foomatic/Postscript"
        sd.manufacturer = p.makeAndModel.section(' ', 0, 0);
        sd.model = p.makeAndModel;
        if (p.state.isEmpty())
            sd.status = QStringLiteral("Ready");
        else
            sd.status = p.state;
        sd.location = p.location;
        sd.isPrinter = true;
        sd.isDefaultPrinter = p.isDefault;
        m_printers.append(sd);
    }

    fillGroup(m_deviceGroup, "Devices", m_devices, false);
    fillGroup(m_printerGroup, "Printers and Faxes", m_printers, true);

    m_statusLabel->hide();
    updateDetails(nullptr);
}

void DevicesAndPrintersPage::fillGroup(const Group &group, const QString &title,
                                       const QVector<ShellDevice> &items,
                                       bool printers) {
    group.title->setText(QString("%1 (%2)").arg(title).arg(items.size()));
    group.list->clear();
    for (int i = 0; i < items.size(); ++i) {
        const ShellDevice &d = items[i];
        auto *item = new QListWidgetItem(resolveIcon(d.iconName), d.name,
                                         group.list);
        item->setToolTip(d.name);
        item->setData(kRoleIndex, i);
        item->setData(kRolePrinter, printers);
        item->setData(kRoleDefault, d.isDefaultPrinter);
    }
    group.list->updateGeometry();

    // Win7 shows no heading for a group with nothing in it
    group.heading->setVisible(!items.isEmpty());
    group.list->setVisible(!items.isEmpty());
}

void DevicesAndPrintersPage::onSelection(QListWidget *active, QListWidget *other) {
    // The other list has nothing selected either, only one of them ever does
    if (active->selectedItems().isEmpty()) {
        updateDetails(nullptr);
        return;
    }
    // Clear the sibling list without recursing back into this slot
    QSignalBlocker block(other);
    other->clearSelection();
    other->setCurrentItem(nullptr);

    QListWidgetItem *item = active->selectedItems().first();
    const ShellDevice *device = shellDeviceFor(item);
    if (device)
        updateDetails(device);
}

const ShellDevice *DevicesAndPrintersPage::shellDeviceFor(QListWidgetItem *item) const {
    const int index = item->data(kRoleIndex).toInt();
    const QVector<ShellDevice> *list = &m_devices;
    if (item->data(kRolePrinter).toBool())
        list = &m_printers;
    if (index < 0 || index >= list->size())
        return nullptr;
    return &list->at(index);
}

void DevicesAndPrintersPage::updateDetails(const ShellDevice *dev) {
    if (!dev) {
        const int total = m_devices.size() + m_printers.size();
        QString count;
        if (total == 1)
            count = QStringLiteral("1 item");
        else if (total > 1)
            count = QString("%1 items").arg(total);
        m_details->showCount(folderIcon(), count);
        return;
    }

    SummaryPane::Property first;
    if (dev->isPrinter) {
        first = { "Status", dev->status };
    } else {
        QString model;
        if (dev->model.isEmpty())
            model = dev->name;
        else
            model = dev->model;
        first = { "Model", model };
    }
    m_details->showItem(resolveIcon(dev->iconName), dev->name, {},
                        { first, { "Category", dev->category } });
}

void DevicesAndPrintersPage::launchAddPrinter() {
    // Prefer the desktop printer tool; fall back to CUPS' own web admin
    for (const char *tool : { "system-config-printer", "hp-setup" }) {
        if (!QStandardPaths::findExecutable(tool).isEmpty()) {
            QProcess::startDetached(tool, {});
            return;
        }
    }
    QDesktopServices::openUrl(QUrl("http://localhost:631/admin"));
}

void DevicesAndPrintersPage::launchAddDevice() {
    // The closest analogue to Windows' "Add a device" wizard is the desktop's
    // Bluetooth pairing assistant; fall back to a general Bluetooth manager
    for (const char *tool : { "bluedevil-wizard", "blueman-manager",
                              "bluetooth-sendto" }) {
        if (!QStandardPaths::findExecutable(tool).isEmpty()) {
            QProcess::startDetached(tool, {});
            return;
        }
    }
    // Reports "not installed"
    launchDetached(this, { "bluedevil-wizard" });
}

} // namespace ControlPanel
