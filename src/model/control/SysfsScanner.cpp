#include "model/control/SysfsScanner.h"
#include "model/control/DeviceUtils.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>
#include <QHash>
#include <QSet>
#include <QRegularExpression>

namespace ControlPanel {

namespace {

// Resolve data-file directories via environment variables so that Nix (and
// other non-FHS layouts) can point us at the right store paths
QString hwdataPath(const QString &filename) {
    QByteArray dir = qgetenv("HWDATA_DIR");
    if (!dir.isEmpty())
        return QString::fromUtf8(dir) + "/" + filename;
    return QStringLiteral("/usr/share/hwdata/") + filename;
}

// The vendors in usb.ids, by their four digit id. Each vendor's products are
// indented under it and not needed here
QHash<QString, QString> loadUsbVendors() {
    QHash<QString, QString> vendors;
    QFile file(hwdataPath("usb.ids"));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return vendors;
    QTextStream in(&file);
    while (!in.atEnd()) {
        QString line = in.readLine();
        if (line.startsWith('#') || line.startsWith('\t'))
            continue;
        if (line.length() < 6)
            continue;
        // The device classes come after the last vendor
        if (line.startsWith("C "))
            break;
        QString id = line.left(4).toLower();
        QString name = line.mid(6).trimmed();
        vendors.insert(id, name);
    }
    return vendors;
}

const QHash<QString, QString> &usbVendors() {
    static const QHash<QString, QString> vendors = loadUsbVendors();
    return vendors;
}

QString usbVendorName(const QString &vendorHex) {
    QString key = vendorHex.trimmed().toLower();
    return usbVendors().value(key, key);
}

QString dmiProductName() {
    static const QString name = readSysFile("/sys/class/dmi/id/product_name").trimmed();
    return name;
}

QString friendlyLocation(const QString &sysfsPath,
                         const QString &rawLocation) {
    if (sysfsPath.isEmpty() && rawLocation.isEmpty())
        return "Unknown";

    QString path;
    if (sysfsPath.isEmpty())
        path = rawLocation;
    else
        path = sysfsPath;

    if (path.contains("i8042") || path.contains("serio"))
        return "plugged in to PS/2 mouse port";

    if (path.contains("/bluetooth/"))
        return "connected via Bluetooth";

    if (path.contains("/usb")) {
        QRegularExpression usbRe(R"(/usb\d+/(\d+-[\d.]+))");
        auto match = usbRe.match(path);
        if (match.hasMatch())
            return QString("plugged in to USB port %1")
                .arg(match.captured(1));
        return "plugged in to USB port";
    }

    QRegularExpression pciRe(
        R"((\d+):([0-9a-f]+):([0-9a-f]+)\.([0-9a-f]+))");
    auto match = pciRe.match(path);
    if (match.hasMatch()) {
        bool ok1, ok2, ok3;
        int bus = match.captured(2).toInt(&ok1, 16);
        int dev = match.captured(3).toInt(&ok2, 16);
        int fn  = match.captured(4).toInt(&ok3, 16);
        if (!ok1 || !ok2 || !ok3)
            return {};
        return QString("PCI bus %1, device %2, function %3")
            .arg(bus).arg(dev).arg(fn);
    }

    if (path.contains("/platform/") || path.contains("LNXSYSTM")
        || path.contains("ACPI")) {
        QString host = dmiProductName();
        if (host.isEmpty())
            return "ACPI system device";
        return "on " + host;
    }

    if (path.contains("/hid/"))
        return "plugged in via HID";

    if (!rawLocation.isEmpty() && !rawLocation.startsWith("/sys"))
        return rawLocation;

    return {};
}

// Fills in which physical device a sysfs path belongs to
void setPhysicalDevice(Device &device, const QString &sysfsPath) {
    // The last match is the device itself, any before it being hubs
    static const QRegularExpression usbRe(R"(/(\d+-\d+(?:\.\d+)*)(?=/|$))");
    auto usbMatches = usbRe.globalMatch(sysfsPath);
    while (usbMatches.hasNext())
        device.usbEntry = usbMatches.next().captured(1);

    // Such as "0003:046D:C54D.0003", the bus, vendor, product and a counter
    static const QRegularExpression hidRe(
        R"(/([0-9A-F]{4}:[0-9A-F]{4}:[0-9A-F]{4}\.[0-9A-F]+))");
    QStringList hidIds;
    auto hidMatches = hidRe.globalMatch(sysfsPath);
    while (hidMatches.hasNext())
        hidIds.append(hidMatches.next().captured(1));

    // A wireless receiver's mouse and keyboard are each nested below the
    // receiver's own id, and are devices of their own. Otherwise every id on
    // one USB device is a part of that device
    if (hidIds.size() > 1)
        device.physicalId = hidIds.last();
    else if (!device.usbEntry.isEmpty())
        device.physicalId = device.usbEntry;
    else if (!hidIds.isEmpty())
        device.physicalId = hidIds.first();
}

QString monitorLocation(const QString &entry) {
    // DRM connector names: "card0-HDMI-A-1", "card1-DP-3", "card0-eDP-1"
    static QRegularExpression re(R"(card(\d+)-(.+)-(\d+))");
    auto match = re.match(entry);
    if (!match.hasMatch())
        return entry;
    QString type = match.captured(2);
    int port = match.captured(3).toInt();
    if (type == "eDP" || type == "LVDS")
        return "Built-in display";
    if (type.startsWith("HDMI"))
        return QString("plugged in to HDMI port %1").arg(port);
    if (type == "DP")
        return QString("plugged in to DisplayPort %1").arg(port);
    if (type.startsWith("DVI"))
        return QString("plugged in to DVI port %1").arg(port);
    if (type == "VGA")
        return QString("plugged in to VGA port %1").arg(port);
    return entry;
}

// Returns true if this USB device entry is a Bluetooth adapter, detected by
// interface class E0/01 (Wireless/Bluetooth) or by the btusb driver binding.
// Windows leaves the computer's own radio out of Devices and Printers
bool isBluetoothUsbDevice(const QString &entry) {
    QDir base("/sys/bus/usb/devices");
    const QString ifPrefix = entry + ":";
    for (const QString &iface : base.entryList(QDir::AllEntries | QDir::NoDotAndDotDot)) {
        if (!iface.startsWith(ifPrefix))
            continue;
        QString ifPath = QFileInfo(base.absoluteFilePath(iface)).canonicalFilePath();
        // Class e0 subclass 01 is a Bluetooth radio
        const QString ifClass = readSysFile(ifPath + "/bInterfaceClass").trimmed();
        const QString ifSubClass = readSysFile(ifPath + "/bInterfaceSubClass").trimmed();
        const bool isWireless =
            ifClass.compare(QStringLiteral("e0"), Qt::CaseInsensitive) == 0;
        const bool isRadio = isWireless && ifSubClass == QLatin1String("01");
        if (isRadio)
            return true;
        if (QFileInfo(QFileInfo(ifPath + "/driver").symLinkTarget()).fileName()
                == QLatin1String("btusb"))
            return true;
    }
    return false;
}

QVector<Device> scanUsbDevices(const QSet<QString> &excluded) {
    QVector<Device> out;
    QDir base("/sys/bus/usb/devices");
    if (!base.exists())
        return out;

    for (const QString &entry : base.entryList(
             QDir::AllEntries | QDir::NoDotAndDotDot)) {
        // Skip interfaces (contain colon) and root hubs
        if (entry.contains(':') || entry.startsWith("usb"))
            continue;
        if (excluded.contains(entry))
            continue;
        if (isBluetoothUsbDevice(entry))
            continue;

        QString path = QFileInfo(
            base.absoluteFilePath(entry)).canonicalFilePath();

        QString product = readSysFile(path + "/product");
        QString mfr = readSysFile(path + "/manufacturer");
        QString devClass = readSysFile(path + "/bDeviceClass");

        // Skip hubs (class 09)
        if (devClass == "09")
            continue;

        if (product.isEmpty())
            continue;

        Device device;
        device.name = product;
        if (mfr.isEmpty())
            device.manufacturer = "(Standard USB device)";
        else
            device.manufacturer = mfr;
        device.location = friendlyLocation(path, entry);
        out.append(device);
    }
    return out;
}

bool isPortableUsbDevice(const QString &entry, const QString &canonPath) {
    // Devices with a Still Image (MTP/PTP) interface, class 06
    QDir base("/sys/bus/usb/devices");
    QString prefix = entry + ":";
    for (const QString &e : base.entryList(QDir::AllEntries | QDir::NoDotAndDotDot)) {
        if (!e.startsWith(prefix))
            continue;
        QString ifPath = QFileInfo(base.absoluteFilePath(e)).canonicalFilePath();
        if (readSysFile(ifPath + "/bInterfaceClass").trimmed() == "06")
            return true;
        // ipheth: iPhone/iPad ethernet-over-USB interface
        QString drv = QFileInfo(
            QFileInfo(ifPath + "/driver").symLinkTarget()).fileName();
        if (drv == "ipheth")
            return true;
    }
    // Apple iOS devices connected before the user trusts the host show only
    // vendor-specific interfaces, catch them by vendor + product name
    if (readSysFile(canonPath + "/idVendor").trimmed().toLower() == "05ac") {
        QString product = readSysFile(canonPath + "/product").toLower();
        if (product.contains("iphone") || product.contains("ipad")
                || product.contains("ipod") || product.contains("apple tv"))
            return true;
    }
    return false;
}

QVector<Device> scanPortableDevices(QSet<QString> &usedEntries) {
    QVector<Device> out;
    QDir base("/sys/bus/usb/devices");
    if (!base.exists())
        return out;

    for (const QString &entry : base.entryList(
             QDir::AllEntries | QDir::NoDotAndDotDot)) {
        if (entry.contains(':') || entry.startsWith("usb"))
            continue;

        QString path = QFileInfo(
            base.absoluteFilePath(entry)).canonicalFilePath();

        if (!isPortableUsbDevice(entry, path))
            continue;

        QString product = readSysFile(path + "/product");
        QString mfr = readSysFile(path + "/manufacturer");
        if (product.isEmpty())
            continue;

        Device device;
        device.name = product;
        if (mfr.isEmpty())
            device.manufacturer = "(Standard portable device)";
        else
            device.manufacturer = mfr;
        device.location = friendlyLocation(path, entry);
        QString productLower = product.toLower();
        if (productLower.contains("ipad"))
            device.iconName = "computer-apple-ipad";
        else if (productLower.contains("iphone"))
            device.iconName = "phone-apple-iphone";
        else if (productLower.contains("ipod"))
            device.iconName = "multimedia-player-apple-ipod-touch";

        usedEntries.insert(entry);
        out.append(device);
    }
    return out;
}

// Three letters packed five bits each into two bytes, A being 1
QString decodePnpId(quint8 b1, quint8 b2) {
    const int packed = (b1 << 8) | b2;
    auto letter = [](int bits) -> QChar {
        const int index = bits & 0x1f;
        if (index < 1 || index > 26)
            return QChar('?');
        return QChar('A' + index - 1);
    };
    QString id;
    id.append(letter(packed >> 10));
    id.append(letter(packed >> 5));
    id.append(letter(packed));
    return id;
}

const QHash<QString, QString> &pnpIds() {
    static const QHash<QString, QString> db = [] {
        QHash<QString, QString> h;
        QFile file(hwdataPath("pnp.ids"));
        if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            QTextStream in(&file);
            while (!in.atEnd()) {
                QString line = in.readLine();
                if (line.startsWith('#') || line.trimmed().isEmpty())
                    continue;
                if (line.length() < 4)
                    continue;
                h.insert(line.left(3).toUpper(), line.mid(4).trimmed());
            }
        }
        return h;
    }();
    return db;
}

QString pnpVendorName(const QString &pnpId) {
    return pnpIds().value(pnpId.toUpper(), pnpId);
}

QString parseEdid(const QByteArray &edid, QString *vendorOut) {
    if (edid.size() < 128)
        return {};
    QString pnp = decodePnpId(quint8(edid[8]), quint8(edid[9]));
    if (vendorOut)
        *vendorOut = pnpVendorName(pnp);
    for (int i = 0; i < 4; ++i) {
        int off = 54 + i * 18;
        if (off + 18 > edid.size())
            break;
        if (edid[off] == 0 && edid[off + 1] == 0
            && edid[off + 2] == 0 && edid[off + 3] == char(0xFC)) {
            QString name = QString::fromLatin1(
                edid.mid(off + 5, 13)).trimmed();
            while (name.endsWith(QChar(0x0a)))
                name.chop(1);
            if (!name.isEmpty())
                return name;
        }
    }
    return {};
}

QVector<Device> scanMonitors() {
    QVector<Device> out;
    QDir base("/sys/class/drm");
    for (const QString &entry : base.entryList(
             QDir::Dirs | QDir::NoDotAndDotDot)) {
        QString edidPath = base.absoluteFilePath(entry) + "/edid";
        QFile file(edidPath);
        if (!file.open(QIODevice::ReadOnly))
            continue;
        QByteArray edid = file.read(32768);
        if (edid.isEmpty())
            continue;
        QString vendor;
        QString name = parseEdid(edid, &vendor);
        if (name.isEmpty())
            name = "Generic monitor";
        Device device;
        device.name = name;
        if (vendor.isEmpty())
            device.manufacturer = "(Standard monitor types)";
        else
            device.manufacturer = vendor;
        device.location = monitorLocation(entry);
        out.append(device);
    }
    return out;
}

QVector<Device> scanMice() {
    QVector<Device> out;
    QDir base("/sys/class/input");
    QSet<QString> seenPhys;
    for (const QString &entry : base.entryList(
             {"input*"}, QDir::AllEntries | QDir::NoDotAndDotDot)) {
        QString path = QFileInfo(
            base.absoluteFilePath(entry)).canonicalFilePath();
        QString name = readSysFile(path + "/name");
        if (name.isEmpty())
            continue;

        // Kernel reports relative-axis capability as a hex bitmap; bits 0–1 are REL_X/REL_Y
        QString rel = readSysFile(path + "/capabilities/rel");
        if (rel.isEmpty())
            continue;
        bool ok;
        quint64 relBits = rel.trimmed().split(' ').last().toULongLong(&ok, 16);
        if (!ok || (relBits & 0x3) != 0x3)
            continue;

        QString phys = readSysFile(path + "/phys");
        if (!phys.isEmpty() && seenPhys.contains(phys))
            continue;
        if (!phys.isEmpty())
            seenPhys.insert(phys);

        Device device;
        device.name = name;
        device.manufacturer = usbVendorName(readSysFile(path + "/id/vendor"));
        device.location = friendlyLocation(path, phys);
        setPhysicalDevice(device, path);
        out.append(device);
    }
    return out;
}

int popcountll(quint64 v) {
#ifdef __GNUC__
    return __builtin_popcountll(v);
#else
    int count = 0;
    while (v) {
        ++count;
        // Clears the lowest set bit
        v &= v - 1;
    }
    return count;
#endif
}

QVector<Device> scanKeyboards() {
    QVector<Device> out;
    QDir base("/sys/class/input");
    QSet<QString> seenPhys;
    for (const QString &entry : base.entryList(
             {"input*"}, QDir::AllEntries | QDir::NoDotAndDotDot)) {
        QString path = QFileInfo(
            base.absoluteFilePath(entry)).canonicalFilePath();
        QString name = readSysFile(path + "/name");
        if (name.isEmpty())
            continue;

        // Skip devices with REL_X+REL_Y capability, those are mice
        QString rel = readSysFile(path + "/capabilities/rel");
        if (!rel.isEmpty()) {
            bool ok;
            quint64 relBits = rel.trimmed().split(' ').last()
                                  .toULongLong(&ok, 16);
            if (ok && (relBits & 0x3) == 0x3)
                continue;
        }

        // Real keyboards have many key bits set; use total popcount as the
        // heuristic (power buttons, knobs, etc. have far fewer than 20)
        QString key = readSysFile(path + "/capabilities/key");
        if (key.isEmpty())
            continue;
        int totalBits = 0;
        for (const QString &word : key.trimmed().split(' ')) {
            bool ok;
            quint64 v = word.toULongLong(&ok, 16);
            if (ok)
                totalBits += popcountll(v);
        }
        if (totalBits < 20)
            continue;

        // Reject media-key-only devices (e.g. Bluetooth AVRCP remotes): real
        // keyboards have letter keys (KEY_Q=16 … KEY_P=25) in the low word
        {
            const QStringList keyWords = key.trimmed().split(' ');
            if (!keyWords.isEmpty()) {
                bool ok;
                quint64 lastWord = keyWords.last().toULongLong(&ok, 16);
                // Mask covers bits 16-25 (KEY_Q through KEY_P)
                if (!ok || (lastWord & 0x3FF0000ULL) == 0)
                    continue;
            }
        }

        QString phys = readSysFile(path + "/phys");
        if (!phys.isEmpty() && seenPhys.contains(phys))
            continue;
        if (!phys.isEmpty())
            seenPhys.insert(phys);

        Device device;
        device.name = name;
        device.manufacturer = usbVendorName(readSysFile(path + "/id/vendor"));
        device.location = friendlyLocation(path, phys);
        setPhysicalDevice(device, path);
        out.append(device);
    }
    return out;
}

// known HID drivers for game controllers
const QSet<QString> kControllerDrivers = {
    "playstation", "sony", "nintendo", "xpad", "xpadneo",
};

// checks whether a power_supply battery at the given canonical path is
// parented by a game controller HID driver
bool isControllerBattery(const QString &canonicalPath) {
    QDir dir(canonicalPath);
    int depth = 0;
    while (dir.cdUp() && ++depth <= 20) {
        QString uevent = readSysFile(dir.absolutePath() + "/uevent");
        for (const QString &line : uevent.split('\n')) {
            if (line.startsWith("DRIVER=")) {
                if (kControllerDrivers.contains(line.mid(7).trimmed()))
                    return true;
            }
        }
        if (dir.absolutePath() == "/sys/devices")
            break;
    }
    return false;
}

QVector<Device> scanGameControllers() {
    QVector<Device> out;
    QDir base("/sys/class/power_supply");
    if (!base.exists())
        return out;

    for (const QString &entry : base.entryList(
             QDir::AllEntries | QDir::NoDotAndDotDot)) {
        QString path = QFileInfo(
            base.absoluteFilePath(entry)).canonicalFilePath();
        QString type = readSysFile(path + "/type");
        if (type != "Battery")
            continue;
        if (!isControllerBattery(path))
            continue;

        // walk up sysfs to find the HID device name and bus type
        QString name;
        QString mfr;
        // "BUS:VENDOR:PRODUCT", BUS 0005=BT, 0003=USB
        QString hidId;
        // Unique address (BT MAC for Bluetooth devices)
        QString hidUniq;
        QDir dir(path);
        int depth = 0;
        while (dir.cdUp() && ++depth <= 20) {
            QString dirPath = dir.absolutePath();
            QString uevent = readSysFile(dirPath + "/uevent");
            for (const QString &line : uevent.split('\n')) {
                if (line.startsWith("HID_NAME=") && name.isEmpty())
                    name = line.mid(9).trimmed();
                else if (line.startsWith("HID_ID=") && hidId.isEmpty())
                    hidId = line.mid(7).trimmed();
                else if (line.startsWith("HID_UNIQ=") && hidUniq.isEmpty())
                    hidUniq = line.mid(9).trimmed();
            }
            if (mfr.isEmpty()) {
                const QString manufacturer = readSysFile(dirPath + "/manufacturer");
                if (!manufacturer.isEmpty())
                    mfr = manufacturer;
            }
            if (!name.isEmpty())
                break;
            if (dirPath == "/sys/devices")
                break;
        }

        if (name.isEmpty())
            name = readSysFile(path + "/model_name");
        if (name.isEmpty())
            name = entry;

        // HID_UNIQ holds the BT MAC for Bluetooth devices; fall back to
        // extracting a MAC from the entry name for older kernel layouts
        QString btAddr = hidUniq;
        if (btAddr.isEmpty()) {
            static const QRegularExpression btAddrRe(
                R"(([0-9A-Fa-f]{2}(?::[0-9A-Fa-f]{2}){5})$)");
            auto addrMatch = btAddrRe.match(entry);
            if (addrMatch.hasMatch())
                btAddr = addrMatch.captured(1);
        }

        // Derive manufacturer from HID_ID vendor field (USB vendor ID registry).
        // HID_ID format: "BUS:VENDOR:PRODUCT", vendor field is 8 hex digits,
        // last 4 match the USB/BT vendor IDs used in usb.ids
        QString manufacturer = mfr;
        if (manufacturer.isEmpty() && !hidId.isEmpty()) {
            QStringList hidParts = hidId.split(':');
            if (hidParts.size() >= 2) {
                QString vendorHex = hidParts[1].right(4).toLower();
                QString looked = usbVendors().value(vendorHex);
                if (!looked.isEmpty())
                    manufacturer = looked;
            }
        }

        Device device;
        device.name = name;
        device.manufacturer = manufacturer.isEmpty()
            ? "(Standard game controller)" : manufacturer;
        setPhysicalDevice(device, path);
        // HID_ID first field is the kernel bus type: 0005=BT, 0003=USB.
        // Fall back to sysfs path heuristics if HID_ID is unavailable
        if (!hidId.isEmpty()) {
            QString busHex = hidId.left(4).toUpper();
            if (busHex == "0005")
                device.location = "connected via Bluetooth";
            else if (busHex == "0003")
                device.location = "connected via USB";
            else
                device.location = "Unknown";
        } else if (!btAddr.isEmpty() || path.contains("/bluetooth/")) {
            device.location = "connected via Bluetooth";
        } else if (path.contains("/usb")) {
            device.location = "connected via USB";
        } else {
            device.location = "Unknown";
        }
        out.append(device);
    }
    return out;
}

// Leaves one entry for each physical device, under the shortest of its names
// since the kernel adds "Keyboard" or "Mouse" to the names of the parts
QVector<Device> mergeParts(const QVector<Device> &parts) {
    QVector<Device> merged;
    QHash<QString, int> positions;
    for (const Device &part : parts) {
        const QString id = part.physicalId;
        if (id.isEmpty() || !positions.contains(id)) {
            if (!id.isEmpty())
                positions.insert(id, merged.size());
            merged.append(part);
            continue;
        }

        Device &kept = merged[positions.value(id)];
        if (part.name.length() < kept.name.length())
            kept.name = part.name;
    }
    return merged;
}

// Sorts the devices that are both a mouse and a keyboard into one of the two.
// Nothing they report tells which, gaming mice having a keyboard for their
// macros and keyboards a mouse for theirs, so it goes by the name
void splitMiceAndKeyboards(QVector<Device> &mice, QVector<Device> &keyboards) {
    static const QRegularExpression keyboardName(
        R"(keyboard|\bkb\b)", QRegularExpression::CaseInsensitiveOption);

    QSet<QString> mouseIds;
    for (const Device &mouse : std::as_const(mice)) {
        if (!mouse.physicalId.isEmpty())
            mouseIds.insert(mouse.physicalId);
    }
    QSet<QString> keyboardIds;
    for (const Device &keyboard : std::as_const(keyboards)) {
        if (!keyboard.physicalId.isEmpty())
            keyboardIds.insert(keyboard.physicalId);
    }

    const QVector<Device> all = mergeParts(mice + keyboards);
    const int mouseCount = mergeParts(mice).size();
    mice.clear();
    keyboards.clear();
    // The mice come first in the merged list, as they went in first
    for (int i = 0; i < all.size(); ++i) {
        const Device &device = all.at(i);
        const bool isBoth = mouseIds.contains(device.physicalId)
                            && keyboardIds.contains(device.physicalId);
        bool isKeyboard = i >= mouseCount;
        if (isBoth)
            isKeyboard = keyboardName.match(device.name).hasMatch();

        if (isKeyboard)
            keyboards.append(device);
        else
            mice.append(device);
    }
}

} // namespace

QVector<DeviceCategory> scanDevices() {
    QVector<DeviceCategory> categories;
    auto addIfAny = [&](const QString &name, const QVector<Device> &devices) {
        if (!devices.isEmpty())
            categories.append({name, devices});
    };

    QVector<Device> mice = scanMice();
    QVector<Device> keyboards = scanKeyboards();
    splitMiceAndKeyboards(mice, keyboards);
    const QVector<Device> controllers = mergeParts(scanGameControllers());

    // These, their receivers, and phones are USB devices too, so whatever is
    // already shown as something better is left out of the USB list
    QSet<QString> shownEntries;
    const QVector<Device> portables = scanPortableDevices(shownEntries);
    for (const Device &device : mice + keyboards + controllers) {
        if (!device.usbEntry.isEmpty())
            shownEntries.insert(device.usbEntry);
    }

    addIfAny("Monitors", scanMonitors());
    addIfAny("Mice and other pointing devices", mice);
    addIfAny("Keyboards", keyboards);
    addIfAny("Portable Devices", portables);
    addIfAny("Universal Serial Bus devices", scanUsbDevices(shownEntries));
    addIfAny("Game controllers", controllers);
    return categories;
}

} // namespace ControlPanel
