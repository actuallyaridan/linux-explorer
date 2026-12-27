#include "ui/control/pages/FirewallPage.h"
#include "data/control/ConfFile.h"
#include "ui/control/IconHelper.h"
#include "ui/control/Win7Ui.h"
#include "ui/control/TaskLinks.h"
#include "data/control/Branding.h"

#include <QScrollArea>
#include <QLabel>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QGridLayout>
#include <QFrame>
#include <QFont>
#include <QFile>
#include <QHostInfo>
#include "aero/palette.h"

#include <initializer_list>

namespace ControlPanel {

using Win7::ClickableWidget;

// True when the machine has a default route (i.e. is on a network). Mirrors the
// Network and Sharing Center's reading of /proc/net/route: the default route is
// the row whose Destination column ("00000000") is all-zero
static bool hasDefaultRoute()
{
    QFile file(QStringLiteral("/proc/net/route"));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;
    const QString text = QString::fromUtf8(file.readAll());
    const QList<QStringView> lines = QStringView(text).split(u'\n');
    // Skip the header row
    for (int i = 1; i < lines.size(); ++i) {
        const QList<QStringView> cols = lines[i].split(u'\t', Qt::SkipEmptyParts);
        if (cols.size() >= 2 && cols[1].trimmed() == u"00000000")
            return true;
    }
    return false;
}

// Count the `### tuple` rule entries in a ufw user.rules file, one per rule
// the user has added, matching the rule count KDE's firewall module lists
static int countRules(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return 0;
    const QString text = QString::fromUtf8(file.readAll());
    // ufw marks every rule it saved with a tuple comment
    int count = 0;
    for (const QStringView &line : QStringView(text).split(u'\n')) {
        if (line.trimmed().startsWith(QLatin1String("### tuple ###")))
            ++count;
    }
    return count;
}

FirewallPage::FwInfo FirewallPage::gatherInfo()
{
    FwInfo fw;

    fw.enabled = readConfField(QStringLiteral("/etc/ufw/ufw.conf"),
                           QStringLiteral("ENABLED")).compare(
                               QStringLiteral("yes"), Qt::CaseInsensitive) == 0;
    fw.logLevel = readConfField(QStringLiteral("/etc/ufw/ufw.conf"),
                            QStringLiteral("LOGLEVEL"));

    fw.inputPolicy  = readConfField(QStringLiteral("/etc/default/ufw"),
                                QStringLiteral("DEFAULT_INPUT_POLICY")).toUpper();
    fw.outputPolicy = readConfField(QStringLiteral("/etc/default/ufw"),
                                QStringLiteral("DEFAULT_OUTPUT_POLICY")).toUpper();
    if (fw.inputPolicy.isEmpty())
        fw.inputPolicy = QStringLiteral("DROP");

    fw.ruleCount = countRules(QStringLiteral("/etc/ufw/user.rules"))
                 + countRules(QStringLiteral("/etc/ufw/user6.rules"));

    fw.netConnected = hasDefaultRoute();
    fw.networkName  = QStringLiteral("Network");

    return fw;
}

// Sidebar
QList<SidebarLink> FirewallPage::sidebarLinks()
{
    return {
        Nav::plain("Allow a program or feature through Linux Firewall"),
        Nav::shielded(Nav::plain("Change notification settings")),
        Nav::shielded(Nav::plain("Turn Linux Firewall on or off")),
        Nav::shielded(Nav::plain("Restore defaults")),
        Nav::shielded(Nav::plain("Advanced settings")),
        Nav::plain("Troubleshoot my network"),
    };
}

QList<SidebarLink> FirewallPage::sidebarSeeAlso()
{
    return {
        Nav::to("Action Center", PageId::ActionCenter),
        Nav::to("Network and Sharing Center", PageId::NetworkSharing),
    };
}

// Network-location panel
// Human-readable phrasing for the default-incoming-policy line, mirroring the
// way KDE's firewall module summarises DEFAULT_INPUT_POLICY
static QString incomingText(const QString &policy)
{
    if (policy == QLatin1String("ACCEPT"))
        return QStringLiteral("Allow all incoming connections");
    if (policy == QLatin1String("REJECT"))
        return QStringLiteral("Reject all connections to programs that are not "
                              "on the list of allowed programs");
    // DROP (the ufw default): silently dropped, matching Windows' "Block all"
    return QStringLiteral("Block all connections to programs that are not on "
                          "the list of allowed programs");
}

// Notification phrasing derived from ufw's LOGLEVEL ("off" disables logging)
static QString notifyText(const QString &logLevel)
{
    if (logLevel.compare(QLatin1String("off"), Qt::CaseInsensitive) == 0)
        return Branding::brand("Do not notify me when Linux Firewall blocks a "
                               "new program");
    return Branding::brand("Notify me when Linux Firewall blocks a new program");
}

// Measured on Win7's page
static const char *const PanelBorder = "#ABAFDA";
static const int PanelWidth = 580;
static const int HeaderHeight = 30;
static const int AccentWidth = 20;
static const int TextInset = 5;
static const int ValueColumn = 287;

static QLabel *iconLabel(std::initializer_list<const char *> names, int size)
{
    auto *label = new QLabel;
    label->setFixedSize(size, size);
    label->setPixmap(Aero::themeIcon(names).pixmap(size, size));
    label->setStyleSheet("background: transparent;");
    return label;
}

QWidget *FirewallPage::buildLocationPanel(Location location, bool connected,
                                          bool expanded, const FwInfo &info)
{
    QString title = QStringLiteral("Public networks");
    QString caption = QStringLiteral("Networks in public places such as airports "
                                     "or coffee shops");
    QString activeCaption = QStringLiteral("Active public networks:");
    if (location == Location::Private) {
        title = QStringLiteral("Home or work (private) networks");
        caption = QStringLiteral("Networks at home or work where you know and trust "
                                 "the people and devices on the network");
        activeCaption = QStringLiteral("Active home or work (private) networks:");
    }

    auto *panel = new QFrame;
    panel->setObjectName("fwPanel");
    panel->setFixedWidth(PanelWidth);
    panel->setStyleSheet(
        QStringLiteral("#fwPanel { background: %1; border: 1px solid %2; }")
            .arg(QLatin1String(Aero::Palette::Surface), QLatin1String(PanelBorder)));
    auto *panelV = new QVBoxLayout(panel);
    panelV->setContentsMargins(0, 0, 0, 0);
    panelV->setSpacing(0);

    // Header strip: accent bar, shield, title, connection and chevron. All of
    // it is clickable and toggles the body below
    auto *header = new ClickableWidget;
    header->setStyleSheet("background: transparent;");
    header->setCursor(Qt::PointingHandCursor);
    header->setFixedHeight(HeaderHeight);
    auto *headerH = new QHBoxLayout(header);
    headerH->setContentsMargins(0, 0, 2, 0);
    headerH->setSpacing(0);

    // Green while the firewall protects the computer and red when it is off
    auto *accent = new QFrame;
    accent->setFixedSize(AccentWidth, HeaderHeight);
    QString accentTop = QStringLiteral("#167614");
    QString accentBottom = QStringLiteral("#40B03C");
    if (!info.enabled) {
        accentTop = QStringLiteral("#9B0F0F");
        accentBottom = QStringLiteral("#D93A32");
    }
    accent->setStyleSheet(
        QStringLiteral("background: qlineargradient(x1:0, y1:0, x2:0, y2:1,"
                       " stop:0 %1, stop:1 %2); border: none;")
            .arg(accentTop, accentBottom));
    headerH->addWidget(accent);

    headerH->addSpacing(5);
    if (info.enabled)
        headerH->addWidget(iconLabel({"security-high"}, 24), 0, Qt::AlignVCenter);
    else
        headerH->addWidget(iconLabel({"security-low"}, 24), 0, Qt::AlignVCenter);

    headerH->addSpacing(6);
    headerH->addWidget(Aero::label(title, 12, Aero::Palette::HeadingText),
                       0, Qt::AlignVCenter);
    headerH->addStretch(1);

    QString connection = QStringLiteral("Not Connected");
    if (connected)
        connection = QStringLiteral("Connected");
    headerH->addWidget(Aero::label(connection, 12, Aero::Palette::HeadingText),
                       0, Qt::AlignVCenter);

    // The whole header strip takes the click, so the chevron lets it through
    auto *chevron = new Aero::ChevronButton;
    chevron->setGrey();
    chevron->setAttribute(Qt::WA_TransparentForMouseEvents);
    headerH->addSpacing(6);
    headerH->addWidget(chevron, 0, Qt::AlignVCenter);
    panelV->addWidget(header);

    // Built even when collapsed, so a click only has to show it. It has no
    // side margins, as the lines across it reach the panel's border
    auto *body = new QWidget;
    body->setStyleSheet("background: transparent;");
    auto *bodyV = new QVBoxLayout(body);
    bodyV->setContentsMargins(0, 0, 0, 7);
    bodyV->setSpacing(0);

    bodyV->addWidget(Aero::hairline(PanelBorder));
    // One line has the height it has in Win7, and a longer one still fits
    QLabel *captionLabel = Win7::wrappedLabel(caption);
    captionLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    captionLabel->setContentsMargins(TextInset, 9, TextInset, 10);
    bodyV->addWidget(captionLabel);
    bodyV->addWidget(Aero::hairline(PanelBorder));
    bodyV->addSpacing(11);

    auto *grid = new QGridLayout;
    grid->setContentsMargins(TextInset, 0, 0, 0);
    grid->setHorizontalSpacing(0);
    grid->setVerticalSpacing(8);
    grid->setColumnMinimumWidth(0, ValueColumn - TextInset);
    grid->setColumnStretch(1, 1);

    int gridRow = 0;
    QString state = QStringLiteral("Off");
    if (info.enabled)
        state = QStringLiteral("On");
    grid->addWidget(Win7::wrappedLabel(Branding::brand("Linux Firewall state:")),
                    gridRow, 0);
    grid->addWidget(Win7::wrappedLabel(state), gridRow, 1);
    ++gridRow;

    grid->addWidget(Win7::wrappedLabel("Incoming connections:"), gridRow, 0);
    grid->addWidget(Win7::wrappedLabel(incomingText(info.inputPolicy)), gridRow, 1);
    ++gridRow;

    grid->addWidget(Win7::wrappedLabel(activeCaption), gridRow, 0);
    if (connected) {
        // The network's icon, with its name a little lower as in Win7
        auto *cell = new QWidget;
        cell->setStyleSheet("background: transparent;");
        auto *row = new QHBoxLayout(cell);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(12);
        QLabel *icon = nullptr;
        if (location == Location::Private)
            icon = iconLabel({"network-type-home", "network-workgroup"}, 16);
        else
            icon = iconLabel({"network-type-public", "network-workgroup"}, 16);
        row->addWidget(icon, 0, Qt::AlignTop);
        QLabel *name = Aero::label(info.networkName);
        name->setContentsMargins(0, 4, 0, 4);
        row->addWidget(name);
        row->addStretch(1);
        grid->addWidget(cell, gridRow, 1);
    } else {
        grid->addWidget(Win7::wrappedLabel("None"), gridRow, 1);
    }
    ++gridRow;

    grid->addWidget(Win7::wrappedLabel("Notification state:"), gridRow, 0);
    grid->addWidget(Win7::wrappedLabel(notifyText(info.logLevel)), gridRow, 1);

    bodyV->addLayout(grid);
    panelV->addWidget(body);

    auto applyState = [body, chevron](bool open) {
        body->setVisible(open);
        chevron->setChecked(open);
    };
    applyState(expanded);

    // The mutable lambda is stored in header->onClick, so its captured `open`
    // copy persists between clicks and tracks the open/closed state
    header->onClick = [applyState, open = expanded]() mutable {
        open = !open;
        applyState(open);
    };

    return panel;
}

// Page
FirewallPage::FirewallPage(QScrollArea *sidebar, QWidget *parent)
    : QWidget(parent)
{
    const FwInfo info = gatherInfo();

    // Windows 7 lays the content out at a fixed width and leaves the rest of
    // the window blank on the right. The 28 is the scaffold's own side margin
    auto *contentV = Win7::pageScaffold(this, sidebar, /*bottomMargin=*/20,
                                        /*fixedWidth=*/PanelWidth + 2 * 28);
    new Win7::CornerHelpIcon(contentV);

    contentV->addWidget(
        Win7::pageTitle(Branding::brand(
            "Help protect your computer with Linux Firewall")));
    contentV->addSpacing(12);

    contentV->addWidget(Win7::wrappedLabel(Branding::brand(
        "Linux Firewall can help prevent hackers or malicious software from "
        "gaining access to your computer through the Internet or a network.")));

    auto addHelpLink = [&](const QString &text) {
        QLabel *link = taskLink(text);
        // On one line. A wrapping label beside no other widget settles for
        // less width than its text needs, which cut the end of it off
        link->setWordWrap(false);
        contentV->addSpacing(6);
        contentV->addWidget(link, 0, Qt::AlignLeft);
    };
    addHelpLink("How does a firewall help protect my computer?");
    addHelpLink("What are network locations?");
    contentV->addSpacing(6);

    // ufw has one set of rules for every network, so both panels show the same
    // state. It doesn't sort networks into private and public ones either, and
    // Windows treats a network it knows nothing about as public
    contentV->addWidget(buildLocationPanel(Location::Private, /*connected=*/false,
                                           /*expanded=*/false, info));
    contentV->addSpacing(7);
    contentV->addWidget(buildLocationPanel(Location::Public, info.netConnected,
                                           /*expanded=*/true, info));

    contentV->addStretch(1);
}

} // namespace ControlPanel
