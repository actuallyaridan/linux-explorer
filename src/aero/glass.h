#pragma once

// Keeps the glass where it belongs, behind the address bar, when the widget
// style has ideas of its own about transparency

class QApplication;
class QWidget;

namespace Aero {

// Kvantum can make every window translucent, which a user turns on in its
// settings. A panel made before it has a parent counts as a window until then,
// so it is marked as well, and once inside the real window it no longer paints
// its background. This takes the mark off again
void keepPanelsOpaque(QApplication *app);

// Kvantum also paints its own background over such a window, which would cover
// the glass. For a window that paints everything but its glass itself
void keepGlassClear(QWidget *window);

} // namespace Aero
