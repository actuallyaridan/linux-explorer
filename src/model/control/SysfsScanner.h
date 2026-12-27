#pragma once

#include "model/control/DeviceData.h"

namespace ControlPanel {

// The hardware the Devices and Printers folder shows, by category: monitors,
// mice, keyboards, phones, USB devices and game controllers. Everything else,
// drivers included, is left to Linux Device Manager
QVector<DeviceCategory> scanDevices();

} // namespace ControlPanel
