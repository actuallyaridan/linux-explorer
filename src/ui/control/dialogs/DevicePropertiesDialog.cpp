#include "ui/control/dialogs/DevicePropertiesDialog.h"
#include "ui/control/Commands.h"
#include "ui/control/IconHelper.h"

#include <QTabWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QLabel>
#include <QGroupBox>
#include <QPushButton>
#include <QDialogButtonBox>
#include <QTreeWidget>
#include <QHeaderView>
#include <QShowEvent>
#include "aero/palette.h"
#include "aero/artwork.h"

namespace ControlPanel {

namespace {

// Win7 group boxes on the property sheet: a light rounded frame with the title
// sitting just above the top-left of the border
const QString kGroupStyle =
    QStringLiteral("QGroupBox {"
                   "  border: 1px solid %1; border-radius: 3px;"
                   "  margin-top: 9px; background: transparent; }"
                   "QGroupBox::title {"
                   "  subcontrol-origin: margin; subcontrol-position: top left;"
                   "  left: 8px; padding: 0 3px; color: %2; }")
        .arg(QLatin1String(Aero::Palette::PaneRule),
             QLatin1String(Aero::Palette::Text));

QLabel *plain(const QString &text) {
    auto *label = new QLabel(text);
    label->setTextFormat(Qt::PlainText);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return label;
}

QString valueOr(const QString &value,
                const QString &fallback = QStringLiteral("Unavailable")) {
    const QString trimmed = value.trimmed();
    // "(Standard monitor types)" etc
    if (trimmed.isEmpty() || trimmed.startsWith('('))
        return fallback;
    return trimmed;
}

// What the status box and line say, which Windows fills in when all is well
QString statusText(const QString &status) {
    if (status.isEmpty())
        return QStringLiteral("This device is working properly.");
    return status;
}

// A grey "Name:" beside its value, on the next row of a property grid
void addPropertyRow(QGridLayout *grid, int &row, const QString &key,
                    const QString &value) {
    auto *keyLabel = new QLabel(key);
    keyLabel->setStyleSheet("color: #555555;");
    auto *valueLabel = plain(value);
    valueLabel->setWordWrap(true);
    grid->addWidget(keyLabel, row, 0, Qt::AlignTop | Qt::AlignLeft);
    // Aligned by the label itself, an alignment flag here making the grid give
    // a wrapped label the height of a single line and cut the rest off
    valueLabel->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    grid->addWidget(valueLabel, row, 1);
    ++row;
}

} // namespace

DevicePropertiesDialog::DevicePropertiesDialog(const ShellDevice &dev,
                                               QWidget *parent)
    : QDialog(parent), m_dev(dev) {
    setWindowTitle(dev.name + " Properties");
    setWindowFlags(Qt::Dialog | Qt::CustomizeWindowHint
                   | Qt::WindowTitleHint | Qt::WindowCloseButtonHint);
    // Grey dialog body; the tab pages themselves are white (set per-page)
    setStyleSheet(QStringLiteral("DevicePropertiesDialog { background: %1; }")
        .arg(QLatin1String(Aero::Palette::FooterSurface)));
    setFixedWidth(400);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(10, 10, 10, 8);
    layout->setSpacing(8);

    auto *tabs = new QTabWidget(this);
    tabs->addTab(buildGeneralTab(), "General");
    tabs->addTab(buildHardwareTab(), "Hardware");
    layout->addWidget(tabs, 1);

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel
        | QDialogButtonBox::Apply, this);
    if (auto *apply = buttons->button(QDialogButtonBox::Apply))
        // Nothing editable, mirroring the reference
        apply->setEnabled(false);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}

void DevicePropertiesDialog::showEvent(QShowEvent *e) {
    QDialog::showEvent(e);
    if (!m_sizeAdjusted) {
        m_sizeAdjusted = true;
        adjustSize();
        setFixedSize(size());
    }
}

QWidget *DevicePropertiesDialog::buildGeneralTab() {
    auto *widget = new QWidget;
    // ID-scoped: a declaration-only sheet would act as `* { ... }` and drag
    // the tab's tree/text scroll bars into non-native stylesheet rendering
    widget->setObjectName("devPropTab");
    widget->setStyleSheet(
        Aero::panelSheet(QStringLiteral("devPropTab"),
                         Aero::Palette::Surface));
    auto *column = new QVBoxLayout(widget);
    column->setContentsMargins(12, 12, 12, 12);
    column->setSpacing(10);

    // Device header (icon + name)
    auto *header = new QHBoxLayout;
    header->setSpacing(10);
    auto *icon = new QLabel;
    icon->setPixmap(resolveIcon(m_dev.iconName).pixmap(32, 32));
    icon->setFixedSize(36, 36);
    icon->setAlignment(Qt::AlignTop);
    header->addWidget(icon, 0, Qt::AlignTop);
    auto *nameLabel = plain(m_dev.name);
    nameLabel->setWordWrap(true);
    nameLabel->setAlignment(Qt::AlignVCenter);
    header->addWidget(nameLabel, 1);
    column->addLayout(header);

    // Device Information
    auto *infoBox = new QGroupBox("Device Information");
    infoBox->setStyleSheet(kGroupStyle);
    auto *grid = new QGridLayout(infoBox);
    grid->setContentsMargins(12, 12, 12, 12);
    grid->setHorizontalSpacing(14);
    grid->setVerticalSpacing(7);
    grid->setColumnStretch(1, 1);

    int row = 0;
    auto addRow = [&](const QString &key, const QString &value) {
        addPropertyRow(grid, row, key, value);
    };

    addRow("Manufacturer:", valueOr(m_dev.manufacturer));
    QString model = m_dev.model;
    if (model.isEmpty())
        model = m_dev.name;
    addRow("Model:",        valueOr(model));
    addRow("Model number:", valueOr(m_dev.modelNumber));
    addRow("Categories:",   valueOr(m_dev.category, QStringLiteral("Unknown")));
    addRow("Description:",  valueOr(m_dev.description));
    column->addWidget(infoBox);

    // Device Tasks
    auto *taskBox = new QGroupBox("Device Tasks");
    taskBox->setStyleSheet(kGroupStyle);
    auto *taskV = new QVBoxLayout(taskBox);
    taskV->setContentsMargins(12, 12, 12, 12);
    auto *taskText = new QLabel(
        "To view tasks for this device, right-click the icon "
        "for the device in Devices and Printers.");
    taskText->setWordWrap(true);
    taskV->addWidget(taskText);
    column->addWidget(taskBox, 1);

    column->addStretch();
    return widget;
}

QWidget *DevicePropertiesDialog::buildHardwareTab() {
    auto *widget = new QWidget;
    widget->setObjectName("devPropTab");
    widget->setStyleSheet(
        Aero::panelSheet(QStringLiteral("devPropTab"),
                         Aero::Palette::Surface));
    auto *column = new QVBoxLayout(widget);
    column->setContentsMargins(12, 12, 12, 12);
    column->setSpacing(8);

    // Header, mirroring the General tab
    auto *header = new QHBoxLayout;
    header->setSpacing(10);
    auto *icon = new QLabel;
    icon->setPixmap(resolveIcon(m_dev.iconName).pixmap(32, 32));
    icon->setFixedSize(36, 36);
    icon->setAlignment(Qt::AlignTop);
    header->addWidget(icon, 0, Qt::AlignTop);
    auto *nameLabel = plain(m_dev.name);
    nameLabel->setWordWrap(true);
    header->addWidget(nameLabel, 1);
    column->addLayout(header);

    column->addWidget(new QLabel("Device Functions:"));

    auto *tree = new QTreeWidget;
    tree->setColumnCount(2);
    tree->setHeaderLabels({"Name", "Type"});
    tree->setRootIsDecorated(false);
    tree->setSelectionMode(QAbstractItemView::SingleSelection);
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    tree->setFixedHeight(96);

    auto *fn = new QTreeWidgetItem(tree);
    fn->setIcon(0, resolveIcon(m_dev.iconName));
    fn->setText(0, m_dev.name);
    fn->setText(1, valueOr(m_dev.category, QStringLiteral("Device")));
    tree->setCurrentItem(fn);
    column->addWidget(tree);

    // Device Function Summary
    auto *summaryBox = new QGroupBox("Device Function Summary");
    summaryBox->setStyleSheet(kGroupStyle);
    auto *grid = new QGridLayout(summaryBox);
    grid->setContentsMargins(12, 12, 12, 12);
    grid->setHorizontalSpacing(14);
    grid->setVerticalSpacing(6);
    grid->setColumnStretch(1, 1);

    int row = 0;
    auto addRow = [&](const QString &key, const QString &value) {
        addPropertyRow(grid, row, key, value);
    };
    addRow("Manufacturer:",  valueOr(m_dev.manufacturer));
    addRow("Location:",      valueOr(m_dev.location, QStringLiteral("Unknown")));
    addRow("Device status:", statusText(m_dev.status));
    column->addWidget(summaryBox);

    auto *btnRow = new QHBoxLayout;
    btnRow->addStretch(1);
    auto *propsBtn = new QPushButton("Properties");
    // Win7 opens Device Manager's own sheet for the device here, and that
    // program has no way to be asked for one device, so it opens as a whole.
    // Print queues are not hardware and so are not in it
    propsBtn->setEnabled(!m_dev.isPrinter);
    connect(propsBtn, &QPushButton::clicked, this, [this] {
        launchDetached(this, kDeviceManagerCmd);
    });
    btnRow->addWidget(propsBtn);
    column->addLayout(btnRow);

    column->addStretch();
    return widget;
}

} // namespace ControlPanel
