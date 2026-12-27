#include "ui/control/pages/PerformancePage.h"
#include "ui/control/IconHelper.h"
#include "ui/control/ScoreBadge.h"
#include "ui/control/dialogs/AssessmentDialog.h"
#include "ui/control/Win7Ui.h"
#include "ui/control/TaskLinks.h"
#include "data/control/Branding.h"

#include <QScrollArea>
#include <QLabel>
#include <QPushButton>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QGridLayout>
#include <QFrame>
#include <QFont>
#include <QLocale>
#include <QEvent>

#include <initializer_list>

#include "aero/palette.h"
#include "aero/artwork.h"
#include "aero/icons.h"
#include "aero/text.h"

namespace ControlPanel {

namespace {

// The five WEI components, in canonical Windows order
struct Component { const char *name; const char *rated; };
const Component kComponents[5] = {
    { "Processor:",         "Calculations per second" },
    { "Memory (RAM):",      "Memory operations per second" },
    { "Graphics:",          "Desktop performance for Linux Aero" },
    { "Gaming graphics:",   "3D business and gaming graphics performance" },
    { "Primary hard disk:", "Disk data transfer rate" },
};

// The table's colours and measurements, taken from Win7's page
const char *const TableRule = "#CCCCCC";
const char *const ScorePanel = "#E4E7F2";
const int NameColumnWidth = 150;
const int RatedTextWidth = 200;
const int ScorePanelWidth = 140;
const int RowHeight = 25;
// The help links and the box below them start their text at the same place
const int LinkTextIndent = 62;

QLabel *iconLabel(std::initializer_list<const char *> names, int size)
{
    auto *label = new QLabel;
    label->setFixedSize(size, size);
    label->setPixmap(Aero::themeIcon(names).pixmap(size, size));
    label->setStyleSheet("background: transparent;");
    return label;
}

QFrame *tableRule(int height)
{
    auto *rule = new QFrame;
    rule->setFixedHeight(height);
    rule->setStyleSheet(QStringLiteral("QFrame { background: %1; border: none; }")
        .arg(QLatin1String(TableRule)));
    return rule;
}

// The lowest score, which decides the base score, gets the panel's colour
void styleSubscore(QLabel *label, const char *color, bool lowest)
{
    const QString background = lowest ? QString::fromLatin1(ScorePanel)
                                      : QStringLiteral("transparent");
    label->setStyleSheet(QStringLiteral("color: %1; background: %2;")
                             .arg(QLatin1String(color), background));
}

// A score with one decimal, always with a full stop whatever the locale
QString fmt1(double score)
{
    return QLocale::c().toString(score, 'f', 1);
}

} // namespace

QList<SidebarLink> PerformancePage::sidebarLinks()
{
    return {
        Nav::shielded(Nav::plain("Adjust visual effects")),
        Nav::plain("Adjust indexing options"),
        Nav::plain("Adjust power settings"),
        Nav::plain("Open disk cleanup"),
        Nav::plain("Advanced tools"),
    };
}

QList<SidebarLink> PerformancePage::sidebarSeeAlso()
{
    return { Nav::to("Action Center", PageId::ActionCenter) };
}

PerformancePage::PerformancePage(QScrollArea *sidebar, QWidget *parent)
    : QWidget(parent)
{
    m_bench = new WeiBenchmark(this);

    auto *contentV = Win7::pageScaffold(this, sidebar, /*bottomMargin=*/20,
                                 /*fixedWidth=*/-1, /*topMargin=*/16);

    auto linkStyle = QStringLiteral("QLabel { color: %1; background: transparent; }"
        "QLabel:hover { color: %2; }")
            .arg(QLatin1String(Aero::Palette::LinkText),
                 QLatin1String(Aero::Palette::LinkHover));

    new Win7::CornerHelpIcon(contentV);

    // Title + subtitle
    contentV->addWidget(Win7::pageTitle("Rate and improve your computer's performance"));
    contentV->addSpacing(12);

    contentV->addWidget(Aero::label(Branding::brand(
        "The Linux Experience Index assesses key system components on a scale "
        "of 1.0 to 9.9.")));
    contentV->addSpacing(14);

    // Yellow "not yet established" banner (unrated only)
    m_banner = new QFrame;
    m_banner->setObjectName("weiBanner");
    m_banner->setStyleSheet(
        "#weiBanner { background: #FCFCD7; border: 1px solid #DEDCA8; }");
    auto *bn = new QHBoxLayout(m_banner);
    bn->setContentsMargins(10, 5, 6, 5);
    bn->setSpacing(8);
    auto *bannerText = new QLabel(Branding::brand(
        "Your Linux Experience Index has not yet been established."));
    Aero::setPointSize(bannerText, 9);
    bannerText->setStyleSheet(QStringLiteral("color: %1; background: transparent;")
        .arg(QLatin1String(Aero::Palette::Text)));
    bn->addWidget(bannerText, 0, Qt::AlignVCenter);
    bn->addStretch(1);
    m_rateBtn = new QPushButton("Rate this computer");
    m_rateBtn->setIcon(Win7::uacShieldIcon());
    m_rateBtn->setCursor(Qt::PointingHandCursor);
    connect(m_rateBtn, &QPushButton::clicked, this, &PerformancePage::onRateClicked);
    bn->addWidget(m_rateBtn, 0, Qt::AlignVCenter);
    contentV->addWidget(m_banner);
    contentV->addSpacing(14);

    // Score table: one grid carries everything so rows line up. Columns:
    //   0 Component | 1 What is rated | 2 Subscore | 3 Base-score panel
    // The backgrounds are added before the cells, so they paint underneath
    // the transparent labels on top
    auto *table = new QGridLayout;
    table->setContentsMargins(0, 0, 0, 0);
    table->setSpacing(0);
    table->setColumnMinimumWidth(0, NameColumnWidth);
    table->setColumnStretch(1, 1);

    table->addWidget(tableRule(2), 0, 0, 1, 4);

    auto headerCell = [](const QString &text, Qt::Alignment align) {
        QLabel *label = Aero::label(text);
        label->setAlignment(align | Qt::AlignVCenter);
        return label;
    };
    // Only the first column's title is bold, as its names are
    QLabel *componentHeader = headerCell("Component", Qt::AlignLeft);
    Win7::setBold(componentHeader, true);
    table->addWidget(componentHeader, 1, 0);
    table->addWidget(headerCell("What is rated", Qt::AlignLeft), 1, 1);
    m_subHeader  = headerCell("Subscore",   Qt::AlignRight);
    m_baseHeader = headerCell("Base score", Qt::AlignHCenter);
    table->addWidget(m_subHeader,  1, 2);
    table->addWidget(m_baseHeader, 1, 3);
    table->setRowMinimumHeight(1, 29);

    table->addWidget(tableRule(1), 2, 0, 1, 4);

    // Behind the rows, grey on the left fading to white
    const int firstRow = 3;
    auto *rowsBackground = new QFrame;
    rowsBackground->setObjectName("weiRows");
    rowsBackground->setStyleSheet(
        "#weiRows { background: qlineargradient(x1:0, y1:0, x2:1, y2:0,"
        " stop:0 #E3E7EC, stop:1 #FFFFFF); border: none; }");
    table->addWidget(rowsBackground, firstRow, 0, 5, 3);

    for (int i = 0; i < 5; ++i) {
        const int row = firstRow + i;
        QLabel *name = Aero::label(kComponents[i].name);
        Win7::setBold(name, true);
        name->setContentsMargins(2, 0, 0, 0);
        table->addWidget(name, row, 0, Qt::AlignVCenter);

        // Narrow, so the long ones take two lines as they do in Win7. Its own
        // height for that width, as a grid cell would guess it wrong
        QLabel *rated = Win7::wrappedLabel(Branding::brand(kComponents[i].rated));
        rated->setContentsMargins(2, 0, 0, 0);
        rated->setFixedWidth(RatedTextWidth);
        rated->setFixedHeight(rated->heightForWidth(RatedTextWidth));
        table->addWidget(rated, row, 1, Qt::AlignLeft | Qt::AlignVCenter);

        auto *sub = new QLabel("(unrated)");
        Aero::setPointSize(sub, 9);
        styleSubscore(sub, "#555555", false);
        sub->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        sub->setContentsMargins(5, 4, 8, 4);
        table->addWidget(sub, row, 2, Qt::AlignRight | Qt::AlignVCenter);
        m_subscore[i] = sub;

        const int textHeight = rated->height();
        table->setRowMinimumHeight(row, qMax(RowHeight, textHeight + 8));
    }
    table->addWidget(tableRule(1), firstRow + 5, 0, 1, 4);

    // Base-score panel (the glossy badge + caption) spanning the data rows
    m_basePanel = new QFrame;
    m_basePanel->setObjectName("weiBasePanel");
    m_basePanel->setFixedWidth(ScorePanelWidth);
    m_basePanel->setStyleSheet(QStringLiteral("#weiBasePanel { background: %1; border: none; }")
        .arg(QLatin1String(ScorePanel)));
    auto *bp = new QVBoxLayout(m_basePanel);
    bp->setContentsMargins(10, 6, 10, 6);
    bp->setSpacing(4);
    bp->addStretch(1);

    m_badge = new ScoreBadge;
    bp->addWidget(m_badge, 0, Qt::AlignHCenter);

    m_baseCaption = new QLabel("Determined by\nlowest subscore");
    Aero::setPointSize(m_baseCaption, 9);
    m_baseCaption->setStyleSheet(QStringLiteral("color: %1; background: transparent;")
        .arg(QLatin1String(Aero::Palette::Text)));
    m_baseCaption->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    bp->addWidget(m_baseCaption, 0, Qt::AlignHCenter);
    bp->addStretch(1);

    table->addWidget(m_basePanel, firstRow, 3, 5, 1);

    auto *tableWrap = new QWidget;
    tableWrap->setStyleSheet("background: transparent;");
    tableWrap->setLayout(table);
    contentV->addWidget(tableWrap);
    contentV->addSpacing(7);

    // Help items (left) + "View and print..." (right)
    auto helpItem = [&](const QString &text) {
        auto *rowW = new QWidget;
        rowW->setStyleSheet("background: transparent;");
        auto *row = new QHBoxLayout(rowW);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(0);
        // The icon in the middle of the space in front of the text
        row->addSpacing(15);
        row->addWidget(iconLabel({ "help-browser", "system-help", "dialog-question" }, 32),
                       0, Qt::AlignVCenter);
        row->addSpacing(LinkTextIndent - 15 - 32);
        // The line break is only for the look
        QLabel *label = taskLink(text, QString(text).replace('\n', ' '));
        label->setWordWrap(false);
        row->addWidget(label, 0, Qt::AlignVCenter);
        row->addStretch(1);
        return rowW;
    };

    auto *helpRow = new QHBoxLayout;
    helpRow->setContentsMargins(0, 0, 0, 0);
    helpRow->setSpacing(16);

    auto *helpCol = new QVBoxLayout;
    helpCol->setContentsMargins(0, 0, 0, 0);
    helpCol->setSpacing(7);
    helpCol->addWidget(helpItem("What do these numbers mean?"));
    helpCol->addWidget(helpItem("Tips for improving your computer's\nperformance."));
    helpRow->addLayout(helpCol, 1);

    // "View and print detailed…" with a printer icon (toggles raw metrics)
    auto *vpWrap = new QWidget;
    vpWrap->setStyleSheet("background: transparent;");
    auto *vph = new QHBoxLayout(vpWrap);
    vph->setContentsMargins(0, 0, 0, 0);
    vph->setSpacing(14);
    m_detailIcon = iconLabel({ "printer", "document-print", "print-preview" }, 32);
    vph->addWidget(m_detailIcon, 0, Qt::AlignTop);
    m_detailToggle = new QLabel(
        "View and print detailed performance and\nsystem information");
    Aero::setPointSize(m_detailToggle, 9);
    m_detailToggle->setStyleSheet(linkStyle);
    m_detailToggle->setCursor(Qt::PointingHandCursor);
    m_detailToggle->installEventFilter(this);
    vph->addWidget(m_detailToggle, 0, Qt::AlignTop);
    helpRow->addWidget(vpWrap, 0, Qt::AlignTop);

    contentV->addLayout(helpRow);

    // Collapsible raw-metrics detail (our addition, under the help row)
    m_detailWrap = new QWidget;
    m_detailWrap->setStyleSheet("background: transparent;");
    auto *dv = new QVBoxLayout(m_detailWrap);
    dv->setContentsMargins(0, 4, 0, 4);
    dv->setSpacing(0);
    m_detailLabel = new QLabel;
    QFont detailFont = m_detailLabel->font();
    detailFont.setPointSize(9);
    detailFont.setFamily("monospace");
    m_detailLabel->setFont(detailFont);
    m_detailLabel->setStyleSheet("color: #222222; background: transparent;");
    m_detailLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    dv->addWidget(m_detailLabel);
    m_detailWrap->hide();
    contentV->addWidget(m_detailWrap);
    contentV->addSpacing(10);

    // "Learn more about scores and software online" box
    auto *learnBox = new QFrame;
    learnBox->setObjectName("learnBox");
    learnBox->setStyleSheet(
        QStringLiteral("#learnBox { background: %1; border: 1px solid %2; }")
            .arg(QLatin1String(Aero::Palette::Surface),
                 QLatin1String(TableRule)));
    auto *lh = new QHBoxLayout(learnBox);
    // One less than the links above, for the box's own border
    lh->setContentsMargins(9, 15, 12, 15);
    lh->setSpacing(LinkTextIndent - 1 - 9 - 32);
    lh->addWidget(iconLabel({ "system-software-install", "applications-other",
                              "package-x-generic" }, 32), 0, Qt::AlignVCenter);
    QLabel *learnLink = taskLink("Learn more about scores and software\nonline",
                                 "Learn more about scores and software online");
    learnLink->setWordWrap(false);
    lh->addWidget(learnLink, 0, Qt::AlignVCenter);
    lh->addStretch(1);
    contentV->addWidget(learnBox);
    contentV->addSpacing(12);

    // Bottom row: "scores are current" (left) + Re-run link (right)
    auto *bottomRow = new QHBoxLayout;
    bottomRow->setContentsMargins(0, 0, 0, 0);
    bottomRow->setSpacing(2);
    m_scoresCurrent = new QLabel;
    Aero::setPointSize(m_scoresCurrent, 9);
    m_scoresCurrent->setStyleSheet(QStringLiteral("color: %1; background: transparent;")
        .arg(QLatin1String(Aero::Palette::Text)));
    bottomRow->addWidget(m_scoresCurrent, 0, Qt::AlignVCenter);
    bottomRow->addStretch(1);

    m_rerunIcon = new QLabel;
    m_rerunIcon->setFixedSize(16, 16);
    m_rerunIcon->setPixmap(Win7::uacShieldIcon().pixmap(16, 16));
    m_rerunIcon->setStyleSheet("background: transparent;");
    bottomRow->addWidget(m_rerunIcon, 0, Qt::AlignVCenter);
    m_rerunLink = new QLabel("Re-run the assessment");
    Aero::setPointSize(m_rerunLink, 9);
    m_rerunLink->setStyleSheet(linkStyle);
    m_rerunLink->setCursor(Qt::PointingHandCursor);
    m_rerunLink->installEventFilter(this);
    bottomRow->addWidget(m_rerunLink, 0, Qt::AlignVCenter);
    contentV->addLayout(bottomRow);

    contentV->addStretch(1);

    // Engine wiring
    connect(m_bench, &WeiBenchmark::progress, this,
        [this](int pct, const QString &phase) {
            if (!m_dlg)
                return;
            m_dlg->setPercent(pct);
            m_dlg->setStep(phase);
        });
    connect(m_bench, &WeiBenchmark::finished, this,
        [this](const WeiResult &r) {
            if (m_dlg) {
                // Not close(), which would count as cancelling
                m_dlg->accept();
                m_dlg->deleteLater();
                m_dlg = nullptr;
            }
            m_result = r;
            populate(r);
            applyState(/*rated=*/true);
        });

    // Show any previously cached assessment
    m_result = WeiResult::load();
    if (m_result.valid) {
        populate(m_result);
        applyState(/*rated=*/true);
    } else {
        applyState(/*rated=*/false);
    }
}

// Clicks: the detail link toggles raw metrics; the re-run link starts a run
bool PerformancePage::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::MouseButtonRelease) {
        if (watched == m_detailToggle) {
            m_detailWrap->setVisible(!m_detailWrap->isVisible());
            return true;
        }
        if (watched == m_rerunLink) {
            onRateClicked();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

// Switch between the unrated (yellow banner) and rated (badge + scores) views
void PerformancePage::applyState(bool rated)
{
    m_banner->setVisible(!rated);
    m_subHeader->setVisible(rated);
    m_baseHeader->setVisible(rated);
    m_basePanel->setVisible(rated);
    m_detailIcon->setVisible(rated);
    m_detailToggle->setVisible(rated);
    m_scoresCurrent->setVisible(rated);
    m_rerunIcon->setVisible(rated);
    m_rerunLink->setVisible(rated);
    if (!rated) {
        m_detailWrap->hide();
        for (auto *s : m_subscore) {
            s->setText("(unrated)");
            styleSubscore(s, "#555555", false);
        }
        m_badge->setText("-");
    }
}

void PerformancePage::populate(const WeiResult &r)
{
    auto setSub = [&](int i, double score) {
        QLabel *label = m_subscore[i];
        if (score <= 0.0) {
            label->setText("(unrated)");
            styleSubscore(label, "#555555", false);
            return;
        }
        label->setText(fmt1(score));
        styleSubscore(label, Aero::Palette::Text, score <= r.baseScore);
    };
    setSub(0, r.cpuScore);
    setSub(1, r.memoryScore);
    setSub(2, r.graphicsScore);
    setSub(3, r.gamingScore);
    setSub(4, r.diskScore);

    // A dash for anything not measured yet
    if (r.baseScore > 0.0)
        m_badge->setText(fmt1(r.baseScore));
    else
        m_badge->setText("-");

    QString when = QStringLiteral("-");
    if (r.assessedAt.isValid())
        when = r.assessedAt.toString("yyyy-MM-dd HH:mm:ss");
    m_scoresCurrent->setText(
        QStringLiteral("Your scores are current\nLast update: %1").arg(when));

    m_detailLabel->setText(Branding::brand(QString(
        "Linux Experience Index - raw measured metrics\n"
        "Assessed: %1\n"
        "\n"
        "  Processor (compress + encrypt) : %2 MB/s   -> %3\n"
        "  Memory (streaming copy)        : %4 MB/s   -> %5\n"
        "  Graphics (2D / Aero)           : %6 fps    -> %7\n"
        "  Gaming graphics (3D)           : %8 fps    -> %9\n"
        "  Primary hard disk (seq. read)  : %10 MB/s   -> %11\n"
        "\n"
        "  Base score (lowest subscore)   : %12")
        .arg(when)
        .arg(r.cpuThroughputMBs, 0, 'f', 0).arg(fmt1(r.cpuScore))
        .arg(r.memoryBandwidthMBs, 0, 'f', 0).arg(fmt1(r.memoryScore))
        .arg(r.graphicsFps, 0, 'f', 1).arg(fmt1(r.graphicsScore))
        .arg(r.gamingFps, 0, 'f', 1).arg(fmt1(r.gamingScore))
        .arg(r.diskReadMBs, 0, 'f', 0).arg(fmt1(r.diskScore))
        .arg(fmt1(r.baseScore))));
}

void PerformancePage::onRateClicked()
{
    if (m_bench->isRunning())
        return;

    m_dlg = new AssessmentDialog(this);
    // Cancel, Escape and the close button
    connect(m_dlg, &QDialog::rejected, this, [this]() {
        m_bench->cancel();
        m_dlg->deleteLater();
        m_dlg = nullptr;
    });

    m_dlg->show();
    m_bench->run();
}

} // namespace ControlPanel
