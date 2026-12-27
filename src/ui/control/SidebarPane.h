#pragma once

#include <QWidget>

namespace ControlPanel {

// The Control Panel's sidebar, with Win7's background: pale blue getting
// lighter towards the bottom, and soft beams of light across the top. Drawn
// here and not loaded from a file, as Win7's own picture is Microsoft's
class SidebarPane : public QWidget {
public:
    using QWidget::QWidget;

protected:
    void paintEvent(QPaintEvent *event) override;
};

} // namespace ControlPanel
