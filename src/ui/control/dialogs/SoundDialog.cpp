#include "ui/control/dialogs/SoundDialog.h"
#include "ui/control/dialogs/SoundsTab.h"
#include "MessageBoxes.h"
#include "ui/control/IconHelper.h"
#include "data/control/Branding.h"

#include <QTabWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QToolButton>
#include <QMenu>
#include <QScrollArea>
#include <QFrame>
#include <QRadioButton>
#include <QButtonGroup>
#include <QFont>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSettings>
#include <QMouseEvent>
#include <QEvent>
#include <QRegularExpression>
#include <QImage>
#include <QLinearGradient>
#include <QPainter>
#include <QRadialGradient>
#include <QPixmap>
#include <QIcon>
#include <QPolygonF>
#include "aero/palette.h"
#include "aero/artwork.h"
#include "aero/text.h"
#include "ui/control/Win7Ui.h"

namespace ControlPanel {

// Helpers
namespace {

// Run a read-only helper under a C locale so pactl's field labels stay parseable
QString runTool(const QString &program, const QStringList &args)
{
    QProcess proc;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    proc.setProcessEnvironment(env);
    proc.start(program, args);
    if (!proc.waitForFinished(2500))
        return QString();
    return QString::fromUtf8(proc.readAllStandardOutput());
}

// Pick a device glyph from the name/description
QIcon deviceIcon(const QString &label, bool sinks)
{
    const QString lower = label.toLower();
    if (lower.contains("head"))
        return Aero::themeIcon({"audio-headphones", "audio-headset", "audio-speakers"});
    if (!sinks || lower.contains("mic"))
        return Aero::themeIcon({"audio-input-microphone", "audio-headset",
                          "audio-card"});
    return Aero::themeIcon({"audio-speakers", "audio-card",
                      "preferences-desktop-sound"});
}

// Measured on Win7's window
const int IconSize = 48;
const int RowHeight = 53;

// The device's icon with Win7's badge on its corner: a green tick for the
// default one, or a red arrow and no colours for one that isn't plugged in
QPixmap devicePixmap(const QIcon &icon, bool isDefault, bool pluggedIn, qreal ratio)
{
    // The badge hangs over the icon's right and bottom edges
    const QSize size(IconSize + 5, IconSize + 2);
    QPixmap pixmap(size * ratio);
    pixmap.setDevicePixelRatio(ratio);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);

    QPixmap device = icon.pixmap(QSize(IconSize, IconSize), ratio);
    if (!pluggedIn) {
        QImage grey = device.toImage().convertToFormat(QImage::Format_ARGB32);
        for (int y = 0; y < grey.height(); ++y) {
            for (int x = 0; x < grey.width(); ++x) {
                const QRgb pixel = grey.pixel(x, y);
                // Paler too, as black headphones would hardly change
                const int light = 110 + qGray(pixel) * 145 / 255;
                grey.setPixel(x, y, qRgba(light, light, light, qAlpha(pixel)));
            }
        }
        grey.setDevicePixelRatio(device.devicePixelRatio());
        device = QPixmap::fromImage(grey);
    }
    painter.drawPixmap(0, 0, device);

    const QRectF badge(size.width() - 17.5, size.height() - 17.5, 17, 17);
    if (!pluggedIn) {
        QLinearGradient face(badge.topLeft(), badge.bottomLeft());
        face.setColorAt(0.0, Qt::white);
        face.setColorAt(1.0, QColor(0xDA, 0xDA, 0xDA));
        painter.setPen(QPen(QColor(0x7A, 0x7A, 0x7A), 1));
        painter.setBrush(face);
        painter.drawEllipse(badge.adjusted(1, 1, -1, -1));

        const QPointF middle = badge.center();
        QPolygonF arrow;
        arrow << middle + QPointF(-1.7, -4) << middle + QPointF(1.7, -4)
              << middle + QPointF(1.7, 0) << middle + QPointF(4, 0)
              << middle + QPointF(0, 4.3) << middle + QPointF(-4, 0)
              << middle + QPointF(-1.7, 0);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0xC4, 0x1E, 0x1E));
        painter.drawPolygon(arrow);
    } else if (isDefault) {
        // Lit from below, like glass
        QRadialGradient glass(badge.center() + QPointF(0, 5), 12);
        glass.setColorAt(0.0, QColor(0x5B, 0xD8, 0x2E));
        glass.setColorAt(1.0, QColor(0x12, 0x86, 0x10));
        painter.setPen(QPen(QColor(0xE4, 0xF2, 0xE2), 1));
        painter.setBrush(glass);
        painter.drawEllipse(badge);

        QPolygonF tick;
        tick << badge.topLeft() + QPointF(4.2, 9.0)
             << badge.topLeft() + QPointF(7.2, 12.6)
             << badge.topLeft() + QPointF(12.6, 4.0);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(Qt::white, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawPolyline(tick);
    }
    return pixmap;
}

// What a device is called in Win7: its kind, or the name of the monitor whose
// speakers it is
QString deviceTitle(const QString &hints, const QString &alsaName, bool sinks)
{
    const QString lower = hints.toLower();
    if (lower.contains("headset"))
        return QStringLiteral("Headset");
    if (!sinks) {
        if (lower.contains("line-in") || lower.contains("linein"))
            return QStringLiteral("Line In");
        return QStringLiteral("Microphone");
    }
    if (lower.contains("headphone"))
        return QStringLiteral("Headphones");
    if (lower.contains("hdmi") || lower.contains("displayport")) {
        // "HDMI 0" and the like when the monitor doesn't give a name
        if (!alsaName.isEmpty() && !alsaName.startsWith(QLatin1String("HDMI")))
            return alsaName;
        return QStringLiteral("Digital Display Audio");
    }
    if (lower.contains("iec958") || lower.contains("spdif"))
        return QStringLiteral("Digital Audio (S/PDIF)");
    return QStringLiteral("Speakers");
}

// Text that ends in "..." where the space does, with all of it as a tooltip
QLabel *elidedLabel(const QString &text, const char *color, int width)
{
    QLabel *label = Aero::label(text, 9, color);
    const QString shown = label->fontMetrics().elidedText(text, Qt::ElideRight, width);
    if (shown != text) {
        label->setText(shown);
        label->setToolTip(text);
    }
    return label;
}

} // namespace

// Data gathering
QList<SoundDialog::Device> SoundDialog::gatherDevices(bool sinks) const
{
    QList<Device> out;
    QString kind = QStringLiteral("sources");
    if (sinks)
        kind = QStringLiteral("sinks");
    const QString text =
        runTool(QStringLiteral("pactl"), { QStringLiteral("list"), kind });
    if (text.isEmpty())
        return out;

    static const QRegularExpression volRe(QStringLiteral("(\\d+)%"));
    Device cur;
    QString curName;
    bool in = false;
    QString alsaName;
    QString activePort;
    // Lines such as "analog-output-headphones: Headphones (..., not available)"
    QHash<QString, bool> portAvailable;
    static const QRegularExpression portRe(
        QStringLiteral("^([^\\s:]+): .*\\(type: .*\\)$"));

    auto flush = [&]() {
        cur.title = deviceTitle(curName + QLatin1Char(' ') + activePort,
                                alsaName, sinks);
        cur.pluggedIn = portAvailable.value(activePort, true);
        // Skip monitor sources and the dummy sink; they aren't real devices
        if (in && !curName.endsWith(QLatin1String(".monitor"))
            && curName != QLatin1String("auto_null"))
            out << cur;
    };

    const QList<QStringView> lines = QStringView(text).split(u'\n');
    for (const QStringView &raw : lines) {
        const QStringView line = raw.trimmed();
        if (line.startsWith(u"Sink #") || line.startsWith(u"Source #")) {
            flush();
            cur = Device();
            curName.clear();
            alsaName.clear();
            activePort.clear();
            portAvailable.clear();
            in = true;
        } else if (line.startsWith(u"Name:")) {
            curName = line.mid(5).trimmed().toString();
            cur.name = curName;
        } else if (line.startsWith(u"Description:")) {
            cur.description = line.mid(12).trimmed().toString();
        } else if (line.startsWith(u"Mute:")) {
            cur.muted = (line.mid(5).trimmed() == u"yes");
        } else if (line.startsWith(u"Volume:")) {
            const auto match = volRe.match(line.toString());
            if (match.hasMatch())
                cur.volumePercent = match.captured(1).toInt();
        } else if (line.startsWith(u"alsa.name = \"")) {
            alsaName = line.mid(13).chopped(1).trimmed().toString();
        } else if (line.startsWith(u"Active Port:")) {
            activePort = line.mid(12).trimmed().toString();
        } else if (portRe.matchView(line).hasMatch()) {
            const QString port = line.left(line.indexOf(u':')).toString();
            portAvailable.insert(port, !line.endsWith(u"not available)"));
        }
    }
    flush();
    return out;
}

QString SoundDialog::defaultDevice(bool sinks) const
{
    QString command = QStringLiteral("get-default-source");
    if (sinks)
        command = QStringLiteral("get-default-sink");
    return runTool(QStringLiteral("pactl"), { command }).trimmed();
}

// Dialog
SoundDialog::SoundDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Sound"));
    setWindowIcon(Aero::themeIcon({"preferences-desktop-sound", "audio-card",
                             "multimedia-volume-control"}));
    setModal(true);
    // Win7's has a close button only
    setWindowFlags(Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint
                   | Qt::WindowCloseButtonHint);
    setStyleSheet(QStringLiteral("SoundDialog { background: %1; }")
        .arg(QLatin1String(Aero::Palette::FooterSurface)));

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(6, 7, 7, 8);
    root->setSpacing(8);

    m_tabs = new QTabWidget;
    m_tabs->addTab(buildDeviceTab(m_playback, true,
        QStringLiteral("Select a playback device below to modify its settings:")),
        QStringLiteral("Playback"));
    m_tabs->addTab(buildDeviceTab(m_recording, false,
        QStringLiteral("Select a recording device below to modify its settings:")),
        QStringLiteral("Recording"));
    m_sounds = new SoundsTab;
    m_tabs->addTab(m_sounds, QStringLiteral("Sounds"));
    m_tabs->addTab(buildCommunicationsTab(), QStringLiteral("Communications"));
    root->addWidget(m_tabs, 1);

    // Not a QDialogButtonBox, which orders its buttons the way KDE does
    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    buttons->addStretch(1);
    auto addButton = [buttons](const QString &text) {
        auto *button = new QPushButton(text);
        button->setMinimumWidth(75);
        buttons->addWidget(button);
        return button;
    };
    QPushButton *ok = addButton(QStringLiteral("OK"));
    ok->setDefault(true);
    QPushButton *cancel = addButton(QStringLiteral("Cancel"));
    m_apply = addButton(QStringLiteral("Apply"));
    // Until there is something to apply
    m_apply->setEnabled(false);
    root->addLayout(buttons);

    connect(ok, &QPushButton::clicked, this, [this]() {
        applyChanges();
        accept();
    });
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_apply, &QPushButton::clicked, this, &SoundDialog::applyChanges);
    connect(m_sounds, &SoundsTab::changed, m_apply, [this]() { m_apply->setEnabled(true); });
    connect(m_communications, &QButtonGroup::idClicked, m_apply,
            [this]() { m_apply->setEnabled(true); });

    // Meter only the devices on the visible tab (and don't hold the mic open
    // except while the Recording tab is shown)
    connect(m_tabs, &QTabWidget::currentChanged,
            this, [this](int) { updateMonitors(); });
    updateMonitors();

    setFixedSize(400, 456);
}

void SoundDialog::applyChanges()
{
    // Nothing is written unless something changed
    if (!m_apply->isEnabled())
        return;
    m_sounds->apply();
    QSettings().setValue(QStringLiteral("sound/communications"),
                         m_communications->checkedId());
    m_apply->setEnabled(false);
}

SoundDialog::~SoundDialog()
{
    stopMonitor(m_playback);
    stopMonitor(m_recording);
}

void SoundDialog::showTab(Tab tab)
{
    if (m_tabs)
        m_tabs->setCurrentIndex(tab);
}

// Playback / Recording tabs
QWidget *SoundDialog::buildDeviceTab(DeviceList &dl, bool sinks,
                                     const QString &prompt)
{
    dl.sinks = sinks;
    dl.devices = gatherDevices(sinks);
    dl.defaultName = defaultDevice(sinks);

    auto *page = new QWidget;
    page->setObjectName("devPage");
    page->setStyleSheet(
        Aero::panelSheet(QStringLiteral("devPage"),
                         Aero::Palette::Surface));
    auto *column = new QVBoxLayout(page);
    column->setContentsMargins(14, 11, 11, 11);
    column->setSpacing(8);

    auto *promptLabel = new QLabel(prompt);
    Aero::setPointSize(promptLabel, 9);
    column->addWidget(promptLabel);

    // The bordered device list
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet(
        QStringLiteral("QScrollArea { border: 1px solid #828790; background: %1; }")
            .arg(QLatin1String(Aero::Palette::Surface)));
    auto *container = new QWidget;
    container->setStyleSheet(QStringLiteral("background: %1;")
        .arg(QLatin1String(Aero::Palette::Surface)));
    dl.box = new QVBoxLayout(container);
    dl.box->setContentsMargins(1, 1, 1, 1);
    dl.box->setSpacing(0);
    scroll->setWidget(container);
    column->addWidget(scroll, 1);

    // Buttons: Configure | (stretch) | Set Default ▾ | Properties
    auto *btnRow = new QHBoxLayout;
    btnRow->setContentsMargins(0, 0, 0, 0);
    btnRow->setSpacing(8);

    dl.configureBtn = new QPushButton(QStringLiteral("Configure"));
    btnRow->addWidget(dl.configureBtn);
    btnRow->addStretch(1);

    dl.setDefaultBtn = new QToolButton;
    dl.setDefaultBtn->setText(QStringLiteral("Set Default"));
    dl.setDefaultBtn->setToolButtonStyle(Qt::ToolButtonTextOnly);
    dl.setDefaultBtn->setPopupMode(QToolButton::MenuButtonPopup);
    auto *menu = new QMenu(dl.setDefaultBtn);
    menu->addAction(QStringLiteral("Default Device"),
                    this, [this, &dl]() { applyDefault(dl); });
    menu->addAction(QStringLiteral("Default Communication Device"),
                    this, [this, &dl]() { applyDefault(dl); });
    dl.setDefaultBtn->setMenu(menu);
    connect(dl.setDefaultBtn, &QToolButton::clicked,
            this, [this, &dl]() { applyDefault(dl); });
    btnRow->addWidget(dl.setDefaultBtn);

    dl.propertiesBtn = new QPushButton(QStringLiteral("Properties"));
    connect(dl.propertiesBtn, &QPushButton::clicked, this, [this, &dl]() {
        if (dl.selected < 0 || dl.selected >= dl.devices.size())
            return;
        const Device &device = dl.devices[dl.selected];
        QString muted;
        if (device.muted)
            muted = QStringLiteral("  (muted)");
        MessageBoxes::showInformation(this,
            QStringLiteral("%1 Properties").arg(device.title),
            QStringLiteral("%1\n%2").arg(device.title, device.description),
            QStringLiteral("Volume: %1%%2").arg(device.volumePercent).arg(muted));
    });
    btnRow->addWidget(dl.propertiesBtn);

    column->addLayout(btnRow);

    rebuildRows(dl);

    // As in Win7, nothing is selected at first and the buttons wait for it
    dl.setDefaultBtn->setEnabled(false);
    dl.propertiesBtn->setEnabled(false);
    // Speaker setup has no counterpart here
    dl.configureBtn->setEnabled(false);

    return page;
}

void SoundDialog::rebuildRows(DeviceList &dl)
{
    // The old meters are about to be deleted, so stop the captures feeding
    // them first; callers restart it via updateMonitors once rows are rebuilt
    stopMonitor(dl);
    dl.meters.clear();

    // Fully rebuild: clear the list (rows + trailing stretch), then re-add
    while (QLayoutItem *item = dl.box->takeAt(0)) {
        if (QWidget *widget = item->widget())
            widget->deleteLater();
        delete item;
    }
    dl.rows.clear();
    dl.rowToIndex.clear();

    if (dl.devices.isEmpty()) {
        QString message = QStringLiteral("No recording devices were found.");
        if (dl.sinks)
            message = QStringLiteral("No playback devices were found.");
        auto *empty = new QLabel(message);
        empty->setStyleSheet("color: #555555; padding: 14px;");
        dl.box->addWidget(empty);
        dl.box->addStretch(1);
        return;
    }

    for (int i = 0; i < dl.devices.size(); ++i) {
        const Device &device = dl.devices[i];
        const bool isDefault = (device.name == dl.defaultName);

        auto *row = new QWidget;
        row->setObjectName("devRow");
        row->setAttribute(Qt::WA_StyledBackground);
        row->setFixedHeight(RowHeight);
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(3, 0, 10, 0);
        rowLayout->setSpacing(0);

        auto *icon = new QLabel;
        icon->setPixmap(devicePixmap(deviceIcon(device.title, dl.sinks), isDefault,
                                     device.pluggedIn, devicePixelRatioF()));
        icon->setStyleSheet("background: transparent;");
        rowLayout->addWidget(icon, 0, Qt::AlignVCenter);
        rowLayout->addSpacing(8);

        // What the row leaves between the icon and the meter
        const int textWidth = 250;
        const char *const detailColor = "#808080";
        auto *textCol = new QVBoxLayout;
        textCol->setContentsMargins(0, 0, 0, 0);
        textCol->setSpacing(0);
        textCol->addStretch(1);
        textCol->addWidget(elidedLabel(device.title, Aero::Palette::Text, textWidth));
        textCol->addWidget(elidedLabel(device.description, detailColor, textWidth));

        QString status = QStringLiteral("Ready");
        if (!device.pluggedIn)
            status = QStringLiteral("Not plugged in");
        else if (isDefault)
            status = QStringLiteral("Default Device");
        textCol->addWidget(Aero::label(status, 9, detailColor));
        textCol->addStretch(1);
        rowLayout->addLayout(textCol, 1);

        // Win7 has none beside a device that isn't there
        auto *meter = new LevelMeter;
        rowLayout->addWidget(meter, 0, Qt::AlignVCenter);
        meter->setVisible(device.pluggedIn);
        dl.meters << meter;

        row->installEventFilter(this);
        dl.rowToIndex.insert(row, i);
        dl.rows << row;
        dl.box->addWidget(row);
    }
    dl.box->addStretch(1);
}

void SoundDialog::selectRow(DeviceList &dl, int index)
{
    if (index < 0 || index >= dl.devices.size())
        return;
    dl.selected = index;

    for (auto it = dl.rowToIndex.constBegin(); it != dl.rowToIndex.constEnd();
         ++it) {
        auto *rowWidget = qobject_cast<QWidget *>(const_cast<QObject *>(it.key()));
        if (!rowWidget)
            continue;
        if (it.value() == index) {
            rowWidget->setStyleSheet(
                "#devRow { background: qlineargradient(x1:0, y1:0, x2:0, y2:1,"
                " stop:0 #DCEBFC, stop:1 #C1DBFC); border: 1px solid #7DA2CE;"
                " border-radius: 2px; }");
        } else {
            rowWidget->setStyleSheet(
                "#devRow { background: transparent; border: 1px solid transparent; }");
        }
    }

    const Device &device = dl.devices[index];
    dl.propertiesBtn->setEnabled(true);
    dl.setDefaultBtn->setEnabled(device.pluggedIn && device.name != dl.defaultName);
}

void SoundDialog::applyDefault(DeviceList &dl)
{
    if (dl.selected < 0 || dl.selected >= dl.devices.size()
        || !dl.devices[dl.selected].pluggedIn)
        return;
    QString command = QStringLiteral("set-default-source");
    if (dl.sinks)
        command = QStringLiteral("set-default-sink");
    runTool(QStringLiteral("pactl"), { command, dl.devices[dl.selected].name });

    dl.defaultName = defaultDevice(dl.sinks);
    rebuildRows(dl);
    selectRow(dl, dl.selected);
    updateMonitors();
}

// Live level metering
void SoundDialog::startMonitor(DeviceList &dl)
{
    if (!dl.captures.isEmpty())
        return;

    for (int i = 0; i < dl.devices.size(); ++i) {
        // Every output, as any of them may be playing. Of the microphones only
        // the default one, as opening a Bluetooth headset's would switch its
        // sound to telephone quality
        const bool isDefault = dl.devices[i].name == dl.defaultName;
        if (dl.devices[i].pluggedIn && (dl.sinks || isDefault))
            startCapture(dl, i);
    }
}

void SoundDialog::startCapture(DeviceList &dl, int index)
{
    // Capture the sink's monitor (playback) or the source itself (recording) as
    // mono s16le and drive the meter from each chunk's peak amplitude
    QString source = dl.devices[index].name;
    if (dl.sinks)
        source += QStringLiteral(".monitor");
    auto *proc = new QProcess(this);
    dl.captures << proc;
    LevelMeter *meter = dl.meters[index];
    connect(proc, &QProcess::readyReadStandardOutput, meter, [proc, meter]() {
        // Whole samples of two bytes, leaving half a one for the next time
        const QByteArray data = proc->read(proc->bytesAvailable() / 2 * 2);
        const int count = data.size() / 2;
        const auto *samples =
            reinterpret_cast<const qint16 *>(data.constData());
        int peak = 0;
        for (int i = 0; i < count; ++i) {
            const int amplitude = qAbs(int(samples[i]));
            if (amplitude > peak)
                peak = amplitude;
        }
        meter->setLevel(peak * 100 / 32768);
    });
    proc->start(QStringLiteral("parec"),
                { QStringLiteral("--format=s16le"), QStringLiteral("--channels=1"),
                  QStringLiteral("--rate=22050"), QStringLiteral("--latency-msec=30"),
                  QStringLiteral("-d"), source });
}

void SoundDialog::stopMonitor(DeviceList &dl)
{
    for (QProcess *proc : std::as_const(dl.captures)) {
        proc->disconnect();
        proc->kill();
        proc->waitForFinished(200);
        proc->deleteLater();
    }
    dl.captures.clear();
    for (LevelMeter *meter : std::as_const(dl.meters))
        meter->setLevel(0);
}

void SoundDialog::updateMonitors()
{
    const int cur = m_tabs->currentIndex();
    if (cur == TabPlayback)
        startMonitor(m_playback);
    else
        stopMonitor(m_playback);

    if (cur == TabRecording)
        startMonitor(m_recording);
    else
        stopMonitor(m_recording);
}

// Communications tab
QWidget *SoundDialog::buildCommunicationsTab()
{
    auto *page = new QWidget;
    page->setObjectName("commPage");
    page->setStyleSheet(
        Aero::panelSheet(QStringLiteral("commPage"),
                         Aero::Palette::Surface));
    auto *column = new QVBoxLayout(page);
    column->setContentsMargins(16, 16, 16, 12);
    column->setSpacing(0);

    auto *top = new QHBoxLayout;
    top->setSpacing(12);
    auto *icon = new QLabel;
    icon->setFixedSize(32, 32);
    icon->setPixmap(Aero::themeIcon({"call-start", "phone", "audio-input-microphone"})
                        .pixmap(32, 32));
    icon->setStyleSheet("background: transparent;");
    top->addWidget(icon, 0, Qt::AlignTop);
    auto *intro = new QLabel(Branding::brand(
        "Linux can automatically adjust the volume of different sounds when you "
        "are using your PC to place or receive telephone calls."));
    Aero::setPointSize(intro, 9);
    intro->setWordWrap(true);
    top->addWidget(intro, 1);
    column->addLayout(top);
    column->addSpacing(16);

    auto *prompt = new QLabel(
        Branding::brand("When Linux detects communications activity:"));
    Aero::setPointSize(prompt, 9);
    column->addWidget(prompt);
    column->addSpacing(8);

    m_communications = new QButtonGroup(this);
    const QStringList options = {
        QStringLiteral("Mute all other sounds"),
        QStringLiteral("Reduce the volume of other sounds by 80%"),
        QStringLiteral("Reduce the volume of other sounds by 50%"),
        QStringLiteral("Do nothing"),
    };
    QSettings settings;
    const int chosen = settings.value(QStringLiteral("sound/communications"), 1).toInt();
    for (int i = 0; i < options.size(); ++i) {
        auto *radio = new QRadioButton(options[i]);
        Aero::setPointSize(radio, 9);
        radio->setChecked(i == chosen);
        m_communications->addButton(radio, i);
        auto *row = new QHBoxLayout;
        row->setContentsMargins(14, 0, 0, 0);
        row->addWidget(radio);
        column->addLayout(row);
        column->addSpacing(6);
    }

    column->addStretch(1);
    return page;
}

// Row selection
bool SoundDialog::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::MouseButtonPress
        || event->type() == QEvent::MouseButtonDblClick) {
        auto *me = static_cast<QMouseEvent *>(event);
        if (me->button() != Qt::LeftButton)
            return QDialog::eventFilter(watched, event);

        for (DeviceList *dl : { &m_playback, &m_recording }) {
            auto it = dl->rowToIndex.constFind(watched);
            if (it != dl->rowToIndex.constEnd()) {
                selectRow(*dl, it.value());
                if (event->type() == QEvent::MouseButtonDblClick)
                    applyDefault(*dl);
                return true;
            }
        }
    }
    return QDialog::eventFilter(watched, event);
}

} // namespace ControlPanel
