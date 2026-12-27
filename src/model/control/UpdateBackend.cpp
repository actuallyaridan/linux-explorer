#include "model/control/UpdateBackend.h"
#include "model/control/PacmanBackend.h"

namespace ControlPanel {

UpdateBackend *UpdateBackend::create(QObject *parent)
{
    // Only Arch for now. PackageKit for other distros comes later
    return new PacmanBackend(parent);
}

} // namespace ControlPanel
