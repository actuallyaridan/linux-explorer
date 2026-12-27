#pragma once

#include <QString>
#include <QVector>

namespace ControlPanel {

struct Device {
    QString name;
    QString manufacturer;
    QString location;
    // Empty for a device that looks like the rest of its category
    QString iconName;
    // The same for every part of one physical device, a keyboard often showing
    // up as several keyboards and a mouse. Empty when that is not known
    QString physicalId;
    // Its entry in /sys/bus/usb/devices, or its receiver's, such as "1-10".
    // Empty when not on USB
    QString usbEntry;
};

struct DeviceCategory {
    QString name;
    QVector<Device> devices;
};

} // namespace ControlPanel
