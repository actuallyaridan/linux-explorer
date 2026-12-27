#include "ui/control/pages/EaseOfAccessPage.h"

#include "data/control/Branding.h"
#include "MessageBoxes.h"
#include "ui/control/Commands.h"
#include "ui/control/EaseIcons.h"
#include "ui/control/IconHelper.h"
#include "ui/control/TaskLinks.h"
#include "ui/control/Win7Ui.h"

#include <KConfigGroup>
#include <KSharedConfig>

#include <QCheckBox>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPainter>
#include <QProcess>
#include <QScrollArea>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>

#include <cmath>

namespace ControlPanel {

namespace {

// Win7's own blues, which are brighter on this page than on the others
constexpr auto kTitleColor = "#003399";
constexpr auto kLinkColor = "#0066CC";
constexpr auto kLinkHover = "#3399FF";

constexpr int kPageWidth = 580;
// How long each tool stays highlighted
constexpr int kScanInterval = 3000;

const QString kReadKey = QStringLiteral("ControlPanel/EaseOfAccess/readAloud");
const QString kScanKey = QStringLiteral("ControlPanel/EaseOfAccess/scan");
const QString kSpeechProgram = QStringLiteral("spd-say");

bool canSpeak()
{
    return !QStandardPaths::findExecutable(kSpeechProgram).isEmpty();
}

// One line of text as high as it is on Win7, whatever the font
QLabel *line(const QString &text, int height, int pt = 9,
             const char *color = Aero::Palette::Text)
{
    QLabel *label = Aero::label(text, pt, color);
    label->setFixedHeight(height);
    return label;
}

// A tool of the quick access box: the whole of it is clicked, and it is
// highlighted with a dotted frame when it is its turn
class Tool : public QWidget {
public:
    Tool(const QPixmap &icon, const QString &name, int gap,
         std::function<void()> start)
        : m_start(std::move(start))
    {
        setAccessibleName(name);
        setFocusPolicy(Qt::TabFocus);
        setCursor(Qt::PointingHandCursor);
        setFixedHeight(28);
        auto *row = new QHBoxLayout(this);
        row->setContentsMargins(2, 0, 4, 0);
        row->setSpacing(gap);
        auto *picture = new QLabel;
        picture->setPixmap(icon);
        row->addWidget(picture);
        m_text = Aero::label(name, 12);
        row->addWidget(m_text);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        if (!hasFocus())
            return;
        QPainter painter(this);
        QPen dots(QColor(0x40, 0x40, 0x40), 1, Qt::DotLine);
        painter.setPen(dots);
        painter.drawRect(rect().adjusted(0, 0, -1, -1));
    }
    void focusInEvent(QFocusEvent *event) override
    {
        QWidget::focusInEvent(event);
        update();
    }
    void focusOutEvent(QFocusEvent *event) override
    {
        QWidget::focusOutEvent(event);
        update();
    }
    void enterEvent(QEnterEvent *) override { setHovered(true); }
    void leaveEvent(QEvent *) override { setHovered(false); }
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && rect().contains(event->pos()))
            m_start();
    }
    void keyPressEvent(QKeyEvent *event) override
    {
        switch (event->key()) {
        case Qt::Key_Space:
        case Qt::Key_Return:
        case Qt::Key_Enter:
            if (!event->isAutoRepeat())
                m_start();
            return;
        default:
            QWidget::keyPressEvent(event);
        }
    }

private:
    void setHovered(bool on)
    {
        const char *color = Aero::Palette::Text;
        if (on)
            color = kLinkColor;
        m_text->setStyleSheet(QStringLiteral("color: %1; background: transparent;")
                                  .arg(QLatin1String(color)));
    }

    QLabel *m_text = nullptr;
    std::function<void()> m_start;
};

// The grey part of the box, fading to white on the right, and the frame
class QuickAccessBox : public QWidget {
public:
    static constexpr int HeadHeight = 114;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        const QColor frame(0xCC, 0xCC, 0xCC);
        painter.fillRect(rect(), Qt::white);
        QLinearGradient shade(1, 0, width() - 20, 0);
        shade.setColorAt(0, QColor(0xE3, 0xE7, 0xEC));
        shade.setColorAt(1, Qt::white);
        painter.fillRect(1, 1, width() - 2, HeadHeight, shade);
        painter.fillRect(1, HeadHeight + 1, width() - 2, 1, frame);
        painter.setPen(frame);
        painter.drawRect(rect().adjusted(0, 0, -1, -1));
    }
};

// KWin's zoom, which is what magnifies a Plasma desktop. Win7's Magnifier starts
// at twice the size, and both are then changed with the Windows key and + or -
void startMagnifier(QWidget *from)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    QDBusInterface effects(QStringLiteral("org.kde.KWin"), QStringLiteral("/Effects"),
                           QStringLiteral("org.kde.kwin.Effects"), bus);
    QDBusInterface shortcuts(QStringLiteral("org.kde.kglobalaccel"),
                             QStringLiteral("/component/kwin"),
                             QStringLiteral("org.kde.kglobalaccel.Component"), bus);
    const QString zoom = QStringLiteral("zoom");
    bool ready = false;
    if (effects.isValid() && shortcuts.isValid()) {
        const QDBusReply<bool> loaded = effects.call("isEffectLoaded", zoom);
        ready = loaded.isValid() && loaded.value();
        if (!ready) {
            const QDBusReply<bool> load = effects.call("loadEffect", zoom);
            ready = load.isValid() && load.value();
        }
    }
    if (!ready) {
        // Without KWin, a program that does the same
        launchDetached(from, { QStringLiteral("kmag") });
        return;
    }

    // From the actual size, so starting it again does not magnify further
    const QString invoke = QStringLiteral("invokeShortcut");
    shortcuts.call(invoke, QStringLiteral("view_actual_size"));
    const KSharedConfig::Ptr config = KSharedConfig::openConfig(
        QStringLiteral("kwinrc"), KConfig::NoGlobals);
    config->reparseConfiguration();
    const double factor = config->group(QStringLiteral("Effect-zoom"))
                              .readEntry("ZoomFactor", 1.2);
    int steps = 1;
    if (factor > 1.01)
        steps = qBound(1, qRound(std::log(2.0) / std::log(factor)), 20);
    for (int i = 0; i < steps; ++i)
        shortcuts.call(invoke, QStringLiteral("view_zoom_in"));
}

// KWin shows the on-screen keyboard that is chosen in its settings
void startKeyboard(QWidget *from)
{
    QDBusInterface keyboard(QStringLiteral("org.kde.KWin"),
                            QStringLiteral("/VirtualKeyboard"),
                            QStringLiteral("org.kde.kwin.VirtualKeyboard"),
                            QDBusConnection::sessionBus());
    if (keyboard.isValid() && keyboard.property("available").toBool()) {
        keyboard.call("forceActivate");
        return;
    }
    // One that is a program of its own
    const QString onboard = QStringLiteral("onboard");
    if (!QStandardPaths::findExecutable(onboard).isEmpty()) {
        launchDetached(from, { onboard });
        return;
    }
    // Installed, and still to be chosen
    for (const char *name : { "plasma-keyboard", "maliit-keyboard" }) {
        if (!QStandardPaths::findExecutable(QString::fromLatin1(name)).isEmpty()) {
            launchDetached(from, kcm("kcm_virtualkeyboard"));
            return;
        }
    }
    MessageBoxes::showError(from, QStringLiteral("Ease of Access Center"),
        QStringLiteral("There is no on-screen keyboard installed."),
        QStringLiteral("Install plasma-keyboard and try again."));
}

} // namespace

// Sidebar
QList<SidebarLink> EaseOfAccessPage::sidebarLinks()
{
    return { Nav::shielded(Nav::plain("Change administrative settings")) };
}

QList<SidebarLink> EaseOfAccessPage::sidebarSeeAlso()
{
    return {};
}

// Page
EaseOfAccessPage::EaseOfAccessPage(QScrollArea *sidebar, QWidget *parent)
    : QWidget(parent)
{
    // Win7 keeps the page at this width and leaves the rest of the window white.
    // The distances below are measured on it
    auto *contentV = Win7::pageScaffold(this, sidebar, /*bottomMargin=*/20,
                                        /*fixedWidth=*/23 + kPageWidth, /*topMargin=*/21);
    contentV->setContentsMargins(23, 21, 0, 20);
    new Win7::CornerHelpIcon(contentV);

    contentV->addWidget(line("Make your computer easier to use", 20, 12, kTitleColor));
    contentV->addSpacing(6);
    contentV->addWidget(buildQuickAccess());
    contentV->addSpacing(7);
    contentV->addWidget(buildHint());

    contentV->addSpacing(16);
    contentV->addWidget(line("Explore all settings", 20, 12, kTitleColor));
    contentV->addWidget(line("When you select these settings, they will automatically "
                             "start each time you log on.", 15));
    contentV->addSpacing(12);

    const qreal ratio = devicePixelRatioF();
    const auto icon = [ratio](std::initializer_list<const char *> names) {
        return Aero::themeIcon(names).pixmap(QSize(32, 32), ratio);
    };
    addSetting(contentV, icon({"orca", "preferences-desktop-text-to-speech"}),
               "Use the computer without a display", "Optimize for blindness");
    addSetting(contentV, icon({"kmag", "zoom-in"}),
               "Make the computer easier to see", "Optimize visual display");
    addSetting(contentV, EaseIcons::speaker(32, ratio),
               "Use the computer without a mouse or keyboard",
               "Set up alternative input devices");
    addSetting(contentV, icon({"input-mouse"}), "Make the mouse easier to use",
               "Adjust settings for the mouse or other pointing devices");
    addSetting(contentV, icon({"input-keyboard"}), "Make the keyboard easier to use",
               "Adjust settings for the keyboard");
    addSetting(contentV, EaseIcons::bubble(32, ratio),
               "Use text or visual alternatives for sounds",
               "Set up alternatives for sounds");
    addSetting(contentV, EaseIcons::reader(32, ratio), "Make it easier to focus on tasks",
               "Adjust settings for reading and typing");
    contentV->addStretch(1);

    m_speech = new QProcess(this);
    m_timer = new QTimer(this);
    m_timer->setInterval(kScanInterval);
    connect(m_timer, &QTimer::timeout, this, &EaseOfAccessPage::step);
    // The next text follows the last without waiting for the timer
    connect(m_speech, &QProcess::finished, this, &EaseOfAccessPage::step);
}

EaseOfAccessPage::~EaseOfAccessPage()
{
    stopSpeaking();
    // Nothing may reach the page from here on, as the program is deleted with it
    m_speech->disconnect(this);
}

QWidget *EaseOfAccessPage::buildQuickAccess()
{
    auto *box = new QuickAccessBox;
    box->setFixedSize(kPageWidth, 199);

    const QString heading = "Quick access to common tools";
    const QString intro =
        "You can use the tools in this section to help you get started.";
    const QString scanning = Branding::brand(
        "Linux can read and scan this list automatically.  "
        "Press the SPACEBAR to select the highlighted tool.");

    auto *layout = new QVBoxLayout(box);
    layout->setContentsMargins(21, 8, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(line(heading, 20, 12));
    layout->addSpacing(6);
    layout->addWidget(line(intro, 16));
    layout->addSpacing(6);
    layout->addWidget(line(scanning, 16));
    layout->addSpacing(5);

    // Both are on until they are turned off, as on Win7, but reading needs a voice
    const QSettings settings;
    m_readAloud = new QCheckBox("Always read this section aloud");
    m_scan = new QCheckBox("Always scan this section");
    m_readAloud->setChecked(canSpeak() && settings.value(kReadKey, true).toBool());
    m_scan->setChecked(settings.value(kScanKey, true).toBool());
    connect(m_readAloud, &QCheckBox::clicked, this, &EaseOfAccessPage::setReadAloud);
    connect(m_scan, &QCheckBox::clicked, this,
            [](bool on) { QSettings().setValue(kScanKey, on); });
    auto *checks = new QHBoxLayout;
    checks->setContentsMargins(0, 0, 0, 0);
    checks->setSpacing(0);
    for (QCheckBox *check : { m_readAloud, m_scan }) {
        Aero::setPointSize(check, 9);
        check->setFixedHeight(18);
        checks->addWidget(check);
    }
    m_readAloud->setFixedWidth(242);
    checks->addStretch(1);
    layout->addLayout(checks);
    // To the tools, past the line under the grey part
    layout->addSpacing(QuickAccessBox::HeadHeight + 2 + 13 - 95);

    const qreal ratio = devicePixelRatioF();
    const auto add = [this](const QPixmap &icon, const QString &name, int gap,
                            std::function<void()> start) {
        auto *tool = new Tool(icon, name, gap, std::move(start));
        m_tools << tool;
        return tool;
    };
    // Win7's order, which is also the one they are read in
    Tool *magnifier = add(EaseIcons::magnifier(24, ratio), "Start Magnifier", 13,
                          [this]() { startMagnifier(this); });
    Tool *narrator = add(Aero::themeIcon({"orca", "preferences-desktop-text-to-speech"})
                             .pixmap(QSize(24, 24), ratio), "Start Narrator", 13,
                         [this]() { launchDetached(this, { QStringLiteral("orca") }); });
    Tool *keyboard = add(Aero::themeIcon({"onboard", "input-keyboard"})
                             .pixmap(QSize(24, 24), ratio), "Start On-Screen Keyboard", 13,
                         [this]() { startKeyboard(this); });
    Tool *contrast = add(EaseIcons::contrast(22, ratio), "Set up High Contrast", 13,
                         [this]() { launchDetached(this, kcm("kcm_colors")); });

    auto *left = new QVBoxLayout;
    auto *right = new QVBoxLayout;
    for (QVBoxLayout *column : { left, right }) {
        column->setContentsMargins(0, 0, 0, 0);
        column->setSpacing(3);
    }
    left->addWidget(magnifier, 0, Qt::AlignLeft);
    left->addWidget(keyboard, 0, Qt::AlignLeft);
    right->addWidget(narrator, 0, Qt::AlignLeft);
    // Win7 has this one a little further in than the one above it
    auto *indented = new QHBoxLayout;
    indented->setContentsMargins(6, 0, 0, 0);
    indented->addWidget(contrast);
    indented->addStretch(1);
    right->addLayout(indented);

    auto *tools = new QHBoxLayout;
    tools->setContentsMargins(2, 0, 0, 0);
    tools->setSpacing(0);
    auto *leftSide = new QWidget;
    leftSide->setLayout(left);
    leftSide->setFixedWidth(284);
    tools->addWidget(leftSide);
    tools->addLayout(right);
    tools->addStretch(1);
    layout->addLayout(tools);
    layout->addStretch(1);

    m_toRead << heading << intro << scanning;
    return box;
}

QWidget *EaseOfAccessPage::buildHint()
{
    auto *strip = new QFrame;
    strip->setObjectName("easeHint");
    strip->setFixedSize(kPageWidth, 28);
    strip->setStyleSheet("#easeHint { background: #FFFFC6; border: 1px solid #F4F4F4; }");
    auto *row = new QHBoxLayout(strip);
    row->setContentsMargins(5, 0, 8, 0);
    row->setSpacing(0);
    auto *bulb = new QLabel;
    bulb->setPixmap(EaseIcons::bulb(16, devicePixelRatioF()));
    row->addWidget(bulb);
    row->addSpacing(11);
    row->addWidget(line("Not sure where to start?", 16));
    row->addSpacing(5);
    Aero::LinkLabel *link =
        taskLink("Get recommendations to make your computer easier to use");
    link->setWordWrap(false);
    link->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    link->setFixedHeight(16);
    link->setColors(kLinkColor, kLinkHover);
    row->addWidget(link);
    row->addStretch(1);
    return strip;
}

void EaseOfAccessPage::addSetting(QVBoxLayout *into, const QPixmap &icon,
                                  const QString &text, const QString &description)
{
    auto *setting = new QWidget;
    setting->setFixedHeight(49);
    auto *row = new QHBoxLayout(setting);
    row->setContentsMargins(10, 0, 0, 0);
    row->setSpacing(10);
    auto *picture = new QLabel;
    picture->setFixedSize(32, 32);
    picture->setPixmap(icon);
    row->addWidget(picture, 0, Qt::AlignTop);

    auto *texts = new QVBoxLayout;
    texts->setContentsMargins(0, 0, 0, 0);
    texts->setSpacing(2);
    Aero::LinkLabel *link = taskLink(text);
    link->setWordWrap(false);
    link->setColors(kLinkColor, kLinkHover);
    link->setFixedHeight(18);
    link->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    texts->addWidget(link, 0, Qt::AlignLeft);
    texts->addWidget(line(description, 18));
    texts->addStretch(1);
    row->addLayout(texts, 1);
    into->addWidget(setting);
}

// Reading and scanning
void EaseOfAccessPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    m_timer->start();
    // Once the page is in place
    QTimer::singleShot(300, this, &EaseOfAccessPage::step);
}

void EaseOfAccessPage::step()
{
    // Quiet while another window is in front, as when a tool has been started
    if (!isVisible() || !isActiveWindow()
        || m_speech->state() != QProcess::NotRunning)
        return;

    // The texts first, and then each tool as it is highlighted
    if (m_readAloud->isChecked() && !m_toRead.isEmpty()) {
        speak(m_toRead.takeFirst());
        return;
    }
    if (!m_scan->isChecked()) {
        // Read the tools without moving through them, once
        if (m_readAloud->isChecked() && m_current + 1 < m_tools.size()) {
            ++m_current;
            speak(m_tools.at(m_current)->accessibleName());
        }
        return;
    }
    // A finished text also comes here, and a tool stays for the whole interval
    if (sender() == m_speech && m_current >= 0)
        return;

    // The keyboard stays where it is while someone types or uses a check box
    QWidget *focus = window()->focusWidget();
    if (qobject_cast<QLineEdit *>(focus) || qobject_cast<QCheckBox *>(focus))
        return;
    m_current = (m_current + 1) % m_tools.size();
    m_tools.at(m_current)->setFocus(Qt::OtherFocusReason);
    if (m_readAloud->isChecked() && !m_toolsRead)
        speak(m_tools.at(m_current)->accessibleName());
    if (m_current == m_tools.size() - 1)
        m_toolsRead = true;
}

void EaseOfAccessPage::speak(const QString &text)
{
    // Waits until it has been said, which is how the next one knows its turn
    m_speech->start(kSpeechProgram, { QStringLiteral("--wait"), QStringLiteral("--"), text });
}

void EaseOfAccessPage::stopSpeaking()
{
    if (!m_speech || m_speech->state() == QProcess::NotRunning)
        return;
    disconnect(m_speech, nullptr, this, nullptr);
    m_speech->kill();
    m_speech->waitForFinished(500);
    connect(m_speech, &QProcess::finished, this, &EaseOfAccessPage::step);
}

void EaseOfAccessPage::setReadAloud(bool on)
{
    if (on && !canSpeak()) {
        m_readAloud->setChecked(false);
        MessageBoxes::showError(this, QStringLiteral("Ease of Access Center"),
            QStringLiteral("There is no voice to read with."),
            QStringLiteral("Install speech-dispatcher and espeak-ng, and try again."));
        return;
    }
    QSettings().setValue(kReadKey, on);
    if (!on)
        stopSpeaking();
}

} // namespace ControlPanel
