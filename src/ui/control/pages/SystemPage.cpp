#include "ui/control/pages/SystemPage.h"
#include "ui/control/Commands.h"
#include "ui/control/IconHelper.h"
#include "ui/control/ScoreBadge.h"
#include "ui/control/Win7Ui.h"
#include "data/control/Branding.h"
#include "data/Settings.h"
#include "ui/control/dialogs/ComputerNameDialog.h"
#include "ui/control/dialogs/LinverConfigDialog.h"
#include "model/control/ComputerName.h"
#include "model/control/WeiBenchmark.h"

#include <QEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QRadialGradient>

#include <QScrollArea>
#include <QLabel>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QGridLayout>
#include <QFrame>
#include <QFont>
#include <QFile>
#include <QTextStream>
#include <QSysInfo>
#include <QCryptographicHash>
#include <QMessageAuthenticationCode>
#include <QtEndian>
#include <QHash>
#include <QRegularExpression>
#include <cmath>
#include <utility>
#include "aero/palette.h"

namespace ControlPanel {

// Data gathering
// Read a single `key=value` field out of /etc/os-release, stripping any quotes
static QString osReleaseField(const QString &key)
{
    QFile file(QStringLiteral("/etc/os-release"));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return QString();
    QTextStream in(&file);
    const QString prefix = key + QLatin1Char('=');
    while (!in.atEnd()) {
        const QString line = in.readLine();
        if (line.startsWith(prefix)) {
            QString val = line.mid(prefix.size()).trimmed();
            if (val.size() >= 2 && val.startsWith('"') && val.endsWith('"'))
                val = val.mid(1, val.size() - 2);
            return val;
        }
    }
    return QString();
}

// The developer org / copyright holder for a distro, keyed by /etc/os-release
// ID (or an ID_LIKE token). os-release has no universal vendor field, so this
// covers the common distributions; anything unknown falls back to the distro's
// own name at the call site
static QString vendorForId(const QString &id)
{
    static const QHash<QString, QString> vendors = {
        { QStringLiteral("cachyos"),    QStringLiteral("CachyOS") },
        { QStringLiteral("arch"),       QStringLiteral("Arch Linux") },
        { QStringLiteral("fedora"),     QStringLiteral("Fedora Project") },
        { QStringLiteral("ubuntu"),     QStringLiteral("Canonical Ltd.") },
        { QStringLiteral("kubuntu"),    QStringLiteral("Canonical Ltd.") },
        { QStringLiteral("debian"),     QStringLiteral("The Debian Project") },
        { QStringLiteral("linuxmint"),  QStringLiteral("The Linux Mint Team") },
        { QStringLiteral("manjaro"),    QStringLiteral("Manjaro Team") },
        { QStringLiteral("endeavouros"),QStringLiteral("EndeavourOS Team") },
        { QStringLiteral("opensuse"),           QStringLiteral("openSUSE Project") },
        { QStringLiteral("opensuse-leap"),      QStringLiteral("openSUSE Project") },
        { QStringLiteral("opensuse-tumbleweed"),QStringLiteral("openSUSE Project") },
        { QStringLiteral("pop"),        QStringLiteral("System76") },
        { QStringLiteral("gentoo"),     QStringLiteral("Gentoo Foundation") },
        { QStringLiteral("void"),       QStringLiteral("Void Linux") },
        { QStringLiteral("nixos"),      QStringLiteral("NixOS Contributors") },
        { QStringLiteral("rhel"),       QStringLiteral("Red Hat, Inc.") },
        { QStringLiteral("centos"),     QStringLiteral("The CentOS Project") },
        { QStringLiteral("rocky"),      QStringLiteral("Rocky Enterprise Software Foundation") },
        { QStringLiteral("almalinux"),  QStringLiteral("AlmaLinux OS Foundation") },
        { QStringLiteral("elementary"), QStringLiteral("elementary, Inc.") },
        { QStringLiteral("zorin"),      QStringLiteral("Zorin OS") },
    };
    return vendors.value(id);
}

// First matching field from /proc/cpuinfo (e.g. "model name")
//
// These /proc files report a size of 0, and QTextStream::readLine() treats a
// zero-length file as immediately at-EOF, so we must slurp the whole thing
// with readAll() (which reads until the device returns no more bytes) and split
// it ourselves
static QString cpuInfoField(const QString &key)
{
    QFile file(QStringLiteral("/proc/cpuinfo"));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return QString();
    const QString text = QString::fromUtf8(file.readAll());
    const QList<QStringView> lines = QStringView(text).split(u'\n');
    for (const QStringView &line : lines) {
        const int colon = line.indexOf(u':');
        if (colon < 0)
            continue;
        if (line.left(colon).trimmed() == key)
            return line.mid(colon + 1).trimmed().toString();
    }
    return QString();
}

// A number like Win7's, "12345-678-9012345-67890", which stays the same for as
// long as this installation does, and which no other has.
//
// It comes from the system's ID in /etc/machine-id, but isn't that ID: programs
// tell computers apart by it, so it shouldn't be in screenshots. A keyed hash,
// which is how systemd says to do it, can't be turned back into the ID
static QString productId()
{
    QByteArray machineId;
    for (const char *path : { "/etc/machine-id", "/var/lib/dbus/machine-id" }) {
        QFile file(QString::fromLatin1(path));
        if (file.open(QIODevice::ReadOnly))
            machineId = file.readAll().trimmed();
        if (!machineId.isEmpty())
            break;
    }
    if (machineId.isEmpty())
        machineId = QSysInfo::machineUniqueId();
    if (machineId.isEmpty())
        return QStringLiteral("Not available");

    // Changing this text would change everyone's number
    const QByteArray hash = QMessageAuthenticationCode::hash(
        QByteArrayLiteral("linux-explorer product id"), machineId,
        QCryptographicHash::Sha256);

    QStringList groups;
    int position = 0;
    for (const int digits : { 5, 3, 7, 5 }) {
        // Eight bytes for each group, of which it keeps the last digits
        const quint64 number = qFromBigEndian<quint64>(hash.constData() + position);
        position += int(sizeof(number));
        groups << QString::number(number).rightJustified(digits, QLatin1Char('0'))
                      .right(digits);
    }
    return groups.join(QLatin1Char('-'));
}

SystemPage::SysInfo SystemPage::gatherInfo()
{
    SysInfo s;

    // Edition
    s.edition = osReleaseField(QStringLiteral("PRETTY_NAME"));
    if (s.edition.isEmpty())
        s.edition = osReleaseField(QStringLiteral("NAME"));
    if (s.edition.isEmpty())
        s.edition = QSysInfo::prettyProductName();

    // The short name (no version) drives the badge's non-full-name case and the
    // branding dialog's dropdown label
    s.editionShort = osReleaseField(QStringLiteral("NAME"));
    if (s.editionShort.isEmpty())
        s.editionShort = s.edition;

    // Copyright holder / developer org: prefer os-release's own VENDOR_NAME,
    // then a curated ID (or ID_LIKE) lookup, then the distro name itself
    s.vendor = osReleaseField(QStringLiteral("VENDOR_NAME"));
    if (s.vendor.isEmpty())
        s.vendor = vendorForId(osReleaseField(QStringLiteral("ID")));
    if (s.vendor.isEmpty()) {
        const QStringList idLike =
            osReleaseField(QStringLiteral("ID_LIKE")).split(QLatin1Char(' '),
                                                            Qt::SkipEmptyParts);
        for (const QString &like : idLike) {
            s.vendor = vendorForId(like);
            if (!s.vendor.isEmpty())
                break;
        }
    }
    if (s.vendor.isEmpty())
        s.vendor = s.editionShort;

    s.kernel = QStringLiteral("%1 %2")
                   .arg(QSysInfo::kernelType().replace(0, 1,
                        QSysInfo::kernelType().left(1).toUpper()))
                   .arg(QSysInfo::kernelVersion());

    s.logoIcon = osReleaseField(QStringLiteral("LOGO"));

    // Processor
    s.processor = cpuInfoField(QStringLiteral("model name"));
    if (s.processor.isEmpty())
        s.processor = QStringLiteral("Unknown processor");

    // Prefer the advertised max frequency; fall back to the current clock
    double mhz = 0.0;
    QFile maxFreq(QStringLiteral(
        "/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_max_freq"));
    if (maxFreq.open(QIODevice::ReadOnly | QIODevice::Text)) {
        // KHz to MHz
        mhz = maxFreq.readAll().trimmed().toDouble() / 1000.0;
    }
    if (mhz <= 0.0)
        mhz = cpuInfoField(QStringLiteral("cpu MHz")).toDouble();
    if (mhz > 0.0)
        s.clock = QStringLiteral("%1 GHz").arg(mhz / 1000.0, 0, 'f', 2);

    // Memory
    QFile mem(QStringLiteral("/proc/meminfo"));
    if (mem.open(QIODevice::ReadOnly | QIODevice::Text)) {
        // Slurp with readAll() for the same zero-size /proc reason as above
        const QString text = QString::fromUtf8(mem.readAll());
        const QList<QStringView> lines = QStringView(text).split(u'\n');
        for (const QStringView &line : lines) {
            if (line.startsWith(QLatin1String("MemTotal:"))) {
                const double kb = line.toString()
                                      .split(QRegularExpression("\\s+"))
                                      .value(1).toDouble();
                // MemTotal is what the kernel can use; the physically installed
                // amount is a bit higher (firmware/kernel reserve some). Round
                // the usable figure up to the next even GiB to recover the
                // nominal installed capacity (e.g. 15.5 -> 16)
                const double usableGiB = kb / 1024.0 / 1024.0;
                int installedGiB = static_cast<int>(std::ceil(usableGiB));
                if (installedGiB % 2)
                    ++installedGiB;
                s.memory = QStringLiteral("%1 GB (%2 GB usable)")
                               .arg(installedGiB)
                               .arg(usableGiB, 0, 'f', 1);
                break;
            }
        }
    }

    // System type
    const QString arch = QSysInfo::currentCpuArchitecture();
    s.systemType = QStringLiteral("%1-bit Operating System (%2)")
                       .arg(QSysInfo::WordSize)
                       .arg(arch);

    // Identity
    s.hostName = ComputerName::name();
    s.description = ComputerName::description();

    s.productId = productId();

    return s;
}

// Clicking the "Rating" value navigates to the Linux Experience Index page;
// clicking the logo opens the Control Panel's settings, in the mode that has them
bool SystemPage::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::MouseButtonRelease) {
        auto *me = static_cast<QMouseEvent *>(event);
        if (me->button() == Qt::LeftButton) {
            if (m_rating && watched->parent() == m_rating) {
                emit performanceRequested();
                return true;
            }
            if (watched == m_logoLabel) {
                const SysInfo info = gatherInfo();
                LinverConfigDialog dlg(info.editionShort, this);
                if (dlg.exec() == QDialog::Accepted)
                    emit reloadNeeded();
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

// Sidebar
QList<SidebarLink> SystemPage::sidebarLinks()
{
    return {
        Nav::shielded(Nav::command("Device Manager", kDeviceManagerCmd)),
        Nav::shielded(Nav::applet("Remote settings", "remote")),
        Nav::shielded(Nav::applet("System protection", "protection")),
        // Everything that has no page here is in KDE's own settings
        Nav::shielded(Nav::command("Advanced system settings", { "systemsettings" })),
    };
}

QList<SidebarLink> SystemPage::sidebarSeeAlso()
{
    return {
        Nav::to("Action Center", PageId::ActionCenter),
        Nav::to("Linux Update", PageId::LinuxUpdate),
        Nav::to("Performance Information and Tools", PageId::Performance),
    };
}

// Layout, all measured on Win7's page
namespace {

const QMargins PageMargins(23, 18, 11, 20);
// What is in a section starts further in than its heading
const int Indent = 20;
// From there to the values, the same in every section
const int ValueColumn = 150;
const int RowHeight = 23;
// The System section is a little tighter
const int SystemRowHeight = 22;
const int RatingRowHeight = 31;
const int LogoSize = 132;
// Links on the right end short of the line above them
const int RightInset = 14;

// A value that can be selected and copied
QLabel *valueLabel(const QString &text)
{
    QLabel *label = Win7::wrappedLabel(text);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return label;
}

// Widgets side by side, as wide as they need to be
QWidget *sideBySide(const QList<QWidget *> &widgets, int spacing)
{
    auto *holder = new QWidget;
    holder->setStyleSheet("background: transparent;");
    auto *row = new QHBoxLayout(holder);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(spacing);
    for (QWidget *widget : widgets)
        row->addWidget(widget, 0, Qt::AlignVCenter);
    row->addStretch(1);
    return holder;
}

QGridLayout *sectionGrid()
{
    auto *grid = new QGridLayout;
    grid->setContentsMargins(Indent, 0, 0, 0);
    grid->setSpacing(0);
    grid->setColumnMinimumWidth(0, ValueColumn);
    grid->setColumnStretch(1, 1);
    return grid;
}

// Win7's logo at the given size, with its soft shadow to the lower right
QPixmap orbWithShadow(int size, qreal ratio)
{
    // The picture has a transparent edge around the orb
    const double orbPart = 0.862;
    const double edge = 0.045;
    const double picture = size / orbPart;
    const int shadowRoom = 8;

    QPixmap result(QSize(size + shadowRoom, size + shadowRoom) * ratio);
    result.setDevicePixelRatio(ratio);
    result.fill(Qt::transparent);
    QPainter painter(&result);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);

    const double radius = size / 2.0 + 5;
    const QPointF center(size / 2.0 + 3, size / 2.0 + 3);
    QRadialGradient shadow(center, radius);
    shadow.setColorAt(0.88, QColor(0, 0, 0, 0x70));
    shadow.setColorAt(1.00, QColor(0, 0, 0, 0x00));
    painter.setPen(Qt::NoPen);
    painter.setBrush(shadow);
    painter.drawEllipse(center, radius, radius);

    const QPixmap orb = Branding::windowsOrb(qRound(picture * ratio));
    painter.drawPixmap(QRectF(-picture * edge, -picture * edge, picture, picture),
                       orb, QRectF(orb.rect()));
    return result;
}

} // namespace

void SystemPage::addInfoRow(QGridLayout *grid, const QString &label, QWidget *value,
                            int height)
{
    const int row = grid->rowCount();
    grid->addWidget(Aero::label(label), row, 0, Qt::AlignLeft | Qt::AlignTop);
    grid->addWidget(value, row, 1, Qt::AlignTop);
    grid->setRowMinimumHeight(row, height);
}

// Page
SystemPage::SystemPage(QScrollArea *sidebar, QWidget *parent)
    : QWidget(parent)
{
    const SysInfo info = gatherInfo();

    auto *contentV = Win7::pageScaffold(this, sidebar);
    contentV->setContentsMargins(PageMargins);
    new Win7::CornerHelpIcon(contentV);

    contentV->addWidget(
        Win7::pageTitle("View basic information about your computer"));
    contentV->addSpacing(13);

    auto addHeading = [contentV](const QString &text, int spaceBelow) {
        QHBoxLayout *heading =
            Win7::sectionHeading(text, nullptr, nullptr, Aero::Palette::Text);
        heading->setSpacing(4);
        contentV->addLayout(heading);
        contentV->addSpacing(spaceBelow);
    };

    // Linux edition, with the logo on the right
    addHeading(Branding::brand("Linux edition"), 9);

    auto *editionRow = new QHBoxLayout;
    editionRow->setContentsMargins(Indent, 0, 0, 0);
    editionRow->setSpacing(0);

    // The edition's name, the copyright and the version, following the branding
    // choice: the real distro, or Windows 7
    auto *editionCol = new QVBoxLayout;
    editionCol->setSpacing(0);
    auto addEditionLine = [editionCol](const QString &text) {
        QLabel *line = Aero::label(text);
        line->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        line->setMinimumHeight(RowHeight);
        editionCol->addWidget(line);
    };
    addEditionLine(Branding::editionName(info.edition));
    addEditionLine(QStringLiteral("Copyright © %1 %2.  All rights reserved.")
                       .arg(Branding::copyrightYear())
                       .arg(Branding::copyrightHolder(info.vendor)));
    // Win7's service pack line, which for the real system is the kernel
    if (Branding::fakeBadgeActive())
        addEditionLine(QStringLiteral("Service Pack 1"));
    else
        addEditionLine(info.kernel);
    editionCol->addStretch(1);
    editionRow->addLayout(editionCol, 1);

    m_logoLabel = new QLabel;
    m_logoLabel->setStyleSheet("background: transparent;");
    m_logoLabel->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    // Its shadow falls outside
    m_logoLabel->setFixedSize(LogoSize + 8, LogoSize + 8);
    if (Branding::fakeBadgeActive()) {
        m_logoLabel->setPixmap(orbWithShadow(LogoSize, devicePixelRatioF()));
    } else {
        m_logoLabel->setPixmap(Aero::themeIcon({ info.logoIcon.toUtf8().constData(),
                                           "distributor-logo", "start-here",
                                           "computer", "preferences-system" })
                                   .pixmap(LogoSize, LogoSize));
    }
    // Only a button in Control Panel only mode. Otherwise its settings are in
    // Explorer's options, with the rest
    if (Settings::appMode() == Settings::AppMode::ControlPanelOnly) {
        m_logoLabel->setCursor(Qt::PointingHandCursor);
        m_logoLabel->setToolTip(QStringLiteral("Control Panel Settings"));
        m_logoLabel->installEventFilter(this);
    }
    // A little further down than the text
    auto *logoCol = new QVBoxLayout;
    logoCol->addSpacing(7);
    logoCol->addWidget(m_logoLabel);
    editionRow->addLayout(logoCol);
    editionRow->addSpacing(5);

    contentV->addLayout(editionRow);
    contentV->addSpacing(13);

    // System
    addHeading("System", 10);
    auto *sysGrid = sectionGrid();

    // The rating is the last Linux Experience Index, if there is one, and
    // always links to its page
    const WeiResult wei = WeiResult::load();
    QList<QWidget *> rating;
    if (wei.valid && wei.baseScore > 0.0) {
        auto *badge = new ScoreBadge(nullptr, ScoreBadge::Size::Small);
        badge->setText(QString::number(wei.baseScore, 'f', 1));
        rating << badge;
        rating << Win7::link(Branding::brand("Linux Experience Index"));
    } else {
        rating << Win7::link(Branding::brand("Linux Experience Index is not available"));
    }
    m_rating = sideBySide(rating, 3);
    for (QWidget *part : std::as_const(rating)) {
        part->setCursor(Qt::PointingHandCursor);
        part->installEventFilter(this);
    }
    addInfoRow(sysGrid, "Rating:", m_rating, RatingRowHeight);

    // One line, so the clock speed stays beside the name
    QLabel *processor = valueLabel(info.processor);
    processor->setWordWrap(false);
    addInfoRow(sysGrid, "Processor:",
               sideBySide({ processor, valueLabel(info.clock) }, 40), SystemRowHeight);
    addInfoRow(sysGrid, "Installed memory (RAM):", valueLabel(info.memory),
               SystemRowHeight);
    addInfoRow(sysGrid, "System type:", valueLabel(info.systemType), SystemRowHeight);
    addInfoRow(sysGrid, "Pen and Touch:",
               valueLabel("No Pen or Touch Input is available for this Display"),
               SystemRowHeight);
    contentV->addLayout(sysGrid);
    contentV->addSpacing(10);

    // Computer name, domain, and workgroup settings
    addHeading("Computer name, domain, and workgroup settings", 9);
    auto *nameGrid = sectionGrid();
    addInfoRow(nameGrid, "Computer name:", valueLabel(info.hostName), RowHeight);
    addInfoRow(nameGrid, "Full computer name:", valueLabel(info.hostName), RowHeight);
    addInfoRow(nameGrid, "Computer description:", valueLabel(info.description), RowHeight);
    addInfoRow(nameGrid, "Workgroup:", valueLabel("WORKGROUP"), RowHeight);

    // On the first row, at the right edge
    auto *shield = new QLabel;
    shield->setPixmap(Win7::uacShieldIcon().pixmap(16, 16));
    shield->setStyleSheet("background: transparent;");
    Aero::LinkLabel *changeLink = Win7::link("Change settings");
    connect(changeLink, &Aero::LinkLabel::clicked, this, [this]() {
        ComputerNameDialog dialog(this);
        if (dialog.exec() == QDialog::Accepted)
            emit reloadNeeded();
    }, Qt::QueuedConnection);
    QWidget *change = sideBySide({ shield, changeLink }, 0);
    change->layout()->setContentsMargins(0, 0, RightInset, 0);
    nameGrid->addWidget(change, 1, 2, Qt::AlignRight | Qt::AlignTop);
    contentV->addLayout(nameGrid);
    contentV->addSpacing(10);

    // Linux activation
    addHeading(Branding::brand("Linux activation"), 9);
    auto *activation = new QVBoxLayout;
    activation->setContentsMargins(Indent, 0, 0, 0);
    activation->setSpacing(0);
    QLabel *activated = Aero::label(Branding::brand("Linux is activated"));
    activated->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    activated->setMinimumHeight(RowHeight);
    activation->addWidget(activated);
    // The number follows its label here, instead of being in the column
    activation->addWidget(
        sideBySide({ Aero::label("Product ID:"), valueLabel(info.productId) }, 4));
    contentV->addLayout(activation);

    contentV->addStretch(1);
}

} // namespace ControlPanel
